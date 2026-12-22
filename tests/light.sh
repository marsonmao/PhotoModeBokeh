#!/usr/bin/env bash
# the average in real light through the plugin's Direct3D hooks, on the software renderer; no game needed
set -euo pipefail; cd "$(dirname "$0")/.."
. ./env.sh
"$T"/x86_64-w64-mingw32-clang++ -std=c++20 -O2 -static -Wno-unused-function -I$MH/include tests/light.cpp build/obj/*.o -o build/light.exe -luuid -lgdi32
build/light.exe
