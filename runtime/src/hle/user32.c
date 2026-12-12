/* user32: one top-level window, a message queue, and window-proc calls.
 * The real window belongs to the platform layer; the guest only sees an
 * HWND and the messages we choose to deliver. */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../com.h"
#include "dsound.h"

#define WM_CREATE 0x0001
#define WM_SIZE 0x0005
#define WM_ACTIVATE 0x0006
#define WM_SETFOCUS 0x0007
#define WM_CLOSE 0x0010
#define WM_QUIT 0x0012
#define WM_ACTIVATEAPP 0x001C
#define WM_NCCREATE 0x0081

#define HWND_MAIN 0x00010010u

static u32 class_wndproc, wnd_proc;
static u32 window_long[32];
static bool window_created;
static u32 window_w = 640, window_h = 480; /* client size, from CreateWindowExA */
static u32 window_thread; /* creator of the window: receives its messages */

typedef struct {
    u32 hwnd, msg, wparam, lparam;
} Msg;
#define QSIZE 256
static Msg queue[QSIZE];
static u32 qhead, qtail;
static pthread_mutex_t qlock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t qcond = PTHREAD_COND_INITIALIZER; /* a message was posted */
static bool quit_posted;
static u32 quit_code;

void x2_post_message(u32 msg, u32 wparam, u32 lparam) {
    pthread_mutex_lock(&qlock);
    if (qtail - qhead < QSIZE) queue[qtail++ % QSIZE] = (Msg){HWND_MAIN, msg, wparam, lparam};
    pthread_cond_broadcast(&qcond);
    pthread_mutex_unlock(&qlock);
}

static u32 call_wndproc(X2Cpu *c, u32 hwnd, u32 msg, u32 wp, u32 lp) {
    if (!wnd_proc) return 0;
    return x2_guest_call(c, wnd_proc, 4, hwnd, msg, wp, lp);
}

static void RegisterClassExA(X2Cpu *c) {
    u32 wc = ARG(0);
    class_wndproc = RD32(wc + 8);
    x2_log("RegisterClassExA(\"%s\") wndproc %08x", RD32(wc + 40) > 0xFFFF ? GSTR(RD32(wc + 40)) : "#atom",
           class_wndproc);
    RET(0xC001);
}

static void CreateWindowExA(X2Cpu *c) {
    u32 x = ARG(4), y = ARG(5), w = ARG(6), h = ARG(7);
    x2_log("CreateWindowExA(\"%s\", style %08x, %d,%d %ux%u)", ARG(2) ? GSTR(ARG(2)) : "", ARG(3), (s32)x, (s32)y, w, h);
    wnd_proc = class_wndproc;
    window_created = true;
    if (w && w < 0x8000) window_w = w;
    if (h && h < 0x8000) window_h = h;
    window_thread = x2_self->id;
    /* CREATESTRUCTA on the guest stack area of a heap block */
    u32 cs = x2_galloc(48);
    WR32(cs, ARG(11));      /* lpCreateParams */
    WR32(cs + 4, x2_module.base);
    WR32(cs + 20, h); WR32(cs + 24, w); WR32(cs + 28, y); WR32(cs + 32, x);
    WR32(cs + 36, ARG(3));
    WR32(cs + 40, ARG(2));
    WR32(cs + 44, ARG(1));
    call_wndproc(c, HWND_MAIN, WM_NCCREATE, 0, cs);
    call_wndproc(c, HWND_MAIN, WM_CREATE, 0, cs);
    /* X2_ACTIVATE_ONCE: WM_ACTIVATEAPP only (Hyper Street Fighter II's window procedure toggles
       its active state on a WM_ACTIVATE that follows the WM_ACTIVATEAPP, and then sleeps) */
    bool once = getenv("X2_ACTIVATE_ONCE") != NULL || (x2_game && x2_game->id && (!strcmp(x2_game->id, "hsf2") || !strcmp(x2_game->id, "vsav") || !strcmp(x2_game->id, "sfiii3") || !strcmp(x2_game->id, "sfz3")));
    x2_post_message(WM_ACTIVATEAPP, 1, 0);
    if (!once) x2_post_message(WM_ACTIVATE, 1, 0);
    x2_post_message(WM_SETFOCUS, 0, 0);
    RET(HWND_MAIN);
}

static void DestroyWindow(X2Cpu *c) { RET(1); }
static void DefWindowProcA(X2Cpu *c) {
    if (ARG(1) == WM_CLOSE) x2_post_message(WM_QUIT, 0, 0);
    RET(ARG(1) == WM_NCCREATE ? 1 : 0);
}
static void AdjustWindowRectEx(X2Cpu *c) { RET(1); }
static void SetWindowLongA(X2Cpu *c) {
    s32 i = (s32)ARG(1);
    u32 prev = 0;
    if (i == -4) { prev = wnd_proc; wnd_proc = ARG(2); }  /* GWL_WNDPROC */
    else if (i >= -32 && i < 0) { prev = window_long[-i]; window_long[-i] = ARG(2); }
    else if (i >= 0 && i < 32) { prev = window_long[i]; window_long[i] = ARG(2); }
    RET(prev);
}
static void GetWindowLongA(X2Cpu *c) {
    s32 i = (s32)ARG(1);
    if (i == -4) { RET(wnd_proc); return; }
    if (i == -16) { RET(window_long[16] ? window_long[16] : 0x10000000u); return; } /* GWL_STYLE: WS_VISIBLE */
    RET(i >= -32 && i < 0 ? window_long[-i] : i >= 0 && i < 32 ? window_long[i] : 0);
}
static void ValidateRect(X2Cpu *c) { RET(1); }
static void GetForegroundWindow(X2Cpu *c) { RET(window_created ? HWND_MAIN : 0); }
u32 x2_gdi_get_dc(void);
void x2_gdi_release_dc(u32 dc);
static void GetDC(X2Cpu *c) { RET(x2_gdi_get_dc()); }
static void ReleaseDC(X2Cpu *c) { x2_gdi_release_dc(ARG(1)); RET(1); }
static void ShowCursor(X2Cpu *c) { RET(ARG(0) ? 0 : (u32)-1); }
static void GetKeyboardLayout(X2Cpu *c) { RET(0x04090409u); }
static void GetKeyboardState(X2Cpu *c) {
    extern void x2_platform_keyboard_state(u8 *out256);
    x2_platform_keyboard_state((u8 *)X2P(ARG(0)));
    RET(1);
}

static bool take_thread_message(Msg *m, bool remove);
static void PeekMessageA(X2Cpu *c) {
    u32 out = ARG(0), remove = ARG(4) & 1;
    pthread_mutex_lock(&qlock);
    Msg m = {0};
    /* the calling thread's own queue first (PostThreadMessage: Raiden IV's sound thread) */
    bool have = take_thread_message(&m, remove);
    if (!have) {
        have = qhead != qtail;
        if (have) m = queue[qhead % QSIZE];
        if (have && remove) qhead++;
    }
    pthread_mutex_unlock(&qlock);
    if (!have && quit_posted) {
        have = true;
        m = (Msg){0, WM_QUIT, quit_code, 0};
    }
    if (!have) { RET(0); return; }
    memset(X2P(out), 0, 28);
    WR32(out, m.hwnd);
    WR32(out + 4, m.msg);
    WR32(out + 8, m.wparam);
    WR32(out + 12, m.lparam);
    WR32(out + 16, (u32)(x2_time_ns() / 1000000ull));
    RET(1);
}
static void TranslateMessage(X2Cpu *c) { RET(0); }
static void DispatchMessageA(X2Cpu *c) {
    u32 m = ARG(0);
    if (RD32(m + 4) == WM_QUIT) { RET(0); return; }
    RET(call_wndproc(c, RD32(m), RD32(m + 4), RD32(m + 8), RD32(m + 12)));
}
static void PostQuitMessage(X2Cpu *c) {
    quit_posted = true;
    quit_code = ARG(0);
}


/* ---- thread message queues (PostThreadMessage / GetMessage) ---------------- */
typedef struct {
    u32 tid;
    Msg q[64];
    u32 head, tail;
} TQueue;
static TQueue tqs[32];
static u32 ntqs;

static TQueue *tqueue(u32 tid, bool create) { /* under qlock */
    for (u32 i = 0; i < ntqs; i++)
        if (tqs[i].tid == tid) return &tqs[i];
    if (!create || ntqs == 32) return NULL;
    tqs[ntqs].tid = tid;
    return &tqs[ntqs++];
}
static bool take_thread_message(Msg *m, bool remove) { /* under qlock */
    TQueue *t = tqueue(x2_self->id, false);
    if (!t || t->head == t->tail) return false;
    *m = t->q[t->head % 64];
    if (remove) t->head++;
    return true;
}
/* next message for the calling thread: its own queue, then (window thread) the window's */
static bool take_message(Msg *m, bool remove) { /* under qlock */
    TQueue *t = tqueue(x2_self->id, false);
    if (t && t->head != t->tail) {
        *m = t->q[t->head % 64];
        if (remove) t->head++;
        return true;
    }
    if ((!window_thread || window_thread == x2_self->id) && qhead != qtail) {
        *m = queue[qhead % QSIZE];
        if (remove) qhead++;
        return true;
    }
    return false;
}
static void write_msg(u32 out, const Msg *m) {
    memset(X2P(out), 0, 28);
    WR32(out, m->hwnd);
    WR32(out + 4, m->msg);
    WR32(out + 8, m->wparam);
    WR32(out + 12, m->lparam);
    WR32(out + 16, (u32)(x2_time_ns() / 1000000ull));
}
static void PostThreadMessageW(X2Cpu *c) {
    pthread_mutex_lock(&qlock);
    TQueue *t = tqueue(ARG(0), true);
    bool ok = t && t->tail - t->head < 64;
    if (ok) t->q[t->tail++ % 64] = (Msg){0, ARG(1), ARG(2), ARG(3)};
    pthread_cond_broadcast(&qcond);
    pthread_mutex_unlock(&qlock);
    RET(ok);
}
static void GetMessageW(X2Cpu *c) {
    Msg m;
    X2Thread *st = x2_self;
    st->sched_kind = 4;
    x2_sched(st, X2_SCHED_WAIT);
    pthread_mutex_lock(&qlock);
    for (;;) {
        if (take_message(&m, true)) break;
        if (quit_posted && (!window_thread || window_thread == x2_self->id)) { m = (Msg){0, WM_QUIT, quit_code, 0}; break; }
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += 10000000L; /* window messages from the platform do not signal: poll */
        if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
        pthread_cond_timedwait(&qcond, &qlock, &ts);
    }
    pthread_mutex_unlock(&qlock);
    st->sched_kind = 0;
    x2_sched(st, X2_SCHED_GO);
    write_msg(ARG(0), &m);
    RET(m.msg != WM_QUIT);
}
static void GetQueueStatus(X2Cpu *c) {
    Msg m;
    pthread_mutex_lock(&qlock);
    bool have = take_message(&m, false);
    pthread_mutex_unlock(&qlock);
    RET(have ? 0x00080008u : 0); /* QS_POSTMESSAGE */
}
/* wait for the handles, or for a message to arrive (index n) */
static void MsgWaitForMultipleObjects(X2Cpu *c) {
    u32 n = ARG(0), ms = ARG(3), hs[64];
    if (n > 64) { RET(0xFFFFFFFFu); return; }
    for (u32 i = 0; i < n; i++) hs[i] = RD32(ARG(1) + 4 * i);
    u64 end = x2_time_ns() + (u64)ms * 1000000ull;
    for (;;) {
        Msg m;
        pthread_mutex_lock(&qlock);
        bool have = take_message(&m, false);
        pthread_mutex_unlock(&qlock);
        if (have) { RET(n); return; }
        u64 now = x2_time_ns();
        u32 slice = ms == 0xFFFFFFFFu ? 10 : now >= end ? 0 : (u32)((end - now) / 1000000ull);
        if (slice > 10) slice = 10;
        u32 r = n ? x2_wait_many(n, hs, ARG(2) != 0, slice) : (usleep(slice * 1000), 0x102u);
        if (r != 0x102u) { RET(r); return; }
        if (ms != 0xFFFFFFFFu && x2_time_ns() >= end) { RET(0x102u); return; }
    }
}

static void RegisterClassW(X2Cpu *c) { /* WNDCLASSW: style, lpfnWndProc, ... */
    class_wndproc = RD32(ARG(0) + 4);
    x2_log("RegisterClassW wndproc %08x", class_wndproc);
    RET(0xC002);
}
static void AdjustWindowRect(X2Cpu *c) { RET(1); }
static void CharNextExA(X2Cpu *c) { RET(RD8(ARG(1)) ? ARG(1) + 1 : ARG(1)); }
static void CharPrevExA(X2Cpu *c) { RET(ARG(2) > ARG(1) ? ARG(2) - 1 : ARG(1)); }
static void FindWindowW(X2Cpu *c) { RET(0); } /* no other instance */
static void GetCursorPos(X2Cpu *c) { WR32(ARG(0), 0); WR32(ARG(0) + 4, 0); RET(1); }
static void LoadImageW(X2Cpu *c) { RET(0x00030030u); } /* cursor / icon: never drawn */
static void RegisterWindowMessageW(X2Cpu *c) { static u32 next = 0xC100; RET(next++); }
static void SetCursor(X2Cpu *c) { RET(0); }
static void LoadCursorA(X2Cpu *c) { RET(0x00010011u); } /* never drawn */
/* the keyboard: inputs come through the I/O board, so no key is down */
static void GetAsyncKeyState(X2Cpu *c) { RET(0); }
/* as PostThreadMessageW: no text in thread messages (Raiden IV stops its sound streaming thread so) */
static void PostThreadMessageA(X2Cpu *c) { PostThreadMessageW(c); }
static void MessageBoxA(X2Cpu *c) {
    x2_log("MessageBoxA(\"%s\", \"%s\")", ARG(2) ? GSTR(ARG(2)) : "", ARG(1) ? GSTR(ARG(1)) : "");
    RET(1); /* IDOK */
}
static void SetForegroundWindow(X2Cpu *c) { RET(1); }
static void SetRect(X2Cpu *c) {
    for (int i = 0; i < 4; i++) WR32(ARG(0) + 4 * i, ARG(1 + i));
    RET(1);
}
static void ShowWindow(X2Cpu *c) { RET(0); }

/* wsprintfW(buf, fmt, ...), cdecl: %[-][0][width][.prec][h|l]{c C d i u x X s S p} */
/* wsprintfA / wsprintfW: one formatter, characters one or two bytes wide */
static u32 fch(u32 f, u32 i, bool wide) { return wide ? RD16(f + 2 * i) : RD8(f + i); }
static void och(u32 out, u32 k, u32 v, bool wide) {
    if (wide)
        WR16(out + 2 * k, (u16)v);
    else
        WR8(out + k, (u8)v);
}
/* va: the guest address of the arguments (wvsprintf), 0: on the stack (wsprintf) */
static void wsprintf_any(X2Cpu *c, bool wide, u32 va) {
    u32 out = ARG(0), f = ARG(1), ai = 2, k = 0;
    const u32 cap = 1024; /* wsprintf's documented limit */
    for (u32 i = 0; fch(f, i, wide) && k + 1 < cap; i++) {
        u16 ch = fch(f, i, wide);
        if (ch != '%') {
            och(out, k++, ch, wide);
            continue;
        }
        ch = fch(f, ++i, wide);
        if (ch == '%') {
            och(out, k++, '%', wide);
            continue;
        }
        bool left = false, zero = false, hmod = false, lmod = false;
        if (ch == '-') {
            left = true;
            ch = fch(f, ++i, wide);
        }
        if (ch == '0') {
            zero = true;
            ch = fch(f, ++i, wide);
        }
        u32 width = 0, prec = 0xFFFFFFFFu;
        while (ch >= '0' && ch <= '9') {
            width = width * 10 + (ch - '0');
            ch = fch(f, ++i, wide);
        }
        if (ch == '.') {
            prec = 0;
            ch = fch(f, ++i, wide);
            while (ch >= '0' && ch <= '9') {
                prec = prec * 10 + (ch - '0');
                ch = fch(f, ++i, wide);
            }
        }
        if (ch == 'h') {
            hmod = true;
            ch = fch(f, ++i, wide);
        } else if (ch == 'l') {
            lmod = true;
            ch = fch(f, ++i, wide);
        }
        if (!wide) /* in wsprintfA, %s / %c are narrow and %S / %C wide: the reverse of W */
            ch = ch == 's' ? 'S' : ch == 'S' ? 's' : ch == 'c' ? 'C' : ch == 'C' ? 'c' : ch;
        u16 tmp[64];
        u32 n = 0, src = 0;
        bool wide_src = false;
        u32 v = va ? RD32(va + 4 * (ai - 2)) : ARG(ai);
        ai++;
        switch (ch) {
            case 'd': case 'i': case 'u': case 'x': case 'X': case 'p': {
                char s[32];
                snprintf(s, sizeof s, ch == 'd' || ch == 'i' ? "%d" : ch == 'u' ? "%u" : ch == 'x' ? "%x" : ch == 'p' ? "%08X" : "%X", v);
                for (u32 j = 0; s[j] && n < 64; j++) tmp[n++] = (u8)s[j];
                break;
            }
            case 'c': tmp[n++] = (u16)(hmod ? (u8)v : v); break;
            case 'C': tmp[n++] = (u16)(lmod ? v : (u8)v); break;
            case 's': src = v; wide_src = !hmod; break;
            case 'S': src = v; wide_src = lmod; break;
            default: ai--; tmp[n++] = ch; break; /* unknown: copied */
        }
        if (ch == 's' || ch == 'S') { /* strings: measure, then pad around them */
            if (!src) { src = 0; }
            u32 len = 0;
            while (src && (wide_src ? RD16(src + 2 * len) : RD8(src + len)) && len < prec) len++;
            u32 pad = width > len ? width - len : 0;
            if (!left)
                while (pad && k + 1 < cap) {
                    och(out, k++, ' ', wide);
                    pad--;
                }
            for (u32 j = 0; j < len && k + 1 < cap; j++)
                och(out, k++, wide_src ? RD16(src + 2 * j) : RD8(src + j), wide);
            while (pad && k + 1 < cap) {
                och(out, k++, ' ', wide);
                pad--;
            }
            continue;
        }
        if (prec != 0xFFFFFFFFu && n < prec && ch != 'c' && ch != 'C') { /* minimum digits */
            u32 neg = tmp[0] == '-';
            u32 pz = prec - (n - neg);
            memmove(tmp + neg + pz, tmp + neg, (n - neg) * 2);
            for (u32 j = 0; j < pz; j++) tmp[neg + j] = '0';
            n += pz;
        }
        u32 pad = width > n ? width - n : 0;
        if (!left)
            while (pad && k + 1 < cap) {
                och(out, k++, zero ? '0' : ' ', wide);
                pad--;
            }
        for (u32 j = 0; j < n && k + 1 < cap; j++) och(out, k++, tmp[j], wide);
        while (pad && k + 1 < cap) {
            och(out, k++, ' ', wide);
            pad--;
        }
    }
    och(out, k, 0, wide);
    RET(k);
}
static void wsprintfA(X2Cpu *c) { wsprintf_any(c, false, 0); }
static void FindWindowExA_none(X2Cpu *c) { RET(0); } /* no other window */
static void wvsprintfA(X2Cpu *c) { wsprintf_any(c, false, ARG(2)); }
static void wsprintfW(X2Cpu *c) { wsprintf_any(c, true, 0); }
static void UpdateWindow(X2Cpu *c) { RET(1); }
static void LoadIconA(X2Cpu *c) { RET(0x00010013u); } /* never drawn */
static void LoadAcceleratorsA(X2Cpu *c) { RET(0x00010015u); }
static void PostMessageA(X2Cpu *c) {
    x2_post_message(ARG(1), ARG(2), ARG(3));
    RET(1);
}
/* BeginPaint(hwnd, PAINTSTRUCT *): nothing to paint, the game draws with D3D */
static void BeginPaint(X2Cpu *c) {
    memset(X2P(ARG(1)), 0, 64);
    RET(0x00020020u);
}
static void EndPaint(X2Cpu *c) { RET(1); }
/* modal dialogs (an About box behind a menu nobody can open): closed at once */
static void DialogBoxParamA(X2Cpu *c) {
    x2_log("DialogBoxParamA(template %#x): not shown", ARG(1));
    RET(1); /* IDOK */
}
static void EndDialog(X2Cpu *c) { RET(1); }
static void RegisterClassA(X2Cpu *c) { /* WNDCLASSA: style, lpfnWndProc, ... */
    class_wndproc = RD32(ARG(0) + 4);
    x2_log("RegisterClassA wndproc %08x", class_wndproc);
    RET(0xC003);
}
static void IsIconic(X2Cpu *c) { RET(0); }
static void GetMenu(X2Cpu *c) { RET(0); }
static void GetDesktopWindow(X2Cpu *c) { RET(0x00010010u); }
static void put_rect(u32 r, u32 w, u32 h) {
    WR32(r, 0);
    WR32(r + 4, 0);
    WR32(r + 8, w);
    WR32(r + 12, h);
}
static void GetClientRect(X2Cpu *c) {
    put_rect(ARG(1), window_w, window_h);
    RET(1);
}
static void GetWindowRect(X2Cpu *c) { /* a borderless window at the origin */
    put_rect(ARG(1), window_w, window_h);
    RET(1);
}
static void ClientToScreen(X2Cpu *c) { RET(1); } /* the client area starts at the screen origin */
static void GetSystemMetrics(X2Cpu *c) {         /* SM_CXSCREEN / SM_CYSCREEN: the game window fills it */
    RET(ARG(0) == 0 ? window_w : ARG(0) == 1 ? window_h : 0);
}
/* (action, uiParam, pvParam, fWinIni): SPI_GETWORKAREA is the screen, as GetSystemMetrics says;
   other settings (screen saver, ...) are accepted and ignored */
static void SystemParametersInfoA(X2Cpu *c) {
    if (ARG(0) == 0x30 && ARG(2)) put_rect(ARG(2), window_w, window_h); /* SPI_GETWORKAREA */
    RET(1);
}
static void FillRect(X2Cpu *c) { RET(1); } /* GDI painting of a window D3D covers */
static void CharUpperA(X2Cpu *c) {         /* a character in the low word, or a string converted in place */
    u32 a = ARG(0);
    if (a < 0x10000) {
        RET((u32)toupper((int)(a & 0xFF)));
        return;
    }
    for (u32 p = a; RD8(p); p++) WR8(p, (u8)toupper(RD8(p)));
    RET(a);
}
/* one window, full screen and without decorations: placement, text and hot keys
 * are accepted and ignored; nothing else is on the desktop */
static void ReturnTrue(X2Cpu *c) { RET(1); }
static void ReturnZero(X2Cpu *c) { RET(0); }
static void InflateRect(X2Cpu *c) {
    u32 r = ARG(0);
    WR32(r, RD32(r) - ARG(1));
    WR32(r + 4, RD32(r + 4) - ARG(2));
    WR32(r + 8, RD32(r + 8) + ARG(1));
    WR32(r + 12, RD32(r + 12) + ARG(2));
    RET(1);
}
static void GetWindowTextA(X2Cpu *c) { /* (hwnd, buf, max): empty */
    if (ARG(1) && (int)ARG(2) > 0) WR8(ARG(1), 0);
    RET(0);
}
static void GetWindowPlacement(X2Cpu *c) { /* WINDOWPLACEMENT: length, flags, showCmd, 2 points, rect */
    u32 p = ARG(1);
    memset(X2P(p + 4), 0, 40);
    WR32(p + 8, 1); /* SW_SHOWNORMAL */
    WR32(p + 36, window_w);
    WR32(p + 40, window_h);
    RET(1);
}
static void SendMessageA(X2Cpu *c) { /* to our own window: straight to its procedure */
    RET(ARG(0) == HWND_MAIN ? call_wndproc(c, ARG(0), ARG(1), ARG(2), ARG(3)) : 0);
}

const X2Hle x2_hle_user32[] = {
    {"ScreenToClient", ReturnTrue, 2},
    {"InflateRect", InflateRect, 3},
    {"TranslateAcceleratorA", ReturnZero, 3},
    {"GetWindowTextA", GetWindowTextA, 3},
    {"GetClassNameA", GetWindowTextA, 3},
    {"IsWindowVisible", ReturnTrue, 1},
    {"GetWindowPlacement", GetWindowPlacement, 2},
    {"SetWindowPlacement", ReturnTrue, 2},
    {"EnumWindows", ReturnTrue, 2},
    {"RegisterHotKey", ReturnTrue, 4},
    {"UnregisterHotKey", ReturnTrue, 2},
    {"SetWindowTextA", ReturnTrue, 2},
    {"GetIconInfo", ReturnZero, 2},
    {"ReleaseDC", ReleaseDC, 2},
    {"DestroyMenu", ReturnTrue, 1},
    {"UnregisterClassA", ReturnTrue, 2},
    {"SendMessageA", SendMessageA, 4},
    {"SendMessageW", SendMessageA, 4},
    {"GetClassLongA", ReturnZero, 2},
    {"ClipCursor", ReturnTrue, 1},
    {"SetMenu", ReturnTrue, 2},
    {"RegisterClassExA", RegisterClassExA, 1},
    {"CreateWindowExA", CreateWindowExA, 12},
    {"DestroyWindow", DestroyWindow, 1},
    {"DefWindowProcA", DefWindowProcA, 4},
    {"AdjustWindowRectEx", AdjustWindowRectEx, 4},
    {"SetWindowLongA", SetWindowLongA, 3},
    {"GetWindowLongA", GetWindowLongA, 2},
    {"ValidateRect", ValidateRect, 2},
    {"GetForegroundWindow", GetForegroundWindow, 0},
    {"GetDC", GetDC, 1},
    {"ShowCursor", ShowCursor, 1},
    {"GetKeyboardLayout", GetKeyboardLayout, 1},
    {"GetKeyboardState", GetKeyboardState, 1},
    {"PeekMessageA", PeekMessageA, 5},
    {"TranslateMessage", TranslateMessage, 1},
    {"DispatchMessageA", DispatchMessageA, 1},
    {"PostQuitMessage", PostQuitMessage, 1},
    /* wide-char variants share the ANSI implementations (only names differ) */
    {"RegisterClassExW", RegisterClassExA, 1},
    {"CreateWindowExW", CreateWindowExA, 12},
    {"DefWindowProcW", DefWindowProcA, 4},
    {"SetWindowLongW", SetWindowLongA, 3},
    {"GetWindowLongW", GetWindowLongA, 2},
    {"PeekMessageW", PeekMessageA, 5},
    {"DispatchMessageW", DispatchMessageA, 1},
    {"SetWindowPos", ValidateRect, 7},
    {"SetWindowTextW", ValidateRect, 2},
    {"UnregisterClassW", ValidateRect, 2},
    {"PostThreadMessageW", PostThreadMessageW, 4},
    {"GetMessageW", GetMessageW, 4},
    {"GetQueueStatus", GetQueueStatus, 1},
    {"MsgWaitForMultipleObjects", MsgWaitForMultipleObjects, 5},
    {"RegisterClassW", RegisterClassW, 1},
    {"AdjustWindowRect", AdjustWindowRect, 3},
    {"CharNextExA", CharNextExA, 3},
    {"CharPrevExA", CharPrevExA, 4},
    {"FindWindowW", FindWindowW, 2},
    {"GetCursorPos", GetCursorPos, 1},
    {"LoadImageW", LoadImageW, 6},
    {"RegisterWindowMessageW", RegisterWindowMessageW, 1},
    {"SetCursor", SetCursor, 1},
    {"LoadCursorA", LoadCursorA, 2},
    {"LoadCursorW", LoadCursorA, 2},
    {"GetAsyncKeyState", GetAsyncKeyState, 1},
    {"PostThreadMessageA", PostThreadMessageA, 4},
    {"MessageBoxA", MessageBoxA, 4},
    {"RegisterWindowMessageA", RegisterWindowMessageW, 1},
    {"SetForegroundWindow", SetForegroundWindow, 1},
    {"SetRect", SetRect, 5},
    {"ShowWindow", ShowWindow, 2},
    {"wsprintfW", wsprintfW, -1},
    {"wsprintfA", wsprintfA, -1},
    {"wvsprintfA", wvsprintfA, 3},
    {"FindWindowExA", FindWindowExA_none, 4},
    {"UpdateWindow", UpdateWindow, 1},
    {"LoadIconA", LoadIconA, 2},
    {"LoadAcceleratorsA", LoadAcceleratorsA, 2},
    {"PostMessageA", PostMessageA, 4},
    {"BeginPaint", BeginPaint, 2},
    {"EndPaint", EndPaint, 2},
    {"DialogBoxParamA", DialogBoxParamA, 5},
    {"EndDialog", EndDialog, 2},
    {"RegisterClassA", RegisterClassA, 1},
    {"IsIconic", IsIconic, 1},
    {"GetMenu", GetMenu, 1},
    {"GetDesktopWindow", GetDesktopWindow, 0},
    {"GetClientRect", GetClientRect, 2},
    {"GetWindowRect", GetWindowRect, 2},
    {"ClientToScreen", ClientToScreen, 2},
    {"GetSystemMetrics", GetSystemMetrics, 1},
    {"SystemParametersInfoA", SystemParametersInfoA, 4},
    {"FillRect", FillRect, 3},
    {"CharUpperA", CharUpperA, 1},
    {"GetMessageA", GetMessageW, 4},
    {NULL, NULL, 0},
};

/* ---- ole32 ------------------------------------------------------------------ */
static void CoInitializeEx(X2Cpu *c) { RET(0); }
static void CoTaskMemFree(X2Cpu *c) { x2_heap_free(0, ARG(0)); }
static void CoUninitialize(X2Cpu *c) {}
static void CoCreateInstance(X2Cpu *c) {
    u32 g = ARG(0), iid = ARG(3);
    /* CLSID_DirectSound8 {3901cc3f-84b5-4fa4-ba35-aa8172b8a09b}, CLSID_DirectSound {47d4d946-...} */
    if (RD32(g) == 0x3901cc3fu || RD32(g) == 0x47d4d946u) {
        WR32(ARG(4), x2_dsound_create());
        RET(0);
        return;
    }
    if (RD32(g) == 0xd2ac2881u || RD32(g) == 0xd2ac2892u) { /* CLSID_DirectMusicPerformance, CLSID_DirectMusicLoader */
        extern u32 x2_dmusic_performance(void), x2_dmusic_loader(void);
        WR32(ARG(4), RD32(g) == 0xd2ac2881u ? x2_dmusic_performance() : x2_dmusic_loader());
        RET(0);
        return;
    }
    if (RD32(g) == 0x636b9f10u) { /* CLSID_DirectMusic (Chaos Breaker's MIDI music) */
        extern u32 x2_dmusic_create(void);
        WR32(ARG(4), x2_dmusic_create());
        RET(0);
        return;
    }
    if (RD32(g) == 0xc1f400a0u || RD32(g) == 0xc1f400a4u) { /* CLSID_SampleGrabber / CLSID_NullRenderer */
        extern u32 x2_dshow_create_filter(bool grabber, u32 iid);
        WR32(ARG(4), x2_dshow_create_filter(RD32(g) == 0xc1f400a0u, iid));
        RET(0);
        return;
    }
    if (RD32(g) == 0x94c1affau || RD32(g) == 0x074b110fu || RD32(g) == 0xbcc782bcu || RD32(g) == 0x248d8a3bu ||
        RD32(g) == 0x0aa000aau || RD32(g) == 0x3b80ee2au || RD32(g) == 0x962f5027u || RD32(g) == 0xd3332f02u) {
        /* CLSID_XACTEngine: XACT 3.3, 3.5, 3.7, 3.6, 3.4, 3.0 (Akai Katana Shin), 3.1, 3.2 */
        extern u32 x2_xact_create(void);
        WR32(ARG(4), x2_xact_create());
        RET(0);
        return;
    }
    if (RD32(g) == 0x5a508685u || RD32(g) == 0xdb05ea35u || RD32(g) == 0x4c9b6ddeu || RD32(g) == 0x3eda9b49u ||
        RD32(g) == 0x03219e78u || RD32(g) == 0xfac23f48u) { /* CLSID_XAudio2: 2.7 (and _Debug), 2.5, 2.6, 2.4, 2.0 (Akai Katana Shin) */
        extern u32 x2_xaudio2_create(void);
        WR32(ARG(4), x2_xaudio2_create());
        RET(0);
        return;
    }
    if (RD32(g) == 0xe436ebb3u) { /* CLSID_FilterGraph */
        extern u32 x2_dshow_create_graph(void);
        WR32(ARG(4), x2_dshow_create_graph());
        RET(0);
        return;
    }
    x2_log("CoCreateInstance({%08x-%04x-%04x-%02x%02x-...}, iid {%08x-...}) -> REGDB_E_CLASSNOTREG", RD32(g), RD16(g + 4),
           RD16(g + 6), RD8(g + 8), RD8(g + 9), RD32(iid));
    if (ARG(4)) WR32(ARG(4), 0);
    RET(0x80040154u);
}

static void CoInitialize(X2Cpu *c) { RET(0); }
static void CoFreeUnusedLibraries(X2Cpu *c) {}
static void CoTaskMemAlloc(X2Cpu *c) { RET(x2_heap_alloc(0, ARG(0) ? ARG(0) : 1, false)); }

/* BSTRs: a 4-byte byte count, then the UTF-16 text and a 0 */
static u32 bstr_new(u32 bytes) {
    u32 p = x2_heap_alloc(0, bytes + 6, true);
    WR32(p, bytes);
    return p + 4;
}
static void SysAllocString(X2Cpu *c) { /* (const OLECHAR *) */
    if (!ARG(0)) {
        RET(0);
        return;
    }
    u32 n = 0;
    while (RD16(ARG(0) + 2 * n)) n++;
    u32 b = bstr_new(2 * n);
    memcpy(X2P(b), X2P(ARG(0)), 2 * n);
    RET(b);
}
static void SysAllocStringByteLen(X2Cpu *c) { /* (const char *, UINT bytes) */
    u32 b = bstr_new(ARG(1));
    if (ARG(0)) memcpy(X2P(b), X2P(ARG(0)), ARG(1));
    RET(b);
}
static void SysFreeString(X2Cpu *c) {
    if (ARG(0)) x2_heap_free(0, ARG(0) - 4);
}
static void SysStringLen(X2Cpu *c) { RET(ARG(0) ? RD32(ARG(0) - 4) / 2 : 0); }
static void SysStringByteLen(X2Cpu *c) { RET(ARG(0) ? RD32(ARG(0) - 4) : 0); }
/* VARIANT: vt at 0, the value at 8 */
static void VariantClear(X2Cpu *c) {
    u32 v = ARG(0);
    u16 vt = RD16(v);
    if (vt == 8 && RD32(v + 8)) x2_heap_free(0, RD32(v + 8) - 4);          /* VT_BSTR */
    if ((vt == 9 || vt == 13) && RD32(v + 8)) x2_com_release(RD32(v + 8)); /* VT_DISPATCH, VT_UNKNOWN */
    WR16(v, 0);
    RET(0);
}
/* (dest, src, flags, vt): the same type only (a copy); conversions are logged */
static void VariantChangeType(X2Cpu *c) {
    u32 d = ARG(0), s = ARG(1);
    u16 vt = (u16)ARG(3);
    if (RD16(s) != vt) {
        x2_log("VariantChangeType %u -> %u not supported", RD16(s), vt);
        RET(0x80004001u);
        return;
    }
    if (d != s) memmove(X2P(d), X2P(s), 16);
    if (vt == 8 && RD32(s + 8) && d != s) { /* the copy owns its own string */
        u32 n = RD32(RD32(s + 8) - 4), b = bstr_new(n);
        memcpy(X2P(b), X2P(RD32(s + 8)), n);
        WR32(d + 8, b);
    }
    RET(0);
}
/* error objects: none */
static void GetErrorInfo(X2Cpu *c) {
    if (ARG(1)) WR32(ARG(1), 0);
    RET(1); /* S_FALSE */
}
static void SetErrorInfo(X2Cpu *c) { RET(0); }
static void CreateErrorInfo(X2Cpu *c) {
    if (ARG(0)) WR32(ARG(0), 0);
    RET(0x8007000Eu); /* E_OUTOFMEMORY */
}
/* OleRun(IUnknown *): objects we hand out are running already */
static void OleRun(X2Cpu *c) { RET(0); }

const X2Hle x2_hle_ole32[] = {
    {"CoInitialize", CoInitialize, 1},
    {"CoFreeUnusedLibraries", CoFreeUnusedLibraries, 0},
    {"CoTaskMemAlloc", CoTaskMemAlloc, 1},
    {"CoInitializeEx", CoInitializeEx, 2},
    {"CoUninitialize", CoUninitialize, 0},
    {"CoCreateInstance", CoCreateInstance, 5},
    {"CoTaskMemFree", CoTaskMemFree, 1},
    {"OleRun", OleRun, 1},
    {NULL, NULL, 0},
};

/* ---- oleaut32 (by ordinal) ---------------------------------------------------- */
static void VariantInit(X2Cpu *c) { WR16(ARG(0), 0); } /* VT_EMPTY */

const X2Hle x2_hle_oleaut32[] = {
    {"#8", VariantInit, 1},        {"#2", SysAllocString, 1},
    {"#6", SysFreeString, 1},      {"#7", SysStringLen, 1},
    {"#9", VariantClear, 1},       {"#12", VariantChangeType, 4},
    {"#149", SysStringByteLen, 1}, {"#150", SysAllocStringByteLen, 2},
    {"#200", GetErrorInfo, 2},     {"#201", SetErrorInfo, 2},
    {"#202", CreateErrorInfo, 1},  {NULL, NULL, 0},
};

/* ---- dsound (by ordinal) -------------------------------------------------------- */
/* DirectSoundCreate8(device guid, IDirectSound8 **out, outer): the same object
 * CoCreateInstance(CLSID_DirectSound8) gives */
static void DirectSoundCreate8(X2Cpu *c) {
    WR32(ARG(1), x2_dsound_create());
    RET(0);
}

/* DirectSoundEnumerateA(callback, context): the primary driver only */
static void DirectSoundEnumerate_none(X2Cpu *c) {
    static u32 name, empty;
    if (!name) {
        name = x2_galloc(32), empty = x2_galloc(4);
        memcpy(X2P(name), "Primary Sound Driver", 21);
        WR8(empty, 0);
    }
    u32 cb = ARG(0), ctx = ARG(1);
    if (cb) x2_guest_call(c, cb, 4, 0u, name, empty, ctx);
    RET(0);
}

const X2Hle x2_hle_dsound[] = {
    {"#11", DirectSoundCreate8, 3},
    {"DirectSoundCreate8", DirectSoundCreate8, 3},
    {"#1", DirectSoundCreate8, 3}, /* DirectSoundCreate (Raiden III): IDirectSound8 is a superset */
    {"DirectSoundCreate", DirectSoundCreate8, 3},
    {"#2", DirectSoundEnumerate_none, 2}, {"DirectSoundEnumerateA", DirectSoundEnumerate_none, 2},
    {NULL, NULL, 0},
};
