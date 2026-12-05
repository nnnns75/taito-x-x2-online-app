/* XACT 3 (xactengine3_*.dll, created through CoCreateInstance): Persona 4 Arena's sound.
 *
 * The game hands over three kinds of data in guest memory: the global settings (.xgs:
 * categories and their volumes), sound banks (.xsb: cues -> sounds -> tracks -> wave events)
 * and in-memory wave banks (.xwb: the waves, here MS ADPCM or PCM). A cue plays by walking its
 * sound's tracks: each wave event becomes a voice, mixed into the DirectSound output
 * (x2_xact_mix, called by x2_dsound_mix). The binary layouts follow FAudio's FACT
 * (zlib licence), which reads XACT content the same way.
 *
 * Supported: simple and complex cues, sound and wave variations (ordered or weighted random),
 * play-wave events with loops, delays, volume and pitch variation, track and sound volume,
 * categories (volume, pause, stop). Not yet: RPC curves, DSP, transitions, volume / pitch
 * events, notifications (logged once), streaming wave banks. */
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
/* the three Win32 calls the streaming bank needs (windows.h would redefine com.h's HRESULTs) */
__declspec(dllimport) void *__stdcall CreateFileMappingW(void *, void *, unsigned long, unsigned long, unsigned long, const unsigned short *);
__declspec(dllimport) void *__stdcall MapViewOfFile(void *, unsigned long, unsigned long, unsigned long, unsigned long long);
__declspec(dllimport) int __stdcall CloseHandle(void *);
#define PAGE_READONLY 0x02
#define FILE_MAP_READ 0x04
#else
#include <sys/mman.h>
#endif
#include <sys/stat.h>

#include "../com.h"
#include "xact.h"

#define S_OK 0u
#define E_FAIL 0x80004005u
#define E_NOTIMPL 0x80004001u
#define XACTENGINE_E_INVALIDARG 0x8AC70002u
#define XACTINDEX_INVALID 0xFFFFu
#define XACT_CUESTATE_PREPARED 0x4u
#define XACT_CUESTATE_PLAYING 0x8u
#define XACT_CUESTATE_STOPPED 0x20u
#define XACT_CUESTATE_PAUSED 0x40u
#define LOOP_INFINITE 255

static pthread_mutex_t xa_lock = PTHREAD_MUTEX_INITIALIZER;

/* variation picks: a small xorshift generator (no need for a good one) */
static u32 xrand(void) {
    static u32 s = 0x9E3779B9u;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

static u16 rd16(const u8 *p) { return (u16)(p[0] | p[1] << 8); }
static u32 rd32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static float rdf(const u8 *p) {
    float f;
    memcpy(&f, p, 4);
    return f;
}
static float arg_float(u32 v) {
    float f;
    memcpy(&f, &v, 4);
    return f;
}
/* XACT's volume byte -> hundredths of a dB (the authoring tool's curve, as FAudio found it) */
static float volbyte(u8 b) { return (float)(3969.0 * log10(b / 28240.0) + 8715.0); }
static float amp(float centibels) { return powf(10.f, centibels / 2000.f); }

/* ---- engine settings: categories ------------------------------------------------ */
#define MAX_CATS 64
#define MAX_VARS 128
static struct {
    u16 ncats, nvars;
    char cat_name[MAX_CATS][64], var_name[MAX_VARS][64];
    u16 cat_parent[MAX_CATS];
    float cat_base[MAX_CATS], cat_user[MAX_CATS];
    bool cat_paused[MAX_CATS];
    float var[MAX_VARS];
} eng;

static float cat_gain(u16 cat) {
    float g = 1.f;
    for (int depth = 0; cat < eng.ncats && depth < 8; depth++) {
        g *= eng.cat_base[cat] * eng.cat_user[cat];
        cat = eng.cat_parent[cat];
    }
    return g;
}
static bool cat_paused(u16 cat) {
    for (int depth = 0; cat < eng.ncats && depth < 8; depth++) {
        if (eng.cat_paused[cat]) return true;
        cat = eng.cat_parent[cat];
    }
    return false;
}
static bool cat_within(u16 cat, u16 root) {
    for (int depth = 0; cat < eng.ncats && depth < 8; depth++) {
        if (cat == root) return true;
        cat = eng.cat_parent[cat];
    }
    return false;
}

static void parse_settings(const u8 *s, u32 n) {
    if (n < 77 || memcmp(s, "XGSF", 4)) {
        x2_log("xact: no global settings (%u bytes)", n);
        return;
    }
    u16 ncats = rd16(s + 19), nvars = rd16(s + 21);
    u32 cat_off = rd32(s + 33), var_off = rd32(s + 37), cat_names = rd32(s + 45), var_names = rd32(s + 53);
    eng.ncats = ncats < MAX_CATS ? ncats : MAX_CATS;
    eng.nvars = nvars < MAX_VARS ? nvars : MAX_VARS;
    for (u16 i = 0; i < eng.ncats; i++) {
        const u8 *c = s + cat_off + i * 10u;
        eng.cat_parent[i] = rd16(c + 6);
        eng.cat_base[i] = amp(volbyte(c[8]));
        eng.cat_user[i] = 1.f;
        snprintf(eng.cat_name[i], 64, "%s", (const char *)s + rd32(s + cat_names + i * 6u));
    }
    for (u16 i = 0; i < eng.nvars; i++) {
        eng.var[i] = rdf(s + var_off + i * 13u + 1);
        snprintf(eng.var_name[i], 64, "%s", (const char *)s + rd32(s + var_names + i * 6u));
    }
    x2_log("xact: %u categories, %u variables", eng.ncats, eng.nvars);
}

/* ---- wave banks ------------------------------------------------------------------- */
typedef struct {
    u32 data, len;           /* guest address and size of the encoded wave */
    const u8 *host;          /* or, for a streaming bank, its bytes in the host's mapping of the file */
    u8 tag, ch, bits16;      /* 0 PCM, 1 XMA, 2 ADPCM, 3 xWMA */
    u32 rate, block;         /* ADPCM block bytes */
    u32 loop_start, loop_len; /* in samples */
    s16 *pcm;                /* decoded, interleaved */
    u32 frames;
    bool decoded;
} Wave;

typedef struct WaveBank {
    X2ComObj com;
    char name[65];
    u32 n;
    Wave *w;
    struct WaveBank *next;
} WaveBank;
static WaveBank *wavebanks;

static const int adpcm_c1[7] = {256, 512, 0, 192, 240, 460, 392}, adpcm_c2[7] = {0, -256, 0, 64, 0, -208, -232};
static const int adpcm_adapt[16] = {230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230};
static s16 clamp16(int v) { return (s16)(v < -32768 ? -32768 : v > 32767 ? 32767 : v); }

/* MS ADPCM: per block and channel a predictor, a delta and two seed samples, then nibbles */
static void decode_adpcm(Wave *w) {
    const u8 *p = w->host ? w->host : X2P(w->data);
    u32 ch = w->ch, block = w->block, per_block = (block / ch - 7) * 2 + 2, nblocks = w->len / block;
    w->pcm = malloc((size_t)nblocks * per_block * ch * sizeof(s16) + 4);
    s16 *out = w->pcm;
    for (u32 b = 0; b < nblocks; b++, p += block) {
        int pred[2], delta[2], s1[2], s2[2];
        const u8 *q = p;
        for (u32 c = 0; c < ch; c++) pred[c] = q[c] < 7 ? q[c] : 0;
        q += ch;
        for (u32 c = 0; c < ch; c++, q += 2) delta[c] = (s16)rd16(q);
        for (u32 c = 0; c < ch; c++, q += 2) s1[c] = (s16)rd16(q);
        for (u32 c = 0; c < ch; c++, q += 2) s2[c] = (s16)rd16(q);
        for (u32 c = 0; c < ch; c++) *out++ = (s16)s2[c];
        for (u32 c = 0; c < ch; c++) *out++ = (s16)s1[c];
        for (u32 i = 0; i < (per_block - 2) * ch; i++) {
            u32 c = i % ch;
            int nib = i & 1 ? q[i / 2] & 15 : q[i / 2] >> 4;
            int sn = nib & 8 ? nib - 16 : nib;
            int v = clamp16((s1[c] * adpcm_c1[pred[c]] + s2[c] * adpcm_c2[pred[c]]) / 256 + sn * delta[c]);
            s2[c] = s1[c];
            s1[c] = v;
            delta[c] = adpcm_adapt[nib] * delta[c] / 256;
            if (delta[c] < 16) delta[c] = 16;
            *out++ = (s16)v;
        }
    }
    w->frames = nblocks * per_block;
}
static bool wave_ready(Wave *w) {
    if (w->decoded) return w->pcm != NULL;
    w->decoded = true;
    if (w->tag == 2 && w->ch >= 1 && w->ch <= 2 && w->block > 7 * w->ch) {
        decode_adpcm(w);
    } else if (w->tag == 0 && w->ch >= 1 && w->ch <= 2) {
        u32 bytes = w->bits16 ? 2 : 1;
        w->frames = w->len / (bytes * w->ch);
        w->pcm = malloc((size_t)w->frames * w->ch * sizeof(s16) + 4);
        const u8 *p = w->host ? w->host : X2P(w->data);
        for (u32 i = 0; i < w->frames * w->ch; i++)
            w->pcm[i] = w->bits16 ? (s16)rd16(p + 2 * i) : (s16)((p[i] - 128) << 8);
    } else {
        static bool once;
        if (!once) x2_log("xact: wave format %u (%u channels) not supported", w->tag, w->ch);
        once = true;
    }
    return w->pcm != NULL;
}

static void wavebank_destroy(X2ComObj *o) {
    WaveBank *wb = (WaveBank *)o;
    for (u32 i = 0; i < wb->n; i++) free(wb->w[i].pcm);
    free(wb->w);
    free(wb);
}

static WaveBank *find_wavebank(const char *name) {
    for (WaveBank *b = wavebanks; b; b = b->next)
        if (!strcmp(b->name, name)) return b;
    return NULL;
}

/* ---- sound banks ----------------------------------------------------------------- */
typedef struct SoundBank {
    X2ComObj com;
    u32 base, size;
    u16 nsimple, ncues, version;
    u8 nwb;
    char wbname[16][65];
    u32 simple_off, complex_off, name_idx_off;
    s32 name_off;
    u16 *order; /* ordered variation position per cue */
    struct SoundBank *next;
} SoundBank;
static SoundBank *soundbanks;

/* ---- cues and voices -------------------------------------------------------------- */
typedef struct Cue {
    X2ComObj com; /* guest object when the game holds the cue; com.guest 0 for fire-and-forget */
    SoundBank *sb;
    u16 index, category;
    bool started, paused, done, owned;
    bool stop_sent; /* XACTNOTIFICATIONTYPE_CUESTOP handled for this cue */
    float volume;
    struct Cue *next;
} Cue;
static Cue *cues;
#define NOTIFY_CUESTOP 3u
#define NOTIFY_PERSIST 0x01u
typedef struct { u8 type, flags; u32 sb, cue, ctx; u16 cue_index; } NotifyReg;
static NotifyReg regs[256];
static u32 nregs;

typedef struct Voice {
    Cue *cue;
    Wave *w;
    double pos, step;    /* source frames, per output frame at 48 kHz */
    double delay;        /* seconds until it starts */
    int loops;           /* LOOP_INFINITE or the loops left */
    float gain;
    struct Voice *next;
} Voice;
static Voice *voices;

static u32 pick_weighted(const u8 *entries, u32 count, u32 stride, u32 wmin_at) {
    u32 total = 0;
    for (u32 i = 0; i < count; i++) total += (u32)(entries[i * stride + wmin_at + 1] - entries[i * stride + wmin_at]) + 1;
    u32 r = total ? xrand() % total : 0;
    for (u32 i = 0; i < count; i++) {
        u32 wgt = (u32)(entries[i * stride + wmin_at + 1] - entries[i * stride + wmin_at]) + 1;
        if (r < wgt) return i;
        r -= wgt;
    }
    return 0;
}

static Wave *bank_wave(SoundBank *sb, u8 wbi, u16 index) {
    if (wbi >= sb->nwb) return NULL;
    WaveBank *wb = find_wavebank(sb->wbname[wbi]);
    if (!wb) {
        static bool once;
        if (!once) x2_log("xact: wave bank %s not loaded", sb->wbname[wbi]);
        once = true;
        return NULL;
    }
    return index < wb->n ? &wb->w[index] : NULL;
}

static void add_voice(Cue *cue, Wave *w, float centibels, float cents, double delay, int loops) {
    if (!w || !wave_ready(w)) return;
    Voice *v = calloc(1, sizeof *v);
    v->cue = cue;
    v->w = w;
    v->step = (double)w->rate / 48000.0 * pow(2.0, cents / 1200.0);
    v->delay = delay;
    v->loops = loops;
    v->gain = amp(centibels);
    v->next = voices;
    voices = v;
}

static float rand_between(float a, float b) { return a + (b - a) * (float)(xrand() & 0xFFFFFF) / (float)0xFFFFFF; }

/* a track's events: play-wave events become voices; the rest is logged once */
static void play_track(Cue *cue, const u8 *sb, const u8 *t, float centibels, float cents) {
    u8 n = *t++;
    for (u8 e = 0; e < n; e++) {
        u32 info = rd32(t);
        u32 type = info & 31, stamp = (info >> 5) & 0xFFFF;
        t += 7; /* info, random offset, separator */
        double delay = stamp / 1000.0;
        float vol = 0.f, pitch = 0.f;
        Wave *w = NULL;
        int loops = 0;
        switch (type) {
            case 0: t += 1; break; /* stop */
            case 1:                /* play wave: flags, wave, bank, loops, position, angle */
                w = bank_wave(cue->sb, t[3], rd16(t + 1));
                loops = t[4];
                t += 9;
                break;
            case 3:
            case 6: { /* track variation (6: with an effect variation first) */
                loops = t[1];
                t += 7;
                if (type == 6) {
                    pitch = rand_between((float)(s16)rd16(t), (float)(s16)rd16(t + 2));
                    vol = rand_between(volbyte(t[4]), volbyte(t[5]));
                    t += cue->sb->version > 43 ? 24 : 7;
                }
                u32 vinfo = rd32(t), count = vinfo & 0xFFFF;
                t += 8;
                u32 i = count ? pick_weighted(t, count, 5, 3) : 0;
                if (count) w = bank_wave(cue->sb, t[i * 5 + 2], rd16(t + i * 5));
                t += count * 5;
                break;
            }
            case 4: /* effect variation */
                w = bank_wave(cue->sb, t[3], rd16(t + 1));
                loops = t[4];
                t += 9;
                pitch = rand_between((float)(s16)rd16(t), (float)(s16)rd16(t + 2));
                vol = rand_between(volbyte(t[4]), volbyte(t[5]));
                t += cue->sb->version > 43 ? 24 : 7;
                break;
            case 7:
            case 8:
            case 16:
            case 17: { /* pitch / volume, single or repeating */
                u8 settings = *t++;
                if (settings & 1)
                    t += 14;
                else
                    t += 1 + 8 + 5 + (type >= 16 ? 4 : 0);
                static bool once;
                if (!once) x2_log("xact: pitch / volume events not supported (ignored)");
                once = true;
                break;
            }
            case 9: t += 4; break;
            case 18: t += 8; break;
            default:
                x2_log("xact: unknown event type %u: rest of the track skipped", type);
                return;
        }
        (void)sb;
        if (w) add_voice(cue, w, centibels + vol, cents + pitch, delay, loops);
    }
}

/* a sound at its offset in the bank: its tracks (or its one wave) as voices */
static void play_sound(Cue *cue, u32 code) {
    const u8 *sb = X2P(cue->sb->base), *s = sb + code;
    u8 flags = s[0];
    cue->category = rd16(s + 1);
    float vol = volbyte(s[3]), pitch = (float)(s16)rd16(s + 4);
    const u8 *p = s + 9;
    u8 ntracks = 1;
    if (flags & 1) {
        ntracks = *p++;
    } else {
        Wave *w = bank_wave(cue->sb, p[2], rd16(p));
        p += 3;
        add_voice(cue, w, vol, pitch, 0, 0);
    }
    if (flags & 0x0e) {
        static bool once;
        if (!once) x2_log("xact: RPC curves not supported (ignored)");
        once = true;
        p += rd16(p);
    }
    if (flags & 0x10) {
        p += 2;
        p += 1 + *p * 4u;
    }
    if (!(flags & 1)) return;
    for (u8 i = 0; i < ntracks; i++) {
        const u8 *tr = p + i * (cue->sb->version > 43 ? 9u : 5u);
        play_track(cue, sb, sb + rd32(tr + 1), vol + volbyte(tr[0]), pitch);
    }
}

static void cue_start(Cue *cue) {
    SoundBank *sb = cue->sb;
    const u8 *b = X2P(sb->base);
    cue->started = true;
    if (cue->index < sb->nsimple) {
        play_sound(cue, rd32(b + sb->simple_off + cue->index * 5u + 1));
        return;
    }
    const u8 *c = b + sb->complex_off + (cue->index - sb->nsimple) * 15u;
    u32 code = rd32(c + 1);
    if (c[0] & 4) { /* a single sound */
        play_sound(cue, code);
        return;
    }
    const u8 *v = b + code; /* a variation table */
    u32 info = rd32(v), count = info & 0xFFFF, vtype = (info >> 16) & 7, ttype = (info >> 19) & 7;
    const u8 *e = v + 8;
    if (!count) return;
    u32 i = vtype == 0 ? sb->order[cue->index]++ % count : 0;
    switch (ttype) {
        case 0: /* waves: track, bank, weights */
            if (vtype) i = pick_weighted(e, count, 5, 3);
            add_voice(cue, bank_wave(sb, e[i * 5 + 2], rd16(e + i * 5)), 0, 0, 0, 0);
            break;
        case 1: /* sounds: code, weights */
            if (vtype) i = pick_weighted(e, count, 6, 4);
            play_sound(cue, rd32(e + i * 6));
            break;
        case 3: { /* interactive: the entry whose range holds its variable (0 if unknown) */
            u16 var = rd16(v + 6);
            float x = var < eng.nvars ? eng.var[var] : 0.f;
            u32 pick = 0;
            for (u32 k = 0; k < count; k++)
                if (x >= rdf(e + k * 16 + 4) && x <= rdf(e + k * 16 + 8)) pick = k;
            play_sound(cue, rd32(e + pick * 16));
            break;
        }
        case 4: /* compact waves */
            i = vtype ? xrand() % count : i;
            add_voice(cue, bank_wave(sb, e[i * 3 + 2], rd16(e + i * 3)), 0, 0, 0, 0);
            break;
        default: x2_log("xact: variation table type %u not supported", ttype);
    }
}

static void cue_stop_voices(Cue *cue) {
    for (Voice **pv = &voices; *pv;) {
        Voice *v = *pv;
        if (v->cue == cue) {
            *pv = v->next;
            free(v);
        } else {
            pv = &v->next;
        }
    }
}
static bool cue_playing(Cue *cue) {
    for (Voice *v = voices; v; v = v->next)
        if (v->cue == cue) return true;
    return false;
}
static void cue_unlink(Cue *cue) {
    for (Cue **pc = &cues; *pc; pc = &(*pc)->next)
        if (*pc == cue) {
            *pc = cue->next;
            break;
        }
}
/* fire-and-forget cues that have finished (game thread, under xa_lock) */
static void sweep(void) {
    for (Cue **pc = &cues; *pc;) {
        Cue *c = *pc;
        if (!c->owned && c->started && !cue_playing(c)) {
            *pc = c->next;
            free(c);
        } else {
            pc = &c->next;
        }
    }
}

/* ---- the mixer -------------------------------------------------------------------- */
void x2_xact_mix(float *out, u32 frames, u32 rate) {
    pthread_mutex_lock(&xa_lock);
    for (Voice **pv = &voices; *pv;) {
        Voice *v = *pv;
        Wave *w = v->w;
        bool paused = (v->cue && v->cue->paused) || (v->cue && cat_paused(v->cue->category));
        float g = v->gain * (v->cue ? v->cue->volume * cat_gain(v->cue->category) : 1.f);
        double step = v->step * 48000.0 / rate;
        u32 end = w->frames, lstart = 0;
        if (v->loops && w->loop_len && w->loop_start + w->loop_len <= w->frames) {
            lstart = w->loop_start;
            end = w->loop_start + w->loop_len;
        }
        bool finished = false;
        for (u32 f = 0; f < frames && !paused; f++) {
            if (v->delay > 0) {
                v->delay -= 1.0 / rate;
                continue;
            }
            u32 i = (u32)v->pos;
            if (i + 1 >= end) {
                if (v->loops) {
                    if (v->loops != LOOP_INFINITE) v->loops--;
                    v->pos = lstart + (v->pos - (end - 1));
                    if (!v->loops) end = w->frames;
                    i = (u32)v->pos;
                } else {
                    finished = true;
                    break;
                }
            }
            float t = (float)(v->pos - i);
            const s16 *a = w->pcm + (size_t)i * w->ch, *b = a + w->ch;
            float l = (a[0] + (b[0] - a[0]) * t) / 32768.f;
            float r = w->ch == 2 ? (a[1] + (b[1] - a[1]) * t) / 32768.f : l;
            out[2 * f] += l * g;
            out[2 * f + 1] += r * g;
            v->pos += step;
        }
        if (finished) {
            *pv = v->next;
            free(v);
        } else {
            pv = &v->next;
        }
    }
    pthread_mutex_unlock(&xa_lock);
}

/* XACTINDEX arguments are 16-bit: the caller may leave garbage in the slot's upper half
   (Ikaruga keeps its bank number there: cue 0x0200001d = cue 29), so only the low word counts */
#define IDX(n) ((u32)(u16)ARG(n))

/* ---- IXACT3Cue ---------------------------------------------------------------------- */
#define M(name, fn, n) {#name, fn, n}
#define U(name, n) {#name, NULL, n}
static u32 vt_engine, vt_sb, vt_wb, vt_cue;

static void C_Play(X2Cpu *c) {
    Cue *cue = COM_THIS(Cue);
    if (!cue) { x2_log("xact: fail %s line %d", "E_FAIL", __LINE__); RET(E_FAIL); return; }
    pthread_mutex_lock(&xa_lock);
    if (!cue->started) cue_start(cue);
    pthread_mutex_unlock(&xa_lock);
    RET(S_OK);
}
static void C_Stop(X2Cpu *c) {
    Cue *cue = COM_THIS(Cue);
    if (!cue) { x2_log("xact: fail %s line %d", "E_FAIL", __LINE__); RET(E_FAIL); return; }
    pthread_mutex_lock(&xa_lock);
    cue_stop_voices(cue);
    cue->started = cue->done = true;
    pthread_mutex_unlock(&xa_lock);
    RET(S_OK);
}
static void C_GetState(X2Cpu *c) {
    Cue *cue = COM_THIS(Cue);
    if (!cue || !ARG(1)) { x2_log("xact: fail %s line %d", "E_FAIL", __LINE__); RET(E_FAIL); return; }
    pthread_mutex_lock(&xa_lock);
    u32 st = !cue->started ? XACT_CUESTATE_PREPARED
           : cue_playing(cue) ? (cue->paused ? XACT_CUESTATE_PAUSED : XACT_CUESTATE_PLAYING)
                              : XACT_CUESTATE_STOPPED;
    pthread_mutex_unlock(&xa_lock);
    WR32(ARG(1), st);
    RET(S_OK);
}
static void C_Destroy(X2Cpu *c) {
    u32 g = ARG(0);
    if (!x2_com_get(g)) { x2_log("xact: fail %s line %d", "E_FAIL", __LINE__); RET(E_FAIL); return; }
    while (x2_com_release(g)) {}
    RET(S_OK);
}
static void cue_destroy(X2ComObj *o) {
    Cue *cue = (Cue *)o;
    pthread_mutex_lock(&xa_lock);
    cue_stop_voices(cue);
    cue_unlink(cue);
    for (u32 i = 0; i < nregs;) /* its registrations go with it (the guest address is reused) */
        if (cue->com.guest && regs[i].cue == cue->com.guest) regs[i] = regs[--nregs];
        else i++;
    pthread_mutex_unlock(&xa_lock);
    free(cue);
}
static void C_Pause(X2Cpu *c) {
    Cue *cue = COM_THIS(Cue);
    if (cue) cue->paused = ARG(1) != 0;
    RET(S_OK);
}
static void cue_props(SoundBank *sb, u32 i, u32 p);
/* (&props): XACT_CUE_INSTANCE_PROPERTIES, allocated for the game (CoTaskMemFree): allocation
   attributes, the cue's properties at 4, then the active variation (16 bytes) and its sound
   (category, priority, pitch, volume, tracks), zero but for the category */
static void C_GetProperties(X2Cpu *c) {
    Cue *cue = COM_THIS(Cue);
    if (!cue || !ARG(1)) { x2_log("xact: fail %s line %d", "E_FAIL", __LINE__); RET(E_FAIL); return; }
    u32 p = x2_heap_alloc(0, 320, true);
    cue_props(cue->sb, cue->index, p + 4);
    WR16(p + 4 + 268 + 16, cue->category);
    WR32(ARG(1), p);
    RET(S_OK);
}
static void C_GetVariableIndex(X2Cpu *c) { RET(XACTINDEX_INVALID); }
static void C_Ok(X2Cpu *c) { RET(S_OK); }

/* ---- IXACT3SoundBank ------------------------------------------------------------- */
static void SB_GetCueIndex(X2Cpu *c) {
    SoundBank *sb = COM_THIS(SoundBank);
    const char *name = GSTR(ARG(1));
    if (!sb || sb->name_off == -1) { RET(XACTINDEX_INVALID); return; }
    const u8 *b = X2P(sb->base);
    for (u16 i = 0; i < sb->ncues; i++)
        if (!strcmp((const char *)b + rd32(b + sb->name_idx_off + i * 6u), name)) {
            RET(i);
            return;
        }
    RET(XACTINDEX_INVALID);
}
static void SB_GetNumCues(X2Cpu *c) {
    SoundBank *sb = COM_THIS(SoundBank);
    if (ARG(1)) WR16(ARG(1), sb ? sb->ncues : 0);
    RET(sb ? S_OK : E_FAIL);
}
static void SB_GetCueProperties(X2Cpu *c) {
    SoundBank *sb = COM_THIS(SoundBank);
    if (!sb || IDX(1) >= sb->ncues || !ARG(2)) { x2_log("xact: fail %s line %d", "XACTENGINE_E_INVALIDARG", __LINE__); RET(XACTENGINE_E_INVALIDARG); return; }
    cue_props(sb, IDX(1), ARG(2));
    RET(S_OK);
}
/* XACT_CUE_PROPERTIES: name[255], BOOL interactive at 256, variable 260, variations 262,
   max instances 264, current instances 265 (268 bytes) */
static void cue_props(SoundBank *sb, u32 i, u32 p) {
    const u8 *b = X2P(sb->base);
    memset(X2P(p), 0, 268);
    if (sb->name_off != -1) snprintf((char *)X2P(p), 0xFF, "%s", (const char *)b + rd32(b + sb->name_idx_off + i * 6u));
    u16 variations = 1, var = XACTINDEX_INVALID;
    u8 limit = 0xFF;
    bool interactive = false;
    if (i >= sb->nsimple) {
        const u8 *cx = b + sb->complex_off + (i - sb->nsimple) * 15u;
        limit = cx[9];
        if (!(cx[0] & 4)) {
            const u8 *v = b + rd32(cx + 1);
            variations = rd16(v);
            interactive = ((rd32(v) >> 19) & 7) == 3;
            if (interactive) var = rd16(v + 6);
        }
    }
    u8 current = 0;
    pthread_mutex_lock(&xa_lock);
    for (Cue *cue = cues; cue; cue = cue->next)
        if (cue->sb == sb && cue->index == i && cue_playing(cue)) current++;
    pthread_mutex_unlock(&xa_lock);
    WR32(p + 256, interactive);
    WR16(p + 260, var);
    WR16(p + 262, variations);
    WR8(p + 264, limit);
    WR8(p + 265, current);
}
static Cue *new_cue(SoundBank *sb, u16 index, bool owned) {
    Cue *cue = calloc(1, sizeof *cue);
    cue->sb = sb;
    cue->index = index;
    cue->volume = 1.f;
    cue->owned = owned;
    cue->next = cues;
    cues = cue;
    if (owned) {
        cue->com.destroy = cue_destroy;
        x2_com_wrap(&cue->com, vt_cue, "IXACT3Cue");
    }
    return cue;
}
/* (this, index, flags, time offset, &cue) */
static void SB_Prepare(X2Cpu *c) {
    SoundBank *sb = COM_THIS(SoundBank);
    if (!sb || IDX(1) >= sb->ncues || !ARG(4)) { x2_log("xact: fail %s line %d", "XACTENGINE_E_INVALIDARG", __LINE__); RET(XACTENGINE_E_INVALIDARG); return; }
    pthread_mutex_lock(&xa_lock);
    sweep();
    Cue *cue = new_cue(sb, (u16)ARG(1), true);
    pthread_mutex_unlock(&xa_lock);
    WR32(ARG(4), cue->com.guest);
    RET(S_OK);
}
static void SB_Play(X2Cpu *c) {
    SoundBank *sb = COM_THIS(SoundBank);
    if (!sb || IDX(1) >= sb->ncues) { x2_log("xact: fail %s line %d", "XACTENGINE_E_INVALIDARG", __LINE__); RET(XACTENGINE_E_INVALIDARG); return; }
    pthread_mutex_lock(&xa_lock);
    sweep();
    Cue *cue = new_cue(sb, (u16)ARG(1), ARG(4) != 0);
    cue_start(cue);
    pthread_mutex_unlock(&xa_lock);
    if (ARG(4)) WR32(ARG(4), cue->com.guest);
    RET(S_OK);
}
static void SB_Stop(X2Cpu *c) {
    SoundBank *sb = COM_THIS(SoundBank);
    pthread_mutex_lock(&xa_lock);
    for (Cue *cue = cues; cue; cue = cue->next)
        if (cue->sb == sb && cue->index == IDX(1)) {
            cue_stop_voices(cue);
            cue->started = cue->done = true;
        }
    pthread_mutex_unlock(&xa_lock);
    RET(S_OK);
}
static void soundbank_destroy(X2ComObj *o) {
    SoundBank *sb = (SoundBank *)o;
    pthread_mutex_lock(&xa_lock);
    for (Cue *cue = cues; cue; cue = cue->next)
        if (cue->sb == sb) cue_stop_voices(cue);
    for (Cue **pc = &cues; *pc;) { /* its fire-and-forget cues go; the game destroys its own */
        Cue *cue = *pc;
        if (cue->sb == sb && !cue->owned) {
            *pc = cue->next;
            free(cue);
        } else {
            pc = &cue->next;
        }
    }
    for (SoundBank **ps = &soundbanks; *ps; ps = &(*ps)->next)
        if (*ps == sb) {
            *ps = sb->next;
            break;
        }
    pthread_mutex_unlock(&xa_lock);
    free(sb->order);
    free(sb);
}
static void SB_Destroy(X2Cpu *c) {
    u32 g = ARG(0);
    if (!x2_com_get(g)) { x2_log("xact: fail %s line %d", "E_FAIL", __LINE__); RET(E_FAIL); return; }
    while (x2_com_release(g)) {}
    RET(S_OK);
}
static void SB_GetState(X2Cpu *c) {
    if (ARG(1)) WR32(ARG(1), 0); /* not in use, prepared */
    RET(S_OK);
}

/* ---- IXACT3WaveBank --------------------------------------------------------------- */
static void wavebank_unlink(X2ComObj *o) {
    pthread_mutex_lock(&xa_lock);
    for (Voice **pv = &voices; *pv;) { /* voices playing its waves stop */
        Voice *v = *pv;
        WaveBank *wb = (WaveBank *)o;
        if (v->w >= wb->w && v->w < wb->w + wb->n) {
            *pv = v->next;
            free(v);
        } else {
            pv = &v->next;
        }
    }
    for (WaveBank **pw = &wavebanks; *pw; pw = &(*pw)->next)
        if (&(*pw)->com == o) {
            *pw = (*pw)->next;
            break;
        }
    pthread_mutex_unlock(&xa_lock);
    wavebank_destroy(o);
}
static void WB_Destroy(X2Cpu *c) {
    u32 g = ARG(0);
    if (!x2_com_get(g)) { x2_log("xact: fail %s line %d", "E_FAIL", __LINE__); RET(E_FAIL); return; }
    while (x2_com_release(g)) {}
    RET(S_OK);
}
static void WB_GetNumWaves(X2Cpu *c) {
    WaveBank *wb = COM_THIS(WaveBank);
    if (ARG(1)) WR16(ARG(1), wb ? (u16)wb->n : 0);
    RET(wb ? S_OK : E_FAIL);
}
static void WB_GetState(X2Cpu *c) {
    if (ARG(1)) WR32(ARG(1), 0x2); /* XACT_WAVEBANKSTATE_PREPARED */
    RET(S_OK);
}

/* ---- IXACT3Engine ------------------------------------------------------------------ */
static u32 notify_cb;
static void E_GetRendererCount(X2Cpu *c) {
    if (ARG(1)) WR16(ARG(1), 1);
    RET(S_OK);
}
static void E_GetRendererDetails(X2Cpu *c) { /* (index, XACT_RENDERER_DETAILS: two 255-char ids, BOOL default) */
    if (ARG(2)) {
        memset(X2P(ARG(2)), 0, 0xFF * 2 * 2 + 4);
        WR32(ARG(2) + 0xFF * 2 * 2, 1);
    }
    RET(S_OK);
}
static void E_GetFinalMixFormat(X2Cpu *c) { /* WAVEFORMATEXTENSIBLE: 48 kHz stereo float */
    u32 p = ARG(1);
    if (!p) { x2_log("xact: fail %s line %d", "E_FAIL", __LINE__); RET(E_FAIL); return; }
    static const u8 fmt[40] = {0xFE, 0xFF, 2, 0, 0x80, 0xBB, 0, 0, 0, 0xDC, 5, 0, 8, 0, 32, 0, 22, 0, 32, 0, 3, 0, 0, 0,
                               3, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71};
    memcpy(X2P(p), fmt, sizeof fmt);
    RET(S_OK);
}
/* XACT_RUNTIME_PARAMETERS: look-ahead, settings buffer and size, ..., notification callback at 28 */
static void E_Initialize(X2Cpu *c) {
    u32 p = ARG(1);
    if (p) {
        u32 buf = RD32(p + 4), size = RD32(p + 8);
        if (buf && size) parse_settings(X2P(buf), size);
        notify_cb = RD32(p + 28);
    }
    x2_log("xact: engine initialized%s", notify_cb ? " (with a notification callback)" : "");
    RET(S_OK);
}
/* ---- notifications ------------------------------------------------------------------
 * Only XACTNOTIFICATIONTYPE_CUESTOP (3) for now: Akai Katana Shin stops a cue and waits,
 * holding a lock its main thread needs, until the callback has seen the cue stop. Delivered
 * from DoWork on the game's thread, as XACT does. XACT_NOTIFICATION_DESCRIPTION is packed:
 * type u8 @0, flags u8 @1, sound bank @2, wave bank @6, cue @10, wave @14, cue index u16 @18,
 * wave index @20, context @22. */
typedef struct { u32 ctx, sb, cue; u16 index; } NotifyOut;

static bool reg_matches(const NotifyReg *r, const Cue *cue) {
    if (r->type != NOTIFY_CUESTOP) return false;
    if (r->cue) return cue->com.guest && r->cue == cue->com.guest;
    if (r->sb && (!cue->sb || r->sb != cue->sb->com.guest)) return false;
    return r->cue_index == 0xFFFFu || r->cue_index == cue->index;
}
/* cues that stopped since the last call, matched against the registrations (under xa_lock) */
static u32 collect_stops(NotifyOut *out, u32 max) {
    u32 n = 0;
    for (Cue *cue = cues; cue; cue = cue->next) {
        if (cue->stop_sent || !cue->started || cue_playing(cue)) continue;
        cue->stop_sent = true;
        for (u32 i = 0; i < nregs;) {
            if (!reg_matches(&regs[i], cue)) { i++; continue; }
            if (n < max) out[n++] = (NotifyOut){regs[i].ctx, cue->sb ? cue->sb->com.guest : 0, cue->com.guest, cue->index};
            if (regs[i].cue && !(regs[i].flags & NOTIFY_PERSIST)) regs[i] = regs[--nregs]; /* one-shot */
            else i++;
        }
    }
    return n;
}
static void deliver(X2Cpu *c, const NotifyOut *o, u32 n) {
    static u32 buf; /* XACT_NOTIFICATION, packed: type @0, timestamp @1, context @5, cue index @9,
                       sound bank @11, cue @15 */
    if (!notify_cb || !n) return;
    if (!buf) buf = x2_heap_alloc(0, 64, true);
    for (u32 i = 0; i < n; i++) {
        u8 *b = X2P(buf);
        memset(b, 0, 32);
        b[0] = NOTIFY_CUESTOP;
        u32 ts = (u32)(x2_time_ns() / 1000000ull), v;
        memcpy(b + 1, &ts, 4);
        memcpy(b + 5, &o[i].ctx, 4);
        memcpy(b + 9, &o[i].index, 2);
        v = o[i].sb; memcpy(b + 11, &v, 4);
        v = o[i].cue; memcpy(b + 15, &v, 4);
        if (getenv("X2_XACTLOG")) x2_log("xact: CUESTOP cue %08x index %u ctx %08x", o[i].cue, o[i].index, o[i].ctx);
        x2_guest_call(c, notify_cb, 1, buf);
    }
}
static void E_DoWork(X2Cpu *c) {
    NotifyOut out[64];
    pthread_mutex_lock(&xa_lock);
    u32 n = collect_stops(out, 64);
    sweep();
    pthread_mutex_unlock(&xa_lock);
    deliver(c, out, n);
    RET(S_OK);
}
/* (buffer, size, flags, alloc attributes, &bank) */
static void E_CreateSoundBank(X2Cpu *c) {
    u32 buf = ARG(1), size = ARG(2);
    const u8 *b = X2P(buf);
    if (size < 138 || memcmp(b, "SDBK", 4) || !ARG(5)) { x2_log("xact: fail %s line %d", "XACTENGINE_E_INVALIDARG", __LINE__); RET(XACTENGINE_E_INVALIDARG); return; }
    SoundBank *sb = calloc(1, sizeof *sb);
    sb->base = buf;
    sb->size = size;
    sb->version = rd16(b + 4);
    sb->nsimple = rd16(b + 19);
    sb->ncues = (u16)(sb->nsimple + rd16(b + 21));
    sb->nwb = b[27] < 16 ? b[27] : 16;
    sb->simple_off = rd32(b + 34);
    sb->complex_off = rd32(b + 38);
    sb->name_off = (s32)rd32(b + 42);
    sb->name_idx_off = rd32(b + 66);
    u32 wbnames = rd32(b + 58);
    for (u8 i = 0; i < sb->nwb; i++) snprintf(sb->wbname[i], 65, "%.64s", (const char *)b + wbnames + i * 64u);
    sb->order = calloc(sb->ncues ? sb->ncues : 1, sizeof *sb->order);
    sb->com.destroy = soundbank_destroy;
    x2_com_wrap(&sb->com, vt_sb, "IXACT3SoundBank");
    pthread_mutex_lock(&xa_lock);
    sb->next = soundbanks;
    soundbanks = sb;
    pthread_mutex_unlock(&xa_lock);
    X2_TRACE("xact: sound bank %.64s: %u cues, wave banks %s", (const char *)b + 74, sb->ncues, sb->wbname[0]);
    WR32(ARG(5), sb->com.guest);
    RET(S_OK);
}
/* (buffer, size, flags, alloc attributes, &bank) */
/* a wave bank's header and entries at b (guest address buf, or 0 for a host mapping) */
static void wavebank_parse(X2Cpu *c, const u8 *b, u32 buf, u32 size, u32 out) {
    if (size < 52 || memcmp(b, "WBND", 4) || !out) { x2_log("xact: fail %s line %d", "XACTENGINE_E_INVALIDARG", __LINE__); RET(XACTENGINE_E_INVALIDARG); return; }
    u32 info = rd32(b + 12), data = rd32(b + 44);
    const u8 *d = b + info;
    u32 flags = rd32(d), n = rd32(d + 4), elem = rd32(d + 72), meta = rd32(b + 20);
    if (flags & 0x00020000u) { /* compact entries */
        x2_log("xact: compact wave bank %.64s not supported", (const char *)d + 8);
        x2_log("xact: E_NOTIMPL line %d", __LINE__); RET(E_NOTIMPL);
        return;
    }
    WaveBank *wb = calloc(1, sizeof *wb);
    snprintf(wb->name, sizeof wb->name, "%.64s", (const char *)d + 8);
    wb->n = n;
    wb->w = calloc(n ? n : 1, sizeof *wb->w);
    for (u32 i = 0; i < n; i++) {
        const u8 *e = b + meta + i * elem;
        u32 fmt = rd32(e + 4);
        Wave *w = &wb->w[i];
        w->tag = fmt & 3;
        w->ch = (fmt >> 2) & 7;
        w->rate = (fmt >> 5) & 0x3FFFF;
        w->bits16 = (fmt >> 31) & 1;
        w->block = ((fmt >> 23) & 0xFF) + 22;
        w->block *= w->ch ? w->ch : 1;
        if (buf) w->data = buf + data + rd32(e + 8);
        else w->host = b + data + rd32(e + 8);
        w->len = rd32(e + 12);
        if (elem >= 24) {
            w->loop_start = rd32(e + 16);
            w->loop_len = rd32(e + 20);
        }
    }
    wb->com.destroy = wavebank_unlink;
    x2_com_wrap(&wb->com, vt_wb, "IXACT3WaveBank");
    pthread_mutex_lock(&xa_lock);
    wb->next = wavebanks;
    wavebanks = wb;
    pthread_mutex_unlock(&xa_lock);
    X2_TRACE("xact: wave bank %s: %u waves", wb->name, n);
    WR32(out, wb->com.guest);
    RET(S_OK);
}
static void E_CreateInMemoryWaveBank(X2Cpu *c) { wavebank_parse(c, X2P(ARG(1)), ARG(1), ARG(2), ARG(5)); }
/* CreateStreamingWaveBank(params {file, offset, flags, packetSize}, out): the whole file mapped
   read-only on the host (Aquapazza's music: 160 MB, too big to copy into guest memory); the
   waves are then played as from an in-memory bank */
int x2_handle_fd(u32 h);
static void E_CreateStreamingWaveBank(X2Cpu *c) {
    u32 prm = ARG(1);
    int fd = x2_handle_fd(RD32(prm));
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || st.st_size <= (off_t)RD32(prm + 4)) { x2_log("xact: fail %s line %d", "XACTENGINE_E_INVALIDARG", __LINE__); RET(XACTENGINE_E_INVALIDARG); return; }
#ifdef _WIN32
    void *fm = CreateFileMappingW((void *)_get_osfhandle(fd), NULL, PAGE_READONLY, 0, 0, NULL);
    u8 *map = fm ? MapViewOfFile(fm, FILE_MAP_READ, 0, 0, 0) : NULL;
    if (fm) CloseHandle(fm); /* the view keeps the mapping */
    if (!map) { x2_log("xact: fail %s line %d", "E_OUTOFMEMORY", __LINE__); RET(E_OUTOFMEMORY); return; }
#else
    u8 *map = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (map == MAP_FAILED) { x2_log("xact: fail %s line %d", "E_OUTOFMEMORY", __LINE__); RET(E_OUTOFMEMORY); return; }
#endif
    u32 off = RD32(prm + 4);
    wavebank_parse(c, map + off, 0, (u32)(st.st_size - off), ARG(2));
    x2_log("xact: streaming wave bank (%lld bytes) mapped: played from memory", (long long)st.st_size);
}
static void E_RegisterNotification(X2Cpu *c) {
    u32 d = ARG(1);
    if (!d) { RET(XACTENGINE_E_INVALIDARG); return; }
    NotifyReg r = {RD8(d), RD8(d + 1), RD32(d + 2), RD32(d + 10), RD32(d + 22), RD16(d + 18)};
    if (getenv("X2_XACTLOG")) x2_log("xact: RegisterNotification type %u flags %x sb %08x cue %08x index %04x ctx %08x", r.type, r.flags, r.sb, r.cue, r.cue_index, r.ctx);
    if (r.type != NOTIFY_CUESTOP) {
        static bool once;
        if (!once) x2_log("xact: notification type %u requested (not delivered)", r.type);
        once = true;
        RET(S_OK);
        return;
    }
    pthread_mutex_lock(&xa_lock);
    if (nregs < 256) regs[nregs++] = r;
    for (Cue *cue = cues; cue; cue = cue->next) /* an already stopped cue still notifies */
        if (reg_matches(&r, cue)) cue->stop_sent = false;
    pthread_mutex_unlock(&xa_lock);
    RET(S_OK);
}
static void E_UnRegisterNotification(X2Cpu *c) {
    u32 d = ARG(1);
    if (d) {
        u8 type = RD8(d);
        u32 cue = RD32(d + 10), sb = RD32(d + 2);
        u16 idx = RD16(d + 18);
        pthread_mutex_lock(&xa_lock);
        for (u32 i = 0; i < nregs;)
            if (regs[i].type == type && regs[i].cue == cue && regs[i].sb == sb && regs[i].cue_index == idx) regs[i] = regs[--nregs];
            else i++;
        pthread_mutex_unlock(&xa_lock);
    }
    RET(S_OK);
}
static void E_GetCategory(X2Cpu *c) {
    const char *name = GSTR(ARG(1));
    for (u16 i = 0; i < eng.ncats; i++)
        if (!strcmp(eng.cat_name[i], name)) {
            RET(i);
            return;
        }
    RET(XACTINDEX_INVALID);
}
static void E_Stop(X2Cpu *c) { /* (category, flags) */
    u16 cat = (u16)ARG(1);
    pthread_mutex_lock(&xa_lock);
    for (Cue *cue = cues; cue; cue = cue->next)
        if (cat_within(cue->category, cat)) {
            cue_stop_voices(cue);
            cue->started = cue->done = true;
        }
    pthread_mutex_unlock(&xa_lock);
    RET(S_OK);
}
static void E_SetVolume(X2Cpu *c) { /* (category, float volume) */
    u16 cat = (u16)ARG(1);
    if (cat < eng.ncats) eng.cat_user[cat] = arg_float(ARG(2));
    RET(S_OK);
}
static void E_Pause(X2Cpu *c) {
    u16 cat = (u16)ARG(1);
    if (cat < eng.ncats) eng.cat_paused[cat] = ARG(2) != 0;
    RET(S_OK);
}
static void E_GetGlobalVariableIndex(X2Cpu *c) {
    const char *name = GSTR(ARG(1));
    for (u16 i = 0; i < eng.nvars; i++)
        if (!strcmp(eng.var_name[i], name)) {
            RET(i);
            return;
        }
    RET(XACTINDEX_INVALID);
}
static void E_SetGlobalVariable(X2Cpu *c) {
    if (IDX(1) < eng.nvars) eng.var[IDX(1)] = arg_float(ARG(2));
    RET(S_OK);
}
static void E_GetGlobalVariable(X2Cpu *c) {
    float v = IDX(1) < eng.nvars ? eng.var[IDX(1)] : 0.f;
    if (ARG(2)) memcpy(X2P(ARG(2)), &v, 4);
    RET(S_OK);
}
static void E_ShutDown(X2Cpu *c) {
    pthread_mutex_lock(&xa_lock);
    while (voices) {
        Voice *v = voices;
        voices = v->next;
        free(v);
    }
    pthread_mutex_unlock(&xa_lock);
    RET(S_OK);
}

u32 x2_xact_create(void) {
    if (!vt_engine) {
        static const X2Method e[] = {
            M(QueryInterface, x2_com_QueryInterface_self, 3), M(AddRef, x2_com_AddRef, 1),
            M(Release, x2_com_Release, 1), M(GetRendererCount, E_GetRendererCount, 2),
            M(GetRendererDetails, E_GetRendererDetails, 3), M(GetFinalMixFormat, E_GetFinalMixFormat, 2),
            M(Initialize, E_Initialize, 2), M(ShutDown, E_ShutDown, 1), M(DoWork, E_DoWork, 1),
            M(CreateSoundBank, E_CreateSoundBank, 6), M(CreateInMemoryWaveBank, E_CreateInMemoryWaveBank, 6),
            M(CreateStreamingWaveBank, E_CreateStreamingWaveBank, 3), U(PrepareWave, 7), U(PrepareInMemoryWave, 8),
            U(PrepareStreamingWave, 7), M(RegisterNotification, E_RegisterNotification, 2),
            M(UnRegisterNotification, E_UnRegisterNotification, 2), M(GetCategory, E_GetCategory, 2),
            M(Stop, E_Stop, 3), M(SetVolume, E_SetVolume, 3), M(Pause, E_Pause, 3),
            M(GetGlobalVariableIndex, E_GetGlobalVariableIndex, 2), M(SetGlobalVariable, E_SetGlobalVariable, 3),
            M(GetGlobalVariable, E_GetGlobalVariable, 3),
        };
        vt_engine = x2_com_vtable("IXACT3Engine", e, sizeof e / sizeof *e);
        static const X2Method sb[] = {
            M(GetCueIndex, SB_GetCueIndex, 2), M(GetNumCues, SB_GetNumCues, 2), M(GetCueProperties, SB_GetCueProperties, 3),
            M(Prepare, SB_Prepare, 5), M(Play, SB_Play, 5), M(Stop, SB_Stop, 3), M(Destroy, SB_Destroy, 1),
            M(GetState, SB_GetState, 2),
        };
        vt_sb = x2_com_vtable("IXACT3SoundBank", sb, sizeof sb / sizeof *sb);
        static const X2Method wb[] = {
            M(Destroy, WB_Destroy, 1), M(GetNumWaves, WB_GetNumWaves, 2), U(GetWaveIndex, 2),
            U(GetWaveProperties, 3), U(Prepare, 6), U(Play, 6), U(Stop, 3), M(GetState, WB_GetState, 2),
        };
        vt_wb = x2_com_vtable("IXACT3WaveBank", wb, sizeof wb / sizeof *wb);
        static const X2Method cu[] = {
            M(Play, C_Play, 1), M(Stop, C_Stop, 2), M(GetState, C_GetState, 2), M(Destroy, C_Destroy, 1),
            M(SetMatrixCoefficients, C_Ok, 4), M(GetVariableIndex, C_GetVariableIndex, 2),
            M(SetVariable, C_Ok, 3), U(GetVariable, 3), M(Pause, C_Pause, 2), M(GetProperties, C_GetProperties, 2),
            M(SetOutputVoices, C_Ok, 2), M(SetOutputVoiceMatrix, C_Ok, 5),
        };
        vt_cue = x2_com_vtable("IXACT3Cue", cu, sizeof cu / sizeof *cu);
    }
    X2ComObj *o = calloc(1, sizeof *o);
    o->immortal = true;
    return x2_com_wrap(o, vt_engine, "IXACT3Engine");
}
