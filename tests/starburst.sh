#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile starburst
build/starburst.exe
build/starburst.exe full | tail -1
