# Mise à jour du serveur du lobby sur le NAS (QNAP TS-431P)

Le nouveau serveur garde la même base (`/share/Public/lobby/data/lobby.db`) : les comptes existants
restent valables (la base est complétée automatiquement au premier démarrage).

## 1. Sauvegarder (sur le NAS, en SSH)

    ssh nnnns@192.168.1.71
    export DOCKER_HOST=unix:///var/run/system-docker.sock
    cd /share/Public/lobby
    cp data/lobby.db data/lobby.db.avant-v2
    cp server.js server.js.avant-v2

## 2. Copier les fichiers (depuis le Steam Deck, dans un terminal)

    cd ~/Downloads/typex-build/lobby/server
    for f in server.js hub.js store.js rank.js package.json; do
      ssh nnnns@192.168.1.71 "cat > /share/Public/lobby/$f" < $f
    done

(`scp` est refusé par ce NAS : on copie par `ssh` + `cat`. Clé dédiée : `~/.ssh/claude_nas_ed25519`.)

## 3. Installer et redémarrer (sur le NAS)

    cd /share/Public/lobby
    docker run --rm -v /share/Public/lobby:/app -w /app node:22-bookworm-slim npm install --omit=dev
    docker rm -f lobby
    docker run -d --name lobby --restart unless-stopped --memory 128m \
      -p 8765:8765 -v /share/Public/lobby:/app -w /app \
      node:22-bookworm-slim node server.js
    docker logs lobby

Attendu : « Lobby en écoute sur le port 8765 » (l'avertissement SQLite « experimental » est normal).

## 4. Vérifier (depuis le Deck)

    curl http://192.168.1.71:8765/health          → ok

## En cas de problème : revenir à l'ancienne version

    docker rm -f lobby
    cp server.js.avant-v2 server.js
    cp data/lobby.db.avant-v2 data/lobby.db
    (puis la même commande docker run qu'au point 3)
