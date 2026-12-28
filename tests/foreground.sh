#!/usr/bin/env bash
. "$(dirname "$0")/env.sh"
compile foreground
go() { build/foreground.exe $SHADER "build/$1.f32" @look "${@:2}" > "build/log/$1.txt"; }
P=()
go hair @ref @hair @light & P+=($!); go fg_old & P+=($!); wait "${P[@]}" 2>/dev/null || true; for p in "${P[@]}"; do wait "$p" || true; done
P=(); go fg_live @live @lamp=2 & P+=($!); go fg_light @light @lamp=2 @fly & P+=($!); go fg_live10 @live @lamp=10 & P+=($!); go fg_light10 @light @lamp=10 & P+=($!); for p in "${P[@]}"; do wait "$p" || true; done
P=(); go fg_near_live @live @lamp=10 @back=2.494 @near=2 & P+=($!); go fg_near @light @lamp=10 @back=2.494 @near=2 @fly & P+=($!); for p in "${P[@]}"; do wait "$p" || true; done
P=(); go fg_close_live @live @front=0.6 @near=600 & P+=($!); go fg_close @light @front=0.6 @near=600 & P+=($!); for p in "${P[@]}"; do wait "$p" || true; done
P=(); for q in "@dark" "@lamp=10"; do n=${q:1:1}; go fg_over_live_$n @live $q @front=0.2 @near=600 & P+=($!); go fg_over_$n @light $q @front=0.2 @near=600 @move=0.0194 & P+=($!); done; for p in "${P[@]}"; do wait "$p" || true; done
P=(); go fg_below_live @live @lamp=10 @front=0.6 @near=20 & P+=($!); go fg_below @light @lamp=10 @front=0.6 @near=20 @move=0.153 & P+=($!); for p in "${P[@]}"; do wait "$p" || true; done
P=(); go fg_wall_live @live @front=0.6 @wall=1.5 & P+=($!); go fg_wall @light @front=0.6 @wall=1.5 @move=0.153 & P+=($!); for p in "${P[@]}"; do wait "$p" || true; done
P=(); go fg_small_live @live @dark @front=0.4 @near=600 @size=3 & P+=($!); go fg_neon_live @live @neon @front=0.4 & P+=($!); go fg_neon2_live @live @neon @front=0.4 @back=2 & P+=($!); for p in "${P[@]}"; do wait "$p" || true; done
P=(); go fg_rough_live @live @lamp=10 FILL=0 & P+=($!); go fg_rough @light @lamp=10 FILL=0 & P+=($!); for p in "${P[@]}"; do wait "$p" || true; done
cat build/log/{hair,fg_old,fg_live,fg_light}.txt; bad=0; if grep -q FAIL build/log/{hair,fg_old,fg_live,fg_light}.txt; then bad=1; fi
"$PYTHON" -I tests/photo_like_live.py build || bad=1
exit $bad
