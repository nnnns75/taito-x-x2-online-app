/* MSVCR80.dll: the C runtime as a DLL (KOF Maximum Impact Regulation A links
 * it dynamically; the other games carry their CRT inside game.exe).
 *
 * Strings, memory and maths run on the host libc over guest memory. Heap
 * blocks come from the process heap. FILE * values are small guest blocks
 * standing for host FILEs. printf / scanf read their variable arguments from
 * the guest stack, one conversion at a time. The x87 helpers (_CIsin, ...)
 * take and return values on the guest FPU stack, as MSVC's do.
 * Not supported: setjmp / longjmp across frames (longjmp stops with a named
 * error) and C++ exceptions (the handlers stop if ever called). */
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include "../xmath/x2m_det.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "../core.h"

static double darg(X2Cpu *c, int i) { return RDF64(c->esp + 4 + 4 * (u32)i); }
static u32 heap(void) { return x2_process_heap(); }
/* a guest copy of a host string, kept for good (strerror, ctime, argv) */
static u32 gstr_new(const char *s) {
    u32 n = (u32)strlen(s) + 1, g = x2_galloc(n);
    memcpy(X2P(g), s, n);
    return g;
}

/* ---- memory -------------------------------------------------------------------------- */
static void c_malloc(X2Cpu *c) { RET(x2_heap_alloc(heap(), ARG(0) ? ARG(0) : 1, false)); }
static void c_calloc(X2Cpu *c) {
    u64 n = (u64)ARG(0) * ARG(1);
    RET(n > 0x7FFFFFFF ? 0 : x2_heap_alloc(heap(), n ? (u32)n : 1, true));
}
static void c_free(X2Cpu *c) {
    if (ARG(0)) x2_heap_free(heap(), ARG(0));
}
static void c_realloc(X2Cpu *c) {
    if (!ARG(0)) { RET(x2_heap_alloc(heap(), ARG(1) ? ARG(1) : 1, false)); return; }
    if (!ARG(1)) { x2_heap_free(heap(), ARG(0)); RET(0); return; }
    RET(x2_heap_realloc(heap(), ARG(0), ARG(1), false));
}
static void c_memset(X2Cpu *c) {
    if (ARG(2)) memset(X2P(ARG(0)), (int)ARG(1), ARG(2));
    RET(ARG(0));
}
static void c_memcpy(X2Cpu *c) {
    if (ARG(2)) memmove(X2P(ARG(0)), X2P(ARG(1)), ARG(2));
    RET(ARG(0));
}

/* ---- strings ------------------------------------------------------------------------- */
static void c_strlen(X2Cpu *c) { RET(strlen(GSTR(ARG(0)))); }
static void c_strcmp(X2Cpu *c) { RET(strcmp(GSTR(ARG(0)), GSTR(ARG(1)))); }
static void c_strncmp(X2Cpu *c) { RET(strncmp(GSTR(ARG(0)), GSTR(ARG(1)), ARG(2))); }
static void c_stricmp(X2Cpu *c) { RET(strcasecmp(GSTR(ARG(0)), GSTR(ARG(1)))); }
static void c_strnicmp(X2Cpu *c) { RET(strncasecmp(GSTR(ARG(0)), GSTR(ARG(1)), ARG(2))); }
static void c_strcpy(X2Cpu *c) {
    memmove(GSTR(ARG(0)), GSTR(ARG(1)), strlen(GSTR(ARG(1))) + 1);
    RET(ARG(0));
}
static void c_strcpy_s(X2Cpu *c) { /* (dst, size, src) */
    size_t n = strlen(GSTR(ARG(2)));
    if (!ARG(0) || n >= ARG(1)) { RET(34); return; } /* ERANGE */
    memmove(GSTR(ARG(0)), GSTR(ARG(2)), n + 1);
    RET(0);
}
static void c_strncpy(X2Cpu *c) {
    strncpy(GSTR(ARG(0)), GSTR(ARG(1)), ARG(2));
    RET(ARG(0));
}
static void c_strcat(X2Cpu *c) {
    char *d = GSTR(ARG(0));
    memmove(d + strlen(d), GSTR(ARG(1)), strlen(GSTR(ARG(1))) + 1);
    RET(ARG(0));
}
static void c_strncat(X2Cpu *c) {
    strncat(GSTR(ARG(0)), GSTR(ARG(1)), ARG(2));
    RET(ARG(0));
}
static void c_strstr(X2Cpu *c) {
    char *h = GSTR(ARG(0)), *r = strstr(h, GSTR(ARG(1)));
    RET(r ? ARG(0) + (u32)(r - h) : 0);
}
static void c_strtok(X2Cpu *c) {
    static u32 next; /* the CRT's per-thread state; one caller at a time here */
    u32 s = ARG(0) ? ARG(0) : next;
    if (!s) { RET(0); return; }
    const char *delim = GSTR(ARG(1));
    s += (u32)strspn(GSTR(s), delim);
    if (!*GSTR(s)) { next = 0; RET(0); return; }
    u32 e = s + (u32)strcspn(GSTR(s), delim);
    if (*GSTR(e)) {
        *GSTR(e) = 0;
        next = e + 1;
    } else {
        next = 0;
    }
    RET(s);
}
static void c_atoi(X2Cpu *c) { RET((u32)atoi(GSTR(ARG(0)))); }
static void c_strtoul(X2Cpu *c) {
    char *s = GSTR(ARG(0)), *end;
    unsigned long v = strtoul(s, &end, (int)ARG(2));
    if (ARG(1)) WR32(ARG(1), ARG(0) + (u32)(end - s));
    RET(v > 0xFFFFFFFFul ? 0xFFFFFFFFu : (u32)v);
}
static void c_strtod(X2Cpu *c) {
    char *s = GSTR(ARG(0)), *end;
    double v = strtod(s, &end);
    if (ARG(1)) WR32(ARG(1), ARG(0) + (u32)(end - s));
    FPUSH(v);
}
static void c_strerror(X2Cpu *c) {
    static u32 buf;
    if (!buf) buf = x2_galloc(128);
    snprintf(GSTR(buf), 128, "%s", strerror((int)ARG(0)));
    RET(buf);
}
static void c_ismbblead(X2Cpu *c) { RET(0); } /* single-byte code page */
/* _splitpath(path, drive, dir, fname, ext) */
static void c_splitpath(X2Cpu *c) {
    const char *p = GSTR(ARG(0));
    const char *start = p, *slash = NULL, *dot = NULL;
    if (isalpha((unsigned char)p[0]) && p[1] == ':') {
        if (ARG(1)) snprintf(GSTR(ARG(1)), 3, "%c:", p[0]);
        start = p + 2;
    } else if (ARG(1)) {
        GSTR(ARG(1))[0] = 0;
    }
    for (const char *q = start; *q; q++) {
        if (*q == '\\' || *q == '/') slash = q;
        if (*q == '.') dot = q;
    }
    if (dot && slash && dot < slash) dot = NULL;
    const char *name = slash ? slash + 1 : start, *end = start + strlen(start);
    if (ARG(2)) {
        size_t n = (size_t)(name - start);
        memcpy(GSTR(ARG(2)), start, n);
        GSTR(ARG(2))[n] = 0;
    }
    if (ARG(3)) {
        size_t n = (size_t)((dot ? dot : end) - name);
        memcpy(GSTR(ARG(3)), name, n);
        GSTR(ARG(3))[n] = 0;
    }
    if (ARG(4)) strcpy(GSTR(ARG(4)), dot ? dot : "");
}

/* ---- maths: cdecl functions return in ST0; _CI* take ST0 (and ST1) ------------------- */
#define MATH1(name, expr)                                                                                              \
    static void c_##name(X2Cpu *c) {                                                                                   \
        double x = darg(c, 0);                                                                                         \
        FPUSH(expr);                                                                                                   \
    }
MATH1(atan, atan(x))
MATH1(tan, tan(x))
MATH1(sqrt, sqrt(x))
MATH1(ceil, ceil(x))
MATH1(floor, floor(x))
static void c_pow(X2Cpu *c) { FPUSH(pow(darg(c, 0), darg(c, 2))); }
#define CI1(name, expr)                                                                                                \
    static void c_CI##name(X2Cpu *c) {                                                                                 \
        double x = ST(0);                                                                                              \
        ST(0) = (expr);                                                                                                \
    }
CI1(sin, sin(x))
CI1(cos, cos(x))
CI1(tan, tan(x))
CI1(sqrt, sqrt(x))
CI1(atan, atan(x))
CI1(asin, asin(x))
CI1(acos, acos(x))
/* two operands: ST1 op ST0, both popped, the result pushed */
#define CI2(name, expr)                                                                                                \
    static void c_CI##name(X2Cpu *c) {                                                                                 \
        double y = ST(0), x = ST(1);                                                                                   \
        FPOP();                                                                                                        \
        ST(0) = (expr);                                                                                                \
    }
CI2(pow, pow(x, y))
CI2(atan2, atan2(x, y))
CI2(fmod, fmod(x, y))

/* ---- formatted output: guest varargs, one conversion at a time ------------------------- */
typedef struct {
    char *buf;
    size_t len, cap;
} Out;
static void out_put(Out *o, const char *s, size_t n) {
    if (o->len + n + 1 > o->cap) {
        size_t cap = (o->len + n + 1) * 2;
        char *grown = realloc(o->buf, cap);
        if (!grown) x2_fatal("out of memory formatting a guest string");
        o->buf = grown;
        o->cap = cap;
    }
    memcpy(o->buf + o->len, s, n);
    o->len += n;
    o->buf[o->len] = 0;
}
/* one UTF-16 code unit as UTF-8 (a lone surrogate too: put_wide only reverses it) */
static size_t utf8_unit(char *o, u32 u) {
    if (u < 0x80) { o[0] = (char)u; return 1; }
    if (u < 0x800) { o[0] = (char)(0xC0 | u >> 6); o[1] = (char)(0x80 | (u & 63)); return 2; }
    o[0] = (char)(0xE0 | u >> 12); o[1] = (char)(0x80 | ((u >> 6) & 63)); o[2] = (char)(0x80 | (u & 63));
    return 3;
}
/* formats fmt with the variable arguments at guest address ap; caller frees. wout: for the wide
   printfs (wfmt, put_wide), text is carried as UTF-8 so that UTF-16 characters keep all 16 bits
   (Ikaruga's "chapter select" line came out as the low bytes: Áã×¿ü...) */
static char *vformat_x(const char *fmt, u32 ap, size_t *len_out, bool wout) {
    Out o = {calloc(1, 64), 0, 64};
    for (const char *p = fmt; *p;) {
        if (*p != '%') {
            const char *q = strchr(p, '%');
            size_t n = q ? (size_t)(q - p) : strlen(p);
            out_put(&o, p, n);
            p += n;
            continue;
        }
        p++;
        if (*p == '%') {
            out_put(&o, "%", 1);
            p++;
            continue;
        }
        char spec[48] = "%";
        size_t k = 1;
        while (*p && strchr("-+ #0", *p) && k < 8) spec[k++] = *p++;
        if (*p == '*') { /* width from the arguments */
            k += (size_t)snprintf(spec + k, sizeof spec - k, "%d", (int)RD32(ap));
            ap += 4;
            p++;
        } else {
            while (isdigit((unsigned char)*p) && k < 20) spec[k++] = *p++;
        }
        if (*p == '.') {
            spec[k++] = *p++;
            if (*p == '*') {
                k += (size_t)snprintf(spec + k, sizeof spec - k, "%d", (int)RD32(ap));
                ap += 4;
                p++;
            } else {
                while (isdigit((unsigned char)*p) && k < 30) spec[k++] = *p++;
            }
        }
        bool wide64 = false, wide_str = false, half = false;
        for (;;) {
            if (p[0] == 'I' && p[1] == '6' && p[2] == '4') { wide64 = true; p += 3; }
            else if (p[0] == 'I' && p[1] == '3' && p[2] == '2') p += 3;
            else if (*p == 'l' && p[1] == 'l') { wide64 = true; p += 2; }
            else if (*p == 'l' || *p == 'w') { wide_str = true; p++; }
            else if (*p == 'h') { half = true; p++; }
            else if (*p == 'L' || *p == 'I' || *p == 'z' || *p == 't' || *p == 'j') p++;
            else break;
        }
        char conv = *p ? *p++ : 0, tmp[512];
        int n = 0;
        switch (conv) {
            case 'd': case 'i':
                if (wide64) {
                    spec[k++] = 'l'; spec[k++] = 'l'; spec[k++] = conv; spec[k] = 0;
                    n = snprintf(tmp, sizeof tmp, spec, (long long)RD64(ap)); ap += 8;
                } else {
                    spec[k++] = conv; spec[k] = 0;
                    int v = (int)RD32(ap); ap += 4;
                    n = snprintf(tmp, sizeof tmp, spec, half ? (short)v : v);
                }
                break;
            case 'u': case 'x': case 'X': case 'o':
                if (wide64) {
                    spec[k++] = 'l'; spec[k++] = 'l'; spec[k++] = conv; spec[k] = 0;
                    n = snprintf(tmp, sizeof tmp, spec, (unsigned long long)RD64(ap)); ap += 8;
                } else {
                    spec[k++] = conv; spec[k] = 0;
                    unsigned v = RD32(ap); ap += 4;
                    n = snprintf(tmp, sizeof tmp, spec, half ? (unsigned short)v : v);
                }
                break;
            case 'c': case 'C':
                if (wout) { /* wide printf: C = a wchar_t (wfmt swaps c and C), c = a byte as Latin-1 */
                    n = (int)utf8_unit(tmp, conv == 'C' ? RD32(ap) & 0xFFFF : (u8)RD32(ap)); ap += 4;
                    break;
                }
                spec[k++] = 'c'; spec[k] = 0;
                n = snprintf(tmp, sizeof tmp, spec, (int)(u8)RD32(ap)); ap += 4;
                break;
            case 'p':
                n = snprintf(tmp, sizeof tmp, "%08X", RD32(ap)); ap += 4;
                break;
            case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case 'a': case 'A':
                spec[k++] = conv; spec[k] = 0;
                n = snprintf(tmp, sizeof tmp, spec, RDF64(ap)); ap += 8;
                break;
            case 's': case 'S': {
                u32 s = RD32(ap);
                ap += 4;
                bool wide = conv == 'S' ? !half : wide_str;
                char *host = NULL;
                if (!s) {
                    host = strdup("(null)");
                } else if (wide) { /* UTF-16 to Latin-1 (narrow printf) or UTF-8 (wide printf) */
                    u32 len = 0;
                    while (RD16(s + 2 * len)) len++;
                    host = malloc(3 * (size_t)len + 1);
                    size_t j = 0;
                    for (u32 i = 0; i < len; i++) {
                        if (wout) j += utf8_unit(host + j, RD16(s + 2 * i));
                        else host[j++] = (char)RD16(s + 2 * i);
                    }
                    host[j] = 0;
                } else if (wout) { /* a narrow string into a wide printf: bytes as Latin-1 */
                    const char *g = GSTR(s);
                    size_t len = strlen(g), j = 0;
                    host = malloc(2 * len + 1);
                    for (size_t i = 0; i < len; i++) j += utf8_unit(host + j, (u8)g[i]);
                    host[j] = 0;
                } else {
                    host = strdup(GSTR(s));
                }
                spec[k++] = 's'; spec[k] = 0;
                int need = snprintf(NULL, 0, spec, host);
                char *big = malloc((size_t)need + 1);
                snprintf(big, (size_t)need + 1, spec, host);
                out_put(&o, big, (size_t)need);
                free(big);
                free(host);
                continue;
            }
            case 'n':
                WR32(RD32(ap), (u32)o.len);
                ap += 4;
                continue;
            default: /* unknown: copied as written */
                out_put(&o, spec, k);
                if (conv) out_put(&o, &conv, 1);
                continue;
        }
        if (n > 0) out_put(&o, tmp, (size_t)n < sizeof tmp ? (size_t)n : sizeof tmp - 1);
    }
    if (len_out) *len_out = o.len;
    return o.buf;
}
static char *vformat(const char *fmt, u32 ap, size_t *len_out) { return vformat_x(fmt, ap, len_out, false); }
/* writes s into guest buffer dst (at most cap bytes with the NUL; cap 0 = unbounded) */
static u32 put_guest(u32 dst, const char *s, size_t len, u32 cap) {
    if (cap && len >= cap) len = cap - 1;
    memcpy(X2P(dst), s, len);
    WR8(dst + (u32)len, 0);
    return (u32)len;
}
static void c_sprintf(X2Cpu *c) { /* (buf, fmt, ...) */
    size_t n;
    char *s = vformat(GSTR(ARG(1)), c->esp + 12, &n);
    RET(put_guest(ARG(0), s, n, 0));
    free(s);
}
static void c_vsprintf(X2Cpu *c) { /* (buf, fmt, va_list) */
    size_t n;
    char *s = vformat(GSTR(ARG(1)), ARG(2), &n);
    RET(put_guest(ARG(0), s, n, 0));
    free(s);
}
static void c_sprintf_s(X2Cpu *c) { /* (buf, size, fmt, ...) */
    size_t n;
    char *s = vformat(GSTR(ARG(2)), c->esp + 16, &n);
    RET(n < ARG(1) ? put_guest(ARG(0), s, n, ARG(1)) : (u32)-1);
    if (n >= ARG(1) && ARG(1)) WR8(ARG(0), 0);
    free(s);
}
static void c_printf(X2Cpu *c) { /* the game's debug output: shown with -vv */
    size_t n;
    char *s = vformat(GSTR(ARG(0)), c->esp + 8, &n);
    if (n && s[n - 1] == '\n') s[n - 1] = 0;
    X2_TRACE("guest printf: %s", s);
    RET(n);
    free(s);
}

/* ---- formatted input: one conversion at a time through the host sscanf ---------------- */
static void c_sscanf(X2Cpu *c) { /* (str, fmt, ...) */
    const char *in = GSTR(ARG(0)), *f = GSTR(ARG(1)), *s = in;
    u32 ap = c->esp + 12;
    int assigned = 0;
    bool any_conversion = false;
    while (*f) {
        if (isspace((unsigned char)*f)) {
            while (isspace((unsigned char)*s)) s++;
            f++;
            continue;
        }
        if (*f != '%' || f[1] == '%') {
            if (*f == '%') f++;
            if (*s != *f) break;
            s++;
            f++;
            continue;
        }
        const char *spec0 = f++;
        bool suppress = *f == '*';
        if (suppress) f++;
        int width = 0;
        while (isdigit((unsigned char)*f)) width = width * 10 + (*f++ - '0');
        bool l = false, ll = false, h = false;
        for (;;) {
            if (f[0] == 'I' && f[1] == '6' && f[2] == '4') { ll = true; f += 3; }
            else if (*f == 'l' && f[1] == 'l') { ll = true; f += 2; }
            else if (*f == 'l' || *f == 'L') { l = true; f++; }
            else if (*f == 'h') { h = true; f++; }
            else break;
        }
        char conv = *f;
        const char *set_end = f + 1;
        if (conv == '[') { /* scanset up to the closing bracket */
            set_end = f + 1;
            if (*set_end == '^') set_end++;
            if (*set_end == ']') set_end++;
            while (*set_end && *set_end != ']') set_end++;
            if (*set_end) set_end++;
        }
        if (!conv) break;
        if (conv == 'n') {
            if (!suppress) { WR32(RD32(ap), (u32)(s - in)); ap += 4; }
            f++;
            continue;
        }
        if (!*s && conv != 'c') break;
        any_conversion = true;
        /* the host format: width + conversion (+ scanset) + %n for the length read */
        char hf[160];
        int hk = snprintf(hf, sizeof hf, "%%");
        if (width) hk += snprintf(hf + hk, sizeof hf - (size_t)hk, "%d", width);
        int consumed = -1, got = 0;
        if (strchr("diuxXo", conv)) {
            snprintf(hf + hk, sizeof hf - (size_t)hk, "ll%c%%n", conv == 'i' ? 'i' : conv);
            long long v = 0;
            got = sscanf(s, hf, &v, &consumed);
            if (got == 1 && !suppress) {
                u32 dst = RD32(ap);
                if (ll) { WR32(dst, (u32)v); WR32(dst + 4, (u32)((unsigned long long)v >> 32)); }
                else if (h) WR16(dst, (u16)v);
                else WR32(dst, (u32)v);
            }
        } else if (strchr("eEfgGaA", conv)) {
            snprintf(hf + hk, sizeof hf - (size_t)hk, "l%c%%n", conv);
            double v = 0;
            got = sscanf(s, hf, &v, &consumed);
            if (got == 1 && !suppress) {
                u32 dst = RD32(ap);
                if (l) WRF64(dst, v);
                else WRF32(dst, (float)v);
            }
        } else if (conv == 's' || conv == 'c' || conv == '[') {
            size_t sl = (size_t)(set_end - f);
            if (conv == '[') {
                memcpy(hf + hk, f, sl);
                hk += (int)sl;
                snprintf(hf + hk, sizeof hf - (size_t)hk, "%%n");
            } else {
                snprintf(hf + hk, sizeof hf - (size_t)hk, "%c%%n", conv);
            }
            char *tmp = calloc(1, strlen(s) + 2);
            got = sscanf(s, hf, tmp, &consumed);
            if (got == 1 && !suppress) {
                u32 dst = RD32(ap);
                size_t n = conv == 'c' ? (size_t)(width ? width : 1) : strlen(tmp);
                memcpy(X2P(dst), tmp, n);
                if (conv != 'c') WR8(dst + (u32)n, 0);
            }
            free(tmp);
        } else {
            (void)spec0;
            break;
        }
        if (got != 1 || consumed < 0) break;
        s += consumed;
        if (!suppress) {
            ap += 4;
            assigned++;
        }
        f = conv == '[' ? set_end : f + 1;
    }
    RET(!any_conversion && !*s ? (u32)-1 : (u32)assigned);
}

/* ---- files ------------------------------------------------------------------------------ */
#define MAX_FILES 64
static struct {
    u32 guest;
    FILE *host;
} files[MAX_FILES];
static pthread_mutex_t files_lock = PTHREAD_MUTEX_INITIALIZER;
static FILE *host_file(u32 g) {
    for (int i = 0; i < MAX_FILES; i++)
        if (g && files[i].guest == g) return files[i].host;
    return NULL;
}
static void c_fopen(X2Cpu *c) {
    char hp[1100];
    x2_host_path(GSTR(ARG(0)), hp, sizeof hp);
    char mode[8] = {0};
    for (int i = 0, k = 0; GSTR(ARG(1))[i] && k < 6; i++)
        if (strchr("rwa+", GSTR(ARG(1))[i])) mode[k++] = GSTR(ARG(1))[i]; /* drop t / c / n / b flags */
    /* toujours binaire : sous Windows, le mode texte de la CRT hôte convertit les fins de ligne, et
       ftell/fread ne donnent plus les mêmes valeurs que sous Linux (désynchronisation en ligne entre
       un Deck et un PC, Chaos Code) */
    strcat(mode, "b");
    FILE *f = fopen(hp, mode);
    X2_TRACE("fopen(\"%s\", \"%s\") -> %s", GSTR(ARG(0)), GSTR(ARG(1)), f ? "ok" : "failed");
    if (!f) { RET(0); return; }
    pthread_mutex_lock(&files_lock);
    for (int i = 0; i < MAX_FILES; i++)
        if (!files[i].guest) {
            files[i].guest = x2_heap_alloc(heap(), 32, true);
            files[i].host = f;
            RET(files[i].guest);
            pthread_mutex_unlock(&files_lock);
            return;
        }
    pthread_mutex_unlock(&files_lock);
    fclose(f);
    RET(0);
}
static void c_fclose(X2Cpu *c) {
    pthread_mutex_lock(&files_lock);
    for (int i = 0; i < MAX_FILES; i++)
        if (ARG(0) && files[i].guest == ARG(0)) {
            fclose(files[i].host);
            x2_heap_free(heap(), files[i].guest);
            files[i].guest = 0;
            files[i].host = NULL;
            pthread_mutex_unlock(&files_lock);
            RET(0);
            return;
        }
    pthread_mutex_unlock(&files_lock);
    RET((u32)-1);
}
static void c_fread(X2Cpu *c) {
    FILE *f = host_file(ARG(3));
    RET(f && ARG(1) ? (u32)fread(X2P(ARG(0)), ARG(1), ARG(2), f) : 0);
}
static void c_fwrite(X2Cpu *c) {
    FILE *f = host_file(ARG(3));
    RET(f && ARG(1) ? (u32)fwrite(X2P(ARG(0)), ARG(1), ARG(2), f) : 0);
}
static void c_fseek(X2Cpu *c) {
    FILE *f = host_file(ARG(0));
    RET(f ? (u32)fseek(f, (long)(s32)ARG(1), (int)ARG(2)) : (u32)-1);
}
static void c_ftell(X2Cpu *c) {
    FILE *f = host_file(ARG(0));
    RET(f ? (u32)ftell(f) : (u32)-1);
}
static void c_feof(X2Cpu *c) {
    FILE *f = host_file(ARG(0));
    RET(f ? (u32)(feof(f) != 0) : 0);
}
static void c_fflush(X2Cpu *c) {
    FILE *f = host_file(ARG(0));
    RET(ARG(0) && !f ? (u32)-1 : (u32)fflush(f));
}
static void c_remove(X2Cpu *c) {
    char hp[1100];
    x2_host_path(GSTR(ARG(0)), hp, sizeof hp);
    RET((u32)remove(hp));
}

/* ---- sorting: merge sort of indices, comparing through the guest's callback ------------- */
static void c_qsort(X2Cpu *c) { /* (base, num, width, cmp) */
    u32 base = ARG(0), n = ARG(1), w = ARG(2), cmp = ARG(3);
    if (n < 2 || !w) return;
    u32 *idx = malloc(n * sizeof *idx), *tmp = malloc(n * sizeof *tmp);
    for (u32 i = 0; i < n; i++) idx[i] = i;
    for (u32 run = 1; run < n; run *= 2) {
        for (u32 lo = 0; lo < n; lo += 2 * run) {
            u32 mid = lo + run < n ? lo + run : n, hi = lo + 2 * run < n ? lo + 2 * run : n, a = lo, b = mid, k = lo;
            while (a < mid && b < hi) {
                s32 r = (s32)x2_guest_call(c, cmp, 2, base + idx[a] * w, base + idx[b] * w);
                tmp[k++] = r <= 0 ? idx[a++] : idx[b++];
            }
            while (a < mid) tmp[k++] = idx[a++];
            while (b < hi) tmp[k++] = idx[b++];
        }
        memcpy(idx, tmp, n * sizeof *idx);
    }
    u8 *copy = malloc((size_t)n * w);
    for (u32 i = 0; i < n; i++) memcpy(copy + (size_t)i * w, X2P(base + idx[i] * w), w);
    memcpy(X2P(base), copy, (size_t)n * w);
    free(copy);
    free(idx);
    free(tmp);
}

/* ---- time --------------------------------------------------------------------------------- */
static void c_time32(X2Cpu *c) {
    u32 t = (u32)time(NULL);
    if (ARG(0)) WR32(ARG(0), t);
    RET(t);
}
static void c_ctime32(X2Cpu *c) {
    static u32 buf;
    if (!buf) buf = x2_galloc(32);
    time_t t = (time_t)RD32(ARG(0));
    char s[32];
    ctime_r(&t, s);
    snprintf(GSTR(buf), 32, "%s", s);
    RET(buf);
}
static void c_sleep(X2Cpu *c) { usleep(ARG(0) * 1000u); }

/* ---- threads -------------------------------------------------------------------------- */
static void c_beginthreadex(X2Cpu *c) { /* (security, stack, start, arg, flags, *id) */
    X2Thread *t = x2_thread_create(ARG(2), ARG(3), ARG(1), true); /* *id written before it runs (CreateThread) */
    x2_log("_beginthreadex(start %08x, arg %08x) -> thread %u", ARG(2), ARG(3), t->id);
    if (ARG(5)) WR32(ARG(5), t->id);
    if (!(ARG(4) & 4)) x2_thread_resume(t); /* CREATE_SUSPENDED: ResumeThread does it */
    RET(t->handle);
}
static void c_endthreadex(X2Cpu *c) { x2_exit_thread(ARG(0)); }

/* ---- start-up and exit ----------------------------------------------------------------- */
/* _initterm / _initterm_e: call each non-null function pointer in [begin, end) */
static void c_initterm(X2Cpu *c) {
    for (u32 p = ARG(0); p < ARG(1); p += 4)
        if (RD32(p)) x2_guest_call(c, RD32(p), 0);
}
static void c_initterm_e(X2Cpu *c) {
    for (u32 p = ARG(0); p < ARG(1); p += 4) {
        if (!RD32(p)) continue;
        u32 r = x2_guest_call(c, RD32(p), 0);
        if (r) { RET(r); return; }
    }
    RET(0);
}
static u32 cmdline(void) {
    static u32 s;
    if (!s) s = gstr_new("game.exe");
    return s;
}
/* __getmainargs(&argc, &argv, &env, wildcard, startinfo) */
static void c_getmainargs(X2Cpu *c) {
    static u32 argv, envp;
    if (!argv) {
        argv = x2_galloc(8);
        WR32(argv, cmdline());
        WR32(argv + 4, 0);
        envp = x2_galloc(4);
        WR32(envp, 0);
    }
    WR32(ARG(0), 1);
    WR32(ARG(1), argv);
    WR32(ARG(2), envp);
    RET(0);
}
static void d_acmdln(X2Cpu *c) { /* data: char *_acmdln */
    u32 v = x2_galloc(4);
    WR32(v, cmdline());
    c->eax = v;
}
static void d_adjust_fdiv(X2Cpu *c) { c->eax = x2_galloc(4); } /* data: int, 0 = no Pentium FDIV fix */
static u32 commode, fmode, errno_var;
static void c_p_commode(X2Cpu *c) {
    if (!commode) commode = x2_galloc(4);
    RET(commode);
}
static void c_p_fmode(X2Cpu *c) {
    if (!fmode) fmode = x2_galloc(4);
    RET(fmode);
}
static void c_errno(X2Cpu *c) {
    if (!errno_var) errno_var = x2_galloc(4);
    RET(errno_var);
}
static void c_zero(X2Cpu *c) { RET(0); }
static void c_nop(X2Cpu *c) { (void)c; }
static void c_identity(X2Cpu *c) { RET(ARG(0)); } /* _encode_pointer / _decode_pointer */
static void c_onexit(X2Cpu *c) { RET(ARG(0)); }    /* the functions would run at exit: nothing to clean */
static void c_dllonexit(X2Cpu *c) { RET(ARG(0)); }
static void c_exit(X2Cpu *c) { x2_exit_process(ARG(0)); }
static void c_controlfp_s(X2Cpu *c) { /* (&current, new, mask) */
    if (ARG(0)) WR32(ARG(0), 0x0009001Fu); /* default x87 control word, as the CRT reports it */
    RET(0);
}
static void c_lock(X2Cpu *c) { (void)c; } /* CRT-internal locks: every caller already holds its own */
static void c_amsg_exit(X2Cpu *c) { x2_fatal("the game's C runtime stopped with error %u (_amsg_exit)", ARG(0)); }
static void c_invoke_watson(X2Cpu *c) { x2_fatal("the game's C runtime found an invalid parameter (_invoke_watson)"); }
static void c_setjmp3(X2Cpu *c) { RET(0); } /* the first return; longjmp back into it is not supported */
static void c_longjmp(X2Cpu *c) { x2_fatal("longjmp(%08x, %d) is not supported", ARG(0), ARG(1)); }
static void c_eh_handler(X2Cpu *c) { x2_fatal("a C++ / SEH exception handler was called: exceptions are not dispatched"); }

/* operator new / delete */
static void c_new(X2Cpu *c) { c_malloc(c); }
static void c_delete(X2Cpu *c) { c_free(c); }


/* ---- MSVCR90 additions (Ikaruga, Chaos Code) ------------------------------------------- */
static u32 wstr_new(const char *a) {
    size_t n = strlen(a);
    u32 g = x2_galloc((u32)(2 * n + 2));
    for (size_t i = 0; i <= n; i++) WR16(g + 2 * (u32)i, (u8)a[i]);
    return g;
}
static u32 wcmdln(void) {
    static u32 s;
    if (!s) s = wstr_new("game.exe");
    return s;
}
static void d_wcmdln(X2Cpu *c) { /* data: wchar_t *_wcmdln */
    u32 v = x2_galloc(4);
    WR32(v, wcmdln());
    c->eax = v;
}
static void d_huge(X2Cpu *c) { /* data: double _HUGE */
    u32 v = x2_galloc(8);
    double inf = HUGE_VAL;
    memcpy(X2P(v), &inf, 8);
    c->eax = v;
}
static void c_wgetmainargs(X2Cpu *c) {
    static u32 argv, envp;
    if (!argv) {
        argv = x2_galloc(8);
        WR32(argv, wcmdln());
        WR32(argv + 4, 0);
        envp = x2_galloc(4);
        WR32(envp, 0);
    }
    WR32(ARG(0), 1);
    WR32(ARG(1), argv);
    WR32(ARG(2), envp);
    RET(0);
}
static void c_terminate(X2Cpu *c) { (void)c; x2_fatal("std::terminate called"); }
static void c_purecall(X2Cpu *c) { (void)c; x2_fatal("pure virtual function call"); }
static void c_throw(X2Cpu *c) { x2_fatal("C++ exception thrown (_CxxThrowException(%#x, %#x)): exceptions are not dispatched", ARG(0), ARG(1)); }
static void c_wcscat_s(X2Cpu *c) { /* (dst, size, src) */
    u32 d = ARG(0), n = 0, s = ARG(2);
    while (RD16(d + 2 * n)) n++;
    for (u32 i = 0;; i++) {
        u16 ch = RD16(s + 2 * i);
        if (n + i >= ARG(1)) { if (ARG(1)) WR16(d, 0); RET(34); return; } /* index n+i must fit */
        WR16(d + 2 * (n + i), ch);
        if (!ch) break;
    }
    RET(0);
}
/* a UTF-16 format as a narrow one (UTF-8, for vformat_x with wout), its %s as wide strings */
static char *wfmt(u32 w) {
    u32 n = 0;
    while (RD16(w + 2 * n)) n++;
    char *f = malloc(3 * (size_t)n + 1);
    bool in = false;
    size_t j = 0;
    for (u32 i = 0; i < n; i++) {
        u32 u = RD16(w + 2 * i);
        if (u >= 0x80) { in = false; j += utf8_unit(f + j, u); continue; }
        char ch = (char)u;
        if (in && strchr("diouxXcCeEfgGaApnsS", ch)) { in = false; if (ch == 's') ch = 'S'; else if (ch == 'S') ch = 's'; else if (ch == 'c') ch = 'C'; else if (ch == 'C') ch = 'c'; }
        else if (ch == '%') in = !in;
        f[j++] = ch;
    }
    f[j] = 0;
    return f;
}
/* UTF-8 from vformat_x(wout) back to UTF-16 code units; returns their number */
static size_t utf8_units(const char *s, size_t len, u16 *out) {
    size_t n = 0;
    for (size_t i = 0; i < len;) {
        u8 b = (u8)s[i];
        u32 u;
        if (b >= 0xE0 && i + 2 < len) u = (u32)(b & 15) << 12 | (u32)((u8)s[i + 1] & 63) << 6 | ((u8)s[i + 2] & 63), i += 3;
        else if (b >= 0xC0 && i + 1 < len) u = (u32)(b & 31) << 6 | ((u8)s[i + 1] & 63), i += 2;
        else u = b, i++;
        out[n++] = (u16)u;
    }
    return n;
}
static u32 put_wide(u32 dst, const char *s, size_t len, u32 cap) {
    u16 *w = malloc((len + 1) * sizeof *w);
    len = utf8_units(s, len, w);
    if (cap && len >= cap) len = cap - 1;
    for (size_t i = 0; i < len; i++) WR16(dst + 2 * (u32)i, w[i]);
    WR16(dst + 2 * (u32)len, 0);
    free(w);
    return (u32)len;
}
void x2_wvsprintfW(X2Cpu *c) { /* user32 wvsprintfW(buf, fmt, va): at most 1024 characters */
    size_t n;
    char *f = wfmt(ARG(1)), *s = vformat_x(f, ARG(2), &n, true);
    RET(put_wide(ARG(0), s, n, 1025));
    free(s), free(f);
}
static void c_vsnwprintf_s(X2Cpu *c) { /* (buf, size, count, fmt, va) */
    size_t n;
    char *f = wfmt(ARG(3)), *s = vformat_x(f, ARG(4), &n, true);
    u32 cap = ARG(1), cnt = ARG(2);
    u16 *w = malloc((n + 1) * sizeof *w);
    size_t units = utf8_units(s, n, w); /* counts are in characters */
    if (cnt != 0xFFFFFFFFu && units > cnt) units = cnt;
    u32 keep = units >= cap ? (cap ? cap - 1 : 0) : (u32)units;
    for (u32 i = 0; i < keep && cap; i++) WR16(ARG(0) + 2 * i, w[i]);
    if (cap) WR16(ARG(0) + 2 * keep, 0);
    RET(units >= cap ? (u32)-1 : (u32)units);
    free(w), free(s), free(f);
}
static void snprintf_s_common(X2Cpu *c, u32 buf, u32 cap, u32 cnt, u32 fmt, u32 ap) {
    size_t n;
    char *s = vformat(GSTR(fmt), ap, &n);
    if (cnt != 0xFFFFFFFFu && n > cnt) n = cnt;
    if (n >= cap) { if (cap) put_guest(buf, s, cap - 1, cap); RET((u32)-1); }
    else RET(put_guest(buf, s, n, cap));
    free(s);
}
static void c_vsnprintf_s(X2Cpu *c) { snprintf_s_common(c, ARG(0), ARG(1), ARG(2), ARG(3), ARG(4)); }
static void c_snprintf_s(X2Cpu *c) { snprintf_s_common(c, ARG(0), ARG(1), ARG(2), ARG(3), c->esp + 20); }
static void c_vsprintf_s(X2Cpu *c) { snprintf_s_common(c, ARG(0), ARG(1), 0xFFFFFFFFu, ARG(2), ARG(3)); }
static void c_vsnprintf(X2Cpu *c) { /* (buf, count, fmt, va): -1 when it does not fit */
    size_t n;
    char *s = vformat(GSTR(ARG(2)), ARG(3), &n);
    u32 cnt = ARG(1);
    if (n > cnt) { memcpy(X2P(ARG(0)), s, cnt); RET((u32)-1); }
    else { memcpy(X2P(ARG(0)), s, n); if (n < cnt) WR8(ARG(0) + (u32)n, 0); RET((u32)n); }
    free(s);
}
static void c_snprintf(X2Cpu *c) {
    size_t n;
    char *s = vformat(GSTR(ARG(2)), c->esp + 16, &n);
    u32 cnt = ARG(1);
    if (n > cnt) { memcpy(X2P(ARG(0)), s, cnt); RET((u32)-1); }
    else { memcpy(X2P(ARG(0)), s, n); if (n < cnt) WR8(ARG(0) + (u32)n, 0); RET((u32)n); }
    free(s);
}
static void c_vscprintf(X2Cpu *c) {
    size_t n;
    free(vformat(GSTR(ARG(0)), ARG(1), &n));
    RET((u32)n);
}
static void c_printf_s(X2Cpu *c) { c_printf(c); }
static void c_fprintf(X2Cpu *c) { /* (FILE*, fmt, ...): the game's logs, shown with -vv */
    size_t n;
    char *s = vformat(GSTR(ARG(1)), c->esp + 12, &n);
    if (n && s[n - 1] == '\n') s[n - 1] = 0;
    X2_TRACE("guest fprintf: %s", s);
    RET(n);
    free(s);
}
static void c_mbsrchr(X2Cpu *c) {
    char *s = GSTR(ARG(0)), *r = strrchr(s, (int)ARG(1));
    RET(r ? ARG(0) + (u32)(r - s) : 0);
}
static void c_strrchr(X2Cpu *c) { c_mbsrchr(c); }
static void c_strchr(X2Cpu *c) {
    char *s = GSTR(ARG(0)), *r = strchr(s, (int)(char)ARG(1));
    RET(r ? ARG(0) + (u32)(r - s) : 0);
}
static void c_memchr(X2Cpu *c) {
    u8 *s = X2P(ARG(0)), *r = memchr(s, (int)(u8)ARG(1), ARG(2));
    RET(r ? ARG(0) + (u32)(r - s) : 0);
}
static void c_strpbrk(X2Cpu *c) {
    char *s = GSTR(ARG(0)), *r = strpbrk(s, GSTR(ARG(1)));
    RET(r ? ARG(0) + (u32)(r - s) : 0);
}
static void c_strcspn(X2Cpu *c) { RET((u32)strcspn(GSTR(ARG(0)), GSTR(ARG(1)))); }
static void c_strcoll(X2Cpu *c) { RET((u32)strcmp(GSTR(ARG(0)), GSTR(ARG(1)))); }
static void c_memcmp(X2Cpu *c) { RET((u32)memcmp(X2P(ARG(0)), X2P(ARG(1)), ARG(2))); }
static void c_memmove(X2Cpu *c) { memmove(X2P(ARG(0)), X2P(ARG(1)), ARG(2)); RET(ARG(0)); }
static void c_memcpy_s(X2Cpu *c) { /* (dst, dstsize, src, count) */
    if (ARG(3) > ARG(1)) { if (ARG(1)) memset(X2P(ARG(0)), 0, ARG(1)); RET(34); return; }
    memmove(X2P(ARG(0)), X2P(ARG(2)), ARG(3));
    RET(0);
}
static void c_strncpy_s(X2Cpu *c) { /* (dst, size, src, count) */
    const char *s = GSTR(ARG(2));
    size_t n = strlen(s);
    if (ARG(3) != 0xFFFFFFFFu && n > ARG(3)) n = ARG(3);
    if (n >= ARG(1)) {
        if (ARG(3) == 0xFFFFFFFFu && ARG(1)) { n = ARG(1) - 1; }
        else { if (ARG(1)) WR8(ARG(0), 0); RET(34); return; }
    }
    memmove(X2P(ARG(0)), s, n);
    WR8(ARG(0) + (u32)n, 0);
    RET(0);
}
static void to_radix(char *out, unsigned long long v, int radix, bool neg) {
    char tmp[72];
    int k = 0;
    do { int d = (int)(v % (unsigned)radix); tmp[k++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); v /= (unsigned)radix; } while (v);
    int o = 0;
    if (neg) out[o++] = '-';
    while (k) out[o++] = tmp[--k];
    out[o] = 0;
}
static void c_i64toa_s(X2Cpu *c) { /* (u64 value, buf, size, radix) */
    long long v = (long long)((u64)ARG(0) | (u64)ARG(1) << 32);
    char t[72];
    int radix = (int)ARG(4);
    if (radix == 10 && v < 0) to_radix(t, (unsigned long long)-v, 10, true);
    else to_radix(t, (unsigned long long)v, radix ? radix : 10, false);
    RET(strlen(t) < ARG(3) ? (put_guest(ARG(2), t, strlen(t), ARG(3)), 0u) : 34u);
}
static void c_ui64toa_s(X2Cpu *c) {
    char t[72];
    to_radix(t, (u64)ARG(0) | (u64)ARG(1) << 32, ARG(4) ? (int)ARG(4) : 10, false);
    RET(strlen(t) < ARG(3) ? (put_guest(ARG(2), t, strlen(t), ARG(3)), 0u) : 34u);
}
static void c_itoa_s(X2Cpu *c) { /* (int value, buf, size, radix) */
    s32 v = (s32)ARG(0);
    char t[40];
    int radix = ARG(3) ? (int)ARG(3) : 10;
    if (radix == 10 && v < 0) to_radix(t, (unsigned long long)-(long long)v, 10, true);
    else to_radix(t, (u32)v, radix, false);
    RET(strlen(t) < ARG(2) ? (put_guest(ARG(1), t, strlen(t), ARG(2)), 0u) : 34u);
}
static void c_strtoui64(X2Cpu *c) {
    char *s = GSTR(ARG(0)), *end;
    unsigned long long v = strtoull(s, &end, (int)ARG(2));
    if (ARG(1)) WR32(ARG(1), ARG(0) + (u32)(end - s));
    c->edx = (u32)(v >> 32);
    RET((u32)v);
}
static void c_atoi64(X2Cpu *c) {
    long long v = atoll(GSTR(ARG(0)));
    c->edx = (u32)((u64)v >> 32);
    RET((u32)v);
}
static void c_atof(X2Cpu *c) { FPUSH(atof(GSTR(ARG(0)))); }
static void c_modf(X2Cpu *c) { /* (double x, double *ip) */
    double ip, f = modf(darg(c, 0), &ip);
    memcpy(X2P(ARG(2)), &ip, 8);
    FPUSH(f);
}
static void c_ldexp(X2Cpu *c) { FPUSH(ldexp(darg(c, 0), (int)ARG(2))); }
static void c_frexp(X2Cpu *c) {
    int e;
    double m = frexp(darg(c, 0), &e);
    WR32(ARG(2), (u32)e);
    FPUSH(m);
}
static void c_setlocale(X2Cpu *c) {
    static u32 cl;
    if (!cl) cl = gstr_new("C");
    RET(cl);
}
static void c_nop0(X2Cpu *c) { (void)c; }
#define CTYPE(name) static void c_##name(X2Cpu *c) { RET((u32)name((int)(u8)ARG(0))); }
CTYPE(isdigit) CTYPE(isspace) CTYPE(isalnum) CTYPE(isalpha) CTYPE(iscntrl) CTYPE(ispunct) CTYPE(isupper)
CTYPE(islower) CTYPE(isxdigit) CTYPE(tolower) CTYPE(toupper)
static u32 rand_state = 1;
static void c_srand(X2Cpu *c) { rand_state = ARG(0); }
static void c_rand(X2Cpu *c) { rand_state = rand_state * 214013u + 2531011u; RET((rand_state >> 16) & 0x7fff); }
static void c_getenv(X2Cpu *c) { (void)c; RET(0); }
static void c_time64(X2Cpu *c) {
    u64 t = (u64)time(NULL);
    if (ARG(0)) { WR32(ARG(0), (u32)t); WR32(ARG(0) + 4, (u32)(t >> 32)); }
    c->edx = (u32)(t >> 32);
    RET((u32)t);
}
static void c_clock(X2Cpu *c) { RET((u32)(x2_time_ns() / 1000000ull)); }
#define MATHCI(name, expr) static void c_CI##name(X2Cpu *c) { double x = ST(0); ST(0) = (expr); }
MATHCI(log10, log10(x)) MATHCI(exp, exp(x)) MATHCI(log, log(x)) MATHCI(tanh, tanh(x)) MATHCI(cosh, cosh(x)) MATHCI(sinh, sinh(x))
static void c_exc_what(X2Cpu *c) { u32 w = RD32(c->ecx + 4); RET(w ? w : 0); }
static void c_exc_ctor(X2Cpu *c) { /* thiscall std::exception(): {vtable, what, doFree} */
    WR32(c->ecx + 4, 0);
    WR32(c->ecx + 8, 0);
    RET(c->ecx);
}
static void c_exc_ctor_str(X2Cpu *c) { /* (const char * const &) */
    WR32(c->ecx + 4, RD32(ARG(0)));
    WR32(c->ecx + 8, 0);
    RET(c->ecx);
}
static void c_exc_copy(X2Cpu *c) {
    WR32(c->ecx + 4, RD32(ARG(0) + 4));
    WR32(c->ecx + 8, 0);
    RET(c->ecx);
}
static void c_exc_dtor(X2Cpu *c) { (void)c; }
static void c_invalid_parameter(X2Cpu *c) { (void)c; x2_log("msvcrt: invalid parameter"); }
static void c_delete_array(X2Cpu *c) { c_delete(c); }
/* ---- more MSVCR90 (Chaos Code): time, stdio odds and ends ---- */
static void tm_to_guest(u32 g, const struct tm *t) {
    const int v[9] = {t->tm_sec, t->tm_min, t->tm_hour, t->tm_mday, t->tm_mon, t->tm_year, t->tm_wday, t->tm_yday, t->tm_isdst};
    for (int i = 0; i < 9; i++) WR32(g + 4 * i, (u32)v[i]);
}
static void tm_from_guest(u32 g, struct tm *t) {
    memset(t, 0, sizeof *t);
    t->tm_sec = (int)RD32(g), t->tm_min = (int)RD32(g + 4), t->tm_hour = (int)RD32(g + 8);
    t->tm_mday = (int)RD32(g + 12), t->tm_mon = (int)RD32(g + 16), t->tm_year = (int)RD32(g + 20);
    t->tm_wday = (int)RD32(g + 24), t->tm_yday = (int)RD32(g + 28), t->tm_isdst = (int)RD32(g + 32);
}
static void time64_tm(X2Cpu *c, bool local) {
    static u32 g;
    if (!g) g = x2_galloc(36);
    time_t t = (time_t)(((u64)RD32(ARG(0) + 4) << 32) | RD32(ARG(0)));
    struct tm tm;
    if (!(local ? localtime_r(&t, &tm) : gmtime_r(&t, &tm))) { RET(0); return; }
    tm_to_guest(g, &tm);
    RET(g);
}
static void c_localtime64(X2Cpu *c) { time64_tm(c, true); }
static void c_gmtime64(X2Cpu *c) { time64_tm(c, false); }
static void c_mktime64(X2Cpu *c) {
    struct tm tm;
    tm_from_guest(ARG(0), &tm);
    s64 t = (s64)mktime(&tm);
    tm_to_guest(ARG(0), &tm);
    c->eax = (u32)t;
    c->edx = (u32)((u64)t >> 32);
}
static void c_difftime64(X2Cpu *c) {
    s64 a = (s64)(((u64)ARG(1) << 32) | ARG(0)), b = (s64)(((u64)ARG(3) << 32) | ARG(2));
    FPUSH((double)(a - b));
}
static void c_strftime(X2Cpu *c) { /* (buf, max, fmt, tm) */
    struct tm tm;
    tm_from_guest(ARG(3), &tm);
    char out[1024];
    size_t n = strftime(out, sizeof out, GSTR(ARG(2)), &tm);
    if (n + 1 > ARG(1)) { RET(0); return; }
    memcpy(X2P(ARG(0)), out, n + 1);
    RET(n);
}
static u32 iob;
static void c_iob_func(X2Cpu *c) {
    if (!iob) iob = x2_galloc(3 * 32);
    RET(iob);
}
static void c_fgets(X2Cpu *c) {
    FILE *f = host_file(ARG(2));
    char *b = malloc(ARG(1) + 1);
    char *r = f && (s32)ARG(1) > 0 ? fgets(b, (int)ARG(1), f) : NULL;
    if (r) memcpy(X2P(ARG(0)), b, strlen(b) + 1);
    free(b);
    RET(r ? ARG(0) : 0);
}
static void c_fputs(X2Cpu *c) {
    FILE *f = host_file(ARG(1));
    if (f) { RET(fputs(GSTR(ARG(0)), f) < 0 ? (u32)-1 : 0); return; }
    X2_TRACE("guest fputs: %s", GSTR(ARG(0))); /* stdout / stderr */
    RET(0);
}
static void c_getc(X2Cpu *c) { FILE *f = host_file(ARG(0)); RET(f ? (u32)getc(f) : (u32)-1); }
static void c_ungetc(X2Cpu *c) { FILE *f = host_file(ARG(1)); RET(f ? (u32)ungetc((int)ARG(0), f) : (u32)-1); }
static void c_ferror(X2Cpu *c) { FILE *f = host_file(ARG(0)); RET(f ? (u32)ferror(f) : 0); }
static void c_clearerr(X2Cpu *c) { FILE *f = host_file(ARG(0)); if (f) clearerr(f); }
static void c_ret0(X2Cpu *c) { RET(0); }
static void c_retm1(X2Cpu *c) { RET((u32)-1); }
static void c_rename(X2Cpu *c) {
    char a[1100], b[1100];
    x2_host_path(GSTR(ARG(0)), a, sizeof a);
    x2_host_path(GSTR(ARG(1)), b, sizeof b);
    RET(rename(a, b) ? (u32)-1 : 0);
}
static void c_localeconv(X2Cpu *c) {
    static u32 g;
    if (!g) {
        g = x2_galloc(64);
        u32 dot = gstr_new("."), empty = gstr_new("");
        WR32(g, dot);
        for (u32 i = 4; i < 40; i += 4) WR32(g + i, empty);
        memset(X2P(g + 40), 0x7f, 8); /* CHAR_MAX: unavailable */
    }
    RET(g);
}
static void c_system(X2Cpu *c) {
    x2_log("system(\"%s\") refused", ARG(0) ? GSTR(ARG(0)) : "");
    RET((u32)-1);
}


/* ---- MSVCR90 (The Rumble Fish 2) ------------------------------------------------------ */
#include <sys/stat.h>
#include <wctype.h>
MATH1(sin, sin(x))
MATH1(cos, cos(x))
MATH1(asin, asin(x))
MATH1(acos, acos(x))
MATH1(fabs, fabs(x))
MATH1(log10_d, log10(x))
static void c_atan2_d(X2Cpu *c) { FPUSH(atan2(darg(c, 0), darg(c, 2))); }
static void c_abs(X2Cpu *c) { RET((u32)abs((s32)ARG(0))); }
static void c_finite(X2Cpu *c) { RET(isfinite(darg(c, 0)) != 0); }
static void c_isnan_d(X2Cpu *c) { RET(isnan(darg(c, 0)) != 0); }
static void c_fpclass(X2Cpu *c) { /* _FPCLASS_* */
    double x = darg(c, 0);
    int neg = signbit(x) != 0;
    switch (fpclassify(x)) {
    case FP_NAN: RET(2); break;
    case FP_INFINITE: RET(neg ? 4 : 0x200); break;
    case FP_ZERO: RET(neg ? 0x20 : 0x40); break;
    case FP_SUBNORMAL: RET(neg ? 0x10 : 0x80); break;
    default: RET(neg ? 8 : 0x100); break;
    }
}
static void c_ftol(X2Cpu *c) { /* ST0 -> edx:eax, truncated */
    u64 v = (u64)(long long)ST(0);
    FPOP();
    c->edx = (u32)(v >> 32);
    RET((u32)v);
}
static void c_controlfp(X2Cpu *c) { RET(0x9001F); }
static void c_aligned_malloc(X2Cpu *c) { /* (size, alignment): the block's address is kept below */
    u32 a = ARG(1) < 4 ? 4 : ARG(1);
    u32 raw = x2_heap_alloc(heap(), ARG(0) + a + 4, false);
    if (!raw) { RET(0); return; }
    u32 p = (raw + 4 + a - 1) / a * a;
    WR32(p - 4, raw);
    RET(p);
}
static void c_aligned_free(X2Cpu *c) {
    if (ARG(0)) x2_heap_free(heap(), RD32(ARG(0) - 4));
}
static void set_errno(int e) { /* the guest's errno (MSVC's ENOENT, EACCES and EEXIST are the host's) */
    if (!errno_var) errno_var = x2_galloc(4);
    WR32(errno_var, (u32)e);
}
static void c_access(X2Cpu *c) {
    char hp[1100];
    x2_host_path(GSTR(ARG(0)), hp, sizeof hp);
    int r = access(hp, 0);
    if (r) set_errno(errno);
    RET(r ? (u32)-1 : 0);
}
static void c_mkdir(X2Cpu *c) {
    char hp[1100];
    x2_host_path(GSTR(ARG(0)), hp, sizeof hp);
#ifdef _WIN32
    int r = mkdir(hp);
#else
    int r = mkdir(hp, 0777);
#endif
    if (r) set_errno(errno);
    RET((u32)r);
}
static void c_fileno(X2Cpu *c) {
    for (int i = 0; i < MAX_FILES; i++)
        if (ARG(0) && files[i].guest == ARG(0)) { RET((u32)i + 3); return; }
    RET((u32)-1);
}
static void c_filelength(X2Cpu *c) {
    u32 i = ARG(0) - 3;
    if (i >= MAX_FILES || !files[i].host) { RET((u32)-1); return; }
    long at = ftell(files[i].host);
    fseek(files[i].host, 0, SEEK_END);
    long n = ftell(files[i].host);
    fseek(files[i].host, at, SEEK_SET);
    RET((u32)n);
}
static void c_beginthread(X2Cpu *c) { /* (start, stack, arg) */
    X2Thread *t = x2_thread_create(ARG(0), ARG(2), ARG(1), true);
    x2_thread_resume(t);
    RET(t->handle);
}
static void c_stamp(X2Cpu *c, const char *fmt) { /* _strdate / _strtime: a 9-byte buffer */
    time_t t = time(NULL);
    char s[16];
    strftime(s, sizeof s, fmt, localtime(&t));
    memcpy(X2P(ARG(0)), s, 9);
    RET(ARG(0));
}
static void c_strdate(X2Cpu *c) { c_stamp(c, "%m/%d/%y"); }
static void c_strtime(X2Cpu *c) { c_stamp(c, "%H:%M:%S"); }
static void c_strdup(X2Cpu *c) {
    u32 n = (u32)strlen(GSTR(ARG(0))) + 1, p = x2_heap_alloc(heap(), n, false);
    if (p) memcpy(X2P(p), X2P(ARG(0)), n);
    RET(p);
}
static u32 wlen(u32 p) {
    u32 n = 0;
    while (RD16(p + 2 * n)) n++;
    return n;
}
static void c_wcslen(X2Cpu *c) { RET(wlen(ARG(0))); }
static void c_wcscat(X2Cpu *c) {
    u32 n = wlen(ARG(0));
    memmove(X2P(ARG(0) + 2 * n), X2P(ARG(1)), 2 * (wlen(ARG(1)) + 1));
    RET(ARG(0));
}
static void c_wcscpy_s(X2Cpu *c) { /* (dst, size, src) */
    u32 n = wlen(ARG(2)) + 1;
    if (n > ARG(1)) { if (ARG(1)) WR16(ARG(0), 0); RET(34); return; }
    memmove(X2P(ARG(0)), X2P(ARG(2)), 2 * n);
    RET(0);
}
static void c_wcstoul(X2Cpu *c) { /* (s, end, base) */
    char a[64];
    u32 i = 0;
    for (; i < sizeof a - 1 && RD16(ARG(0) + 2 * i); i++) a[i] = RD16(ARG(0) + 2 * i) < 128 ? (char)RD16(ARG(0) + 2 * i) : '?';
    a[i] = 0;
    char *e;
    u32 v = (u32)strtoul(a, &e, (int)ARG(2));
    if (ARG(1)) WR32(ARG(1), ARG(0) + 2 * (u32)(e - a));
    RET(v);
}
static void c_mbstowcs(X2Cpu *c) { /* (wide, bytes, count) */
    u32 n = (u32)strlen(GSTR(ARG(1)));
    if (!ARG(0)) { RET(n); return; }
    u32 i = 0;
    for (; i < ARG(2) && i < n; i++) WR16(ARG(0) + 2 * i, RD8(ARG(1) + i));
    if (i < ARG(2)) WR16(ARG(0) + 2 * i, 0);
    RET(i);
}
static void c_wcstombs(X2Cpu *c) { /* (bytes, wide, count) */
    u32 n = wlen(ARG(1));
    if (!ARG(0)) { RET(n); return; }
    u32 i = 0;
    for (; i < ARG(2) && i < n; i++) WR8(ARG(0) + i, (u8)RD16(ARG(1) + 2 * i));
    if (i < ARG(2)) WR8(ARG(0) + i, 0);
    RET(i);
}
static void c_mb_cur_max(X2Cpu *c) { RET(1); }
static void c_iswalpha(X2Cpu *c) { RET(iswalpha(ARG(0) & 0xffff) != 0); }
static void c_iswdigit(X2Cpu *c) { RET(iswdigit(ARG(0) & 0xffff) != 0); }
static void c_iswpunct(X2Cpu *c) { RET(iswpunct(ARG(0) & 0xffff) != 0); }
static void c_iswspace(X2Cpu *c) { RET(iswspace(ARG(0) & 0xffff) != 0); }
static void d_argc(X2Cpu *c) {
    u32 v = x2_galloc(4);
    WR32(v, 1);
    c->eax = v;
}
static void d_argv(X2Cpu *c) {
    u32 v = x2_galloc(4), a = x2_galloc(8);
    WR32(a, cmdline());
    WR32(a + 4, 0);
    WR32(v, a);
    c->eax = v;
}
/* dynamic_cast through MSVC's RTTI: vtable[-1] = complete object locator, whose class
 * descriptor lists every base with its offset */
static void c_rtti_cast(X2Cpu *c) { /* (obj, vfdelta, source type, target type, is_reference) */
    u32 obj = ARG(0), target = ARG(3);
    if (!obj) { RET(0); return; }
    u32 col = RD32(RD32(obj) - 4);
    u32 full = obj - RD32(col + 4);
    if (RD32(col + 8)) full -= RD32(obj - RD32(col + 8));
    u32 chd = RD32(col + 0x10), n = RD32(chd + 8), bases = RD32(chd + 0xc);
    for (u32 i = 0; i < n; i++) {
        u32 b = RD32(bases + 4 * i), type = RD32(b);
        if (type != target && strcmp(GSTR(type + 8), GSTR(target + 8))) continue;
        u32 r = full + RD32(b + 8);
        s32 pdisp = (s32)RD32(b + 0xc);
        if (pdisp >= 0) r += (u32)pdisp + RD32(RD32(full + (u32)pdisp) + RD32(b + 0x10));
        RET(r);
        return;
    }
    if (ARG(4)) x2_fatal("dynamic_cast<T&> failed (std::bad_cast)");
    RET(0);
}

const X2Hle x2_hle_msvcrt[] = {
    {"malloc", c_malloc, -1}, {"calloc", c_calloc, -1}, {"realloc", c_realloc, -1}, {"free", c_free, -1},
    {"??2@YAPAXI@Z", c_new, -1}, {"??3@YAXPAX@Z", c_delete, -1}, {"memset", c_memset, -1},
    {"memcpy", c_memcpy, -1}, {"strlen", c_strlen, -1}, {"strcmp", c_strcmp, -1}, {"strncmp", c_strncmp, -1},
    {"_stricmp", c_stricmp, -1}, {"_strnicmp", c_strnicmp, -1}, {"strcpy", c_strcpy, -1},
    {"strcpy_s", c_strcpy_s, -1}, {"strncpy", c_strncpy, -1}, {"strcat", c_strcat, -1},
    {"strncat", c_strncat, -1}, {"strstr", c_strstr, -1}, {"strtok", c_strtok, -1}, {"atoi", c_atoi, -1},
    {"strtoul", c_strtoul, -1}, {"strtod", c_strtod, -1}, {"strerror", c_strerror, -1},
    {"_ismbblead", c_ismbblead, -1}, {"_splitpath", c_splitpath, -1},
    {"atan", c_atan, -1}, {"tan", c_tan, -1}, {"sqrt", c_sqrt, -1}, {"ceil", c_ceil, -1},
    {"floor", c_floor, -1}, {"pow", c_pow, -1}, {"_CIsin", c_CIsin, -1}, {"_CIcos", c_CIcos, -1},
    {"_CItan", c_CItan, -1}, {"_CIsqrt", c_CIsqrt, -1}, {"_CIatan", c_CIatan, -1}, {"_CIasin", c_CIasin, -1},
    {"_CIacos", c_CIacos, -1}, {"_CIpow", c_CIpow, -1}, {"_CIatan2", c_CIatan2, -1}, {"_CIfmod", c_CIfmod, -1},
    {"sprintf", c_sprintf, -1}, {"vsprintf", c_vsprintf, -1}, {"sprintf_s", c_sprintf_s, -1},
    {"printf", c_printf, -1}, {"sscanf", c_sscanf, -1},
    {"fopen", c_fopen, -1}, {"fclose", c_fclose, -1}, {"fread", c_fread, -1}, {"fwrite", c_fwrite, -1},
    {"fseek", c_fseek, -1}, {"ftell", c_ftell, -1}, {"feof", c_feof, -1}, {"fflush", c_fflush, -1},
    {"remove", c_remove, -1}, {"qsort", c_qsort, -1},
    {"_time32", c_time32, -1}, {"_ctime32", c_ctime32, -1}, {"_sleep", c_sleep, -1},
    {"_beginthreadex", c_beginthreadex, -1}, {"_endthreadex", c_endthreadex, -1},
    {"_initterm", c_initterm, -1}, {"_initterm_e", c_initterm_e, -1}, {"__getmainargs", c_getmainargs, -1},
    {"_acmdln", d_acmdln, X2_HLE_DATA}, {"_wcmdln", d_wcmdln, X2_HLE_DATA}, {"_HUGE", d_huge, X2_HLE_DATA}, {"_adjust_fdiv", d_adjust_fdiv, X2_HLE_DATA},
    {"__p__commode", c_p_commode, -1}, {"__p__fmode", c_p_fmode, -1}, {"_errno", c_errno, -1},
    {"_configthreadlocale", c_zero, -1}, {"__setusermatherr", c_nop, -1}, {"__set_app_type", c_nop, -1},
    {"_encode_pointer", c_identity, -1}, {"_decode_pointer", c_identity, -1}, {"_crt_debugger_hook", c_nop, -1},
    {"_CRT_RTC_INITW", c_zero, -1}, {"_controlfp_s", c_controlfp_s, -1}, {"_lock", c_lock, -1},
    {"_unlock", c_lock, -1}, {"_onexit", c_onexit, -1}, {"__dllonexit", c_dllonexit, -1},
    {"_cexit", c_nop, -1}, {"_exit", c_exit, -1}, {"exit", c_exit, -1}, {"_amsg_exit", c_amsg_exit, -1},
    {"_invoke_watson", c_invoke_watson, -1}, {"_XcptFilter", c_zero, -1},
    {"_setjmp3", c_setjmp3, -1}, {"longjmp", c_longjmp, -1},
    {"__CxxFrameHandler3", c_eh_handler, -1}, {"_except_handler3", c_eh_handler, -1},
    {"_except_handler4_common", c_eh_handler, -1},
    /* MSVCR90 */
    {"?_type_info_dtor_internal_method@type_info@@QAEXXZ", c_nop0, -1}, {"?terminate@@YAXXZ", c_terminate, -1},
    {"_purecall", c_purecall, -1}, {"_CxxThrowException", c_throw, -1}, {"__wgetmainargs", c_wgetmainargs, -1},
    {"wcscat_s", c_wcscat_s, -1}, {"_vsnwprintf_s", c_vsnwprintf_s, -1}, {"_vsnprintf_s", c_vsnprintf_s, -1},
    {"_snprintf_s", c_snprintf_s, -1}, {"vsprintf_s", c_vsprintf_s, -1}, {"_vsnprintf", c_vsnprintf, -1},
    {"_snprintf", c_snprintf, -1}, {"_vscprintf", c_vscprintf, -1}, {"printf_s", c_printf_s, -1},
    {"fprintf", c_fprintf, -1}, {"_mbsrchr", c_mbsrchr, -1}, {"strrchr", c_strrchr, -1}, {"strchr", c_strchr, -1},
    {"memchr", c_memchr, -1}, {"strpbrk", c_strpbrk, -1}, {"strcspn", c_strcspn, -1}, {"strcoll", c_strcoll, -1},
    {"memcmp", c_memcmp, -1}, {"memmove", c_memmove, -1}, {"memcpy_s", c_memcpy_s, -1}, {"memmove_s", c_memcpy_s, -1},
    {"strncpy_s", c_strncpy_s, -1}, {"_i64toa_s", c_i64toa_s, -1}, {"_ui64toa_s", c_ui64toa_s, -1},
    {"_itoa_s", c_itoa_s, -1}, {"_strtoui64", c_strtoui64, -1}, {"_atoi64", c_atoi64, -1}, {"atof", c_atof, -1},
    {"modf", c_modf, -1}, {"ldexp", c_ldexp, -1}, {"frexp", c_frexp, -1}, {"setlocale", c_setlocale, -1},
    {"isdigit", c_isdigit, -1}, {"isspace", c_isspace, -1}, {"isalnum", c_isalnum, -1}, {"isalpha", c_isalpha, -1},
    {"iscntrl", c_iscntrl, -1}, {"ispunct", c_ispunct, -1}, {"isupper", c_isupper, -1}, {"islower", c_islower, -1},
    {"isxdigit", c_isxdigit, -1}, {"tolower", c_tolower, -1}, {"toupper", c_toupper, -1},
    {"_localtime64", c_localtime64, -1}, {"_gmtime64", c_gmtime64, -1}, {"_mktime64", c_mktime64, -1},
    {"_difftime64", c_difftime64, -1}, {"strftime", c_strftime, -1}, {"__iob_func", c_iob_func, -1},
    {"fgets", c_fgets, -1}, {"fputs", c_fputs, -1}, {"getc", c_getc, -1}, {"ungetc", c_ungetc, -1},
    {"ferror", c_ferror, -1}, {"clearerr", c_clearerr, -1}, {"setvbuf", c_ret0, -1}, {"rename", c_rename, -1},
    {"localeconv", c_localeconv, -1}, {"system", c_system, -1}, {"_popen", c_ret0, -1}, {"_pclose", c_retm1, -1},
    {"tmpfile", c_ret0, -1}, {"tmpnam", c_ret0, -1}, {"freopen", c_ret0, -1},
    {"srand", c_srand, -1}, {"rand", c_rand, -1}, {"getenv", c_getenv, -1}, {"_time64", c_time64, -1},
    {"clock", c_clock, -1}, {"_CIlog10", c_CIlog10, -1}, {"_CIexp", c_CIexp, -1}, {"_CIlog", c_CIlog, -1},
    {"_CItanh", c_CItanh, -1}, {"_CIcosh", c_CIcosh, -1}, {"_CIsinh", c_CIsinh, -1},
    {"?what@exception@std@@UBEPBDXZ", c_exc_what, -1}, {"??0exception@std@@QAE@XZ", c_exc_ctor, -1},
    {"??0exception@std@@QAE@ABQBD@Z", c_exc_ctor_str, 1}, {"??0exception@std@@QAE@ABV01@@Z", c_exc_copy, 1},
    {"??1exception@std@@UAE@XZ", c_exc_dtor, -1}, {"_invalid_parameter_noinfo", c_invalid_parameter, -1},
    {"??_V@YAXPAX@Z", c_delete_array, -1}, {"__CxxFrameHandler", c_eh_handler, -1},
    {"sin", c_sin, -1},
    {"cos", c_cos, -1},
    {"asin", c_asin, -1},
    {"acos", c_acos, -1},
    {"fabs", c_fabs, -1},
    {"log10", c_log10_d, -1},
    {"atan2", c_atan2_d, -1},
    {"abs", c_abs, -1},
    {"_finite", c_finite, -1},
    {"_isnan", c_isnan_d, -1},
    {"_fpclass", c_fpclass, -1},
    {"_ftol", c_ftol, -1},
    {"_controlfp", c_controlfp, -1},
    {"_aligned_malloc", c_aligned_malloc, -1},
    {"_aligned_free", c_aligned_free, -1},
    {"_access", c_access, -1},
    {"_mkdir", c_mkdir, -1},
    {"_fileno", c_fileno, -1},
    {"_filelength", c_filelength, -1},
    {"_beginthread", c_beginthread, -1},
    {"_strdate", c_strdate, -1},
    {"_strtime", c_strtime, -1},
    {"_strdup", c_strdup, -1},
    {"wcslen", c_wcslen, -1},
    {"wcscat", c_wcscat, -1},
    {"wcscpy_s", c_wcscpy_s, -1},
    {"wcstoul", c_wcstoul, -1},
    {"mbstowcs", c_mbstowcs, -1},
    {"wcstombs", c_wcstombs, -1},
    {"___mb_cur_max_func", c_mb_cur_max, -1},
    {"iswalpha", c_iswalpha, -1},
    {"iswdigit", c_iswdigit, -1},
    {"iswpunct", c_iswpunct, -1},
    {"iswspace", c_iswspace, -1},
    {"__RTDynamicCast", c_rtti_cast, -1},
    {"__argc", d_argc, X2_HLE_DATA}, {"__argv", d_argv, X2_HLE_DATA},
    {NULL, NULL, 0},
};
