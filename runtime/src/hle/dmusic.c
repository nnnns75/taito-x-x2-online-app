/* DirectMusic's core objects (dmusic.dll: CLSID_DirectMusic), with a General MIDI synthesizer
 * behind the default port. Chaos Breaker (NESiCAxLive, 2011) reads its own sound\midi\NN.mid
 * files and sends their events through IDirectMusicPort::PlayBuffer, timestamped on the master
 * clock; nothing else is used (no performance, loader or DLS download).
 *
 * Events are kept in a queue in time order and played by TinySoundFont (tsf.h, MIT) when the
 * audio callback reaches their time (x2_dmusic_mix, called from x2_xaudio2_mix, so the fix
 * libraries' mixers play it too). The instruments come from a SoundFont: X2_SOUNDFONT, else the
 * first .sf2 in the player's soundfonts folder (kit/bin/soundfonts), else the system's.
 * Without a SoundFont the port still works, silently. X2_DMLOG=1 traces the calls. */
#include <dirent.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#ifdef _WIN32
__declspec(dllimport) unsigned long __stdcall GetModuleFileNameA(void *module, char *name, unsigned long size);
#else
#include <unistd.h>
#endif

#include "../com.h"
#include "../core.h"

#define TSF_IMPLEMENTATION
#define TSF_STATIC
#include "tsf.h"

#ifndef S_FALSE
#define S_FALSE 1u
#endif

static bool dmlog(void) {
    static int on = -1;
    if (on < 0) on = getenv("X2_DMLOG") != NULL;
    return on;
}

/* ---- the synthesizer --------------------------------------------------------------- */
typedef struct {
    s64 t;   /* reference time (100 ns), on the master clock */
    u32 msg; /* status | data1 << 8 | data2 << 16 */
} Ev;
#define QMAX 8192
static Ev q[QMAX];
static u32 qn;
static pthread_mutex_t q_lock = PTHREAD_MUTEX_INITIALIZER;
static tsf *synth;
static int synth_rate;
static float synth_gain = 1.f;

/* the master clock: real time, in 100 ns units */
static s64 ref_now(void) { return (s64)(x2_time_ns() / 100); }

static bool try_font(const char *path) {
    if (synth || !path || !*path) return synth != NULL;
    tsf *f = tsf_load_filename(path);
    if (!f) return false;
    synth = f;
    x2_log("dmusic: SoundFont %s (%d instruments)", path, tsf_get_presetcount(f));
    return true;
}
static void try_dir(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    char path[1200];
    while (!synth && (e = readdir(d))) {
        size_t n = strlen(e->d_name);
        if (n > 4 && !strcasecmp(e->d_name + n - 4, ".sf2")) {
            snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
            try_font(path);
        }
    }
    closedir(d);
}
static void load_synth(void) {
    static bool tried;
    if (tried) return;
    tried = true;
    try_font(getenv("X2_SOUNDFONT"));
    char exe[1024] = "";
#ifdef _WIN32
    unsigned long n = GetModuleFileNameA(NULL, exe, sizeof exe);
    if (n == 0 || n >= sizeof exe) exe[0] = 0;
    char *slash = strrchr(exe, '\\');
#else
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    exe[n > 0 ? n : 0] = 0;
    char *slash = strrchr(exe, '/');
#endif
    if (slash) {
        *slash = 0;
        char dir[1100];
        snprintf(dir, sizeof dir, "%s/soundfonts", exe);
        try_dir(dir);
    }
    static const char *sys[] = {"/usr/share/soundfonts", "/usr/share/sounds/sf2", "/usr/local/share/soundfonts"};
    for (size_t i = 0; i < sizeof sys / sizeof *sys; i++) try_dir(sys[i]);
    if (!synth) {
        x2_log("dmusic: no SoundFont (.sf2) found: the music is silent. Put one in kit/bin/soundfonts or set X2_SOUNDFONT");
        return;
    }
    tsf_set_max_voices(synth, 128);
    const char *g = getenv("X2_MIDI_GAIN");
    synth_gain = g ? (float)atof(g) : 0.4f;
    tsf_channel_set_bank_preset(synth, 9, 128, 0); /* channel 10: drums */
}

static void queue_event(s64 t, u32 msg) {
    pthread_mutex_lock(&q_lock);
    if (qn < QMAX) {
        u32 i = qn++;
        while (i > 0 && q[i - 1].t > t) { /* keep time order; events mostly come in order */
            q[i] = q[i - 1];
            i--;
        }
        q[i] = (Ev){t, msg};
    }
    pthread_mutex_unlock(&q_lock);
}

static void apply(u32 msg) {
    int st = msg & 0xF0, ch = msg & 0x0F, d1 = (msg >> 8) & 0x7F, d2 = (msg >> 16) & 0x7F;
    switch (st) {
        case 0x80: tsf_channel_note_off(synth, ch, d1); break;
        case 0x90:
            if (d2) tsf_channel_note_on(synth, ch, d1, d2 / 127.f);
            else tsf_channel_note_off(synth, ch, d1);
            break;
        case 0xB0: tsf_channel_midi_control(synth, ch, d1, d2); break;
        case 0xC0: tsf_channel_set_presetnumber(synth, ch, d1, ch == 9); break;
        case 0xE0: tsf_channel_set_pitchwheel(synth, ch, d1 | d2 << 7); break;
        default: break; /* aftertouch, system messages */
    }
}

static void reset_synth(void) {
    pthread_mutex_lock(&q_lock);
    qn = 0;
    pthread_mutex_unlock(&q_lock);
    if (synth) {
        tsf_note_off_all(synth);
        for (int ch = 0; ch < 16; ch++) tsf_channel_sounds_off_all(synth, ch);
    }
}


/* ---- the sequencer: a Standard MIDI File played on the synthesizer (the performance's segments) ---- */
#define PPQ 768 /* DirectMusic's music time: 768 ticks a quarter note */
typedef struct {
    u32 mt;  /* music time */
    u32 msg; /* status | data1 << 8 | data2 << 16; tempo changes: 0xFF000000 | microseconds a quarter note */
} SEv;
typedef struct Song {
    SEv *ev;
    u32 n;
    u32 length; /* music time of the end */
} Song;

static u32 vlq(const u8 *d, u32 n, u32 *i) {
    u32 v = 0;
    for (int k = 0; k < 4 && *i < n; k++) {
        u8 b = d[(*i)++];
        v = v << 7 | (b & 0x7F);
        if (!(b & 0x80)) break;
    }
    return v;
}
static int sev_cmp(const void *a, const void *b) {
    const SEv *x = a, *y = b;
    if (x->mt != y->mt) return x->mt < y->mt ? -1 : 1;
    return (int)(x->msg >> 24 == 0xFF) > (int)(y->msg >> 24 == 0xFF) ? -1 : 0; /* tempo first */
}
static Song *parse_smf(const u8 *d, u32 n) {
    if (n < 14 || memcmp(d, "MThd", 4)) return NULL;
    u32 hl = (u32)d[4] << 24 | d[5] << 16 | d[6] << 8 | d[7];
    u32 ntrk = (u32)d[10] << 8 | d[11];
    u32 div = (u32)d[12] << 8 | d[13];
    if (div & 0x8000 || !div) return NULL; /* SMPTE time: not used by games */
    Song *s = calloc(1, sizeof *s);
    u32 cap = 0, pos = 8 + hl;
    for (u32 t = 0; t < ntrk && pos + 8 <= n; t++) {
        u32 len = (u32)d[pos + 4] << 24 | d[pos + 5] << 16 | d[pos + 6] << 8 | d[pos + 7];
        u32 i = pos + 8, e = i + len > n ? n : i + len;
        bool track = !memcmp(d + pos, "MTrk", 4);
        pos = e;
        if (!track) continue;
        u64 tick = 0;
        u8 run = 0;
        while (i < e) {
            tick += vlq(d, e, &i);
            if (i >= e) break;
            u8 st = d[i];
            if (st & 0x80) i++;
            else st = run;
            u32 msg = 0;
            bool keep = false;
            if (st == 0xFF) { /* meta */
                if (i >= e) break;
                u8 type = d[i++];
                u32 ml = vlq(d, e, &i);
                if (type == 0x51 && ml == 3 && i + 3 <= e) msg = 0xFF000000u | (u32)d[i] << 16 | d[i + 1] << 8 | d[i + 2], keep = true;
                u32 mt = (u32)(tick * PPQ / div);
                if (type == 0x2F && mt > s->length) s->length = mt;
                i += ml;
            } else if (st == 0xF0 || st == 0xF7) { /* system exclusive */
                i += vlq(d, e, &i);
            } else if (st >= 0x80) {
                run = st;
                int nd = (st & 0xF0) == 0xC0 || (st & 0xF0) == 0xD0 ? 1 : 2;
                if (i + nd > e) break;
                msg = st | (u32)d[i] << 8 | (nd > 1 ? (u32)d[i + 1] << 16 : 0);
                i += nd;
                keep = true;
            } else break;
            if (!keep) continue;
            if (s->n == cap) {
                cap = cap ? cap * 2 : 1024;
                SEv *ne = realloc(s->ev, cap * sizeof *ne);
                if (!ne) break;
                s->ev = ne;
            }
            u32 mt = (u32)(tick * PPQ / div);
            s->ev[s->n++] = (SEv){mt, msg};
            if (mt > s->length) s->length = mt;
        }
    }
    if (s->ev) qsort(s->ev, s->n, sizeof *s->ev, sev_cmp);
    return s;
}

/* what the performance plays (guarded by q_lock) */
static struct {
    Song *song;
    u32 i;            /* next event */
    double mt;        /* position */
    u32 tempo;        /* microseconds a quarter note */
    u32 repeats;      /* loops left; 0xFFFFFFFF: forever */
    u32 loop_start, loop_end;
    bool playing;
} sq = {.tempo = 500000};
static float perf_gain = 1.f; /* master volume x audio path volume */

static void channels_reset(void) {
    if (!synth) return;
    for (int ch = 0; ch < 16; ch++) {
        tsf_channel_sounds_off_all(synth, ch);
        tsf_channel_midi_control(synth, ch, 121, 0);
        tsf_channel_set_presetnumber(synth, ch, 0, ch == 9);
        tsf_channel_set_volume(synth, ch, 100 / 127.f);
    }
}
/* positions the song at music time `mt`: tempo, programs and controllers as they are there */
static void seek(u32 mt) {
    sq.tempo = 500000;
    sq.i = 0;
    while (sq.i < sq.song->n && sq.song->ev[sq.i].mt < mt) {
        u32 m = sq.song->ev[sq.i].msg;
        if (m >> 24 == 0xFF) sq.tempo = m & 0xFFFFFF;
        else if (synth && ((m & 0xF0) == 0xB0 || (m & 0xF0) == 0xC0 || (m & 0xF0) == 0xE0)) apply(m);
        sq.i++;
    }
    sq.mt = mt;
}
static void seq_advance(double seconds) {
    if (!sq.playing || !sq.song) return;
    sq.mt += seconds * 1e6 / (sq.tempo ? sq.tempo : 500000) * PPQ;
    for (;;) {
        while (sq.i < sq.song->n && sq.song->ev[sq.i].mt <= sq.mt) {
            u32 m = sq.song->ev[sq.i++].msg;
            if (m >> 24 == 0xFF) sq.tempo = m & 0xFFFFFF;
            else if (synth) apply(m);
        }
        u32 end = sq.loop_end && sq.loop_end <= sq.song->length ? sq.loop_end : sq.song->length;
        if (sq.mt < end) break;
        if (!sq.repeats) {
            if (sq.i >= sq.song->n) {
                sq.playing = false;
                if (synth) tsf_note_off_all(synth);
            }
            break;
        }
        if (sq.repeats != 0xFFFFFFFFu) sq.repeats--;
        double over = sq.mt - end;
        if (synth) tsf_note_off_all(synth);
        u32 start = sq.loop_start < end ? sq.loop_start : 0;
        seek(start);
        sq.mt = start + over;
        if (end <= start) break;
    }
}

/* the audio callback: in blocks of up to 64 frames, the events due then the sound */
void x2_dmusic_mix(float *out, u32 frames, u32 rate) {
    if (!synth || !rate) return;
    if (synth_rate != (int)rate) {
        tsf_set_output(synth, TSF_STEREO_INTERLEAVED, (int)rate, 0);
        synth_rate = (int)rate;
    }
    float tmp[64 * 2];
    s64 t0 = ref_now();
    float pk = 0;
    for (u32 done = 0; done < frames;) {
        u32 nf = frames - done < 64 ? frames - done : 64;
        s64 now = t0 + (s64)((double)done * 1e7 / rate);
        pthread_mutex_lock(&q_lock);
        u32 k = 0;
        while (k < qn && q[k].t <= now) apply(q[k++].msg);
        if (k) memmove(q, q + k, (qn - k) * sizeof *q), qn -= k;
        seq_advance((double)nf / rate);
        float g = synth_gain * perf_gain;
        pthread_mutex_unlock(&q_lock);
        tsf_render_float(synth, tmp, (int)nf, 0);
        for (u32 i = 0; i < nf * 2; i++) {
            out[2 * done + i] += tmp[i] * g;
            if (fabsf(tmp[i] * g) > pk) pk = fabsf(tmp[i] * g);
        }
        done += nf;
    }
    if (dmlog()) {
        static u32 acc;
        static float mpk;
        if (pk > mpk) mpk = pk;
        if ((acc += frames) >= rate * 2) {
            x2_log("dmusic: mix peak %.3f, %d voices, %u queued, song at %.0f/%u", mpk, tsf_active_voice_count(synth), qn, sq.mt,
                   sq.song ? sq.song->length : 0);
            acc = 0, mpk = 0;
        }
    }
}

/* ---- IReferenceClock ------------------------------------------------------------------ */
typedef struct { X2ComObj com; s64 offset; } Clock;
static u32 vt_clock;
static void C_GetTime(X2Cpu *c) {
    Clock *k = COM_THIS(Clock);
    if (!ARG(1)) { RET(0x80004003u); return; } /* E_POINTER */
    WR64(ARG(1), (u64)(ref_now() + (k ? k->offset : 0)));
    RET(S_OK);
}
static void C_NotImpl(X2Cpu *c) { RET(E_NOTIMPL); }
static void C_Ok(X2Cpu *c) { RET(S_OK); }
static u32 new_clock(s64 offset) {
    if (!vt_clock) {
        static const X2Method m[] = {
            {"QueryInterface", x2_com_QueryInterface_self, 3}, {"AddRef", x2_com_AddRef, 1}, {"Release", x2_com_Release, 1},
            {"GetTime", C_GetTime, 2}, {"AdviseTime", C_NotImpl, 7}, {"AdvisePeriodic", C_NotImpl, 7}, {"Unadvise", C_Ok, 2},
        };
        vt_clock = x2_com_vtable("IReferenceClock", m, sizeof m / sizeof *m);
    }
    Clock *k = calloc(1, sizeof *k);
    k->offset = offset;
    k->com.immortal = true;
    return x2_com_wrap(&k->com, vt_clock, "IReferenceClock");
}

/* ---- IDirectMusicBuffer ----------------------------------------------------------------- */
typedef struct {
    X2ComObj com;
    Ev *ev;
    u32 n, cap, max_bytes;
    s64 start;
} MBuf;
static u32 vt_buf;
#define MBUF MBuf *b = COM_THIS(MBuf)
static void B_Flush(X2Cpu *c) { MBUF; if (b) b->n = 0; RET(S_OK); }
static void B_TotalTime(X2Cpu *c) {
    MBUF;
    s64 t = b && b->n ? b->ev[b->n - 1].t - b->ev[0].t : 0;
    if (ARG(1)) WR64(ARG(1), (u64)t);
    RET(S_OK);
}
static void push(MBuf *b, s64 t, u32 msg) {
    if (b->n == b->cap) {
        u32 cap = b->cap ? b->cap * 2 : 64;
        Ev *e = realloc(b->ev, cap * sizeof *e);
        if (!e) return;
        b->ev = e, b->cap = cap;
    }
    if (!b->n || t < b->start) b->start = t;
    b->ev[b->n++] = (Ev){t, msg};
}
/* (rt as two dwords, channel group, message) */
static void B_PackStructured(X2Cpu *c) {
    MBUF;
    s64 t = (s64)((u64)ARG(1) | (u64)ARG(2) << 32);
    if (b) push(b, t, ARG(4));
    RET(S_OK);
}
/* (rt, channel group, size, data): system exclusive; only a GM / GS reset matters, as a reset */
static void B_PackUnstructured(X2Cpu *c) {
    MBUF;
    s64 t = (s64)((u64)ARG(1) | (u64)ARG(2) << 32);
    u32 n = ARG(4);
    const u8 *d = n ? X2P(ARG(5)) : NULL;
    if (b && d && n >= 4 && d[0] == 0xF0 && n <= 16) push(b, t, 0xFF); /* 0xFF: reset, below */
    RET(S_OK);
}
static void B_ResetReadPtr(X2Cpu *c) { RET(S_OK); }
static void B_GetNextEvent(X2Cpu *c) { RET(S_FALSE); } /* nothing to read back */
static void B_GetStartTime(X2Cpu *c) { MBUF; if (ARG(1)) WR64(ARG(1), (u64)(b ? b->start : 0)); RET(S_OK); }
static void B_GetUsedBytes(X2Cpu *c) { MBUF; if (ARG(1)) WR32(ARG(1), b ? b->n * 24 : 0); RET(S_OK); }
static void B_GetMaxBytes(X2Cpu *c) { MBUF; if (ARG(1)) WR32(ARG(1), b ? b->max_bytes : 0); RET(S_OK); }
static void B_SetStartTime(X2Cpu *c) { MBUF; if (b) b->start = (s64)((u64)ARG(1) | (u64)ARG(2) << 32); RET(S_OK); }
static void B_Stub(X2Cpu *c) {
    if (dmlog()) x2_log("dmusic: unimplemented method called");
    RET(E_NOTIMPL);
}
static void buf_destroy(X2ComObj *o) {
    free(((MBuf *)o)->ev);
    free(o);
}

/* ---- IDirectMusicPort8 ---------------------------------------------------------------------- */
typedef struct { X2ComObj com; } Port;
static u32 vt_port;
static void P_PlayBuffer(X2Cpu *c) {
    MBuf *b = (MBuf *)x2_com_get(ARG(1));
    if (!b) { RET(E_FAIL); return; }
    s64 now = ref_now();
    for (u32 i = 0; i < b->n; i++) {
        if (b->ev[i].msg == 0xFF) {
            reset_synth();
            continue;
        }
        queue_event(b->ev[i].t ? b->ev[i].t : now, b->ev[i].msg);
    }
    if (dmlog()) {
        static u32 calls;
        if (++calls < 20 || calls % 500 == 0)
            x2_log("dmusic: PlayBuffer %u events, first in %.1f ms", b->n, b->n ? (b->ev[0].t - now) / 1e4 : 0.);
    }
    RET(S_OK);
}
static void P_GetLatencyClock(X2Cpu *c) {
    if (ARG(1)) WR32(ARG(1), new_clock(0));
    RET(S_OK);
}
static void P_Ok(X2Cpu *c) {
    if (dmlog()) x2_log("dmusic: ok-method called");
    RET(S_OK);
}
/* DMUS_PORTCAPS of the Microsoft Software Synthesizer */
static void write_caps(u32 p) {
    if (!p) return;
    u32 size = RD32(p) ? RD32(p) : 0x124;
    memset(X2P(p + 4), 0, size > 4 ? size - 4 : 0);
    WR32(p + 4, 0x1 | 0x2 | 0x4 | 0x8 | 0x20 | 0x40 | 0x200); /* DLS, external, softsynth, memory, GM, GS, DirectSound */
    static const u8 synth_guid[16] = {0xd0, 0xb4, 0xc2, 0x58, 0xe7, 0x46, 0xd1, 0x11, 0x89, 0xac, 0x00, 0xa0, 0xc9, 0x05, 0x41, 0x29};
    memcpy(X2P(p + 8), synth_guid, 16);
    WR32(p + 24, 1);       /* DMUS_PC_OUTPUTCLASS */
    WR32(p + 28, 1);       /* DMUS_PORT_USER_MODE_SYNTH */
    WR32(p + 32, 0xFFFFFFFFu); /* memory: system */
    WR32(p + 36, 1000);    /* channel groups */
    WR32(p + 40, 128);     /* voices */
    WR32(p + 44, 2);       /* audio channels */
    const char *name = "Microsoft Synthesizer";
    for (u32 i = 0; name[i] && 52 + 2 * i < size; i++) WR16(p + 52 + 2 * i, (u16)name[i]);
}
static void P_GetCaps(X2Cpu *c) { write_caps(ARG(1)); RET(S_OK); }
static void P_GetNumChannelGroups(X2Cpu *c) { if (ARG(1)) WR32(ARG(1), 1); RET(S_OK); }
static void P_Activate(X2Cpu *c) {
    if (!ARG(1)) reset_synth();
    RET(S_OK);
}
static void P_Stub(X2Cpu *c) {
    if (dmlog()) x2_log("dmusic: unimplemented method called");
    RET(E_NOTIMPL);
}
static u32 new_port(void) {
    load_synth();
    if (!vt_port) {
        static const X2Method m[] = {
            {"QueryInterface", x2_com_QueryInterface_self, 3}, {"AddRef", x2_com_AddRef, 1}, {"Release", x2_com_Release, 1},
            {"PlayBuffer", P_PlayBuffer, 2},
            {"SetReadNotificationHandle", P_Ok, 2},
            {"Read", P_Stub, 2},
            {"DownloadInstrument", P_Stub, 5},
            {"UnloadInstrument", P_Ok, 2},
            {"GetLatencyClock", P_GetLatencyClock, 2},
            {"GetRunningStats", P_Stub, 2},
            {"Compact", P_Ok, 1},
            {"GetCaps", P_GetCaps, 2},
            {"DeviceIoControl", P_Stub, 8},
            {"SetNumChannelGroups", P_Ok, 2},
            {"GetNumChannelGroups", P_GetNumChannelGroups, 2},
            {"Activate", P_Activate, 2},
            {"SetChannelPriority", P_Ok, 4},
            {"GetChannelPriority", P_Stub, 4},
            {"SetDirectSound", P_Ok, 3},
            {"GetFormat", P_Stub, 4},
            /* IDirectMusicPort8 */
            {"DownloadWave", P_Stub, 5},
            {"UnloadWave", P_Ok, 2},
            {"AllocVoice", P_Stub, 11},
            {"AssignChannelToBuses", P_Ok, 5},
            {"SetSink", P_Ok, 2},
            {"GetSink", P_Stub, 2},
        };
        vt_port = x2_com_vtable("IDirectMusicPort8", m, sizeof m / sizeof *m);
    }
    Port *p = calloc(1, sizeof *p);
    p->com.immortal = true;
    return x2_com_wrap(&p->com, vt_port, "IDirectMusicPort8");
}

/* ---- IDirectMusic8 ---------------------------------------------------------------------------- */
typedef struct { X2ComObj com; } DMusic;
static u32 vt_dm;
static void D_EnumPort(X2Cpu *c) {
    if (ARG(1) != 0) { RET(S_FALSE); return; }
    write_caps(ARG(2));
    RET(S_OK);
}
/* (desc, ppBuffer, outer): DMUS_BUFFERDESC { size, flags, guidBufferFormat, cbBuffer } */
static void D_CreateMusicBuffer(X2Cpu *c) {
    if (!vt_buf) {
        static const X2Method m[] = {
            {"QueryInterface", x2_com_QueryInterface_self, 3}, {"AddRef", x2_com_AddRef, 1}, {"Release", x2_com_Release, 1},
            {"Flush", B_Flush, 1},
            {"TotalTime", B_TotalTime, 2},
            {"PackStructured", B_PackStructured, 5},
            {"PackUnstructured", B_PackUnstructured, 6},
            {"ResetReadPtr", B_ResetReadPtr, 1},
            {"GetNextEvent", B_GetNextEvent, 5},
            {"GetRawBufferPtr", B_Stub, 2},
            {"GetStartTime", B_GetStartTime, 2},
            {"GetUsedBytes", B_GetUsedBytes, 2},
            {"GetMaxBytes", B_GetMaxBytes, 2},
            {"GetBufferFormat", B_Stub, 2},
            {"SetStartTime", B_SetStartTime, 3},
            {"SetUsedBytes", B_Stub, 2},
        };
        vt_buf = x2_com_vtable("IDirectMusicBuffer8", m, sizeof m / sizeof *m);
    }
    if (!ARG(2)) { RET(0x80004003u); return; }
    MBuf *b = calloc(1, sizeof *b);
    b->max_bytes = ARG(1) ? RD32(ARG(1) + 24) : 4096;
    b->com.destroy = buf_destroy;
    WR32(ARG(2), x2_com_wrap(&b->com, vt_buf, "IDirectMusicBuffer8"));
    RET(S_OK);
}
/* (clsid, params, ppPort, outer) */
static void D_CreatePort(X2Cpu *c) {
    if (!ARG(3)) { RET(0x80004003u); return; }
    WR32(ARG(3), new_port());
    if (dmlog()) x2_log("dmusic: CreatePort");
    RET(S_OK);
}
static void D_EnumMasterClock(X2Cpu *c) { RET(ARG(1) ? S_FALSE : S_OK); }
static void D_GetMasterClock(X2Cpu *c) {
    if (ARG(1)) memset(X2P(ARG(1)), 0, 16);
    if (ARG(2)) WR32(ARG(2), new_clock(0));
    RET(S_OK);
}
static void D_GetDefaultPort(X2Cpu *c) {
    static const u8 synth_guid[16] = {0xd0, 0xb4, 0xc2, 0x58, 0xe7, 0x46, 0xd1, 0x11, 0x89, 0xac, 0x00, 0xa0, 0xc9, 0x05, 0x41, 0x29};
    if (ARG(1)) memcpy(X2P(ARG(1)), synth_guid, 16);
    RET(S_OK);
}
static void D_Ok(X2Cpu *c) {
    if (dmlog()) x2_log("dmusic: ok-method called");
    RET(S_OK);
}

/* CoCreateInstance(CLSID_DirectMusic) */
u32 x2_dmusic_create(void) {
    if (!vt_dm) {
        static const X2Method m[] = {
            {"QueryInterface", x2_com_QueryInterface_self, 3}, {"AddRef", x2_com_AddRef, 1}, {"Release", x2_com_Release, 1},
            {"EnumPort", D_EnumPort, 3},
            {"CreateMusicBuffer", D_CreateMusicBuffer, 4},
            {"CreatePort", D_CreatePort, 5},
            {"EnumMasterClock", D_EnumMasterClock, 3},
            {"GetMasterClock", D_GetMasterClock, 3},
            {"SetMasterClock", D_Ok, 2},
            {"Activate", D_Ok, 2},
            {"GetDefaultPort", D_GetDefaultPort, 2},
            {"SetDirectSound", D_Ok, 3},
            {"SetExternalMasterClock", D_Ok, 2},
        };
        vt_dm = x2_com_vtable("IDirectMusic8", m, sizeof m / sizeof *m);
    }
    DMusic *d = calloc(1, sizeof *d);
    d->com.immortal = true;
    if (dmlog()) x2_log("dmusic: created");
    return x2_com_wrap(&d->com, vt_dm, "IDirectMusic8");
}

/* ---- the performance layer: IDirectMusicLoader8, IDirectMusicSegment8, IDirectMusicPerformance8 ----
 * Segments come from Standard MIDI Files (by file name or from memory); the performance plays one
 * at a time on the sequencer above, looping as set on the segment. */
static void M_Ok(X2Cpu *c) { RET(S_OK); }
static void M_NotImpl(X2Cpu *c) { RET(E_NOTIMPL); }

typedef struct {
    X2ComObj com;
    Song *song;
    u32 repeats, loop_start, loop_end;
} Seg;
static u32 vt_seg, vt_state, vt_path;
#define SEG Seg *s = COM_THIS(Seg)
static void G_GetLength(X2Cpu *c) { SEG; if (ARG(1)) WR32(ARG(1), s && s->song ? s->song->length : 0); RET(S_OK); }
static void G_SetLength(X2Cpu *c) { SEG; if (s && s->song) s->song->length = ARG(1); RET(S_OK); }
static void G_GetRepeats(X2Cpu *c) { SEG; if (ARG(1)) WR32(ARG(1), s ? s->repeats : 0); RET(S_OK); }
static void G_SetRepeats(X2Cpu *c) { SEG; if (s) s->repeats = ARG(1); if (dmlog()) x2_log("dmusic: SetRepeats %u", ARG(1)); RET(S_OK); }
static void G_SetLoopPoints(X2Cpu *c) {
    SEG;
    if (s) s->loop_start = ARG(1), s->loop_end = ARG(2);
    if (dmlog()) x2_log("dmusic: SetLoopPoints %u %u", ARG(1), ARG(2));
    RET(S_OK);
}
static void G_GetLoopPoints(X2Cpu *c) {
    SEG;
    if (ARG(1)) WR32(ARG(1), s ? s->loop_start : 0);
    if (ARG(2)) WR32(ARG(2), s ? s->loop_end : 0);
    RET(S_OK);
}
static void G_Zero(X2Cpu *c) { if (ARG(1)) WR32(ARG(1), 0); RET(S_OK); }
static u32 new_seg(Song *song) {
    if (!vt_seg) {
        static const X2Method m[] = {
            {"QueryInterface", x2_com_QueryInterface_self, 3}, {"AddRef", x2_com_AddRef, 1}, {"Release", x2_com_Release, 1},
            {"GetLength", G_GetLength, 2}, {"SetLength", G_SetLength, 2},
            {"GetRepeats", G_GetRepeats, 2}, {"SetRepeats", G_SetRepeats, 2},
            {"GetDefaultResolution", G_Zero, 2}, {"SetDefaultResolution", M_Ok, 2},
            {"GetTrack", M_NotImpl, 5}, {"GetTrackGroup", M_NotImpl, 3}, {"InsertTrack", M_Ok, 3}, {"RemoveTrack", M_Ok, 2},
            {"InitPlay", M_NotImpl, 4}, {"GetGraph", M_NotImpl, 2}, {"SetGraph", M_Ok, 2},
            {"AddNotificationType", M_Ok, 2}, {"RemoveNotificationType", M_Ok, 2},
            {"GetParam", M_NotImpl, 7}, {"SetParam", M_Ok, 6},
            {"Clone", M_NotImpl, 4}, {"SetStartPoint", M_Ok, 2}, {"GetStartPoint", G_Zero, 2},
            {"SetLoopPoints", G_SetLoopPoints, 3}, {"GetLoopPoints", G_GetLoopPoints, 3}, {"SetPChannelsUsed", M_Ok, 3},
            /* IDirectMusicSegment8 */
            {"SetTrackConfig", M_Ok, 6}, {"GetAudioPathConfig", M_NotImpl, 2}, {"Compose", M_NotImpl, 5},
            {"Download", M_Ok, 2}, {"Unload", M_Ok, 2},
        };
        vt_seg = x2_com_vtable("IDirectMusicSegment8", m, sizeof m / sizeof *m);
    }
    Seg *s = calloc(1, sizeof *s);
    s->song = song;
    s->com.immortal = true;
    return x2_com_wrap(&s->com, vt_seg, "IDirectMusicSegment8");
}
static u32 new_state(void) {
    if (!vt_state) {
        static const X2Method m[] = {
            {"QueryInterface", x2_com_QueryInterface_self, 3}, {"AddRef", x2_com_AddRef, 1}, {"Release", x2_com_Release, 1},
            {"GetRepeats", G_Zero, 2}, {"GetSegment", M_NotImpl, 2}, {"GetStartTime", G_Zero, 2}, {"GetSeek", G_Zero, 2},
            {"GetStartPoint", G_Zero, 2}, {"SetTrackConfig", M_Ok, 6}, {"GetObjectInPath", M_NotImpl, 8},
        };
        vt_state = x2_com_vtable("IDirectMusicSegmentState8", m, sizeof m / sizeof *m);
    }
    X2ComObj *o = calloc(1, sizeof *o);
    o->immortal = true;
    return x2_com_wrap(o, vt_state, "IDirectMusicSegmentState8");
}

static float path_gain = 1.f, master_gain = 1.f;
static void update_gain(void) {
    pthread_mutex_lock(&q_lock);
    perf_gain = path_gain * master_gain;
    pthread_mutex_unlock(&q_lock);
}
static float db100(s32 v) { return v <= -9600 ? 0.f : powf(10.f, (float)v / 2000.f); }
/* (volume in 1/100 dB, duration) */
static void A_SetVolume(X2Cpu *c) {
    path_gain = db100((s32)ARG(1));
    update_gain();
    if (dmlog()) x2_log("dmusic: audio path volume %d", (s32)ARG(1));
    RET(S_OK);
}
static void A_GetObjectInPath(X2Cpu *c) {
    if (dmlog()) x2_log("dmusic: AudioPath::GetObjectInPath stage %x (none)", ARG(2));
    if (ARG(7)) WR32(ARG(7), 0);
    RET(0x80004002u);
}
static u32 new_path(void) {
    if (!vt_path) {
        static const X2Method m[] = {
            {"QueryInterface", x2_com_QueryInterface_self, 3}, {"AddRef", x2_com_AddRef, 1}, {"Release", x2_com_Release, 1},
            {"GetObjectInPath", A_GetObjectInPath, 8}, {"Activate", M_Ok, 2}, {"SetVolume", A_SetVolume, 3},
            {"ConvertPChannel", M_NotImpl, 3},
        };
        vt_path = x2_com_vtable("IDirectMusicAudioPath8", m, sizeof m / sizeof *m);
    }
    X2ComObj *o = calloc(1, sizeof *o);
    o->immortal = true;
    return x2_com_wrap(o, vt_path, "IDirectMusicAudioPath8");
}

static void play(Seg *s) {
    load_synth();
    pthread_mutex_lock(&q_lock);
    channels_reset();
    sq.song = s && s->song && s->song->n ? s->song : NULL;
    sq.repeats = s ? s->repeats : 0;
    sq.loop_start = s ? s->loop_start : 0;
    sq.loop_end = s ? s->loop_end : 0;
    sq.playing = sq.song != NULL;
    if (sq.song) seek(0);
    pthread_mutex_unlock(&q_lock);
    if (dmlog()) x2_log("dmusic: play %u events, length %u, repeats %u, loop %u-%u", sq.song ? sq.song->n : 0,
                        sq.song ? sq.song->length : 0, sq.repeats, sq.loop_start, sq.loop_end);
}
static void stop(void) {
    pthread_mutex_lock(&q_lock);
    sq.playing = false;
    if (synth) tsf_note_off_all(synth);
    pthread_mutex_unlock(&q_lock);
}

/* IDirectMusicPerformance8 */
static void F_Init(X2Cpu *c) { /* (ppDirectMusic, pDirectSound, hWnd) */
    if (ARG(1) && !RD32(ARG(1))) WR32(ARG(1), x2_dmusic_create());
    load_synth();
    RET(S_OK);
}
static void F_InitAudio(X2Cpu *c) { /* (ppDirectMusic, ppDirectSound, hWnd, pathType, pchannels, flags, params) */
    if (ARG(1) && !RD32(ARG(1))) WR32(ARG(1), x2_dmusic_create());
    if (ARG(2) && !RD32(ARG(2))) {
        extern u32 x2_dsound_create(void);
        WR32(ARG(2), x2_dsound_create());
    }
    load_synth();
    if (dmlog()) x2_log("dmusic: InitAudio path type %u, %u pchannels", ARG(4), ARG(5));
    RET(S_OK);
}
/* PlaySegment(seg, flags, i64 start, ppState) */
static void F_PlaySegment(X2Cpu *c) {
    if (ARG(2) & 0x80) { if (dmlog()) x2_log("dmusic: secondary segment ignored"); }
    else play((Seg *)x2_com_get(ARG(1)));
    if (ARG(5)) WR32(ARG(5), new_state());
    RET(S_OK);
}
/* PlaySegmentEx(source, name, transition, flags, i64 start, ppState, from, audiopath) */
static void F_PlaySegmentEx(X2Cpu *c) {
    if (ARG(4) & 0x80) { if (dmlog()) x2_log("dmusic: secondary segment ignored"); }
    else play((Seg *)x2_com_get(ARG(1)));
    if (ARG(7)) WR32(ARG(7), new_state());
    RET(S_OK);
}
static void F_Stop(X2Cpu *c) { stop(); RET(S_OK); }
static void F_IsPlaying(X2Cpu *c) {
    pthread_mutex_lock(&q_lock);
    bool on = sq.playing && (!ARG(1) || ((Seg *)x2_com_get(ARG(1)) && ((Seg *)x2_com_get(ARG(1)))->song == sq.song));
    pthread_mutex_unlock(&q_lock);
    RET(on ? S_OK : S_FALSE);
}
static void F_GetTime(X2Cpu *c) {
    if (ARG(1)) WR64(ARG(1), (u64)ref_now());
    if (ARG(2)) WR32(ARG(2), (u32)sq.mt);
    RET(S_OK);
}
static void F_RefTime(X2Cpu *c) { if (ARG(1)) WR64(ARG(1), (u64)ref_now()); RET(S_OK); }
/* GetGlobalParam / SetGlobalParam (guid, data, size): master volume (long, 1/100 dB), tempo factor */
static void F_SetGlobalParam(X2Cpu *c) {
    if (ARG(1) && ARG(2) && RD32(ARG(1)) == 0xd2ac28b1u && ARG(3) >= 4) {
        master_gain = db100((s32)RD32(ARG(2)));
        update_gain();
        if (dmlog()) x2_log("dmusic: master volume %d", (s32)RD32(ARG(2)));
    }
    RET(S_OK);
}
static void F_GetGlobalParam(X2Cpu *c) {
    if (ARG(2) && ARG(3)) memset(X2P(ARG(2)), 0, ARG(3));
    RET(S_OK);
}
static void F_CreateStandardAudioPath(X2Cpu *c) { if (ARG(4)) WR32(ARG(4), new_path()); RET(S_OK); }
static void F_CreateAudioPath(X2Cpu *c) { if (ARG(3)) WR32(ARG(3), new_path()); RET(S_OK); }
static void F_GetDefaultAudioPath(X2Cpu *c) { if (ARG(1)) WR32(ARG(1), new_path()); RET(S_OK); }
static void F_CloseDown(X2Cpu *c) { stop(); RET(S_OK); }
static void F_Stub(X2Cpu *c) {
    if (dmlog()) x2_log("dmusic: Performance stub called");
    RET(E_NOTIMPL);
}
static u32 vt_perf;
u32 x2_dmusic_performance(void) {
    if (!vt_perf) {
        static const X2Method m[] = {
            {"QueryInterface", x2_com_QueryInterface_self, 3}, {"AddRef", x2_com_AddRef, 1}, {"Release", x2_com_Release, 1},
            {"Init", F_Init, 4},
            {"PlaySegment", F_PlaySegment, 6},
            {"Stop", F_Stop, 5},
            {"GetSegmentState", F_Stub, 3},
            {"SetPrepareTime", M_Ok, 2}, {"GetPrepareTime", G_Zero, 2},
            {"SetBumperLength", M_Ok, 2}, {"GetBumperLength", G_Zero, 2},
            {"SendPMsg", M_Ok, 2},
            {"MusicToReferenceTime", F_Stub, 3}, {"ReferenceToMusicTime", F_Stub, 4},
            {"IsPlaying", F_IsPlaying, 3},
            {"GetTime", F_GetTime, 3},
            {"AllocPMsg", F_Stub, 3}, {"FreePMsg", M_Ok, 2},
            {"GetGraph", F_Stub, 2}, {"SetGraph", M_Ok, 2},
            {"SetNotificationHandle", M_Ok, 4}, {"GetNotificationPMsg", F_IsPlaying /* S_FALSE when idle */, 2},
            {"AddNotificationType", M_Ok, 2}, {"RemoveNotificationType", M_Ok, 2},
            {"AddPort", M_Ok, 2}, {"RemovePort", M_Ok, 2},
            {"AssignPChannelBlock", M_Ok, 4}, {"AssignPChannel", M_Ok, 5}, {"PChannelInfo", F_Stub, 5},
            {"DownloadInstrument", F_Stub, 9},
            {"Invalidate", M_Ok, 3},
            {"GetParam", F_Stub, 7}, {"SetParam", M_Ok, 6},
            {"GetGlobalParam", F_GetGlobalParam, 4}, {"SetGlobalParam", F_SetGlobalParam, 4},
            {"GetLatencyTime", F_RefTime, 2}, {"GetQueueTime", F_RefTime, 2},
            {"AdjustTime", M_Ok, 3},
            {"CloseDown", F_CloseDown, 1},
            {"GetResolvedTime", F_Stub, 5},
            {"MIDIToMusic", F_Stub, 6}, {"MusicToMIDI", F_Stub, 6},
            {"TimeToRhythm", F_Stub, 7}, {"RhythmToTime", F_Stub, 7},
            /* IDirectMusicPerformance8 */
            {"InitAudio", F_InitAudio, 8},
            {"PlaySegmentEx", F_PlaySegmentEx, 10},
            {"StopEx", F_Stop, 5},
            {"ClonePMsg", F_Stub, 3},
            {"CreateAudioPath", F_CreateAudioPath, 4},
            {"CreateStandardAudioPath", F_CreateStandardAudioPath, 5},
            {"SetDefaultAudioPath", M_Ok, 2},
            {"GetDefaultAudioPath", F_GetDefaultAudioPath, 2},
            {"GetParamEx", F_Stub, 8},
        };
        vt_perf = x2_com_vtable("IDirectMusicPerformance8", m, sizeof m / sizeof *m);
    }
    X2ComObj *o = calloc(1, sizeof *o);
    o->immortal = true;
    if (dmlog()) x2_log("dmusic: performance created");
    return x2_com_wrap(o, vt_perf, "IDirectMusicPerformance8");
}

/* ---- IDirectMusicLoader8 ---- */
static char search_dir[1024];
static Song *load_song(const char *guest_path) {
    char g[1100], hp[1200];
    if (search_dir[0] && !(guest_path[0] && guest_path[1] == ':') && guest_path[0] != '\\' && guest_path[0] != '/')
        snprintf(g, sizeof g, "%s\\%s", search_dir, guest_path);
    else snprintf(g, sizeof g, "%s", guest_path);
    extern void x2_host_path(const char *g, char *out, size_t n);
    x2_host_path(g, hp, sizeof hp);
    FILE *f = fopen(hp, "rb");
    if (!f) {
        x2_log("dmusic: cannot open %s (%s)", g, hp);
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    u8 *d = n > 0 ? malloc((size_t)n) : NULL;
    Song *s = NULL;
    if (d && fread(d, 1, (size_t)n, f) == (size_t)n) s = parse_smf(d, (u32)n);
    fclose(f);
    free(d);
    if (dmlog()) x2_log("dmusic: loaded %s: %u events, length %u", hp, s ? s->n : 0, s ? s->length : 0);
    return s;
}
/* GetObject(DMUS_OBJECTDESC*, riid, ppv) */
static void L_GetObject(X2Cpu *c) {
    u32 d = ARG(1), pp = ARG(3);
    if (!d || !pp) { RET(0x80004003u); return; }
    u32 valid = RD32(d + 4);
    Song *s = NULL;
    if (valid & 0x400) { /* DMUS_OBJ_MEMORY */
        u32 len = RD32(d + 832), mem = RD32(d + 840);
        if (mem && len) s = parse_smf(X2P(mem), len);
        if (dmlog()) x2_log("dmusic: loaded from memory: %u bytes", len);
    } else if (valid & 0x30) { /* DMUS_OBJ_FILENAME / FULLPATH */
        char name[600];
        x2_wstr_utf8(GWSTR(d + 312), name, sizeof name);
        s = load_song(name);
    } else if (dmlog()) x2_log("dmusic: GetObject by %x not supported", valid);
    if (!s) { WR32(pp, 0); RET(0x88781181u); return; } /* DMUS_E_LOADER_FAILEDOPEN */
    WR32(pp, new_seg(s));
    RET(S_OK);
}
/* LoadObjectFromFile(clsid, iid, path, ppv) */
static void L_LoadObjectFromFile(X2Cpu *c) {
    char name[600];
    x2_wstr_utf8(GWSTR(ARG(3)), name, sizeof name);
    Song *s = ARG(4) ? load_song(name) : NULL;
    if (!s) { if (ARG(4)) WR32(ARG(4), 0); RET(0x88781181u); return; }
    WR32(ARG(4), new_seg(s));
    RET(S_OK);
}
/* SetSearchDirectory(guidClass, path, clear) */
static void L_SetSearchDirectory(X2Cpu *c) {
    if (ARG(2)) x2_wstr_utf8(GWSTR(ARG(2)), search_dir, sizeof search_dir);
    if (dmlog()) x2_log("dmusic: search directory %s", search_dir);
    RET(S_OK);
}
static u32 vt_loader;
u32 x2_dmusic_loader(void) {
    if (!vt_loader) {
        static const X2Method m[] = {
            {"QueryInterface", x2_com_QueryInterface_self, 3}, {"AddRef", x2_com_AddRef, 1}, {"Release", x2_com_Release, 1},
            {"GetObject", L_GetObject, 4}, {"SetObject", M_Ok, 2}, {"SetSearchDirectory", L_SetSearchDirectory, 4},
            {"ScanDirectory", M_Ok, 4}, {"CacheObject", M_Ok, 2}, {"ReleaseObject", M_Ok, 2}, {"ClearCache", M_Ok, 2},
            {"EnableCache", M_Ok, 3}, {"EnumObject", F_Stub, 4},
            /* IDirectMusicLoader8 */
            {"CollectGarbage", M_Ok, 1}, {"ReleaseObjectByUnknown", M_Ok, 2}, {"LoadObjectFromFile", L_LoadObjectFromFile, 5},
        };
        vt_loader = x2_com_vtable("IDirectMusicLoader8", m, sizeof m / sizeof *m);
    }
    X2ComObj *o = calloc(1, sizeof *o);
    o->immortal = true;
    return x2_com_wrap(o, vt_loader, "IDirectMusicLoader8");
}
