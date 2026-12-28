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
go "blur that grows slowly, depth 1/3" @ds=3 @ramp @highlights=2.5 @max=17,1,2,1,3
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
go "slightly blurred hair, blur 2, depth 1/3" @ds=3 @own=2 $O @highlights=2.5 @calm=1.9 @max=66,62,6,5,8
go "slightly blurred hair, blur 5, depth 1/3" @ds=3 @own=5 $O @calm=0.6 @max=32,26,5,2,3
go "slightly blurred hair, blur 5, depth 1/2" @ds=2 @own=5 $O @calm=0.5 @max=35,22,5,2,3
go "slightly blurred hair, blur 16, depth 1/3" @ds=3 @own=16 $O @calm=0.4 @max=32,8,5,2,2
go "hair a little in front of the focus, depth 1/3" @ds=3 @own=-5 $O @calm=0.7 @max=26,28,4,2,2
go "hair on both sides of the focus, depth 1/3" @ds=3 @own=-6,14 $O @calm=1.1 @max=46,70,5,5,5
go "hair with blur 1.5 to 8, depth 1/3" @ds=3 @own=1.5,8 $O @calm=1 @max=45,34,5,3,4
go "see-through hair edge, blur 5, depth 1/3" @ds=3 @fringe @own=5 $O @calm=0.4 @max=20,3,3,2,2
go "see-through hair edge, blur 8, depth 1/2" @ds=2 @fringe @own=8 $O @calm=0.4 @max=21,3,3,2,2
go "see-through hair edge in front of the focus, depth 1/3" @ds=3 @fringe @own=-5 $O @calm=0.4 @max=16.1,3,3,2,2
go "one frame, slightly blurred hair, blur 2" @ds=3 @own=2 @max=76,66,6,4,9
go "one frame, slightly blurred hair, blur 5" @ds=3 @own=5 @calm=5 @max=40,32,5,3,3
go "one frame, see-through hair edge, blur 5" @ds=3 @fringe @own=5 @calm=1.6 @max=44,3,3,2,2
L="@light"
go "light hair over lights, depth 1/2" @ds=2 $L @haze=0.8,1.8 @calm=9 @max=42,29.9,18,5,4
go "light hair over lights, depth 1/3, without the mask buffer" @ds=3 $L @haze=1.2,4.7 @calm=16.4 @max=55,40,23,15,11
go "light see-through hair edge, depth 1/3, without the mask buffer" @ds=3 $L @haze=2.7,3.2 @fringe @calm=3 @max=60,5,8,4,3
go "light skin edge, depth 1/3" @ds=3 $L @haze=0.8,0.7 @body @calm=0.4 @max=112,5,15,5,60
go "light hair, blur 5, depth 1/3" @ds=3 $L @haze=2.7,12.8 @own=5 @calm=14 @max=40,18,33,3,4
go "lamps as bright as the hair, depth 1/3, without the mask buffer" @ds=3 $L @haze=1.2,4.7 @lamp=0.045 @calm=13.4 @max=27.5,30.4,22,23,3
go "lamps as bright as the see-through edge, depth 1/3, without the mask buffer" @ds=3 $L @haze=2.7,3.2 @fringe @lamp=0.045 @calm=2.1 @max=21.9,27.6,9,3,2
go "still picture, light hair over lights" @ds=3 $L @haze=0.9,3.2 $H @warm=20 @frames=3 @calm=1.6 @max=38,28,19,5,4
go "still picture, light see-through hair edge" @ds=3 $L @haze=2.7,3.3 @fringe $H @warm=20 @frames=3 @calm=0.8 @max=48,3,8,4,2
go "still picture, light skin edge" @ds=3 $L @haze=0.8,0.7 @body $H @warm=20 @frames=3 @calm=0.2 @max=112,5,13,5,60
go "still picture, light hair, blur 5" @ds=3 $L @haze=2.3,8.9 @own=5 $O @calm=3.4 @max=27,13,33,3,3
go "still picture, lamps as bright as the hair" @ds=3 $L @haze=0.9,3.2 @lamp=0.045 $H @warm=20 @frames=3 @calm=1.6 @max=17,22.9,19,9,2
M="HISTORY=1"
go "the hair moves, depth 1/2" @ds=2 $M @calm=4.7 @haze=0.8,1.3 @max=56,62,5,5,5
go "the hair moves, depth 1/3" @ds=3 $M @calm=8.5 @haze=0.8,2.1 @max=66,68,6,14,6
go "the hair moves, as dark as the night, depth 1/3" @ds=3 @same $M @calm=9.7 @haze=0.8,2.9 @max=82,69,4,26,9
go "the hair moves, see-through edge, depth 1/3" @ds=3 @fringe $M @calm=2.2 @haze=0.8,0.9 @max=70,5,3,2,2
go "the hair moves, blur 5, depth 1/3" @ds=3 @own=5 $M @calm=3.8 @haze=0.7,1.4 @max=34,45,5,2,3
go "the hair moves, uneven blur, posts as dark as the hair behind it" @ds=3 @posts @own=1,3 @radius=30 @strength=1.5 @highlights=1 $M @frames=2 @max=1,1,13,1,1
go "the body moves, blur 5 in front of blur 16" @ds=3 @body @own=5 @radius=16 @strength=1.5 @highlights=1 $M @frames=2 @max=95,1,8,6,42
go "the body moves, depth 1/3" @ds=3 @body $M @calm=0.3 @haze=0.8,0.7 @max=114,3,7,4,60
go "light hair moves, depth 1/2" @ds=2 $L $M @calm=9.4 @haze=0.8,1.8 @max=43,31,15,3,4
go "light hair moves, depth 1/3" @ds=3 $L $M @calm=14.0 @haze=1.2,4.5 @max=49,36,21,9,6
go "light hair moves, see-through edge, depth 1/3" @ds=3 $L @fringe $M @calm=3.6 @haze=2.7,3.3 @max=58,5,9,4,2
go "light hair moves, blur 5, depth 1/3" @ds=3 $L @own=5 $M @calm=11.3 @haze=2.6,12.1 @max=26,20,42,2,3
go "light hair moves, lamps as bright as the hair" @ds=3 $L @lamp=0.045 $M @calm=11.5 @haze=1.2,4.5 @max=27,30.4,21,13,2
B="@head @radius=120 @hard=0"
go "blurred head in front of signs, depth 1/2" @ds=2 $B @own=-36 $H @warm=12 @frames=2
go "blurred head in front of signs, depth 1/3, coarse tiles" @ds=3 $B @own=-36 @tile=4 $H @warm=12 @frames=2
go "less blurred head in front of signs, depth 1/2" @ds=2 $B @own=-14 $H @warm=12 @frames=2
go "head with uneven blur in front of signs, depth 1/2" @ds=2 $B @own=-36,-20 $H @warm=12 @frames=2
go "head with uneven blur in front of signs, depth 1/3, coarse tiles" @ds=3 $B @own=-20,-36 @tile=4 $H @warm=12 @frames=2
go "blurred head in front of signs, new default look" @ds=2 @head @radius=45 @strength=1.5 @highlights=1 @hard=0 @own=-14 $H @warm=12 @frames=2
go "head with uneven blur in front of signs, new default look" @ds=2 @head @radius=45 @strength=1.5 @highlights=1 @hard=0 @own=-14,-8 $H @warm=12 @frames=2
go "blurred head in front of a wall, a sign further away" @ds=3 @sign @radius=120 @own=-20,-36 @tile=4 $H @warm=12 @frames=2 @tint=6
go "blurred head in front of a wall, a sign further away, no upscaler" @ds=1 @sign @radius=120 @own=-36 @frames=2 @tint=6
go "sign above a wall behind the shoulder" @ds=2 @barrel=335 @radius=120 @own=-36 $H @warm=12 @frames=2 @tint=12
go "sign above a wall behind the shoulder, new default look" @ds=2 @barrel=335 @radius=45 @strength=1.5 @highlights=1 @own=-20 $H @warm=12 @frames=2 @tint=5
go "sign above a wall a little behind the focus" @ds=2 @barrel=335 @wall=-3 @radius=120 @own=-36 $H @warm=12 @frames=2 @tint=12
go "sign above a wall a little behind the focus, new default look" @ds=2 @barrel=335 @wall=-3 @radius=45 @strength=1.5 @highlights=1 @own=-20 $H @warm=12 @frames=2 @tint=5
go "sign above a wall a little in front of the focus" @ds=2 @barrel=335 @wall=3 @radius=120 @own=-36 $H @warm=12 @frames=2 @tint=12
go "sign above a wall between the focus and a very blurred person" @ds=2 @barrel=335 @wall=24 @radius=120 @own=-60 $H @warm=12 @frames=2 @tint=90
go "sign above a wall a little in front of the focus, new default look" @ds=2 @barrel=335 @wall=12 @radius=45 @strength=1.5 @highlights=1 @own=-30 $H @warm=12 @frames=2 @tint=6
go "blurred head in front of signs, moving" @ds=2 $B @own=-24 $M @frames=2
go "blurred head in front of signs, one frame" @ds=2 $B @own=-36 @frames=2
go "blurred head in front of signs, no upscaler" @ds=1 $B @own=-36 @frames=2 @highlights=2.5
wait; for i in $(seq $n); do cat "build/log/strands_$i.txt"; grep -q "^FAIL" "build/log/strands_$i.txt" && bad=1; done
exit $bad
