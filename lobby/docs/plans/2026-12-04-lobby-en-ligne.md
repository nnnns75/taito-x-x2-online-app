# Lobby en ligne (NAS + Tailscale intégré) — plan de réalisation

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** comptes, présence, défis, rangs et statistiques par jeu tenus par le NAS, joignable par Internet à
travers un nœud Tailscale intégré à l'application, avec l'interface dans le launcher Linux et Windows.

**Architecture:** serveur Node (ws + node:sqlite) sur le NAS, joint par `x2-tailnet` (Go + tsnet) qui relaie
le lobby (TCP 127.0.0.1:8765) et les parties (UDP 127.0.0.1:7201 ↔ tailnet :7200 ↔ 127.0.0.1:7200) ;
le launcher (Tauri 2, React) parle au lobby, lance le jeu avec un environnement de match et transmet les
résultats imprimés par le jeu (`[x2-match] …`).

**Tech Stack:** Node 22 (`ws` 8.18.0, `node:sqlite`, `node:test`), Go ≥ 1.23 + `tailscale.com/tsnet`,
Tauri 2 / Rust / React 19 / TypeScript / zustand / i18next / Tailwind (shadcn), C (x2-utf8fix.c, x2-netwin.c).

**Spec:** `/home/deck/Downloads/typex-build/docs/2026-12-04-lobby-en-ligne-design.md`

## Global Constraints

- Nouveau code dans `~/Downloads/typex-build/lobby/` (dépôt git créé en tâche 1) : `server/`, `tailnet/`, `docs/`.
- Launcher : `~/Downloads/typex-build/main-build/src-main/launcher` (pas de git) ; copie `*.avant-lobby` de
  chaque fichier avant sa première modification. Node/Rust/clang : `main-build/sdk.sh "<commande>"`.
- NAS : ARMv7, 1 Go, conteneur `lobby` plafonné à `--memory 128m`, image `node:22-bookworm-slim`, données
  `/share/Public/lobby/data/lobby.db`, port 8765. Pas d'accès SSH pour l'agent : livrer des commandes à
  copier-coller, avec sauvegarde de `lobby.db` d'abord.
- Comptes : pseudo `^[A-Za-z0-9_-]{3,16}$`, mot de passe 8–100, scrypt 32 octets + sel 16 octets (comme
  l'actuel `server.js`), table `users` existante conservée.
- Avatar : carré 128 × 128 PNG/WebP/JPEG en data URL, ≤ 48 Ko décodés ; dans le jeu RGBA brut 64 × 64.
- Jeton de session : 32 octets aléatoires, stocké haché (sha256), 30 jours.
- Défi : expire en 60 s ; seulement sur un jeu installé chez les deux, deux joueurs libres.
- Rangs : 46 rangs, `rk_need`, victoire `clamp(100 + 25·écart, 25, 250)`, défaite
  `clamp(70 − 15·écart, 10, 200)`, écart = rang adversaire − mon rang, pas de rétrogradation avant le
  1er dan (rang 10), au-delà rétrogradation à `rk_need(nouveau)/2`, plafond au dernier rang. Tout le monde
  part de Beginner (0, 0 point).
- Résultat compté seulement si les deux déclarations d'une manche concordent (un gagne, l'autre perd).
- Tailscale : secret de client OAuth (`tskey-client-…`), nœuds éphémères pré-approuvés `tag:x2player`,
  NAS `tag:x2lobby`, règles : x2player → x2lobby TCP 8765, x2player → x2player UDP 7200, rien d'autre. Le
  secret n'est jamais dans le code source : injecté à la compilation (`-ldflags -X main.authKey=…`).
- Fenêtre de présence : 5 s, 3 empilées max, pas pour soi ni pour les joueurs déjà là à la connexion.
- Textes de l'interface en fr et en ; les autres langues reçoivent l'anglais (check-locales l'exige).
- Hors lobby (IP directe, `x2-rank.txt`), comportement du jeu inchangé.

## Review Focus

1. Un joueur quitte ou plante en plein match → l'autre redevient libre, la manche en cours n'est pas comptée, aucun des deux ne reste « en match » (tâche 3).
2. Le même compte se connecte sur le PC puis le Steam Deck → la nouvelle connexion remplace l'ancienne (message `kicked` à l'ancienne), pas d'erreur « déjà connecté » (tâche 2/3).
3. Déclarations divergentes (les deux disent « gagné ») → rien n'est compté, les deux reçoivent `round {state:"disputed"}` (tâche 3).
4. `x2-tailnet` absent, Internet coupé ou Tailscale refusé → le launcher affiche « hors ligne » avec la raison, l'IP directe marche toujours, le launcher ne se bloque pas (tâches 5, 8).
5. Image d'avatar trop grosse ou invalide → refus clair côté launcher ET côté serveur, ancien avatar conservé (tâches 2, 9).

---

### Task 1: Règles de rang côté serveur

**Files:**
- Create: `lobby/server/rank.js`, `lobby/server/test/rank.test.js`, `lobby/server/package.json` (`{"type":"commonjs","dependencies":{"ws":"8.18.0"}}`), `lobby/.gitignore` (`node_modules`, `*.db`, `tailnet/dist`)

**Interfaces:**
- Produces: `need(rank:number):number`, `label(rank):string` ("Beginner", "9th kyu"… "1st Dan"…), `NAMES` (46 noms de `rk_names`), `apply(stat:{rank,pts,wins,losses}, won:boolean, oppRank:number) → {rank,pts,wins,losses,delta,promoted:boolean,demoted:boolean}` (pur, ne modifie pas l'entrée).

- [ ] **Step 1:** `git init ~/Downloads/typex-build/lobby` ; écrire `test/rank.test.js` (node:test) :
  `need(0)===100`, `need(9)===200`, `need(12)===300`, `need(45)===1500` ;
  `apply({rank:14,pts:300,wins:42,losses:17}, true, 7)` → `{rank:14, pts:325, wins:43, delta:25}` (cas vu en jeu) ;
  victoire Beginner contre Beginner : `{rank:0,pts:0}` → `{rank:1, pts:0, delta:100}` ;
  défaite à 3rd kyu (7) à 0 point → reste 7, pts 0 ; défaite à 2nd Dan (11) pts 10 contre rang 11 → `{rank:10, pts:150}` ;
  rang 45 plafonné : pts ≤ need(45).
- [ ] **Step 2:** `node --test lobby/server/test/` (via `sdk.sh`) → FAIL (module absent).
- [ ] **Step 3:** écrire `rank.js` en transcrivant `rk_need` / `rk_apply` (x2-utf8fix.c:1064, 1166-1181).
- [ ] **Step 4:** tests → PASS.
- [ ] **Step 5:** commit « serveur : règles de rang ».

### Task 2: Stockage (comptes, sessions, avatars, statistiques)

**Files:**
- Create: `lobby/server/store.js`, `lobby/server/test/store.test.js`

**Interfaces:**
- Consumes: `rank.apply`.
- Produces: `openStore(path:string) → Store` (`:memory:` en test), migration idempotente de la table `users` existante (`ALTER TABLE users ADD COLUMN avatar TEXT`, `created INTEGER`) + tables `sessions(token_hash PK, pseudo, expires)`, `stats(pseudo, game, rank, pts, wins, losses, PK(pseudo,game))`, `matches(id PK, game, p1, p2, started, ended)`, `rounds(match, n, winner, PK(match,n))`.
  Méthodes : `register(pseudo,pw) → {ok}|{error}` ; `login(pseudo,pw) → {ok}|{error}` ; `newSession(pseudo) → token` ; `resume(token) → pseudo|null` (expiré → null) ; `dropSession(token)` ;
  `setAvatar(pseudo, dataUrl) → {ok, hash}|{error}` ; `avatar(pseudo) → {data,hash}|null` ; `setPassword(pseudo, old, neu) → {ok}|{error}` ;
  `profile(pseudo) → {pseudo, avatarHash, stats:[{game,rank,pts,wins,losses}], total:{wins,losses}, best:{game,rank}|null, recent:[{match,game,opponent,won,at}] (10 derniers)}` ;
  `stat(pseudo, game) → {rank,pts,wins,losses}` (défaut Beginner) ;
  `createMatch(game,p1,p2) → id` ; `recordRound(match, n, winner) → {p1:{…apply}, p2:{…apply}}` (applique `rank.apply` aux deux avec le rang de l'autre AVANT la manche, en une transaction) ; `endMatch(id)`.
- Erreurs (chaînes exactes, en français) : « Pseudo (3 à 16 caractères : lettres, chiffres, _ ou -) ou mot de passe (8 caractères minimum) invalide », « Pseudo déjà pris », « Pseudo ou mot de passe incorrect », « Image invalide (PNG, WebP ou JPEG) », « Image trop lourde (48 Ko maximum) ».

- [ ] **Step 1:** tests : inscription/connexion/mauvais mot de passe ; pseudo `"ab"` refusé ; deuxième inscription du même pseudo refusée ; `resume` d'un jeton valide → pseudo, après `dropSession` → null, jeton expiré (horloge injectée `openStore(path, {now})`) → null ;
  avatar : data URL PNG valide acceptée et `hash` = sha256 hex 16 premiers caractères ; `data:image/gif;…` refusée ; 49 Ko refusée et l'ancien avatar reste (Review Focus 5) ;
  ouverture d'une base créée par l'ancien `server.js` (table `users(pseudo,salt,hash,elo)` avec une ligne) → compte toujours connectable ;
  `recordRound` : deux Beginners, p1 gagne → `stat(p1).rank===1`, `stat(p2).losses===1` ; `profile(p1).recent[0].won===true`.
- [ ] **Step 2:** tests → FAIL. **Step 3:** écrire `store.js` (scrypt/timingSafeEqual comme l'actuel). **Step 4:** PASS. **Step 5:** commit.

### Task 3: Logique du lobby (présence, défis, matchs, résultats)

**Files:**
- Create: `lobby/server/hub.js`, `lobby/server/test/hub.test.js`

**Interfaces:**
- Consumes: `Store` (tâche 2).
- Produces: `createHub(store, {now, timers}) → {connect(conn) → {message(obj), close()}}` où `conn` = `{send(obj), close(), ip}`. Protocole (JSON, champ `type`) :
  - client → serveur : `register{pseudo,password}`, `login{pseudo,password}`, `resume{token}`, `logout`, `games{ids:string[]}`, `tailnet{ip}`, `set_avatar{data}`, `set_password{old,new}`, `avatar{pseudo}`, `profile{pseudo}`, `challenge{to,game}`, `accept{from}`, `decline{from}`, `result{match,round,won:boolean}`, `match_end{match}`.
  - serveur → client : `error{message}`, `welcome{pseudo,token,profile}`, `players{players:[{pseudo,avatarHash,status:"online"|"match",games,best}]}`, `online{pseudo,avatarHash}`, `offline{pseudo}`, `avatar{pseudo,data}`, `profile{…Store.profile}`, `challenge{from,game,expires}`, `challenge_gone{from|to}` (expiré/annulé), `declined{by}`, `match{match,game,side:1|2,peer:ip,delay:3,me:{rank,pts},opponent:{pseudo,rank,pts,avatarHash}}`, `round{match,round,state:"counted"|"disputed",me:{…apply}}`, `kicked{reason}`.
- Règles : `online` diffusé aux autres seulement à la première connexion d'un compte (pas au remplacement) ; nouvelle connexion d'un compte déjà en ligne → `kicked{reason:"Connecté ailleurs"}` à l'ancienne puis fermeture (Review Focus 2) ; défi refusé si jeu non commun (« Vous n'avez pas ce jeu tous les deux »), si l'un est en match, si pas d'IP tailnet connue ; `side 1` = celui qui défie ; manche comptée quand les deux `result` de la même `round` concordent, sinon `disputed` aux deux (Review Focus 3) ; déclaration seule pendant 120 s → abandonnée ; fermeture ou `match_end` → statut `online`, `players` rediffusé, manche incomplète non comptée (Review Focus 1).

- [ ] **Step 1:** tests avec de faux `conn` (tableau des messages reçus) et horloge/temporisateurs injectés : A se connecte puis B → A reçoit `online{pseudo:"B"}`, B ne reçoit pas `online` pour A ; A connecté deux fois → première reçoit `kicked`, B ne reçoit pas de second `online` ; défi + acceptation → les deux reçoivent `match` avec `side` 1/2 et `peer` = IP tailnet de l'autre ; défi sur jeu non commun → `error` ; défi non répondu 60 s → `challenge_gone` ; résultats concordants → `round counted` et `stat` mis à jour ; divergents → `disputed`, stats inchangées ; B se déconnecte en match → A reçoit `players` avec A `online`.
- [ ] **Step 2:** FAIL. **Step 3:** écrire `hub.js`. **Step 4:** PASS. **Step 5:** commit.

### Task 4: Serveur complet et déploiement NAS

**Files:**
- Create: `lobby/server/server.js` (http + `WebSocketServer({server, maxPayload: 70000})`, `/health` → `ok`), `lobby/server/test/server.test.js`, `lobby/docs/deploiement-nas.md`

**Interfaces:**
- Consumes: `openStore`, `createHub`. Variables : `LOBBY_DB` (défaut `/app/data/lobby.db`), `LOBBY_PORT` (8765).
- Limites : 10 tentatives de connexion par IP et par minute (puis `error` « Trop de tentatives, réessayez dans une minute »), 64 connexions simultanées max, messages non JSON ignorés.

- [ ] **Step 1:** test d'intégration : démarrer le serveur sur un port libre avec `LOBBY_DB=:memory:`, deux clients `ws` : inscription, `players`, défi/acceptation, résultat → `round counted` ; 11e tentative de connexion → message d'erreur.
- [ ] **Step 2:** FAIL. **Step 3:** écrire `server.js`. **Step 4:** PASS (`sdk.sh "cd lobby/server && npm install && node --test test/"`).
- [ ] **Step 5:** écrire `deploiement-nas.md` : sauvegarde (`cp data/lobby.db data/lobby.db.avant-v2`), copie des fichiers (heredocs prêts à coller ou `scp` depuis le Mac), `npm install --omit=dev` dans le conteneur, `docker rm -f lobby` puis même `docker run` qu'aujourd'hui (128m, `-p 8765:8765`), vérification `docker logs lobby` et `curl http://192.168.1.71:8765/health`. Commit.
- [ ] **Step 6 (utilisateur) :** l'utilisateur applique le document ; vérifier depuis le Deck : `/health` → `ok`, et un client de test (script `lobby/server/tools/client.js pseudo mdp`) se connecte avec un compte existant.

### Task 5: x2-tailnet (relais Tailscale intégré)

**Files:**
- Create: `lobby/tailnet/go.mod` (module `x2tailnet`), `main.go`, `relay.go`, `relay_test.go`, `build.sh`

**Interfaces:**
- Produces (pour le launcher) :
  - exécutable `x2-tailnet[.exe]` ; arguments `--state <dossier>` (requis), `--hostname <nom>`, `--lobby <hôte:port>` (défaut `x2-lobby:8765`) ;
  - contrôle HTTP `127.0.0.1:8764` : `GET /status` → `{"state":"starting"|"running"|"error","ip":"100.x.y.z","error":""}` ; `POST /peer` corps `{"ip":"100.a.b.c"}` (chaîne vide = aucun) → 204 ;
  - relais TCP `127.0.0.1:8765` → `--lobby` via tsnet ; relais UDP : local `127.0.0.1:7201` → `<peer>:7200` via tsnet ; tsnet `:7200` → `127.0.0.1:7200` en émettant depuis le socket `127.0.0.1:7201` ;
  - s'arrête quand l'entrée standard se ferme (le launcher meurt → le relais aussi).
- `relay.go` ne dépend pas de tsnet : `RelayUDP(local net.PacketConn, remote net.PacketConn, peer func() net.Addr, game *net.UDPAddr)` et `RelayTCP(l net.Listener, dial func() (net.Conn, error))`, pour tester avec des sockets locaux.
- Compilation : `build.sh` installe Go dans `~/Downloads/typex-build/go` s'il manque (archive officielle go.dev, sha256 vérifiée), puis `CGO_ENABLED=0 GOOS=linux|windows GOARCH=amd64 go build -ldflags "-s -w -X main.authKey=$X2_TAILNET_KEY"` → `dist/`. Sans `X2_TAILNET_KEY` → refus de compiler.

- [ ] **Step 1:** `relay_test.go` : un paquet envoyé par le « jeu » à 127.0.0.1:7201 arrive au faux distant ; une réponse du distant arrive au « jeu » avec l'adresse source 127.0.0.1:7201 ; sans pair (`peer()` nil) les paquets sont jetés sans erreur ; `RelayTCP` copie dans les deux sens et ferme proprement.
- [ ] **Step 2:** `go test ./...` → FAIL. **Step 3:** écrire `relay.go` puis `main.go` (tsnet.Server{Hostname, Dir, AuthKey: authKey+"?ephemeral=true&preauthorized=true", Ephemeral: true}, `AdvertiseTags: ["tag:x2player"]`), état dans `/status` (`error` si `Up` échoue, message lisible). **Step 4:** PASS.
- [ ] **Step 5:** commit (sans le secret).

### Task 6: Tailscale sur le NAS et réglages du compte (avec l'utilisateur)

**Files:**
- Create: `lobby/docs/tailscale.md`, `lobby/docs/acl.hujson`

- [ ] **Step 1:** écrire `acl.hujson` : `tagOwners` `tag:x2player`/`tag:x2lobby` → `autogroup:admin` ; `grants` (ou `acls`) : `tag:x2player` → `tag:x2lobby:8765` (tcp), `tag:x2player` → `tag:x2player:7200` (udp), `autogroup:member` → `*:*` (l'utilisateur garde tout).
- [ ] **Step 2:** écrire `tailscale.md` : coller les règles ; créer le client OAuth (portée `auth_keys` écriture, tag `tag:x2player`) et transmettre le secret à l'agent (fichier `~/Downloads/typex-build/lobby/.tailnet-key`, droits 600, ignoré par git) ; installer Tailscale sur le NAS (App Center QTS ; à défaut conteneur `tailscale/tailscale:stable` ARMv7, `TS_USERSPACE=true`, `TS_HOSTNAME=x2-lobby`, `TS_EXTRA_ARGS=--advertise-tags=tag:x2lobby`, réseau `host`) ; nom d'hôte `x2-lobby`.
- [ ] **Step 3 (vérif) :** `build.sh` avec la clé, lancer `dist/x2-tailnet --state /tmp/…` sur le Deck → `/status` `running` avec une IP 100.x ; `curl http://127.0.0.1:8765/health` → `ok` (lobby à travers Tailscale) ; l'appareil apparaît éphémère et étiqueté dans la console.
- [ ] **Step 4:** commit des docs.

### Task 7: Launcher, côté Rust : relais et lancement de match

**Files:**
- Modify: `launcher/src-tauri/src/lib.rs` (`launch_desktop` → `launch_desktop_with(…, extra_env)`, nouvelles commandes), `launcher/src-tauri/tauri.conf.json` (ressource `x2-tailnet`)
- Create: `launcher/src-tauri/src/tailnet.rs`

**Interfaces:**
- Produces (commandes Tauri, appelées depuis `src/lib/api.ts`) :
  - `tailnet_status() → {state, ip, error}` (lit `GET /status` ; programme absent → `{state:"missing"}`) ;
  - `tailnet_peer(ip: String)` ;
  - `launch_match(id: String, env: HashMap<String,String>)` : comme `launch` mais ajoute `env` par-dessus `entry.settings.launch()` sans rien enregistrer ;
  - `write_avatar(name: String, rgba: Vec<u8>) → String` : écrit 16 384 octets (64×64×4) dans `<data>/avatars/<name>.rgba`, rend le chemin ; refuse une autre taille.
- `tailnet.rs` : démarre `x2-tailnet --state <data>/tailnet --hostname x2-<aléatoire 6>` au démarrage du launcher (entrée standard en tube gardée ouverte ; tuée à la sortie) ; cherche le programme à côté de l'exécutable puis dans les ressources.
- Fonction pure testée : `merge_env(base: Vec<(String,String)>, extra: &HashMap<String,String>) -> Vec<(String,String)>` (extra remplace les clés communes).

- [ ] **Step 1:** test `cargo test merge_env` : `X2NET_MODE=host` de base remplacé par `join`, clé nouvelle ajoutée, ordre des autres conservé ; `write_avatar` avec 100 octets → erreur.
- [ ] **Step 2:** FAIL. **Step 3:** implémenter. **Step 4:** `sdk.sh "cd …/src-tauri && cargo test"` PASS ; `cargo build --release` sans erreur.

### Task 8: Launcher, client du lobby (sans interface)

**Files:**
- Create: `launcher/src/lib/lobby/protocol.ts` (types des messages de la tâche 3), `launcher/src/lib/lobby/matchLine.ts`, `launcher/src/lib/lobby/matchLine.test.ts`, `launcher/src/lib/lobby/avatar.ts`, `launcher/src/stores/lobby.ts`
- Modify: `launcher/src/stores/index.ts`, `launcher/src/lib/api.ts` (les 4 commandes de la tâche 7), `launcher/package.json` (script `test: node --test --experimental-strip-types src/lib/lobby/*.test.ts`)

**Interfaces:**
- Consumes: messages de la tâche 3, commandes de la tâche 7.
- Produces :
  - `parseMatchLine(line: string): {match:string, round:number, won:boolean} | null` pour `[x2-match] <match> <round> win|loss` ;
  - `toRgba64(file: Blob): Promise<Uint8Array>` et `toAvatarDataUrl(file: Blob): Promise<string>` (recadrage carré centré, 128 px, WebP qualité 0.85, rejet > 48 Ko avec « Image trop lourde (48 Ko maximum) ») ;
  - store `useLobby` : `{conn:"offline"|"connecting"|"online", reason:string, me:Profile|null, players:Player[], toasts:Toast[], challenges:Challenge[], match:Match|null, avatars:Record<hash,string>, login(p,pw), register(p,pw), logout(), challenge(to,game), answer(from,accept), setAvatar(file), setPassword(old,new), openProfile(pseudo)}` ;
  - adresse du lobby : `localStorage["x2lobby-url"]` si présent (tests : serveur local, sans relais), sinon `ws://127.0.0.1:8765` quand `tailnet_status().state==="running"`, reconnexion toutes les 5 s, `resume` avec le jeton gardé dans `localStorage["x2lobby-token"]` ; envoie `games` (jeux prêts) et `tailnet{ip}` à chaque connexion ;
  - à `match` : `tailnet_peer(peer)`, `write_avatar` des deux avatars, puis `launch_match(game, {X2NET_MODE: side===1?"host":"join", X2NET_PEER:"127.0.0.1:7201", X2NET_PORT:"7200", X2NET_DELAY:"3", X2NET_NAME:me, X2NET_MATCH:match, X2RANK_SERVER:"<rank>:<pts>", X2NET_AVATAR, X2NET_OP_AVATAR})` ; lit `game-output` via `parseMatchLine` → `result` ; `game-state` sans jeu → `match_end` puis `tailnet_peer("")`.
  - `conn:"offline"` avec `reason` lisible quand le relais est `missing`/`error` (Review Focus 4).

- [ ] **Step 1:** `matchLine.test.ts` : `"[x2-match] m42 3 win"` → `{match:"m42", round:3, won:true}` ; `"[x2-rang] …"` → null ; ligne tronquée → null.
- [ ] **Step 2:** `npm test` FAIL. **Step 3:** implémenter. **Step 4:** `npm test` et `npm run check` PASS.

### Task 9: Page Compte (connexion, avatar, profil et statistiques)

**Files:**
- Create: `launcher/src/pages/account/AccountPage.tsx`, `LoginForm.tsx`, `ProfileView.tsx`, `index.ts`
- Modify: `launcher/src/stores/ui.ts` (`Page` += `"account"`), `launcher/src/pages/index.ts`, `launcher/src/App.tsx`, `launcher/src/components/sidebar/Sidebar.tsx` (entrée « En ligne » au-dessus de « Bibliothèque », pastille verte si `conn==="online"`), `launcher/src/i18n/locales/*.json` (section `account`)

**Interfaces:**
- Consumes: `useLobby` (tâche 8) ; emblèmes : `x2-ranks.png` (planche 46 × 160×60) copiée dans `launcher/src/assets/ranks.png`.
- Vue non connectée : pseudo, mot de passe, « Se connecter », « Créer le compte », message d'erreur du serveur, état du relais.
- Vue connectée : avatar 96 px cliquable (choisir une image), pseudo, meilleur rang ; tableau par jeu : titre du jeu, emblème + nom du rang, barre `pts/need`, V, D, % (`—` si aucun match) ; ligne Total ; 10 derniers matchs ; « Changer le mot de passe », « Se déconnecter ». Même vue en lecture seule pour le profil d'un autre joueur.

- [ ] **Step 1:** `npm run check` après ajout des clés de traduction (fr, en ; anglais ailleurs).
- [ ] **Step 2:** vérification visuelle : maquette (`dist` + routage `#account`, Firefox headless `--screenshot`, comme pour les thèmes) contre le serveur local de la tâche 4 avec deux comptes et quelques manches enregistrées ; capture lue et conforme (avatar, tableau, %).
- [ ] **Step 3:** avatar de 2 Mo → message « Image trop lourde » côté launcher, avatar inchangé (Review Focus 5).

### Task 10: Joueurs en ligne, fenêtre de présence, défis, lancement

**Files:**
- Create: `launcher/src/components/lobby/PlayersPanel.tsx`, `PresenceToasts.tsx`, `ChallengeDialog.tsx`, `ChallengePicker.tsx`
- Modify: `launcher/src/App.tsx` (toasts et dialogue montés globalement), `AccountPage.tsx` (panneau à droite), locales

- [ ] **Step 1:** `PlayersPanel` : avatar, pseudo, pastille (vert `online`, orange `match`), meilleur rang ; « Défier » → `ChallengePicker` (jeux communs seulement ; aucun → bouton grisé avec « Aucun jeu en commun »).
- [ ] **Step 2:** `PresenceToasts` : en bas à droite, 5 s, 3 max, avatar + pseudo + pastille verte + « est en ligne » ; clic → profil.
- [ ] **Step 3:** `ChallengeDialog` : reste affiché, avatar, pseudo, jeu, compte à rebours 60 s, Accepter / Refuser ; `declined` → toast « X a refusé ».
- [ ] **Step 4:** test à deux launchers sur le Deck (second avec `XDG_DATA_HOME` séparé ; les deux avec `x2lobby-url` = serveur local de la tâche 4, `peer` = 127.0.0.1 et ports de jeu 7301/7302 comme le script deux instances) : connexion de B → toast chez A ; défi → dialogue chez B ; acceptation → les deux jeux se lancent connectés (carré vert), captures lues. `npm run check` PASS.

### Task 11: Jeu Linux : mode match, résultats, avatars dans le bandeau

**Files:**
- Modify: `~/.local/share/typex2-llvm/x2-utf8fix.c` section (12) (sauvegarde `.avant-lobby`), recompiler `x2-utf8fix.so`

**Interfaces:**
- Consumes: env `X2NET_MATCH`, `X2RANK_SERVER=<rang>:<points>`, `X2NET_AVATAR`, `X2NET_OP_AVATAR` (RGBA 64×64 ; chaque launcher fournit les deux avatars, rien n'est échangé entre les jeux).
- Produces : sur stderr, à chaque manche concordante, `[x2-match] <match> <seq> win|loss` (seq = `rk_seq` avant incrément) ; en mode match, `rk_load`/`rk_save` ne touchent pas `x2-rank.txt` (rang initial depuis `X2RANK_SERVER`, rang local mis à jour en mémoire pour l'affichage).
- Bandeau : `avatar | emblème | pseudo … pseudo | emblème | avatar`, avatar 60×60 aligné sur l'emblème (hauteur RK_EH), place vide sans fichier.

- [ ] **Step 1:** test : adapter le script deux instances (`scratchpad/rang`) avec `X2NET_MATCH=t1`, `X2RANK_SERVER=14:300` / `7:120`, deux avatars de test, déclarations 900:1 / 900:2 → `hote.log` contient `[x2-match] t1 0 win`, `invite.log` `[x2-match] t1 0 loss`, `rang-*.txt` inchangés ; capture écran du bandeau avec avatars, lue.
- [ ] **Step 2:** sans `X2NET_MATCH` : même test qu'avant (fichiers de rang modifiés comme aujourd'hui, pas de ligne `[x2-match]`).

### Task 12: Détection automatique de fin de combat, HSF2 d'abord

**Files:**
- Modify: `~/.local/share/typex2-llvm/x2-utf8fix.c` (`rk_auto`, x2-utf8fix.c:1230), table `RK_AUTO[]` par jeu
- Create: `lobby/docs/detection-hsf2.md` (adresses trouvées, méthode, captures), outil `main-build/memwatch.sh`

**Interfaces:**
- Produces : `typedef struct { const char *game; uint32_t addr; uint8_t size; int (*winner)(uint32_t prev, uint32_t now); } RkAuto;` ; `rk_auto(n)` lit la mémoire invitée (`x2_mem + addr`) une fois par image et rend 1 ou 2 (joueur gagnant du combat) au moment exact où le jeu l'affiche, sinon 0. Les deux consoles le voient à la même image (même partie) : pas d'échange réseau, `[x2-match]` imprimé comme pour une déclaration. L3/R3 reste la solution de secours pour les jeux sans entrée dans `RK_AUTO`, et est ignoré (message « résultat automatique ») pour ceux qui en ont une.
- Règle : un **combat** = le match du jeu (2 manches gagnantes selon le réglage), pas chaque manche.

- [ ] **Step 1:** `memwatch.sh` : lance HSF2 sans fenêtre (`rungame.sh`-like) avec `X2_INPUT` (pièces, start des deux joueurs, joueur 1 qui frappe en boucle, joueur 2 immobile) et un instantané de la mémoire du jeu toutes les 30 images (variable `X2FIX_MEMDUMP=dossier`, ajoutée dans x2-utf8fix.c, hors netplay) + capture d'écran aux mêmes images.
- [ ] **Step 2:** comparer les instantanés : octets qui passent 0→1→2 quand le joueur 1 gagne une manche puis le combat (compteur de manches J1/J2), octet d'état de scène « fin de combat » ; confirmer sur un 2e essai où le joueur 2 gagne. Noter adresses et captures dans `detection-hsf2.md`.
- [ ] **Step 3:** test : rejouer les deux scénarios avec la table HSF2 → le journal contient `[x2-rang] … victoire` à l'image de l'écran de victoire, côté J1 dans le 1er, côté J2 dans le 2e ; mode attraction seul (aucun combat de joueurs) → aucun résultat.
- [ ] **Step 4:** test en ligne deux instances (`X2NET_MATCH`) : `[x2-match] … win`/`loss` des deux côtés à la même image, sans L3/R3.
- [ ] **Step 5:** les autres jeux suivront un par un sur ce modèle (une tâche par jeu, hors de ce plan).

### Task 13: Jeu Windows : déclaration et résultats

**Files:**
- Modify: `~/Downloads/typex-build/win-net/x2-netwin.c` (sauvegarde `.avant-lobby`), `build.sh`

- [ ] **Step 1:** porter de la section (12) : `rk_auto` + table `RK_AUTO` (tâche 12), lecture L3/R3 maintenus 60 images, paquets `NP_PROFILE=4`/`NP_RESULT=5` (format identique, compatibilité Linux↔Windows), concordance, ligne `[x2-match] …` sur stderr ; pas de bandeau.
- [ ] **Step 2:** test croisé Linux ↔ Windows (Wine flatpak, `win-net/test`) avec `X2RANK_TEST` des deux côtés → lignes `[x2-match]` concordantes des deux côtés.

### Task 14: Paquets Linux et Windows, essai de bout en bout

**Files:**
- Create: `lobby/docs/paquets.md`, `main-build/build-win.sh`

- [ ] **Step 1:** Linux : AppImage reconstruite comme d'habitude (méthode `app-hsf2`/`appx`), `x2-tailnet` dans `usr/bin` ; sauvegarde `TypeX-Recomp.AppImage.avant-lobby` ; installer, launcher démarre, page Compte `running`.
- [ ] **Step 2:** Windows : `build-win.sh` (dans `sdk.sh`) : `cargo install cargo-xwin`, cible `x86_64-pc-windows-msvc`, `npm run tauri build -- --runner cargo-xwin --target x86_64-pc-windows-msvc --bundles nsis` ; zip `TypeX-Recomp-Windows-lobby.zip` avec l'installeur, `x2-tailnet.exe`, `libz-1.dll` (+ `libz-x2.dll`) et un LISEZMOI (fr). Vérifier sous Wine que le launcher s'ouvre et que la page Compte s'affiche.
- [ ] **Step 3:** bout en bout avec l'utilisateur : son Deck (local) + un ami (ou un PC Windows) par Internet : connexion, toast, défi, partie, déclaration, profil mis à jour des deux côtés.
