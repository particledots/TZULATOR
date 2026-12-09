// Tzulator engine: the wavefolder, band-limited. Copied from COMPLICATOR (only the folder; its other stages are not
// needed here). Header only, no dependencies.
//
// The stage is a function f(x) with a known antiderivative F(x). "First-order antiderivative anti-aliasing" (ADAA)
// replaces f(x[n]) by the average of f over the straight line between the previous and the current input sample:
//
//        y[n] = (F(x[n]) - F(x[n-1])) / (x[n] - x[n-1])
//
// That is the output the stage would give if its input were a continuous signal, smoothed over one sample. The folds'
// sharp corners get rounded, so far less of their harmonics fold back into the audible range.
//
// The maths is done in double precision: the difference of two nearly equal F values would lose too much in float.

#pragma once
#include <cmath>

namespace tzulator
{
namespace nl
{
    // Triangle fold: f(x) = x while |x| <= 1, then mirrored back at +-1, again at +-3, and so on (period 4).
    // A sine of amplitude 1 passes through unchanged; louder inputs fold over.
    struct TriFold
    {
        static double f (double x)
        {
            double u = x + 1.0;
            u -= 4.0 * std::floor (u * 0.25);          // 0 <= u < 4
            const double v = u - 1.0;                   // -1 <= v < 3
            return v <= 1.0 ? v : 2.0 - v;
        }
        // Antiderivative. The area over one period is zero, so F is itself periodic (period 4).
        static double F (double x)
        {
            double u = x + 1.0;
            u -= 4.0 * std::floor (u * 0.25);
            const double v = u - 1.0;
            return v <= 1.0 ? 0.5 * v * v : 0.5 + 2.0 * (v - 1.0) - 0.5 * (v * v - 1.0);
        }
    };

    template <class Fn>
    struct Adaa1
    {
        double xp = 0.0, Fp = 0.0;

        void reset (double x = 0.0) { xp = x; Fp = Fn::F (x); }

        double next (double x)
        {
            const double Fx = Fn::F (x);
            const double dx = x - xp;
            const double y = (std::fabs (dx) < 1.0e-6) ? Fn::f (0.5 * (x + xp)) : (Fx - Fp) / dx;
            xp = x;
            Fp = Fx;
            return y;
        }
    };
} // namespace nl
} // namespace tzulator
