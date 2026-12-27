#pragma once
#include "Dsp.h"
#include <array>

namespace mc
{
constexpr int kFftSize = 8192;
constexpr int kBands = 5;
constexpr double kBandEdges[kBands + 1] = { 20, 60, 250, 1000, 6000, 20000 };
constexpr double kStereoLow = 250.0, kStereoHigh = 4000.0;

struct Resonance { double freq = 0, excessDb = 0; };

struct AnalysisResult
{
    bool valid = false;
    double sampleRate = 48000, seconds = 0;
    double lufs = -100, shortTermMax = -100, lra = 0;
    double truePeakDb = -100, peakDb = -100, rmsDb = -100, crestDb = 0;
    double correlation = 1, lowCorrelation = 1;
    std::array<double, 3> sideMidDb {{ -60, -60, -60 }};
    std::array<double, kBands> bandDb {{ -100, -100, -100, -100, -100 }};
    double mudDb = 0, harshDb = 0, subRumbleDb = -100, dcOffset = 0;
    std::vector<Resonance> resonances;
    std::vector<double> spectrum;   // long-term power per FFT bin (mean of L and R)
};

/** Sum of spectrum power between two frequencies, optionally weighted by a gain function. */
template <typename Gain>
double bandPower (const std::vector<double>& spec, double sr, double lo, double hi, Gain gain)
{
    double sum = 0;
    for (size_t k = 1; k < spec.size(); ++k)
    {
        const double f = double (k) * sr / kFftSize;
        if (f >= lo && f < hi) sum += spec[k] * gain (f);
    }
    return sum;
}
inline double bandPower (const std::vector<double>& spec, double sr, double lo, double hi)
{
    return bandPower (spec, sr, lo, hi, [] (double) { return 1.0; });
}

/** Streaming analyser. Not real-time safe: run it on a background thread.
    Chunks of 100 ms that are effectively silent (transport stopped) are ignored. */
class Analyzer
{
public:
    void prepare (double newSampleRate)
    {
        sr = newSampleRate;
        hop100 = std::max (1, int (std::lround (sr * 0.1)));
        window.resize (kFftSize);
        double sumSq = 0;
        for (int i = 0; i < kFftSize; ++i)
        {
            window[size_t (i)] = 0.5 - 0.5 * std::cos (2 * kPi * i / kFftSize);
            sumSq += window[size_t (i)] * window[size_t (i)];
        }
        // one-sided scaling so that the sum of all bins equals the mean square
        specScale = 2.0 / (double (kFftSize) * sumSq);
        buildTruePeakFilter();
        reset();
    }

    void reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            kShelf[c] = makeKShelf(); kHigh[c] = makeKHigh();
            sub[c][0].lowPass (sr, 20, 0.54119610); sub[c][1].lowPass (sr, 20, 1.30656296);
            sub[c][0].reset(); sub[c][1].reset();
            lowMono[c].set (sr, 120, false);      lowMono[c].reset();
            xLow[c].set (sr, kStereoLow, false);  xLow[c].reset();
            xMidA[c].set (sr, kStereoLow, true);  xMidA[c].reset();
            xMidB[c].set (sr, kStereoHigh, false); xMidB[c].reset();
            xHigh[c].set (sr, kStereoHigh, true); xHigh[c].reset();
            tpHist[c].assign (kTpTaps, 0.0);
            ring[c].assign (kFftSize, 0.0);
        }
        tpPos = ringPos = 0; ringFilled = 0; sinceFft = 0; fftCount = 0;
        specSum.assign (kFftSize / 2 + 1, 0.0);
        chunk = Stats(); total = Stats(); chunkN = 0; kHistory.clear();
        truePeak = samplePeak = 0;
    }

    void process (const float* left, const float* right, int n)
    {
        for (int i = 0; i < n; ++i)
            push (clean (left[i]), clean (right[i]));
    }

    AnalysisResult result() const
    {
        AnalysisResult r;
        r.sampleRate = sr;
        if (total.n == 0) return r;
        const double N = double (total.n);
        r.valid = true;
        r.seconds = N / sr;
        r.truePeakDb = ampToDb (std::max (truePeak, samplePeak));
        r.peakDb = ampToDb (samplePeak);
        r.rmsDb = powerToDb ((total.ll + total.rr) / (2 * N));
        r.crestDb = r.peakDb - r.rmsDb;
        r.correlation = corr (total.lr, total.ll, total.rr);
        r.lowCorrelation = corr (total.lowLr, total.lowLl, total.lowRr);
        for (size_t b = 0; b < 3; ++b)
            r.sideMidDb[b] = std::max (-60.0, powerToDb (total.side[b]) - powerToDb (total.mid[b]));
        r.subRumbleDb = powerToDb (total.subSq / (2 * N));
        r.dcOffset = std::max (std::abs (total.sumL), std::abs (total.sumR)) / N;
        loudness (r);
        spectral (r);
        return r;
    }

private:
    struct Stats
    {
        long long n = 0;
        double ll = 0, rr = 0, lr = 0, sumL = 0, sumR = 0, k = 0, subSq = 0,
               lowLl = 0, lowRr = 0, lowLr = 0;
        double mid[3] {}, side[3] {};
        void add (const Stats& o)
        {
            n += o.n; ll += o.ll; rr += o.rr; lr += o.lr; sumL += o.sumL; sumR += o.sumR;
            k += o.k; subSq += o.subSq; lowLl += o.lowLl; lowRr += o.lowRr; lowLr += o.lowLr;
            for (int b = 0; b < 3; ++b) { mid[b] += o.mid[b]; side[b] += o.side[b]; }
        }
    };

    static double clean (float x) { return std::isfinite (x) ? double (x) : 0.0; }
    static double corr (double lr, double ll, double rr)
    {
        const double d = std::sqrt (ll * rr);
        return d > 1.0e-12 ? std::max (-1.0, std::min (1.0, lr / d)) : 1.0;
    }

    // ITU-R BS.1770 K-weighting, derived for any sample rate
    Biquad makeKShelf() const
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan (kPi * f0 / sr), Vh = std::pow (10.0, G / 20.0),
                     Vb = std::pow (Vh, 0.4996667741545416);
        Biquad q;
        q.set (Vh + Vb * K / Q + K * K, 2 * (K * K - Vh), Vh - Vb * K / Q + K * K,
               1 + K / Q + K * K, 2 * (K * K - 1), 1 - K / Q + K * K);
        return q;
    }
    Biquad makeKHigh() const
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan (kPi * f0 / sr), a0 = 1 + K / Q + K * K;
        Biquad q;
        q.b0 = 1; q.b1 = -2; q.b2 = 1;
        q.a1 = 2 * (K * K - 1) / a0; q.a2 = (1 - K / Q + K * K) / a0;
        return q;
    }

    static constexpr int kTpTaps = 24;
    void buildTruePeakFilter()
    {
        for (int p = 0; p < 4; ++p)
        {
            double sum = 0;
            for (int i = 0; i < kTpTaps; ++i)
            {
                const double t = i - kTpTaps / 2 + p / 4.0;
                const double sinc = std::abs (t) < 1.0e-9 ? 1.0 : std::sin (kPi * t) / (kPi * t);
                const double w = 0.5 + 0.5 * std::cos (kPi * t / (kTpTaps / 2.0));
                tpCoef[p][i] = sinc * w;
                sum += tpCoef[p][i];
            }
            for (int i = 0; i < kTpTaps; ++i) tpCoef[p][i] /= sum;
        }
    }

    void push (double l, double r)
    {
        const double x[2] = { l, r };
        double k = 0, s = 0, low[2], band[3][2];
        for (int c = 0; c < 2; ++c)
        {
            const double kw = kHigh[c].process (kShelf[c].process (x[c]));
            k += kw * kw;
            const double sb = sub[c][1].process (sub[c][0].process (x[c]));
            s += sb * sb;
            low[c] = lowMono[c].process (x[c]);
            band[0][c] = xLow[c].process (x[c]);
            band[1][c] = xMidB[c].process (xMidA[c].process (x[c]));
            band[2][c] = xHigh[c].process (x[c]);
            tpHist[c][size_t (tpPos)] = x[c];
            ring[c][size_t (ringPos)] = x[c];
        }
        for (int c = 0; c < 2; ++c)
        {
            samplePeak = std::max (samplePeak, std::abs (x[c]));
            for (int p = 0; p < 4; ++p)
            {
                double y = 0;
                for (int i = 0; i < kTpTaps; ++i)
                    y += tpCoef[p][i] * tpHist[c][size_t ((tpPos - i + kTpTaps) % kTpTaps)];
                truePeak = std::max (truePeak, std::abs (y));
            }
        }
        tpPos = (tpPos + 1) % kTpTaps;

        chunk.n++;
        chunk.ll += l * l; chunk.rr += r * r; chunk.lr += l * r;
        chunk.sumL += l; chunk.sumR += r; chunk.k += k; chunk.subSq += s;
        chunk.lowLl += low[0] * low[0]; chunk.lowRr += low[1] * low[1]; chunk.lowLr += low[0] * low[1];
        for (int b = 0; b < 3; ++b)
        {
            const double m = 0.5 * (band[b][0] + band[b][1]), sd = 0.5 * (band[b][0] - band[b][1]);
            chunk.mid[b] += m * m; chunk.side[b] += sd * sd;
        }

        ringPos = (ringPos + 1) % kFftSize;
        ringFilled = std::min (ringFilled + 1, kFftSize);
        if (++sinceFft >= kFftSize / 2 && ringFilled == kFftSize) { sinceFft = 0; addSpectrum(); }

        if (++chunkN >= hop100) finishChunk();
    }

    void finishChunk()
    {
        const bool audible = powerToDb ((chunk.ll + chunk.rr) / (2.0 * chunkN)) > -70.0;
        if (audible)
        {
            total.add (chunk);
            kHistory.push_back (chunk.k / chunkN);
        }
        chunk = Stats(); chunkN = 0;
    }

    void addSpectrum()
    {
        std::vector<double> power (kFftSize / 2 + 1, 0.0);
        std::vector<std::complex<double>> buf (kFftSize);
        double energy = 0;
        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < kFftSize; ++i)
            {
                const double v = ring[c][size_t ((ringPos + i) % kFftSize)];
                energy += v * v;
                buf[size_t (i)] = v * window[size_t (i)];
            }
            fft (buf);
            for (size_t k = 0; k < power.size(); ++k)
                power[k] += 0.5 * specScale * std::norm (buf[k]);
        }
        if (powerToDb (energy / (2.0 * kFftSize)) <= -70.0) return;
        for (size_t k = 0; k < power.size(); ++k) specSum[k] += power[k];
        ++fftCount;
    }

    static double lufsOf (double meanSquare) { return -0.691 + powerToDb (meanSquare); }

    std::vector<double> blocks (size_t len) const
    {
        std::vector<double> out;
        if (kHistory.size() < len) return out;
        for (size_t i = 0; i + len <= kHistory.size(); ++i)
        {
            double s = 0;
            for (size_t j = 0; j < len; ++j) s += kHistory[i + j];
            out.push_back (s / double (len));
        }
        return out;
    }

    static std::vector<double> gate (const std::vector<double>& in, double relativeLu)
    {
        std::vector<double> abs, out;
        double sum = 0;
        for (double v : in)
            if (lufsOf (v) > -70.0) { abs.push_back (v); sum += v; }
        if (abs.empty()) return out;
        const double thr = lufsOf (sum / double (abs.size())) + relativeLu;
        for (double v : abs)
            if (lufsOf (v) > thr) out.push_back (v);
        return out;
    }

    void loudness (AnalysisResult& r) const
    {
        const auto momentary = gate (blocks (4), -10.0);
        double sum = 0;
        for (double v : momentary) sum += v;
        if (! momentary.empty()) r.lufs = lufsOf (sum / double (momentary.size()));

        const auto st = blocks (30);
        for (double v : st) r.shortTermMax = std::max (r.shortTermMax, lufsOf (v));
        auto g = gate (st, -20.0);
        if (g.size() > 1)
        {
            std::sort (g.begin(), g.end());
            const auto at = [&g] (double q) { return lufsOf (g[size_t (std::lround (q * double (g.size() - 1)))]); };
            r.lra = at (0.95) - at (0.10);
        }
    }

    void spectral (AnalysisResult& r) const
    {
        if (fftCount == 0) { r.valid = false; return; }
        r.spectrum = specSum;
        for (double& v : r.spectrum) v /= double (fftCount);
        for (int b = 0; b < kBands; ++b)
            r.bandDb[size_t (b)] = powerToDb (bandPower (r.spectrum, sr, kBandEdges[b], kBandEdges[b + 1]));
        // average level per Hz, so ranges of different width can be compared
        const auto density = [&] (double lo, double hi) { return powerToDb (bandPower (r.spectrum, sr, lo, hi) / (hi - lo)); };
        r.mudDb = density (200, 500) - density (1000, 4000);
        r.harshDb = density (2000, 4000) - density (500, 2000);
        findResonances (r);
    }

    void findResonances (AnalysisResult& r) const
    {
        const double binHz = sr / kFftSize;
        std::vector<Resonance> found;
        for (size_t k = size_t (80 / binHz); k < r.spectrum.size() - 1; ++k)
        {
            const double f = double (k) * binHz;
            if (f > 12000) break;
            if (r.spectrum[k] < r.spectrum[k - 1] || r.spectrum[k] < r.spectrum[k + 1]) continue;
            // neighbourhood of +-1/3 octave
            const size_t lo = size_t (f / 1.26 / binHz), hi = std::min (r.spectrum.size() - 1, size_t (f * 1.26 / binHz) + 1);
            double sum = 0;
            for (size_t j = lo; j <= hi; ++j) sum += r.spectrum[j];
            const double excess = powerToDb (r.spectrum[k]) - powerToDb (sum / double (hi - lo + 1));
            if (excess > 6.0) found.push_back ({ f, excess });
        }
        std::sort (found.begin(), found.end(), [] (const Resonance& a, const Resonance& b) { return a.excessDb > b.excessDb; });
        for (const auto& c : found)
        {
            bool near = false;
            for (const auto& o : r.resonances) near = near || std::abs (std::log2 (c.freq / o.freq)) < 0.33;
            if (! near) r.resonances.push_back (c);
            if (r.resonances.size() == 3) break;
        }
    }

    double sr = 48000, specScale = 0, truePeak = 0, samplePeak = 0;
    int hop100 = 4800, chunkN = 0, tpPos = 0, ringPos = 0, ringFilled = 0, sinceFft = 0;
    long long fftCount = 0;
    double tpCoef[4][kTpTaps] {};
    std::vector<double> window, specSum, kHistory, tpHist[2], ring[2];
    Biquad kShelf[2], kHigh[2], sub[2][2];
    LR4 lowMono[2], xLow[2], xMidA[2], xMidB[2], xHigh[2];
    Stats chunk, total;
};
}
