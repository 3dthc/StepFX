#!/bin/bash
# StepFX sequencer test (x86 host, ASan/UBSan).
set -e
D="$(cd "$(dirname "$0")/.." && pwd)"; MV="${MV:-$HOME/mpc-vst-plugins}"
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -I"$MV/wrapper" -I"$D/src" \
    "$D/tests/seq_test.cpp" "$D/src/engine.cpp" -o /tmp/stepfx_seq_test -lm
/tmp/stepfx_seq_test
