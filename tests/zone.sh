#!/usr/bin/env bash
# the shader's 'keep the sharp zone' step against the ideal picture; runs on the CPU, no game needed
set -euo pipefail; cd "$(dirname "$0")/.."
T="${LLVM_MINGW:?folder of llvm-mingw}/bin"
$T/x86_64-w64-mingw32-clang++ -std=c++20 -O2 -static tests/zone.cpp -o build/zone.exe
"${PYTHON:-python}" tests/warp_sim.py 2 shader
