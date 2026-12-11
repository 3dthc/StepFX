// StepFX preset report: every preset over 4 bars of a drum-like loop at 120 BPM. Prints the output level against the
// dry input (RMS, dB), the peak and the share of hard-clipped samples, and fails a preset that clips more than 0.1% of
// samples or jumps more than 6 dB louder than the dry loop. Build and run: tests/run_preset_report.sh
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>

extern "C" {
#include "engine.h"
}

static float drum (long long n)
{
    const int beat = 22050, step = beat / 4;          /* 120 BPM: a beat is 22050 samples */
    const long long b = n % (beat * 4), s = n % step;
    float v = 0;
    if (b % beat < 4000) v += 0.55f * expf (-(float) (b % beat) / 900.0f) * sinf ((float) (b % beat) * 0.012f);   /* kick */
    if ((b / beat) % 2 == 1 && b % beat < 3000) v += 0.30f * expf (-(float) (b % beat) / 700.0f) * ((rand() & 1023) / 512.0f - 1.0f);   /* snare */
    if (s < 600) v += 0.10f * expf (-(float) s / 150.0f) * ((rand() & 1023) / 512.0f - 1.0f);   /* hats */
    v += 0.12f * sinf ((float) n * 0.0124f);   /* a bass tone */
    return v;
}

int main()
{
    const mpc_engine_t *e = mpc_engine();
    int fails = 0;
    char name[64];
    for (int p = 0; p < 32; ++p) {
        void *h = e->create (NULL);
        e->set_param (h, "preset", std::to_string (p).c_str());
        e->get_param (h, "preset", name, sizeof name);
        const int F = 128;
        int16_t a[2 * F], o[2 * F];
        double ppq = 0, si = 0, so = 0;
        long long clipped = 0, total = 0, n = 0;
        int peak = 0;
        srand (1);
        for (int k = 0; k < (int) (4 * 4 * 0.5 * 44100 / F); ++k) {
            for (int i = 0; i < F; ++i, ++n) {
                const float v = drum (n);
                a[2 * i] = a[2 * i + 1] = (int16_t) (v * 32767);
            }
            e->song_pos (h, ppq, 120, 1, F);
            e->process (h, a, o, F);
            for (int i = 0; i < 2 * F; ++i) {
                si += (double) a[i] * a[i];
                so += (double) o[i] * o[i];
                if (abs (o[i]) >= 32767) ++clipped;
                if (abs (o[i]) > peak) peak = abs (o[i]);
                ++total;
            }
            ppq += F * 120 / 60.0 / 44100.0;
        }
        const double gain = 10 * log10 ((so + 1) / (si + 1)), clip = 100.0 * clipped / total;
        const bool bad = clip > 0.1 || gain > 6.0;
        printf ("%2d %-16s level %+5.1f dB  peak %5.1f%%  clipped %5.2f%%%s\n", p, name, gain, 100.0 * peak / 32768, clip, bad ? "  <-- FIX" : "");
        fails += bad;
        e->destroy (h);
    }
    printf (fails ? "preset report: %d to fix\n" : "preset report: all fine\n", fails);
    return fails ? 1 : 0;
}
