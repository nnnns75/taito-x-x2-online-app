#!/bin/bash
# Compile x2-tailnet pour Linux et Windows (x86-64). Le secret OAuth est lu dans ../.tailnet-key
# (jamais dans le code source). Usage : ./build.sh
set -e
cd "$(dirname "$0")"
G=$HOME/Downloads/typex-build/go
export PATH=$G/bin:$PATH GOPATH=$HOME/Downloads/typex-build/gopath GOCACHE=$HOME/Downloads/typex-build/gocache GOTELEMETRY=off CGO_ENABLED=0
[ -x $G/bin/go ] || { echo "Go manquant dans $G (voir docs/plans, tâche 5)"; exit 1; }
KEY=${X2_TAILNET_KEY:-$(cat ../.tailnet-key 2>/dev/null || true)}
[ -n "$KEY" ] || { echo "secret OAuth manquant : ../.tailnet-key ou X2_TAILNET_KEY"; exit 1; }
mkdir -p dist
GOOS=linux GOARCH=amd64 go build -trimpath -ldflags "-s -w -X main.authKey=$KEY" -o dist/x2-tailnet .
GOOS=windows GOARCH=amd64 go build -trimpath -ldflags "-s -w -X main.authKey=$KEY" -o dist/x2-tailnet.exe .
ls -la dist
