/* audiere.dll 1.9.4 (Chaos Code): the four exported functions it imports and the reference-counted
 * C++ objects behind them (stdcall methods, `this` on the stack, vtables in audiere.h order).
 * Sources (WAV, MP3 via minimp3) are decoded to 16-bit PCM when opened; output streams are mixed
 * into the audio callback (x2_audiere_mix, called from x2_xaudio2_mix). Objects start with no
 * reference, as audiere's do: the game's RefPtr takes the first one. */
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../com.h"
#include "../core.h"

#define MINIMP3_IMPLEMENTATION
#define MINIMP3_NO_SIMD
#include "minimp3.h"

typedef struct Pcm {
    s16 *s;
    u32 frames;
    int ch, rate;
    int refs;
} Pcm;
static void pcm_unref(Pcm *p) {
    if (p && --p->refs == 0) {
        free(p->s);
        free(p);
    }
}

typedef struct { X2ComObj com; u8 *data; u32 len, pos; } AFile;
typedef struct { X2ComObj com; Pcm *pcm; u32 pos; bool repeat; } ASource;
typedef struct { X2ComObj com; Pcm *pcm; u32 samples; } ABuffer;
typedef struct AStream {
    X2ComObj com;
    Pcm *pcm;
    double pos;
    float volume, pan, pitch;
    bool playing, repeat;  /* playing : ce que le mixage fait entendre */
    /* ce que voit le jeu (isPlaying, getPosition) : calculé sur l'horloge du jeu, pas sur le mixage
       réel. Le mixage dépend de la carte son de chaque machine ; en ligne, le jeu retirait ses sons
       finis à des images différentes d'un côté à l'autre (Chaos Code, désynchronisation). */
    bool vplay;
    double vbase; /* position (images audio) au moment vt0 */
    u64 vt0;
    struct AStream *next;
} AStream;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static AStream *streams;
static u32 vt_file, vt_source, vt_buffer, vt_stream, vt_device;

/* ---- decoding ---------------------------------------------------------------------------- */
static u32 le32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static u16 le16(const u8 *p) { return (u16)(p[0] | p[1] << 8); }

static Pcm *decode_wav(const u8 *d, u32 n) {
    u32 i = 12, fmt = 0, data = 0, dlen = 0;
    while (i + 8 <= n) {
        u32 id = le32(d + i), sz = le32(d + i + 4);
        if (id == 0x20746d66u) fmt = i + 8;                  /* "fmt " */
        else if (id == 0x61746164u) data = i + 8, dlen = sz; /* "data" */
        i += 8 + sz + (sz & 1);
    }
    if (!fmt || !data) return NULL;
    if (data + dlen > n) dlen = n - data;
    int tag = le16(d + fmt), ch = le16(d + fmt + 2), bits = le16(d + fmt + 14);
    if (tag != 1 || (bits != 8 && bits != 16) || ch < 1 || ch > 2) {
        x2_log("audiere: WAV format %d (%d bits, %d channels) not supported", tag, bits, ch);
        return NULL;
    }
    Pcm *p = calloc(1, sizeof *p);
    p->ch = ch;
    p->rate = (int)le32(d + fmt + 4);
    p->frames = dlen / (u32)(ch * bits / 8);
    p->s = malloc((size_t)p->frames * ch * 2 + 4);
    for (u32 k = 0; k < p->frames * (u32)ch; k++)
        p->s[k] = bits == 16 ? (s16)le16(d + data + 2 * k) : (s16)((d[data + k] - 128) << 8);
    return p;
}
static Pcm *decode_mp3(const u8 *d, u32 n) {
    u32 off = 0;
    if (n > 10 && !memcmp(d, "ID3", 3)) /* ID3v2 tag: syncsafe size */
        off = 10 + ((d[6] & 0x7f) << 21 | (d[7] & 0x7f) << 14 | (d[8] & 0x7f) << 7 | (d[9] & 0x7f));
    static mp3dec_t dec; /* decoding happens on the game thread only */
    mp3dec_init(&dec);
    Pcm *p = calloc(1, sizeof *p);
    size_t cap = 0;
    s16 frame[MINIMP3_MAX_SAMPLES_PER_FRAME];
    while (off < n) {
        mp3dec_frame_info_t info;
        int got = mp3dec_decode_frame(&dec, d + off, (int)(n - off), frame, &info);
        if (!info.frame_bytes) break;
        off += (u32)info.frame_bytes;
        if (!got) continue;
        if (!p->ch) p->ch = info.channels, p->rate = info.hz;
        if (info.channels != p->ch) continue;
        if ((p->frames + (u32)got) * (size_t)p->ch > cap) {
            cap = (p->frames + (u32)got) * (size_t)p->ch * 2 + 65536;
            p->s = realloc(p->s, cap * 2);
        }
        memcpy(p->s + (size_t)p->frames * p->ch, frame, (size_t)got * p->ch * 2);
        p->frames += (u32)got;
    }
    if (!p->frames) {
        free(p->s);
        free(p);
        return NULL;
    }
    return p;
}
static Pcm *decode(const u8 *d, u32 n) {
    if (n >= 12 && !memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WAVE", 4)) return decode_wav(d, n);
    if (n >= 4 && !memcmp(d, "OggS", 4)) {
        x2_log("audiere: Ogg Vorbis not supported");
        return NULL;
    }
    return decode_mp3(d, n);
}

/* ---- objects ----------------------------------------------------------------------------- */
static void com_ref(X2Cpu *c) { x2_com_AddRef(c); }
static void com_unref(X2Cpu *c) { x2_com_Release(c); }

static void file_destroy(X2ComObj *o) { free(((AFile *)o)->data); free(o); }
static void source_destroy(X2ComObj *o) { pcm_unref(((ASource *)o)->pcm); free(o); }
static void buffer_destroy(X2ComObj *o) { pcm_unref(((ABuffer *)o)->pcm); free(o); }
static void stream_destroy(X2ComObj *o) {
    AStream *s = (AStream *)o;
    pthread_mutex_lock(&lock);
    for (AStream **p = &streams; *p; p = &(*p)->next)
        if (*p == s) {
            *p = s->next;
            break;
        }
    pthread_mutex_unlock(&lock);
    pcm_unref(s->pcm);
    free(s);
}
static u32 wrap(X2ComObj *o, u32 vt, const char *iface, void (*destroy)(X2ComObj *)) {
    o->destroy = destroy;
    u32 g = x2_com_wrap(o, vt, iface);
    o->refs = 0;
    return g;
}
static u32 stream_new(Pcm *pcm) {
    if (!pcm) return 0;
    AStream *s = calloc(1, sizeof *s);
    s->pcm = pcm;
    pcm->refs++;
    s->volume = 1, s->pitch = 1;
    u32 g = wrap(&s->com, vt_stream, "audiere::OutputStream", stream_destroy);
    pthread_mutex_lock(&lock);
    s->next = streams;
    streams = s;
    pthread_mutex_unlock(&lock);
    return g;
}

/* File: read(buf, size), seek(pos, mode), tell() */
static void F_read(X2Cpu *c) {
    AFile *f = COM_THIS(AFile);
    u32 n = ARG(2), left = f->len - f->pos;
    if (n > left) n = left;
    memcpy(X2P(ARG(1)), f->data + f->pos, n);
    f->pos += n;
    RET(n);
}
static void F_seek(X2Cpu *c) {
    AFile *f = COM_THIS(AFile);
    s64 p = (s32)ARG(1) + (ARG(2) == 1 ? (s64)f->pos : ARG(2) == 2 ? (s64)f->len : 0);
    if (p < 0 || p > f->len) { RET(0); return; }
    f->pos = (u32)p;
    RET(1);
}
static void F_tell(X2Cpu *c) { RET(COM_THIS(AFile)->pos); }

/* SampleSource */
static void fmt_out(X2Cpu *c, Pcm *p, int a) {
    if (ARG(a)) WR32(ARG(a), (u32)p->ch);
    if (ARG(a + 1)) WR32(ARG(a + 1), (u32)p->rate);
    if (ARG(a + 2)) WR32(ARG(a + 2), 1); /* SF_S16 */
}
static void S_getFormat(X2Cpu *c) { fmt_out(c, COM_THIS(ASource)->pcm, 1); }
static void S_read(X2Cpu *c) {
    ASource *s = COM_THIS(ASource);
    u32 want = ARG(1), done = 0;
    while (done < want) {
        u32 n = s->pcm->frames - s->pos;
        if (!n) {
            if (!s->repeat || !s->pcm->frames) break;
            s->pos = 0;
            continue;
        }
        if (n > want - done) n = want - done;
        memcpy(X2P(ARG(2) + done * 2 * (u32)s->pcm->ch), s->pcm->s + (size_t)s->pos * s->pcm->ch, (size_t)n * 2 * s->pcm->ch);
        s->pos += n, done += n;
    }
    RET(done);
}
static void S_reset(X2Cpu *c) { COM_THIS(ASource)->pos = 0; }
static void ret1(X2Cpu *c) { RET(1); }
static void ret0(X2Cpu *c) { RET(0); }
static void nop(X2Cpu *c) { (void)c; }
static void S_getLength(X2Cpu *c) { RET(COM_THIS(ASource)->pcm->frames); }
static void S_setPosition(X2Cpu *c) {
    ASource *s = COM_THIS(ASource);
    s->pos = ARG(1) < s->pcm->frames ? ARG(1) : s->pcm->frames;
}
static void S_getPosition(X2Cpu *c) { RET(COM_THIS(ASource)->pos); }
static void S_getRepeat(X2Cpu *c) { RET(COM_THIS(ASource)->repeat); }
static void S_setRepeat(X2Cpu *c) { COM_THIS(ASource)->repeat = ARG(1) & 0xff; }

/* SampleBuffer */
static void B_getFormat(X2Cpu *c) { fmt_out(c, COM_THIS(ABuffer)->pcm, 1); }
static void B_getLength(X2Cpu *c) { RET(COM_THIS(ABuffer)->pcm->frames); }
static void B_getSamples(X2Cpu *c) {
    ABuffer *b = COM_THIS(ABuffer);
    if (!b->samples) {
        size_t n = (size_t)b->pcm->frames * b->pcm->ch * 2;
        b->samples = x2_galloc((u32)n + 4);
        memcpy(X2P(b->samples), b->pcm->s, n);
    }
    RET(b->samples);
}
static void B_openStream(X2Cpu *c) { RET(stream_new(COM_THIS(ABuffer)->pcm)); }

/* OutputStream */
#define STREAM AStream *s = COM_THIS(AStream)
/* position vue par le jeu ; fin d'un son non répété : arrêt (et silence s'il joue encore) */
static double vpos(AStream *s) {
    if (!s->vplay) return s->vbase;
    u64 now = x2_guest_ns();
    double p = s->vbase + (double)(now - s->vt0) * 1e-9 * s->pcm->rate * s->pitch;
    double n = s->pcm->frames;
    if (n <= 0) return 0;
    if (p >= n) {
        if (!s->repeat) {
            s->vplay = false;
            s->vbase = 0;
            pthread_mutex_lock(&lock);
            s->playing = false;
            s->pos = 0;
            pthread_mutex_unlock(&lock);
            return 0;
        }
        p = fmod(p, n);
    }
    return p;
}
static void vrebase(AStream *s) { /* avant un changement de hauteur, de répétition… */
    double p = vpos(s);
    s->vbase = p;
    if (s->vplay) s->vt0 = x2_guest_ns();
}
static void O_play(X2Cpu *c) {
    STREAM;
    if (!s->vplay) { s->vplay = true; s->vt0 = x2_guest_ns(); }
    pthread_mutex_lock(&lock); s->playing = true; pthread_mutex_unlock(&lock);
}
static void O_stop(X2Cpu *c) {
    STREAM;
    vrebase(s);
    s->vplay = false;
    pthread_mutex_lock(&lock); s->playing = false; pthread_mutex_unlock(&lock);
}
static void O_isPlaying(X2Cpu *c) { STREAM; vpos(s); RET(s->vplay); }
static void O_reset(X2Cpu *c) {
    STREAM;
    s->vbase = 0;
    if (s->vplay) s->vt0 = x2_guest_ns();
    pthread_mutex_lock(&lock); s->pos = 0; pthread_mutex_unlock(&lock);
}
static void O_setRepeat(X2Cpu *c) { STREAM; vrebase(s); s->repeat = ARG(1) & 0xff; }
static void O_getRepeat(X2Cpu *c) { STREAM; RET(s->repeat); }
static void O_setVolume(X2Cpu *c) { STREAM; s->volume = ARGF(1); }
static void O_getVolume(X2Cpu *c) { STREAM; FPUSH(s->volume); }
static void O_setPan(X2Cpu *c) { STREAM; s->pan = ARGF(1); }
static void O_getPan(X2Cpu *c) { STREAM; FPUSH(s->pan); }
static void O_setPitch(X2Cpu *c) { STREAM; float p = ARGF(1); vrebase(s); s->pitch = p < 0.5f ? 0.5f : p > 2 ? 2 : p; }
static void O_getPitch(X2Cpu *c) { STREAM; FPUSH(s->pitch); }
static void O_getLength(X2Cpu *c) { STREAM; RET(s->pcm->frames); }
static void O_setPosition(X2Cpu *c) {
    STREAM;
    u32 p = ARG(1) < s->pcm->frames ? ARG(1) : 0;
    s->vbase = p;
    if (s->vplay) s->vt0 = x2_guest_ns();
    pthread_mutex_lock(&lock); s->pos = p; pthread_mutex_unlock(&lock);
}
static void O_getPosition(X2Cpu *c) { STREAM; RET((u32)vpos(s)); }

/* AudioDevice: update(), openStream(source), openBuffer(samples, frames, channels, rate, format),
 * getName(), registerCallback, unregisterCallback, clearCallbacks */
static void D_openStream(X2Cpu *c) {
    ASource *src = (ASource *)x2_com_get(ARG(1));
    RET(src ? stream_new(src->pcm) : 0);
}
static void D_openBuffer(X2Cpu *c) {
    u32 frames = ARG(2), ch = ARG(3), fmt = ARG(5);
    if (ch < 1 || ch > 2) { RET(0); return; }
    Pcm *p = calloc(1, sizeof *p);
    p->ch = (int)ch, p->rate = (int)ARG(4), p->frames = frames;
    p->s = malloc((size_t)frames * ch * 2 + 4);
    for (u32 k = 0; k < frames * ch; k++)
        p->s[k] = fmt == 1 ? (s16)RD16(ARG(1) + 2 * k) : (s16)((RD8(ARG(1) + k) - 128) << 8);
    RET(stream_new(p)); /* the stream holds the only reference */
}
static void D_getName(X2Cpu *c) {
    static u32 name;
    if (!name) {
        name = x2_galloc(8);
        memcpy(X2P(name), "x2", 3);
    }
    RET(name);
}

static void init(void) {
    if (vt_device) return;
#define M(n, f, a) {#n, f, a}
    static const X2Method file[] = {M(ref, com_ref, 1), M(unref, com_unref, 1), M(read, F_read, 3), M(seek, F_seek, 3), M(tell, F_tell, 1)};
    static const X2Method src[] = {
        M(ref, com_ref, 1), M(unref, com_unref, 1), M(getFormat, S_getFormat, 4), M(read, S_read, 3),
        M(reset, S_reset, 1), M(isSeekable, ret1, 1), M(getLength, S_getLength, 1), M(setPosition, S_setPosition, 2),
        M(getPosition, S_getPosition, 1), M(getRepeat, S_getRepeat, 1), M(setRepeat, S_setRepeat, 2),
        M(getTagCount, ret0, 1), M(getTagKey, ret0, 2), M(getTagValue, ret0, 2), M(getTagType, ret0, 2),
    };
    static const X2Method buf[] = {M(ref, com_ref, 1), M(unref, com_unref, 1), M(getFormat, B_getFormat, 4),
                                   M(getLength, B_getLength, 1), M(getSamples, B_getSamples, 1), M(openStream, B_openStream, 1)};
    static const X2Method st[] = {
        M(ref, com_ref, 1), M(unref, com_unref, 1), M(play, O_play, 1), M(stop, O_stop, 1), M(isPlaying, O_isPlaying, 1),
        M(reset, O_reset, 1), M(setRepeat, O_setRepeat, 2), M(getRepeat, O_getRepeat, 1), M(setVolume, O_setVolume, 2),
        M(getVolume, O_getVolume, 1), M(setPan, O_setPan, 2), M(getPan, O_getPan, 1), M(setPitchShift, O_setPitch, 2),
        M(getPitchShift, O_getPitch, 1), M(isSeekable, ret1, 1), M(getLength, O_getLength, 1),
        M(setPosition, O_setPosition, 2), M(getPosition, O_getPosition, 1),
    };
    static const X2Method dev[] = {M(ref, com_ref, 1), M(unref, com_unref, 1), M(update, nop, 1),
                                   M(openStream, D_openStream, 2), M(openBuffer, D_openBuffer, 6), M(getName, D_getName, 1),
                                   M(registerCallback, nop, 2), M(unregisterCallback, nop, 2), M(clearCallbacks, nop, 1)};
#undef M
    vt_file = x2_com_vtable("audiere::File", file, 5);
    vt_source = x2_com_vtable("audiere::SampleSource", src, 15);
    vt_buffer = x2_com_vtable("audiere::SampleBuffer", buf, 6);
    vt_stream = x2_com_vtable("audiere::OutputStream", st, 18);
    vt_device = x2_com_vtable("audiere::AudioDevice", dev, 9);
}

/* AdrOpenDevice(name, parameters) */
static void AdrOpenDevice(X2Cpu *c) {
    init();
    X2ComObj *o = calloc(1, sizeof *o);
    o->immortal = true;
    RET(wrap(o, vt_device, "audiere::AudioDevice", NULL));
}
/* AdrCreateMemoryFile(buffer, size): a copy */
static void AdrCreateMemoryFile(X2Cpu *c) {
    init();
    AFile *f = calloc(1, sizeof *f);
    f->len = ARG(1);
    f->data = malloc(f->len + 1);
    memcpy(f->data, X2P(ARG(0)), f->len);
    RET(wrap(&f->com, vt_file, "audiere::File", file_destroy));
}
/* AdrOpenSampleSourceFromFile(File *, format): the file decoded from its current position */
static void AdrOpenSampleSourceFromFile(X2Cpu *c) {
    init();
    AFile *f = (AFile *)x2_com_get(ARG(0));
    if (!f || f->com.iface == NULL || f->com.destroy != file_destroy) { RET(0); return; }
    Pcm *p = decode(f->data + f->pos, f->len - f->pos);
    if (!p) { RET(0); return; }
    p->refs = 1;
    ASource *s = calloc(1, sizeof *s);
    s->pcm = p;
    RET(wrap(&s->com, vt_source, "audiere::SampleSource", source_destroy));
}
/* AdrCreateSampleBufferFromSource(source) */
static void AdrCreateSampleBufferFromSource(X2Cpu *c) {
    init();
    ASource *s = (ASource *)x2_com_get(ARG(0));
    if (!s || s->com.destroy != source_destroy) { RET(0); return; }
    ABuffer *b = calloc(1, sizeof *b);
    b->pcm = s->pcm;
    b->pcm->refs++;
    RET(wrap(&b->com, vt_buffer, "audiere::SampleBuffer", buffer_destroy));
}

/* mixing (audio thread) */
void x2_audiere_mix(float *out, u32 frames, u32 rate) {
    if (!streams) return;
    pthread_mutex_lock(&lock);
    for (AStream *s = streams; s; s = s->next) {
        if (!s->playing || !s->pcm->frames) continue;
        Pcm *p = s->pcm;
        double step = (double)p->rate * s->pitch / rate;
        float gl = s->volume * (s->pan > 0 ? 1 - s->pan : 1) / 32768.0f;
        float gr = s->volume * (s->pan < 0 ? 1 + s->pan : 1) / 32768.0f;
        for (u32 i = 0; i < frames; i++) {
            u32 k = (u32)s->pos;
            if (k >= p->frames) {
                if (!s->repeat) {
                    s->playing = false;
                    s->pos = 0;
                    break;
                }
                s->pos -= p->frames;
                k = (u32)s->pos;
            }
            float t = (float)(s->pos - k);
            u32 k2 = k + 1 < p->frames ? k + 1 : (s->repeat ? 0 : k);
            const s16 *a = p->s + (size_t)k * p->ch, *b = p->s + (size_t)k2 * p->ch;
            float l = a[0] + (b[0] - a[0]) * t;
            float r = p->ch == 2 ? a[1] + (b[1] - a[1]) * t : l;
            out[2 * i] += l * gl;
            out[2 * i + 1] += r * gr;
            s->pos += step;
        }
    }
    pthread_mutex_unlock(&lock);
}

const X2Hle x2_hle_audiere[] = {
    {"_AdrOpenDevice@8", AdrOpenDevice, 2},
    {"_AdrCreateMemoryFile@8", AdrCreateMemoryFile, 2},
    {"_AdrOpenSampleSourceFromFile@8", AdrOpenSampleSourceFromFile, 2},
    {"_AdrCreateSampleBufferFromSource@4", AdrCreateSampleBufferFromSource, 1},
    {NULL, NULL, 0},
};
