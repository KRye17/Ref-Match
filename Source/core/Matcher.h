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

constexpr int kEqCount = 19;                       // half-octave bells, 31.5 Hz to 16 kHz
inline double eqFreq (int i) { return 31.5 * std::pow (2.0, i / 2.0); }
constexpr double kEqQ = 2.1, kMaxEqDb = 18.0, kMaxSideDb = 18.0, kMaxAmount = 2.0;

inline void setSide (Biquad& f, double sr, int b, double db)
{
    if (b == 1) f.peak (sr, 1000, 0.4, db);
    else        f.shelf (sr, b == 0 ? kStereoLow : kStereoHigh, db, b == 2);
}

/** Full-strength correction: what every knob at 100 % applies. */
struct Correction
{
    std::array<double, kEqCount> eqDb {};
    std::array<Resonance, 3> res {};           // excessDb holds the cut (<= 0)
    double dynDb = 0;                          // > 0 squashes peaks, < 0 sharpens transients
    double crestDb = 0;                        // crest factor of the mix, places the compressor threshold
    std::array<double, 3> sideDb {};
    double widen = 0;                          // 0..1 synthetic width, for nearly mono material
    double monoBass = 0;                       // 0 or 1
    double loudnessDb = 0;
};

struct Amounts { double tone = 1, dynamics = 1, stereo = 1, clarity = 1, loudness = 1; bool clean = true; };

/** The broad tilt of the EQ curve belongs to the Tonal knob, the fine detail to the Clarity knob. */
inline std::array<double, kEqCount> broadCurve (const std::array<double, kEqCount>& eq)
{
    std::array<double, kEqCount> out {};
    for (int i = 0; i < kEqCount; ++i)
    {
        double sum = 0, weight = 0;
        for (int j = std::max (0, i - 3); j <= std::min (kEqCount - 1, i + 3); ++j)
        {
            const double w = 4.0 - std::abs (i - j);
            sum += w * eq[size_t (j)]; weight += w;
        }
        out[size_t (i)] = sum / weight;
    }
    return out;
}

/** Level of each EQ region relative to the whole signal, optionally after a filter. */
template <typename Gain>
std::array<double, kEqCount> eqRegions (const AnalysisResult& a, Gain gain)
{
    std::array<double, kEqCount> out {};
    const double total = powerToDb (bandPower (a.spectrum, a.sampleRate, 20, 20000, gain));
    for (int i = 0; i < kEqCount; ++i)
        out[size_t (i)] = powerToDb (bandPower (a.spectrum, a.sampleRate, eqFreq (i) / 1.189, eqFreq (i) * 1.189, gain)) - total;
    return out;
}
inline std::array<double, kEqCount> eqRegions (const AnalysisResult& a)
{
    return eqRegions (a, [] (double) { return 1.0; });
}

/** Wanted level change per region. Regions that are empty in both songs are left alone. */
inline std::array<double, kEqCount> eqDifference (const AnalysisResult& have, const AnalysisResult& ref)
{
    const auto m = eqRegions (have), r = eqRegions (ref);
    std::array<double, kEqCount> out {};
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = m[i] < -55.0 && r[i] < -55.0 ? 0.0 : std::max (-24.0, std::min (24.0, r[i] - m[i]));
    return out;
}

/** First estimate from the measurements alone; calibrate() then refines it on real audio. */
inline Correction computeCorrection (const AnalysisResult& mix, const AnalysisResult& ref)
{
    Correction c;
    if (! mix.valid || ! ref.valid) return c;
    const auto clampd = [] (double v, double lo, double hi) { return std::max (lo, std::min (hi, v)); };
    const double sr = mix.sampleRate;

    // Tone: neighbouring bells overlap, so solve all gains together
    const auto want = eqDifference (mix, ref);
    const auto before = eqRegions (mix);
    for (int it = 0; it < 30; ++it)
    {
        std::array<Biquad, kEqCount> f;
        for (int i = 0; i < kEqCount; ++i) f[size_t (i)].peak (sr, eqFreq (i), kEqQ, c.eqDb[size_t (i)]);
        const auto now = eqRegions (mix, [&] (double hz) { double g = 1; for (const auto& q : f) g *= q.powerAt (sr, hz); return g; });
        for (size_t i = 0; i < want.size(); ++i)
            c.eqDb[i] = clampd (c.eqDb[i] + 0.35 * (want[i] - (now[i] - before[i])), -kMaxEqDb, kMaxEqDb);
    }

    for (size_t i = 0; i < mix.resonances.size() && i < c.res.size(); ++i)
    {
        bool shared = false;                   // a peak the reference also has is probably musical
        for (const auto& r : ref.resonances) shared = shared || std::abs (std::log2 (r.freq / mix.resonances[i].freq)) < 0.1;
        if (! shared) c.res[i] = { mix.resonances[i].freq, -clampd (mix.resonances[i].excessDb - 6.0, 0.0, 9.0) };
    }

    c.dynDb = clampd (mix.crestDb - ref.crestDb, -12.0, 12.0);
    c.crestDb = mix.crestDb;

    for (size_t b = 0; b < 3; ++b)
    {
        c.sideDb[b] = clampd (ref.sideMidDb[b] - mix.sideMidDb[b], -kMaxSideDb, kMaxSideDb);
        if (b > 0 && ref.sideMidDb[b] > -20.0 && mix.sideMidDb[b] < -25.0) c.widen = 1.0;
    }
    c.monoBass = mix.lowCorrelation < 0.8 && ref.lowCorrelation > 0.9 ? 1.0 : 0.0;
    c.loudnessDb = clampd (ref.lufs - mix.lufs, -24.0, 24.0);
    return c;
}

/** Real-time processing chain. No allocation after prepare(), no locks. */
class MatchProcessor
{
public:
    void prepare (double newSr)
    {
        sr = newSr;
        lookahead = std::max (1, int (std::lround (sr * 0.003)));
        delay[0].assign (size_t (lookahead), 0.0);
        delay[1].assign (size_t (lookahead), 0.0);
        allpass[0].assign (size_t (sr * 0.0071) + 1, 0.0);
        allpass[1].assign (size_t (sr * 0.0113) + 1, 0.0);
        reset();
        update (current, amounts, active);
    }

    int latency() const { return lookahead; }

    void reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            for (auto& f : eq[c]) f.reset();
            for (auto& f : res[c]) f.reset();
            for (auto& f : hp[c]) f.reset();
            dcX[c] = dcY[c] = 0;
            std::fill (delay[c].begin(), delay[c].end(), 0.0);
            std::fill (allpass[c].begin(), allpass[c].end(), 0.0);
        }
        for (auto& f : side) f.reset();
        monoHp.reset(); widenHp.reset();
        env = fast = slow = inMs = outMs = held = 0; autoGain = 1; limit = 1;
        delayPos = apPos[0] = apPos[1] = 0; holdCount = 0; rms = heard = 0;
    }

    void update (const Correction& c, const Amounts& a, bool enabled)
    {
        current = c; amounts = a; active = enabled;
        const auto broad = broadCurve (c.eqDb);
        for (int i = 0; i < kEqCount; ++i)
        {
            const double db = broad[size_t (i)] * a.tone + (c.eqDb[size_t (i)] - broad[size_t (i)]) * a.clarity;
            for (int ch = 0; ch < 2; ++ch)
                eq[ch][i].peak (sr, eqFreq (i), kEqQ, std::max (-30.0, std::min (30.0, db)));
        }
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int i = 0; i < 3; ++i)
                res[ch][i].peak (sr, c.res[size_t (i)].freq > 0 ? c.res[size_t (i)].freq : 1000.0, 6.0,
                                 c.res[size_t (i)].excessDb * a.clarity);
            hp[ch][0].highPass (sr, 20, 0.54119610); hp[ch][1].highPass (sr, 20, 1.30656296);
        }
        for (int b = 0; b < 3; ++b) setSide (side[b], sr, b, c.sideDb[size_t (b)] * a.stereo);
        monoHp.highPass (sr, 120);
        widenHp.highPass (sr, 250);
    }

    /** Output is delayed by latency() samples whether or not the correction is active. */
    void process (float* left, float* right, int n)
    {
        const auto coeff = [this] (double seconds) { return std::exp (-1.0 / (seconds * sr)); };
        const double release = coeff (0.080), fastRel = coeff (0.020),
                     slowAtt = coeff (0.030), slowRel = coeff (0.200), level = coeff (1.0), limRel = coeff (0.080);
        const double ceiling = dbToAmp (-1.0), loud = dbToAmp (current.loudnessDb * amounts.loudness);
        const double dcR = 1.0 - 2 * kPi * 5.0 / sr;
        const double dyn = current.dynDb * amounts.dynamics;
        const double aboveRms = current.crestDb - dyn;        // allowed peak above the running RMS
        const double wide = current.widen * amounts.stereo * 0.7;

        for (int i = 0; i < n; ++i)
        {
            double x[2] = { left[i], right[i] };
            if (active) shape (x, release, fastRel, slowAtt, slowRel, level, dcR, dyn, aboveRms, wide, loud);

            const double out[2] = { delay[0][size_t (delayPos)], delay[1][size_t (delayPos)] };
            delay[0][size_t (delayPos)] = x[0];
            delay[1][size_t (delayPos)] = x[1];
            delayPos = (delayPos + 1) % lookahead;

            double g = 1.0;
            if (active)
            {
                // look-ahead limiter: react to the sample that will leave in lookahead samples
                const double peak = std::max (std::abs (x[0]), std::abs (x[1]));
                if (peak >= held || holdCount <= 0) { held = peak; holdCount = lookahead; }
                else --holdCount;
                const double need = held > ceiling ? ceiling / held : 1.0;
                const double rate = need < limit ? std::exp (-4.0 / lookahead) : limRel;
                limit = need + rate * (limit - need);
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
    void shape (double* x, double release, double fastRel, double slowAtt, double slowRel,
                double level, double dcR, double dyn, double aboveRms, double wide, double loud)
    {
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
            for (auto& f : res[c]) x[c] = f.process (x[c]);
        }

        double m = 0.5 * (x[0] + x[1]), s = 0.5 * (x[0] - x[1]);
        double d = widenHp.process (m);
        for (int k = 0; k < 2; ++k)
        {
            auto& buf = allpass[k];
            const double delayed = buf[size_t (apPos[k])], v = d + 0.6 * delayed;
            buf[size_t (apPos[k])] = v;
            apPos[k] = (apPos[k] + 1) % int (buf.size());
            d = delayed - 0.6 * v;
        }
        s += wide * d;
        for (auto& f : side) s = f.process (s);
        const double mono = std::min (1.0, current.monoBass * amounts.stereo);
        s += mono * (monoHp.process (s) - s);
        x[0] = m + s; x[1] = m - s;

        const double peak = std::max (std::abs (x[0]), std::abs (x[1]));
        env  = peak > env ? peak : peak + release * (env - peak);    // instant attack catches drum hits
        fast = peak + (peak > fast ? 0.0 : fastRel) * (fast - peak);
        slow = peak + (peak > slow ? slowAtt : slowRel) * (slow - peak);
        const double power = 0.5 * (x[0] * x[0] + x[1] * x[1]);
        if (power > 1.0e-7)                        // running average, quick to settle at the start
        {
            heard = std::min (heard + 1.0, sr * 1.5);
            rms += (power - rms) / heard;
        }
        double gainDb = 0;
        if (dyn > 0 && heard > sr * 0.2)
            gainDb = -std::max (0.0, ampToDb (env) - powerToDb (rms) - aboveRms) * 0.95;
        else if (dyn < 0 && slow > 1.0e-6)
            gainDb = std::max (-12.0, std::min (12.0, -dyn / 6.0 * (ampToDb (fast) - ampToDb (slow) - 3.0)));
        const double g = dbToAmp (gainDb);
        x[0] *= g; x[1] *= g;

        // bring the level back to that of the input, then apply the loudness match on top
        const double out = x[0] * x[0] + x[1] * x[1];
        if (in > 1.0e-7)
        {
            inMs = in + level * (inMs - in);
            outMs = out + level * (outMs - out);
            if (outMs > 1.0e-12) autoGain = std::max (0.2, std::min (5.0, std::sqrt (inMs / outMs)));
        }
        x[0] *= autoGain * loud;
        x[1] *= autoGain * loud;
    }

    double sr = 48000, rms = 0, heard = 0, env = 0, fast = 0, slow = 0, inMs = 0, outMs = 0, autoGain = 1, limit = 1, held = 0;
    int lookahead = 144, delayPos = 0, holdCount = 0, apPos[2] {};
    bool active = false;
    Correction current;
    Amounts amounts;
    Biquad eq[2][kEqCount], res[2][3], hp[2][2], side[3], monoHp, widenHp;
    double dcX[2] {}, dcY[2] {};
    std::vector<double> delay[2], allpass[2];
};

/** Closed loop: run the chain on a recording of the mix, measure the result and correct the
    remaining error, so that 100 % lands as close to the reference as the chain can get.
    Not real-time safe. */
inline Correction calibrate (const std::vector<float>& left, const std::vector<float>& right, double sr,
                             const AnalysisResult& ref, bool clean, int passes = 10)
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

        MatchProcessor p;
        p.prepare (sr);
        Amounts a;
        a.clean = clean;
        p.update (c, a, true);
        p.process (l.data(), r.data(), int (l.size()));
        const auto out = measure (l, r, warmUp + size_t (p.latency()));
        if (! out.valid) break;

        const auto eqError = eqDifference (out, ref);
        const double loudError = ref.lufs - out.lufs, crestError = out.crestDb - ref.crestDb;
        double error = 0;
        for (double e : eqError) error += std::abs (e) / kEqCount;
        error += std::abs (loudError) + 0.5 * std::abs (crestError);
        for (size_t b = 0; b < 3; ++b) error += std::abs (ref.sideMidDb[b] - out.sideMidDb[b]) / 6.0;
        if (error < bestError) { bestError = error; best = c; }

        for (size_t i = 0; i < c.eqDb.size(); ++i)
            c.eqDb[i] = clampd (c.eqDb[i] + 0.45 * eqError[i], -kMaxEqDb, kMaxEqDb);
        for (size_t b = 0; b < 3; ++b)
            c.sideDb[b] = clampd (c.sideDb[b] + 0.7 * (ref.sideMidDb[b] - out.sideMidDb[b]), -kMaxSideDb, kMaxSideDb);
        c.dynDb = clampd (c.dynDb + 0.7 * crestError, -18.0, 18.0);
        c.loudnessDb = clampd (c.loudnessDb + 0.8 * loudError, -24.0, 30.0);
    }
    return best;
}
}
