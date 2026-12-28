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
constexpr double kEqQ = 2.1, kMaxEqDb = 18.0;

/** What MATCH produces: the Tonal and Loudness knobs at 100 %. */
struct Correction
{
    std::array<double, kEqCount> eqDb {};
    double loudnessDb = 0;
};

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

    // neighbouring bells overlap, so solve all gains together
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
    c.loudnessDb = clampd (ref.lufs - mix.lufs, -24.0, 24.0);
    return c;
}

/** How much of the match to apply, in percent. A small correction can be taken almost whole;
    the bigger it is, the more of the song's own sound is worth keeping. */
inline double suggestedAmount (const Correction& c)
{
    double sum = 0;
    for (double d : c.eqDb) sum += d * d;
    const double typical = std::sqrt (sum / kEqCount);
    return std::round (std::max (50.0, std::min (90.0, 90.0 - (typical - 2.0) * 8.0)));
}
}
