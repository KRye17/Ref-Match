#pragma once
#include "Analyzer.h"

namespace mc
{
constexpr int kAngleBins = 61, kColumns = 600, kLiveBins = kFftSize / 2 + 1;

/** Direction of a stereo sample on the half circle: 0 = hard left edge, middle = mono. */
inline int angleBin (double l, double r)
{
    double m = l + r, side = l - r;
    if (m < 0) { m = -m; side = -side; }
    const double a = std::atan2 (side, m);                       // +pi/2 left, -pi/2 right
    return std::max (0, std::min (kAngleBins - 1, int (std::lround ((0.5 - a / kPi) * (kAngleBins - 1)))));
}

/** Short-term picture of a signal for the moving displays. */
struct ScopeData
{
    std::array<double, kAngleBins> angle {};
    std::array<float, kColumns> hi {}, lo {};        // 10 ms columns, oldest first, relative to RMS
    std::vector<double> spectrum;                    // smoothed power per FFT bin
    double correlation = 1, sampleRate = 48000;
};

class Scope
{
public:
    void prepare (double newSr)
    {
        sr = newSr;
        data = ScopeData();
        data.sampleRate = sr;
        data.spectrum.assign (kLiveBins, 0.0);
        ring.assign (kFftSize, 0.0);
        pos = filled = since = columnCount = 0;
        ll = rr = lr = meanSquare = 0;
        hi = lo = 0;
    }

    void process (const float* left, const float* right, int n)
    {
        const int column = std::max (1, int (sr * 0.01));
        const double k = std::exp (-1.0 / (0.3 * sr));
        for (int i = 0; i < n; ++i)
        {
            const double l = left[i], r = right[i], p = 0.5 * (l * l + r * r);
            if (p < 1.0e-9) continue;                              // hold the picture while stopped
            ll = l * l + k * (ll - l * l); rr = r * r + k * (rr - r * r); lr = l * r + k * (lr - l * r);
            meanSquare += (p - meanSquare) / std::min (double (++heard), sr * 2);
            angleAcc[size_t (angleBin (l, r))] += std::sqrt (p);
            const float mono = float (0.5 * (l + r));
            hi = std::max (hi, mono); lo = std::min (lo, mono);
            ring[size_t (pos)] = mono;
            pos = (pos + 1) % kFftSize;
            filled = std::min (filled + 1, kFftSize);
            if (++since >= kFftSize / 4 && filled == kFftSize) { since = 0; addSpectrum(); }
            if (++columnCount >= column) finishColumn();
        }
    }

    const ScopeData& get() const { return data; }

private:
    void finishColumn()
    {
        const double norm = meanSquare > 1.0e-9 ? 1.0 / std::sqrt (meanSquare) : 0.0;
        std::rotate (data.hi.begin(), data.hi.begin() + 1, data.hi.end());
        std::rotate (data.lo.begin(), data.lo.begin() + 1, data.lo.end());
        data.hi.back() = float (hi * norm);
        data.lo.back() = float (lo * norm);
        const double peak = *std::max_element (angleAcc.begin(), angleAcc.end());
        for (size_t i = 0; i < angleAcc.size(); ++i)
        {
            data.angle[i] = 0.93 * data.angle[i] + 0.07 * (peak > 0 ? angleAcc[i] / peak : 0.0);
            angleAcc[i] = 0;
        }
        const double d = std::sqrt (ll * rr);
        data.correlation = d > 1.0e-12 ? std::max (-1.0, std::min (1.0, lr / d)) : 1.0;
        hi = lo = 0;
        columnCount = 0;
    }

    void addSpectrum()
    {
        std::vector<std::complex<double>> buf (kFftSize);
        for (int i = 0; i < kFftSize; ++i)
            buf[size_t (i)] = ring[size_t ((pos + i) % kFftSize)] * (0.5 - 0.5 * std::cos (2 * kPi * i / kFftSize));
        fft (buf);
        for (size_t b = 0; b < data.spectrum.size(); ++b)
            data.spectrum[b] = 0.75 * data.spectrum[b] + 0.25 * std::norm (buf[b]);
    }

    ScopeData data;
    std::vector<double> ring;
    std::array<double, kAngleBins> angleAcc {};
    double sr = 48000, ll = 0, rr = 0, lr = 0, meanSquare = 0;
    long long heard = 0;
    float hi = 0, lo = 0;
    int pos = 0, filled = 0, since = 0, columnCount = 0;
};

/** The reference as the displays need it, computed once when it is loaded. */
struct ReferenceShape
{
    std::array<double, kAngleBins> angle {};
    double bodyLevel = 2.0, peakLevel = 4.0;       // typical and top 10 ms peaks, relative to RMS
};

inline ReferenceShape shapeOf (const float* left, const float* right, int n, double sr)
{
    ReferenceShape out;
    const int column = std::max (1, int (sr * 0.01));
    std::vector<double> peaks;
    double sum = 0, peak = 0;
    for (int i = 0; i < n; ++i)
    {
        const double l = left[i], r = right[i], p = 0.5 * (l * l + r * r);
        sum += p;
        out.angle[size_t (angleBin (l, r))] += std::sqrt (p);
        peak = std::max (peak, std::abs (0.5 * (l + r)));
        if ((i + 1) % column == 0) { peaks.push_back (peak); peak = 0; }
    }
    const double top = *std::max_element (out.angle.begin(), out.angle.end());
    if (top > 0) for (auto& v : out.angle) v /= top;
    const double rms = n > 0 ? std::sqrt (sum / n) : 0;
    if (rms > 1.0e-6 && ! peaks.empty())
    {
        std::sort (peaks.begin(), peaks.end());
        out.bodyLevel = peaks[peaks.size() / 2] / rms;
        out.peakLevel = peaks[size_t (double (peaks.size() - 1) * 0.99)] / rms;
    }
    return out;
}

/** Where a mix usually gets muddy or harsh: the three places that stick out most. */
struct Trouble { double freq, excessDb; };

inline std::array<Trouble, 3> findTrouble (const std::vector<double>& spec, double sr)
{
    const double ranges[3][2] = { { 180, 450 }, { 500, 1600 }, { 2000, 6000 } };
    const double binHz = sr / kFftSize;
    const auto smooth = [&] (double f, double ratio)
    {
        const size_t a = size_t (f / ratio / binHz), b = std::min (spec.size() - 1, size_t (f * ratio / binHz) + 1);
        double sum = 0;
        for (size_t k = a; k <= b; ++k) sum += spec[k];
        return sum / double (b - a + 1);
    };
    std::array<Trouble, 3> out {};
    for (int r = 0; r < 3; ++r)
    {
        out[size_t (r)] = { std::sqrt (ranges[r][0] * ranges[r][1]), -100.0 };
        for (double f = ranges[r][0]; f <= ranges[r][1]; f *= 1.03)
        {
            // narrow level compared with the two octaves around it
            const double excess = powerToDb (smooth (f, 1.06)) - powerToDb (smooth (f, 2.0));
            if (excess > out[size_t (r)].excessDb) out[size_t (r)] = { f, excess };
        }
        // settle on the loudest bin of that spot
        auto& t = out[size_t (r)];
        size_t top = size_t (t.freq / binHz);
        for (size_t k = size_t (t.freq / 1.06 / binHz); k <= size_t (t.freq * 1.06 / binHz) && k < spec.size(); ++k)
            if (spec[k] > spec[top] && double (k) * binHz >= ranges[r][0] && double (k) * binHz <= ranges[r][1]) top = k;
        t.freq = double (top) * binHz;
    }
    return out;
}
}
