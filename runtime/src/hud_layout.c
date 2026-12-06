/* Emplacement des pseudos et rangs pendant un match (voir hud_layout.h). */
#include "hud_layout.h"
#include <string.h>

/* jeux dont la ligne du haut cacherait les barres : haut des blocs à fy x hauteur de l'image, blocs à
 * fx x largeur des bords (panneaux latéraux) ; captures : lobby/docs/hud-emplacements.md */
static const struct { const char *id; float fy, fx; } HUD_SLOTS[] = {
    {"goketsuji", 0.22f, 0}, {"hsf2", 0.34f, 0}, {"sfiii3", 0.22f, 0}, {"sfz3", 0.20f, 0}, {"vsav", 0.20f, 0}, {"kof13cl", 0.23f, 0},
    {"chaoscode", 0.26f, 0.125f}, {"kof98umfe", 0.22f, 0}, {"kof2002um", 0.28f, 0}, {"aquapazza", 0.28f, 0},
    {NULL, 0, 0},
};

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* colonne de largeur w : marge, avatar carré, emblème (160 x 60), pseudo, rang, marge */
int hud_column_height(int w) {
    int pad = w / 12 > 2 ? w / 12 : 2, a = w - 2 * pad, eh = a * 60 / 160, nf = clampi(w / 5, 11, 30), rf = nf * 8 / 10;
    return pad + a + pad + eh + pad + nf + nf / 4 + rf + 2 * pad;
}

static int slot_of(const char *id, float *fy, float *fx) {
    if (!id) return 0;
    for (int i = 0; HUD_SLOTS[i].id; i++)
        if (!strcmp(HUD_SLOTS[i].id, id)) { *fy = HUD_SLOTS[i].fy, *fx = HUD_SLOTS[i].fx; return 1; }
    return 0;
}

static void inline_blocks(HudLayout *l, HudRect g, int bh, int y, float fx) {
    int m = bh / 6 > 2 ? bh / 6 : 2, in = (int)(fx * (float)g.w) + m;
    int w = bh * 13 / 2;
    if (w > g.w / 2 - 2 * in) w = g.w / 2 - 2 * in;
    l->side[0] = (HudRect){g.x + in, y, w, bh};
    l->side[1] = (HudRect){g.x + g.w - in - w, y, w, bh};
    l->stacked = 0;
}

HudLayout hud_layout(int ww, int wh, HudRect g, const char *id) {
    HudLayout l;
    memset(&l, 0, sizeof l);
    (void)wh;
    int bh = clampi(g.h / 12, 28, 72), m = bh / 6 > 2 ? bh / 6 : 2;
    int band = g.x < ww - (g.x + g.w) ? g.x : ww - (g.x + g.w); /* la plus étroite des deux bandes */
    float fy = 0, fx = 0;
    if (band >= 3 * bh + 2 * m) {
        l.where = HUD_BANDS;
        l.stacked = 1;
        int w = band - 2 * m;
        l.side[0] = (HudRect){g.x - band + m, g.y + m, w, 2 * bh};
        l.side[1] = (HudRect){g.x + g.w + m, g.y + m, w, 2 * bh};
    } else if (band >= 64) {
        /* bandes plus étroites (jeu 4:3 sur l'écran 16:10 du Deck) : une colonne par joueur, hors de
         * l'image du jeu (avatar, emblème, pseudo, rang les uns sous les autres) */
        int mm = band / 12 > 2 ? band / 12 : 2, w = band - 2 * mm;
        l.where = HUD_BANDS;
        l.stacked = 2;
        int h = hud_column_height(w);
        if (h > g.h - 2 * mm) h = g.h - 2 * mm;
        l.side[0] = (HudRect){g.x - band + mm, g.y + mm, w, h};
        l.side[1] = (HudRect){g.x + g.w + mm, g.y + mm, w, h};
    } else if (slot_of(id, &fy, &fx)) {
        l.where = HUD_SLOT;
        inline_blocks(&l, g, bh, g.y + (int)(fy * (float)g.h), fx);
    } else {
        l.where = HUD_TOP;
        bh = clampi(g.h / 16, 24, 56);
        inline_blocks(&l, g, bh, g.y + (bh / 6 > 2 ? bh / 6 : 2), 0);
    }
    int mh = bh * 6 / 10, mw = g.w * 9 / 10;
    l.msg = (HudRect){g.x + (g.w - mw) / 2, g.y + g.h - mh - m, mw, mh};
    return l;
}
