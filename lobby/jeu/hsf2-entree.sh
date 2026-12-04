#!/bin/bash
# hsf2-entree.sh <1|2|0> [fin] : X2_INPUT de HSF2, deux joueurs (Ryu J1, Ken J2) ; 1 = J1 avance et frappe
# en boucle (J2 immobile), 2 = l'inverse, 0 = personne ne joue (pas de pièce : mode attraction)
who=$1; end=${2:-12000}
[ "$who" = 0 ] && { echo "0:-"; exit; }
python3 -c "
who='$who'; start,end=2900,$end
base='1200:c,1210:-,1230:C,1240:-,1300:s,1310:-,1400:S,1410:-,1700:a,1710:-,1720:A,1730:-,2000:a,2010:-,2020:A,2030:-,2300:a,2310:-,2320:A,2330:-,2600:a,2610:-,2620:A,2630:-'
r,x=('r','x') if who=='1' else ('L','X')
seq=[]; f=start
while f<end: seq.append(f'{f}:{r}{x}'); seq.append(f'{f+6}:{r}'); f+=12
print(base+','+','.join(seq))"
