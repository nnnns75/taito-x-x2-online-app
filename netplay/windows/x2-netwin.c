/* x2-netwin : correctif du son (grésillement) et jeu en ligne (netplay « lockstep » à délai) pour Type X Recomp 0.7.6 sous Windows.
 * Même protocole que la section (9) de x2-utf8fix.c (Linux / Steam Deck) : une console Windows et
 * une console Linux peuvent jouer ensemble.
 *
 * Chargement : ce fichier devient kit/bin/libz-1.dll ; la vraie zlib est renommée libz-x2.dll et
 * toutes ses fonctions y sont renvoyées (exports « forwardés », voir libz-1.def). x2-player.exe
 * charge libz-1.dll au démarrage : DllMain installe alors les crochets, comme LD_PRELOAD sous Linux.
 * Les fonctions internes de x2-player.exe sont trouvées par sa table de symboles COFF.
 *
 * Réglages (champ « Environnement » du jeu dans le launcher, une ligne chacun) :
 *   X2NET_MODE=host | join     héberger (joueur 1) ou rejoindre (joueur 2)
 *   X2NET_PEER=adresse[:port]  l'autre console (obligatoire pour rejoindre)
 *   X2NET_PORT=7200            port UDP local
 *   X2NET_DELAY=3              délai en images de CE joueur (0-15) ; sans lui, l'invité prend celui de l'hôte
 *
 * Construction (clang + lld, sans bibliothèque C) : voir build.sh. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef long long s64;
typedef int s32;
typedef u64 uptr;
typedef void *HANDLE;
#define WINAPI __attribute__((ms_abi))
#define NULL ((void *)0)

/* ---- petite bibliothèque C ------------------------------------------------------------------ */
void *memcpy(void *d, const void *s, u64 n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, u64 n) { u8 *a = d; while (n--) *a++ = (u8)c; return d; }
static u64 slen(const char *s) { u64 n = 0; while (s[n]) n++; return n; }
static int scmp(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return (u8)*a - (u8)*b; }
static int sicmp_end(const char *s, const char *end) { /* s finit par end (sans casse) ? */
    u64 a = slen(s), b = slen(end);
    if (b > a) return 0;
    for (u64 i = 0; i < b; i++) {
        char x = s[a - b + i], y = end[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
    }
    return 1;
}
static int satoi(const char *s) { int n = 0, neg = 0; while (*s == ' ') s++; if (*s == '-') neg = 1, s++; while (*s >= '0' && *s <= '9') n = n * 10 + (*s++ - '0'); return neg ? -n : n; }

/* ---- accès à kernel32 sans bibliothèque d'importation ------------------------------------------- */
typedef void *(WINAPI *GetProcAddress_t)(void *, const char *);
typedef void *(WINAPI *LoadLibraryA_t)(const char *);
static GetProcAddress_t pGetProcAddress;
static LoadLibraryA_t pLoadLibraryA;
static void *k32;
static void *find_export(u8 *base, const char *name) { /* table d'exportation d'un module chargé */
    u32 pe = *(u32 *)(base + 0x3c);
    u32 rva = *(u32 *)(base + pe + 24 + 112);
    u32 *f = (u32 *)(base + rva);
    u32 nn = f[6], *funcs = (u32 *)(base + f[7]), *names = (u32 *)(base + f[8]);
    u16 *ords = (u16 *)(base + f[9]);
    for (u32 i = 0; i < nn; i++)
        if (!scmp((char *)base + names[i], name)) return base + funcs[ords[i]];
    return NULL;
}
static void *kernel32_base(void) { /* PEB -> liste des modules chargés : ntdll, kernel32... */
    u8 *peb;
    __asm__("movq %%gs:0x60, %0" : "=r"(peb));
    u8 *ldr = *(u8 **)(peb + 0x18);
    u8 *head = ldr + 0x10, *e = *(u8 **)head; /* InLoadOrderModuleList */
    for (; e != head; e = *(u8 **)e) {
        u16 len = *(u16 *)(e + 0x58);
        u16 *name = *(u16 **)(e + 0x60);
        char n[64];
        int k = 0;
        for (; k < len / 2 && k < 63; k++) n[k] = (char)name[k];
        n[k] = 0;
        if (sicmp_end(n, "kernel32.dll") && slen(n) == 12) return *(void **)(e + 0x30);
    }
    return NULL;
}
static void *K(const char *name) { return pGetProcAddress(k32, name); }

/* kernel32 */
static int(WINAPI *pVirtualProtect)(void *, u64, u32, u32 *);
static int(WINAPI *pFlushInstructionCache)(HANDLE, const void *, u64);
static HANDLE(WINAPI *pGetCurrentProcess)(void);
static void *(WINAPI *pGetModuleHandleA)(const char *);
static u32(WINAPI *pGetModuleFileNameA)(void *, char *, u32);
static HANDLE(WINAPI *pCreateFileA)(const char *, u32, u32, void *, u32, u32, HANDLE);
static int(WINAPI *pReadFile)(HANDLE, void *, u32, u32 *, void *);
static u32(WINAPI *pGetFileSize)(HANDLE, u32 *);
static int(WINAPI *pCloseHandle)(HANDLE);
static void *(WINAPI *pVirtualAlloc)(void *, u64, u32, u32);
static int(WINAPI *pVirtualFree)(void *, u64, u32);
static u32(WINAPI *pGetEnvironmentVariableA)(const char *, char *, u32);
static HANDLE(WINAPI *pGetStdHandle)(u32);
static int(WINAPI *pWriteFile)(HANDLE, const void *, u32, u32 *, void *);
static HANDLE(WINAPI *pCreateThread)(void *, u64, u32(WINAPI *)(void *), void *, u32, u32 *);
static int(WINAPI *pQueryPerformanceCounter)(s64 *);
static int(WINAPI *pQueryPerformanceFrequency)(s64 *);
static void(WINAPI *pAcquireSRWLockExclusive)(void *);
static void(WINAPI *pReleaseSRWLockExclusive)(void *);
static int(WINAPI *pSleepConditionVariableSRW)(void *, void *, u32, u32);
static void(WINAPI *pWakeAllConditionVariable)(void *);
static char *(WINAPI *pGetCommandLineA)(void);
static u32(WINAPI *pGetTickCount)(void);
static u32(WINAPI *pGetCurrentThreadId)(void);
static void(WINAPI *pSleep)(u32);
static int(WINAPI *pSwitchToThread)(void);
/* ws2_32 (chargée plus tard, hors du verrou du chargeur) */
static int(WINAPI *pWSAStartup)(u16, void *);
static u64(WINAPI *psocket)(int, int, int);
static int(WINAPI *pbind)(u64, const void *, int);
static int(WINAPI *psendto)(u64, const void *, int, int, const void *, int);
static int(WINAPI *precvfrom)(u64, void *, int, int, void *, int *);
static int(WINAPI *pgetaddrinfo)(const char *, const char *, const void *, void **);
static void(WINAPI *pfreeaddrinfo)(void *);
static int(WINAPI *pclosesocket)(u64);
static int(WINAPI *pWSAIoctl)(u64, u32, void *, u32, void *, u32, u32 *, void *, void *);

static int load_kernel32(void) {
    k32 = kernel32_base();
    if (!k32) return 0;
    pGetProcAddress = (GetProcAddress_t)find_export(k32, "GetProcAddress");
    pLoadLibraryA = (LoadLibraryA_t)find_export(k32, "LoadLibraryA");
    if (!pGetProcAddress || !pLoadLibraryA) return 0;
#define GET(v, n) if (!(*(void **)&v = K(n))) return 0
    GET(pVirtualProtect, "VirtualProtect"); GET(pFlushInstructionCache, "FlushInstructionCache");
    GET(pGetCurrentProcess, "GetCurrentProcess"); GET(pGetModuleHandleA, "GetModuleHandleA");
    GET(pGetModuleFileNameA, "GetModuleFileNameA"); GET(pCreateFileA, "CreateFileA"); GET(pReadFile, "ReadFile");
    GET(pGetFileSize, "GetFileSize"); GET(pCloseHandle, "CloseHandle"); GET(pVirtualAlloc, "VirtualAlloc");
    GET(pVirtualFree, "VirtualFree"); GET(pGetEnvironmentVariableA, "GetEnvironmentVariableA");
    GET(pGetStdHandle, "GetStdHandle"); GET(pWriteFile, "WriteFile"); GET(pCreateThread, "CreateThread");
    GET(pQueryPerformanceCounter, "QueryPerformanceCounter"); GET(pQueryPerformanceFrequency, "QueryPerformanceFrequency");
    GET(pAcquireSRWLockExclusive, "AcquireSRWLockExclusive"); GET(pReleaseSRWLockExclusive, "ReleaseSRWLockExclusive");
    GET(pSleepConditionVariableSRW, "SleepConditionVariableSRW"); GET(pWakeAllConditionVariable, "WakeAllConditionVariable");
    GET(pGetCommandLineA, "GetCommandLineA"); GET(pGetTickCount, "GetTickCount");
    GET(pGetCurrentThreadId, "GetCurrentThreadId"); GET(pSleep, "Sleep"); GET(pSwitchToThread, "SwitchToThread");
    return 1;
}
static int load_ws2(void) {
    void *w = pLoadLibraryA("ws2_32.dll");
    if (!w) return 0;
#define GETW(v, n) if (!(*(void **)&v = pGetProcAddress(w, n))) return 0
    GETW(pWSAStartup, "WSAStartup"); GETW(psocket, "socket"); GETW(pbind, "bind"); GETW(psendto, "sendto");
    GETW(precvfrom, "recvfrom"); GETW(pgetaddrinfo, "getaddrinfo"); GETW(pfreeaddrinfo, "freeaddrinfo");
    GETW(pclosesocket, "closesocket"); GETW(pWSAIoctl, "WSAIoctl");
    u8 wsa[512];
    return pWSAStartup(0x202, wsa) == 0;
}

/* ---- journal (sortie d'erreur, lue par le launcher) ---------------------------------------- */
typedef __builtin_va_list va_list;
static void xlog(const char *fmt, ...) {
    char out[512];
    u32 n = 0;
    va_list ap;
    __builtin_va_start(ap, fmt);
    for (const char *p = fmt; *p && n < sizeof out - 24; p++) {
        if (*p != '%') { out[n++] = *p; continue; }
        p++;
        int width = 0, zero = 0;
        if (*p == '0') zero = 1, p++;
        while (*p >= '0' && *p <= '9') width = width * 10 + (*p++ - '0');
        int ll = 0;
        while (*p == 'l') ll++, p++;
        if (*p == 's') {
            const char *s = __builtin_va_arg(ap, const char *);
            if (!s) s = "(null)";
            while (*s && n < sizeof out - 24) out[n++] = *s++;
        } else if (*p == 'u' || *p == 'd' || *p == 'x') {
            u64 v;
            int neg = 0;
            if (*p == 'd') { s64 x = ll ? __builtin_va_arg(ap, s64) : __builtin_va_arg(ap, int); if (x < 0) neg = 1, x = -x; v = (u64)x; }
            else v = ll ? __builtin_va_arg(ap, u64) : __builtin_va_arg(ap, u32);
            char tmp[24];
            int k = 0, base = *p == 'x' ? 16 : 10;
            do { tmp[k++] = "0123456789abcdef"[v % base]; v /= base; } while (v);
            if (neg) out[n++] = '-';
            while (k < width) tmp[k++] = zero ? '0' : ' ';
            while (k) out[n++] = tmp[--k];
        } else if (*p == '%') out[n++] = '%';
        else if (!*p) break;
    }
    __builtin_va_end(ap);
    out[n++] = '\n';
    u32 w;
    pWriteFile(pGetStdHandle((u32)-12), out, n, &w, NULL);
}
static int env(const char *name, char *buf, u32 size) {
    u32 n = pGetEnvironmentVariableA(name, buf, size);
    if (!n || n >= size) { buf[0] = 0; return 0; }
    return 1;
}

/* ---- symboles de x2-player.exe (table COFF) -------------------------------------------------- */
static u8 *exe;
static int find_symbols(const char **names, uptr *addrs, int n) {
    char path[1024];
    if (!pGetModuleFileNameA(NULL, path, sizeof path)) return 0;
    HANDLE f = pCreateFileA(path, 0x80000000 /* GENERIC_READ */, 1 /* FILE_SHARE_READ */, NULL, 3 /* OPEN_EXISTING */, 0, NULL);
    if (f == (HANDLE)-1) return 0;
    u32 size = pGetFileSize(f, NULL), got = 0;
    u8 *img = pVirtualAlloc(NULL, size, 0x3000, 4);
    int ok = img && pReadFile(f, img, size, &got, NULL) && got == size;
    pCloseHandle(f);
    int found = 0;
    if (ok) {
        u32 pe = *(u32 *)(img + 0x3c);
        u32 symtab = *(u32 *)(img + pe + 12), nsym = *(u32 *)(img + pe + 16);
        u16 nsec = *(u16 *)(img + pe + 6), optsz = *(u16 *)(img + pe + 20);
        u8 *sec = img + pe + 24 + optsz;
        const char *strtab = (const char *)(img + symtab + nsym * 18);
        if (symtab && symtab + nsym * 18 <= size) {
            for (u32 i = 0; i < nsym; i++) {
                u8 *s = img + symtab + i * 18;
                char shortname[9];
                const char *name;
                if (*(u32 *)s == 0) name = strtab + *(u32 *)(s + 4);
                else { memcpy(shortname, s, 8); shortname[8] = 0; name = shortname; }
                u32 value = *(u32 *)(s + 8);
                s32 secno = *(short *)(s + 12);
                u8 naux = s[17];
                if (secno > 0 && secno <= nsec)
                    for (int j = 0; j < n; j++)
                        if (!addrs[j] && !scmp(name, names[j])) {
                            addrs[j] = (uptr)exe + *(u32 *)(sec + (secno - 1) * 40 + 12) + value;
                            found++;
                        }
                i += naux;
            }
        }
    }
    if (img) pVirtualFree(img, 0, 0x8000);
    return found == n;
}
static int jump_to(uptr fn, void *target) {
    u8 code[12] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0}; /* movabs rax, cible ; jmp rax */
    uptr t = (uptr)target;
    memcpy(code + 2, &t, 8);
    u32 old;
    if (!pVirtualProtect((void *)fn, 12, 0x40 /* PAGE_EXECUTE_READWRITE */, &old)) return 0;
    memcpy((void *)fn, code, 12);
    pVirtualProtect((void *)fn, 12, old, &old);
    pFlushInstructionCache(pGetCurrentProcess(), (void *)fn, 12);
    return 1;
}

/* ---- netplay (identique à x2-utf8fix.c, section 9) ------------------------------------------ */
typedef struct { u32 eax, ecx, edx, ebx, esp; } CpuHead;
typedef void (*HostFn)(void *cpu);
#define NP_MAGIC 0x504e3258u
#define NP_VER 1
#define NP_RING 4096
#define NP_CHK 120
enum { NP_HELLO = 1, NP_INPUT = 2, NP_BYE = 3, NP_PROFILE = 4, NP_RESULT = 5 };
typedef struct __attribute__((packed)) {
    u32 magic;
    u8 type, side;
    u16 ver;
    u32 a, b, c, d;
    u32 first;
    u8 n;
    u32 in[64];
} NpPkt;
#define NP_HDR ((int)(sizeof(NpPkt) - 64 * sizeof(u32)))
typedef struct { u16 family, port; u32 addr; u8 zero[8]; } SockIn;

static int net_on, np_side, np_state, np_have_peer, np_got_hello, np_peer_ok, np_desync, np_goketsuji, np_once_done;
static u64 np_fd = ~0ull;
static SockIn np_peer;
static u32 np_delay = 3, np_seed, np_seeds, np_game, np_cfg, np_port = 7200;
static int np_delay_set; /* X2NET_DELAY donné : ce joueur garde son délai */
static char np_peer_str[256];
static void *np_lock, *np_cond, *np_once_lock; /* SRWLOCK / CONDITION_VARIABLE (un pointeur, à zéro) */
static u32 np_local[NP_RING], np_remote[NP_RING];
static u64 np_lnext, np_rnext, np_peer_need, np_last_rx, np_connected_at;
static volatile u32 np_local_now;
static struct { u32 f, h; } np_chk_l[64], np_chk_r[64];
static u8 *np_sys, **np_mem;
static u16 *np_sw, *np_coins;
static u8 *np_cprev[2];
static void *np_jvs_lock;
static s64 *np_off, *np_last_present;
static u64 *np_frames;
static u64 (*np_time)(void);
static HostFn np_tick;
static const void **np_game_var;
static int (*p_mutex_lock)(void *), (*p_mutex_unlock)(void *);
static s64 qpf;

static void lock(void) { pAcquireSRWLockExclusive(&np_lock); }
static void unlock(void) { pReleaseSRWLockExclusive(&np_lock); }
static u64 np_now(void) { s64 c; pQueryPerformanceCounter(&c); return (u64)(c / qpf) * 1000000000ull + (u64)(c % qpf) * 1000000000ull / (u64)qpf; }
static u32 rd32(u32 a) { u32 v; memcpy(&v, *np_mem + a, 4); return v; }

static void jvs_write_state(u8 sys, u16 p1, u16 p2, int c1, int c2) {
    p_mutex_lock(np_jvs_lock);
    *np_sys = sys;
    np_sw[0] = p1;
    np_sw[1] = p2;
    int c[2] = {c1, c2};
    for (int i = 0; i < 2; i++) {
        if (c[i] && !*np_cprev[i]) np_coins[i]++;
        *np_cprev[i] = (u8)(c[i] != 0);
    }
    p_mutex_unlock(np_jvs_lock);
}
static void np_jvs_set(u8 sys, u16 p1, u16 p2, u8 c1, u8 c2) { /* remplace jvs_set_inputs */
    if (net_on && np_state < 2) {
        np_local_now = (u32)(p1 | p2) | (u32)(c1 || c2) << 16 | (u32)sys << 24;
        return;
    }
    jvs_write_state(sys, p1, p2, c1, c2);
}
static void np_sendto(NpPkt *p, int n) {
    if (np_fd == ~0ull || !np_have_peer) return;
    p->magic = NP_MAGIC;
    p->side = (u8)np_side;
    p->ver = NP_VER;
    psendto(np_fd, p, NP_HDR + n * 4, 0, &np_peer, sizeof np_peer);
}
static void np_hello(void) {
    NpPkt p;
    memset(&p, 0, sizeof p);
    p.type = NP_HELLO;
    p.a = np_game;
    p.b = np_seed;
    p.c = np_delay;
    p.d = (u32)np_got_hello;
    p.first = np_cfg;
    np_sendto(&p, 0);
}
static void np_send_inputs(void) {
    NpPkt p;
    memset(&p, 0, sizeof p);
    p.type = NP_INPUT;
    u64 from = np_peer_need, cnt = np_lnext > from ? np_lnext - from : 0;
    if (cnt > 64) cnt = 64;
    p.first = (u32)from;
    p.n = (u8)cnt;
    for (u64 i = 0; i < cnt; i++) p.in[i] = np_local[(from + i) % NP_RING];
    p.b = (u32)np_rnext;
    for (int k = 0; k < 64; k++)
        if (np_chk_l[k].f > p.c) p.c = np_chk_l[k].f, p.d = np_chk_l[k].h;
    np_sendto(&p, (int)cnt);
}
static void np_compare(u32 f) {
    int k = (int)(f / NP_CHK % 64);
    if (f && np_chk_l[k].f == f && np_chk_r[k].f == f && np_chk_l[k].h != np_chk_r[k].h && !np_desync) {
        np_desync = 1;
        xlog("[x2-net] DÉSYNCHRONISATION à l'image %u : les deux parties ne sont plus identiques, relancez le jeu des deux côtés", f);
    }
}
static u16 bswap16(u16 v) { return (u16)(v >> 8 | v << 8); }
static void rk_rx(const NpPkt *p);
static void rk_frame(u64 n);
static u32 WINAPI np_rx(void *arg) {
    (void)arg;
    for (;;) {
        NpPkt p;
        SockIn src;
        int sl = sizeof src;
        int r = precvfrom(np_fd, &p, sizeof p, 0, &src, &sl);
        if (r < NP_HDR || p.magic != NP_MAGIC || p.side == np_side || p.side < 1 || p.side > 2) {
            if (r < 0) { u32 t0 = pGetTickCount(); while (pGetTickCount() - t0 < 5) __builtin_ia32_pause(); }
            continue;
        }
        lock();
        if (p.ver != NP_VER) {
            if (np_state == 0) xlog("[x2-net] l'autre console a une autre version du correctif (%u, ici %u)", p.ver, NP_VER);
            unlock();
            continue;
        }
        if (!np_have_peer || np_peer.addr != src.addr || np_peer.port != src.port) {
            if (np_state == 0)
                xlog("[x2-net] contact avec %u.%u.%u.%u:%u", src.addr & 255, src.addr >> 8 & 255, src.addr >> 16 & 255, src.addr >> 24, bswap16(src.port));
            np_peer = src;
            np_have_peer = 1;
        }
        np_last_rx = np_now();
        if (p.type == NP_HELLO) {
            static int warned;
            if (p.a != np_game) {
                if (np_state == 0 && !warned++) xlog("[x2-net] l'autre console lance un autre jeu ou une autre version");
            } else if (p.first != np_cfg) {
                if (np_state == 0 && !warned++)
                    xlog("[x2-net] réglages des boutons différents sur l'autre console (drive_d/save/20111031/key_config) : "
                         "copiez ce dossier d'une console à l'autre, ou faites « retour aux réglages par défaut » des deux côtés");
            } else {
                if (np_side == 2 && np_state == 0) { np_seed = p.b; if (!np_delay_set) np_delay = p.c; }
                np_got_hello = 1;
                if (p.d) np_peer_ok = 1;
                if (np_state == 1 || !p.d) np_hello();
            }
        } else if (p.type == NP_INPUT && np_state == 1) {
            np_peer_ok = 1;
            for (u32 i = 0; i < p.n && i < 64; i++) {
                u64 f = (u64)p.first + i;
                if (f == np_rnext) { np_remote[f % NP_RING] = p.in[i]; np_rnext++; }
            }
            if (p.b > np_peer_need) np_peer_need = p.b;
            if (p.c) {
                int k = (int)(p.c / NP_CHK % 64);
                np_chk_r[k].f = p.c;
                np_chk_r[k].h = p.d;
                np_compare(p.c);
            }
        } else if ((p.type == NP_PROFILE || p.type == NP_RESULT) && np_state == 1) {
            rk_rx(&p);
        } else if (p.type == NP_BYE && np_state == 1) {
            xlog("[x2-net] l'autre joueur a quitté : la partie continue hors ligne");
            np_state = 2;
        }
        pWakeAllConditionVariable(&np_cond);
        unlock();
    }
    return 0;
}
static void np_config_hash(void) { /* réglages des boutons, comme sous Linux */
    char *cl = pGetCommandLineA(), dir[1024], path[1200];
    np_cfg = 1;
    while (*cl == ' ') cl++;
    if (*cl == '"') { cl++; while (*cl && *cl != '"') cl++; if (*cl) cl++; } /* x2-player.exe */
    else while (*cl && *cl != ' ') cl++;
    while (*cl == ' ') cl++;
    u32 n = 0;
    if (*cl == '"') { cl++; while (*cl && *cl != '"' && n < sizeof dir - 1) dir[n++] = *cl++; }
    else while (*cl && *cl != ' ' && n < sizeof dir - 1) dir[n++] = *cl++;
    dir[n] = 0;
    if (!n) return;
    for (int k = 0; k < 2; k++) {
        u64 m = 0;
        for (const char *s = dir; *s; s++) path[m++] = *s;
        const char *tail = k ? "\\drive_d\\save\\20111031\\key_config\\1.dat" : "\\drive_d\\save\\20111031\\key_config\\0.dat";
        for (const char *s = tail; *s; s++) path[m++] = *s;
        path[m] = 0;
        HANDLE f = pCreateFileA(path, 0x80000000, 1, NULL, 3, 0, NULL);
        if (f == (HANDLE)-1) continue;
        u8 buf[256];
        u32 got = 0;
        if (pReadFile(f, buf, sizeof buf, &got, NULL))
            for (u32 i = 0; i < got; i++) np_cfg = (np_cfg ^ buf[i]) * 16777619u;
        pCloseHandle(f);
    }
}
/* ---- classement du lobby (mode match), comme x2-utf8fix.c section 12, sans bandeau ----------------
 * X2NET_MATCH=<match> X2RANK_SERVER=<rang>:<points> X2NET_NAME=<pseudo> : profil échangé (NP_PROFILE),
 * fin de combat lue dans la mémoire (RK_AUTO) ou déclarée (L3 / R3 maintenus 1 s sur une manette XInput,
 * NP_RESULT, les deux déclarations doivent concorder) ; chaque résultat : « [x2-match] <match> <n> win|loss ». */
typedef struct { const char *game; u32 p1, p2; u8 wins; u32 vs; u8 vs_val; } RkAuto;
#include "x2-rkauto.h"
static int rk_on, rk_seq, rk_my_claim, rk_op_claim, rk_prev_claim, rk_peer_has_mine, rk_op_valid, rk_l3n, rk_r3n, rk_at_ready;
static int rk_rank, rk_pts, rk_wins, rk_losses;
static char rk_match[48], rk_name[24], rk_op_name[24];
static const RkAuto *rk_at;
static u8 rk_at_c[2];
/* Pseudos, rangs, avatars et emblèmes dessinés par le lecteur (match_hud.c, x2_hud_set exporté par
 * x2-player.exe), messages seulement en réaction ; textes identiques au module Linux. */
#define RK_N 46
#define RK_EW 160
#define RK_EH 60
#define RK_AV 64
#include "x2-rkname.h"
typedef struct {
    int version, valid[2];
    char name[2][32], rank[2][32];
    const unsigned char *avatar[2], *emblem[2];
    char msg[128];
    int msg_ms;
} X2Hud;
static void (*rk_hud_fn)(const X2Hud *);
static u8 *rk_emb, *rk_av_me, *rk_av_op;
static int rk_op_rank, rk_hud_dirty = 1, rk_say_ms = -1;
static char rk_say_txt[128];
static void rk_say(int ms, const char *a, const char *b, const char *c, const char *d) { /* a b c d mis bout à bout */
    const char *part[4] = {a, b, c, d};
    u32 k = 0;
    for (int i = 0; i < 4; i++)
        for (const char *t = part[i]; t && *t && k < sizeof rk_say_txt - 1; t++) rk_say_txt[k++] = *t;
    rk_say_txt[k] = 0;
    rk_say_ms = ms;
}
static u8 *rk_read(const char *path, u32 size) { /* fichier d'exactement size octets, ou NULL */
    HANDLE f = pCreateFileA(path, 0x80000000, 1, NULL, 3, 0, NULL);
    if (f == (HANDLE)-1) return NULL;
    u8 *b = pVirtualAlloc(NULL, size, 0x3000, 4);
    u32 got = 0;
    if (b && (!pReadFile(f, b, size, &got, NULL) || got != size)) pVirtualFree(b, 0, 0x8000), b = NULL;
    pCloseHandle(f);
    return b;
}
static void rk_hud_push(void) { /* verrou pris */
    if (!rk_hud_fn || (!rk_hud_dirty && rk_say_ms < 0)) return;
    X2Hud h;
    memset(&h, 0, sizeof h);
    h.version = 1;
    int me = np_side == 1 ? 0 : 1, op = 1 - me;
    h.valid[me] = 1, h.valid[op] = rk_op_valid;
    for (u32 k = 0; k < sizeof rk_name; k++) h.name[me][k] = rk_name[k], h.name[op][k] = rk_op_name[k];
    rk_label(rk_rank, h.rank[me], sizeof h.rank[me]);
    rk_label(rk_op_rank, h.rank[op], sizeof h.rank[op]);
    h.avatar[me] = rk_av_me, h.avatar[op] = rk_av_op;
    if (rk_emb) h.emblem[me] = rk_emb + (u64)rk_rank * RK_EW * RK_EH * 4, h.emblem[op] = rk_emb + (u64)rk_op_rank * RK_EW * RK_EH * 4;
    h.msg_ms = rk_say_ms;
    if (rk_say_ms > 0) for (u32 k = 0; k < sizeof h.msg - 1 && rk_say_txt[k]; k++) h.msg[k] = rk_say_txt[k];
    rk_say_ms = -1, rk_hud_dirty = 0;
    rk_hud_fn(&h);
}
typedef u32 (WINAPI *XInputGetState_t)(u32, void *);
static XInputGetState_t pXInputGetState;
static void rk_init(const char *id) {
    char v[64];
    if (!id || !env("X2NET_MATCH", v, sizeof v) || !v[0]) return;
    u32 k;
    for (k = 0; v[k] && k < sizeof rk_match - 1; k++) rk_match[k] = (v[k] > 0x20 && v[k] < 0x7f) ? v[k] : '_';
    rk_match[k] = 0;
    if (env("X2RANK_SERVER", v, sizeof v)) {
        const char *c = v;
        rk_rank = satoi(c);
        while (*c && *c != ':') c++;
        if (*c) rk_pts = satoi(c + 1);
        if (rk_rank < 0 || rk_rank > 45) rk_rank = 0;
        if (rk_pts < 0) rk_pts = 0;
    }
    char nm[64];
    k = 0;
    if (env("X2NET_NAME", nm, sizeof nm))
        for (const char *c = nm; *c && k < sizeof rk_name - 1; c++) if ((u8)*c >= 0x20 && *c != '"') rk_name[k++] = *c;
    rk_name[k] = 0;
    for (u64 i = 0; i < sizeof RK_AUTO / sizeof *RK_AUTO; i++)
        if (RK_AUTO[i].game && !scmp(RK_AUTO[i].game, id)) rk_at = &RK_AUTO[i];
    void *xi = pLoadLibraryA("xinput1_4.dll");
    if (!xi) xi = pLoadLibraryA("xinput9_1_0.dll");
    if (xi) pXInputGetState = (XInputGetState_t)pGetProcAddress(xi, "XInputGetState");
    rk_hud_fn = (void (*)(const X2Hud *))pGetProcAddress(pGetModuleHandleA(NULL), "x2_hud_set"); /* absent : lecteur 0.8 */
    if (rk_hud_fn) {
        char path[1200];
        u32 n = pGetModuleFileNameA(NULL, path, 1100);
        while (n && path[n - 1] != '\\' && path[n - 1] != '/') n--;
        for (const char *t = "x2-ranks.rgba"; *t; t++) path[n++] = *t;
        path[n] = 0;
        rk_emb = rk_read(path, RK_N * RK_EW * RK_EH * 4);
        if (env("X2NET_AVATAR", path, sizeof path) && path[0]) rk_av_me = rk_read(path, RK_AV * RK_AV * 4);
        if (env("X2NET_OP_AVATAR", path, sizeof path) && path[0]) rk_av_op = rk_read(path, RK_AV * RK_AV * 4);
    }
    rk_on = 1;
    xlog("[x2-rang] %s : rang %d, %d points (match %s, fin de combat %s)", rk_name[0] ? rk_name : "?", rk_rank, rk_pts, rk_match,
         rk_at ? "lue automatiquement" : "à déclarer avec L3 / R3");
}
static void rk_send_profile(void) { /* verrou pris */
    NpPkt p;
    memset(&p, 0, sizeof p);
    p.type = NP_PROFILE;
    p.a = (u32)rk_rank, p.b = (u32)rk_pts, p.c = (u32)rk_wins, p.d = (u32)rk_losses;
    p.first = rk_op_valid ? 1u : 0u;
    p.n = 6;
    memcpy(p.in, rk_name, sizeof rk_name);
    np_sendto(&p, 6);
}
static void rk_send_claim(int seq, int claim) {
    NpPkt p;
    memset(&p, 0, sizeof p);
    p.type = NP_RESULT;
    p.a = (u32)seq, p.b = (u32)claim;
    np_sendto(&p, 0);
}
static void rk_apply(int won) { /* le serveur calcule les points : ici, juste le résultat */
    if (won) rk_wins++; else rk_losses++;
    xlog("[x2-rang] %s", won ? "victoire" : "défaite");
    xlog("[x2-match] %s %d %s", rk_match, rk_seq, won ? "win" : "loss");
    rk_peer_has_mine = 0;
    rk_send_profile();
    rk_say(8000, won ? "VICTOIRE" : "DÉFAITE", NULL, NULL, NULL);
}
static void rk_check(void) {
    if (!rk_my_claim || !rk_op_claim) return;
    if (rk_my_claim != rk_op_claim) { rk_prev_claim = rk_my_claim; rk_apply(rk_my_claim == 1); rk_seq++; }
    else { xlog("[x2-rang] désaccord sur le résultat : non compté"); rk_say(6000, "Désaccord sur le résultat : non compté", NULL, NULL, NULL); }
    rk_my_claim = rk_op_claim = 0;
}
static void rk_rx(const NpPkt *p) { /* np_rx, verrou pris */
    if (!rk_on) return;
    if (p->type == NP_PROFILE) {
        int first = !rk_op_valid;
        memcpy(rk_op_name, p->in, sizeof rk_op_name);
        rk_op_name[sizeof rk_op_name - 1] = 0;
        rk_op_valid = 1;
        rk_op_rank = p->a < RK_N ? (int)p->a : 0;
        rk_hud_dirty = 1;
        if (p->first & 1) rk_peer_has_mine = 1;
        else rk_send_profile();
        if (first) xlog("[x2-rang] adversaire : %s, rang %u", rk_op_name, p->a);
    } else if (p->type == NP_RESULT) {
        if ((int)p->a == rk_seq && p->b >= 1 && p->b <= 2) {
            if (!rk_op_claim) {
                rk_op_claim = (int)p->b;
                if (!rk_my_claim)
                    rk_say(6000, "L'adversaire déclare ", rk_op_claim == 1 ? "sa victoire" : "sa défaite", " : confirmez avec ", rk_op_claim == 1 ? "R3" : "L3");
            }
            rk_check();
        } else if ((int)p->a == rk_seq - 1 && rk_prev_claim) rk_send_claim(rk_seq - 1, rk_prev_claim);
    }
    rk_hud_push();
}
static int rk_auto(void) { /* 0 rien, sinon côté du vainqueur du combat */
    if (!rk_at || !np_mem || !*np_mem) return 0;
    u8 c[2] = {(*np_mem)[rk_at->p1], (*np_mem)[rk_at->p2]};
    int w = 0;
    if (rk_at_ready) {
        int up1 = c[0] >= rk_at->wins && rk_at_c[0] < rk_at->wins, up2 = c[1] >= rk_at->wins && rk_at_c[1] < rk_at->wins;
        if (up1 != up2 && (!rk_at->vs || (*np_mem)[rk_at->vs] == rk_at->vs_val)) w = up1 ? 1 : 2;
    }
    rk_at_c[0] = c[0], rk_at_c[1] = c[1], rk_at_ready = 1;
    return w;
}
static void rk_frame(u64 n) { /* np_step, verrou pris, une fois par image */
    if (!rk_on) return;
    if ((!rk_peer_has_mine || !rk_op_valid) && n % 60 == 0) rk_send_profile();
    int w = rk_auto();
    if (w) { xlog("[x2-rang] fin de combat lue : victoire de J%d (image %u)", w, (u32)n); rk_prev_claim = rk_my_claim = rk_op_claim = 0; rk_apply(w == np_side); rk_seq++; }
    int l3 = 0, r3 = 0;
    static long tf = -2; /* X2RANK_TEST=image:1|2 : déclaration simulée */
    static int tc;
    if (tf == -2) {
        char v[32];
        tf = -1;
        if (env("X2RANK_TEST", v, sizeof v)) { const char *c = v; tf = satoi(c); while (*c && *c != ':') c++; tc = *c ? satoi(c + 1) : 1; }
    }
    if (tf >= 0 && n >= (u64)tf && n < (u64)tf + 61) { if (tc == 1) l3 = 1; else r3 = 1; }
    if (pXInputGetState)
        for (u32 i = 0; i < 4; i++) {
            u8 st[16];
            if (pXInputGetState(i, st)) continue;
            u16 b = (u16)(st[4] | st[5] << 8); /* XINPUT_STATE : dwPacketNumber, puis wButtons */
            if (b & 0x40) l3 = 1;
            if (b & 0x80) r3 = 1;
        }
    static int at_said;
    if (rk_at && (l3 || r3) && !at_said) { at_said = 1; rk_say(3000, "Résultat automatique : rien à déclarer", NULL, NULL, NULL); }
    if (!l3 && !r3) at_said = 0;
    if (rk_at) l3 = r3 = 0; /* lu automatiquement : pas de déclaration */
    rk_l3n = l3 ? rk_l3n + 1 : 0, rk_r3n = r3 ? rk_r3n + 1 : 0;
    if (!rk_my_claim && (rk_l3n == 1 || rk_r3n == 1)) rk_say(2000, rk_l3n ? "L3 maintenu : j'ai gagné" : "R3 maintenu : j'ai perdu", NULL, NULL, NULL);
    if (!rk_my_claim && (rk_l3n == 60 || rk_r3n == 60)) {
        rk_my_claim = rk_l3n == 60 ? 1 : 2;
        xlog("[x2-rang] déclaré : %s, en attente de l'adversaire", rk_my_claim == 1 ? "victoire" : "défaite");
        rk_say(8000, "Déclaré : ", rk_my_claim == 1 ? "victoire" : "défaite", ". En attente de l'adversaire...", NULL);
        rk_send_claim(rk_seq, rk_my_claim);
        rk_check();
    }
    if (rk_my_claim && n % 30 == 0) rk_send_claim(rk_seq, rk_my_claim);
    if (rk_my_claim && n % 240 == 0) rk_say(6000, "Déclaré : ", rk_my_claim == 1 ? "victoire" : "défaite", ". En attente de l'adversaire...", NULL);
    rk_hud_push();
}
static void np_ident(void) {
    const void *game = *np_game_var;
    const char *id = game ? *(const char **)((const u8 *)game + 48) : NULL;
    u32 nfuncs = game ? *(const u32 *)((const u8 *)game + 8) : 0;
    np_game = 2166136261u;
    for (const char *s = id ? id : ""; *s; s++) np_game = (np_game ^ (u8)*s) * 16777619u;
    /* comme x2-utf8fix.c (Linux) : le nombre de fonctions dépend de la version du launcher, pas du jeu ;
       seul Gouketsuji y mêle une valeur fixe (20749, compatibilité 0.7.6). Avant, Windows y mêlait le
       vrai nombre : avec Linux, tous les autres jeux se voyaient « autre jeu » et attendaient sans fin. */
    np_goketsuji = id && !scmp(id, "goketsuji");
    (void)nfuncs;
    np_game = (np_game ^ (np_goketsuji ? 20749u : 0u)) * 16777619u;
    rk_init(id);
    if (np_goketsuji) np_config_hash();
    else xlog("[x2-net] jeu %s : hasard non synchronisé (prévu pour Gouketsuji), désynchronisation possible", id ? id : "?");
}
static void np_open(void) { /* réseau : hors de DllMain */
    if (!load_ws2()) { xlog("[x2-net] Winsock indisponible"); np_state = 2; return; }
    np_fd = psocket(2 /* AF_INET */, 2 /* SOCK_DGRAM */, 17);
    SockIn me;
    memset(&me, 0, sizeof me);
    me.family = 2;
    me.port = bswap16((u16)np_port);
    if (np_fd == ~0ull || pbind(np_fd, &me, sizeof me)) {
        xlog("[x2-net] port UDP %u indisponible", np_port);
        np_state = 2;
        return;
    }
    u32 off = 0, ret = 0; /* SIO_UDP_CONNRESET : pas d'erreur si l'autre n'écoute pas encore */
    pWSAIoctl(np_fd, 0x9800000Cu, &off, 4, NULL, 0, &ret, NULL, NULL);
    if (np_peer_str[0]) {
        char host[256];
        u64 n = 0;
        const char *h = np_peer_str;
        while (*h == ' ') h++;
        while (*h && *h != ' ' && *h != '\r' && n < sizeof host - 1) host[n++] = *h++;
        host[n] = 0;
        u32 pport = np_port;
        char *colon = NULL;
        int colons = 0;
        for (char *s = host; *s; s++) if (*s == ':') colon = s, colons++;
        if (colons == 1) { pport = (u32)satoi(colon + 1); *colon = 0; }
        struct { int flags, family, socktype, protocol; u64 addrlen; char *canon; void *addr; void *next; } hints, *res = NULL;
        memset(&hints, 0, sizeof hints);
        hints.family = 2;
        hints.socktype = 2;
        if (host[0] && !pgetaddrinfo(host, NULL, &hints, (void **)&res) && res) {
            memcpy(&np_peer, res->addr, sizeof np_peer);
            np_peer.port = bswap16((u16)pport);
            np_have_peer = 1;
            pfreeaddrinfo(res);
        } else xlog("[x2-net] adresse %s introuvable", host);
    }
    if (np_side == 2 && !np_have_peer) { xlog("[x2-net] pour rejoindre, indiquez l'adresse de l'hôte (X2NET_PEER)"); np_state = 2; return; }
    if (np_side == 1) np_seed = (u32)np_now() ^ (u32)(np_now() >> 32) ^ 0x5bd1e995u;
}
static void np_connect(void) {
    np_ident();
    np_open();
    if (np_state == 2) return;
    if (!pCreateThread(NULL, 0, np_rx, NULL, 0, NULL)) { np_state = 2; return; }
    xlog("[x2-net] %s, en attente de l'autre joueur...", np_side == 1 ? "hôte (joueur 1)" : "invité (joueur 2)");
    u64 t0 = np_now();
    lock();
    while (!(np_got_hello && np_peer_ok)) {
        np_hello();
        pSleepConditionVariableSRW(&np_cond, &np_lock, 100, 0);
        if (np_now() - t0 > 600000000000ull) {
            xlog("[x2-net] personne au bout de 10 min : partie hors ligne");
            np_state = 2;
            unlock();
            return;
        }
    }
    np_hello();
    np_state = 1;
    np_connected_at = np_last_rx = np_now();
    xlog("[x2-net] connecté ! délai %u images, graine %08x", np_delay, np_seed);
    unlock();
}
static void np_once(void) {
    if (np_once_done) return;
    pAcquireSRWLockExclusive(&np_once_lock);
    if (!np_once_done) { np_connect(); np_once_done = 1; }
    pReleaseSRWLockExclusive(&np_once_lock);
}
static u32 np_hash_rng(void) {
    u32 h = 2166136261u;
    for (u32 a = 0x10a9df10u; a < 0x10a9e8d4u; a++) h = (h ^ (*np_mem)[a]) * 16777619u;
    return h;
}
static void np_step(u64 n) {
    np_once();
    if (np_state != 1) return;
    lock();
    while (np_lnext <= n + np_delay) {
        np_local[np_lnext % NP_RING] = np_lnext < np_delay ? 0 : np_local_now;
        np_lnext++;
    }
    if (np_goketsuji && n % NP_CHK == 0) {
        int k = (int)(n / NP_CHK % 64);
        np_chk_l[k].f = (u32)n;
        np_chk_l[k].h = np_hash_rng();
        np_compare((u32)n);
    }
    np_send_inputs();
    rk_frame(n);
    u64 last = np_now(), resent = last;
    while (np_rnext <= n && np_state == 1) {
        pSleepConditionVariableSRW(&np_cond, &np_lock, 2, 0);
        u64 t = np_now();
        __atomic_fetch_sub(np_off, (s64)(t - last), __ATOMIC_RELAXED); /* le jeu ne voit pas l'attente */
        last = t;
        if (t - resent > 15000000ull) { np_send_inputs(); resent = t; }
        if (t - np_last_rx > 15000000000ull) {
            xlog("[x2-net] plus de nouvelles de l'autre console depuis 15 s : partie hors ligne");
            np_state = 2;
        }
    }
    if (np_state != 1) { unlock(); return; }
    u32 l = np_local[n % NP_RING], r = np_remote[n % NP_RING];
    unlock();
    u32 a = np_side == 1 ? l : r, b = np_side == 1 ? r : l;
    jvs_write_state((u8)((a | b) >> 24), (u16)a, (u16)b, (a >> 16) & 1, (b >> 16) & 1);
}
/* Horloge du jeu en ligne, identique à la version Linux : chaque lecture du fil principal avance
 * d'un quart de ce qui reste jusqu'à la fin d'image prévue (au moins 50 µs), Sleep(n) de n ms. */
static u64 dg_t = 10000000000ull, dg_prev;
static u32 dg_main;
static int dg_is_main(void) { return !dg_main || pGetCurrentThreadId() == dg_main; }
static u64 np_det_ns(void) {
    if (dg_is_main()) {
        u64 t = __atomic_load_n(&dg_t, __ATOMIC_RELAXED), nb = dg_prev + 16666667ull;
        u64 step = t < nb && (nb - t) / 4 > 50000 ? (nb - t) / 4 : 50000;
        return __atomic_add_fetch(&dg_t, step, __ATOMIC_RELAXED);
    }
    return __atomic_load_n(&dg_t, __ATOMIC_RELAXED);
}
static void np_sleep(void *cpu) { /* remplace Sleep */
    u32 ms = rd32(((CpuHead *)cpu)->esp + 4);
    if (dg_is_main()) __atomic_add_fetch(&dg_t, (u64)ms * 1000000ull, __ATOMIC_RELAXED);
    if (!ms) pSwitchToThread();
    else pSleep(ms);
}
static void np_clock_frame(void) { /* remplace x2_guest_clock_frame */
    if (net_on) {
        if (np_state < 2) np_step(*np_frames);
        if (!dg_main) dg_main = pGetCurrentThreadId();
        u64 t = __atomic_load_n(&dg_t, __ATOMIC_RELAXED);
        if (t < dg_prev + 16666667ull) t = dg_prev + 16666667ull;
        __atomic_store_n(&dg_t, t, __ATOMIC_RELAXED);
        dg_prev = t;
        return;
    }
    static int on = -1;
    if (on < 0) { char v[16]; on = !env("X2_FRAME_CLOCK", v, sizeof v) || satoi(v) != 0; }
    if (!on) return;
    s64 now = (s64)(np_time() + (u64)__atomic_load_n(np_off, __ATOMIC_RELAXED)), want = *np_last_present + 16666667;
    if (*np_last_present && now < want) {
        __atomic_fetch_add(np_off, want - now, __ATOMIC_RELAXED);
        now = want;
    }
    *np_last_present = now;
}
static void np_time_get(void *cpu) { /* timeGetTime : graine commune aux amorçages du hasard */
    CpuHead *c = (CpuHead *)cpu;
    if (net_on) {
        u32 ret = rd32(c->esp);
        if (ret == 0x4992acu || ret == 0x49a580u || ret == 0x49dfc4u || ret == 0x4be1c5u) {
            np_once();
            if (np_state == 1 && np_goketsuji) {
                u32 k = ++np_seeds;
                c->eax = np_seed ^ (k * 0x9e3779b9u);
                return;
            }
        }
    }
    np_tick(cpu);
}
static void hook_netplay(void) {
    char mode[32], v[256];
    if (!env("X2NET_MODE", mode, sizeof mode) || !scmp(mode, "off") || !scmp(mode, "0")) return;
    np_side = !scmp(mode, "host") || !scmp(mode, "1") ? 1 : !scmp(mode, "join") || !scmp(mode, "2") ? 2 : 0;
    if (!np_side) { xlog("[x2-net] X2NET_MODE=%s inconnu (host ou join)", mode); return; }
    exe = pGetModuleHandleA(NULL);
    const char *names[] = {"jvs_set_inputs", "sys_switches", "player_switches", "coins", "coin_prev.0", "coin_prev.1",
                           "jvs_lock", "x2_guest_clock_frame", "guest_offset", "last_present_guest", "frames_presented",
                           "x2_time_ns", "timeGetTime", "GetTickCount", "x2_game", "x2_mem", "x2_guest_ns", "Sleep"};
    uptr a[18] = {0};
    if (!find_symbols(names, a, 18)) { xlog("[x2-net] symboles de x2-player.exe introuvables (autre version ?)"); return; }
    void *wp = pGetModuleHandleA("libwinpthread-1.dll");
    if (!wp || !(*(void **)&p_mutex_lock = pGetProcAddress(wp, "pthread_mutex_lock")) ||
        !(*(void **)&p_mutex_unlock = pGetProcAddress(wp, "pthread_mutex_unlock"))) { xlog("[x2-net] libwinpthread introuvable"); return; }
    np_sys = (u8 *)a[1]; np_sw = (u16 *)a[2]; np_coins = (u16 *)a[3];
    np_cprev[0] = (u8 *)a[4]; np_cprev[1] = (u8 *)a[5]; np_jvs_lock = (void *)a[6];
    np_off = (s64 *)a[8]; np_last_present = (s64 *)a[9]; np_frames = (u64 *)a[10];
    np_time = (u64 (*)(void))a[11]; np_tick = (HostFn)a[13]; np_game_var = (const void **)a[14]; np_mem = (u8 **)a[15];
    if (env("X2NET_DELAY", v, sizeof v) && v[0] >= '0' && v[0] <= '9' && satoi(v) <= 15) np_delay = (u32)satoi(v), np_delay_set = 1;
    if (env("X2NET_PORT", v, sizeof v) && satoi(v) > 0) np_port = (u32)satoi(v);
    env("X2NET_PEER", np_peer_str, sizeof np_peer_str);
    if (np_side == 2 && !np_peer_str[0]) { xlog("[x2-net] pour rejoindre, indiquez l'adresse de l'hôte (X2NET_PEER)"); return; }
    if (!jump_to(a[0], (void *)np_jvs_set) || !jump_to(a[7], (void *)np_clock_frame) || !jump_to(a[12], (void *)np_time_get) ||
        !jump_to(a[16], (void *)np_det_ns) || !jump_to(a[17], (void *)np_sleep)) {
        xlog("[x2-net] installation impossible");
        return;
    }
    net_on = 1;
    xlog("[x2-net] netplay (Windows) : %s, port UDP %u, délai %u", np_side == 1 ? "hôte" : "invité", np_port, np_delay);
}


/* ---- son : correctif du grésillement (identique à x2-utf8fix.c, correctif 3) -----------------
 * Le mixeur 0.7.6 (x2_dsound_mix) lit les trames à des positions multiples de la taille de trame.
 * Gouketsuji écrit un flux d'octets continu dans un anneau de taille impaire (14111 o) : un tour
 * sur deux, chaque échantillon est lu à cheval sur deux -> bruit blanc (le « grésillement »).
 * Remplacement : position dans le flux = tours * taille + curseur, trames lues octet par octet en
 * rebouclant, interpolation linéaire, limiteur doux. X2FIX_NOMIX=1 : mixeur d'origine. */
static double m_exp(double x) { /* e^x : réduction 2^k * e^r, |r| <= ln2/2, série de Taylor */
    if (x > 700) x = 700;
    if (x < -700) return 0;
    const double ln2 = 0.69314718055994530942;
    double kd = x / ln2;
    s64 k = (s64)(kd < 0 ? kd - 0.5 : kd + 0.5);
    double r = x - (double)k * ln2, term = 1, sum = 1;
    for (int i = 1; i < 14; i++) { term *= r / i; sum += term; }
    union { double d; u64 u; } sc;
    sc.u = (u64)(k + 1023) << 52;
    return sum * sc.d;
}
static float m_pow10(float y) { return (float)m_exp((double)y * 2.30258509299404568402); }
static float m_tanh(float x) { double e = m_exp(2.0 * x); return (float)((e - 1) / (e + 1)); }
static float m_fabs(float x) { return x < 0 ? -x : x; }
static double m_fmod_pos(double a, double b) { return a - (double)(u64)(a / b) * b; }

typedef struct ComObj {
    u32 guest, refs;
    const char *iface;
    void (*destroy)(struct ComObj *);
    u8 immortal, keep, zombie;
    void (*free_guest)(struct ComObj *);
    void (*retire)(struct ComObj *);
    void (*revive)(struct ComObj *);
    struct ComObj *znext;
    u8 ss_seen;
} ComObj;
typedef struct { u32 offset, event; } Notify;
typedef struct Buf {
    ComObj com;
    u8 primary;
    u32 mem, size;
    u16 channels, bits, block;
    u32 rate, freq;
    s32 volume, pan;
    u8 playing, looping;
    double pos;
    Notify notify[64];
    u32 nnotify, notify_obj;
    struct Buf *next;
} Buf;
static Buf **p_buffers;
static void *p_lock;
static u8 *p_drives, **p_mem;
static void (*p_event_set)(u32);
static void (*p_video_mix)(float *, u32, u32);
static void (*p_xact_mix)(float *, u32, u32), (*p_xa2_mix)(float *, u32, u32); /* runtime 0.8 (XACT, XAudio2) */
static int (*p_lock_fn)(void *), (*p_unlock_fn)(void *);

static void advance(Buf *b, double bytes) {
    if (!b->playing || b->primary || !b->size) return;
    double old = b->pos, np = b->pos + bytes;
    int wrapped = np >= b->size;
    if (wrapped && !b->looping) { np = b->size; b->playing = 0; }
    for (u32 i = 0; i < b->nnotify; i++) {
        Notify *n = &b->notify[i];
        int hit;
        if (n->offset == 0xFFFFFFFFu) hit = !b->playing;
        else if (!wrapped) hit = n->offset >= old && n->offset < np;
        else hit = n->offset >= old || n->offset < np - b->size;
        if (hit) p_event_set(n->event);
    }
    if (wrapped && b->looping) np = m_fmod_pos(np, (double)b->size);
    b->pos = np;
}
static void read_frame(const Buf *b, const u8 *base, u32 off, float *l, float *r) {
    u8 fr[16] = {0};
    u32 n = b->block < 16 ? b->block : 16;
    if (off + n <= b->size) memcpy(fr, base + off, n);
    else for (u32 j = 0; j < n; j++) fr[j] = base[(off + j) % b->size];
    if (b->bits == 16 && b->channels >= 4) {
        short ch[8];
        memcpy(ch, fr, 16);
        const float k = 0.7071f;
        if (b->channels == 4) { *l = (ch[0] + k * ch[2]) / 32768.f; *r = (ch[1] + k * ch[3]) / 32768.f; }
        else { *l = (ch[0] + k * ch[2] + k * ch[4]) / 32768.f; *r = (ch[1] + k * ch[2] + k * ch[5]) / 32768.f; }
    } else if (b->bits == 16) {
        short s0, s1;
        memcpy(&s0, fr, 2);
        s1 = s0;
        if (b->channels > 1) memcpy(&s1, fr + 2, 2);
        *l = s0 / 32768.f; *r = s1 / 32768.f;
    } else {
        *l = (fr[0] - 128) / 128.f;
        *r = b->channels > 1 ? (fr[1] - 128) / 128.f : *l;
    }
}
typedef struct { const Buf *b; double last; u64 laps; } Laps;
static Laps laps_tab[256];
static Laps *laps_for(const Buf *b) {
    Laps *free_slot = NULL;
    for (int i = 0; i < 256; i++) {
        if (laps_tab[i].b == b) return &laps_tab[i];
        if (!free_slot && !laps_tab[i].b) free_slot = &laps_tab[i];
    }
    if (!free_slot) { static int victim; free_slot = &laps_tab[victim++ & 255]; }
    free_slot->b = b; free_slot->last = -1; free_slot->laps = 0;
    return free_slot;
}
static void laps_forget_dead(void) {
    for (int i = 0; i < 256; i++) {
        if (!laps_tab[i].b) continue;
        int alive = 0;
        for (Buf *b = *p_buffers; b; b = b->next) if (b == laps_tab[i].b) { alive = 1; break; }
        if (!alive) laps_tab[i].b = NULL;
    }
}
static float soft(float x) {
    float a = m_fabs(x);
    if (a <= 0.8f) return x;
    float y = 0.8f + 0.2f * m_tanh((a - 0.8f) / 0.2f);
    return x < 0 ? -y : y;
}
static void mix(float *out, u32 frames, u32 rate) {
    memset(out, 0, frames * 2 * sizeof *out);
    *p_drives = 1;
    p_lock_fn(p_lock);
    static unsigned calls;
    if ((++calls & 63) == 0) laps_forget_dead();
    for (Buf *b = *p_buffers; b; b = b->next) {
        if (!b->playing || b->primary || !b->size || !b->block) continue;
        float gain = b->volume <= -10000 ? 0.f : m_pow10((float)b->volume / 2000.f);
        float pl = b->pan > 0 ? m_pow10((float)-b->pan / 2000.f) : 1.f;
        float pr = b->pan < 0 ? m_pow10((float)b->pan / 2000.f) : 1.f;
        double step = (double)b->freq / rate;
        const u8 *base = *p_mem + b->mem;
        u64 size = b->size, blk = b->block;
        Laps *lp = laps_for(b);
        if (lp->last != b->pos) lp->laps = 0;
        u64 stream_end = b->looping ? ~0ull : size;
        for (u32 f = 0; f < frames && b->playing; f++) {
            double u = (double)lp->laps * size + b->pos;
            double fp = u / blk;
            u64 i0 = (u64)fp;
            float t = (float)(fp - (double)i0);
            u64 s0 = i0 * blk, s1 = s0 + blk;
            if (s1 + blk > stream_end) s1 = s0;
            float l0, r0, l1, r1;
            read_frame(b, base, (u32)(s0 % size), &l0, &r0);
            read_frame(b, base, (u32)(s1 % size), &l1, &r1);
            out[2 * f] += (l0 + (l1 - l0) * t) * gain * pl;
            out[2 * f + 1] += (r0 + (r1 - r0) * t) * gain * pr;
            double before = b->pos;
            advance(b, step * blk);
            if (b->looping && b->pos < before) lp->laps++;
        }
        lp->last = b->pos;
    }
    p_unlock_fn(p_lock);
    p_video_mix(out, frames, rate);
    if (p_xact_mix) p_xact_mix(out, frames, rate);
    if (p_xa2_mix) p_xa2_mix(out, frames, rate);
    for (u32 i = 0; i < frames * 2; i++) out[i] = soft(out[i]);
}
static void hook_mixer(void) {
    char v[8];
    if (env("X2FIX_NOMIX", v, sizeof v)) return;
    const char *names[] = {"buffers", "ds_lock", "backend_drives", "x2_dsound_mix", "x2_video_mix", "x2_event_set", "x2_mem"};
    uptr a[7] = {0};
    if (!find_symbols(names, a, 7)) { xlog("[x2-fix] mixeur : symboles introuvables (autre version ?)"); return; }
    void *wp = pGetModuleHandleA("libwinpthread-1.dll");
    if (!wp || !(*(void **)&p_lock_fn = pGetProcAddress(wp, "pthread_mutex_lock")) ||
        !(*(void **)&p_unlock_fn = pGetProcAddress(wp, "pthread_mutex_unlock"))) return;
    p_buffers = (Buf **)a[0]; p_lock = (void *)a[1]; p_drives = (u8 *)a[2];
    p_video_mix = (void (*)(float *, u32, u32))a[4]; p_event_set = (void (*)(u32))a[5]; p_mem = (u8 **)a[6];
    const char *opt[] = {"x2_xact_mix", "x2_xaudio2_mix"};
    uptr o[1];
    if (find_symbols(opt, o, 1)) p_xact_mix = (void (*)(float *, u32, u32))o[0];
    if (find_symbols(opt + 1, o, 1)) p_xa2_mix = (void (*)(float *, u32, u32))o[0];
    if (jump_to(a[3], (void *)mix)) xlog("[x2-fix] mixeur son corrigé (grésillement)");
}

int WINAPI DllMainCRTStartup(void *inst, u32 reason, void *reserved) {
    (void)inst; (void)reserved;
    static int done;
    if (reason != 1 /* DLL_PROCESS_ATTACH */ || done) return 1;
    done = 1;
    if (!load_kernel32()) return 1;
    pQueryPerformanceFrequency(&qpf);
    char path[1024];
    if (!pGetModuleFileNameA(NULL, path, sizeof path) || !sicmp_end(path, "x2-player.exe")) return 1;
    exe = pGetModuleHandleA(NULL);
    hook_mixer();
    hook_netplay();
    return 1;
}
