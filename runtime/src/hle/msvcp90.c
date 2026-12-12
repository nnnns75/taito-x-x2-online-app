/* MSVCP90.dll: the parts of the Visual C++ 2008 standard library that Chaos Code imports.
 *
 * The game's own (inlined) template code reads these objects' fields directly, so the objects
 * keep the VC9 release layouts (checked against the game's code):
 *   basic_string (28 bytes): +0 allocator, +4 _Bx (16-byte inline buffer, or the heap pointer
 *     once _Myres >= 16 / sizeof(char)), +0x14 _Mysize, +0x18 _Myres; iterators are 8 bytes
 *     { container, pointer }; memory comes from the CRT heap (operator new / delete).
 *   ios_base / basic_ios: +0 vtable, +8 _Mystate, +0x0c _Except, +0x10 _Fmtfl, +0x14 _Prec,
 *     +0x18 _Wide, +0x24 _Ploc, +0x28 _Mystrbuf, +0x2c _Tiestr, +0x30 _Fillch (0x34 bytes).
 *   istream / ostream: +0 vbptr (vbtable[1] = offset of the basic_ios virtual base), istream
 *     +4 _Chcount. basic_stringstream: istream +0, ostream +8, stringbuf +0x0c, ios +0x54;
 *     basic_ifstream: istream +0, filebuf +8 (_Myfile at +0x54), ios +0x58.
 * The stream buffers' contents live on the host, keyed by the streambuf's guest address. */
#include <math.h>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../com.h"
#include "../core.h"

static u32 crt_alloc(u32 n) { return x2_heap_alloc(x2_process_heap(), n ? n : 1, false); }
static void crt_free(u32 p) {
    if (p) x2_heap_free(x2_process_heap(), p);
}

/* ---- basic_string<char> (cs 1) and basic_string<wchar_t> (cs 2) ------------------------- */
static u32 s_small(int cs) { return cs == 1 ? 15 : 7; }
static bool s_heap(u32 s, int cs) { return RD32(s + 0x18) > s_small(cs); }
static u32 s_ptr(u32 s, int cs) { return s_heap(s, cs) ? RD32(s + 4) : s + 4; }
static u32 s_len(u32 s) { return RD32(s + 0x14); }
static void s_term(u32 s, int cs, u32 n) {
    WR32(s + 0x14, n);
    if (cs == 1) WR8(s_ptr(s, cs) + n, 0);
    else WR16(s_ptr(s, cs) + 2 * n, 0);
}
static void s_init(u32 s, int cs) {
    WR32(s + 0x18, s_small(cs));
    s_term(s, cs, 0);
}
static void s_free(u32 s, int cs) {
    if (s_heap(s, cs)) crt_free(RD32(s + 4));
    s_init(s, cs);
}
/* room for n characters, keeping the first `keep` */
static void s_reserve(u32 s, int cs, u32 n, u32 keep) {
    u32 res = RD32(s + 0x18);
    if (n <= res) return;
    u32 cap = n | s_small(cs);
    if (cap < res + res / 2) cap = res + res / 2;
    u32 p = crt_alloc((cap + 1) * (u32)cs);
    if (keep) memcpy(X2P(p), X2P(s_ptr(s, cs)), keep * (u32)cs);
    if (s_heap(s, cs)) crt_free(RD32(s + 4));
    WR32(s + 4, p);
    WR32(s + 0x18, cap);
}
/* contents = host characters (may alias the string itself) */
static void s_set(u32 s, int cs, const void *src, u32 n) {
    void *tmp = malloc((size_t)n * cs + 2);
    memcpy(tmp, src, (size_t)n * cs);
    s_reserve(s, cs, n, 0);
    memcpy(X2P(s_ptr(s, cs)), tmp, (size_t)n * cs);
    free(tmp);
    s_term(s, cs, n);
}
static void s_append(u32 s, int cs, const void *src, u32 n) {
    u32 len = s_len(s);
    void *tmp = malloc((size_t)n * cs + 2);
    memcpy(tmp, src, (size_t)n * cs);
    s_reserve(s, cs, len + n, len);
    memcpy(X2P(s_ptr(s, cs) + len * (u32)cs), tmp, (size_t)n * cs);
    free(tmp);
    s_term(s, cs, len + n);
}
static u32 c_len(u32 p, int cs) {
    u32 n = 0;
    if (cs == 1) while (RD8(p + n)) n++;
    else while (RD16(p + 2 * n)) n++;
    return n;
}
static int cmp_chars(const void *a, u32 na, const void *b, u32 nb, int cs) {
    u32 n = na < nb ? na : nb;
    for (u32 i = 0; i < n; i++) {
        u32 x = cs == 1 ? ((const u8 *)a)[i] : ((const u16 *)a)[i];
        u32 y = cs == 1 ? ((const u8 *)b)[i] : ((const u16 *)b)[i];
        if (x != y) return x < y ? -1 : 1;
    }
    return na < nb ? -1 : na > nb ? 1 : 0;
}
static int s_cmp(u32 a, u32 b, int cs) { return cmp_chars(X2P(s_ptr(a, cs)), s_len(a), X2P(s_ptr(b, cs)), s_len(b), cs); }
static int s_cmp_c(u32 a, u32 p, int cs) { return cmp_chars(X2P(s_ptr(a, cs)), s_len(a), X2P(p), c_len(p, cs), cs); }

#define STR_FNS(SUF, CS)                                                                                          \
    static void ctor0##SUF(X2Cpu *c) { s_init(c->ecx, CS); RET(c->ecx); }                                          \
    static void ctor_c##SUF(X2Cpu *c) { s_init(c->ecx, CS); s_set(c->ecx, CS, X2P(ARG(0)), c_len(ARG(0), CS)); RET(c->ecx); } \
    static void ctor_s##SUF(X2Cpu *c) { s_init(c->ecx, CS); s_set(c->ecx, CS, X2P(s_ptr(ARG(0), CS)), s_len(ARG(0))); RET(c->ecx); } \
    static void dtor##SUF(X2Cpu *c) { s_free(c->ecx, CS); }                                                        \
    static void assign_c##SUF(X2Cpu *c) { s_set(c->ecx, CS, X2P(ARG(0)), c_len(ARG(0), CS)); RET(c->ecx); }       \
    static void assign_s##SUF(X2Cpu *c) {                                                                          \
        if (ARG(0) != c->ecx) s_set(c->ecx, CS, X2P(s_ptr(ARG(0), CS)), s_len(ARG(0)));                            \
        RET(c->ecx);                                                                                               \
    }                                                                                                              \
    static void index##SUF(X2Cpu *c) { RET(s_ptr(c->ecx, CS) + ARG(0) * CS); }                                     \
    static void swap##SUF(X2Cpu *c) {                                                                              \
        u8 t[24];                                                                                                  \
        memcpy(t, X2P(c->ecx + 4), 24);                                                                            \
        memmove(X2P(c->ecx + 4), X2P(ARG(0) + 4), 24);                                                             \
        memcpy(X2P(ARG(0) + 4), t, 24);                                                                            \
    }                                                                                                              \
    static void reserve##SUF(X2Cpu *c) { s_reserve(c->ecx, CS, ARG(0), s_len(c->ecx)); }                          \
    static void append_n##SUF(X2Cpu *c) {                                                                          \
        u32 n = ARG(0), ch = ARG(1);                                                                               \
        u16 *b = malloc((size_t)n * 2 + 2);                                                                        \
        for (u32 i = 0; i < n; i++) if (CS == 1) ((u8 *)b)[i] = (u8)ch; else b[i] = (u16)ch;                    \
        s_append(c->ecx, CS, b, n);                                                                                \
        free(b);                                                                                                   \
        RET(c->ecx);                                                                                               \
    }                                                                                                              \
    static void tidy##SUF(X2Cpu *c) { /* _Tidy(built, newsize) */                                                  \
        u32 s = c->ecx, n = ARG(1);                                                                                \
        if ((ARG(0) & 0xff) && s_heap(s, CS)) {                                                                    \
            u32 p = RD32(s + 4);                                                                                   \
            if (n) memcpy(X2P(s + 4), X2P(p), n * CS);                                                             \
            crt_free(p);                                                                                           \
        }                                                                                                          \
        WR32(s + 0x18, s_small(CS));                                                                               \
        s_term(s, CS, n);                                                                                          \
    }                                                                                                              \
    static void begin##SUF(X2Cpu *c) { WR32(ARG(0), c->ecx); WR32(ARG(0) + 4, s_ptr(c->ecx, CS)); RET(ARG(0)); } \
    static void end##SUF(X2Cpu *c) {                                                                               \
        WR32(ARG(0), c->ecx);                                                                                      \
        WR32(ARG(0) + 4, s_ptr(c->ecx, CS) + s_len(c->ecx) * CS);                                                  \
        RET(ARG(0));                                                                                               \
    }                                                                                                              \
    /* replace(first, last, const basic_string &): iterators are { container, pointer } */                         \
    static void replace##SUF(X2Cpu *c) {                                                                           \
        u32 s = c->ecx, base = s_ptr(s, CS), len = s_len(s);                                                       \
        u32 a = (ARG(1) - base) / CS, b = (ARG(3) - base) / CS, src = ARG(4);                                      \
        if (a > len) a = len;                                                                                      \
        if (b > len) b = len;                                                                                      \
        if (b < a) b = a;                                                                                          \
        u32 n = s_len(src), total = len - (b - a) + n;                                                             \
        u8 *t = malloc((size_t)total * CS + 2);                                                                    \
        memcpy(t, X2P(base), (size_t)a * CS);                                                                      \
        memcpy(t + a * CS, X2P(s_ptr(src, CS)), (size_t)n * CS);                                                   \
        memcpy(t + (a + n) * CS, X2P(base + b * CS), (size_t)(len - b) * CS);                                      \
        s_set(s, CS, t, total);                                                                                    \
        free(t);                                                                                                   \
        RET(s);                                                                                                    \
    }                                                                                                              \
    static void eq_ss##SUF(X2Cpu *c) { RET(s_cmp(ARG(0), ARG(1), CS) == 0); }                                      \
    static void lt_ss##SUF(X2Cpu *c) { RET(s_cmp(ARG(0), ARG(1), CS) < 0); }                                       \
    static void plus_sc##SUF(X2Cpu *c) { /* (ret, const string &, const char *) */                                 \
        u32 r = ARG(0);                                                                                            \
        s_init(r, CS);                                                                                             \
        s_set(r, CS, X2P(s_ptr(ARG(1), CS)), s_len(ARG(1)));                                                       \
        s_append(r, CS, X2P(ARG(2)), c_len(ARG(2), CS));                                                           \
        RET(r);                                                                                                    \
    }
STR_FNS(_a, 1)
STR_FNS(_w, 2)

static void ctor_cn_a(X2Cpu *c) { s_init(c->ecx, 1); s_set(c->ecx, 1, X2P(ARG(0)), ARG(1)); RET(c->ecx); }
static void ctor_nch_w(X2Cpu *c) { /* (count, wchar_t) */
    s_init(c->ecx, 2);
    RET(c->ecx);
    u32 n = ARG(0), ch = ARG(1);
    s_reserve(c->ecx, 2, n, 0);
    for (u32 i = 0; i < n; i++) WR16(s_ptr(c->ecx, 2) + 2 * i, (u16)ch);
    s_term(c->ecx, 2, n);
}
static void ne_sc(X2Cpu *c) { RET(s_cmp_c(ARG(0), ARG(1), 1) != 0); }
static void eq_sc(X2Cpu *c) { RET(s_cmp_c(ARG(0), ARG(1), 1) == 0); }
static void ge_sc(X2Cpu *c) { RET(s_cmp_c(ARG(0), ARG(1), 1) >= 0); }
static void le_ss(X2Cpu *c) { RET(s_cmp(ARG(0), ARG(1), 1) <= 0); }
static void gt_ss(X2Cpu *c) { RET(s_cmp(ARG(0), ARG(1), 1) > 0); }
static void plus_ss(X2Cpu *c) {
    u32 r = ARG(0);
    s_init(r, 1);
    s_set(r, 1, X2P(s_ptr(ARG(1), 1)), s_len(ARG(1)));
    s_append(r, 1, X2P(s_ptr(ARG(2), 1)), s_len(ARG(2)));
    RET(r);
}
static void compare_c(X2Cpu *c) { RET((u32)s_cmp_c(c->ecx, ARG(0), 1)); }
static void substr(X2Cpu *c) { /* (ret, pos, count) */
    u32 s = c->ecx, r = ARG(0), pos = ARG(1), n = ARG(2), len = s_len(s);
    if (pos > len) pos = len;
    if (n > len - pos) n = len - pos;
    s_init(r, 1);
    s_set(r, 1, X2P(s_ptr(s, 1) + pos), n);
    RET(r);
}
static void find_first_of_ch(X2Cpu *c) { /* (char, pos) */
    u32 s = c->ecx, len = s_len(s);
    const u8 *p = X2P(s_ptr(s, 1));
    for (u32 i = ARG(1); i < len; i++)
        if (p[i] == (u8)ARG(0)) { RET(i); return; }
    RET(0xFFFFFFFFu);
}
static void find_c(X2Cpu *c) { /* (const char *, pos) */
    u32 s = c->ecx, len = s_len(s), pos = ARG(1), n = c_len(ARG(0), 1);
    const u8 *p = X2P(s_ptr(s, 1)), *q = X2P(ARG(0));
    if (pos <= len && n <= len)
        for (u32 i = pos; i + n <= len; i++)
            if (!memcmp(p + i, q, n)) { RET(i); return; }
    RET(0xFFFFFFFFu);
}
static void find_last_of_c(X2Cpu *c) { /* (const char *, pos) */
    u32 s = c->ecx, len = s_len(s), n = c_len(ARG(0), 1);
    const u8 *p = X2P(s_ptr(s, 1)), *q = X2P(ARG(0));
    if (len && n) {
        u32 i = ARG(1) < len ? ARG(1) : len - 1;
        for (;; i--) {
            if (memchr(q, p[i], n)) { RET(i); return; }
            if (!i) break;
        }
    }
    RET(0xFFFFFFFFu);
}
static void d_npos(X2Cpu *c) { /* data: static const size_t npos */
    u32 v = x2_galloc(4);
    WR32(v, 0xFFFFFFFFu);
    c->eax = v;
}
static void alloc_allocate(X2Cpu *c) { RET(crt_alloc(ARG(0))); }
static void alloc_deallocate(X2Cpu *c) { crt_free(ARG(0)); }
static void ret0(X2Cpu *c) { RET(0); }
static void nop(X2Cpu *c) { (void)c; }

/* ---- streams ----------------------------------------------------------------------------- */
typedef struct Strm {
    u32 sb;  /* guest streambuf */
    int cs;
    u8 *buf;
    size_t len, cap, rpos, wpos; /* in characters */
    struct Strm *next;
} Strm;
static Strm *strms;
static pthread_mutex_t strm_lock = PTHREAD_MUTEX_INITIALIZER;
static u32 vt_ios, vt_sb, vbt[3]; /* vbtables: istream of a stringstream, its ostream, ifstream */

static Strm *strm_get(u32 sb) {
    for (Strm *s = strms; s; s = s->next)
        if (s->sb == sb) return s;
    return NULL;
}
static Strm *strm_new(u32 sb, int cs) {
    pthread_mutex_lock(&strm_lock);
    Strm *s = strm_get(sb);
    if (!s) {
        s = calloc(1, sizeof *s);
        s->next = strms;
        strms = s;
    }
    free(s->buf);
    memset(s, 0, offsetof(Strm, next));
    s->sb = sb;
    s->cs = cs;
    pthread_mutex_unlock(&strm_lock);
    return s;
}
static void strm_del(u32 sb) {
    pthread_mutex_lock(&strm_lock);
    for (Strm **p = &strms; *p; p = &(*p)->next)
        if ((*p)->sb == sb) {
            Strm *s = *p;
            *p = s->next;
            free(s->buf);
            free(s);
            break;
        }
    pthread_mutex_unlock(&strm_lock);
}
static void strm_write(Strm *s, const void *src, size_t n) {
    if (!s || !n) return;
    if (s->wpos + n > s->cap) {
        s->cap = (s->wpos + n) * 2 + 64;
        s->buf = realloc(s->buf, s->cap * s->cs);
    }
    memcpy(s->buf + s->wpos * s->cs, src, n * s->cs);
    s->wpos += n;
    if (s->wpos > s->len) s->len = s->wpos;
}

static void unexpected_virtual(X2Cpu *c) { x2_fatal("msvcp90: unexpected virtual call on a stream object (this %08x)", c->ecx); }
static void vtables(void) {
    if (vt_ios) return;
    u32 t = x2_thunk_new("msvcp90 stream virtual", unexpected_virtual, 0);
    vt_ios = x2_galloc(4 * 16);
    vt_sb = x2_galloc(4 * 24);
    for (u32 i = 0; i < 16; i++) WR32(vt_ios + 4 * i, t);
    for (u32 i = 0; i < 24; i++) WR32(vt_sb + 4 * i, t);
    const u32 off[3] = {0x54, 0x4c, 0x58};
    for (int i = 0; i < 3; i++) {
        vbt[i] = x2_galloc(8);
        WR32(vbt[i], 0);
        WR32(vbt[i] + 4, off[i]);
    }
}
static void ios_init(u32 ios, u32 sb, int cs) {
    memset(X2P(ios), 0, 0x34);
    static u32 loc;
    if (!loc) loc = x2_galloc(16);
    WR32(ios, vt_ios);
    WR32(ios + 0x10, 0x201); /* skipws | dec */
    WR32(ios + 0x14, 6);
    WR32(ios + 0x24, loc);
    WR32(ios + 0x28, sb);
    if (cs == 1) WR8(ios + 0x30, ' ');
    else WR16(ios + 0x30, ' ');
}
/* the basic_ios of an istream / ostream subobject, and its buffer */
static u32 ios_of(u32 o) { return o + RD32(RD32(o) + 4); }
static Strm *strm_of(u32 o) { return strm_get(RD32(ios_of(o) + 0x28)); }

static void sstream_ctor(X2Cpu *c, int cs) { /* (mode[, most-derived flag]) */
    vtables();
    u32 o = c->ecx;
    memset(X2P(o), 0, 0x54);
    WR32(o, vbt[0]);
    WR32(o + 8, vbt[1]);
    WR32(o + 0xc, vt_sb);
    ios_init(o + 0x54, o + 0xc, cs);
    strm_new(o + 0xc, cs);
    RET(o);
}
static void sstream_ctor_a(X2Cpu *c) { sstream_ctor(c, 1); }
static void sstream_ctor_w(X2Cpu *c) { sstream_ctor(c, 2); }
static void sstream_dtor(X2Cpu *c) { strm_del(c->ecx + 0xc); }
static void sstream_str_get(X2Cpu *c, int cs) { /* (ret) const */
    Strm *s = strm_get(c->ecx + 0xc);
    u32 r = ARG(0);
    s_init(r, cs);
    if (s) s_set(r, cs, s->buf, (u32)s->len);
    RET(r);
}
static void sstream_str_a(X2Cpu *c) { sstream_str_get(c, 1); }
static void sstream_str_w(X2Cpu *c) { sstream_str_get(c, 2); }
static void sstream_str_set(X2Cpu *c) { /* (const string &) */
    Strm *s = strm_new(c->ecx + 0xc, 1);
    strm_write(s, X2P(s_ptr(ARG(0), 1)), s_len(ARG(0)));
    s->wpos = 0;
}
static void ifstream_ctor(X2Cpu *c) { /* (name, mode, prot[, most-derived flag]) */
    vtables();
    u32 o = c->ecx, mode = ARG(1);
    memset(X2P(o), 0, 0x58);
    WR32(o, vbt[2]);
    WR32(o + 8, vt_sb);
    ios_init(o + 0x58, o + 8, 1);
    Strm *s = strm_new(o + 8, 1);
    char hp[1024];
    x2_host_path(GSTR(ARG(0)), hp, sizeof hp);
    FILE *f = fopen(hp, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        s->buf = malloc((size_t)n + 1);
        s->len = s->cap = fread(s->buf, 1, (size_t)n, f);
        fclose(f);
        if (mode & 4) s->rpos = s->len; /* ate */
        WR32(o + 0x54, 1);              /* _Myfile: is_open() */
    } else {
        X2_TRACE("msvcp90: ifstream(\"%s\"): not found", GSTR(ARG(0)));
        WR32(o + 0x58 + 8, 2); /* failbit */
    }
    RET(o);
}
static void ifstream_dtor(X2Cpu *c) { strm_del(c->ecx + 8); }

/* istream */
static void is_read(X2Cpu *c) { /* (char *, count) */
    u32 o = c->ecx, ios = ios_of(o);
    Strm *s = strm_of(o);
    u32 n = ARG(1), got = 0;
    if (s && !RD32(ios + 8)) {
        got = s->rpos < s->len ? (u32)(s->len - s->rpos) : 0;
        if (got > n) got = n;
        memcpy(X2P(ARG(0)), s->buf + s->rpos, got);
        s->rpos += got;
    }
    WR32(o + 4, got);
    if (got < n) WR32(ios + 8, RD32(ios + 8) | 3); /* eof | fail */
    RET(o);
}
static void is_seekg(X2Cpu *c) { /* (off, dir) */
    u32 o = c->ecx, ios = ios_of(o);
    Strm *s = strm_of(o);
    if (s && !(RD32(ios + 8) & 6)) {
        long base = ARG(1) == 0 ? 0 : ARG(1) == 1 ? (long)s->rpos : (long)s->len, p = base + (s32)ARG(0);
        if (p < 0 || p > (long)s->len) WR32(ios + 8, RD32(ios + 8) | 2);
        else s->rpos = (size_t)p;
    }
    RET(o);
}
static void is_tellg(X2Cpu *c) { /* (ret fpos) */
    u32 o = c->ecx, r = ARG(0);
    Strm *s = strm_of(o);
    long p = s && !(RD32(ios_of(o) + 8) & 6) ? (long)s->rpos : -1;
    memset(X2P(r), 0, 24);
    WR32(r + 8, (u32)p);
    WR32(r + 12, p < 0 ? 0xFFFFFFFFu : 0);
    RET(r);
}

/* ostream */
static void os_put_host(u32 o, const char *t, size_t n) {
    u32 ios = ios_of(o);
    Strm *s = strm_of(o);
    s32 w = (s32)RD32(ios + 0x18);
    WR32(ios + 0x18, 0);
    if (!s) return;
    u32 pad = w > 0 && (size_t)w > n ? (u32)w - (u32)n : 0;
    bool left = (RD32(ios + 0x10) & 0x1c0) == 0x40;
    u16 fill = s->cs == 1 ? RD8(ios + 0x30) : RD16(ios + 0x30);
    for (int pass = 0; pass < 3; pass++) {
        if (pass == 1) {
            for (size_t i = 0; i < n; i++) {
                u16 ch = (u8)t[i];
                strm_write(s, s->cs == 1 ? (const void *)&t[i] : (const void *)&ch, 1);
            }
        } else if ((pass == 0) != left)
            for (u32 i = 0; i < pad; i++) {
                u8 f8 = (u8)fill;
                strm_write(s, s->cs == 1 ? (const void *)&f8 : (const void *)&fill, 1);
            }
    }
}
static void os_int(X2Cpu *c) {
    u32 o = c->ecx, fl = RD32(ios_of(o) + 0x10);
    char t[40];
    if (fl & 0x800) snprintf(t, sizeof t, fl & 4 ? "%X" : "%x", ARG(0));
    else if (fl & 0x400) snprintf(t, sizeof t, "%o", ARG(0));
    else snprintf(t, sizeof t, fl & 0x20 ? "%+d" : "%d", (s32)ARG(0));
    os_put_host(o, t, strlen(t));
    RET(o);
}
static void os_double_v(u32 o, double v) {
    u32 ios = ios_of(o), fl = RD32(ios + 0x10);
    int prec = (int)RD32(ios + 0x14);
    char f[16], t[400], *p = f;
    *p++ = '%';
    if (fl & 0x20) *p++ = '+';
    if (fl & 0x10) *p++ = '#';
    *p++ = '.', *p++ = '*';
    u32 ff = fl & 0x3000;
    *p++ = ff == 0x2000 ? 'f' : ff == 0x1000 ? (fl & 4 ? 'E' : 'e') : (fl & 4 ? 'G' : 'g');
    *p = 0;
    snprintf(t, sizeof t, f, prec, v);
    os_put_host(o, t, strlen(t));
}
static void os_float(X2Cpu *c) { os_double_v(c->ecx, ARGF(0)); RET(c->ecx); }
static void os_double(X2Cpu *c) {
    double d;
    u32 w[2] = {ARG(0), ARG(1)};
    memcpy(&d, w, 8);
    os_double_v(c->ecx, d);
    RET(c->ecx);
}
static void os_ptr(X2Cpu *c) {
    char t[16];
    snprintf(t, sizeof t, "%08X", ARG(0));
    os_put_host(c->ecx, t, 8);
    RET(c->ecx);
}
static void os_manip(X2Cpu *c) { /* operator<<(ostream &(*)(ostream &)) */
    u32 o = c->ecx, fn = ARG(0);
    RET(x2_guest_call(c, fn, 1, o));
}
static void os_put(X2Cpu *c) {
    char ch = (char)ARG(0);
    Strm *s = strm_of(c->ecx);
    if (s) strm_write(s, &ch, 1);
    RET(c->ecx);
}
static void os_flush(X2Cpu *c) { RET(c->ecx); }
static void os_endl(X2Cpu *c) { /* cdecl endl(ostream &) */
    Strm *s = strm_of(ARG(0));
    if (s) strm_write(s, "\n", 1);
    RET(ARG(0));
}
static void os_string(X2Cpu *c) { /* cdecl operator<<(ostream &, const string &) */
    u32 o = ARG(0), str = ARG(1);
    u32 n = s_len(str);
    char *t = malloc(n + 1);
    memcpy(t, X2P(s_ptr(str, 1)), n);
    os_put_host(o, t, n);
    free(t);
    RET(o);
}
/* basic_ios (this = the ios) */
static void ios_setstate(X2Cpu *c) { WR32(c->ecx + 8, RD32(c->ecx + 8) | ARG(0)); }
static void ios_clear(X2Cpu *c) { WR32(c->ecx + 8, ARG(0) & 7); }
/* streambuf (this = the buffer) */
static void sb_sputc_a(X2Cpu *c) {
    u8 ch = (u8)ARG(0);
    strm_write(strm_get(c->ecx), &ch, 1);
    RET(ch);
}
static void sb_sputc_w(X2Cpu *c) {
    u16 ch = (u16)ARG(0);
    strm_write(strm_get(c->ecx), &ch, 1);
    RET(ch);
}
static void sb_sputn(X2Cpu *c) {
    strm_write(strm_get(c->ecx), X2P(ARG(0)), ARG(1));
    RET(ARG(1));
}
static void sstream_default(X2Cpu *c) { sstream_ctor(c, 1); }

#define S "?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@"
#define W "?$basic_string@_WU?$char_traits@_W@std@@V?$allocator@_W@2@@std@@"
#define SA "V?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@0@"
#define WA "V?$basic_string@_WU?$char_traits@_W@std@@V?$allocator@_W@2@@0@"
#define OS "?$basic_ostream@DU?$char_traits@D@std@@@std@@"
#define OSW "?$basic_ostream@_WU?$char_traits@_W@std@@@std@@"
#define SS "?$basic_stringstream@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@"
#define SSW "?$basic_stringstream@_WU?$char_traits@_W@std@@V?$allocator@_W@2@@std@@"
#define SB_ "?$basic_streambuf@DU?$char_traits@D@std@@@std@@"
#define SBW "?$basic_streambuf@_WU?$char_traits@_W@std@@@std@@"
#define IS "?$basic_istream@DU?$char_traits@D@std@@@std@@"
/* ---- what The Rumble Fish 2 adds --------------------------------------------------------- */
static void this_ret(X2Cpu *c) { RET(c->ecx); }
static void c_str_a(X2Cpu *c) { RET(s_ptr(c->ecx, 1)); }
static void c_str_w(X2Cpu *c) { RET(s_ptr(c->ecx, 2)); }
static void empty_any(X2Cpu *c) { RET(s_len(c->ecx) == 0); }
static void length_any(X2Cpu *c) { RET(s_len(c->ecx)); }
static void max_size_w(X2Cpu *c) { RET(0x7FFFFFFF); }
static void clear_w(X2Cpu *c) { s_term(c->ecx, 2, 0); }
static void alloc_allocate_w(X2Cpu *c) { RET(crt_alloc(2 * ARG(0))); }
static void push_back_w(X2Cpu *c) {
    u16 ch = (u16)ARG(0);
    s_append(c->ecx, 2, &ch, 1);
}
static void find_w(X2Cpu *c) { /* (wchar_t, pos) */
    u32 s = c->ecx, len = s_len(s), p = s_ptr(s, 2);
    for (u32 i = ARG(1); i < len; i++)
        if (RD16(p + 2 * i) == (u16)ARG(0)) { RET(i); return; }
    RET(0xFFFFFFFFu);
}
static void substr_w(X2Cpu *c) { /* (ret, pos, count) */
    u32 s = c->ecx, r = ARG(0), pos = ARG(1), n = ARG(2), len = s_len(s);
    if (pos > len) pos = len;
    if (n > len - pos) n = len - pos;
    s_init(r, 2);
    s_set(r, 2, X2P(s_ptr(s, 2) + 2 * pos), n);
    RET(r);
}
static void add_c_a(X2Cpu *c) { s_append(c->ecx, 1, X2P(ARG(0)), c_len(ARG(0), 1)); RET(c->ecx); }
static void add_s_w(X2Cpu *c) { s_append(c->ecx, 2, X2P(s_ptr(ARG(0), 2)), s_len(ARG(0))); RET(c->ecx); }
static void plus_cs_a(X2Cpu *c) { /* (ret, const char *, const string &) */
    u32 r = ARG(0);
    s_init(r, 1);
    s_set(r, 1, X2P(ARG(1)), c_len(ARG(1), 1));
    s_append(r, 1, X2P(s_ptr(ARG(2), 1)), s_len(ARG(2)));
    RET(r);
}

const X2Hle x2_hle_msvcp90[] = {
    /* basic_string<char> */
    {"??0" S "QAE@XZ", ctor0_a, 0},
    {"??0" S "QAE@PBD@Z", ctor_c_a, 1},
    {"??0" S "QAE@PBDI@Z", ctor_cn_a, 2},
    {"??0" S "QAE@ABV01@@Z", ctor_s_a, 1},
    {"??1" S "QAE@XZ", dtor_a, 0},
    {"??4" S "QAEAAV01@PBD@Z", assign_c_a, 1},
    {"??4" S "QAEAAV01@ABV01@@Z", assign_s_a, 1},
    {"??A" S "QAEAADI@Z", index_a, 1},
    {"?swap@" S "QAEXAAV12@@Z", swap_a, 1},
    {"?reserve@" S "QAEXI@Z", reserve_a, 1},
    {"?append@" S "QAEAAV12@ID@Z", append_n_a, 2},
    {"?_Tidy@" S "IAEX_NI@Z", tidy_a, 2},
    {"?begin@" S "QAE?AV?$_String_iterator@DU?$char_traits@D@std@@V?$allocator@D@2@@2@XZ", begin_a, 1},
    {"?begin@" S "QBE?AV?$_String_const_iterator@DU?$char_traits@D@std@@V?$allocator@D@2@@2@XZ", begin_a, 1},
    {"?end@" S "QAE?AV?$_String_iterator@DU?$char_traits@D@std@@V?$allocator@D@2@@2@XZ", end_a, 1},
    {"?end@" S "QBE?AV?$_String_const_iterator@DU?$char_traits@D@std@@V?$allocator@D@2@@2@XZ", end_a, 1},
    {"?replace@" S "QAEAAV12@V?$_String_const_iterator@DU?$char_traits@D@std@@V?$allocator@D@2@@2@0ABV12@@Z", replace_a, 5},
    {"?substr@" S "QBE?AV12@II@Z", substr, 3},
    {"?find_first_of@" S "QBEIDI@Z", find_first_of_ch, 2},
    {"?find@" S "QBEIPBDI@Z", find_c, 2},
    {"?find_last_of@" S "QBEIPBDI@Z", find_last_of_c, 2},
    {"?compare@" S "QBEHPBD@Z", compare_c, 1},
    {"?npos@" S "2IB", d_npos, X2_HLE_DATA},
    {"??$?8DU?$char_traits@D@std@@V?$allocator@D@1@@std@@YA_NAB" SA "0@Z", eq_ss_a, -1},
    {"??$?8DU?$char_traits@D@std@@V?$allocator@D@1@@std@@YA_NAB" SA "PBD@Z", eq_sc, -1},
    {"??$?9DU?$char_traits@D@std@@V?$allocator@D@1@@std@@YA_NAB" SA "PBD@Z", ne_sc, -1},
    {"??$?MDU?$char_traits@D@std@@V?$allocator@D@1@@std@@YA_NAB" SA "0@Z", lt_ss_a, -1},
    {"??$?NDU?$char_traits@D@std@@V?$allocator@D@1@@std@@YA_NAB" SA "0@Z", le_ss, -1},
    {"??$?ODU?$char_traits@D@std@@V?$allocator@D@1@@std@@YA_NAB" SA "0@Z", gt_ss, -1},
    {"??$?PDU?$char_traits@D@std@@V?$allocator@D@1@@std@@YA_NAB" SA "PBD@Z", ge_sc, -1},
    {"??$?HDU?$char_traits@D@std@@V?$allocator@D@1@@std@@YA?A" SA "ABV10@PBD@Z", plus_sc_a, -1},
    {"??$?HDU?$char_traits@D@std@@V?$allocator@D@1@@std@@YA?A" SA "ABV10@0@Z", plus_ss, -1},
    {"?allocate@?$allocator@D@std@@QAEPADI@Z", alloc_allocate, 1},
    {"?deallocate@?$allocator@D@std@@QAEXPADI@Z", alloc_deallocate, 2},
    /* basic_string<wchar_t> */
    {"??0" W "QAE@XZ", ctor0_w, 0},
    {"??0" W "QAE@PB_W@Z", ctor_c_w, 1},
    {"??0" W "QAE@I_W@Z", ctor_nch_w, 2},
    {"??0" W "QAE@ABV01@@Z", ctor_s_w, 1},
    {"??1" W "QAE@XZ", dtor_w, 0},
    {"??4" W "QAEAAV01@PB_W@Z", assign_c_w, 1},
    {"??4" W "QAEAAV01@ABV01@@Z", assign_s_w, 1},
    {"??A" W "QAEAA_WI@Z", index_w, 1},
    {"?swap@" W "QAEXAAV12@@Z", swap_w, 1},
    {"?reserve@" W "QAEXI@Z", reserve_w, 1},
    {"?append@" W "QAEAAV12@I_W@Z", append_n_w, 2},
    {"?_Tidy@" W "IAEX_NI@Z", tidy_w, 2},
    {"?begin@" W "QAE?AV?$_String_iterator@_WU?$char_traits@_W@std@@V?$allocator@_W@2@@2@XZ", begin_w, 1},
    {"?begin@" W "QBE?AV?$_String_const_iterator@_WU?$char_traits@_W@std@@V?$allocator@_W@2@@2@XZ", begin_w, 1},
    {"?end@" W "QAE?AV?$_String_iterator@_WU?$char_traits@_W@std@@V?$allocator@_W@2@@2@XZ", end_w, 1},
    {"?end@" W "QBE?AV?$_String_const_iterator@_WU?$char_traits@_W@std@@V?$allocator@_W@2@@2@XZ", end_w, 1},
    {"?replace@" W "QAEAAV12@V?$_String_const_iterator@_WU?$char_traits@_W@std@@V?$allocator@_W@2@@2@0ABV12@@Z", replace_w, 5},
    {"??$?8_WU?$char_traits@_W@std@@V?$allocator@_W@1@@std@@YA_NAB" WA "0@Z", eq_ss_w, -1},
    {"??$?M_WU?$char_traits@_W@std@@V?$allocator@_W@1@@std@@YA_NAB" WA "0@Z", lt_ss_w, -1},
    {"??$?H_WU?$char_traits@_W@std@@V?$allocator@_W@1@@std@@YA?A" WA "ABV10@PB_W@Z", plus_sc_w, -1},
    /* streams */
    {"??0" SS "QAE@H@Z", sstream_ctor_a, 2},
    {"??_F" SS "QAEXXZ", sstream_default, 0},
    {"??_D" SS "QAEXXZ", sstream_dtor, 0},
    {"?str@" SS "QBE?AV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@2@XZ", sstream_str_a, 1},
    {"?str@" SS "QAEXABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@2@@Z", sstream_str_set, 1},
    {"??0" SSW "QAE@H@Z", sstream_ctor_w, 2},
    {"??_D" SSW "QAEXXZ", sstream_dtor, 0},
    {"?str@" SSW "QBE?AV?$basic_string@_WU?$char_traits@_W@std@@V?$allocator@_W@2@@2@XZ", sstream_str_w, 1},
    {"??0?$basic_ifstream@DU?$char_traits@D@std@@@std@@QAE@PBDHH@Z", ifstream_ctor, 4},
    {"??_D?$basic_ifstream@DU?$char_traits@D@std@@@std@@QAEXXZ", ifstream_dtor, 0},
    {"?read@" IS "QAEAAV12@PADH@Z", is_read, 2},
    {"?seekg@" IS "QAEAAV12@JH@Z", is_seekg, 2},
    {"?tellg@" IS "QAE?AV?$fpos@H@2@XZ", is_tellg, 1},
    {"??6" OS "QAEAAV01@H@Z", os_int, 1},
    {"??6" OS "QAEAAV01@M@Z", os_float, 1},
    {"??6" OS "QAEAAV01@N@Z", os_double, 2},
    {"??6" OS "QAEAAV01@PBX@Z", os_ptr, 1},
    {"??6" OS "QAEAAV01@P6AAAV01@AAV01@@Z@Z", os_manip, 1},
    {"?put@" OS "QAEAAV12@D@Z", os_put, 1},
    {"?flush@" OS "QAEAAV12@XZ", os_flush, 0},
    {"?flush@" OSW "QAEAAV12@XZ", os_flush, 0},
    {"?_Osfx@" OS "QAEXXZ", nop, 0},
    {"?_Osfx@" OSW "QAEXXZ", nop, 0},
    {"?endl@std@@YAAAV?$basic_ostream@DU?$char_traits@D@std@@@1@AAV21@@Z", os_endl, -1},
    {"??$?6DU?$char_traits@D@std@@V?$allocator@D@1@@std@@YAAAV?$basic_ostream@DU?$char_traits@D@std@@@0@AAV10@AB" SA "@Z", os_string, -1},
    {"?setstate@?$basic_ios@DU?$char_traits@D@std@@@std@@QAEXH_N@Z", ios_setstate, 2},
    {"?setstate@?$basic_ios@_WU?$char_traits@_W@std@@@std@@QAEXH_N@Z", ios_setstate, 2},
    {"?clear@?$basic_ios@DU?$char_traits@D@std@@@std@@QAEXH_N@Z", ios_clear, 2},
    {"?_Lock@" SB_ "QAEXXZ", nop, 0},
    {"?_Unlock@" SB_ "QAEXXZ", nop, 0},
    {"?_Lock@" SBW "QAEXXZ", nop, 0},
    {"?_Unlock@" SBW "QAEXXZ", nop, 0},
    {"?sputc@" SB_ "QAEHD@Z", sb_sputc_a, 1},
    {"?sputc@" SBW "QAEG_W@Z", sb_sputc_w, 1},
    {"?sputn@" SB_ "QAEHPBDH@Z", sb_sputn, 2},
    {"?uncaught_exception@std@@YA_NXZ", ret0, -1},
    {"??0?$allocator@_W@std@@QAE@ABV01@@Z", this_ret, 1},
    {"??0?$allocator@_W@std@@QAE@XZ", this_ret, 0},
    {"??0?$_String_val@_WV?$allocator@_W@std@@@std@@IAE@V?$allocator@_W@1@@Z", this_ret, 1},
    {"??A" W "QBEAB_WI@Z", index_w, 1},
    {"?c_str@" S "QBEPBDXZ", c_str_a, 0},
    {"?c_str@" W "QBEPB_WXZ", c_str_w, 0},
    {"?empty@" S "QBE_NXZ", empty_any, 0},
    {"?empty@" W "QBE_NXZ", empty_any, 0},
    {"?size@" S "QBEIXZ", length_any, 0},
    {"?size@" W "QBEIXZ", length_any, 0},
    {"?length@" W "QBEIXZ", length_any, 0},
    {"?max_size@?$allocator@_W@std@@QBEIXZ", max_size_w, 0},
    {"?clear@" W "QAEXXZ", clear_w, 0},
    {"?allocate@?$allocator@_W@std@@QAEPA_WI@Z", alloc_allocate_w, 1},
    {"?deallocate@?$allocator@_W@std@@QAEXPA_WI@Z", alloc_deallocate, 2},
    {"?assign@" S "QAEAAV12@PBD@Z", assign_c_a, 1},
    {"?push_back@" W "QAEX_W@Z", push_back_w, 1},
    {"?find@" W "QBEI_WI@Z", find_w, 2},
    {"?substr@" W "QBE?AV12@II@Z", substr_w, 3},
    {"??Y" S "QAEAAV01@PBD@Z", add_c_a, 1},
    {"??Y" W "QAEAAV01@ABV01@@Z", add_s_w, 1},
    {"??$?HDU?$char_traits@D@std@@V?$allocator@D@1@@std@@YA?A" SA "PBDABV10@@Z", plus_cs_a, -1},
    {"?npos@" W "2IB", d_npos, X2_HLE_DATA},
    {NULL, NULL, 0},
};
