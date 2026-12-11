#!/bin/bash
# Render the built skin pages to vst/build/preview/page_N.png (needs Docker).
set -e
B="$(cd "$(dirname "$0")/.." && pwd)/vst/build"; MV="${MV:-$HOME/mpc-vst-plugins}"
rm -rf "$B/preview"; mkdir -p "$B/preview"
docker run --rm -u "$(id -u):$(id -g)" -v "$MV":/mv:ro -v "$B":/w -w /w -e HOME=/tmp python:3.11-slim \
  sh -c 'pip install -q --target /tmp/pp pillow >/dev/null 2>&1; PYTHONPATH=/tmp/pp python3 /mv/tools/studio.py preview "/w/skin/3DTHC - VST - StepFX/Plugin Skins" -o /w/preview/page_%d.png'
