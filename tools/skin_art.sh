#!/bin/bash
# Draw StepFX's skin (vst/artwork, vst/images, vst/layout.conf): tools/make_skin_art.py in the mpc-vst-html-art image.
set -e
D="$(cd "$(dirname "$0")/.." && pwd)"; MV="${MV:-$HOME/mpc-vst-plugins}"
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -e STEPFX_FONTS=/mv/tools/html_art/fonts -v "$D":/p -v "$MV":/mv:ro -w /p mpc-vst-html-art \
  python3 tools/make_skin_art.py
