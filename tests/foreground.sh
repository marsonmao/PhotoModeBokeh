#!/usr/bin/env bash
# a blurred object in front of bright lights keeps a clean edge, and photos averaged as real light look like the live view; runs on the CPU, no game needed
set -euo pipefail; cd "$(dirname "$0")/.."
. ./env.sh
"$T"/x86_64-w64-mingw32-clang++ -std=c++20 -O2 -static -Wno-unused-function -I$MH/include tests/foreground.cpp build/obj/*.o -o build/foreground.exe -luuid -lgdi32
go() { build/foreground.exe src/shaders/PhotoBokeh.hlsl "build/$1.f32" @look "${@:2}" > "build/log/$1.txt"; }
mkdir -p build/log; P=()
go hair @ref @hair @light & P+=($!); go fg_old & P+=($!); wait "${P[@]}" 2>/dev/null || true; for p in "${P[@]}"; do wait "$p" || true; done
P=(); go fg_live @live @lamp=2 & P+=($!); go fg_light @light @lamp=2 @fly & P+=($!); go fg_live10 @live @lamp=10 & P+=($!); go fg_light10 @light @lamp=10 & P+=($!); for p in "${P[@]}"; do wait "$p" || true; done
P=(); go fg_near_live @live @lamp=10 @back=2.494 @near=2 & P+=($!); go fg_near @light @lamp=10 @back=2.494 @near=2 @fly & P+=($!); for p in "${P[@]}"; do wait "$p" || true; done
P=(); go fg_close_live @live @front=0.6 @near=20 & P+=($!); go fg_close @light @front=0.6 @near=20 & P+=($!); for p in "${P[@]}"; do wait "$p" || true; done
cat build/log/{hair,fg_old,fg_live,fg_light}.txt; bad=0; if grep -q FAIL build/log/{hair,fg_old,fg_live,fg_light}.txt; then bad=1; fi
"$PYTHON" -I tests/photo_like_live.py build || bad=1
exit $bad
