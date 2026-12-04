#!/bin/bash
# Détection automatique HSF2, hors ligne : J1 gagne → une seule « victoire de J1 », J2 gagne → une seule
# « victoire de J2 », mode démo → rien. Sortie « auto-ok » si tout est juste.
J=$(cd "$(dirname "$0")" && pwd); B=$HOME/Downloads/typex-build/main-build; O=${OUT:-$HOME/Downloads/typex-build/memwatch}
G="/home/deck/Downloads/Rom parrot/Hyper Street Fighter II - The Anniversary Edition (2014)[Taito NESiCAxLive][TP]"
ok=1
for s in 1 2 0; do
  AUTOTEST=1 TMO=600 $J/memwatch.sh hsf2 "$G" $O/test$s 9000 "$($J/hsf2-entree.sh $s 9000)" >/dev/null
  got=$(grep -a 'auto : victoire' $O/test$s/jeu.log | sed 's/.*victoire de \(J[12]\).*/\1/' | tr '\n' ' ')
  want=$([ $s = 0 ] && echo "" || echo "J$s ")
  echo "scénario $s : obtenu « $got» attendu « $want»"; [ "$got" = "$want" ] || ok=0
done
[ $ok = 1 ] && echo auto-ok
