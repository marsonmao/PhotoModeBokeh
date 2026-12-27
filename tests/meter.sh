#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile meter
for v in 2.5 2.31; do
  build/meter.exe $v
  s="METER_SHADER_${v/./}"; [ -z "${!s:-}" ] || build/meter.exe $v "${!s}"
done
