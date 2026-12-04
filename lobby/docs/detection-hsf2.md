# Fin de combat lue dans la mémoire : HSF2 (Hyper Street Fighter II AE)

## Résultat

| Rôle | Adresse invitée | Valeurs |
|---|---|---|
| Manches gagnées J1 (pastilles à côté de la barre de vie) | `0xbe0685` | 0 → 1 → 2 au KO, remis à 0 après le combat |
| Manches gagnées J2 | `0xbe0a85` | idem (même structure, +0x400) |
| Joueurs humains en jeu | `0xbe0310` | 3 = les deux, 1 ou 2 = un seul (l'autre n'a pas continué) |

Combat fini = un compteur atteint 2 (réglage par défaut de la borne) pendant que l'autre est en dessous, et
`0xbe0310 == 3`. Sans cette dernière condition, le combat suivant contre l'ordinateur (le perdant ne remet
pas de pièce) comptait une victoire de J2 (vu à l'image 7059 du scénario 1). Entrée de `x2-rkauto.h` :
`{"hsf2", 0xbe0685, 0xbe0a85, 2, 0xbe0310, 3}`.

Le compteur augmente au KO (environ 1 s avant que l'étoile s'affiche avec « RYU WINS ») : le résultat
part un peu avant l'écran de victoire, au même instant sur les deux consoles.

## Méthode (à refaire pour chaque jeu)

Idée de l'utilisateur : tous les jeux de combat affichent une pastille par manche gagnée ; il suffit
de trouver l'octet qui la porte.

1. `memwatch.sh` lance le jeu sans fenêtre avec une entrée scriptée (`hsf2-entree.sh 1|2|0` : pièces,
   départ et choix des deux joueurs, puis J1 — ou J2 — avance et frappe en boucle, l'autre immobile ; 0 =
   mode démo) et des captures (`planche.py` les assemble).
2. Instantanés (`X2FIX_MEMDUMP_AT`) de **toutes** les zones allouées (sections du jeu et tas : la mémoire
   de l'émulation de la borne est dans le tas, pas dans `.data`), au début du combat et après chaque
   étoile, pour « J1 gagne » et « J2 gagne ».
3. Recherche croisée : octet à 0 au début, à 1 ou 2 quand J1 a ses étoiles, jamais changé quand J2 gagne
   (et l'inverse). Beaucoup de faux candidats (objets d'affichage des étoiles, dont l'emplacement change
   d'une partie à l'autre) : garder ceux qui sont pareils sur deux parties aux décors différents.
4. Suivi image par image (`X2FIX_MEMWATCH`) des candidats sur les scénarios complets : le vrai compteur
   change exactement deux fois (deux KO) puis revient à 0 ; les octets qui bougent sans arrêt sont des
   entrées. C'est là qu'est apparu `0xbe0310` (3 → 1 quand J2 ne continue pas).
5. Test : `jeu/test-auto-hsf2.sh` (`X2RANK_AUTOTEST=1`) → une victoire de J1, une de J2, rien en démo.

## Essai en ligne (deux instances, `X2NET_MATCH=h1`)

1er essai : `[x2-match] h1 0 win` chez l'hôte, `h1 0 loss` chez l'invité, sans L3/R3.
2e essai : les deux consoles se sont désynchronisées (décors différents : « hasard non synchronisé »,
déjà signalé par le jeu en ligne pour HSF2) et aucun combat n'a fini pareil des deux côtés. La détection
n'y est pour rien, mais HSF2 en ligne a besoin que son hasard soit synchronisé comme celui de Gouketsuji :
à traiter à part.
