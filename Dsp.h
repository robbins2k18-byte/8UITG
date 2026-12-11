// VocalForge DSP - plain C++17, no JUCE dependency (so it can be tested offline).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace vf
{
constexpr float kPi    = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

inline float clampf (float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float dbToGain (float db) { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g) { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }

// y = x + a * (y - x)  ->  a = exp(-1 / (T * sr))
inline float onePoleCoef (float seconds, double sr)
{
    return seconds <= 0.0f ? 0.0f : std::exp (-1.0f / (float) (seconds * sr));
}

//==============================================================================
struct Smooth
{
    float value = 0, target = 0, a = 0;
    void prepare (double sr, float ms) { a = onePoleCoef (ms * 0.001f, sr); }
    void setImmediate (float v) { value = target = v; }
    void set (float t) { target = t; }
    float next() { value = target + a * (value - target); return value; }
};

//==============================================================================
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    void reset() { z1 = z2 = 0; }

    inline float process (float x)
    {
        const double xd = x;
        const double y = b0 * xd + z1;
        z1 = b1 * xd - a1 * y + z2;
        z2 = b2 * xd - a2 * y;
        return (float) y;
    }

    void setRaw (double nb0, double nb1, double nb2, double a0, double na1, double na2)
    {
        b0 = nb0 / a0; b1 = nb1 / a0; b2 = nb2 / a0; a1 = na1 / a0; a2 = na2 / a0;
    }

    static double limitFreq (double sr, double f) { return std::min (std::max (f, 10.0), sr * 0.45); }

    void lowpass (double sr, double f, double q = 0.70710678)
    {
        f = limitFreq (sr, f);
        const double w = 2.0 * 3.14159265358979 * f / sr, c = std::cos (w), al = std::sin (w) / (2.0 * q);
        setRaw ((1 - c) * 0.5, 1 - c, (1 - c) * 0.5, 1 + al, -2 * c, 1 - al);
    }
    void highpass (double sr, double f, double q = 0.70710678)
    {
        f = limitFreq (sr, f);
        const double w = 2.0 * 3.14159265358979 * f / sr, c = std::cos (w), al = std::sin (w) / (2.0 * q);
        setRaw ((1 + c) * 0.5, -(1 + c), (1 + c) * 0.5, 1 + al, -2 * c, 1 - al);
    }
    void peak (double sr, double f, double q, double gainDb)
    {
        f = limitFreq (sr, f);
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * 3.14159265358979 * f / sr, c = std::cos (w), al = std::sin (w) / (2.0 * q);
        setRaw (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void highShelf (double sr, double f, double gainDb)
    {
        f = limitFreq (sr, f);
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * 3.14159265358979 * f / sr, c = std::cos (w), s = std::sin (w);
        const double al = s / std::sqrt (2.0);
        const double tsa = 2.0 * std::sqrt (A) * al;
        setRaw (A * ((A + 1) + (A - 1) * c + tsa),
                -2 * A * ((A - 1) + (A + 1) * c),
                A * ((A + 1) + (A - 1) * c - tsa),
                (A + 1) - (A - 1) * c + tsa,
                2 * ((A - 1) - (A + 1) * c),
                (A + 1) - (A - 1) * c - tsa);
    }
};

//==============================================================================
struct DelayLine
{
    std::vector<float> b;
    int mask = 0, w = 0;

    void prepare (int maxSamples)
    {
        int n = 1;
        while (n < maxSamples + 4) n <<= 1;
        b.assign ((size_t) n, 0.0f);
        mask = n - 1;
        w = 0;
    }
    void clear() { std::fill (b.begin(), b.end(), 0.0f); w = 0; }
    inline void push (float x) { b[(size_t) w] = x; w = (w + 1) & mask; }
    // lag 0 = most recently pushed sample
    inline float readInt (int k) const { return b[(size_t) ((w - 1 - k) & mask)]; }
    inline float read (float d) const
    {
        const int k = (int) d;
        const float f = d - (float) k;
        const float x0 = b[(size_t) ((w - 1 - k) & mask)];
        const float x1 = b[(size_t) ((w - 2 - k) & mask)];
        return x0 + f * (x1 - x0);
    }
};

//==============================================================================
// YIN pitch detector working on a decimated copy of the signal.
class PitchDetector
{
public:
    struct Result { bool voiced = false; float f0 = 0.0f; float conf = 0.0f; };

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        decim = std::max (1, (int) std::lround (sr / 22050.0));
        srD = sr / decim;
        tauMin = std::max (2, (int) std::floor (srD / 1000.0));
        tauMax = (int) std::ceil (srD / 70.0);
        W = (int) std::lround (0.032 * srD);
        N = W + tauMax + 4;
        hopD = std::max (16, (int) std::lround (0.006 * srD));
        const double fc = std::min (5000.0, 0.45 * srD);
        lp[0].lowpass (sr, fc);
        lp[1].lowpass (sr, fc);
        ring.assign ((size_t) N, 0.0f);
        lin.assign ((size_t) N, 0.0f);
        d.assign ((size_t) tauMax + 2, 0.0f);
        cmnd.assign ((size_t) tauMax + 2, 1.0f);
        reset();
    }

    void reset()
    {
        std::fill (ring.begin(), ring.end(), 0.0f);
        lp[0].reset(); lp[1].reset();
        wr = 0; decCount = 0; hopCount = 0; total = 0;
    }

    // returns true when a new estimate is available in 'out'
    bool push (float x, Result& out)
    {
        const float y = lp[1].process (lp[0].process (x));
        if (++decCount < decim) return false;
        decCount = 0;

        ring[(size_t) wr] = y;
        wr = (wr + 1) % N;
        if (total < N) { ++total; return false; }
        if (++hopCount < hopD) return false;
        hopCount = 0;

        analyse (out);
        return true;
    }

private:
    void analyse (Result& out)
    {
        for (int i = 0; i < N; ++i)
            lin[(size_t) i] = ring[(size_t) ((wr + i) % N)];

        // level gate
        double e = 0.0;
        for (int i = N - W; i < N; ++i) e += (double) lin[(size_t) i] * lin[(size_t) i];
        const float rms = (float) std::sqrt (e / W);
        out = Result{};
        if (rms < 0.0015f) return;

        const int off = N - W - tauMax;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            double s = 0.0;
            const float* a = &lin[(size_t) off];
            const float* b = &lin[(size_t) (off + tau)];
            for (int j = 0; j < W; ++j) { const float df = a[j] - b[j]; s += (double) df * df; }
            d[(size_t) tau] = (float) s;
        }

        double run = 0.0;
        cmnd[0] = 1.0f;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            run += d[(size_t) tau];
            cmnd[(size_t) tau] = run > 0.0 ? (float) (d[(size_t) tau] * tau / run) : 1.0f;
        }

        const float thr = 0.25f;
        int tau = -1;
        for (int t = tauMin; t <= tauMax; ++t)
        {
            if (cmnd[(size_t) t] < thr)
            {
                while (t + 1 <= tauMax && cmnd[(size_t) t + 1] < cmnd[(size_t) t]) ++t;
                tau = t;
                break;
            }
        }
        if (tau < 0) return;

        float tauF = (float) tau;
        if (tau > 1 && tau < tauMax)
        {
            const float s0 = cmnd[(size_t) tau - 1], s1 = cmnd[(size_t) tau], s2 = cmnd[(size_t) tau + 1];
            const float den = s0 - 2.0f * s1 + s2;
            if (std::fabs (den) > 1.0e-9f) tauF += clampf (0.5f * (s0 - s2) / den, -1.0f, 1.0f);
        }
        out.voiced = true;
        out.f0 = (float) (srD / tauF);
        out.conf = 1.0f - cmnd[(size_t) tau];
    }

    double sr = 44100, srD = 22050;
    int decim = 2, tauMin = 22, tauMax = 315, W = 706, N = 1025, hopD = 132;
    Biquad lp[2];
    std::vector<float> ring, lin, d, cmnd;
    int wr = 0, decCount = 0, hopCount = 0, total = 0;
};

//==============================================================================
// Two-head, pitch-synchronous delay-line pitch shifter (stereo, shared phase).
// The head delay is centre + (phase - 0.5) * L, so when idle (phase 0.5) the
// latency is a constant 'centre' samples whatever the grain length is.
class PitchShifter
{
public:
    static constexpr float kCentreSeconds = 0.015f;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        centre = (float) std::lround (kCentreSeconds * sr);   // integer so idle path is an exact delay
        Lmax = 2.0f * (centre - 4.0f);
        Lmin = (float) (0.004 * sr);
        size_t need = (size_t) (0.06 * sr) + 16, n = 1;
        while (n < need) n <<= 1;
        for (auto& v : buf) v.assign (n, 0.0f);
        mask = (int) n - 1;
        reset();
    }

    void reset()
    {
        for (auto& v : buf) std::fill (v.begin(), v.end(), 0.0f);
        wpos = 0; phase = 0.5; L = std::min (Lmax, (float) (0.018 * sr));
    }

    float centreDelay() const { return centre; }
    float maxHalfSep() const { return Lmax * 0.5f; }

    inline void process (float inL, float inR, float ratio, float halfSepTarget, bool idle,
                         float& outL, float& outR)
    {
        buf[0][(size_t) wpos] = inL;
        buf[1][(size_t) wpos] = inR;

        const float Lt = clampf (2.0f * halfSepTarget, Lmin, Lmax);
        L += clampf (Lt - L, -0.02f, 0.02f);

        double dph = (1.0 - (double) ratio) / (double) L;
        if (idle)
        {
            const double pull = 0.02 / (double) L;
            const double diff = 0.5 - phase;
            dph += diff > 0 ? std::min (diff, pull) : std::max (diff, -pull);
        }
        phase += dph;
        phase -= std::floor (phase);

        float yl = 0.0f, yr = 0.0f;
        for (int h = 0; h < 2; ++h)
        {
            double ph = phase + 0.5 * h;
            if (ph >= 1.0) ph -= 1.0;
            const float del = centre + (float) (ph - 0.5) * L;
            const float w = 0.5f - 0.5f * std::cos (kTwoPi * (float) ph);
            yl += w * readHermite (buf[0], del);
            yr += w * readHermite (buf[1], del);
        }
        outL = yl; outR = yr;
        wpos = (wpos + 1) & mask;
    }

private:
    inline float readHermite (const std::vector<float>& b, float delay) const
    {
        const int k = (int) delay;
        const float frac = delay - (float) k;
        const float t = 1.0f - frac;
        const float xm1 = b[(size_t) ((wpos - (k + 2)) & mask)];
        const float x0  = b[(size_t) ((wpos - (k + 1)) & mask)];
        const float x1  = b[(size_t) ((wpos - k) & mask)];
        const float x2  = b[(size_t) ((wpos - (k - 1)) & mask)];
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    double sr = 44100, phase = 0.5;
    float centre = 661, Lmax = 1300, Lmin = 176, L = 800;
    std::vector<float> buf[2];
    int mask = 0, wpos = 0;
};

//==============================================================================
class PitchCorrector
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        detector.prepare (sr);
        shifter.prepare (sr);
        reset();
        setParams (true, 0, 0, 25.0f, 1.0f, 0.3f);
    }

    void reset()
    {
        detector.reset(); shifter.reset();
        semi = 0; desired = 0; voiced = false; wasVoiced = false;
        histN = 0; streak = 0; unvoicedHops = 0; haveTarget = false; target = 60;
        period = 0; halfSep = (float) (0.009 * sr); mSlow = 0; mMed = 0;
    }

    int latencySamples() const { return (int) std::lround (shifter.centreDelay()); }

    void setParams (bool on_, int key_, int scale_, float speedMs, float amount_, float humanize_)
    {
        on = on_; key = key_; scale = scale_; amount = amount_; humanize = humanize_;
        const float tau = std::max (speedMs, 1.5f) * 0.001f;
        coefVoiced = 1.0f - std::exp (-1.0f / (tau * (float) sr));
        coefIdle   = 1.0f - std::exp (-1.0f / (0.03f * (float) sr));
        if (! on) { voiced = false; wasVoiced = false; desired = 0; }
    }

    void process (float& l, float& r)
    {
        if (on)
        {
            PitchDetector::Result res;
            if (detector.push (0.5f * (l + r), res)) update (res);
        }

        semi += (voiced ? coefVoiced : coefIdle) * (desired - semi);
        const float ratio = std::exp2 (semi * (1.0f / 12.0f));
        const bool idle = ! voiced && std::fabs (semi) < 0.05f;
        float ol, orr;
        shifter.process (l, r, ratio, halfSep, idle, ol, orr);
        l = ol; r = orr;
    }

private:
    static int scaleMask (int s)
    {
        switch (s)
        {
            case 1:  return (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11); // major
            case 2:  return (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10); // natural minor
            case 3:  return (1 << 0) | (1 << 2) | (1 << 4) | (1 << 7) | (1 << 9);                        // major pentatonic
            case 4:  return (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10);                       // minor pentatonic
            default: return 0xFFF;                                                                       // chromatic
        }
    }

    bool allowed (int note) const
    {
        const int pc = (((note - key) % 12) + 12) % 12;
        return (scaleMask (scale) >> pc) & 1;
    }

    void chooseTarget (float m)
    {
        int best = -1; float bestD = 1.0e9f;
        const int c = (int) std::lround (m);
        for (int n = c - 3; n <= c + 3; ++n)
        {
            if (! allowed (n)) continue;
            const float dd = std::fabs (m - (float) n);
            if (dd < bestD) { bestD = dd; best = n; }
        }
        if (best < 0) best = c;
        if (haveTarget && allowed (target) && best != target && std::fabs (m - (float) target) < bestD + 0.2f)
            best = target;
        target = best; haveTarget = true;
    }

    void update (const PitchDetector::Result& res)
    {
        if (res.voiced)
        {
            unvoicedHops = 0;
            const float m = 69.0f + 12.0f * std::log2 (res.f0 / 440.0f);

            if (! wasVoiced && streak == 0) histN = 0;
            hist[histPos] = m; histPos = (histPos + 1) % kMedian; histN = std::min (histN + 1, kMedian);
            float tmp[kMedian]; for (int i = 0; i < histN; ++i) tmp[i] = hist[i];
            std::sort (tmp, tmp + histN);
            mMed = tmp[histN / 2];

            const float p = (float) (sr / res.f0);
            period = (streak == 0 || period <= 0.0f) ? p : period + 0.3f * (p - period);
            const float half = std::max (1.0f, std::round ((float) (0.009 * sr) / period)) * period;
            halfSep = std::min (half, shifter.maxHalfSep());

            ++streak;
            if (streak < 2) return; // ignore the very first (often unreliable) estimate of a phrase

            if (! wasVoiced || std::fabs (mMed - mSlow) > 1.5f) mSlow = mMed;
            else mSlow += 0.08f * (mMed - mSlow);

            wasVoiced = true; voiced = true;
            chooseTarget (mSlow);
            const float ref = mMed + humanize * (mSlow - mMed);
            desired = clampf ((float) target - ref, -2.0f, 2.0f) * amount;
        }
        else
        {
            streak = 0;
            if (++unvoicedHops > 5)
            {
                voiced = false; wasVoiced = false; desired = 0; haveTarget = false; histN = 0;
            }
        }
    }

    double sr = 44100;
    PitchDetector detector;
    PitchShifter shifter;
    bool on = true; int key = 0, scale = 0;
    float amount = 1, humanize = 0.3f, coefVoiced = 0.01f, coefIdle = 0.001f;
    float semi = 0, desired = 0, halfSep = 400, period = 0, mSlow = 0, mMed = 0;
    bool voiced = false, wasVoiced = false, haveTarget = false;
    int target = 60, streak = 0, unvoicedHops = 0;
    static constexpr int kMedian = 3;
    float hist[kMedian] = { 0, 0, 0 };
    int histPos = 0, histN = 0;
};

//==============================================================================
struct Compressor
{
    void prepare (double sampleRate) { sr = sampleRate; grDb = 0; }
    void set (float thresh, float ratio_, float attackMs, float releaseMs, float makeupDb)
    {
        thr = thresh; ratio = std::max (1.0f, ratio_);
        atk = onePoleCoef (attackMs * 0.001f, sr);
        rel = onePoleCoef (releaseMs * 0.001f, sr);
        makeup = makeupDb;
    }
    inline void process (float& l, float& r)
    {
        const float lvl = std::max (std::fabs (l), std::fabs (r));
        const float lv = gainToDb (lvl);
        const float over = lv - thr;
        float outLv;
        if (2.0f * over < -knee) outLv = lv;
        else if (2.0f * std::fabs (over) <= knee)
        {
            const float x = over + knee * 0.5f;
            outLv = lv + (1.0f / ratio - 1.0f) * x * x / (2.0f * knee);
        }
        else outLv = thr + over / ratio;
        const float target = outLv - lv;
        const float a = target < grDb ? atk : rel;
        grDb = target + a * (grDb - target);
        const float g = dbToGain (grDb + makeup);
        l *= g; r *= g;
    }
    float getGainReductionDb() const { return grDb; }

    double sr = 44100;
    float thr = -18, ratio = 4, atk = 0, rel = 0, makeup = 0, grDb = 0;
    static constexpr float knee = 6.0f;
};

//==============================================================================
struct DeEsser
{
    // Sibilance is detected in a >5.5 kHz side-chain and reduced with a dynamic bell at 7 kHz.
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& f : hp) { f.highpass (sr, 5500.0); f.reset(); }
        for (auto& f : bell) f.reset();
        atk = onePoleCoef (0.0003f, sr);
        rel = onePoleCoef (0.03f, sr);
        smooth = onePoleCoef (0.002f, sr);
        env = 0; redSm = 0; lastRed = 0; cnt = 0;
        bell[0].peak (sr, 7000.0, 1.2, 0.0); bell[1] = bell[0];
    }
    void set (float threshDb, float maxReductionDb) { thr = threshDb; maxRed = maxReductionDb; }
    inline void process (float& l, float& r)
    {
        const float sl = hp[0].process (l), sr_ = hp[1].process (r);
        float target = 0.0f;
        if (maxRed > 0.01f)
        {
            const float a = std::max (std::fabs (sl), std::fabs (sr_));
            env = a + (a > env ? atk : rel) * (env - a);
            const float over = gainToDb (env) - thr;
            target = over > 0.0f ? std::min (over * 0.75f, maxRed) : 0.0f;
        }
        redSm = target + smooth * (redSm - target);
        if (++cnt >= 8)
        {
            cnt = 0;
            if (std::fabs (redSm - lastRed) > 0.02f)
            {
                lastRed = redSm;
                bell[0].peak (sr, 7000.0, 1.2, -(double) redSm);
                bell[1].b0 = bell[0].b0; bell[1].b1 = bell[0].b1; bell[1].b2 = bell[0].b2;
                bell[1].a1 = bell[0].a1; bell[1].a2 = bell[0].a2;
            }
        }
        l = bell[0].process (l); r = bell[1].process (r);
    }
    double sr = 44100;
    Biquad hp[2], bell[2];
    float atk = 0, rel = 0, smooth = 0, env = 0, redSm = 0, lastRed = 0, thr = -32, maxRed = 6;
    int cnt = 0;
};

//==============================================================================
struct Doubler
{
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        d1.prepare ((int) (0.06 * sr)); d2.prepare ((int) (0.06 * sr));
        ph1 = 0.0f; ph2 = 0.37f;
        inc1 = 0.31f / (float) sr; inc2 = 0.47f / (float) sr;
    }
    inline void process (float in, float depthMs, float& wl, float& wr)
    {
        d1.push (in); d2.push (in);
        const float depth = depthMs * 0.001f * (float) sr;
        ph1 += inc1; if (ph1 >= 1.0f) ph1 -= 1.0f;
        ph2 += inc2; if (ph2 >= 1.0f) ph2 -= 1.0f;
        wl = d1.read ((float) (0.014 * sr) + depth * std::sin (kTwoPi * ph1));
        wr = d2.read ((float) (0.023 * sr) + depth * std::sin (kTwoPi * ph2));
    }
    double sr = 44100;
    DelayLine d1, d2;
    float ph1 = 0, ph2 = 0, inc1 = 0, inc2 = 0;
};

//==============================================================================
struct PingPongDelay
{
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        maxDelay = (float) (3.2 * sr);
        dl.prepare ((int) maxDelay + 8); dr.prepare ((int) maxDelay + 8);
        slew = onePoleCoef (0.08f, sr);
        curDelay = (float) (0.25 * sr);
        lp[0].reset(); lp[1].reset();
    }
    void set (float delaySamples, float fb, float toneHz)
    {
        targetDelay = clampf (delaySamples, 32.0f, maxDelay);
        feedback = fb;
        lp[0].lowpass (sr, toneHz); lp[1].lowpass (sr, toneHz);
    }
    inline void process (float in, float& wl, float& wr)
    {
        curDelay = targetDelay + slew * (curDelay - targetDelay);
        const float yl = dl.read (curDelay);
        const float yr = dr.read (curDelay);
        dl.push (in + feedback * lp[0].process (yr));
        dr.push (feedback * lp[1].process (yl));
        wl = yl; wr = yr;
    }
    double sr = 44100;
    DelayLine dl, dr;
    Biquad lp[2];
    float maxDelay = 0, targetDelay = 0, curDelay = 0, feedback = 0.3f, slew = 0;
};

//==============================================================================
// 8-line feedback delay network with input diffusion, damping and light modulation.
class Reverb
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        const double scale = sr / 44100.0;
        static const int base[8] = { 1087, 1283, 1481, 1699, 1951, 2203, 2447, 2689 };
        static const int apBase[4] = { 142, 107, 379, 277 };
        for (int i = 0; i < 8; ++i)
        {
            len[i] = (int) std::lround (base[i] * scale);
            lines[i].prepare (len[i] + 64);
            ph[i] = (float) i / 8.0f;
            inc[i] = (0.17f + 0.043f * (float) i) / (float) sr;
            lpState[i] = 0.0f;
        }
        for (int i = 0; i < 4; ++i)
        {
            apLen[i] = (int) std::lround (apBase[i] * scale);
            ap[i].prepare (apLen[i] + 4);
        }
        modDepth = (float) (4.0 * scale);
        pre.prepare ((int) (0.25 * sr));
        hp.highpass (sr, 150.0);
        hp.reset();
        setParams (1.6f, 0.5f, 20.0f);
    }

    void setParams (float decaySec, float damp01, float preMs)
    {
        decaySec = clampf (decaySec, 0.2f, 12.0f);
        for (int i = 0; i < 8; ++i)
            g[i] = std::pow (10.0f, -3.0f * (float) len[i] / (decaySec * (float) sr));
        const float fc = 14000.0f * std::pow (1500.0f / 14000.0f, clampf (damp01, 0.0f, 1.0f));
        lpA = std::exp (-kTwoPi * fc / (float) sr);
        preSamples = clampf (preMs * 0.001f * (float) sr, 0.0f, (float) (0.2 * sr));
    }

    inline void process (float inL, float inR, float& outL, float& outR)
    {
        float x = hp.process (0.5f * (inL + inR));
        pre.push (x);
        x = preSamples >= 1.0f ? pre.read (preSamples) : x;
        for (int i = 0; i < 4; ++i)
        {
            const float z = ap[i].readInt (apLen[i] - 1);
            const float w = x + 0.6f * z;
            x = -0.6f * w + z;
            ap[i].push (w);
        }

        float s[8], t[8];
        for (int i = 0; i < 8; ++i)
        {
            ph[i] += inc[i]; if (ph[i] >= 1.0f) ph[i] -= 1.0f;
            s[i] = lines[i].read ((float) (len[i] - 1) + modDepth * std::sin (kTwoPi * ph[i]));
            lpState[i] = (1.0f - lpA) * (g[i] * s[i]) + lpA * lpState[i];
            t[i] = lpState[i];
        }
        // 8x8 Hadamard (orthonormal after scaling)
        for (int step = 1; step < 8; step <<= 1)
            for (int i = 0; i < 8; i += step * 2)
                for (int j = i; j < i + step; ++j)
                {
                    const float a = t[j], b = t[j + step];
                    t[j] = a + b; t[j + step] = a - b;
                }
        const float k = 0.35355339f;
        for (int i = 0; i < 8; ++i) lines[i].push (0.5f * x + k * t[i]);

        static const float cl[8] = { 1, -1, 1, -1, 1, -1, 1, -1 };
        static const float cr[8] = { 1, 1, -1, -1, 1, 1, -1, -1 };
        float ol = 0, orr = 0;
        for (int i = 0; i < 8; ++i) { ol += cl[i] * s[i]; orr += cr[i] * s[i]; }
        outL = ol * 0.5f; outR = orr * 0.5f;
    }

private:
    double sr = 44100;
    int len[8] {}, apLen[4] {};
    DelayLine lines[8], ap[4], pre;
    float g[8] {}, lpState[8] {}, ph[8] {}, inc[8] {};
    float lpA = 0.5f, preSamples = 0, modDepth = 4;
    Biquad hp;
};

//==============================================================================
struct Params
{
    bool tuneOn = true; int key = 0, scale = 0;
    float speedMs = 25, amount = 1.0f, humanize = 0.3f;
    float hpfHz = 80, deessThreshDb = -32, deessMaxRedDb = 6;
    float eqLowMidDb = -1.5f, eqPresenceDb = 2, eqAirDb = 3;
    float compThreshDb = -18, compRatio = 4, compAttackMs = 6, compReleaseMs = 120, compMakeupDb = 2;
    float satDriveDb = 6, satMix = 0.3f;
    float dblMix = 0.15f, dblDepthMs = 1.5f;
    float dlyMix = 0.12f, dlyBeats = 0.5f, dlyFeedback = 0.35f, dlyToneHz = 5000;
    float revMix = 0.15f, revDecay = 1.6f, revDamp = 0.5f, revPreMs = 20;
    float outGainDb = 0;
};

class VocalChain
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        pitch.prepare (sr);
        comp.prepare (sr);
        deess.prepare (sr);
        dbl.prepare (sr);
        echo.prepare (sr);
        reverb.prepare (sr);
        for (auto* s : { &sSatDrive, &sSatMix, &sDblMix, &sDlyMix, &sRevMix, &sOut })
            s->prepare (sr, 20.0f);
        reset();
        setParams (Params{});
        for (auto* s : { &sSatDrive, &sSatMix, &sDblMix, &sDlyMix, &sRevMix, &sOut })
            s->value = s->target;
    }

    void reset()
    {
        pitch.reset();
        for (int c = 0; c < 2; ++c)
        {
            hpf[c].reset(); lowMid[c].reset(); pres[c].reset(); air[c].reset();
        }
    }

    int latencySamples() const { return pitch.latencySamples(); }

    // jump smoothed values straight to their targets (call after prepare + setParams)
    void snap()
    {
        for (auto* s : { &sSatDrive, &sSatMix, &sDblMix, &sDlyMix, &sRevMix, &sOut })
            s->value = s->target;
    }

    void setParams (const Params& p)
    {
        P = p;
        pitch.setParams (p.tuneOn, p.key, p.scale, p.speedMs, p.amount, p.humanize);
        for (int c = 0; c < 2; ++c)
        {
            hpf[c].highpass (sr, p.hpfHz);
            lowMid[c].peak (sr, 300.0, 0.9, p.eqLowMidDb);
            pres[c].peak (sr, 3200.0, 0.8, p.eqPresenceDb);
            air[c].highShelf (sr, 10000.0, p.eqAirDb);
        }
        deess.set (p.deessThreshDb, p.deessMaxRedDb);
        comp.set (p.compThreshDb, p.compRatio, p.compAttackMs, p.compReleaseMs, p.compMakeupDb);
        sSatDrive.set (dbToGain (p.satDriveDb));
        sSatMix.set (p.satMix);
        sDblMix.set (p.dblMix);
        sDlyMix.set (p.dlyMix);
        sRevMix.set (p.revMix);
        sOut.set (dbToGain (p.outGainDb));
        reverb.setParams (p.revDecay, p.revDamp, p.revPreMs);
    }

    void process (float* l, float* r, int n, double bpm)
    {
        if (bpm < 20.0 || bpm > 400.0) bpm = 120.0;
        echo.set ((float) (60.0 / bpm * P.dlyBeats * sr), P.dlyFeedback, P.dlyToneHz);

        for (int i = 0; i < n; ++i)
        {
            float xl = l[i], xr = r[i];

            pitch.process (xl, xr);
            xl = hpf[0].process (xl); xr = hpf[1].process (xr);
            deess.process (xl, xr);
            xl = air[0].process (pres[0].process (lowMid[0].process (xl)));
            xr = air[1].process (pres[1].process (lowMid[1].process (xr)));
            comp.process (xl, xr);

            // saturation (parallel)
            const float drive = sSatDrive.next(), smix = sSatMix.next();
            const float comp_ = 1.0f / std::pow (drive, 0.8f);
            xl += smix * (std::tanh (xl * drive) * comp_ - xl);
            xr += smix * (std::tanh (xr * drive) * comp_ - xr);

            const float mono = 0.5f * (xl + xr);
            float dl, dr, el, er, rl, rr;
            dbl.process (mono, P.dblDepthMs, dl, dr);
            echo.process (mono, el, er);
            reverb.process (xl, xr, rl, rr);

            const float dm = sDblMix.next(), em = sDlyMix.next(), rm = sRevMix.next(), og = sOut.next();
            l[i] = (xl + dm * dl + em * el + rm * rl) * og;
            r[i] = (xr + dm * dr + em * er + rm * rr) * og;
        }
    }

private:
    double sr = 44100;
    Params P;
    PitchCorrector pitch;
    Biquad hpf[2], lowMid[2], pres[2], air[2];
    DeEsser deess;
    Compressor comp;
    Doubler dbl;
    PingPongDelay echo;
    Reverb reverb;
    Smooth sSatDrive, sSatMix, sDblMix, sDlyMix, sRevMix, sOut;
};

} // namespace vf
