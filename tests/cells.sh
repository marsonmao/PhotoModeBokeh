#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile cells
build/cells.exe $SHADER build/cells22 22 > build/log/cells22.txt & p=$!
build/cells.exe $SHADER build/cells
echo '22 lens points (real light):'; wait $p && cat build/log/cells22.txt || { cat build/log/cells22.txt; exit 1; }
