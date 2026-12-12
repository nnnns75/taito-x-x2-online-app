/* Imports added for Hyper Street Fighter II: The Anniversary Edition (Capcom MT Framework,
 * NESiCAxLive 2014): small kernel32 / user32 helpers, the shader constant table of D3DX, and
 * stand-ins for what an arcade cabinet does not use (clipboard, menus, certificates, XInput,
 * IME, Windows Media). */
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include "../xmath/x2m_det.h"
#include <time.h>
#include <unistd.h>

#include "../com.h"
#include "../gfx/fx.h"

void x2_host_path(const char *g, char *out, size_t n); /* k32_file.c */

static void ret0(X2Cpu *c) { RET(0); }
static void ret1(X2Cpu *c) { RET(1); }
static void ret_arg0(X2Cpu *c) { RET(ARG(0)); }
static void ret_notfound(X2Cpu *c) { RET(2); } /* ERROR_FILE_NOT_FOUND */
static void ret_arg1(X2Cpu *c) { RET(ARG(1)); }

/* ---- kernel32 ---------------------------------------------------------------------- */
static void GetStartupInfoW(X2Cpu *c) {
    memset(X2P(ARG(0)), 0, 68);
    WR32(ARG(0), 68);
}
/* MMX (3), SSE (6) and SSE2 (10): the recompiler translates them, and the game refuses to
   start without SSE2 (ERR02) */
static void IsProcessorFeaturePresent(X2Cpu *c) {
    u32 f = ARG(0);
    RET(f == 3 || f == 6 || f == 10);
}
static void GetUserDefaultLangID(X2Cpu *c) { RET(0x0411); } /* Japanese, as the cabinet */
/* VerSetConditionMask(ULONGLONG mask, DWORD type, BYTE cond): returns the mask (edx:eax) */
static void VerSetConditionMask(X2Cpu *c) {
    c->edx = ARG(1);
    RET(ARG(0));
}
static void TryEnterCriticalSection(X2Cpu *c) {
    const X2Hle *h = x2_hle_find("kernel32.dll", "EnterCriticalSection");
    if (h) h->fn(c);
    RET(1);
}
static void GlobalLock(X2Cpu *c) { RET(ARG(0)); } /* GlobalAlloc hands out plain pointers */

/* GetPrivateProfileStringA(app, key, default, out, size, file): reads the game's ini (never
 * written: WritePrivateProfileStringA is a no-op, the game folder stays untouched) */
static void GetPrivateProfileStringA(X2Cpu *c) {
    const char *app = GSTR(ARG(0)), *key = GSTR(ARG(1)), *def = GSTR(ARG(2));
    u32 out = ARG(3), size = ARG(4);
    const char *file = GSTR(ARG(5));
    char val[1024];
    snprintf(val, sizeof val, "%s", def ? def : "");
    if (app && key && file) {
        char hp[1024];
        x2_host_path(file, hp, sizeof hp);
        FILE *f = fopen(hp, "r");
        if (f) {
            char line[1024];
            bool in = false;
            while (fgets(line, sizeof line, f)) {
                char *p = line;
                while (isspace((unsigned char)*p)) p++;
                char *e = p + strlen(p);
                while (e > p && isspace((unsigned char)e[-1])) *--e = 0;
                if (*p == '[') {
                    char *q = strchr(p, ']');
                    if (q) *q = 0;
                    in = !strcasecmp(p + 1, app);
                    continue;
                }
                char *eq = strchr(p, '=');
                if (!in || !eq) continue;
                char *k = eq;
                while (k > p && isspace((unsigned char)k[-1])) k--;
                *k = 0;
                if (strcasecmp(p, key)) continue;
                char *v = eq + 1;
                while (isspace((unsigned char)*v)) v++;
                snprintf(val, sizeof val, "%s", v);
                break;
            }
            fclose(f);
        }
    }
    if (!size) { RET(0); return; }
    u32 n = (u32)strlen(val);
    if (n > size - 1) n = size - 1;
    memcpy(X2P(out), val, n);
    WR8(out + n, 0);
    RET(n);
}

/* accelerator tables are never translated: a handle that TranslateAccelerator ignores */
static void LoadAcceleratorsW(X2Cpu *c) { RET(0x5A000001u); }
static void DialogBoxParamW(X2Cpu *c) {
    x2_log("DialogBoxParamW(template %08x) skipped", ARG(1));
    RET(0xFFFFFFFFu);
}
static void CreateProcessW(X2Cpu *c) {
    char a[256] = "", b[512] = "";
    for (u32 i = 0; ARG(0) && i < sizeof a - 1 && RD16(ARG(0) + 2 * i); i++) a[i] = (char)RD16(ARG(0) + 2 * i), a[i + 1] = 0;
    for (u32 i = 0; ARG(1) && i < sizeof b - 1 && RD16(ARG(1) + 2 * i); i++) b[i] = (char)RD16(ARG(1) + 2 * i), b[i + 1] = 0;
    x2_log("CreateProcessW(\"%s\", \"%s\") refused", a, b);
    x2_set_last_error(2);
    RET(0);
}
static void GetSystemTime(X2Cpu *c) { /* SYSTEMTIME, UTC */
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm t;
    gmtime_r(&ts.tv_sec, &t);
    u32 p = ARG(0);
    WR16(p, (u16)(t.tm_year + 1900)), WR16(p + 2, (u16)(t.tm_mon + 1)), WR16(p + 4, (u16)t.tm_wday), WR16(p + 6, (u16)t.tm_mday);
    WR16(p + 8, (u16)t.tm_hour), WR16(p + 10, (u16)t.tm_min), WR16(p + 12, (u16)t.tm_sec), WR16(p + 14, (u16)(ts.tv_nsec / 1000000));
}
const X2Hle x2_hle_k32_extra[] = {
    {"GetStartupInfoW", GetStartupInfoW, 1},
    {"DecodePointer", ret_arg0, 1},
    {"EncodePointer", ret_arg0, 1},
    {"GetUserDefaultLangID", GetUserDefaultLangID, 0},
    {"HeapSetInformation", ret1, 4},
    {"IsProcessorFeaturePresent", IsProcessorFeaturePresent, 1},
    {"LocalFree", ret0, 1},
    {"GlobalLock", GlobalLock, 1},
    {"GlobalUnlock", ret1, 1},
    {"TryEnterCriticalSection", TryEnterCriticalSection, 1},
    {"VerSetConditionMask", VerSetConditionMask, 4},
    {"VerifyVersionInfoA", ret1, 4},
    {"GetPrivateProfileStringA", GetPrivateProfileStringA, 6},
    {"WritePrivateProfileStringA", ret1, 4},
    {"CopyFileA", ret1, 3},
    {"GetSystemDefaultLangID", GetUserDefaultLangID, 0},
    {"GetSystemTime", GetSystemTime, 1},
    {"CreateProcessW", CreateProcessW, 10},
    {"OpenProcess", ret0, 3},
    {NULL, NULL, 0},
};

/* ---- user32 ---------------------------------------------------------------------- */
typedef struct {
    u32 hwnd;
    char name[64];
    u32 value;
} Prop;
static Prop props[64];
static pthread_mutex_t props_lock = PTHREAD_MUTEX_INITIALIZER;
/* a property name is a string or an atom (below 0x10000) */
static void prop_name(u32 g, char out[64]) {
    if (g < 0x10000) snprintf(out, 64, "#%u", g);
    else snprintf(out, 64, "%s", GSTR(g));
}
static Prop *prop_find(u32 hwnd, const char *name, bool make) {
    Prop *free_slot = NULL;
    for (int i = 0; i < 64; i++) {
        if (props[i].hwnd == hwnd && !strcmp(props[i].name, name)) return &props[i];
        if (!props[i].hwnd && !free_slot) free_slot = &props[i];
    }
    if (make && free_slot) {
        free_slot->hwnd = hwnd;
        snprintf(free_slot->name, sizeof free_slot->name, "%s", name);
    }
    return make ? free_slot : NULL;
}
static void SetPropA(X2Cpu *c) {
    char n[64];
    prop_name(ARG(1), n);
    pthread_mutex_lock(&props_lock);
    Prop *p = prop_find(ARG(0), n, true);
    if (p) p->value = ARG(2);
    pthread_mutex_unlock(&props_lock);
    RET(p != NULL);
}
static void GetPropA(X2Cpu *c) {
    char n[64];
    prop_name(ARG(1), n);
    pthread_mutex_lock(&props_lock);
    Prop *p = prop_find(ARG(0), n, false);
    RET(p ? p->value : 0);
    pthread_mutex_unlock(&props_lock);
}
static void RemovePropA(X2Cpu *c) {
    char n[64];
    prop_name(ARG(1), n);
    pthread_mutex_lock(&props_lock);
    Prop *p = prop_find(ARG(0), n, false);
    RET(p ? p->value : 0);
    if (p) memset(p, 0, sizeof *p);
    pthread_mutex_unlock(&props_lock);
}
static void GetWindowThreadProcessId(X2Cpu *c) {
    if (ARG(1)) WR32(ARG(1), (u32)getpid());
    RET(1);
}
static void GetSystemMenu(X2Cpu *c) { RET(0x00000ABCu); } /* a menu handle nobody draws */

static void put_w(u32 g, const char *a) {
    for (; *a; a++, g += 2) WR16(g, (u16)(u8)*a);
    WR16(g, 0);
}
/* EnumDisplaySettingsW(device, mode, DEVMODEW*): a few common modes, 1920x1080 current */
static void EnumDisplaySettingsW(X2Cpu *c) {
    static const u16 modes[][2] = {{640, 480}, {800, 600}, {1024, 768}, {1280, 720}, {1280, 1024}, {1360, 768}, {1920, 1080}};
    u32 m = ARG(1), d = ARG(2), n = sizeof modes / sizeof *modes;
    u32 i = m == 0xFFFFFFFFu || m == 0xFFFFFFFEu ? n - 1 : m;
    if (i >= n) { RET(0); return; }
    put_w(d, "x2 display");
    WR16(d + 68, 220);
    WR32(d + 72, 0x5C0000u); /* DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY */
    WR32(d + 168, 32), WR32(d + 172, modes[i][0]), WR32(d + 176, modes[i][1]), WR32(d + 180, 0), WR32(d + 184, 60);
    RET(1);
}
/* EnumDisplayDevicesW(device, index, DISPLAY_DEVICEW*, flags): one primary display */
static void EnumDisplayDevicesW(X2Cpu *c) {
    u32 d = ARG(2);
    if (ARG(1)) { RET(0); return; }
    put_w(d + 4, ARG(0) ? "\\\\.\\DISPLAY1\\Monitor0" : "\\\\.\\DISPLAY1");
    put_w(d + 68, "x2 display");
    WR32(d + 324, 5); /* ATTACHED_TO_DESKTOP | PRIMARY_DEVICE */
    put_w(d + 328, "x2");
    put_w(d + 584, "");
    RET(1);
}
static void MessageBoxW(X2Cpu *c) {
    char t[256], m[512];
    u32 n = 0;
    for (u32 g = ARG(1); g && n < sizeof m - 1 && RD16(g + 2 * n); n++) m[n] = (char)RD16(g + 2 * n);
    m[n] = 0;
    n = 0;
    for (u32 g = ARG(2); g && n < sizeof t - 1 && RD16(g + 2 * n); n++) t[n] = (char)RD16(g + 2 * n);
    t[n] = 0;
    x2_log("MessageBoxW \"%s\": %s", t, m);
    RET(1); /* IDOK */
}
static void GetActiveWindow(X2Cpu *c) { RET(0x00010010u); }
extern void x2_LoadStringW(X2Cpu *c);
extern void x2_wvsprintfW(X2Cpu *c);
const X2Hle x2_hle_user32_extra[] = {
    {"EnumDisplaySettingsW", EnumDisplaySettingsW, 3},
    {"EnumDisplayDevicesW", EnumDisplayDevicesW, 4},
    {"MessageBoxW", MessageBoxW, 4},
    {"InvalidateRect", ret1, 3},
    {"LoadStringW", x2_LoadStringW, 4},
    {"GetActiveWindow", GetActiveWindow, 0},
    {"FindWindowExW", ret0, 4},
    {"LoadAcceleratorsW", LoadAcceleratorsW, 2},
    {"DialogBoxParamW", DialogBoxParamW, 5},
    {"wvsprintfW", x2_wvsprintfW, -1},
    {"SetPropA", SetPropA, 3},
    {"GetPropA", GetPropA, 2},
    {"RemovePropA", RemovePropA, 2},
    {"GetWindowThreadProcessId", GetWindowThreadProcessId, 2},
    {"LoadIconW", ret1, 2},
    {"GetSystemMenu", GetSystemMenu, 2},
    {"DeleteMenu", ret1, 3},
    {"EnableMenuItem", ret0, 3},
    {"ChangeDisplaySettingsExA", ret0, 5}, /* DISP_CHANGE_SUCCESSFUL */
    {"CloseClipboard", ret1, 0},
    {"EmptyClipboard", ret1, 0},
    {"SetClipboardData", ret_arg1, 2},
    {NULL, NULL, 0},
};

/* ---- small DLLs ------------------------------------------------------------------ */
static void GetModuleFileNameExA(X2Cpu *c) { /* (process, module, buf, size) */
    const char *p = "C:\\game\\game.exe";
    u32 cap = ARG(3), n = (u32)strlen(p);
    if (!cap) { RET(0); return; }
    if (n > cap - 1) n = cap - 1;
    memcpy(X2P(ARG(2)), p, n);
    WR8(ARG(2) + n, 0);
    RET(n);
}
/* PROCESS_MEMORY_COUNTERS: cb, faults, then sizes (a modest working set) */
static void GetProcessMemoryInfo(X2Cpu *c) {
    u32 p = ARG(1), n = ARG(2) < 40 ? ARG(2) : 40;
    memset(X2P(p), 0, n);
    WR32(p, ARG(2));
    if (n >= 16) WR32(p + 8, 256u << 20), WR32(p + 12, 128u << 20);
    if (n >= 40) WR32(p + 32, 128u << 20), WR32(p + 36, 256u << 20);
    RET(1);
}
const X2Hle x2_hle_psapi[] = {{"GetModuleFileNameExA", GetModuleFileNameExA, 4}, {"GetProcessMemoryInfo", GetProcessMemoryInfo, 3}, {NULL, NULL, 0}};
/* no AVI decoder: opening fails, the game goes on without its movie */
static void avi_fail(X2Cpu *c) {
    if (ARG(0)) WR32(ARG(0), 0);
    RET(0x80044065u); /* AVIERR_FILEOPEN */
}
const X2Hle x2_hle_avifil32[] = {{"AVIFileInit", ret0, 0}, {"AVIFileExit", ret0, 0}, {"AVIFileOpenA", avi_fail, 4},
    {"AVIFileGetStream", avi_fail, 4}, {"AVIFileInfoA", ret1, 3}, {"AVIStreamGetFrame", ret0, 2}, {"AVIStreamGetFrameOpen", ret0, 2},
    {"AVIFileRelease", ret0, 1}, {"AVIStreamRelease", ret0, 1}, {"AVIStreamGetFrameClose", ret0, 1}, {NULL, NULL, 0}};
const X2Hle x2_hle_shell32_extra[] = {{"DragAcceptFiles", ret0, 2}, {NULL, NULL, 0}};
const X2Hle x2_hle_imm32_extra[] = {
    {"ImmGetContext", ret0, 1},
    {"ImmReleaseContext", ret1, 2},
    {"ImmGetDefaultIMEWnd", ret0, 1},
    {"ImmGetCompositionStringA", ret0, 4},
    {NULL, NULL, 0},
};
static void GetAdaptersAddresses(X2Cpu *c) { RET(232); } /* ERROR_NO_DATA */
const X2Hle x2_hle_iphlpapi_extra[] = {{"GetAdaptersAddresses", GetAdaptersAddresses, 5}, {NULL, NULL, 0}};
const X2Hle x2_hle_ole32_extra[] = {{"CoSetProxyBlanket", ret0, 8}, {NULL, NULL, 0}};
const X2Hle x2_hle_advapi32_extra[] = {{"RegOpenKeyExW", ret_notfound, 5}, {NULL, NULL, 0}};
const X2Hle x2_hle_gdi32_extra[] = {{"PatBlt", ret1, 6}, {NULL, NULL, 0}};
static void timeGetDevCaps(X2Cpu *c) { WR32(ARG(0), 1), WR32(ARG(0) + 4, 1000000); RET(0); }
const X2Hle x2_hle_winmm_extra[] = {{"timeGetDevCaps", timeGetDevCaps, 2}, {NULL, NULL, 0}};
const X2Hle x2_hle_crypt32_extra[] = {
    {"CertOpenStore", ret0, 5},
    {"CertCloseStore", ret1, 2},
    {"CertFindCertificateInStore", ret0, 6},
    {"CertFreeCertificateContext", ret1, 1},
    {"CertGetNameStringA", ret0, 6},
    {NULL, NULL, 0},
};
/* gethostbyname: no host, except for Million Arthur, which reads the result unchecked: the
 * cabinet at 127.0.0.1 */
static void gethostbyname_(X2Cpu *c) {
    static u32 h;
    if (!x2_game || !x2_game->id || strcmp(x2_game->id, "arcanablood")) { RET(0); return; }
    if (!h) {
        h = x2_galloc(64); /* hostent, then its list, address and name */
        memset(X2P(h), 0, 64);
        WR32(h, h + 40);          /* h_name */
        WR32(h + 4, h + 24);      /* h_aliases: empty */
        WR16(h + 8, 2);           /* AF_INET */
        WR16(h + 10, 4);
        WR32(h + 12, h + 28);     /* h_addr_list */
        WR32(h + 28, h + 36);
        WR32(h + 36, 0x0100007fu);
        memcpy(X2P(h + 40), "cabinet", 8);
    }
    RET(h);
}
const X2Hle x2_hle_ws2_32_extra[] = {{"#52", gethostbyname_, 1}, {NULL, NULL, 0}};
/* XInput: no controller (inputs come from the cabinet's I/O board) */
static void xinput_none(X2Cpu *c) { RET(1167); } /* ERROR_DEVICE_NOT_CONNECTED */
const X2Hle x2_hle_xinput[] = {
    {"#2", xinput_none, 2}, {"XInputGetState", xinput_none, 2},
    {"#3", xinput_none, 2}, {"XInputSetState", xinput_none, 2},
    {"#4", xinput_none, 3}, {"XInputGetCapabilities", xinput_none, 3},
    {"#5", ret0, 1},        {"XInputEnable", ret0, 1},
    {NULL, NULL, 0},
};
/* Windows Media: no reader (the game's movies are optional) */
static void WMCreateSyncReader(X2Cpu *c) {
    if (ARG(2)) WR32(ARG(2), 0);
    RET(E_NOTIMPL);
}
const X2Hle x2_hle_wmvcore[] = {{"WMCreateSyncReader", WMCreateSyncReader, 3}, {NULL, NULL, 0}};
const X2Hle x2_hle_d3d9_extra[] = {{"D3DPERF_GetStatus", ret0, 0}, {"D3DPERF_SetOptions", ret0, 1}, {NULL, NULL, 0}};

/* ---- ID3DXConstantTable -------------------------------------------------------------
 * Built from the shader's CTAB. A handle is the guest address of the constant's name (D3DX
 * also accepts a name string as a handle: both are looked up). Set* write the registers
 * through the device's own Set{Vertex,Pixel}ShaderConstant{F,I,B}. */
enum { DEV_SetVSConstF = 94, DEV_SetVSConstI = 96, DEV_SetVSConstB = 98, DEV_SetPSConstF = 109, DEV_SetPSConstI = 111, DEV_SetPSConstB = 113 };
typedef struct {
    X2ComObj com;
    FxCtab ctab;
    u32 *names;   /* guest copy of each name: the handles */
    u32 buf, len; /* guest copy of the CTAB block (GetBufferPointer) */
    bool pixel;
    u32 creator, version;
    u32 scratch; /* guest scratch for converted values */
} CTab;

static int ct_find(CTab *t, u32 h) {
    if (!h) return -1;
    for (u32 i = 0; i < t->ctab.n; i++)
        if (t->names[i] == h) return (int)i;
    const char *s = GSTR(h);
    for (u32 i = 0; i < t->ctab.n; i++)
        if (!strcmp(t->ctab.c[i].name, s)) return (int)i;
    return -1;
}
static void ct_GetBufferPointer(X2Cpu *c) { RET(COM_THIS(CTab)->buf); }
static void ct_GetBufferSize(X2Cpu *c) { RET(COM_THIS(CTab)->len); }
static void ct_GetDesc(X2Cpu *c) { /* D3DXCONSTANTTABLE_DESC { Creator, Version, Constants } */
    CTab *t = COM_THIS(CTab);
    u32 d = ARG(1);
    WR32(d, t->creator);
    WR32(d + 4, t->version);
    WR32(d + 8, t->ctab.n);
    RET(S_OK);
}
static void ct_GetConstantDesc(X2Cpu *c) { /* (h, D3DXCONSTANT_DESC *, UINT *count) */
    CTab *t = COM_THIS(CTab);
    int i = ct_find(t, ARG(1));
    if (i < 0) { RET(E_FAIL); return; }
    FxConst *k = &t->ctab.c[i];
    u32 d = ARG(2);
    if (d) { /* Name, RegisterSet, RegisterIndex, RegisterCount, Class, Type, Rows, Columns, Elements, StructMembers, Bytes, DefaultValue */
        WR32(d, t->names[i]);
        WR32(d + 4, k->regset);
        WR32(d + 8, k->reg);
        WR32(d + 12, k->nregs);
        WR32(d + 16, k->cls);
        WR32(d + 20, k->type);
        WR32(d + 24, k->rows);
        WR32(d + 28, k->cols);
        WR32(d + 32, k->elements);
        WR32(d + 36, 0);
        WR32(d + 40, (u32)k->rows * k->cols * k->elements * 4u);
        WR32(d + 44, 0);
    }
    if (ARG(3)) WR32(ARG(3), 1);
    RET(S_OK);
}
static void ct_GetSamplerIndex(X2Cpu *c) {
    CTab *t = COM_THIS(CTab);
    int i = ct_find(t, ARG(1));
    RET(i >= 0 && t->ctab.c[i].regset == 3 ? t->ctab.c[i].reg : (u32)-1);
}
static void ct_GetConstant(X2Cpu *c) { /* (parent, index): top-level constants only */
    CTab *t = COM_THIS(CTab);
    RET(!ARG(1) && ARG(2) < t->ctab.n ? t->names[ARG(2)] : 0);
}
static void ct_GetConstantByName(X2Cpu *c) {
    CTab *t = COM_THIS(CTab);
    int i = ARG(1) ? -1 : ct_find(t, ARG(2));
    RET(i >= 0 ? t->names[i] : 0);
}
static void ct_GetConstantElement(X2Cpu *c) { /* elements of an array share the handle of the array */
    CTab *t = COM_THIS(CTab);
    int i = ct_find(t, ARG(1));
    RET(i >= 0 ? t->names[i] : 0);
}
static u32 dev_call(X2Cpu *c, u32 dev, int slot, u32 a, u32 b, u32 d) {
    return x2_guest_call(c, RD32(RD32(dev) + 4u * (u32)slot), 4, dev, a, b, d);
}
/* writes `n` floats (or ints / bools) from host memory to the constant's registers */
static void ct_write(X2Cpu *c, CTab *t, u32 dev, int i, const float *f, u32 nfloats) {
    FxConst *k = &t->ctab.c[i];
    u32 regs = (nfloats + 3) / 4;
    if (regs > k->nregs) regs = k->nregs;
    if (!regs) return;
    if (!t->scratch) t->scratch = x2_galloc(4096 * 4);
    if (regs > 1024) regs = 1024;
    u32 *g = (u32 *)X2P(t->scratch);
    memset(g, 0, regs * 16);
    for (u32 j = 0; j < nfloats && j < regs * 4; j++) {
        if (k->regset == 2) memcpy(&g[j], &f[j], 4);
        else g[j] = (u32)(int)f[j]; /* int4 and bool registers take integers */
    }
    if (k->regset == 0) { /* bools: one per register */
        for (u32 j = 0; j < regs; j++) g[j] = f[j] != 0.0f;
        dev_call(c, dev, t->pixel ? DEV_SetPSConstB : DEV_SetVSConstB, k->reg, t->scratch, regs);
    } else if (k->regset == 1) dev_call(c, dev, t->pixel ? DEV_SetPSConstI : DEV_SetVSConstI, k->reg, t->scratch, regs);
    else if (k->regset == 2) dev_call(c, dev, t->pixel ? DEV_SetPSConstF : DEV_SetVSConstF, k->reg, t->scratch, regs);
}
static float *grab(u32 g, u32 n) {
    float *f = calloc(n ? n : 1, sizeof *f);
    if (g) memcpy(f, X2P(g), n * 4);
    return f;
}
static void ct_set_floats(X2Cpu *c, u32 h, u32 src, u32 n) {
    CTab *t = COM_THIS(CTab);
    int i = ct_find(t, h);
    if (i < 0) { RET(E_FAIL); return; }
    float *f = grab(src, n);
    ct_write(c, t, ARG(1), i, f, n);
    free(f);
    RET(S_OK);
}
static void ct_set_ints(X2Cpu *c, u32 h, u32 src, u32 n, bool to_float) { /* int / bool arrays */
    CTab *t = COM_THIS(CTab);
    int i = ct_find(t, h);
    if (i < 0) { RET(E_FAIL); return; }
    float *f = calloc(n ? n : 1, sizeof *f);
    for (u32 j = 0; j < n; j++) f[j] = (float)(int32_t)RD32(src + 4 * j);
    (void)to_float;
    ct_write(c, t, ARG(1), i, f, n);
    free(f);
    RET(S_OK);
}
static void ct_SetDefaults(X2Cpu *c) { RET(S_OK); }
static void ct_SetValue(X2Cpu *c) { ct_set_floats(c, ARG(2), ARG(3), ARG(4) / 4); } /* (dev, h, data, bytes) */
static void ct_SetBool(X2Cpu *c) { /* (dev, h, BOOL) */
    u32 v = ARG(3), g = x2_galloc(4);
    WR32(g, v);
    ct_set_ints(c, ARG(2), g, 1, false);
}
static void ct_SetBoolArray(X2Cpu *c) { ct_set_ints(c, ARG(2), ARG(3), ARG(4), false); }
static void ct_SetInt(X2Cpu *c) {
    u32 g = x2_galloc(4);
    WR32(g, ARG(3));
    ct_set_ints(c, ARG(2), g, 1, false);
}
static void ct_SetIntArray(X2Cpu *c) { ct_set_ints(c, ARG(2), ARG(3), ARG(4), false); }
static void ct_SetFloat(X2Cpu *c) {
    u32 g = x2_galloc(4);
    WR32(g, ARG(3));
    ct_set_floats(c, ARG(2), g, 1);
}
static void ct_SetFloatArray(X2Cpu *c) { ct_set_floats(c, ARG(2), ARG(3), ARG(4)); }
static void ct_SetVector(X2Cpu *c) { ct_set_floats(c, ARG(2), ARG(3), 4); }
static void ct_SetVectorArray(X2Cpu *c) { ct_set_floats(c, ARG(2), ARG(3), ARG(4) * 4); }
/* matrices: D3DX stores row-major matrices transposed for column-major registers (the
   compiler default); a constant of class MATRIX_ROWS takes them as they are */
static void ct_matrices(X2Cpu *c, u32 h, u32 src, u32 count, bool transpose_in, bool pointers) {
    CTab *t = COM_THIS(CTab);
    int i = ct_find(t, h);
    if (i < 0) { RET(E_FAIL); return; }
    FxConst *k = &t->ctab.c[i];
    bool cols = k->cls == FXC_MATRIX_COLUMNS;
    u32 r = k->rows ? k->rows : 4, cl = k->cols ? k->cols : 4;
    u32 per = cols ? cl : r; /* registers per matrix */
    float *out = calloc(count * per * 4 + 4, sizeof *out);
    for (u32 m = 0; m < count; m++) {
        u32 ms = pointers ? RD32(src + 4 * m) : src + 64 * m;
        float a[16];
        memcpy(a, X2P(ms), 64);
        if (transpose_in) { float b[16]; for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) b[x * 4 + y] = a[y * 4 + x]; memcpy(a, b, 64); }
        for (u32 reg = 0; reg < per; reg++)
            for (u32 comp = 0; comp < 4; comp++)
                out[(m * per + reg) * 4 + comp] = cols ? a[comp * 4 + reg] : a[reg * 4 + comp];
    }
    ct_write(c, t, ARG(1), i, out, count * per * 4);
    free(out);
    RET(S_OK);
}
static void ct_SetMatrix(X2Cpu *c) { ct_matrices(c, ARG(2), ARG(3), 1, false, false); }
static void ct_SetMatrixArray(X2Cpu *c) { ct_matrices(c, ARG(2), ARG(3), ARG(4), false, false); }
static void ct_SetMatrixPointerArray(X2Cpu *c) { ct_matrices(c, ARG(2), ARG(3), ARG(4), false, true); }
static void ct_SetMatrixTranspose(X2Cpu *c) { ct_matrices(c, ARG(2), ARG(3), 1, true, false); }
static void ct_SetMatrixTransposeArray(X2Cpu *c) { ct_matrices(c, ARG(2), ARG(3), ARG(4), true, false); }
static void ct_SetMatrixTransposePointerArray(X2Cpu *c) { ct_matrices(c, ARG(2), ARG(3), ARG(4), true, true); }

static void ct_destroy(X2ComObj *o) {
    CTab *t = (CTab *)o;
    fx_ctab_free(&t->ctab);
    free(t->names);
    free(t);
}
static const X2Method ct_methods[] = {
    {"QueryInterface", x2_com_QueryInterface_self, 3},
    {"AddRef", x2_com_AddRef, 1},
    {"Release", x2_com_Release, 1},
    {"GetBufferPointer", ct_GetBufferPointer, 1},
    {"GetBufferSize", ct_GetBufferSize, 1},
    {"GetDesc", ct_GetDesc, 2},
    {"GetConstantDesc", ct_GetConstantDesc, 4},
    {"GetSamplerIndex", ct_GetSamplerIndex, 2},
    {"GetConstant", ct_GetConstant, 3},
    {"GetConstantByName", ct_GetConstantByName, 3},
    {"GetConstantElement", ct_GetConstantElement, 3},
    {"SetDefaults", ct_SetDefaults, 2},
    {"SetValue", ct_SetValue, 5},
    {"SetBool", ct_SetBool, 4},
    {"SetBoolArray", ct_SetBoolArray, 5},
    {"SetInt", ct_SetInt, 4},
    {"SetIntArray", ct_SetIntArray, 5},
    {"SetFloat", ct_SetFloat, 4},
    {"SetFloatArray", ct_SetFloatArray, 5},
    {"SetVector", ct_SetVector, 4},
    {"SetVectorArray", ct_SetVectorArray, 5},
    {"SetMatrix", ct_SetMatrix, 4},
    {"SetMatrixArray", ct_SetMatrixArray, 5},
    {"SetMatrixPointerArray", ct_SetMatrixPointerArray, 5},
    {"SetMatrixTranspose", ct_SetMatrixTranspose, 4},
    {"SetMatrixTransposeArray", ct_SetMatrixTransposeArray, 5},
    {"SetMatrixTransposePointerArray", ct_SetMatrixTransposePointerArray, 5},
};

/* the shader's length in tokens: up to the end token */
static u32 shader_tokens(u32 g) {
    u32 n = 1;
    while (n < (1u << 20)) {
        u32 t = RD32(g + 4 * n);
        if (t == 0x0000FFFFu) return n + 1;
        if ((t & 0xFFFF) == 0xFFFE) n += 1 + (t >> 16);
        else n++;
    }
    return n;
}
/* D3DXGetShaderConstantTable(const DWORD *pFunction, LPD3DXCONSTANTTABLE *ppConstantTable) */
static void D3DXGetShaderConstantTable(X2Cpu *c) {
    u32 code = ARG(0), out = ARG(1);
    if (!code || !out) { RET(0x8876086Cu); return; } /* D3DERR_INVALIDCALL */
    u32 n = shader_tokens(code);
    const uint32_t *tok = (const uint32_t *)X2P(code);
    CTab *t = calloc(1, sizeof *t);
    if (!fx_parse_ctab(tok, n, &t->ctab)) memset(&t->ctab, 0, sizeof t->ctab);
    t->pixel = (tok[0] & 0xFFFF0000u) == 0xFFFF0000u;
    t->version = tok[0];
    t->names = calloc(t->ctab.n ? t->ctab.n : 1, sizeof *t->names);
    for (u32 i = 0; i < t->ctab.n; i++) t->names[i] = x2_gstrdup(t->ctab.c[i].name);
    /* the CTAB comment block itself, for GetBufferPointer */
    for (u32 i = 1; i < n;) {
        u32 tk = tok[i];
        if ((tk & 0xFFFF) != 0xFFFE) break;
        u32 len = tk >> 16;
        if (tok[i + 1] == 0x42415443u) {
            t->len = (len - 1) * 4;
            t->buf = x2_galloc(t->len ? t->len : 4);
            memcpy(X2P(t->buf), &tok[i + 2], t->len);
            u32 creator_off;
            memcpy(&creator_off, (const uint8_t *)&tok[i + 2] + 4, 4);
            t->creator = creator_off < t->len ? t->buf + creator_off : 0;
            break;
        }
        i += 1 + len;
    }
    static u32 vt;
    if (!vt) vt = x2_com_vtable("ID3DXConstantTable", ct_methods, (int)(sizeof ct_methods / sizeof *ct_methods));
    t->com.destroy = ct_destroy;
    WR32(out, x2_com_wrap(&t->com, vt, "ID3DXConstantTable"));
    RET(S_OK);
}
/* D3DXGetShaderOutputSemantics(pFunction, pSemantics, pCount): none reported */
static void D3DXGetShaderOutputSemantics(X2Cpu *c) {
    if (ARG(2)) WR32(ARG(2), 0);
    RET(S_OK);
}
/* D3DXVec3TransformCoordArray(out, outstride, in, instride, m, n) */
static void D3DXVec3TransformCoordArray(X2Cpu *c) {
    float m[16];
    memcpy(m, X2P(ARG(4)), 64);
    for (u32 i = 0; i < ARG(5); i++) {
        float v[3], o[4];
        memcpy(v, X2P(ARG(2) + i * ARG(3)), 12);
        for (int k = 0; k < 4; k++) o[k] = v[0] * m[k] + v[1] * m[4 + k] + v[2] * m[8 + k] + m[12 + k];
        if (o[3] != 0) for (int k = 0; k < 3; k++) o[k] /= o[3];
        memcpy(X2P(ARG(0) + i * ARG(1)), o, 12);
    }
    RET(ARG(0));
}
static void D3DXQuaternionRotationAxis(X2Cpu *c) { /* (out, axis, angle) */
    float v[3], a = ARGF(2), q[4];
    memcpy(v, X2P(ARG(1)), 12);
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]), s = sinf(a / 2);
    if (l > 0) v[0] /= l, v[1] /= l, v[2] /= l;
    q[0] = v[0] * s, q[1] = v[1] * s, q[2] = v[2] * s, q[3] = cosf(a / 2);
    memcpy(X2P(ARG(0)), q, 16);
    RET(ARG(0));
}
static void D3DXQuaternionRotationMatrix(X2Cpu *c) { /* (out, m): row-vector matrices as D3DX */
    float m[16], q[4];
    memcpy(m, X2P(ARG(1)), 64);
#define M(r, k) m[4 * (r) + (k)]
    float tr = M(0, 0) + M(1, 1) + M(2, 2);
    if (tr > 0) {
        float s = sqrtf(tr + 1) * 2;
        q[3] = 0.25f * s, q[0] = (M(1, 2) - M(2, 1)) / s, q[1] = (M(2, 0) - M(0, 2)) / s, q[2] = (M(0, 1) - M(1, 0)) / s;
    } else if (M(0, 0) > M(1, 1) && M(0, 0) > M(2, 2)) {
        float s = sqrtf(1 + M(0, 0) - M(1, 1) - M(2, 2)) * 2;
        q[3] = (M(1, 2) - M(2, 1)) / s, q[0] = 0.25f * s, q[1] = (M(0, 1) + M(1, 0)) / s, q[2] = (M(2, 0) + M(0, 2)) / s;
    } else if (M(1, 1) > M(2, 2)) {
        float s = sqrtf(1 + M(1, 1) - M(0, 0) - M(2, 2)) * 2;
        q[3] = (M(2, 0) - M(0, 2)) / s, q[0] = (M(0, 1) + M(1, 0)) / s, q[1] = 0.25f * s, q[2] = (M(1, 2) + M(2, 1)) / s;
    } else {
        float s = sqrtf(1 + M(2, 2) - M(0, 0) - M(1, 1)) * 2;
        q[3] = (M(0, 1) - M(1, 0)) / s, q[0] = (M(2, 0) + M(0, 2)) / s, q[1] = (M(1, 2) + M(2, 1)) / s, q[2] = 0.25f * s;
    }
#undef M
    memcpy(X2P(ARG(0)), q, 16);
    RET(ARG(0));
}
const X2Hle x2_hle_d3dx9_extra[] = {
    {"D3DXVec3TransformCoordArray", D3DXVec3TransformCoordArray, 6},
    {"D3DXQuaternionRotationAxis", D3DXQuaternionRotationAxis, 3},
    {"D3DXQuaternionRotationMatrix", D3DXQuaternionRotationMatrix, 2},
    {"D3DXGetShaderConstantTable", D3DXGetShaderConstantTable, 2},
    {"D3DXGetShaderOutputSemantics", D3DXGetShaderOutputSemantics, 3},
    {NULL, NULL, 0},
};
