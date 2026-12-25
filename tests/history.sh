#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile history
build/history.exe $SHADER "$@"
