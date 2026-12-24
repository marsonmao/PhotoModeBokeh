#!/usr/bin/env bash
# All offline tests in parallel. Run build.sh first. Needs Python with numpy, opencv-python and lupa, and the installed game (read only).
set -uo pipefail; cd "$(dirname "$0")/.."; . ./env.sh; mkdir -p build/log; bad=0
declare -A P
# measures waiting times, so it runs before the others
if bash tests/wait.sh > build/log/wait.txt 2>&1; then echo "ok    wait"; else echo "FAIL  wait (build/log/wait.txt)"; bad=1; fi
bash tests/run.sh   > build/log/run.txt   2>&1 & P[run]=$!
bash tests/cells.sh > build/log/cells.txt 2>&1 & P[cells]=$!
bash tests/foreground.sh > build/log/foreground.txt 2>&1 & P[foreground]=$!
bash tests/cover.sh > build/log/cover.txt 2>&1 & P[cover]=$!
bash tests/light.sh > build/log/light.txt 2>&1 & P[light]=$!
bash tests/meter.sh > build/log/meter.txt 2>&1 & P[meter]=$!
bash tests/zone.sh  > build/log/zone.txt  2>&1 & P[zone]=$!
"$PYTHON" -I tests/hlsl_check.py src/shaders/PhotoBokeh.hlsl > build/log/hlsl.txt 2>&1 & P[hlsl]=$!
bash tests/lua.sh   > build/log/lua.txt   2>&1 & P[lua]=$!
"$PYTHON" -I tests/zip_check.py > build/log/zip.txt 2>&1 & P[zip]=$!
for n in "${!P[@]}"; do if wait "${P[$n]}"; then echo "ok    $n"; else echo "FAIL  $n (build/log/$n.txt)"; bad=1; fi; done
exit $bad
