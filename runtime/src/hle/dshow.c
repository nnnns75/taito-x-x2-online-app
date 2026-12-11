/* DirectShow filter graph emulation (CLSID_FilterGraph), backed by FFmpeg
 * (video.h).
 *
 * KOF XII renders movies through a SampleGrabber the graph feeds; SSF4 plays
 * audio-only streams; BlazBlue CS adds its own renderer filter (the SDK's
 * texture renderer), which AddFilter joins to the graph and Render connects
 * to our stand-in output pin; a guest thread then pushes RGB24 samples into
 * its IMemInputPin. EC_COMPLETE is signalled when the decoder runs out. */
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <math.h>
#include <time.h>

#include "../com.h"
#include "../video.h"

#define EC_COMPLETE 0x01
#define E_ABORT 0x80004004u
#define VFW_E_NOT_FOUND 0x80040216u

typedef struct Graph Graph;

/* every tear-off interface is a small COM object pointing back at the graph */
typedef struct {
    X2ComObj com;
    Graph *g;
} Tear;

struct Graph {
    X2ComObj com;
    u32 control, event, position, audio, basic_video, window, step, seeking, filter_vr, pin;
    u32 event_handle;
    bool running, complete_pending;
    s32 volume;
    double duration, position_s;
    char file[512];
    X2Video *video;
    bool completed;
    /* a renderer filter the game implements itself (AddFilter of a guest object) */
    u32 renderer, renderer_in, mem_in; /* its IBaseFilter, input IPin, IMemInputPin */
    u32 sample, sample_buf, sample_size, frame_w, frame_h, frame_bpp;
    double sample_time;
    bool connected, feeding;
};

static u32 vt_graph, vt_control, vt_event, vt_position, vt_audio, vt_video, vt_window, vt_step, vt_filter, vt_pin,
    vt_enum;

static Graph *graph_of(u32 obj) {
    X2ComObj *o = x2_com_get(obj);
    if (!o) return NULL;
    if (!strcmp(o->iface, "IGraphBuilder")) return (Graph *)o;
    return ((Tear *)o)->g;
}

static u32 tear(Graph *g, u32 vt, const char *iface) {
    Tear *t = calloc(1, sizeof *t);
    t->g = g;
    t->com.immortal = true;
    return x2_com_wrap(&t->com, vt, iface);
}

static void ret_iface(X2Cpu *c, u32 obj, u32 out) {
    x2_com_get(obj)->refs++;
    WR32(out, obj);
    RET(S_OK);
}

/* QueryInterface shared by the graph and all of its tear-offs */
static void G_QueryInterface(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    u32 iid = RD32(ARG(1)), out = ARG(2);
    switch (iid) {
        case 0x56a868a9u: case 0x56a8689fu: case 0x00000000u: ret_iface(c, g->com.guest, out); return; /* IGraphBuilder, IFilterGraph, IUnknown */
        case 0x56a868b1u: ret_iface(c, g->control, out); return;   /* IMediaControl */
        case 0x56a868b6u: case 0x56a868c0u: ret_iface(c, g->event, out); return; /* IMediaEvent(Ex) */
        case 0x56a868b2u: ret_iface(c, g->position, out); return;  /* IMediaPosition */
        case 0x36b73880u: ret_iface(c, g->seeking, out); return;   /* IMediaSeeking */
        case 0x56a868b3u: ret_iface(c, g->audio, out); return;     /* IBasicAudio */
        case 0x56a868b5u: case 0x329bb360u: ret_iface(c, g->basic_video, out); return; /* IBasicVideo(2) */
        case 0x56a868b4u: ret_iface(c, g->window, out); return;                        /* IVideoWindow */
        case 0xe46a9787u: ret_iface(c, g->step, out); return;      /* IVideoFrameStep */
    }
    x2_log("dshow: QueryInterface for unsupported IID %08x", iid);
    WR32(out, 0);
    RET(E_NOINTERFACE);
}

static void Ok(X2Cpu *c) { RET(S_OK); }
static void NotImpl(X2Cpu *c) { RET(E_NOTIMPL); }

/* ---- IGraphBuilder ------------------------------------------------------------- */
/* IBaseFilter / IEnumPins vtable slots, for filters the game implements itself */
enum { BF_AddRef = 1, BF_Release = 2, BF_EnumPins = 10, BF_JoinFilterGraph = 13, EP_NextSlot = 3 };
static u32 guest_method(u32 obj, int slot) { return RD32(RD32(obj) + 4u * (u32)slot); }

static void stand_in_joined(X2ComObj *f, Graph *g);
static void GB_AddFilter(X2Cpu *c) {
    u32 filter = ARG(1);
    X2ComObj *f = x2_com_get(filter);
    if (f) {
        f->refs++; /* the graph holds a reference to every filter */
        stand_in_joined(f, graph_of(ARG(0)));
    } else if (filter) {
        /* a guest filter (e.g. the game's own video renderer): join it to the
         * graph and enumerate its pins, as connecting would; DirectShow base
         * classes create their pins on first enumeration */
        x2_guest_call(c, guest_method(filter, BF_AddRef), 1, filter);
        x2_guest_call(c, guest_method(filter, BF_JoinFilterGraph), 3, filter, ARG(0), ARG(2));
        u32 out = x2_galloc(8);
        WR32(out, 0);
        if (x2_guest_call(c, guest_method(filter, BF_EnumPins), 2, filter, out) == S_OK && RD32(out)) {
            u32 en = RD32(out);
            for (int i = 0; i < 8; i++) {
                WR32(out, 0);
                if (x2_guest_call(c, guest_method(en, EP_NextSlot), 4, en, 1, out, out + 4) != S_OK || !RD32(out))
                    break;
                u32 pin = RD32(out);
                Graph *g = graph_of(ARG(0));
                if (!g->renderer_in) { /* a renderer's first pin is its input: keep it */
                    g->renderer = filter;
                    g->renderer_in = pin;
                } else {
                    x2_guest_call(c, guest_method(pin, BF_Release), 1, pin);
                }
            }
            x2_guest_call(c, guest_method(en, BF_Release), 1, en);
        }
        x2_heap_free(0, out);
    }
    X2_TRACE("dshow: AddFilter(%08x) renderer input pin %08x", filter, graph_of(ARG(0))->renderer_in);
    RET(S_OK);
}
static void GB_FindFilterByName(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    ret_iface(c, g->filter_vr, ARG(2));
}
static void open_file(Graph *g, u32 wname);
static bool connect_renderer(X2Cpu *c, Graph *g);
/* RenderFile connects the file to a renderer already in the graph, as DirectShow's intelligent
   connect does: Raiden IV adds its texture renderer first, then renders its movie file */
static void GB_RenderFile(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    open_file(g, ARG(1));
    if (g->renderer_in && g->video && !g->connected) connect_renderer(c, g);
    RET(S_OK);
}
static void open_file(Graph *g, u32 wname) {
    u16 *w = GWSTR(wname);
    /* as UTF-8: Raiden IV's movie is "raiden4_ｃ50.m1v", a full-width c */
    if (w) x2_wstr_utf8(w, g->file, sizeof g->file);
    else g->file[0] = 0;
    char hp[1024];
    x2_host_path(g->file, hp, sizeof hp);
    if (g->video) x2_video_close(g->video);
    g->video = x2_video_open(hp);
    g->completed = false;
    if (g->video) {
        int vw, vh;
        x2_video_info(g->video, &vw, &vh, &g->duration);
        X2_TRACE("dshow: open \"%s\" %.1fs", g->file, g->duration);
    } else {
        x2_log("dshow: \"%s\" - no decoder, completing immediately", g->file);
    }
}
/* IMediaControl::RenderFile(BSTR): as IGraphBuilder::RenderFile (Chaos Code's movie.wmv) */
static void MC_RenderFile(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    open_file(g, ARG(1));
    if (g->renderer_in && g->video && !g->connected) connect_renderer(c, g);
    RET(S_OK);
}
static void GB_AddSourceFilter(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    X2_TRACE("dshow: AddSourceFilter");
    open_file(g, ARG(1));
    ret_iface(c, g->filter_vr, ARG(3));
}

/* ---- feeding a guest renderer filter ----------------------------------------------
 * Games built on the DirectShow base classes (e.g. the SDK's texture renderer)
 * add their own renderer and let Render() connect the decoder to it. Here our
 * stand-in output pin connects to the renderer's input pin with an RGB24 (or
 * RGB32) VIDEOINFOHEADER type, and a guest thread pushes decoded frames into
 * its IMemInputPin::Receive as bottom-up DIBs, like the WMV decoder would. */
enum { PIN_ReceiveConnection = 4, PIN_EndOfStream = 14, MIP_Receive = 6, BF_Stop = 4, BF_Pause = 5, BF_Run = 6 };
static const u8 iid_mem_input_pin[16] = {0x9d, 0x68, 0xa8, 0x56, 0xd4, 0x0a, 0xce, 0x11,
                                         0xb0, 0x3a, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70};
static void put_guid(u32 at, u32 d1, u16 d2, u16 d3, const u8 d4[8]) {
    WR32(at, d1);
    WR16(at + 4, d2);
    WR16(at + 6, d3);
    memcpy(X2P(at + 8), d4, 8);
}

/* IMediaSample over one guest buffer */
static Graph *sample_graph;
static void MS_QueryInterface(X2Cpu *c) {
    u32 iid = RD32(ARG(1));
    if (iid == 0x56a8689au || iid == 0) { /* IMediaSample / IUnknown; not IMediaSample2 */
        WR32(ARG(2), ARG(0));
        RET(S_OK);
        return;
    }
    WR32(ARG(2), 0);
    RET(E_NOINTERFACE);
}
static void S_GetPointer(X2Cpu *c) {
    WR32(ARG(1), sample_graph->sample_buf);
    RET(S_OK);
}
static void S_GetSize(X2Cpu *c) { RET(sample_graph->sample_size); }
static void S_GetTime(X2Cpu *c) {
    u64 t = (u64)(sample_graph->sample_time * 1e7);
    WR64(ARG(1), t);
    WR64(ARG(2), t + 333333);
    RET(S_OK);
}
static void S_True(X2Cpu *c) { RET(S_OK); }
static void S_False(X2Cpu *c) { RET(1); }
static void S_GetLength(X2Cpu *c) { RET(sample_graph->sample_size); }
static void S_GetMediaType(X2Cpu *c) {
    WR32(ARG(1), 0);
    RET(1);
} /* S_FALSE: unchanged */
static void S_NoMediaTime(X2Cpu *c) { RET(0x80040251u); } /* VFW_E_MEDIA_TIME_NOT_SET */

static bool connect_renderer(X2Cpu *c, Graph *g) {
    int w, h;
    double d;
    x2_video_info(g->video, &w, &h, &d);
    static const u8 video4[8] = {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71};
    static const u8 rgb4[8] = {0x9f, 0x53, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70};
    static const u8 vinfo4[8] = {0xbf, 0x01, 0x00, 0xaa, 0x00, 0x55, 0x59, 0x5a};
    u32 mt = x2_galloc(72 + 1088);
    u32 vih = mt + 72;
    for (int bpp = 24; bpp <= 32; bpp += 8) {
        u32 pitch = ((u32)w * (u32)bpp / 8 + 3) & ~3u, size = pitch * (u32)h;
        memset(X2P(mt), 0, 72 + 1088);
        put_guid(mt, 0x73646976u, 0x0000, 0x0010, video4);                              /* MEDIATYPE_Video */
        put_guid(mt + 16, bpp == 24 ? 0xe436eb7du : 0xe436eb7eu, 0x524f, 0x11ce, rgb4); /* RGB24 / RGB32 */
        WR32(mt + 32, 1);                                                               /* fixed-size samples */
        WR32(mt + 40, size);
        put_guid(mt + 44, 0x05589f80u, 0xc356, 0x11ce, vinfo4); /* FORMAT_VideoInfo */
        WR32(mt + 64, 88 + 1024);                               /* cbFormat (room for a VIDEOINFO) */
        WR32(mt + 68, vih);
        WR32(vih + 8, (u32)w), WR32(vih + 12, (u32)h);  /* rcSource */
        WR32(vih + 24, (u32)w), WR32(vih + 28, (u32)h); /* rcTarget */
        WR64(vih + 40, 333333);                         /* AvgTimePerFrame */
        WR32(vih + 48, 40);                             /* BITMAPINFOHEADER */
        WR32(vih + 52, (u32)w);
        WR32(vih + 56, (u32)h); /* positive: bottom-up */
        WR16(vih + 60, 1);
        WR16(vih + 62, (u16)bpp);
        WR32(vih + 68, size);
        u32 hr = x2_guest_call(c, guest_method(g->renderer_in, PIN_ReceiveConnection), 3, g->renderer_in, g->pin, mt);
        if (hr == S_OK) {
            g->frame_w = (u32)w, g->frame_h = (u32)h, g->frame_bpp = (u32)bpp;
            g->sample_size = size;
            g->sample_buf = x2_galloc(size);
            break;
        }
        x2_log("dshow: the game's renderer rejects RGB%d (%08x)", bpp, hr);
    }
    x2_heap_free(0, mt);
    if (!g->sample_buf) return false;
    u32 out = x2_galloc(4);
    WR32(out, 0);
    u32 iid = x2_galloc(16);
    memcpy(X2P(iid), iid_mem_input_pin, 16);
    x2_guest_call(c, guest_method(g->renderer_in, 0), 3, g->renderer_in, iid, out);
    g->mem_in = RD32(out);
    x2_heap_free(0, out);
    x2_heap_free(0, iid);
    if (!g->mem_in) return false;
    static u32 vt_sample;
    if (!vt_sample) {
        static const X2Method m[] = {
            {"QueryInterface", MS_QueryInterface, 3},
            {"AddRef", x2_com_AddRef, 1},
            {"Release", x2_com_Release, 1},
            {"GetPointer", S_GetPointer, 2},
            {"GetSize", S_GetSize, 1},
            {"GetTime", S_GetTime, 3},
            {"SetTime", S_True, 3},
            {"IsSyncPoint", S_True, 1},
            {"SetSyncPoint", S_True, 2},
            {"IsPreroll", S_False, 1},
            {"SetPreroll", S_True, 2},
            {"GetActualDataLength", S_GetLength, 1},
            {"SetActualDataLength", S_True, 2},
            {"GetMediaType", S_GetMediaType, 2},
            {"SetMediaType", S_True, 2},
            {"IsDiscontinuity", S_False, 1},
            {"SetDiscontinuity", S_True, 2},
            {"GetMediaTime", S_NoMediaTime, 3},
            {"SetMediaTime", S_True, 3},
        };
        vt_sample = x2_com_vtable("IMediaSample", m, sizeof m / sizeof *m);
    }
    X2ComObj *s = calloc(1, sizeof *s);
    s->immortal = true;
    g->sample = x2_com_wrap(s, vt_sample, "IMediaSample");
    g->connected = true;
    x2_log("dshow: \"%s\" -> the game's renderer, %ux%u RGB%u", g->file, g->frame_w, g->frame_h, g->frame_bpp);
    return true;
}

static inline u8 clamp8(int v) { return (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }
/* YV12 -> bottom-up BGR(X) rows, BT.601 video range */
static void yv12_to_dib(const u8 *yv12, u32 w, u32 h, u32 bpp, u8 *dst) {
    const u8 *Y = yv12, *V = Y + (size_t)w * h, *U = V + (size_t)(w / 2) * (h / 2);
    u32 bytes = bpp / 8, pitch = (w * bytes + 3) & ~3u;
    for (u32 y = 0; y < h; y++) {
        u8 *row = dst + (size_t)(h - 1 - y) * pitch;
        for (u32 x = 0; x < w; x++) {
            int c = 298 * (Y[(size_t)y * w + x] - 16), d = U[(size_t)(y / 2) * (w / 2) + x / 2] - 128,
                e = V[(size_t)(y / 2) * (w / 2) + x / 2] - 128;
            u8 *p = row + (size_t)x * bytes;
            p[0] = clamp8((c + 516 * d + 128) >> 8);
            p[1] = clamp8((c - 100 * d - 208 * e + 128) >> 8);
            p[2] = clamp8((c + 409 * e + 128) >> 8);
            if (bytes == 4) p[3] = 255;
        }
    }
}

/* guest thread: deliver the current frame every 1/30 s while the graph runs */
static void feeder(X2Cpu *c) {
    Graph *g = sample_graph;
    size_t n = (size_t)g->frame_w * g->frame_h * 3 / 2;
    u8 *yv12 = malloc(n);
    bool eos = false;
    while (g->feeding) {
        extern void x2_guest_sleep(X2Cpu *c, u32 ms);
        x2_guest_sleep(c, 33);
        x2_ss_check("wait", NULL); /* idle between samples (the thread outlives the movie) */
        if (!g->running || !g->video) continue;
        if (x2_video_finished(g->video)) {
            if (!eos) x2_guest_call(c, guest_method(g->renderer_in, PIN_EndOfStream), 1, g->renderer_in);
            eos = true;
            continue;
        }
        eos = false;
        if (!x2_video_frame_yv12(g->video, yv12, n)) continue;
        yv12_to_dib(yv12, g->frame_w, g->frame_h, g->frame_bpp, X2P(g->sample_buf));
        g->sample_time = x2_video_position(g->video);
        x2_guest_call(c, guest_method(g->mem_in, MIP_Receive), 2, g->mem_in, g->sample);
    }
    free(yv12);
    RET(0);
}

/* IGraphBuilder::Connect / ConnectDirect and our output pin's Connect: the game joins the source's
   pin to its renderer's itself (Raiden IV, after AddSourceFilter) */
static void GB_Connect(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    if (g && g->renderer_in && g->video && !g->connected) connect_renderer(c, g);
    RET(S_OK);
}
static void GB_Render(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    if (g->renderer_in && g->video && !g->connected) connect_renderer(c, g);
    RET(S_OK);
}

/* the graph's state changes reach the game's renderer, which only accepts
 * samples while running */
static void renderer_state(X2Cpu *c, Graph *g, int slot) {
    if (!g->connected) return;
    if (slot == BF_Run)
        x2_guest_call(c, guest_method(g->renderer, BF_Run), 3, g->renderer, 0, 0);
    else
        x2_guest_call(c, guest_method(g->renderer, slot), 1, g->renderer);
    if (slot != BF_Stop && !g->feeding) {
        g->feeding = true;
        sample_graph = g;
        x2_thread_create_internal(x2_thunk_new("dshow feeder", feeder, 1), 0);
    }
}

/* ---- playback-end monitor ------------------------------------------------------- */
static Graph *active;  /* graph whose frames the SampleGrabber hands out */
static pthread_mutex_t graphs_lock = PTHREAD_MUTEX_INITIALIZER;
static Graph *graphs[64];
static int ngraphs;

static void signal_complete(Graph *g) {
    if (g->completed) return;
    g->completed = true;
    g->complete_pending = true;
    x2_event_set(g->event_handle);
}

/* The end of the movies, looked at by the guest thread about to wait or ask: the game's clock
 * decides it (video_ffmpeg.c), and a thread that looks at it at the same point of its own run
 * sees the same answer on both netplay consoles, where the monitor's 10 ms beat would not. */
void x2_dshow_poll(void) {
    if (!__atomic_load_n(&ngraphs, __ATOMIC_RELAXED)) return;
    pthread_mutex_lock(&graphs_lock);
    for (int i = 0; i < ngraphs; i++) {
        Graph *g = graphs[i];
        if (g->running && g->video && !g->completed && x2_video_finished(g->video)) signal_complete(g);
    }
    pthread_mutex_unlock(&graphs_lock);
}

static void *monitor(void *arg) {
    (void)arg;
    for (;;) {
        struct timespec ts = {0, 10000000};
        nanosleep(&ts, NULL);
        pthread_mutex_lock(&graphs_lock);
        for (int i = 0; i < ngraphs; i++) {
            Graph *g = graphs[i];
            if (g->running && g->video && x2_video_finished(g->video)) signal_complete(g);
        }
        pthread_mutex_unlock(&graphs_lock);
    }
    return NULL;
}

/* ---- IMediaControl ----------------------------------------------------------------- */
static void MC_Run(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    /* a renderer of the game's in the graph, never connected (the game connected its pins itself,
       through calls this graph only acknowledges): connect it now (Raiden IV) */
    X2_TRACE("dshow: Run (renderer pin %08x, connected %d)", g->renderer_in, g->connected);
    if (g->renderer_in && g->video && !g->connected) connect_renderer(c, g);
    g->running = true;
    active = g;
    if (g->video) {
        x2_video_set_volume(g->video, g->volume <= -10000 ? 0.f : powf(10.f, (float)g->volume / 2000.f));
        x2_video_run(g->video);
        renderer_state(c, g, BF_Run);
    } else {
        g->position_s = g->duration;
        pthread_mutex_lock(&graphs_lock);
        signal_complete(g);
        pthread_mutex_unlock(&graphs_lock);
    }
    RET(S_OK);
}
static void MC_Pause(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    if (g->video) x2_video_pause(g->video);
    renderer_state(c, g, BF_Pause);
    RET(S_OK);
}
static void MC_Stop(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    g->running = false;
    if (g->video) x2_video_pause(g->video);
    renderer_state(c, g, BF_Stop);
    RET(S_OK);
}
static void MC_GetState(X2Cpu *c) {
    WR32(ARG(2), graph_of(ARG(0))->running ? 2 : 0); /* State_Running / State_Stopped */
    RET(S_OK);
}

/* ---- IMediaEvent -------------------------------------------------------------------- */
static void ME_GetEventHandle(X2Cpu *c) {
    WR32(ARG(1), graph_of(ARG(0))->event_handle);
    RET(S_OK);
}
static void ME_GetEvent(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    x2_dshow_poll();
    pthread_mutex_lock(&graphs_lock);
    bool pending = g->complete_pending;
    g->complete_pending = false;
    pthread_mutex_unlock(&graphs_lock);
    if (!pending) { RET(E_ABORT); return; }
    extern bool x2_event_reset(u32 handle);
    x2_event_reset(g->event_handle);
    WR32(ARG(1), EC_COMPLETE);
    WR32(ARG(2), 0);
    WR32(ARG(3), 0);
    RET(S_OK);
}
/* (this, msTimeout, pEvCode): EC_COMPLETE once the movie has played out (at once without one we
   can decode), else E_ABORT when the timeout runs out; Goketsuji polls it with 0 every frame */
static void ME_WaitForCompletion(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    u32 ms = ARG(1), waited = 0;
    while (!(g->completed || !g->video || x2_video_finished(g->video))) {
        if (waited >= ms) {
            WR32(ARG(2), 0);
            RET(E_ABORT);
            return;
        }
        struct timespec ts = {0, 5000000};
        nanosleep(&ts, NULL);
        waited += 5;
    }
    WR32(ARG(2), EC_COMPLETE);
    RET(S_OK);
}

/* ---- IMediaPosition (doubles are passed by value as two dwords) ---------------- */
static void MP_get_Duration(X2Cpu *c) { WRF64(ARG(1), graph_of(ARG(0))->duration); RET(S_OK); }
static void MP_put_CurrentPosition(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    u64 bits = (u64)ARG(2) << 32 | ARG(1);
    double v;
    memcpy(&v, &bits, 8);
    g->position_s = v;
    if (g->video) {
        x2_video_seek(g->video, v);
        g->completed = false;
    }
    RET(S_OK);
}
static void MP_get_CurrentPosition(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    WRF64(ARG(1), g->video ? x2_video_position(g->video) : g->position_s);
    RET(S_OK);
}
static void MP_get_Double(X2Cpu *c) { WRF64(ARG(1), 0.0); RET(S_OK); }
static void MP_get_Rate(X2Cpu *c) { WRF64(ARG(1), 1.0); RET(S_OK); }
static void MP_Can(X2Cpu *c) { WR32(ARG(1), 0xFFFFFFFFu); RET(S_OK); }

/* ---- IMediaSeeking (REFERENCE_TIME: 100 ns units, as two dwords when by value) ---- */
static const u8 time_format_media_time[16] = {0x74, 0x55, 0x78, 0x7b, 0x82, 0x8c, 0xcf, 0x11,
                                              0xbc, 0x0c, 0x00, 0xaa, 0x00, 0xac, 0x74, 0xf6};
static double seek_now(Graph *g) { return g->video ? x2_video_position(g->video) : g->position_s; }
static void MS_GetCapabilities(X2Cpu *c) { WR32(ARG(1), 0x1FF); RET(S_OK); } /* every AM_SEEKING_* capability */
static void MS_TimeFormat(X2Cpu *c) { memcpy(X2P(ARG(1)), time_format_media_time, 16); RET(S_OK); }
static void MS_GetDuration(X2Cpu *c) { WR64(ARG(1), (u64)(graph_of(ARG(0))->duration * 1e7)); RET(S_OK); }
static void MS_GetCurrentPosition(X2Cpu *c) { WR64(ARG(1), (u64)(seek_now(graph_of(ARG(0))) * 1e7)); RET(S_OK); }
/* ConvertTimeFormat(this, *target, target format, source (2 dwords), source format): one format only */
static void MS_ConvertTimeFormat(X2Cpu *c) { WR32(ARG(1), ARG(3)); WR32(ARG(1) + 4, ARG(4)); RET(S_OK); }
/* SetPositions(this, *current, current flags, *stop, stop flags) */
static void MS_SetPositions(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    if (ARG(1) && (ARG(2) & 3) == 1) { /* AM_SEEKING_AbsolutePositioning */
        double v = (double)(s64)RD64(ARG(1)) / 1e7;
        g->position_s = v;
        if (g->video) {
            x2_video_seek(g->video, v);
            g->completed = false;
        }
    }
    RET(S_OK);
}
static void MS_GetPositions(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    if (ARG(1)) WR64(ARG(1), (u64)(seek_now(g) * 1e7));
    if (ARG(2)) WR64(ARG(2), (u64)(g->duration * 1e7));
    RET(S_OK);
}
static void MS_GetAvailable(X2Cpu *c) {
    if (ARG(1)) WR64(ARG(1), 0);
    if (ARG(2)) WR64(ARG(2), (u64)(graph_of(ARG(0))->duration * 1e7));
    RET(S_OK);
}
static void MS_GetRate(X2Cpu *c) { WRF64(ARG(1), 1.0); RET(S_OK); }
static void MS_GetPreroll(X2Cpu *c) { WR64(ARG(1), 0); RET(S_OK); }
static u32 vt_seeking;

/* ---- IBasicAudio ----------------------------------------------------------------------- */
static void BA_put_Volume(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    g->volume = (s32)ARG(1);
    if (getenv("X2_AUDIOLOG")) x2_log("dshow: put_Volume %d", g->volume);
    if (g->video) x2_video_set_volume(g->video, g->volume <= -10000 ? 0.f : powf(10.f, (float)g->volume / 2000.f));
    RET(S_OK);
}
static void BA_get_Volume(X2Cpu *c) { WR32(ARG(1), (u32)graph_of(ARG(0))->volume); RET(S_OK); }

/* IBasicVideo: report the movie's size; source/destination rectangles are the full frame */
static void video_size(Graph *g, int *w, int *h) {
    double d;
    *w = 1280;
    *h = 720;
    if (g->video) x2_video_info(g->video, w, h, &d);
}
static void BV_get_AvgTimePerFrame(X2Cpu *c) { WRF64(ARG(1), 1.0 / 30.0); RET(S_OK); }
static void BV_get_Zero(X2Cpu *c) { WR32(ARG(1), 0); RET(S_OK); }
static void BV_get_Width(X2Cpu *c) { int w, h; video_size(graph_of(ARG(0)), &w, &h); WR32(ARG(1), (u32)w); RET(S_OK); }
static void BV_get_Height(X2Cpu *c) { int w, h; video_size(graph_of(ARG(0)), &w, &h); WR32(ARG(1), (u32)h); RET(S_OK); }
static void BV_GetPosition(X2Cpu *c) {
    int w, h;
    video_size(graph_of(ARG(0)), &w, &h);
    WR32(ARG(1), 0); WR32(ARG(2), 0); WR32(ARG(3), (u32)w); WR32(ARG(4), (u32)h);
    RET(S_OK);
}
static void BV_GetVideoSize(X2Cpu *c) {
    int w, h;
    video_size(graph_of(ARG(0)), &w, &h);
    WR32(ARG(1), (u32)w); WR32(ARG(2), (u32)h);
    RET(S_OK);
}
static void BA_get_Balance(X2Cpu *c) { WR32(ARG(1), 0); RET(S_OK); }

/* ---- IDispatch stubs --------------------------------------------------------------- */
static void D_GetTypeInfoCount(X2Cpu *c) { WR32(ARG(1), 0); RET(S_OK); }

/* ---- stand-in filter / pin (what FindFilterByName/FindPin hand out) ------------- */
static void F_GetClassID(X2Cpu *c) { memset(X2P(ARG(1)), 0, 16); RET(S_OK); }
static void F_GetState(X2Cpu *c) { WR32(ARG(2), graph_of(ARG(0))->running ? 2 : 0); RET(S_OK); }
/* A Windows Media file's source is the WM ASF Reader, whose pins are "Raw Video 0" and
 * "Raw Audio 1": asking it for another name fails (Akai Katana asks for "Output" and builds its
 * SampleGrabber chain only when that fails). Other files keep the lenient answer. */
static bool asf_source(const Graph *g) {
    const char *dot = strrchr(g->file, '.');
    return dot && (!strcasecmp(dot, ".wmv") || !strcasecmp(dot, ".asf") || !strcasecmp(dot, ".wma"));
}
static void F_FindPin(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    u16 *w = GWSTR(ARG(1));
    if (w && asf_source(g) && !(w[0] == 'R' && w[1] == 'a' && w[2] == 'w')) {
        WR32(ARG(2), 0);
        RET(0x80040216u); /* VFW_E_NOT_FOUND */
        return;
    }
    ret_iface(c, g->pin, ARG(2));
}
static void F_EnumPins(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    WR32(ARG(1), tear(g, vt_enum, "IEnumPins"));
    RET(S_OK);
}
static void F_QueryFilterInfo(X2Cpu *c) {
    memset(X2P(ARG(1)), 0, 128 * 2 + 4);
    const char *n = "Video Renderer";
    for (u32 i = 0; n[i]; i++) WR16(ARG(1) + 2 * i, (u8)n[i]);
    RET(S_OK);
}
static void EP_Next(X2Cpu *c) {
    /* one pin, then done */
    Tear *t = (Tear *)x2_com_get(ARG(0));
    static u32 served_for;
    if (served_for == t->com.guest || ARG(1) == 0) {
        if (ARG(3)) WR32(ARG(3), 0);
        RET(1); /* S_FALSE */
        return;
    }
    served_for = t->com.guest;
    x2_com_get(t->g->pin)->refs++;
    WR32(ARG(2), t->g->pin);
    if (ARG(3)) WR32(ARG(3), 1);
    RET(S_OK);
}
static void P_ConnectedTo(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    if (g->connected) {
        x2_guest_call(c, guest_method(g->renderer_in, BF_AddRef), 1, g->renderer_in);
        WR32(ARG(1), g->renderer_in);
        RET(S_OK);
        return;
    }
    WR32(ARG(1), 0);
    RET(0x80040209u); /* VFW_E_NOT_CONNECTED */
}
static void P_QueryDirection(X2Cpu *c) { WR32(ARG(1), 1); RET(S_OK); /* PINDIR_OUTPUT */ }
static void P_QueryPinInfo(X2Cpu *c) {
    Graph *g = graph_of(ARG(0));
    memset(X2P(ARG(1)), 0, 4 + 4 + 128 * 2);
    x2_com_get(g->filter_vr)->refs++;
    WR32(ARG(1), g->filter_vr);
    WR32(ARG(1) + 4, 1);
    RET(S_OK);
}

/* ---- stand-in filters: CLSID_SampleGrabber / CLSID_NullRenderer ------------- */
typedef struct {
    X2ComObj com;
    bool grabber;
    u32 grabber_iface; /* ISampleGrabber tear-off (same host object) */
    u32 callback;
    Graph *graph; /* the graph AddFilter put it in */
    u32 subtype;  /* first word of the media subtype SetMediaType asked for (0: YV12) */
} Filter;
static u32 vt_sfilter, vt_grabber;

static Filter *filter_of(u32 g) {
    X2ComObj *o = x2_com_get(g);
    if (!o) return NULL;
    if (!strcmp(o->iface, "ISampleGrabber")) return *(Filter **)(o + 1);
    return (Filter *)o;
}
/* the ISampleGrabber tear-off of a grabber filter, with a new reference */
static u32 grabber_iface(Filter *f) {
    if (!f->grabber_iface) {
        X2ComObj *t = calloc(1, sizeof(X2ComObj) + sizeof(Filter *));
        t->immortal = true;
        *(Filter **)(t + 1) = f;
        f->grabber_iface = x2_com_wrap(t, vt_grabber, "ISampleGrabber");
    } else {
        x2_com_get(f->grabber_iface)->refs++;
    }
    return f->grabber_iface;
}

static void SF_QueryInterface(X2Cpu *c) {
    Filter *f = filter_of(ARG(0));
    u32 iid = RD32(ARG(1)), out = ARG(2);
    if (iid == 0x6b652fffu && f->grabber) { /* IID_ISampleGrabber */
        WR32(out, grabber_iface(f));
        RET(S_OK);
        return;
    }
    if (iid == 0x56a86895u || iid == 0x56a86899u || iid == 0x0000010cu || iid == 0u) { /* IBaseFilter, IMediaFilter, IPersist, IUnknown */
        f->com.refs++;
        WR32(out, f->com.guest);
        RET(S_OK);
        return;
    }
    x2_log("dshow: filter QueryInterface for unsupported IID %08x", iid);
    WR32(out, 0);
    RET(E_NOINTERFACE);
}
static void SF_GetState(X2Cpu *c) { WR32(ARG(2), 0); RET(S_OK); }
static void SG_SetCallback(X2Cpu *c) {
    filter_of(ARG(0))->callback = ARG(1);
    RET(S_OK);
}
/* The grabber's frames: the format SetMediaType asked for (YV12 by default: KOF XII; RGB24 or
 * RGB32 as bottom-up DIBs: Goketsuji Ichizoku Matsuri Senzo Kuyou), at the size of the movie
 * its graph opened (1280x720 before one is open). */
#define SUB_RGB24 0xe436eb7du
#define SUB_RGB32 0xe436eb7eu
static void stand_in_joined(X2ComObj *o, Graph *g) {
    if (!strcmp(o->iface, "SampleGrabber") || !strcmp(o->iface, "NullRenderer")) ((Filter *)o)->graph = g;
}
static Graph *grab_graph(Filter *f) { return f->graph ? f->graph : active; }
static void grab_format(Filter *f, u32 *w, u32 *h, u32 *bpp) {
    Graph *g = grab_graph(f);
    int vw = 1280, vh = 720;
    double d;
    if (g && g->video) x2_video_info(g->video, &vw, &vh, &d);
    *w = (u32)vw;
    *h = (u32)vh;
    *bpp = f->subtype == SUB_RGB24 ? 24 : f->subtype == SUB_RGB32 ? 32 : 12;
}
static u32 grab_size(u32 w, u32 h, u32 bpp) { return bpp == 12 ? w * h * 3 / 2 : ((w * bpp / 8 + 3) & ~3u) * h; }

/* AM_MEDIA_TYPE with a VIDEOINFOHEADER for the grabber's frames */
static void SG_GetConnectedMediaType(X2Cpu *c) {
    Filter *f = filter_of(ARG(0));
    u32 mt = ARG(1), w, h, bpp;
    grab_format(f, &w, &h, &bpp);
    u32 size = grab_size(w, h, bpp);
    memset(X2P(mt), 0, 72);
    static const u8 video[16] = {0x76, 0x69, 0x64, 0x73, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71};
    /* MEDIASUBTYPE_YV12 {32315659-0000-0010-8000-00aa00389b71}, MEDIASUBTYPE_RGB24/32 {e436eb7d/e-524f-11ce-9f53-0020af0ba770} */
    static const u8 yv12[16] = {0x59, 0x56, 0x31, 0x32, 0x00, 0x00, 0x10, 0x00,
                                0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71};
    static const u8 rgb[16] = {0x7d, 0xeb, 0x36, 0xe4, 0x4f, 0x52, 0xce, 0x11,
                               0x9f, 0x53, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70};
    static const u8 vinfo[16] = {0x80, 0x9f, 0x58, 0x05, 0x56, 0xc3, 0xce, 0x11, 0xbf, 0x01, 0x00, 0xaa, 0x00, 0x55, 0x59, 0x5a};
    memcpy(X2P(mt), video, 16);
    memcpy(X2P(mt + 16), bpp == 12 ? yv12 : rgb, 16);
    if (bpp == 32) WR8(mt + 16, 0x7e);
    WR32(mt + 32, 1);                      /* bFixedSizeSamples */
    WR32(mt + 40, size);                   /* lSampleSize */
    memcpy(X2P(mt + 44), vinfo, 16);
    u32 vih = x2_galloc(88);
    WR32(vih + 8, w);
    WR32(vih + 12, h); /* rcSource right/bottom */
    WR32(vih + 24, w);
    WR32(vih + 28, h);      /* rcTarget */
    WR64(vih + 40, 333667); /* AvgTimePerFrame: 29.97 fps */
    WR32(vih + 48, 40);     /* bmiHeader.biSize */
    WR32(vih + 52, w);
    WR32(vih + 56, h);
    WR16(vih + 60, 1);
    WR16(vih + 62, (u16)bpp);
    WR32(vih + 64, bpp == 12 ? 0x32315659u : 0); /* biCompression: 'YV12' or BI_RGB */
    WR32(vih + 68, size);
    WR32(mt + 64, 88);                     /* cbFormat */
    WR32(mt + 68, vih);                    /* pbFormat */
    RET(S_OK);
}

static void SF_Ok(X2Cpu *c) { RET(S_OK); }
static void SG_SetMediaType(X2Cpu *c) {
    u32 mt = ARG(1);
    filter_of(ARG(0))->subtype = RD32(mt + 16);
    x2_log("dshow: SampleGrabber::SetMediaType major %08x sub %08x-%04x format %08x cb %u", RD32(mt), RD32(mt + 16), RD16(mt + 20), RD32(mt + 44), RD32(mt + 64));
    RET(S_OK);
}

/* GetCurrentBuffer(this, long *size, long *buffer): size query when buffer is
 * NULL, else copy the latest frame (black until there is one) */
static void SG_GetCurrentBuffer(X2Cpu *c) {
    Filter *f = filter_of(ARG(0));
    u32 psize = ARG(1), buf = ARG(2), w, h, bpp;
    grab_format(f, &w, &h, &bpp);
    u32 need = grab_size(w, h, bpp);
    if (!buf) { WR32(psize, need); RET(S_OK); return; }
    u32 have = RD32(psize);
    if (have < need) { RET(0x8007000Eu); return; }
    Graph *g = grab_graph(f);
    size_t n = (size_t)w * h * 3 / 2;
    u8 *yv12 = bpp == 12 ? X2P(buf) : malloc(n);
    if (!g || !g->video || !x2_video_frame_yv12(g->video, yv12, n)) {
        memset(yv12, 16, (size_t)w * h); /* black: Y 16, U/V 128 */
        memset(yv12 + (size_t)w * h, 128, (size_t)w * h / 2);
    }
    if (bpp != 12) {
        yv12_to_dib(yv12, w, h, bpp, X2P(buf));
        free(yv12);
    }
    WR32(psize, need);
    RET(S_OK);
}
/* pins of stand-in filters: { filter, direction } */
typedef struct {
    X2ComObj com;
    Filter *f;
    u32 dir; /* PINDIR_INPUT = 0, PINDIR_OUTPUT = 1 */
} SPin;
typedef struct {
    X2ComObj com;
    Filter *f;
    u32 pos;
} SEnum;
static u32 vt_spin, vt_senum;

static u32 make_spin(Filter *f, u32 dir) {
    SPin *p = calloc(1, sizeof *p);
    p->com.immortal = true;
    p->f = f;
    p->dir = dir;
    return x2_com_wrap(&p->com, vt_spin, "IPin(standin)");
}
static void SP_QueryDirection(X2Cpu *c) { WR32(ARG(1), ((SPin *)x2_com_get(ARG(0)))->dir); RET(S_OK); }
static void SP_QueryPinInfo(X2Cpu *c) {
    SPin *p = (SPin *)x2_com_get(ARG(0));
    memset(X2P(ARG(1)), 0, 8 + 256);
    p->f->com.refs++;
    WR32(ARG(1), p->f->com.guest);
    WR32(ARG(1) + 4, p->dir);
    const char *n = p->dir ? "Output" : "Input";
    for (u32 i = 0; n[i]; i++) WR16(ARG(1) + 8 + 2 * i, (u8)n[i]);
    RET(S_OK);
}
static void SP_ConnectedTo(X2Cpu *c) { WR32(ARG(1), 0); RET(0x80040209u); }
static void SP_ConnectionMediaType(X2Cpu *c) {
    /* ISampleGrabber::GetConnectedMediaType(this, mt) with the pin's filter as this */
    WR32(c->esp + 4, ((SPin *)x2_com_get(ARG(0)))->f->com.guest);
    SG_GetConnectedMediaType(c);
}
static void SE_Next(X2Cpu *c) {
    SEnum *e = (SEnum *)x2_com_get(ARG(0));
    u32 want = ARG(1), out = ARG(2), fetched = 0;
    u32 npins = e->f->grabber ? 2 : 1;
    while (fetched < want && e->pos < npins) {
        WR32(out + 4 * fetched, make_spin(e->f, e->pos));
        e->pos++;
        fetched++;
    }
    if (ARG(3)) WR32(ARG(3), fetched);
    RET(fetched == want ? S_OK : 1);
}
static void SE_Reset(X2Cpu *c) { ((SEnum *)x2_com_get(ARG(0)))->pos = 0; RET(S_OK); }
static void SF_EnumPins(X2Cpu *c) {
    SEnum *e = calloc(1, sizeof *e);
    e->com.immortal = true;
    e->f = filter_of(ARG(0));
    WR32(ARG(1), x2_com_wrap(&e->com, vt_senum, "IEnumPins(standin)"));
    RET(S_OK);
}
static void SF_FindPin(X2Cpu *c) {
    Filter *f = filter_of(ARG(0));
    u16 first = RD16(ARG(1));
    WR32(ARG(2), make_spin(f, (first == 'O' || first == 'o') ? 1 : 0));
    RET(S_OK);
}
static void SF_GetClassID(X2Cpu *c) { memset(X2P(ARG(1)), 0, 16); RET(S_OK); }
static void SF_QueryFilterInfo(X2Cpu *c) { memset(X2P(ARG(1)), 0, 128 * 2 + 4); RET(S_OK); }

/* iid: guest pointer to the IID the caller asked CoCreateInstance for (0 = IBaseFilter) */
u32 x2_dshow_create_filter(bool grabber, u32 iid) {
    if (!vt_spin) {
        static const X2Method pin[] = {
            {"QueryInterface", x2_com_QueryInterface_self, 3}, {"AddRef", x2_com_AddRef, 1},
            {"Release", x2_com_Release, 1}, {"Connect", SF_Ok, 3}, {"ReceiveConnection", SF_Ok, 3},
            {"Disconnect", SF_Ok, 1}, {"ConnectedTo", SP_ConnectedTo, 2},
            {"ConnectionMediaType", SP_ConnectionMediaType, 2}, {"QueryPinInfo", SP_QueryPinInfo, 2},
            {"QueryDirection", SP_QueryDirection, 2}, {"QueryId", NULL, 2}, {"QueryAccept", SF_Ok, 2},
            {"EnumMediaTypes", NULL, 2}, {"QueryInternalConnections", NULL, 3}, {"EndOfStream", SF_Ok, 1},
            {"BeginFlush", SF_Ok, 1}, {"EndFlush", SF_Ok, 1}, {"NewSegment", SF_Ok, 6},
        };
        vt_spin = x2_com_vtable("IPin(standin)", pin, sizeof pin / sizeof *pin);
        static const X2Method en[] = {
            {"QueryInterface", x2_com_QueryInterface_self, 3}, {"AddRef", x2_com_AddRef, 1},
            {"Release", x2_com_Release, 1}, {"Next", SE_Next, 4}, {"Skip", SF_Ok, 2}, {"Reset", SE_Reset, 1},
            {"Clone", NULL, 2},
        };
        vt_senum = x2_com_vtable("IEnumPins(standin)", en, sizeof en / sizeof *en);
    }
    if (!vt_sfilter) {
        static const X2Method bf[] = {
            {"QueryInterface", SF_QueryInterface, 3}, {"AddRef", x2_com_AddRef, 1}, {"Release", x2_com_Release, 1},
            {"GetClassID", SF_GetClassID, 2}, {"Stop", SF_Ok, 1}, {"Pause", SF_Ok, 1}, {"Run", SF_Ok, 3},
            {"GetState", SF_GetState, 3}, {"SetSyncSource", SF_Ok, 2}, {"GetSyncSource", NULL, 2},
            {"EnumPins", SF_EnumPins, 2}, {"FindPin", SF_FindPin, 3}, {"QueryFilterInfo", SF_QueryFilterInfo, 2},
            {"JoinFilterGraph", SF_Ok, 3}, {"QueryVendorInfo", NULL, 2},
        };
        vt_sfilter = x2_com_vtable("IBaseFilter(standin)", bf, sizeof bf / sizeof *bf);
        static const X2Method sg[] = {
            {"QueryInterface", SF_QueryInterface, 3}, {"AddRef", x2_com_AddRef, 1}, {"Release", x2_com_Release, 1},
            {"SetOneShot", SF_Ok, 2}, {"SetMediaType", SG_SetMediaType, 2}, {"GetConnectedMediaType", SG_GetConnectedMediaType, 2},
            {"SetBufferSamples", SF_Ok, 2}, {"GetCurrentBuffer", SG_GetCurrentBuffer, 3}, {"GetCurrentSample", NULL, 2},
            {"SetCallback", SG_SetCallback, 3},
        };
        vt_grabber = x2_com_vtable("ISampleGrabber", sg, sizeof sg / sizeof *sg);
    }
    Filter *f = calloc(1, sizeof *f);
    f->grabber = grabber;
    f->com.immortal = true;
    u32 obj = x2_com_wrap(&f->com, vt_sfilter, grabber ? "SampleGrabber" : "NullRenderer");
    if (grabber && iid && RD32(iid) == 0x6b652fffu) return grabber_iface(f); /* IID_ISampleGrabber */
    return obj;
}

#define M(name, fn, n) {#name, fn, n}
#define U(name, n) {#name, NULL, n}
#define TEAR_IUNKNOWN M(QueryInterface, G_QueryInterface, 3), M(AddRef, x2_com_AddRef, 1), M(Release, x2_com_Release, 1)
#define IDISPATCH M(GetTypeInfoCount, D_GetTypeInfoCount, 2), M(GetTypeInfo, NotImpl, 4), M(GetIDsOfNames, NotImpl, 6), M(Invoke, NotImpl, 9)

static void init_vtables(void) {
    if (vt_graph) return;
    static const X2Method gb[] = {
        TEAR_IUNKNOWN,
        M(AddFilter, GB_AddFilter, 3),
        M(RemoveFilter, Ok, 2),
        U(EnumFilters, 2),
        M(FindFilterByName, GB_FindFilterByName, 3),
        M(ConnectDirect, GB_Connect, 4),
        M(Reconnect, Ok, 2),
        M(Disconnect, Ok, 2),
        M(SetDefaultSyncSource, Ok, 1),
        M(Connect, GB_Connect, 3),
        M(Render, GB_Render, 2),
        M(RenderFile, GB_RenderFile, 3),
        M(AddSourceFilter, GB_AddSourceFilter, 4),
        M(SetLogFile, Ok, 2),
        M(Abort, Ok, 1),
        M(ShouldOperationContinue, Ok, 1),
    };
    vt_graph = x2_com_vtable("IGraphBuilder", gb, sizeof gb / sizeof *gb);
    static const X2Method mc[] = {
        TEAR_IUNKNOWN, IDISPATCH, M(Run, MC_Run, 1), M(Pause, MC_Pause, 1), M(Stop, MC_Stop, 1),
        M(GetState, MC_GetState, 3), M(RenderFile, MC_RenderFile, 2), U(AddSourceFilter, 3), U(get_FilterCollection, 2),
        U(get_RegFilterCollection, 2), M(StopWhenReady, Ok, 1),
    };
    vt_control = x2_com_vtable("IMediaControl", mc, sizeof mc / sizeof *mc);
    static const X2Method me[] = {
        TEAR_IUNKNOWN, IDISPATCH, M(GetEventHandle, ME_GetEventHandle, 2), M(GetEvent, ME_GetEvent, 5),
        M(WaitForCompletion, ME_WaitForCompletion, 3), M(CancelDefaultHandling, Ok, 2),
        M(RestoreDefaultHandling, Ok, 2), M(FreeEventParams, Ok, 4), M(SetNotifyWindow, Ok, 4),
        M(SetNotifyFlags, Ok, 2), M(GetNotifyFlags, Ok, 2),
    };
    vt_event = x2_com_vtable("IMediaEventEx", me, sizeof me / sizeof *me);
    static const X2Method mp[] = {
        TEAR_IUNKNOWN, IDISPATCH, M(get_Duration, MP_get_Duration, 2),
        M(put_CurrentPosition, MP_put_CurrentPosition, 3), M(get_CurrentPosition, MP_get_CurrentPosition, 2),
        M(get_StopTime, MP_get_Double, 2), M(put_StopTime, Ok, 3), M(get_PrerollTime, MP_get_Double, 2),
        M(put_PrerollTime, Ok, 3), M(put_Rate, Ok, 3), M(get_Rate, MP_get_Rate, 2), M(CanSeekForward, MP_Can, 2),
        M(CanSeekBackward, MP_Can, 2),
    };
    vt_position = x2_com_vtable("IMediaPosition", mp, sizeof mp / sizeof *mp);
    static const X2Method ms[] = {
        TEAR_IUNKNOWN, M(GetCapabilities, MS_GetCapabilities, 2), M(CheckCapabilities, Ok, 2),
        M(IsFormatSupported, Ok, 2), M(QueryPreferredFormat, MS_TimeFormat, 2), M(GetTimeFormat, MS_TimeFormat, 2),
        M(IsUsingTimeFormat, Ok, 2), M(SetTimeFormat, Ok, 2), M(GetDuration, MS_GetDuration, 2),
        M(GetStopPosition, MS_GetDuration, 2), M(GetCurrentPosition, MS_GetCurrentPosition, 2),
        M(ConvertTimeFormat, MS_ConvertTimeFormat, 6), M(SetPositions, MS_SetPositions, 5),
        M(GetPositions, MS_GetPositions, 3), M(GetAvailable, MS_GetAvailable, 3), M(SetRate, Ok, 3),
        M(GetRate, MS_GetRate, 2), M(GetPreroll, MS_GetPreroll, 2),
    };
    vt_seeking = x2_com_vtable("IMediaSeeking", ms, sizeof ms / sizeof *ms);
    static const X2Method ba[] = {
        TEAR_IUNKNOWN, IDISPATCH, M(put_Volume, BA_put_Volume, 2), M(get_Volume, BA_get_Volume, 2),
        M(put_Balance, Ok, 2), M(get_Balance, BA_get_Balance, 2),
    };
    vt_audio = x2_com_vtable("IBasicAudio", ba, sizeof ba / sizeof *ba);
    static const X2Method bv[] = {
        TEAR_IUNKNOWN, IDISPATCH, M(get_AvgTimePerFrame, BV_get_AvgTimePerFrame, 2), M(get_BitRate, BV_get_Zero, 2),
        M(get_BitErrorRate, BV_get_Zero, 2), M(get_VideoWidth, BV_get_Width, 2), M(get_VideoHeight, BV_get_Height, 2),
        M(put_SourceLeft, Ok, 2), M(get_SourceLeft, BV_get_Zero, 2), M(put_SourceWidth, Ok, 2),
        M(get_SourceWidth, BV_get_Width, 2), M(put_SourceTop, Ok, 2), M(get_SourceTop, BV_get_Zero, 2),
        M(put_SourceHeight, Ok, 2), M(get_SourceHeight, BV_get_Height, 2), M(put_DestinationLeft, Ok, 2),
        M(get_DestinationLeft, BV_get_Zero, 2), M(put_DestinationWidth, Ok, 2),
        M(get_DestinationWidth, BV_get_Width, 2), M(put_DestinationTop, Ok, 2),
        M(get_DestinationTop, BV_get_Zero, 2), M(put_DestinationHeight, Ok, 2),
        M(get_DestinationHeight, BV_get_Height, 2), M(SetSourcePosition, Ok, 5),
        M(GetSourcePosition, BV_GetPosition, 5), M(SetDefaultSourcePosition, Ok, 1),
        M(SetDestinationPosition, Ok, 5), M(GetDestinationPosition, BV_GetPosition, 5),
        M(SetDefaultDestinationPosition, Ok, 1), M(GetVideoSize, BV_GetVideoSize, 3),
        U(GetVideoPaletteEntries, 5), U(GetCurrentImage, 3), M(IsUsingDefaultSource, Ok, 1),
        M(IsUsingDefaultDestination, Ok, 1),
    };
    vt_video = x2_com_vtable("IBasicVideo", bv, sizeof bv / sizeof *bv);
    /* IVideoWindow: no window of its own (the games that ask draw the movie from a sample
       grabber); settings are accepted, sizes are the movie's */
    static const X2Method vw[] = {
        TEAR_IUNKNOWN,
        IDISPATCH,
        M(put_Caption, Ok, 2),
        M(get_Caption, BV_get_Zero, 2),
        M(put_WindowStyle, Ok, 2),
        M(get_WindowStyle, BV_get_Zero, 2),
        M(put_WindowStyleEx, Ok, 2),
        M(get_WindowStyleEx, BV_get_Zero, 2),
        M(put_AutoShow, Ok, 2),
        M(get_AutoShow, BV_get_Zero, 2),
        M(put_WindowState, Ok, 2),
        M(get_WindowState, BV_get_Zero, 2),
        M(put_BackgroundPalette, Ok, 2),
        M(get_BackgroundPalette, BV_get_Zero, 2),
        M(put_Visible, Ok, 2),
        M(get_Visible, BV_get_Zero, 2),
        M(put_Left, Ok, 2),
        M(get_Left, BV_get_Zero, 2),
        M(put_Width, Ok, 2),
        M(get_Width, BV_get_Width, 2),
        M(put_Top, Ok, 2),
        M(get_Top, BV_get_Zero, 2),
        M(put_Height, Ok, 2),
        M(get_Height, BV_get_Height, 2),
        M(put_Owner, Ok, 2),
        M(get_Owner, BV_get_Zero, 2),
        M(put_MessageDrain, Ok, 2),
        M(get_MessageDrain, BV_get_Zero, 2),
        M(get_BorderColor, BV_get_Zero, 2),
        M(put_BorderColor, Ok, 2),
        M(get_FullScreenMode, BV_get_Zero, 2),
        M(put_FullScreenMode, Ok, 2),
        M(SetWindowForeground, Ok, 2),
        M(NotifyOwnerMessage, Ok, 5),
        M(SetWindowPosition, Ok, 5),
        M(GetWindowPosition, BV_GetPosition, 5),
        U(GetMinIdealImageSize, 3),
        U(GetMaxIdealImageSize, 3),
        M(GetRestorePosition, BV_GetPosition, 5),
        M(HideCursor, Ok, 2),
        M(IsCursorHidden, BV_get_Zero, 2),
    };
    vt_window = x2_com_vtable("IVideoWindow", vw, sizeof vw / sizeof *vw);
    static const X2Method vs[] = {TEAR_IUNKNOWN, M(Step, Ok, 3), M(CanStep, Ok, 3), M(CancelStep, Ok, 1)};
    vt_step = x2_com_vtable("IVideoFrameStep", vs, 6);
    static const X2Method bf[] = {
        TEAR_IUNKNOWN, M(GetClassID, F_GetClassID, 2), M(Stop, Ok, 1), M(Pause, Ok, 1), M(Run, Ok, 3),
        M(GetState, F_GetState, 3), M(SetSyncSource, Ok, 2), U(GetSyncSource, 2), M(EnumPins, F_EnumPins, 2),
        M(FindPin, F_FindPin, 3), M(QueryFilterInfo, F_QueryFilterInfo, 2), M(JoinFilterGraph, Ok, 3),
        U(QueryVendorInfo, 2),
    };
    vt_filter = x2_com_vtable("IBaseFilter", bf, sizeof bf / sizeof *bf);
    static const X2Method pin[] = {
        TEAR_IUNKNOWN, M(Connect, GB_Connect, 3), M(ReceiveConnection, Ok, 3), M(Disconnect, Ok, 1),
        M(ConnectedTo, P_ConnectedTo, 2), U(ConnectionMediaType, 2), M(QueryPinInfo, P_QueryPinInfo, 2),
        M(QueryDirection, P_QueryDirection, 2), U(QueryId, 2), M(QueryAccept, Ok, 2), U(EnumMediaTypes, 2),
        U(QueryInternalConnections, 3), M(EndOfStream, Ok, 1), M(BeginFlush, Ok, 1), M(EndFlush, Ok, 1),
        M(NewSegment, Ok, 6),
    };
    vt_pin = x2_com_vtable("IPin", pin, sizeof pin / sizeof *pin);
    static const X2Method en[] = {TEAR_IUNKNOWN, M(Next, EP_Next, 4), M(Skip, Ok, 2), M(Reset, Ok, 1), U(Clone, 2)};
    vt_enum = x2_com_vtable("IEnumPins", en, 7);
}

u32 x2_dshow_create_graph(void) {
    init_vtables();
    Graph *g = calloc(1, sizeof *g);
    g->com.immortal = true;
    g->duration = 0.0;
    u32 obj = x2_com_wrap(&g->com, vt_graph, "IGraphBuilder");
    g->control = tear(g, vt_control, "IMediaControl");
    g->event = tear(g, vt_event, "IMediaEventEx");
    g->position = tear(g, vt_position, "IMediaPosition");
    g->seeking = tear(g, vt_seeking, "IMediaSeeking");
    g->audio = tear(g, vt_audio, "IBasicAudio");
    g->basic_video = tear(g, vt_video, "IBasicVideo");
    g->window = tear(g, vt_window, "IVideoWindow");
    g->step = tear(g, vt_step, "IVideoFrameStep");
    g->filter_vr = tear(g, vt_filter, "IBaseFilter");
    g->pin = tear(g, vt_pin, "IPin");
    /* manual-reset event signalled whenever an event is pending */
    extern u32 x2_create_event(bool manual, bool initial);
    g->event_handle = x2_create_event(true, false);
    pthread_mutex_lock(&graphs_lock);
    if (ngraphs < 64) graphs[ngraphs++] = g;
    static bool monitor_started;
    if (!monitor_started) {
        monitor_started = true;
        pthread_t t;
        x2_spawn(&t, NULL, monitor, NULL);
        pthread_detach(t);
    }
    pthread_mutex_unlock(&graphs_lock);
    return obj;
}
