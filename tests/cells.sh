#!/usr/bin/env bash
# the 25 photo frames must add up to the live disc; runs on the CPU, no game needed
set -euo pipefail; cd "$(dirname "$0")/.."
T="${LLVM_MINGW:?folder of llvm-mingw}/bin"
$T/x86_64-w64-mingw32-clang++ -std=c++20 -O2 -static -Wno-unused-function -Ithird_party/minhook/include tests/cells.cpp build/obj/*.o -o build/cells.exe -luuid
build/cells.exe src/shaders/PhotoBokeh.hlsl build/cells
