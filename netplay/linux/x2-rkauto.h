/* Jeux dont la fin de combat se lit dans la mémoire (x2-utf8fix.c, sections 12 et 13).
 * {jeu, compteur de manches J1, compteur J2, manches pour gagner, octet « deux joueurs », sa valeur}
 * Méthode et preuves : lobby/docs/detection-hsf2.md (memwatch.sh). */
static const RkAuto RK_AUTO[] = {
    {"hsf2", 0xbe0685, 0xbe0a85, 2, 0xbe0310, 3}, /* Hyper Street Fighter II AE */
    {"goketsuji", 0x10a9dc44, 0x10a9dc78, 2, 0x10a9e8f6, 3}, /* Gouketsuji Ichizoku Matsuri Senzo Kuyou (detection-goketsuji.md) */
};
