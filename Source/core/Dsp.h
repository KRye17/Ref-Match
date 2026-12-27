#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace mc
{
constexpr double kPi = 3.14159265358979323846;

inline double powerToDb (double p) { return 10.0 * std::log10 (std::max (p, 1.0e-20)); }
inline double ampToDb (double a)   { return 20.0 * std::log10 (std::max (a, 1.0e-10)); }
inline double dbToAmp (double d)   { return std::pow (10.0, d / 20.0); }

/** Biquad (transposed direct form II). Coefficients follow the RBJ cookbook. */
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    double process (double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }

    void set (double nb0, double nb1, double nb2, double na0, double na1, double na2)
    {
        b0 = nb0 / na0; b1 = nb1 / na0; b2 = nb2 / na0; a1 = na1 / na0; a2 = na2 / na0;
    }
    static double clampF (double f, double sr) { return std::min (std::max (f, 5.0), sr * 0.45); }

    void peak (double sr, double f, double q, double db)
    {
        const double A = std::pow (10.0, db / 40.0), w = 2 * kPi * clampF (f, sr) / sr;
        const double al = std::sin (w) / (2 * q), c = std::cos (w);
        set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void shelf (double sr, double f, double db, bool high)
    {
        const double A = std::pow (10.0, db / 40.0), w = 2 * kPi * clampF (f, sr) / sr;
        const double c = std::cos (w), al = std::sin (w) / std::sqrt (2.0), r = 2 * std::sqrt (A) * al;
        const double s = high ? -1.0 : 1.0;
        set (A * ((A + 1) - s * (A - 1) * c + r), s * 2 * A * ((A - 1) - s * (A + 1) * c),
             A * ((A + 1) - s * (A - 1) * c - r),
             (A + 1) + s * (A - 1) * c + r, -s * 2 * ((A - 1) + s * (A + 1) * c),
             (A + 1) + s * (A - 1) * c - r);
    }
    void lowPass (double sr, double f, double q = 0.70710678)
    {
        const double w = 2 * kPi * clampF (f, sr) / sr, al = std::sin (w) / (2 * q), c = std::cos (w);
        set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void highPass (double sr, double f, double q = 0.70710678)
    {
        const double w = 2 * kPi * clampF (f, sr) / sr, al = std::sin (w) / (2 * q), c = std::cos (w);
        set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    double powerAt (double sr, double f) const
    {
        const std::complex<double> z = std::polar (1.0, -2 * kPi * f / sr);
        return std::norm ((b0 + b1 * z + b2 * z * z) / (1.0 + a1 * z + a2 * z * z));
    }
};

/** 4th order Linkwitz-Riley low or high pass. */
struct LR4
{
    Biquad a, b;
    void set (double sr, double f, bool high)
    {
        if (high) { a.highPass (sr, f); b.highPass (sr, f); }
        else      { a.lowPass (sr, f);  b.lowPass (sr, f); }
    }
    double process (double x) { return b.process (a.process (x)); }
    void reset() { a.reset(); b.reset(); }
};

/** In-place radix-2 FFT. Size must be a power of two. */
inline void fft (std::vector<std::complex<double>>& x)
{
    const size_t n = x.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (x[i], x[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const auto wl = std::polar (1.0, -2 * kPi / double (len));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w = 1.0;
            for (size_t k = 0; k < len / 2; ++k)
            {
                const auto u = x[i + k], v = x[i + k + len / 2] * w;
                x[i + k] = u + v;
                x[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}
}
