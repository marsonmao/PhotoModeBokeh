#!/usr/bin/env bash
# a blurred object in front of bright lights keeps a clean edge; runs on the CPU, no game needed
set -euo pipefail; cd "$(dirname "$0")/.."
. ./env.sh
"$T"/x86_64-w64-mingw32-clang++ -std=c++20 -O2 -static -Wno-unused-function -I$MH/include tests/foreground.cpp build/obj/*.o -o build/foreground.exe -luuid -lgdi32
build/foreground.exe src/shaders/PhotoBokeh.hlsl build/hair.f32 @ref @hair > build/log/hair.txt & hair=$!
build/foreground.exe src/shaders/PhotoBokeh.hlsl build/foreground.f32
build/foreground.exe src/shaders/PhotoBokeh.hlsl build/foreground_live.f32 @live
wait $hair && cat build/log/hair.txt
