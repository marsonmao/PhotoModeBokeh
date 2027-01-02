#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile see_through
[ $# = 0 ] || exec build/see_through.exe $SHADER "$@"
build/see_through.exe $SHADER live & part=$!
build/see_through.exe $SHADER same
wait $part
