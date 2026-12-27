#pragma once
#include "Matcher.h"

namespace mc
{
constexpr int kDynBands = 3;

struct DynBand
{
    double freq = 1000, rangeDb = 0, sens = 0.5, q = 2.0;     // rangeDb < 0 cuts when the band sticks out
};

/** Everything the audio path needs. The defaults are completely neutral. */
struct Settings
{
    Correction match;
    double tone = 0, loudness = 0;           // 1 = 100 % of the match, 0 = off or bypassed
    bool clean = false;
    std::array<DynBand, kDynBands> band {};
    bool clarity = true;
    double width = 1.0;                      // side gain
    double glue = 0, punch = 0;              // 0..1
    double frameCrestDb = 12.0;              // peak-over-RMS of the reference, the target of GLUE

    bool hasClarity() const
    {
        if (! clarity) return false;
        for (const auto& b : band) if (std::abs (b.rangeDb) > 0.05) return true;
        return false;
    }
    bool engaged() const
    {
        return tone > 0 || loudness > 0 || clean || hasClarity() || std::abs (width - 1.0) > 0.001 || glue > 0 || punch > 0;
    }
};

/** Level over the whole spectrum at which a band starts to count as sticking out. */
inline double thresholdFor (double sens) { return -6.0 - 24.0 * sens; }

/** Real-time processing chain. No allocation after prepare(), no locks. */
class Chain
{
public:
    void prepare (double newSr)
    {
        sr = newSr;
        lookahead = std::max (1, int (std::lround (sr * 0.003)));
        delay[0].assign (size_t (lookahead), 0.0);
        delay[1].assign (size_t (lookahead), 0.0);
        reset();
        set (s);
    }

    int latency() const { return lookahead; }
    double gainReductionDb() const { return reduction; }
    double bandGainDb (int i) const { return bandGain[i]; }

    void reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            for (auto& f : eq[c]) f.reset();
            for (auto& f : hp[c]) f.reset();
            for (auto& f : dyn[c]) f.reset();
            dcX[c] = dcY[c] = 0;
            std::fill (delay[c].begin(), delay[c].end(), 0.0);
        }
        for (auto& f : detect) f.reset();
        for (auto& e : bandEnv) e = 0;
        for (auto& g : bandGain) g = 0;
        wideEnv = 0;
        env = fast = slow = rms = heard = inMs = outMs = held = reduction = 0;
        autoGain = 1; limit = 1; delayPos = 0; holdCount = 0; tick = 0;
    }

    void set (const Settings& next)
    {
        s = next;
        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < kEqCount; ++i)
                eq[c][i].peak (sr, eqFreq (i), kEqQ, std::max (-30.0, std::min (30.0, s.match.eqDb[size_t (i)] * s.tone)));
            hp[c][0].highPass (sr, 20, 0.54119610); hp[c][1].highPass (sr, 20, 1.30656296);
        }
        for (int i = 0; i < kDynBands; ++i)
        {
            const auto& b = s.band[size_t (i)];
            // band-pass for the detector (unity gain at the centre)
            const double w = 2 * kPi * Biquad::clampF (b.freq, sr) / sr, al = std::sin (w) / (2 * b.q);
            detect[i].set (al, 0, -al, 1 + al, -2 * std::cos (w), 1 - al);
            for (int c = 0; c < 2; ++c) dyn[c][i].peak (sr, b.freq, b.q, bandGain[i]);
        }
    }

    /** Output is delayed by latency() samples whether or not anything is switched on. */
    void process (float* left, float* right, int n)
    {
        const bool active = s.engaged();
        if (! active) reduction = 0;
        const double limRel = coeff (0.080), ceiling = dbToAmp (-1.0);

        for (int i = 0; i < n; ++i)
        {
            double x[2] = { left[i], right[i] };
            if (active) shape (x);

            const double out[2] = { delay[0][size_t (delayPos)], delay[1][size_t (delayPos)] };
            delay[0][size_t (delayPos)] = x[0];
            delay[1][size_t (delayPos)] = x[1];
            delayPos = (delayPos + 1) % lookahead;

            double g = 1.0;
            if (active)
            {
                const double peak = std::max (std::abs (x[0]), std::abs (x[1]));
                if (peak >= held || holdCount <= 0) { held = peak; holdCount = lookahead; }
                else --holdCount;
                const double need = held > ceiling ? ceiling / held : 1.0;
                limit = need + (need < limit ? std::exp (-4.0 / lookahead) : limRel) * (limit - need);
                g = limit;
            }
            for (int c = 0; c < 2; ++c)
            {
                double y = out[c] * g;
                if (active) y = std::max (-ceiling, std::min (ceiling, y));
                (c == 0 ? left : right)[i] = float (y);
            }
        }
    }

private:
    double coeff (double seconds) const { return std::exp (-1.0 / (seconds * sr)); }

    void shape (double* x)
    {
        const double in = x[0] * x[0] + x[1] * x[1];
        const double dcR = 1.0 - 2 * kPi * 5.0 / sr;
        for (int c = 0; c < 2; ++c)
        {
            if (s.clean)
            {
                const double y = x[c] - dcX[c] + dcR * dcY[c];
                dcX[c] = x[c]; dcY[c] = y;
                x[c] = hp[c][1].process (hp[c][0].process (y));
            }
            if (s.tone > 0)
                for (auto& f : eq[c]) x[c] = f.process (x[c]);
        }

        if (s.hasClarity()) dynamicEq (x);

        const double m = 0.5 * (x[0] + x[1]), side = 0.5 * (x[0] - x[1]) * s.width;
        x[0] = m + side; x[1] = m - side;

        if (s.glue > 0 || s.punch > 0) dynamics (x);
        else reduction = 0;

        // keep the level of the input, so that only the change in sound is heard
        const double out = x[0] * x[0] + x[1] * x[1];
        if (in > 1.0e-7)
        {
            const double level = coeff (1.0);
            inMs = in + level * (inMs - in);
            outMs = out + level * (outMs - out);
            if (outMs > 1.0e-12) autoGain = std::max (0.2, std::min (5.0, std::sqrt (inMs / outMs)));
        }
        const double g = autoGain * dbToAmp (s.match.loudnessDb * s.loudness);
        x[0] *= g; x[1] *= g;
    }

    void dynamicEq (double* x)
    {
        const double att = coeff (0.008), rel = coeff (0.120);
        const double mono = 0.5 * (x[0] + x[1]), power = mono * mono;
        wideEnv = power + (power > wideEnv ? att : rel) * (wideEnv - power);
        const bool update = ++tick >= 32;
        if (update) tick = 0;

        for (int i = 0; i < kDynBands; ++i)
        {
            const double d = detect[i].process (mono), p = d * d;
            bandEnv[i] = p + (p > bandEnv[i] ? att : rel) * (bandEnv[i] - p);
            const auto& b = s.band[size_t (i)];
            if (update)
            {
                const double over = wideEnv > 1.0e-9 ? powerToDb (bandEnv[i]) - powerToDb (wideEnv) - thresholdFor (b.sens) : 0.0;
                const double amount = std::max (0.0, std::min (1.0, over / 6.0));
                bandGain[i] = b.rangeDb * amount;
                for (int c = 0; c < 2; ++c) dyn[c][i].peak (sr, b.freq, b.q, bandGain[i]);
            }
            for (int c = 0; c < 2; ++c) x[c] = dyn[c][i].process (x[c]);
        }
    }

    void dynamics (double* x)
    {
        const double power = 0.5 * (x[0] * x[0] + x[1] * x[1]);
        if (power > 1.0e-7)
        {
            heard = std::min (heard + 1.0, sr * 1.5);
            rms += (power - rms) / heard;
        }

        // GLUE: hold the peaks inside a frame that tightens towards the reference
        double down = 0;
        double peak = std::max (std::abs (x[0]), std::abs (x[1]));
        env = peak > env ? peak : peak + coeff (0.100) * (env - peak);
        if (s.glue > 0 && heard > sr * 0.2)
        {
            const double frame = std::max (4.0, s.frameCrestDb - 3.0);
            const double allowed = 18.0 + (frame - 18.0) * s.glue;
            down = std::max (0.0, ampToDb (env) - powerToDb (rms) - allowed) * (0.5 + 0.45 * s.glue);
            const double g = dbToAmp (-down);
            x[0] *= g; x[1] *= g;
            peak *= g;
        }
        reduction = down;

        // PUNCH: give the attack of each hit back
        fast = peak + (peak > fast ? 0.0 : coeff (0.020)) * (fast - peak);
        slow = peak + (peak > slow ? coeff (0.030) : coeff (0.200)) * (slow - peak);
        if (s.punch > 0 && slow > 1.0e-6)
        {
            const double up = std::max (0.0, std::min (12.0, s.punch * (ampToDb (fast) - ampToDb (slow) - 3.0)));
            const double g = dbToAmp (up);
            x[0] *= g; x[1] *= g;
        }
    }

    double sr = 48000, env = 0, fast = 0, slow = 0, rms = 0, heard = 0, inMs = 0, outMs = 0,
           autoGain = 1, limit = 1, held = 0, reduction = 0, wideEnv = 0;
    double bandEnv[kDynBands] {}, bandGain[kDynBands] {};
    int lookahead = 144, delayPos = 0, holdCount = 0, tick = 0;
    Settings s;
    Biquad eq[2][kEqCount], hp[2][2], detect[kDynBands], dyn[2][kDynBands];
    double dcX[2] {}, dcY[2] {};
    std::vector<double> delay[2];
};

/** Closed loop: run the match on a recording of the mix, measure the result and correct the
    remaining error. Not real-time safe. */
inline Correction calibrate (const std::vector<float>& left, const std::vector<float>& right, double sr,
                             const AnalysisResult& ref, int passes = 10)
{
    const auto measure = [sr] (const std::vector<float>& l, const std::vector<float>& r, size_t from)
    {
        Analyzer a;
        a.prepare (sr);
        a.process (l.data() + from, r.data() + from, int (l.size() - from));
        return a.result();
    };
    const auto clampd = [] (double v, double lo, double hi) { return std::max (lo, std::min (hi, v)); };

    const auto mix = measure (left, right, 0);
    auto c = computeCorrection (mix, ref);
    if (! mix.valid || ! ref.valid) return c;

    // the beginning is played once more up front so the automatic level has settled
    const size_t warmUp = std::min (left.size(), size_t (sr * 3));
    auto best = c;
    double bestError = 1.0e9;
    for (int pass = 0; pass < passes; ++pass)
    {
        std::vector<float> l (left.begin(), left.begin() + long (warmUp)), r (right.begin(), right.begin() + long (warmUp));
        l.insert (l.end(), left.begin(), left.end());
        r.insert (r.end(), right.begin(), right.end());

        Chain chain;
        chain.prepare (sr);
        Settings s;
        s.match = c; s.tone = 1; s.loudness = 1;
        chain.set (s);
        chain.process (l.data(), r.data(), int (l.size()));
        const auto out = measure (l, r, warmUp + size_t (chain.latency()));
        if (! out.valid) break;

        const auto eqError = eqDifference (out, ref);
        const double loudError = ref.lufs - out.lufs;
        double error = std::abs (loudError);
        for (double e : eqError) error += std::abs (e) / kEqCount;
        if (error < bestError) { bestError = error; best = c; }

        for (size_t i = 0; i < c.eqDb.size(); ++i)
            c.eqDb[i] = clampd (c.eqDb[i] + 0.45 * eqError[i], -kMaxEqDb, kMaxEqDb);
        c.loudnessDb = clampd (c.loudnessDb + 0.8 * loudError, -24.0, 30.0);
    }
    return best;
}
}
