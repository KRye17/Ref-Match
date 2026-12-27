#include "../Source/core/Score.h"
#include <cstdio>
#include <random>

using namespace mc;
static int failures = 0;
static void check (const char* name, double got, double want, double tol)
{
    const bool ok = std::abs (got - want) <= tol;
    if (! ok) ++failures;
    std::printf ("%s  %-34s got %8.3f want %8.3f\n", ok ? "PASS" : "FAIL", name, got, want);
}

struct Sig { std::vector<float> l, r; };
static Sig sine (double sr, double f, double amp, double secs, double phase = 0, double rSign = 1)
{
    Sig s;
    for (int i = 0; i < int (sr * secs); ++i)
    {
        const float v = float (amp * std::sin (2 * kPi * f * i / sr + phase));
        s.l.push_back (v); s.r.push_back (float (rSign * v));
    }
    return s;
}
static Sig noise (double sr, double secs, unsigned seed, double width)
{
    std::mt19937 rng (seed);
    std::normal_distribution<double> d (0, 0.08);
    Sig s; double a = 0, b = 0;
    for (int i = 0; i < int (sr * secs); ++i)
    {
        a = 0.9 * a + 0.45 * d (rng); b = 0.9 * b + 0.45 * d (rng);
        s.l.push_back (float (a + width * b)); s.r.push_back (float (a - width * b));
    }
    return s;
}
static AnalysisResult analyse (double sr, const Sig& s)
{
    Analyzer a; a.prepare (sr);
    a.process (s.l.data(), s.r.data(), int (s.l.size()));
    return a.result();
}

int main()
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
        check ("stereo -20 dBFS 997 Hz = -20 LUFS", analyse (sr, sine (sr, 997, 0.1, 5)).lufs, -20.0, 0.1);

    const double sr = 48000;
    auto tone = analyse (sr, sine (sr, 997, 0.5, 5));
    check ("sample peak", tone.peakDb, -6.02, 0.05);
    check ("sine crest factor", tone.crestDb, 3.01, 0.05);
    check ("identical channels correlation", tone.correlation, 1.0, 0.001);
    check ("band power of sine (500 Hz)", analyse (sr, sine (sr, 500, 0.5, 5)).bandDb[2], -9.03, 0.1);
    check ("inverted channels correlation", analyse (sr, sine (sr, 997, 0.5, 2, 0, -1)).correlation, -1.0, 0.001);
    check ("inter-sample true peak", analyse (sr, sine (sr, 12000, 1.0, 2, kPi / 4)).truePeakDb, 0.0, 0.2);

    auto withSilence = sine (sr, 997, 0.1, 5);
    withSilence.l.resize (size_t (sr * 15), 0.0f); withSilence.r.resize (size_t (sr * 15), 0.0f);
    check ("silence ignored (RMS)", analyse (sr, withSilence).rmsDb, -23.01, 0.2);

    auto dc = sine (sr, 997, 0.2, 3);
    for (auto& v : dc.l) v += 0.01f;
    check ("DC offset", analyse (sr, dc).dcOffset, 0.01, 0.0005);

    auto res = noise (sr, 8, 3, 0.2);
    for (size_t i = 0; i < res.l.size(); ++i)
    { const float v = float (0.08 * std::sin (2 * kPi * 3000 * double (i) / sr)); res.l[i] += v; res.r[i] += v; }
    const auto rr = analyse (sr, res);
    check ("resonance found", rr.resonances.empty() ? 0 : rr.resonances[0].freq, 3000, 10);

    // matching: a dull, narrow, muddy mix against the original material
    const auto refSig = noise (sr, 10, 1, 0.5);
    auto mixSig = noise (sr, 10, 2, 0.3);
    Biquad dull[2], boom[2];
    for (int c = 0; c < 2; ++c) { dull[c].shelf (sr, 5000, -4, true); boom[c].peak (sr, 120, 0.8, 4); }
    for (size_t i = 0; i < mixSig.l.size(); ++i)
    {
        mixSig.l[i] = float (boom[0].process (dull[0].process (mixSig.l[i])));
        mixSig.r[i] = float (boom[1].process (dull[1].process (mixSig.r[i])));
    }
    const auto ref = analyse (sr, refSig), mix = analyse (sr, mixSig);
    const auto corr = computeCorrection (mix, ref);

    auto silent = mixSig;
    MatchProcessor p; p.prepare (sr);
    p.update (corr, Amounts(), false);
    p.process (silent.l.data(), silent.r.data(), int (silent.l.size()));
    check ("inactive chain is bit exact", silent.l == mixSig.l && silent.r == mixSig.r, 1, 0);

    auto out = mixSig;
    p.update (corr, Amounts(), true);
    p.process (out.l.data(), out.r.data(), int (out.l.size()));
    const auto after = analyse (sr, out);
    double before = 0, later = 0;
    for (size_t b = 0; b < kBands; ++b)
    {
        std::printf ("      band %zu: diff before %6.2f after %6.2f\n", b, relativeBands (mix)[b] - relativeBands (ref)[b],
                     relativeBands (after)[b] - relativeBands (ref)[b]);
        before = std::max (before, std::abs (relativeBands (mix)[b] - relativeBands (ref)[b]));
        later = std::max (later, std::abs (relativeBands (after)[b] - relativeBands (ref)[b]));
    }
    check ("worst band error after match < 1.5 dB", later < 1.5 && later < before, 1, 0);
    check ("mid stereo width moves to ref", after.sideMidDb[1], ref.sideMidDb[1], 1.5);
    check ("loudness unchanged at loudness=0", after.lufs, mix.lufs, 1.0);
    check ("peak under ceiling", after.peakDb <= -1.19, 1, 0);
    check ("identical songs score 100 tonal", computeScores (ref, ref).tonal, 100, 0.001);
    check ("tonal score rises after match", computeScores (after, ref).tonal > computeScores (mix, ref).tonal, 1, 0);
    std::printf ("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
