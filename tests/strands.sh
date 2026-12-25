#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile strands; bad=0; S="${STRANDS_SHADER:-$SHADER}"
n=0; go() { n=$((n + 1)); { echo "$1"; build/strands.exe $S "${@:2}" || echo "FAILED"; } > "build/log/strands_$n.txt" & [ $((n % 4)) = 0 ] && wait || true; }
go "hair over lights, depth 1/2" @ds=2 @max=52,60,5,5,4
go "hair over lights, depth 1/3" @ds=3 @max=68,76,6,14,7
go "hair as dark as the night behind it, depth 1/2" @ds=2 @same @max=62,60,5,8,8
go "hair as dark as the night behind it, depth 1/3" @ds=3 @same @max=78,76,6,19,11
go "see-through hair edge in a big light, depth 1/2" @ds=2 @fringe @max=65,5,5,3,3
go "see-through hair edge in a big light, depth 1/3" @ds=3 @fringe @max=70,5,5,4,3
go "skin edge, depth 1/2" @ds=2 @body @max=115,5,10,5,60
go "skin edge, depth 1/3" @ds=3 @body @max=115,5,11,6,60
go "blur that grows slowly, depth 1/3" @ds=3 @ramp @max=17,1,2,1,3
H="HISTORY=1 @still=1"
go "still picture, hair over lights, depth 1/2" @ds=2 $H @warm=20 @frames=3 @calm=1 @max=42,60,5,4,2
go "still picture, hair over lights, depth 1/3" @ds=3 $H @warm=20 @frames=3 @calm=1 @max=46,60,5,7,4
go "still picture, hair as dark as the night, depth 1/3" @ds=3 @same $H @warm=20 @frames=3 @calm=1.5 @max=62,62,5,15,7
go "still picture, see-through hair edge, depth 1/3" @ds=3 @fringe $H @warm=20 @frames=3 @calm=0.8 @max=56,5,5,2,3
go "still picture, skin edge, depth 1/3" @ds=3 @body $H @warm=20 @frames=3 @calm=0.5 @max=115,5,6,5,60
go "still picture, slowly growing blur, depth 1/3" @ds=3 @ramp $H @warm=20 @frames=1 @max=17,1,2,1,3
go "hair jumps to the side: no trace on that frame" @ds=3 $H @warm=20 @frames=1 @move=20 @max=60,70,6,14,8
go "body jumps to the side: no trace on that frame" @ds=3 @body $H @warm=20 @frames=1 @move=20 @max=60,40,10,8,15
go "hair swings one pixel a frame" @ds=3 $H @swing=1 @warm=8 @frames=3 @max=72,70,6,16,9
go "the lights come on: no trace on that frame" @ds=3 $H @warm=20 @frames=1 @lights=20 @max=60,60,5,8,4
O="$H @warm=32 @frames=4"
go "slightly blurred hair, blur 2, depth 1/3" @ds=3 @own=2 $O @calm=1.9 @max=66,62,6,5,8
go "slightly blurred hair, blur 5, depth 1/3" @ds=3 @own=5 $O @calm=0.6 @max=32,26,5,2,3
go "slightly blurred hair, blur 5, depth 1/2" @ds=2 @own=5 $O @calm=0.5 @max=35,22,5,2,3
go "slightly blurred hair, blur 16, depth 1/3" @ds=3 @own=16 $O @calm=0.4 @max=32,8,5,2,2
go "hair a little in front of the focus, depth 1/3" @ds=3 @own=-5 $O @calm=0.7 @max=26,28,4,2,2
go "hair on both sides of the focus, depth 1/3" @ds=3 @own=-6,14 $O @calm=1.1 @max=46,70,5,5,5
go "hair with blur 1.5 to 8, depth 1/3" @ds=3 @own=1.5,8 $O @calm=1 @max=45,34,5,3,4
go "see-through hair edge, blur 5, depth 1/3" @ds=3 @fringe @own=5 $O @calm=0.4 @max=20,3,3,2,2
go "see-through hair edge, blur 8, depth 1/2" @ds=2 @fringe @own=8 $O @calm=0.4 @max=21,3,3,2,2
go "see-through hair edge in front of the focus, depth 1/3" @ds=3 @fringe @own=-5 $O @calm=0.4 @max=15,3,3,2,2
go "one frame, slightly blurred hair, blur 2" @ds=3 @own=2 @max=76,66,6,4,9
go "one frame, slightly blurred hair, blur 5" @ds=3 @own=5 @calm=5 @max=40,32,5,3,3
go "one frame, see-through hair edge, blur 5" @ds=3 @fringe @own=5 @calm=1.6 @max=44,3,3,2,2
L="@light"
go "light hair over lights, depth 1/2" @ds=2 $L @calm=9 @max=42,28,18,5,4
go "light hair over lights, depth 1/3" @ds=3 $L @calm=15 @max=55,40,23,15,11
go "light see-through hair edge, depth 1/3" @ds=3 $L @fringe @calm=2.8 @max=60,5,8,4,3
go "light skin edge, depth 1/3" @ds=3 $L @body @calm=0.4 @max=112,5,15,5,60
go "light hair, blur 5, depth 1/3" @ds=3 $L @own=5 @calm=14 @max=40,18,33,3,4
go "lamps as bright as the hair, depth 1/3" @ds=3 $L @lamp=0.045 @calm=12 @max=24,18,22,23,3
go "lamps as bright as the see-through edge, depth 1/3" @ds=3 $L @fringe @lamp=0.045 @calm=1.8 @max=20,14,9,3,2
go "still picture, light hair over lights" @ds=3 $L $H @warm=20 @frames=3 @calm=1.6 @max=38,28,19,5,4
go "still picture, light see-through hair edge" @ds=3 $L @fringe $H @warm=20 @frames=3 @calm=0.8 @max=48,3,8,4,2
go "still picture, light skin edge" @ds=3 $L @body $H @warm=20 @frames=3 @calm=0.2 @max=112,5,13,5,60
go "still picture, light hair, blur 5" @ds=3 $L @own=5 $O @calm=3.4 @max=27,13,33,3,3
go "still picture, lamps as bright as the hair" @ds=3 $L @lamp=0.045 $H @warm=20 @frames=3 @calm=1.6 @max=17,16,19,9,2
wait; for i in $(seq $n); do cat "build/log/strands_$i.txt"; grep -q "^FAIL" "build/log/strands_$i.txt" && bad=1; done
exit $bad
