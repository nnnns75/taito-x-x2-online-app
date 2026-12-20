/* x2-utf8fix : contourne un bug du launcher Type X Recomp 0.7.6 sous Linux.
 *
 * Le launcher lit la sortie de x2-player ligne par ligne et cesse de la lire à la première
 * ligne qui n'est pas de l'UTF-8 valide (ex. CreateWindowExA("<titre Shift-JIS>") chez
 * Gouketsuji). Le jeu écrit ensuite dans un tube fermé et meurt de SIGPIPE.
 *
 * Chargée par LD_PRELOAD, cette bibliothèque ne fait rien hors de x2-player. Dans x2-player :
 * SIGPIPE ignoré, et stdout/stderr passent par un fil qui remplace les octets non UTF-8 par '?'.
 *
 * Contient aussi le correctif du mixeur DirectSound (grésillement de Gouketsuji, plus bas).
 *
 * Construction : clang -O2 -shared -fPIC x2-utf8fix.c -o x2-utf8fix.so -lpthread
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdarg.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

typedef struct { int in, out; } Pipe;

static pthread_t threads[2];
static Pipe pipes[2];
static int active;

static void write_all(int fd, const unsigned char *p, size_t n) {
    while (n) {
        ssize_t w = write(fd, p, n);
        if (w < 0) { if (errno == EINTR) continue; return; }
        p += w; n -= (size_t)w;
    }
}

/* Longueur d'une séquence UTF-8 valide en p (au plus n octets), 0 si invalide, -1 si incomplète. */
static int utf8_len(const unsigned char *p, size_t n) {
    unsigned c = p[0];
    int len;
    if (c < 0x80) return 1;
    if (c >= 0xC2 && c <= 0xDF) len = 2;
    else if (c >= 0xE0 && c <= 0xEF) len = 3;
    else if (c >= 0xF0 && c <= 0xF4) len = 4;
    else return 0;
    for (int i = 1; i < len; i++) {
        if ((size_t)i >= n) return -1;
        if ((p[i] & 0xC0) != 0x80) return 0;
    }
    if (c == 0xE0 && p[1] < 0xA0) return 0;
    if (c == 0xED && p[1] > 0x9F) return 0;
    if (c == 0xF0 && p[1] < 0x90) return 0;
    if (c == 0xF4 && p[1] > 0x8F) return 0;
    return len;
}

static void *filter(void *arg) {
    Pipe *pp = arg;
    unsigned char buf[8192], out[8192];
    size_t have = 0;
    for (;;) {
        ssize_t r = read(pp->in, buf + have, sizeof buf - have);
        if (r < 0 && errno == EINTR) continue;
        int eof = r <= 0;
        if (!eof) have += (size_t)r;
        size_t i = 0, o = 0;
        while (i < have) {
            int l = utf8_len(buf + i, have - i);
            if (l < 0 && !eof) break; /* séquence coupée : attendre la suite */
            if (l <= 0) { out[o++] = '?'; i++; }
            else { memcpy(out + o, buf + i, (size_t)l); o += (size_t)l; i += (size_t)l; }
        }
        write_all(pp->out, out, o);
        memmove(buf, buf + i, have - i);
        have -= i;
        if (eof) break;
    }
    close(pp->in);
    return NULL;
}

static int is_player(void) {
    char exe[4096];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) return 0;
    exe[n] = 0;
    const char *b = strrchr(exe, '/');
    return b && !strcmp(b + 1, "x2-player");
}

/* ---- (Essai abandonné) arrondir la taille des tampons DirectSound ----------------------------
 * Gouketsuji demande 0,32 s - 1 octet (56447 o stéréo, 14111 o mono) mais boucle LUI-MÊME à cette
 * taille impaire (traces de Lock) : arrondir à 14112 décale son flux. Gardé pour X2FIX_ROUND=1
 * seulement ; la vraie correction est la lecture en flux d'octets continu de mix(). */
#include <link.h>
#include <stdint.h>
#include <sys/mman.h>

typedef struct { uint32_t eax, ecx, edx, ebx, esp; } CpuHead; /* début de X2Cpu */
typedef void (*HostFn)(void *cpu);
typedef struct { const char *name; HostFn fn; int nargs; } Method;

extern uint8_t *x2_mem __attribute__((weak)); /* exporté par x2-player : mémoire invitée */
static HostFn real_create;

static uint32_t rd32(uint32_t a) { uint32_t v; memcpy(&v, x2_mem + a, 4); return v; }
#include <stdlib.h>
#include <stdio.h>
static uint16_t rd16(uint32_t a) { uint16_t v; memcpy(&v, x2_mem + a, 2); return v; }

/* débogage : empreinte des sections modifiables du jeu (X2NET_MEMHASH=n : toutes les n images) */
static uint32_t mh_hash(uint32_t a, uint32_t n) { uint32_t h = 2166136261u; for (uint32_t i = 0; i < n; i += 4) h = (h ^ rd32(a + i)) * 16777619u; return h; }
static void mh_frame(uint64_t f) {
    static uint32_t wa = 1, wv = 0xdeadbeef;
    if (wa == 1) wa = getenv("X2NET_WATCH") ? (uint32_t)strtoul(getenv("X2NET_WATCH"), NULL, 16) : 0;
    if (wa && rd32(wa) != wv) {
        wv = rd32(wa); fprintf(stderr, "[x2-mem] image %llu : %x = %x\n", (unsigned long long)f, wa, wv);
        /* arbre std::map (tête à wa-4) : clé et valeur de chaque nœud */
        uint32_t head = rd32(wa - 4), q[32]; int nq = 0, k = 0;
        if (head && rd32(head + 4) != head) q[nq++] = rd32(head + 4);
        while (k < nq && k < 32) {
            uint32_t n = q[k++];
            fprintf(stderr, "[x2-mem]   nœud %x : %08x %08x %08x %08x %08x %08x\n", n, rd32(n + 12), rd32(n + 16), rd32(n + 20), rd32(n + 24), rd32(n + 28), rd32(n + 32));
            for (int j = 0; j < 9; j += 8) { uint32_t c = rd32(n + j); if (c && c != head && nq < 32) q[nq++] = c; }
        }
    }
    static int every = -1;
    if (every < 0) every = getenv("X2NET_MEMHASH") ? atoi(getenv("X2NET_MEMHASH")) : 0;
    if (every <= 0 || f % (uint64_t)every) return;
    uint32_t base = 0x400000, pe = base + rd32(base + 0x3C);
    unsigned ns = rd16(pe + 6), opt = rd16(pe + 20);
    uint32_t sec = pe + 24 + opt, tot = 0;
    char line[512]; int o = 0;
    for (unsigned i = 0; i < ns && i < 16; i++, sec += 40) {
        uint32_t ch = rd32(sec + 36), va = rd32(sec + 12), vs = rd32(sec + 8);
        if (!(ch & 0x80000000u)) continue;
        uint32_t h = mh_hash(base + va, vs & ~3u); tot ^= h;
        o += snprintf(line + o, sizeof line - o, " %x:%08x", va, h);
    }
    fprintf(stderr, "[x2-mem] image %llu : %08x |%s\n", (unsigned long long)f, tot, line);
    const char *dv = getenv("X2NET_MEMDUMP");
    if (dv && f == (uint64_t)atoll(dv)) {
        const char *dp = getenv("X2NET_MEMDUMP_PATH");
        FILE *d = fopen(dp && *dp ? dp : "memdump-lin.bin", "wb");
        sec = pe + 24 + opt;
        for (unsigned i = 0; i < ns && i < 16; i++, sec += 40) {
            if (!(rd32(sec + 36) & 0x80000000u)) continue;
            if (d) fwrite(x2_mem + base + rd32(sec + 12), 1, rd32(sec + 8), d);
        }
        if (d) fclose(d);
    }
}

static void create_rounded(void *cpu) {
    uint32_t esp = ((CpuHead *)cpu)->esp;
    uint32_t desc = rd32(esp + 8);                 /* ARG(1) : DSBUFFERDESC* */
    uint32_t bytes = rd32(desc + 8), wfx = rd32(desc + 16);
    if (wfx && bytes) {
        uint32_t align = rd16(wfx + 12);           /* WAVEFORMATEX.nBlockAlign */
        if (align > 1 && bytes % align) {
            uint32_t fixed = bytes + align - bytes % align;
            memcpy(x2_mem + desc + 8, &fixed, 4);
        }
    }
    real_create(cpu);
}

static int find_tables(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size; (void)data;
    if (info->dlpi_name && info->dlpi_name[0]) return 0; /* seulement l'exécutable */
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD) continue;
        uintptr_t lo = info->dlpi_addr + ph->p_vaddr, hi = lo + ph->p_memsz;
        for (uintptr_t p = ((lo + 7) & ~(uintptr_t)7) + sizeof(Method); p + sizeof(Method) <= hi; p += 8) {
            Method *m = (Method *)p;
            if (m->nargs != 4 || !m->fn || (uintptr_t)m->name < 4096) continue;
            /* le nom doit pointer dans l'exécutable */
            int inside = 0;
            for (int j = 0; j < info->dlpi_phnum; j++) {
                const ElfW(Phdr) *q = &info->dlpi_phdr[j];
                uintptr_t a = info->dlpi_addr + q->p_vaddr;
                if (q->p_type == PT_LOAD && (uintptr_t)m->name >= a && (uintptr_t)m->name < a + q->p_memsz) inside = 1;
            }
            if (!inside || strcmp(m->name, "CreateSoundBuffer")) continue;
            if (m[-1].nargs != 1 || strcmp(m[-1].name, "Release")) continue; /* table IDirectSound8 */
            uintptr_t page = (uintptr_t)&m->fn & ~(uintptr_t)4095; /* 8 o alignés : une seule page */
            if (mprotect((void *)page, 4096, PROT_READ | PROT_WRITE) == 0) {
                real_create = m->fn;
                m->fn = create_rounded;
                mprotect((void *)page, 4096, PROT_READ); /* table en lecture seule (RELRO) */
                return 1;
            }
        }
    }
    return 0;
}

/* ---- Correctif 3 : mixeur (rééchantillonnage + saturation) ----------------------------------
 * Le mixeur 0.7.6 (x2_dsound_mix, hle/dsound.c) lit les trames à des positions multiples de la
 * taille de trame dans l'anneau. Or Gouketsuji écrit un flux d'octets continu dans un anneau de
 * taille impaire (14111 o) : après chaque tour, les échantillons commencent à une position impaire
 * et le mixeur lit chaque échantillon à cheval sur deux -> bruit blanc plein volume (le
 * « grésillement »). Remplacement : même logique, mais position dans le flux = tours * taille +
 * curseur, trames lues octet par octet en rebouclant ; plus interpolation linéaire (au lieu du
 * plus proche voisin) et limiteur doux (la somme des voix dépassait 1.0).
 * Les variables statiques (buffers, ds_lock, backend_drives) sont lues dans la table des
 * symboles de l'exécutable ; la structure Buf est celle de kit/source (0.7.6). */
#include <elf.h>
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <sys/stat.h>

typedef struct ComObj {
    uint32_t guest, refs;
    const char *iface;
    void (*destroy)(struct ComObj *);
    bool immortal, keep, zombie;
    void (*free_guest)(struct ComObj *);
    void (*retire)(struct ComObj *);
    void (*revive)(struct ComObj *);
    struct ComObj *znext;
    bool ss_seen;
} ComObj;
typedef struct { uint32_t offset, event; } Notify;
typedef struct Buf {
    ComObj com;
    bool primary;
    uint32_t mem, size;
    uint16_t channels, bits, block;
    uint32_t rate, freq;
    int32_t volume, pan;
    bool playing, looping;
    double pos;
    Notify notify[64];
    uint32_t nnotify, notify_obj;
    struct Buf *next;
} Buf;

static Buf **p_buffers;
static pthread_mutex_t *p_lock;
static bool *p_drives;
extern void x2_event_set(uint32_t ev) __attribute__((weak));
extern void x2_video_mix(float *out, uint32_t frames, uint32_t rate) __attribute__((weak));
extern void x2_xact_mix(float *out, uint32_t frames, uint32_t rate) __attribute__((weak)); /* runtime > 0.7.6 */
extern void x2_dsound_mix(float *out, uint32_t frames, uint32_t rate) __attribute__((weak));
extern void x2_xaudio2_mix(float *out, uint32_t frames, uint32_t rate) __attribute__((weak)); /* runtime HSF2 */

static void advance(Buf *b, double bytes) { /* identique à la 0.7.6 */
    if (!b->playing || b->primary || !b->size) return;
    double old = b->pos, np = b->pos + bytes;
    bool wrapped = np >= b->size;
    if (wrapped && !b->looping) { np = b->size; b->playing = false; }
    for (uint32_t i = 0; i < b->nnotify; i++) {
        Notify *n = &b->notify[i];
        bool hit;
        if (n->offset == 0xFFFFFFFFu) hit = !b->playing;
        else if (!wrapped) hit = n->offset >= old && n->offset < np;
        else hit = n->offset >= old || n->offset < np - b->size;
        if (hit) x2_event_set(n->event);
    }
    if (wrapped && b->looping) np = fmod(np, (double)b->size);
    b->pos = np;
}

/* Une trame (gauche, droite) commençant à l'octet `off` de l'anneau, lue octet par octet en
 * rebouclant : le jeu écrit un flux d'octets continu dans un anneau dont la taille n'est pas
 * forcément un multiple de la trame (Gouketsuji : 14111 o en 16 bits mono, 56447 o en stéréo),
 * donc une trame peut commencer à une position impaire et chevaucher la fin de l'anneau. */
static void read_frame(const Buf *b, const uint8_t *base, uint32_t off, float *l, float *r) {
    uint8_t fr[16] = {0};
    uint32_t n = b->block < 16 ? b->block : 16;
    if (off + n <= b->size) memcpy(fr, base + off, n);
    else for (uint32_t j = 0; j < n; j++) fr[j] = base[(off + j) % b->size];
    if (b->bits == 16 && b->channels >= 4) {
        int16_t ch[8];
        memcpy(ch, fr, 16);
        const float k = 0.7071f;
        if (b->channels == 4) { *l = (ch[0] + k * ch[2]) / 32768.f; *r = (ch[1] + k * ch[3]) / 32768.f; }
        else { *l = (ch[0] + k * ch[2] + k * ch[4]) / 32768.f; *r = (ch[1] + k * ch[2] + k * ch[5]) / 32768.f; }
    } else if (b->bits == 16) {
        int16_t s0, s1;
        memcpy(&s0, fr, 2);
        s1 = s0;
        if (b->channels > 1) memcpy(&s1, fr + 2, 2);
        *l = s0 / 32768.f; *r = s1 / 32768.f;
    } else {
        *l = (fr[0] - 128) / 128.f;
        *r = b->channels > 1 ? (fr[1] - 128) / 128.f : *l;
    }
}

/* Tours d'anneau déjà joués, par tampon : position dans le flux = tours * taille + curseur.
 * Remis à zéro quand le curseur a bougé hors du mixeur (SetCurrentPosition, nouveau son). */
typedef struct { const Buf *b; double last; uint64_t laps; } Laps;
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
static void laps_forget_dead(void) { /* oublie les tampons libérés */
    for (int i = 0; i < 256; i++) {
        if (!laps_tab[i].b) continue;
        bool alive = false;
        for (Buf *b = *p_buffers; b; b = b->next) if (b == laps_tab[i].b) { alive = true; break; }
        if (!alive) laps_tab[i].b = NULL;
    }
}

static inline float soft(float x) { /* linéaire jusqu'à 0.8, puis courbe douce vers 1.0 */
    float a = fabsf(x);
    if (a <= 0.8f) return x;
    float y = 0.8f + 0.2f * tanhf((a - 0.8f) / 0.2f);
    return x < 0 ? -y : y;
}

static void mix(float *out, uint32_t frames, uint32_t rate) {
    memset(out, 0, frames * 2 * sizeof *out);
    *p_drives = true;
    pthread_mutex_lock(p_lock);
    static unsigned calls;
    if ((++calls & 63) == 0) laps_forget_dead();
    for (Buf *b = *p_buffers; b; b = b->next) {
        if (!b->playing || b->primary || !b->size || !b->block) continue;
        float gain = b->volume <= -10000 ? 0.f : powf(10.f, (float)b->volume / 2000.f);
        float pl = b->pan > 0 ? powf(10.f, (float)-b->pan / 2000.f) : 1.f;
        float pr = b->pan < 0 ? powf(10.f, (float)b->pan / 2000.f) : 1.f;
        double step = (double)b->freq / rate;
        const uint8_t *base = x2_mem + b->mem;
        uint64_t size = b->size, blk = b->block;
        Laps *lp = laps_for(b);
        if (lp->last != b->pos) lp->laps = 0;       /* curseur déplacé par le jeu */
        uint64_t stream_end = b->looping ? UINT64_MAX : size; /* non bouclé : pas au-delà de la fin */
        for (uint32_t f = 0; f < frames && b->playing; f++) {
            double u = (double)lp->laps * size + b->pos;   /* position dans le flux d'octets */
            double fp = u / blk;
            uint64_t i0 = (uint64_t)fp;
            float t = (float)(fp - (double)i0);
            uint64_t s0 = i0 * blk, s1 = s0 + blk;
            if (s1 + blk > stream_end) s1 = s0;
            float l0, r0, l1, r1;
            read_frame(b, base, (uint32_t)(s0 % size), &l0, &r0);
            read_frame(b, base, (uint32_t)(s1 % size), &l1, &r1);
            out[2 * f] += (l0 + (l1 - l0) * t) * gain * pl;
            out[2 * f + 1] += (r0 + (r1 - r0) * t) * gain * pr;
            double before = b->pos;
            advance(b, step * blk);
            if (b->looping && b->pos < before) lp->laps++;
        }
        lp->last = b->pos;
    }
    pthread_mutex_unlock(p_lock);
    x2_video_mix(out, frames, rate);
    if (x2_xact_mix) x2_xact_mix(out, frames, rate);
    if (x2_xaudio2_mix) x2_xaudio2_mix(out, frames, rate);
    for (uint32_t i = 0; i < frames * 2; i++) out[i] = soft(out[i]);
}

/* adresse d'un symbole (même statique) de l'exécutable, d'après sa table .symtab */
static uintptr_t exe_base;
static int find_base(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size; (void)data;
    if (info->dlpi_name && info->dlpi_name[0]) return 0;
    exe_base = info->dlpi_addr;
    return 1;
}
static int find_symbols(const char **names, uintptr_t *addrs, int n) {
    FILE *f = fopen("/proc/self/exe", "rb");
    if (!f) return 0;
    struct stat st;
    if (fstat(fileno(f), &st) < 0) { fclose(f); return 0; }
    uint8_t *img = malloc(st.st_size);
    int found = 0;
    if (img && fread(img, 1, st.st_size, f) == (size_t)st.st_size) {
        Elf64_Ehdr *eh = (Elf64_Ehdr *)img;
        Elf64_Shdr *sh = (Elf64_Shdr *)(img + eh->e_shoff);
        for (int s = 0; s < eh->e_shnum; s++) {
            if (sh[s].sh_type != SHT_SYMTAB) continue;
            Elf64_Sym *sym = (Elf64_Sym *)(img + sh[s].sh_offset);
            const char *str = (const char *)(img + sh[sh[s].sh_link].sh_offset);
            size_t cnt = sh[s].sh_size / sizeof *sym;
            for (size_t k = 0; k < cnt; k++)
                for (int j = 0; j < n; j++)
                    if (!addrs[j] && sym[k].st_value && !strcmp(str + sym[k].st_name, names[j])) { addrs[j] = exe_base + sym[k].st_value; found++; }
        }
    }
    free(img);
    fclose(f);
    return found == n;
}

static int hook_mixer(void) {
    if (getenv("X2FIX_NOMIX") || !x2_dsound_mix || !x2_video_mix || !x2_event_set) return 0;
    dl_iterate_phdr(find_base, NULL);
    const char *names[] = {"buffers", "ds_lock", "backend_drives"};
    uintptr_t a[3] = {0};
    if (!find_symbols(names, a, 3)) return 0;
    p_buffers = (Buf **)a[0]; p_lock = (pthread_mutex_t *)a[1]; p_drives = (bool *)a[2];
    /* x2_dsound_mix : movabs rax, mix ; jmp rax */
    uint8_t code[12] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0};
    uintptr_t target = (uintptr_t)mix, fn = (uintptr_t)x2_dsound_mix;
    memcpy(code + 2, &target, 8);
    uintptr_t page = fn & ~(uintptr_t)4095;
    if (mprotect((void *)page, 8192, PROT_READ | PROT_WRITE | PROT_EXEC)) return 0;
    memcpy((void *)fn, code, sizeof code);
    mprotect((void *)page, 8192, PROT_READ | PROT_EXEC);
    __builtin___clear_cache((char *)fn, (char *)fn + sizeof code);
    return 1;
}

/* (4) bouton ≡ du Steam Deck = touche 1 (Start). En mode bureau, Steam intercepte ≡ avant la manette
 * virtuelle : on lit directement les rapports bruts de la manette (hidraw, lecture seule, partagée
 * avec Steam) et on écrit l'état de la touche 1 dans le tableau clavier de SDL (lu par le jeu).
 * Rapport 0x09 : octets 8-11 = boutons, bit 0x4000 = ≡. Désactivable : X2FIX_NOSTART=1. */
#include <dirent.h>
#include <poll.h>
#define DECK_START 0x4000u
#define SCANCODE_1 30
static bool *keystate;
static void push_quit(void);
#define DECK_VIEW 0x1000u
static int open_deck(int *fds, int max) {
    int n = 0;
    DIR *d = opendir("/sys/class/hidraw");
    if (!d) return 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < max) {
        if (e->d_name[0] == '.') continue;
        char path[300], line[256];
        snprintf(path, sizeof path, "/sys/class/hidraw/%s/device/uevent", e->d_name);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        bool deck = false;
        while (fgets(line, sizeof line, f))
            if (!strncmp(line, "HID_ID=", 7) && strstr(line, "000028DE:00001205")) deck = true;
        fclose(f);
        if (!deck) continue;
        snprintf(path, sizeof path, "/dev/%s", e->d_name);
        int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
        if (fd >= 0) fds[n++] = fd;
    }
    closedir(d);
    return n;
}
static void *deck_start(void *arg) {
    (void)arg;
    bool held = false;
    for (;;) {
        int fds[8], n = open_deck(fds, 8);
        if (!n) { sleep(2); continue; }
        struct pollfd pf[8];
        for (int i = 0; i < n; i++) pf[i] = (struct pollfd){fds[i], POLLIN, 0};
        bool dead = false;
        while (!dead) {
            if (poll(pf, n, 500) < 0 && errno != EINTR) break;
            for (int i = 0; i < n; i++) {
                if (pf[i].revents & (POLLERR | POLLHUP | POLLNVAL)) { dead = true; continue; }
                if (!(pf[i].revents & POLLIN)) continue;
                uint8_t r[64];
                ssize_t len = read(fds[i], r, sizeof r);
                if (len < 0 && errno != EAGAIN) { dead = true; continue; }
                if (len < 12 || r[2] != 0x09) continue;
                uint32_t btn = r[8] | r[9] << 8 | r[10] << 16 | (uint32_t)r[11] << 24;
                if ((btn & (DECK_START | DECK_VIEW)) == (DECK_START | DECK_VIEW)) push_quit();
                bool now = btn & DECK_START;
                if (now != held) { keystate[SCANCODE_1] = now; held = now; fprintf(stderr, "[x2-fix] Deck ≡ %s\n", now ? "appuyé" : "relâché"); }
            }
        }
        if (held) { keystate[SCANCODE_1] = false; held = false; }
        for (int i = 0; i < n; i++) close(fds[i]);
        sleep(1);
    }
    return NULL;
}
/* (5) Échap ne quitte plus le jeu : en mode bureau, Steam change B, Y et ≡ du Deck en Échap, que
 * x2-player prend pour « quitter ». Un filtre d'événements SDL l'écarte. Pour quitter : ⧉ + ≡
 * (lu sur la manette brute) ou fermer la fenêtre. Garder Échap : X2FIX_KEEPESC=1. */
typedef bool (*EventFilter)(void *, void *);
static void (*sdl_set_filter)(EventFilter, void *);
static uint32_t (*sdl_was_init)(uint32_t);
static bool (*sdl_push)(void *);
static bool no_escape(void *ud, void *ev) {
    (void)ud;
    const uint8_t *e = ev;
    uint32_t type, sc;
    memcpy(&type, e, 4);
    memcpy(&sc, e + 24, 4);
    if ((type == 0x300 || type == 0x301) && (sc == 41 || sc == 270)) return false; /* Échap, AC_BACK */
    return true;
}
static void *filter_setup(void *arg) {
    (void)arg;
    for (int i = 0; i < 600; i++) { /* jusqu'à 60 s pour que SDL démarre */
        if (sdl_was_init(0x4000)) { usleep(200000); sdl_set_filter(no_escape, NULL); return NULL; }
        usleep(100000);
    }
    return NULL;
}
static void push_quit(void) {
    uint8_t ev[128] = {0};
    uint32_t type = 0x100; /* SDL_EVENT_QUIT */
    memcpy(ev, &type, 4);
    if (sdl_push) sdl_push(ev);
}
static void hook_start(void) {
    if (!exe_base) dl_iterate_phdr(find_base, NULL);
    const char *names[] = {"SDL_GetKeyboardState", "SDL_SetEventFilter", "SDL_WasInit", "SDL_PushEvent"};
    uintptr_t a[4] = {0};
    if (!find_symbols(names, a, 4)) { fprintf(stderr, "[x2-fix] boutons du Deck non branchés\n"); return; }
    sdl_set_filter = (void *)a[1]; sdl_was_init = (void *)a[2]; sdl_push = (void *)a[3];
    pthread_t t;
    if (!getenv("X2FIX_KEEPESC") && pthread_create(&t, NULL, filter_setup, NULL) == 0) pthread_detach(t);
    if (getenv("X2FIX_NOSTART")) return;
    keystate = ((bool *(*)(int *))a[0])(NULL);
    if (!keystate || pthread_create(&t, NULL, deck_start, NULL)) { fprintf(stderr, "[x2-fix] Start du Deck non branché\n"); return; }
    pthread_detach(t);
}

/* (6) Filtre scanlines (lignes de balayage CRT), rendu Vulkan. Option du launcher, champ
 * « environnement » du jeu, une ligne :
 *   X2FIX_SCANLINES=50          force des lignes sombres en % (1-100 ; 0 ou absent = désactivé)
 *   X2FIX_SCANLINES_LINES=240   nombre de lignes sur la hauteur de l'image (défaut 240)
 * Fonctionnement : gfx_present_fit (qui calcule le rectangle de l'image à chaque présentation) est
 * remplacé par une copie qui, appelée depuis gfx_vk_present, ajoute à la couche de superposition du
 * lecteur (celle des contrôles tactiles, dessinée par-dessus l'image dans la même passe) un quad
 * noir dont l'alpha vient d'une texture 1 x hauteur à la résolution de l'écran, donc sans moiré. */
typedef uint32_t (*OvTexFn)(uint32_t, const uint8_t *, uint32_t, uint32_t);
typedef void (*OvQuadFn)(float, float, float, float, uint32_t, int, float, float, float, float);
static OvTexFn sl_tex;
static OvQuadFn sl_quad;
static int32_t *sl_parea[4];
static uintptr_t sl_present;
static float sl_force;
static int sl_lines = 240;
static int vid_int;            /* X2VID_SCALE=1 : image à un multiple entier de sa taille (pixels nets) */
static uint32_t *sl_src;       /* taille de l'image du jeu (x2_vid_src de gfx_vk.c) */
static int jump_to(uintptr_t fn, void *target) {
    uint8_t code[12] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0}; /* movabs rax, cible ; jmp rax */
    uintptr_t t = (uintptr_t)target;
    memcpy(code + 2, &t, 8);
    uintptr_t page = fn & ~(uintptr_t)4095;
    if (mprotect((void *)page, 8192, PROT_READ | PROT_WRITE | PROT_EXEC)) return 0;
    memcpy((void *)fn, code, sizeof code);
    mprotect((void *)page, 8192, PROT_READ | PROT_EXEC);
    __builtin___clear_cache((char *)fn, (char *)fn + sizeof code);
    return 1;
}
static void scanlines(int32_t x, int32_t y, int32_t w, int32_t h) {
    static uint32_t id, built_h;
    if (h <= 0 || w <= 0 || h > 8192) return;
    if (!id || built_h != (uint32_t)h) {
        uint8_t *px = calloc((size_t)h, 4);
        if (!px) return;
        for (int r = 0; r < h; r++) {
            float dark = 0;
            for (int k = 0; k < 4; k++) { /* 4 sous-échantillons par ligne d'écran */
                float p = ((float)r + ((float)k + 0.5f) / 4) / (float)h * (float)sl_lines;
                float b = sinf((p - floorf(p)) * 3.14159265f); /* 1 au centre d'une ligne, 0 entre deux */
                dark += 1.0f - b * b;
            }
            px[4 * r + 3] = (uint8_t)(dark / 4 * sl_force * 255.0f + 0.5f);
        }
        id = sl_tex(id, px, 1, (uint32_t)h);
        free(px);
        built_h = (uint32_t)h;
        return; /* envoyée au GPU à la présentation suivante : rien à dessiner avant */
    }
    sl_quad((float)x, (float)y, (float)w, (float)h, id, 1, 0, 0, 0, 1);
}
static void net_draw(int32_t x, int32_t y, int32_t w, int32_t h);
static void rk_draw(int32_t x, int32_t y, int32_t w, int32_t h);
static void fit(uint32_t ww, uint32_t wh, float aspect, int32_t *x, int32_t *y, int32_t *w, int32_t *h) {
    int32_t ax = 0, ay = 0, aw = (int32_t)ww, ah = (int32_t)wh;
    int32_t p0 = *sl_parea[0], p1 = *sl_parea[1], p2 = *sl_parea[2], p3 = *sl_parea[3];
    if (p2 > 0 && p3 > 0 && p0 + p2 <= aw && p1 + p3 <= ah) ax = p0, ay = p1, aw = p2, ah = p3;
    int32_t vw = aw, vh = ah;
    if ((float)aw / (float)ah > aspect)
        vw = (int32_t)((float)ah * aspect);
    else
        vh = (int32_t)((float)aw / aspect);
    if (vid_int && sl_src && sl_src[0] && sl_src[1]) {
        float bw = (float)sl_src[0], bh = bw / aspect;
        float k = floorf((float)vw / bw), k2 = floorf((float)vh / bh);
        if (k2 < k) k = k2;
        if (k >= 1.0f) { vw = (int32_t)(k * bw); vh = (int32_t)(k * bh); }
    }
    *x = ax + (aw - vw) / 2;
    *y = ay + (ah - vh) / 2;
    *w = vw;
    *h = vh;
    uintptr_t ret = (uintptr_t)__builtin_return_address(0);
    if (ret > sl_present && ret < sl_present + 0x2000) {
        if (sl_force > 0) scanlines(*x, *y, vw, vh);
        net_draw(*x, *y, vw, vh);
        rk_draw(*x, *y, vw, vh);
    }
}
static void hook_scanlines(void) {
    { const char *si = getenv("X2VID_SCALE"); vid_int = si && atoi(si) == 1; }
    const char *v = getenv("X2FIX_SCANLINES");
    if (!v || !*v) return;
    int f = atoi(v);
    if (f <= 0) return;
    if (f > 100) f = 100;
    sl_force = (float)f / 100.0f;
    const char *l = getenv("X2FIX_SCANLINES_LINES");
    if (l && atoi(l) >= 32 && atoi(l) <= 2160) sl_lines = atoi(l);
}
/* remplace gfx_present_fit (scanlines et/ou voyant de la netplay) */
static int overlay_install(void) {
    if (sl_present) return 1;
    if (!exe_base) dl_iterate_phdr(find_base, NULL);
    const char *names[] = {"gfx_present_fit", "gfx_vk_present", "gfx_vk_overlay_tex", "gfx_vk_overlay_quad",
                           "parea.0", "parea.1", "parea.2", "parea.3"};
    uintptr_t a[8] = {0};
    if (!find_symbols(names, a, 8)) { fprintf(stderr, "[x2-fix] superposition : symboles introuvables\n"); return 0; }
    sl_present = a[1]; sl_tex = (OvTexFn)a[2]; sl_quad = (OvQuadFn)a[3];
    for (int i = 0; i < 4; i++) sl_parea[i] = (int32_t *)a[4 + i];
    if (!jump_to(a[0], (void *)fit)) { sl_present = 0; return 0; }
    { const char *nm[] = {"x2_vid_src"}; uintptr_t ad[1] = {0}; if (find_symbols(nm, ad, 1)) sl_src = (uint32_t *)ad[0]; }
    if (sl_force > 0) fprintf(stderr, "[x2-fix] scanlines %d %% sur %d lignes\n", (int)(sl_force * 100 + 0.5f), sl_lines);
    return 1;
}

/* (8) Horloge déterministe (préparation de la netplay), X2FIX_DETCLOCK=1. Le jeu lit le temps par
 * GetTickCount / timeGetTime / QueryPerformanceCounter (x2_guest_ns) et GetLocalTime /
 * GetSystemTimeAsFileTime / _time32 (gettimeofday, time) : l'heure réelle rend deux parties jouées
 * avec les mêmes boutons différentes (tirage du CPU adverse...). Ici l'horloge du jeu avance de
 * 1/60 s par image présentée (x2_guest_clock_frame), plus 1 µs par lecture (boucles d'attente), et
 * la date est fixe (1er déc. 2011 12:00 UTC + temps du jeu). Le rythme du runtime reste en temps réel. */
#include <dlfcn.h>
#include <sys/time.h>
#include <time.h>
static int dc_on;
static uint64_t dc_frames, dc_last;
static pthread_mutex_t dc_lock = PTHREAD_MUTEX_INITIALIZER;
#define DC_N 7
static uintptr_t dc_rng[DC_N][2]; /* [début, fin) des fonctions de date du jeu */
static const char *dc_names[DC_N] = {"c_time32", "c_ctime32", "GetLocalTime", "GetSystemTimeAsFileTime", "c_time64", "GetSystemTime", "GetTimeZoneInformation"};
static uint64_t (*dc_count)(void);
static uint64_t date_ns(void) { return dc_on == 2 ? dc_count() * 16666667ull : 0; }
/* Sans image pendant plus de 250 ms (chargement, attente d'un périphérique), l'horloge virtuelle
 * rattrape le temps réel au-delà de ce seuil : sinon une boucle « Sleep(1) jusqu'à t0 + 3 s » ne
 * finirait jamais. Pendant le jeu (60 images/s) elle ne dépend que du nombre d'images. */
static uint64_t (*dc_real)(void); /* x2_time_ns, horloge réelle du runtime */
static uint64_t dc_stall, dc_frame_real;
static uint64_t det_ns(void) {
    pthread_mutex_lock(&dc_lock);
    uint64_t now = dc_real();
    if (!dc_frame_real) dc_frame_real = now;
    if (now > dc_frame_real + 250000000ull) {
        dc_stall += now - dc_frame_real - 250000000ull;
        dc_frame_real = now - 250000000ull;
    }
    uint64_t t = 10000000000ull + dc_frames * 16666667ull + dc_stall;
    if (t < dc_last + 1000) t = dc_last + 1000;
    dc_last = t;
    pthread_mutex_unlock(&dc_lock);
    return t;
}
static void det_frame(void) {
    pthread_mutex_lock(&dc_lock);
    dc_frames++;
    dc_frame_real = dc_real();
    pthread_mutex_unlock(&dc_lock);
}
static int from_game_date(uintptr_t ret) {
    for (int i = 0; i < DC_N; i++)
        if (ret >= dc_rng[i][0] && ret < dc_rng[i][1]) return 1;
    return 0;
}
#define DC_EPOCH 1322740800ull /* 2011-12-01 12:00:00 UTC */
time_t time(time_t *out) {
    static time_t (*real)(time_t *);
    if (dc_on && from_game_date((uintptr_t)__builtin_return_address(0))) {
        time_t t = (time_t)(DC_EPOCH + (dc_on == 2 ? date_ns() : det_ns()) / 1000000000ull);
        if (out) *out = t;
        return t;
    }
    if (!real) real = (time_t (*)(time_t *))dlsym(RTLD_NEXT, "time");
    return real(out);
}
int gettimeofday(struct timeval *restrict tv, void *restrict tz) {
    static int (*real)(struct timeval *restrict, void *restrict);
    if (dc_on && tv && from_game_date((uintptr_t)__builtin_return_address(0))) {
        uint64_t ns = dc_on == 2 ? date_ns() : det_ns();
        tv->tv_sec = (time_t)(DC_EPOCH + ns / 1000000000ull);
        tv->tv_usec = (suseconds_t)(ns % 1000000000ull / 1000ull);
        return 0;
    }
    if (!real) real = (int (*)(struct timeval *restrict, void *restrict))dlsym(RTLD_NEXT, "gettimeofday");
    return real(tv, tz);
}
/* GetSystemTime (CLOCK_REALTIME) et l'heure locale de GetLocalTime / GetTimeZoneInformation : en
 * heure universelle, pour que deux consoles de fuseaux différents lisent la même date. */
int clock_gettime(clockid_t clk, struct timespec *ts) {
    static int (*real)(clockid_t, struct timespec *);
    if (dc_on && clk == CLOCK_REALTIME && from_game_date((uintptr_t)__builtin_return_address(0))) {
        uint64_t ns = dc_on == 2 ? date_ns() : det_ns();
        ts->tv_sec = (time_t)(DC_EPOCH + ns / 1000000000ull);
        ts->tv_nsec = (long)(ns % 1000000000ull);
        return 0;
    }
    if (!real) real = (int (*)(clockid_t, struct timespec *))dlsym(RTLD_NEXT, "clock_gettime");
    return real(clk, ts);
}
struct tm *localtime_r(const time_t *restrict t, struct tm *restrict out) {
    static struct tm *(*real)(const time_t *restrict, struct tm *restrict);
    if (dc_on && from_game_date((uintptr_t)__builtin_return_address(0))) return gmtime_r(t, out);
    if (!real) real = (struct tm *(*)(const time_t *restrict, struct tm *restrict))dlsym(RTLD_NEXT, "localtime_r");
    return real(t, out);
}
/* les fonctions de date du jeu (toutes, sinon les quatre premières des anciens lecteurs) */
static int find_sized(const char **names, uintptr_t (*out)[2], int n);
static int dc_find(void) { return find_sized(dc_names, dc_rng, DC_N) || find_sized(dc_names, dc_rng, 4); }
/* adresse et taille de symboles de l'exécutable */
static int find_sized(const char **names, uintptr_t (*out)[2], int n) {
    uintptr_t a[16] = {0};
    if (n > 16 || !find_symbols(names, a, n)) return 0;
    FILE *f = fopen("/proc/self/exe", "rb");
    if (!f) return 0;
    struct stat st;
    fstat(fileno(f), &st);
    uint8_t *img = malloc(st.st_size);
    int ok = img && fread(img, 1, st.st_size, f) == (size_t)st.st_size;
    fclose(f);
    if (ok) {
        Elf64_Ehdr *eh = (Elf64_Ehdr *)img;
        Elf64_Shdr *sh = (Elf64_Shdr *)(img + eh->e_shoff);
        for (int s = 0; s < eh->e_shnum; s++) {
            if (sh[s].sh_type != SHT_SYMTAB) continue;
            Elf64_Sym *sym = (Elf64_Sym *)(img + sh[s].sh_offset);
            size_t cnt = sh[s].sh_size / sizeof *sym;
            for (size_t k = 0; k < cnt; k++)
                for (int j = 0; j < n; j++)
                    if (sym[k].st_value && exe_base + sym[k].st_value == a[j]) { out[j][0] = a[j]; out[j][1] = a[j] + sym[k].st_size; }
        }
    }
    free(img);
    return ok;
}
static void hook_detclock(void) {
    const char *v = getenv("X2FIX_DETCLOCK");
    if (!v || atoi(v) <= 0) return;
    if (!exe_base) dl_iterate_phdr(find_base, NULL);
    const char *names[] = {"x2_guest_ns", "x2_guest_clock_frame", "x2_time_ns"};
    uintptr_t a[3] = {0};
    if (!find_symbols(names, a, 3) || !dc_find()) { fprintf(stderr, "[x2-fix] horloge déterministe : symboles introuvables\n"); return; }
    if (atoi(v) == 2) { /* date seule : avance avec les images présentées, horloge du jeu inchangée */
        const char *fc[] = {"gfx_frame_count"};
        uintptr_t b[1] = {0};
        if (!find_symbols(fc, b, 1)) return;
        dc_count = (uint64_t (*)(void))b[0];
        dc_on = 2;
        fprintf(stderr, "[x2-fix] date déterministe active\n");
        return;
    }
    dc_real = (uint64_t (*)(void))a[2];
    if (!jump_to(a[0], (void *)det_ns) || !jump_to(a[1], (void *)det_frame)) return;
    dc_on = 1;
    fprintf(stderr, "[x2-fix] horloge déterministe active\n");
}

/* (9) Jeu en ligne (netplay « lockstep » à délai), expérimental. Champ « environnement » du jeu :
 *   X2NET_MODE=host | join     héberger (joueur 1) ou rejoindre (joueur 2)
 *   X2NET_PEER=adresse[:port]  l'autre console (obligatoire pour rejoindre ; conseillé aussi pour
 *                              l'hôte : les deux côtés s'envoient des paquets, ce qui ouvre la plupart
 *                              des box/routeurs sans redirection de port)
 *   X2NET_PORT=7200            port UDP local (défaut 7200)
 *   X2NET_DELAY=3              délai en images de CE joueur (0-15 ; +1 par ~16 ms de ping) : chacun
 *                              retarde ses propres boutons ; sans X2NET_DELAY, l'invité prend celui de l'hôte
 * Les deux consoles font tourner le jeu entier et n'échangent que les boutons : à la fin de chaque
 * image (x2_guest_clock_frame), on envoie les boutons locaux pour l'image n + délai et on attend ceux
 * de l'autre pour l'image n, puis on écrit l'état JVS des deux joueurs (jvs_set_inputs n'écrit plus
 * directement). L'attente est retirée de l'horloge du jeu. Le hasard du jeu (Mersenne Twister amorcé
 * par timeGetTime, Gouketsuji) reçoit une graine commune choisie par l'hôte. Contrôle de
 * désynchronisation toutes les 2 s (empreinte de l'état du générateur). Voyant en haut à gauche :
 * orange = connexion, vert = connecté (10 s), jaune = attente réseau, rouge = désynchronisé.
 * Replays : avec X2_REPLAY_FILE=chemin (écrit par le launcher ; relatif : dans X2_REPLAY_DIR), chaque
 * partie en ligne est enregistrée (en-tête RpHead puis, par image, le numéro d'image et les boutons
 * des deux joueurs : 12 octets, ~2,6 Mo par heure). X2NET_MODE=replay X2_REPLAY_FILE=chemin la rejoue
 * sans réseau (mêmes graine, délai et horloge du jeu) ; à la fin le jeu se ferme (X2_REPLAY_EXIT=0 :
 * il reste ouvert et rend la main à la manette).
 * Spectateurs : X2NET_MODE=watch X2NET_PEER=hôte[:port] suit le match d'un hôte (jusqu'à 8 spectateurs
 * par hôte ; X2NET_SPECTATORS=0 chez l'hôte : aucun). Le spectateur reçoit l'en-tête (graine, délai) puis
 * les boutons confirmés des deux joueurs depuis le lancement du jeu, redemande ce qui manque, rattrape le
 * direct en accéléré puis le suit avec ~1,5 s de retard. Il n'envoie aucun bouton et ne compte pas au
 * classement. Paquets du spectateur : côté 3 (ignorés par les versions sans spectateur, qui jouent donc
 * toujours avec un hôte récent). Avec X2_REPLAY_FILE, le spectateur enregistre aussi un replay. */
#include <arpa/inet.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sched.h>
#include <sys/syscall.h>

#define NP_MAGIC 0x504e3258u /* "X2NP" */
#define NP_VER 3 /* 2 : horloge du démarrage figée sur la graine commune (0.9.3) ; 3 : fils, maths, sons et vidéos déterministes (0.9.4) */
#define NP_RING 4096
#define NP_CHK 120 /* images entre deux contrôles */
enum { NP_HELLO = 1, NP_INPUT = 2, NP_BYE = 3 };
/* spectateurs (4 et 5 : classement) : demande (spectateur -> hôte), en-tête, boutons, fin, attente */
enum { NP_WATCH = 6, NP_SPEC_HEAD = 7, NP_SPEC_IN = 8, NP_SPEC_END = 9, NP_SPEC_WAIT = 10 };
#define NP_SPECTATOR 3 /* côté des paquets d'un spectateur */
typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t type, side;
    uint16_t ver;
    uint32_t a, b, c, d;
    uint32_t first;
    uint8_t n;
    uint32_t in[64];
} NpPkt;
#define NP_HDR ((int)(sizeof(NpPkt) - 64 * sizeof(uint32_t)))

static int net_on, np_side, np_fd = -1, np_state; /* état : 0 connexion, 1 en jeu, 2 hors ligne */
static struct sockaddr_in np_peer;
static int np_have_peer, np_got_hello, np_peer_ok, np_desync, np_goketsuji;
static uint32_t np_delay = 3, np_seed, np_seeds, np_game;
static int np_delay_set; /* X2NET_DELAY donné : ce joueur garde son délai */
static uint32_t np_cfg; /* empreinte des réglages de boutons du jeu (doivent être identiques) */
#define RP_MAGIC 0x50523258u /* "X2RP" */
#define RP_VER 1
typedef struct { uint32_t magic, ver, np_ver, game, seed, cfg, delay, side, goketsuji, first, reserved[6]; } RpHead; /* 64 octets */
typedef struct { uint32_t n, a, b; } RpRec;
static int np_replay;  /* X2NET_MODE=replay */
static int np_watch;   /* X2NET_MODE=watch : spectateur */
static int np_solo;    /* X2NET_MODE=solo : partie locale diffusée (les deux joueurs sur cette console, spectateurs seulement) */
static uint32_t np_solo_b; /* solo : boutons du joueur 2 local */
static volatile int np_fast; /* spectateur en rattrapage : Sleep ne dort pas */
static FILE *rp_out, *rp_in;
static RpRec rp_next;
static int rp_have, rp_end_left = -1;
static uint64_t rp_count;
static pthread_mutex_t np_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t np_cond = PTHREAD_COND_INITIALIZER;
static pthread_once_t np_once = PTHREAD_ONCE_INIT;
static uint32_t np_local[NP_RING], np_remote[NP_RING];
static uint64_t np_lnext, np_rnext, np_peer_need, np_last_rx, np_connected_at, np_waiting_since;
static volatile uint32_t np_local_now; /* boutons locaux du moment (fil du rendu) */
static struct { uint32_t f, h; } np_chk_l[64], np_chk_r[64];
/* runtime */
static uint8_t *np_sys;
static uint16_t *np_sw, *np_coins;
static bool *np_cprev[2];
static pthread_mutex_t *np_jvs_lock;
static int64_t *np_off, *np_last_present;
static uint64_t *np_frames;
static uint64_t np_frame_now(void) { return np_frames ? *np_frames : 0; }
static uint64_t (*np_time)(void);
static HostFn np_tick;

static uint64_t np_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
/* Horloge du lecteur en accéléré (spectateur qui rattrape le direct, replay X2_REPLAY_SPEED > 1) :
 * x2-player cale chaque image sur 1/60 s de son horloge (x2_time_ns) ; remplacée ici par une horloge
 * qui avance `speed` fois plus vite que le temps réel, sans jamais reculer. */
static pthread_mutex_t wp_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t wp_real0, wp_fake0;
static double wp_speed = 1;
static uint64_t wp_now(void) {
    pthread_mutex_lock(&wp_lock);
    uint64_t r = np_now();
    if (!wp_real0) wp_real0 = wp_fake0 = r;
    uint64_t f = wp_fake0 + (uint64_t)((double)(r - wp_real0) * wp_speed);
    pthread_mutex_unlock(&wp_lock);
    return f;
}
static void wp_set(double speed) {
    if (speed == wp_speed) return;
    pthread_mutex_lock(&wp_lock);
    uint64_t r = np_now();
    if (wp_real0) wp_fake0 += (uint64_t)((double)(r - wp_real0) * wp_speed);
    else wp_fake0 = r;
    wp_real0 = r;
    wp_speed = speed;
    pthread_mutex_unlock(&wp_lock);
}

static void jvs_write_state(uint8_t sys, uint16_t p1, uint16_t p2, bool c1, bool c2) { /* = jvs_set_inputs 0.7.6 */
    pthread_mutex_lock(np_jvs_lock);
    *np_sys = sys;
    np_sw[0] = p1;
    np_sw[1] = p2;
    bool c[2] = {c1, c2};
    for (int i = 0; i < 2; i++) {
        if (c[i] && !*np_cprev[i]) np_coins[i]++;
        *np_cprev[i] = c[i];
    }
    pthread_mutex_unlock(np_jvs_lock);
}
static void np_jvs_set(uint8_t sys, uint16_t p1, uint16_t p2, bool c1, bool c2) {
    if (net_on && np_state < 2 && np_solo) { /* solo diffusé : les deux joueurs de cette console */
        np_local_now = (uint32_t)p1 | (uint32_t)c1 << 16 | (uint32_t)sys << 24;
        np_solo_b = (uint32_t)p2 | (uint32_t)c2 << 16 | (uint32_t)sys << 24;
        return;
    }
    if (net_on && np_state < 2) { /* boutons du joueur local, quelle que soit sa manette */
        np_local_now = (uint32_t)(p1 | p2) | (uint32_t)(c1 || c2) << 16 | (uint32_t)sys << 24;
        return;
    }
    jvs_write_state(sys, p1, p2, c1, c2);
}

static void np_sendto(NpPkt *p, int n) {
    if (np_fd < 0 || !np_have_peer) return;
    static int drop = -1; /* X2NET_TEST_DROP=% : perte de paquets simulée (tests) */
    if (drop < 0) drop = getenv("X2NET_TEST_DROP") ? atoi(getenv("X2NET_TEST_DROP")) : 0;
    if (drop > 0 && (int)(np_now() / 1000 % 100) < drop) return;
    p->magic = NP_MAGIC;
    p->side = (uint8_t)np_side;
    p->ver = NP_VER;
    sendto(np_fd, p, (size_t)(NP_HDR + n * 4), 0, (struct sockaddr *)&np_peer, sizeof np_peer);
}
static void np_hello(void) { /* appelé verrou pris */
    NpPkt p = {0};
    p.type = NP_HELLO;
    p.a = np_game;
    p.b = np_seed;
    p.c = np_delay;
    p.d = (uint32_t)np_got_hello;
    p.first = np_cfg;
    np_sendto(&p, 0);
}
static void np_send_inputs(void) { /* appelé verrou pris */
    NpPkt p = {0};
    p.type = NP_INPUT;
    uint64_t from = np_peer_need, cnt = np_lnext > from ? np_lnext - from : 0;
    if (cnt > 64) cnt = 64;
    p.first = (uint32_t)from;
    p.n = (uint8_t)cnt;
    for (uint64_t i = 0; i < cnt; i++) p.in[i] = np_local[(from + i) % NP_RING];
    p.b = (uint32_t)np_rnext;
    for (int k = 0; k < 64; k++) /* dernier contrôle local */
        if (np_chk_l[k].f > p.c) p.c = np_chk_l[k].f, p.d = np_chk_l[k].h;
    np_sendto(&p, (int)cnt);
}
static void np_compare(uint32_t f) {
    int k = (int)(f / NP_CHK % 64);
    if (f && np_chk_l[k].f == f && np_chk_r[k].f == f && np_chk_l[k].h != np_chk_r[k].h && !np_desync) {
        np_desync = 1;
        fprintf(stderr, "[x2-net] DÉSYNCHRONISATION à l'image %u : les deux parties ne sont plus identiques, relancez le jeu des deux côtés\n", f);
    }
}
static void rk_rx(const NpPkt *p);
static void rk_frame(uint64_t n);
static void sp_rx(const NpPkt *p, int len, const struct sockaddr_in *src);
static void sp_host_end(void);
static void rk_init(const char *id);
static void *np_rx(void *arg) {
    (void)arg;
    for (;;) {
        NpPkt p;
        struct sockaddr_in src;
        socklen_t sl = sizeof src;
        ssize_t r = recvfrom(np_fd, &p, sizeof p, 0, (struct sockaddr *)&src, &sl);
        if (r < NP_HDR || p.magic != NP_MAGIC) continue;
        if (np_watch || p.side == NP_SPECTATOR) { /* spectateur, ou demande d'un spectateur à l'hôte */
            if (p.ver == NP_VER) sp_rx(&p, (int)r, &src);
            continue;
        }
        if (p.side == np_side || p.side < 1 || p.side > 2) continue;
        pthread_mutex_lock(&np_lock);
        if (p.ver != NP_VER) {
            if (np_state == 0) fprintf(stderr, "[x2-net] l'autre console a une autre version du correctif (%u, ici %u)\n", p.ver, NP_VER);
            pthread_mutex_unlock(&np_lock);
            continue;
        }
        if (!np_have_peer || np_peer.sin_addr.s_addr != src.sin_addr.s_addr || np_peer.sin_port != src.sin_port) {
            if (np_state == 0) fprintf(stderr, "[x2-net] contact avec %s:%u\n", inet_ntoa(src.sin_addr), ntohs(src.sin_port));
            np_peer = src; /* l'adresse vue d'ici (traduction d'adresse de la box) */
            np_have_peer = 1;
        }
        np_last_rx = np_now();
        if (p.type == NP_HELLO) {
            static int warned;
            if (p.a != np_game) {
                if (np_state == 0 && !warned++) fprintf(stderr, "[x2-net] l'autre console lance un autre jeu ou une autre version\n");
            } else if (p.first != np_cfg) {
                if (np_state == 0 && !warned++)
                    fprintf(stderr, "[x2-net] réglages des boutons différents sur l'autre console (drive_d/save/20111031/key_config) : "
                                    "copiez ce dossier d'une console à l'autre, ou faites « retour aux réglages par défaut » des deux côtés\n");
            } else {
                if (np_side == 2 && np_state == 0) { np_seed = p.b; if (!np_delay_set) np_delay = p.c; }
                np_got_hello = 1;
                if (p.d) np_peer_ok = 1;
                if (np_state == 1 || !p.d) np_hello();
            }
        } else if (p.type == NP_INPUT && np_state == 1) {
            np_peer_ok = 1;
            for (uint32_t i = 0; i < p.n && i < 64; i++) {
                uint64_t f = (uint64_t)p.first + i;
                if (f == np_rnext) { np_remote[f % NP_RING] = p.in[i]; np_rnext++; }
            }
            if (p.b > np_peer_need) np_peer_need = p.b;
            if (p.c) {
                int k = (int)(p.c / NP_CHK % 64);
                np_chk_r[k].f = p.c;
                np_chk_r[k].h = p.d;
                np_compare(p.c);
            }
        } else if (p.type == 4 || p.type == 5) { /* NP_PROFILE, NP_RESULT : classement */
            rk_rx(&p);
        } else if (p.type == NP_BYE && np_state == 1) {
            fprintf(stderr, "[x2-net] l'autre joueur a quitté : la partie continue hors ligne\n");
            np_state = 2;
            if (np_side == 1) sp_host_end();
        }
        pthread_cond_broadcast(&np_cond);
        pthread_mutex_unlock(&np_lock);
    }
    return NULL;
}
static const void **np_game_var;
static void np_config_hash(void) {
    char cmd[8192], path[4400];
    int fd = open("/proc/self/cmdline", O_RDONLY);
    ssize_t n = fd >= 0 ? read(fd, cmd, sizeof cmd - 1) : -1;
    if (fd >= 0) close(fd);
    np_cfg = 1;
    if (n <= 0) return;
    cmd[n] = 0;
    const char *dir = cmd + strlen(cmd) + 1; /* x2-player <dossier du jeu> ... */
    if (dir >= cmd + n) return;
    for (int k = 0; k < 2; k++) {
        snprintf(path, sizeof path, "%s/drive_d/save/20111031/key_config/%d.dat", dir, k);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        int c;
        while ((c = fgetc(f)) != EOF) np_cfg = (np_cfg ^ (uint8_t)c) * 16777619u;
        fclose(f);
    }
}
/* Rumble Fish 2 : son générateur de hasard (un mot en 0x687228) est consulté un nombre de fois qui
 * varie d'une console à l'autre (décor différent) : on le recale à chaque image sur la graine commune.
 * Le classement des fils (vs_*) est coupé pour ce jeu : avec lui, le chargement après la pièce ne
 * finissait jamais (tous les fils en attente, fil principal qui tourne sur Sleep(0)). */
static int np_rumble;
static void np_ident(void) { /* x2_game n'est rempli qu'au chargement du jeu */
    const void *game = *np_game_var;
    const char *id = game ? *(const char **)((const uint8_t *)game + 48) : NULL;
    uint32_t nfuncs = game ? *(const uint32_t *)((const uint8_t *)game + 8) : 0;
    np_game = 2166136261u;
    for (const char *s = id ? id : ""; *s; s++) np_game = (np_game ^ (uint8_t)*s) * 16777619u;
    np_goketsuji = id && !strcmp(id, "goketsuji"); /* même exécutable (taille + point d'entrée) */
    np_rumble = id && !strcmp(id, "rumblefish2");
    if (!np_replay && !np_watch && !np_solo) rk_init(id); /* replay, spectateur : rien à classer */
    /* le nombre de fonctions trouvées dépend de la version du launcher (Gouketsuji : 20749 en 0.7.6,
       20899 ensuite) et pas du jeu : valeur fixe, pour rester compatible avec le correctif Windows 0.7.6 */
    (void)nfuncs;
    np_game = (np_game ^ (np_goketsuji ? 20749u : 0u)) * 16777619u;
    if (np_goketsuji) np_config_hash();
    if (!np_goketsuji && !np_rumble) fprintf(stderr, "[x2-net] jeu %s : hasard non synchronisé (prévu pour Gouketsuji), désynchronisation possible\n", id ? id : "?");
}
static uint32_t np_hash_rng(void) { /* état du Mersenne Twister de Gouketsuji (624 mots + index) */
    uint32_t h = 2166136261u;
    for (uint32_t a = 0x10a9df10u; a < 0x10a9e8d4u; a++) h = (h ^ x2_mem[a]) * 16777619u;
    return h;
}
static void rp_path(char *out, size_t n) {
    const char *f = getenv("X2_REPLAY_FILE"), *d = getenv("X2_REPLAY_DIR");
    out[0] = 0;
    if (!f || !*f) return;
    if (f[0] == '/' || !d || !*d) snprintf(out, n, "%s", f);
    else snprintf(out, n, "%s/%s", d, f);
}
static void rp_start_play(void) { /* np_connect, replay */
    char path[1024];
    rp_path(path, sizeof path);
    RpHead h = {0};
    rp_in = path[0] ? fopen(path, "rb") : NULL;
    if (!rp_in || fread(&h, sizeof h, 1, rp_in) != 1 || h.magic != RP_MAGIC) {
        fprintf(stderr, "[x2-replay] fichier illisible : %s\n", path[0] ? path : "(X2_REPLAY_FILE absent)");
        np_state = 2;
        return;
    }
    if (h.ver != RP_VER || h.np_ver != NP_VER || h.game != np_game) {
        fprintf(stderr, "[x2-replay] ce replay vient d'un autre jeu ou d'une autre version (jeu %08x, ici %08x ; version %u/%u)\n", h.game, np_game, h.ver, h.np_ver);
        np_state = 2;
        return;
    }
    if (np_goketsuji && h.cfg != np_cfg) fprintf(stderr, "[x2-replay] réglages de boutons différents de l'enregistrement : la relecture peut diverger\n");
    np_seed = h.seed;
    np_delay = h.delay;
    np_state = 1;
    np_connected_at = np_now();
    fprintf(stderr, "[x2-replay] lecture de %s (graine %08x, délai %u, enregistré par J%u)\n", path, np_seed, np_delay, h.side);
}
static void rp_start_rec(void) { /* np_connect, verrou pris, juste connecté */
    char path[1024];
    rp_path(path, sizeof path);
    if (!path[0]) return;
    rp_out = fopen(path, "wb");
    if (!rp_out) { fprintf(stderr, "[x2-replay] enregistrement impossible : %s (%s)\n", path, strerror(errno)); return; }
    RpHead h = {RP_MAGIC, RP_VER, NP_VER, np_game, np_seed, np_cfg, np_delay, (uint32_t)np_side, (uint32_t)np_goketsuji, 0, {0}};
    fwrite(&h, sizeof h, 1, rp_out);
    fflush(rp_out);
    fprintf(stderr, "[x2-replay] enregistrement : %s\n", path);
}
static void rp_write(uint64_t n, uint32_t a, uint32_t b) {
    if (!rp_out) return;
    RpRec r = {(uint32_t)n, a, b};
    fwrite(&r, sizeof r, 1, rp_out);
    if (++rp_count % 60 == 0) fflush(rp_out);
}
/* les boutons des deux joueurs à l'image n ; 0 : fin du replay */
static int rp_read(uint64_t n, uint32_t *a, uint32_t *b) {
    for (;;) {
        if (!rp_have) {
            if (fread(&rp_next, sizeof rp_next, 1, rp_in) != 1) return 0;
            rp_have = 1;
        }
        if (rp_next.n < (uint32_t)n) { rp_have = 0; continue; } /* image sautée (ne devrait pas arriver) */
        if (rp_next.n > (uint32_t)n) { *a = *b = 0; return 1; }
        *a = rp_next.a, *b = rp_next.b;
        rp_have = 0;
        return 1;
    }
}
static void rp_step(uint64_t n) {
    uint32_t a = 0, b = 0;
    if (np_goketsuji && n % NP_CHK == 0 && getenv("X2NET_LOG")) fprintf(stderr, "[x2-net] hasard image %llu : %08x\n", (unsigned long long)n, np_hash_rng());
    if (rp_end_left < 0 && !rp_read(n, &a, &b)) {
        const char *e = getenv("X2_REPLAY_EXIT");
        fprintf(stderr, "[x2-replay] fin du replay (image %llu)\n", (unsigned long long)n);
        rp_end_left = e && !atoi(e) ? 0 : 90; /* 1,5 s puis fermeture */
        if (!rp_end_left) { np_state = 2; return; }
    }
    if (rp_end_left > 0 && --rp_end_left == 0) {
        fflush(stderr);
        _exit(0);
    }
    /* au rythme d'une vraie partie (60 images/s) : les fils du jeu (chargements) gardent le même pas
       qu'à l'enregistrement ; X2_REPLAY_SPEED=2 : deux fois plus vite */
    static uint64_t t0, n0;
    static double per = -1;
    if (per < 0) { const char *v = getenv("X2_REPLAY_SPEED"); double k = v ? atof(v) : 1; per = k > 4 ? 16666667.0 / 4 : k > 0 ? 16666667.0 / k : 16666667.0; } /* au plus x4 */
    np_fast = per < 16000000.0; /* accéléré : Sleep ne dort pas */
    if (np_fast) wp_set(16666667.0 / per > 4 ? 4.0 : 16666667.0 / per);
    uint64_t now = np_now();
    if (!t0 || now > t0 + (uint64_t)((double)(n - n0) * per) + 100000000ull) t0 = now, n0 = n; /* retard > 0,1 s : on repart d'ici */
    uint64_t due = t0 + (uint64_t)((double)(n - n0) * per);
    if (due > now) { struct timespec ts = {(time_t)((due - now) / 1000000000ull), (long)((due - now) % 1000000000ull)}; while (nanosleep(&ts, &ts) && errno == EINTR) {} }
    jvs_write_state((uint8_t)((a | b) >> 24), (uint16_t)a, (uint16_t)b, (a >> 16) & 1, (b >> 16) & 1);
}

/* ---- spectateurs ----
 * Hôte : l'historique des boutons confirmés depuis le début du match (8 octets par image, ~1,7 Mo par
 * heure) et la liste des spectateurs ; à chaque image il leur envoie les nouvelles images, et sur
 * demande ce qui leur manque. Spectateur : les images reçues, dans l'ordre, et l'image jusqu'où il a
 * tout (sp_avail). Tout sous np_lock. */
#define SP_MAX 8
#define SP_PER 32 /* images par paquet (deux mots chacune) */
static uint32_t *hist_a, *hist_b;
static uint64_t hist_base, hist_len, hist_cap;
static int hist_started, hist_ended;
static struct { struct sockaddr_in addr; uint64_t last_rx, sent; int on; } sp_list[SP_MAX];
static int sp_max = -1;
/* spectateur */
static uint32_t *sw_a, *sw_b;
static uint8_t *sw_got;
static uint64_t sw_base, sw_cap, sw_avail, sw_latest, sw_last_req;
static int sw_head, sw_ended, sw_waiting_said;

static void hist_add(uint64_t n, uint32_t a, uint32_t b) { /* np_step, verrou pris */
    if (!hist_started) hist_base = n, hist_started = 1;
    if (n < hist_base) return;
    uint64_t i = n - hist_base;
    while (hist_len <= i) {
        if (hist_len == hist_cap) {
            uint64_t cap = hist_cap ? hist_cap * 2 : 65536;
            uint32_t *na = realloc(hist_a, cap * 4), *nb = na ? realloc(hist_b, cap * 4) : NULL;
            if (!na || !nb) { if (na) hist_a = na; return; }
            hist_a = na, hist_b = nb, hist_cap = cap;
        }
        hist_a[hist_len] = hist_b[hist_len] = 0;
        hist_len++;
    }
    hist_a[i] = a, hist_b[i] = b;
}
static void sp_send(const struct sockaddr_in *to, NpPkt *p, int n) {
    if (np_fd < 0) return;
    p->magic = NP_MAGIC;
    p->side = (uint8_t)(np_watch ? NP_SPECTATOR : np_side);
    p->ver = NP_VER;
    sendto(np_fd, p, (size_t)(NP_HDR + n * 4), 0, (const struct sockaddr *)to, sizeof *to);
}
/* hôte : les images [from, ...) au spectateur k, au plus `packets` paquets ; renvoie la suivante */
static uint64_t sp_push(int k, uint64_t from, int packets) {
    uint64_t end = hist_base + hist_len;
    if (from < hist_base) from = hist_base;
    for (int q = 0; q < packets && from < end; q++) {
        NpPkt p = {0};
        p.type = NP_SPEC_IN;
        uint64_t cnt = end - from > SP_PER ? SP_PER : end - from;
        p.first = (uint32_t)from;
        p.n = (uint8_t)(cnt * 2);
        p.a = (uint32_t)hist_base;
        p.b = (uint32_t)end;
        p.c = (uint32_t)hist_ended;
        for (uint64_t i = 0; i < cnt; i++) p.in[2 * i] = hist_a[from - hist_base + i], p.in[2 * i + 1] = hist_b[from - hist_base + i];
        sp_send(&sp_list[k].addr, &p, (int)(cnt * 2));
        from += cnt;
    }
    return from;
}
static void sp_head_to(const struct sockaddr_in *to) {
    NpPkt p = {0};
    if (np_state == 0 || !hist_started) {
        p.type = NP_SPEC_WAIT;
        p.a = np_game;
    } else {
        p.type = NP_SPEC_HEAD;
        p.a = np_game, p.b = np_seed, p.c = np_delay, p.d = np_cfg;
        p.first = (uint32_t)hist_base;
        p.in[0] = (uint32_t)(hist_base + hist_len);
        p.in[1] = (uint32_t)np_goketsuji;
        p.n = 2;
    }
    sp_send(to, &p, p.n);
}
/* hôte, à chaque image (np_step, verrou pris) : les nouvelles images aux spectateurs */
static void sp_host_frame(void) {
    uint64_t now = np_now();
    for (int k = 0; k < SP_MAX; k++) {
        if (!sp_list[k].on) continue;
        if (now - sp_list[k].last_rx > 10000000000ull) { /* plus de nouvelles depuis 10 s */
            sp_list[k].on = 0;
            fprintf(stderr, "[x2-spect] spectateur %s:%u parti\n", inet_ntoa(sp_list[k].addr.sin_addr), ntohs(sp_list[k].addr.sin_port));
            continue;
        }
        if (sp_list[k].sent < hist_base + hist_len) sp_list[k].sent = sp_push(k, sp_list[k].sent, 2);
    }
}
static void sp_host_end(void) { /* fin du match (l'autre joueur est parti, ou l'hôte quitte) */
    hist_ended = 1;
    for (int k = 0; k < SP_MAX; k++)
        if (sp_list[k].on) {
            NpPkt p = {0};
            p.type = NP_SPEC_END;
            p.b = (uint32_t)(hist_base + hist_len);
            for (int i = 0; i < 3; i++) sp_send(&sp_list[k].addr, &p, 0);
        }
}
static void sw_store(uint64_t f, uint32_t a, uint32_t b) {
    if (f < sw_base) return;
    uint64_t i = f - sw_base;
    if (i >= sw_cap) {
        uint64_t cap = sw_cap ? sw_cap : 65536;
        while (cap <= i) cap *= 2;
        uint32_t *na = realloc(sw_a, cap * 4);
        if (!na) return;
        sw_a = na;
        uint32_t *nb = realloc(sw_b, cap * 4);
        if (!nb) return;
        sw_b = nb;
        uint8_t *ng = realloc(sw_got, cap);
        if (!ng) return;
        sw_got = ng;
        memset(sw_got + sw_cap, 0, cap - sw_cap);
        sw_cap = cap;
    }
    sw_a[i] = a, sw_b[i] = b, sw_got[i] = 1;
    while (sw_avail - sw_base < sw_cap && sw_got[sw_avail - sw_base]) sw_avail++;
}
static void sw_request(void) { /* spectateur, verrou pris : « il me faut tout depuis sw_avail » */
    NpPkt p = {0};
    p.type = NP_WATCH;
    p.a = np_game;
    p.b = (uint32_t)sw_avail;
    p.c = (uint32_t)sw_head;
    sp_send(&np_peer, &p, 0);
    sw_last_req = np_now();
}
static void sp_rx(const NpPkt *p, int len, const struct sockaddr_in *src) {
    pthread_mutex_lock(&np_lock);
    if (!np_watch) { /* hôte : demande d'un spectateur */
        if (p->type != NP_WATCH || np_side != 1) goto out;
        if (sp_max < 0) sp_max = getenv("X2NET_SPECTATORS") ? atoi(getenv("X2NET_SPECTATORS")) : SP_MAX;
        if (sp_max > SP_MAX) sp_max = SP_MAX;
        if (p->a != np_game) goto out;
        int k = -1, free_k = -1, count = 0;
        for (int i = 0; i < SP_MAX; i++) {
            if (!sp_list[i].on) { if (free_k < 0) free_k = i; continue; }
            count++;
            if (sp_list[i].addr.sin_addr.s_addr == src->sin_addr.s_addr && sp_list[i].addr.sin_port == src->sin_port) k = i;
        }
        if (k < 0) {
            if (count >= sp_max || free_k < 0) goto out; /* complet */
            k = free_k;
            sp_list[k].on = 1;
            sp_list[k].addr = *src;
            sp_list[k].sent = 0;
            fprintf(stderr, "[x2-spect] nouveau spectateur %s:%u (%d/%d)\n", inet_ntoa(src->sin_addr), ntohs(src->sin_port), count + 1, sp_max);
        }
        sp_list[k].last_rx = np_now();
        if (getenv("X2NET_LOG")) {
            static uint64_t said;
            if (np_now() - said > 2000000000ull) { said = np_now(); fprintf(stderr, "[x2-spect] demande du spectateur : depuis %u (envoyé jusqu'à %llu, historique %llu)\n", p->b, (unsigned long long)sp_list[k].sent, (unsigned long long)(hist_base + hist_len)); }
        }
        if (!p->c || np_state == 0 || !hist_started) sp_head_to(src); /* pas encore d'en-tête */
        if (hist_started) {
            uint64_t need = p->b;
            if (need < sp_list[k].sent || sp_list[k].sent == 0) sp_list[k].sent = sp_push(k, need, 8); /* ce qui manque */
            else if (sp_list[k].sent < hist_base + hist_len) sp_list[k].sent = sp_push(k, sp_list[k].sent, 8);
            if (hist_ended && need >= hist_base + hist_len) {
                NpPkt e = {0};
                e.type = NP_SPEC_END;
                e.b = (uint32_t)(hist_base + hist_len);
                sp_send(src, &e, 0);
            }
        }
        goto out;
    }
    /* spectateur : seulement l'hôte qu'il suit */
    if (src->sin_addr.s_addr != np_peer.sin_addr.s_addr || src->sin_port != np_peer.sin_port || p->side != 1) goto out;
    np_last_rx = np_now();
    if (p->type == NP_SPEC_WAIT) {
        if (!sw_waiting_said++) fprintf(stderr, "[x2-spect] l'hôte attend encore son adversaire...\n");
        if (p->a != np_game) { fprintf(stderr, "[x2-spect] l'hôte lance un autre jeu ou une autre version\n"); np_state = 2; }
    } else if (p->type == NP_SPEC_HEAD && !sw_head) {
        if (p->a != np_game) {
            fprintf(stderr, "[x2-spect] l'hôte lance un autre jeu ou une autre version\n");
            np_state = 2;
        } else {
            np_seed = p->b, np_delay = p->c;
            if (np_goketsuji && p->d != np_cfg) fprintf(stderr, "[x2-spect] réglages de boutons différents de ceux de l'hôte : l'image peut diverger\n");
            sw_base = sw_avail = p->first;
            sw_latest = len >= NP_HDR + 4 ? p->in[0] : p->first;
            sw_head = 1;
        }
    } else if (p->type == NP_SPEC_IN && sw_head) {
        uint32_t cnt = p->n / 2;
        for (uint32_t i = 0; i < cnt && i < 32; i++) sw_store((uint64_t)p->first + i, p->in[2 * i], p->in[2 * i + 1]);
        if (p->b > sw_latest) sw_latest = p->b;
        if (p->c) sw_ended = 1;
    } else if (p->type == NP_SPEC_END) {
        sw_ended = 1;
        if (p->b > sw_latest) sw_latest = p->b;
    } else if (p->type == NP_BYE) {
        sw_ended = 1;
    }
    pthread_cond_broadcast(&np_cond);
out:
    pthread_mutex_unlock(&np_lock);
}
/* spectateur : attend l'en-tête de l'hôte (np_connect) */
static void sw_connect(void) {
    pthread_t t;
    if (pthread_create(&t, NULL, np_rx, NULL)) { np_state = 2; return; }
    pthread_detach(t);
    fprintf(stderr, "[x2-spect] spectateur de %s:%u, en attente du match...\n", inet_ntoa(np_peer.sin_addr), ntohs(np_peer.sin_port));
    uint64_t t0 = np_now();
    np_last_rx = 0;
    pthread_mutex_lock(&np_lock);
    while (!sw_head && np_state == 0) {
        sw_request();
        struct timespec dl;
        clock_gettime(CLOCK_REALTIME, &dl);
        dl.tv_nsec += 200000000L;
        if (dl.tv_nsec >= 1000000000L) dl.tv_sec++, dl.tv_nsec -= 1000000000L;
        pthread_cond_timedwait(&np_cond, &np_lock, &dl);
        uint64_t now = np_now();
        if (!np_last_rx && now - t0 > 20000000000ull) {
            fprintf(stderr, "[x2-spect] l'hôte ne répond pas (pas de match, ou version sans spectateurs)\n");
            np_state = 2;
        } else if (now - t0 > 600000000000ull) {
            fprintf(stderr, "[x2-spect] pas de match au bout de 10 min\n");
            np_state = 2;
        }
    }
    if (np_state == 0) {
        np_state = 1;
        np_connected_at = np_last_rx = np_now();
        fprintf(stderr, "[x2-spect] match trouvé : graine %08x, délai %u, depuis l'image %llu, direct à l'image %llu\n", np_seed, np_delay,
                (unsigned long long)sw_base, (unsigned long long)sw_latest);
        rp_start_rec(); /* avec X2_REPLAY_FILE : replay du match regardé */
    }
    pthread_mutex_unlock(&np_lock);
}
/* spectateur, à chaque image : les boutons de l'image n, au rythme du direct */
static void sw_step(uint64_t n) {
    uint32_t a = 0, b = 0;
    pthread_mutex_lock(&np_lock);
    uint64_t last = np_now();
    static uint64_t waits_ns;
    uint64_t w0 = last;
    while (n >= sw_base && n >= sw_avail && !(sw_ended && sw_avail >= sw_latest) && np_state == 1) {
        if (last - sw_last_req > 50000000ull) sw_request();
        struct timespec dl;
        clock_gettime(CLOCK_REALTIME, &dl);
        dl.tv_nsec += 5000000L;
        if (dl.tv_nsec >= 1000000000L) dl.tv_sec++, dl.tv_nsec -= 1000000000L;
        pthread_cond_timedwait(&np_cond, &np_lock, &dl);
        uint64_t t = np_now();
        __atomic_fetch_sub(np_off, (int64_t)(t - last), __ATOMIC_RELAXED);
        last = t;
        if (t - np_last_rx > 15000000000ull) {
            fprintf(stderr, "[x2-spect] plus de nouvelles de l'hôte depuis 15 s\n");
            sw_ended = 1;
            break;
        }
    }
    waits_ns += np_now() - w0;
    int over = n >= sw_base && n >= sw_avail;
    if (!over && n >= sw_base) a = sw_a[n - sw_base], b = sw_b[n - sw_base];
    uint64_t lag = sw_latest > n ? sw_latest - n : 0;
    if (np_now() - sw_last_req > 250000000ull) sw_request(); /* signe de vie et accusé */
    pthread_mutex_unlock(&np_lock);
    if (over) { /* fin du match : comme la fin d'un replay */
        static int left = -1;
        if (left < 0) {
            const char *e = getenv("X2_REPLAY_EXIT");
            fprintf(stderr, "[x2-spect] fin du match (image %llu)\n", (unsigned long long)n);
            if (rp_out) fflush(rp_out);
            left = e && !atoi(e) ? 0 : 90;
            if (!left) { np_state = 2; return; }
        }
        if (--left <= 0) { fflush(stderr); _exit(0); }
        jvs_write_state(0, 0, 0, 0, 0);
        return;
    }
    /* rythme : en accéléré (x4) tant qu'on a plus de 1,7 s de retard, puis 60 images/s (un peu moins sous
       1 s de retard, pour refaire une réserve contre les à-coups du réseau) */
    static uint64_t t0, n0;
    static double per0 = -1;
    np_fast = lag > 100;
    wp_set(lag > 100 ? 4.0 : 1.0); /* rattrapage 4 fois plus vite (au-delà, le lecteur ne suit plus) */
    if (lag > 100) {
        t0 = 0;
    } else {
        double per = lag < 60 ? 16666667.0 * 1.05 : 16666667.0;
        uint64_t now = np_now();
        if (!t0 || per != per0 || now > t0 + (uint64_t)((double)(n - n0) * per) + 100000000ull) t0 = now, n0 = n, per0 = per;
        uint64_t due = t0 + (uint64_t)((double)(n - n0) * per);
        if (due > now) { struct timespec ts = {(time_t)((due - now) / 1000000000ull), (long)((due - now) % 1000000000ull)}; while (nanosleep(&ts, &ts) && errno == EINTR) {} }
    }
    static uint64_t said;
    static uint64_t said_t;
    if (getenv("X2NET_LOG") && n - said >= 300) {
        uint64_t t = np_now();
        fprintf(stderr, "[x2-spect] image %llu, retard %llu images, %.0f images/s (attente réseau %.0f ms, reçu jusqu'à %llu, horloge x%.0f, rapide %d)\n", (unsigned long long)n, (unsigned long long)lag,
                said_t ? (double)(n - said) * 1e9 / (double)(t - said_t) : 0., waits_ns / 1e6, (unsigned long long)sw_avail, wp_speed, np_fast);
        waits_ns = 0;
        said = n, said_t = t;
    }
    if (np_goketsuji && n % NP_CHK == 0 && getenv("X2NET_LOG")) fprintf(stderr, "[x2-net] hasard image %llu : %08x\n", (unsigned long long)n, np_hash_rng());
    rp_write(n, a, b);
    jvs_write_state((uint8_t)((a | b) >> 24), (uint16_t)a, (uint16_t)b, (a >> 16) & 1, (b >> 16) & 1);
}
static void np_connect(void) {
    np_ident();
    if (np_watch) { sw_connect(); return; }
    if (np_replay) { rp_start_play(); return; }
    pthread_t t;
    if (pthread_create(&t, NULL, np_rx, NULL)) { np_state = 2; return; }
    pthread_detach(t);
    if (np_solo) { /* personne à attendre : les spectateurs arrivent quand ils veulent */
        pthread_mutex_lock(&np_lock);
        np_state = 1;
        np_connected_at = np_last_rx = np_now();
        fprintf(stderr, "[x2-net] partie diffusée (solo), graine %08x\n", np_seed);
        rp_start_rec();
        pthread_mutex_unlock(&np_lock);
        return;
    }
    fprintf(stderr, "[x2-net] %s, en attente de l'autre joueur...\n", np_side == 1 ? "hôte (joueur 1)" : "invité (joueur 2)");
    uint64_t t0 = np_now();
    pthread_mutex_lock(&np_lock);
    while (!(np_got_hello && np_peer_ok)) {
        np_hello();
        struct timespec dl;
        clock_gettime(CLOCK_REALTIME, &dl);
        dl.tv_nsec += 100000000L;
        if (dl.tv_nsec >= 1000000000L) dl.tv_sec++, dl.tv_nsec -= 1000000000L;
        pthread_cond_timedwait(&np_cond, &np_lock, &dl);
        if (np_now() - t0 > 600000000000ull) { /* 10 min */
            fprintf(stderr, "[x2-net] personne au bout de 10 min : partie hors ligne\n");
            np_state = 2;
            pthread_mutex_unlock(&np_lock);
            return;
        }
    }
    np_hello();
    np_state = 1;
    np_connected_at = np_last_rx = np_now();
    fprintf(stderr, "[x2-net] connecté ! délai %u images, graine %08x\n", np_delay, np_seed);
    rp_start_rec();
    pthread_mutex_unlock(&np_lock);
}
static void np_step(uint64_t n) {
    pthread_once(&np_once, np_connect);
    if (np_state != 1) return;
    if (np_replay) { rp_step(n); return; }
    if (np_watch) { sw_step(n); return; }
    if (np_solo) { /* solo diffusé : boutons de l'image elle-même, rien à attendre */
        uint32_t a = np_local_now, b = np_solo_b;
        mh_frame(n);
        rp_write(n, a, b);
        pthread_mutex_lock(&np_lock);
        hist_add(n, a, b);
        sp_host_frame();
        pthread_mutex_unlock(&np_lock);
        jvs_write_state((uint8_t)((a | b) >> 24), (uint16_t)a, (uint16_t)b, (a >> 16) & 1, (b >> 16) & 1);
        return;
    }
    pthread_mutex_lock(&np_lock);
    while (np_lnext <= n + np_delay) {
        np_local[np_lnext % NP_RING] = np_lnext < np_delay ? 0 : np_local_now;
        np_lnext++;
    }
    if (np_goketsuji && n % NP_CHK == 0) {
        int k = (int)(n / NP_CHK % 64);
        np_chk_l[k].f = (uint32_t)n;
        np_chk_l[k].h = np_hash_rng();
        if (getenv("X2NET_LOG")) fprintf(stderr, "[x2-net] hasard image %llu : %08x\n", (unsigned long long)n, np_chk_l[k].h);
        np_compare((uint32_t)n);
    }
    mh_frame(n);
    np_send_inputs();
    rk_frame(n);
    uint64_t last = np_now(), resent = last;
    while (np_rnext <= n && np_state == 1) {
        if (!np_waiting_since) np_waiting_since = last;
        struct timespec dl;
        clock_gettime(CLOCK_REALTIME, &dl);
        dl.tv_nsec += 2000000L;
        if (dl.tv_nsec >= 1000000000L) dl.tv_sec++, dl.tv_nsec -= 1000000000L;
        pthread_cond_timedwait(&np_cond, &np_lock, &dl);
        uint64_t t = np_now();
        __atomic_fetch_sub(np_off, (int64_t)(t - last), __ATOMIC_RELAXED); /* le jeu ne voit pas l'attente */
        last = t;
        if (t - resent > 15000000ull) { np_send_inputs(); resent = t; }
        if (t - np_last_rx > 15000000000ull) {
            fprintf(stderr, "[x2-net] plus de nouvelles de l'autre console depuis 15 s : partie hors ligne\n");
            np_state = 2;
            if (np_side == 1) sp_host_end();
        }
    }
    np_waiting_since = 0;
    if (np_state != 1) { pthread_mutex_unlock(&np_lock); return; }
    uint32_t l = np_local[n % NP_RING], r = np_remote[n % NP_RING];
    pthread_mutex_unlock(&np_lock);
    uint32_t a = np_side == 1 ? l : r, b = np_side == 1 ? r : l;
    rp_write(n, a, b);
    if (np_side == 1) {
        pthread_mutex_lock(&np_lock);
        hist_add(n, a, b);
        sp_host_frame();
        pthread_mutex_unlock(&np_lock);
    }
    jvs_write_state((uint8_t)((a | b) >> 24), (uint16_t)a, (uint16_t)b, (a >> 16) & 1, (b >> 16) & 1);
}
/* Horloge du jeu en ligne : ne dépend que du jeu, pas de la machine. Le jeu attend la fin de chaque
 * image en relisant l'horloge en boucle (15 à 500 lectures selon la vitesse de la console) et anime
 * certains décors avec : en temps réel, deux consoles divergent. Ici chaque lecture du fil principal
 * avance (d'un quart de ce qui reste jusqu'à la fin d'image prévue, au moins 50 µs), Sleep(n) de n ms, et chaque image d'au moins 1/60 s. */
static uint64_t dg_t = 10000000000ull, dg_prev;
static pid_t dg_main;
static int dg_is_main(void) { return !dg_main || (pid_t)syscall(SYS_gettid) == dg_main; }
/* Démarrage (avant la première image) : beaucoup de jeux amorcent leur hasard avec l'heure à ce
 * moment-là (KOF 98 : srand(GetTickCount())). Elle dépendait du chargement de chaque console (Sleep
 * des boucles qui attendent les fichiers) : on se connecte dès la première lecture de l'heure, puis
 * l'heure du jeu reste figée sur une valeur tirée de la graine commune jusqu'à la première image.
 * Garde-fou : un jeu qui attendrait que le temps passe avant sa première image retrouve, au bout de
 * 30 s, une heure qui avance avec ses Sleep. */
static int dg_boot = 1, dg_boot_stall;
static uint64_t dg_boot_t0;
static pthread_once_t dg_boot_once = PTHREAD_ONCE_INIT;
static void dg_boot_base(void) {
    pthread_once(&np_once, np_connect);
    if (np_state != 1) { dg_boot = 0; return; } /* hors ligne */
    if (np_goketsuji) { dg_boot = 0; return; } /* attend 1 ms par 1 ms au chargement ; hasard synchronisé à part */
    __atomic_store_n(&dg_t, 10000000000ull + (uint64_t)(np_seed % 997u) * 1000000000ull + (uint64_t)(np_seed >> 22) * 1000000ull, __ATOMIC_RELAXED);
    dg_boot_t0 = np_now();
}
static uint64_t np_boot_ns(void) {
    pthread_once(&dg_boot_once, dg_boot_base);
    if (dg_boot && !dg_boot_stall && np_now() - dg_boot_t0 > 30000000000ull) {
        dg_boot_stall = 1;
        fprintf(stderr, "[x2-net] démarrage long : l'heure du jeu avance de nouveau (hasard du démarrage peut-être différent)\n");
    }
    return __atomic_load_n(&dg_t, __ATOMIC_RELAXED);
}
/* Image bloquée (KOF 2002 UM, « How to play » vers l'image 940 : la boucle principale attend un
 * autre fil qui attend, par Sleep(1), que l'heure avance ; en ligne elle n'avançait qu'avec la
 * boucle principale) : sans image depuis 250 ms (hors attente du réseau), les Sleep des autres fils
 * font avancer l'heure du jeu de leur durée. Le fil qui attend une heure donnée en sort au même
 * point sur les deux consoles. */
static uint64_t dg_frame_real;
static int vs_main_waiting; /* le fil principal attend qu'un fil secondaire finisse son tour */
static int vs_main_blocked; /* ... est dans une attente du jeu (WaitFor…, section occupée) */
static int vs_on;
static void *vs_main_t; /* X2Thread du fil principal (vu à ses attentes et Sleep) */
/* le fil principal lit un fichier (chargement de Chaos Code, lent sur une console) : il travaille,
   ce n'est pas une image bloquée. Vampire Savior, au démarrage, tourne sur PeekMessage en attendant
   un fil endormi : là, il faut libérer les fils. */
static int dg_main_reading(void) {
    void *t = __atomic_load_n(&vs_main_t, __ATOMIC_RELAXED);
    if (!t) return 0;
    const char *fn = NULL;
    memcpy(&fn, (char *)t + 392, sizeof fn); /* X2Cpu.host_fn */
    return fn && (strcasestr(fn, "read") || strcasestr(fn, "file") || strcasestr(fn, "open") || strcasestr(fn, "seek"));
}
static int dg_stalled(void) {
    if (__atomic_load_n(&vs_on, __ATOMIC_RELAXED) && !__atomic_load_n(&vs_main_blocked, __ATOMIC_RELAXED) && dg_main_reading()) return 0;
    uint64_t fr = __atomic_load_n(&dg_frame_real, __ATOMIC_RELAXED);
    /* pas pendant qu'un fil secondaire travaille à son tour (chargement de Chaos Code : sinon les
       autres fils, libérés, avançaient l'heure du jeu en temps réel) */
    return fr && !np_waiting_since && !__atomic_load_n(&vs_main_waiting, __ATOMIC_RELAXED) && !__atomic_load_n(&dg_boot, __ATOMIC_RELAXED) && np_now() > fr + 250000000ull;
}
/* Fils secondaires à l'heure du jeu. Vampire Savior : un fil fait Sleep(5) puis lance 8 fonctions
 * du jeu, un autre (réserve de travail) se suspend et attend que le fil principal le relance ; en
 * temps réel, selon la vitesse de la machine (chargements), leurs passages tombaient à d'autres
 * moments de l'image et les deux consoles divergeaient (stage différent Deck/Windows). En ligne,
 * après la première image, un fil secondaire ne tourne que quand le fil principal lui passe la main,
 * à des points fixes (ses lectures de l'heure, ses Sleep, ses attentes, la fin d'image) : un fil à la
 * fois, d'abord ceux qui peuvent repartir (par numéro de fil), puis ceux dont le Sleep, compté en
 * heure du jeu, est écoulé (par réveil puis numéro), chacun jusqu'à ce qu'il s'arrête de nouveau
 * (Sleep, attente, section critique occupée, suspension, fin). Le moteur (x2_sched_block) signale
 * ces arrêts ; un moteur plus ancien : les Sleep seulement. Garde-fous : un fil qui ne s'arrête pas
 * en 5 s (20 s s'il travaille) repart en temps réel jusqu'à son arrêt suivant (après 20 fois, définitivement) ; une boucle
 * de 16 M tours sans arrêt rend la main ; l'image bloquée (plus de 250 ms sans image hors attente du réseau)
 * libère les fils en attente. X2NET_VS=0 : désactivé. */
enum { VS_FREE, VS_ASLEEP, VS_RUN, VS_LOOSE, VS_OUT, VS_BLOCKED, VS_READY, VS_PRESLEEP };
typedef struct { void *t; long tid; uint32_t key, ms; int state, misses, runs; uint32_t loops; uint64_t wake, base, run_t0; pthread_cond_t cv; } VsSlot;
static VsSlot vs[64];
static int vs_n;
static uint64_t vs_t_on; /* heure du jeu au départ (fin de la première image) */
static pthread_mutex_t vs_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t vs_main_cv = PTHREAD_COND_INITIALIZER;
static bool (*vs_ready_fn)(void *t); /* x2_sched_ready du moteur, s'il l'a */
static int vs_hooked; /* réseau en place : les Sleep des fils sont suivis */
static int dg_stalled(void);
static void vs_deadline(struct timespec *d, long ms) {
    clock_gettime(CLOCK_REALTIME, d);
    d->tv_nsec += ms * 1000000L;
    while (d->tv_nsec >= 1000000000L) d->tv_sec++, d->tv_nsec -= 1000000000L;
}
static _Thread_local VsSlot *vs_self; /* la case du fil (points de boucle, sans verrou) */
static VsSlot *vs_slot(void *t) { /* sous vs_mu ; t : le X2Thread (son X2Cpu en tête) */
    VsSlot *f = NULL;
    for (int i = 0; i < vs_n; i++) {
        if (vs[i].t == t) return &vs[i];
        if (!vs[i].t && !f) f = &vs[i];
    }
    if (!f) {
        if (vs_n == 64) return NULL;
        f = &vs[vs_n++];
        pthread_cond_init(&f->cv, NULL);
    }
    f->t = t;
    vs_self = f;
    f->tid = (long)syscall(SYS_gettid); /* vs_slot est appelé par le fil lui-même */
    memcpy(&f->key, (char *)t + 420, 4); /* X2Thread.id */
    f->state = VS_LOOSE;
    f->base = vs_t_on;
    f->misses = f->runs = 0;
    return f;
}
/* sous vs_mu : attend la main ; 0 si libéré (désactivé, partie finie, image bloquée) */
static int vs_wait_turn(VsSlot *v, uint32_t ms) {
    pthread_cond_broadcast(&vs_main_cv);
    while (v->state != VS_RUN) {
        struct timespec d;
        vs_deadline(&d, 20);
        pthread_cond_timedwait(&v->cv, &vs_mu, &d);
        if (v->state != VS_RUN && (!vs_on || np_state != 1 || dg_stalled())) {
            if (v->state == VS_ASLEEP && vs_on && np_state == 1) __atomic_add_fetch(&dg_t, (uint64_t)ms * 1000000ull, __ATOMIC_RELAXED);
            v->state = VS_LOOSE;
            v->base = __atomic_load_n(&dg_t, __ATOMIC_RELAXED);
            return 0;
        }
    }
    v->run_t0 = np_now();
    v->loops = 0;
    return 1;
}
/* Un fil qui tournait librement (avant le départ, ou relâché par un garde-fou) compte son Sleep à
 * partir de l'heure où il a été laissé libre, et non de l'heure où il arrive au Sleep (qui dépend
 * de la vitesse de la machine) : sinon Chaos Code se réveillait à l'image 7 ici, 8 là-bas, et ce
 * décalage se reproduisait à chaque tour. Avant le départ, les Sleep sont réels mais notés : au
 * départ, un fil endormi repart de l'heure du départ. */
/* Sleep d'un fil secondaire : 1 fait à l'heure du jeu, 2 Sleep réel noté (avant le départ), 0 réel */
static int vs_sleep(void *cpu, uint32_t ms) {
    if (!vs_hooked) return 0;
    pthread_mutex_lock(&vs_mu);
    VsSlot *v = vs_slot(cpu);
    if (!v || v->state == VS_OUT) { pthread_mutex_unlock(&vs_mu); return 0; }
    uint64_t d = (uint64_t)(ms ? ms : 1) * 1000000ull;
    if (!__atomic_load_n(&vs_on, __ATOMIC_RELAXED)) { /* avant le départ : Sleep réel, noté */
        v->state = VS_PRESLEEP;
        v->ms = ms ? ms : 1;
        pthread_mutex_unlock(&vs_mu);
        return 2;
    }
    v->wake = (v->state == VS_LOOSE ? v->base : __atomic_load_n(&dg_t, __ATOMIC_RELAXED)) + d;
    v->state = VS_ASLEEP;
    vs_wait_turn(v, ms);
    pthread_mutex_unlock(&vs_mu);
    return 1;
}
/* après un Sleep réel d'avant le départ : si le départ a eu lieu pendant, attendre son tour */
static void vs_after_presleep(void *cpu) {
    pthread_mutex_lock(&vs_mu);
    VsSlot *v = vs_slot(cpu);
    if (v && v->state == VS_ASLEEP) vs_wait_turn(v, 0);
    else if (v && v->state == VS_PRESLEEP) v->state = VS_LOOSE;
    pthread_mutex_unlock(&vs_mu);
}
/* départ (fin de la première image) : les fils endormis repartent de cette heure */
static void vs_start(uint64_t t) {
    pthread_mutex_lock(&vs_mu);
    vs_t_on = t;
    for (int i = 0; i < vs_n; i++) {
        VsSlot *v = &vs[i];
        v->base = t;
        if (v->state == VS_PRESLEEP) {
            v->state = VS_ASLEEP;
            v->wake = t + (uint64_t)v->ms * 1000000ull;
        }
    }
    __atomic_store_n(&vs_on, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&vs_mu);
}
static void vs_run(uint64_t now);
static int vs_busy(long tid);
static void vs_main_wait(void *t);
/* appelé par le moteur (x2_sched_block) */
static void vs_hook(void *t, int phase) {
    if (!__atomic_load_n(&vs_on, __ATOMIC_RELAXED)) return;
    if (phase == 3 && dg_is_main()) return;
    if (phase == 3) { /* point de boucle : sans verrou, sauf tous les 4096 */
        VsSlot *v = vs_self;
        if (!v || v->t != t || __atomic_load_n(&v->state, __ATOMIC_RELAXED) != VS_RUN || ++v->loops < 4096) return;
    }
    if (dg_is_main()) {
        __atomic_store_n(&vs_main_t, t, __ATOMIC_RELAXED);
        if (phase == 1) { /* attente du fil principal : point fixe */
            vs_main_wait(t);
            __atomic_store_n(&vs_main_blocked, 1, __ATOMIC_RELAXED);
        } else if (phase == 0) __atomic_store_n(&vs_main_blocked, 0, __ATOMIC_RELAXED);
        return;
    }
    pthread_mutex_lock(&vs_mu);
    VsSlot *v = vs_slot(t);
    if (v && v->state != VS_OUT) switch (phase) {
    case 1: /* s'arrête peut-être */
        v->state = VS_BLOCKED;
        pthread_cond_broadcast(&vs_main_cv);
        break;
    case 0: /* repart : attend la main */
        v->state = VS_READY;
        vs_wait_turn(v, 0);
        break;
    case 2: /* fin du fil */
        v->state = VS_FREE;
        v->t = NULL;
        pthread_cond_broadcast(&vs_main_cv);
        break;
    case 3: /* boucle sans arrêt (attente active) : rend la main tous les 4096 points de boucle
               (16 M tours, compte qui ne dépend pas de la vitesse de la machine) */
        if (v->state == VS_RUN && v->loops >= 4096) {
            static int said;
            if (said++ < 3) fprintf(stderr, "[x2-net] fil %u : boucle longue, rend la main\n", v->key);
            v->state = VS_READY;
            vs_wait_turn(v, 0);
        }
        break;
    }
    pthread_mutex_unlock(&vs_mu);
}
/* fil principal, à un point fixe : passe la main, un fil à la fois */
static void vs_run(uint64_t now) {
    if (!__atomic_load_n(&vs_on, __ATOMIC_RELAXED) || !vs_n) return;
    pthread_mutex_lock(&vs_mu);
    for (;;) {
        /* un fil arrêté que rien ne retient plus repart à l'instant : l'attendre (200 ms au plus) */
        if (vs_ready_fn) {
            uint64_t t0 = np_now();
            for (int i = 0; i < vs_n; i++) {
                VsSlot *v = &vs[i];
                while (v->state == VS_BLOCKED && v->t && vs_ready_fn(v->t) && np_now() - t0 < 200000000ull) {
                    struct timespec d;
                    vs_deadline(&d, 1);
                    pthread_cond_timedwait(&vs_main_cv, &vs_mu, &d);
                }
            }
        }
        VsSlot *b = NULL;
        for (int i = 0; i < vs_n; i++) {
            VsSlot *v = &vs[i];
            if (v->state == VS_READY && v->runs < 32 && (!b || v->key < b->key)) b = v;
        }
        if (!b)
            for (int i = 0; i < vs_n; i++) {
                VsSlot *v = &vs[i];
                if (v->state == VS_ASLEEP && v->wake <= now && (!b || v->wake < b->wake || (v->wake == b->wake && v->key < b->key))) b = v;
            }
        if (!b) break;
        b->state = VS_RUN;
        b->runs++;
        pthread_cond_signal(&b->cv);
        vs_main_waiting = 1;
        /* 5 s (lecture lente sur carte SD), prolongées jusqu'à 20 s tant que le fil travaille */
        uint64_t t0 = np_now();
        while (b->state == VS_RUN) {
            uint64_t e = np_now() - t0;
            if (e >= 20000000000ull || (e >= 5000000000ull && !vs_busy(b->tid))) break;
            struct timespec d;
            vs_deadline(&d, 50);
            pthread_cond_timedwait(&vs_main_cv, &vs_mu, &d);
        }
        vs_main_waiting = 0;
        __atomic_store_n(&dg_frame_real, np_now(), __ATOMIC_RELAXED); /* le tour fini compte comme un progrès */
        if (b->state == VS_RUN) {
            b->state = VS_LOOSE;
            if (++b->misses == 20) b->state = VS_OUT;
            if (b->misses <= 3 || b->misses == 20)
            {
                const char *fn = NULL;
                memcpy(&fn, (char *)b->t + 392, sizeof fn); /* X2Cpu.host_fn : l'import en cours */
                fprintf(stderr, "[x2-net] fil %u : ne s'arrête pas (%d)%s ; dans %s, retour %08x\n", b->key, b->misses, b->misses == 20 ? ", reste en temps réel" : "",
                        fn ? fn : "le jeu", rd32(((CpuHead *)b->t)->esp));
            }
        }
    }
    for (int i = 0; i < vs_n; i++) vs[i].runs = 0;
    pthread_mutex_unlock(&vs_mu);
}
/* Le fil principal attend (KOF 2002 UM, « How to play » : un autre fil qui attend, par Sleep(1),
 * que l'heure avance) : tant que son attente n'est pas satisfaite et que rien d'autre ne peut tourner,
 * l'heure du jeu saute au réveil le plus proche, 100 ms d'heure du jeu au plus par attente. */
static void vs_main_wait(void *t) { /* t NULL : boucle du fil principal, un seul saut */
    uint64_t now = __atomic_load_n(&dg_t, __ATOMIC_RELAXED), lim = now + 100000000ull;
    for (int k = 0;; k++) {
        vs_run(now);
        if (t ? !vs_ready_fn || vs_ready_fn(t) : k) return;
        pthread_mutex_lock(&vs_mu);
        uint64_t m = ~0ull;
        for (int i = 0; i < vs_n; i++)
            if (vs[i].state == VS_ASLEEP && vs[i].wake < m) m = vs[i].wake;
        pthread_mutex_unlock(&vs_mu);
        if (m > lim) return;
        now = m;
        uint64_t cur = __atomic_load_n(&dg_t, __ATOMIC_RELAXED);
        if (now > cur) __atomic_store_n(&dg_t, now, __ATOMIC_RELAXED);
        else now = cur;
    }
}
/* fil en train de travailler (R : calcul, D : disque), et non bloqué dans une attente */
static int vs_busy1(long tid);
static int vs_busy(long tid) { /* trois regards à 1 ms : un fil qui travaille peut attendre un instant un verrou */
    for (int i = 0; i < 3; i++) {
        if (vs_busy1(tid)) return 1;
        struct timespec z = {0, 1000000};
        nanosleep(&z, NULL);
    }
    return 0;
}
static int vs_busy1(long tid) {
    char p[64], buf[256];
    snprintf(p, sizeof p, "/proc/self/task/%ld/stat", tid);
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0) return 0;
    buf[n] = 0;
    char *e = strrchr(buf, ')');
    return e && e[1] == ' ' && (e[2] == 'R' || e[2] == 'D');
}
static int vs_off(void) { static int off = -1; if (off < 0) off = getenv("X2NET_VS") && !atoi(getenv("X2NET_VS")); return off; }
static void vs_stop(void) {
    pthread_mutex_lock(&vs_mu);
    vs_on = 0;
    for (int i = 0; i < vs_n; i++) pthread_cond_signal(&vs[i].cv);
    pthread_mutex_unlock(&vs_mu);
}
static uint64_t np_det_ns(void) {
    if (__atomic_load_n(&dg_boot, __ATOMIC_RELAXED)) return np_boot_ns();
    if (dg_is_main()) { /* vers la fin d'image prévue par grands pas, puis 50 µs */
        uint64_t t = __atomic_load_n(&dg_t, __ATOMIC_RELAXED), nb = dg_prev + 16666667ull;
        uint64_t step = t < nb && (nb - t) / 4 > 50000 ? (nb - t) / 4 : 50000;
        uint64_t v = __atomic_add_fetch(&dg_t, step, __ATOMIC_RELAXED);
        vs_run(v);
        return v;
    }
    return __atomic_load_n(&dg_t, __ATOMIC_RELAXED);
}
static void np_sleep(void *cpu) { /* remplace Sleep (k32_sync.c : do_sleep) */
    uint32_t ms = rd32(((CpuHead *)cpu)->esp + 4);
    int pre = 0;
    if (dg_is_main()) __atomic_store_n(&vs_main_t, cpu, __ATOMIC_RELAXED);
    else {
        int r = vs_sleep(cpu, ms);
        if (r == 1) return;
        pre = r == 2;
    }
    if (!dg_is_main() && dg_stalled()) __atomic_add_fetch(&dg_t, (uint64_t)ms * 1000000ull, __ATOMIC_RELAXED);
    if (dg_is_main() && (!__atomic_load_n(&dg_boot, __ATOMIC_RELAXED) || dg_boot_stall)) vs_run(__atomic_add_fetch(&dg_t, (uint64_t)ms * 1000000ull, __ATOMIC_RELAXED));
    if (np_fast || !ms) sched_yield(); /* spectateur qui rattrape le direct : sans attendre */
    else
        while (ms) {
            uint32_t step = ms > 50 ? 50 : ms;
            struct timespec t = {0, (long)step * 1000000L};
            while (nanosleep(&t, &t) && errno == EINTR) {}
            ms -= step;
        }
    if (pre) vs_after_presleep(cpu);
}
static void mw_frame(void);
static int mw_on;
static void np_clock_frame(void) { /* remplace x2_guest_clock_frame */
    if (mw_on) mw_frame();
    if (net_on) {
        if (np_state < 2) np_step(*np_frames);
        if (!dg_main) dg_main = (pid_t)syscall(SYS_gettid);
        /* à la connexion (première image), les deux consoles repartent de la même heure : avant, elle
         * dépendait du chargement de chacune (Sleep pendant le démarrage), 13 s ici, 18 s là-bas, et le
         * jeu en tirait un hasard différent (adversaire, stage). 1 h : au-delà de tout démarrage. */
        __atomic_store_n(&dg_boot, 0, __ATOMIC_RELAXED);
        __atomic_store_n(&dg_frame_real, np_now(), __ATOMIC_RELAXED);
        static int dg_synced;
        if (!dg_synced && np_state == 1) {
            dg_synced = 1;
            uint64_t t0 = 3600000000000ull;
            if (__atomic_load_n(&dg_t, __ATOMIC_RELAXED) > t0) fprintf(stderr, "[x2-net] horloge du jeu au-delà d'une heure au démarrage : non recalée\n");
            else {
                __atomic_store_n(&dg_t, t0, __ATOMIC_RELAXED);
                dg_prev = t0 - 16666667ull;
            }
        }
        uint64_t t = __atomic_load_n(&dg_t, __ATOMIC_RELAXED);
        if (t < dg_prev + 16666667ull) t = dg_prev + 16666667ull;
        __atomic_store_n(&dg_t, t, __ATOMIC_RELAXED);
        dg_prev = t;
        if (np_state == 1 && np_rumble) {
            uint32_t r = (np_seed ^ (uint32_t)*np_frames) * 0x9e3779b9u;
            memcpy(x2_mem + 0x687228u, &r, 4);
        }
        if (np_state == 1 && !vs_on && vs_hooked && !np_rumble) vs_start(t);
        else if (np_state != 1 && vs_on) vs_stop();
        if (vs_on) vs_run(t);
        return;
    }
    static int on = -1;
    if (on < 0) on = !getenv("X2_FRAME_CLOCK") || atoi(getenv("X2_FRAME_CLOCK")) != 0;
    if (!on) return;
    int64_t now = (int64_t)(np_time() + (uint64_t)__atomic_load_n(np_off, __ATOMIC_RELAXED)), want = *np_last_present + 16666667;
    if (*np_last_present && now < want) {
        __atomic_fetch_add(np_off, want - now, __ATOMIC_RELAXED);
        now = want;
    }
    *np_last_present = now;
}
/* timeGetTime : aux appels qui amorcent le générateur de hasard de Gouketsuji, la graine commune */
static void np_time_get(void *cpu) {
    CpuHead *c = (CpuHead *)cpu;
    if (net_on) {
        uint32_t ret = rd32(c->esp);
        if (ret == 0x4992acu || ret == 0x49a580u || ret == 0x49dfc4u || ret == 0x4be1c5u) {
            pthread_once(&np_once, np_connect);
            if (np_state == 1 && np_goketsuji) {
                uint32_t k = ++np_seeds;
                c->eax = np_seed ^ (k * 0x9e3779b9u);
                if (getenv("X2NET_LOG")) fprintf(stderr, "[x2-net] graine %u (%06x) image %llu\n", k, ret, (unsigned long long)*np_frames);
                return;
            }
        }
    }
    np_tick(cpu); /* GetTickCount, identique à timeGetTime */
}
/* (12) Classement en ligne, par jeu, façon « kyu / dan » (noms et emblèmes de Tekken 7).
 * Pseudo : X2NET_NAME (écrit par le launcher). Rangs gardés dans x2-rank.txt à côté de cette
 * bibliothèque, une ligne par jeu : « id rang points victoires défaites ». Les deux consoles
 * s'échangent pseudo et rang (paquet NP_PROFILE, ignoré par les anciennes versions). Résultat d'un
 * match : détecté dans la mémoire du jeu quand on sait le lire (rk_auto), sinon déclaré par les deux
 * joueurs (L3 maintenu 1 s : « j'ai gagné », R3 maintenu 1 s : « j'ai perdu », paquet NP_RESULT) et
 * compté seulement s'ils concordent. Bandeau en bas de l'image : pseudo, emblème et rang des deux
 * joueurs, à la connexion, pendant une déclaration et après chaque résultat. */
#include "x2-font.h"
#define RK_N 46
#define RK_EW 160
#define RK_EH 60
#include "x2-rkname.h"
static int rk_need(int r) { /* points pour passer au rang suivant */
    return r == 0 ? 100 : r <= 9 ? 200 : r <= 12 ? 300 : r <= 16 ? 450 : r <= 20 ? 600 : r <= 24 ? 750 : r <= 28 ? 900 : r <= 32 ? 1050 : r <= 36 ? 1200 : r <= 40 ? 1350 : 1500;
}
typedef struct { int rank, pts, wins, losses, valid; char name[24]; } RkProf;
static RkProf rk_me, rk_op;
static char rk_id[48];
static int rk_on, rk_peer_has_mine, rk_seq, rk_my_claim, rk_op_claim, rk_prev_claim, rk_dirty = 1;
static volatile int rk_l3, rk_r3; /* L3 / R3 vus pendant l'image (st_pad_bits) */
static int rk_l3n, rk_r3n;
static uint64_t rk_show_until;
static char rk_msg[96];
/* Pseudos, rangs, avatars et emblèmes dessinés par le lecteur (match_hud.c, x2_hud_set), en haut pendant
 * tout le match ; messages seulement en réaction (déclarations, résultat). Lecteur ancien : bandeau du bas. */
typedef struct {
    int version, valid[2];
    char name[2][32], rank[2][32];
    const unsigned char *avatar[2], *emblem[2];
    char msg[128];
    int msg_ms;
} X2Hud;
static void (*rk_hud_fn)(const X2Hud *);
static int rk_hud_dirty = 1, rk_say_ms = -1;
static char rk_say_txt[128];
static void rk_say(int ms, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void rk_say(int ms, const char *fmt, ...) { /* verrou pris */
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(rk_say_txt, sizeof rk_say_txt, fmt, ap);
    va_end(ap);
    snprintf(rk_msg, sizeof rk_msg, "%s", rk_say_txt);
    rk_say_ms = ms;
}
static uint8_t *rk_emb; /* 46 emblèmes RK_EW x RK_EH RGBA (x2-ranks.rgba) */
/* mode match du lobby (X2NET_MATCH) : rang initial donné par le serveur (X2RANK_SERVER=rang:points), x2-rank.txt
 * intact, chaque manche concordante écrite sur stderr « [x2-match] <match> <seq> win|loss » pour le launcher ;
 * avatars 64x64 RGBA fournis par le launcher (X2NET_AVATAR à moi, X2NET_OP_AVATAR à l'adversaire). */
#define RK_AV 64
static char rk_match[48];
static uint8_t *rk_av_me, *rk_av_op;
static uint8_t *rk_load_avatar(const char *env) {
    const char *f = getenv(env);
    if (!f || !*f) return NULL;
    FILE *in = fopen(f, "rb");
    if (!in) return NULL;
    uint8_t *b = malloc(RK_AV * RK_AV * 4);
    if (b && fread(b, 1, RK_AV * RK_AV * 4, in) != RK_AV * RK_AV * 4) { free(b); b = NULL; }
    fclose(in);
    return b;
}
enum { NP_PROFILE = 4, NP_RESULT = 5 };

static void rk_file(char *p, size_t n, const char *base) {
    Dl_info di;
    p[0] = 0;
    if (!dladdr((void *)rk_file, &di) || !di.dli_fname) return;
    snprintf(p, n, "%s", di.dli_fname);
    char *sl = strrchr(p, '/');
    if (sl) snprintf(sl + 1, n - (size_t)(sl + 1 - p), "%s", base);
}
static void rk_rankfile(char *p, size_t n) { /* X2RANK_FILE : autre fichier (tests à deux instances) */
    const char *e = getenv("X2RANK_FILE");
    if (e && *e) snprintf(p, n, "%s", e);
    else rk_file(p, n, "x2-rank.txt");
}
static void rk_load(void) {
    char path[1024], line[256], id[64];
    rk_rankfile(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        int r, p, w, l;
        if (sscanf(line, "%63s %d %d %d %d", id, &r, &p, &w, &l) == 5 && !strcmp(id, rk_id)) {
            rk_me.rank = r < 0 ? 0 : r >= RK_N ? RK_N - 1 : r;
            rk_me.pts = p < 0 ? 0 : p, rk_me.wins = w, rk_me.losses = l;
        }
    }
    fclose(f);
}
static void rk_save(void) {
    char path[1024], tmp[1100], line[256], id[64];
    rk_rankfile(path, sizeof path);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *in = fopen(path, "r"), *out = fopen(tmp, "w");
    if (!out) { if (in) fclose(in); return; }
    while (in && fgets(line, sizeof line, in))
        if (sscanf(line, "%63s", id) == 1 && strcmp(id, rk_id)) fputs(line, out);
    if (in) fclose(in);
    fprintf(out, "%s %d %d %d %d\n", rk_id, rk_me.rank, rk_me.pts, rk_me.wins, rk_me.losses);
    fclose(out);
    rename(tmp, path);
}
static void rk_auto_pick(const char *id);
static int rk_shmup(const char *id) {
    static const char *const S[] = {"ikaruga", "akaikatana", "raiden3", "raiden4", "senjinaleste"};
    for (size_t i = 0; i < sizeof S / sizeof *S; i++) if (!strcmp(id, S[i])) return 1;
    return 0;
}
static void rk_init(const char *id) {
    if (!id || rk_shmup(id)) return; /* jeux de combat seulement : en shmup, les deux joueurs font équipe */
    snprintf(rk_id, sizeof rk_id, "%s", id);
    rk_auto_pick(id);
    const char *nm = getenv("X2NET_NAME");
    size_t k = 0;
    for (const char *c = nm ? nm : ""; *c && k < sizeof rk_me.name - 1; c++)
        if ((unsigned char)*c >= 0x20 && *c != '"') rk_me.name[k++] = *c;
    rk_me.name[k] = 0;
    if (!k) snprintf(rk_me.name, sizeof rk_me.name, "Joueur %d", np_side);
    const char *mt = getenv("X2NET_MATCH");
    if (mt && *mt) {
        int r = 0, p = 0;
        for (k = 0; mt[k] && k < sizeof rk_match - 1; k++) rk_match[k] = (mt[k] > 0x20 && mt[k] < 0x7f) ? mt[k] : '_';
        rk_match[k] = 0;
        const char *sv = getenv("X2RANK_SERVER");
        if (sv && sscanf(sv, "%d:%d", &r, &p) == 2) rk_me.rank = r < 0 ? 0 : r >= RK_N ? RK_N - 1 : r, rk_me.pts = p < 0 ? 0 : p;
        rk_av_me = rk_load_avatar("X2NET_AVATAR"), rk_av_op = rk_load_avatar("X2NET_OP_AVATAR");
        rk_hud_fn = (void (*)(const X2Hud *))dlsym(RTLD_DEFAULT, "x2_hud_set"); /* absent : lecteur 0.8, bandeau du bas */
    } else rk_load();
    rk_me.valid = 1;
    char path[1024];
    rk_file(path, sizeof path, "x2-ranks.rgba");
    FILE *f = fopen(path, "rb");
    if (f) {
        size_t sz = (size_t)RK_N * RK_EW * RK_EH * 4;
        rk_emb = malloc(sz);
        if (rk_emb && fread(rk_emb, 1, sz, f) != sz) { free(rk_emb); rk_emb = NULL; }
        fclose(f);
    }
    rk_on = 1;
    char lb[32];
    rk_label(rk_me.rank, lb, sizeof lb);
    fprintf(stderr, "[x2-rang] %s : %s (%s), %d/%d points, %d V / %d D\n", rk_me.name, lb, rk_names[rk_me.rank], rk_me.pts, rk_need(rk_me.rank), rk_me.wins, rk_me.losses);
}
static void rk_send_profile(void) { /* appelé verrou pris */
    if (!rk_on) return;
    NpPkt p = {0};
    p.type = NP_PROFILE;
    p.a = (uint32_t)rk_me.rank, p.b = (uint32_t)rk_me.pts, p.c = (uint32_t)rk_me.wins, p.d = (uint32_t)rk_me.losses;
    p.first = rk_op.valid ? 1u : 0u; /* « j'ai ton profil » */
    p.n = 6;
    memcpy(p.in, rk_me.name, sizeof rk_me.name);
    np_sendto(&p, 6);
}
static void rk_send_claim(int seq, int claim) {
    NpPkt p = {0};
    p.type = NP_RESULT;
    p.a = (uint32_t)seq, p.b = (uint32_t)claim;
    np_sendto(&p, 0);
}
static void rk_hud_push(void) { /* verrou pris ; profils changés ou message à dire */
    if (!rk_hud_fn || !rk_match[0] || (!rk_hud_dirty && rk_say_ms < 0)) return;
    X2Hud h;
    memset(&h, 0, sizeof h);
    h.version = 1;
    const RkProf *pr[2] = {np_side == 1 ? &rk_me : &rk_op, np_side == 1 ? &rk_op : &rk_me};
    const uint8_t *av[2] = {np_side == 1 ? rk_av_me : rk_av_op, np_side == 1 ? rk_av_op : rk_av_me};
    for (int i = 0; i < 2; i++) {
        h.valid[i] = pr[i]->valid;
        snprintf(h.name[i], sizeof h.name[i], "%s", pr[i]->name);
        rk_label(pr[i]->rank, h.rank[i], sizeof h.rank[i]);
        h.avatar[i] = av[i];
        h.emblem[i] = rk_emb ? rk_emb + (size_t)pr[i]->rank * RK_EW * RK_EH * 4 : NULL;
    }
    h.msg_ms = rk_say_ms;
    if (rk_say_ms > 0) snprintf(h.msg, sizeof h.msg, "%s", rk_say_txt);
    rk_say_ms = -1, rk_hud_dirty = 0;
    rk_hud_fn(&h);
}
static void rk_show(int sec) { rk_show_until = np_now() + (uint64_t)sec * 1000000000ull; rk_dirty = 1; }
static void rk_apply(int won) { /* verrou pris */
    int diff = rk_op.valid ? rk_op.rank - rk_me.rank : 0, old = rk_me.rank, d;
    if (won) {
        d = 100 + 25 * diff; d = d < 25 ? 25 : d > 250 ? 250 : d;
        rk_me.pts += d, rk_me.wins++;
        while (rk_me.rank < RK_N - 1 && rk_me.pts >= rk_need(rk_me.rank)) rk_me.pts -= rk_need(rk_me.rank), rk_me.rank++;
        if (rk_me.rank == RK_N - 1 && rk_me.pts > rk_need(rk_me.rank)) rk_me.pts = rk_need(rk_me.rank);
    } else {
        d = 70 - 15 * diff; d = d < 10 ? 10 : d > 200 ? 200 : d;
        rk_me.losses++, rk_me.pts -= d;
        if (rk_me.pts < 0) { /* pas de rétrogradation avant le 1er dan */
            if (rk_me.rank > 10) rk_me.rank--, rk_me.pts = rk_need(rk_me.rank) / 2;
            else rk_me.pts = 0;
        }
        d = -d;
    }
    char lb[32];
    rk_label(rk_me.rank, lb, sizeof lb);
    if (rk_me.rank > old) snprintf(rk_msg, sizeof rk_msg, "PROMOTION ! %s", lb);
    else if (rk_me.rank < old) snprintf(rk_msg, sizeof rk_msg, "RÉTROGRADATION : %s", lb);
    else snprintf(rk_msg, sizeof rk_msg, "%s   %+d points", won ? "VICTOIRE" : "DÉFAITE", d);
    fprintf(stderr, "[x2-rang] %s : %s, %s (%d/%d)\n", won ? "victoire" : "défaite", rk_msg, lb, rk_me.pts, rk_need(rk_me.rank));
    if (rk_match[0]) fprintf(stderr, "[x2-match] %s %d %s\n", rk_match, rk_seq, won ? "win" : "loss");
    else rk_save();
    rk_peer_has_mine = 0; /* renvoyer le profil à jour */
    rk_send_profile();
    rk_show(8);
    rk_hud_dirty = 1;
    rk_say(8000, "%s", rk_msg);
}
static void rk_check(void) { /* deux déclarations du même match : concordantes ou non */
    if (!rk_my_claim || !rk_op_claim) return;
    if (rk_my_claim != rk_op_claim) {
        rk_prev_claim = rk_my_claim;
        rk_apply(rk_my_claim == 1);
        rk_seq++;
    } else {
        rk_say(6000, "Désaccord sur le résultat : non compté");
        rk_show(6);
    }
    rk_my_claim = rk_op_claim = 0;
}
/* replay : pseudos et rangs des deux joueurs au début du match, dans <replay>.joueurs (lu par le
 * launcher pour les parties directes, dont il ne connaît pas l'adversaire) : « côté rang pseudo » */
static void rp_players(void) {
    char path[1100];
    rp_path(path, sizeof path - 16);
    if (!rp_out || !path[0]) return;
    strcat(path, ".joueurs");
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "%d %d %s\n%d %d %s\n", np_side, rk_me.rank, rk_me.name, 3 - np_side, rk_op.rank, rk_op.name);
    fclose(f);
}
static void rk_rx(const NpPkt *p) { /* np_rx, verrou pris */
    if (!rk_on) return;
    if (p->type == NP_PROFILE) {
        int first = !rk_op.valid;
        rk_op.rank = p->a < RK_N ? (int)p->a : 0, rk_op.pts = (int)p->b, rk_op.wins = (int)p->c, rk_op.losses = (int)p->d;
        memcpy(rk_op.name, p->in, sizeof rk_op.name);
        rk_op.name[sizeof rk_op.name - 1] = 0;
        rk_op.valid = 1;
        if (p->first & 1) rk_peer_has_mine = 1;
        else rk_send_profile();
        rk_dirty = 1, rk_hud_dirty = 1;
        if (first) {
            char lb[32];
            rk_label(rk_op.rank, lb, sizeof lb);
            fprintf(stderr, "[x2-rang] adversaire : %s, %s (%s)\n", rk_op.name, lb, rk_names[rk_op.rank]);
            rk_show(10);
            rp_players();
        }
    } else if (p->type == NP_RESULT) {
        if ((int)p->a == rk_seq && p->b >= 1 && p->b <= 2) {
            if (!rk_op_claim) {
                rk_op_claim = (int)p->b;
                rk_show(6);
                if (!rk_my_claim)
                    rk_say(6000, "L'adversaire déclare %s : confirmez avec %s", rk_op_claim == 1 ? "sa victoire" : "sa défaite", rk_op_claim == 1 ? "R3" : "L3");
            }
            rk_check();
        } else if ((int)p->a == rk_seq - 1 && rk_prev_claim) rk_send_claim(rk_seq - 1, rk_prev_claim); /* l'autre n'a pas eu la nôtre */
    }
    rk_hud_push();
}
/* Fin de combat lue dans la mémoire du jeu (section 13 : comment la trouver) : les pastilles de victoire
 * à côté des barres de vie sont un compteur de manches gagnées par joueur. Le combat est fini quand l'un
 * d'eux atteint « wins » ; compté seulement si l'octet « vs » vaut « vs_val » (deux joueurs humains : pas
 * les combats contre l'ordinateur quand l'un n'a pas continué). Les deux consoles jouent la même partie :
 * même image des deux côtés, rien à échanger. */
typedef struct { const char *game; uint32_t p1, p2; uint8_t wins; uint32_t vs; uint8_t vs_val; } RkAuto;
#include "x2-rkauto.h"
static const RkAuto *rk_at;
static uint8_t rk_at_c[2];
static int rk_at_ready;
static void rk_auto_pick(const char *id) {
    rk_at = NULL, rk_at_ready = 0;
    for (size_t i = 0; id && i < sizeof RK_AUTO / sizeof *RK_AUTO; i++)
        if (RK_AUTO[i].game && !strcmp(RK_AUTO[i].game, id)) rk_at = &RK_AUTO[i];
}
/* 0 rien, sinon côté du vainqueur du combat (1 ou 2), à l'image où son compteur atteint rk_at->wins */
static int rk_auto(uint64_t n) {
    (void)n;
    if (!rk_at || !&x2_mem || !x2_mem) return 0;
    uint8_t c[2] = {x2_mem[rk_at->p1], x2_mem[rk_at->p2]};
    int w = 0;
    if (rk_at_ready) {
        int up1 = c[0] >= rk_at->wins && rk_at_c[0] < rk_at->wins, up2 = c[1] >= rk_at->wins && rk_at_c[1] < rk_at->wins;
        if (up1 != up2 && (!rk_at->vs || x2_mem[rk_at->vs] == rk_at->vs_val)) w = up1 ? 1 : 2; /* égalité : rien */
    }
    rk_at_c[0] = c[0], rk_at_c[1] = c[1], rk_at_ready = 1;
    return w;
}
static void rk_frame(uint64_t n) { /* np_step, verrou pris, une fois par image */
    if (!rk_on) return;
    if ((!rk_peer_has_mine || !rk_op.valid) && n % 60 == 0) rk_send_profile();
    int w = rk_auto(n);
    if (w) { fprintf(stderr, "[x2-rang] fin de combat lue : victoire de J%d (image %llu)\n", w, (unsigned long long)n); rk_prev_claim = 0; rk_my_claim = rk_op_claim = 0; rk_apply(w == np_side); rk_seq++; }
    static long tf = -2; /* X2RANK_TEST=image:1|2 : déclaration simulée (tests sans manette) */
    static int tc;
    if (tf == -2) { const char *e = getenv("X2RANK_TEST"); tf = -1; if (e) sscanf(e, "%ld:%d", &tf, &tc); }
    if (tf >= 0 && n >= (uint64_t)tf && n < (uint64_t)tf + 61) { if (tc == 1) rk_l3 = 1; else rk_r3 = 1; }
    rk_l3n = rk_l3 ? rk_l3n + 1 : 0, rk_r3n = rk_r3 ? rk_r3n + 1 : 0;
    rk_l3 = rk_r3 = 0;
    if (rk_l3n || rk_r3n) { if (np_now() + 2000000000ull > rk_show_until) rk_show(2); }
    if (!rk_at && !rk_my_claim && (rk_l3n == 1 || rk_r3n == 1))
        rk_say(2000, "%s maintenu : %s", rk_l3n ? "L3" : "R3", rk_l3n ? "j'ai gagné" : "j'ai perdu");
    if (rk_at && (rk_l3n || rk_r3n)) { /* ce jeu se lit tout seul : pas de déclaration */
        rk_l3n = rk_r3n = 0;
        if (rk_say_ms < 0 && strcmp(rk_msg, "Résultat automatique : rien à déclarer")) rk_say(3000, "Résultat automatique : rien à déclarer");
        rk_show(3);
    }
    if (!rk_my_claim && (rk_l3n == 60 || rk_r3n == 60)) {
        rk_my_claim = rk_l3n == 60 ? 1 : 2;
        rk_say(8000, "Déclaré : %s. En attente de l'adversaire...", rk_my_claim == 1 ? "victoire" : "défaite");
        rk_send_claim(rk_seq, rk_my_claim);
        rk_show(8);
        rk_check();
    }
    if (rk_my_claim && n % 30 == 0) { rk_send_claim(rk_seq, rk_my_claim); if (np_now() + 1000000000ull > rk_show_until) rk_show(2); }
    if (rk_my_claim && n % 240 == 0) rk_say(6000, "Déclaré : %s. En attente de l'adversaire...", rk_my_claim == 1 ? "victoire" : "défaite");
    rk_hud_push();
}

/* (13) Outils pour trouver la fin de combat d'un jeu, hors ligne (memwatch.sh) :
 *   X2FIX_MEMDUMP=dossier X2FIX_MEMDUMP_AT=i1,i2,…  instantané des sections inscriptibles du jeu à ces
 *                                                   images (mem-<image>.bin, base dans le journal)
 *   X2FIX_MEMWATCH=adr[:taille],…                    journal de chaque changement « [x2-mem] »
 *   X2RANK_AUTOTEST=1                                journal des fins de combat lues par RK_AUTO
 * Les images sont celles de gfx_frame_count (les mêmes que X2_SHOT). */
static uint64_t (*mw_count)(void);
static const char *mw_dir, *mw_at, *mw_watch;
static uint32_t mw_lo, mw_hi;
static int mw_test;
static const uint32_t *mw_gown, *mw_gcnt; /* carte des zones allouées du runtime (mem.c), 65536 granules de 64 Ko */
static void mw_range(void) { /* sections inscriptibles de l'exécutable invité (en-tête PE en mémoire) */
    uint32_t base = 0x400000;
    if (x2_mem[base] != 'M' || x2_mem[base + 1] != 'Z') return;
    uint32_t pe = base + rd32(base + 0x3c);
    uint16_t n = rd16(pe + 6), opt = rd16(pe + 20);
    for (uint16_t i = 0; i < n; i++) {
        uint32_t o = pe + 24 + opt + i * 40u, vs = rd32(o + 8), va = base + rd32(o + 12), ch = rd32(o + 36);
        if (!(ch & 0x80000000u)) continue;
        if (!mw_lo || va < mw_lo) mw_lo = va;
        if (va + vs > mw_hi) mw_hi = va + vs;
    }
    fprintf(stderr, "[x2-mem] sections inscriptibles %08x-%08x\n", mw_lo, mw_hi);
}
static void mw_frame(void) {
    static uint64_t last = ~0ull;
    uint64_t n = mw_count ? mw_count() : 0;
    if (n == last || !&x2_mem || !x2_mem) return;
    last = n;
    if (mw_dir && mw_at) {
        for (const char *p = mw_at; p && *p; p = strchr(p, ','), p = p ? p + 1 : NULL) {
            if (strtoull(p, NULL, 10) != n) continue;
            if (!mw_hi) mw_range();
            char path[512];
            snprintf(path, sizeof path, "%s/mem-%llu.bin", mw_dir, (unsigned long long)n);
            FILE *f = fopen(path, "wb");
            if (!f) break;
            if (!mw_gown) fwrite(x2_mem + mw_lo, 1, mw_hi - mw_lo, f);
            else { /* toutes les zones : [adresse u32][taille u32][octets], sections du jeu d'abord */
                uint32_t h[2] = {mw_lo, mw_hi - mw_lo};
                fwrite(h, 4, 2, f), fwrite(x2_mem + mw_lo, 1, h[1], f);
                for (uint32_t g = 1; g < 65536; g++) {
                    if (mw_gown[g] != g || !mw_gcnt[g]) continue;
                    h[0] = g << 16, h[1] = mw_gcnt[g] << 16;
                    if (h[0] < mw_hi && h[0] + h[1] > mw_lo) continue;
                    fwrite(h, 4, 2, f), fwrite(x2_mem + h[0], 1, h[1], f);
                }
            }
            fclose(f);
            break;
        }
    }
    if (mw_watch) {
        static uint32_t prev[64];
        static int ready;
        int k = 0;
        for (const char *p = mw_watch; p && *p && k < 64; p = strchr(p, ','), p = p ? p + 1 : NULL, k++) {
            char *e;
            uint32_t a = (uint32_t)strtoul(p, &e, 0), sz = *e == ':' ? (uint32_t)strtoul(e + 1, NULL, 0) : 1, v = 0;
            memcpy(&v, x2_mem + a, sz > 4 ? 4 : sz);
            if (ready && v != prev[k]) fprintf(stderr, "[x2-mem] image %llu %08x %u -> %u\n", (unsigned long long)n, a, prev[k], v);
            prev[k] = v;
        }
        ready = 1;
    }
    if (mw_test) {
        static int picked;
        if (!picked && *np_game_var) {
            picked = 1;
            rk_auto_pick(*(const char **)((const uint8_t *)*np_game_var + 48));
            fprintf(stderr, "[x2-rang] détection automatique : %s\n", rk_at ? "oui" : "aucune pour ce jeu");
        }
        int w = rk_auto(n);
        if (w) fprintf(stderr, "[x2-rang] auto : victoire de J%d (image %llu)\n", w, (unsigned long long)n);
    }
}
static void hook_memwatch(void) {
    mw_dir = getenv("X2FIX_MEMDUMP"), mw_at = getenv("X2FIX_MEMDUMP_AT"), mw_watch = getenv("X2FIX_MEMWATCH");
    mw_test = getenv("X2RANK_AUTOTEST") != NULL;
    if (!(mw_dir && mw_at) && !mw_watch && !mw_test) return;
    const char *mode = getenv("X2NET_MODE");
    if (mode && *mode && strcmp(mode, "off") && strcmp(mode, "0")) return; /* hors ligne seulement */
    if (!exe_base) dl_iterate_phdr(find_base, NULL);
    const char *names[] = {"x2_guest_clock_frame", "guest_offset", "last_present_guest", "frames_presented", "x2_time_ns", "gfx_frame_count", "x2_game"};
    uintptr_t a[7] = {0};
    if (!find_symbols(names, a, 7)) { fprintf(stderr, "[x2-mem] symboles introuvables\n"); return; }
    np_off = (int64_t *)a[1]; np_last_present = (int64_t *)a[2]; np_frames = (uint64_t *)a[3];
    np_time = (uint64_t (*)(void))a[4]; mw_count = (uint64_t (*)(void))a[5]; np_game_var = (const void **)a[6];
    const char *gn[] = {"gran_owner", "gran_count"};
    uintptr_t g[2] = {0};
    if (find_symbols(gn, g, 2)) mw_gown = (const uint32_t *)g[0], mw_gcnt = (const uint32_t *)g[1];
    if (!jump_to(a[0], (void *)np_clock_frame)) return;
    mw_on = 1;
    fprintf(stderr, "[x2-mem] outils d'analyse actifs\n");
}

/* bandeau : composé en mémoire (RGBA opaque) puis dessiné en mode 2 de la superposition */
static int16_t rk_gidx[256];
static void rk_glyphs(void) {
    for (int i = 0; i < 256; i++) rk_gidx[i] = -1;
    for (int i = 0; i < (int)(sizeof x2f_glyph / sizeof *x2f_glyph); i++) rk_gidx[x2f_glyph[i].code & 255] = (int16_t)i;
}
static int rk_next_cp(const char **s) { /* UTF-8 → Latin-1 (« ? » au-delà) */
    const unsigned char *c = (const unsigned char *)*s;
    if (c[0] < 0x80) { (*s)++; return c[0]; }
    if ((c[0] & 0xe0) == 0xc0 && (c[1] & 0xc0) == 0x80) { *s += 2; int cp = (c[0] & 0x1f) << 6 | (c[1] & 0x3f); return cp < 256 ? cp : '?'; }
    (*s)++;
    while ((**s & 0xc0) == 0x80) (*s)++;
    return '?';
}
static float rk_text_w(const char *s, float sc) {
    float w = 0;
    while (*s) { int cp = rk_next_cp(&s); int g = rk_gidx[cp] >= 0 ? rk_gidx[cp] : rk_gidx['?']; if (g >= 0) w += (float)x2f_glyph[g].w * sc; }
    return w;
}
static void rk_text(uint8_t *px, int bw, int bh, float x, float y, const char *s, float sc, uint32_t rgb) {
    uint8_t cr = rgb >> 16, cg = rgb >> 8 & 255, cb = rgb & 255;
    while (*s) {
        int cp = rk_next_cp(&s), g = rk_gidx[cp] >= 0 ? rk_gidx[cp] : rk_gidx['?'];
        if (g < 0) continue;
        int gw = x2f_glyph[g].w;
        const uint8_t *src = x2f_px + x2f_glyph[g].off;
        int tw = (int)((float)gw * sc + 0.5f), th = (int)((float)X2F_H * sc + 0.5f);
        for (int ty = 0; ty < th; ty++) {
            int py = (int)y + ty;
            if (py < 0 || py >= bh) continue;
            float sy = ((float)ty + 0.5f) / sc - 0.5f;
            int y0 = (int)floorf(sy); float fy = sy - (float)y0;
            for (int tx = 0; tx < tw; tx++) {
                int pxx = (int)x + tx;
                if (pxx < 0 || pxx >= bw) continue;
                float sx = ((float)tx + 0.5f) / sc - 0.5f;
                int x0 = (int)floorf(sx); float fx = sx - (float)x0;
                float a = 0;
                for (int k = 0; k < 4; k++) {
                    int xx = x0 + (k & 1), yy = y0 + (k >> 1);
                    if (xx < 0 || yy < 0 || xx >= gw || yy >= X2F_H) continue;
                    a += (float)src[yy * gw + xx] * ((k & 1) ? fx : 1 - fx) * ((k >> 1) ? fy : 1 - fy);
                }
                a /= 255.0f;
                if (a <= 0) continue;
                uint8_t *d = px + ((size_t)py * (size_t)bw + (size_t)pxx) * 4;
                d[0] = (uint8_t)((float)d[0] + ((float)cr - (float)d[0]) * a);
                d[1] = (uint8_t)((float)d[1] + ((float)cg - (float)d[1]) * a);
                d[2] = (uint8_t)((float)d[2] + ((float)cb - (float)d[2]) * a);
            }
        }
        x += (float)gw * sc;
    }
}
static void rk_blit(uint8_t *px, int bw, int bh, int x, int y, int w, int h, const uint8_t *e, int sw, int sh) { /* RGBA mis à l'échelle, mélangé */
    float scx = (float)sw / (float)w, scy = (float)sh / (float)h;
    for (int ty = 0; ty < h; ty++) {
        int py = y + ty;
        if (py < 0 || py >= bh) continue;
        float sy = ((float)ty + 0.5f) * scy - 0.5f;
        int y0 = (int)floorf(sy); float fy = sy - (float)y0;
        for (int tx = 0; tx < w; tx++) {
            int pxx = x + tx;
            if (pxx < 0 || pxx >= bw) continue;
            float sx = ((float)tx + 0.5f) * scx - 0.5f;
            int x0 = (int)floorf(sx); float fx = sx - (float)x0;
            float c[4] = {0, 0, 0, 0};
            for (int k = 0; k < 4; k++) {
                int xx = x0 + (k & 1), yy = y0 + (k >> 1);
                xx = xx < 0 ? 0 : xx >= sw ? sw - 1 : xx;
                yy = yy < 0 ? 0 : yy >= sh ? sh - 1 : yy;
                const uint8_t *s = e + ((size_t)yy * (size_t)sw + (size_t)xx) * 4;
                float wgt = ((k & 1) ? fx : 1 - fx) * ((k >> 1) ? fy : 1 - fy), al = (float)s[3] / 255.0f * wgt;
                c[0] += (float)s[0] * al, c[1] += (float)s[1] * al, c[2] += (float)s[2] * al, c[3] += al;
            }
            if (c[3] <= 0.001f) continue;
            uint8_t *d = px + ((size_t)py * (size_t)bw + (size_t)pxx) * 4;
            for (int i = 0; i < 3; i++) d[i] = (uint8_t)(c[i] + (float)d[i] * (1 - c[3]));
        }
    }
}
static void rk_emblem(uint8_t *px, int bw, int bh, int x, int y, int h, int r) {
    if (!rk_emb || r < 0 || r >= RK_N) return;
    rk_blit(px, bw, bh, x, y, h * RK_EW / RK_EH, h, rk_emb + (size_t)r * RK_EW * RK_EH * 4, RK_EW, RK_EH);
}
static void rk_avatar(uint8_t *px, int bw, int bh, int x, int y, int h, const uint8_t *av) { /* carré, filet doré */
    if (!av) return;
    for (int yy = y - 1; yy <= y + h; yy++)
        for (int xx = x - 1; xx <= x + h; xx++) {
            if (yy < 0 || yy >= bh || xx < 0 || xx >= bw || (yy >= y && yy < y + h && xx >= x && xx < x + h)) continue;
            uint8_t *d = px + ((size_t)yy * (size_t)bw + (size_t)xx) * 4;
            d[0] = 214, d[1] = 168, d[2] = 60;
        }
    rk_blit(px, bw, bh, x, y, h, h, av, RK_AV, RK_AV);
}
static void rk_draw(int32_t x, int32_t y, int32_t w, int32_t h) { /* fil du rendu */
    static uint32_t tex;
    static int tw, th, ready;
    if (!rk_on || w <= 0 || h <= 0 || (rk_hud_fn && rk_match[0])) return; /* le lecteur dessine (match_hud.c) */
    uint64_t now = np_now();
    if (now >= rk_show_until) return;
    int bh = h / 9 < 44 ? 44 : h / 9, bw = w;
    if (rk_dirty || tw != bw || th != bh) {
        static int glyphs;
        if (!glyphs++) rk_glyphs();
        RkProf me, op;
        char msg[96];
        pthread_mutex_lock(&np_lock);
        me = rk_me, op = rk_op;
        snprintf(msg, sizeof msg, "%s", rk_msg);
        if (rk_l3n || rk_r3n) snprintf(msg, sizeof msg, "%s maintenu : %s", rk_l3n ? "L3" : "R3", rk_l3n ? "j'ai gagné" : "j'ai perdu");
        else if (!msg[0] || (!rk_my_claim && !rk_op_claim && now + 7000000000ull < rk_show_until && !op.valid))
            snprintf(msg, sizeof msg, "%s", rk_at ? "Résultat lu automatiquement à la fin du combat" : "L3 maintenu : j'ai gagné  ·  R3 maintenu : j'ai perdu");
        if (rk_op_claim && !rk_my_claim) snprintf(msg, sizeof msg, "L'adversaire déclare %s : confirmez avec %s", rk_op_claim == 1 ? "sa victoire" : "sa défaite", rk_op_claim == 1 ? "R3" : "L3");
        rk_dirty = 0;
        pthread_mutex_unlock(&np_lock);
        uint8_t *px = malloc((size_t)bw * (size_t)bh * 4);
        if (!px) return;
        for (int yy = 0; yy < bh; yy++) { /* fond : dégradé sombre, filet doré en haut */
            float t = (float)yy / (float)bh;
            uint8_t v = (uint8_t)(10 + 18 * t), gold = yy < 2;
            for (int xx = 0; xx < bw; xx++) {
                uint8_t *d = px + ((size_t)yy * (size_t)bw + (size_t)xx) * 4;
                d[0] = gold ? 214 : v, d[1] = gold ? 168 : v, d[2] = gold ? 60 : (uint8_t)(v + 6), d[3] = 255;
            }
        }
        float sc = (float)bh * 0.34f / (float)X2F_H, sc2 = (float)bh * 0.27f / (float)X2F_H;
        int eh = (int)((float)bh * 0.86f), ew = eh * RK_EW / RK_EH, pad = bh / 6;
        const RkProf *L = np_side == 1 ? &me : &op, *R = np_side == 1 ? &op : &me;
        const uint8_t *avL = np_side == 1 ? rk_av_me : rk_av_op, *avR = np_side == 1 ? rk_av_op : rk_av_me;
        int ah = eh * 4 / 5, av = rk_match[0] ? ah + pad : 0; /* mode match : avatar avant l'emblème, place gardée même vide */
        char lb[32];
        /* joueur 1 à gauche : avatar, emblème puis pseudo et rang */
        if (L->valid) {
            rk_avatar(px, bw, bh, pad, (bh - ah) / 2 + 1, ah, avL);
            rk_emblem(px, bw, bh, pad + av, (bh - eh) / 2 + 1, eh, L->rank);
            rk_label(L->rank, lb, sizeof lb);
            rk_text(px, bw, bh, (float)(pad + av + ew + pad), (float)bh * 0.10f, L->name, sc, 0xffffff);
            rk_text(px, bw, bh, (float)(pad + av + ew + pad), (float)bh * 0.52f, lb, sc2, 0xf2c94c);
        } else rk_text(px, bw, bh, (float)pad, (float)bh * 0.3f, "...", sc, 0x9a9aa0);
        /* joueur 2 à droite, en miroir */
        if (R->valid) {
            rk_avatar(px, bw, bh, bw - pad - ah, (bh - ah) / 2 + 1, ah, avR);
            rk_emblem(px, bw, bh, bw - pad - av - ew, (bh - eh) / 2 + 1, eh, R->rank);
            rk_label(R->rank, lb, sizeof lb);
            float xr = (float)(bw - pad - av - ew - pad);
            rk_text(px, bw, bh, xr - rk_text_w(R->name, sc), (float)bh * 0.10f, R->name, sc, 0xffffff);
            rk_text(px, bw, bh, xr - rk_text_w(lb, sc2), (float)bh * 0.52f, lb, sc2, 0xf2c94c);
        } else rk_text(px, bw, bh, (float)(bw - pad) - rk_text_w("...", sc), (float)bh * 0.3f, "...", sc, 0x9a9aa0);
        /* message au centre (résultat, déclaration, aide) */
        float ms = sc2, mw = rk_text_w(msg, ms), room = (float)bw - 2.0f * (float)(pad * 2 + av + ew) - 2.0f * rk_text_w("WWWWWWWWWW", sc);
        if (room < (float)bw * 0.3f) room = (float)bw * 0.3f;
        if (mw > room) ms *= room / mw, mw = room;
        rk_text(px, bw, bh, ((float)bw - mw) / 2, ((float)bh - (float)X2F_H * ms) / 2, msg, ms, 0xffffff);
        tex = sl_tex(tex, px, (uint32_t)bw, (uint32_t)bh);
        free(px);
        int first = tw == 0;
        tw = bw, th = bh;
        if (first) { ready = 0; return; } /* envoyée au GPU à la présentation suivante */
        ready = 1;
    }
    if (!ready) { ready = 1; return; }
    sl_quad((float)x, (float)(y + h - th), (float)tw, (float)th, tex, 2, 1, 1, 1, 1);
}

static void net_draw(int32_t x, int32_t y, int32_t w, int32_t h) {
    static uint32_t tex;
    (void)w;
    if (!net_on || h <= 0) return;
    if (!tex) {
        uint8_t px[4] = {255, 255, 255, 255};
        tex = sl_tex(0, px, 1, 1);
        return;
    }
    uint64_t t = np_now();
    float r, g, b;
    if (np_desync) r = 1, g = 0.1f, b = 0.1f;
    else if (np_state == 0) { if (t / 400000000ull % 2) return; r = 1, g = 0.55f, b = 0; }
    else if (np_state == 2) r = 0.5f, g = 0.5f, b = 0.5f;
    else if (np_waiting_since && t - np_waiting_since > 150000000ull) r = 1, g = 0.9f, b = 0;
    else if (t - np_connected_at < 10000000000ull) r = 0.1f, g = 0.9f, b = 0.2f;
    else return;
    float s = (float)h / 60.0f;
    if (s < 6) s = 6;
    sl_quad((float)x + s, (float)y + s, s, s, tex, 1, r, g, b, 0.9f);
}
static void np_bye(void) {
    if (net_on && np_side == 1 && !np_watch && pthread_mutex_trylock(&np_lock) == 0) { /* à la sortie : sans attendre */
        sp_host_end();
        pthread_mutex_unlock(&np_lock);
    }
    if (!net_on || np_state != 1 || np_watch || np_replay) return;
    NpPkt p = {0};
    p.type = NP_BYE;
    for (int i = 0; i < 3; i++) np_sendto(&p, 0);
}
static void hook_netplay(void) {
    const char *mode = getenv("X2NET_MODE");
    if (!mode || !*mode || !strcmp(mode, "off") || !strcmp(mode, "0")) return;
    np_replay = !strcmp(mode, "replay");
    np_watch = !strcmp(mode, "watch");
    np_solo = !strcmp(mode, "solo");
    if (np_solo) np_delay = 0, np_delay_set = 1; /* X2NET_DELAY ne s'applique pas : rien à attendre */
    np_side = np_watch ? NP_SPECTATOR : np_replay || np_solo || !strcmp(mode, "host") || !strcmp(mode, "1") ? 1 : !strcmp(mode, "join") || !strcmp(mode, "2") ? 2 : 0;
    if (!np_side) { fprintf(stderr, "[x2-net] X2NET_MODE=%s inconnu (host, join, solo, watch ou replay)\n", mode); return; }
    if (!exe_base) dl_iterate_phdr(find_base, NULL);
    const char *names[] = {"jvs_set_inputs", "sys_switches", "player_switches", "coins", "coin_prev.0", "coin_prev.1",
                           "jvs_lock", "x2_guest_clock_frame", "guest_offset", "last_present_guest", "frames_presented",
                           "x2_time_ns", "timeGetTime", "GetTickCount", "x2_game", "x2_guest_ns", "Sleep"};
    uintptr_t a[17] = {0};
    if (!find_symbols(names, a, 17)) { fprintf(stderr, "[x2-net] symboles du runtime introuvables (autre version ?)\n"); return; }
    np_sys = (uint8_t *)a[1]; np_sw = (uint16_t *)a[2]; np_coins = (uint16_t *)a[3];
    np_cprev[0] = (bool *)a[4]; np_cprev[1] = (bool *)a[5]; np_jvs_lock = (pthread_mutex_t *)a[6];
    np_off = (int64_t *)a[8]; np_last_present = (int64_t *)a[9]; np_frames = (uint64_t *)a[10];
    np_time = (uint64_t (*)(void))a[11]; np_tick = (HostFn)a[13];
    np_game_var = (const void **)a[14];
    const char *d = getenv("X2NET_DELAY");
    if (!np_solo && d && *d >= '0' && *d <= '9' && atoi(d) <= 15) np_delay = (uint32_t)atoi(d), np_delay_set = 1;
    if (np_replay) goto install; /* ni réseau ni graine : tout vient du fichier */
    int port = getenv("X2NET_PORT") && atoi(getenv("X2NET_PORT")) > 0 ? atoi(getenv("X2NET_PORT")) : 7200;
    int lport = np_watch ? (getenv("X2NET_WATCH_PORT") ? atoi(getenv("X2NET_WATCH_PORT")) : 0) : port; /* spectateur : port libre */
    const char *peer = getenv("X2NET_PEER");
    if (peer && *peer) {
        char host[256];
        snprintf(host, sizeof host, "%s", peer);
        char *h = host;
        while (*h == ' ') h++;
        for (char *e = h + strlen(h); e > h && (e[-1] == ' ' || e[-1] == '\r'); ) *--e = 0;
        int pport = port;
        char *colon = strrchr(h, ':');
        if (colon && strchr(h, ':') == colon) { pport = atoi(colon + 1); *colon = 0; }
        struct addrinfo hints = {0}, *res = NULL;
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;
        if (*h && !getaddrinfo(h, NULL, &hints, &res) && res) {
            np_peer = *(struct sockaddr_in *)res->ai_addr;
            np_peer.sin_port = htons((uint16_t)pport);
            np_have_peer = 1;
            freeaddrinfo(res);
        } else fprintf(stderr, "[x2-net] adresse %s introuvable\n", h);
    }
    if (np_side >= 2 && !np_have_peer) { fprintf(stderr, "[x2-net] pour rejoindre ou regarder, indiquez l'adresse de l'hôte (X2NET_PEER)\n"); return; }
    np_fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    struct sockaddr_in me = {0};
    me.sin_family = AF_INET;
    me.sin_port = htons((uint16_t)lport);
    if (np_fd < 0 || bind(np_fd, (struct sockaddr *)&me, sizeof me)) {
        fprintf(stderr, "[x2-net] port UDP %d indisponible\n", lport);
        if (np_fd >= 0) close(np_fd);
        np_fd = -1;
        return;
    }
    if (np_side == 1) {
        int fd = open("/dev/urandom", O_RDONLY);
        if (fd < 0 || read(fd, &np_seed, 4) != 4) np_seed = (uint32_t)np_now();
        if (fd >= 0) close(fd);
    }
install:
    if (!jump_to(a[0], (void *)np_jvs_set) || !jump_to(a[7], (void *)np_clock_frame) || !jump_to(a[12], (void *)np_time_get) ||
        !jump_to(a[15], (void *)np_det_ns) || !jump_to(a[16], (void *)np_sleep)) {
        fprintf(stderr, "[x2-net] installation impossible\n");
        return;
    }
    net_on = 1;
    { /* arrêts des fils signalés par le moteur (0.9.4 et après) */
        const char *sn[] = {"x2_sched_block", "x2_sched_ready"};
        uintptr_t sa[2] = {0};
        if (!vs_off() && find_symbols(sn, sa, 2)) {
            vs_ready_fn = (bool (*)(void *))sa[1];
            *(void (*volatile *)(void *, int))sa[0] = vs_hook;
            vs_hooked = 1;
        } else if (!vs_off()) fprintf(stderr, "[x2-net] moteur sans x2_sched_block : seuls les Sleep des fils suivent l'heure du jeu\n");
        if (!vs_off()) vs_hooked = 1;
    }
    /* date du jeu commune aux deux consoles : 1er déc. 2011 12:00 UTC + images jouées (synchronisées) */
    if (!dc_on && dc_find()) {
        dc_count = np_frame_now;
        dc_on = 2;
    } else if (!dc_on) fprintf(stderr, "[x2-net] date du jeu non synchronisée (fonctions de date introuvables)\n");
    if (np_replay || np_watch) { /* accéléré possible : l'horloge du lecteur passe par wp_now */
        if (jump_to(a[11], (void *)wp_now)) np_time = wp_now;
        else fprintf(stderr, "[x2-net] accéléré indisponible\n");
    }
    if (np_replay) { fprintf(stderr, "[x2-replay] mode relecture\n"); return; }
    if (np_watch) { fprintf(stderr, "[x2-spect] mode spectateur\n"); return; }
    fprintf(stderr, "[x2-net] netplay : %s, port UDP %d, délai %u\n", np_side == 1 ? "hôte" : "invité", getenv("X2NET_PORT") && atoi(getenv("X2NET_PORT")) > 0 ? atoi(getenv("X2NET_PORT")) : 7200, np_delay);
}

/* (10) Stick arcade USB : réglage des boutons séparé de celui du Deck. Champ « environnement » :
 * X2FIX_STICK=west=a,north=c,... (même écriture que X2_PAD : lettres a-d = boutons A-D du jeu,
 * chiffres 1-6 = boutons de la borne, s = Start, - = rien), écrit par le schéma du launcher (x2-ui.js).
 * pad_bits (platform_sdl.c, statique) lit chaque manette avec la même table X2_PAD : on la remplace
 * par une copie qui prend cette table pour toute manette qui n'est pas de Valve (Deck : 0x28de). */
static uint16_t st_map[10], st_auto8[10], st_auto6[10], st_gp[10];
static const char *st_gpspec; /* X2FIX_GAMEPAD : réglage des manettes USB classiques (sinon celui du Deck) */
static const uint16_t *(*st_padmap)(void);
static bool (*st_btn)(void *, int);
static int16_t (*st_axis)(void *, int);
static uint16_t (*st_vendor)(void *);
static const char *(*st_name)(void *);
static uint16_t (*st_kofbtn)(int);
static void **st_game;
static const char *st_spec;
static int st_parsed;
static void **st_pad0, **st_pad1; /* pads[0] et pads[1] de platform_sdl.c (joueurs 1 et 2) */
static int st_player = 1;         /* joueur du stick : X2FIX_STICK_PLAYER=1|2 */
static uint32_t *(*st_list)(int *);
static uint16_t (*st_vendor_id)(uint32_t);
static void *(*st_open)(uint32_t);
static void (*st_close)(void *);
static uint32_t (*st_padid)(void *);
static void (*st_sdlfree)(void *);
static uint16_t st_letter(int i) {
    const void *g = *st_game;
    const char *id = g ? *(const char **)((const uint8_t *)g + 48) : NULL;
    /* KOF 2002 UM : le jeu attend A B C D sur les boutons 1 4 2 5 de la borne (réglage d'usine,
       remis à chaque démarrage), pas 1 2 3 4 comme le croit le runtime */
    static const uint16_t k2002[4] = {1 << 9, 1 << 6, 1 << 8, 1 << 5};
    if (id && !strcmp(id, "kof2002um")) return k2002[i];
    return st_kofbtn(i);
}
static void st_parse_into(const char *spec, uint16_t *map);
static void st_parse(void) {
    if (st_spec) st_parse_into(st_spec, st_map);
    if (st_gpspec) st_parse_into(st_gpspec, st_gp);
    /* dispositions automatiques (punches en haut, pieds en bas, comme le schéma du launcher) */
    st_parse_into("west=a,north=c,r1=cd,l1=abc,south=b,east=d,r2=ab,l2=bcd", st_auto8);
    st_parse_into("west=a,north=c,r1=cd,south=b,east=d,r2=ab", st_auto6);
    st_parsed = 1;
}
static void st_parse_into(const char *spec, uint16_t *map) {
    static const char *const names[10] = {"south", "east", "west", "north", "l1", "r1", "l2", "r2", "l3", "r3"};
    char buf[512];
    snprintf(buf, sizeof buf, "%s", spec);
    for (char *save = NULL, *tok = strtok_r(buf, ", ", &save); tok; tok = strtok_r(NULL, ", ", &save)) {
        char *eq = strchr(tok, '=');
        if (!eq) continue;
        *eq = 0;
        for (int b = 0; b < 10; b++) {
            if (strcasecmp(tok, names[b])) continue;
            uint16_t v = 0;
            for (const char *c = eq + 1; *c; c++) {
                int l = *c | 0x20;
                if (l >= 'a' && l <= 'd') v |= st_letter(l - 'a');
                else if (*c >= '1' && *c <= '6') v |= (uint16_t)((1 << 9) >> (*c - '1'));
                else if (l == 's') v |= 1 << 15;
            }
            map[b] = v;
        }
    }
}
static bool (*st_hasbtn)(void *, int);
static bool (*st_hasaxis)(void *, int);
/* stick arcade (ou manette de combat à 6/8 boutons) d'après son nom, sinon manette classique */
static bool st_stick_name(const char *n) {
    static const char *const kw[] = {"stick", "arcade", "fight", "real arcade", "rap", "vlx", "panthera", "qanba", "victrix",
                                     "hitbox", "hit box", "brook", "astro city", "egret", "neogeo", "neo geo", "x-arcade",
                                     "xinmo", "xin-mo", "i-pac", "ipac", "ultimarc", "zero delay", "obsidian", "dragon", "te2"};
    if (!n) return false;
    for (size_t i = 0; i < sizeof kw / sizeof *kw; i++) if (strcasestr(n, kw[i])) return true;
    return false;
}
/* 0 Deck, 1 manette, 2 stick 8 boutons, 3 stick 6 boutons (ni L1 ni L2) */
static int st_kind(void *g) {
    if (st_vendor(g) == 0x28de) return 0;
    if (!st_stick_name(st_name(g))) return 1;
    return !st_hasbtn(g, 9) && !st_hasaxis(g, 4) ? 3 : 2;
}
static bool st_is_stick(void *g) { /* sans cache : une manette rouverte peut reprendre l'adresse d'une autre */
    int k = st_kind(g);
    bool s = k != 0;
    static const char *const kn[4] = {"Deck : réglage du Deck", "manette USB",
                                      "stick 8 boutons", "stick 6 boutons"};
    static void *logged[8];
    static int nl;
    bool known = false;
    for (int i = 0; i < nl; i++) known |= logged[i] == g;
    if (!known && nl < 8) {
        logged[nl++] = g;
        const char *n = st_name(g);
        fprintf(stderr, "[x2-fix] manette « %s » (%04x) : %s%s\n", n ? n : "?", st_vendor(g), kn[k],
                k >= 2 ? (st_spec ? ", réglage du stick du launcher" : ", disposition automatique")
                : k == 1 ? (st_gpspec ? ", réglage de manette du launcher" : ", réglage du Deck") : "");
    }
    return s;
}
/* Les deux places (joueurs 1 et 2) : les sticks d'abord, le Deck ensuite ; avec un seul stick, il
 * prend la place choisie (X2FIX_STICK_PLAYER) et le Deck l'autre. Revu quand les manettes changent. */
static void *st_slots(void *g) {
    static void *last0, *last1;
    static unsigned tick;
    if (*st_pad0 == last0 && *st_pad1 == last1 && (++tick % 120)) return g;
    int n = 0;
    uint32_t *ids = st_list(&n);
    if (!ids) return g;
    uint32_t want[2] = {0, 0}, sticks[2] = {0, 0}, deck = 0;
    int ns = 0;
    for (int i = 0; i < n; i++) {
        if (st_vendor_id(ids[i]) == 0x28de) { if (!deck) deck = ids[i]; }
        else if (ns < 2) sticks[ns++] = ids[i];
    }
    if (ns == 2) want[0] = sticks[0], want[1] = sticks[1];
    else if (ns == 1) want[st_player - 1] = sticks[0], want[2 - st_player] = deck;
    else want[0] = deck;
    st_sdlfree(ids);
    void **slot[2] = {st_pad0, st_pad1};
    for (int i = 0; i < 2; i++) {
        uint32_t cur = *slot[i] ? st_padid(*slot[i]) : 0;
        if (cur == want[i]) continue;
        void *old = *slot[i];
        *slot[i] = want[i] ? st_open(want[i]) : NULL; /* déjà ouverte : même pointeur, compteur +1 */
        if (old) st_close(old);
        fprintf(stderr, "[x2-fix] joueur %d : %s\n", i + 1, *slot[i] ? (st_name(*slot[i]) ? st_name(*slot[i]) : "?") : "aucune manette");
    }
    last0 = *st_pad0, last1 = *st_pad1;
    return *st_pad0;
}
static uint16_t st_pad_bits(void *g) {
    if (st_pad0 && st_pad1 && g == *st_pad0) g = st_slots(g);
    if (!g) return 0;
    uint16_t v = 0;
    const int dead = 16000;
    int16_t lx = st_axis(g, 0), ly = st_axis(g, 1);
    if (st_btn(g, 11) || ly < -dead) v |= 1 << 13; /* haut */
    if (st_btn(g, 12) || ly > dead) v |= 1 << 12;  /* bas */
    if (st_btn(g, 13) || lx < -dead) v |= 1 << 11; /* gauche */
    if (st_btn(g, 14) || lx > dead) v |= 1 << 10;  /* droite */
    const uint16_t *map = st_padmap();
    if (st_is_stick(g)) {
        if (!st_parsed) st_parse(); /* après le chargement du jeu : les lettres dépendent du jeu */
        int k = st_kind(g);
        if (k >= 2) map = st_spec ? st_map : k == 3 ? st_auto6 : st_auto8;
        else if (k == 1 && st_gpspec) map = st_gp; /* manette classique : sinon la table du Deck */
    }
    for (int i = 0; i < 4; i++) if (st_btn(g, i)) v |= map[i]; /* sud est ouest nord */
    if (st_btn(g, 9)) v |= map[4];
    if (st_btn(g, 10)) v |= map[5];
    if (st_btn(g, 7)) v |= map[8], rk_l3 = 1; /* L3 / R3 maintenus : déclaration du résultat (classement) */
    if (st_btn(g, 8)) v |= map[9], rk_r3 = 1;
    if (st_axis(g, 4) > 16000) v |= map[6];
    if (st_axis(g, 5) > 16000) v |= map[7];
    if (st_btn(g, 6)) v |= 1 << 15; /* Start */
    return v;
}
/* KOF 2002 UM : le runtime croit A B C D sur les boutons 1 2 3 4 de la borne (table x2_kof_button.row),
 * mais le jeu attend 1 4 2 5 (réglage d'usine remis à chaque démarrage), comme KOF XII. On recopie la
 * table xii dans row, et les noms de boutons de KOF dans shot_names.k2002 : les lettres a-d du réglage
 * X2_PAD (lignes A B C D du launcher) tombent alors sur les bons boutons. */
static void fix_kof2002(void) {
    const char *names[] = {"x2_kof_button.row", "x2_kof_button.xii", "shot_names.k2002", "shot_names.kof"};
    uintptr_t a[4] = {0};
    dl_iterate_phdr(find_base, NULL);
    if (!find_symbols(names, a, 4)) return;
    uintptr_t page = a[0] & ~(uintptr_t)4095;
    if (!mprotect((void *)page, 8192, PROT_READ | PROT_WRITE)) {
        memcpy((void *)a[0], (const void *)a[1], 4 * sizeof(uint16_t));
        mprotect((void *)page, 8192, PROT_READ);
    }
    page = a[2] & ~(uintptr_t)4095; /* RELRO : en lecture seule après le chargement */
    if (!mprotect((void *)page, 8192, PROT_READ | PROT_WRITE)) {
        memcpy((void *)a[2], (const void *)a[3], 6 * sizeof(char *));
        mprotect((void *)page, 8192, PROT_READ);
    }
    fprintf(stderr, "[x2-fix] KOF 2002 UM : A B C D = boutons 1 4 2 5 de la borne\n");
}
static void hook_stick(void) {
    if (getenv("X2FIX_NOSTICK")) return;
    st_spec = getenv("X2FIX_STICK");
    if (st_spec && !*st_spec) st_spec = NULL; /* sans réglage du launcher : dispositions automatiques */
    st_gpspec = getenv("X2FIX_GAMEPAD");
    if (st_gpspec && !*st_gpspec) st_gpspec = NULL;
    dl_iterate_phdr(find_base, NULL);
    const char *names[] = {"pad_bits", "x2_padmap", "SDL_GetGamepadButton", "SDL_GetGamepadAxis", "SDL_GetGamepadVendor",
                           "SDL_GetGamepadName", "x2_kof_button", "x2_game"};
    uintptr_t a[8] = {0};
    if (!find_symbols(names, a, 8)) { fprintf(stderr, "[x2-fix] stick arcade : symboles introuvables\n"); return; }
    st_padmap = (const uint16_t *(*)(void))a[1];
    st_btn = (bool (*)(void *, int))a[2];
    st_axis = (int16_t (*)(void *, int))a[3];
    st_vendor = (uint16_t (*)(void *))a[4];
    st_name = (const char *(*)(void *))a[5];
    st_kofbtn = (uint16_t (*)(int))a[6];
    st_game = (void **)a[7];
    const char *pn[] = {"pads.0", "pads.1"};
    uintptr_t pa[2] = {0};
    if (find_symbols(pn, pa, 2)) st_pad0 = (void **)pa[0], st_pad1 = (void **)pa[1];
    const char *e = getenv("X2FIX_STICK_PLAYER"), *o = getenv("X2FIX_STICK_P1");
    if ((e && *e == '2') || (o && *o == '0')) st_player = 2;
    const char *sn[] = {"SDL_GetGamepads", "SDL_GetGamepadVendorForID", "SDL_OpenGamepad", "SDL_CloseGamepad", "SDL_GetGamepadID", "SDL_free",
                        "SDL_GamepadHasButton", "SDL_GamepadHasAxis"};
    uintptr_t sa[8] = {0};
    if (!find_symbols(sn, sa, 8)) { fprintf(stderr, "[x2-fix] manettes USB : symboles introuvables\n"); return; }
    else {
        st_list = (uint32_t *(*)(int *))sa[0];
        st_vendor_id = (uint16_t (*)(uint32_t))sa[1];
        st_open = (void *(*)(uint32_t))sa[2];
        st_close = (void (*)(void *))sa[3];
        st_padid = (uint32_t (*)(void *))sa[4];
        st_sdlfree = (void (*)(void *))sa[5];
        st_hasbtn = (bool (*)(void *, int))sa[6];
        st_hasaxis = (bool (*)(void *, int))sa[7];
    }
    uint8_t code[12] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0}; /* movabs rax, st_pad_bits ; jmp rax */
    uintptr_t target = (uintptr_t)st_pad_bits, fn = a[0];
    memcpy(code + 2, &target, 8);
    uintptr_t page = fn & ~(uintptr_t)4095;
    if (mprotect((void *)page, 8192, PROT_READ | PROT_WRITE | PROT_EXEC)) return;
    memcpy((void *)fn, code, sizeof code);
    mprotect((void *)page, 8192, PROT_READ | PROT_EXEC);
    __builtin___clear_cache((char *)fn, (char *)fn + sizeof code);
}

/* (7) Réglage « Scanlines » dans l'interface du launcher. Le launcher (Tauri, WebKitGTK) ajoute ses
 * scripts d'initialisation par webkit_user_content_manager_add_script : cette bibliothèque, préchargée
 * dans le launcher par typex-recomp.sh, intercepte la fonction et ajoute une fois par page le script
 * ci-dessous (source : x2-ui.js). Désactivable : X2FIX_NOUI=1. */
#include <dlfcn.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>
/* UI-JS-BEGIN */
static const char ui_js[] =
    "// Réglages « Scanlines » et « Jeu en ligne » ajoutés à la page d'un jeu du launcher (injecté par x2-utf8fix.so).\n"
    "// Il écrit X2FIX_SCANLINES / X2FIX_SCANLINES_LINES dans le champ Environnement, que le launcher enregistre.\n"
    "(() => {\n"
    "  if (window.__x2sl) return;\n"
    "  window.__x2sl = true;\n"
    "  const RX = /^\\s*X2FIX_SCANLINES(_LINES)?\\s*=/;\n"
    "  const envBox = () => document.querySelector('textarea[placeholder=\"X2_TOUCH=0\"],textarea[placeholder=\"SA_FPS=60\"]');\n"
    "  const parse = (t) => {\n"
    "    const f = t.match(/^\\s*X2FIX_SCANLINES\\s*=\\s*(\\d+)/m), l = t.match(/^\\s*X2FIX_SCANLINES_LINES\\s*=\\s*(\\d+)/m);\n"
    "    return { on: !!f && +f[1] > 0, force: f && +f[1] > 0 ? +f[1] : 50, lines: l ? +l[1] : 240 };\n"
    "  };\n"
    "  const setEnv = (ta, rx, lines) => {\n"
    "    const keep = ta.value.split(\"\\n\").filter((x) => !rx.test(x));\n"
    "    while (keep.length && !keep[keep.length - 1].trim()) keep.pop();\n"
    "    keep.push(...lines);\n"
    "    Object.getOwnPropertyDescriptor(HTMLTextAreaElement.prototype, \"value\").set.call(ta, keep.join(\"\\n\"));\n"
    "    ta.dispatchEvent(new Event(\"input\", { bubbles: true })); // onChange de React\n"
    "    setTimeout(() => { ta.focus({ preventScroll: true }); ta.blur(); }, 30); // onBlur : enregistre\n"
    "  };\n"
    "  const write = (ta, st) => setEnv(ta, RX, st.on ? [\"X2FIX_SCANLINES=\" + st.force, \"X2FIX_SCANLINES_LINES=\" + st.lines] : []);\n"
    "  // Jeu en ligne : X2NET_MODE / X2NET_PEER / X2NET_DELAY (X2NET_PORT, si présent, est gardé)\n"
    "  const NRX = /^\\s*X2NET_(MODE|PEER|DELAY|NAME)\\s*=/;\n"
    "  const nparse = (t) => {\n"
    "    const g = (k) => { const m = t.match(new RegExp(\"^\\\\s*X2NET_\" + k + \"\\\\s*=(.*)$\", \"m\")); return m ? m[1].trim() : \"\"; };\n"
    "    const mode = g(\"MODE\");\n"
    "    return { mode: mode === \"host\" || mode === \"join\" ? mode : \"off\", peer: g(\"PEER\"), delay: +g(\"DELAY\") || 3, name: g(\"NAME\") };\n"
    "  };\n"
    "  const nwrite = (ta, st) => setEnv(ta, NRX, st.mode === \"off\" ? [] :\n"
    "    [\"X2NET_MODE=\" + st.mode, ...(st.peer ? [\"X2NET_PEER=\" + st.peer] : []), \"X2NET_DELAY=\" + st.delay, ...(st.name ? [\"X2NET_NAME=\" + st.name] : [])]);\n"
    "  // Classement (façon Tekken 7) : noms, points par rang (comme x2-utf8fix.c), planche window.__x2ranks (4 col. de 240x90)\n"
    "  const RK_NAMES = [\"Beginner\", \"9th kyu\", \"8th kyu\", \"7th kyu\", \"6th kyu\", \"5th kyu\", \"4th kyu\", \"3rd kyu\", \"2nd kyu\", \"1st kyu\",\n"
    "    \"1st dan\", \"2nd dan\", \"3rd dan\", \"Initiate\", \"Mentor\", \"Expert\", \"Grand Master\", \"Brawler\", \"Marauder\", \"Fighter\", \"Vanguard\",\n"
    "    \"Warrior\", \"Vindicator\", \"Juggernaut\", \"Usurper\", \"Vanquisher\", \"Destroyer\", \"Savior\", \"Overlord\", \"Genbu\", \"Byakko\", \"Seiryu\", \"Suzaku\",\n"
    "    \"Mighty Ruler\", \"Revered Ruler\", \"Divine Ruler\", \"Eternal Ruler\", \"Fujin\", \"Raijin\", \"Yaksa\", \"Ryujin\", \"Emperor\", \"Tekken King\",\n"
    "    \"Tekken God\", \"True Tekken God\", \"Tekken God Prime\"];\n"
    "  const rkNeed = (r) => r === 0 ? 100 : r <= 9 ? 200 : r <= 12 ? 300 : r <= 16 ? 450 : r <= 20 ? 600 : r <= 24 ? 750 : r <= 28 ? 900 : r <= 32 ? 1050 : r <= 36 ? 1200 : r <= 40 ? 1350 : 1500;\n"
    "  const rkOrd = (k) => k % 100 >= 11 && k % 100 <= 13 ? \"th\" : [\"th\", \"st\", \"nd\", \"rd\"][k % 10] || \"th\";\n"
    "  const rkLabel = (r) => r <= 0 ? \"Beginner\" : r <= 9 ? (10 - r) + rkOrd(10 - r) + \" kyu\" : (r - 9) + rkOrd(r - 9) + \" Dan\";\n"
    "  const el = (tag, cls, txt) => { const e = document.createElement(tag); if (cls) e.className = cls; if (txt) e.textContent = txt; return e; };\n"
    "  const build = () => {\n"
    "    const row = el(\"div\", \"flex flex-col items-stretch gap-3 px-5 py-3.5 sm:flex-row sm:items-center sm:justify-between sm:gap-6\");\n"
    "    row.dataset.x2sl = \"1\";\n"
    "    const txt = el(\"div\", \"min-w-0\");\n"
    "    txt.append(el(\"div\", \"text-sm font-medium\", \"Scanlines (effet CRT)\"),\n"
    "      el(\"div\", \"mt-0.5 text-xs leading-relaxed text-muted-foreground\",\n"
    "        \"Lignes de balayage par-dessus l'image, comme sur une borne (rendu Vulkan). Pris en compte au prochain lancement.\"));\n"
    "    const ctl = el(\"div\", \"flex min-w-0 shrink-0 flex-wrap items-center gap-2\");\n"
    "    const on = el(\"input\"); on.type = \"checkbox\"; on.style.cssText = \"width:20px;height:20px;accent-color:var(--primary);cursor:pointer\";\n"
    "    const force = el(\"input\"); force.type = \"range\"; force.min = 10; force.max = 100; force.step = 5; force.style.cssText = \"width:110px;accent-color:var(--primary)\";\n"
    "    const pct = el(\"span\", \"text-xs text-muted-foreground\"); pct.style.cssText = \"width:3em;text-align:right\";\n"
    "    const lines = el(\"select\", \"x2-select rounded-lg border border-input bg-secondary px-2 py-1 text-xs\");\n"
    "    lines.style.cssText = \"cursor:pointer;min-width:7.5em\";\n"
    "    for (const [v, t] of [[240, \"240 lignes\"], [480, \"480 lignes\"]]) { const o = el(\"option\", \"\", t); o.value = v; lines.append(o); }\n"
    "    ctl.append(on, force, pct, lines);\n"
    "    row.append(txt, ctl);\n"
    "    const sync = () => {\n"
    "      const ta = envBox(); if (!ta) return;\n"
    "      const st = parse(ta.value);\n"
    "      on.checked = st.on; force.value = st.force; pct.textContent = st.force + \" %\";\n"
    "      if (![...lines.options].some((o) => +o.value === st.lines)) { const o = el(\"option\", \"\", st.lines + \" lignes\"); o.value = st.lines; lines.append(o); }\n"
    "      const cs = getComputedStyle(ta); lines.style.backgroundColor = cs.backgroundColor; lines.style.color = cs.color; lines.style.borderColor = cs.borderColor;\n"
    "      lines.value = st.lines; force.disabled = lines.disabled = !st.on; row.style.opacity = \"1\";\n"
    "      force.style.opacity = lines.style.opacity = st.on ? \"1\" : \"0.4\";\n"
    "    };\n"
    "    const apply = () => { const ta = envBox(); if (!ta) return; write(ta, { on: on.checked, force: +force.value, lines: +lines.value }); pct.textContent = force.value + \" %\"; force.disabled = lines.disabled = !on.checked; force.style.opacity = lines.style.opacity = on.checked ? \"1\" : \"0.4\"; };\n"
    "    on.addEventListener(\"change\", apply);\n"
    "    force.addEventListener(\"input\", () => { pct.textContent = force.value + \" %\"; });\n"
    "    force.addEventListener(\"change\", apply);\n"
    "    lines.addEventListener(\"change\", apply);\n"
    "    row.x2sync = sync;\n"
    "    return row;\n"
    "  };\n"
    "  const styleLike = (e, ta) => { const cs = getComputedStyle(ta); e.style.backgroundColor = cs.backgroundColor; e.style.color = cs.color; e.style.borderColor = cs.borderColor; };\n"
    "  const buildNet = () => {\n"
    "    const row = el(\"div\", \"flex flex-col items-stretch gap-3 px-5 py-3.5\");\n"
    "    row.dataset.x2net = \"1\";\n"
    "    const txt = el(\"div\", \"min-w-0\");\n"
    "    txt.append(el(\"div\", \"text-sm font-medium\", \"Jeu en ligne (expérimental)\"),\n"
    "      el(\"div\", \"mt-0.5 text-xs leading-relaxed text-muted-foreground\",\n"
    "        \"Chaque console lance le jeu : l'hôte est le joueur 1, l'invité le joueur 2 (port UDP 7200). \" +\n"
    "        \"Pour rejoindre, indiquez l'IP de l'hôte. Délai : 3 images si le ping est sous 40 ms, plus sinon (c'est l'hôte qui décide).\"));\n"
    "    const ctl = el(\"div\", \"flex min-w-0 flex-wrap items-center gap-2\");\n"
    "    const lab = (t) => { const e = el(\"span\", \"text-xs text-muted-foreground\", t); e.style.cssText = \"width:4.5em\"; return e; };\n"
    "    const cls = \"rounded-lg border border-input bg-secondary px-2 py-1 text-xs\";\n"
    "    const mode = el(\"select\", cls + \" x2-select\"); mode.style.cssText = \"cursor:pointer\";\n"
    "    for (const [v, t] of [[\"off\", \"Hors ligne\"], [\"host\", \"Héberger (J1)\"], [\"join\", \"Rejoindre (J2)\"]]) { const o = el(\"option\", \"\", t); o.value = v; mode.append(o); }\n"
    "    const peer = el(\"input\", cls + \" x2-field\"); peer.type = \"text\"; peer.placeholder = \"IP de l'autre console\"; peer.spellcheck = false;\n"
    "    peer.style.cssText = \"width:12em\";\n"
    "    const delay = el(\"select\", cls + \" x2-select\"); delay.style.cssText = \"cursor:pointer\";\n"
    "    for (let d = 1; d <= 10; d++) { const o = el(\"option\", \"\", \"délai \" + d); o.value = d; delay.append(o); }\n"
    "    // Mon IP : à donner aux amis ; gardée dans le localStorage (sinon l'IP locale détectée par x2-utf8fix.so)\n"
    "    const MK = \"x2net-monip\";\n"
    "    const local = (window.__x2ips || [])[0] || \"\";\n"
    "    const mine = el(\"input\", cls + \" x2-field\"); mine.type = \"text\"; mine.spellcheck = false; mine.style.cssText = \"width:12em\";\n"
    "    mine.placeholder = local || \"votre IP\";\n"
    "    const savedIp = () => { try { return localStorage.getItem(MK) || \"\"; } catch (e) { return \"\"; } };\n"
    "    mine.value = savedIp() || local;\n"
    "    const copy = el(\"button\", cls + \" x2-field\", \"Copier\"); copy.type = \"button\"; copy.style.cursor = \"pointer\";\n"
    "    const hint = el(\"span\", \"text-xs text-muted-foreground\", local ? \"réseau local : \" + local : \"\");\n"
    "    mine.addEventListener(\"change\", () => { try { localStorage.setItem(MK, mine.value.trim()); } catch (e) {} });\n"
    "    mine.addEventListener(\"keydown\", (e) => { if (e.key === \"Enter\") mine.blur(); });\n"
    "    copy.addEventListener(\"click\", async () => {\n"
    "      const v = mine.value.trim(); if (!v) return;\n"
    "      let ok = false;\n"
    "      try { await navigator.clipboard.writeText(v); ok = true; } catch (e) {}\n"
    "      if (!ok) { mine.select(); try { ok = document.execCommand(\"copy\"); } catch (e) {} }\n"
    "      copy.textContent = ok ? \"Copiée\" : \"Copie impossible\"; setTimeout(() => { copy.textContent = \"Copier\"; }, 1500);\n"
    "    });\n"
    "    const brk0 = el(\"div\"); brk0.style.cssText = \"flex-basis:100%;height:0\";\n"
    "    // Pseudo : commun à tous les jeux (localStorage), envoyé au jeu par X2NET_NAME et montré à l'adversaire\n"
    "    const PK = \"x2net-pseudo\";\n"
    "    const savedPseudo = () => { try { return (localStorage.getItem(PK) || \"\").replace(/[\\r\\n\"]/g, \"\").trim().slice(0, 23); } catch (e) { return \"\"; } };\n"
    "    const pseudo = el(\"input\", cls + \" x2-field\"); pseudo.type = \"text\"; pseudo.placeholder = \"votre pseudo\"; pseudo.spellcheck = false; pseudo.maxLength = 23;\n"
    "    pseudo.style.cssText = \"width:12em\"; pseudo.value = savedPseudo();\n"
    "    const brkP = el(\"div\"); brkP.style.cssText = \"flex-basis:100%;height:0\";\n"
    "    ctl.append(lab(\"Pseudo\"), pseudo, brkP, lab(\"Mon IP\"), mine, copy, hint, brk0, lab(\"Partie\"), mode, peer, delay);\n"
    "    // Amis : prénom + IP, gardés dans le localStorage du launcher (communs à tous les jeux)\n"
    "    const FK = \"x2net-amis\";\n"
    "    const loadF = () => { try { const a = JSON.parse(localStorage.getItem(FK) || \"[]\"); return Array.isArray(a) ? a.filter((f) => f && f.name && f.ip) : []; } catch (e) { return []; } };\n"
    "    const saveF = (a) => { try { localStorage.setItem(FK, JSON.stringify(a)); } catch (e) {} };\n"
    "    const brk = el(\"div\"); brk.style.cssText = \"flex-basis:100%;height:0\"; // les amis sur une seconde ligne\n"
    "    const flab = lab(\"Amis\");\n"
    "    const fsel = el(\"select\", cls + \" x2-select\"); fsel.style.cssText = \"cursor:pointer;min-width:11em\";\n"
    "    const fname = el(\"input\", cls + \" x2-field\"); fname.type = \"text\"; fname.placeholder = \"Prénom\"; fname.spellcheck = false; fname.style.cssText = \"width:8em\";\n"
    "    const btn = (t) => { const b = el(\"button\", cls + \" x2-field\", t); b.type = \"button\"; b.style.cursor = \"pointer\"; return b; };\n"
    "    const fadd = btn(\"Enregistrer\"), fdel = btn(\"Supprimer\");\n"
    "    fadd.title = \"Garde ce prénom avec l'IP saisie\"; fdel.title = \"Retire l'ami choisi de la liste\";\n"
    "    ctl.append(brk, flab, fsel, fname, fadd, fdel);\n"
    "    const fill = () => {\n"
    "      const a = loadF(), ip = peer.value.trim();\n"
    "      fsel.textContent = \"\";\n"
    "      const o0 = el(\"option\", \"\", a.length ? \"— choisir un ami —\" : \"— aucun ami —\"); o0.value = \"\"; fsel.append(o0);\n"
    "      a.forEach((f, i) => { const o = el(\"option\", \"\", f.name + \" (\" + f.ip + \")\"); o.value = String(i); fsel.append(o); });\n"
    "      const cur = a.findIndex((f) => f.ip === ip);\n"
    "      fsel.value = cur >= 0 ? String(cur) : \"\";\n"
    "      fdel.disabled = cur < 0; fdel.style.opacity = cur < 0 ? \"0.4\" : \"1\";\n"
    "    };\n"
    "    const card = el(\"div\"); card.style.cssText = \"display:flex;align-items:center;gap:14px;padding:8px 10px;border-radius:10px;background:rgba(0,0,0,.28);border:1px solid rgba(214,168,60,.45)\";\n"
    "    const emb = el(\"div\"); emb.style.cssText = \"width:160px;height:60px;flex:none;background-repeat:no-repeat;background-size:640px auto\";\n"
    "    const cinfo = el(\"div\", \"min-w-0\"); cinfo.style.cssText = \"flex:1;min-width:0\";\n"
    "    const cname = el(\"div\", \"text-sm font-medium\"), crank = el(\"div\", \"text-xs\"), cbar = el(\"div\"), cfill = el(\"div\"), cstat = el(\"div\", \"text-xs text-muted-foreground\");\n"
    "    crank.style.cssText = \"color:#f2c94c;font-weight:600\";\n"
    "    cbar.style.cssText = \"height:6px;border-radius:3px;background:rgba(255,255,255,.15);margin:5px 0 3px;max-width:22em;overflow:hidden\";\n"
    "    cfill.style.cssText = \"height:100%;background:linear-gradient(90deg,#d6a83c,#f7e08a)\"; cbar.append(cfill);\n"
    "    cinfo.append(cname, crank, cbar, cstat); card.append(emb, cinfo);\n"
    "    const showCard = () => {\n"
    "      const m = location.hash.match(/^#game:([^:/?]+)/), id = m ? decodeURIComponent(m[1]) : \"\";\n"
    "      if (!id || [\"ikaruga\", \"akaikatana\", \"raiden3\", \"raiden4\", \"senjinaleste\"].includes(id)) { card.style.display = \"none\"; return; }\n"
    "      card.style.display = \"flex\";\n"
    "      const d = (window.__x2rank || {})[id] || [0, 0, 0, 0], r = Math.max(0, Math.min(45, d[0] | 0));\n"
    "      if (window.__x2ranks) { emb.style.backgroundImage = \"url(\" + window.__x2ranks + \")\"; emb.style.backgroundPosition = -(r % 4) * 160 + \"px \" + -Math.floor(r / 4) * 60 + \"px\"; }\n"
    "      cname.textContent = savedPseudo() || \"(pas de pseudo)\";\n"
    "      crank.textContent = rkLabel(r) + (r >= 13 ? \" · \" + RK_NAMES[r] : \"\");\n"
    "      cfill.style.width = Math.min(100, Math.round(100 * (d[1] | 0) / rkNeed(r))) + \"%\";\n"
    "      cstat.textContent = (d[1] | 0) + \" / \" + rkNeed(r) + \" points · \" + (d[2] | 0) + \" V · \" + (d[3] | 0) + \" D\" +\n"
    "        \" — en partie : L3 maintenu = j'ai gagné, R3 maintenu = j'ai perdu (compté si les deux joueurs sont d'accord)\";\n"
    "    };\n"
    "    window.addEventListener(\"hashchange\", showCard);\n"
    "    row.append(txt, card, ctl);\n"
    "    const enable = () => { const on = mode.value !== \"off\"; peer.disabled = delay.disabled = !on; peer.style.opacity = delay.style.opacity = on ? \"1\" : \"0.4\"; };\n"
    "    const sync = () => {\n"
    "      const ta = envBox(); if (!ta) return;\n"
    "      const st = nparse(ta.value);\n"
    "      for (const e of [mode, peer, delay, fsel, fname, fadd, fdel]) styleLike(e, ta);\n"
    "      if (document.activeElement !== mine) mine.value = savedIp() || local;\n"
    "      mode.value = st.mode; if (document.activeElement !== peer) peer.value = st.peer; delay.value = Math.min(10, Math.max(1, st.delay)); enable();\n"
    "      if (document.activeElement !== fsel) fill();\n"
    "      if (document.activeElement !== pseudo) pseudo.value = savedPseudo();\n"
    "      styleLike(pseudo, ta);\n"
    "      showCard();\n"
    "      if (st.mode !== \"off\" && st.name !== savedPseudo()) apply(); // pseudo du launcher → réglages de ce jeu\n"
    "    };\n"
    "    const apply = () => { const ta = envBox(); if (!ta) return; nwrite(ta, { mode: mode.value, peer: peer.value.trim(), delay: +delay.value, name: savedPseudo() }); enable(); fill(); };\n"
    "    fsel.addEventListener(\"change\", () => {\n"
    "      const f = loadF()[+fsel.value]; if (fsel.value === \"\" || !f) return;\n"
    "      peer.value = f.ip; fname.value = f.name;\n"
    "      if (mode.value === \"off\") mode.value = \"join\"; // choisir un ami = le rejoindre (l'hôte peut repasser sur « Héberger »)\n"
    "      apply();\n"
    "    });\n"
    "    fadd.addEventListener(\"click\", () => {\n"
    "      const name = fname.value.trim(), ip = peer.value.trim();\n"
    "      if (!name || !ip) { (name ? peer : fname).focus(); return; }\n"
    "      const a = loadF().filter((f) => f.ip !== ip && f.name.toLowerCase() !== name.toLowerCase());\n"
    "      a.push({ name, ip }); a.sort((x, y) => x.name.localeCompare(y.name, \"fr\"));\n"
    "      saveF(a); fill();\n"
    "    });\n"
    "    fdel.addEventListener(\"click\", () => {\n"
    "      const ip = peer.value.trim();\n"
    "      saveF(loadF().filter((f) => f.ip !== ip)); fname.value = \"\"; fill();\n"
    "    });\n"
    "    fname.addEventListener(\"keydown\", (e) => { if (e.key === \"Enter\") fadd.click(); });\n"
    "    pseudo.addEventListener(\"change\", () => { try { localStorage.setItem(PK, pseudo.value.replace(/[\\r\\n\"]/g, \"\").trim().slice(0, 23)); } catch (e) {} pseudo.value = savedPseudo(); apply(); showCard(); });\n"
    "    pseudo.addEventListener(\"keydown\", (e) => { if (e.key === \"Enter\") pseudo.blur(); });\n"
    "    mode.addEventListener(\"change\", apply);\n"
    "    delay.addEventListener(\"change\", apply);\n"
    "    peer.addEventListener(\"change\", apply);\n"
    "    peer.addEventListener(\"keydown\", (e) => { if (e.key === \"Enter\") peer.blur(); });\n"
    "    row.x2sync = sync;\n"
    "    return row;\n"
    "  };\n"
    "  // Effets vidéo (X2VID_*, lus par x2-player) : bombé, scanlines, masque, vignette, halo, pixels nets, luminosité, saturation\n"
    "  const VRX = /^\\s*X2VID_[A-Z]+\\s*=/;\n"
    "  const VIDS = [[\"CURVE\", \"Écran bombé\", 0], [\"SCAN\", \"Scanlines\", 0], [\"MASK\", \"Masque de phosphore\", 0], [\"VIGN\", \"Vignette\", 0],\n"
    "    [\"BLOOM\", \"Halo lumineux\", 0], [\"SHARP\", \"Pixels nets\", 0], [\"BRIGHT\", \"Luminosité\", 50], [\"SAT\", \"Saturation\", 50], [\"SIDE\", \"Bords flous (écran large)\", 0]];\n"
    "  const VSEL = [[\"SCALE\", \"Mise à l'échelle\", [[\"0\", \"Ajustée à la fenêtre\"], [\"1\", \"Pixels entiers\"]]],\n"
    "    [\"ASPECT\", \"Format de l'image\", [[\"0\", \"Original du jeu\"], [\"1\", \"4:3\"], [\"2\", \"16:9\"], [\"3\", \"Étiré (plein écran)\"]]]];\n"
    "  const VPRE = { \"Aucun\": {}, \"CRT léger\": { SCAN: 30, MASK: 15, VIGN: 20, BLOOM: 15 }, \"CRT arcade\": { CURVE: 35, SCAN: 55, MASK: 30, VIGN: 40, BLOOM: 30, SHARP: 40, BRIGHT: 58, SAT: 58 },\n"
    "    \"Vieux téléviseur\": { CURVE: 70, SCAN: 60, MASK: 40, VIGN: 60, BLOOM: 45, BRIGHT: 60, SAT: 45 }, \"Pixels nets\": { SHARP: 70 } };\n"
    "  const vparse = (t) => { const o = {}; for (const [k, , d] of VIDS) { const m = t.match(new RegExp(\"^\\\\s*X2VID_\" + k + \"\\\\s*=\\\\s*(\\\\d+)\", \"m\")); o[k] = m ? Math.min(100, +m[1]) : d; } for (const [k] of VSEL) { const m = t.match(new RegExp(\"^\\\\s*X2VID_\" + k + \"\\\\s*=\\\\s*(\\\\d+)\", \"m\")); o[k] = m ? m[1] : \"0\"; } return o; };\n"
    "  const vwrite = (ta, o) => setEnv(ta, VRX, [...VIDS.filter(([k, , d]) => o[k] !== d).map(([k]) => \"X2VID_\" + k + \"=\" + o[k]), ...VSEL.filter(([k]) => o[k] && o[k] !== \"0\").map(([k]) => \"X2VID_\" + k + \"=\" + o[k])]);\n"
    "  const buildVid = () => {\n"
    "    const row = el(\"div\", \"flex flex-col items-stretch gap-3 px-5 py-3.5\");\n"
    "    row.dataset.x2vid = \"1\";\n"
    "    const txt = el(\"div\", \"min-w-0\");\n"
    "    txt.append(el(\"div\", \"text-sm font-medium\", \"Effets vidéo (CRT)\"),\n"
    "      el(\"div\", \"mt-0.5 text-xs leading-relaxed text-muted-foreground\",\n"
    "        \"Écran bombé, scanlines, masque de phosphore, vignette, halo, pixels nets, luminosité et saturation, appliqués à l'image du jeu (rendu Vulkan). Pris en compte au prochain lancement.\"));\n"
    "    const cls = \"rounded-lg border border-input bg-secondary px-2 py-1 text-xs\";\n"
    "    const pre = el(\"select\", cls + \" x2-select\"); pre.style.cssText = \"cursor:pointer\";\n"
    "    for (const n of [\"Personnalisé\", ...Object.keys(VPRE)]) { const o = el(\"option\", \"\", n); o.value = n; pre.append(o); }\n"
    "    const grid = el(\"div\"); grid.style.cssText = \"display:grid;grid-template-columns:repeat(auto-fill,minmax(15em,1fr));gap:.5rem 1.5rem\";\n"
    "    const sl = {};\n"
    "    const collect = () => { const o = {}; for (const [kk] of VIDS) o[kk] = +sl[kk].r.value; for (const [kk] of VSEL) o[kk] = sels[kk].value; return o; };\n"
    "    for (const [k, lab] of VIDS) {\n"
    "      const w = el(\"label\", \"text-xs text-muted-foreground\"); w.style.cssText = \"display:flex;align-items:center;gap:.5rem\";\n"
    "      const n = el(\"span\", \"\", lab); n.style.cssText = \"width:9.5em;flex:none\";\n"
    "      const r = el(\"input\"); r.type = \"range\"; r.min = 0; r.max = 100; r.step = 5; r.style.cssText = \"flex:1;min-width:0;accent-color:var(--primary)\";\n"
    "      const v = el(\"span\", \"\", \"\"); v.style.cssText = \"width:2.6em;text-align:right\";\n"
    "      w.append(n, r, v); grid.append(w); sl[k] = { r, v };\n"
    "      r.addEventListener(\"input\", () => { v.textContent = r.value; });\n"
    "      r.addEventListener(\"change\", () => { const ta = envBox(); if (!ta) return; vwrite(ta, collect()); });\n"
    "    }\n"
    "    const sels = {}; const selrow = el(\"div\"); selrow.style.cssText = \"display:flex;flex-wrap:wrap;align-items:center;gap:.5rem 1.5rem\";\n"
    "    selrow.append(pre);\n"
    "    for (const [k, lab, opts] of VSEL) {\n"
    "      const w = el(\"label\", \"text-xs text-muted-foreground\"); w.style.cssText = \"display:flex;align-items:center;gap:.5rem\";\n"
    "      const s2 = el(\"select\", cls + \" x2-select\"); s2.style.cssText = \"cursor:pointer\";\n"
    "      for (const [v, n] of opts) { const o = el(\"option\", \"\", n); o.value = v; s2.append(o); }\n"
    "      w.append(el(\"span\", \"\", lab), s2); selrow.append(w); sels[k] = s2;\n"
    "      s2.addEventListener(\"change\", () => { const ta = envBox(); if (!ta) return; vwrite(ta, collect()); });\n"
    "    }\n"
    "    row.append(txt, selrow, grid);\n"
    "    pre.addEventListener(\"change\", () => {\n"
    "      const ta = envBox(); if (!ta || pre.value === \"Personnalisé\") return;\n"
    "      const p = VPRE[pre.value], o = collect(); for (const [k, , d] of VIDS) o[k] = p[k] != null ? p[k] : d; vwrite(ta, o);\n"
    "    });\n"
    "    row.x2sync = () => {\n"
    "      const ta = envBox(); if (!ta) return; const o = vparse(ta.value);\n"
    "      for (const [k] of VIDS) { sl[k].r.value = o[k]; sl[k].v.textContent = o[k]; }\n"
    "      for (const [k] of VSEL) { sels[k].value = o[k]; styleLike(sels[k], ta); }\n"
    "      styleLike(pre, ta);\n"
    "      pre.value = Object.keys(VPRE).find((n) => VIDS.filter(([k]) => k !== \"SIDE\").every(([k, , d]) => (VPRE[n][k] != null ? VPRE[n][k] : d) === o[k])) || \"Personnalisé\";\n"
    "    };\n"
    "    return row;\n"
    "  };\n"
    "  const place = () => {\n"
    "    const ta = envBox();\n"
    "    let row = document.querySelector(\"[data-x2sl]\");\n"
    "    if (!ta) { if (row) row.remove(); for (const q of [\"[data-x2net]\", \"[data-x2vid]\"]) { const n = document.querySelector(q); if (n) n.remove(); } return; }\n"
    "    if (!row) {\n"
    "      row = build();\n"
    "      // section « Affichage » / « Display » si elle existe, sinon juste avant le champ Environnement\n"
    "      const title = [...document.querySelectorAll(\"div,h1,h2,h3,h4,span\")].find((e) => e.children.length === 0 && /^(affichage|display)$/i.test(e.textContent.trim()));\n"
    "      const card = title && title.closest(\".surface\");\n"
    "      if (card) {\n"
    "        const rows = card.querySelectorAll(\".sm\\\\:justify-between\");\n"
    "        const last = rows[rows.length - 1];\n"
    "        if (last) last.after(row); else card.append(row);\n"
    "      } else ta.parentElement.before(row);\n"
    "    }\n"
    "    let vid = document.querySelector(\"[data-x2vid]\");\n"
    "    if (!vid) { vid = buildVid(); row.after(vid); }\n"
    "    let net = document.querySelector(\"[data-x2net]\");\n"
    "    if (!net) { net = buildNet(); vid.after(net); }\n"
    "    if (document.activeElement !== ta) { row.x2sync(); vid.x2sync(); net.x2sync(); }\n"
    "  };\n"
    "  let pending = false;\n"
    "  new MutationObserver(() => { if (!pending) { pending = true; requestAnimationFrame(() => { pending = false; place(); }); } })\n"
    "    .observe(document.documentElement, { childList: true, subtree: true });\n"
    "  document.addEventListener(\"input\", (e) => { if (e.target === envBox()) { for (const r of document.querySelectorAll(\"[data-x2sl],[data-x2vid],[data-x2net]\")) r.x2sync(); } }, true);\n"
    "  place();\n"
    "})();\n"
    "// Section « Commandes » renommée « Configuration Steam Deck », et sous-section « Manette ou stick USB » :\n"
    "// schéma cliquable d'un stick (8 ou 6 boutons) ou d'une manette, qui suit l'appareil branché.\n"
    "// Écrit X2FIX_STICK (stick), X2FIX_GAMEPAD (manette), X2FIX_STICK_PANEL, X2FIX_STICK_PLAYER (lus par x2-utf8fix.so).\n"
    "(() => {\n"
    "  if (window.__x2stick) return;\n"
    "  window.__x2stick = true;\n"
    "  const NS = \"http://www.w3.org/2000/svg\";\n"
    "  const TITLE_RX = /^(commandes|controls|configuration steam deck)$/i;\n"
    "  const SRX = /^\\s*X2FIX_(STICK|STICK_PANEL|STICK_P1|STICK_PLAYER|GAMEPAD)\\s*=/;\n"
    "  const envBox = () => document.querySelector('textarea[placeholder=\"X2_TOUCH=0\"]');\n"
    "  const PANELS = {\n"
    "    xbox: { label: \"Stick 8 boutons (X Y RB LB / A B RT LT)\", art: \"stick\", keys: [\"west\", \"north\", \"r1\", \"l1\", \"south\", \"east\", \"r2\", \"l2\"] },\n"
    "    lb: { label: \"Stick 8 boutons, LB à gauche\", art: \"stick\", keys: [\"l1\", \"west\", \"north\", \"r1\", \"l2\", \"south\", \"east\", \"r2\"] },\n"
    "    six: { label: \"Stick 6 boutons (3 + 3)\", art: \"stick\", keys: [\"west\", \"north\", \"r1\", \"south\", \"east\", \"r2\"] },\n"
    "    pad: { label: \"Manette (Xbox, PlayStation…)\", art: \"pad\", keys: [\"l2\", \"r2\", \"l1\", \"r1\", \"north\", \"west\", \"east\", \"south\"] },\n"
    "  };\n"
    "  const PHYS = { south: \"A\", east: \"B\", west: \"X\", north: \"Y\", l1: \"LB\", r1: \"RB\", l2: \"LT\", r2: \"RT\" };\n"
    "  const GP_INDEX = { south: 0, east: 1, west: 2, north: 3, l1: 4, r1: 5, l2: 6, r2: 7 };\n"
    "  // familles de jeux (comme padmap.c du runtime) : les lettres a-d sont les boutons A-D de KOF (borne 1 4 2 5),\n"
    "  // les chiffres 1-6 les boutons de la borne. Chaque famille a ses noms, ses couleurs et ses dispositions.\n"
    "  const ABCD = { a: \"#e5484d\", b: \"#f5b400\", c: \"#2fb36b\", d: \"#3b82f6\" };\n"
    "  const FAMS = {\n"
    "    kof: { names: { a: \"A\", b: \"B\", c: \"C\", d: \"D\" }, colors: ABCD, letters: true,\n"
    "      choices: [\"\", \"a\", \"b\", \"c\", \"d\", \"ab\", \"cd\", \"bc\", \"abc\", \"bcd\", \"abcd\", \"s\"],\n"
    "      d8: { west: \"a\", north: \"c\", r1: \"cd\", l1: \"abc\", south: \"b\", east: \"d\", r2: \"ab\", l2: \"bcd\" },\n"
    "      d6: { west: \"a\", north: \"c\", r1: \"cd\", l1: \"\", south: \"b\", east: \"d\", r2: \"ab\", l2: \"\" },\n"
    "      dpad: { west: \"a\", south: \"b\", north: \"c\", east: \"d\", r2: \"ab\", r1: \"cd\", l2: \"abc\", l1: \"bcd\" },\n"
    "      legend: \"A poing faible · B pied faible · C poing fort · D pied fort\" },\n"
    "    sf: { names: { 1: \"LP\", 2: \"MP\", 3: \"HP\", 4: \"LK\", 5: \"MK\", 6: \"HK\" },\n"
    "      colors: { 1: \"#3b82f6\", 2: \"#f5b400\", 3: \"#e5484d\", 4: \"#22b8cf\", 5: \"#2fb36b\", 6: \"#a855f7\" },\n"
    "      choices: [\"\", \"1\", \"2\", \"3\", \"4\", \"5\", \"6\", \"14\", \"25\", \"36\", \"123\", \"456\", \"s\"],\n"
    "      d8: { west: \"1\", north: \"2\", r1: \"3\", l1: \"123\", south: \"4\", east: \"5\", r2: \"6\", l2: \"456\" },\n"
    "      d6: { west: \"1\", north: \"2\", r1: \"3\", l1: \"\", south: \"4\", east: \"5\", r2: \"6\", l2: \"\" },\n"
    "      dpad: { west: \"1\", north: \"2\", r1: \"3\", south: \"4\", east: \"5\", r2: \"6\", l1: \"123\", l2: \"456\" },\n"
    "      legend: \"LP MP HP poings faible, moyen, fort · LK MK HK pieds faible, moyen, fort\" },\n"
    "    bb: { names: { 1: \"A\", 2: \"B\", 3: \"C\", 4: \"D\" }, colors: { 1: ABCD.a, 2: ABCD.b, 3: ABCD.c, 4: ABCD.d },\n"
    "      choices: [\"\", \"1\", \"2\", \"3\", \"4\", \"12\", \"23\", \"123\", \"1234\", \"s\"],\n"
    "      d8: { west: \"1\", north: \"2\", r1: \"3\", l1: \"123\", south: \"4\", east: \"23\", r2: \"12\", l2: \"1234\" },\n"
    "      d6: { west: \"1\", north: \"2\", r1: \"3\", l1: \"\", south: \"4\", east: \"23\", r2: \"12\", l2: \"\" },\n"
    "      dpad: { west: \"1\", north: \"2\", r1: \"3\", south: \"4\", east: \"23\", r2: \"12\", l1: \"123\", l2: \"1234\" },\n"
    "      legend: \"A faible · B moyen · C fort · D Drive (A+B barrière, B+C projection)\" },\n"
    "    shmup: { names: { 1: \"TIR\", 2: \"POL\", 3: \"LIB\" }, colors: { 1: \"#e5484d\", 2: \"#3b82f6\", 3: \"#f5b400\" },\n"
    "      choices: [\"\", \"1\", \"2\", \"3\", \"12\", \"s\"],\n"
    "      d8: { west: \"1\", north: \"2\", r1: \"3\", l1: \"\", south: \"1\", east: \"2\", r2: \"3\", l2: \"\" },\n"
    "      d6: { west: \"1\", north: \"2\", r1: \"3\", l1: \"\", south: \"1\", east: \"2\", r2: \"3\", l2: \"\" },\n"
    "      dpad: { south: \"1\", east: \"2\", west: \"3\", north: \"3\", r1: \"2\", l1: \"3\", r2: \"1\", l2: \"\" },\n"
    "      legend: \"TIR tir · POL changement de polarité · LIB libération de l'énergie absorbée\" },\n"
    "  };\n"
    "  FAMS.gok = { ...FAMS.kof, names: { a: \"LP\", b: \"LK\", c: \"HP\", d: \"HK\" }, legend: \"LP poing faible · LK pied faible · HP poing fort · HK pied fort\" };\n"
    "  const FAM_OF = { hsf2: \"sf\", vsav: \"sf\", sfiii3: \"sf\", sfz3: \"sf\", ssf4ae: \"sf\", bbcs: \"bb\", bbct: \"bb\", sse: \"bb\", chaosbreaker: \"bb\", goketsuji: \"gok\", ikaruga: \"shmup\" };\n"
    "  const gameId = () => { const m = location.hash.match(/^#game:([^:/?]+)/); return m ? decodeURIComponent(m[1]) : \"\"; };\n"
    "  let famId = \"\", FAM = FAMS.kof, DEFAULT, DEFAULT6, DEFAULTPAD, COLORS, CHOICES;\n"
    "  const useFam = () => { // vrai si la famille a changé (autre jeu affiché)\n"
    "    const id = FAM_OF[gameId()] || \"kof\";\n"
    "    if (id === famId) return false;\n"
    "    famId = id; FAM = FAMS[id];\n"
    "    DEFAULT = FAM.d8; DEFAULT6 = FAM.d6; DEFAULTPAD = FAM.dpad; CHOICES = FAM.choices;\n"
    "    COLORS = { ...FAM.colors, s: \"#9ca3af\" };\n"
    "    return true;\n"
    "  };\n"
    "  useFam();\n"
    "  const label = (k) => (!k ? \"—\" : k === \"s\" ? \"START\" : k.split(\"\").map((c) => FAM.names[c.toLowerCase()] || c.toUpperCase()).join(\"+\"));\n"
    "  const PADS = window.__x2pads || [];\n"
    "  const KIND = { stick8: \"stick 8 boutons\", stick6: \"stick 6 boutons\", pad: \"manette\" };\n"
    "  const STICK_RX = /stick|arcade|fight|real arcade|\\brap\\b|vlx|panthera|qanba|victrix|hit ?box|brook|astro city|egret|neo ?geo|x-arcade|xin-?mo|i-?pac|ultimarc|zero delay|obsidian/i;\n"
    "  const isDeckId = (id) => /28de|steam|valve|deck|x-box 360 pad \\d/i.test(id);\n"
    "  const kindOf = (name) => (!STICK_RX.test(name) ? \"pad\" : /virtua stick/i.test(name) ? \"stick6\" : \"stick8\");\n"
    "  const panelOf = (kind) => (kind === \"pad\" ? \"pad\" : kind === \"stick6\" ? \"six\" : \"xbox\");\n"
    "\n"
    "  const parseMap = (str, base) => {\n"
    "    const map = { ...base };\n"
    "    for (const part of str.split(\",\")) { const [k, v] = part.split(\"=\"); if (k && k.trim() in PHYS) map[k.trim()] = (v || \"\").trim().replace(/^-$/, \"\"); }\n"
    "    // réglage d'un autre type de jeu (lettres pour un jeu à chiffres, ou l'inverse) : disposition du jeu\n"
    "    for (const k in map) if (map[k] && map[k] !== \"s\" && (FAM.letters ? /[1-6]/ : /[a-d]/i).test(map[k])) map[k] = base[k] || \"\";\n"
    "    return map;\n"
    "  };\n"
    "  const parse = (t) => {\n"
    "    const m = t.match(/^\\s*X2FIX_STICK\\s*=(.*)$/m), g = t.match(/^\\s*X2FIX_GAMEPAD\\s*=(.*)$/m), p = t.match(/^\\s*X2FIX_STICK_PANEL\\s*=\\s*(\\w+)/m);\n"
    "    return {\n"
    "      on: !!(m || g),\n"
    "      map: m ? parseMap(m[1], DEFAULT) : { ...DEFAULT },\n"
    "      pmap: g ? parseMap(g[1], DEFAULTPAD) : { ...DEFAULTPAD },\n"
    "      panel: p && (PANELS[p[1]] || p[1] === \"auto\") ? p[1] : \"auto\",\n"
    "      player: /^\\s*X2FIX_STICK_PLAYER\\s*=\\s*2/m.test(t) || /^\\s*X2FIX_STICK_P1\\s*=\\s*0/m.test(t) ? 2 : 1,\n"
    "    };\n"
    "  };\n"
    "  const ser = (map) => Object.keys(PHYS).map((k) => k + \"=\" + (map[k] || \"-\")).join(\",\");\n"
    "  const write = (ta, st) => {\n"
    "    const keep = ta.value.split(\"\\n\").filter((x) => !SRX.test(x));\n"
    "    while (keep.length && !keep[keep.length - 1].trim()) keep.pop();\n"
    "    if (st.on) keep.push(\"X2FIX_STICK=\" + ser(st.map), \"X2FIX_GAMEPAD=\" + ser(st.pmap));\n"
    "    if (st.panel !== \"auto\") keep.push(\"X2FIX_STICK_PANEL=\" + st.panel);\n"
    "    if (st.player === 2) keep.push(\"X2FIX_STICK_PLAYER=2\");\n"
    "    Object.getOwnPropertyDescriptor(HTMLTextAreaElement.prototype, \"value\").set.call(ta, keep.join(\"\\n\"));\n"
    "    ta.dispatchEvent(new Event(\"input\", { bubbles: true }));\n"
    "    setTimeout(() => { ta.focus({ preventScroll: true }); ta.blur(); }, 30);\n"
    "  };\n"
    "\n"
    "  const svg = (tag, attrs, parent) => { const e = document.createElementNS(NS, tag); for (const k in attrs) e.setAttribute(k, attrs[k]); if (parent) parent.append(e); return e; };\n"
    "  const el = (tag, cls, txt) => { const e = document.createElement(tag); if (cls) e.className = cls; if (txt) e.textContent = txt; return e; };\n"
    "  const slice = (cx, cy, r, a0, a1) => {\n"
    "    const p = (a) => [cx + r * Math.cos(a), cy + r * Math.sin(a)];\n"
    "    const [x0, y0] = p(a0), [x1, y1] = p(a1);\n"
    "    return `M${cx},${cy} L${x0},${y0} A${r},${r} 0 ${a1 - a0 > Math.PI ? 1 : 0} 1 ${x1},${y1} Z`;\n"
    "  };\n"
    "\n"
    "  // positions des boutons : [x, y, rayon] dans l'ordre de PANELS[..].keys\n"
    "  const POS = {\n"
    "    xbox: [[262, 96, 27], [330, 80, 27], [400, 80, 27], [468, 90, 27], [254, 172, 27], [322, 156, 27], [392, 156, 27], [460, 166, 27]],\n"
    "    lb: [[262, 96, 27], [330, 80, 27], [400, 80, 27], [468, 90, 27], [254, 172, 27], [322, 156, 27], [392, 156, 27], [460, 166, 27]],\n"
    "    six: [[290, 96, 27], [364, 80, 27], [440, 88, 27], [282, 172, 27], [356, 156, 27], [432, 164, 27]],\n"
    "    pad: [[205, 30, 15], [395, 30, 15], [212, 63, 15], [388, 63, 15], [380, 101, 15], [352, 129, 15], [408, 129, 15], [380, 157, 15]],\n"
    "  };\n"
    "  // panneaux dessinés des thèmes (images lues à côté de x2-utf8fix.so, passées en data: URL), pour les sticks\n"
    "  // 8 et 6 boutons. Coordonnées mesurées sur l'image (src = largeur d'origine), ramenées à 600 de large.\n"
    "  //  - Astro City : gabarit Mad Catz SE (trous transparents) ; 6 boutons = 2 trous de droite effacés\n"
    "  //  - Egret II : photo de l'Egret II Mini (6 boutons, boule effacée) ; 8 boutons = panneau élargi au centre (4e colonne à gauche)\n"
    "  const skin = (img, src, h, pos, lever, ball) => {\n"
    "    const k = 600 / src;\n"
    "    return { img, h: h * k, pos: pos.map(([x, y, r]) => [x * k, y * k, r * k]), lever: [lever[0] * k, lever[1] * k], ball: ball * k };\n"
    "  };\n"
    "  const ASTRO8 = [[532, 290, 46], [667, 238, 46], [815, 241, 46], [963, 248, 46], [500, 445, 46], [638, 394, 46], [783, 396, 46], [930, 399, 46]];\n"
    "  const EGRET8 = [[532, 152, 51], [650, 108, 51], [768, 108, 51], [886, 108, 51], [514, 282, 51], [632, 238, 51], [750, 238, 51], [868, 238, 51]]; // grille régulière (boutons de la photo effacés)\n"
    "  const EGRET6 = [[520, 163, 51], [634, 119, 51], [758, 136, 51], [496, 298, 51], [610, 250, 51], [734, 270, 51]]; // photo d'origine\n"
    "  const six = (p) => [p[0], p[1], p[2], p[4], p[5], p[6]];\n"
    "  const SKINS = {\n"
    "    astro: { eight: skin(window.__x2astro, 1084, 737, ASTRO8, [264, 326], 46), six: skin(window.__x2astro6, 1084, 737, six(ASTRO8), [264, 326], 46),\n"
    "      capDy: 10, capFill: \"#9097ad\", plaque: true, ballGrad: \"x2stBall\", gate: true },\n"
    "    egret: { eight: skin(window.__x2egret, 1006, 420, EGRET8, [210, 198], 58), six: skin(window.__x2egret6, 890, 420, EGRET6, [210, 198], 58),\n"
    "      capDy: 12, capFill: \"#f4f4f8\", plaque: false, ballGrad: \"x2stBallV\", gate: false },\n"
    "  };\n"
    "  // Taito Vewlix : panneau dessiné en vectoriel, un coloris par thème. Gabarit 1P : bandeau à vis, filets,\n"
    "  // trame de points en bas, stick à gauche, 8 boutons (colonne de gauche abaissée), START à droite.\n"
    "  const VEW8 = [[292, 112, 26], [352, 88, 26], [414, 88, 26], [476, 88, 26], [282, 182, 26], [342, 158, 26], [404, 158, 26], [466, 158, 26]];\n"
    "  const VEWC = {\n"
    "    blue: { base: \"#177dca\", deep: \"#130e73\", stripe: \"#0f63ad\", ring: \"#96999b\", dots: \"#1d2a7a\", logo: \"#c4c8d6\", ls: \"#130e73\" },\n"
    "    black: { base: \"#0c0c0d\", deep: \"#000000\", stripe: \"#202023\", ring: \"#8f9095\", dots: null, logo: \"#8a8a90\", ls: \"#000000\" },\n"
    "    red: { base: \"#d8100a\", deep: \"#141010\", stripe: \"#b20c07\", ring: \"#9a9a9e\", dots: \"#2d1212\", logo: \"#e6e6ea\", ls: \"#141010\" },\n"
    "    yellow: { base: \"#fbb105\", deep: \"#141210\", stripe: \"#d99904\", ring: \"#9a9a9e\", dots: \"#3a2e22\", logo: \"#22205a\", ls: \"#f4f4f8\" },\n"
    "    grey: { base: \"#5d5c60\", deep: \"#18181a\", stripe: \"#4b4a4e\", ring: \"#a4a5aa\", dots: \"#3a3a3d\", logo: \"#d4d4d8\", ls: \"#18181a\" },\n"
    "  };\n"
    "  for (const [k, c] of Object.entries(VEWC)) SKINS[\"vewlix-\" + k] = { vec: c, capDy: 12, capFill: \"#f4f4f8\", gate: false,\n"
    "    eight: { h: 240, pos: VEW8, lever: [120, 140], ball: 24 }, six: { h: 240, pos: six(VEW8), lever: [120, 140], ball: 24 } };\n"
    "  // SNK Neo Geo MVS : panneau rouge à rayures blanches en diagonale, bandeau noir « LEFT PLAYER START »,\n"
    "  // 2 rangées de 4 boutons (colonne de gauche abaissée), logo NEO·GEO MVS au centre. Dessiné en vectoriel.\n"
    "  const NEO8 = [[276, 142, 24], [332, 123, 24], [390, 123, 24], [448, 123, 24], [262, 204, 24], [318, 185, 24], [376, 185, 24], [434, 185, 24]];\n"
    "  SKINS.neogeo = { vec: { neo: true }, capDy: 12, capFill: \"#ffffff\", gate: false,\n"
    "    eight: { h: 262, pos: NEO8, lever: [116, 170], ball: 25 }, six: { h: 262, pos: six(NEO8), lever: [116, 170], ball: 25 } };\n"
    "  // Capcom Street Fighter II (Champion Edition) : granit gris, disque noir du stick à étoile jaune et mouvements,\n"
    "  // bloc noir des boutons PUNCH (JAB STRONG FIERCE) / KICK (SHORT FORWARD ROUNDHOUSE), logo CAPCOM.\n"
    "  const SF8 = [[254, 158, 27], [322, 158, 27], [390, 158, 27], [458, 158, 27], [254, 228, 27], [322, 228, 27], [390, 228, 27], [458, 228, 27]];\n"
    "  SKINS.sf2 = { vec: { sf2: true }, capDy: 9, capFill: \"#ffffff\", gate: false,\n"
    "    eight: { h: 306, pos: SF8, lever: [112, 196], ball: 24 }, six: { h: 306, pos: six(SF8), lever: [112, 196], ball: 24 } };\n"
    "  // Sega Naomi Universal Cabinet : cadre orange, dégradé noir → orange → jaune, anneaux lumineux de « stade »,\n"
    "  // logo SEGA et 1PLAY, logo NAOMI UNIVERSAL CABINET. Pas de trous imprimés : boutons en arc à la Sega.\n"
    "  const NAO8 = [[272, 132, 25], [332, 113, 25], [394, 113, 25], [456, 118, 25], [262, 194, 25], [322, 175, 25], [384, 175, 25], [446, 180, 25]];\n"
    "  SKINS.naomi = { vec: { naomi: true }, capDy: 12, capFill: \"#ffffff\", gate: false,\n"
    "    eight: { h: 250, pos: NAO8, lever: [116, 168], ball: 25 }, six: { h: 250, pos: six(NAO8), lever: [116, 168], ball: 25 } };\n"
    "  // Sega Blast City : nuit noire puis traînées violettes, magenta, rouges et orange, éclat blanc, logo SEGA,\n"
    "  // flèche chromée rouge « 1 », 1PLAY, logo chromé BLAST CITY. Boutons en arc à la Sega (comme la Naomi).\n"
    "  SKINS.blast = { vec: { blast: true }, capDy: 12, capFill: \"#ffffff\", gate: false,\n"
    "    eight: { h: 250, pos: NAO8, lever: [116, 168], ball: 25 }, six: { h: 250, pos: six(NAO8), lever: [116, 168], ball: 25 } };\n"
    "  // légendes de la manette : [x, y, ancrage]\n"
    "  const CAP_PAD = [[184, 34, \"end\"], [416, 34, \"start\"], [191, 67, \"end\"], [409, 67, \"start\"], [399, 98, \"start\"], [343, 160, \"middle\"], [417, 160, \"middle\"], [380, 185, \"middle\"]];\n"
    "\n"
    "  const build = () => {\n"
    "    const box = el(\"div\", \"px-5 py-4\");\n"
    "    box.dataset.x2stick = \"1\";\n"
    "    box.style.borderTop = \"1px solid color-mix(in oklab, currentColor 12%, transparent)\";\n"
    "    const head = el(\"div\", \"flex flex-wrap items-center justify-between gap-3\");\n"
    "    const ht = el(\"div\", \"min-w-0\");\n"
    "    const h = el(\"div\", \"font-display text-xs font-semibold uppercase tracking-[0.2em] text-amber\", \"Manette ou stick USB\");\n"
    "    const hd = el(\"div\", \"mt-1 text-xs leading-relaxed text-muted-foreground\",\n"
    "      \"Toute manette branchée en USB est reconnue (plus de 750 modèles) et prend automatiquement une disposition adaptée : stick 8 ou 6 boutons, ou manette. Le schéma suit l'appareil branché. Cochez « Personnaliser » puis touchez un bouton du schéma pour le changer.\");\n"
    "    const det = el(\"div\", \"mt-1.5 flex flex-wrap gap-1.5\");\n"
    "    ht.append(h, hd, det);\n"
    "    const ctl = el(\"div\", \"flex flex-wrap items-center gap-2\");\n"
    "    const onLbl = el(\"label\", \"flex cursor-pointer items-center gap-2 text-xs\");\n"
    "    const on = el(\"input\"); on.type = \"checkbox\"; on.style.cssText = \"width:18px;height:18px;accent-color:var(--primary);cursor:pointer\";\n"
    "    onLbl.append(on, el(\"span\", \"\", \"Personnaliser\"));\n"
    "    const sel = (opts) => { const e = el(\"select\", \"x2-select rounded-lg border border-input bg-secondary px-2 py-1 text-xs\"); e.style.cssText = \"cursor:pointer\"; for (const [v, t] of opts) { const o = el(\"option\", \"\", t); o.value = v; e.append(o); } return e; };\n"
    "    const player = sel([[1, \"Manette USB : joueur 1\"], [2, \"Manette USB : joueur 2\"]]);\n"
    "    player.title = \"Avec une seule manette USB, le Deck prend l'autre joueur. Avec deux, elles sont joueurs 1 et 2.\";\n"
    "    const panel = sel([[\"auto\", \"Schéma : automatique\"], ...Object.entries(PANELS).map(([k, p]) => [k, p.label])]);\n"
    "    const reset = el(\"button\", \"rounded-lg border border-input bg-secondary px-2.5 py-1 text-xs hover:opacity-80\", \"Par défaut\");\n"
    "    ctl.append(onLbl, player, panel, reset);\n"
    "    head.append(ht, ctl);\n"
    "\n"
    "    const W = 600, H = 250;\n"
    "    const s = svg(\"svg\", { viewBox: `0 0 ${W} ${H}`, role: \"img\" });\n"
    "    s.style.cssText = \"display:block;width:100%;max-width:640px;margin:14px auto 4px;user-select:none\";\n"
    "    const defs = svg(\"defs\", {}, s);\n"
    "    const grad = (id, stops, attrs, tag = \"linearGradient\") => { const g = svg(tag, { id, ...attrs }, defs); for (const [o, c, op] of stops) svg(\"stop\", { offset: o, \"stop-color\": c, ...(op != null ? { \"stop-opacity\": op } : {}) }, g); };\n"
    "    grad(\"x2stPanel\", [[\"0\", \"#262a3b\"], [\"1\", \"#12141d\"]], { x1: 0, y1: 0, x2: 0, y2: 1 });\n"
    "    grad(\"x2stBody\", [[\"0\", \"#3a3f52\"], [\"0.55\", \"#242838\"], [\"1\", \"#15171f\"]], { x1: 0, y1: 0, x2: 0, y2: 1 });\n"
    "    grad(\"x2stBall\", [[\"0\", \"#ff8a8a\"], [\".45\", \"#e5484d\"], [\"1\", \"#7a1418\"]], { cx: \".35\", cy: \".3\", r: \".75\" }, \"radialGradient\");\n"
    "    grad(\"x2stBallV\", [[\"0\", \"#aab0ee\"], [\".5\", \"#626ab2\"], [\"1\", \"#2f3470\"]], { cx: \".38\", cy: \".32\", r: \".75\" }, \"radialGradient\"); // boule de l'Egret II\n"
    "    grad(\"x2stBallW\", [[\"0\", \"#ffffff\"], [\".55\", \"#e4e6eb\"], [\"1\", \"#959aa5\"]], { cx: \".36\", cy: \".3\", r: \".75\" }, \"radialGradient\"); // boule du Vewlix\n"
    "    grad(\"x2stBallK\", [[\"0\", \"#6b6b72\"], [\".5\", \"#1c1c20\"], [\"1\", \"#000000\"]], { cx: \".36\", cy: \".3\", r: \".75\" }, \"radialGradient\"); // boule du Neo Geo MVS\n"
    "    grad(\"x2stShine\", [[\"0\", \"#fff\", \".55\"], [\"1\", \"#fff\", \"0\"]], { cx: \".5\", cy: \".25\", r: \".6\" }, \"radialGradient\");\n"
    "    const glow = svg(\"filter\", { id: \"x2stGlow\", x: \"-50%\", y: \"-50%\", width: \"200%\", height: \"200%\" }, defs);\n"
    "    svg(\"feGaussianBlur\", { stdDeviation: \"6\", result: \"b\" }, glow);\n"
    "    const mg = svg(\"feMerge\", {}, glow); svg(\"feMergeNode\", { in: \"b\" }, mg); svg(\"feMergeNode\", { in: \"SourceGraphic\" }, mg);\n"
    "    const shadow = svg(\"filter\", { id: \"x2stShadow\", x: \"-20%\", y: \"-20%\", width: \"140%\", height: \"150%\" }, defs);\n"
    "    svg(\"feDropShadow\", { dx: \"0\", dy: \"3\", stdDeviation: \"2.5\", \"flood-color\": \"#000\", \"flood-opacity\": \".55\" }, shadow);\n"
    "    const art = svg(\"g\", {}, s), btnLayer = svg(\"g\", {}, s);\n"
    "    let lever = null, artKind = \"\";\n"
    "\n"
    "    const drawStick = () => {\n"
    "      svg(\"rect\", { x: 6, y: 6, width: W - 12, height: H - 12, rx: 26, fill: \"url(#x2stPanel)\", stroke: \"#3a3f55\", \"stroke-width\": 1.5 }, art);\n"
    "      svg(\"rect\", { x: 14, y: 14, width: W - 28, height: H - 28, rx: 20, fill: \"none\", stroke: \"#ffffff\", \"stroke-opacity\": \".05\" }, art);\n"
    "      for (const [x, y] of [[26, 26], [W - 26, 26], [26, H - 26], [W - 26, H - 26]]) svg(\"circle\", { cx: x, cy: y, r: 3.2, fill: \"#555b73\" }, art);\n"
    "      const jx = 118, jy = 132;\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: 50, fill: \"#0b0c12\", stroke: \"#33384b\", \"stroke-width\": 2 }, art);\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: 34, fill: \"none\", stroke: \"#2a2e3e\", \"stroke-width\": 1, \"stroke-dasharray\": \"3 5\" }, art);\n"
    "      lever = svg(\"g\", { style: \"transition:transform .08s\" }, art);\n"
    "      svg(\"rect\", { x: jx - 5, y: jy - 42, width: 10, height: 44, rx: 4, fill: \"#9aa0b4\" }, lever);\n"
    "      svg(\"circle\", { cx: jx, cy: jy - 46, r: 27, fill: \"url(#x2stBall)\", filter: \"url(#x2stShadow)\" }, lever);\n"
    "      svg(\"ellipse\", { cx: jx - 7, cy: jy - 56, rx: 11, ry: 7, fill: \"#fff\", \"fill-opacity\": \".35\" }, lever);\n"
    "      const t = svg(\"text\", { x: jx, y: H - 24, \"text-anchor\": \"middle\", \"font-size\": 11, fill: \"#7d8399\", \"letter-spacing\": \"2\" }, art); t.textContent = \"JOYSTICK\";\n"
    "      const st = svg(\"text\", { x: 470, y: 36, \"text-anchor\": \"end\", \"font-size\": 10, fill: \"#6b7088\", \"letter-spacing\": \"2\" }, art); st.textContent = \"START\";\n"
    "      svg(\"rect\", { x: 480, y: 26, width: 30, height: 13, rx: 6.5, fill: \"#2b2f40\", stroke: \"#444a61\" }, art);\n"
    "    };\n"
    "    const drawPad = () => {\n"
    "      // proportions d'une manette type Xbox : gâchettes et tranches derrière le corps, poignées\n"
    "      for (const x of [205, 395]) svg(\"rect\", { x: x - 30, y: 14, width: 60, height: 34, rx: 13, fill: \"#1b1e2a\", stroke: \"#3a3f55\" }, art);\n"
    "      for (const [x, d] of [[212, 1], [388, -1]]) svg(\"path\", { d: `M${x - 46 * d},74 Q${x - 44 * d},52 ${x},52 Q${x + 44 * d},52 ${x + 50 * d},70 L${x + 46 * d},78 L${x - 42 * d},80 Z`, fill: \"#22252f\", stroke: \"#3a3f55\" }, art);\n"
    "      svg(\"path\", { d: \"M215,80 C245,72 355,72 385,80 C415,87 433,101 441,127 C454,168 466,226 459,255 C452,281 425,284 410,265 C397,248 386,234 369,228 C343,220 257,220 231,228 C214,234 203,248 190,265 C175,284 148,281 141,255 C134,226 146,168 159,127 C167,101 185,87 215,80 Z\",\n"
    "        fill: \"url(#x2stBody)\", stroke: \"#4a5068\", \"stroke-width\": 1.5, filter: \"url(#x2stShadow)\" }, art);\n"
    "      svg(\"path\", { d: \"M222,88 C252,81 348,81 378,88\", fill: \"none\", stroke: \"#fff\", \"stroke-opacity\": \".09\", \"stroke-width\": 3, \"stroke-linecap\": \"round\" }, art);\n"
    "      // stick gauche (haut), croix et stick droit (bas), comme sur une manette Xbox\n"
    "      for (const [x, y, r] of [[222, 129, 23], [346, 184, 21]]) {\n"
    "        svg(\"circle\", { cx: x, cy: y, r: r + 4, fill: \"#0b0c12\", stroke: \"#33384b\", \"stroke-width\": 1.5 }, art);\n"
    "        svg(\"circle\", { cx: x, cy: y, r: r - 6, fill: \"#2a2e3e\", stroke: \"#4a5068\" }, art);\n"
    "      }\n"
    "      lever = svg(\"g\", { style: \"transition:transform .08s\" }, art);\n"
    "      svg(\"circle\", { cx: 222, cy: 129, r: 17, fill: \"#3a3f52\", stroke: \"#5a607a\" }, lever);\n"
    "      svg(\"circle\", { cx: 222, cy: 129, r: 11, fill: \"none\", stroke: \"#000\", \"stroke-opacity\": \".25\" }, lever);\n"
    "      svg(\"circle\", { cx: 254, cy: 184, r: 25, fill: \"#0b0c12\", stroke: \"#33384b\", \"stroke-width\": 1.5 }, art);\n"
    "      svg(\"path\", { d: \"M245,166 h18 v9 h9 v18 h-9 v9 h-18 v-9 h-9 v-18 h9 Z\", fill: \"#2a2e3e\", stroke: \"#4a5068\" }, art);\n"
    "      svg(\"circle\", { cx: 380, cy: 129, r: 46, fill: \"#000\", \"fill-opacity\": \".18\" }, art); // cuvette des boutons\n"
    "      for (const [x, t] of [[276, \"BACK\"], [324, \"START\"]]) {\n"
    "        svg(\"rect\", { x: x - 9, y: 124, width: 18, height: 10, rx: 5, fill: \"#2b2f40\", stroke: \"#444a61\" }, art);\n"
    "        const tx = svg(\"text\", { x, y: 147, \"text-anchor\": \"middle\", \"font-size\": 7.5, fill: \"#6b7088\", \"letter-spacing\": \"1\" }, art); tx.textContent = t;\n"
    "      }\n"
    "      svg(\"circle\", { cx: 300, cy: 101, r: 11, fill: \"#2b2f40\", stroke: \"#f59e0b\", \"stroke-opacity\": \".55\", \"stroke-width\": 1.5 }, art);\n"
    "      svg(\"circle\", { cx: 300, cy: 101, r: 5, fill: \"#f59e0b\", \"fill-opacity\": \".35\" }, art);\n"
    "    };\n"
    "    const drawVewlix = (c, p) => {\n"
    "      const h = p.h, [jx, jy] = p.lever, X2 = W - 2;\n"
    "      svg(\"rect\", { x: 2, y: 2, width: W - 4, height: h - 4, rx: 5, fill: c.base, stroke: \"#000\", \"stroke-opacity\": \".55\", \"stroke-width\": 1.5 }, art);\n"
    "      for (let y = 30, i = 0; y < h - 6; y += 9, i++) { const bold = i % 4 === 1; // filets horizontaux\n"
    "        svg(\"line\", { x1: 3, x2: X2 - 1, y1: y, y2: y, stroke: bold ? c.deep : c.stripe, \"stroke-width\": bold ? 1.4 : 0.8, \"stroke-opacity\": bold ? \".75\" : \".7\" }, art); }\n"
    "      if (c.dots) for (let r = 0; r < 10; r++) { const y = h - 6 - r * 5, rad = 2.1 * (1 - r / 10); // trame de points, dense en bas\n"
    "        for (let x = 5 + (r % 2) * 2.5; x < X2 - 3; x += 5) svg(\"circle\", { cx: x, cy: y, r: rad, fill: c.dots, \"fill-opacity\": \".85\" }, art); }\n"
    "      svg(\"rect\", { x: 3, y: 10, width: W - 6, height: 7, fill: c.deep }, art); // bandeau du haut\n"
    "      for (const x of [13, 205, 395, 587]) { svg(\"circle\", { cx: x, cy: 13.5, r: 5.5, fill: c.deep }, art); svg(\"circle\", { cx: x, cy: h - 13, r: 5, fill: c.deep }, art); }\n"
    "      svg(\"rect\", { x: 518, y: 7, width: 58, height: 13, rx: 6.5, fill: c.deep, stroke: c.ring, \"stroke-opacity\": \".6\" }, art);\n"
    "      const tt = svg(\"text\", { x: 547, y: 17.4, \"text-anchor\": \"middle\", \"font-size\": 9.5, \"font-weight\": 900, fill: \"#fff\", \"letter-spacing\": \"1\", \"font-family\": \"Arial Black, Arial, sans-serif\" }, art); tt.textContent = \"TAITO\";\n"
    "      const lg = svg(\"text\", { x: 26, y: 50, \"font-size\": 23, \"font-weight\": 900, fill: c.logo, stroke: c.ls, \"stroke-width\": 1, \"paint-order\": \"stroke\", textLength: 98, lengthAdjust: \"spacingAndGlyphs\", \"font-family\": \"Arial Black, Arial, sans-serif\" }, art); lg.textContent = \"VEWLIX\";\n"
    "      svg(\"path\", { d: \"M138,30 l12,12 l-12,12 l-12,-12 Z\", fill: \"none\", stroke: c.logo, \"stroke-width\": 1.6 }, art);\n"
    "      for (const [dx, dy] of [[0, -5], [5, 0], [0, 5], [-5, 0]]) svg(\"rect\", { x: 138 + dx - 3, y: 42 + dy - 3, width: 6, height: 6, fill: c.logo, stroke: c.ls, \"stroke-width\": 0.6, transform: `rotate(45 ${138 + dx} ${42 + dy})` }, art);\n"
    "      // stick : cuvette sombre à 4 bossages, anneau gris, boule blanche vue de dessus\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: 58, fill: c.deep }, art);\n"
    "      for (let a = 0; a < 4; a++) { const t = Math.PI / 4 + a * Math.PI / 2; svg(\"circle\", { cx: jx + 54 * Math.cos(t), cy: jy + 54 * Math.sin(t), r: 8, fill: c.deep }, art); }\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: 45, fill: c.ring }, art);\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: 40, fill: \"none\", stroke: c.deep, \"stroke-opacity\": \".55\" }, art);\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: 35, fill: \"none\", stroke: \"#fff\", \"stroke-opacity\": \".4\" }, art);\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: 30, fill: \"none\", stroke: c.base === \"#0c0c0d\" ? \"#55565c\" : c.base, \"stroke-width\": 3 }, art);\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: 12, fill: \"#000\", \"fill-opacity\": \".5\" }, art);\n"
    "      lever = svg(\"g\", { style: \"transition:transform .08s\" }, art);\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: p.ball, fill: \"url(#x2stBallW)\", filter: \"url(#x2stShadow)\" }, lever);\n"
    "      svg(\"ellipse\", { cx: jx - 7, cy: jy - 8, rx: 7, ry: 4.5, fill: \"#fff\", \"fill-opacity\": \".7\" }, lever);\n"
    "      // bloc des boutons : contour sombre commun, anneaux gris, trous\n"
    "      for (const [x, y, R] of p.pos) svg(\"circle\", { cx: x, cy: y, r: R + 11, fill: c.deep }, art);\n"
    "      for (const [x, y, R] of p.pos) svg(\"circle\", { cx: x, cy: y, r: R + 5.5, fill: c.ring }, art);\n"
    "      for (const [x, y, R] of p.pos) svg(\"circle\", { cx: x, cy: y, r: R + 1, fill: \"#0b0b0e\" }, art);\n"
    "      // START 1P\n"
    "      svg(\"circle\", { cx: 556, cy: 116, r: 29, fill: c.deep }, art);\n"
    "      svg(\"circle\", { cx: 556, cy: 116, r: 21, fill: c.ring }, art);\n"
    "      svg(\"circle\", { cx: 556, cy: 116, r: 15, fill: \"#111114\" }, art);\n"
    "      svg(\"circle\", { cx: 538, cy: 152, r: 3.5, fill: c.ring }, art);\n"
    "      const st = svg(\"text\", { x: 545, y: 155, \"font-size\": 7.5, fill: c.logo, \"letter-spacing\": \"1\", \"font-family\": \"Arial, sans-serif\" }, art); st.textContent = \"START\";\n"
    "    };\n"
    "    const drawNeo = (p) => {\n"
    "      const h = p.h, [jx, jy] = p.lever, RED = \"#d20a11\", PY = 70;\n"
    "      svg(\"rect\", { x: 0, y: 0, width: W, height: h, rx: 6, fill: \"#050505\" }, art); // meuble noir\n"
    "      // bandeau du haut : contour blanc arrondi, START 1P, cadre blanc du crédit\n"
    "      svg(\"rect\", { x: 10, y: 10, width: W - 20, height: 44, rx: 22, fill: \"none\", stroke: \"#fff\", \"stroke-width\": 1.6 }, art);\n"
    "      const ring = (x, y, r, g) => { svg(\"circle\", { cx: x, cy: y, r, fill: \"#0a0a0a\", stroke: \"#cfcfd4\", \"stroke-width\": 1 }, g);\n"
    "        for (const k of [0.7, 0.42]) svg(\"circle\", { cx: x, cy: y, r: r * k, fill: \"none\", stroke: \"#cfcfd4\", \"stroke-width\": 0.8 }, g);\n"
    "        for (let a = 0; a < 4; a++) { const t = a * Math.PI / 4; svg(\"line\", { x1: x - r * Math.cos(t), y1: y - r * Math.sin(t), x2: x + r * Math.cos(t), y2: y + r * Math.sin(t), stroke: \"#cfcfd4\", \"stroke-width\": 0.6 }, g); } };\n"
    "      ring(38, 32, 12, art);\n"
    "      for (const [i, t] of [\"LEFT\", \"PLAYER\", \"START\"].entries()) { const e = svg(\"text\", { x: 92, y: 22 + i * 11, \"text-anchor\": \"middle\", \"font-size\": 10, \"font-weight\": 700, fill: \"#fff\", \"font-family\": \"Arial, sans-serif\" }, art); e.textContent = t; }\n"
    "      svg(\"rect\", { x: 124, y: 11, width: 46, height: 42, fill: \"#fff\" }, art);\n"
    "      svg(\"rect\", { x: 132, y: 21, width: 30, height: 18, fill: \"#050505\" }, art);\n"
    "      for (const x of [470, 504, 538, 572]) ring(x, 32, 9, art);\n"
    "      // panneau rouge et rayures (une large, une fine) en diagonale, découpées au panneau\n"
    "      const cid = \"x2neoClip\";\n"
    "      if (!s.querySelector(\"#\" + cid)) { const cp = svg(\"clipPath\", { id: cid }, defs); svg(\"rect\", { x: 8, y: PY, width: W - 16, height: h - PY - 8, rx: 20 }, cp); }\n"
    "      svg(\"rect\", { x: 8, y: PY, width: W - 16, height: h - PY - 8, rx: 20, fill: RED }, art);\n"
    "      const st = svg(\"g\", { \"clip-path\": `url(#${cid})` }, art), k = 0.62, dy = h - PY;\n"
    "      for (let x0 = -150; x0 <= 300; x0 += 76) {\n"
    "        const band = (o, w) => svg(\"path\", { d: `M${x0 + o},${PY} l${w},0 l${k * dy},${dy} l${-w},0 Z`, fill: \"#fff\" }, st);\n"
    "        band(0, 13); band(19, 4.5);\n"
    "      }\n"
    "      // logo au centre de la borne (bord droit du panneau 1P)\n"
    "      const t1 = svg(\"text\", { x: 538, y: 196, \"text-anchor\": \"middle\", \"font-size\": 19, \"font-weight\": 700, fill: \"#fff\", \"font-family\": \"Times New Roman, serif\", \"letter-spacing\": \"0.5\" }, art); t1.textContent = \"NEO·GEO\";\n"
    "      const t2 = svg(\"text\", { x: 538, y: 222, \"text-anchor\": \"middle\", \"font-size\": 25, \"font-weight\": 900, \"font-style\": \"italic\", fill: \"#fff\", \"font-family\": \"Arial Black, Arial, sans-serif\" }, art); t2.textContent = \"MVS\";\n"
    "      const t3 = svg(\"text\", { x: 538, y: 241, \"text-anchor\": \"middle\", \"font-size\": 11, \"font-weight\": 900, fill: \"#fff\", \"letter-spacing\": \"1\", \"font-family\": \"Arial Black, Arial, sans-serif\" }, art); t3.textContent = \"SNK\";\n"
    "      // trous des boutons (décor à cercles concentriques autour)\n"
    "      for (const [x, y, R] of p.pos) { svg(\"circle\", { cx: x, cy: y, r: R + 5, fill: \"#000\", \"fill-opacity\": \".35\" }, art); svg(\"circle\", { cx: x, cy: y, r: R + 5, fill: \"none\", stroke: \"#000\", \"stroke-opacity\": \".7\", \"stroke-width\": 1 }, art); }\n"
    "      // stick : trou à cercles concentriques, boule noire vue de biais au bout de la tige\n"
    "      ring(jx, jy, 30, art);\n"
    "      lever = svg(\"g\", { style: \"transition:transform .08s\" }, art);\n"
    "      svg(\"rect\", { x: jx - 4, y: jy - 30, width: 8, height: 32, rx: 3, fill: \"#a7acbc\" }, lever);\n"
    "      svg(\"circle\", { cx: jx, cy: jy - 32, r: p.ball, fill: \"url(#x2stBallK)\", filter: \"url(#x2stShadow)\" }, lever);\n"
    "      svg(\"ellipse\", { cx: jx - p.ball * 0.25, cy: jy - 32 - p.ball * 0.42, rx: p.ball * 0.38, ry: p.ball * 0.24, fill: \"#fff\", \"fill-opacity\": \".35\" }, lever);\n"
    "    };\n"
    "    const drawSf2 = (p) => {\n"
    "      const h = p.h, [jx, jy] = p.lever, YEL = \"#f2d21b\";\n"
    "      // granit : gris moucheté de noir et de blanc (bruit seuillé)\n"
    "      if (!s.querySelector(\"#x2granite\")) {\n"
    "        const f = svg(\"filter\", { id: \"x2granite\", x: 0, y: 0, width: \"100%\", height: \"100%\" }, defs);\n"
    "        svg(\"feTurbulence\", { type: \"fractalNoise\", baseFrequency: \"0.6\", numOctaves: 2, seed: 7, result: \"n\" }, f);\n"
    "        svg(\"feColorMatrix\", { in: \"n\", type: \"matrix\", values: \"0 0 0 0 0  0 0 0 0 0  0 0 0 0 0  -14 0 0 0 4.6\", result: \"k\" }, f);\n"
    "        svg(\"feColorMatrix\", { in: \"n\", type: \"matrix\", values: \"0 0 0 0 1  0 0 0 0 1  0 0 0 0 1  14 0 0 0 -9.6\", result: \"w\" }, f);\n"
    "        svg(\"feFlood\", { \"flood-color\": \"#a7acaa\", result: \"g\" }, f);\n"
    "        const m = svg(\"feMerge\", { result: \"m\" }, f); for (const i of [\"g\", \"k\", \"w\"]) svg(\"feMergeNode\", { in: i }, m);\n"
    "        svg(\"feComposite\", { in: \"m\", in2: \"SourceAlpha\", operator: \"in\" }, f);\n"
    "      }\n"
    "      svg(\"rect\", { x: 2, y: 2, width: W - 4, height: h - 4, rx: 8, fill: \"#000\", filter: \"url(#x2granite)\", stroke: \"#3c3f3e\", \"stroke-width\": 1.5 }, art);\n"
    "      for (const [x, y] of [[14, 70], [14, h - 70], [W - 14, 70], [W - 14, h - 70]]) svg(\"circle\", { cx: x, cy: y, r: 3.5, fill: \"#fff\", stroke: \"#555\", \"stroke-width\": 0.8 }, art);\n"
    "      // carte d'instructions jaune\n"
    "      svg(\"rect\", { x: 30, y: 14, width: 74, height: 58, fill: \"#e9e23c\", stroke: \"#222\", \"stroke-width\": 1 }, art);\n"
    "      for (let i = 0; i < 9; i++) svg(\"line\", { x1: 36, x2: i === 8 ? 72 : 98, y1: 24 + i * 5.5, y2: 24 + i * 5.5, stroke: \"#333\", \"stroke-width\": 1.1, \"stroke-dasharray\": \"3 1.2 5 1.2 2 1.2\" }, art);\n"
    "      // START 1P : pictogramme dans un carré noir, gros bouton blanc ; grille du haut-parleur\n"
    "      svg(\"rect\", { x: 196, y: 26, width: 22, height: 30, fill: \"#000\" }, art);\n"
    "      svg(\"circle\", { cx: 207, cy: 34, r: 3.2, fill: \"#fff\" }, art);\n"
    "      svg(\"path\", { d: \"M201,52 l2,-12 h8 l2,12 h-3 l-1,-7 h-4 l-1,7 Z\", fill: \"#fff\" }, art);\n"
    "      svg(\"circle\", { cx: 244, cy: 41, r: 22, fill: \"#fff\", stroke: \"#000\", \"stroke-width\": 1.5 }, art);\n"
    "      const off = svg(\"text\", { x: 244, y: 13, \"text-anchor\": \"middle\", \"font-size\": 8, \"font-weight\": 900, fill: \"#000\", \"font-family\": \"Arial, sans-serif\" }, art); off.textContent = \"START\";\n"
    "      for (let r = 0; r < 4; r++) for (let c = 0; c <= r; c++) svg(\"circle\", { cx: 540 + (c - r / 2) * 14, cy: 22 + r * 12, r: 3.8, fill: \"#fff\", stroke: \"#666\", \"stroke-width\": 0.6 }, art);\n"
    "      // stick : disque noir, étoile jaune à 8 branches, mouvements autour\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: 78, fill: \"#060606\" }, art);\n"
    "      const pts = []; for (let i = 0; i < 16; i++) { const a = -Math.PI / 2 + i * Math.PI / 8, r = i % 2 ? 21 : 46; pts.push(`${(jx + r * Math.cos(a)).toFixed(1)},${(jy + r * Math.sin(a)).toFixed(1)}`); }\n"
    "      svg(\"polygon\", { points: pts.join(\" \"), fill: YEL }, art);\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: 19, fill: \"#fff\" }, art);\n"
    "      const mv = [[\"JUMP\", 0, -60], [\"BACK\", -41, -46], [\"FLIP\", -41, -39], [\"FORWARD\", 41, -46], [\"FLIP\", 41, -39], [\"BACK\", -60, -4], [\"DEFENSE\", -60, 4], [\"FORWARD\", 59, 0],\n"
    "        [\"DEFENSIVE\", -43, 41], [\"CROUCH\", -43, 48], [\"OFFENSIVE\", 43, 41], [\"CROUCH\", 43, 48], [\"CROUCH\", 0, 66]];\n"
    "      for (const [t, dx, dy] of mv) { const e = svg(\"text\", { x: jx + dx, y: jy + dy + 2, \"text-anchor\": \"middle\", \"font-size\": 5.8, \"font-weight\": 900, fill: \"#fff\", \"font-family\": \"Arial, sans-serif\" }, art); e.textContent = t; }\n"
    "      lever = svg(\"g\", { style: \"transition:transform .08s\" }, art);\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: 7, fill: \"#222\" }, lever);\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: p.ball, fill: \"url(#x2stBall)\", filter: \"url(#x2stShadow)\" }, lever);\n"
    "      svg(\"ellipse\", { cx: jx - p.ball * 0.28, cy: jy - p.ball * 0.34, rx: p.ball * 0.32, ry: p.ball * 0.2, fill: \"#fff\", \"fill-opacity\": \".4\" }, lever);\n"
    "      // bloc des boutons : PUNCH en haut, KICK en bas, noms des coups au-dessus et en dessous des rangées\n"
    "      const n = p.pos.length / 2, top = p.pos.slice(0, n), bot = p.pos.slice(n), R = p.pos[0][2];\n"
    "      const x0 = Math.min(...p.pos.map((q) => q[0])) - R - 12, x1 = Math.max(...p.pos.map((q) => q[0])) + R + 12, cx = (x0 + x1) / 2;\n"
    "      svg(\"rect\", { x: x0, y: top[0][1] - R - 26, width: x1 - x0, height: bot[0][1] - top[0][1] + 2 * R + 52, rx: 14, fill: \"#060606\" }, art);\n"
    "      const tab = (t, y) => { svg(\"rect\", { x: cx - 38, y: y - 12, width: 76, height: 17, fill: \"#fff\", stroke: \"#000\" }, art); const e = svg(\"text\", { x: cx, y: y + 1.5, \"text-anchor\": \"middle\", \"font-size\": 13, \"font-weight\": 900, fill: \"#000\", \"font-family\": \"Arial Black, Arial, sans-serif\" }, art); e.textContent = t; };\n"
    "      tab(\"PUNCH\", top[0][1] - R - 30); tab(\"KICK\", bot[0][1] + R + 37);\n"
    "      const names = (row, list, dy) => row.forEach(([x, y], i) => { if (!list[i]) return; const e = svg(\"text\", { x, y: y + dy, \"text-anchor\": \"middle\", \"font-size\": 9, \"font-weight\": 900, fill: \"#fff\", \"font-family\": \"Arial, sans-serif\" }, art); e.textContent = list[i]; });\n"
    "      names(top, [\"JAB\", \"STRONG\", \"FIERCE\"], -R - 8); names(bot, [\"SHORT\", \"FORWARD\", \"ROUNDHOUSE\"], R + 22);\n"
    "      for (const [x, y, r] of p.pos) svg(\"circle\", { cx: x, cy: y, r: r + 2, fill: \"#fff\" }, art); // trous blancs du décor\n"
    "      // logo CAPCOM\n"
    "      svg(\"rect\", { x: 500, y: h - 46, width: 88, height: 24, rx: 3, fill: \"#d8141b\", stroke: \"#fff\", \"stroke-width\": 1.5 }, art);\n"
    "      const lg = svg(\"text\", { x: 544, y: h - 28.5, \"text-anchor\": \"middle\", \"font-size\": 15, \"font-weight\": 900, fill: \"#fff\", stroke: \"#1b2f8a\", \"stroke-width\": 0.8, \"paint-order\": \"stroke\", \"font-family\": \"Arial Black, Arial, sans-serif\", textLength: 78, lengthAdjust: \"spacingAndGlyphs\" }, art); lg.textContent = \"CAPCOM\";\n"
    "    };\n"
    "    const drawNaomi = (p) => {\n"
    "      const h = p.h, [jx, jy] = p.lever, OR = \"#f7931e\";\n"
    "      if (!s.querySelector(\"#x2naoBg\")) {\n"
    "        grad(\"x2naoBg\", [[\"0\", \"#120a06\"], [\".18\", \"#3a1a06\"], [\".42\", \"#c9520c\"], [\".68\", \"#f39a1c\"], [\"1\", \"#fcd23e\"]], { x1: 0, y1: 0, x2: 0, y2: 1 });\n"
    "        grad(\"x2naoGlow\", [[\"0\", \"#fff6c4\", \".75\"], [\".5\", \"#ffd24a\", \".25\"], [\"1\", \"#ffb000\", \"0\"]], { cx: \".5\", cy: \".5\", r: \".5\" }, \"radialGradient\");\n"
    "        const f = svg(\"filter\", { id: \"x2naoBlur\", x: \"-20%\", y: \"-50%\", width: \"140%\", height: \"200%\" }, defs);\n"
    "        svg(\"feGaussianBlur\", { stdDeviation: \"3\" }, f);\n"
    "      }\n"
    "      svg(\"rect\", { x: 0, y: 0, width: W, height: h, rx: 8, fill: OR }, art); // cadre orange\n"
    "      // fond : haut droit, coin bas gauche arrondi comme le panneau\n"
    "      const fond = `M10,8 H${W} V${h - 14} H58 Q14,${h - 14} 10,${h - 58} Z`;\n"
    "      svg(\"path\", { d: fond, fill: \"url(#x2naoBg)\" }, art);\n"
    "      const cid = \"x2naoClip\";\n"
    "      if (!s.querySelector(\"#\" + cid)) { const cp = svg(\"clipPath\", { id: cid }, defs); svg(\"path\", { d: fond }, cp); }\n"
    "      const g = svg(\"g\", { \"clip-path\": `url(#${cid})` }, art);\n"
    "      // nuages lumineux et anneaux de « stade » centrés sur le milieu de la borne (bord droit)\n"
    "      svg(\"ellipse\", { cx: W + 10, cy: h - 40, rx: 260, ry: 95, fill: \"url(#x2naoGlow)\" }, g);\n"
    "      for (const [rx, ry, w, op, da] of [[560, 150, 15, \".38\", \"26 12\"], [430, 112, 11, \".32\", \"20 10\"], [300, 78, 8, \".28\", \"14 8\"]])\n"
    "        svg(\"ellipse\", { cx: W + 10, cy: h - 30, rx, ry, fill: \"none\", stroke: \"#fff3c0\", \"stroke-width\": w, \"stroke-opacity\": op, \"stroke-dasharray\": da, filter: \"url(#x2naoBlur)\" }, g);\n"
    "      for (const [x, y, rx, ry] of [[90, 58, 120, 14], [300, 44, 150, 12], [470, 70, 130, 10]])\n"
    "        svg(\"ellipse\", { cx: x, cy: y, rx, ry, fill: \"#f7a73a\", \"fill-opacity\": \".35\", filter: \"url(#x2naoBlur)\" }, g);\n"
    "      // logo SEGA et 1PLAY (en haut, côté centre)\n"
    "      const sega = svg(\"text\", { x: 536, y: 40, \"text-anchor\": \"middle\", \"font-size\": 26, \"font-weight\": 900, fill: \"#1d5fd0\", stroke: \"#fff\", \"stroke-width\": 2.2, \"paint-order\": \"stroke\", \"font-family\": \"Arial Black, Arial, sans-serif\", textLength: 92, lengthAdjust: \"spacingAndGlyphs\" }, art); sega.textContent = \"SEGA\";\n"
    "      const pl = svg(\"text\", { x: 536, y: 62, \"text-anchor\": \"middle\", \"font-size\": 13, \"font-weight\": 900, fill: \"#f5d000\", stroke: \"#3a1a06\", \"stroke-width\": 1, \"paint-order\": \"stroke\", \"font-family\": \"Arial Black, Arial, sans-serif\" }, art); pl.textContent = \"1PLAY\";\n"
    "      // logo NAOMI et bandeau UNIVERSAL CABINET (en bas, côté centre)\n"
    "      const na = svg(\"text\", { x: 540, y: 196, \"text-anchor\": \"middle\", \"font-size\": 34, \"font-weight\": 900, \"font-style\": \"italic\", fill: \"#121212\", stroke: \"#fff\", \"stroke-width\": 2.4, \"paint-order\": \"stroke\", \"font-family\": \"Arial Black, Arial, sans-serif\", textLength: 104, lengthAdjust: \"spacingAndGlyphs\" }, art); na.textContent = \"NAOMI\";\n"
    "      svg(\"rect\", { x: 486, y: 201, width: 108, height: 13, fill: \"#d8141b\" }, art);\n"
    "      const uc = svg(\"text\", { x: 540, y: 211, \"text-anchor\": \"middle\", \"font-size\": 9, \"font-weight\": 900, fill: \"#fff\", \"font-family\": \"Arial, sans-serif\", textLength: 100, lengthAdjust: \"spacingAndGlyphs\" }, art); uc.textContent = \"UNIVERSAL CABINET\";\n"
    "      // trous des boutons et du stick\n"
    "      for (const [x, y, R] of p.pos) svg(\"circle\", { cx: x, cy: y, r: R + 4, fill: \"#120a06\", \"fill-opacity\": \".55\" }, art);\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: 30, fill: \"#0b0706\" }, art);\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: 30, fill: \"none\", stroke: \"#fff\", \"stroke-opacity\": \".25\" }, art);\n"
    "      lever = svg(\"g\", { style: \"transition:transform .08s\" }, art);\n"
    "      svg(\"rect\", { x: jx - 4, y: jy - 30, width: 8, height: 32, rx: 3, fill: \"#a7acbc\" }, lever);\n"
    "      svg(\"circle\", { cx: jx, cy: jy - 32, r: p.ball, fill: \"url(#x2stBallK)\", filter: \"url(#x2stShadow)\" }, lever);\n"
    "      svg(\"ellipse\", { cx: jx - p.ball * 0.25, cy: jy - 32 - p.ball * 0.42, rx: p.ball * 0.38, ry: p.ball * 0.24, fill: \"#fff\", \"fill-opacity\": \".35\" }, lever);\n"
    "    };\n"
    "    const drawBlast = (p) => {\n"
    "      const h = p.h, [jx, jy] = p.lever;\n"
    "      if (!s.querySelector(\"#x2blBg\")) {\n"
    "        grad(\"x2blBg\", [[\"0\", \"#000000\"], [\".28\", \"#07030d\"], [\".46\", \"#3b1656\"], [\".6\", \"#a52a7c\"], [\".74\", \"#e0303f\"], [\".88\", \"#f0873a\"], [\"1\", \"#f6c3d4\"]], { x1: 0, y1: 0, x2: 0, y2: 1 });\n"
    "        grad(\"x2blChrome\", [[\"0\", \"#ffffff\"], [\".45\", \"#c9cbe6\"], [\".55\", \"#5a4a8e\"], [\"1\", \"#f2f0ff\"]], { x1: 0, y1: 0, x2: 0, y2: 1 });\n"
    "        grad(\"x2blArrow\", [[\"0\", \"#ff5a4a\"], [\".5\", \"#c8101a\"], [\"1\", \"#6a0408\"]], { x1: 0, y1: 0, x2: 0, y2: 1 });\n"
    "        const f = svg(\"filter\", { id: \"x2blBlur\", x: \"-30%\", y: \"-200%\", width: \"160%\", height: \"500%\" }, defs);\n"
    "        svg(\"feGaussianBlur\", { stdDeviation: \"7 3\" }, f);\n"
    "      }\n"
    "      // panneau : haut droit, coin bas gauche coupé en courbe\n"
    "      const fond = `M0,0 H${W} V${h} H70 Q22,${h} 6,${h - 44} L0,${h - 70} Z`;\n"
    "      svg(\"path\", { d: fond, fill: \"url(#x2blBg)\" }, art);\n"
    "      const cid = \"x2blClip\";\n"
    "      if (!s.querySelector(\"#\" + cid)) { const cp = svg(\"clipPath\", { id: cid }, defs); svg(\"path\", { d: fond }, cp); }\n"
    "      const g = svg(\"g\", { \"clip-path\": `url(#${cid})` }, art);\n"
    "      // traînées de lumière légèrement inclinées\n"
    "      for (const [x, y, rx, ry, c, op] of [[160, 120, 230, 12, \"#8a3fc0\", \".55\"], [420, 104, 260, 10, \"#c05ab8\", \".5\"], [210, 168, 260, 16, \"#ff4a8a\", \".45\"],\n"
    "        [480, 150, 200, 9, \"#ffffff\", \".55\"], [120, 196, 200, 12, \"#ff7a3a\", \".5\"], [400, 214, 260, 14, \"#ffb070\", \".45\"], [90, 150, 120, 7, \"#ffffff\", \".7\"]])\n"
    "        svg(\"ellipse\", { cx: x, cy: y, rx, ry, fill: c, \"fill-opacity\": op, filter: \"url(#x2blBlur)\", transform: `rotate(-7 ${x} ${y})` }, g);\n"
    "      // logo SEGA, flèche « 1 », 1PLAY, logo BLAST CITY (côté centre de la borne)\n"
    "      const sega = svg(\"text\", { x: 534, y: 38, \"text-anchor\": \"middle\", \"font-size\": 24, \"font-weight\": 900, fill: \"#1d5fd0\", stroke: \"#fff\", \"stroke-width\": 2.2, \"paint-order\": \"stroke\", \"font-family\": \"Arial Black, Arial, sans-serif\", textLength: 86, lengthAdjust: \"spacingAndGlyphs\" }, art); sega.textContent = \"SEGA\";\n"
    "      svg(\"path\", { d: \"M508,92 L526,64 V78 H548 V106 H526 V120 Z\", fill: \"url(#x2blArrow)\", stroke: \"#e6e8f4\", \"stroke-width\": 2.2, \"stroke-linejoin\": \"round\" }, art);\n"
    "      const one = svg(\"text\", { x: 538, y: 99, \"text-anchor\": \"middle\", \"font-size\": 18, \"font-weight\": 900, fill: \"#fff\", \"font-family\": \"Arial Black, Arial, sans-serif\" }, art); one.textContent = \"1\";\n"
    "      const pl = svg(\"text\", { x: 534, y: 142, \"text-anchor\": \"middle\", \"font-size\": 13, \"font-weight\": 900, fill: \"#f5e400\", stroke: \"#200818\", \"stroke-width\": 1, \"paint-order\": \"stroke\", \"font-family\": \"Arial Black, Arial, sans-serif\" }, art); pl.textContent = \"1PLAY\";\n"
    "      const bc = svg(\"text\", { x: 534, y: 182, \"text-anchor\": \"middle\", \"font-size\": 30, \"font-weight\": 900, \"font-style\": \"italic\", fill: \"url(#x2blChrome)\", stroke: \"#2a0a24\", \"stroke-width\": 1.6, \"paint-order\": \"stroke\", \"font-family\": \"Arial Black, Arial, sans-serif\", textLength: 112, lengthAdjust: \"spacingAndGlyphs\" }, art); bc.textContent = \"BLAST\";\n"
    "      const bc2 = svg(\"text\", { x: 534, y: 210, \"text-anchor\": \"middle\", \"font-size\": 24, \"font-weight\": 900, \"font-style\": \"italic\", fill: \"url(#x2blChrome)\", stroke: \"#2a0a24\", \"stroke-width\": 1.4, \"paint-order\": \"stroke\", \"font-family\": \"Arial Black, Arial, sans-serif\", textLength: 88, lengthAdjust: \"spacingAndGlyphs\" }, art); bc2.textContent = \"CITY\";\n"
    "      const tg = svg(\"text\", { x: 534, y: 228, \"text-anchor\": \"middle\", \"font-size\": 8, \"font-weight\": 700, \"font-style\": \"italic\", fill: \"#1a0614\", \"font-family\": \"Arial, sans-serif\" }, art); tg.textContent = \"New sound & graphics\";\n"
    "      // trous des boutons et du stick\n"
    "      for (const [x, y, R] of p.pos) svg(\"circle\", { cx: x, cy: y, r: R + 4, fill: \"#000\", \"fill-opacity\": \".55\" }, art);\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: 30, fill: \"#050307\" }, art);\n"
    "      svg(\"circle\", { cx: jx, cy: jy, r: 30, fill: \"none\", stroke: \"#fff\", \"stroke-opacity\": \".25\" }, art);\n"
    "      lever = svg(\"g\", { style: \"transition:transform .08s\" }, art);\n"
    "      svg(\"rect\", { x: jx - 4, y: jy - 30, width: 8, height: 32, rx: 3, fill: \"#a7acbc\" }, lever);\n"
    "      svg(\"circle\", { cx: jx, cy: jy - 32, r: p.ball, fill: \"url(#x2stBallK)\", filter: \"url(#x2stShadow)\" }, lever);\n"
    "      svg(\"ellipse\", { cx: jx - p.ball * 0.25, cy: jy - 32 - p.ball * 0.42, rx: p.ball * 0.38, ry: p.ball * 0.24, fill: \"#fff\", \"fill-opacity\": \".35\" }, lever);\n"
    "    };\n"
    "    const drawSkin = (sk, p) => {\n"
    "      if (sk.vec) return sk.vec.blast ? drawBlast(p) : sk.vec.naomi ? drawNaomi(p) : sk.vec.sf2 ? drawSf2(p) : sk.vec.neo ? drawNeo(p) : drawVewlix(sk.vec, p);\n"
    "      if (sk.plaque) svg(\"rect\", { x: 27, y: 8, width: 204, height: 67, rx: 10, fill: \"#f6f2e7\" }, art); // case vide du gabarit Astro City\n"
    "      const im = svg(\"image\", { x: 0, y: 0, width: W, height: p.h, preserveAspectRatio: \"none\" }, art);\n"
    "      im.setAttribute(\"href\", p.img);\n"
    "      const [jx, jy] = p.lever, r = p.ball;\n"
    "      if (sk.gate) { // Astro City : trou du levier, boule vue de biais au bout de la tige\n"
    "        svg(\"circle\", { cx: jx, cy: jy, r: r * 1.02, fill: \"#0b0c12\" }, art);\n"
    "        lever = svg(\"g\", { style: \"transition:transform .08s\" }, art);\n"
    "        const rb = p.pos[0][2]; // boule de la taille des boutons\n"
    "        svg(\"rect\", { x: jx - 4, y: jy - 30, width: 8, height: 32, rx: 3, fill: \"#9aa0b4\" }, lever);\n"
    "        svg(\"circle\", { cx: jx, cy: jy - 32, r: rb, fill: `url(#${sk.ballGrad})`, filter: \"url(#x2stShadow)\" }, lever);\n"
    "        svg(\"ellipse\", { cx: jx - rb * 0.25, cy: jy - 32 - rb * 0.42, rx: rb * 0.38, ry: rb * 0.24, fill: \"#fff\", \"fill-opacity\": \".35\" }, lever);\n"
    "      } else { // Egret II : boule vue de dessus, comme sur la photo\n"
    "        svg(\"circle\", { cx: jx, cy: jy, r: r * 0.3, fill: \"#000\", \"fill-opacity\": \".55\" }, art);\n"
    "        lever = svg(\"g\", { style: \"transition:transform .08s\" }, art);\n"
    "        svg(\"circle\", { cx: jx, cy: jy, r, fill: `url(#${sk.ballGrad})`, filter: \"url(#x2stShadow)\" }, lever);\n"
    "        svg(\"ellipse\", { cx: jx - r * 0.3, cy: jy - r * 0.35, rx: r * 0.28, ry: r * 0.18, fill: \"#fff\", \"fill-opacity\": \".3\" }, lever);\n"
    "      }\n"
    "    };\n"
    "    const ensureArt = (kind) => {\n"
    "      if (artKind === kind) return;\n"
    "      artKind = kind; art.replaceChildren();\n"
    "      if (kind.startsWith(\"skin:\")) { const [, t, n] = kind.split(\":\"), sk = SKINS[t], p = sk[n]; s.setAttribute(\"viewBox\", `0 0 ${W} ${p.h.toFixed(1)}`); s.style.maxWidth = \"640px\"; drawSkin(sk, p); return; }\n"
    "      s.setAttribute(\"viewBox\", kind === \"pad\" ? \"60 0 480 292\" : `0 0 ${W} ${H}`);\n"
    "      s.style.maxWidth = kind === \"pad\" ? \"540px\" : \"640px\";\n"
    "      (kind === \"pad\" ? drawPad : drawStick)();\n"
    "    };\n"
    "\n"
    "    // palette\n"
    "    const pal = el(\"div\", \"mt-2 flex flex-col items-center gap-2\");\n"
    "    const palT = el(\"div\", \"text-xs text-muted-foreground\");\n"
    "    const chips = el(\"div\", \"flex flex-wrap justify-center gap-1.5\");\n"
    "    const legend = el(\"div\", \"text-[11px] text-muted-foreground\");\n"
    "    legend.textContent = FAM.legend;\n"
    "    const live = el(\"div\", \"text-[11px]\"); live.style.color = \"#7d8399\";\n"
    "    pal.append(palT, chips, legend);\n"
    "    let chipEls = [];\n"
    "    const makeChips = () => { chips.replaceChildren(); legend.textContent = FAM.legend; chipEls = CHOICES.map((k) => {\n"
    "      const c = el(\"button\", \"flex items-center gap-1.5 rounded-full border border-input px-2.5 py-1 text-xs\");\n"
    "      c.style.cssText = \"background:color-mix(in oklab, currentColor 6%, transparent);cursor:pointer\";\n"
    "      const dots = el(\"span\", \"flex\");\n"
    "      for (const ch of k.split(\"\")) { const d = el(\"span\"); d.style.cssText = `width:9px;height:9px;border-radius:50%;margin-right:-2px;border:1px solid #0006;background:${COLORS[ch] || \"#888\"}`; dots.append(d); }\n"
    "      c.append(dots, el(\"span\", \"\", k ? label(k) : \"Rien\"));\n"
    "      c.addEventListener(\"click\", () => { curMap()[keys()[selI]] = k; save(); });\n"
    "      chips.append(c);\n"
    "      return { c, k };\n"
    "    }); };\n"
    "    makeChips();\n"
    "\n"
    "    let selI = 0, btns = [], builtFor = \"\", liveGp = null;\n"
    "    let state = { on: false, map: { ...DEFAULT }, pmap: { ...DEFAULTPAD }, panel: \"auto\", player: 1 };\n"
    "    const detectedKind = () => (liveGp ? kindOf(liveGp.id) : (PADS[0] && PADS[0].kind) || null);\n"
    "    const shown = () => (state.panel !== \"auto\" ? state.panel : panelOf(detectedKind() || \"stick8\"));\n"
    "    const keys = () => PANELS[shown()].keys;\n"
    "    const isPad = () => PANELS[shown()].art === \"pad\";\n"
    "    const curMap = () => (isPad() ? state.pmap : state.map);\n"
    "    const autoMap = () => (isPad() ? DEFAULTPAD : shown() === \"six\" ? DEFAULT6 : DEFAULT);\n"
    "    // habillage du thème actif pour le schéma affiché : { sk, p, key } ou null\n"
    "    const skinNow = () => {\n"
    "      const t = document.documentElement.dataset.x2theme, sk = SKINS[t];\n"
    "      if (!sk) return null;\n"
    "      const n = shown() === \"six\" ? \"six\" : shown() === \"xbox\" || shown() === \"lb\" ? \"eight\" : null;\n"
    "      return n && (sk.vec || sk[n].img) ? { sk, p: sk[n], key: `skin:${t}:${n}` } : null;\n"
    "    };\n"
    "    const look = () => shown() + \"@\" + ((skinNow() || {}).key || \"\");\n"
    "\n"
    "    const makeButtons = () => {\n"
    "      btnLayer.replaceChildren();\n"
    "      builtFor = look();\n"
    "      const sn = skinNow();\n"
    "      btns = (sn ? sn.p.pos : POS[shown()]).map(([x, y, R], i) => {\n"
    "        const g = svg(\"g\", { style: \"cursor:pointer\" }, btnLayer);\n"
    "        const halo = svg(\"circle\", { cx: x, cy: y, r: R + 6, fill: \"none\", stroke: \"#f59e0b\", \"stroke-width\": 3, opacity: 0 }, g);\n"
    "        svg(\"circle\", { cx: x, cy: y + 3, r: R + 2.5, fill: \"#06070b\" }, g);\n"
    "        const face = svg(\"g\", { filter: \"url(#x2stShadow)\" }, g);\n"
    "        svg(\"circle\", { cx: x, cy: y, r: R, fill: \"url(#x2stShine)\", \"pointer-events\": \"none\" }, g);\n"
    "        svg(\"circle\", { cx: x, cy: y, r: R, fill: \"none\", stroke: \"#000\", \"stroke-opacity\": \".45\", \"stroke-width\": 1.5 }, g);\n"
    "        const txt = svg(\"text\", { x, y: y + 5, \"text-anchor\": \"middle\", \"font-size\": 14, \"font-weight\": 700, fill: \"#fff\", style: \"paint-order:stroke;stroke:#0008;stroke-width:3px;pointer-events:none\" }, g);\n"
    "        const pc = isPad() ? CAP_PAD[i] : null;\n"
    "        // légende : sous le bouton (Astro City : dans l'anneau noir ; Egret II : en blanc détouré sur le panneau)\n"
    "        const cap = svg(\"text\", { x: pc ? pc[0] : x, y: pc ? pc[1] : y + R + (sn ? sn.sk.capDy : 17), \"text-anchor\": pc ? pc[2] : \"middle\",\n"
    "          \"font-size\": pc ? 10 : 11, \"font-weight\": pc ? 600 : sn && !sn.sk.gate ? 700 : 400, fill: sn ? sn.sk.capFill : \"#9097ad\", \"letter-spacing\": \"1\",\n"
    "          ...(sn && !sn.sk.gate ? { style: \"paint-order:stroke;stroke:#000a;stroke-width:3px\" } : {}) }, btnLayer);\n"
    "        g.addEventListener(\"click\", () => { selI = i; if (!state.on) { state.on = true; save(); } else render(); });\n"
    "        return { g, halo, face, txt, cap, x, y, R };\n"
    "      });\n"
    "    };\n"
    "    const paint = (b, k) => {\n"
    "      b.face.replaceChildren();\n"
    "      const ks = (k || \"\").split(\"\").filter((c) => COLORS[c]);\n"
    "      if (!ks.length) svg(\"circle\", { cx: b.x, cy: b.y, r: b.R, fill: \"#2a2d3a\" }, b.face);\n"
    "      else if (ks.length === 1) svg(\"circle\", { cx: b.x, cy: b.y, r: b.R, fill: COLORS[ks[0]] }, b.face);\n"
    "      else ks.forEach((c, j) => { const a0 = -Math.PI / 2 + (2 * Math.PI * j) / ks.length; svg(\"path\", { d: slice(b.x, b.y, b.R, a0, a0 + (2 * Math.PI) / ks.length), fill: COLORS[c] }, b.face); });\n"
    "      b.txt.textContent = label(k);\n"
    "      const n = b.txt.textContent.length, f = n <= 2 ? 14 : n <= 3 ? 13 : n <= 5 ? 11.5 : n <= 8 ? 9.5 : 8; // texte qui tient dans le bouton\n"
    "      b.txt.setAttribute(\"font-size\", (f * (b.R < 24 ? 0.85 : Math.min(1.2, b.R / 27))).toFixed(1));\n"
    "      b.txt.setAttribute(\"y\", b.y + (b.R < 24 ? 3.5 : 5));\n"
    "    };\n"
    "    const renderDet = () => {\n"
    "      det.replaceChildren();\n"
    "      const list = PADS.map((p) => [p.name, p.kind]);\n"
    "      if (liveGp && !list.some(([n]) => liveGp.id.toLowerCase().includes(n.toLowerCase().slice(0, 12)))) list.push([liveGp.id.replace(/\\s*\\(.*$/, \"\"), kindOf(liveGp.id)]);\n"
    "      if (!list.length) det.append(el(\"span\", \"text-[11px] text-muted-foreground\", \"Aucune manette USB détectée : branchez-la et appuyez sur un de ses boutons.\"));\n"
    "      for (const [n, k] of list) {\n"
    "        const c = el(\"span\", \"rounded-full border px-2 py-0.5 text-[11px]\");\n"
    "        c.style.cssText = \"background:color-mix(in oklab, var(--primary) 12%, transparent);border-color:color-mix(in oklab, var(--primary) 40%, transparent)\";\n"
    "        c.textContent = \"● \" + n + \" — \" + KIND[k];\n"
    "        det.append(c);\n"
    "      }\n"
    "    };\n"
    "    const render = () => {\n"
    "      if (useFam()) { makeChips(); const ta = envBox(); if (ta) state = parse(ta.value); builtFor = \"\"; }\n"
    "      const sn = skinNow();\n"
    "      ensureArt(sn ? sn.key : PANELS[shown()].art);\n"
    "      if (builtFor !== look()) { makeButtons(); if (selI >= keys().length) selI = 0; }\n"
    "      const ks = keys(), map = state.on ? curMap() : autoMap();\n"
    "      btns.forEach((b, i) => { paint(b, map[ks[i]]); b.cap.textContent = PHYS[ks[i]]; b.halo.setAttribute(\"opacity\", state.on && i === selI ? 1 : 0); });\n"
    "      s.style.opacity = state.on ? \"1\" : \".75\";\n"
    "      pal.style.display = state.on ? \"\" : \"none\";\n"
    "      reset.disabled = !state.on; reset.style.opacity = state.on ? \"1\" : \".4\";\n"
    "      on.checked = state.on; panel.value = state.panel; player.value = state.player;\n"
    "      palT.textContent = `Bouton ${PHYS[ks[selI]]} ${isPad() ? \"de la manette\" : \"du stick\"} :`;\n"
    "      for (const { c, k } of chipEls) { const act = (curMap()[ks[selI]] || \"\") === k; c.style.borderColor = act ? \"var(--primary)\" : \"\"; c.style.boxShadow = act ? \"0 0 0 1px var(--primary) inset\" : \"\"; }\n"
    "      renderDet();\n"
    "    };\n"
    "    const save = () => { const ta = envBox(); if (ta) write(ta, state); render(); };\n"
    "    on.addEventListener(\"change\", () => { state.on = on.checked; save(); });\n"
    "    player.addEventListener(\"change\", () => { state.player = +player.value; save(); });\n"
    "    panel.addEventListener(\"change\", () => { state.panel = panel.value; selI = 0; save(); });\n"
    "    reset.addEventListener(\"click\", () => { if (isPad()) state.pmap = { ...DEFAULTPAD }; else state.map = { ...(shown() === \"six\" ? DEFAULT6 : DEFAULT) }; save(); });\n"
    "\n"
    "    // détection en direct (API Gamepad) : le schéma bascule sur l'appareil branché\n"
    "    let lastKey = \"\";\n"
    "    const tick = () => {\n"
    "      if (!box.isConnected) return;\n"
    "      const gp = (navigator.getGamepads ? [...navigator.getGamepads()] : []).find((p) => p && !isDeckId(p.id)) || null;\n"
    "      const key = gp ? gp.id : \"\";\n"
    "      if (key !== lastKey) { lastKey = key; liveGp = gp; render(); }\n"
    "      liveGp = gp;\n"
    "      const ks = keys();\n"
    "      btns.forEach((b, i) => {\n"
    "        const bt = gp && gp.buttons[GP_INDEX[ks[i]]];\n"
    "        const down = !!bt && (bt.pressed || bt.value > 0.5);\n"
    "        b.face.setAttribute(\"filter\", down ? \"url(#x2stGlow)\" : \"url(#x2stShadow)\");\n"
    "        b.g.style.transform = down ? \"translateY(2px)\" : \"\";\n"
    "      });\n"
    "      if (lever) {\n"
    "        if (gp) {\n"
    "          const ax = gp.axes || [], dx = (ax[0] || 0) + (gp.buttons[15]?.pressed ? 1 : 0) - (gp.buttons[14]?.pressed ? 1 : 0), dy = (ax[1] || 0) + (gp.buttons[13]?.pressed ? 1 : 0) - (gp.buttons[12]?.pressed ? 1 : 0);\n"
    "          const m = artKind === \"pad\" ? 8 : 14;\n"
    "          lever.style.transform = `translate(${Math.max(-1, Math.min(1, dx)) * m}px, ${Math.max(-1, Math.min(1, dy)) * m}px)`;\n"
    "          live.textContent = \"Détectée en direct : \" + gp.id.replace(/\\s*\\(.*$/, \"\") + \" — appuyez sur ses boutons pour les voir s'allumer.\";\n"
    "        } else { lever.style.transform = \"\"; live.textContent = \"Appuyez sur un bouton de la manette ou du stick pour la détecter en direct.\"; }\n"
    "      }\n"
    "      requestAnimationFrame(tick);\n"
    "    };\n"
    "    window.addEventListener(\"gamepadconnected\", () => { lastKey = \"?\"; });\n"
    "    window.addEventListener(\"gamepaddisconnected\", () => { lastKey = \"?\"; });\n"
    "    requestAnimationFrame(tick);\n"
    "\n"
    "    box.append(head, s, live, pal);\n"
    "    box.x2sync = () => { const ta = envBox(); if (!ta) return; if (useFam()) { makeChips(); builtFor = \"\"; } state = parse(ta.value); render(); };\n"
    "    window.addEventListener(\"hashchange\", () => { if (box.isConnected) setTimeout(box.x2sync, 50); });\n"
    "    document.addEventListener(\"x2theme\", () => { if (box.isConnected) render(); });\n"
    "    return box;\n"
    "  };\n"
    "\n"
    "  const place = () => {\n"
    "    const title = [...document.querySelectorAll(\"div,h3,h2\")].find((e) => e.children.length === 0 && TITLE_RX.test(e.textContent.trim()));\n"
    "    const old = document.querySelector(\"[data-x2stick]\");\n"
    "    if (!title || !envBox()) { if (old) old.remove(); return; }\n"
    "    const tn = title.firstChild;\n"
    "    if (tn && tn.nodeType === 3 && tn.nodeValue !== \"Configuration Steam Deck\") tn.nodeValue = \"Configuration Steam Deck\";\n"
    "    const card = title.closest(\".surface\");\n"
    "    if (!card) return;\n"
    "    const content = card.lastElementChild;\n"
    "    let box = old;\n"
    "    if (!box || !content.contains(box)) { if (box) box.remove(); box = build(); content.append(box); box.x2sync(); }\n"
    "    else if (content.lastElementChild !== box) content.append(box);\n"
    "  };\n"
    "  let pending = false;\n"
    "  new MutationObserver(() => { if (!pending) { pending = true; requestAnimationFrame(() => { pending = false; place(); }); } })\n"
    "    .observe(document.documentElement, { childList: true, subtree: true });\n"
    "  document.addEventListener(\"input\", (e) => { if (e.target === envBox()) { const b = document.querySelector(\"[data-x2stick]\"); if (b) b.x2sync(); } }, true);\n"
    "  place();\n"
    "})();\n"
    "// Thèmes du launcher : « Arcade (d'origine) », « Sega Astro City » (caisse ivoire, bleu Sega) et\n"
    "// « Taito Egret II » (caisse noire, rouge et bleu Taito). Ligne « Thème » dans À propos > Launcher.\n"
    "// Le choix est gardé dans le localStorage du launcher (clé x2-theme) et appliqué à chaque démarrage.\n"
    "(() => {\n"
    "  if (window.__x2theme) return;\n"
    "  window.__x2theme = true;\n"
    "  const KEY = \"x2-theme\";\n"
    "  const THEMES = [\n"
    "    [\"\", \"Arcade (d'origine)\"],\n"
    "    [\"astro\", \"Sega Astro City\"],\n"
    "    [\"egret\", \"Taito Egret II\"],\n"
    "    [\"vewlix-blue\", \"Taito Vewlix (bleu)\"],\n"
    "    [\"vewlix-black\", \"Taito Vewlix (noir)\"],\n"
    "    [\"vewlix-red\", \"Taito Vewlix (rouge)\"],\n"
    "    [\"vewlix-yellow\", \"Taito Vewlix (jaune)\"],\n"
    "    [\"vewlix-grey\", \"Taito Vewlix (gris)\"],\n"
    "    [\"neogeo\", \"SNK Neo Geo MVS\"],\n"
    "    [\"sf2\", \"Capcom Street Fighter II\"],\n"
    "    [\"naomi\", \"Sega Naomi Universal\"],\n"
    "    [\"blast\", \"Sega Blast City\"],\n"
    "  ];\n"
    "  // Vewlix : interface sombre (meuble noir), couleur principale = coloris du panneau ; filets horizontaux en fond\n"
    "  const VEWUI = {\n"
    "    blue: { p: \"#1a86d6\", pf: \"#ffffff\", fg: \"#eef3fb\", bg: \"#0a1224\", card: \"#111c33\", pop: \"#16223d\", sec: \"#1a2846\", mf: \"#9aa8c4\", acc: \"#22315a\", side: \"#0c1528\", c2: \"#6fb8f2\", line: \"#130e73\" },\n"
    "    black: { p: \"#e9e9ec\", pf: \"#0a0a0a\", fg: \"#f2f2f4\", bg: \"#000000\", card: \"#0f0f10\", pop: \"#161618\", sec: \"#1a1a1c\", mf: \"#9a9aa0\", acc: \"#242427\", side: \"#060606\", c2: \"#bdbdc4\", line: \"#3a3a3e\" },\n"
    "    red: { p: \"#e0170f\", pf: \"#ffffff\", fg: \"#f8eeee\", bg: \"#120909\", card: \"#1e1112\", pop: \"#251618\", sec: \"#2b191b\", mf: \"#bfa6a6\", acc: \"#352021\", side: \"#0e0707\", c2: \"#ff7a5c\", line: \"#e0170f\" },\n"
    "    yellow: { p: \"#fbb105\", pf: \"#1a1405\", fg: \"#f8f4ea\", bg: \"#12100a\", card: \"#1d1a10\", pop: \"#242012\", sec: \"#2b2616\", mf: \"#bcb196\", acc: \"#352e19\", side: \"#0e0c07\", c2: \"#ffd35c\", line: \"#fbb105\" },\n"
    "    grey: { p: \"#c6c6cb\", pf: \"#1b1b1d\", fg: \"#f2f2f4\", bg: \"#2a2a2d\", card: \"#36363a\", pop: \"#3e3e43\", sec: \"#434348\", mf: \"#b6b6bc\", acc: \"#4d4d53\", side: \"#232326\", c2: \"#e2e2e8\", line: \"#8e8e94\" },\n"
    "  };\n"
    "  // Neo Geo MVS : meuble noir, rouge du panneau, jaune et bleu du logo ; filet rouge et blanc en haut\n"
    "  const NEOUI = { p: \"#e3141b\", pf: \"#ffffff\", fg: \"#f6f1f1\", bg: \"#070707\", card: \"#141213\", pop: \"#1b1819\", sec: \"#221d1e\", mf: \"#b3a9aa\", acc: \"#2e2425\", side: \"#000000\", c2: \"#f5c400\", line: \"#ffffff\" };\n"
    "  // Street Fighter II : granit anthracite, jaune de l'étoile du stick, rouge Capcom\n"
    "  const SF2UI = { p: \"#f2d21b\", pf: \"#111111\", fg: \"#f1f2f1\", bg: \"#151617\", card: \"#1e2021\", pop: \"#25282a\", sec: \"#2b2e30\", mf: \"#a9aeac\", acc: \"#34383a\", side: \"#0d0e0f\", c2: \"#ff4a44\", line: \"#d8141b\" };\n"
    "  // Naomi Universal : brun très sombre (haut du panneau), orange du cadre, jaune du dégradé\n"
    "  const NAOUI = { p: \"#f7931e\", pf: \"#1a0d02\", fg: \"#f7efe6\", bg: \"#110b07\", card: \"#1b130d\", pop: \"#231912\", sec: \"#2a1e15\", mf: \"#b9a796\", acc: \"#35261a\", side: \"#0b0704\", c2: \"#fcd23e\", line: \"#fcd23e\" };\n"
    "  // Blast City : nuit violette, magenta des traînées, jaune du 1PLAY ; filet magenta et orange en haut\n"
    "  const BLASTUI = { p: \"#e0357f\", pf: \"#ffffff\", fg: \"#f5eef6\", bg: \"#0a060e\", card: \"#151019\", pop: \"#1c1522\", sec: \"#231a2a\", mf: \"#b3a6bd\", acc: \"#2f2238\", side: \"#050307\", c2: \"#f5e400\", line: \"#f0873a\" };\n"
    "  const uiCss = (t, k, c) => `\n"
    "html[data-x2theme=\"${t}\"] {\n"
    "  --background: ${c.bg}; --foreground: ${c.fg};\n"
    "  --card: ${c.card}; --card-foreground: ${c.fg};\n"
    "  --popover: ${c.pop}; --popover-foreground: ${c.fg};\n"
    "  --primary: ${c.p}; --primary-foreground: ${c.pf};\n"
    "  --secondary: ${c.sec}; --secondary-foreground: ${c.fg};\n"
    "  --muted: ${c.sec}; --muted-foreground: ${c.mf};\n"
    "  --accent: ${c.acc}; --accent-foreground: ${c.fg};\n"
    "  --destructive: ${k === \"red\" ? \"#ff9a3d\" : \"#ff5a5a\"};\n"
    "  --border: rgb(255 255 255 / 0.08); --input: rgb(255 255 255 / 0.16);\n"
    "  --ring: ${c.c2};\n"
    "  --sidebar: ${c.side}; --sidebar-foreground: ${c.fg};\n"
    "  --sidebar-primary: ${c.p}; --sidebar-primary-foreground: ${c.pf};\n"
    "  --sidebar-accent: color-mix(in oklab, ${c.p} 20%, transparent); --sidebar-accent-foreground: ${c.fg};\n"
    "  --sidebar-border: rgb(255 255 255 / 0.07); --sidebar-ring: ${c.c2};\n"
    "  --x2-amber: ${c.p}; --x2-cyan: ${c.c2}; --x2-pink: ${k === \"red\" ? \"#ff9a3d\" : \"#ff5a5a\"}; --x2-lime: #5cc85c;\n"
    "}\n"
    "html[data-x2theme=\"${t}\"] body { background-image: linear-gradient(${c.p}, ${c.p}), linear-gradient(${c.line}, ${c.line}),\n"
    "  repeating-linear-gradient(transparent 0 8px, rgb(255 255 255 / 0.022) 8px 9px);\n"
    "  background-size: 100% 4px, 100% 2px, 100% 100%; background-position: 0 0, 0 6px, 0 0; background-repeat: no-repeat, no-repeat, repeat; }`;\n"
    "  const VEWCSS = Object.entries(VEWUI).map(([k, c]) => uiCss(\"vewlix-\" + k, k, c)).join(\"\") + uiCss(\"neogeo\", \"red\", NEOUI) + uiCss(\"sf2\", \"sf2\", SF2UI) + uiCss(\"naomi\", \"naomi\", NAOUI) + uiCss(\"blast\", \"blast\", BLASTUI);\n"
    "  // règles du CSS du launcher qui codent en dur ambre / cyan / rose / vert, réécrites avec les\n"
    "  // variables --x2-* (générées depuis le CSS compilé du launcher)\n"
    "  const RULES = \"html[data-x2theme] ::selection{background-color:color-mix(in oklab,var(--x2-cyan) 30%,transparent);}html[data-x2theme] .border-cyan{border-color:var(--x2-cyan);}html[data-x2theme] .bg-amber\\\\/15{background-color:color-mix(in oklab,var(--x2-amber) 15%,transparent);}html[data-x2theme] .bg-cyan{background-color:var(--x2-cyan);}html[data-x2theme] .bg-cyan\\\\/10{background-color:color-mix(in oklab,var(--x2-cyan) 10%,transparent);}html[data-x2theme] .bg-lime{background-color:var(--x2-lime);}html[data-x2theme] .bg-lime\\\\/15{background-color:color-mix(in oklab,var(--x2-lime) 15%,transparent);}html[data-x2theme] .bg-lime\\\\/60{background-color:color-mix(in oklab,var(--x2-lime) 60%,transparent);}html[data-x2theme] .arcade-grid{background-image:linear-gradient(color-mix(in oklab,var(--x2-cyan) 5%,transparent) 1px,#0000 1px),linear-gradient(90deg,color-mix(in oklab,var(--x2-cyan) 5%,transparent) 1px,#0000 1px);}html[data-x2theme] .bg-\\\\[radial-gradient\\\\(ellipse_at_top_right\\\\,rgba\\\\(255\\\\,179\\\\,71\\\\,0\\\\.08\\\\)\\\\,transparent_50\\\\%\\\\)\\\\,radial-gradient\\\\(ellipse_at_bottom_left\\\\,rgba\\\\(62\\\\,230\\\\,255\\\\,0\\\\.05\\\\)\\\\,transparent_50\\\\%\\\\)\\\\]{background-image:radial-gradient(at 100% 0,color-mix(in oklab,var(--x2-amber) 8%,transparent),#0000 50%),radial-gradient(at 0 100%,color-mix(in oklab,var(--x2-cyan) 5%,transparent),#0000 50%);}html[data-x2theme] .from-amber{--tw-gradient-from:var(--x2-amber);}html[data-x2theme] .from-amber\\\\/15{--tw-gradient-from:color-mix(in oklab,var(--x2-amber) 15%,transparent);}html[data-x2theme] .from-cyan\\\\/30{--tw-gradient-from:color-mix(in oklab,var(--x2-cyan) 30%,transparent);}html[data-x2theme] .via-cyan{--tw-gradient-via:var(--x2-cyan);}html[data-x2theme] .to-cyan\\\\/10{--tw-gradient-to:color-mix(in oklab,var(--x2-cyan) 10%,transparent);}html[data-x2theme] .to-cyan\\\\/30{--tw-gradient-to:color-mix(in oklab,var(--x2-cyan) 30%,transparent);}html[data-x2theme] .to-pink{--tw-gradient-to:var(--x2-pink);}html[data-x2theme] .text-amber{color:var(--x2-amber);}html[data-x2theme] .text-cyan{color:var(--x2-cyan);}html[data-x2theme] .text-lime{color:var(--x2-lime);}html[data-x2theme] .ring-cyan\\\\/60{--tw-ring-color:color-mix(in oklab,var(--x2-cyan) 60%,transparent);}html[data-x2theme] .\\\\[\\\\&_svg\\\\]\\\\:text-cyan svg{color:var(--x2-cyan);}\";\n"
    "  const CSS = `\n"
    "html[data-x2theme=\"astro\"] {\n"
    "  color-scheme: light;\n"
    "  --background: #e6e0d1; --foreground: #172040;\n"
    "  --card: #f6f2e7; --card-foreground: #172040;\n"
    "  --popover: #fbf8f1; --popover-foreground: #172040;\n"
    "  --primary: #1d55c9; --primary-foreground: #ffffff;\n"
    "  --secondary: #ded7c6; --secondary-foreground: #172040;\n"
    "  --muted: #ded7c6; --muted-foreground: #5d6377;\n"
    "  --accent: #d3cbb7; --accent-foreground: #172040;\n"
    "  --destructive: #d12a3b;\n"
    "  --border: rgb(23 32 64 / 0.13); --input: rgb(23 32 64 / 0.24);\n"
    "  --ring: #0b8bd6;\n"
    "  --sidebar: #d8d1bf; --sidebar-foreground: #172040;\n"
    "  --sidebar-primary: #1d55c9; --sidebar-primary-foreground: #ffffff;\n"
    "  --sidebar-accent: rgb(29 85 201 / 0.13); --sidebar-accent-foreground: #172040;\n"
    "  --sidebar-border: rgb(23 32 64 / 0.10); --sidebar-ring: #0b8bd6;\n"
    "  --x2-amber: #1d55c9; --x2-cyan: #0b8bd6; --x2-pink: #d12a3b; --x2-lime: #1f9447;\n"
    "}\n"
    "html[data-x2theme=\"egret\"] {\n"
    "  /* Taito Egret II (Mini) : panneau anthracite à damier, bande magenta, boutons bleu-violet, logo vert */\n"
    "  --background: #141416; --foreground: #f1eef4;\n"
    "  --card: #222225; --card-foreground: #f1eef4;\n"
    "  --popover: #2a2a2e; --popover-foreground: #f1eef4;\n"
    "  --primary: #d6378a; --primary-foreground: #ffffff;\n"
    "  --secondary: #2d2d32; --secondary-foreground: #f1eef4;\n"
    "  --muted: #2d2d32; --muted-foreground: #a9a5b4;\n"
    "  --accent: #35353b; --accent-foreground: #f1eef4;\n"
    "  --destructive: #ff5d5d;\n"
    "  --border: rgb(255 255 255 / 0.08); --input: rgb(255 255 255 / 0.15);\n"
    "  --ring: #7d85dc;\n"
    "  --sidebar: #18181b; --sidebar-foreground: #f1eef4;\n"
    "  --sidebar-primary: #d6378a; --sidebar-primary-foreground: #ffffff;\n"
    "  --sidebar-accent: rgb(98 106 178 / 0.22); --sidebar-accent-foreground: #f1eef4;\n"
    "  --sidebar-border: rgb(255 255 255 / 0.07); --sidebar-ring: #7d85dc;\n"
    "  --x2-amber: #e2479c; --x2-cyan: #8a92e6; --x2-pink: #ff5d5d; --x2-lime: #5cb833;\n"
    "}\n"
    "/* listes déroulantes ajoutées (x2-select) : rendu natif de WebKitGTK (thème GTK) remplacé, lisible dans tous les thèmes */\n"
    "html { color-scheme: dark; }\n"
    "html[data-x2theme=\"astro\"] { color-scheme: light; }\n"
    "select.x2-select {\n"
    "  -webkit-appearance: none; appearance: none; cursor: pointer;\n"
    "  color-scheme: inherit !important;\n"
    "  background-color: var(--secondary) !important; color: var(--foreground) !important;\n"
    "  border: 1px solid var(--input) !important; border-radius: 0.5rem;\n"
    "  padding-right: 1.9rem !important; line-height: 1.25;\n"
    "  background-image: linear-gradient(45deg, transparent 50%, var(--muted-foreground) 50%), linear-gradient(135deg, var(--muted-foreground) 50%, transparent 50%) !important;\n"
    "  background-position: calc(100% - 0.95rem) 52%, calc(100% - 0.62rem) 52%;\n"
    "  background-size: 0.33rem 0.33rem, 0.33rem 0.33rem; background-repeat: no-repeat;\n"
    "}\n"
    "select.x2-select:hover:not(:disabled) { border-color: color-mix(in oklab, var(--foreground) 30%, transparent) !important; }\n"
    "select.x2-select:focus-visible { outline: 2px solid var(--ring); outline-offset: 1px; }\n"
    "input.x2-field, button.x2-field {\n"
    "  color-scheme: inherit !important;\n"
    "  background-color: var(--secondary) !important; color: var(--foreground) !important;\n"
    "  border: 1px solid var(--input) !important;\n"
    "}\n"
    "input.x2-field::placeholder { color: var(--muted-foreground); opacity: 0.8; }\n"
    "button.x2-field:hover:not(:disabled) { background-color: var(--accent) !important; }\n"
    "select.x2-select option { background-color: var(--popover); color: var(--popover-foreground); }\n"
    "/* Egret II : bande magenta en haut (les filets roses du panneau) et damier en losanges discret */\n"
    "html[data-x2theme=\"egret\"] body { background-image: linear-gradient(#d6378a, #d6378a), repeating-conic-gradient(from 45deg, rgb(255 255 255 / 0.03) 0 25%, transparent 0 50%);\n"
    "  background-size: 100% 3px, 12px 12px; background-repeat: no-repeat, repeat; }\n"
    "/* Astro City : bande bleue Sega en haut ; voiles blancs (survol, fonds légers) passés en bleu nuit */\n"
    "html[data-x2theme=\"astro\"] body { background-image: linear-gradient(90deg, #1d55c9, #0b8bd6); background-size: 100% 3px; background-repeat: no-repeat; }\n"
    "html[data-x2theme=\"astro\"] .bg-white\\\\/5, html[data-x2theme=\"astro\"] .hover\\\\:bg-white\\\\/5:hover { background-color: rgb(23 32 64 / 0.06); }\n"
    "html[data-x2theme=\"astro\"] .bg-white\\\\/\\\\[0\\\\.03\\\\], html[data-x2theme=\"astro\"] .hover\\\\:bg-white\\\\/\\\\[0\\\\.03\\\\]:hover { background-color: rgb(23 32 64 / 0.04); }\n"
    "html[data-x2theme=\"astro\"] .bg-white\\\\/\\\\[0\\\\.06\\\\] { background-color: rgb(23 32 64 / 0.07); }\n"
    "html[data-x2theme=\"astro\"] .bg-white\\\\/\\\\[0\\\\.1\\\\], html[data-x2theme=\"astro\"] .hover\\\\:bg-white\\\\/\\\\[0\\\\.1\\\\]:hover,\n"
    "html[data-x2theme=\"astro\"] .aria-expanded\\\\:bg-white\\\\/\\\\[0\\\\.1\\\\][aria-expanded=true] { background-color: rgb(23 32 64 / 0.11); }\n"
    "html[data-x2theme=\"astro\"] [data-pad] [data-brandbar] :focus { background-color: rgb(23 32 64 / 0.10); }\n"
    "/* cartes de jeu : texte posé sur la jaquette assombrie, on y garde des couleurs sombres */\n"
    "html[data-x2theme=\"astro\"] [data-card] { --foreground: #f3f0e6; --secondary: #1c2440; --secondary-foreground: #f3f0e6; --muted-foreground: #c9c4b4; --accent: #26304f; --accent-foreground: #f3f0e6; --border: rgb(255 255 255 / 0.10); --input: rgb(255 255 255 / 0.16); }\n"
    "html[data-x2theme=\"astro\"] .surface { background-color: color-mix(in oklab, var(--card) 88%, transparent); }\n"
    "html[data-x2theme=\"astro\"] ::-webkit-scrollbar-thumb { background-color: rgb(23 32 64 / 0.25); }\n"
    "`;\n"
    "  const apply = (id) => {\n"
    "    const root = document.documentElement;\n"
    "    if (id) root.dataset.x2theme = id; else delete root.dataset.x2theme;\n"
    "    document.dispatchEvent(new Event(\"x2theme\")); // schéma du stick : panneau du thème\n"
    "    let st = document.getElementById(\"x2-theme-css\");\n"
    "    if (!st) { st = document.createElement(\"style\"); st.id = \"x2-theme-css\"; st.textContent = CSS + VEWCSS + RULES; (document.head || root).append(st); }\n"
    "  };\n"
    "  const load = () => { try { const v = localStorage.getItem(KEY) || \"\"; return THEMES.some(([k]) => k === v) ? v : \"\"; } catch (e) { return \"\"; } };\n"
    "  apply(load());\n"
    "  const el = (tag, cls, txt) => { const e = document.createElement(tag); if (cls) e.className = cls; if (txt) e.textContent = txt; return e; };\n"
    "  // ligne « Thème » sous « Langue », dans la section Launcher de la page À propos\n"
    "  const place = () => {\n"
    "    if (document.querySelector(\"[data-x2themerow]\")) return;\n"
    "    const lab = [...document.querySelectorAll(\"div.text-sm.font-medium\")].find((e) => /^(langue|language)$/i.test(e.textContent.trim()));\n"
    "    const langRow = lab && lab.closest(\".sm\\\\:justify-between\");\n"
    "    if (!langRow) return;\n"
    "    const row = el(\"div\", \"flex flex-col items-stretch gap-3 px-5 py-3.5 sm:flex-row sm:items-center sm:justify-between sm:gap-6\");\n"
    "    row.dataset.x2themerow = \"1\";\n"
    "    const txt = el(\"div\", \"min-w-0\");\n"
    "    txt.append(el(\"div\", \"text-sm font-medium\", \"Thème\"),\n"
    "      el(\"div\", \"mt-0.5 text-xs leading-relaxed text-muted-foreground\", \"Couleurs du launcher, d'après les bornes d'arcade.\"));\n"
    "    const ctl = el(\"div\", \"flex min-w-0 shrink-0 flex-wrap items-center gap-2\");\n"
    "    const sel = el(\"select\", \"x2-select rounded-lg px-3 py-2 text-sm\");\n"
    "    sel.style.cssText = \"min-width:14rem;height:2.25rem\";\n"
    "    for (const [k, t] of THEMES) { const o = el(\"option\", \"\", t); o.value = k; sel.append(o); }\n"
    "    sel.value = load();\n"
    "    sel.addEventListener(\"change\", () => { try { localStorage.setItem(KEY, sel.value); } catch (e) {} apply(sel.value); });\n"
    "    ctl.append(sel);\n"
    "    row.append(txt, ctl);\n"
    "    langRow.after(row);\n"
    "  };\n"
    "  let pending = false;\n"
    "  new MutationObserver(() => {\n"
    "    if (!document.getElementById(\"x2-theme-css\") && document.head) apply(load()); // <head> remplacé\n"
    "    if (!pending) { pending = true; requestAnimationFrame(() => { pending = false; place(); }); }\n"
    "  }).observe(document.documentElement, { childList: true, subtree: true });\n"
    "  place();\n"
    "})();\n";
/* UI-JS-END */
/* Manettes USB branchées au démarrage du launcher, pour la page du jeu : window.__x2pads =
 * [{name, vid, pid, kind}] (kind : "stick8", "stick6" ou "pad"), lu dans /proc/bus/input/devices. */
/* un fichier à côté de cette bibliothèque, encodé en base64 (NULL s'il manque) ; *len = longueur */
static char *ui_b64_file(const char *base, size_t *len) {
    Dl_info di;
    char path[1024];
    if (!dladdr((void *)ui_b64_file, &di) || !di.dli_fname) return NULL;
    snprintf(path, sizeof path, "%s", di.dli_fname);
    char *sl = strrchr(path, '/');
    if (!sl) return NULL;
    snprintf(sl + 1, sizeof path - (size_t)(sl + 1 - path), "%s", base);
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 4 << 20) { fclose(f); return NULL; }
    unsigned char *raw = malloc((size_t)sz);
    char *out = malloc(((size_t)sz + 2) / 3 * 4 + 1);
    if (!raw || !out || fread(raw, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); free(raw); free(out); return NULL; }
    fclose(f);
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (long i = 0; i < sz; i += 3) {
        unsigned v = (unsigned)raw[i] << 16 | (i + 1 < sz ? (unsigned)raw[i + 1] << 8 : 0) | (i + 2 < sz ? raw[i + 2] : 0);
        out[o++] = T[v >> 18 & 63]; out[o++] = T[v >> 12 & 63];
        out[o++] = i + 1 < sz ? T[v >> 6 & 63] : '=';
        out[o++] = i + 2 < sz ? T[v & 63] : '=';
    }
    out[o] = 0;
    free(raw);
    *len = o;
    return out;
}
static char *ui_with_pads(void) {
    FILE *f = fopen("/proc/bus/input/devices", "r");
    /* panneaux dessinés du schéma de stick (8 et 6 boutons) des thèmes Astro City et Egret II */
    static const struct { const char *file, *var, *mime; } art[] = {
        {"x2-astro-panel.png", "__x2astro", "png"}, {"x2-astro-panel6.png", "__x2astro6", "png"},
        {"x2-egret-panel.webp", "__x2egret", "webp"}, {"x2-egret-panel6.webp", "__x2egret6", "webp"},
        {"x2-ranks.png", "__x2ranks", "png"},
    };
    enum { NART = sizeof art / sizeof art[0] };
    char *a[NART];
    size_t al = 0;
    for (int i = 0; i < NART; i++) { size_t l = 0; a[i] = ui_b64_file(art[i].file, &l); al += l + 64; }
    size_t cap = sizeof ui_js + 16384 + al, n = 0;
    char *out = malloc(cap);
    if (!out) { if (f) fclose(f); for (int i = 0; i < NART; i++) free(a[i]); return NULL; }
    n += (size_t)snprintf(out, cap, "window.__x2pads = [");
    char line[512], name[256] = "";
    unsigned vid = 0, pid = 0;
    int first = 1;
    while (f && fgets(line, sizeof line, f)) {
        if (!strncmp(line, "I:", 2)) { char *v = strstr(line, "Vendor="), *q = strstr(line, "Product="); vid = v ? (unsigned)strtoul(v + 7, NULL, 16) : 0; pid = q ? (unsigned)strtoul(q + 8, NULL, 16) : 0; }
        else if (!strncmp(line, "N: Name=\"", 9)) { snprintf(name, sizeof name, "%s", line + 9); char *e = strrchr(name, '"'); if (e) *e = 0; }
        else if (!strncmp(line, "H:", 2) && strstr(line, " js") && vid != 0x28de && n + 600 < cap) {
            const char *kind = !st_stick_name(name) ? "pad" : (vid == 0x10c4 && pid == 0x82c0) ? "stick6" : "stick8";
            n += (size_t)snprintf(out + n, cap - n, "%s{name:\"", first ? "" : ",");
            for (const char *c = name; *c && n + 8 < cap; c++) if (*c != '"' && *c != '\\' && (unsigned char)*c >= 0x20) out[n++] = *c;
            n += (size_t)snprintf(out + n, cap - n, "\",vid:0x%04x,pid:0x%04x,kind:\"%s\"}", vid, pid, kind);
            first = 0;
        }
    }
    if (f) fclose(f);
    n += (size_t)snprintf(out + n, cap - n, "];\n");
    /* adresses IPv4 locales (hors boucle locale), pour la ligne « Mon IP » du jeu en ligne */
    n += (size_t)snprintf(out + n, cap - n, "window.__x2ips = [");
    struct ifaddrs *ifs = NULL;
    if (!getifaddrs(&ifs)) {
        int nip = 0;
        for (struct ifaddrs *i = ifs; i && n + 64 < cap; i = i->ifa_next) {
            if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_UP)) continue;
            char a[INET_ADDRSTRLEN];
            if (!inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_addr)->sin_addr, a, sizeof a)) continue;
            n += (size_t)snprintf(out + n, cap - n, "%s\"%s\"", nip++ ? "," : "", a);
        }
        freeifaddrs(ifs);
    }
    n += (size_t)snprintf(out + n, cap - n, "];\n");
    /* rangs du jeu en ligne (x2-rank.txt : id rang points victoires défaites) */
    n += (size_t)snprintf(out + n, cap - n, "window.__x2rank = {");
    {
        char path[1024], line[256], id[64];
        rk_file(path, sizeof path, "x2-rank.txt");
        FILE *rf = fopen(path, "r");
        int nr = 0;
        while (rf && fgets(line, sizeof line, rf) && n + 160 < cap) {
            int r, p, w, l;
            if (sscanf(line, "%63s %d %d %d %d", id, &r, &p, &w, &l) != 5 || strpbrk(id, "\"'<>")) continue;
            n += (size_t)snprintf(out + n, cap - n, "%s\"%s\":[%d,%d,%d,%d]", nr++ ? "," : "", id, r, p, w, l);
        }
        if (rf) fclose(rf);
    }
    n += (size_t)snprintf(out + n, cap - n, "};\n");
    for (int i = 0; i < NART; i++) {
        if (a[i]) n += (size_t)snprintf(out + n, cap - n, "window.%s = \"data:image/%s;base64,%s\";\n", art[i].var, art[i].mime, a[i]);
        free(a[i]);
    }
    if (n + sizeof ui_js >= cap) { free(out); return NULL; }
    memcpy(out + n, ui_js, sizeof ui_js);
    return out;
}
void webkit_user_content_manager_add_script(void *mgr, void *script) {
    static void (*real)(void *, void *);
    static void *seen[8];
    if (!real) real = (void (*)(void *, void *))dlsym(RTLD_NEXT, "webkit_user_content_manager_add_script");
    if (!real) return;
    int known = 0, free_slot = -1;
    for (int i = 0; i < 8; i++) {
        if (seen[i] == mgr) known = 1;
        if (!seen[i] && free_slot < 0) free_slot = i;
    }
    if (!known && free_slot >= 0 && !getenv("X2FIX_NOUI")) {
        seen[free_slot] = mgr;
        void *(*mk)(const char *, int, int, const char *const *, const char *const *) =
            (void *(*)(const char *, int, int, const char *const *, const char *const *))dlsym(RTLD_DEFAULT, "webkit_user_script_new");
        if (mk) {
            char *js = ui_with_pads();
            void *mine = mk(js ? js : ui_js, 1 /* cadre principal */, 1 /* fin du document */, NULL, NULL);
            free(js);
            if (mine) real(mgr, mine);
        }
    }
    real(mgr, script);
}

/* (11) Correspondances SDL de sticks arcade que la base de SDL décrit mal (ajoutées à
 * SDL_GAMECONTROLLERCONFIG avant l'initialisation de SDL). SEGA VIRTUA STICK High Grade
 * (10c4:82c0, 6 boutons) : haut 3 2 4, bas 0 1 5, Start 9, Select 8, centre 12 (relevé sur le stick
 * de l'utilisateur) → X Y RB / A B RT, comme le schéma « 6 boutons » du launcher. */
static void stick_mappings(void) {
    static const char *const maps[] = {
        "03002d4cc4100000c082000011010000,SEGA VIRTUA STICK High Grade,x:b3,y:b2,rightshoulder:b4,a:b0,b:b1,"
        "righttrigger:b5,start:b9,back:b8,guide:b12,dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,leftx:a0,lefty:a1,platform:Linux,",
    };
    if (!getenv("SDL_GAMECONTROLLERCONFIG_FILE")) { /* base de sticks livrée à côté de cette bibliothèque */
        Dl_info di;
        if (dladdr((void *)stick_mappings, &di) && di.dli_fname) {
            char path[4096];
            snprintf(path, sizeof path, "%s", di.dli_fname);
            char *slash = strrchr(path, '/');
            if (slash) {
                snprintf(slash + 1, sizeof path - (size_t)(slash + 1 - path), "x2-pads.txt");
                if (access(path, R_OK) == 0) setenv("SDL_GAMECONTROLLERCONFIG_FILE", path, 1);
            }
        }
    }
    const char *old = getenv("SDL_GAMECONTROLLERCONFIG");
    size_t n = old ? strlen(old) + 1 : 0;
    for (size_t i = 0; i < sizeof maps / sizeof *maps; i++) n += strlen(maps[i]) + 1;
    char *v = malloc(n + 1);
    if (!v) return;
    v[0] = 0;
    for (size_t i = 0; i < sizeof maps / sizeof *maps; i++) strcat(strcat(v, maps[i]), "\n");
    if (old) strcat(v, old);
    setenv("SDL_GAMECONTROLLERCONFIG", v, 1);
    free(v);
}

__attribute__((constructor)) static void start(void) {
    if (!is_player() || !&x2_mem) return;
    if (!getenv("X2FIX_NOSTICKMAP")) stick_mappings();
    if (getenv("X2FIX_ROUND")) dl_iterate_phdr(find_tables, NULL); /* ancien essai, désactivé : voir mix() */
    if (!getenv("X2FIX_NOMIX") && !hook_mixer()) fprintf(stderr, "[x2-fix] mixeur non remplacé\n");
    hook_start();
    hook_scanlines();
    hook_detclock();
    hook_memwatch();
    hook_netplay();
    hook_stick();
    fix_kof2002();
    if (sl_force > 0 || net_on || vid_int) overlay_install();
    signal(SIGPIPE, SIG_IGN);
    for (int i = 0; i < 2; i++) {
        int fd = i ? STDERR_FILENO : STDOUT_FILENO, p[2];
        int real = dup(fd);
        if (real < 0 || pipe2(p, O_CLOEXEC) < 0) continue;
        dup2(p[1], fd);
        close(p[1]);
        pipes[i] = (Pipe){p[0], real};
        if (pthread_create(&threads[i], NULL, filter, &pipes[i]) == 0) active |= 1 << i;
    }
}

__attribute__((destructor)) static void stop(void) {
    np_bye();
    if (rp_out) fclose(rp_out), rp_out = NULL;
    if (!active) return;
    fflush(stdout);
    fflush(stderr);
    for (int i = 0; i < 2; i++) {
        if (!(active & 1 << i)) continue;
        int fd = i ? STDERR_FILENO : STDOUT_FILENO;
        dup2(pipes[i].out, fd); /* ferme notre extrémité d'écriture : le fil voit la fin */
        pthread_join(threads[i], NULL);
    }
}
