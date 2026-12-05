/* gdi32: the font calls Scaleform's system-font provider makes, backed by the
 * host font backend (font.h). GetGlyphOutlineW produces GDI's GGO_NATIVE
 * TrueType outline records (TTPOLYGONHEADER + TTPOLYCURVE). */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../core.h"
#include "../font.h"

#define GDI_ERROR 0xFFFFFFFFu
#define GGO_METRICS 0
#define GGO_NATIVE 2
#define TT_POLYGON_TYPE 24
#define TT_PRIM_LINE 1
#define TT_PRIM_QSPLINE 2

typedef struct {
    X2Font *font;
    s32 height, weight;
    char face[128];
} Font;

#define MAX_FONTS 256
#define FONT_BASE 0x00030000u
static Font fonts[MAX_FONTS];
static u32 selected; /* the font last selected, into any DC */
/* Window DCs (GetDC): each its own, as Windows gives one per GetDC until ReleaseDC; each keeps its
   font. Ikaruga takes one DC per font (P Gothic 23 for its texts, Gothic 31 for others) and draws
   its glyphs through them: with one shared DC every glyph came from the last font, too big for the
   23-pixel cells of its glyph texture, and the letters cut into each other. */
#define WIN_DC_BASE 0x00020020u
#define WIN_DCS 16
static bool win_dc_used[WIN_DCS];
static u32 win_dc_font[WIN_DCS];
static int win_dc(u32 dc) {
    u32 i = (dc - WIN_DC_BASE) / 4;
    return dc >= WIN_DC_BASE && (dc - WIN_DC_BASE) % 4 == 0 && i < WIN_DCS ? (int)i : -1;
}
u32 x2_gdi_get_dc(void) {
    for (u32 i = 0; i < WIN_DCS; i++)
        if (!win_dc_used[i]) {
            win_dc_used[i] = true, win_dc_font[i] = 0;
            return WIN_DC_BASE + 4 * i;
        }
    return WIN_DC_BASE; /* all taken: share the first */
}
void x2_gdi_release_dc(u32 dc) {
    int i = win_dc(dc);
    if (i >= 0) win_dc_used[i] = false, win_dc_font[i] = 0;
}
/* the font a DC draws with: its own if it is a window DC that selected one, else the last selected */
static u32 dc_font(u32 dc) {
    int i = win_dc(dc);
    return i >= 0 && win_dc_font[i] ? win_dc_font[i] : selected;
}
static pthread_mutex_t gdi_lock = PTHREAD_MUTEX_INITIALIZER;

static Font *font_of(u32 h) {
    if (h < FONT_BASE + 4 || (h - FONT_BASE) % 4) return NULL;
    u32 i = (h - FONT_BASE) / 4 - 1;
    return i < MAX_FONTS && fonts[i].font ? &fonts[i] : NULL;
}

static void utf16_to_utf8(u32 w, char *out, size_t n) {
    size_t k = 0;
    for (; w && RD16(w) && k + 4 < n; w += 2) {
        u32 ch = RD16(w);
        if (ch < 0x80) out[k++] = (char)ch;
        else if (ch < 0x800) { out[k++] = (char)(0xC0 | ch >> 6); out[k++] = (char)(0x80 | (ch & 0x3F)); }
        else { out[k++] = (char)(0xE0 | ch >> 12); out[k++] = (char)(0x80 | (ch >> 6 & 0x3F)); out[k++] = (char)(0x80 | (ch & 0x3F)); }
    }
    out[k] = 0;
}

static void EnumFontFamiliesExW(X2Cpu *c) {
    u32 lf = ARG(1), proc = ARG(2), lparam = ARG(3);
    char face[128];
    utf16_to_utf8(lf ? lf + 28 : 0, face, sizeof face);
    /* every face is "available": the backend maps it onto a system font */
    u32 elf = x2_galloc(348 + 128), ntm = x2_galloc(128);
    memcpy(X2P(elf), X2P(lf), 92);
    for (u32 i = 0; i < 32 && RD16(lf + 28 + 2 * i); i++) WR16(elf + 92 + 2 * i, RD16(lf + 28 + 2 * i));
    WR32(ntm, 16);                 /* tmHeight */
    WR32(ntm + 28, 400);           /* tmWeight */
    WR8(ntm + 55, 0x06);           /* tmPitchAndFamily: TMPF_VECTOR | TMPF_TRUETYPE */
    WR8(ntm + 56, 128);            /* tmCharSet: SHIFTJIS */
    X2_TRACE("EnumFontFamiliesExW(\"%s\") -> one TrueType face", face);
    u32 r = x2_guest_call(c, proc, 4, elf, ntm, 4 /* TRUETYPE_FONTTYPE */, lparam);
    x2_heap_free(0, elf);
    x2_heap_free(0, ntm);
    RET(r);
}

/* CreateFontW(height, width, escapement, orientation, weight, italic, underline,
 *             strikeout, charset, outprec, clipprec, quality, pitch, face) */
/* a font handle for LOGFONT's height (negative: character height, positive: cell height),
 * weight and face; 0 without a host font */
static u32 create_font(s32 height, s32 weight, const char *face) {
    float em = height < 0 ? (float)-height : height > 0 ? (float)height : 16.0f;
    X2Font *f = x2_font_open(face, weight ? weight : 400, em);
    if (f && height > 0) { /* positive height = cell height: rescale to that */
        X2FontMetrics m;
        x2_font_metrics(f, &m);
        float cell = m.ascent + m.descent;
        if (cell > 0) {
            x2_font_close(f);
            f = x2_font_open(face, weight ? weight : 400, em * em / cell);
        }
    }
    if (!f) {
        x2_log("CreateFont(\"%s\"): no host font", face);
        return 0;
    }
    pthread_mutex_lock(&gdi_lock);
    u32 h = 0;
    for (u32 i = 0; i < MAX_FONTS; i++)
        if (!fonts[i].font) {
            fonts[i] = (Font){f, height, weight, ""};
            snprintf(fonts[i].face, sizeof fonts[i].face, "%s", face);
            h = FONT_BASE + 4 * (i + 1);
            break;
        }
    pthread_mutex_unlock(&gdi_lock);
    if (!h) x2_font_close(f);
    X2_TRACE("CreateFont(height %d, weight %d, \"%s\") -> %08x", height, weight, face, h);
    return h;
}
static void CreateFontW(X2Cpu *c) {
    char face[128];
    utf16_to_utf8(ARG(13), face, sizeof face);
    RET(create_font((s32)ARG(0), (s32)ARG(4), face));
}
/* (LOGFONTA *): lfHeight at 0, lfWeight at 16, lfFaceName CHAR[32] at 28 */
static void CreateFontIndirectA(X2Cpu *c) {
    char face[33];
    snprintf(face, sizeof face, "%.32s", GSTR(ARG(0) + 28));
    RET(create_font((s32)RD32(ARG(0)), (s32)RD32(ARG(0) + 16), face));
}

/* DIB sections (statically linked D3DX9 font of Yatagarasu: glyphs drawn by ExtTextOutW into a
   32-bit DIB, then copied to a texture). One memory DC: the last bitmap selected is the target. */
typedef struct { u32 bits, w, h, bpp, pitch; bool top_down, used; } Dib;
#define MAX_DIBS 64
#define DIB_BASE 0x00060000u
static Dib dibs[MAX_DIBS];
static u32 selected_dib;
static Dib *dib_of(u32 h) {
    if (h < DIB_BASE + 4 || (h - DIB_BASE) % 4) return NULL;
    u32 i = (h - DIB_BASE) / 4 - 1;
    return i < MAX_DIBS && dibs[i].used ? &dibs[i] : NULL;
}
static void SelectObject(X2Cpu *c) {
    u32 obj = ARG(1);
    if (dib_of(obj)) {
        u32 prev = selected_dib;
        selected_dib = obj;
        RET(prev ? prev : 0x00040000u + 21);
        return;
    }
    int i = win_dc(ARG(0));
    u32 prev = i >= 0 && win_dc_font[i] ? win_dc_font[i] : selected;
    if (font_of(obj)) {
        selected = obj;
        if (i >= 0) win_dc_font[i] = obj;
    }
    RET(prev ? prev : FONT_BASE);
}
static void DeleteObject(X2Cpu *c) {
    Dib *d = dib_of(ARG(0));
    if (d) {
        x2_heap_free(0, d->bits);
        d->used = false;
        if (selected_dib == ARG(0)) selected_dib = 0;
        RET(1);
        return;
    }
    pthread_mutex_lock(&gdi_lock);
    Font *f = font_of(ARG(0));
    if (f) {
        x2_font_close(f->font);
        f->font = NULL;
        if (selected == ARG(0)) selected = 0;
        for (u32 i = 0; i < WIN_DCS; i++)
            if (win_dc_font[i] == ARG(0)) win_dc_font[i] = 0;
    }
    pthread_mutex_unlock(&gdi_lock);
    RET(1);
}

/* TEXTMETRICW of the selected font into tm (57 bytes) */
static bool text_metrics(u32 font, u32 tm) {
    memset(X2P(tm), 0, 57);
    Font *f = font_of(font);
    if (!f) return false;
    X2FontMetrics m;
    x2_font_metrics(f->font, &m);
    s32 asc = (s32)ceilf(m.ascent), desc = (s32)ceilf(m.descent);
    WR32(tm, (u32)(asc + desc));             /* tmHeight */
    WR32(tm + 4, (u32)asc);
    WR32(tm + 8, (u32)desc);
    WR32(tm + 12, 0);                        /* tmInternalLeading */
    WR32(tm + 16, (u32)(s32)ceilf(m.leading));
    WR32(tm + 20, (u32)(s32)ceilf(m.avg_width));
    WR32(tm + 24, (u32)(s32)ceilf(m.max_width));
    WR32(tm + 28, (u32)(f->weight ? f->weight : 400));
    WR32(tm + 36, 96);                       /* tmDigitizedAspectX/Y */
    WR32(tm + 40, 96);
    WR16(tm + 44, 0x20);                     /* tmFirstChar */
    WR16(tm + 46, 0xFFFC);                   /* tmLastChar */
    WR16(tm + 48, 0x30FB);                   /* tmDefaultChar */
    WR16(tm + 50, 0x20);                     /* tmBreakChar */
    WR8(tm + 55, 0x06);                      /* TMPF_VECTOR | TMPF_TRUETYPE */
    WR8(tm + 56, 128);                       /* SHIFTJIS_CHARSET */
    return true;
}
static void GetTextMetricsW(X2Cpu *c) {
    RET(text_metrics(dc_font(ARG(0)), ARG(1)));
}
/* TEXTMETRICA: the W form with byte-sized characters (tmFirstChar .. tmBreakChar at 44-47, the
   flag bytes from 48) */
static void GetTextMetricsA(X2Cpu *c) {
    static u32 scratch;
    if (!scratch) scratch = x2_galloc(64);
    u32 tm = ARG(1);
    u8 w[57];
    bool ok = text_metrics(dc_font(ARG(0)), scratch);
    memcpy(w, X2P(scratch), sizeof w);
    memcpy(X2P(tm), w, 44);
    WR8(tm + 44, 0x20), WR8(tm + 45, 0xFF), WR8(tm + 46, 0x3F), WR8(tm + 47, 0x20); /* first last default break */
    memcpy(X2P(tm + 48), w + 52, 5);
    WR8(tm + 52, 0); /* ANSI_CHARSET */
    RET(ok);
}

static void GetKerningPairsW(X2Cpu *c) { RET(0); }

/* ---- GGO_NATIVE outline builder ------------------------------------------- */
typedef struct {
    u8 *buf;
    size_t len, cap;
    size_t header; /* offset of the current TTPOLYGONHEADER, or SIZE_MAX */
} Outline;

static void put(Outline *o, const void *p, size_t n) {
    if (o->len + n > o->cap) {
        o->cap = (o->cap + n) * 2;
        o->buf = realloc(o->buf, o->cap);
    }
    memcpy(o->buf + o->len, p, n);
    o->len += n;
}
static void put_fixed(Outline *o, float v) {
    s32 f = (s32)lrintf(v * 65536.0f);
    put(o, &f, 4);
}
static void close_contour(Outline *o) {
    if (o->header == (size_t)-1) return;
    u32 cb = (u32)(o->len - o->header);
    memcpy(o->buf + o->header, &cb, 4);
    o->header = (size_t)-1;
}
static void path_cb(void *ud, char op, float x1, float y1, float x2, float y2) {
    Outline *o = ud;
    u16 type, n;
    switch (op) {
        case 'M': {
            close_contour(o);
            o->header = o->len;
            u32 zero = 0, t = TT_POLYGON_TYPE;
            put(o, &zero, 4); /* cb, patched on close */
            put(o, &t, 4);
            put_fixed(o, x1);
            put_fixed(o, y1);
            break;
        }
        case 'L':
            type = TT_PRIM_LINE; n = 1;
            put(o, &type, 2); put(o, &n, 2);
            put_fixed(o, x1); put_fixed(o, y1);
            break;
        case 'Q':
            type = TT_PRIM_QSPLINE; n = 2;
            put(o, &type, 2); put(o, &n, 2);
            put_fixed(o, x1); put_fixed(o, y1);
            put_fixed(o, x2); put_fixed(o, y2);
            break;
        case 'Z':
            close_contour(o);
            break;
    }
}

/* GetGlyphOutlineW(hdc, ch, format, GLYPHMETRICS*, cbBuffer, pvBuffer, MAT2*) */
static void GetGlyphOutlineW(X2Cpu *c) {
    u32 ch = ARG(1), fmt = ARG(2) & 0xFF, gmp = ARG(3), cb = ARG(4), buf = ARG(5);
    Font *f = font_of(dc_font(ARG(0)));
    /* GGO_BITMAP (1) and GGO_GRAY2/4/8 (4/5/6): rasterized glyphs */
    if (f && (fmt == 1 || (fmt >= 4 && fmt <= 6))) {
        int w, h, ox, oy;
        float adv;
        pthread_mutex_lock(&gdi_lock);
        u8 *px = x2_font_raster(f->font, ch, &w, &h, &ox, &oy, &adv);
        pthread_mutex_unlock(&gdi_lock);
        if (!px) { /* a blank glyph (a space): no bitmap, 0 bytes, as Windows answers; games
                      allocate what the size query returns (KOF 2002 UM: GDI_ERROR -> bad_alloc) */
            X2GlyphMetrics gm = {0};
            pthread_mutex_lock(&gdi_lock);
            x2_font_glyph(f->font, ch, &gm, NULL, NULL);
            pthread_mutex_unlock(&gdi_lock);
            if (gmp) {
                memset(X2P(gmp), 0, 20);
                WR16(gmp + 16, (u16)(s16)lrintf(gm.advance));
            }
            RET(0);
            return;
        }
        if (gmp) {
            WR32(gmp, (u32)w); WR32(gmp + 4, (u32)h);
            WR32(gmp + 8, (u32)ox); WR32(gmp + 12, (u32)oy);
            WR16(gmp + 16, (u16)(s16)lrintf(adv)); WR16(gmp + 18, 0);
        }
        u32 levels = fmt == 4 ? 4 : fmt == 5 ? 16 : 64;
        u32 pitch = fmt == 1 ? ((u32)w + 31) / 32 * 4 : ((u32)w + 3) & ~3u;
        u32 need = pitch * (u32)h;
        if (!buf || !cb) { free(px); RET(need); return; }
        if (cb < need) { free(px); RET(GDI_ERROR); return; }
        memset(X2P(buf), 0, need);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                u8 v = px[y * w + x];
                if (fmt == 1) {
                    if (v >= 128) WR8(buf + (u32)y * pitch + (u32)x / 8, (u8)(RD8(buf + (u32)y * pitch + (u32)x / 8) | (0x80 >> (x % 8))));
                } else {
                    WR8(buf + (u32)y * pitch + (u32)x, (u8)((v * levels + 127) / 255));
                }
            }
        free(px);
        RET(need);
        return;
    }
    if (!f || (fmt != GGO_NATIVE && fmt != GGO_METRICS)) {
        static int warned;
        if (!warned++) x2_log("GetGlyphOutlineW: format %u or font unsupported", ARG(2));
        RET(GDI_ERROR);
        return;
    }
    Outline o = {NULL, 0, 0, (size_t)-1};
    X2GlyphMetrics gm;
    pthread_mutex_lock(&gdi_lock);
    bool ok = x2_font_glyph(f->font, ch, &gm, fmt == GGO_NATIVE ? path_cb : NULL, &o);
    pthread_mutex_unlock(&gdi_lock);
    close_contour(&o);
    if (!ok) { free(o.buf); RET(GDI_ERROR); return; }
    X2_TRACE("GetGlyphOutlineW(U+%04X, fmt %u, font %08x): advance %.2f, box %.2f %.2f %.2f %.2f, %zu bytes", ch, fmt,
             selected, gm.advance, gm.bbox_x, gm.bbox_y, gm.bbox_w, gm.bbox_h, o.len);
    if (gmp) {
        WR32(gmp, (u32)(s32)ceilf(gm.bbox_w > 0 ? gm.bbox_w : 1));
        WR32(gmp + 4, (u32)(s32)ceilf(gm.bbox_h > 0 ? gm.bbox_h : 1));
        WR32(gmp + 8, (u32)(s32)floorf(gm.bbox_x));
        WR32(gmp + 12, (u32)(s32)ceilf(gm.bbox_y + gm.bbox_h));
        WR16(gmp + 16, (u16)(s16)lrintf(gm.advance));
        WR16(gmp + 18, 0);
    }
    if (fmt == GGO_METRICS) { free(o.buf); RET(1); return; }
    u32 need = (u32)o.len;
    if (!buf || !cb) { free(o.buf); RET(need); return; }
    if (cb < need) { free(o.buf); RET(GDI_ERROR); return; }
    memcpy(X2P(buf), o.buf, need);
    free(o.buf);
    RET(need);
}

/* the screen is a 1920x1080, 32-bit, 96 dpi, 60 Hz display */
/* window-DC text (a debug overlay the D3D picture covers): accepted, not drawn */
static u32 text_color = 0, bk_color = 0x00FFFFFFu;
static void SetBkColor(X2Cpu *c) { u32 o = bk_color; bk_color = ARG(1); X2_TRACE("gdi: SetBkColor %06x dc %08x", ARG(1), ARG(0)); RET(o); }
static void SetTextColor(X2Cpu *c) { u32 o = text_color; text_color = ARG(1); X2_TRACE("gdi: SetTextColor %06x dc %08x", ARG(1), ARG(0)); RET(o); }
static void TextOutA(X2Cpu *c) { RET(1); }
/* The character code is in the ANSI code page: Latin-1 = Unicode under 1252; under 932 (cp932.c) a
   Shift-JIS code, one byte or lead << 8 | trail (KOF 2002 UM's boot screen) */
static void GetGlyphOutlineA(X2Cpu *c) {
    if (x2_acp() == 932 && ARG(1) >= 0x80) {
        u32 u = x2_cp932_char(ARG(1) & 0xFFFF);
        WR32(c->esp + 8, u ? u : '?'); /* ARG(1): stdcall arguments are the callee's */
    }
    GetGlyphOutlineW(c);
}
static void CreateFontA(X2Cpu *c) { RET(0x00040040u); }
static void GetDeviceCaps(X2Cpu *c) {
    switch (ARG(1)) {
        case 8: RET(1920); break;   /* HORZRES */
        case 10: RET(1080); break;  /* VERTRES */
        case 12: RET(32); break;    /* BITSPIXEL */
        case 14: RET(1); break;     /* PLANES */
        case 88: case 90: RET(96); break; /* LOGPIXELSX/Y */
        case 116: RET(60); break;   /* VREFRESH */
        case 117: RET(1920); break; /* DESKTOPHORZRES */
        case 118: RET(1080); break; /* DESKTOPVERTRES */
        default: RET(0); break;
    }
}
static void GetStockObject(X2Cpu *c) { RET(0x00040000u + ARG(0)); }

/* memory DCs and bitmap queries (icon / cursor handling for a window D3D covers):
 * a DC handle, and no bitmap data */
static void CreateCompatibleDC(X2Cpu *c) { RET(0x00050050u); }
static void DeleteDC(X2Cpu *c) { RET(1); }
void GetObjectW(X2Cpu *c);
/* a DIB section: as GetObjectW; a font: LOGFONTA (60 bytes, the face as stored); others: 0 */
static void GetObjectA(X2Cpu *c) {
    if (font_of(ARG(0)) && ARG(2)) {
        Font *f = font_of(ARG(0));
        u8 lf[60] = {0};
        s32 height = f->height, weight = f->weight ? f->weight : 400;
        memcpy(lf, &height, 4);
        memcpy(lf + 16, &weight, 4);
        lf[23] = 1;
        snprintf((char *)lf + 28, 32, "%s", f->face);
        u32 n = ARG(1) < 60 ? ARG(1) : 60;
        memcpy(X2P(ARG(2)), lf, n);
        RET(n);
        return;
    }
    GetObjectW(c);
}
static void GetDIBits(X2Cpu *c) { RET(0); }

/* (file, flags, reserved): a private font file. Text uses the system fonts by face name
   (font_*.c), so the file is not loaded; a face it named falls back to a system font. */
static void AddFontResourceExA(X2Cpu *c) {
    x2_log("gdi: font file %s not loaded (system fonts stand in)", GSTR(ARG(0)));
    RET(1);
}
static void RemoveFontResourceExA(X2Cpu *c) { RET(1); }
/* (LOGFONTW *): lfHeight 0, lfWeight 16, lfFaceName WCHAR[32] at 28 */
static void CreateFontIndirectW(X2Cpu *c) {
    char face[128];
    utf16_to_utf8(ARG(0) + 28, face, sizeof face);
    RET(create_font((s32)RD32(ARG(0)), (s32)RD32(ARG(0) + 16), face));
}
/* (hdc, BITMAPINFO *, usage, void **bits, section, offset) */
static void CreateDIBSection(X2Cpu *c) {
    u32 bi = ARG(1);
    s32 w = (s32)RD32(bi + 4), h = (s32)RD32(bi + 8);
    u32 bpp = RD16(bi + 14);
    if (w <= 0 || !h || (bpp != 32 && bpp != 24 && bpp != 8 && bpp != 1)) {
        x2_log("gdi: CreateDIBSection %dx%d %u bpp not supported", w, h, bpp);
        RET(0);
        return;
    }
    for (u32 i = 0; i < MAX_DIBS; i++)
        if (!dibs[i].used) {
            Dib *d = &dibs[i];
            d->w = (u32)w, d->h = (u32)(h < 0 ? -h : h), d->bpp = bpp, d->top_down = h < 0;
            d->pitch = ((d->w * bpp + 31) / 32) * 4;
            d->bits = x2_galloc(d->pitch * d->h);
            memset(X2P(d->bits), 0, d->pitch * d->h);
            d->used = true;
            if (ARG(3)) WR32(ARG(3), d->bits);
            X2_TRACE("gdi: CreateDIBSection %ux%u %u bpp -> %08x bits %08x into %08x", d->w, d->h, bpp, DIB_BASE + 4 * (i + 1), d->bits, ARG(3));
            RET(DIB_BASE + 4 * (i + 1));
            return;
        }
    RET(0);
}
/* (handle, size, out): LOGFONTW for a font, DIBSECTION / BITMAP for a DIB */
void GetObjectW(X2Cpu *c) {
    u32 h = ARG(0), n = ARG(1), out = ARG(2);
    Font *f = font_of(h);
    if (f) {
        if (!out) { RET(92); return; }
        u8 lf[92] = {0};
        s32 height = f->height, weight = f->weight ? f->weight : 400;
        memcpy(lf, &height, 4);
        memcpy(lf + 16, &weight, 4);
        lf[23] = 1; /* DEFAULT_CHARSET */
        for (int i = 0; i < 31 && f->face[i]; i++) lf[28 + 2 * i] = (u8)f->face[i];
        memcpy(X2P(out), lf, n < 92 ? n : 92);
        RET(n < 92 ? n : 92);
        return;
    }
    Dib *d = dib_of(h);
    if (d) {
        u32 sz = n >= 84 ? 84 : 24;
        if (!out) { RET(sz); return; }
        memset(X2P(out), 0, sz);
        WR32(out + 4, d->w), WR32(out + 8, d->h), WR32(out + 12, d->pitch);
        WR16(out + 16, 1), WR16(out + 18, (u16)d->bpp), WR32(out + 20, d->bits);
        if (sz == 84) { /* BITMAPINFOHEADER after BITMAP */
            WR32(out + 24, 40), WR32(out + 28, d->w), WR32(out + 32, d->top_down ? (u32)-(s32)d->h : d->h);
            WR16(out + 36, 1), WR16(out + 38, (u16)d->bpp), WR32(out + 44, d->pitch * d->h);
        }
        RET(sz);
        return;
    }
    RET(0);
}
static void SetMapMode(X2Cpu *c) { RET(1); /* MM_TEXT */ }
static void GetMapMode(X2Cpu *c) { RET(1); }
static u32 text_align = 0;
static void SetTextAlign(X2Cpu *c) { u32 o = text_align; text_align = ARG(1); RET(o); }
static void SetBkMode(X2Cpu *c) { RET(2); }
static void GetFontLanguageInfo(X2Cpu *c) { RET(0); }
static void MoveToEx(X2Cpu *c) { X2_TRACE("gdi: MoveToEx %d %d", ARG(1), ARG(2)); if (ARG(3)) { WR32(ARG(3), 0); WR32(ARG(3) + 4, 0); } RET(1); }
static float advance_of(Font *f, u32 ch) {
    X2GlyphMetrics gm = {0};
    x2_font_glyph(f->font, ch, &gm, NULL, NULL);
    return gm.advance;
}
/* (hdc, str, count, max extent, GCP_RESULTSW *, flags): glyph "indices" are the characters
   themselves (ExtTextOutW and GetCharABCWidthsI read them back the same way) */
static void GetCharacterPlacementW(X2Cpu *c) {
    u32 str = ARG(1), n = ARG(2), r = ARG(4);
    Font *f = font_of(dc_font(ARG(0)));
    if (!f) { RET(0); return; }
    X2FontMetrics m;
    pthread_mutex_lock(&gdi_lock);
    x2_font_metrics(f->font, &m);
    u32 order = r ? RD32(r + 8) : 0, dx = r ? RD32(r + 12) : 0, caret = r ? RD32(r + 16) : 0;
    u32 glyphs = r ? RD32(r + 24) : 0, nmax = r ? RD32(r + 28) : n;
    float x = 0;
    for (u32 i = 0; i < n && i < nmax; i++) {
        u32 ch = RD16(str + 2 * i);
        s32 a = (s32)lrintf(advance_of(f, ch));
        if (order) WR32(order + 4 * i, i);
        if (dx) WR32(dx + 4 * i, (u32)a);
        if (caret) WR32(caret + 4 * i, (u32)(s32)lrintf(x));
        if (glyphs) WR16(glyphs + 2 * i, (u16)ch);
        x += (float)a;
    }
    pthread_mutex_unlock(&gdi_lock);
    if (r) { WR32(r + 28, n < nmax ? n : nmax); WR32(r + 32, n); }
    X2_TRACE("gdi: GetCharacterPlacementW n %u flags %x first %04x glyphs %08x nmax %u", n, ARG(5), n ? RD16(str) : 0, glyphs, nmax);
    s32 hgt = (s32)ceilf(m.ascent + m.descent);
    RET(((u32)hgt << 16) | ((u32)(s32)lrintf(x) & 0xFFFF));
}
/* (hdc, ANSI str, count in bytes, max extent, GCP_RESULTSA *, flags): D3DX's DrawTextA (Yatagarasu's
   texts). The string is decoded in the ANSI code page (932: a Shift-JIS lead byte takes the next
   one); the glyph "indices" are the Unicode characters, as GetCharacterPlacementW gives; dx, order
   and caret are per glyph too. Left as it was, D3DX read its own text bytes
   back as glyph indices and every glyph came out blank. */
static void GetCharacterPlacementA(X2Cpu *c) {
    u32 str = ARG(1), n = ARG(2), r = ARG(4);
    Font *f = font_of(dc_font(ARG(0)));
    if (!f) { RET(0); return; }
    X2FontMetrics m;
    pthread_mutex_lock(&gdi_lock);
    x2_font_metrics(f->font, &m);
    u32 order = r ? RD32(r + 8) : 0, dx = r ? RD32(r + 12) : 0, caret = r ? RD32(r + 16) : 0;
    u32 glyphs = r ? RD32(r + 24) : 0, nmax = r ? RD32(r + 28) : n;
    bool sjis = x2_acp() == 932;
    float x = 0;
    u32 ng = 0;
    for (u32 i = 0; i < n; i++) {
        u32 b = RD8(str + i), ch = b, len = 1;
        if (sjis && ((b >= 0x81 && b <= 0x9F) || (b >= 0xE0 && b <= 0xFC)) && i + 1 < n) {
            ch = x2_cp932_char(b << 8 | RD8(str + i + 1));
            len = 2;
        } else if (sjis && b >= 0x80) {
            ch = x2_cp932_char(b);
        }
        if (!ch) ch = '?';
        s32 a = (s32)lrintf(advance_of(f, ch));
        if (ng < nmax) { /* one entry per glyph, as D3DX reads them back (per byte, every other
                            kanji got no advance and two were drawn on top of each other) */
            if (order) WR32(order + 4 * ng, ng);
            if (dx) WR32(dx + 4 * ng, (u32)a);
            if (caret) WR32(caret + 4 * ng, (u32)(s32)lrintf(x));
            if (glyphs) WR16(glyphs + 2 * ng, (u16)ch);
            ng++;
        }
        x += (float)a;
        i += len - 1;
    }
    pthread_mutex_unlock(&gdi_lock);
    if (r) { WR32(r + 28, ng); WR32(r + 32, n); }
    X2_TRACE("gdi: GetCharacterPlacementA n %u first %02x -> %u glyphs", n, n ? RD8(str) : 0, ng);
    s32 hgt = (s32)ceilf(m.ascent + m.descent);
    RET(((u32)hgt << 16) | ((u32)(s32)lrintf(x) & 0xFFFF));
}
/* (hdc, first, count, indices or NULL, ABC *) */
static void GetCharABCWidthsI(X2Cpu *c) {
    u32 first = ARG(1), n = ARG(2), idx = ARG(3), out = ARG(4);
    Font *f = font_of(dc_font(ARG(0)));
    if (!f) { RET(0); return; }
    pthread_mutex_lock(&gdi_lock);
    for (u32 i = 0; i < n; i++) {
        u32 ch = idx ? RD16(idx + 2 * i) : first + i;
        X2GlyphMetrics gm = {0};
        x2_font_glyph(f->font, ch, &gm, NULL, NULL);
        s32 adv = (s32)lrintf(gm.advance), a = 0, b = adv > 0 ? adv : 1;
        if (gm.bbox_w > 0) { /* black box: B >= 1 as on Windows (the game sizes its glyph cells with A + B) */
            a = (s32)floorf(gm.bbox_x);
            if (a < 0) a = 0; /* combining marks: A + B must stay > 0, glyphs are drawn at x = 0 */
            b = (s32)ceilf(gm.bbox_x + gm.bbox_w) - a;
            if (b < 1) b = 1;
        }
        WR32(out + 12 * i, (u32)a), WR32(out + 12 * i + 4, (u32)b), WR32(out + 12 * i + 8, (u32)(adv - a - b));
        X2_TRACE("gdi: GetCharABCWidthsI %04x -> %d %d %d", ch, a, b, adv - a - b);
    }
    pthread_mutex_unlock(&gdi_lock);
    RET(1);
}
/* (hdc, first, count, indices or NULL, INT *) */
static void GetCharWidthI(X2Cpu *c) {
    Font *f = font_of(dc_font(ARG(0)));
    if (!f) { RET(0); return; }
    pthread_mutex_lock(&gdi_lock);
    for (u32 i = 0; i < ARG(2); i++)
        WR32(ARG(4) + 4 * i, (u32)(s32)lrintf(advance_of(f, ARG(3) ? RD16(ARG(3) + 2 * i) : ARG(1) + i)));
    pthread_mutex_unlock(&gdi_lock);
    RET(1);
}
/* (hdc, GLYPHSET *): one range, U+0020 to U+FFFF */
static void GetFontUnicodeRanges(X2Cpu *c) {
    u32 g = ARG(1);
    if (g) {
        WR32(g, 20), WR32(g + 4, 0), WR32(g + 8, 0xFFE0), WR32(g + 12, 1);
        WR16(g + 16, 0x20), WR16(g + 18, 0xFFDF);
    }
    RET(20);
}
static void GetTextExtentPoint32W(X2Cpu *c) {
    Font *f = font_of(dc_font(ARG(0)));
    float x = 0;
    X2FontMetrics m = {0};
    pthread_mutex_lock(&gdi_lock);
    if (f) {
        x2_font_metrics(f->font, &m);
        for (u32 i = 0; i < ARG(2); i++) x += advance_of(f, RD16(ARG(1) + 2 * i));
    }
    pthread_mutex_unlock(&gdi_lock);
    WR32(ARG(3), (u32)(s32)lrintf(x));
    WR32(ARG(3) + 4, (u32)(s32)ceilf(m.ascent + m.descent));
    RET(f != NULL);
}
static void put_px(Dib *d, s32 x, s32 y, u32 rgb, u8 cov) {
    if (x < 0 || y < 0 || (u32)x >= d->w || (u32)y >= d->h || d->bpp < 24) return;
    u32 row = d->top_down ? (u32)y : d->h - 1 - (u32)y;
    u32 a = d->bits + row * d->pitch + (u32)x * (d->bpp / 8);
    for (int k = 0; k < 3; k++) { /* B G R from COLORREF 0x00BBGGRR, blended over what is there */
        u8 fg = (u8)(rgb >> (8 * (2 - k))), bg = RD8(a + (u32)k);
        WR8(a + (u32)k, (u8)((fg * cov + bg * (255 - cov)) / 255));
    }
}
/* (hdc, x, y, options, RECT *, str, count, dx *) into the selected DIB */
static void ExtTextOutW(X2Cpu *c) {
    s32 x = (s32)ARG(1), y = (s32)ARG(2);
    X2_TRACE("gdi: ExtTextOutW %d %d opt %x n %u ch %04x", x, y, ARG(3), ARG(6), ARG(6) ? RD16(ARG(5)) : 0);
    u32 opt = ARG(3), rect = ARG(4), str = ARG(5), n = ARG(6), dxs = ARG(7);
    Dib *d = dib_of(selected_dib);
    Font *f = font_of(dc_font(ARG(0)));
    if (!d || !f) { RET(1); return; }
    if ((opt & 2) && rect) /* ETO_OPAQUE */
        for (s32 yy = (s32)RD32(rect + 4); yy < (s32)RD32(rect + 12); yy++)
            for (s32 xx = (s32)RD32(rect); xx < (s32)RD32(rect + 8); xx++) put_px(d, xx, yy, bk_color, 255);
    X2FontMetrics m;
    pthread_mutex_lock(&gdi_lock);
    x2_font_metrics(f->font, &m);
    s32 base = (text_align & 24) == 24 ? y : (text_align & 8) ? y - (s32)ceilf(m.descent) : y + (s32)ceilf(m.ascent);
    if ((opt & 2) && !rect) {
        /* ETO_OPAQUE without a rectangle: GDI paints the text's cells with the background colour.
           D3DX's glyph cache draws each glyph so into one cell DIB: without it the glyphs piled up
           into blocks (Yatagarasu's menus and names) */
        /* the cells, and the glyphs' ink where it reaches past them (bearings, accents) */
        float pen = (float)x;
        s32 x0 = x, x1 = x, top = base - (s32)ceilf(m.ascent), bottom = base + (s32)ceilf(m.descent);
        for (u32 i = 0; i < n; i++) {
            X2GlyphMetrics gm = {0};
            x2_font_glyph(f->font, RD16(str + 2 * i), &gm, NULL, NULL);
            float adv = dxs ? (float)(s32)RD32(dxs + 4 * i) : gm.advance;
            s32 l = (s32)floorf(pen + (gm.bbox_w > 0 ? gm.bbox_x : 0)), r = (s32)ceilf(pen + (gm.bbox_w > 0 ? gm.bbox_x + gm.bbox_w : adv));
            if (l < x0) x0 = l;
            if (r > x1) x1 = r;
            if ((s32)ceilf(pen + adv) > x1) x1 = (s32)ceilf(pen + adv);
            pen += adv;
        }
        top -= 1, bottom += 1, x0 -= 1, x1 += 1;
        for (s32 yy = top; yy < bottom; yy++)
            for (s32 xx = x0; xx < x1; xx++) put_px(d, xx, yy, bk_color, 255);
    }
    float pen = (float)x;
    for (u32 i = 0; i < n; i++) {
        u32 ch = RD16(str + 2 * i);
        int w, h, ox, oy;
        float adv = 0;
        u8 *px = x2_font_raster(f->font, ch, &w, &h, &ox, &oy, &adv);
        if (px) {
            for (int yy = 0; yy < h; yy++)
                for (int xx = 0; xx < w; xx++)
                    if (px[yy * w + xx]) put_px(d, (s32)lrintf(pen) + ox + xx, base - oy + yy, text_color, px[yy * w + xx]);
            free(px);
        }
        pen += dxs ? (float)(s32)RD32(dxs + 4 * i) : adv;
    }
    pthread_mutex_unlock(&gdi_lock);
    RET(1);
}
static void ExtTextOutA(X2Cpu *c) { X2_TRACE("gdi: ExtTextOutA"); RET(1); }

const X2Hle x2_hle_gdi32[] = {
    {"CreateFontIndirectW", CreateFontIndirectW, 1},
    {"CreateDIBSection", CreateDIBSection, 6},
    {"GetObjectW", GetObjectW, 3},
    {"SetMapMode", SetMapMode, 2},
    {"GetMapMode", GetMapMode, 1},
    {"SetTextAlign", SetTextAlign, 2},
    {"SetBkMode", SetBkMode, 2},
    {"GetFontLanguageInfo", GetFontLanguageInfo, 1},
    {"MoveToEx", MoveToEx, 4},
    {"GetCharacterPlacementW", GetCharacterPlacementW, 6},
    {"GetCharacterPlacementA", GetCharacterPlacementA, 6},
    {"GetCharABCWidthsI", GetCharABCWidthsI, 5},
    {"GetCharWidthI", GetCharWidthI, 5},
    {"GetFontUnicodeRanges", GetFontUnicodeRanges, 2},
    {"GetTextExtentPoint32W", GetTextExtentPoint32W, 4},
    {"ExtTextOutW", ExtTextOutW, 8},
    {"ExtTextOutA", ExtTextOutA, 8},
    {"AddFontResourceExA", AddFontResourceExA, 3},
    {"RemoveFontResourceExA", RemoveFontResourceExA, 3},
    {"GetDeviceCaps", GetDeviceCaps, 2},
    {"CreateCompatibleDC", CreateCompatibleDC, 1},
    {"DeleteDC", DeleteDC, 1},
    {"GetObjectA", GetObjectA, 3},
    {"GetDIBits", GetDIBits, 7},
    {"SetBkColor", SetBkColor, 2},
    {"SetTextColor", SetTextColor, 2},
    {"TextOutA", TextOutA, 5},
    {"CreateFontA", CreateFontA, 14},
    {"GetStockObject", GetStockObject, 1},
    {"EnumFontFamiliesExW", EnumFontFamiliesExW, 5},
    {"CreateFontW", CreateFontW, 14},
    {"SelectObject", SelectObject, 2},
    {"DeleteObject", DeleteObject, 1},
    {"GetTextMetricsW", GetTextMetricsW, 2},
    {"GetKerningPairsW", GetKerningPairsW, 3},
    {"GetGlyphOutlineW", GetGlyphOutlineW, 7},
    {"CreateFontIndirectA", CreateFontIndirectA, 1},
    {"GetTextMetricsA", GetTextMetricsA, 2},
    {"GetGlyphOutlineA", GetGlyphOutlineA, 7},
    {NULL, NULL, 0},
};
