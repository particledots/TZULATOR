#include "tzulator/Osc.h"
#include "tzulator/Params.h"

#include <cmath>

namespace tzulator
{
namespace
{
    constexpr double kTwoPi = 6.283185307179586476925;

    inline double wrap01 (double v) { v -= std::floor (v); return v >= 1.0 ? 0.0 : v; }
    inline float clampD (float d) { return d < 0.0f ? 0.0f : (d >= 1.0f ? 0.99999f : d); }
    inline float squareOf (double p) { return p < 0.5 ? 1.0f : -1.0f; }
    inline float triOf (double p) { return (float) (p < 0.5 ? -1.0 + 4.0 * p : 3.0 - 4.0 * p); }
    inline float sineOf (double p) { return (float) -std::cos (kTwoPi * p); }
    inline float sawOf (double p, float split) { return (float) (2.0 * p - 1.0) + (p < 0.5 ? split : -split); }
    // slopes (change per sample)
    inline float triSlope (double p, double inc) { return (float) ((p < 0.5 ? 4.0 : -4.0) * inc); }
    inline float sineSlope (double p, double inc) { return (float) (kTwoPi * std::sin (kTwoPi * p) * inc); }
}

void Osc::reset()
{
    p = 0.0;
    dir = 1;
    pol = 1.0f;
    sineWasOn = true;
    bSquare.reset (1.0f); bSaw.reset (-1.0f); bTri.reset (-1.0f); bSine.reset (-1.0f);
}

// The phase runs from time t0 to time t1 of this sample: smooth every edge and corner it passes.
void Osc::segment (double inc, float t0, float t1, float split)
{
    if (inc == 0.0 || t1 <= t0) return;
    const double pa = p;
    const double pb = pa + inc * (double) (t1 - t0);
    const bool up = inc > 0.0;
    const float d = up ? 1.0f : -1.0f;
    const float absInc = (float) std::fabs (inc);

    auto crossed = [&] (double c) { return up ? (c > pa && c <= pb) : (c < pa && c >= pb); };
    auto ago = [&] (double c) { return clampD (1.0f - (t0 + (float) ((c - pa) / inc))); };

    for (int k = -1; k <= 2; ++k)
    {
        if (crossed ((double) k))                      // phase 0: the square rises, the triangle turns up, the saw wraps
        {
            const float at = ago ((double) k);
            bSquare.step (2.0f * d, at);
            bTri.ramp (8.0f * absInc, at);
            bSaw.step (-2.0f * (1.0f - split) * d * pol, at);
        }
        const double half = (double) k + 0.5;          // phase one half: the other way round
        if (crossed (half))
        {
            const float at = ago (half);
            bSquare.step (-2.0f * d, at);
            bTri.ramp (-8.0f * absInc, at);
            bSaw.step (-2.0f * split * d * pol, at);
        }
    }
    p = wrap01 (pb);
}

void Osc::process (double inc, float split, const OscEvents& ev, bool needSine, OscOut& out)
{
    if (inc > 0.0) dir = 1;
    else if (inc < 0.0) dir = -1;
    if (needSine && ! sineWasOn) bSine.reset (sineOf (p));
    sineWasOn = needSine;

    // This sample's events, earliest first (the largest "how long ago").
    struct Event { float ago; int kind; };
    Event list[3];
    int n = 0;
    if (ev.hardAt >= 0.0f) list[n++] = { clampD (ev.hardAt), 0 };
    if (ev.softAt >= 0.0f) list[n++] = { clampD (ev.softAt), 1 };
    if (ev.polAt >= 0.0f && ev.pol != pol) list[n++] = { clampD (ev.polAt), 2 };
    for (int a = 1; a < n; ++a)
        for (int b = a; b > 0 && list[b].ago > list[b - 1].ago; --b)
        {
            const Event t = list[b]; list[b] = list[b - 1]; list[b - 1] = t;
        }

    float t = 0.0f;
    for (int e = 0; e < n; ++e)
    {
        const float at = list[e].ago;
        const float when = 1.0f - at;
        segment (inc, t, when, split);
        t = when;

        if (list[e].kind == 2)                                      // the saw turns over
        {
            const float v = sawOf (p, split);
            bSaw.step ((ev.pol - pol) * v, at);
            bSaw.ramp ((float) (2.0 * inc) * (ev.pol - pol), at);
            pol = ev.pol;
            continue;
        }

        double q;
        if (list[e].kind == 0)                                      // hard sync: the triangle goes to 0 volts
        {
            const int voltsNow = (p < 0.5 ? 1 : -1) * dir;          // +1 rising, -1 falling
            const int want = ev.hardDir == SyncUp ? 1 : (ev.hardDir == SyncDown ? -1 : voltsNow);
            q = want * dir > 0 ? 0.25 : 0.75;
        }
        else                                                        // soft sync: turn round where it is
            q = wrap01 (1.0 - p);

        bSquare.step (squareOf (q) - squareOf (p), at);
        bSaw.step (pol * (sawOf (q, split) - sawOf (p, split)), at);
        bTri.step (triOf (q) - triOf (p), at);
        bTri.ramp (triSlope (q, inc) - triSlope (p, inc), at);
        if (needSine)
        {
            bSine.step (sineOf (q) - sineOf (p), at);
            bSine.ramp (sineSlope (q, inc) - sineSlope (p, inc), at);
        }
        p = q;
    }
    segment (inc, t, 1.0f, split);

    out.square = bSquare.push (squareOf (p));
    out.saw = bSaw.push (pol * sawOf (p, split));
    out.tri = bTri.push (triOf (p));
    out.sine = needSine ? bSine.push (sineOf (p)) : 0.0f;
}

} // namespace tzulator
