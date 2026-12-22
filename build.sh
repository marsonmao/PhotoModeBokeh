#!/usr/bin/env bash
# Builds build/PhotoBokeh.dll (RED4ext plugin) with llvm-mingw and MinHook.
set -euo pipefail; cd "$(dirname "$0")"; . ./env.sh
[ -f $MH/src/hook.c ] || git submodule update --init
mkdir -p build/obj
for f in $MH/src/buffer.c $MH/src/hook.c $MH/src/trampoline.c $MH/src/hde/hde64.c; do
  "$T/x86_64-w64-mingw32-clang" -O2 -c "$f" -I$MH/include -o "build/obj/$(basename "$f" .c).o"
done
"$T/x86_64-w64-mingw32-clang++" -std=c++20 -O2 -shared -static -Wall -Wno-unused-function \
  -I$MH/include src/PhotoBokeh.cpp build/obj/*.o -o build/PhotoBokeh.dll -luuid -lgdi32 -Wl,--exclude-all-symbols
ls -la build/PhotoBokeh.dll
