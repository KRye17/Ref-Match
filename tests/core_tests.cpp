#include "../Source/core/Score.h"
#include <cstdio>
#include <algorithm>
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
// drum hits over sustained noise, so that there are transients to work with
static Sig song (double sr, double secs, unsigned seed, double width, double hits, double bed)
{
    auto s = noise (sr, secs, seed, width);
    std::mt19937 rng (seed + 100);
    std::normal_distribution<double> d (0, 1);
    for (size_t i = 0; i < s.l.size(); ++i)
    {
        const double t = std::fmod (double (i) / sr, 0.5);
        const double hit = hits * std::exp (-t / 0.02) * 0.12 * d (rng);
        s.l[i] = float (bed * s.l[i] + hit);
        s.r[i] = float (bed * s.r[i] + hit);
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

    // matching: a dull, boomy, narrow, quiet and over-dynamic mix against a brighter reference
    const auto refSig = song (sr, 12, 1, 0.5, 0.35, 0.6);
    auto mixSig = song (sr, 12, 2, 0.15, 1.0, 0.25);
    Biquad dull[2], boom[2], mud[2];
    for (int c = 0; c < 2; ++c) { dull[c].shelf (sr, 4000, -8, true); boom[c].peak (sr, 90, 0.8, 7); mud[c].peak (sr, 350, 2.0, 6); }
    for (size_t i = 0; i < mixSig.l.size(); ++i)
    {
        mixSig.l[i] = float (mud[0].process (boom[0].process (dull[0].process (mixSig.l[i]))));
        mixSig.r[i] = float (mud[1].process (boom[1].process (dull[1].process (mixSig.r[i]))));
    }
    const auto ref = analyse (sr, refSig), mix = analyse (sr, mixSig);
    const auto corr = calibrate (mixSig.l, mixSig.r, sr, ref, true);

    const auto run = [&] (Amounts a, bool on)
    {
        auto out = mixSig;
        MatchProcessor p; p.prepare (sr);
        p.update (corr, a, on);
        p.process (out.l.data(), out.r.data(), int (out.l.size()));
        out.l.erase (out.l.begin(), out.l.begin() + p.latency());
        out.r.erase (out.r.begin(), out.r.begin() + p.latency());
        return out;
    };
    const auto off = run (Amounts(), false);
    check ("inactive chain only delays", std::equal (off.l.begin(), off.l.end(), mixSig.l.begin()), 1, 0);

    const auto full = run (Amounts(), true);
    // measured once the automatic level has settled, as when a loop keeps playing
    auto settled = full;
    settled.l.erase (settled.l.begin(), settled.l.begin() + long (sr * 3));
    settled.r.erase (settled.r.begin(), settled.r.begin() + long (sr * 3));
    const auto after = analyse (sr, settled);
    for (size_t b = 0; b < kBands; ++b)
    {
        char label[64];
        std::printf ("      band %zu before %6.2f dB\n", b, relativeBands (mix)[b] - relativeBands (ref)[b]);
        std::snprintf (label, sizeof label, "100%%: band %zu within 2 dB", b);
        check (label, relativeBands (after)[b], relativeBands (ref)[b], 2.0);
    }
    std::printf ("      before: LUFS %.1f crest %.1f width %.1f %.1f %.1f\n", mix.lufs, mix.crestDb, mix.sideMidDb[0], mix.sideMidDb[1], mix.sideMidDb[2]);
    check ("100%: loudness within 2 LU", after.lufs, ref.lufs, 2.0);
    check ("100%: crest within 2 dB", after.crestDb, ref.crestDb, 2.0);
    check ("100%: mid width within 2 dB", after.sideMidDb[1], ref.sideMidDb[1], 2.0);
    check ("100%: high width within 2 dB", after.sideMidDb[2], ref.sideMidDb[2], 2.0);
    check ("peak under ceiling", after.peakDb <= -0.99, 1, 0);

    // every knob must change the sound, and keep changing it past 100 %
    const auto change = [&] (double Amounts::* knob, double value)
    {
        Amounts a; a.*knob = value;
        const auto other = run (a, true);
        double diff = 0, total = 0;
        for (size_t i = size_t (sr); i < full.l.size(); ++i)
        {
            diff += std::pow (other.l[i] - full.l[i], 2) + std::pow (other.r[i] - full.r[i], 2);
            total += std::pow (full.l[i], 2) + std::pow (full.r[i], 2);
        }
        return 10 * std::log10 (diff / total + 1e-20);
    };
    const std::pair<const char*, double Amounts::*> knobs[] = { { "tone", &Amounts::tone }, { "dynamics", &Amounts::dynamics },
        { "stereo", &Amounts::stereo }, { "clarity", &Amounts::clarity }, { "loudness", &Amounts::loudness } };
    for (const auto& k : knobs)
    {
        std::printf ("      %-9s difference from 100%%: at 0%% %6.1f dB, at 200%% %6.1f dB, at 98%% %6.1f dB\n", k.first,
                     change (k.second, 0.0), change (k.second, 2.0), change (k.second, 0.98));
        check (k.first, change (k.second, 0.0) > -30 && change (k.second, 2.0) > -30, 1, 0);
    }
    check ("identical songs score 100 tonal", computeScores (ref, ref).tonal, 100, 0.001);
    check ("tonal score rises after match", computeScores (after, ref).tonal > computeScores (mix, ref).tonal, 1, 0);
    std::printf ("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
