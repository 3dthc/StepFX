#!/usr/bin/env python3
"""Draws StepFX's skin and writes the layout that places the live controls on top.

    tools/skin_art.sh        (runs this in the mpc-vst-html-art image: Playwright + Chromium)

Flat and dark like the StepFX mockup, with hardware touches (recessed cells, LED-segment mod bars, edge highlights).
Two themes, picked on the SEQ page: Dark and Silver. In Silver the chassis (background, header, buttons, FX panels)
is silver; the grid and the lane panel stay dark screens, so their colours read the same in both.

Pages
  SEQ      header | FOLLOW, steps 1-16 / 17-32, theme, COPY PASTE CLEAR | the grid (tap a lane name to pick it) |
           filter mod per step (Q-Links 1-16) | the selected lane's knobs (when=lane:<n>) | MASTER swing, mix, level
  LOOP     X-Loop, Loop, Reverse          STUTTER  Stutter, Crush          FILTER  Filter, Gate, Delay
Every page has the same header: RATE, LENGTH, BYPASS. Presets are MPC's own PRESET menu.

Themed parts are one line per theme (when=theme:<n>). Option segments (enum_h) are shared by both themes: the skin
builder names their pictures by parameter, so per-theme copies would overwrite each other.

Writes vst/artwork/bg_<page>_<theme>.svg, vst/images/*.png and vst/layout.conf. Coordinates are the skin's
(1280 x 628); layout.conf's are the same plus 86 on y.
"""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_params as M  # noqa: E402  (lane names, colours and effect parameters)

VST = os.path.join(HERE, "..", "vst")
FONT = os.environ.get("STEPFX_FONTS") or os.path.join(HERE, "..", "..", "mpc-vst-plugins", "tools", "html_art", "fonts")
Y = 86            # layout y = skin y + 86
FRAMES = 128

# ---------------------------------------------------------------- palette
ACCENT = "#ff8a3d"
LANE_COL = ["#" + l[3] for l in M.LANES]
LANE_NAME = [l[0] for l in M.LANES]
# the dark screens (grid, lane panel): the same in both themes
SCR = "#0d0f13"
CELL = "#181b20"
CELL_BEAT = "#1e2228"
SINK = "#e8eaee"      # text on a screen
SDIM = "#9aa1ab"

THEMES = [
    ("dark", dict(bg=("#15171c", "#0f1115"), hdr=("#1d2026", "#16181d"), line="#2b2f37", hi=.07, ink="#e8eaee", dim="#8b929c",
                  pnl=("#1e2127", "#181a1f"), pnl_line="#2c3038", pill=("#262a31", "#1c1f24"), pill_line="#343942", pill_ink="#e8eaee",
                  lip=.06, scr=SCR, cell=CELL, beat=CELL_BEAT, sink=SINK, sdim=SDIM, shade="#000000", edge=.7, sunk=.55,
                  ph="#ffffff", off_line="#363b44")),
    ("silver", dict(bg=("#d3d7dc", "#b9bec5"), hdr=("#eceef1", "#d6d9dd"), line="#a2a8b0", hi=.7, ink="#16191d", dim="#535b65",
                    pnl=("#eef0f2", "#d8dbdf"), pnl_line="#a2a8b0", pill=("#f6f7f8", "#dcdfe3"), pill_line="#a2a8b0", pill_ink="#16191d",
                    lip=.6, scr="#e3e6ea", cell="#cdd1d7", beat="#c1c6cd", sink="#16191d", sdim="#4f5761", shade="#8a9099",
                    edge=.35, sunk=.22, ph="#16191d", off_line="#a2a8b0")),
]

# ---------------------------------------------------------------- geometry (skin coordinates)
HDR_H, HDR_CY, CTRL_H = 64, 32, 50             # MPC sizes a segment's text at 0.42 x its height: 50 px -> 21 px
LOGO_X = 18
RATE_LX, RATE_X, RATE_SW = 192, 252, 80       # "RATE" label, 4 segments (enum_h: 2 px between segments)
LEN_X, LEN_W, ARROW_W = 596, 208, 48          # < 32 steps >
THEME_X, THEME_SW = 828, 96                   # DARK / SILVER, on every page
BPM_X, BPM_W = 1034, 112                      # the project tempo: 14 px from SILVER and from BYPASS
BYP_X, BYP_W = 1158, 106

ROW2_CY, ROW2_H = 91, 42                       # 42 px: the half selector's text is ~18 px
FOLLOW_X, FOLLOW_W = 16, 164
HALF_X, HALF_SW = 196, 180
EDIT_X0, EDIT_W, EDIT_GAP = 790, 150, 12
EDIT_BTNS = [("copy", "COPY"), ("paste", "PASTE"), ("clear", "CLEAR")]
RAND_X, RAND_W = 572, 204                      # RANDOM: between 17-32 (ends 558) and COPY (790), 14 px from each

SCREEN = (8, 118, 1264, 338)                   # the grid's dark screen
NUM_CY = 131                                   # step numbers, 120..142
PH_Y, PH_H = 144, 4
LANE_Y0, LANE_H, LANE_PITCH = 150, 31, 34
SEL_X, SEL_W = 16, 150                         # bigger lane names and ON switches: the grid gave 3 px per cell
ON_X, ON_W = 172, 54
GRID_X0, CELL_W, GAP = 236, 59, 5
GRID_W = 16 * CELL_W + 15 * GAP
MOD_Y, MOD_H = 422, 31                         # a ninth row like the lanes: its sliders have no value text (noval=1), 422..453

PANEL_Y, PANEL_H = 462, 164
LANE_P = (8, PANEL_Y, 824, PANEL_H)
MASTER_P = (844, PANEL_Y, 428, PANEL_H)
KNOB_R = 40                                    # every knob: one filmstrip per lane colour serves both pages (92 px x 128 frames)
KNOB_CY = PANEL_Y + 78                         # name above, knob, value below: the ring spans cy +-46, the value box ends at cy + r + 39
NAME_CY = PANEL_Y + 20
RT_W, RT_H = 128, 36
# the lane panel's left column: the lane name centred just above RETRIG, the pair centred in the panel's height
LNAME_CY = PANEL_Y + (PANEL_H - 36 - 8 - RT_H) // 2 + 18
LRT_CY = LNAME_CY + 18 + 8 + RT_H // 2
KNOB_X0, KNOB_X1 = 188, 816                    # the lane knobs share this span, spread evenly per lane (4 knobs: 157 px apart)
LCOL_W = 172                                   # the lane panel's left column: lane name above, RETRIG below
FT_SW = 40                                     # 3 x 40 = 120: fits the Filter slot (125 px) with its 19 px labels


def master_x(i):
    return 952 + i * 120                       # 120 apart: 34 px between knobs, the last 41 px clear of the edge


def col_x(s):
    return GRID_X0 + s * (CELL_W + GAP)


def lane_y(l):
    return LANE_Y0 + l * LANE_PITCH


# FX pages: (tab, [(lane, x, y, w, h)])
FX_PAGES = [
    ("LOOP", [(0, 16, 72, 1248, 262), (1, 16, 346, 618, 274), (2, 646, 346, 618, 274)]),
    ("STUTTER", [(3, 16, 72, 1248, 262), (4, 16, 346, 1248, 274)]),
    ("FILTER", [(5, 16, 72, 1248, 262), (6, 16, 346, 618, 274), (7, 646, 346, 618, 274)]),
]
FX_RT_W, FX_RT_H = 128, 36
FX_FT_SW = 40                                  # = FT_SW: MPC names a segment picture by parameter, so both pages share one size


def fx_cy(y, h):
    """a panel's knob centre: knob, name above and value below sit in the middle of the space under the title row"""
    return y + 50 + (h - 50) // 2 - 6


def fx_slots(lane, x, w):
    n = len(M.LANES[lane][2])
    return [round(x + 24 + (i + .5) * (w - 48) / n) for i in range(n)], min(170, round((w - 48) / n) - 12)


# ---------------------------------------------------------------- svg helpers
def _font_css():
    import base64
    rules = []
    for w, f in ((400, "TitilliumWeb-Regular.ttf"), (600, "TitilliumWeb-SemiBold.ttf"), (700, "TitilliumWeb-Bold.ttf")):
        p = os.path.join(FONT, f)
        if not os.path.exists(p):
            raise SystemExit("make_skin_art: %s not found (set STEPFX_FONTS to the Titillium Web folder)" % p)
        rules.append('@font-face{font-family:"Titillium Web";font-weight:%d;src:url(data:font/ttf;base64,%s)}'
                     % (w, base64.b64encode(open(p, "rb").read()).decode()))
    return "".join(rules)


FONT_CSS = _font_css()
TF = "font-family:'Titillium Web',sans-serif"


def mix(a, b, t):
    pa = [int(a[i:i + 2], 16) for i in (1, 3, 5)]
    pb = [int(b[i:i + 2], 16) for i in (1, 3, 5)]
    return "#%02x%02x%02x" % tuple(round(pa[i] * (1 - t) + pb[i] * t) for i in range(3))


_gid = [0]


def vgrad(stops):
    """an inline vertical gradient: (defs, url)"""
    _gid[0] += 1
    i = "g%d" % _gid[0]
    st = "".join('<stop offset="%g" stop-color="%s"/>' % (k / max(1, len(stops) - 1), c) for k, c in enumerate(stops))
    return '<linearGradient id="%s" x2="0" y2="1">%s</linearGradient>' % (i, st), "url(#%s)" % i


def svg_open(w, h, extra=""):
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d"><defs>%s<style>%s</style>'
            '<filter id="glow" x="-50%%" y="-50%%" width="200%%" height="200%%"><feGaussianBlur stdDeviation="2.5"/></filter></defs>'
            % (w, h, w, h, extra, FONT_CSS))


def text(x, y, s, size=13, colour="#8b929c", anchor="start", weight=600, spacing=1.5, extra=""):
    return ('<text x="%g" y="%g" text-anchor="%s" dominant-baseline="central" style="%s;font-weight:%d;font-size:%dpx;letter-spacing:%gpx" '
            'fill="%s"%s>%s</text>' % (x, y, anchor, TF, weight, size, spacing, colour, extra, s))


def box(x, y, w, h, r, fill, line=None, line_w=1, extra=""):
    return '<rect x="%g" y="%g" width="%g" height="%g" rx="%g" fill="%s"%s%s/>' % (
        x, y, w, h, r, fill, (' stroke="%s" stroke-width="%g"' % (line, line_w)) if line else "", extra)


def raised(x, y, w, h, r, stops, line, hi):
    """a raised surface: a soft vertical gradient, a hairline edge, a lit top lip"""
    d, u = vgrad(stops)
    return ('<defs>%s</defs>' % d + box(x + .5, y + .5, w - 1, h - 1, r, u, line)
            + '<path d="M%g %gH%g" stroke="#ffffff" stroke-opacity="%g"/>' % (x + r, y + 1.5, x + w - r, hi))


def screen(x, y, w, h, lip, t=None):
    """a recessed screen, one flat colour with a fine edge: inner shadow at the top, a faint lit lip below.
    Dark in the Dark theme, light grey in Silver (t = the theme; None = always dark, the header's length display)"""
    t = t or THEMES[0][1]
    d, u = vgrad((t["shade"], t["scr"], t["scr"]))
    return ('<defs>%s</defs>' % d + box(x, y, w, h, 10, t["scr"]) + box(x, y, w, 14, 10, u, extra=' opacity=".5"')
            + box(x + .5, y + .5, w - 1, h - 1, 10, "none", "#000000", 1, ' stroke-opacity="%g"' % t["edge"])
            + '<path d="M%g %gH%g" stroke="#ffffff" stroke-opacity="%g"/>' % (x + 10, y + h + .5, x + w - 10, lip))


def recess(x, y, w, h, r, fill, sunk=.55):
    """an empty cell: sunk into the screen (dark top edge, lit bottom edge)"""
    return (box(x, y, w, h, r, fill)
            + '<path d="M%g %gH%g" stroke="#000000" stroke-opacity="%g"/>' % (x + r, y + .5, x + w - r, sunk)
            + '<path d="M%g %gH%g" stroke="#ffffff" stroke-opacity=".05"/>' % (x + r, y + h - .5, x + w - r))


# ---------------------------------------------------------------- page backgrounds
def header(o, t):
    d, u = vgrad(t["hdr"])
    o.append('<defs>%s</defs>' % d + box(0, 0, 1280, HDR_H, 0, u))
    o.append('<path d="M0 %gH1280" stroke="%s"/>' % (HDR_H - .5, t["line"]))
    o.append(text(LOGO_X, HDR_CY - 7, "StepFX", 32, ACCENT, weight=700, spacing=0))
    o.append(text(LOGO_X + 1, HDR_CY + 17, "STEP SEQUENCED FX", 11, t["dim"], weight=600, spacing=1.2))
    o.append(text(RATE_LX, HDR_CY, "RATE", 17, t["dim"], weight=700, spacing=1))
    o.append(screen(LEN_X, HDR_CY - CTRL_H / 2, LEN_W, CTRL_H, t["lip"]).replace('rx="10"', 'rx="8"'))
    o.append(screen(BPM_X, HDR_CY - CTRL_H / 2, BPM_W, CTRL_H, t["lip"]).replace('rx="10"', 'rx="8"'))
    o.append(text(BPM_X + BPM_W - 10, HDR_CY + 1, "BPM", 12, "#8b93a0", "end", 700, 1))   # right of the number


def page_bg(page, t):
    d, u = vgrad(t["bg"])
    o = [svg_open(1280, 628), '<defs>%s</defs>' % d, box(0, 0, 1280, 628, 0, u)]
    header(o, t)
    if page == "SEQ":
        seq_body(o, t)
    else:
        fx_body(o, t, page)
    o.append("</svg>")
    return "\n".join(o)


def seq_body(o, t):
    x, y, w, h = SCREEN
    o.append(screen(x, y, w, h, t["lip"], t))
    o.append(box(GRID_X0, PH_Y, GRID_W, PH_H, 2, t["cell"]))   # the playhead's track, one strip under all 16 columns
    for l in range(8):
        for s_ in range(16):
            o.append(recess(col_x(s_), lane_y(l), CELL_W, LANE_H, 4, t["beat"] if s_ % 4 == 0 else t["cell"], t["sunk"]))
    o.append(text(18, MOD_Y + MOD_H / 2 + 1, "FILTER MOD", 19, t["sink"], weight=700, spacing=1))
    for s_ in range(16):
        o.append(recess(col_x(s_), MOD_Y, CELL_W, MOD_H, 4, t["cell"], t["sunk"]))
        o.append('<path d="M%g %gH%g" stroke="%s" stroke-opacity=".2" stroke-dasharray="2 3"/>' % (
            col_x(s_) + 4, MOD_Y + MOD_H / 2, col_x(s_) + CELL_W - 4, t["sink"]))
    # the selected lane's panel and the master panel: the same flat screen, a hairline after the left column
    x, y, w, h = LANE_P
    o.append(screen(x, y, w, h, t["lip"], t))
    o.append('<path d="M%g %gV%g" stroke="%s" stroke-opacity=".12"/>' % (x + LCOL_W, y + 18, y + h - 18, t["sink"]))
    x, y, w, h = MASTER_P
    o.append(screen(x, y, w, h, t["lip"], t))
    o.append(text(x + 30, y + h / 2, "MASTER", 15, t["sdim"], "middle", 700, 2.5,
                  ' transform="rotate(-90 %g %g)"' % (x + 30, y + h / 2)))
    o.append('<path d="M%g %gV%g" stroke="%s" stroke-opacity=".12"/>' % (x + 52, y + 18, y + h - 18, t["sink"]))
    for i, n in enumerate(("SWING", "MIX", "LEVEL")):
        o.append(text(master_x(i), NAME_CY, n, 20, t["sdim"], "middle", 700, .8))


def fx_body(o, t, page):
    for lane, x, y, w, h in dict(FX_PAGES)[page]:
        o.append(raised(x, y, w, h, 10, t["pnl"], t["pnl_line"], t["hi"]))
        c = LANE_COL[lane]
        o.append('<circle cx="%g" cy="%g" r="6" fill="%s" filter="url(#glow)" opacity=".8"/><circle cx="%g" cy="%g" r="4.5" fill="%s"/>' % (
            x + 26, y + 26, c, x + 26, y + 26, c))
        o.append(text(x + 42, y + 26, LANE_NAME[lane], 17, t["ink"], weight=700, spacing=2.5))
        o.append('<path d="M%g %gH%g" stroke="%s"/>' % (x + 16, y + 50.5, x + w - 16, t["pnl_line"]))
        xs, _ = fx_slots(lane, x, w)
        for k, (pn, kind, *_r) in enumerate(M.LANES[lane][2]):
            o.append(text(xs[k], fx_cy(y, h) - 64, ("TYPE" if kind == "ftype" else pn).upper(), 19, t["dim"], "middle", 700, 1))


# ---------------------------------------------------------------- pictures
def lane_sel_svg(l, on):
    """a lane name on its colour; the selected one gets a white outline"""
    w, h, c = SEL_W, LANE_H, LANE_COL[l]
    d, u = vgrad((mix(c, "#ffffff", .10), mix(c, "#000000", .12)))
    o = [svg_open(w, h, d), box(1.5, 1.5, w - 3, h - 3, 6, u),
         '<path d="M7 2.5H%g" stroke="#ffffff" stroke-opacity=".35"/>' % (w - 7)]
    if on:
        o.append(box(1.25, 1.25, w - 2.5, h - 2.5, 6, "none", "#ffffff", 2.5))
    o.append(text(10, h / 2 + 1, LANE_NAME[l], 22, "#101215", weight=700, spacing=.8))
    o.append("</svg>")
    return "\n".join(o)


def lane_on_svg(l, on, t):
    w, h, c = ON_W, LANE_H, LANE_COL[l]
    if on:
        body = (box(1, 1, w - 2, h - 2, 6, mix(c, "#000000", .5)) + box(1.5, 1.5, w - 3, h - 3, 6, "none", mix(c, "#000000", .2))
                + text(w / 2, h / 2 + 1, "ON", 18, mix(c, "#ffffff", .6), "middle", 700, .5))
    else:
        body = box(1.5, 1.5, w - 3, h - 3, 6, t["cell"], t["off_line"]) + text(w / 2, h / 2 + 1, "OFF", 17, t["sdim"], "middle", 700, .3)
    return svg_open(w, h) + body + "</svg>"


def cell_on_svg(l, t):
    """a lit step: the lane colour, brighter at the top, with a fine lit edge. Opaque (the screen behind its corners):
    MPC draws a list's cards over a fixed dark base, not over the page"""
    w, h, c = CELL_W, LANE_H, LANE_COL[l]
    d, u = vgrad((mix(c, "#ffffff", .22), c, mix(c, "#000000", .10)))
    return (svg_open(w, h, d) + box(0, 0, w, h, 0, t["scr"]) + box(0, 0, w, h, 4, u)
            + box(.5, .5, w - 1, h - 1, 4, "none", mix(c, "#ffffff", .45), 1, ' stroke-opacity=".55"')
            + '<path d="M5 1.5H%d" stroke="#ffffff" stroke-opacity=".6"/></svg>' % (w - 5))


def blank_svg(w, h):
    return svg_open(w, h) + "</svg>"


def cell_off_svg(t):
    """an empty step, opaque: the screen, the sunk cell on it"""
    return svg_open(CELL_W, LANE_H) + box(0, 0, CELL_W, LANE_H, 0, t["scr"]) + recess(0, 0, CELL_W, LANE_H, 4, t["cell"], t["sunk"]) + "</svg>"


SN_H = 22
SN_Y = 120                   # top of the step-number pictures (NUM_CY - SN_H / 2)
SNF_H = PH_Y + PH_H - SN_Y   # each picture covers its number and the playhead track below it


def stepnum_svg(t, beat):
    """the step numbers over the grid as a picture (meter on sn_<k>): frame 0 blank, frame n the number n"""
    # frames 33-65: the same numbers with the playhead (the orange bar on the track below the number) - one picture per
    # column, so the bar is drawn by the step numbers, which MPC draws right
    o = [svg_open(CELL_W, SNF_H * 66)]
    for f in range(66):
        n, play = f % 33, f >= 33
        if n:
            o.append(text(CELL_W / 2, f * SNF_H + SN_H / 2 + 1, str(n), 20, t["sink"] if beat or play else t["sdim"], "middle",
                          700 if beat or play else 600, 0))
        if play:
            o.append(box(0, f * SNF_H + PH_Y - SN_Y, CELL_W, PH_H, 2, ACCENT))
    o.append("</svg>")
    return "\n".join(o)


def half_svg(label, on, t):
    """a 1-16 / 17-32 button (a toggle of the half_a / half_b pair): the segment look, its label drawn in"""
    w, h = HALF_SW, ROW2_H
    base = seg_svg(w, h, on, ACCENT)[:-len("</svg>")]   # selected: orange, as RATE and the theme
    return base + text(w / 2, h / 2 + 1, label, 19, "#111317" if on else "#c9ced6", "middle", 700, 1) + "</svg>"




STEP_W, STEP_H = ON_X + ON_W - SEL_X, 22


def stepno_svg(t):
    """the playing step as a picture (meter on "stepno"): frame 0 STOPPED, frame n STEP n"""
    o = [svg_open(STEP_W, STEP_H * 33)]
    for n in range(33):
        y = n * STEP_H + STEP_H / 2 + 1
        if n == 0:
            o.append(text(STEP_W / 2, y, "STOPPED", 17, t["sdim"], "middle", 700, 1.5))
        else:
            o.append(text(STEP_W / 2 - 4, y, "STEP", 15, t["sdim"], "end", 700, 1.2))
            o.append(text(STEP_W / 2 + 4, y, str(n), 26, ACCENT, "start", 700, 0))
    o.append("</svg>")
    return "\n".join(o)


def mod_strip_svg():
    """the filter-mod slider as an LED bar: Filter-blue segments light from the bottom"""
    w, h, c = CELL_W, MOD_H, LANE_COL[5]
    seg, gap = 3, 1
    n = h // (seg + gap)
    o = [svg_open(w, h * FRAMES)]
    for k in range(FRAMES):
        lit = round(k / (FRAMES - 1) * n)
        for i in range(lit):
            yy = k * h + h - (i + 1) * (seg + gap) + gap
            top = i == lit - 1
            o.append('<rect x="3" y="%d" width="%d" height="%d" rx="1" fill="%s"/>' % (yy, w - 6, seg, mix(c, "#ffffff", .45) if top else c))
    o.append("</svg>")
    return "\n".join(o)


def pill_svg(w, h, label, on, t, fill_on=ACCENT, ink_on="#111317"):
    if on:
        d, u = vgrad((mix(fill_on, "#ffffff", .15), mix(fill_on, "#000000", .08)))
        body = (box(1, 1, w - 2, h - 2, 8, u) + '<path d="M8 2H%g" stroke="#ffffff" stroke-opacity=".45"/>' % (w - 8)
                + text(w / 2, h / 2 + 1, label, 18, ink_on, "middle", 700, 1.5))
        return svg_open(w, h, d) + body + "</svg>"
    d, u = vgrad(t["pill"])
    body = (box(1.5, 1.5, w - 3, h - 3, 8, u, t["pill_line"]) + '<path d="M8 2.5H%g" stroke="#ffffff" stroke-opacity="%g"/>' % (w - 8, t["hi"])
            + text(w / 2, h / 2 + 1, label, 18, t["pill_ink"], "middle", 600, 1.5))
    return svg_open(w, h, d) + body + "</svg>"


def press_svg(w, h, label, pressed, t):
    d, u = vgrad(t["pill"] if not pressed else (t["pill"][1], t["pill"][1]))
    return (svg_open(w, h, d) + box(1.5, 1.5, w - 3, h - 3, 8, u, ACCENT if pressed else t["pill_line"])
            + ('' if pressed else '<path d="M8 2.5H%g" stroke="#ffffff" stroke-opacity="%g"/>' % (w - 8, t["hi"]))
            + text(w / 2, h / 2 + 1, label, 18, t["pill_ink"], "middle", 600, 1.5) + "</svg>")


def seg_svg(w, h, on, colour):
    """an option segment (both themes): dark and sunk when off, lit when on; MPC writes the option's name on top"""
    if on:
        d, u = vgrad((mix(colour, "#ffffff", .15), mix(colour, "#000000", .08)))
        return (svg_open(w, h, d) + box(2, 2, w - 4, h - 4, 7, u)
                + '<path d="M8 3H%g" stroke="#ffffff" stroke-opacity=".4"/></svg>' % (w - 8))
    return (svg_open(w, h) + box(2, 2, w - 4, h - 4, 7, "#181b20")
            + box(2.5, 2.5, w - 5, h - 5, 7, "none", "#000000", 1, ' stroke-opacity=".6"')
            + '<path d="M8 %gH%g" stroke="#ffffff" stroke-opacity=".07"/></svg>' % (h - 2.5, w - 8))


def arrow_svg(side, pressed):
    w, h = ARROW_W, CTRL_H
    cx, cy, d = w / 2, h / 2, (-1 if side == "prev" else 1)
    back = box(4, 4, w - 8, h - 8, 6, "#2c3038") if pressed else ""
    return svg_open(w, h) + back + '<path d="M%g %gL%g %gL%g %gZ" fill="%s"/></svg>' % (
        cx - 6 * d, cy - 8, cx + 7 * d, cy, cx - 6 * d, cy + 8, ACCENT)


def knob_strip_svg(r, arc):
    """the knob: a dark track with the value arc in colour, a soft-lit face with a fine rim, a white pointer"""
    s = 2 * r + 8
    sw = max(3.0, r / 8)
    R = r + 4 - sw / 2 - 1
    fr = r - sw - 3
    pt = lambda cx, cy, a, rad: (cx + rad * math.sin(math.radians(a)), cy - rad * math.cos(math.radians(a)))
    o = [svg_open(s, s * FRAMES, '<radialGradient id="kf" cx=".45" cy=".35" r=".75"><stop stop-color="#2a2e35"/>'
                                 '<stop offset="1" stop-color="#121418"/></radialGradient>'
                                 '<linearGradient id="rim" x2="0" y2="1"><stop stop-color="#ffffff" stop-opacity=".22"/>'
                                 '<stop offset="1" stop-color="#000000" stop-opacity=".5"/></linearGradient>')]
    for k in range(FRAMES):
        cx, cy = s / 2, s / 2 + k * s
        a1 = -135 + 270 * k / (FRAMES - 1)
        sx, sy = pt(cx, cy, -135, R)
        ex, ey = pt(cx, cy, 135, R)
        o.append('<path d="M%.2f %.2fA%g %g 0 1 1 %.2f %.2f" fill="none" stroke="#2a2e35" stroke-width="%g" stroke-linecap="round"/>' % (
            sx, sy, R, R, ex, ey, sw))
        if k:
            vx, vy = pt(cx, cy, a1, R)
            o.append('<path d="M%.2f %.2fA%g %g 0 %d 1 %.2f %.2f" fill="none" stroke="%s" stroke-width="%g" stroke-linecap="round"/>' % (
                sx, sy, R, R, 1 if a1 + 135 > 180 else 0, vx, vy, arc, sw))
        o.append('<circle cx="%g" cy="%g" r="%g" fill="url(#kf)"/>' % (cx, cy, fr))
        o.append('<circle cx="%g" cy="%g" r="%g" fill="none" stroke="url(#rim)" stroke-width="1.2"/>' % (cx, cy, fr - .6))
        p0, p1 = pt(cx, cy, a1, fr * .30), pt(cx, cy, a1, fr * .86)
        o.append('<line x1="%.2f" y1="%.2f" x2="%.2f" y2="%.2f" stroke="#ffffff" stroke-width="%g" stroke-linecap="round"/>' % (
            p0[0], p0[1], p1[0], p1[1], max(2.0, r / 10)))
    o.append("</svg>")
    return "\n".join(o), s, s * FRAMES


def render_pngs(items):
    from playwright.sync_api import sync_playwright
    with sync_playwright() as pw:
        b = pw.chromium.launch()
        pg = b.new_page()
        for path, svg, w, h in items:
            pg.set_viewport_size({"width": w, "height": min(h, 16384)})
            pg.set_content("<html><head><style>html,body{margin:0;background:transparent}</style></head><body>%s</body></html>" % svg)
            pg.wait_for_timeout(30)
            pg.screenshot(path=path, omit_background=True, full_page=True)
        b.close()


# ---------------------------------------------------------------- layout.conf
def img(name):
    return "images/" + name


def slot_xs(n):
    span = (KNOB_X1 - KNOB_X0) / n          # spread evenly: 4 knobs get 157 px each, 6 get 105
    return [round(KNOB_X0 + (i + .5) * span) for i in range(n)]


def slot_w(n):
    return min(150, round((KNOB_X1 - KNOB_X0) / n))


def knob_slots(lane):
    n = len(M.LANES[lane][2])
    return slot_xs(n), slot_w(n) - 6


def value_ink(lane, slug):
    """a knob's value text in its lane colour, darkened on Silver so it reads"""
    c = LANE_COL[lane]
    return (mix(c, "#000000", .35) if slug == "silver" else mix(c, "#ffffff", .15)).lstrip("#")


def header_lines(L):
    hx = lambda y: y + Y
    L.append('enum_h cx=%d cy=%d label="" key=rate sw=%d sh=%d img=%s img_on=%s' % (
        RATE_X + 2 * RATE_SW, hx(HDR_CY), RATE_SW, CTRL_H, img("seg_rate_off.png"), img("seg_rate_on.png")))
    for side, ax in (("prev", LEN_X + ARROW_W // 2), ("next", LEN_X + LEN_W - ARROW_W // 2)):
        L.append('button cx=%d cy=%d w=%d h=%d key=length_%s label="" img=%s img_on=%s' % (
            ax, hx(HDR_CY), ARROW_W, CTRL_H, side, img("arrow_%s.png" % side), img("arrow_%s_on.png" % side)))
    L.append('readout cx=%d cy=%d w=%d h=%d box=0 tpad=0 tweight=bold tsize=32 tcolor=e8eaee label="" key=length' % (
        LEN_X + LEN_W // 2, hx(HDR_CY), LEN_W - 2 * ARROW_W - 8, CTRL_H))
    L.append('readout cx=%d cy=%d w=%d h=%d box=0 tpad=0 tweight=bold tsize=24 tcolor=e8eaee label="" key=bpm' % (
        BPM_X + 6 + 33, hx(HDR_CY), 66, CTRL_H))
    L.append('enum_h cx=%d cy=%d label="" key=theme sw=%d sh=%d img=%s img_on=%s' % (
        THEME_X + THEME_SW, hx(HDR_CY), THEME_SW, CTRL_H, img("seg_theme_off.png"), img("seg_theme_on.png")))
    for n, (slug, _t) in enumerate(THEMES):
        L.append('toggle cx=%d cy=%d key=bypass label="" img=%s img_on=%s w=%d h=%d ns=0 when=theme:%d' % (
            BYP_X + BYP_W // 2, hx(HDR_CY), img("%s_bypass_off.png" % slug), img("%s_bypass_on.png" % slug), BYP_W, CTRL_H, n))


def layout():
    hx = lambda y: y + Y
    L = ["# StepFX -- 3DTHC. Written by tools/make_skin_art.py: edit the design there and rerun it, not this file.",
         "# Pages SEQ, LOOP, STUTTER, FILTER. Coordinates are layout space (skin y + 86). Themed parts: when=theme:<n>;",
         "# the SEQ page's bottom panel shows the selected lane in the current theme (when=lanetheme:<lane*2+theme>).", "",
         "theme_ink=e8eaee", "theme_ink_dim=9aa1ab", "theme_accent=ff8a3d", "theme_accent_hi=ffb27a", "theme_line=2b2f37",
         "theme_box=181b20", "theme_lcd=0d0f13", "theme_seg_active=ff8a3d", "theme_seg_inactive=181b20", "theme_seg_active_tx=111317",
         "art_css=skin.css", ""]
    # ---------------- SEQ
    L.append("[tab SEQ]")
    for n, (slug, _t) in enumerate(THEMES):
        L.append('art file="artwork/bg_seq_%s.svg" when=theme:%d' % (slug, n))
    header_lines(L)
    for n, (slug, _t) in enumerate(THEMES):
        w = "when=theme:%d" % n
        L.append('toggle cx=%d cy=%d key=follow label="" img=%s img_on=%s w=%d h=%d ns=0 %s' % (
            FOLLOW_X + FOLLOW_W // 2, hx(ROW2_CY), img("%s_follow_off.png" % slug), img("%s_follow_on.png" % slug), FOLLOW_W, ROW2_H, w))
        L.append('button cx=%d cy=%d w=%d h=%d key=random label="" img=%s img_on=%s %s' % (
            RAND_X + RAND_W // 2, hx(ROW2_CY), RAND_W, ROW2_H, img("%s_btn_random.png" % slug), img("%s_btn_random_on.png" % slug), w))
        for i, (key, lab) in enumerate(EDIT_BTNS):
            L.append('button cx=%d cy=%d w=%d h=%d key=%s label="" img=%s img_on=%s %s' % (
                EDIT_X0 + i * (EDIT_W + EDIT_GAP) + EDIT_W // 2, hx(ROW2_CY), EDIT_W, ROW2_H, key,
                img("%s_btn_%s.png" % (slug, key)), img("%s_btn_%s_on.png" % (slug, key)), w))
    for i, key in enumerate(("half_a", "half_b")):
        L.append('toggle cx=%d cy=%d key=%s label="" img=%s img_on=%s w=%d h=%d ns=0' % (
            HALF_X + i * (HALF_SW + 2) + HALF_SW // 2, hx(ROW2_CY), key, img("half_%d_off.png" % i), img("half_%d_on.png" % i), HALF_SW, ROW2_H))
    for n, (slug, t) in enumerate(THEMES):
        w = "when=theme:%d" % n
        ink, dim = t["sink"].lstrip("#"), t["sdim"].lstrip("#")
        L.append('meter cx=%d cy=%d w=%d h=%d key=stepno strip=%s frames=33 %s' % (
            SEL_X + STEP_W // 2, hx(NUM_CY), STEP_W, STEP_H, img("%s_stepno.png" % slug), w))
        for s_ in range(16):
            L.append('meter cx=%d cy=%d w=%d h=%d key=sn_%d strip=%s frames=66 %s' % (
                col_x(s_) + CELL_W // 2, hx(SN_Y + SNF_H // 2), CELL_W, SNF_H, s_ + 1, img("%s_sn%s.png" % (slug, "_beat" if s_ % 4 == 0 else "")), w))
        for l in range(8):
            L.append("list x=%d y=%d w=%d h=%d cols=16 rows=1 th=%d gap=%d key=c%d img=%s img_on=%s %s" % (
                GRID_X0, hx(lane_y(l)), GRID_W, LANE_H, LANE_H, GAP, l, img("%s_cell_off.png" % slug), img("%s_cell_%d.png" % (slug, l)), w))
        for l in range(8):
            y = lane_y(l)
            L.append('toggle cx=%d cy=%d label="" key=l%d_on img=%s img_on=%s w=%d h=%d ns=0 %s' % (
                ON_X + ON_W // 2, hx(y + LANE_H // 2), l, img("%s_on_%d_off.png" % (slug, l)), img("on_%d_on.png" % l), ON_W, LANE_H, w))
        px, py, pw, ph = LANE_P
        L.append('readout cx=%d cy=%d w=%d h=36 box=0 tpad=0 talign=center tweight=bold tsize=34 tcolor=%s label="" key=lane %s' % (
            px + 18 + RT_W // 2, hx(LNAME_CY), 156, ink, w))
        for nk in (4, 5, 6):   # the selected lane's knob names: one row per knob count, blank unless the lane has that many
            for k, x in enumerate(slot_xs(nk)):
                L.append('readout cx=%d cy=%d w=%d h=24 box=0 tpad=0 tweight=bold tsize=22 tcolor=%s label="" key=kn%d_%d %s' % (
                    x, hx(NAME_CY), slot_w(nk) - 8, dim, nk, k + 1, w))
    for l in range(8):
        y = lane_y(l)
        L.append('toggle cx=%d cy=%d label="" key=sel_%d img=%s img_on=%s w=%d h=%d ns=0' % (
            SEL_X + SEL_W // 2, hx(y + LANE_H // 2), l, img("sel_%d_off.png" % l), img("sel_%d_on.png" % l), SEL_W, LANE_H))
    for s_ in range(16):
        L.append('slider_v cx=%d cy=%d w=%d h=%d label="" key=m_%d strip=%s ns=0 vs=0 noval=1 bw=%d' % (
            col_x(s_) + CELL_W // 2, hx(MOD_Y + MOD_H // 2), CELL_W, MOD_H, s_ + 1, img("mod_strip.png"), CELL_W))
    px, py, pw, ph = LANE_P
    for l in range(8):
        xs, bw = knob_slots(l)
        for n, (slug, t) in enumerate(THEMES):
            w = "when=lanetheme:%d" % (l * 2 + n)
            L.append('toggle cx=%d cy=%d label="" key=l%d_rt img=%s img_on=%s w=%d h=%d ns=0 %s' % (
                px + 18 + RT_W // 2, hx(LRT_CY), l, img("%s_rt_%d_off.png" % (slug, l)), img("rt_%d_on.png" % l), RT_W, RT_H, w))
            for k, (pn, kind, *_r) in enumerate(M.LANES[l][2]):
                key = "f%d_%d" % (l, k)
                if kind == "ftype":
                    L.append('enum_h cx=%d cy=%d label="" key=%s sw=%d sh=40 img=%s img_on=%s %s' % (
                        xs[k], hx(KNOB_CY), key, FT_SW, img("seg_ft_off.png"), img("seg_ft_on.png"), w))
                    continue
                L.append('knob cx=%d cy=%d r=%d bw=%d ns=0 vs=29 ink=%s ink_dim=%s strip=%s frames=%d label="%s" key=%s %s' % (
                    xs[k], hx(KNOB_CY), KNOB_R, bw, t["sink"].lstrip("#"), value_ink(l, slug), img("knob_%d.png" % l), FRAMES, pn, key, w))
    for n, (slug, t) in enumerate(THEMES):
        for i, (key, lab) in enumerate((("swing", "Swing"), ("mix", "Mix"), ("level", "Level"))):
            L.append('knob cx=%d cy=%d r=%d bw=112 ns=0 vs=29 ink=%s ink_dim=%s strip=%s frames=%d label="%s" key=%s when=theme:%d' % (
                master_x(i), hx(KNOB_CY), KNOB_R, t["sink"].lstrip("#"), "ff8a3d" if slug == "dark" else "c25a12", img("knob_master.png"), FRAMES, lab, key, n))
    L += ['qlinks "SEQ" = ' + ",".join("m_%d" % (s + 1) for s in range(16)), ""]
    # ---------------- FX pages
    for page, panels in FX_PAGES:
        L.append("[tab %s]" % page)
        for n, (slug, _t) in enumerate(THEMES):
            L.append('art file="artwork/bg_%s_%s.svg" when=theme:%d' % (page.lower(), slug, n))
        header_lines(L)
        keys = []
        for lane, x, y, w_, h_ in panels:
            for n, (slug, _t) in enumerate(THEMES):
                L.append('toggle cx=%d cy=%d label="" key=l%d_rt img=%s img_on=%s w=%d h=%d ns=0 when=theme:%d' % (
                    x + w_ - 16 - FX_RT_W // 2, hx(y + 26), lane, img("%s_rt_%d_off.png" % (slug, lane)), img("rt_%d_on.png" % lane), FX_RT_W, FX_RT_H, n))
            xs, bw = fx_slots(lane, x, w_)
            # Q-Links: each press of the Q-Link button gives one effect's knobs (a column of 4); a 5th/6th knob and the
            # filter type go in that effect's next column, so no column mixes two effects
            lk = ["f%d_%d" % (lane, k) for k, (pn, kind, *_r) in enumerate(M.LANES[lane][2]) if kind != "ftype"]
            lk += ["f%d_%d" % (lane, k) for k, (pn, kind, *_r) in enumerate(M.LANES[lane][2]) if kind == "ftype"]
            keys += lk + ["-"] * (-len(lk) % 4)
            for k, (pn, kind, *_r) in enumerate(M.LANES[lane][2]):
                key = "f%d_%d" % (lane, k)
                if kind == "ftype":
                    L.append('enum_h cx=%d cy=%d label="" key=%s sw=%d sh=40 img=%s img_on=%s' % (
                        xs[k], hx(fx_cy(y, h_)), key, FX_FT_SW, img("seg_ft_off.png"), img("seg_ft_on.png")))
                    continue
                for n, (slug, _t) in enumerate(THEMES):
                    L.append('knob cx=%d cy=%d r=%d bw=%d ns=0 vs=29 ink=e8eaee ink_dim=%s strip=%s frames=%d label="%s" key=%s when=theme:%d' % (
                        xs[k], hx(fx_cy(y, h_)), KNOB_R, bw, value_ink(lane, slug), img("knob_%d.png" % lane), FRAMES, pn, key, n))
        L += ['qlinks "%s" = %s' % (page, ",".join(keys)), ""]
    return "\n".join(L) + "\n"


def main():
    os.makedirs(os.path.join(VST, "artwork"), exist_ok=True)
    im = os.path.join(VST, "images")
    os.makedirs(im, exist_ok=True)
    for f in os.listdir(im):                      # drop the previous design's pictures
        if f.endswith(".png"):
            os.remove(os.path.join(im, f))
    for f in os.listdir(os.path.join(VST, "artwork")):
        if f.startswith("bg_") and f.endswith(".svg"):
            os.remove(os.path.join(VST, "artwork", f))
    pages = ["SEQ"] + [p for p, _ in FX_PAGES]
    for slug, t in THEMES:
        for page in pages:
            with open(os.path.join(VST, "artwork", "bg_%s_%s.svg" % (page.lower(), slug)), "w") as f:
                f.write(page_bg(page, t) + "\n")
    P = lambda name: os.path.join(im, name)
    items = []
    keys = THEMES[0][1]   # every key in the dark style in both themes (black keys on the Silver body), like the option segments
    for slug, _t in THEMES:
        for on in (0, 1):
            st = "on" if on else "off"
            items.append((P("%s_bypass_%s.png" % (slug, st)), pill_svg(BYP_W, CTRL_H, "BYPASS", on, keys, "#e5484d", "#ffffff"), BYP_W, CTRL_H))
            items.append((P("%s_follow_%s.png" % (slug, st)), pill_svg(FOLLOW_W, ROW2_H, "FOLLOW", on, keys), FOLLOW_W, ROW2_H))
        items.append((P("%s_btn_random.png" % slug), press_svg(RAND_W, ROW2_H, "RANDOM", 0, keys), RAND_W, ROW2_H))
        items.append((P("%s_btn_random_on.png" % slug), press_svg(RAND_W, ROW2_H, "RANDOM", 1, keys), RAND_W, ROW2_H))
        for key, lab in EDIT_BTNS:
            items.append((P("%s_btn_%s.png" % (slug, key)), press_svg(EDIT_W, ROW2_H, lab, 0, keys), EDIT_W, ROW2_H))
            items.append((P("%s_btn_%s_on.png" % (slug, key)), press_svg(EDIT_W, ROW2_H, lab, 1, keys), EDIT_W, ROW2_H))
    dark = THEMES[0][1]
    for on in (0, 1):
        st = "on" if on else "off"
        for l in range(8):
            items.append((P("sel_%d_%s.png" % (l, st)), lane_sel_svg(l, on), SEL_W, LANE_H))
    for l in range(8):
        items.append((P("on_%d_on.png" % l), lane_on_svg(l, 1, dark), ON_W, LANE_H))
        items.append((P("rt_%d_on.png" % l), pill_svg(RT_W, RT_H, "RETRIG", 1, dark, LANE_COL[l]), RT_W, RT_H))
        for slug, t in THEMES:
            items.append((P("%s_on_%d_off.png" % (slug, l)), lane_on_svg(l, 0, t), ON_W, LANE_H))
            items.append((P("%s_rt_%d_off.png" % (slug, l)), pill_svg(RT_W, RT_H, "RETRIG", 0, dark), RT_W, RT_H))
    for slug, t in THEMES:
        items.append((P("%s_stepno.png" % slug), stepno_svg(t), STEP_W, STEP_H * 33))
    for side in ("prev", "next"):
        items.append((P("arrow_%s.png" % side), arrow_svg(side, 0), ARROW_W, CTRL_H))
        items.append((P("arrow_%s_on.png" % side), arrow_svg(side, 1), ARROW_W, CTRL_H))
    for l in range(8):
        for slug, t in THEMES:
            items.append((P("%s_cell_%d.png" % (slug, l)), cell_on_svg(l, t), CELL_W, LANE_H))
        svg, w, h = knob_strip_svg(KNOB_R, LANE_COL[l])
        items.append((P("knob_%d.png" % l), svg, w, h))
    svg, w, h = knob_strip_svg(KNOB_R, ACCENT)
    items.append((P("knob_master.png"), svg, w, h))
    for slug, t in THEMES:
        items.append((P("%s_cell_off.png" % slug), cell_off_svg(t), CELL_W, LANE_H))
        items.append((P("%s_sn.png" % slug), stepnum_svg(t, False), CELL_W, SNF_H * 66))
        items.append((P("%s_sn_beat.png" % slug), stepnum_svg(t, True), CELL_W, SNF_H * 66))
    for i, lab in enumerate(("1-16", "17-32")):
        items.append((P("half_%d_off.png" % i), half_svg(lab, 0, dark), HALF_SW, ROW2_H))
        items.append((P("half_%d_on.png" % i), half_svg(lab, 1, dark), HALF_SW, ROW2_H))
    items.append((P("mod_strip.png"), mod_strip_svg(), CELL_W, MOD_H * FRAMES))
    for name, w, h, colour in (("rate", RATE_SW, CTRL_H, ACCENT),
                               ("theme", THEME_SW, CTRL_H, ACCENT),
                               ("ft", FT_SW, 40, LANE_COL[5])):
        items.append((P("seg_%s_off.png" % name), seg_svg(w, h, 0, colour), w, h))
        items.append((P("seg_%s_on.png" % name), seg_svg(w, h, 1, colour), w, h))
    render_pngs(items)
    with open(os.path.join(VST, "skin.css"), "w") as f:   # option names (RATE, steps shown, theme, filter type): big and bold
        f.write("/* StepFX -- written by tools/make_skin_art.py */\n"
                ".seg.look-image .seg-tx { font-size: 19px; font-weight: 700; letter-spacing: 0.04em; }\n")
    with open(os.path.join(VST, "layout.conf"), "w") as f:
        f.write(layout())
    print("wrote %d pages x %d themes, %d images, layout.conf" % (len(pages), len(THEMES), len(items)))


if __name__ == "__main__":
    main()
