#!/usr/bin/env bash
# offline checks of the moving camera; needs only the game's exe file (read)
set -euo pipefail; cd "$(dirname "$0")/.."
. ./env.sh
"$T"/x86_64-w64-mingw32-clang++ -std=c++20 -O2 -static -Wno-unused-function -I$MH/include tests/test_mv.cpp build/obj/*.o -o build/test_mv.exe -luuid -lgdi32
build/test_mv.exe "$GAME_DIR/bin/x64/Cyberpunk2077.exe" src/shaders/PhotoBokeh.hlsl
