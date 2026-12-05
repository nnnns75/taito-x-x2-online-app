/* Pseudos, rangs, avatars et emblèmes des deux joueurs pendant un match du lobby, et messages de
 * déclaration. Les modules réseau (x2-utf8fix sous Linux, x2-netwin sous Windows) appellent
 * x2_hud_set, cherché à l'exécution (dlsym / GetProcAddress) : un module ancien ne l'appelle pas. */
#ifndef X2_MATCH_HUD_H
#define X2_MATCH_HUD_H

typedef struct {
    int version;                    /* = 1 */
    int valid[2];                   /* [0] = J1 à gauche, [1] = J2 à droite ; 0 = profil pas encore connu */
    char name[2][32], rank[2][32];  /* UTF-8 */
    const unsigned char *avatar[2]; /* 64x64 RGBA ou NULL (copié) */
    const unsigned char *emblem[2]; /* 160x60 RGBA ou NULL (copié) */
    char msg[128];                  /* message de déclaration */
    int msg_ms;                     /* > 0 : afficher msg tant de ms ; 0 : effacer le message ; < 0 : inchangé */
} X2Hud;

/* tout fil ; ignore version != 1 */
void x2_hud_set(const X2Hud *h);
/* fil du rendu, après l'image du jeu ; ww, wh : la cible (fenêtre) */
void x2_hud_draw(int ww, int wh);

/* Composition sans GPU (testée) : un bloc w x h RGBA dans px ; side 1 en miroir ; stacked : avatar et
 * emblème sur une ligne, pseudo et rang dessous. raster : comme x2_font_raster pour une taille px_h. */
typedef unsigned char *(*HudRasterFn)(unsigned cp, int px_h, int *w, int *h, int *ox, int *oy, float *adv);
void hud_compose_block(unsigned char *px, int w, int h, const X2Hud *s, int side, int stacked, HudRasterFn raster);
int hud_state_valid(int side); /* pour les tests */

#endif
