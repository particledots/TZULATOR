// Tzulator engine: the module's one oscillator, an analog-style triangle core. Original code.
//
// The core is a "phase" that runs round from 0 to 1. The triangle rises while the phase is below one half and falls
// above it; every other wave is read from the same phase:
//   square    +1 while the triangle rises (phase below one half), -1 while it falls
//   triangle  -1 at phase 0, +1 at phase one half
//   sine      shaped from the triangle
//   saw       rises from -1 to +1 once a cycle. Split adds to its first half and takes away from its second half
//             (0 = a normal saw, one half = a half-height saw at double speed, 1 = shifted by half a cycle).
//             Its polarity can be turned over (the module does that while the FM input is below zero).
//
// The phase can run backwards (through-zero FM). Two things move it by force:
//   hard sync  the triangle jumps to 0 volts, then rises (Up), falls (Down) or goes on as before (Follow)
//   soft sync  the triangle turns round where it is: same height, opposite direction
//
// Every jump and corner is band-limited (Blep.h), whichever way the phase runs and also when sync moves it. All outputs
// run one (oversampled) sample late. (The running-position idea and the smoothed reset follow TONALATOR's core.)

#pragma once
#include "Blep.h"

namespace tzulator
{
    struct OscOut { float square = 0, saw = 0, tri = 0, sine = 0; };

    // One sample's events. Each "At" is < 0 for none, otherwise how long before the end of this sample it happened (0..1).
    struct OscEvents
    {
        float hardAt = -1.0f;   // hard sync
        int hardDir = 1;        // enum SyncDir (0 Up, 1 Follow, 2 Down)
        float softAt = -1.0f;   // soft sync / the Charge Direction button
        float polAt = -1.0f;    // the saw's polarity changes to 'pol'
        float pol = 1.0f;       // +1 or -1
    };

    class Osc
    {
    public:
        void reset();

        // inc: phase change per (oversampled) sample, -0.25..0.25. split: 0..1.5. needSine: the sine costs most, so
        // it is only worked out when somebody listens.
        void process (double inc, float split, const OscEvents& ev, bool needSine, OscOut& out);

        double phase() const { return p; }
        // +1 while the core runs forwards, -1 while it runs backwards (it keeps the last one while standing still).
        int direction() const { return dir; }
        float polarity() const { return pol; }

    private:
        void segment (double inc, float t0, float t1, float split);

        double p = 0.0;
        int dir = 1;
        float pol = 1.0f;
        bool sineWasOn = true;
        BlepOut bSquare, bSaw, bTri, bSine;
    };
} // namespace tzulator
