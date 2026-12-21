# Multi-Arcade Recomp

*(anciennement « Taito Type X / X2 Online » / « Type X Recomp »)*

Version de [nnnns75](https://github.com/nnnns75), basée sur [Type X Recomp](https://github.com/PabloVSouza/typex2-recomp) (GPL v3), avec :

- **Jeu en ligne** entre amis : un lobby (comptes, avatars, rangs, défis) hébergé sur un NAS, relié par
  Tailscale intégré à l'application (`lobby/`), et un module réseau pour Linux (`netplay/linux/`) et
  Windows (`netplay/windows/`, chargé comme `libz-1.dll`).
- **0.9.6 / 0.9.7** : application renommée **Multi-Arcade Recomp** ; section **Neo-Geo** (47 jeux via
  [neogecomp](https://github.com/tmcleroy/neogecomp), jeu en ligne par le lobby) ; section **Hyper Neo-Geo 64**
  (Fatal Fury : Wild Ambition, Samurai Shodown 64 et Warriors Rage, rollback, manettes, sous Wine) ;
  effets vidéo CRT (courbure, scanlines, masque, bloom, pixels entiers, bords flous) pour tous les jeux ;
  pochettes pour tous les nouveaux jeux. Voir le [README](README.md) et le [CHANGELOG](CHANGELOG.md).
- **Version Windows** compilée depuis Linux (llvm-mingw), en plus de Linux / SteamOS.
- **0.9** : Raiden III / IV, Yatagarasu, Ikaruga, Akai Katana Shin, En-Eins, Chaos Breaker 2011 jouables ;
  Senjin Aleste (portage natif) ; partie directe IP à IP avec amis et ouverture automatique du port
  (UPnP / NAT-PMP) ; favoris, joueurs par jeu, rangs dans la liste, logos et infos automatiques ;
  apparences Taito / Nuit aussi sous Windows.
- Correctifs de la version 0.8 : son de 3rd Strike, polices et plantages sous Windows, mémoire du jeu
  engagée à la demande sous Windows, etc. (voir les LISEZMOI des paquets).

Les mises à jour de l'application ne viennent que de ce dépôt (onglet Releases).

## Installer

Télécharger le paquet de son système dans **Releases** :

- `TypeX-Recomp-<version>-Linux-SteamOS.zip` : extraire, lancer `./installer-raccourci.sh` puis le menu.
- `TypeX-Recomp-<version>-Windows.zip` : extraire où l'on veut (garder le dossier entier), lancer
  `Multi-Arcade Recomp.exe`.

Aucun jeu n'est fourni : chacun utilise ses propres jeux. Le code généré à partir des jeux n'est jamais
publié ici.

## Contenu du dépôt

| Dossier | Rôle |
|---|---|
| `launcher/` | l'application (Tauri : Rust + React) |
| `runtime/`, `recompiler/`, `tools/` | le lecteur et le recompilateur (Type X Recomp) |
| `lobby/server/` | le serveur du lobby (Node.js, WebSocket, SQLite) |
| `lobby/tailnet/` | `x2-tailnet`, le relais Tailscale intégré (Go) ; la clé est ajoutée à la compilation, jamais dans le code |
| `lobby/docs/` | conception, déploiement sur le NAS, réglages Tailscale |
| `netplay/` | le module de jeu en ligne (Linux : `x2-utf8fix.c` ; Windows : `x2-netwin.c`) |

Licence : GPL v3 (voir `LICENSE`), comme le projet d'origine ; licences des composants dans
`THIRD-PARTY.md`.
