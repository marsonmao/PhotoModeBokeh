#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"; bad=0; declare -A P
check() { if "${@:2}"; then echo "ok    $1"; else echo "FAIL  $1 (build/log/$1.txt)"; bad=1; fi; }
start() { "${@:2}" > "build/log/$1.txt" 2>&1 & P[$1]=$!; }
start wait bash tests/wait.sh; check wait wait "${P[wait]}"; unset 'P[wait]'
for n in run highlights cells foreground person strands history cover light meter zone wrapped layers lua bloom starburst see_through; do start $n bash tests/$n.sh; done
[ -z "${CLANG_FORMAT:-}" ] || start format "$PYTHON" -I tests/format.py "$CLANG_FORMAT" --check
start hlsl "$PYTHON" -I tests/hlsl_check.py $SHADER; start zip "$PYTHON" -I tests/zip_check.py
for n in "${!P[@]}"; do check "$n" wait "${P[$n]}"; done
exit $bad
