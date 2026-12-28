#!/usr/bin/env bash
set -euo pipefail; cd "$(dirname "$0")"; . ./env.sh
R="$GAME_DIR/red4ext/plugins/PhotoBokeh"; C="$GAME_DIR/bin/x64/plugins/cyber_engine_tweaks/mods/PhotoBokeh"; mkdir -p "$R" "$C"
join_shader; cp -f build/PhotoBokeh.hlsl "$R/"; [ "${1:-}" = shader ] && exit 0
cp -f build/PhotoBokeh.dll "$R/"; cp -f src/cet/init.lua "$C/"
echo "deployed; restart the game to load the DLL"
