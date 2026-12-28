#pragma once
#include "Dsp.h"
#include <array>

namespace mc
{
constexpr int kZones = 3;                                  // low, mid, high
constexpr double kZoneEdges[kZones + 1] = { 20, 250, 4000, 20000 };

/** Listening to one part of the spectrum only. It sits at the very end and fades between
    the choices, so switching never clicks. With no band chosen the audio is untouched. */
class Monitor
{
public:
    void prepare (double sr)
    {
        step = 1.0 / std::max (1.0, sr * 0.012);
        for (int c = 0; c < 2; ++c)
        {
            low[c].set (sr, kZoneEdges[1], false);
            midHp[c].set (sr, kZoneEdges[1], true);
            midLp[c].set (sr, kZoneEdges[2], false);
            high[c].set (sr, kZoneEdges[2], true);
        }
        reset();
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c) { low[c].reset(); midHp[c].reset(); midLp[c].reset(); high[c].reset(); }
        weight = { 1, 0, 0, 0 };
    }
    /** band: -1 = everything, 0..2 = low, mid, high */
    void process (float* left, float* right, int n, int band)
    {
        float* data[2] = { left, right };
        for (int i = 0; i < n; ++i)
        {
            for (int w = 0; w < 4; ++w)
            {
                const double target = w == band + 1 ? 1.0 : 0.0;
                weight[size_t (w)] += std::max (-step, std::min (step, target - weight[size_t (w)]));
            }
            for (int c = 0; c < 2; ++c)
            {
                const double x = data[c][i];
                const double l = low[c].process (x), m = midLp[c].process (midHp[c].process (x)), h = high[c].process (x);
                if (weight[0] < 1.0)
                    data[c][i] = float (weight[0] * x + weight[1] * l + weight[2] * m + weight[3] * h);
            }
        }
    }

private:
    LR4 low[2], midHp[2], midLp[2], high[2];
    std::array<double, 4> weight {{ 1, 0, 0, 0 }};
    double step = 0.002;
};
}
