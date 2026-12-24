#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile cover
build/cover.exe
