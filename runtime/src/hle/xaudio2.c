/* XAudio2 2.7 (CoCreateInstance(CLSID_XAudio2)): Hyper Street Fighter II's sound.
 *
 * The engine renders 10 ms passes (480 frames at 48 kHz, as XAudio2's quantum) on a guest thread of
 * its own, paced by the clock, into a stereo ring that the audio backend pulls through
 * x2_dsound_mix. On that thread it calls the game's callbacks as XAudio2 does: the engine's
 * OnProcessingPassStart / End, and for each source voice OnVoiceProcessingPassStart (bytes it
 * wants), OnBufferStart, OnBufferEnd, OnLoopEnd, OnStreamEnd, OnVoiceProcessingPassEnd.
 *
 * Voices are not COM objects but use the same guest vtables (x2_com_vtable). Source voices read
 * PCM (8 / 16 / 24 / 32 bits), IEEE float and MS ADPCM (decoded at submission) with linear
 * resampling; their volume, channel volumes and output matrix (to stereo), and those of the
 * submix voices they send to and of the mastering voice, give the gains. Effects, filters and
 * operation sets are accepted and ignored (changes apply at once). */
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "../com.h"

#define RATE 48000u
#define PASS 480u           /* frames per processing pass (10 ms) */
#define RING 16384u         /* stereo frames */
#define AHEAD (4u * PASS)   /* rendered ahead of the backend */
#define MAXBUF 64u          /* XAUDIO2_MAX_QUEUED_BUFFERS */
#define END_OF_STREAM 0x40u /* XAUDIO2_END_OF_STREAM */
#define LOOP_INFINITE 255u

static float argf(u32 v) {
    float f;
    memcpy(&f, &v, 4);
    return f;
}

typedef struct {
    u32 flags, bytes, data, play_begin, play_len, loop_begin, loop_len, loop_count, ctx;
    s16 *pcm;    /* decoded MS ADPCM, or NULL: read the guest data */
    u32 frames;  /* frames in the buffer */
    u32 loops;   /* loops left */
    bool started;
} XBuf;

enum { V_SOURCE, V_SUBMIX, V_MASTER };
typedef struct XVoice {
    X2ComObj com;
    int kind;
    u32 flags, channels, rate; /* input */
    /* format of a source voice */
    u16 tag, bits, block, spb; /* spb: ADPCM samples per block */
    s16 coef[7][2];
    u32 callback;
    float volume, chvol[8], matrix[8][2]; /* matrix: input channel -> left / right */
    bool matrix_set;
    float ratio;
    u32 send; /* guest voice it sends to (0: the mastering voice) */
    bool running;
    XBuf q[MAXBUF];
    u32 nq;
    double pos; /* frame position in q[0] */
    u64 played;
    struct XVoice *next;
} XVoice;

typedef struct {
    X2ComObj com;
    u32 callbacks[8];
    u32 ncallbacks;
    bool started;
} Engine;

static pthread_mutex_t xa_lock = PTHREAD_MUTEX_INITIALIZER;
static XVoice *voices;
static XVoice *master;
static Engine *engine;
static float ring[RING * 2];
static u64 ring_w, ring_r; /* frames written / read */
static bool thread_started;
static bool logged;

/* ---- events gathered under the lock, called after it --------------------------- */
typedef struct {
    u32 fn_slot, cb, arg;
    int nargs;
} Ev;
static Ev evs[1024];
static u32 nev;
static void ev(u32 cb, u32 slot, int nargs, u32 arg) {
    if (cb && nev < sizeof evs / sizeof *evs) evs[nev++] = (Ev){slot, cb, arg, nargs};
}
/* IXAudio2VoiceCallback slots */
enum { CB_PASS_START, CB_PASS_END, CB_STREAM_END, CB_BUFFER_START, CB_BUFFER_END, CB_LOOP_END, CB_ERROR };

/* ---- decoding ----------------------------------------------------------------------- */
static const int adpcm_adapt[16] = {230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230};
static s16 clamp16(int v) { return (s16)(v < -32768 ? -32768 : v > 32767 ? 32767 : v); }
static void decode_adpcm(XVoice *v, XBuf *b) {
    u32 ch = v->channels ? v->channels : 1, blk = v->block, spb = v->spb;
    if (!blk || !spb || ch > 2) return;
    u32 nblk = b->bytes / blk;
    b->frames = nblk * spb;
    b->pcm = calloc((size_t)b->frames * ch + 1, sizeof(s16));
    const u8 *src = X2P(b->data);
    for (u32 k = 0; k < nblk; k++) {
        const u8 *p = src + (size_t)k * blk;
        int pred[2], delta[2], s1[2], s2[2];
        for (u32 c = 0; c < ch; c++) pred[c] = p[c] < 7 ? p[c] : 0;
        p += ch;
        for (u32 c = 0; c < ch; c++, p += 2) delta[c] = (s16)(p[0] | p[1] << 8);
        for (u32 c = 0; c < ch; c++, p += 2) s1[c] = (s16)(p[0] | p[1] << 8);
        for (u32 c = 0; c < ch; c++, p += 2) s2[c] = (s16)(p[0] | p[1] << 8);
        s16 *o = b->pcm + (size_t)k * spb * ch;
        for (u32 c = 0; c < ch; c++) o[c] = (s16)s2[c], o[ch + c] = (s16)s1[c];
        u32 n = 2 * ch;
        for (u32 i = 0; i < (spb - 2) * ch; i++) {
            u32 c = i % ch;
            int nib = (i & 1) ? (p[i / 2] & 15) : (p[i / 2] >> 4);
            int sn = nib & 8 ? nib - 16 : nib;
            int val = clamp16((s1[c] * v->coef[pred[c]][0] + s2[c] * v->coef[pred[c]][1]) / 256 + sn * delta[c]);
            s2[c] = s1[c];
            s1[c] = val;
            delta[c] = adpcm_adapt[nib] * delta[c] / 256;
            if (delta[c] < 16) delta[c] = 16;
            o[n++] = (s16)val;
        }
    }
}
/* one sample of channel c at frame f of buffer b */
static float sample(XVoice *v, XBuf *b, u32 f, u32 c) {
    if (b->pcm) return b->pcm[(size_t)f * v->channels + c] / 32768.f;
    u32 bps = v->bits / 8;
    const u8 *p = X2P(b->data + (f * v->channels + c) * bps);
    if (v->tag == 3) {
        float x;
        memcpy(&x, p, 4);
        return x;
    }
    switch (v->bits) {
        case 8: return (p[0] - 128) / 128.f;
        case 16: return (s16)(p[0] | p[1] << 8) / 32768.f;
        case 24: return (float)((s32)((u32)p[0] << 8 | (u32)p[1] << 16 | (u32)p[2] << 24) >> 8) / 8388608.f;
        case 32: return (float)(s32)(p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24) / 2147483648.f;
    }
    return 0;
}

/* ---- gains: a voice's input channel c to the final left / right ------------------- */
static XVoice *find_voice(u32 guest) {
    for (XVoice *v = voices; v; v = v->next)
        if (v->com.guest == guest) return v;
    return NULL;
}
static void default_matrix(XVoice *v, u32 out_ch) {
    for (u32 c = 0; c < 8; c++) v->matrix[c][0] = v->matrix[c][1] = 0;
    if (v->channels == 1) v->matrix[0][0] = v->matrix[0][1] = out_ch == 1 ? 1.f : 0.7071f * 1.41421f;
    else {
        v->matrix[0][0] = 1, v->matrix[1][1] = 1;
        /* 5.1 and others folded to stereo */
        if (v->channels >= 4) v->matrix[2][0] = v->matrix[2][1] = 0.7071f;
        if (v->channels >= 6) v->matrix[4][0] = v->matrix[5][1] = 0.7071f;
    }
}
static void gains(XVoice *v, float out[8][2]) {
    for (u32 c = 0; c < 8; c++) {
        out[c][0] = v->matrix[c][0] * v->volume * v->chvol[c];
        out[c][1] = v->matrix[c][1] * v->volume * v->chvol[c];
    }
    /* through a submix voice (its own gains per input channel, then its path onward) */
    XVoice *d = v->send ? find_voice(v->send) : NULL;
    if (d && d->kind == V_SUBMIX && d != v) {
        float g[8][2];
        gains(d, g);
        for (u32 c = 0; c < 8; c++) {
            float l = out[c][0], r = out[c][1];
            if (d->channels == 1) {
                float m = (l + r) * 0.5f;
                out[c][0] = m * g[0][0], out[c][1] = m * g[0][1];
            } else {
                out[c][0] = l * g[0][0] + r * g[1][0];
                out[c][1] = l * g[0][1] + r * g[1][1];
            }
        }
        return;
    }
    float m = master ? master->volume : 1.f;
    for (u32 c = 0; c < 8; c++) out[c][0] *= m, out[c][1] *= m;
}

/* ---- rendering ------------------------------------------------------------------- */
static void buffer_done(XVoice *v) {
    XBuf *b = &v->q[0];
    ev(v->callback, CB_BUFFER_END, 2, b->ctx);
    if (b->flags & END_OF_STREAM) ev(v->callback, CB_STREAM_END, 1, 0);
    free(b->pcm);
    memmove(&v->q[0], &v->q[1], (v->nq - 1) * sizeof(XBuf));
    v->nq--;
    v->pos = v->nq ? v->q[0].play_begin : 0;
}
static void render_voice(XVoice *v, float *out, u32 frames) {
    float g[8][2];
    gains(v, g);
    double step = (double)v->rate * (v->ratio > 0 ? v->ratio : 1.f) / RATE;
    for (u32 f = 0; f < frames && v->nq; f++) {
        XBuf *b = &v->q[0];
        if (!b->started) {
            b->started = true;
            ev(v->callback, CB_BUFFER_START, 2, b->ctx);
        }
        u32 end = b->play_len ? b->play_begin + b->play_len : b->frames;
        if (end > b->frames) end = b->frames;
        u32 lend = b->loop_len ? b->loop_begin + b->loop_len : end;
        if (lend > end) lend = end;
        u32 stop = b->loops ? lend : end;
        u32 i = (u32)v->pos;
        if (i >= stop) {
            if (b->loops) {
                if (b->loops != LOOP_INFINITE) b->loops--;
                ev(v->callback, CB_LOOP_END, 2, b->ctx);
                v->pos = b->loop_begin + (v->pos - stop);
                f--;
                continue;
            }
            buffer_done(v);
            f--;
            continue;
        }
        double fr = v->pos - i;
        u32 j = i + 1 < stop ? i + 1 : i;
        u32 nch = v->channels < 8 ? v->channels : 8;
        for (u32 c = 0; c < nch; c++) {
            float s = sample(v, b, i, c);
            if (fr > 0) s += (float)fr * (sample(v, b, j, c) - s);
            out[2 * f] += s * g[c][0];
            out[2 * f + 1] += s * g[c][1];
        }
        v->pos += step;
        v->played = v->played + 1;
    }
}
/* one pass: the callbacks before, the audio, the callbacks after; returns false when idle */
static void pass(X2Cpu *c) {
    static float out[PASS * 2];
    pthread_mutex_lock(&xa_lock);
    nev = 0;
    for (u32 i = 0; engine && i < engine->ncallbacks; i++) ev(engine->callbacks[i], 0, 1, 0);
    for (XVoice *v = voices; v; v = v->next)
        if (v->kind == V_SOURCE && v->running) {
            /* the bytes it would need for this pass, beyond what is queued */
            u32 queued = 0;
            for (u32 k = 0; k < v->nq; k++) queued += v->q[k].frames;
            u32 want = (u32)(PASS * (double)v->rate / RATE * (v->ratio > 0 ? v->ratio : 1) + 1);
            u32 need = queued > (u32)v->pos + want ? 0 : want * v->block;
            ev(v->callback, CB_PASS_START, 2, need);
        }
    Ev pre[1024];
    u32 npre = nev;
    memcpy(pre, evs, nev * sizeof *evs);
    nev = 0;
    pthread_mutex_unlock(&xa_lock);
    for (u32 i = 0; i < npre; i++) {
        u32 fn = RD32(RD32(pre[i].cb) + 4 * pre[i].fn_slot);
        if (pre[i].nargs == 1) x2_guest_call(c, fn, 1, pre[i].cb);
        else x2_guest_call(c, fn, 2, pre[i].cb, pre[i].arg);
    }

    pthread_mutex_lock(&xa_lock);
    nev = 0;
    memset(out, 0, sizeof out);
    for (XVoice *v = voices; v; v = v->next)
        if (v->kind == V_SOURCE && v->running) render_voice(v, out, PASS);
    for (u32 f = 0; f < PASS; f++) {
        u32 k = (u32)((ring_w + f) % RING);
        ring[2 * k] = out[2 * f], ring[2 * k + 1] = out[2 * f + 1];
    }
    ring_w += PASS;
    static FILE *dump;
    static bool dump_tried;
    if (!dump_tried) { dump_tried = true; if (getenv("X2_XA_DUMP")) dump = fopen(getenv("X2_XA_DUMP"), "wb"); }
    if (dump) fwrite(out, sizeof(float), PASS * 2, dump);
    if (ring_w - ring_r > RING - PASS) ring_r = ring_w - (RING - PASS); /* nobody pulls: drop */
    for (XVoice *v = voices; v; v = v->next)
        if (v->kind == V_SOURCE && v->running) ev(v->callback, CB_PASS_END, 1, 0);
    for (u32 i = 0; engine && i < engine->ncallbacks; i++) ev(engine->callbacks[i], 1, 1, 0);
    u32 n = nev;
    memcpy(pre, evs, n * sizeof *evs);
    nev = 0;
    pthread_mutex_unlock(&xa_lock);
    for (u32 i = 0; i < n; i++) {
        u32 fn = RD32(RD32(pre[i].cb) + 4 * pre[i].fn_slot);
        if (pre[i].nargs == 1) x2_guest_call(c, fn, 1, pre[i].cb);
        else x2_guest_call(c, fn, 2, pre[i].cb, pre[i].arg);
    }
}
static u32 n_submit, n_start, n_bytes;
static void diag(void) {
    static u32 k;
    if (!getenv("X2_AUDIOLOG") || ++k % 200) return;
    pthread_mutex_lock(&xa_lock);
    for (XVoice *v = voices; v; v = v->next)
        if (v->kind == V_SOURCE) {
            float pk = 0;
            if (v->nq && !v->q[0].pcm && v->bits == 16)
                for (u32 f = 0; f < v->q[0].frames; f++) { float x = sample(v, &v->q[0], f, 0); if (x < 0) x = -x; if (x > pk) pk = x; }
            float g[8][2];
            gains(v, g);
            float rp = 0;
            for (u32 i = 0; i < RING * 2; i++) { float x = ring[i] < 0 ? -ring[i] : ring[i]; if (x > rp) rp = x; }
            XVoice *d = find_voice(v->send);
            x2_log("xaudio2: gains %.2f %.2f %.2f %.2f, ring peak %.3f, send kind %d ch %u, master %#x", g[0][0], g[0][1], g[1][0], g[1][1], rp, d ? d->kind : -1, d ? d->channels : 0, master ? master->com.guest : 0);
            x2_log("xaudio2: voice %#x running %d queued %u pos %.0f vol %.2f send %#x cb %#x peak %.3f", v->com.guest, v->running, v->nq, v->pos, v->volume, v->send, v->callback, pk);
        }
    x2_log("xaudio2: %u submits (%u bytes), %u starts, master vol %.2f, ring %llu", n_submit, n_bytes, n_start, master ? master->volume : -1.f, (unsigned long long)ring_w);
    pthread_mutex_unlock(&xa_lock);
}
static void engine_thread(X2Cpu *c) {
    u64 t0 = x2_time_ns(), done = 0;
    for (;;) {
        bool on = engine && engine->started;
        u64 due = (x2_time_ns() - t0) * RATE / 1000000000ull + AHEAD;
        if (!on) {
            t0 = x2_time_ns(), done = 0;
            x2_ss_check("wait", NULL);
            usleep(5000);
            continue;
        }
        if (done + PASS <= due) {
            pass(c);
            diag();
            done += PASS;
            if (due > done + 20 * PASS) done = due; /* fell far behind: don't burst */
            continue;
        }
        x2_ss_check("wait", NULL);
        usleep(2000);
    }
}

/* the backend's pull (x2_dsound_mix) */
void x2_audiere_mix(float *out, u32 frames, u32 rate);
void x2_xaudio2_mix(float *out, u32 frames, u32 rate) {
    x2_audiere_mix(out, frames, rate); /* audiere streams (Chaos Code): same pull, also from the fix lib */
    extern void x2_dmusic_mix(float *out, u32 frames, u32 rate);
    x2_dmusic_mix(out, frames, rate); /* DirectMusic port (Chaos Breaker's MIDI) */
    /* headroom: Hyper Street Fighter II sends its mix at x8.89 (peaks up to x4 full scale) */
    static float gain = -1;
    /* 3rd Strike sends at full scale: no headroom needed */
    if (gain < 0) gain = getenv("X2_XA_GAIN") ? (float)atof(getenv("X2_XA_GAIN")) : x2_game && x2_game->id && !strcmp(x2_game->id, "sfiii3") ? 1.f : 0.5f;
    pthread_mutex_lock(&xa_lock);
    static u32 pulls;
    if (getenv("X2_AUDIOLOG") && (++pulls < 5 || pulls % 100 == 0)) x2_log("xaudio2: pull %u frames, ring r %llu w %llu", frames, (unsigned long long)ring_r, (unsigned long long)ring_w);
    for (u32 f = 0; f < frames && ring_r < ring_w; f++, ring_r++) {
        u32 k = (u32)(ring_r % RING);
        out[2 * f] += ring[2 * k] * gain;
        out[2 * f + 1] += ring[2 * k + 1] * gain;
    }
    pthread_mutex_unlock(&xa_lock);
}

/* ---- IXAudio2Voice --------------------------------------------------------------- */
#define VOICE XVoice *v = COM_THIS(XVoice)
static void V_GetVoiceDetails(X2Cpu *c) {
    VOICE;
    WR32(ARG(1), v->flags);
    WR32(ARG(1) + 4, v->channels);
    WR32(ARG(1) + 8, v->rate);
}
static void V_SetOutputVoices(X2Cpu *c) { /* XAUDIO2_VOICE_SENDS { count, XAUDIO2_SEND_DESCRIPTOR* {flags, voice} } */
    VOICE;
    pthread_mutex_lock(&xa_lock);
    v->send = ARG(1) && RD32(ARG(1)) ? RD32(RD32(ARG(1) + 4) + 4) : 0;
    if (!v->matrix_set) {
        XVoice *d = v->send ? find_voice(v->send) : master;
        default_matrix(v, d ? d->channels : 2);
    }
    pthread_mutex_unlock(&xa_lock);
    RET(S_OK);
}
static void V_Ok(X2Cpu *c) { RET(S_OK); }
static void V_GetEffectState(X2Cpu *c) {
    if (ARG(2)) WR32(ARG(2), 1);
}
static void V_GetFilterParameters(X2Cpu *c) { /* {Type, Frequency, OneOverQ} */
    if (ARG(1)) { WR32(ARG(1), 0); WR32(ARG(1) + 4, 0x3f800000u); WR32(ARG(1) + 8, 0x3f800000u); }
}
static void V_GetOutputFilterParameters(X2Cpu *c) {
    if (ARG(2)) { WR32(ARG(2), 0); WR32(ARG(2) + 4, 0x3f800000u); WR32(ARG(2) + 8, 0x3f800000u); }
}
static void V_SetVolume(X2Cpu *c) {
    VOICE;
    v->volume = argf(ARG(1));
    if (getenv("X2_AUDIOLOG")) x2_log("xaudio2: %#x SetVolume %f (kind %d)", v->com.guest, v->volume, v->kind);
    RET(S_OK);
}
static void V_GetVolume(X2Cpu *c) {
    VOICE;
    memcpy(X2P(ARG(1)), &v->volume, 4);
}
static void V_SetChannelVolumes(X2Cpu *c) {
    VOICE;
    u32 n = ARG(1) < 8 ? ARG(1) : 8;
    for (u32 i = 0; i < n; i++) v->chvol[i] = argf(RD32(ARG(2) + 4 * i));
    RET(S_OK);
}
static void V_GetChannelVolumes(X2Cpu *c) {
    VOICE;
    u32 n = ARG(1) < 8 ? ARG(1) : 8;
    for (u32 i = 0; i < n; i++) memcpy(X2P(ARG(2) + 4 * i), &v->chvol[i], 4);
}
/* SetOutputMatrix(dest, SourceChannels, DestinationChannels, levels[dst * SourceChannels + src]) */
static void V_SetOutputMatrix(X2Cpu *c) {
    VOICE;
    u32 sc = ARG(2), dc = ARG(3), m = ARG(4);
    if (getenv("X2_AUDIOLOG")) {
        char t[256]; int n = 0;
        for (u32 i = 0; i < sc * dc && i < 16; i++) n += snprintf(t + n, sizeof t - n, " %.2f", argf(RD32(m + 4 * i)));
        x2_log("xaudio2: %#x SetOutputMatrix(%#x, %u, %u):%s", v->com.guest, ARG(1), sc, dc, t);
    }
    pthread_mutex_lock(&xa_lock);
    /* one send is followed (the first): a matrix for another destination must not replace its
       own (3rd Strike sends each voice to a 6-channel submix AND to a 1-channel one at 0) */
    XVoice *to = v->send ? find_voice(v->send) : master;
    if (ARG(1) && to && ARG(1) != to->com.guest) {
        pthread_mutex_unlock(&xa_lock);
        RET(S_OK);
        return;
    }
    for (u32 s = 0; s < 8; s++) v->matrix[s][0] = v->matrix[s][1] = 0;
    for (u32 s = 0; s < sc && s < 8; s++)
        for (u32 d = 0; d < dc; d++) {
            float x = argf(RD32(m + 4 * (d * sc + s)));
            if (dc == 1) v->matrix[s][0] += x, v->matrix[s][1] += x;
            else if (d == 0 || d == 4) v->matrix[s][0] += x; /* FL, BL */
            else if (d == 1 || d == 5) v->matrix[s][1] += x; /* FR, BR */
            else if (d == 2) v->matrix[s][0] += 0.7071f * x, v->matrix[s][1] += 0.7071f * x; /* FC */
        }
    v->matrix_set = true;
    pthread_mutex_unlock(&xa_lock);
    RET(S_OK);
}
static void V_GetOutputMatrix(X2Cpu *c) {
    VOICE;
    u32 sc = ARG(2), dc = ARG(3), m = ARG(4);
    for (u32 s = 0; s < sc; s++)
        for (u32 d = 0; d < dc; d++) {
            float x = s < 8 && d < 2 ? v->matrix[s][d] : 0;
            memcpy(X2P(m + 4 * (d * sc + s)), &x, 4);
        }
}
static void V_DestroyVoice(X2Cpu *c) {
    VOICE;
    if (!v) return;
    pthread_mutex_lock(&xa_lock);
    for (XVoice **p = &voices; *p; p = &(*p)->next)
        if (*p == v) { *p = v->next; break; }
    if (master == v) master = NULL;
    for (u32 i = 0; i < v->nq; i++) free(v->q[i].pcm);
    v->nq = 0;
    v->running = false;
    pthread_mutex_unlock(&xa_lock);
    /* the guest object stays (an immortal stand-in): the game drops its pointer */
}

/* ---- IXAudio2SourceVoice ----------------------------------------------------------- */
static void S_Start(X2Cpu *c) {
    VOICE;
    v->running = true;
    n_start++;
    RET(S_OK);
}
static void S_Stop(X2Cpu *c) {
    VOICE;
    v->running = false;
    RET(S_OK);
}
/* XAUDIO2_BUFFER { Flags, AudioBytes, pAudioData, PlayBegin, PlayLength, LoopBegin, LoopLength, LoopCount, pContext } */
static void S_SubmitSourceBuffer(X2Cpu *c) {
    VOICE;
    u32 g = ARG(1);
    pthread_mutex_lock(&xa_lock);
    if (v->nq >= MAXBUF) {
        pthread_mutex_unlock(&xa_lock);
        RET(0x88960001u); /* XAUDIO2_E_INVALID_CALL */
        return;
    }
    XBuf *b = &v->q[v->nq];
    memset(b, 0, sizeof *b);
    b->flags = RD32(g), b->bytes = RD32(g + 4), b->data = RD32(g + 8);
    b->play_begin = RD32(g + 12), b->play_len = RD32(g + 16);
    b->loop_begin = RD32(g + 20), b->loop_len = RD32(g + 24), b->loop_count = RD32(g + 28), b->ctx = RD32(g + 32);
    b->loops = b->loop_count;
    n_submit++, n_bytes += b->bytes;
    if (v->tag == 2) decode_adpcm(v, b);
    else b->frames = v->block ? b->bytes / v->block : 0;
    if (v->nq == 0) v->pos = b->play_begin;
    v->nq++;
    pthread_mutex_unlock(&xa_lock);
    RET(S_OK);
}
static void S_FlushSourceBuffers(X2Cpu *c) { /* the pending buffers end (OnBufferEnd on the next pass) */
    VOICE;
    pthread_mutex_lock(&xa_lock);
    u32 keep = v->running && v->nq && v->q[0].started ? 1 : 0;
    for (u32 i = keep; i < v->nq; i++) { /* emptied: OnBufferEnd when the next pass reaches them */
        free(v->q[i].pcm);
        v->q[i].pcm = NULL;
        v->q[i].frames = 0, v->q[i].play_begin = 0, v->q[i].play_len = 0, v->q[i].loops = 0;
        v->q[i].started = true;
    }
    if (!keep) v->pos = 0;
    pthread_mutex_unlock(&xa_lock);
    RET(S_OK);
}
static void S_Discontinuity(X2Cpu *c) {
    VOICE;
    pthread_mutex_lock(&xa_lock);
    if (v->nq) v->q[v->nq - 1].flags |= END_OF_STREAM;
    pthread_mutex_unlock(&xa_lock);
    RET(S_OK);
}
static void S_ExitLoop(X2Cpu *c) {
    VOICE;
    pthread_mutex_lock(&xa_lock);
    if (v->nq) v->q[0].loops = 0;
    pthread_mutex_unlock(&xa_lock);
    RET(S_OK);
}
static void S_GetState(X2Cpu *c) { /* XAUDIO2_VOICE_STATE { pCurrentBufferContext, BuffersQueued, SamplesPlayed (u64) } */
    VOICE;
    pthread_mutex_lock(&xa_lock);
    u32 s = ARG(1);
    WR32(s, v->nq ? v->q[0].ctx : 0);
    WR32(s + 4, v->nq);
    WR32(s + 8, (u32)v->played);
    WR32(s + 12, (u32)(v->played >> 32));
    pthread_mutex_unlock(&xa_lock);
}
static void S_SetFrequencyRatio(X2Cpu *c) {
    VOICE;
    v->ratio = argf(ARG(1));
    RET(S_OK);
}
static void S_GetFrequencyRatio(X2Cpu *c) {
    VOICE;
    memcpy(X2P(ARG(1)), &v->ratio, 4);
}
static void S_SetSourceSampleRate(X2Cpu *c) { /* 2.8 */
    VOICE;
    v->rate = ARG(1);
    RET(S_OK);
}

#define VOICE_METHODS                                                                          \
    {"GetVoiceDetails", V_GetVoiceDetails, 2}, {"SetOutputVoices", V_SetOutputVoices, 2},     \
    {"SetEffectChain", V_Ok, 2}, {"EnableEffect", V_Ok, 3}, {"DisableEffect", V_Ok, 3},       \
    {"GetEffectState", V_GetEffectState, 3}, {"SetEffectParameters", V_Ok, 5},                \
    {"GetEffectParameters", V_Ok, 4}, {"SetFilterParameters", V_Ok, 3},                       \
    {"GetFilterParameters", V_GetFilterParameters, 2}, {"SetOutputFilterParameters", V_Ok, 4}, \
    {"GetOutputFilterParameters", V_GetOutputFilterParameters, 3}, {"SetVolume", V_SetVolume, 3}, \
    {"GetVolume", V_GetVolume, 2}, {"SetChannelVolumes", V_SetChannelVolumes, 4},             \
    {"GetChannelVolumes", V_GetChannelVolumes, 3}, {"SetOutputMatrix", V_SetOutputMatrix, 6}, \
    {"GetOutputMatrix", V_GetOutputMatrix, 5}, {"DestroyVoice", V_DestroyVoice, 1}
static const X2Method voice_methods[] = {VOICE_METHODS};
static const X2Method source_methods[] = {
    VOICE_METHODS,
    {"Start", S_Start, 3},
    {"Stop", S_Stop, 3},
    {"SubmitSourceBuffer", S_SubmitSourceBuffer, 3},
    {"FlushSourceBuffers", S_FlushSourceBuffers, 1},
    {"Discontinuity", S_Discontinuity, 1},
    {"ExitLoop", S_ExitLoop, 2},
    {"GetState", S_GetState, 2},
    {"SetFrequencyRatio", S_SetFrequencyRatio, 3},
    {"GetFrequencyRatio", S_GetFrequencyRatio, 2},
    {"SetSourceSampleRate", S_SetSourceSampleRate, 2},
};
#define N(a) ((int)(sizeof a / sizeof *a))

static XVoice *new_voice(int kind, u32 channels, u32 rate) {
    static u32 vt_voice, vt_source;
    if (!vt_voice) {
        vt_voice = x2_com_vtable("IXAudio2Voice", voice_methods, N(voice_methods));
        vt_source = x2_com_vtable("IXAudio2SourceVoice", source_methods, N(source_methods));
    }
    XVoice *v = calloc(1, sizeof *v);
    v->kind = kind;
    v->channels = channels ? channels : 2;
    v->rate = rate ? rate : RATE;
    v->volume = 1, v->ratio = 1;
    for (u32 i = 0; i < 8; i++) v->chvol[i] = 1;
    v->com.immortal = true;
    x2_com_wrap(&v->com, kind == V_SOURCE ? vt_source : vt_voice, kind == V_SOURCE ? "IXAudio2SourceVoice" : "IXAudio2Voice");
    default_matrix(v, master ? master->channels : 2);
    pthread_mutex_lock(&xa_lock);
    v->next = voices;
    voices = v;
    pthread_mutex_unlock(&xa_lock);
    return v;
}

/* ---- IXAudio2 ------------------------------------------------------------------------ */
static void E_GetDeviceCount(X2Cpu *c) {
    WR32(ARG(1), 1);
    RET(S_OK);
}
static void put_wstr(u32 g, const char *s) {
    for (; *s; s++, g += 2) WR16(g, (u16)*s);
    WR16(g, 0);
}
/* XAUDIO2_DEVICE_DETAILS { WCHAR DeviceID[256], DisplayName[256]; Role; WAVEFORMATEXTENSIBLE OutputFormat } */
static void E_GetDeviceDetails(X2Cpu *c) {
    u32 d = ARG(2);
    memset(X2P(d), 0, 256 * 4 + 4 + 40);
    put_wstr(d, "x2-audio");
    put_wstr(d + 512, "Speakers");
    WR32(d + 1024, 0xF); /* GlobalDefaultDevice */
    u32 f = d + 1028;
    WR16(f, 0xFFFE), WR16(f + 2, 2), WR32(f + 4, RATE), WR32(f + 8, RATE * 8), WR16(f + 12, 8), WR16(f + 14, 32), WR16(f + 16, 22);
    WR16(f + 18, 32), WR32(f + 20, 3);
    static const u8 sub_float[16] = {3, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71};
    memcpy(X2P(f + 24), sub_float, 16);
    RET(S_OK);
}
static void E_Initialize(X2Cpu *c) { RET(S_OK); }
static void E_RegisterForCallbacks(X2Cpu *c) {
    Engine *e = COM_THIS(Engine);
    pthread_mutex_lock(&xa_lock);
    if (e->ncallbacks < 8) e->callbacks[e->ncallbacks++] = ARG(1);
    pthread_mutex_unlock(&xa_lock);
    RET(S_OK);
}
static void E_UnregisterForCallbacks(X2Cpu *c) {
    Engine *e = COM_THIS(Engine);
    pthread_mutex_lock(&xa_lock);
    for (u32 i = 0; i < e->ncallbacks; i++)
        if (e->callbacks[i] == ARG(1)) e->callbacks[i] = e->callbacks[--e->ncallbacks];
    pthread_mutex_unlock(&xa_lock);
}
static void start_thread(void) {
    if (thread_started) return;
    thread_started = true;
    x2_thread_create_internal(x2_thunk_new("xaudio2.dll!<engine thread>", engine_thread, 1), 0);
}
/* CreateSourceVoice(ppVoice, pSourceFormat, Flags, MaxFrequencyRatio, pCallback, pSendList, pEffectChain) */
static void E_CreateSourceVoice(X2Cpu *c) {
    u32 fmt = ARG(2);
    u16 tag = RD16(fmt), ch = RD16(fmt + 2), block = RD16(fmt + 12), bits = RD16(fmt + 14), cb = RD16(fmt + 16);
    u32 rate = RD32(fmt + 4);
    if (tag == 0xFFFE && cb >= 22) { /* WAVEFORMATEXTENSIBLE: the subformat's first word is the tag */
        tag = RD16(fmt + 24);
    }
    if (!logged || getenv("X2_AUDIOLOG")) {
        x2_log("xaudio2: source voice tag %u, %u ch, %u Hz, %u bits, block %u", tag, ch, rate, bits, block);
        logged = true;
    }
    if (tag != 1 && tag != 3 && tag != 2) x2_log("xaudio2: format %#x not decoded (silent)", tag);
    XVoice *v = new_voice(V_SOURCE, ch, rate);
    v->flags = ARG(3);
    v->tag = tag, v->bits = bits, v->block = block ? block : (u16)(ch * bits / 8);
    if (tag == 2 && cb >= 4) { /* ADPCMWAVEFORMAT: wSamplesPerBlock, wNumCoef, coefficients */
        v->spb = RD16(fmt + 18);
        u16 nc = RD16(fmt + 20);
        for (u16 i = 0; i < nc && i < 7; i++) v->coef[i][0] = (s16)RD16(fmt + 22 + 4 * i), v->coef[i][1] = (s16)RD16(fmt + 24 + 4 * i);
    }
    if (tag == 2 && !v->spb) {
        static const s16 std[7][2] = {{256, 0}, {512, -256}, {0, 0}, {192, 64}, {240, 0}, {460, -208}, {392, -232}};
        memcpy(v->coef, std, sizeof std);
        v->spb = (u16)((block - 7 * ch) * 8 / (4 * ch) + 2);
    }
    if (tag == 2 && !RD16(fmt + 20)) {
        static const s16 std[7][2] = {{256, 0}, {512, -256}, {0, 0}, {192, 64}, {240, 0}, {460, -208}, {392, -232}};
        memcpy(v->coef, std, sizeof std);
    }
    v->callback = ARG(5);
    if (ARG(6) && RD32(ARG(6))) {
        v->send = RD32(RD32(ARG(6) + 4) + 4);
        XVoice *d = find_voice(v->send);
        default_matrix(v, d ? d->channels : 2);
    }
    WR32(ARG(1), v->com.guest);
    start_thread();
    RET(S_OK);
}
/* CreateSubmixVoice(ppVoice, InputChannels, InputSampleRate, Flags, ProcessingStage, pSendList, pEffectChain) */
static void E_CreateSubmixVoice(X2Cpu *c) {
    XVoice *v = new_voice(V_SUBMIX, ARG(2), ARG(3));
    v->flags = ARG(4);
    if (ARG(6) && RD32(ARG(6))) v->send = RD32(RD32(ARG(6) + 4) + 4);
    WR32(ARG(1), v->com.guest);
    RET(S_OK);
}
/* CreateMasteringVoice(ppVoice, InputChannels, InputSampleRate, Flags, DeviceIndex, pEffectChain) */
static void E_CreateMasteringVoice(X2Cpu *c) {
    XVoice *v = new_voice(V_MASTER, ARG(2) ? ARG(2) : 2, ARG(3) ? ARG(3) : RATE);
    v->flags = ARG(4);
    master = v;
    x2_log("xaudio2: mastering voice, %u channels, %u Hz", v->channels, v->rate);
    WR32(ARG(1), v->com.guest);
    start_thread();
    RET(S_OK);
}
static void E_StartEngine(X2Cpu *c) {
    COM_THIS(Engine)->started = true;
    start_thread();
    RET(S_OK);
}
static void E_StopEngine(X2Cpu *c) { COM_THIS(Engine)->started = false; }
static void E_CommitChanges(X2Cpu *c) { RET(S_OK); }
static void E_GetPerformanceData(X2Cpu *c) { memset(X2P(ARG(1)), 0, 56); }
static void E_SetDebugConfiguration(X2Cpu *c) { (void)c; }

static const X2Method engine_methods[] = {
    {"QueryInterface", x2_com_QueryInterface_self, 3},
    {"AddRef", x2_com_AddRef, 1},
    {"Release", x2_com_Release, 1},
    {"GetDeviceCount", E_GetDeviceCount, 2},
    {"GetDeviceDetails", E_GetDeviceDetails, 3},
    {"Initialize", E_Initialize, 3},
    {"RegisterForCallbacks", E_RegisterForCallbacks, 2},
    {"UnregisterForCallbacks", E_UnregisterForCallbacks, 2},
    {"CreateSourceVoice", E_CreateSourceVoice, 8},
    {"CreateSubmixVoice", E_CreateSubmixVoice, 8},
    {"CreateMasteringVoice", E_CreateMasteringVoice, 7},
    {"StartEngine", E_StartEngine, 1},
    {"StopEngine", E_StopEngine, 1},
    {"CommitChanges", E_CommitChanges, 2},
    {"GetPerformanceData", E_GetPerformanceData, 2},
    {"SetDebugConfiguration", E_SetDebugConfiguration, 3},
};

u32 x2_xaudio2_create(void) {
    static u32 vt;
    if (!vt) vt = x2_com_vtable("IXAudio2", engine_methods, N(engine_methods));
    Engine *e = calloc(1, sizeof *e);
    e->com.immortal = true;
    e->started = true; /* XAudio2 starts with its engine running */
    engine = e;
    x2_log("xaudio2: engine created (XAudio2 2.7)");
    return x2_com_wrap(&e->com, vt, "IXAudio2");
}
