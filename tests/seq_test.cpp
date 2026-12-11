/* Sequencer test for StepFX's engine with a playing song position (the repo's host_test has none).
 * Build: tests/run_seq_test.sh (x86, ASan/UBSan). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
extern "C" {
#include "engine.h"
}
extern "C" int mpc_engine_changed (void *inst, char *key, int len);

static int fails = 0;
static void check (bool ok, const char *what) { printf ("%s  %s\n", ok ? "ok  " : "FAIL", what); if (! ok) ++fails; }

static double run (const mpc_engine_t *e, void *in, double bars, bool playing, double bpm, double *ppq, bool *finite, double *peak)
{
    const int F = 128;
    int16_t a[2 * F], b[2 * F];
    double diff = 0;
    static long long n = 0;
    const int blocks = (int) (bars * 4 * 60.0 / bpm * 44100 / F);
    for (int k = 0; k < blocks; ++k) {
        for (int i = 0; i < F; ++i, ++n) {
            const float v = (n % 5512 < 150 ? 0.7f : 0.0f) + 0.2f * (float) sin (n * 0.05);
            a[2 * i] = a[2 * i + 1] = (int16_t) (v * 32767);
        }
        e->song_pos (in, playing ? *ppq : -1, playing ? bpm : 0, playing, F);
        e->process (in, a, b, F);
        for (int i = 0; i < 2 * F; ++i) {
            diff += fabs ((double) b[i] - a[i]) / 32768.0;
            if (abs (b[i]) > *peak) *peak = abs (b[i]);
        }
        if (playing) *ppq += F * bpm / 60.0 / 44100.0;
    }
    (void) finite;
    return diff;
}

/* drain engine-made changes as the wrapper does: up to a block's budget, then a silent block, until none are left */
static bool next_change (const mpc_engine_t *e, void *in, char *k, int len)
{
    for (int round = 0; round < 64; ++round) {
        if (mpc_engine_changed (in, k, len) > 0) return true;
        int16_t a[256] = {}, b[256];
        e->process (in, a, b, 128);
    }
    return false;
}

static std::string get (const mpc_engine_t *e, void *in, const char *k)
{
    char b[16384];
    return e->get_param (in, k, b, sizeof b) > 0 ? b : "";
}

int main()
{
    const mpc_engine_t *e = mpc_engine();
    void *in = e->create (NULL);
    bool fin = true;
    double peak = 0, ppq = 0;

    /* stopped: clean pass-through */
    double d = run (e, in, 1, false, 120, &ppq, &fin, &peak);
    check (d < 1.0, "stopped transport passes audio through unchanged");

    /* default preset (Hat Rolls 01) playing changes the audio */
    d = run (e, in, 8, true, 120, &ppq, &fin, &peak);
    printf ("     playing 8 bars: |out-in| %.0f, peak %.0f\n", d, peak);
    check (d > 1000, "blocks change the audio while playing");
    check (get (e, in, "status").find ("/32") != std::string::npos, "status shows the playing step of 32");

    /* Init preset: transparent while playing */
    e->set_param (in, "preset", "0");
    run (e, in, 4, true, 120, &ppq, &fin, &peak);   /* let the last delay echoes die away */
    d = run (e, in, 4, true, 120, &ppq, &fin, &peak);
    printf ("     Init, 4 bars after load: |out-in| %.3f\n", d);
    check (d < 1.0, "Init preset is transparent while playing");

    /* a cell toggled on screen plays */
    e->set_param (in, "follow", "0"); e->set_param (in, "half", "0");
    e->set_param (in, "c3_1", "1");
    check (get (e, in, "c3_1") == "1", "cell c3_1 reads back on");
    check (get (e, in, "c3_1_display") == " ", "cell text is blank");
    d = run (e, in, 4, true, 120, &ppq, &fin, &peak);
    check (d > 50, "a stutter block on step 1 changes the audio");

    /* the grid shows steps 17-32 when asked: its own cells, numbers, and only the differing keys are reported */
    char k[64];
    e->set_param (in, "follow", "0");
    e->set_param (in, "half", "0");
    check (get (e, in, "c3_1") == "1", "steps 1-16 show the block on step 1");
    while (next_change (e, in, k, sizeof k)) {}
    e->set_param (in, "half", "1");
    check (get (e, in, "half") == "17-32", "half reads back as 17-32");
    check (get (e, in, "c3_1") == "0", "steps 17-32 have their own (empty) cells");
    check (atoi (get (e, in, "sn_1").c_str()) % 33 == 17 && atoi (get (e, in, "sn_16").c_str()) % 33 == 32, "step numbers read 17..32");
    int n = 0; bool sawCell = false, sawNum = false;
    while (next_change (e, in, k, sizeof k)) { ++n; sawCell |= ! strcmp (k, "c3_1"); sawNum |= ! strcmp (k, "sn_1"); }
    printf ("     half switch reported %d keys\n", n);
    check (sawCell && sawNum && n < 60, "half switch reports the cells that differ and the step numbers, not all 144");
    e->set_param (in, "length", "20");
    check (get (e, in, "sn_4") == "20" && get (e, in, "sn_5") == "0", "steps past the loop length show no number");
    check (get (e, in, "length_display") == "20 steps", "length reads 20 steps");
    e->set_param (in, "length_next", "1");
    check (get (e, in, "length") == "21", "length arrow steps 20 -> 21");
    e->set_param (in, "length", "32");
    e->set_param (in, "half", "0");
    {   /* a preset over a full grid: many keys, but no more than the budget per block */
        for (int l = 0; l < 8; ++l) for (int s = 1; s <= 16; ++s) e->set_param (in, ("c" + std::to_string (l) + "_" + std::to_string (s)).c_str(), "1");
        while (next_change (e, in, k, sizeof k)) {}
        int16_t a[256] = {}, b[256];
        e->process (in, a, b, 128);
        e->set_param (in, "preset", "0");
        int first = 0, total = 0;
        while (mpc_engine_changed (in, k, sizeof k) > 0) ++first;
        total = first;
        while (next_change (e, in, k, sizeof k)) ++total;
        printf ("     preset over a full grid: %d keys, %d in the first block\n", total, first);
        check (first <= 24 && total > 128, "a big change is reported in slices of at most 24 keys per block");
        e->set_param (in, "preset", "1");
        while (next_change (e, in, k, sizeof k)) {}
    }

    /* follow: while playing, the grid flips to the half that is playing (32 steps at 1/16 = 2 bars) */
    {
        void *f = e->create (NULL);
        double q = 0, pk = 0; bool f2 = true;
        check (get (e, f, "follow") == "1", "follow is on by default");
        run (e, f, 0.25, true, 120, &q, &f2, &pk);
        check (get (e, f, "half") == "1-16", "first bar shows steps 1-16");
        run (e, f, 1.0, true, 120, &q, &f2, &pk);
        printf ("     after 1.25 bars: %s, %s\n", get (e, f, "status").c_str(), get (e, f, "half").c_str());
        check (get (e, f, "half") == "17-32", "second bar flips the grid to steps 17-32");
        check (get (e, f, "status").rfind ("2", 0) == 0 && get (e, f, "status").size() == 5, "status shows step 2x of 32");
        e->set_param (f, "half", "0");
        check (get (e, f, "follow") == "0" && get (e, f, "half") == "1-16", "picking a half by hand stops following");
        e->set_param (f, "follow", "1");
        check (get (e, f, "half") == "17-32", "follow back on jumps to the playing half");
        /* rate 1/8: 32 steps take 4 bars */
        e->set_param (f, "rate", "2");
        check (get (e, f, "rate") == "1/8", "rate reads 1/8");
        e->set_param (f, "length", "8");
        run (e, f, 1.0, true, 120, &q, &f2, &pk);
        const std::string stt = get (e, f, "status");
        check (stt.size() >= 3 && stt.substr (stt.size() - 2) == "/8", "a short loop length wraps (status x/8)");
        e->destroy (f);
    }

    /* lane selection: radio buttons, reported */
    {
        void *h = e->create (NULL);
        check (get (e, h, "lane") == "Stutter" && get (e, h, "sel_3") == "1", "Stutter is selected by default");
        while (next_change (e, h, k, sizeof k)) {}
        e->set_param (h, "sel_5", "1");
        check (get (e, h, "lane") == "Filter" && get (e, h, "sel_5") == "1" && get (e, h, "sel_3") == "0", "tapping Filter selects it");
        bool s3 = false, s5 = false, ln = false;
        while (next_change (e, h, k, sizeof k)) { s3 |= ! strcmp (k, "sel_3"); s5 |= ! strcmp (k, "sel_5"); ln |= ! strcmp (k, "lane"); }
        check (s3 && s5 && ln, "lane change reports both buttons and the lane");
        e->set_param (h, "sel_5", "0");
        check (get (e, h, "sel_5") == "1", "tapping the selected lane keeps it selected");
        e->set_param (h, "theme", "1");
        check (get (e, h, "theme") == "Silver", "theme reads Silver");
        e->set_param (h, "preset", "0");
        check (get (e, h, "theme") == "Silver", "a preset leaves the theme alone");
        {
            std::string st2 = get (e, h, "state");
            void *h2 = e->create (NULL);
            e->set_param (h2, "state", st2.c_str());
            check (get (e, h2, "theme") == "Silver", "theme survives save and reload");
            e->destroy (h2);
        }
        check (get (e, h, "c3_13") == "0" && get (e, h, "preset") == "Init", "picking Init in MPC's preset menu loads it");
        e->set_param (h, "preset", "1");
        check (get (e, h, "c3_13") == "1", "picking Hat Rolls 01 loads its blocks");
        e->destroy (h);
    }

    /* MIDI notes no longer switch anything (the pattern selector was removed) */
    {
        const uint8_t on[3] = { 0x90, 37, 100 };
        e->set_param (in, "preset", "1");
        while (next_change (e, in, k, sizeof k)) {}
        e->midi (in, on, 3);
        check (get (e, in, "pattern").empty() && ! next_change (e, in, k, sizeof k), "MIDI notes change nothing, no pattern key");
    }

    /* Copy copies the half on screen, Paste pastes it into the half on screen; Clear empties all 32 steps */
    e->set_param (in, "preset", "1");
    e->set_param (in, "follow", "0");
    e->set_param (in, "half", "0");
    check (get (e, in, "c3_13") == "1" && get (e, in, "c6_3") == "0", "steps 1-16: stutter on 13, no gate on 3");
    e->set_param (in, "copy", "1");
    e->set_param (in, "half", "1");
    check (get (e, in, "c6_3") == "1", "steps 17-32 have a gate on 19");
    e->set_param (in, "paste", "1");
    check (get (e, in, "c3_13") == "1" && get (e, in, "c6_3") == "0", "paste puts steps 1-16 into 17-32");
    e->set_param (in, "half", "0");
    check (get (e, in, "c3_13") == "1", "and leaves 1-16 as they were");
    e->set_param (in, "half", "1");
    e->set_param (in, "clear", "1");
    {
        bool empty = true, kept = false;
        for (int l = 0; l < 8; ++l)
            for (int st = 1; st <= 16; ++st)
                if (get (e, in, ("c" + std::to_string (l) + "_" + std::to_string (st)).c_str()) != "0") empty = false;
        e->set_param (in, "half", "0");
        kept = get (e, in, "c3_13") == "1";
        check (empty && kept, "clear empties only the steps on screen (17-32), 1-16 kept");
        e->set_param (in, "clear", "1");
    }

    /* state round trip into a second instance */
    e->set_param (in, "preset", "1");
    e->set_param (in, "f3_1", "12"); e->set_param (in, "m_5", "77"); e->set_param (in, "swing", "61");
    std::string st = get (e, in, "state");
    void *in2 = e->create (NULL);
    e->set_param (in2, "preset", "0");
    e->set_param (in2, "state", st.c_str());
    check (get (e, in2, "state") == st, "state round-trips into a second instance");
    check (get (e, in2, "m_5") == "77" && get (e, in2, "swing") == "61", "restored values read back");
    printf ("     state is %zu bytes (limit 8192)\n", st.size());

    /* tempo extremes and loud input: bounded, no crash */
    peak = 0;
    run (e, in, 2, true, 300, &ppq, &fin, &peak);
    run (e, in, 1, true, 40, &ppq, &fin, &peak);
    check (peak <= 32768, "output stays in int16 range (clamped, no wrap)");

    e->destroy (in2);
    e->destroy (in);
    /* all 32 presets load and play without blowing up, and every one but Init sounds different from the dry input */
    {
        void *h = e->create (NULL);
        double pk = 0, pp = 0;
        bool names = true, distinct = true;
        std::string seen;
        for (int i = 0; i < 32; ++i) {
            e->set_param (h, "preset", std::to_string (i).c_str());
            const std::string n = get (e, h, "preset");
            if (n.empty() || seen.find ("|" + n + "|") != std::string::npos) names = false;
            seen += "|" + n + "|";
            run (e, h, 2, true, 140, &pp, &fin, &pk);
            if (i > 0) {
                /* compare against bypass over the same two bars */
                double p0 = pp;
                double d1 = run (e, h, 2, true, 140, &pp, &fin, &pk);
                e->set_param (h, "bypass", "1");
                pp = p0;
                double d0 = run (e, h, 2, true, 140, &pp, &fin, &pk);
                e->set_param (h, "bypass", "0");
                if (fabs (d1 - d0) < 1.0) { distinct = false; printf ("     preset %d (%s) sounds like bypass\n", i, n.c_str()); }
            }
        }
        check (names, "32 presets have distinct names");
        check (pk <= 32768, "all 32 presets play within range");
        check (distinct, "every preset but Init changes the sound");
        e->set_param (h, "preset", "31");
        check (get (e, h, "preset") == "Lo-Fi Brake", "preset 31 is Lo-Fi Brake");
        e->set_param (h, "preset", "27");
        check (get (e, h, "length") == "24", "Polymeter 3:4 loops 24 steps");
        e->destroy (h);
    }
    /* playback moves only pictures (phpos, stepno): no text the screen polls changes, so MPC never rebuilds the page
       (which closed its open PRESET list) while the transport runs */
    {
        void *h = e->create (NULL);
        double pk = 0, pp = 0;
        e->set_param (h, "follow", "0");
        check (get (e, h, "phpos") == "0" && get (e, h, "stepno") == "0", "stopped: no playhead, step 0");
        const char *txt[] = { "kn4_1", "kn6_3", "lane", "half", "lanetheme", "preset" };
        std::string before;
        for (auto k : txt) before += get (e, h, k) + "|";
        run (e, h, 1.3, true, 120, &pp, &fin, &pk);
        std::string after;
        for (auto k : txt) after += get (e, h, k) + "|";
        check (before == after, "playing changes no polled text or option");
        const int ph = atoi (get (e, h, "phpos").c_str()), st = atoi (get (e, h, "stepno").c_str());
        printf ("     after 1.3 bars: phpos %d, stepno %d\n", ph, st);
        check (st >= 20 && st <= 22, "stepno follows the playing step");
        check (ph == 0, "phpos is 0 while the other half plays");
        e->set_param (h, "half", "1");
        check (atoi (get (e, h, "phpos").c_str()) == st - 16, "phpos marks the column on the shown half");
        {
            int lit = 0, col = 0;
            for (int s = 1; s <= 16; ++s)
                if (atoi (get (e, h, ("sn_" + std::to_string (s)).c_str()).c_str()) >= 33) { ++lit; col = s; }
            check (lit == 1 && col == st - 16, "exactly one column's playhead bar is lit, under the playing step");
        }
        run (e, h, 0.5, false, 120, &pp, &fin, &pk);
        check (get (e, h, "stepno") == "0" && get (e, h, "phpos") == "0", "stopping clears the playhead");
        {
            int lit = 0;
            for (int s = 1; s <= 16; ++s) lit += atoi (get (e, h, ("sn_" + std::to_string (s)).c_str()).c_str()) >= 33;
            check (lit == 0, "stopping clears every playhead bar");
        }
        /* Follow across the half boundary: only plain numbers are reported (no option, no text), so MPC moves the
           cells and pictures without rebuilding the page */
        {
            char k[64];
            while (next_change (e, h, k, sizeof k)) {}
            e->set_param (h, "half", "0");
            e->set_param (h, "follow", "1");
            pp = 0;
            run (e, h, 1.3, true, 120, &pp, &fin, &pk);   /* into the second half: step 21 of 32 */
            std::string bad;
            int n = 0;
            while (next_change (e, h, k, sizeof k)) {
                ++n;
                const std::string s (k);
                const bool num = s[0] == 'c' || ! s.compare (0, 2, "m_") || ! s.compare (0, 3, "sn_") || s == "phpos" || s == "stepno"
                                 || s == "half_a" || s == "half_b";
                if (! num) bad += s + " ";
            }
            printf ("     follow over 1.3 bars: %d reports%s%s\n", n, bad.empty() ? "" : ", unexpected: ", bad.c_str());
            check (n > 0 && bad.empty(), "a Follow flip reports only plain numbers");
            check (get (e, h, "half_b") == "1" && get (e, h, "half_a") == "0", "the 17-32 button lit after the flip");
            e->set_param (h, "half_a", "1");
            check (get (e, h, "half") == "1-16" && get (e, h, "follow") == "0", "tapping 1-16 while playing shows it and stops Follow");
            e->set_param (h, "half_a", "0");
            check (get (e, h, "half_a") == "1", "tapping the lit half keeps it lit");
            e->set_param (h, "length", "20");
            e->set_param (h, "half_b", "1");
            check (atoi (get (e, h, "sn_4").c_str()) % 33 == 20 && atoi (get (e, h, "sn_5").c_str()) % 33 == 0,
                   "step numbers blank past the loop length");
            run (e, h, 0.5, false, 120, &pp, &fin, &pk);
        }
        /* the lane view and the knob names follow the selected lane and theme */
        e->set_param (h, "sel_4", "1");
        check (get (e, h, "lanetheme") == "4D", "lane view: Crush, Dark");
        check (get (e, h, "kn4_2") == "DOWNSAMPLE" && get (e, h, "kn6_1") == " ", "Crush's knob names on the 4-knob row only");
        e->set_param (h, "theme", "1");
        check (get (e, h, "lanetheme") == "4S", "lane view: Crush, Silver");
        e->set_param (h, "sel_3", "1");
        check (get (e, h, "kn6_3") == "PITCH", "Stutter's pitch ramp is named PITCH");
        e->destroy (h);
    }

    /* COPY / PASTE / CLEAR while playing with Follow on: Follow stops, so the half acted on stays on screen */
    {
        void *h = e->create (NULL);
        double pk = 0, pp = 0;
        e->set_param (h, "follow", "1");
        run (e, h, 0.3, true, 120, &pp, &fin, &pk);
        e->set_param (h, "copy", "1");
        check (get (e, h, "follow") == "0", "COPY while following stops Follow");
        e->set_param (h, "follow", "1");
        e->set_param (h, "clear", "1");
        check (get (e, h, "follow") == "0", "CLEAR while following stops Follow");
        e->destroy (h);
    }

    /* the BPM display follows the host tempo, whole numbers without a decimal */
    {
        void *h = e->create (NULL);
        e->song_pos (h, 0.0, 120.0, 0, 128);
        check (get (e, h, "bpm") == "120", "BPM shows 120");
        e->song_pos (h, 0.0, 93.5, 0, 128);
        check (get (e, h, "bpm") == "93.5", "BPM shows 93.5");
        e->song_pos (h, -1.0, 0.0, 0, 128);
        check (get (e, h, "bpm") == "93.5", "BPM keeps the last tempo when the host gives none");
        e->destroy (h);
    }

    /* RANDOM: 3-5 lanes, a new pattern each press, nothing past the loop, effect settings untouched */
    {
        void *h = e->create (NULL);
        e->set_param (h, "follow", "0");
        e->set_param (h, "f6_0", "0.3");
        const std::string fx = get (e, h, "f6_0"), lvl = get (e, h, "level");
        auto grid = [&] () { std::string g; for (int hf = 0; hf < 2; ++hf) { e->set_param (h, "half", hf ? "1" : "0");
            for (int l = 0; l < 8; ++l) for (int s = 1; s <= 16; ++s) g += get (e, h, ("c" + std::to_string (l) + "_" + std::to_string (s)).c_str()); } return g; };
        bool lanesOk = true, differs = false;
        std::string last;
        for (int t = 0; t < 40; ++t) {
            e->set_param (h, "random", "1");
            e->set_param (h, "random", "0");
            const std::string g = grid();
            int used = 0;
            for (int l = 0; l < 8; ++l) { bool any = false; for (int k = 0; k < 2; ++k) for (int s = 0; s < 16; ++s) any |= g[(k * 8 + l) * 16 + s] == '1'; used += any; }
            if (used < 3 || used > 5) lanesOk = false;
            if (! last.empty() && g != last) differs = true;
            last = g;
        }
        check (lanesOk, "RANDOM fills 3 to 5 lanes");
        check (differs, "RANDOM gives a new pattern each press");
        check (get (e, h, "f6_0") == fx && get (e, h, "level") == lvl, "RANDOM leaves the effect settings alone");
        e->set_param (h, "length", "12");
        bool inside = true;
        for (int t = 0; t < 20; ++t) {
            e->set_param (h, "random", "1");
            e->set_param (h, "random", "0");
            const std::string g = grid();
            for (int k = 0; k < 2; ++k) for (int l = 0; l < 8; ++l) for (int s = 0; s < 16; ++s)
                if (g[(k * 8 + l) * 16 + s] == '1' && k * 16 + s >= 12) inside = false;
        }
        check (inside, "RANDOM writes nothing past the loop length");
        e->destroy (h);
    }

    printf (fails ? "FAILED (%d)\n" : "ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
