#!/usr/bin/env bash
# Copies the current build into the game for testing. "deploy.sh shader" = shader only (reloads while the game runs).
set -euo pipefail; cd "$(dirname "$0")"; . ./env.sh
R="$GAME_DIR/red4ext/plugins/PhotoBokeh"; C="$GAME_DIR/bin/x64/plugins/cyber_engine_tweaks/mods/PhotoBokeh"; mkdir -p "$R" "$C"
cp -f src/shaders/PhotoBokeh.hlsl "$R/"; [ "${1:-}" = shader ] && exit 0
cp -f build/PhotoBokeh.dll "$R/"; cp -f src/cet/init.lua "$C/"
echo "deployed; restart the game to load the DLL"
