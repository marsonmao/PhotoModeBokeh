#!/usr/bin/env bash
# the dark screen shown while a photo is taken; opens a small window for about 5 seconds
set -euo pipefail; cd "$(dirname "$0")/.."
. ./env.sh
"$T"/x86_64-w64-mingw32-clang++ -std=c++20 -O2 -static -Wno-unused-function -I$MH/include tests/cover.cpp build/obj/*.o -o build/cover.exe -luuid -lgdi32
build/cover.exe
