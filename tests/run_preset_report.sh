#!/bin/bash
# StepFX preset loudness and clipping report (x86 host).
set -e
D="$(cd "$(dirname "$0")/.." && pwd)"; MV="${MV:-$HOME/mpc-vst-plugins}"
g++ -std=c++17 -O2 -I"$MV/wrapper" -I"$D/src" "$D/tests/preset_report.cpp" "$D/src/engine.cpp" -o /tmp/stepfx_preset_report -lm
/tmp/stepfx_preset_report
