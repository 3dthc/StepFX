#!/usr/bin/env bash
# Build StepFX for MPC OS: the .so for Gen1 (armv7) and Gen2 (aarch64), the skin and the plugin-list entry.
#   vst/build.sh            (run from anywhere; needs Docker)
# Expects a checkout of mpc-vst-plugins next to this repo (override with MPC_VST=...).
# The skin art (vst/images, vst/artwork, vst/layout.conf) is committed; redraw it with tools/skin_art.sh.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/.." && pwd)"
MPC_VST="${MPC_VST:-$REPO/../mpc-vst-plugins}"
[ -f "$MPC_VST/tools/build_port.sh" ] || { echo "mpc-vst-plugins not found at $MPC_VST (set MPC_VST=...)" >&2; exit 1; }
bash "$MPC_VST/tools/build_port.sh" "$HERE/vst.json" all
echo "built: $HERE/build/stepfx.so and $HERE/build/aarch64/stepfx.so"
