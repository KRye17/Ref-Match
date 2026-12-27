#pragma once
#include "Analyzer.h"

namespace mc
{
/** Band level relative to total loudness, so comparisons ignore how loud each song is. */
inline std::array<double, kBands> relativeBands (const AnalysisResult& a)
{
    std::array<double, kBands> out {};
    double total = 0;
    for (double d : a.bandDb) total += std::pow (10.0, d / 10.0);
    for (size_t b = 0; b < out.size(); ++b) out[b] = a.bandDb[b] - powerToDb (total);
    return out;
}

struct EqBand { double freq, q; int type; };   // type: 0 peak, 1 low shelf, 2 high shelf
constexpr EqBand kEqBands[kBands] = { { 45, 0.0, 1 }, { 122, 0.8, 0 }, { 500, 0.8, 0 }, { 2450, 0.7, 0 }, { 7000, 0.0, 2 } };

inline void setEq (Biquad& f, double sr, int b, double db)
{
    if (kEqBands[b].type == 0) f.peak (sr, kEqBands[b].freq, kEqBands[b].q, db);
    else                       f.shelf (sr, kEqBands[b].freq, db, kEqBands[b].type == 2);
}

/** Full-strength correction (every knob at 100 %). */
inline void setSide (Biquad& f, double sr, int b, double db)
{
    if (b == 1) f.peak (sr, 1000, 0.4, db);
    else        f.shelf (sr, b == 0 ? kStereoLow : kStereoHigh, db, b == 2);
}

struct Correction
{
    std::array<double, kBands> eqDb {};
    double mudCutDb = 0;                       // <= 0, at 315 Hz
    std::array<Resonance, 3> res {};           // excessDb holds the cut (<= 0)
    double compThresholdDb = 0, compRatio = 1;
    std::array<double, 3> sideDb {};
    double monoBass = 0;                       // 0 or 1
    double loudnessDb = 0;
};

struct Amounts { double tone = 1, dynamics = 1, stereo = 1, clarity = 1, loudness = 0; bool clean = true; };

inline Correction computeCorrection (const AnalysisResult& mix, const AnalysisResult& ref)
{
    Correction c;
    if (! mix.valid || ! ref.valid) return c;
    const auto clampd = [] (double v, double lo, double hi) { return std::max (lo, std::min (hi, v)); };
    const double sr = mix.sampleRate;

    // Tone: the filters overlap, so solve the five gains iteratively on the measured spectrum
    const auto m = relativeBands (mix), t = relativeBands (ref);
    std::array<double, kBands> want {};
    for (size_t b = 0; b < want.size(); ++b)
        want[b] = t[b] < -50.0 && m[b] < -50.0 ? 0.0 : clampd (t[b] - m[b], -9.0, 9.0);

    for (int it = 0; it < 40; ++it)
    {
        Biquad f[kBands];
        for (int b = 0; b < kBands; ++b) setEq (f[b], sr, b, c.eqDb[size_t (b)]);
        const auto gain = [&] (double hz) { double g = 1; for (const auto& q : f) g *= q.powerAt (sr, hz); return g; };
        AnalysisResult after = mix;
        for (int b = 0; b < kBands; ++b)
            after.bandDb[size_t (b)] = powerToDb (bandPower (mix.spectrum, sr, kBandEdges[b], kBandEdges[b + 1], gain));
        const auto now = relativeBands (after);
        for (size_t b = 0; b < want.size(); ++b)
            c.eqDb[b] = clampd (c.eqDb[b] + 0.4 * (want[b] - (now[b] - m[b])), -6.0, 6.0);
    }

    // Clarity: only what tone matching will not already have fixed
    const double mudAfterEq = mix.mudDb + c.eqDb[2] * 0.5 - c.eqDb[3] * 0.8;
    c.mudCutDb = -clampd (mudAfterEq - ref.mudDb - 1.0, 0.0, 4.0);
    for (size_t i = 0; i < mix.resonances.size() && i < c.res.size(); ++i)
        c.res[i] = { mix.resonances[i].freq, -clampd ((mix.resonances[i].excessDb - 6.0) * 0.6, 0.0, 4.0) };

    // Dynamics: a compressor can lower crest factor but cannot restore lost peaks
    const double excess = clampd (mix.crestDb - ref.crestDb - 1.0, 0.0, 6.0);
    if (excess > 0)
    {
        c.compThresholdDb = mix.peakDb - 2.0 * excess - 2.0;
        c.compRatio = 4.0;
    }

    // Stereo: solve the three side filters together, like the tone filters
    std::array<double, 3> sideWant {};
    for (size_t b = 0; b < 3; ++b)
        sideWant[b] = mix.sideMidDb[b] < -40.0 ? 0.0 : clampd (ref.sideMidDb[b] - mix.sideMidDb[b], -6.0, 6.0);
    const double edges[4] = { 20, kStereoLow, kStereoHigh, 20000 };
    for (int it = 0; it < 30; ++it)
    {
        Biquad f[3];
        for (int b = 0; b < 3; ++b) setSide (f[b], sr, b, c.sideDb[size_t (b)]);
        for (size_t b = 0; b < 3; ++b)
        {
            const double base = bandPower (mix.spectrum, sr, edges[b], edges[b + 1]);
            const double boosted = bandPower (mix.spectrum, sr, edges[b], edges[b + 1],
                [&] (double hz) { return f[0].powerAt (sr, hz) * f[1].powerAt (sr, hz) * f[2].powerAt (sr, hz); });
            const double got = base > 1.0e-15 ? powerToDb (boosted) - powerToDb (base) : sideWant[b];
            c.sideDb[b] = clampd (c.sideDb[b] + 0.5 * (sideWant[b] - got), -9.0, 9.0);
        }
    }
    c.monoBass = mix.lowCorrelation < 0.8 ? 1.0 : 0.0;

    // Loudness: plain gain, never past -1 dBTP (no limiting while mixing)
    c.loudnessDb = clampd (ref.lufs - mix.lufs, -12.0, std::max (0.0, -1.0 - mix.truePeakDb));
    return c;
}

/** Real-time processing chain. No allocation, no locks. */
class MatchProcessor
{
public:
    void prepare (double newSr) { sr = newSr; reset(); update (current, amounts, active); }

    void reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            for (auto& f : eq[c]) f.reset();
            for (auto& f : res[c]) f.reset();
            for (auto& f : hp[c]) f.reset();
            mud[c].reset(); dcX[c] = dcY[c] = 0;
        }
        for (auto& f : side) f.reset();
        monoHp.reset();
        env = 0; inMs = outMs = 0; autoGain = 1; limit = 1;
    }

    void update (const Correction& c, const Amounts& a, bool enabled)
    {
        current = c; amounts = a; active = enabled;
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int b = 0; b < kBands; ++b) setEq (eq[ch][b], sr, b, c.eqDb[size_t (b)] * a.tone);
            mud[ch].peak (sr, 315, 1.0, c.mudCutDb * a.clarity);
            for (int i = 0; i < 3; ++i)
                res[ch][i].peak (sr, c.res[size_t (i)].freq > 0 ? c.res[size_t (i)].freq : 1000.0, 6.0,
                                 c.res[size_t (i)].excessDb * a.clarity);
            hp[ch][0].highPass (sr, 20, 0.54119610); hp[ch][1].highPass (sr, 20, 1.30656296);
        }
        for (int b = 0; b < 3; ++b) setSide (side[b], sr, b, c.sideDb[size_t (b)] * a.stereo);
        monoHp.highPass (sr, 120);
        ratio = 1.0 + (c.compRatio - 1.0) * a.dynamics;
    }

    void process (float* left, float* right, int n)
    {
        if (! active) return;
        const double attack = std::exp (-1.0 / (0.010 * sr)), release = std::exp (-1.0 / (0.120 * sr));
        const double slow = std::exp (-1.0 / (1.0 * sr)), limRel = std::exp (-1.0 / (0.100 * sr));
        const double ceiling = dbToAmp (-1.2), loud = dbToAmp (current.loudnessDb * amounts.loudness);
        const double dcR = 1.0 - 2 * kPi * 5.0 / sr;

        for (int i = 0; i < n; ++i)
        {
            double x[2] = { left[i], right[i] };
            const double in = x[0] * x[0] + x[1] * x[1];

            for (int c = 0; c < 2; ++c)
            {
                if (amounts.clean)
                {
                    const double y = x[c] - dcX[c] + dcR * dcY[c];
                    dcX[c] = x[c]; dcY[c] = y;
                    x[c] = hp[c][1].process (hp[c][0].process (y));
                }
                for (auto& f : eq[c]) x[c] = f.process (x[c]);
                x[c] = mud[c].process (x[c]);
                for (auto& f : res[c]) x[c] = f.process (x[c]);
            }

            double m = 0.5 * (x[0] + x[1]), s = 0.5 * (x[0] - x[1]);
            for (auto& f : side) s = f.process (s);
            const double mono = current.monoBass * amounts.stereo;
            s += mono * (monoHp.process (s) - s);
            x[0] = m + s; x[1] = m - s;

            const double level = std::max (std::abs (x[0]), std::abs (x[1]));
            env = level + (level > env ? attack : release) * (env - level);
            const double over = ampToDb (env) - current.compThresholdDb;
            if (over > 0 && ratio > 1.0001)
            {
                const double g = dbToAmp (-over * (1.0 - 1.0 / ratio));
                x[0] *= g; x[1] *= g;
            }

            // keep the processed level equal to the input so that Bypass is a fair comparison
            const double out = x[0] * x[0] + x[1] * x[1];
            if (in > 1.0e-7)
            {
                inMs = in + slow * (inMs - in);
                outMs = out + slow * (outMs - out);
                if (outMs > 1.0e-12) autoGain = std::max (0.35, std::min (2.8, std::sqrt (inMs / outMs)));
            }
            const double g = autoGain * loud;
            x[0] *= g; x[1] *= g;

            // safety ceiling
            const double pk = std::max (std::abs (x[0]), std::abs (x[1]));
            const double need = pk > ceiling ? ceiling / pk : 1.0;
            limit = need < limit ? need : need + limRel * (limit - need);
            left[i] = float (x[0] * limit);
            right[i] = float (x[1] * limit);
        }
    }

private:
    double sr = 48000, ratio = 1, env = 0, inMs = 0, outMs = 0, autoGain = 1, limit = 1;
    bool active = false;
    Correction current;
    Amounts amounts;
    Biquad eq[2][kBands], mud[2], res[2][3], hp[2][2], side[3], monoHp;
    double dcX[2] {}, dcY[2] {};
};
}
