#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile bloom
build/bloom.exe
build/bloom.exe small
build/bloom.exe game
