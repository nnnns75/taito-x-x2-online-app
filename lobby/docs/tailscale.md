# Réglages Tailscale (à faire une fois)

## 1. Règles d'accès (appliquées par l'API le 2026-12-04 ; anciennes : .superpowers/ts/acl-avant.hujson)
1. Ouvre https://login.tailscale.com/admin/acls/file
2. Remplace tout le contenu par celui de `acl.hujson` (même dossier), puis **Save**.

Les appareils des joueurs ne pourront joindre que le lobby (port 8765 du NAS) et le port des parties
(UDP 7200) des autres joueurs. Rien d'autre de ton réseau ni de ton NAS.

## 2. Client OAuth (créé par l'API le 2026-12-04, id kawQGG2AJn11CNTRL ; secret dans .tailnet-key)
1. https://login.tailscale.com/admin/settings/oauth → **Generate OAuth client…**
2. Coche la portée **Auth Keys → Write**, et choisis le tag **tag:x2player**.
3. **Generate client** : copie le **Client secret** (commence par `tskey-client-`). Il ne sera plus affiché.
4. Sur le Steam Deck, dans un terminal :

       read -rs -p "Secret : " K && echo "$K" > ~/Downloads/typex-build/lobby/.tailnet-key && chmod 600 ~/Downloads/typex-build/lobby/.tailnet-key && echo OK

   (colle le secret puis Entrée ; rien ne s'affiche pendant la saisie)

Ce secret n'expire pas. S'il fuit, révoque le client OAuth dans la console et refais l'étape 2 : il
faudra redistribuer l'application.

## 3. Tailscale sur le NAS (fait le 2026-12-04, par conteneur)
Le compte `nnnns` n'étant pas administrateur (pas d'App Center), Tailscale tourne dans un conteneur :

    docker run -d --name x2-tailscale --restart unless-stopped --memory 96m --network host \
      -e TS_AUTHKEY=<clé à usage unique, tag:x2lobby, créée par l'API> -e TS_HOSTNAME=x2-lobby \
      -e TS_USERSPACE=true -e TS_STATE_DIR=/var/lib/tailscale -e TS_EXTRA_ARGS=--advertise-tags=tag:x2lobby \
      -v /share/Public/lobby/tailscale:/var/lib/tailscale tailscale/tailscale:stable

En mode « userspace », les connexions reçues par Tailscale sur le port 8765 sont renvoyées au port 8765
du NAS, où le conteneur `lobby` écoute. NAS : `x2-lobby`, 100.93.48.82, étiqueté `tag:x2lobby`.

## 4. Vérification (je m'en charge)
Je compile `x2-tailnet` avec le secret, je le lance sur le Deck : il doit apparaître dans la console
(étiqueté `tag:x2player`, éphémère) et joindre le lobby du NAS à travers Tailscale.
