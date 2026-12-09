// Tzulator engine: the Source oscillator (the built-in second oscillator, only ever used as a modulation or sync
// source; never heard). Copied from Triune's Core, which is COMPLICATOR's Osc A (its "sawtooth core"). Original code.
//
// A phase rises from 0 to 1 and jumps back. Sine, triangle, ramp (rising sawtooth) and pulse (here always a square)
// are all read from that phase; 'use' says which of them anybody listens to. Every jump and corner is smoothed (see
// Blep.h). It runs at the oversampled rate, one per voice.

#pragma once
#include "Blep.h"

namespace tzulator
{
    struct CoreOut { float sine = 0, tri = 0, saw = 0, pulse = 0; };

    // Bits of the 'use' mask.
    enum { UseSine = 1, UseTri = 2, UseSaw = 4, UsePulse = 8, UseAll = 15 };

    class Core
    {
    public:
        void reset();

        // inc: phase change per (oversampled) sample; negative runs backwards (through-zero FM).
        // duty: 0..1. resetAt: < 0 for no hard sync in this sample, otherwise how long ago the reset happened (0..1).
        // Returns < 0, or how long ago the phase wrapped round (a new cycle: what soft sync listens to).
        // use: which outputs to compute (UseSine | ...); an output not computed comes out as 0.
        float process (double inc, float duty, float resetAt, CoreOut& out, int use = UseAll);

        double phase() const { return p; }

    private:
        void segment (double pa, double inc, float t0, float t1, float duty, bool pulseOn, float& wrapAt, int use);

        double p = 0.0;
        BlepOut bSine, bTri, bSaw, bPulse;
        // Audio-rate PWM can move the pulse edge past the phase without the phase crossing it. These two catch such
        // jumps: the pulse as the last sample saw it, and the sum of the jumps already smoothed this sample.
        float lastPulse = 1.0f, pulseIssued = 0.0f;
        int lastUse = UseAll;     // the outputs computed in the previous sample
    };
} // namespace tzulator
