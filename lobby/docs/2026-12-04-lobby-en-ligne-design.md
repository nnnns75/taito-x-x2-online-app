# Lobby en ligne Type X Recomp (NAS + Tailscale intégré) — conception

Date : 2026-12-04. Statut : validée par l'utilisateur (avatar à côté de l'emblème ajouté).

## Intention

Faire du NAS QNAP de l'utilisateur le serveur central des parties en ligne entre amis, à la façon d'un
petit Fightcade : chacun a un compte (pseudo, mot de passe, avatar), voit qui est en ligne, défie un ami,
et la partie se lance ; les victoires et défaites alimentent un rang et des statistiques par jeu,
visibles dans le launcher. Les amis jouent par Internet, sous Windows, Steam Deck et Linux ; l'utilisateur
joue chez lui, sur le même réseau que le NAS. Pour les amis, l'application doit « juste marcher » : rien à
installer à côté, aucun réglage de box.

## Objectifs

1. Page **Compte** dans le launcher : création de compte / connexion (pseudo + mot de passe), choix d'un
   avatar, puis profil : rang par jeu (noms et emblèmes Tekken 7 déjà utilisés), victoires, défaites et
   pourcentage par jeu, totaux.
2. **Fenêtre « X est en ligne »** : quand un ami se connecte, une petite fenêtre (avatar, pseudo,
   pastille verte) apparaît quelques secondes dans le launcher. Liste des joueurs en ligne avec pastille
   (verte = en ligne, orange = en match).
3. **Défis** : défier un joueur en ligne sur un jeu que les deux possèdent ; accepter / refuser ; à
   l'acceptation, les deux launchers lancent le jeu, connectés l'un à l'autre.
4. **Résultats comptés par le serveur** : le résultat détecté automatiquement dans la mémoire du jeu (HSF2 d’abord, puis jeu par jeu) ou, à défaut, déclaré en jeu (concordant des deux côtés) est
   envoyé au NAS, qui tient le rang et les statistiques. Le rang affiché dans le bandeau du jeu vient du
   serveur.
5. **Tailscale intégré** : connexion au lobby et trafic des parties à travers le réseau Tailscale de
   l'utilisateur, par un programme livré avec l'application ; rien à installer ni à ouvrir chez les amis.
6. Même interface sous **Linux/Steam Deck et Windows** : le lobby est écrit dans le code source du launcher,
   compilé pour les deux.

## Hors sujet (pour l'instant)

- Chat dans le launcher (le serveur sait déjà le faire ; à ajouter plus tard).
- Rollback, spectateurs, appariement automatique, tournois.
- Version Android du launcher.
- Portage des autres ajouts Linux (thèmes, schémas de stick…) dans le code du launcher : ils restent
  injectés par `x2-utf8fix.so` sous Linux.

## Ce qu'il ne faut surtout pas

- Qu'un ami doive régler sa box, installer Tailscale ou taper une adresse IP.
- Que la clé intégrée donne accès au reste du réseau de l'utilisateur ou à l'administration du NAS.
- Qu'un joueur puisse s'attribuer seul une victoire.
- Casser le jeu en ligne direct par IP actuel (il reste disponible).
- Saturer le NAS (1 Go de RAM, ~165 Mo libres ; conteneur plafonné à 128 Mo).

## Contraintes

- NAS : QNAP TS-431P, ARMv7 32 bits, QTS 5.2.11, Docker via Container Station
  (`DOCKER_HOST=unix:///var/run/system-docker.sock`), Node 22 (`node:22-bookworm-slim`), serveur actuel
  `/share/Public/lobby/server.js` (ws + `node:sqlite`), conteneur `lobby`, port 8765, IP locale
  192.168.1.71. Je n'ai pas d'accès SSH : l'utilisateur exécute les commandes que je fournis.
- Launcher : Tauri 2 + React/TypeScript (`main-build/src-main/launcher`), version 0.7.6 + nos ajouts
  (jeux Capcom, HSF2…). Le jeu est lancé par `launch_desktop` (lib.rs), sa sortie (stdout/stderr) arrive
  au launcher ligne par ligne (événement `game-output`).
- Jeu en ligne : lockstep UDP (section 9 de `x2-utf8fix.c` ; sous Windows `win-net/x2-netwin.c`, proxy
  `libz-1.dll`), variables `X2NET_MODE/PEER/PORT/DELAY/NAME`. Rang : section 12 de `x2-utf8fix.c`
  (déclaration L3/R3 maintenu 1 s, paquet NP_RESULT, fichier `x2-rank.txt`). **Le portage Windows n'a
  pas le classement (section 12).**
- Tailscale gratuit : 100 appareils ; les clés d'authentification classiques expirent en 90 jours au plus.

## Approches envisagées

**Ouverture du lobby sur Internet**
1. Proxy inverse QTS + certificat myQNAPcloud, port 443 redirigé : simple, rien chez les amis, mais NAS
   exposé et parties dépendantes de la traversée de box.
2. Tunnel Cloudflare : aucun port ouvert, mais domaine payant et conteneur de plus sur un NAS juste.
3. **Tailscale intégré à l'application (choisi par l'utilisateur)** : rien d'exposé, traverse toutes les
   box (relais au besoin), aussi pour le trafic des parties ; prix : un programme de plus à livrer.

**Où vit l'interface du lobby**
1. **Dans le code du launcher, compilé pour Linux et Windows (choisi)** : même interface partout ; il faut
   mettre en place la compilation Windows, et les amis Windows utilisent notre launcher.
2. Page servie par le programme Tailscale, fenêtre à part sous Windows : pas de compilation Windows du
   launcher, mais deux fenêtres et deux expériences.

## Conception

### Vue d'ensemble

```
 launcher (Linux / Windows)                         NAS (Docker, tag:x2lobby)
  page Compte, liste, défis ──ws://127.0.0.1:8765──► x2-tailnet ══ Tailscale ══► lobby :8765
  lance le jeu (env X2NET_*)                          (tsnet)                     comptes, présence,
  lit « [x2-match] … » de la sortie du jeu                                         défis, matchs, rangs
 jeu (x2-player + x2-utf8fix / x2-netwin)
  UDP vers 127.0.0.1:7201 ──► x2-tailnet ══ Tailscale ══► x2-tailnet de l'adversaire ──► son jeu :7200
```

### 1. x2-tailnet (nouveau programme, Go + tsnet)

- Un exécutable par système (`x2-tailnet` Linux x86-64, `x2-tailnet.exe` Windows x86-64), Go pur
  (CGO désactivé), livré à côté du launcher. Démarré par le launcher au lancement, arrêté avec lui.
- Rejoint le réseau Tailscale avec un **secret de client OAuth** intégré (ne expire pas), nœuds
  **éphémères** (effacés à la déconnexion), pré-approuvés, étiquetés `tag:x2player`. Nom d'hôte
  `x2-<pseudo ou aléatoire>`. État dans le dossier de données du launcher.
- Relais lobby : écoute TCP `127.0.0.1:8765`, relaie vers `lobby:8765` (nom Tailscale du NAS, ou son IP
  100.x en réglage).
- Relais de partie : écoute UDP Tailscale sur `:7200` → renvoie vers le jeu local `127.0.0.1:7200` ;
  écoute UDP local `127.0.0.1:7201` → envoie à `<IP Tailscale de l'adversaire>:7200`. L'adversaire
  courant est fixé par le launcher (petite commande sur une connexion de contrôle locale, ou option
  dans l'URL du relais : à la discrétion du réalisateur). Les réponses vers le jeu partent de
  `127.0.0.1:7201` pour que le jeu les voie venir de son `X2NET_PEER`.
- Expose son IP Tailscale au launcher (pour que le serveur la connaisse) et son état (connecté / non).
- Règles d'accès Tailscale (fichier fourni, à coller dans la console) : `tag:x2player` → `tag:x2lobby`
  TCP 8765 ; `tag:x2player` → `tag:x2player` UDP 7200 ; rien d'autre. L'appareil de l'utilisateur garde
  ses droits habituels.

### 2. NAS

- Tailscale sur le NAS, étiqueté `tag:x2lobby` (paquet QNAP de l'App Center s'il existe pour ARMv7 sur
  QTS 5.2, sinon conteneur `tailscale/tailscale` en mode userspace qui relaie vers le conteneur lobby).
- Serveur lobby réécrit (même base : Node 22, `ws`, `node:sqlite`, un seul conteneur, 128 Mo) :
  - **Comptes** : pseudo 3–16 caractères `[A-Za-z0-9_-]`, mot de passe ≥ 8 (scrypt + sel, comme
    aujourd'hui), avatar (image carrée 128 × 128, PNG/WebP/JPEG en données, ≤ 48 Ko, refusée au-delà).
    À la connexion : jeton de session (aléatoire, stocké haché, valable 30 jours) pour la reconnexion
    automatique. Les comptes existants (`users`) sont gardés.
  - **Présence** : liste des joueurs (pseudo, hachage de l'avatar, état en ligne / en match, jeux
    installés) ; événement `online` / `offline` diffusé aux autres pour la fenêtre.
  - **Défis** : `challenge {to, game}` seulement si les deux ont le jeu et sont libres ; expiration
    60 s ; `accept` → crée un **match** (id, jeu, joueur 1 = qui défie = hôte, joueur 2) et envoie à chacun
    `{match, game, side, peer: IP Tailscale de l'autre, delay}`.
  - **Résultats** : `result {match, won}` de chaque joueur ; compté quand les deux concordent (un gagne,
    l'autre perd) ; plusieurs manches possibles par match (numéro de manche) ; match clos à `ended` ou
    déconnexion. Divergence : rien n'est compté, noté dans le journal du serveur.
  - **Rangs** : par compte et par jeu, mêmes règles que la section 12 actuelle (46 rangs, `rk_need`,
    victoire 100 + 25 × écart borné 25–250, défaite 70 − 15 × écart borné 10–200, pas de rétrogradation
    avant le 1er dan, rétrogradation à mi-barre après), calculés côté serveur.
  - **Profil** : `profile {pseudo}` → avatar, rang + points par jeu, V / D par jeu, totaux, derniers
    matchs.
  - Petites protections : limite de tentatives de connexion, taille des messages, nombre de connexions.
  - Tables : `users(pseudo, salt, hash, avatar, created)`, `sessions(token_hash, pseudo, expires)`,
    `stats(pseudo, game, rank, pts, wins, losses)`, `matches(id, game, p1, p2, started, ended)`,
    `rounds(match, n, winner)`.
- Livraison : fichiers + commandes à copier-coller en SSH (comme jusqu'ici), sauvegarde de `lobby.db`
  avant mise à jour.

### 3. Launcher (code source, Linux et Windows)

- Démarre `x2-tailnet` ; tient une connexion WebSocket au lobby (`ws://127.0.0.1:8765`), reconnexion
  automatique avec le jeton.
- **Barre latérale** : nouvelle entrée « En ligne » (pastille verte quand connecté) en haut.
- **Page Compte** : formulaire connexion / création ; une fois connecté : avatar (clic = choisir une
  image, recadrée au carré et réduite à 128 px dans le launcher), pseudo, rang principal (meilleur rang),
  tableau par jeu (emblème + rang, points / barre, V, D, %), totaux, déconnexion, changement d'avatar et
  de mot de passe.
- **Liste des joueurs en ligne** (même page, à droite ; ou volet de la page « En ligne ») : avatar, pseudo,
  pastille, meilleur rang ; bouton « Défier » → choix parmi les jeux communs ; clic sur un joueur =
  son profil.
- **Fenêtre de présence** : en bas à droite, 5 s, empilables (3 max), avatar + pseudo + pastille verte +
  « est en ligne » ; pas pour soi, ni pour les joueurs déjà là quand on se connecte.
- **Défi reçu** : fenêtre qui reste (avatar, pseudo, jeu, Accepter / Refuser, 60 s).
- **Match accepté** : le launcher règle l'environnement du jeu pour cette partie seulement
  (`X2NET_MODE=host|join`, `X2NET_PEER=127.0.0.1:7201`, `X2NET_PORT=7200`, `X2NET_DELAY`, `X2NET_NAME`,
  `X2NET_MATCH`, rang du serveur `X2RANK_SERVER=rang:points`) puis le lance, sans toucher au réglage
  enregistré du jeu. État « en match » jusqu'à la fin du jeu (`game-state`).
- **Résultats** : le launcher lit les lignes `[x2-match] <match> <manche> win|loss` de la sortie du jeu et
  les envoie au serveur ; met à jour le profil.
- Libellés en français et en anglais (i18n existant).
- Compilation : Linux comme aujourd'hui (AppImage reconstruite) ; **Windows en compilation croisée
  depuis le Deck** (Tauri 2 + cargo-xwin, installeur NSIS ou zip portable), avec `x2-tailnet.exe` et le
  `libz-1.dll` de jeu en ligne dans le paquet.

### 4. Jeu (x2-utf8fix.c sous Linux, x2-netwin.c sous Windows)

- Linux : quand `X2NET_MATCH` est présent, le rang affiché vient de `X2RANK_SERVER` (plus de
  `x2-rank.txt` pour ces parties) et chaque résultat concordant imprime
  `[x2-match] <match> <manche> win|loss` sur stderr. Hors lobby, comportement inchangé.
- Bandeau en jeu (demande de l'utilisateur, après avoir vu le bandeau actuel) : même mise en page qu'aujourd'hui
  (emblème, pseudo, rang ; rappel L3/R3 au milieu), avec **l'avatar de chaque joueur à côté de son
  emblème** (côté extérieur : avatar | emblème | pseudo … pseudo | emblème | avatar). Le launcher écrit les
  deux avatars en RGBA brut 64 × 64 (converti dans le launcher) et passe leurs chemins au jeu
  (`X2NET_AVATAR`, `X2NET_OP_AVATAR`) ; sans avatar, la place reste vide (ou un carré neutre) et rien ne
  bouge hors lobby.
- Windows : porter dans `x2-netwin.c` la déclaration L3/R3, l'échange NP_PROFILE/NP_RESULT et
  l'impression `[x2-match]` (sans le bandeau à l'image dans un premier temps, ou avec si le rendu le
  permet).

## Laissé au réalisateur

- Langage exact de la connexion de contrôle launcher ↔ x2-tailnet, format des messages WebSocket.
- Mise en page fine des pages (dans le style existant du launcher : shadcn/Tailwind).
- Choix paquet QNAP ou conteneur pour Tailscale sur le NAS, selon ce qui marche sur le TS-431P.
- Organisation des fichiers et des tests.
