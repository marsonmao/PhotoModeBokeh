#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
[ -d "${SCENES:-}" ] || { echo "FAIL  no captured scenes: set SCENES in local.env (see README, Build)"; exit 1; }
LAST="${1:-$(git describe --tags --abbrev=0)}"; mkdir -p build/scenes; rm -f build/scenes/*.bmp build/scenes/*.txt; { git show "$LAST:src/shaders/PhotoBokeh.hlsl" 2>/dev/null || for p in $SHADER_PARTS; do git show "$LAST:src/shaders/$p.hlsl"; done; } > build/scenes/last.hlsl
[ build/scenes.exe -nt tests/scenes.cpp ] && [ build/scenes.exe -nt tests/gpu.h ] || compile scenes
echo "captured game scenes, $LAST against this folder"; bad=0; N=()
go() { local n="$1_$2_$3${5:+_close}"; N+=("$n"); while [ "$(jobs -rp | wc -l)" -ge 4 ]; do wait -n || true; done; build/scenes.exe build/scenes/last.hlsl $SHADER "$SCENES/$1" "$2" "build/scenes/$n.bmp" "@strength=$3" "@highlights=$4" "${@:5}" > "build/scenes/$n.txt" 2>&1 & }
H=1; ! grep -q HIGHLIGHTS build/scenes/last.hlsl || H=2.5
for s in body eye side side2 neon; do for m in live photo; do go $s $m 1.5 1; go $s $m 4 $H; done; done; for s in body side neon; do go $s live 1.5 1 @focus=4; go $s live 4 $H @focus=4; go $s photo 1.5 1 @focus=4; go $s photo 4 $H @focus=4 @move=0.3; done; go move moving 1.5 1; go move moving 4 $H; [ ! -d "$SCENES/cyan_48" ] || go cyan_48 photo 4 $H @first=10
wait; for n in "${N[@]}"; do cat "build/scenes/$n.txt"; grep -q "^ok" "build/scenes/$n.txt" || bad=1; done
exit $bad
