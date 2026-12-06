#!/bin/bash
# Construit libz-1.dll (netplay Windows) avec le clang portable du paquet Linux.
cd "$(dirname "$0")"
L=../TypeX-Recomp-0.9.1-Linux-SteamOS/llvm/bin
"$L/clang" --target=x86_64-w64-mingw32 -O2 -ffreestanding -nostdlib -mno-stack-arg-probe -fno-stack-protector \
  -Wall -Wno-unused-function -shared -fuse-ld=lld -Wl,--entry=DllMainCRTStartup -Wl,--no-insert-timestamp \
  x2-netwin.c libz-1.def -o libz-1.dll
