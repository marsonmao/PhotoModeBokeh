#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
awk '/^[a-z].*\(/ { fn = $0 } /o_(Create|Load)[A-Za-z]*\(/ && fn !~ / h_[A-Za-z]*\(/ { print "FAIL " FILENAME ":" FNR ": calls a hooked device function directly, use the object: " $0; bad = 1 } END { exit bad }' $(find src -name '*.h' -o -name '*.cpp')
compile wrapped; bad=0; declare -A P
for m in none list late closed odd nodevice; do build/wrapped.exe $m > build/log/wrapped_$m.txt 2>&1 & P[$m]=$!; done
for m in "${!P[@]}"; do wait "${P[$m]}" || bad=1; echo "== $m"; grep -v "hook .*MH_OK\|found \|dispatch \|DoF constants" build/log/wrapped_$m.txt; done
exit $bad
