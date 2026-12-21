#!/usr/bin/env bash
# offline checks of the moving camera; needs only the game's exe file (read)
set -euo pipefail; cd "$(dirname "$0")/.."
T="${LLVM_MINGW:?folder of llvm-mingw}/bin"
$T/x86_64-w64-mingw32-clang++ -std=c++20 -O2 -static -Wno-unused-function -Ithird_party/minhook/include tests/test_mv.cpp build/obj/*.o -o build/test_mv.exe -luuid
build/test_mv.exe "C:/Program Files (x86)/Steam/steamapps/common/Cyberpunk 2077/bin/x64/Cyberpunk2077.exe" src/shaders/PhotoBokeh.hlsl
