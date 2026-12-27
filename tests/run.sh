#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile test_mv
build/test_mv.exe "$GAME_DIR/bin/x64/Cyberpunk2077.exe" $SHADER 2.5 ${GAME_251_EXE:+"$GAME_251_EXE"}
build/test_mv.exe "${GAME_231_EXE:-}" $SHADER 2.31
