/*
 * StepFX -- a step-sequenced multi-effect for MPC (3DTHC).
 * 8 lanes (X-Loop, Loop, Reverse, Stutter, Crush, Filter, Gate, Delay) gated by a 32-step pattern that loops for as long
 * as the song plays, Effectrix-style: a step rate (1/32-1/4), a loop length (1-32 steps), swing and a
 * per-step mod lane on the filter cutoff. Timing comes from the host song position (HAS_SONG_POS); with the transport
 * stopped the audio passes through untouched.
 *
 * The grid on screen (c<lane>_<step>, m_<step>, 16 columns) shows one half of the edit pattern: steps 1-16 or 17-32.
 * With "follow" on it flips to the half that is playing. Switching reports the cells that differ through
 * mpc_engine_changed() so the screen follows. One pattern (pats[0]); pattern is always 0.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <time.h>
#include <initializer_list>
#include <new>
#include <string>
#include <vector>

extern "C" {
#include "engine.h"
}

#include "effects.h"

using namespace stepfx;

namespace
{
constexpr int kReportPerBlock = 24;   /* engine-made changes handed to the host per block (mpc_engine_changed) */
constexpr int NL = 8, NP = 8, NH = 2, NS = 16, NSTEPS = NH * NS;
enum { XLOOP, LOOP, REVERSE, STUTTER, CRUSH, FILTER, GATE, DELAY };

struct PDef { const char *name; char kind; float mn, mx, df; };
/* kinds: s steps, d division, n semitones, m ms, p percent, i int, b bits, B dB, f filter type, h knob Hz */
struct LDef { const char *name; int np; PDef p[6]; };
const LDef kLanes[NL] = {
    { "X-Loop", 5, { { "Offset", 's', 1, 16, 4 }, { "Length", 'd', 0, 11, 7 }, { "Speed", 'n', -12, 12, 0 }, { "Fade", 'm', 0, 20, 3 }, { "Mix", 'p', 0, 100, 100 } } },
    { "Loop", 4, { { "Length", 'd', 0, 11, 7 }, { "Speed", 'n', -12, 12, 0 }, { "Fade", 'm', 0, 20, 3 }, { "Mix", 'p', 0, 100, 100 } } },
    { "Reverse", 4, { { "Window", 'd', 0, 11, 2 }, { "Speed", 'n', -12, 12, 0 }, { "Fade", 'm', 0, 20, 3 }, { "Mix", 'p', 0, 100, 100 } } },
    { "Stutter", 6, { { "Rate", 'd', 0, 11, 9 }, { "Repeats", 'i', 1, 32, 8 }, { "Pitch ramp", 'n', -12, 12, 7 }, { "Decay", 'p', 0, 100, 70 }, { "Fade", 'm', 0, 20, 4 }, { "Mix", 'p', 0, 100, 100 } } },
    { "Crush", 4, { { "Bits", 'b', 1, 16, 6 }, { "Downsample", 'i', 1, 32, 4 }, { "Drive", 'B', 0, 24, 0 }, { "Mix", 'p', 0, 100, 100 } } },
    { "Filter", 5, { { "Type", 'f', 0, 2, 0 }, { "Cutoff", 'h', 0, 1000, 500 }, { "Resonance", 'p', 0, 100, 30 }, { "Mod depth", 'p', 0, 100, 50 }, { "Mix", 'p', 0, 100, 100 } } },
    { "Gate", 4, { { "Rate", 'd', 0, 11, 9 }, { "Duty", 'p', 5, 95, 50 }, { "Smooth", 'm', 0, 20, 2 }, { "Depth", 'p', 0, 100, 100 } } },
    { "Delay", 4, { { "Time", 'd', 0, 11, 3 }, { "Feedback", 'p', 0, 95, 45 }, { "Tone", 'h', 0, 1000, 800 }, { "Mix", 'p', 0, 100, 50 } } },
};
const char *const kRates[4] = { "1/32", "1/16", "1/8", "1/4" };
const double kRateQ[4] = { 0.125, 0.25, 0.5, 1.0 };
constexpr int NPRESETS = 32;
const char *const kPresets[NPRESETS] = { "Init", "Hat Rolls 01", "Glitch Fills", "Dub Throws", "Trap Rolls", "Pitch Drops",
                                         "Lo-Fi Crush", "Filter Rise", "Gated Pads", "Reverse Builds", "Beat Repeat",
                                         "Stretch Loops", "Echo Chops", "Glitch Chaos", "Breakdown", "Bounce Gate",
                                         "Tape Stop", "Riser Roll", "Sidechain Pump", "Halftime Flip", "Shuffle Stutter", "Triplet Gate",
                                         "Space Echo", "Crush Drop", "Reverse Swells", "Machine Gun", "Wobble Bass", "Polymeter 3:4",
                                         "Glitch Pop", "Dub Siren", "Drill Slides", "Lo-Fi Brake" };
const char *const kFType[3] = { "LP", "HP", "BP" };

int16_t to_s16 (float x)
{
    float v = x * 32768.0f;
    if (v > 32767.0f) v = 32767.0f;
    if (v < -32768.0f) v = -32768.0f;
    return (int16_t) lrintf (v);
}

/* a pattern: 32 steps per lane, stored as two halves of 16 (the halves the grid shows) */
struct Pattern
{
    uint16_t cells[NH][NL] = {};   /* bit s = step s+1 of that half */
    uint8_t mod[NH][NS];           /* 0..100, 50 = no change */
    Pattern() { clear(); }
    void clear() { memset (cells, 0, sizeof cells); memset (mod, 50, sizeof mod); }
    bool on (int step, int l) const { return (cells[step / NS][l] >> (step % NS)) & 1; }
    void set (int l, int s0, int s1) { for (int s = s0; s <= s1 && s < NSTEPS; ++s) cells[s / NS][l] |= (uint16_t) (1u << (s % NS)); }
};

struct StepFX
{
    /* parameters */
    int bypass = 0, pattern = 0, rate = 1, length = NSTEPS, preset = 1;
    int half = 0, follow = 1, lane = STUTTER;
    int theme = 0;   /* skin: 0 Dark, 1 Silver (not part of a preset) */

    long long blocks = 0;
    float swing = 50, mix = 100, level = 0;
    int laneOn[NL], laneRt[NL];
    unsigned randSeq = 0;
    float fx[NL][6];

    Pattern pats[NP];
    /* Copy/Paste: one half (16 steps of every lane and the filter mod) copied, pasted into whichever half is showing */
    uint16_t clipCells[NL] = {};
    uint8_t clipMod[NS] = {};
    bool clipValid = false;

    Effect *eff[NL] = {};
    bool active[NL] = {}, trig[NL] = {};
    long long lastStep = -2;
    int lastPat = -1;
    float byp = 0, mixS = 1, lvlS = 1;

    /* host transport, from song_pos() */
    double ppq = -1, bpm = 120;
    int playing = 0;
    int playPat = -1, playStep = -1;

    /* keys to report to the host (mpc_engine_changed) */
    std::vector<std::string> keys;
    std::vector<char> pend;
    int npend = 0;
    size_t reportCursor = 0;
    int reportBudget = 1 << 30;   /* until audio runs; then refilled every block */
    int nView = 0;
    int kSn = 0;                  /* index of sn_1 in keys */

    StepFX()
    {
        eff[XLOOP] = new LoopFx (true);
        eff[LOOP] = new LoopFx (false);
        eff[REVERSE] = new ReverseFx();
        eff[STUTTER] = new StutterFx();
        eff[CRUSH] = new CrushFx();
        eff[FILTER] = new FilterFx();
        eff[GATE] = new GateFx();
        eff[DELAY] = new DelayFx();
        resetParams();
        loadPreset (1, false);
        for (int l = 0; l < NL; ++l)
            for (int s = 1; s <= NS; ++s) keys.push_back ("c" + std::to_string (l) + "_" + std::to_string (s));
        for (int s = 1; s <= NS; ++s) keys.push_back ("m_" + std::to_string (s));
        nView = (int) keys.size();
        kSn = (int) keys.size();
        for (int s = 1; s <= NS; ++s) keys.push_back ("sn_" + std::to_string (s));
        const char *g[] = { "half", "follow", "lane", "length", "rate", "swing", "mix", "level", "bypass", "preset", "theme",
                            "phpos", "stepno", "lanetheme", "half_a", "half_b" };
        for (auto k : g) keys.push_back (k);
        for (int l = 0; l < NL; ++l) {
            keys.push_back ("sel_" + std::to_string (l));
            keys.push_back ("l" + std::to_string (l) + "_on");
            keys.push_back ("l" + std::to_string (l) + "_rt");
            for (int k = 0; k < kLanes[l].np; ++k) keys.push_back ("f" + std::to_string (l) + "_" + std::to_string (k));
        }
        pend.assign (keys.size(), 0);
        for (int i = 0; i < nView; ++i) shown[i] = (uint8_t) viewVal (i);
    }
    ~StepFX() { for (auto e : eff) delete e; }

    /* view keys are c<l>_<s> (lane-major) then m_<s>: report only those whose value differs from what the host shows,
       so a pattern or half switch costs the host a handful of lookups instead of all 144 */
    uint8_t shown[NL * NS + NS] = {};
    int viewVal (int i) const
    {
        const Pattern &P = pats[pattern];
        return i < NL * NS ? (P.cells[half][i / NS] >> (i % NS)) & 1 : P.mod[half][i - NL * NS];
    }
    void mark (int i) { if (! pend[(size_t) i]) { pend[(size_t) i] = 1; ++npend; } }
    void markView()
    {
        for (int i = 0; i < nView; ++i) {
            const int v = viewVal (i);
            if (v != shown[i]) { shown[i] = (uint8_t) v; mark (i); }
        }
    }
    void markNumbers() { for (int s = 0; s < NS; ++s) mark (kSn + s); }
    int phCol() const { return playStep >= 0 && playStep / NS == half ? playStep % NS : -1; }
    /* the playhead is drawn in the playing column's step-number picture (sn_<k> + 33): MPC draws those right */
    void markPh (int col) { if (col >= 0 && col < NS) mark (kSn + col); }
    void markPhAll() { for (int s = 0; s < NS; ++s) mark (kSn + s); }
    /* COPY / PASTE / CLEAR act on the steps on screen: pressing one while Follow flips the view stops Follow, so the
       half you acted on stays in front of you */
    void holdView (bool fromHost) { if (fromHost && follow && playStep >= 0) { follow = 0; markKey ("follow"); } }
    void markKey (const char *k)
    {
        for (size_t i = (size_t) nView; i < keys.size(); ++i)
            if (keys[i] == k) { mark ((int) i); return; }
    }
    void markAll()
    {
        for (int i = 0; i < nView; ++i) shown[i] = (uint8_t) viewVal (i);
        for (size_t i = 0; i < pend.size(); ++i) mark ((int) i);
    }
    void setHalf (int h)
    {
        h = h ? 1 : 0;
        if (h == half) return;
        half = h;
        markView(); markNumbers(); markKey ("half_a"); markKey ("half_b"); markKey ("phpos"); markPhAll();
    }
    void selectLane (int l)
    {
        const int old = lane;
        lane = l;
        markKey (("sel_" + std::to_string (old)).c_str());
        markKey (("sel_" + std::to_string (l)).c_str());
        markKey ("lane"); markKey ("lanetheme");
    }
    /* load a preset from the host (MPC's PRESET menu) and report only what it changed: a whole re-report costs the
       wrapper a lookup per key, which the CPU bench showed as a spike */
    void loadReported (int idx)
    {
        const int b0 = bypass, r0 = rate, len0 = length, h0 = half;
        const float sw0 = swing, m0 = mix, l0 = level;
        int lo[NL], lr[NL];
        float f[NL][6];
        memcpy (lo, laneOn, sizeof lo); memcpy (lr, laneRt, sizeof lr); memcpy (f, fx, sizeof f);
        loadPreset (idx, true);
        if (bypass != b0) markKey ("bypass");
        if (half != h0) { markKey ("half_a"); markKey ("half_b"); }
        if (rate != r0) markKey ("rate");
        if (length != len0 || half != h0) { markKey ("length"); markNumbers(); }
        if (swing != sw0) markKey ("swing");
        if (mix != m0) markKey ("mix");
        if (level != l0) markKey ("level");
        for (int l = 0; l < NL; ++l) {
            if (laneOn[l] != lo[l]) markKey (("l" + std::to_string (l) + "_on").c_str());
            if (laneRt[l] != lr[l]) markKey (("l" + std::to_string (l) + "_rt").c_str());
            for (int k = 0; k < kLanes[l].np; ++k)
                if (fx[l][k] != f[l][k]) markKey (("f" + std::to_string (l) + "_" + std::to_string (k)).c_str());
        }
        markKey ("preset");
        markView();
    }

    void resetParams()
    {
        bypass = 0; rate = 1; length = NSTEPS; swing = 50; mix = 100; level = 0;
        for (int l = 0; l < NL; ++l) {
            laneOn[l] = 1;
            laneRt[l] = 0;
            for (int k = 0; k < 6; ++k) fx[l][k] = k < kLanes[l].np ? kLanes[l].p[k].df : 0.0f;
        }
    }

    /* presets (kPresets; 32 steps = two bars at 1/16). Divisions are kDivNames indexes: 4 1/8, 7 1/16, 9 1/32, 11 1/64 */
    void loadPreset (int idx, bool params)
    {
        for (auto &p : pats) p.clear();
        if (params) resetParams();
        pattern = 0;
        half = 0;
        auto blk = [this] (int pt, int l, int s0, int s1) { pats[pt].set (l, s0, s1 - 1); }; /* steps 0..31, s1 exclusive */
        auto hit = [&blk] (int l, std::initializer_list<int> ss) { for (int s : ss) blk (0, l, s, s + 1); };
        auto ramp = [this] (int s0, int s1, int v0, int v1) {   /* filter mod from v0 at s0 to v1 at s1 - 1 */
            for (int s = s0; s < s1; ++s)
                pats[0].mod[s / NS][s % NS] = (uint8_t) clampv (v0 + (v1 - v0) * (s - s0) / std::max (1, s1 - s0 - 1), 0, 100);
        };
        auto setFx = [this, params] (int l, std::initializer_list<float> v) { if (params) { int k = 0; for (float x : v) fx[l][k++] = x; } };
        switch (idx) {
        case 1: {
            blk (0, STUTTER, 12, 16); blk (0, FILTER, 0, 8);
            for (int s = 18; s < 32; s += 4) blk (0, GATE, s, s + 1);
            blk (0, REVERSE, 22, 24); blk (0, CRUSH, 20, 22);
            blk (0, STUTTER, 24, 26); blk (0, STUTTER, 28, 32); blk (0, XLOOP, 31, 32);
            blk (0, FILTER, 16, 32); blk (0, DELAY, 19, 20);
            static const uint8_t m[16] = { 90, 40, 60, 30, 85, 45, 65, 35, 95, 50, 70, 40, 100, 60, 80, 55 };
            for (int h = 0; h < NH; ++h) memcpy (pats[0].mod[h], m, sizeof m);
            blk (1, STUTTER, 14, 16); blk (1, STUTTER, 24, 28); blk (1, STUTTER, 30, 32);
            blk (2, LOOP, 8, 16); blk (2, LOOP, 24, 32); blk (2, FILTER, 0, 32);
            for (int s = 0; s < NSTEPS; ++s) pats[2].mod[s / NS][s % NS] = (uint8_t) (s * 100 / 31);
            break;
        }
        case 2:
            for (int b = 0; b < 2; ++b) { blk (0, GATE, b * 16 + 4, b * 16 + 6); blk (0, GATE, b * 16 + 12, b * 16 + 14); blk (0, CRUSH, b * 16 + 10, b * 16 + 11); }
            blk (0, LOOP, 12, 16); blk (0, XLOOP, 24, 28); blk (0, STUTTER, 28, 32); blk (0, REVERSE, 22, 24);
            if (params) { fx[STUTTER][0] = 10; fx[STUTTER][2] = -12; }
            break;
        case 3:
            for (int b = 0; b < 2; ++b) { blk (0, DELAY, b * 16 + 6, b * 16 + 7); blk (0, DELAY, b * 16 + 14, b * 16 + 15); }
            blk (0, FILTER, 24, 32);
            if (params) { fx[DELAY][1] = 70; fx[DELAY][3] = 65; fx[FILTER][0] = 1; }
            break;
        case 4:   /* Trap Rolls: hat-style stutter rolls that climb, faster on B */
            for (int b = 0; b < 2; ++b) { blk (0, STUTTER, b * 16 + 6, b * 16 + 8); blk (0, STUTTER, b * 16 + 14, b * 16 + 16); }
            blk (0, STUTTER, 26, 28); blk (0, DELAY, 31, 32);
            for (int s = 2; s < 32; s += 4) blk (1, STUTTER, s, s + 2);
            blk (1, XLOOP, 30, 32);
            if (params) { fx[STUTTER][0] = 10; fx[STUTTER][1] = 16; fx[STUTTER][2] = 12; fx[STUTTER][3] = 85; }
            break;
        case 5:   /* Pitch Drops: loops played an octave down at the end of each bar, filter closing */
            blk (0, LOOP, 12, 16); blk (0, LOOP, 28, 32); blk (0, XLOOP, 30, 32); blk (0, FILTER, 24, 32);
            for (int s = 24; s < 32; ++s) pats[0].mod[1][s - 16] = (uint8_t) (100 - (s - 24) * 11);
            blk (1, LOOP, 4, 8); blk (1, LOOP, 12, 16); blk (1, LOOP, 20, 24); blk (1, LOOP, 28, 32);
            if (params) { fx[LOOP][0] = 4; fx[LOOP][1] = -12; fx[XLOOP][2] = -7; fx[FILTER][1] = 700; }
            break;
        case 6:   /* Lo-Fi Crush: crushed and darkened throughout, gated on the offbeats */
            blk (0, CRUSH, 0, 32); blk (0, FILTER, 0, 32);
            for (int s = 2; s < 32; s += 4) blk (0, GATE, s, s + 1);
            for (int h = 0; h < NH; ++h) memset (pats[0].mod[h], 60, NS);
            blk (1, CRUSH, 0, 32); blk (1, FILTER, 0, 32); blk (1, REVERSE, 14, 16); blk (1, REVERSE, 30, 32);
            for (int h = 0; h < NH; ++h) memset (pats[1].mod[h], 60, NS);
            if (params) { fx[CRUSH][0] = 8; fx[CRUSH][1] = 6; fx[CRUSH][2] = 6; fx[CRUSH][3] = 70; fx[FILTER][1] = 620; fx[FILTER][3] = 30; }
            break;
        case 7:   /* Filter Rise: a high-pass that opens over the two bars, for build-ups */
            blk (0, FILTER, 0, 32);
            for (int s = 0; s < NSTEPS; ++s) pats[0].mod[s / NS][s % NS] = (uint8_t) (s * 100 / 31);
            blk (0, STUTTER, 28, 32);
            blk (1, FILTER, 0, 32);
            for (int s = 0; s < NSTEPS; ++s) pats[1].mod[s / NS][s % NS] = (uint8_t) (100 - s * 100 / 31);
            if (params) { fx[FILTER][0] = 1; fx[FILTER][1] = 250; fx[FILTER][2] = 60; fx[FILTER][3] = 100; }
            break;
        case 8:   /* Gated Pads: a steady trance gate, an echo at the end of each bar */
            blk (0, GATE, 0, 32); blk (0, DELAY, 15, 16); blk (0, DELAY, 31, 32);
            blk (1, GATE, 0, 16); blk (1, GATE, 16, 32); blk (1, FILTER, 16, 32);
            for (int s = 16; s < 32; ++s) pats[1].mod[1][s - 16] = (uint8_t) ((s - 16) * 6);
            if (params) { fx[GATE][0] = 7; fx[GATE][1] = 40; fx[GATE][2] = 3; fx[DELAY][1] = 55; }
            break;
        case 9:   /* Reverse Builds: reversed pickups into each beat, more of them in bar 2 */
            for (int b = 0; b < 2; ++b) blk (0, REVERSE, b * 16 + 6, b * 16 + 8);
            blk (0, REVERSE, 14, 16); blk (0, REVERSE, 22, 24); blk (0, REVERSE, 28, 32); blk (0, FILTER, 24, 32);
            for (int s = 24; s < 32; ++s) pats[0].mod[1][s - 16] = (uint8_t) ((s - 23) * 12);
            if (params) { fx[REVERSE][0] = 4; fx[FILTER][0] = 1; }
            break;
        case 10:  /* Beat Repeat: a captured beat repeated, stutters at the turnarounds */
            blk (0, XLOOP, 8, 12); blk (0, XLOOP, 24, 30); blk (0, STUTTER, 15, 16); blk (0, STUTTER, 30, 32);
            blk (1, XLOOP, 4, 8); blk (1, XLOOP, 12, 16); blk (1, XLOOP, 20, 24); blk (1, STUTTER, 28, 32);
            if (params) { fx[XLOOP][0] = 1; fx[XLOOP][1] = 4; fx[STUTTER][0] = 9; }
            break;
        case 11:  /* Stretch Loops: the second half of every beat loops back on itself */
            for (int s = 2; s < 32; s += 4) blk (0, LOOP, s, s + 2);
            blk (1, LOOP, 4, 8); blk (1, LOOP, 12, 16); blk (1, LOOP, 20, 24); blk (1, LOOP, 26, 32);
            if (params) { fx[LOOP][0] = 7; fx[LOOP][2] = 5; }
            break;
        case 12:  /* Echo Chops: short gated stabs that feed a dotted delay */
            for (int s = 3; s < 32; s += 4) blk (0, DELAY, s, s + 1);
            blk (0, GATE, 0, 32);
            blk (1, GATE, 0, 32); blk (1, DELAY, 7, 8); blk (1, DELAY, 15, 16); blk (1, DELAY, 23, 24); blk (1, DELAY, 31, 32);
            if (params) { fx[DELAY][0] = 3; fx[DELAY][1] = 55; fx[DELAY][3] = 55; fx[GATE][0] = 4; fx[GATE][1] = 30; fx[GATE][3] = 80; }
            break;
        case 13: {/* Glitch Chaos: scattered one-step glitches (fixed, so it plays the same every time) */
            unsigned r = 0x5eedu;
            const int pick[4] = { STUTTER, XLOOP, REVERSE, CRUSH };
            for (int pt = 0; pt < 3; ++pt)
                for (int s = 0; s < NSTEPS; ++s) {
                    r = r * 1103515245u + 12345u;
                    if (((r >> 16) & 7) < 3) blk (pt, pick[(r >> 20) & 3], s, s + 1);
                }
            if (params) { fx[STUTTER][0] = 10; fx[STUTTER][2] = -5; fx[CRUSH][0] = 5; fx[XLOOP][0] = 2; }
            break;
        }
        case 14:  /* Breakdown: a low-pass that slowly closes, a loop and an echo at the end */
            blk (0, FILTER, 0, 32); blk (0, LOOP, 28, 32); blk (0, DELAY, 27, 28);
            for (int s = 0; s < NSTEPS; ++s) pats[0].mod[s / NS][s % NS] = (uint8_t) (100 - s * 90 / 31);
            if (params) { fx[FILTER][1] = 800; fx[FILTER][2] = 45; fx[FILTER][3] = 100; fx[DELAY][1] = 60; }
            break;
        case 15:  /* Bounce Gate: a 3-3-2 gate pattern with crushed accents */
            for (int b = 0; b < 4; ++b) {
                const int o = b * 8;
                blk (0, GATE, o, o + 2); blk (0, GATE, o + 3, o + 5); blk (0, GATE, o + 6, o + 7); blk (0, CRUSH, o, o + 1);
            }
            for (int b = 0; b < 4; ++b) { const int o = b * 8; blk (1, GATE, o + 1, o + 3); blk (1, GATE, o + 4, o + 6); blk (1, CRUSH, o + 7, o + 8); }
            if (params) { fx[GATE][0] = 9; fx[GATE][1] = 70; fx[CRUSH][0] = 7; fx[CRUSH][3] = 60; }
            break;
        case 16:  /* Tape Stop: the second bar slows to a halt -- an octave-down loop, then repeats that sink in pitch */
            hit (XLOOP, { 14, 15 }); blk (0, LOOP, 24, 28); blk (0, STUTTER, 28, 32); blk (0, FILTER, 24, 32); ramp (24, 32, 50, 0);
            setFx (XLOOP, { 2, 7, -5, 3, 100 }); setFx (LOOP, { 4, -12, 8, 100 }); setFx (STUTTER, { 7, 8, -12, 30, 4, 100 });
            if (params) { fx[FILTER][1] = 700; fx[FILTER][3] = 100; }
            break;
        case 17:  /* Riser Roll: 1/32 rolls that restart every step and climb, under a high-pass that opens over two bars */
            blk (0, STUTTER, 20, 32); blk (0, FILTER, 0, 32); ramp (0, 32, 0, 100); blk (0, GATE, 28, 32);
            setFx (STUTTER, { 9, 4, 12, 90, 2, 100 }); setFx (FILTER, { 1, 150, 55, 100, 100 }); setFx (GATE, { 9, 50, 1, 100 });
            if (params) laneRt[STUTTER] = 1;
            break;
        case 18: {/* Sidechain Pump: a soft quarter-note duck all the way through, with echo throws at the bar ends */
            blk (0, GATE, 0, 32); blk (0, FILTER, 0, 32); hit (DELAY, { 15, 31 });
            static const uint8_t pump[4] = { 35, 60, 75, 85 };
            for (int s = 0; s < NSTEPS; ++s) pats[0].mod[s / NS][s % NS] = pump[s % 4];
            setFx (GATE, { 2, 70, 20, 80 }); setFx (DELAY, { 3, 55, 700, 45 });
            if (params) { fx[FILTER][1] = 800; fx[FILTER][2] = 20; fx[FILTER][3] = 60; }
            break;
        }
        case 19:  /* Halftime Flip: bar 1 drops into an octave-down halftime loop, bar 2 snaps back with a reverse tail */
            blk (0, LOOP, 0, 16); blk (0, FILTER, 0, 16); ramp (0, 16, 40, 40); blk (0, XLOOP, 24, 28); blk (0, REVERSE, 28, 32);
            setFx (LOOP, { 2, -12, 6, 100 }); setFx (REVERSE, { 4, 0, 4, 100 }); setFx (XLOOP, { 4, 6, 0, 3, 100 });
            break;
        case 20:  /* Shuffle Stutter: swung triplet stutters on the offbeats, a gate and an echo in bar 2 */
            hit (STUTTER, { 3, 7, 11, 19, 23 }); blk (0, STUTTER, 14, 16); blk (0, STUTTER, 26, 28); blk (0, STUTTER, 30, 32);
            blk (0, GATE, 16, 24); hit (DELAY, { 15 });
            setFx (STUTTER, { 8, 6, 5, 60, 3, 100 }); setFx (GATE, { 7, 60, 2, 100 }); setFx (DELAY, { 3, 50, 650, 45 });
            if (params) swing = 62;
            break;
        case 21:  /* Triplet Gate: a 1/16-triplet chop against the beat, crushed accents, a band-pass that rises and falls */
            blk (0, GATE, 0, 32); hit (CRUSH, { 0, 6, 12, 18, 24, 30 }); blk (0, FILTER, 0, 32); ramp (0, 16, 20, 90); ramp (16, 32, 90, 20);
            setFx (GATE, { 8, 45, 2, 75 }); setFx (CRUSH, { 6, 4, 8, 70 }); setFx (FILTER, { 2, 500, 45, 80, 70 });
            break;
        case 22:  /* Space Echo: dotted-eighth echoes on the offbeats through a swept band-pass, a reversed tail */
            hit (DELAY, { 2, 6, 10, 18, 22, 26 }); blk (0, DELAY, 14, 16); blk (0, DELAY, 29, 32); blk (0, REVERSE, 30, 32);
            blk (0, FILTER, 0, 32);
            for (int s = 0; s < NSTEPS; ++s) pats[0].mod[s / NS][s % NS] = (uint8_t) (50 + 40 * sinf (s * 0.39f));
            setFx (DELAY, { 3, 80, 450, 60 }); setFx (FILTER, { 2, 550, 35, 70, 45 }); setFx (REVERSE, { 2, 0, 6, 100 });
            break;
        case 23:  /* Crush Drop: a clean first bar, then the floor drops -- 4-bit, downsampled, the low-pass closing */
            blk (0, XLOOP, 12, 16); blk (0, CRUSH, 16, 32); blk (0, FILTER, 16, 32); ramp (16, 32, 100, 10); hit (STUTTER, { 31 });
            setFx (CRUSH, { 4, 12, 12, 85 }); setFx (FILTER, { 0, 750, 55, 100, 100 }); setFx (XLOOP, { 4, 7, 0, 3, 100 });
            break;
        case 24:  /* Reverse Swells: quarter-note reverses into every beat, each one echoed */
            for (int b = 0; b < 4; ++b) { blk (0, REVERSE, b * 8 + 4, b * 8 + 8); hit (DELAY, { b * 8 + 7 }); }
            blk (0, FILTER, 0, 32);
            for (int b = 0; b < 4; ++b) ramp (b * 8, b * 8 + 8, 30, 80);
            setFx (REVERSE, { 2, 0, 10, 100 }); setFx (DELAY, { 4, 55, 600, 40 }); setFx (FILTER, { 1, 200, 25, 60, 100 });
            break;
        case 25:  /* Machine Gun: 1/64 bursts at the end of each beat, a crushed gated roll to finish */
            blk (0, STUTTER, 6, 8); blk (0, STUTTER, 14, 16); blk (0, STUTTER, 22, 24); hit (STUTTER, { 26 }); blk (0, STUTTER, 28, 32);
            blk (0, CRUSH, 28, 32); blk (0, GATE, 30, 32);
            setFx (STUTTER, { 11, 32, 0, 100, 1, 100 }); setFx (CRUSH, { 6, 2, 6, 60 }); setFx (GATE, { 9, 50, 1, 100 });
            break;
        case 26:  /* Wobble Bass: a resonant low-pass swinging open and shut, twice as fast in bar 2 */
            blk (0, FILTER, 0, 32); blk (0, GATE, 24, 32);
            for (int s = 0; s < 16; ++s) pats[0].mod[0][s] = (s / 2) % 2 ? 100 : 0;
            for (int s = 0; s < 16; ++s) pats[0].mod[1][s] = s % 2 ? 100 : 0;
            setFx (FILTER, { 0, 420, 80, 100, 100 }); setFx (GATE, { 8, 55, 3, 70 });
            break;
        case 27:  /* Polymeter 3:4: a 24-step loop of 3-step figures, so it drifts against the 4/4 beat and lines up every 3 bars */
            for (int s = 0; s < 24; ++s) {
                if (s % 3 == 0) hit (STUTTER, { s });
                if (s % 3 == 2) hit (GATE, { s });
                if (s % 6 == 0) hit (CRUSH, { s });
            }
            blk (0, FILTER, 0, 24); ramp (0, 24, 20, 90);
            setFx (STUTTER, { 9, 4, 3, 70, 3, 100 }); setFx (GATE, { 9, 35, 1, 85 }); setFx (CRUSH, { 7, 3, 6, 60 });
            if (params) { length = 24; fx[FILTER][0] = 2; fx[FILTER][2] = 40; fx[FILTER][4] = 60; }
            break;
        case 28: {/* Glitch Pop: bright one-step glitches -- octave-up loops, rising stutters, flips and chops */
            unsigned r = 0xC0FFEEu;
            const int pick[4] = { STUTTER, XLOOP, REVERSE, GATE };
            for (int s = 0; s < NSTEPS; ++s) {
                r = r * 1103515245u + 12345u;
                if (((r >> 16) & 7) < 3 && s % 4 != 0) blk (0, pick[(r >> 20) & 3], s, s + 1);
            }
            setFx (XLOOP, { 3, 9, 12, 2, 100 }); setFx (STUTTER, { 10, 8, 7, 80, 2, 100 }); setFx (GATE, { 10, 40, 1, 100 });
            setFx (REVERSE, { 7, 0, 3, 100 });
            break;
        }
        case 29:  /* Dub Siren: long-feedback echoes, a resonant band-pass that wails upward, a pitched roll at the end */
            hit (DELAY, { 3, 11, 19, 27 }); blk (0, DELAY, 30, 32); blk (0, FILTER, 16, 32); ramp (16, 32, 0, 100); blk (0, STUTTER, 30, 32);
            setFx (DELAY, { 4, 90, 350, 55 }); setFx (FILTER, { 2, 450, 85, 100, 80 }); setFx (STUTTER, { 8, 6, 12, 85, 3, 100 });
            break;
        case 30:  /* Drill Slides: swung triplet rolls that slide down an octave, a pitched-down loop, a reverse pickup */
            blk (0, STUTTER, 6, 8); hit (STUTTER, { 14 }); blk (0, STUTTER, 22, 24); blk (0, STUTTER, 29, 32);
            blk (0, LOOP, 26, 28); hit (REVERSE, { 15 });
            setFx (STUTTER, { 8, 6, -12, 75, 3, 100 }); setFx (LOOP, { 7, -7, 4, 100 }); setFx (REVERSE, { 7, 0, 3, 100 });
            if (params) swing = 55;
            break;
        case 31:  /* Lo-Fi Brake: dusty and darkened throughout, then the record brakes at the end of bar 2 */
            blk (0, CRUSH, 0, 32); blk (0, FILTER, 0, 32); ramp (0, 24, 70, 60); ramp (24, 32, 60, 0);
            blk (0, LOOP, 28, 32); hit (XLOOP, { 31 });
            setFx (CRUSH, { 10, 3, 4, 40 }); setFx (FILTER, { 0, 650, 30, 100, 100 }); setFx (LOOP, { 4, -12, 8, 100 });
            if (params) { fx[XLOOP][2] = -12; }
            break;
        default:
            break;
        }
        /* level trims (master LEVEL, dB) so every preset sits within about 3 dB of the dry beat (tests/preset_report) */
        static const float kTrim[NPRESETS] = { 0, 0, 0, 0, 0, 0, -3, -3, 0, 0, 0, 0, 0, 0, 0, 0,
                                               0, -3, 0, 0, 0, 1.5f, 2, -6, -3, 0, -3.5f, 3, 0, -3, 0, -2 };
        if (params && idx >= 0 && idx < NPRESETS) level = kTrim[idx];
    }

    void onStep (long long abs)
    {
        if (abs < 0) {
            for (int l = 0; l < NL; ++l) active[l] = false;
            if (playStep >= 0) { markKey ("phpos"); markKey ("stepno"); markPh (phCol()); }
            playPat = playStep = -1;
            return;
        }
        const int pat = pattern;
        const int st = (int) (abs % length);
        const Pattern &P = pats[pat];
        const bool patChanged = pat != lastPat;
        lastPat = pat;
        for (int l = 0; l < NL; ++l) {
            const bool on = P.on (st, l) && laneOn[l];
            trig[l] = on && (! active[l] || laneRt[l] || patChanged);
            active[l] = on;
        }
        eff[FILTER]->setMod (P.mod[st / NS][st % NS] * 0.01f);
        playPat = pat;
        if (st != playStep) { markPh (phCol()); playStep = st; markPh (phCol()); markKey ("phpos"); markKey ("stepno"); }
        if (follow) setHalf (st / NS);
    }

    void process (const int16_t *in, int16_t *out, int frames)
    {
        const bool run = playing && ppq > -0.5 && bpm > 0;
        const double b = bpm > 20 ? bpm : 20;
        Ctx c;
        c.spq = 60.0 / b * SR;
        const double stepQ = kRateQ[rate];
        c.step = stepQ * c.spq;
        for (int l = 0; l < NL; ++l) eff[l]->update (fx[l], c);
        if (! run) lastStep = -2;
        const double ppqPerSample = b / 60.0 / SR, sw = swing * 0.01;
        const float fade = 1.0f / (float) (0.01 * SR);
        const float mixT = mix * 0.01f, lvlT = powf (10.0f, level / 20.0f), bypT = bypass ? 1.0f : 0.0f;
        for (int i = 0; i < frames; ++i) {
            long long abs = -1;
            if (run) {
                const double q = (ppq + i * ppqPerSample) / stepQ;
                const double pair = floor (q * 0.5), frac = q - pair * 2.0;
                abs = (long long) pair * 2 + (frac >= 2.0 * sw ? 1 : 0);
            }
            if (abs != lastStep) { lastStep = abs; onStep (abs); }
            const float dl = in[2 * i] / 32768.0f, dr = in[2 * i + 1] / 32768.0f;
            float l = dl, r = dr;
            for (int ln = 0; ln < NL; ++ln) {
                if (trig[ln]) { eff[ln]->trigger(); trig[ln] = false; }
                eff[ln]->process (l, r, active[ln]);
            }
            mixS += (mixT - mixS) * 0.002f;
            lvlS += (lvlT - lvlS) * 0.002f;
            if (byp != bypT) byp = fabsf (bypT - byp) <= fade ? bypT : byp + (bypT > byp ? fade : -fade);
            float ol = (dl + (l - dl) * mixS) * lvlS, orr = (dr + (r - dr) * mixS) * lvlS;
            ol += (dl - ol) * byp;
            orr += (dr - orr) * byp;
            out[2 * i] = to_s16 (ol);
            out[2 * i + 1] = to_s16 (orr);
        }
    }
};

bool parse2 (const char *key, char c, int *a, int *b) /* "<c><a>_<b>" */
{
    if (key[0] != c) return false;
    char *e;
    long x = strtol (key + 1, &e, 10);
    if (e == key + 1 || *e != '_') return false;
    char *e2;
    long y = strtol (e + 1, &e2, 10);
    if (e2 == e + 1 || *e2) return false;
    *a = (int) x; *b = (int) y;
    return true;
}

std::string fmtFx (int l, int k, float v)
{
    char b[32];
    const PDef &d = kLanes[l].p[k];
    switch (d.kind) {
    case 's': snprintf (b, sizeof b, "%d steps", (int) lrintf (v)); break;
    case 'd': snprintf (b, sizeof b, "%s", kDivNames[clampv ((int) lrintf (v), 0, kDivs - 1)]); break;
    case 'n': snprintf (b, sizeof b, "%+d st", (int) lrintf (v)); break;
    case 'm': snprintf (b, sizeof b, "%.1f ms", v); break;
    case 'p': snprintf (b, sizeof b, "%d%%", (int) lrintf (v)); break;
    case 'i': snprintf (b, sizeof b, "%d", (int) lrintf (v)); break;
    case 'b': snprintf (b, sizeof b, "%d bit", (int) lrintf (v)); break;
    case 'B': snprintf (b, sizeof b, "+%.1f dB", v); break;
    case 'f': snprintf (b, sizeof b, "%s", kFType[clampv ((int) lrintf (v), 0, 2)]); break;
    case 'h': { float hz = knobHz (v); if (hz < 1000) snprintf (b, sizeof b, "%d Hz", (int) lrintf (hz)); else snprintf (b, sizeof b, "%.1f kHz", hz / 1000.0f); break; }
    default: snprintf (b, sizeof b, "%g", v);
    }
    return b;
}

float fxClamp (int l, int k, float v)
{
    const PDef &d = kLanes[l].p[k];
    v = clampv (v, d.mn, d.mx);
    if (d.kind != 'm' && d.kind != 'p' && d.kind != 'h' && d.kind != 'B') v = (float) lrintf (v);
    return v;
}

void setScalar (StepFX *p, const char *key, float f, bool fromHost);

/* ---- state: "SFX2|k=v;k=v;...|cells hex|mod hex" ---- */
std::string getState (StepFX *p)
{
    std::string s = "SFX2|";
    char b[256];
    snprintf (b, sizeof b, "bypass=%d;rate=%d;length=%d;preset=%d;swing=%g;mix=%g;level=%g;follow=%d;lane=%d;half=%d;theme=%d;",
              p->bypass, p->rate, p->length, p->preset, p->swing, p->mix, p->level, p->follow, p->lane, p->half, p->theme);
    s += b;
    for (int l = 0; l < NL; ++l) {
        snprintf (b, sizeof b, "l%d_on=%d;l%d_rt=%d;", l, p->laneOn[l], l, p->laneRt[l]);
        s += b;
        for (int k = 0; k < kLanes[l].np; ++k) { snprintf (b, sizeof b, "f%d_%d=%g;", l, k, p->fx[l][k]); s += b; }
    }
    s += "|";
    for (int i = 0; i < NP; ++i)
        for (int h = 0; h < NH; ++h)
            for (int l = 0; l < NL; ++l) { snprintf (b, sizeof b, "%04x", p->pats[i].cells[h][l]); s += b; }
    s += "|";
    for (int i = 0; i < NP; ++i)
        for (int h = 0; h < NH; ++h)
            for (int st = 0; st < NS; ++st) { snprintf (b, sizeof b, "%02x", p->pats[i].mod[h][st]); s += b; }
    return s;
}

int hexv (char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

void setState (StepFX *p, const char *val)
{
    if (strncmp (val, "SFX2|", 5)) return;
    std::string s (val + 5);
    std::vector<std::string> part;
    size_t a = 0;
    for (;;) { size_t z = s.find ('|', a); part.push_back (s.substr (a, z == std::string::npos ? z : z - a)); if (z == std::string::npos) break; a = z + 1; }
    if (part.size() != 3) return;
    const size_t ncells = (size_t) NP * NH * NL * 4, nmod = (size_t) NP * NH * NS * 2;
    if (part[1].size() != ncells || part[2].size() != nmod) return;
    for (auto &pt : p->pats) pt.clear();
    p->resetParams();
    size_t o = 0;
    for (int i = 0; i < NP; ++i)
        for (int h = 0; h < NH; ++h)
            for (int l = 0; l < NL; ++l, o += 4) {
                int v = 0;
                for (int k = 0; k < 4; ++k) v = v * 16 + (hexv (part[1][o + (size_t) k]) & 15);
                p->pats[i].cells[h][l] = (uint16_t) v;
            }
    o = 0;
    for (int i = 0; i < NP; ++i)
        for (int h = 0; h < NH; ++h)
            for (int st = 0; st < NS; ++st, o += 2)
                p->pats[i].mod[h][st] = (uint8_t) clampv ((hexv (part[2][o]) & 15) * 16 + (hexv (part[2][o + 1]) & 15), 0, 100);
    const std::string &kv = part[0];
    a = 0;
    while (a < kv.size()) {
        size_t z = kv.find (';', a);
        if (z == std::string::npos) z = kv.size();
        std::string item = kv.substr (a, z - a);
        size_t eq = item.find ('=');
        if (eq != std::string::npos) setScalar (p, item.substr (0, eq).c_str(), strtof (item.c_str() + eq + 1, NULL), false);
        a = z + 1;
    }
    p->markAll();
}

/* RANDOM: a fresh pattern that sounds like a pattern, not noise. Three to five lanes, each placed the way that effect
   is usually played (repeats and reverses at phrase ends, gates in runs, delay throws before a beat, a filter sweep with its
   cutoff moving); the second bar repeats the first with a variation. Effect settings are left alone. */
static void randomize (Pattern &P, int length, unsigned seq)
{
    struct timespec ts;
    clock_gettime (CLOCK_MONOTONIC, &ts);
    uint32_t x = (uint32_t) ts.tv_nsec ^ (seq * 2654435761u) ^ 0x9e3779b9u;
    auto rnd = [&x] (int n) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (int) (x % (uint32_t) n); };
    P.clear();
    const int want = 3 + rnd (3);
    int lanes[NL] = { 0, 1, 2, 3, 4, 5, 6, 7 };
    for (int i = NL - 1; i > 0; --i) { const int j = rnd (i + 1), t = lanes[i]; lanes[i] = lanes[j]; lanes[j] = t; }
    for (int bar = 0; bar < NH; ++bar) {
        const int o = bar * NS;
        const bool vary = bar == 1 && rnd (2);
        for (int i = 0; i < want; ++i) {
            const int l = lanes[i];
            if (bar == 1 && ! vary) { P.cells[1][l] = P.cells[0][l]; continue; }
            switch (l) {
                case 0: { const int e = rnd (2) ? 12 : 8; P.set (l, o + e + rnd (2), o + e + 3); break; }          /* X-LOOP: a phrase-end fill */
                case 1: { const int b = 4 * rnd (4); P.set (l, o + b, o + b + 1); break; }                        /* LOOP: a beat held */
                case 2: { const int e = rnd (2) ? 14 : 6; P.set (l, o + e, o + e + 1); break; }                   /* REVERSE: into the next beat */
                case 3: { if (rnd (3)) P.set (l, o + 12 + 2 * rnd (2), o + 15); else { const int b = 4 * rnd (4) + 2; P.set (l, o + b, o + b + 1); } break; }  /* STUTTER: a roll */
                case 4: { const int n = 2 + rnd (3); for (int k = 0; k < n; ++k) { const int s = 2 * rnd (8) + 1; P.set (l, o + s, o + s); } break; }  /* CRUSH: off-beat hits */
                case 5: { const int len = 4 + 4 * rnd (2), s0 = rnd (2) ? 0 : NS - len, up = rnd (2);              /* FILTER: a sweep */
                          P.set (l, o + s0, o + s0 + len - 1);
                          for (int k = 0; k < len; ++k) P.mod[bar][s0 + k] = (uint8_t) (up ? 20 + 70 * k / (len - 1) : 90 - 70 * k / (len - 1));
                          break; }
                case 6: { const int len = 4 + 4 * rnd (2), s0 = 4 * rnd ((NS - len) / 4 + 1); P.set (l, o + s0, o + s0 + len - 1); break; }  /* GATE: a run */
                default: { const int n = 1 + rnd (3); for (int k = 0; k < n; ++k) { const int s = 4 * rnd (4) + 3; P.set (l, o + s, o + s); } break; }  /* DELAY: throws */
            }
        }
        if (bar == 1 && vary) { /* the variation keeps the groove: lanes that got nothing new copy bar one */
            for (int i = 0; i < want; ++i) if (! P.cells[1][lanes[i]]) P.cells[1][lanes[i]] = P.cells[0][lanes[i]];
        }
    }
    if (P.cells[1][5] == P.cells[0][5]) memcpy (P.mod[1], P.mod[0], sizeof P.mod[0]);   /* a repeated sweep moves the same way */
    if (length <= NS) for (int l = 0; l < NL; ++l) P.cells[1][l] = 0;   /* only the steps the loop plays */
    else if (length < NSTEPS) for (int l = 0; l < NL; ++l) P.cells[1][l] &= (uint16_t) ((1u << (length - NS)) - 1);
    if (length < NS) for (int l = 0; l < NL; ++l) P.cells[0][l] &= (uint16_t) ((1u << length) - 1);
}

void setScalar (StepFX *p, const char *key, float f, bool fromHost)
{
    int a, b;
    const int iv = (int) lrintf (f);
    if (! strcmp (key, "bypass")) p->bypass = f > 0.5f;
    else if (! strcmp (key, "rate")) p->rate = clampv (iv, 0, 3);
    else if (! strcmp (key, "length")) { int v = clampv (iv, 1, NSTEPS); if (v != p->length) { p->length = v; p->markNumbers(); } }
    else if (f > 0.5f && (! strcmp (key, "length_prev") || ! strcmp (key, "length_next"))) {
        p->length = clampv (p->length + (key[7] == 'n' ? 1 : -1), 1, NSTEPS); p->markKey ("length"); p->markNumbers();
    }
    else if (! strcmp (key, "swing")) p->swing = clampv ((float) iv, 50.0f, 75.0f);
    else if (! strcmp (key, "mix")) p->mix = clampv (f, 0.0f, 100.0f);
    else if (! strcmp (key, "level")) p->level = clampv (f, -24.0f, 12.0f);
    /* MPC's PRESET menu sets "preset" (vst.json "programs"): a host pick loads it; a restored state only names it */
    else if (! strcmp (key, "preset")) {
        p->preset = clampv (iv, 0, NPRESETS - 1);
        if (fromHost) p->loadReported (p->preset);
    }
    /* picking a half by hand stops the grid following playback until "follow" is turned back on */
    else if (! strcmp (key, "half")) {
        if (fromHost && p->follow && p->playStep >= 0 && (iv ? 1 : 0) != p->half) { p->follow = 0; p->markKey ("follow"); }
        p->setHalf (iv);
    }
    /* the 1-16 / 17-32 buttons: a radio pair of plain on/off values (see setHalf); tapping the lit one keeps it lit */
    else if (! strcmp (key, "half_a") || ! strcmp (key, "half_b")) {
        const int h = key[5] == 'b';
        if (f > 0.5f) {
            if (fromHost && p->follow && p->playStep >= 0 && h != p->half) { p->follow = 0; p->markKey ("follow"); }
            p->setHalf (h);
        }
        p->markKey ("half_a"); p->markKey ("half_b");
    }
    else if (! strcmp (key, "follow")) { p->follow = f > 0.5f; if (p->follow && p->playStep >= 0) p->setHalf (p->playStep / NS); }
    else if (! strcmp (key, "theme")) { int v = clampv (iv, 0, 1); if (v != p->theme) { p->theme = v; p->markKey ("lanetheme"); } }
    else if (! strcmp (key, "lane")) { int v = clampv (iv, 0, NL - 1); if (v != p->lane) p->selectLane (v); }
    else if (sscanf (key, "sel_%d", &a) == 1 && a >= 0 && a < NL) {
        /* lane-name taps act as radio buttons: a tap selects; tapping the selected one keeps it selected */
        if (a != p->lane) p->selectLane (a); else p->markKey (key);
    }
    else if (! strcmp (key, "copy")) {
        if (f > 0.5f) {
            p->holdView (fromHost);
            const Pattern &P = p->pats[p->pattern];
            for (int l = 0; l < NL; ++l) p->clipCells[l] = P.cells[p->half][l];
            memcpy (p->clipMod, P.mod[p->half], sizeof p->clipMod);
            p->clipValid = true;
        }
    }
    else if (! strcmp (key, "paste")) {
        if (f > 0.5f && p->clipValid) {
            p->holdView (fromHost);
            Pattern &P = p->pats[p->pattern];
            for (int l = 0; l < NL; ++l) P.cells[p->half][l] = p->clipCells[l];
            memcpy (P.mod[p->half], p->clipMod, sizeof p->clipMod);
            p->markView();
        }
    }
    else if (! strcmp (key, "clear")) {   /* the 16 steps on screen, as COPY and PASTE */
        if (f > 0.5f) {
            p->holdView (fromHost);
            Pattern &P = p->pats[p->pattern];
            for (int l = 0; l < NL; ++l) P.cells[p->half][l] = 0;
            memset (P.mod[p->half], 50, sizeof P.mod[p->half]);
            p->markView();
        }
    }
    else if (! strcmp (key, "random")) { if (f > 0.5f) { randomize (p->pats[p->pattern], p->length, ++p->randSeq); p->markView(); } }
    else if (sscanf (key, "l%d_on", &a) == 1 && a >= 0 && a < NL && ! strcmp (strchr (key, '_'), "_on")) p->laneOn[a] = f > 0.5f;
    else if (sscanf (key, "l%d_rt", &a) == 1 && a >= 0 && a < NL && ! strcmp (strchr (key, '_'), "_rt")) p->laneRt[a] = f > 0.5f;
    else if (parse2 (key, 'f', &a, &b) && a >= 0 && a < NL && b >= 0 && b < kLanes[a].np) p->fx[a][b] = fxClamp (a, b, f);
    else if (parse2 (key, 'c', &a, &b) && a >= 0 && a < NL && b >= 1 && b <= NS) {
        /* a cell tapped on screen */
        uint16_t &c = p->pats[p->pattern].cells[p->half][a];
        if (f > 0.5f) c |= (uint16_t) (1u << (b - 1));
        else c &= (uint16_t) ~(1u << (b - 1));
        p->shown[a * NS + b - 1] = (uint8_t) ((c >> (b - 1)) & 1);
    } else if (! strncmp (key, "m_", 2)) {
        const int s = atoi (key + 2);
        if (s >= 1 && s <= NS) p->shown[NL * NS + s - 1] = p->pats[p->pattern].mod[p->half][s - 1] = (uint8_t) clampv (iv, 0, 100);
    }
}
} // namespace

static void *create (const char *) { return new (std::nothrow) StepFX(); }
static void destroy (void *inst) { delete static_cast<StepFX *> (inst); }

static void midi (void *inst, const uint8_t *msg, int len)
{
    StepFX *p = static_cast<StepFX *> (inst);
    if (! p || ! msg || len < 3) return;
    (void) p;   /* no MIDI control: the pattern selector was removed */
}

static void render (void *, int16_t *out_lr, int frames)
{
    if (out_lr && frames > 0) memset (out_lr, 0, sizeof (int16_t) * 2 * (size_t) frames);
}

static void set_param (void *inst, const char *key, const char *val)
{
    StepFX *p = static_cast<StepFX *> (inst);
    if (! p || ! key || ! val) return;
    if (! strcmp (key, "state")) { setState (p, val); return; }
    setScalar (p, key, strtof (val, NULL), true);
}

static int put (char *buf, int len, const char *s)
{
    int w = snprintf (buf, (size_t) len, "%s", s);
    return w >= 0 && w < len ? (w > 0 ? w : 0) : 0;
}

static int get_param (void *inst, const char *key, char *buf, int len)
{
    StepFX *p = static_cast<StepFX *> (inst);
    if (! p || ! key || ! buf || len <= 0) return 0;
    char t[96];
    int a, b;
    if (! strcmp (key, "state")) { std::string s = getState (p); return (int) s.size() < len ? put (buf, len, s.c_str()) : 0; }
    if (! strcmp (key, "latency")) return put (buf, len, "0");
    if (! strcmp (key, "bypass")) return snprintf (buf, (size_t) len, "%d", p->bypass);
    if (! strcmp (key, "rate")) return put (buf, len, kRates[p->rate]);
    if (! strcmp (key, "length")) return snprintf (buf, (size_t) len, "%d", p->length);
    if (! strcmp (key, "length_display")) { snprintf (t, sizeof t, "%d step%s", p->length, p->length == 1 ? "" : "s"); return put (buf, len, t); }
    if (! strcmp (key, "swing")) return snprintf (buf, (size_t) len, "%d", (int) p->swing);
    if (! strcmp (key, "swing_display")) { snprintf (t, sizeof t, "%d%%", (int) p->swing); return put (buf, len, t); }
    if (! strcmp (key, "mix")) return snprintf (buf, (size_t) len, "%g", p->mix);
    if (! strcmp (key, "mix_display")) { snprintf (t, sizeof t, "%d%%", (int) lrintf (p->mix)); return put (buf, len, t); }
    if (! strcmp (key, "level")) return snprintf (buf, (size_t) len, "%g", p->level);
    if (! strcmp (key, "level_display")) { snprintf (t, sizeof t, "%+.1f dB", p->level); return put (buf, len, t); }
    if (! strcmp (key, "preset")) return put (buf, len, kPresets[p->preset]);
    if (! strcmp (key, "half")) return put (buf, len, p->half ? "17-32" : "1-16");
    if (! strcmp (key, "half_a")) return put (buf, len, p->half ? "0" : "1");
    if (! strcmp (key, "half_b")) return put (buf, len, p->half ? "1" : "0");
    if (! strcmp (key, "follow")) return snprintf (buf, (size_t) len, "%d", p->follow);
    if (! strcmp (key, "lane")) return put (buf, len, kLanes[p->lane].name);
    if (! strcmp (key, "theme")) return put (buf, len, p->theme ? "Silver" : "Dark");
    if (! strcmp (key, "copy") || ! strcmp (key, "paste") || ! strcmp (key, "clear") || ! strcmp (key, "random") || strstr (key, "_prev") || strstr (key, "_next"))
        return put (buf, len, "0");
    if (! strcmp (key, "status")) {
        if (p->playPat < 0) snprintf (t, sizeof t, "Stopped");
        else snprintf (t, sizeof t, "%d/%d", p->playStep + 1, p->length);
        return put (buf, len, t);
    }
    /* the playhead and the playing step drive pictures (meters): a number MPC moves without rebuilding its screen,
       where a changing text readout made it rebuild (closing an open PRESET list) ten times a second */
    if (! strcmp (key, "phpos"))
        return snprintf (buf, (size_t) len, "%d", p->playStep >= 0 && p->playStep / NS == p->half ? p->playStep % NS + 1 : 0);
    /* the project tempo (a readout MPC polls: it rebuilds the page only when the shown text changes, i.e. a tempo change) */
    if (! strcmp (key, "bpm")) {
        const double r = floor (p->bpm * 10.0 + 0.5) / 10.0;
        if (fabs (r - floor (r + 0.5)) < 0.05) snprintf (t, sizeof t, "%d", (int) floor (r + 0.5));
        else snprintf (t, sizeof t, "%.1f", r);
        return put (buf, len, t);
    }
    if (! strcmp (key, "stepno")) return snprintf (buf, (size_t) len, "%d", p->playStep + 1);
    if (! strcmp (key, "lanetheme")) { snprintf (t, sizeof t, "%d%c", p->lane, p->theme ? 'S' : 'D'); return put (buf, len, t); }
    /* kn<n>_<k>: knob k's name when the selected lane has n knobs (one row of names per knob count) */
    if (sscanf (key, "kn%d_%d", &a, &b) == 2) {
        const LDef &L = kLanes[p->lane];
        if (a != L.np || b < 1 || b > a) return put (buf, len, " ");
        std::string n = L.p[b - 1].name;
        if (n == "Pitch ramp") n = "Pitch";
        for (auto &c : n) c = (char) toupper ((unsigned char) c);
        return put (buf, len, n.c_str());
    }
    if (sscanf (key, "sel_%d", &a) == 1 && a >= 0 && a < NL) return put (buf, len, a == p->lane ? "1" : "0");
    if (! strncmp (key, "sn_", 3)) {
        const int s = atoi (key + 3);
        if (s < 1 || s > NS) return 0;
        const int n = p->half * NS + s;   /* a picture (meter): the step's number, 0 (blank) past the loop length, */
        return snprintf (buf, (size_t) len, "%d", (n > p->length ? 0 : n) + (p->phCol() == s - 1 ? 33 : 0));   /* +33: the playhead under it */
    }
    if (sscanf (key, "l%d_", &a) == 1 && a >= 0 && a < NL) {
        const char *u = strchr (key, '_');
        if (! strcmp (u, "_on")) return snprintf (buf, (size_t) len, "%d", p->laneOn[a]);
        if (! strcmp (u, "_rt")) return snprintf (buf, (size_t) len, "%d", p->laneRt[a]);
    }
    if (key[0] == 'f') {
        std::string k (key);
        const bool disp = k.size() > 8 && k.compare (k.size() - 8, 8, "_display") == 0;
        if (disp) k.resize (k.size() - 8);
        if (parse2 (k.c_str(), 'f', &a, &b) && a >= 0 && a < NL && b >= 0 && b < kLanes[a].np) {
            if (kLanes[a].p[b].kind == 'f') return put (buf, len, kFType[clampv ((int) p->fx[a][b], 0, 2)]);
            if (disp) return put (buf, len, fmtFx (a, b, p->fx[a][b]).c_str());
            return snprintf (buf, (size_t) len, "%g", p->fx[a][b]);
        }
    }
    if (key[0] == 'c') {
        std::string k (key);
        const bool disp = k.size() > 8 && k.compare (k.size() - 8, 8, "_display") == 0;
        if (disp) k.resize (k.size() - 8);
        if (parse2 (k.c_str(), 'c', &a, &b) && a >= 0 && a < NL && b >= 1 && b <= NS) {
            if (disp) return put (buf, len, " ");
            return snprintf (buf, (size_t) len, "%d", p->pats[p->pattern].on (p->half * NS + b - 1, a) ? 1 : 0);
        }
    }
    if (! strncmp (key, "m_", 2)) {
        const int s = atoi (key + 2);
        if (s >= 1 && s <= NS) return snprintf (buf, (size_t) len, "%d", p->pats[p->pattern].mod[p->half][s - 1]);
    }
    return 0;
}

static void process (void *inst, const int16_t *in_lr, int16_t *out_lr, int frames)
{
    StepFX *p = static_cast<StepFX *> (inst);
    if (! p || ! in_lr || ! out_lr || frames <= 0) return;
    p->reportBudget = kReportPerBlock;
    ++p->blocks;
    p->process (in_lr, out_lr, frames);
}

static void song_pos (void *inst, double ppq, double bpm, int playing, int)
{
    StepFX *p = static_cast<StepFX *> (inst);
    if (! p) return;
    p->ppq = ppq;
    if (bpm > 0) p->bpm = bpm;   /* 0: the host gave no tempo this block; keep the last one (the BPM display) */
    p->playing = playing;
}

/* Engine-made changes, one key per call. At most kReportPerBlock per audio block (the rest follow in the next blocks):
   the wrapper looks each key up among all parameters, so a preset or pattern switch reported at once spiked one block
   (tools/bench.sh). A cursor keeps the scan linear. */
extern "C" int mpc_engine_changed (void *inst, char *key, int len)
{
    StepFX *p = static_cast<StepFX *> (inst);
    if (! p || p->npend <= 0 || p->reportBudget <= 0) return 0;
    const size_t n = p->pend.size();
    for (size_t k = 0; k < n; ++k) {
        const size_t i = (p->reportCursor + k) % n;
        if (p->pend[i]) {
            p->pend[i] = 0;
            --p->npend;
            --p->reportBudget;
            p->reportCursor = i + 1;
            snprintf (key, (size_t) len, "%s", p->keys[i].c_str());
            return 1;
        }
    }
    p->npend = 0;
    return 0;
}

/* tap-latency probe: only a build with "WRAP_TRACE" in vst.json's defines calls this (every raw setParameter from MPC,
   with a millisecond clock, to /tmp/stepfx_tap.log); a normal build never does */
#include <time.h>
extern "C" void wrap_trace (int kind, int idx, float value)
{
    if (kind != 0) return;
    static FILE *f = fopen ("/tmp/stepfx_tap.log", "a");
    if (! f) return;
    struct timespec ts;
    clock_gettime (CLOCK_MONOTONIC, &ts);
    fprintf (f, "%lld S %d %.3f\n", (long long) ts.tv_sec * 1000 + ts.tv_nsec / 1000000, idx, value);
    fflush (f);
}

static const mpc_engine_t engine = { create, destroy, midi, set_param, get_param, render, process, song_pos };

extern "C" const mpc_engine_t *mpc_engine (void) { return &engine; }
