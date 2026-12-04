#!/bin/bash
# Enregistre dans ce dépôt les changements du launcher (qui n'est pas sous git) : lobby.patch + nouveaux fichiers.
R=/home/deck/Downloads/typex-build/main-build/src-main/launcher; D=$(cd "$(dirname "$0")" && pwd)
cd $R; : > $D/lobby.patch
for o in $(find src src-tauri/src src-tauri/*.json package.json -name '*.avant-lobby' 2>/dev/null | sort); do diff -u "$o" "${o%.avant-lobby}" >> $D/lobby.patch; done
rm -rf $D/nouveaux; mkdir -p $D/nouveaux
for f in src-tauri/src/tailnet.rs src/assets/ranks.png src/stores/lobby.ts src/hooks/useLobbyConnection.ts src/components/lobby/*.ts* src/pages/account/*.tsx src/lib/lobby/*.ts tests/*.ts $(find src/lib/lobby src/pages/account src/components/lobby -type f 2>/dev/null); do mkdir -p $D/nouveaux/$(dirname $f); cp $f $D/nouveaux/$f; done
