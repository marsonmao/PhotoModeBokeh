#!/usr/bin/env bash
# Vortex-ready zip: game-root layout.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"; cd "$here"
ver=$(sed -nE 's/#define PB_VERSION_(MAJOR|MINOR|PATCH) ([0-9]+)/\2/p' src/PhotoBokeh.cpp | paste -sd.)
stage=build/stage; rm -rf "$stage"; mkdir -p "$stage/red4ext/plugins/PhotoBokeh" "$stage/bin/x64/plugins/cyber_engine_tweaks/mods/PhotoBokeh"
cp build/PhotoBokeh.dll src/shaders/PhotoBokeh.hlsl "$stage/red4ext/plugins/PhotoBokeh/"
cp third_party/minhook/LICENSE.txt "$stage/red4ext/plugins/PhotoBokeh/THIRD_PARTY_MinHook_LICENSE.txt"
cp src/cet/init.lua "$stage/bin/x64/plugins/cyber_engine_tweaks/mods/PhotoBokeh/"
out="$here/dist/PhotoModeBokeh_v$ver.zip"; mkdir -p dist; rm -f "$out"
PY="${PYTHON:-python}"
"$PY" -I -c "import zipfile,os,sys; st,out=sys.argv[1],sys.argv[2]
z=zipfile.ZipFile(out,'w',zipfile.ZIP_DEFLATED)
[z.write(os.path.join(r,f),os.path.relpath(os.path.join(r,f),st).replace(os.sep,'/')) for r,_,fs in os.walk(st) for f in fs]
z.close(); print('\\n'.join(zipfile.ZipFile(out).namelist()))" "$stage" "$out"
echo "$out"
