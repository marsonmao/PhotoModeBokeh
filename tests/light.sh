#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile light
build/light.exe & part=$!
echo "pictures that fill their memory to the last byte"; build/light.exe full
wait $part
