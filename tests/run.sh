#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile test_mv
bad=0; declare -A P
start() { build/test_mv.exe "$1" $SHADER ${2:+"$2"} > "build/log/run_$1.txt" 2>&1 & P[$1]=$!; }
start 2.5 "$GAME_DIR/bin/x64/Cyberpunk2077.exe"; start 2.31 "${GAME_231_EXE:-}"; start 2.51 "${GAME_251_EXE:-}"
for v in 2.5 2.31 2.51; do wait "${P[$v]}" || bad=1; echo "game $v"; cat "build/log/run_$v.txt"; done
exit $bad
