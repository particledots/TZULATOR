#include "tzulator/Core.h"

#include <cmath>

// Copied from TESALATOR engine/src/Core.cpp (Triune's Core, which is COMPLICATOR's Osc A, plus the 'use' mask).

namespace tzulator
{
namespace
{
    constexpr double kTwoPi = 6.283185307179586476925;

    inline double wrap01 (double v) { v -= std::floor (v); return v >= 1.0 ? 0.0 : v; }
    inline float sawOf (double p) { return (float) (2.0 * p - 1.0); }
    inline float triOf (double p) { return (float) (p < 0.5 ? -1.0 + 4.0 * p : 3.0 - 4.0 * p); }
    inline float sineOf (double p) { return (float) std::sin (kTwoPi * p); }

    // The pulse has no edges when the duty cycle is at (or beyond) either end: it is then a constant.
    inline bool pulseHasEdges (float duty) { return duty > 0.001f && duty < 0.999f; }
    inline float pulseOf (double p, float duty)
    {
        if (! pulseHasEdges (duty)) return duty >= 0.999f ? 1.0f : -1.0f;
        return p < (double) duty ? 1.0f : -1.0f;
    }
    inline float clampD (float d) { return d < 0.0f ? 0.0f : (d >= 1.0f ? 0.99999f : d); }

}

// ------------------------------------------------------------------------------------------------ Core (COMPLICATOR's Osc A)

void Core::reset()
{
    p = 0.0;
    bSine.reset (0.0f); bTri.reset (-1.0f); bSaw.reset (-1.0f); bPulse.reset (1.0f);
    lastPulse = 1.0f; pulseIssued = 0.0f;
    lastUse = UseAll;
}

void Core::segment (double pa, double inc, float t0, float t1, float duty, bool pulseOn, float& wrapAt, int use)
{
    if (inc == 0.0 || t1 <= t0) return;
    const double pb = pa + inc * (double) (t1 - t0);
    const bool up = inc > 0.0;
    const float dir = up ? 1.0f : -1.0f;
    const float absInc = (float) std::fabs (inc);

    auto crossed = [&] (double c) { return up ? (c > pa && c <= pb) : (c < pa && c >= pb); };
    auto ago = [&] (double c) { return clampD (1.0f - (t0 + (float) ((c - pa) / inc))); };

    for (int k = -1; k <= 2; ++k)
    {
        const double cw = (double) k;            // phase wraps round: sawtooth jumps, triangle bottom corner, pulse rises
        if (crossed (cw))
        {
            const float d = ago (cw);
            if (use & UseSaw) bSaw.step (-2.0f * dir, d);
            if (use & UseTri) bTri.ramp (8.0f * absInc, d);
            if (pulseOn) { bPulse.step (2.0f * dir, d); pulseIssued += 2.0f * dir; }
            if (wrapAt < 0.0f) wrapAt = d;
        }
        const double ch = k + 0.5;               // triangle top corner
        if ((use & UseTri) && crossed (ch))
            bTri.ramp (-8.0f * absInc, ago (ch));
        if (pulseOn)
        {
            const double cd = k + (double) duty; // pulse falls
            if (crossed (cd))
            {
                bPulse.step (-2.0f * dir, ago (cd));
                pulseIssued -= 2.0f * dir;
            }
        }
    }
}

float Core::process (double inc, float duty, float resetAt, CoreOut& out, int use)
{
    float wrapAt = -1.0f;
    // an output that starts being listened to again starts clean from the previous sample's value.
    if (const int fresh = use & ~lastUse)
    {
        if (fresh & UseSine)  bSine.reset (sineOf (p));
        if (fresh & UseTri)   bTri.reset (triOf (p));
        if (fresh & UseSaw)   bSaw.reset (sawOf (p));
        if (fresh & UsePulse) { bPulse.reset (pulseOf (p, duty)); lastPulse = pulseOf (p, duty); }
    }
    const bool pulseOn = (use & UsePulse) && pulseHasEdges (duty);   // no pulse edges if nobody listens

    if (resetAt < 0.0f)
    {
        segment (p, inc, 0.0f, 1.0f, duty, pulseOn, wrapAt, use);
        p = wrap01 (p + inc);
    }
    else
    {
        const float d = clampD (resetAt);
        const float tr = 1.0f - d;
        segment (p, inc, 0.0f, tr, duty, pulseOn, wrapAt, use);
        const double pr = wrap01 (p + inc * (double) tr);

        // The jump back to phase 0, for every waveform.
        if (use & UseSaw)  bSaw.step (-1.0f - sawOf (pr), d);
        if (use & UseTri)  bTri.step (-1.0f - triOf (pr), d);
        if (use & UseSine) bSine.step (0.0f - sineOf (pr), d);
        if (use & UsePulse)
        {
            const float resetJump = pulseOf (0.0, duty) - pulseOf (pr, duty);
            bPulse.step (resetJump, d);
            pulseIssued += resetJump;
        }
        // ... and the change of slope it causes.
        if (use & UseTri)
        {
            const float triBefore = (float) ((pr < 0.5 ? 4.0 : -4.0) * inc);
            bTri.ramp ((float) (4.0 * inc) - triBefore, d);
        }
        if (use & UseSine)
        {
            const float sineBefore = (float) (kTwoPi * std::cos (kTwoPi * pr) * inc);
            bSine.ramp ((float) (kTwoPi * inc) - sineBefore, d);
        }

        segment (0.0, inc, tr, 1.0f, duty, pulseOn, wrapAt, use);
        p = wrap01 (inc * (double) d);
    }

    // A pulse edge that moved past the phase (audio-rate PWM) was not caught above: smooth it here, centred on the sample.
    const float pulseNow = pulseOf (p, duty);
    if (use & UsePulse)
    {
        const float residual = pulseNow - (lastPulse + pulseIssued);
        if (std::fabs (residual) > 0.5f) bPulse.step (residual, 0.5f);
    }
    lastPulse = pulseNow;
    pulseIssued = 0.0f;

    out.sine  = (use & UseSine)  ? bSine.push (sineOf (p)) : 0.0f;
    out.tri   = (use & UseTri)   ? bTri.push (triOf (p))   : 0.0f;
    out.saw   = (use & UseSaw)   ? bSaw.push (sawOf (p))   : 0.0f;
    out.pulse = (use & UsePulse) ? bPulse.push (pulseNow)  : 0.0f;
    lastUse = use;
    return wrapAt;
}

} // namespace tzulator
