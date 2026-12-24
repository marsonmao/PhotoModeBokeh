#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile test_mv
build/test_mv.exe "$GAME_DIR/bin/x64/Cyberpunk2077.exe" $SHADER ${GAME_251_EXE:+"$GAME_251_EXE"}
