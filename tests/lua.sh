#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile contract -municode
"$PYTHON" -I tests/lua_check.py src/cet/init.lua build/contract.exe
