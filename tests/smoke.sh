#!/bin/bash
# Learns and checks made-up ridge patterns through libfprint. No sensor, no fingerprints.
cd "$(dirname "$(readlink -f "$0")")/.." || exit 1
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
python3 -I tests/synth.py "$T/learn" 1 25 & python3 -I tests/synth.py "$T/right" 1 3 & python3 -I tests/synth.py "$T/wrong" 2 3 & wait
run() { ELAN_SWIPE_REPLAY=$T/$1 FP_TOD_DRIVERS_DIR=$PWD/build/replay LD_LIBRARY_PATH=$PWD/build/elan-swipe-lib build/fptool "${@:2}"; }
run learn enroll "$T/print" | tail -1
a=$(run right verify "$T/print" 3 | tail -1); b=$(run wrong verify "$T/print" 3 | tail -1); echo "right: $a"; echo "wrong: $b"
[[ $a == "matched 3,"* && $b == "matched 0, not matched 3,"* ]] && echo PASS || { echo FAIL; exit 1; }
