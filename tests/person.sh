#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile person
build/person.exe "${1:-$SHADER}"
