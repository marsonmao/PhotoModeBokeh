#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile strands; bad=0; S="${STRANDS_SHADER:-$SHADER}"
go() { echo "$1"; build/strands.exe $S "${@:2}" || bad=1; }
go "hair over lights, depth 1/2" @ds=2 @max=52,60,5,5,4
go "hair over lights, depth 1/3" @ds=3 @max=68,76,6,14,7
go "hair as dark as the night behind it, depth 1/2" @ds=2 @same @max=62,60,5,8,8
go "hair as dark as the night behind it, depth 1/3" @ds=3 @same @max=78,76,6,19,11
go "see-through hair edge in a big light, depth 1/2" @ds=2 @fringe @max=65,5,5,3,3
go "see-through hair edge in a big light, depth 1/3" @ds=3 @fringe @max=70,5,5,4,3
go "skin edge, depth 1/2" @ds=2 @body @max=115,5,10,5,60
go "skin edge, depth 1/3" @ds=3 @body @max=115,5,11,6,60
go "blur that grows slowly, depth 1/3" @ds=3 @ramp @max=17,1,2,1,3
exit $bad
