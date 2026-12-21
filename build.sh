#!/usr/bin/env bash
# Builds PhotoBokeh.dll (RED4ext plugin) with llvm-mingw + MinHook (BSD-2, built from source).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"; cd "$here"
T="${LLVM_MINGW:?folder of llvm-mingw}/bin"
MH=third_party/minhook
mkdir -p build/obj
for f in $MH/src/buffer.c $MH/src/hook.c $MH/src/trampoline.c $MH/src/hde/hde64.c; do
  $T/x86_64-w64-mingw32-clang -O2 -c "$f" -I$MH/include -o build/obj/$(basename "$f" .c).o
done
$T/x86_64-w64-mingw32-clang++ -std=c++20 -O2 -shared -static -Wall -Wno-unused-function \
  -I$MH/include src/PhotoBokeh.cpp build/obj/*.o -o build/PhotoBokeh.dll -luuid -Wl,--exclude-all-symbols
$T/llvm-objdump -p build/PhotoBokeh.dll | grep -E "DLL Name|^\s+[0-9]+\s+0x[0-9a-f]+\s+(Main|Query|Supports)"
ls -la build/PhotoBokeh.dll
