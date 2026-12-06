/* Pseudos et rangs pendant un match du lobby : emplacement des deux blocs joueurs et du message.
 * Bandes noires si elles sont assez larges (blocs empilés), sinon emplacement propre au jeu (HUD_SLOTS),
 * sinon une ligne tout en haut de l'image. */
#ifndef X2_HUD_LAYOUT_H
#define X2_HUD_LAYOUT_H

typedef struct { int x, y, w, h; } HudRect;
typedef enum { HUD_BANDS, HUD_SLOT, HUD_TOP } HudWhere;
typedef struct {
    HudWhere where;
    HudRect side[2]; /* [0] = J1 à gauche, [1] = J2 à droite */
    HudRect msg;     /* message de déclaration, en bas au centre de l'image */
    int stacked;     /* 1 : avatar + emblème sur une ligne, pseudo et rang dessous (bandes) ;
                        2 : colonne étroite, tout l'un sous l'autre (bandes du Deck) */
} HudLayout;

/* ww, wh : fenêtre ; game : rectangle de l'image du jeu ; id : jeu (games/<id>) ou NULL */
HudLayout hud_layout(int ww, int wh, HudRect game, const char *id);
/* hauteur d'une colonne (stacked = 2) de largeur w */
int hud_column_height(int w);

#endif
