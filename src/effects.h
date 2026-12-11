/* StepFX effects: plain C++ (no JUCE), stereo float, one sample at a time. Each lane's effect is gated by its
 * step blocks ("active") with a 3 ms ramp, and trigger() marks a block's first sample. */
#pragma once
#include <math.h>
#include <stdint.h>
#include <vector>

namespace stepfx
{
constexpr double SR = 44100.0;
constexpr int kDivs = 12;
static const char *const kDivNames[kDivs] = { "1/1", "1/2", "1/4", "1/8D", "1/8", "1/8T", "1/16D", "1/16", "1/16T", "1/32", "1/32T", "1/64" };
static const double kDivQ[kDivs] = { 4.0, 2.0, 1.0, 0.75, 0.5, 1.0 / 3.0, 0.375, 0.25, 1.0 / 6.0, 0.125, 1.0 / 12.0, 0.0625 };

template <typename T> static inline T clampv (T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline double divQ (float v) { return kDivQ[clampv ((int) lrintf (v), 0, kDivs - 1)]; }
/* 0..1000 knob -> 20 Hz .. 20 kHz, logarithmic */
static inline float knobHz (float v) { return 20.0f * powf (1000.0f, clampv (v, 0.0f, 1000.0f) / 1000.0f); }

struct Ctx { double spq = 22050.0, step = 5512.5; }; /* samples per quarter note, per step */

struct Ring
{
    /* a write index that wraps by compare: 64-bit '%' per sample is a library call on 32-bit ARM (Gen1) */
    std::vector<float> l, r;
    long long count = 0;    /* samples recorded so far: absolute positions for read() */
    int size = 4, w = 0;    /* w: next write slot = count mod size */
    void prepare (int sz) { size = sz < 4 ? 4 : sz; l.assign ((size_t) size, 0.0f); r.assign ((size_t) size, 0.0f); count = 0; w = 0; }
    void push (float a, float b) { l[(size_t) w] = a; r[(size_t) w] = b; if (++w == size) w = 0; ++count; }
    /* read at an absolute (fractional) position, clamped to what is recorded */
    void read (double pos, float &a, float &b) const
    {
        if (count == 0) { a = b = 0.0f; return; }
        const double newest = (double) (count - 1);
        double oldest = (double) (count - size + 2);
        if (oldest < 0) oldest = 0;
        if (oldest > newest) oldest = newest;
        pos = clampv (pos, oldest, newest);
        const double fl = floor (pos);
        const float f = (float) (pos - fl);
        const int back = (int) (newest - fl);            /* 0 = newest, < size - 1 */
        int a0 = w - 1 - back;
        if (a0 < 0) a0 += size;
        int a1 = back > 0 ? a0 + 1 : a0;
        if (a1 == size) a1 = 0;
        a = l[(size_t) a0] + (l[(size_t) a1] - l[(size_t) a0]) * f;
        b = r[(size_t) a0] + (r[(size_t) a1] - r[(size_t) a0]) * f;
    }
};

class Effect
{
public:
    virtual ~Effect() {}
    virtual void update (const float *p, const Ctx &c) = 0;
    virtual void trigger() { n = 0; }
    virtual void setMod (float) {}
    virtual void process (float &l, float &r, bool active) = 0;

protected:
    void tickEnv (bool active) { env = active ? (env + kEnv > 1.0f ? 1.0f : env + kEnv) : (env - kEnv < 0.0f ? 0.0f : env - kEnv); }
    static float window (double pos, double len, double fade)
    {
        if (fade < 1.0) return 1.0f;
        double g = pos / fade, h = (len - pos) / fade;
        g = g < h ? g : h;
        return (float) (g < 1.0 ? (g < 0 ? 0 : g) : 1.0);
    }
    static constexpr float kEnv = (float) (1.0 / (0.003 * SR));
    float env = 0.0f;
    long long n = 0; /* samples since trigger, counted while active */
};

class BufferEffect : public Effect
{
public:
    BufferEffect() { ring.prepare ((int) (SR * 8.0)); }
    void trigger() override { Effect::trigger(); trigAbs = ring.count; }

protected:
    Ring ring;
    long long trigAbs = 0;
};

/* LOOP / X-LOOP: repeat a slice; X-LOOP takes it from 'offset' steps earlier. */
class LoopFx : public BufferEffect
{
public:
    explicit LoopFx (bool fromPast) : cross (fromPast) {}
    void update (const float *p, const Ctx &c) override
    {
        int i = 0;
        offset = cross ? p[i++] * c.step : 0.0;
        len = clampv (divQ (p[i++]) * c.spq, 32.0, SR * 4.0);
        speed = pow (2.0, p[i++] / 12.0);
        fade = p[i++] * 0.001 * SR;
        if (fade > len * 0.5) fade = len * 0.5;
        mix = p[i] * 0.01f;
    }
    void process (float &l, float &r, bool active) override
    {
        ring.push (l, r);
        tickEnv (active);
        if (env > 0.0f) {
            const double nd = (double) n;
            const bool firstPass = ! cross && nd < len; /* still being recorded: play at normal speed */
            const double t = firstPass ? nd : (cross ? nd * speed : len + (nd - len) * speed);
            const double cyc = fmod (t, len);
            float a, b;
            ring.read ((double) trigAbs - offset + cyc, a, b);
            const float g = firstPass ? 1.0f : window (cyc, len, fade);
            const float amt = env * mix;
            l += (a * g - l) * amt;
            r += (b * g - r) * amt;
        }
        if (active) ++n;
    }

private:
    bool cross;
    double offset = 0, len = 1000, speed = 1, fade = 0;
    float mix = 1;
};

/* REVERSE: the audio just before the block, played backwards, looping over 'window'. */
class ReverseFx : public BufferEffect
{
public:
    void update (const float *p, const Ctx &c) override
    {
        win = clampv (divQ (p[0]) * c.spq, 32.0, SR * 4.0);
        speed = pow (2.0, p[1] / 12.0);
        fade = p[2] * 0.001 * SR;
        if (fade > win * 0.5) fade = win * 0.5;
        mix = p[3] * 0.01f;
    }
    void process (float &l, float &r, bool active) override
    {
        ring.push (l, r);
        tickEnv (active);
        if (env > 0.0f) {
            const double cyc = fmod ((double) n * speed, win);
            float a, b;
            ring.read ((double) trigAbs - 1.0 - cyc, a, b);
            const float g = window (cyc, win, fade), amt = env * mix;
            l += (a * g - l) * amt;
            r += (b * g - r) * amt;
        }
        if (active) ++n;
    }

private:
    double win = 1000, speed = 1, fade = 0;
    float mix = 1;
};

/* STUTTER: the block's first slice retriggered 'repeats' times, with a pitch ramp and decay. */
class StutterFx : public BufferEffect
{
public:
    void update (const float *p, const Ctx &c) override
    {
        len = clampv (divQ (p[0]) * c.spq, 32.0, SR * 2.0);
        repeats = (int) lrintf (p[1]);
        if (repeats < 1) repeats = 1;
        ramp = p[2];
        decay = p[3] * 0.01f;
        fade = p[4] * 0.001 * SR;
        if (fade > len * 0.5) fade = len * 0.5;
        mix = p[5] * 0.01f;
        lastI = -1;   /* ramp or decay may have changed */
    }
    void process (float &l, float &r, bool active) override
    {
        ring.push (l, r);
        const int idx = (int) ((double) n / len);
        tickEnv (active && idx < repeats);
        if (env > 0.0f) {
            const int i = idx < repeats ? idx : repeats - 1;
            const double ph = (double) n - i * len;
            if (i != lastI) {      /* once per repeat: pow() per sample is costly on Gen1 */
                lastI = i;
                const double frac = repeats > 1 ? (double) i / (repeats - 1) : 0.0;
                speed = i == 0 ? 1.0 : pow (2.0, ramp * frac / 12.0);
                dgain = (float) pow (1.0 - decay, frac);
            }
            const double cyc = fmod (ph > 0 ? ph * speed : 0.0, len);
            float a, b;
            ring.read ((double) trigAbs + cyc, a, b);
            float g = (i == 0 && cyc < fade) ? 1.0f : window (cyc, len, fade);
            g *= dgain;
            const float amt = env * mix;
            l += (a * g - l) * amt;
            r += (b * g - r) * amt;
        }
        if (active) ++n;
    }

private:
    double len = 1000, fade = 0, speed = 1;
    int repeats = 8, lastI = -1;
    float dgain = 1;
    float ramp = 0, decay = 0, mix = 1;
};

class CrushFx : public Effect
{
public:
    void update (const float *p, const Ctx &) override
    {
        levels = powf (2.0f, clampv (p[0], 1.0f, 16.0f) - 1.0f);
        down = (int) lrintf (p[1]);
        if (down < 1) down = 1;
        drive = powf (10.0f, p[2] / 20.0f);
        mix = p[3] * 0.01f;
    }
    void process (float &l, float &r, bool active) override
    {
        tickEnv (active);
        if (++counter >= down) {
            counter = 0;
            hl = quant (l * drive);
            hr = quant (r * drive);
        }
        if (env > 0.0f) {
            const float amt = env * mix;
            l += (hl - l) * amt;
            r += (hr - r) * amt;
        }
    }

private:
    float quant (float x) const { return roundf (clampv (x, -1.0f, 1.0f) * levels) / levels; }
    float levels = 32, drive = 1, mix = 1, hl = 0, hr = 0;
    int down = 1, counter = 0;
};

/* Topology-preserving state variable filter (Zavalishin), two channels. */
struct Svf
{
    float g = 0.1f, k = 1.4f, a1 = 0, a2 = 0, a3 = 0;
    float ic1[2] = { 0, 0 }, ic2[2] = { 0, 0 };
    void set (float hz, float q)
    {
        g = tanf ((float) M_PI * clampv (hz, 20.0f, (float) (SR * 0.45)) / (float) SR);
        k = 1.0f / q;
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    float tick (int ch, float x, int type)
    {
        const float v3 = x - ic2[ch];
        const float v1 = a1 * ic1[ch] + a2 * v3;
        const float v2 = ic2[ch] + a2 * ic1[ch] + a3 * v3;
        ic1[ch] = 2.0f * v1 - ic1[ch];
        ic2[ch] = 2.0f * v2 - ic2[ch];
        return type == 0 ? v2 : type == 1 ? x - k * v1 - v2 : v1;
    }
};

class FilterFx : public Effect
{
public:
    FilterFx() { svf.set (base, 1.0f); }
    void update (const float *p, const Ctx &) override
    {
        type = clampv ((int) lrintf (p[0]), 0, 2);
        base = knobHz (p[1]);
        q = 0.5f + p[2] * 0.01f * 9.5f;
        depth = p[3] * 0.01f;
        mix = p[4] * 0.01f;
        retarget();
    }
    void setMod (float m) override { if (m != mod) { mod = m; retarget(); } }
    void process (float &l, float &r, bool active) override
    {
        tickEnv (active);
        logHz += (target - logHz) * 0.002f;
        if (++tick >= 16) { tick = 0; svf.set (expf (logHz), q); }
        const float fl = svf.tick (0, l, type), fr = svf.tick (1, r, type);
        if (env > 0.0f) {
            const float amt = env * mix;
            l += (fl - l) * amt;
            r += (fr - r) * amt;
        }
    }

private:
    /* mod 0..1 (0.5 = none) moves the cutoff up to +-4 octaves at full depth */
    void retarget() { target = logf (clampv (base * powf (2.0f, (mod - 0.5f) * 8.0f * depth), 20.0f, (float) (SR * 0.45))); }
    Svf svf;
    int type = 0, tick = 0;
    float base = 800, q = 1, depth = 0.5f, mix = 1, mod = 0.5f, logHz = 6.7f, target = 6.7f;
};

class GateFx : public Effect
{
public:
    void update (const float *p, const Ctx &c) override
    {
        period = divQ (p[0]) * c.spq;
        if (period < 16) period = 16;
        duty = p[1] * 0.01;
        coef = p[2] < 0.05f ? 1.0f : (float) (1.0 - exp (-1.0 / (p[2] * 0.001 * SR)));
        depth = p[3] * 0.01f;
    }
    void trigger() override { Effect::trigger(); g = 1.0f; }
    void process (float &l, float &r, bool active) override
    {
        tickEnv (active);
        if (env > 0.0f) {
            const double ph = fmod ((double) n, period) / period;
            g += ((ph < duty ? 1.0f : 1.0f - depth) - g) * coef;
            const float gain = 1.0f + (g - 1.0f) * env;
            l *= gain;
            r *= gain;
        }
        if (active) ++n;
    }

private:
    double period = 1000, duty = 0.5;
    float coef = 1, depth = 1, g = 1;
};

/* DELAY: only the blocks feed it; the echoes ring out after a block ends. */
class DelayFx : public Effect
{
public:
    DelayFx() { size = (int) (SR * 5.0); bl.assign ((size_t) size, 0.0f); br.assign ((size_t) size, 0.0f); }
    void update (const float *p, const Ctx &c) override
    {
        target = clampv (divQ (p[0]) * c.spq, 16.0, (double) size - 4.0);
        if (cur < 0) cur = target;
        fb = p[1] * 0.01f;
        lp = (float) (1.0 - exp (-2.0 * M_PI * knobHz (p[2]) / SR));
        mix = p[3] * 0.01f;
    }
    void process (float &l, float &r, bool active) override
    {
        tickEnv (active);
        cur += (target - cur) * 0.0005;
        double rp = (double) w - cur;
        if (rp < 0) rp += size;
        const int i0 = (int) rp, i1 = i0 + 1 < size ? i0 + 1 : 0;
        const float f = (float) (rp - i0);
        const float dl = bl[(size_t) i0] + (bl[(size_t) i1] - bl[(size_t) i0]) * f;
        const float dr = br[(size_t) i0] + (br[(size_t) i1] - br[(size_t) i0]) * f;
        sl += (dl - sl) * lp;
        sr_ += (dr - sr_) * lp;
        bl[(size_t) w] = l * env + sl * fb;
        br[(size_t) w] = r * env + sr_ * fb;
        if (++w >= size) w = 0;
        l += dl * mix;
        r += dr * mix;
    }

private:
    std::vector<float> bl, br;
    int size = 4, w = 0;
    double cur = -1, target = 1000;
    float fb = 0, lp = 1, mix = 0.5f, sl = 0, sr_ = 0;
};
} // namespace stepfx
