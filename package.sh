#!/usr/bin/env bash
# Makes the release zip in dist/ (Vortex-ready, game folder layout). Run build.sh first.
set -euo pipefail; cd "$(dirname "$0")"; . ./env.sh
ver=$(sed -nE 's/#define PB_VERSION_(MAJOR|MINOR|PATCH) ([0-9]+)/\2/p' src/PhotoBokeh.cpp | paste -sd.)
stage=build/stage; rm -rf "${stage:?}"
R="$stage/red4ext/plugins/PhotoBokeh"; C="$stage/bin/x64/plugins/cyber_engine_tweaks/mods/PhotoBokeh"; mkdir -p "$R" "$C" dist
cp build/PhotoBokeh.dll src/shaders/PhotoBokeh.hlsl LICENSE "$R/"
cp $MH/LICENSE.txt "$R/THIRD_PARTY_MinHook_LICENSE.txt"
cp third_party/COPYING.MinGW-w64-runtime.txt "$R/THIRD_PARTY_MinGW-w64_LICENSE.txt"
cp src/cet/init.lua "$C/"
out="dist/PhotoModeBokeh_v$ver.zip"; rm -f "$out"
"$PYTHON" -I - "$stage" "$out" <<'P'
import os, sys, zipfile
stage, out = sys.argv[1:3]
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
    for r, _, fs in os.walk(stage):
        for f in fs: z.write(os.path.join(r, f), os.path.relpath(os.path.join(r, f), stage).replace(os.sep, '/'))
print('\n'.join(zipfile.ZipFile(out).namelist()))
P
echo "$out"
