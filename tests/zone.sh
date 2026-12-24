#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile zone
"$PYTHON" tests/warp_sim.py 2 shader
