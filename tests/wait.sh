#!/usr/bin/env bash
# photos and changes of the settings, with the plugin's worker; no game needed
set -euo pipefail; cd "$(dirname "$0")/.."
. ./env.sh
"$T"/x86_64-w64-mingw32-clang++ -std=c++20 -O2 -static -Wno-unused-function -I$MH/include tests/wait.cpp build/obj/*.o -o build/wait.exe -luuid -lgdi32
build/wait.exe
