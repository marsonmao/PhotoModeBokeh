#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile bloom
build/bloom.exe "$GAME_DIR/engine/staticshader_final.cache" ${BLOOM_CACHES:-}
