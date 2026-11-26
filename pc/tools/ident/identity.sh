#!/bin/bash
# Identity test of the translated programs against the interpreters (the reference).
#
# Runs the headless tool twice per case - both processors interpreted, then both translated - with the same inputs
# (default save, autopilot, fixed clock) and compares the main CPU's RAM at the end, the audio checksum and every
# telemetry line. A case passes when all three are identical.
#
#   identity.sh [frames] [rom directory] [build directory]
#   identity.sh revisions [frames] [rom directory] [build directory]     every ROM revision of both games, shorter
#
# Defaults: 5000 frames, D:/Mame/roms (crusnusa.zip, crusnwld.zip; offroadc.zip for VERSIONS=offroad-1.63), ../../build/bin/Release beside this script.
mode=cases
if [ "$1" = revisions ]; then mode=revisions; shift; fi
frames=${1:-5000}
roms=${2:-D:/Mame/roms}
bin=${3:-$(dirname "$0")/../../build/bin/Release}
cd "$bin" || exit 2
# RECOMP_DLL=<module>: the translated run with a recompiled module (tools/recomp), which then has to be used by both
# processors, and the main CPU may enter no block the translator made. %v in it stands for the version: the modules of
# the build are RECOMP_DLL=<absolute path>/build/modules/%v.dll. (EXE=<name>: another headless tool than cruisn_headless.)
exe=${EXE:-cruisn_headless}
U=$roms/crusnusa.zip; W=$roms/crusnwld.zip; O=$roms/offroadc.zip
fail=0
filter() { grep -v "^JIT\|^CPUTIME\|^WALL\|^interpreted\|^DCS\|^blocks entered\|^run loop\|^native schedule\|^  of them in the program RAM" "$1"; }
run() { # rom version label env...
  local rom=$1 ver=$2 label=$3; shift 3
  rm -f id_a.bin id_b.bin   # (a run that fails leaves nothing to compare)
  env -u RECOMP_DLL DEFAULT_NV=1 NORASTER=1 AUTOPILOT=1 TLOG=50,2000 "$@" JIT=0 DCSJIT=0 RAMDUMP=id_a.bin ./cruisn_headless.exe --rom "$rom" --ver "$ver" --frames "$frames" --autoplay > id_a.txt 2>&1
  env DEFAULT_NV=1 NORASTER=1 AUTOPILOT=1 TLOG=50,2000 "$@" ${RECOMP_DLL:+RECOMP_DLL=${RECOMP_DLL//%v/$ver}} JIT=1 DCSJIT=1 CPUTIME=1 JITSTAT=1 RAMDUMP=id_b.bin ./$exe.exe --rom "$rom" --ver "$ver" --frames "$frames" --autoplay > id_b.txt 2>&1
  local ok=OK
  [ -s id_a.bin ] && [ -s id_b.bin ] || ok="A-RUN-FAILED"
  [ "$ok" = OK ] && { cmp -s id_a.bin id_b.bin || ok="RAM-DIFFERS"; }
  diff <(filter id_a.txt) <(filter id_b.txt) > id_diff.txt || ok="$ok LOG-DIFFERS($(wc -l < id_diff.txt))"
  # nothing may have been interpreted in the translated run
  grep -q "^interpreted: outside 0, nothing 0, no room 0, changed 0, trace 0, delay slots 0" id_b.txt || ok="$ok MAIN-CPU-INTERPRETED"
  grep -q "instructions interpreted 0" id_b.txt || ok="$ok SOUND-CPU-INTERPRETED"
  [ "$exe$RECOMP_DLL" = cruisn_headless ] || grep -q "^JIT blocks from the recompiled program: [1-9]" id_b.txt || ok="$ok NOT-RECOMPILED"
  [ "$exe$RECOMP_DLL" = cruisn_headless ] || grep -q "^DCS blocks from the recompiled program: [1-9]" id_b.txt || ok="$ok DCS-NOT-RECOMPILED"
  # ...and none of the main CPU's blocks that ran was made by the translator while the game ran
  [ "$exe$RECOMP_DLL" = cruisn_headless ] || grep -q "^JIT blocks entered that the translator made at run time: 0 of" id_b.txt || ok="$ok TRANSLATED-AT-RUN-TIME($(grep -o 'run time: [0-9]*' id_b.txt))"
  [ "$ok" = OK ] || fail=1
  echo "$label: $ok  $(grep 'audio checksum' id_b.txt)"
}
if [ $mode = revisions ]; then
  # (VERSIONS="4.5 world-2.4 world-2.5": only these - the versions the game programs offer)
  for v in ${VERSIONS:-4.5 4.4 4.1 4.0 2.1 2.0 1.1 world-2.5 world-2.4 world-2.3 world-2.0 world-1.9 world-1.7 world-1.3}; do
    case $v in world*) run "$W" $v "$v";; offroad*) run "$O" $v "$v";; *) run "$U" $v "usa $v";; esac
  done
else
  run "$U" 4.5 "usa, track 1" TRACK=1
  run "$U" 4.5 "usa, track 1, the machine's own timing" TRACK=1 STEADY=0
  run "$U" 4.5 "usa, track 5, draw distance 400 %, steady cadence" TRACK=5 DD=400 STEADY=1
  run "$U" 4.5 "usa, attract mode, 21:9" WM=192
  run "$U" 4.5 "usa, track 1, the native schedule" TRACK=1 STEADY=3
  run "$U" 4.5 "usa, track 5, draw distance 400 %, the native schedule" TRACK=5 DD=400 STEADY=3
  run "$W" world-2.4 "world, hawaii" WORLDTRACK=10
  run "$W" world-2.4 "world, england, draw distance 400 %, steady cadence" WORLDTRACK=1 DD=400 STEADY=1
  run "$W" world-2.4 "world, hawaii, the native schedule" WORLDTRACK=10 STEADY=3
fi
rm -f id_a.bin id_b.bin id_a.txt id_b.txt id_diff.txt
exit $fail
