#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
"$PYTHON" -I tests/layers.py
export CXX="$T/x86_64-w64-mingw32-clang++" INC="$MH/include"
find src -name '*.h' | xargs -P 4 -I{} sh -c '"$CXX" -std=c++20 -x c++ -fsyntax-only -Wno-pragma-once-outside-header "-I$INC" {} || { echo "FAIL {} needs a file it does not include"; exit 1; }'
echo "ok   every file includes what it uses"
