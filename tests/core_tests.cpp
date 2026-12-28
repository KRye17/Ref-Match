#include "../Source/core/Chain.h"
#include "../Source/core/Scope.h"
#include "../Source/core/Monitor.h"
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

    const auto run = [&] (const Sig& in, const Settings& set)
    {
        auto out = in;
        Chain c; c.prepare (sr);
        c.set (set);
        c.process (out.l.data(), out.r.data(), int (out.l.size()));
        out.l.erase (out.l.begin(), out.l.begin() + c.latency());
        out.r.erase (out.r.begin(), out.r.begin() + c.latency());
        return out;
    };
    const auto from = [] (Sig x, size_t n) { x.l.erase (x.l.begin(), x.l.begin() + long (n)); x.r.erase (x.r.begin(), x.r.begin() + long (n)); return x; };
    const auto settled = [&] (const Sig& x) { return analyse (sr, from (x, size_t (sr * 3))); };

    // matching tone and loudness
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

    const auto neutral = run (mixSig, Settings());
    check ("neutral chain only delays", std::equal (neutral.l.begin(), neutral.l.end(), mixSig.l.begin()), 1, 0);

    Settings m;
    m.match = calibrate (mixSig.l, mixSig.r, sr, ref);
    m.tone = 1;
    const auto after = settled (run (mixSig, m));
    for (size_t b = 0; b < kBands; ++b)
    {
        char label[64];
        std::snprintf (label, sizeof label, "match: band %zu within 2 dB", b);
        check (label, relativeBands (after)[b], relativeBands (ref)[b], 2.0);
    }
    check ("match leaves loudness alone", after.lufs, mix.lufs, 1.0);
    check ("match leaves width alone", after.sideMidDb[1], mix.sideMidDb[1], 1.0);

    // learning from excerpts of a long song: same song, same result, close to the full one
    const auto longMix = song (sr, 130, 7, 0.2, 0.8, 0.4);
    const auto wholeMix = analyse (sr, longMix);
    const auto excerptMatch = [&] (int chunk)
    {
        Excerpts e; e.prepare (sr);
        for (size_t pos = 0; pos < longMix.l.size(); pos += size_t (chunk))
            e.add (longMix.l.data() + pos, longMix.r.data() + pos, int (std::min (size_t (chunk), longMix.l.size() - pos)));
        std::vector<float> l, r;
        e.copy (l, r);
        check ("excerpts stay under 50 s", double (l.size()) <= sr * 50, 1, 0);
        return calibrate (l, r, sr, ref, &wholeMix);
    };
    const auto one = excerptMatch (512), two = excerptMatch (1999);
    double apart = 0;
    for (int i = 0; i < kEqCount; ++i) apart = std::max (apart, std::abs (one.eqDb[size_t (i)] - two.eqDb[size_t (i)]));
    check ("same song gives the same match", apart, 0.0, 1.0e-9);

    // width
    Settings w; w.width = 0;
    check ("width 0 % is mono", settled (run (mixSig, w)).correlation, 1.0, 0.001);
    w.width = 1.5;
    check ("width 150 % adds about 3.5 dB of side", settled (run (mixSig, w)).sideMidDb[1] - mix.sideMidDb[1], 3.5, 0.7);
    auto bassSide = sine (sr, 50, 0.2, 6);
    const auto other = sine (sr, 50, 0.2, 6, 0.7);
    bassSide.r = other.r;
    check ("widening leaves 50 Hz alone", analyse (sr, run (bassSide, w)).sideMidDb[0], analyse (sr, bassSide).sideMidDb[0], 0.5);
    Settings mb; mb.monoBass = true;
    check ("mono bass folds 50 Hz", analyse (sr, from (run (bassSide, mb), size_t (sr))).sideMidDb[0] < -30.0, 1, 0);
    const auto wide = song (sr, 12, 9, 0.6, 0.3, 0.8);
    w.width = 2;
    check ("phase guard holds correlation", settled (run (wide, w)).correlation >= 0.25, 1, 0);
    check ("phase guard never narrows", settled (run (wide, w)).correlation <= settled (wide).correlation + 0.02, 1, 0);

    // glue and punch
    const auto base = settled (mixSig).crestDb;
    Settings d; d.glue = 1;
    Chain meter; meter.prepare (sr); meter.set (d);
    double most = 0;
    for (size_t pos = 0; pos + 64 <= mixSig.l.size(); pos += 64)
    {
        auto l = mixSig.l, r = mixSig.r;
        meter.process (l.data() + pos, r.data() + pos, 64);
        most = std::max (most, meter.gainReductionDb());
    }
    std::printf ("      glue 100 %%: max reduction %.2f dB, crest %.2f -> %.2f\n", most, base, settled (run (mixSig, d)).crestDb);
    check ("GLUE works", most >= 1.5, 1, 0);
    check ("GLUE never exceeds 6 dB", most <= 6.001, 1, 0);
    Settings pu; pu.punch = 1;
    const double punched = settled (run (mixSig, pu)).crestDb;
    std::printf ("      punch 100 %%: crest %.2f -> %.2f\n", base, punched);
    check ("PUNCH raises the hits", punched > base + 0.5, 1, 0);
    check ("PUNCH stays within 6 dB", punched <= base + 6.0, 1, 0);

    // nothing may clip, however hard it is driven
    auto hot = song (sr, 8, 11, 0.4, 1.0, 0.6);
    float peak = 0;
    for (size_t i = 0; i < hot.l.size(); ++i) peak = std::max ({ peak, std::abs (hot.l[i]), std::abs (hot.r[i]) });
    for (size_t i = 0; i < hot.l.size(); ++i) { hot.l[i] *= 0.95f / peak; hot.r[i] *= 0.95f / peak; }
    for (double amount : { 0.25, 0.5, 1.0 })
    {
        Settings h; h.glue = amount; h.punch = amount; h.width = 1 + amount; h.outputDb = 12 * amount;
        const auto out = run (hot, h);
        check ("true peak stays at the ceiling", analyse (sr, out).truePeakDb <= kCeilingDb + 0.1, 1, 0);
        int flat = 0;
        for (size_t i = 2; i < out.l.size(); ++i) flat += out.l[i] == out.l[i - 1] && out.l[i] == out.l[i - 2] && std::abs (out.l[i]) > 0.5f;
        check ("no flat-topped samples", flat, 0, 0);
    }
    auto edge = sine (sr, 12000, 1.0, 3, kPi / 4);
    Settings og; og.outputDb = 0.1;
    check ("inter-sample peaks are limited", analyse (sr, run (edge, og)).truePeakDb <= kCeilingDb + 0.15, 1, 0);

    // dynamic EQ: cuts a ringing tone, leaves it when it is not sticking out
    auto ringing = noise (sr, 6, 5, 0.3);
    for (size_t i = 0; i < ringing.l.size(); ++i)
    { const float v = float (0.1 * std::sin (2 * kPi * 3000 * double (i) / sr)); ringing.l[i] += v; ringing.r[i] += v; }
    const auto level = [&] (const Sig& x, double f)
    {
        const auto a = settled (x);
        return powerToDb (bandPower (a.spectrum, sr, f / 1.05, f * 1.05)) - powerToDb (bandPower (a.spectrum, sr, 20, 20000));
    };
    Settings q;
    q.band[0] = { 3000, -12, 0.7, 4 };
    check ("dynamic EQ cuts the ringing", level (ringing, 3000) - level (run (ringing, q), 3000) > 5.0, 1, 0);
    const auto plain = noise (sr, 6, 5, 0.3);
    q.band[0] = { 3000, -12, 0.0, 4 };
    check ("dynamic EQ leaves quiet bands", level (run (plain, q), 3000), level (plain, 3000), 0.5);

    const auto trouble = findTrouble (analyse (sr, ringing).spectrum, sr);
    check ("auto-detect finds 3 kHz", trouble[2].freq, 3000, 100);
    check ("angle: mono is the middle", angleBin (0.5, 0.5), 30, 0);
    check ("angle: left is left of middle", angleBin (0.5, 0.0), 15, 0);
    check ("angle: right is right of middle", angleBin (0.0, 0.5), 45, 0);
    // listening to one band
    const auto soloLevel = [&] (double f, int band)
    {
        auto s = sine (sr, f, 0.5, 2);
        Monitor mon; mon.prepare (sr);
        mon.process (s.l.data(), s.r.data(), int (s.l.size()), band);
        return analyse (sr, from (s, size_t (sr))).rmsDb + 9.03;
    };
    check ("solo low keeps 60 Hz", soloLevel (60, 0), 0.0, 0.3);
    check ("solo low removes 3 kHz", soloLevel (3000, 0) < -30, 1, 0);
    check ("solo mid keeps 1 kHz", soloLevel (1000, 1), 0.0, 0.5);
    check ("solo high keeps 10 kHz", soloLevel (10000, 2), 0.0, 0.5);
    check ("solo high removes 200 Hz", soloLevel (200, 2) < -40, 1, 0);
    check ("no solo is untouched", soloLevel (777, -1), 0.0, 0.01);
    std::printf ("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
