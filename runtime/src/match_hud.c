/* Pseudos, rangs, avatars et emblèmes pendant un match du lobby (match_hud.h). */
#include "match_hud.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "hud_layout.h"

#define AV 64
#define EW 160
#define EH 60
#define BG_A 128

/* ---- composition ---- */
static void blend(unsigned char *d, unsigned r, unsigned g, unsigned b, unsigned a) {
    unsigned ia = 255 - a;
    d[0] = (unsigned char)((r * a + d[0] * ia) / 255);
    d[1] = (unsigned char)((g * a + d[1] * ia) / 255);
    d[2] = (unsigned char)((b * a + d[2] * ia) / 255);
    d[3] = (unsigned char)(a + d[3] * ia / 255);
}

static unsigned next_cp(const char **s) { /* UTF-8 ; octet invalide = « ? » */
    const unsigned char *c = (const unsigned char *)*s;
    if (c[0] < 0x80) { (*s)++; return c[0]; }
    if ((c[0] & 0xe0) == 0xc0 && (c[1] & 0xc0) == 0x80) { *s += 2; return (unsigned)(c[0] & 0x1f) << 6 | (c[1] & 0x3f); }
    if ((c[0] & 0xf0) == 0xe0 && (c[1] & 0xc0) == 0x80 && (c[2] & 0xc0) == 0x80) {
        *s += 3;
        return (unsigned)(c[0] & 0x0f) << 12 | (unsigned)(c[1] & 0x3f) << 6 | (c[2] & 0x3f);
    }
    if ((c[0] & 0xf8) == 0xf0 && (c[1] & 0xc0) == 0x80 && (c[2] & 0xc0) == 0x80 && (c[3] & 0xc0) == 0x80) {
        *s += 4;
        return (unsigned)(c[0] & 0x07) << 18 | (unsigned)(c[1] & 0x3f) << 12 | (unsigned)(c[2] & 0x3f) << 6 | (c[3] & 0x3f);
    }
    (*s)++;
    return '?';
}

static float cp_adv(HudRasterFn raster, unsigned cp, int fs) {
    int w, h, ox, oy;
    float adv = 0;
    unsigned char *g = raster(cp, fs, &w, &h, &ox, &oy, &adv);
    free(g);
    return adv;
}
static float text_w(HudRasterFn raster, const char *s, int fs) {
    float w = 0;
    while (*s) w += cp_adv(raster, next_cp(&s), fs);
    return w;
}

/* une ligne de texte dans [x0, x1) (coupée avec « … » si trop longue), alignée à droite si right */
static void text_line(unsigned char *px, int bw, int bh, int x0, int x1, int top, int fs, const char *s, unsigned rgb,
                      int right, HudRasterFn raster) {
    if (fs < 4 || x1 <= x0) return;
    float maxw = (float)(x1 - x0), full = text_w(raster, s, fs);
    unsigned cps[64];
    int n = 0;
    float w = 0;
    if (full <= maxw) {
        for (const char *p = s; *p && n < 64;) cps[n++] = next_cp(&p), w = full;
    } else {
        float ew = cp_adv(raster, 0x2026, fs);
        for (const char *p = s; *p && n < 63;) {
            unsigned cp = next_cp(&p);
            float a = cp_adv(raster, cp, fs);
            if (w + a + ew > maxw) break;
            cps[n++] = cp, w += a;
        }
        cps[n++] = 0x2026, w += ew;
    }
    float pen = right == 2 ? (float)x0 + ((float)(x1 - x0) - w) / 2 : right ? (float)x1 - w : (float)x0;
    int base = top + fs * 8 / 10;
    unsigned r = rgb >> 16 & 255, g = rgb >> 8 & 255, b = rgb & 255;
    for (int i = 0; i < n; i++) {
        int gw, gh, ox, oy;
        float adv = 0;
        unsigned char *cov = raster(cps[i], fs, &gw, &gh, &ox, &oy, &adv);
        if (cov) {
            for (int y = 0; y < gh; y++)
                for (int x = 0; x < gw; x++) {
                    int X = (int)pen + ox + x, Y = base - oy + y;
                    if (X < x0 || X >= x1 || Y < 0 || Y >= bh || !cov[y * gw + x]) continue;
                    blend(px + ((size_t)Y * (size_t)bw + (size_t)X) * 4, r, g, b, cov[y * gw + x]);
                }
            free(cov);
        }
        pen += adv;
    }
}

static void avatar(unsigned char *px, int bw, int x, int y, int a, const unsigned char *av) {
    for (int yy = 0; yy < a; yy++)
        for (int xx = 0; xx < a; xx++) {
            unsigned char *d = px + ((size_t)(y + yy) * (size_t)bw + (size_t)(x + xx)) * 4;
            if (xx < 2 || yy < 2 || xx >= a - 2 || yy >= a - 2) { d[0] = 214, d[1] = 168, d[2] = 60, d[3] = 255; continue; }
            const unsigned char *s = av + ((size_t)(yy * AV / a) * AV + (size_t)(xx * AV / a)) * 4;
            d[0] = s[0], d[1] = s[1], d[2] = s[2], d[3] = 255;
        }
}
static void emblem(unsigned char *px, int bw, int x, int y, int ew, int eh, const unsigned char *em) {
    for (int yy = 0; yy < eh; yy++)
        for (int xx = 0; xx < ew; xx++) {
            const unsigned char *s = em + ((size_t)(yy * EH / eh) * EW + (size_t)(xx * EW / ew)) * 4;
            if (s[3]) blend(px + ((size_t)(y + yy) * (size_t)bw + (size_t)(x + xx)) * 4, s[0], s[1], s[2], s[3]);
        }
}

void hud_compose_block(unsigned char *px, int w, int h, const X2Hud *s, int side, int stacked, HudRasterFn raster) {
    for (int i = 0; i < w * h; i++) px[4 * i] = px[4 * i + 1] = px[4 * i + 2] = 0, px[4 * i + 3] = BG_A;
    if (stacked == 2) { /* colonne étroite (bandes du Deck) : avatar, emblème, pseudo, rang, centrés */
        int pad = w / 12 > 2 ? w / 12 : 2, a = w - 2 * pad, eh = a * EH / EW;
        int nf = w / 5 < 11 ? 11 : w / 5 > 30 ? 30 : w / 5, rf = nf * 8 / 10;
        if (a < 4) return;
        int y = pad;
        if (s->valid[side] && s->avatar[side] && y + a <= h) avatar(px, w, pad, y, a, s->avatar[side]);
        y += a + pad;
        if (s->valid[side] && s->emblem[side] && y + eh <= h) emblem(px, w, pad, y, a, eh, s->emblem[side]);
        y += eh + pad;
        if (!s->valid[side]) {
            text_line(px, w, h, pad, w - pad, y, nf, "…", 0x9a9aa0, 2, raster);
            return;
        }
        text_line(px, w, h, pad / 2, w - pad / 2, y, nf, s->name[side], 0xffffff, 2, raster);
        text_line(px, w, h, pad / 2, w - pad / 2, y + nf + nf / 4, rf, s->rank[side], 0xf2c94c, 2, raster);
        return;
    }
    int pad = h / (stacked ? 16 : 8) > 2 ? h / (stacked ? 16 : 8) : 2;
    int row = stacked ? h / 2 : h; /* ligne de l'avatar et de l'emblème */
    int a = row - 2 * pad, ew = a * EW / EH;
    if (a < 4) return;
    int mirror = side == 1;
    int xa = mirror ? w - pad - a : pad, xe = mirror ? xa - pad - ew : xa + a + pad;
    if (xe < 0 || xe + ew > w) ew = 0; /* bloc trop étroit : pas d'emblème */
    if (s->valid[side] && s->avatar[side]) avatar(px, w, xa, pad, a, s->avatar[side]);
    if (s->valid[side] && s->emblem[side] && ew) emblem(px, w, xe, pad, ew, a, s->emblem[side]);
    int tx0, tx1, nf, rf, ny, ry;
    if (stacked) {
        tx0 = pad, tx1 = w - pad, nf = h * 22 / 100, rf = h * 17 / 100, ny = row + h / 50, ry = row + h * 27 / 100;
    } else {
        int used = pad + a + pad + (ew ? ew + pad : 0);
        tx0 = mirror ? pad : used, tx1 = mirror ? w - used : w - pad;
        nf = h * 40 / 100, rf = h * 30 / 100, ny = h * 8 / 100, ry = h * 55 / 100;
    }
    if (!s->valid[side]) {
        text_line(px, w, h, tx0, tx1, ny, nf, "…", 0x9a9aa0, mirror, raster);
        return;
    }
    text_line(px, w, h, tx0, tx1, ny, nf, s->name[side], 0xffffff, mirror, raster);
    text_line(px, w, h, tx0, tx1, ry, rf, s->rank[side], 0xf2c94c, mirror, raster);
}

/* ---- état partagé ---- */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    int valid[2];
    char name[2][32], rank[2][32], msg[128];
    unsigned char av[2][AV * AV * 4], em[2][EW * EH * 4];
    int has_av[2], has_em[2];
    long long msg_until;
    unsigned gen; /* change à chaque nouveau profil */
} st;

static long long now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int hud_state_valid(int side) { return side == 0 || side == 1 ? st.valid[side] : 0; }

void x2_hud_set(const X2Hud *h) {
    if (!h || h->version != 1) return;
    pthread_mutex_lock(&lock);
    int changed = 0;
    for (int i = 0; i < 2; i++) {
        int v = h->valid[i] != 0;
        if (v != st.valid[i] || strncmp(st.name[i], h->name[i], 32) || strncmp(st.rank[i], h->rank[i], 32)) changed = 1;
        st.valid[i] = v;
        snprintf(st.name[i], sizeof st.name[i], "%.31s", h->name[i]);
        snprintf(st.rank[i], sizeof st.rank[i], "%.31s", h->rank[i]);
        int ha = h->avatar[i] != NULL, he = h->emblem[i] != NULL;
        if (ha && (!st.has_av[i] || memcmp(st.av[i], h->avatar[i], sizeof st.av[i]))) memcpy(st.av[i], h->avatar[i], sizeof st.av[i]), changed = 1;
        if (he && (!st.has_em[i] || memcmp(st.em[i], h->emblem[i], sizeof st.em[i]))) memcpy(st.em[i], h->emblem[i], sizeof st.em[i]), changed = 1;
        if (ha != st.has_av[i] || he != st.has_em[i]) changed = 1;
        st.has_av[i] = ha, st.has_em[i] = he;
    }
    if (changed) {
        st.gen++;
        fprintf(stderr, "[x2-hud] J1 %s (%s) | J2 %s (%s)\n", st.valid[0] ? st.name[0] : "…", st.valid[0] ? st.rank[0] : "…",
                st.valid[1] ? st.name[1] : "…", st.valid[1] ? st.rank[1] : "…");
    }
    if (h->msg_ms == 0) st.msg[0] = 0, st.msg_until = 0;
    else if (h->msg_ms > 0 && h->msg[0]) {
        long long now = now_ms();
        int again = now < st.msg_until && !strncmp(st.msg, h->msg, sizeof st.msg - 1); /* même message prolongé */
        snprintf(st.msg, sizeof st.msg, "%.127s", h->msg);
        st.msg_until = now + h->msg_ms;
        if (!again) fprintf(stderr, "[x2-hud] message : %s\n", st.msg);
    }
    pthread_mutex_unlock(&lock);
}

#ifndef HUD_TEST_ONLY
/* ---- dessin (couche de superposition, mode 3 : RGBA x alpha) ---- */
#include "font.h"
#include "x2/recomp.h"

unsigned x2_ov_tex(unsigned old, const unsigned char *rgba, unsigned w, unsigned h);
void x2_ov_quad(int th, float x, float y, float w, float h, unsigned tex, int mode, float r, float g, float b, float a);
extern void (*x2_ov_lost_hook)(void);
extern int x2_present_rect[4];

static unsigned char *real_raster(unsigned cp, int px_h, int *w, int *h, int *ox, int *oy, float *adv) {
    static X2Font *f[8];
    static int sz[8], next;
    int k = 0;
    while (k < 8 && !(f[k] && sz[k] == px_h)) k++;
    if (k == 8) {
        k = next++ % 8;
        if (f[k]) x2_font_close(f[k]);
        f[k] = x2_font_open(NULL, 700, (float)px_h), sz[k] = px_h;
    }
    *w = *h = *ox = *oy = 0, *adv = (float)px_h / 2;
    return f[k] ? x2_font_raster(f[k], cp, w, h, ox, oy, adv) : NULL;
}

typedef struct { unsigned tex; int w, h, stacked, side; unsigned gen; char msg[128]; } Tex;
static Tex tx[3]; /* J1, J2, message */
static void lost(void) { for (int i = 0; i < 3; i++) tx[i].tex = 0, tx[i].w = 0; }

static void test_profiles(void) { /* X2HUD_TEST=1 : profils fictifs, sans réseau */
    static unsigned char av[AV * AV * 4];
    for (int y = 0; y < AV; y++)
        for (int x = 0; x < AV; x++) {
            unsigned char *p = av + (y * AV + x) * 4;
            p[0] = (unsigned char)(x * 4), p[1] = (unsigned char)(y * 4), p[2] = 160, p[3] = 255;
        }
    X2Hud h;
    memset(&h, 0, sizeof h);
    h.version = 1, h.valid[0] = h.valid[1] = 1;
    snprintf(h.name[0], 32, "Joueur1"), snprintf(h.rank[0], 32, "3rd Dan");
    snprintf(h.name[1], 32, "Éloïse"), snprintf(h.rank[1], 32, "Beginner");
    h.avatar[0] = h.avatar[1] = av;
    snprintf(h.msg, sizeof h.msg, "L'adversaire déclare sa victoire : confirmez avec R3");
    h.msg_ms = 600000;
    x2_hud_set(&h);
}

/* compose et envoie si besoin ; 1 = prête à dessiner (une texture neuve part au GPU au prochain affichage) */
static int ensure(Tex *t, int side, int w, int h, int stacked, const X2Hud *s, unsigned gen, const char *msg) {
    if (t->tex && t->w == w && t->h == h && t->stacked == stacked && t->gen == gen && (!msg || !strcmp(t->msg, msg))) return 1;
    unsigned char *px = malloc((size_t)w * (size_t)h * 4);
    if (!px) return 0;
    if (msg) {
        for (int i = 0; i < w * h; i++) px[4 * i] = px[4 * i + 1] = px[4 * i + 2] = 0, px[4 * i + 3] = BG_A;
        int fs = h * 62 / 100;
        text_line(px, w, h, h / 3, w - h / 3, (h - fs) / 2, fs, msg, 0xffffff, 0, real_raster);
        snprintf(t->msg, sizeof t->msg, "%s", msg);
    } else
        hud_compose_block(px, w, h, s, side, stacked, real_raster);
    int fresh = t->tex == 0;
    t->tex = x2_ov_tex(t->tex, px, (unsigned)w, (unsigned)h);
    free(px);
    t->w = w, t->h = h, t->stacked = stacked, t->gen = gen, t->side = side;
    return !fresh;
}

void x2_hud_draw(int ww, int wh) {
    static int init;
    if (!init) {
        init = 1;
        x2_ov_lost_hook = lost;
        const char *e = getenv("X2HUD_TEST");
        if (e && *e && *e != '0') test_profiles();
    }
    int x = x2_present_rect[0], y = x2_present_rect[1], w = x2_present_rect[2], h = x2_present_rect[3];
    if (w <= 0 || h <= 0 || ww <= 0 || wh <= 0) return;
    static X2Hud s; /* copie de l'état (gros tampons : statique, fil du rendu seul) */
    pthread_mutex_lock(&lock);
    int any = st.valid[0] || st.valid[1];
    long long now = now_ms();
    char msg[128] = "";
    if (st.msg[0] && now < st.msg_until) snprintf(msg, sizeof msg, "%s", st.msg);
    unsigned gen = st.gen;
    if (any && (tx[0].gen != gen || tx[1].gen != gen || !tx[0].tex || !tx[1].tex)) {
        memset(&s, 0, sizeof s);
        s.version = 1;
        for (int i = 0; i < 2; i++) {
            s.valid[i] = st.valid[i];
            memcpy(s.name[i], st.name[i], 32), memcpy(s.rank[i], st.rank[i], 32);
            s.avatar[i] = st.has_av[i] ? st.av[i] : NULL, s.emblem[i] = st.has_em[i] ? st.em[i] : NULL;
        }
    }
    pthread_mutex_unlock(&lock);
    if (!any && !msg[0]) return;
    HudLayout l = hud_layout(ww, wh, (HudRect){x, y, w, h}, x2_game ? x2_game->id : NULL);
    if (any)
        for (int i = 0; i < 2; i++) {
            HudRect r = l.side[i];
            if (r.w > 8 && r.h > 8 && ensure(&tx[i], i, r.w, r.h, l.stacked, &s, gen, NULL))
                x2_ov_quad(wh, (float)r.x, (float)r.y, (float)r.w, (float)r.h, tx[i].tex, 3, 1, 1, 1, 1);
        }
    if (msg[0]) {
        HudRect r = l.msg;
        int fs = r.h * 62 / 100, tw = (int)text_w(real_raster, msg, fs) + 2 + 2 * (r.h / 3); /* +2 : arrondi */
        if (tw < r.w) r.x += (r.w - tw) / 2, r.w = tw;
        if (r.w > 8 && r.h > 8 && ensure(&tx[2], 2, r.w, r.h, 0, NULL, 0, msg))
            x2_ov_quad(wh, (float)r.x, (float)r.y, (float)r.w, (float)r.h, tx[2].tex, 3, 1, 1, 1, 1);
    }
}
#endif
