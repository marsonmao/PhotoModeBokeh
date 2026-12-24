#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile wait
build/wait.exe
