#!/usr/bin/env python3
"""StepFX skin audit: reads the built TUI.json (MPC's real component boxes) and reports, per page,
controls whose boxes overlap while both can be on screen, and controls that leave the panel they sit in.
Usage: tools/skin_audit.py [skin dir]"""
import itertools
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SKIN = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "vst/build/skin/3DTHC - VST - StepFX/Plugin Skins")
sys.path.insert(0, HERE)
import make_skin_art as A  # noqa: E402

T = json.load(open(os.path.join(SKIN, "TUI.json")))["pageData"]
defs = {d["key"]: d["value"] for d in T["componentDefinitions"]["localComponentDefinitions"]}
params = json.load(open(os.path.join(HERE, "..", "vst/params.json")))
params = params["params"] if isinstance(params, dict) else params
PK = {p["key"]: i for i, p in enumerate(params)}


def conds(b):
    """[(param index, option)] from the IndexedEnabling handles"""
    out = []
    for h in b.get("additionalInvalidatingHandles", []):
        m = re.match(r"IndexedEnabling/(\d+)/(\d+)/Parameter (\d+)", h)
        if m:
            out.append((int(m.group(3)), int(m.group(1))))
    return out


def exclusive(c1, c2):
    """True when the two can never be on screen together"""
    for p1, o1 in c1:
        for p2, o2 in c2:
            if p1 == p2 and o1 != o2:
                return True
    lt, th = PK.get("lanetheme"), PK.get("theme")
    for (a, oa) in c1 + c2:
        for (b, ob) in c1 + c2:
            if a == lt and b == th and oa % 2 != ob:
                return True
    return False


PANELS = {"SEQ": [("header", (0, 0, 1280, A.HDR_H)), ("grid", A.SCREEN), ("lane", A.LANE_P), ("master", A.MASTER_P)]}
for page, ps in A.FX_PAGES:
    PANELS[page] = [("header", (0, 0, 1280, A.HDR_H))] + [("panel " + A.LANE_NAME[l], (x, y, w, h)) for l, x, y, w, h in ps]


def inside(r, p, m=2):
    return r[0] >= p[0] + m and r[1] >= p[1] + m and r[0] + r[2] <= p[0] + p[2] - m and r[1] + r[3] <= p[1] + p[3] - m


def hit(a, b):
    return a[0] < b[0] + b[2] and b[0] < a[0] + a[2] and a[1] < b[1] + b[3] and b[1] < a[1] + a[3]


def parts(comp_key, ox, oy):
    """a placed component's own sub-boxes (knob picture, value text, ...), absolute"""
    d = defs.get(comp_key)
    if not d:
        return []
    out = []
    for c in d.get("componentsData", []):
        x, y, w, h = map(int, c["bounds"]["bounds"].split())
        out.append((c["componentData"].get("type", ""), (ox + x, oy + y, w, h)))
    return out


problems = 0
for tab in T["tabs"]:
    page = tab["tabName"]
    root = defs[tab["componentName"]]
    items = []
    for c in root["componentsData"]:
        cd = c["componentData"]
        b = c["bounds"]
        x, y, w, h = map(int, b["bounds"].split())
        if cd.get("name", "") in ("Background", "Mode"):
            continue
        pm = [m["value"] for m in c.get("handle remapping", {}).get("map", []) if m["value"].startswith("Parameter ")]
        label = params[int(pm[0].split()[1])]["key"] if pm else cd.get("type", "")[:30]
        items.append((label, (x, y, w, h), conds(b), parts(cd.get("type", ""), x, y)))
    for (l1, r1, c1, p1), (l2, r2, c2, p2) in itertools.combinations(items, 2):
        if not hit(r1, r2) or exclusive(c1, c2):
            continue
        if all(re.match(r"kn\d_", l) for l in (l1, l2)) and l1[2] != l2[2]:   # one row of knob names shows at a time (the rest are blank)
            continue
        print("%-8s OVERLAP  %-30s %-20s <> %-30s %s" % (page, l1, r1, l2, r2))
        problems += 1
    for l, r, c, p in items:
        cx, cy = r[0] + r[2] / 2, r[1] + r[3] / 2
        for pn, pr in PANELS.get(page, []):
            if pr[0] <= cx <= pr[0] + pr[2] and pr[1] <= cy <= pr[1] + pr[3]:
                if not inside(r, pr):
                    print("%-8s EDGE     %-30s %-20s leaves %s %s" % (page, l, r, pn, pr))
                    problems += 1
                break
# every picture must be exactly the size MPC draws it at (a shared file name between two sizes shows the wrong one)
import struct  # noqa: E402


def png_size(name):
    with open(os.path.join(SKIN, name), "rb") as f:
        return struct.unpack(">II", f.read(24)[16:24])


seen = {}
for key, d in defs.items():
    for c in d.get("componentsData", []):
        data = c["componentData"].get("data", {})
        x, y, w, h = map(int, c["bounds"]["bounds"].split())
        for k in ("onImage", "offImage", "filmStrip"):
            f = data.get(k)
            if not f or not os.path.exists(os.path.join(SKIN, f)):
                continue
            pw, ph = png_size(f)
            want = (w, h * int(data.get("numFrames", 1))) if k == "filmStrip" else (w, h)
            if k == "filmStrip" and f.startswith("sh_knob_") and (pw, ph) == (w, h * (int(data.get("numFrames", 1)) + 1)):
                continue   # rotary knobs declare one frame fewer than the strip has (shadow_skin.py ROT_FRAMES, device-confirmed)
            if (pw, ph) != want:
                print("IMAGE    %-40s is %dx%d, drawn at %dx%d (%s)" % (f, pw, ph, want[0], want[1], key))
                problems += 1
# a placed button / segment must be the size of the one definition MPC keeps for its name (two sizes under one name:
# MPC draws one of them in both places)
for tab in T["tabs"]:
    for c in defs[tab["componentName"]]["componentsData"]:
        t_ = c["componentData"].get("type", "")
        d = defs.get(t_)
        if not d:
            continue
        x, y, w, h = map(int, c["bounds"]["bounds"].split())
        for sub in d.get("componentsData", []):
            if sub["componentData"].get("type") == "Button":
                bx, by, bw, bh = map(int, sub["bounds"]["bounds"].split())
                if (bw, bh) != (w, h) and bx == 0 and by == 0:
                    print("SIZE     %-8s %-30s placed %dx%d, defined %dx%d" % (tab["tabName"], t_, w, h, bw, bh))
                    problems += 1
print("audit: %d problem(s)" % problems)
sys.exit(1 if problems else 0)
