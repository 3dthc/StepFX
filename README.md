# StepFX

[![Support me on Ko-fi](https://img.shields.io/badge/Support%20me%20on-Ko--fi-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/3dthc)

A step-sequenced multi-effect for Akai MPC standalone devices. Eight effect lanes play on a 32-step grid that
follows the project tempo and song position: tap steps on and off, and the effect cuts in on exactly those steps.
It runs natively on the MPC as an ARM VST2 plugin (Gen1 and Gen2), built on
[mpc-vst-plugins](https://github.com/open-mpc/mpc-vst-plugins).

![StepFX on the MPC](docs/images/stepfx.png)

## Features

- **8 effect lanes:** X-LOOP (repeats a slice from a few steps back), LOOP (holds and repeats the current slice),
  REVERSE, STUTTER (rolls with a pitch ramp and decay), CRUSH (bits, downsample, drive), FILTER (low-, high- or
  band-pass), GATE and DELAY (tempo-synced, with feedback and tone).
- **32-step grid**, shown 16 steps at a time (1-16 / 17-32). FOLLOW flips the view to the half that is playing.
  An orange bar above the grid marks the playing step.
- **Loop length** from 1 to 32 steps (the arrows in the header), and a **step rate** of 1/32, 1/16, 1/8 or 1/4.
- **FILTER MOD row:** a cutoff value per step, for filter sweeps and wobbles.
- **RETRIG** per lane: off, a run of lit steps plays as one effect; on, every lit step restarts it.
- **RANDOM** writes a new pattern on 3 to 5 lanes (fills, rolls, throws, sweeps) that fits the loop length.
- **COPY, PASTE and CLEAR** work on the 16 steps on screen, so one half can be copied to the other.
- **32 presets** in MPC's own PRESET list: hat rolls, glitch fills, dub throws, tape stops, risers, sidechain pumps
  and more.
- **Master** swing, mix and level; BYPASS; the project's BPM in the header; DARK and SILVER themes.
- **Made for the MPC:** big touch targets, and the Q-Links are laid out per lane, one effect per Q-Link
  column. Everything is saved with the project.

## How to use it

1. Load StepFX as an insert effect on a track, program or the master.
2. Tap a lane's name (X-LOOP ... DELAY) to see its knobs at the bottom, and tap steps in its row to light them.
3. Press play. Nothing happens while MPC is stopped: audio passes through untouched.

## Install

Download the zip for your MPC from [Releases](https://github.com/3dthc/StepFX/releases) (`mpc-armv7` for MPC Live,
Live II, One, X and Force; `mpc-aarch64` for the newer Gen2 devices), or install it from the
[Open MPC plugin catalog](https://open-mpc.github.io/). `INSTALL.md` inside the zip has the steps. Installing
needs root access on the MPC (a modded device).

## Build (Linux or WSL, Docker)

    git clone https://github.com/3dthc/mpc-vst-plugins          # next to this repo
    vst/build.sh                                                 # armv7 + aarch64 .so and the skin
    ../mpc-vst-plugins/tools/test_port.sh vst/vst.json           # host test (ASan), must print PASSED
    tests/run_seq_test.sh                                        # sequencer tests with a playing transport

`tools/make_params.py` writes `vst/params.json` and `tools/skin_art.sh` redraws the skin art; edit those scripts,
not their output. Parameter order is fixed once released (`vst/params.lock`).

## License

MIT, see [LICENSE](LICENSE).
