#!/usr/bin/env bash
# the exposure fix through the plugin's Direct3D hooks, on the software renderer; no game needed.
# METER_SHADER in env.sh may point to the game's own shader (5e8aceca7cd4...), taken from your game: then that one is the reference
set -euo pipefail; cd "$(dirname "$0")/.."
. ./env.sh
"$T"/x86_64-w64-mingw32-clang++ -std=c++20 -O2 -static -Wno-unused-function -I$MH/include tests/meter.cpp build/obj/*.o -o build/meter.exe -luuid -lgdi32
build/meter.exe
[ -z "${METER_SHADER:-}" ] || build/meter.exe "$METER_SHADER"
