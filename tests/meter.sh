#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile meter
build/meter.exe
[ -z "${METER_SHADER:-}" ] || build/meter.exe "$METER_SHADER"
