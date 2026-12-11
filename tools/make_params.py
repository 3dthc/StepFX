#!/usr/bin/env python3
"""Writes vst/params.json for StepFX (one source for the long parameter list; the skin: tools/make_skin_art.py).
Parameter order is the VST index: once released, only append (vst/params.lock guards it)."""
import json, os

HERE = os.path.dirname(os.path.abspath(__file__))
VST = os.path.join(HERE, "..", "vst")

DIVS = ["1/1", "1/2", "1/4", "1/8D", "1/8", "1/8T", "1/16D", "1/16", "1/16T", "1/32", "1/32T", "1/64"]
# lane: (key name, label, idle tile colour, [(param name, kind, min, max, default)])
LANES = [
    ("X-LOOP",  "", [("Offset", "steps", 1, 16, 4), ("Length", "div", 0, 11, 7), ("Speed", "semi", -12, 12, 0), ("Fade", "ms", 0, 20, 3), ("Mix", "pct", 0, 100, 100)], "e5484d"),
    ("LOOP",    "", [("Length", "div", 0, 11, 7), ("Speed", "semi", -12, 12, 0), ("Fade", "ms", 0, 20, 3), ("Mix", "pct", 0, 100, 100)], "f76b15"),
    ("REVERSE", "", [("Window", "div", 0, 11, 2), ("Speed", "semi", -12, 12, 0), ("Fade", "ms", 0, 20, 3), ("Mix", "pct", 0, 100, 100)], "ffb224"),
    ("STUTTER", "", [("Rate", "div", 0, 11, 9), ("Repeats", "int", 1, 32, 8), ("Pitch ramp", "semi", -12, 12, 7), ("Decay", "pct", 0, 100, 70), ("Fade", "ms", 0, 20, 4), ("Mix", "pct", 0, 100, 100)], "2ec4b6"),
    ("CRUSH",   "", [("Bits", "bits", 1, 16, 6), ("Downsample", "int", 1, 32, 4), ("Drive", "db", 0, 24, 0), ("Mix", "pct", 0, 100, 100)], "46a758"),
    ("FILTER",  "", [("Type", "ftype", 0, 2, 0), ("Cutoff", "hz", 0, 1000, 500), ("Resonance", "pct", 0, 100, 30), ("Mod depth", "pct", 0, 100, 50), ("Mix", "pct", 0, 100, 100)], "3d8bff"),
    ("GATE",    "", [("Rate", "div", 0, 11, 9), ("Duty", "pct", 5, 95, 50), ("Smooth", "ms", 0, 20, 2), ("Depth", "pct", 0, 100, 100)], "8e4ec6"),
    ("DELAY",   "", [("Time", "div", 0, 11, 3), ("Feedback", "pct", 0, 95, 45), ("Tone", "hz", 0, 1000, 800), ("Mix", "pct", 0, 100, 50)], "d6409f"),
]
INT_KINDS = {"steps", "div", "semi", "int", "bits"}
PATS = list("ABCDEFGH")
PRESETS = ["Init", "Hat Rolls 01", "Glitch Fills", "Dub Throws", "Trap Rolls", "Pitch Drops", "Lo-Fi Crush", "Filter Rise",
           "Gated Pads", "Reverse Builds", "Beat Repeat", "Stretch Loops", "Echo Chops", "Glitch Chaos", "Breakdown", "Bounce Gate", "Tape Stop", "Riser Roll", "Sidechain Pump", "Halftime Flip", "Shuffle Stutter", "Triplet Gate", "Space Echo", "Crush Drop", "Reverse Swells", "Machine Gun", "Wobble Bass", "Polymeter 3:4", "Glitch Pop", "Dub Siren", "Drill Slides", "Lo-Fi Brake"]
RATES = ["1/32", "1/16", "1/8", "1/4"]




def params():
    P = []
    a = P.append
    a({"key": "bypass", "name": "Bypass", "min": 0, "max": 1, "default": 0, "display": "int"})
    a({"key": "rate", "name": "Step rate", "options": RATES, "default": 1})
    a({"key": "length", "name": "Loop length", "min": 1, "max": 32, "default": 32, "display": "int", "dynamic_display": True})
    a({"key": "swing", "name": "Swing", "min": 50, "max": 75, "default": 50, "display": "int", "dynamic_display": True})
    a({"key": "mix", "name": "Master mix", "min": 0, "max": 100, "default": 100, "dynamic_display": True})
    a({"key": "level", "name": "Master level", "min": -24, "max": 12, "default": 0, "dynamic_display": True})
    a({"key": "preset", "name": "Preset", "options": PRESETS, "default": 1, "automatable": False})
    a({"key": "copy", "name": "Copy steps", "min": 0, "max": 1, "default": 0, "momentary": True, "automatable": False})
    a({"key": "paste", "name": "Paste steps", "min": 0, "max": 1, "default": 0, "momentary": True, "automatable": False})
    a({"key": "clear", "name": "Clear steps", "min": 0, "max": 1, "default": 0, "momentary": True, "automatable": False})
    a({"key": "status", "name": "Status", "min": 0, "max": 1, "default": 0, "display": "string", "live": True, "automatable": False})
    # the grid shows 16 of the 32 steps; "follow" flips it to the half that is playing
    a({"key": "half", "name": "Steps shown", "options": ["1-16", "17-32"], "default": 0, "refresh_display": True, "automatable": False})
    a({"key": "follow", "name": "Follow", "min": 0, "max": 1, "default": 1, "display": "int", "automatable": False})
    # the lane whose knobs the bottom panel shows (picked by tapping a lane name)
    a({"key": "lane", "name": "Selected lane", "options": [n.title() for n, *_ in LANES], "default": 3, "refresh_display": True,
       "automatable": False})
    for l, (name, *_r) in enumerate(LANES):
        a({"key": "sel_%d" % l, "name": "Select %s" % name.title(), "min": 0, "max": 1, "default": int(l == 3), "display": "int",
           "live": True, "automatable": False})
    for l, (name, _, _, _) in enumerate(LANES):
        a({"key": "l%d_on" % l, "name": "%s on" % name.title(), "min": 0, "max": 1, "default": 1, "display": "int"})
        a({"key": "l%d_rt" % l, "name": "%s retrig" % name.title(), "min": 0, "max": 1, "default": 0, "display": "int"})
    for l, (name, _, ps, _) in enumerate(LANES):
        for k, (pn, kind, mn, mx, df) in enumerate(ps):
            p = {"key": "f%d_%d" % (l, k), "name": "%s %s" % (name.title(), pn)}
            if kind == "ftype":
                p.update({"options": ["LP", "HP", "BP"], "default": df})
            else:
                p.update({"min": mn, "max": mx, "default": df, "dynamic_display": True})
                if kind in INT_KINDS:
                    p["display"] = "int"
            a(p)
    for l in range(8):
        for s in range(16):
            a({"key": "c%d_%d" % (l, s + 1), "name": "%s step %d" % (LANES[l][0].title(), s + 1), "min": 0, "max": 1, "default": 0,
               "display": "int", "dynamic_display": True, "live": True, "automatable": False})
    for s in range(16):
        a({"key": "m_%d" % (s + 1), "name": "Mod step %d" % (s + 1), "min": 0, "max": 100, "default": 50, "display": "int",
           "live": True, "automatable": False})
    for s in range(16):   # step numbers over the grid: 1-16 or 17-32, blank past the loop length
        a({"key": "sn_%d" % (s + 1), "name": "Step number %d" % (s + 1), "min": 0, "max": 65, "default": s + 1, "display": "int",
           "live": True, "automatable": False})
    a({"key": "length_prev", "name": "Length <", "momentary": True})
    a({"key": "length_next", "name": "Length >", "momentary": True})
    a({"key": "theme", "name": "Theme", "options": ["Dark", "Silver"], "default": 0, "automatable": False})
    # pictures that follow playback: the playhead column (0 = not on this half) and the playing step (0 = stopped)
    a({"key": "phpos", "name": "Playhead", "min": 0, "max": 16, "default": 0, "display": "int", "live": True, "automatable": False})
    a({"key": "stepno", "name": "Playing step", "min": 0, "max": 32, "default": 0, "display": "int", "live": True, "automatable": False})
    # selected lane x theme (read-only): the SEQ page's knobs show per lane in the theme's colours (when=lanetheme:<n>)
    a({"key": "lanetheme", "name": "Lane view", "options": ["%d%s" % (l, t) for l in range(8) for t in "DS"], "default": 6,
       "live": True, "automatable": False})
    # the selected lane's knob names, one row per knob count (4, 5 or 6 knobs)
    for n in (4, 5, 6):
        for k in range(n):
            a({"key": "kn%d_%d" % (n, k + 1), "name": "Knob name %d/%d" % (k + 1, n), "min": 0, "max": 1, "default": 0,
               "display": "string", "live": True, "automatable": False})
    # the 1-16 / 17-32 buttons (a radio pair: plain values, so a Follow flip never makes MPC rebuild the page)
    a({"key": "half_a", "name": "Show steps 1-16", "min": 0, "max": 1, "default": 1, "display": "int", "live": True, "automatable": False})
    a({"key": "half_b", "name": "Show steps 17-32", "min": 0, "max": 1, "default": 0, "display": "int", "live": True, "automatable": False})
    # RANDOM: writes a fresh pattern (cells and filter mod) into the current pattern
    a({"key": "random", "name": "Random pattern", "min": 0, "max": 1, "default": 0, "momentary": True, "automatable": False})
    # the project tempo, shown in the header (follows MPC's BPM; read only)
    a({"key": "bpm", "name": "Tempo", "min": 0, "max": 1, "default": 0, "display": "string", "live": True, "automatable": False})
    return P


if __name__ == "__main__":
    json.dump({"name": "StepFX", "params": params()}, open(os.path.join(VST, "params.json"), "w"), indent=1)
    print("params.json: %d params (the skin and layout.conf: tools/make_skin_art.py)" % len(params()))
