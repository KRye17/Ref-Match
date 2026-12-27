#pragma once
#include "Matcher.h"

namespace mc
{
/** Similarity to the reference per topic, 0-100. A guide, not an industry standard. */
struct Scores
{
    double tonal = 0, dynamics = 0, stereo = 0, clarity = 0, loudness = 0, clean = 0;
    int worstBand = 0;
    double worstBandDb = 0;
    // loudness is left out: a mix is normally quieter than a mastered reference
    double overall() const { return (tonal + dynamics + stereo + clarity + clean) / 5.0; }
};

inline Scores computeScores (const AnalysisResult& mix, const AnalysisResult& ref)
{
    Scores s;
    const auto pct = [] (double penalty) { return std::max (0.0, std::min (100.0, 100.0 - penalty)); };
    const auto m = relativeBands (mix), r = relativeBands (ref);
    double sum = 0;
    for (int b = 0; b < kBands; ++b)
    {
        // bands that are practically empty in both songs do not count
        const double d = std::max (m[size_t (b)], r[size_t (b)]) < -50.0 ? 0.0 : m[size_t (b)] - r[size_t (b)];
        sum += std::abs (d);
        if (std::abs (d) > std::abs (s.worstBandDb)) { s.worstBandDb = d; s.worstBand = b; }
    }
    s.tonal = pct (8.0 * sum / kBands);
    s.dynamics = pct (8.0 * std::abs (mix.crestDb - ref.crestDb) + 3.0 * std::abs (mix.lra - ref.lra));
    double width = 0;
    for (size_t b = 0; b < 3; ++b)
        if (std::max (mix.sideMidDb[b], ref.sideMidDb[b]) > -30.0)
            width += std::min (12.0, std::abs (mix.sideMidDb[b] - ref.sideMidDb[b]));
    s.stereo = pct (40.0 * std::abs (mix.correlation - ref.correlation) + 4.0 * width / 3.0);
    s.clarity = pct (8.0 * std::max (0.0, mix.mudDb - ref.mudDb) + 6.0 * std::max (0.0, mix.harshDb - ref.harshDb)
                     + 5.0 * double (mix.resonances.size()));
    s.loudness = pct (6.0 * std::abs (mix.lufs - ref.lufs));
    s.clean = pct (3.0 * std::max (0.0, mix.subRumbleDb + 40.0) + (mix.dcOffset > 0.001 ? 30.0 : 0.0));
    return s;
}
}
