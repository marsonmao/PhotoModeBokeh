#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile highlights
build/highlights.exe "${1:-$SHADER}"
