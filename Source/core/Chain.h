#pragma once
#include "Matcher.h"
#include <numeric>

namespace mc
{
constexpr int kDynBands = 3;

struct DynBand
{
    double freq = 1000, rangeDb = 0, sens = 0.5, q = 2.0;     // rangeDb < 0 cuts when the band sticks out
};

/** Everything the audio path needs. The defaults are completely neutral. */
struct Settings
{
    Correction match;
    double tone = 0;                         // 1 = 100 % of the match, 0 = off or bypassed
    bool clean = false;
    std::array<DynBand, kDynBands> band {};
    bool clarity = true;
    double width = 1.0;                      // stereo width above 150 Hz
    bool monoBass = false;                   // fold everything under 150 Hz to the middle
    double glue = 0, punch = 0;              // 0..1
    double outputDb = 0;                     // before the limiter, so it cannot clip

    bool hasClarity() const
    {
        if (! clarity) return false;
        for (const auto& b : band) if (std::abs (b.rangeDb) > 0.05) return true;
        return false;
    }
    bool engaged() const
    {
        return tone > 0 || clean || hasClarity() || std::abs (width - 1.0) > 0.001 || monoBass
            || glue > 0 || punch > 0 || std::abs (outputDb) > 0.05;
    }
};

/** Level over the whole spectrum at which a band starts to count as sticking out. */
inline double thresholdFor (double sens) { return -6.0 - 24.0 * sens; }

constexpr double kCeilingDb = -1.0;              // true peak
constexpr double kMaxGlueDb = 6.0, kMaxPunchDb = 6.0;
constexpr double kBassSplitHz = 150.0, kMinCorrelation = 0.3;

/** Peak of the signal between the samples (4x, windowed sinc), delayed by kDelay samples. */
class TruePeak
{
public:
    static constexpr int kTaps = 24, kDelay = kTaps / 2;

    TruePeak()
    {
        for (int p = 0; p < 4; ++p)
        {
            double sum = 0;
            for (int i = 0; i < kTaps; ++i)
            {
                const double t = i - kDelay + p / 4.0;
                const double sinc = std::abs (t) < 1.0e-9 ? 1.0 : std::sin (kPi * t) / (kPi * t);
                coef[p][i] = sinc * (0.5 + 0.5 * std::cos (kPi * t / kDelay));
                sum += coef[p][i];
            }
            for (int i = 0; i < kTaps; ++i) coef[p][i] /= sum;
        }
        reset();
    }
    void reset() { for (auto& h : history) h = 0; pos = 0; }
    double process (double x)
    {
        history[pos] = history[pos + kTaps] = x;          // kept twice, so no wrapping below
        const double* newest = history + pos + kTaps;
        double peak = 0;
        for (int p = 0; p < 4; ++p)
        {
            double y = 0;
            for (int i = 0; i < kTaps; ++i) y += coef[p][i] * newest[-i];
            peak = std::max (peak, std::abs (y));
        }
        pos = (pos + 1) % kTaps;
        return peak;
    }
private:
    double coef[4][kTaps] {}, history[2 * kTaps] {};
    int pos = 0;
};

/** Look-ahead limiter gain: already fully down when the peak comes out, never a hard clip. */
class Limiter
{
public:
    void prepare (double sr)
    {
        length = std::max (8, int (std::lround (sr * 0.003)));
        window = length + 8;                              // also covers the neighbours of a peak
        release = std::exp (-1.0 / (0.120 * sr));
        need.assign (size_t (window), 1.0);
        held.assign (size_t (length), 1.0);
        reset();
    }
    void reset()
    {
        std::fill (need.begin(), need.end(), 1.0);
        std::fill (held.begin(), held.end(), 1.0);
        needPos = heldPos = 0; minimum = last = 1.0; sum = double (length);
    }
    /** How long the audio has to be delayed for the gain to line up with it. */
    int latency() const { return length - 1 + TruePeak::kDelay + 4; }

    double process (double required)
    {
        const double leaving = need[size_t (needPos)];
        need[size_t (needPos)] = required;
        needPos = (needPos + 1) % window;
        if (required <= minimum) minimum = required;
        else if (leaving <= minimum) minimum = *std::min_element (need.begin(), need.end());

        last = std::min (minimum, 1.0 - (1.0 - last) * release);
        sum += last - held[size_t (heldPos)];
        held[size_t (heldPos)] = last;
        heldPos = (heldPos + 1) % length;
        if (heldPos == 0) sum = std::accumulate (held.begin(), held.end(), 0.0);   // no drift
        return std::min (1.0, sum / length);
    }

private:
    int length = 144, window = 152, needPos = 0, heldPos = 0;
    double release = 0, minimum = 1, last = 1, sum = 144;
    std::vector<double> need, held;
};

/** Real-time processing chain. No allocation after prepare(), no locks. */
class Chain
{
public:
    void prepare (double newSr)
    {
        sr = newSr;
        limiter.prepare (sr);
        delay[0].assign (size_t (limiter.latency()), 0.0);
        delay[1].assign (size_t (limiter.latency()), 0.0);
        reset();
        set (s);
    }

    int latency() const { return limiter.latency(); }
    double gainReductionDb() const { return reduction; }
    double bandGainDb (int i) const { return bandGain[i]; }
    bool widthGuarded() const { return guarded; }
    double widthNow() const { return widthUsed; }

    void reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            for (auto& f : eq[c]) f.reset();
            for (auto& f : hp[c]) f.reset();
            for (auto& f : dyn[c]) f.reset();
            dcX[c] = dcY[c] = 0;
            std::fill (delay[c].begin(), delay[c].end(), 0.0);
            truePeak[c].reset();
        }
        for (auto& f : detect) f.reset();
        for (auto& f : bass) f.reset();
        shelf.reset();
        limiter.reset();
        for (auto& e : bandEnv) e = 0;
        for (auto& g : bandGain) g = 0;
        wideEnv = 0;
        fast = slow = level = rms = heard = inMs = outMs = reduction = lift = midMs = sideMs = 0;
        autoGain = 1; delayPos = 0; tick = 0; widthUsed = 1; guarded = false;
    }

    void set (const Settings& next)
    {
        s = next;
        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < kEqCount; ++i)
                eq[c][i].peak (sr, eqFreq (i), kEqQ, std::max (-30.0, std::min (30.0, s.match.eqDb[size_t (i)] * s.tone)));
            hp[c][0].highPass (sr, 20, 0.54119610); hp[c][1].highPass (sr, 20, 1.30656296);
        }
        for (int i = 0; i < kDynBands; ++i)
        {
            const auto& b = s.band[size_t (i)];
            // band-pass for the detector (unity gain at the centre)
            const double w = 2 * kPi * Biquad::clampF (b.freq, sr) / sr, al = std::sin (w) / (2 * b.q);
            detect[i].set (al, 0, -al, 1 + al, -2 * std::cos (w), 1 - al);
            for (int c = 0; c < 2; ++c) dyn[c][i].peak (sr, b.freq, b.q, bandGain[i]);
        }
        bass[0].highPass (sr, kBassSplitHz, 0.54119610); bass[1].highPass (sr, kBassSplitHz, 1.30656296);
        if (s.width <= 1.0) { guarded = false; widthUsed = s.width; }
    }

    /** Output is delayed by latency() samples whether or not anything is switched on. */
    void process (float* left, float* right, int n)
    {
        const bool active = s.engaged();
        if (! active) { reduction = 0; guarded = false; }
        const double ceiling = dbToAmp (kCeilingDb - 0.1);
        const int length = limiter.latency();

        for (int i = 0; i < n; ++i)
        {
            double x[2] = { left[i], right[i] };
            if (active) shape (x);

            const double out[2] = { delay[0][size_t (delayPos)], delay[1][size_t (delayPos)] };
            delay[0][size_t (delayPos)] = x[0];
            delay[1][size_t (delayPos)] = x[1];
            delayPos = (delayPos + 1) % length;

            const double peak = std::max (truePeak[0].process (x[0]), truePeak[1].process (x[1]));
            const double g = limiter.process (active && peak > ceiling ? ceiling / peak : 1.0);
            left[i] = float (active ? out[0] * g : out[0]);
            right[i] = float (active ? out[1] * g : out[1]);
        }
    }

private:
    double coeff (double seconds) const { return std::exp (-1.0 / (seconds * sr)); }

    void shape (double* x)
    {
        const double in = x[0] * x[0] + x[1] * x[1];
        const double dcR = 1.0 - 2 * kPi * 5.0 / sr;
        for (int c = 0; c < 2; ++c)
        {
            if (s.clean)
            {
                const double y = x[c] - dcX[c] + dcR * dcY[c];
                dcX[c] = x[c]; dcY[c] = y;
                x[c] = hp[c][1].process (hp[c][0].process (y));
            }
            if (s.tone > 0)
                for (auto& f : eq[c]) x[c] = f.process (x[c]);
        }

        if (s.hasClarity()) dynamicEq (x);
        if (s.monoBass || std::abs (s.width - 1.0) > 0.001) stereo (x);
        if (s.glue > 0 || s.punch > 0) dynamics (x);
        else reduction = 0;

        // keep the level of the input, so that only the change in sound is heard
        const double out = x[0] * x[0] + x[1] * x[1];
        if (in > 1.0e-7)
        {
            const double smooth = coeff (1.0);
            inMs = in + smooth * (inMs - in);
            outMs = out + smooth * (outMs - out);
            if (outMs > 1.0e-12) autoGain = std::max (0.25, std::min (2.0, std::sqrt (inMs / outMs)));
        }
        const double g = autoGain * dbToAmp (s.outputDb);
        x[0] *= g; x[1] *= g;
    }

    /** Widening happens above 150 Hz only, and stops before the channels lose each other. */
    void stereo (double* x)
    {
        const double mid = 0.5 * (x[0] + x[1]);
        double side = 0.5 * (x[0] - x[1]);
        if (s.monoBass) side = bass[1].process (bass[0].process (side));

        const double smooth = coeff (0.300);
        midMs = mid * mid + smooth * (midMs - mid * mid);
        sideMs = side * side + smooth * (sideMs - side * side);

        if (s.width > 1.0)
        {
            if (--tick <= 0)
            {
                tick = 32;
                // correlation is about (M - S) / (M + S)
                const double most = sideMs > 1.0e-12 ? std::sqrt (midMs / sideMs * (1 - kMinCorrelation) / (1 + kMinCorrelation)) : s.width;
                const double wanted = std::max (1.0, std::min (s.width, most));
                guarded = wanted < s.width - 0.01;
                widthUsed += (wanted - widthUsed) * (wanted < widthUsed ? 0.2 : 0.02);
                shelf.shelf (sr, kBassSplitHz, ampToDb (std::max (1.0, widthUsed)), true);
            }
            side = shelf.process (side);
        }
        else side *= s.width;

        x[0] = mid + side; x[1] = mid - side;
    }

    void dynamicEq (double* x)
    {
        const double att = coeff (0.008), rel = coeff (0.120);
        const double mono = 0.5 * (x[0] + x[1]), power = mono * mono;
        wideEnv = power + (power > wideEnv ? att : rel) * (wideEnv - power);
        const bool update = ++eqTick >= 32;
        if (update) eqTick = 0;

        for (int i = 0; i < kDynBands; ++i)
        {
            const double d = detect[i].process (mono), p = d * d;
            bandEnv[i] = p + (p > bandEnv[i] ? att : rel) * (bandEnv[i] - p);
            const auto& b = s.band[size_t (i)];
            if (update)
            {
                const double over = wideEnv > 1.0e-9 ? powerToDb (bandEnv[i]) - powerToDb (wideEnv) - thresholdFor (b.sens) : 0.0;
                const double amount = std::max (0.0, std::min (1.0, over / 6.0));
                bandGain[i] = b.rangeDb * amount;
                for (int c = 0; c < 2; ++c) dyn[c][i].peak (sr, b.freq, b.q, bandGain[i]);
            }
            for (int c = 0; c < 2; ++c) x[c] = dyn[c][i].process (x[c]);
        }
    }

    void dynamics (double* x)
    {
        const double power = 0.5 * (x[0] * x[0] + x[1] * x[1]);
        if (power > 1.0e-7)
        {
            heard = std::min (heard + 1.0, sr * 1.5);
            rms += (power - rms) / heard;
        }
        const double peak = std::max (std::abs (x[0]), std::abs (x[1]));

        // PUNCH looks at the untouched hit: a fast and a slow follower differ only at the attack
        fast = peak + (peak > fast ? coeff (0.0005) : coeff (0.050)) * (fast - peak);
        slow = peak + (peak > slow ? coeff (0.030) : coeff (0.200)) * (slow - peak);

        // GLUE: bus compressor. 30 ms attack lets the hits through, soft knee, at most 6 dB
        level = power + coeff (0.010) * (level - power);
        double wanted = 0;
        if (s.glue > 0 && heard > sr * 0.2)
        {
            const double threshold = powerToDb (rms) + 6.0 - 8.0 * s.glue;
            const double ratio = 1.0 + 3.0 * s.glue, knee = 6.0;
            const double over = powerToDb (level) - threshold;
            const double above = over <= -knee / 2 ? 0.0
                               : over >= knee / 2 ? over
                               : (over + knee / 2) * (over + knee / 2) / (2 * knee);
            wanted = std::min (kMaxGlueDb, above * (1.0 - 1.0 / ratio));
        }
        reduction = wanted + (wanted > reduction ? coeff (0.030) : coeff (0.150)) * (reduction - wanted);

        double up = 0;
        if (s.punch > 0 && slow > 1.0e-4)
            up = s.punch * std::max (0.0, std::min (kMaxPunchDb, ampToDb (fast) - ampToDb (slow) - 2.0));
        lift = up + (up > lift ? coeff (0.001) : coeff (0.020)) * (lift - up);

        const double g = dbToAmp (lift - reduction);
        x[0] *= g; x[1] *= g;
    }

    double sr = 48000, fast = 0, slow = 0, level = 0, rms = 0, heard = 0, inMs = 0, outMs = 0,
           autoGain = 1, reduction = 0, lift = 0, wideEnv = 0, midMs = 0, sideMs = 0, widthUsed = 1;
    double bandEnv[kDynBands] {}, bandGain[kDynBands] {};
    int delayPos = 0, tick = 0, eqTick = 0;
    bool guarded = false;
    Settings s;
    Biquad eq[2][kEqCount], hp[2][2], detect[kDynBands], dyn[2][kDynBands], bass[2], shelf;
    TruePeak truePeak[2];
    Limiter limiter;
    double dcX[2] {}, dcY[2] {};
    std::vector<double> delay[2];
};

/** Short pieces spread over a whole song, so that the match can be tested on real audio
    without keeping ten minutes of it. The same song always gives the same pieces. */
class Excerpts
{
public:
    static constexpr int kMax = 24;              // of 2 s each

    void prepare (double sr) { size = std::max (1, int (sr * 2)); reset(); }
    void reset() { pieces.clear(); current = Piece(); stride = 1; index = 0; }

    void add (const float* l, const float* r, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            current.l.push_back (l[i]); current.r.push_back (r[i]);
            if (int (current.l.size()) == size) finish();
        }
    }

    void copy (std::vector<float>& l, std::vector<float>& r) const
    {
        l.clear(); r.clear();
        for (const auto& p : pieces)
        {
            l.insert (l.end(), p.l.begin(), p.l.end());
            r.insert (r.end(), p.r.begin(), p.r.end());
        }
        if (int (l.size()) < size * kMax / 2)    // a short song: keep its tail as well
        {
            l.insert (l.end(), current.l.begin(), current.l.end());
            r.insert (r.end(), current.r.begin(), current.r.end());
        }
    }

private:
    struct Piece { std::vector<float> l, r; };
    void finish()
    {
        if (index++ % stride == 0) pieces.push_back (std::move (current));
        current = Piece();
        if (int (pieces.size()) > kMax)          // full: keep every other piece from now on
        {
            std::vector<Piece> kept;
            for (size_t i = 0; i < pieces.size(); i += 2) kept.push_back (std::move (pieces[i]));
            pieces = std::move (kept);
            stride *= 2;
        }
    }
    std::vector<Piece> pieces;
    Piece current;
    int size = 96000, stride = 1;
    long long index = 0;
};

/** Closed loop: run the match on a recording of the mix, measure the result and correct the
    remaining error. `whole` is the measurement of the full song when left/right are only
    excerpts of it. Not real-time safe. */
inline Correction calibrate (const std::vector<float>& left, const std::vector<float>& right, double sr,
                             const AnalysisResult& ref, const AnalysisResult* whole = nullptr, int passes = 10)
{
    const auto measure = [sr] (const std::vector<float>& l, const std::vector<float>& r, size_t from)
    {
        Analyzer a;
        a.prepare (sr);
        a.process (l.data() + from, r.data() + from, int (l.size() - from));
        return a.result();
    };
    const auto clampd = [] (double v, double lo, double hi) { return std::max (lo, std::min (hi, v)); };

    const auto part = measure (left, right, 0);
    const auto& mix = whole != nullptr ? *whole : part;
    auto c = computeCorrection (mix, ref);
    if (! mix.valid || ! part.valid || ! ref.valid) return c;

    // how the excerpts differ from the whole song, so the whole song is what gets matched
    std::array<double, kEqCount> bias {};
    const auto a = eqRegions (part), b = eqRegions (mix);
    for (size_t i = 0; i < bias.size(); ++i)
        bias[i] = a[i] < -55.0 && b[i] < -55.0 ? 0.0 : clampd (a[i] - b[i], -12.0, 12.0);

    // the beginning is played once more up front so the automatic level has settled
    const size_t warmUp = std::min (left.size(), size_t (sr * 3));
    auto best = c;
    double bestError = 1.0e9;
    for (int pass = 0; pass < passes; ++pass)
    {
        std::vector<float> l (left.begin(), left.begin() + long (warmUp)), r (right.begin(), right.begin() + long (warmUp));
        l.insert (l.end(), left.begin(), left.end());
        r.insert (r.end(), right.begin(), right.end());

        Chain chain;
        chain.prepare (sr);
        Settings s;
        s.match = c; s.tone = 1;
        chain.set (s);
        chain.process (l.data(), r.data(), int (l.size()));
        const auto out = measure (l, r, warmUp + size_t (chain.latency()));
        if (! out.valid) break;

        auto eqError = eqDifference (out, ref);
        double error = 0;
        for (size_t i = 0; i < eqError.size(); ++i)
        {
            if (std::abs (eqError[i]) > 0.0) eqError[i] += bias[i];
            error += std::abs (eqError[i]) / kEqCount;
        }
        if (error < bestError) { bestError = error; best = c; }

        for (size_t i = 0; i < c.eqDb.size(); ++i)
            c.eqDb[i] = clampd (c.eqDb[i] + 0.45 * eqError[i], -kMaxEqDb, kMaxEqDb);
    }
    return best;
}
}
