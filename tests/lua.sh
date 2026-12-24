#!/usr/bin/env bash
set -euo pipefail; cd "$(dirname "$0")/.."
. ./env.sh
"$T"/x86_64-w64-mingw32-clang++ -std=c++20 -O1 -static -municode -Wno-unused-function -I$MH/include tests/contract.cpp build/obj/*.o -o build/contract.exe -luuid -lgdi32
"$PYTHON" -I tests/lua_check.py src/cet/init.lua build/contract.exe
