#!/bin/bash
# How much of the games the recompiled modules cover: long runs of the headless tool with the modules of the build, over
# what the identity test's short cases do not reach (every track, several races in a row, the attract mode's whole cycle,
# the test menu, drives without the autopilot that end in walls and in "game over"). Each run reports the blocks of the
# main CPU's program that the translator had to make while it ran, and the ones of them that were entered: a module that
# covers the run has none. The runs are the static program (STATIC=1, as the game programs run): what the module lacks
# is interpreted, and counted here too. The schedule is the game programs' (STEADY=3, the native schedule), with two
# runs per version in time slices. Every call of a hand-written routine (c3x_native.ipp) is compared with the program's
# own code (NATIVECHECK=1).
#
#   coverage.sh [versions] [rom directory] [build directory] [output directory]
#
# Defaults: "4.5 world-2.4 world-2.5 offroad-1.63", D:/Mame/roms, ../../build beside this script, <build>/coverage.
# JOBS=<n>: runs side by side (default 6). The blocks that were missing are collected in <output>/missing-<version>.txt.
versions=${1:-4.5 world-2.4 world-2.5 offroad-1.63}
roms=${2:-D:/Mame/roms}
build=$(cd "${3:-$(dirname "$0")/../../build}" && pwd -W 2>/dev/null || pwd)
out=${4:-$build/coverage}
jobs=${JOBS:-6}
mkdir -p "$out"; rm -f "$out"/*.txt
cd "$build/bin/Release" || exit 2
n=0
run() { # version label frames env... -- arguments...
  local ver=$1 label=$2 frames=$3; shift 3
  local envs=()
  while [ $# -gt 0 ] && [ "$1" != -- ]; do envs+=("$1"); shift; done
  shift
  local rom=$roms/crusnusa.zip
  case $ver in world*) rom=$roms/crusnwld.zip;; offroad*) rom=$roms/offroadc.zip;; esac
  # Off Road Challenge: a game is started with the automatic transmission (RAM 0x1BED0 = 2), or the truck stands at the
  # start line in neutral for the whole race
  case "$ver ${envs[*]} $*" in offroad*POKE=*) ;; offroad*--autoplay*) envs+=("POKE=1BED0=2" "POKEFROM=1400");; esac
  n=$((n + 1))
  local log=$out/$ver-$(printf %03d $n).txt
  (
    echo "RUN $ver: $label ($frames frames; ${envs[*]} $*)" > "$log"
    env DEFAULT_NV=1 NORASTER=1 JIT=1 DCSJIT=1 CPUTIME=1 JITSTAT=1 RECOMPMISS=1 STATIC=${STATIC:-2} STEADY=3 NATIVECHECK=1 RECOMP_DLL="$build/modules/$ver.dll" "${envs[@]}" \
      ./cruisn_headless.exe --rom "$rom" --ver "$ver" --frames "$frames" --shot "$log.png" "$@" >> "$log" 2>&1
    echo "EXIT $?" >> "$log"
    rm -f "$log.png"
  ) &
  while [ "$(jobs -rp | wc -l)" -ge "$jobs" ]; do sleep 1; done
}
# the wheel during a race without the autopilot: to both sides and back, so that the car leaves the road and hits things
wiggle="--axis w@3400=70 --axis w@3900=128 --axis w@4600=200 --axis w@5200=128 --axis w@6500=40 --axis w@6800=128 --axis w@8000=220 --axis w@8300=128 --axis w@11000=90 --axis w@14000=170 --axis w@17000=128"
for v in $versions; do
  run $v "attract mode, its whole cycle" 40000 --
  run $v "attract mode, the machine's own timing" 20000 STEADY=0 --
  run $v "races with the autopilot, the machine's own timing" 20000 STEADY=0 AUTOPILOT=1 -- --autoplay
  run $v "attract mode, 21:9, draw distance 400 %" 20000 WM=192 DD=400 --
  run $v "races with the autopilot" 40000 AUTOPILOT=1 -- --autoplay
  run $v "races with the autopilot, 21:9, draw distance 400 %, views, radio" 25000 AUTOPILOT=1 WM=192 DD=400 -- --autoplay \
      --press view1@4000+6 --press radio@4500+6 --press view2@5000+6 --press view3@6000+6 --press radio@7000+6 --press view1@9000+6
  # the selection screens are steered with the wheel: another track and another car with every position
  for w in 16 60 100 128 156 200 240; do
    run $v "a drive without the autopilot, wheel at $w in the selection" 25000 -- --autoplay --axis w@1300=$w --axis w@3000=128 $wiggle
  done
  run $v "no pedal: the time runs out, game over" 20000 -- --autoplay --axis a@2700=0 --axis a@2760=0
  run $v "brake and reverse, shifting" 20000 -- --autoplay --axis b@4000=255 --axis b@4300=0 --gear 3500=1 --gear 4500=2 --gear 5500=3 --gear 6500=4 --gear 7500=0 $wiggle
  # a game started at other moments of the attract mode
  for at in 3000 6000 9000; do
    run $v "coin and start at frame $at" 22000 -- --press coin@$at+6 --press coin@$((at + 30))+6 --press start@$((at + 90))+6 --press start@$((at + 300))+6 \
        --press start@$((at + 500))+6 --press start@$((at + 700))+6 --press start@$((at + 900))+6 --press start@$((at + 1100))+6 --axis a@$((at + 1300))=255 $wiggle
  done
  # the test menu: in, and through its pages with every button it knows
  t=""; for i in $(seq 0 60); do
    f=$((2300 + i * 150))
    case $((i % 4)) in 0) b=voldn;; 1) b=start;; 2) b=volup;; 3) b=test;; esac
    t="$t --press $b@$f+8"
  done
  run $v "test menu" 14000 -- --press test@2000+10 $t
  t=""; for i in $(seq 0 80); do
    f=$((2300 + i * 120))
    case $((i % 7)) in 0|1|2) b=voldn;; 3) b=start;; 4) b=voldn;; 5) b=test;; 6) b=service;; esac
    t="$t --press $b@$f+8"
  done
  run $v "test menu, further down" 14000 -- --press test@2000+10 $t
  run $v "service credit, volume buttons in the attract mode" 12000 -- --press service@2000+6 --press volup@2500+40 --press voldn@3000+40 --press start@3500+6 --press start@3800+6 --press start@4100+6 --press start@4400+6 --axis a@4800=255
done
case " $versions " in *" 4.5 "*)
  for t in 0 1 2 3 4 5 6 7 8 9 10 11 12 13; do run 4.5 "track $t" 14000 TRACK=$t AUTOPILOT=1 -- --autoplay; done
  run 4.5 "cruise the USA, the legs one after another" 90000 TRACK=1 USA=1 AUTOPILOT=1 -- --autoplay
  run 4.5 "track 5, the native schedule" 14000 TRACK=5 STEADY=3 AUTOPILOT=1 -- --autoplay
  run 4.5 "track 9, the machine's own timing" 14000 TRACK=9 STEADY=0 AUTOPILOT=1 -- --autoplay;;
esac
case " $versions " in *" world-2.4 "*)
  for t in 0 1 2 3 4 5 6 7 8 9 10 11 12 13; do run world-2.4 "track $t" 14000 WORLDTRACK=$t AUTOPILOT=1 -- --autoplay; done
  run world-2.4 "hawaii, the native schedule" 14000 WORLDTRACK=10 STEADY=3 AUTOPILOT=1 -- --autoplay;;
esac
case " $versions " in *" offroad-1.63 "*)
  # the six tracks (RAM 0x1BECF), each driven with the automatic transmission, and three of the trucks (0x1BED2..4)
  for t in 0 1 2 3 4 5; do run offroad-1.63 "track $t" 14000 POKE=1BECF=$t,1BED0=2 POKEFROM=1400 -- --autoplay $wiggle; done
  for k in 3 5 7; do run offroad-1.63 "truck $k, track 2" 12000 POKE=1BECF=2,1BED0=2,1BED2=$k,1BED3=$k,1BED4=$k POKEFROM=1400 -- --autoplay $wiggle; done
  run offroad-1.63 "track 3, full models, draw distance 400 %, 21:9" 14000 NOLOD=1 DD=400 WM=192 POKE=1BECF=3,1BED0=2 POKEFROM=1400 -- --autoplay $wiggle
  for rb in 0 50 150; do run offroad-1.63 "track 0, rubber band $rb %" 12000 RB=$rb POKE=1BECF=0,1BED0=2 POKEFROM=1400 -- --autoplay $wiggle; done
  run offroad-1.63 "track 1, the machine's own timing" 14000 STEADY=0 POKE=1BECF=1,1BED0=2 POKEFROM=1400 -- --autoplay $wiggle;;
esac
wait
# what was missing: per version the blocks that were entered, and the ones only made
fail=0
for v in $versions; do
  runs=$(ls "$out"/$v-*.txt 2>/dev/null | wc -l)
  bad=$(grep -L "^EXIT 0" "$out"/$v-*.txt 2>/dev/null | wc -l)
  grep -h "^of them entered by the run loop" "$out"/$v-*.txt | sed 's/^[^:]*://' | tr ' ' '\n' | grep : | cut -d: -f1 | sort -u > "$out/missing-$v.txt"
  made=$(grep -h "^recompiled program: no block for" "$out"/$v-*.txt | sed 's/^[^:]*:[^:]*://' | tr ' ' '\n' | grep . | sort -u | wc -l)
  late=$(grep -h "made at run time: [1-9]" "$out"/$v-*.txt | wc -l)
  interp=$(grep -L "^interpreted: outside 0, nothing 0, no room 0, changed 0, trace 0, delay slots 0" "$out"/$v-*.txt | grep -v missing- | wc -l)
  sinterp=$(grep -L "instructions interpreted 0" "$out"/$v-*.txt | grep -v missing- | wc -l)
  native=$(grep -h "^hand-written routines" "$out"/$v-*.txt | grep -v "program's code 0 " | wc -l)
  calls=$(grep -h "^hand-written routines" "$out"/$v-*.txt | awk -F'calls |;' '{n = split($3, c, " "); for (i = 1; i <= n; i++) s += c[i]} END {print s + 0}')
  dcs=$(grep -h "^DCS blocks from the recompiled program" "$out"/$v-*.txt | grep -v "made by the translator 0$" | wc -l)
  entered=$(wc -l < "$out/missing-$v.txt")
  stopped=$(grep -l "^STOPPED" "$out"/$v-*.txt 2>/dev/null | wc -l)
  unbacked=$(grep -L "words of code, 0 without a block of the module" "$out"/$v-*.txt | grep -v missing- | wc -l)
  echo "$v: $runs runs, $bad failed; blocks entered that the module lacks: $entered (in $late runs); made only: $made; runs with sound blocks made: $dcs; runs with interpreted instructions: main $interp, sound $sinterp; runs stopped for want of code: $stopped; runs whose module lacks a word of the code in memory: $unbacked; hand-written routines: $calls calls checked, runs with a difference: $native"
  [ "$bad" = 0 ] && [ "$entered" = 0 ] && [ "$dcs" = 0 ] && [ "$interp" = 0 ] && [ "$sinterp" = 0 ] && [ "$native" = 0 ] && [ "$stopped" = 0 ] && [ "$unbacked" = 0 ] || fail=1
done
exit $fail
