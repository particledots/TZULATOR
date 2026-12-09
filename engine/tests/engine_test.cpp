// Self-test for the Tzulator engine. Run automatically by the build; the build fails if any check fails.
// (The measuring helpers, and the pitch-rule, voice, level and preset checks, follow TESALATOR's self-test.)

#include "tzulator/Engine.h"
#include "tzulator/Presets.h"
#include "tzulator/Pitch.h"
#include "tzulator/Scales.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <functional>
#include <random>
#include <string>
#include <vector>

using namespace tzulator;

static int failures = 0;
static int checks = 0;

#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (! (cond)) {                                                    \
            std::printf ("FAIL line %d: %s   ", __LINE__, #cond);          \
            std::printf (__VA_ARGS__);                                     \
            std::printf ("\n");                                            \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

static const double kSr = 48000.0;
static const int kBlock = 256;
static const char* kOutName[kNumOutputs] = { "square", "saw", "triangle", "sine", "wave" };

// ------------------------------------------------------------------------------------------------ helpers

using Signal = std::function<float (double)>;       // the side chain as a function of time (seconds)

// Only output 'o' at full level, nothing patched, Drone (always sounding at the last note), gain 1 after Volume.
static Params solo (int o)
{
    Params p;
    for (float& m : p.level) m = 0.0f;
    p.level[o] = 1.0f;
    p.fmFrom = PatOff;
    p.fold = 0.0f;
    p.ampMode = AmpDrone;
    p.volume = std::sqrt (0.5f);
    return p;
}

// An engine with its own clock for the side chain, playing one note.
struct Player
{
    Engine e;
    long clock = 0;
    Signal sc;

    Player (const Params& p, int note, Signal side = {}, float vel = 1.0f) : sc (std::move (side))
    {
        e.setParams (p);
        e.prepare (kSr, kBlock);
        if (note >= 0) e.noteOn (note, vel);
    }
    std::vector<float> run (const Params& p, double seconds)
    {
        std::vector<float> out ((size_t) (seconds * kSr)), side ((size_t) kBlock);
        for (size_t pos = 0; pos < out.size(); pos += kBlock)
        {
            const int n = (int) std::min<size_t> (kBlock, out.size() - pos);
            float* ch[1] = { out.data() + pos };
            if (sc) for (int i = 0; i < n; ++i) side[(size_t) i] = sc ((double) (clock + i) / kSr);
            e.setParams (p);
            e.process (ch, 1, n, sc ? side.data() : nullptr);
            clock += n;
        }
        return out;
    }
};

static std::vector<float> renderNote (const Params& p, int note, double seconds, double skip = 0.25, float vel = 1.0f,
                                      const Signal& sc = {})
{
    Player pl (p, note, sc, vel);
    auto v = pl.run (p, seconds + skip);
    return std::vector<float> (v.begin() + (long) (skip * kSr), v.end());
}

static std::vector<float> render (Engine& e, const Params& p, double seconds)
{
    std::vector<float> out ((size_t) (seconds * kSr));
    for (size_t pos = 0; pos < out.size(); pos += kBlock)
    {
        const int n = (int) std::min<size_t> (kBlock, out.size() - pos);
        float* ch[1] = { out.data() + pos };
        e.setParams (p);
        e.process (ch, 1, n);
    }
    return out;
}

// The raw waves of one voice before the levels, as the panel's scopes see them (0..4 outputs, 5 the Source).
using Waves = std::vector<std::vector<float>>;
static Waves scopes (const Engine& e, int length)
{
    Waves v ((size_t) Engine::kNumScopes, std::vector<float> ((size_t) length));
    for (int k = 0; k < Engine::kNumScopes; ++k) e.scopeCopy (k, v[(size_t) k].data(), length);
    return v;
}
static Waves rawWaves (const Params& p, int note, const Signal& sc = {}, double skip = 0.8, int length = 4096)
{
    Player pl (p, note, sc);
    pl.e.setScopeActive (true);
    pl.run (p, skip + (double) length / kSr);
    return scopes (pl.e, length);
}

// Where the core is in its cycle (0..1), read back from the square and the triangle.
static double phaseOf (const Waves& w, size_t i)
{
    const double t = w[OutTri][i];
    return w[OutSquare][i] > 0.0f ? (t + 1.0) * 0.25 : (3.0 - t) * 0.25;
}
// Away from the edges and corners (where the band-limiting rounds them off).
static bool clearOfEdges (double ph, double margin = 0.03)
{
    return ph > margin && ph < 1.0 - margin && std::fabs (ph - 0.5) > margin;
}
// The largest difference between the saw and what it should be: polarity x (2 x phase - 1, split).
static double sawError (const Waves& w, double split, double pol)
{
    double worst = 0.0;
    for (size_t i = 0; i < w[0].size(); ++i)
    {
        const double ph = phaseOf (w, i);
        if (! clearOfEdges (ph)) continue;
        const double want = pol * (2.0 * ph - 1.0 + (ph < 0.5 ? split : -split));
        worst = std::max (worst, std::fabs (w[OutSaw][i] - want));
    }
    return worst;
}

static double risingCrossingsHz (const std::vector<float>& v)
{
    double mean = 0.0;
    for (float x : v) mean += x;
    mean /= (double) std::max<size_t> (1, v.size());
    int count = 0;
    double first = -1.0, last = -1.0;
    bool armed = false;
    for (size_t i = 1; i < v.size(); ++i)
    {
        if (v[i] < mean - 0.05) armed = true;
        if (armed && v[i - 1] < mean && v[i] >= mean)
        {
            const double t = (double) (i - 1) + (mean - v[i - 1]) / std::max (1.0e-12, (double) v[i] - v[i - 1]);
            if (first < 0.0) first = t;
            last = t;
            ++count;
            armed = false;
        }
    }
    if (count < 2) return 0.0;
    return (count - 1) * kSr / (last - first);
}

static void fft (std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * 3.14159265358979323846 / (double) len;
        const std::complex<double> wl (std::cos (ang), std::sin (ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w (1.0);
            for (size_t k = 0; k < len / 2; ++k)
            {
                auto u = a[i + k], t = a[i + k + len / 2] * w;
                a[i + k] = u + t;
                a[i + k + len / 2] = u - t;
                w *= wl;
            }
        }
    }
}

// Power NOT near a harmonic of f0 (aliasing and noise), relative to the power near the harmonics, in dB (20 Hz..20 kHz).
// (COMPLICATOR's measurement.)
static double aliasDb (const std::vector<float>& v, double f0)
{
    const size_t n = 32768;
    std::vector<std::complex<double>> a (n);
    for (size_t i = 0; i < n; ++i)
    {
        const double x = 2.0 * 3.14159265358979323846 * (double) i / (double) n;
        const double w = 0.35875 - 0.48829 * std::cos (x) + 0.14128 * std::cos (2.0 * x) - 0.01168 * std::cos (3.0 * x);
        a[i] = v[i] * w;
    }
    fft (a);
    double harm = 0.0, rest = 0.0;
    const double binHz = kSr / (double) n;
    for (size_t k = 1; k < n / 2; ++k)
    {
        const double f = (double) k * binHz;
        if (f < 20.0 || f > 20000.0) continue;
        const double pw = std::norm (a[k]);
        const double h = f / f0;
        const double dist = std::fabs (h - std::round (h)) * f0 / binHz;
        if (std::round (h) >= 1.0 && dist <= 6.0) harm += pw; else rest += pw;
    }
    return 10.0 * std::log10 ((rest + 1.0e-30) / (harm + 1.0e-30));
}

static double peak (const std::vector<float>& v)
{
    double m = 0.0;
    for (float s : v) m = std::max (m, (double) std::fabs (s));
    return m;
}
static double rms (const std::vector<float>& v, size_t from = 0, size_t to = ~(size_t) 0)
{
    to = std::min (to, v.size());
    double s = 0.0;
    for (size_t i = from; i < to; ++i) s += (double) v[i] * v[i];
    return std::sqrt (s / (double) std::max<size_t> (1, to - from));
}
static double mean (const std::vector<float>& v)
{
    double s = 0.0;
    for (float x : v) s += x;
    return s / (double) std::max<size_t> (1, v.size());
}
static double maxStep (const std::vector<float>& v, size_t from = 1, size_t to = ~(size_t) 0)
{
    to = std::min (to, v.size());
    double m = 0.0;
    for (size_t i = std::max<size_t> (from, 1); i < to; ++i) m = std::max (m, (double) std::fabs (v[i] - v[i - 1]));
    return m;
}
static bool finite (const std::vector<float>& v)
{
    for (float x : v) if (! std::isfinite (x)) return false;
    return true;
}
// The repetition rate, from the autocorrelation peak with parabolic interpolation (accurate to a fraction of a sample).
static double fundamentalHz (const std::vector<float>& v, double lo, double hi)
{
    const size_t n = std::min<size_t> (v.size(), 24000);
    const int minLag = (int) (kSr / hi), maxLag = (int) (kSr / lo) + 1;
    std::vector<double> ac ((size_t) maxLag + 2, 0.0);
    double best = -1.0e30;
    for (int lag = minLag - 1; lag <= maxLag + 1; ++lag)
    {
        double sum = 0.0;
        for (size_t i = 0; i + (size_t) lag < n; ++i) sum += (double) v[i] * v[i + (size_t) lag];
        ac[(size_t) lag] = sum / (double) (n - (size_t) lag);
    }
    int bestLag = minLag;
    for (int lag = minLag; lag <= maxLag; ++lag) if (ac[(size_t) lag] > best) { best = ac[(size_t) lag]; bestLag = lag; }
    const double a = ac[(size_t) bestLag - 1], b = ac[(size_t) bestLag], c = ac[(size_t) bestLag + 1];
    const double denom = a - 2.0 * b + c;
    const double off = std::fabs (denom) > 1.0e-30 ? 0.5 * (a - c) / denom : 0.0;
    return kSr / ((double) bestLag + off);
}

static double hz (double note) { return 440.0 * std::pow (2.0, (note - 69.0) / 12.0); }
static double dB (double ratio) { return 20.0 * std::log10 (std::max (ratio, 1.0e-12)); }

// How strong the component at 'f' is (amplitude), by correlating with a sine and a cosine under a Hann window.
static double component (const std::vector<float>& v, double f)
{
    double a = 0.0, b = 0.0, w = 0.0;
    const size_t n = v.size();
    for (size_t i = 0; i < n; ++i)
    {
        const double h = 0.5 - 0.5 * std::cos (6.283185307179586 * (double) i / (double) n);
        const double x = 6.283185307179586 * f * (double) i / kSr;
        a += h * v[i] * std::cos (x);
        b += h * v[i] * std::sin (x);
        w += h;
    }
    return 2.0 * std::sqrt (a * a + b * b) / w;
}

static double difference (const std::vector<float>& a, const std::vector<float>& b)
{
    double s = 0.0, t = 0.0;
    for (size_t i = 0; i < std::min (a.size(), b.size()); ++i)
    {
        s += ((double) a[i] - b[i]) * ((double) a[i] - b[i]);
        t += (double) b[i] * b[i];
    }
    return std::sqrt (s / std::max (t, 1.0e-20));
}

static void testPitchRules()
{
    using namespace pitch;
    CHECK (quantize (5.3f, SnapOff, 0, 0, 60) == 5.3f, "snap off keeps the value");
    CHECK (quantize (5.3f, SnapSemitones, 0, 0, 60) == 5.0f, "semitones");
    CHECK (quantize (-5.6f, SnapSemitones, 0, 0, 60) == -6.0f, "semitones negative");
    CHECK (quantize (9.0f, SnapSteps, 0, 0, 60) == 7.0f, "steps: 9 -> 7");
    CHECK (quantize (10.0f, SnapSteps, 0, 0, 60) == 12.0f, "steps: 10 -> 12");
    CHECK (quantize (47.0f, SnapSteps, 0, 0, 60) == 48.0f, "steps: 47 -> 48");
    CHECK (quantize (99.0f, SnapOff, 0, 0, 60) == 48.0f, "clamped to +48");
    CHECK (quantize (1.0f, SnapOff, 1, 0, 60) == 0.0f, "major C, +1 -> 0 (got %g)", quantize (1.0f, SnapOff, 1, 0, 60));
    CHECK (quantize (1.2f, SnapOff, 1, 0, 60) == 2.0f, "major C, +1.2 -> 2");
    CHECK (quantize (6.0f, SnapSemitones, 1, 0, 60) == 5.0f, "major C, F# -> F (tie toward 0)");
    CHECK (quantize (0.2f, SnapSemitones, 1, 0, 61) == 0.0f, "played note itself always allowed");
    CHECK (quantize (12.0f, SnapSemitones, 1, 0, 61) == 12.0f, "octave of the played note allowed");
    CHECK (quantize (3.4f, SnapSemitones, 1, 2, 62) == 4.0f, "D major: +3.4 -> +4 (F#)");
    CHECK (scales::kNumScales == 28, "28 scales");

    // Snap / Scale through the engine: Coarse +5.4, Snap Semitones, plays note + 5
    Params p = solo (OutTri);
    p.coarse = 5.4f;
    p.snap = pitch::SnapSemitones;
    auto v = renderNote (p, 57, 1.0);
    CHECK (std::fabs (risingCrossingsHz (v) - hz (62)) < 0.3, "Snap Semitones: %.2f Hz, expected %.2f", risingCrossingsHz (v), hz (62));
    p.snap = 0; p.scale = 1; p.coarse = 6.0f;      // A + 6 = D#: not in C major; nearest allowed: +5 (D)
    v = renderNote (p, 57, 1.0);
    CHECK (std::fabs (risingCrossingsHz (v) - hz (62)) < 0.3, "Scale: %.2f Hz, expected %.2f", risingCrossingsHz (v), hz (62));
    p.scale = 0; p.snap = pitch::SnapSemitones; p.coarse = 0.0f; p.fine = 0.5f;
    v = renderNote (p, 57, 1.0);
    CHECK (std::fabs (risingCrossingsHz (v) - hz (57.5)) < 0.3, "Fine untouched by Snap: %.2f Hz, expected %.2f", risingCrossingsHz (v), hz (57.5));
}

// ------------------------------------------------------------------------------------------------ pitch

static void testFrequencies()
{
    // All five outputs play the note
    for (int o = 0; o < kNumOutputs; ++o)
        for (int note : { 33, 57, 81, 93 })
        {
            Params p = solo (o);
            const double got = fundamentalHz (renderNote (p, note, 0.6), hz (note) * 0.75, hz (note) * 1.4);
            CHECK (std::fabs (got / hz (note) - 1.0) < 0.004, "%s, note %d: %.2f Hz, expected %.2f", kOutName[o], note, got, hz (note));
        }
    // Over the whole keyboard the triangle is in tune to within 1 cent
    {
        double worst = 0.0;
        for (int note = 24; note <= 96; note += 3)
        {
            const double got = risingCrossingsHz (renderNote (solo (OutTri), note, 2.0));
            worst = std::max (worst, std::fabs (1200.0 * std::log2 (got / hz (note))));
        }
        std::printf ("tracking, C1 to C7: worst %.3f cent\n", worst);
        CHECK (worst < 1.0, "tracking: %.3f cent out", worst);
    }
    // Coarse and Fine; pitch bend
    {
        Params p = solo (OutSine);
        p.coarse = -12.0f; p.fine = 0.25f;
        const double got = risingCrossingsHz (renderNote (p, 69, 1.0));
        CHECK (std::fabs (got - hz (57.25)) < 0.3, "Coarse -12, Fine +0.25: %.2f Hz", got);
        p = solo (OutSine);
        Player pl (p, 57);
        pl.e.pitchBend (2.0f);
        pl.run (p, 0.2);
        auto v = pl.run (p, 0.6);
        CHECK (std::fabs (risingCrossingsHz (v) - hz (59)) < 0.3, "bend +2: %.2f Hz", risingCrossingsHz (v));
    }
    // The LFO switch: 7 octaves down, and never faster than 220 Hz
    {
        Params p = solo (OutSine);
        p.lfoMode = true;
        const double got = risingCrossingsHz (renderNote (p, 81, 4.0, 1.0));
        CHECK (std::fabs (got - 880.0 / 128.0) < 0.02, "LFO mode, A5: %.3f Hz, expected %.3f", got, 880.0 / 128.0);
        p.coarse = 48.0f;
        const double top = risingCrossingsHz (renderNote (p, 127, 2.0, 0.5));
        CHECK (std::fabs (top - std::min (220.0, hz (127 + 48) / 128.0)) < 0.3, "LFO mode, top: %.2f Hz", top);
    }
    // The Source oscillator: its ratio, Fine, and Keys; Coarse does not move it
    {
        auto sourceHz = [] (const Params& p, int note)
        {
            const auto w = rawWaves (p, note, {}, 0.3);
            return risingCrossingsHz (w[(size_t) Engine::kScopeSource]);
        };
        for (int wave = 0; wave < 4; ++wave)
        {
            Params p; p.srcWave = wave;
            CHECK (std::fabs (sourceHz (p, 69) - 440.0) < 0.8, "Source wave %d at ratio 1: %.2f Hz", wave, sourceHz (p, 69));
        }
        Params p; p.srcRatio = 7;
        CHECK (std::fabs (sourceHz (p, 69) - 1320.0) < 2.0, "Source ratio 3: %.2f Hz", sourceHz (p, 69));
        p.srcRatio = kRatioOne; p.coarse = 7.0f;
        CHECK (std::fabs (sourceHz (p, 69) - 440.0) < 0.8, "Coarse does not move the Source: %.2f Hz", sourceHz (p, 69));
        p.coarse = 0.0f; p.srcFine = 1.0f;
        CHECK (std::fabs (sourceHz (p, 69) - hz (70)) < 0.8, "Source Fine +1: %.2f Hz", sourceHz (p, 69));
        p.srcFine = 0.0f; p.srcKeys = false;
        CHECK (std::fabs (sourceHz (p, 81) - hz (48)) < 0.8, "Source off the keys: %.2f Hz, expected %.2f", sourceHz (p, 81), hz (48));
    }
    // Other project sample rates
    for (double rate : { 44100.0, 96000.0 })
    {
        Params p = solo (OutSine);
        Engine e;
        e.setParams (p);
        e.prepare (rate, kBlock);
        e.noteOn (69, 1.0f);
        std::vector<float> v ((size_t) (1.2 * rate));
        for (size_t pos = 0; pos + kBlock <= v.size(); pos += kBlock) { float* ch[1] = { v.data() + pos }; e.process (ch, 1, kBlock); }
        std::vector<float> w (v.begin() + (long) (0.2 * rate), v.begin() + (long) (1.1 * rate));
        const double got = risingCrossingsHz (w) * rate / kSr;
        CHECK (std::fabs (got - 440.0) < 0.3, "%.0f Hz project: %.2f Hz", rate, got);
    }
    // Glide
    {
        Params p = solo (OutSine);
        p.glide = 0.8f;                  // about half a second
        Player pl (p, 57);
        pl.run (p, 0.3);
        pl.e.noteOn (69, 1.0f);
        const double a = risingCrossingsHz (pl.run (p, 0.1));
        pl.run (p, 2.0);
        const double b = risingCrossingsHz (pl.run (p, 0.6));
        CHECK (a > 220.5 && a < 380.0, "gliding: %.1f Hz soon after the new note", a);
        CHECK (std::fabs (b - 440.0) < 0.5, "glide arrived: %.2f Hz", b);
    }
}

// ------------------------------------------------------------------------------------------------ waves and Split

static void testWaves()
{
    // Square, triangle, sine and saw against the core's own position
    {
        const auto w = rawWaves (solo (OutSaw), 45);
        double sineWorst = 0.0, triPeak = 0.0;
        for (size_t i = 0; i < w[0].size(); ++i)
        {
            const double ph = phaseOf (w, i);
            if (clearOfEdges (ph)) sineWorst = std::max (sineWorst, std::fabs (w[OutSine][i] + std::cos (6.283185307179586 * ph)));
            triPeak = std::max (triPeak, (double) std::fabs (w[OutTri][i]));
        }
        CHECK (sineWorst < 0.01 && triPeak > 0.98 && triPeak <= 1.001, "sine shaped from the triangle (%.4f), triangle peak %.3f", sineWorst, triPeak);
        CHECK (sawError (w, 0.0, 1.0) < 0.01, "Split 0 is a plain rising saw (%.4f)", sawError (w, 0.0, 1.0));
    }
    // Split: every position is the saw plus the knob in its first half and minus it in its second half
    for (float split : { 0.25f, 0.5f, 0.75f, 1.0f })
    {
        Params p = solo (OutSaw);
        p.split = split;
        const auto w = rawWaves (p, 45);
        CHECK (sawError (w, split, 1.0) < 0.01, "Split %.2f: shape (%.4f)", split, sawError (w, split, 1.0));
    }
    // ... so the middle is a half-height saw at double speed, and the end is a saw shifted by half a cycle
    {
        Params p = solo (OutSaw);
        p.split = 0.5f;
        const auto half = renderNote (p, 57, 0.8);
        CHECK (std::fabs (fundamentalHz (half, 300.0, 700.0) - 440.0) < 1.5, "Split half: double speed (%.1f Hz)", fundamentalHz (half, 300.0, 700.0));
        const auto full = renderNote (solo (OutSaw), 57, 0.8);
        p.split = 1.0f;
        const auto shifted = renderNote (p, 57, 0.8);
        CHECK (std::fabs (rms (half) / rms (full) - 0.5) < 0.03, "Split half: half height (%.3f)", rms (half) / rms (full));
        CHECK (std::fabs (rms (shifted) / rms (full) - 1.0) < 0.03 && std::fabs (fundamentalHz (shifted, 150.0, 330.0) - 220.0) < 0.8,
               "Split full: a saw again at the note (%.1f Hz)", fundamentalHz (shifted, 150.0, 330.0));
        const double a1 = component (full, 220.0), a2 = component (full, 440.0), b1 = component (shifted, 220.0), b2 = component (shifted, 440.0);
        CHECK (std::fabs (b1 / a1 - 1.0) < 0.02 && std::fabs (b2 / a2 - 1.0) < 0.02, "same harmonics, shifted in time");
    }
    // Wavefold: at the bottom the triangle passes unchanged; higher folds it more; near the top it gets up to 1.4x louder
    {
        Params p = solo (OutWave);
        const auto w0 = rawWaves (p, 45);
        CHECK (difference (w0[OutWave], w0[OutTri]) < 0.02, "Wavefold 0 = triangle (difference %.4f)", difference (w0[OutWave], w0[OutTri]));
        int previous = 0;
        for (float fold : { 0.0f, 0.3f, 0.6f, 1.0f })
        {
            p.fold = fold;
            const auto w = rawWaves (p, 45);
            int turns = 0;
            for (size_t i = 2; i < w[OutWave].size(); ++i)
                if ((w[OutWave][i] - w[OutWave][i - 1]) * (w[OutWave][i - 1] - w[OutWave][i - 2]) < 0.0f) ++turns;
            CHECK (turns > previous, "Wavefold %.1f: more folds (%d turns)", fold, turns);
            previous = turns;
            double top = 0.0;
            for (float x : w[OutWave]) top = std::max (top, (double) std::fabs (x));
            const double want = fold < 0.7f ? 1.0 : 1.4;
            CHECK (std::fabs (top - want) < 0.06, "Wavefold %.1f: height %.2f (expected %.2f)", fold, top, want);
        }
    }
}

// ------------------------------------------------------------------------------------------------ CV input

static void testCv()
{
    auto level = [] (float volts) { return [volts] (double) { return volts; }; };
    Params p = solo (OutWave);
    p.cvFrom = PatSidechain; p.cvAmount = 1.0f;
    // A full negative signal mutes the wave output when the fader is below 90 %, and not above
    p.fold = 0.8f;
    const double muted = peak (renderNote (p, 57, 0.4, 0.4, 1.0f, level (-1.0f)));
    const double open = peak (renderNote (p, 57, 0.4, 0.4, 1.0f, level (0.0f)));
    p.fold = 0.95f;
    const double top = peak (renderNote (p, 57, 0.4, 0.4, 1.0f, level (-1.0f)));
    CHECK (muted < 1.0e-5 && open > 0.2 && top > 0.2, "negative CV mutes below 90%%: %.6f muted, %.2f without CV, %.2f at 95%%", muted, open, top);
    // A positive signal moves the fader up, past the end of its travel
    p.fold = 0.5f;
    const auto pushed = rawWaves (p, 45, level (0.5f));
    Params same = solo (OutWave);
    same.fold = 0.95f;
    CHECK (difference (pushed[OutWave], rawWaves (same, 45)[OutWave]) < 0.03, "CV +0.5 moves the fader from 50%% to 95%%");
    p.fold = 1.0f;
    same.fold = 1.0f;
    const auto past = rawWaves (p, 45, level (1.0f));
    CHECK (difference (past[OutWave], rawWaves (same, 45)[OutWave]) > 0.3, "CV pushes past the top of the fader");
    // CV amount 0: the input does nothing
    p.cvAmount = 0.0f; p.fold = 0.4f; same.fold = 0.4f;
    CHECK (difference (rawWaves (p, 45, level (-1.0f))[OutWave], rawWaves (same, 45)[OutWave]) < 1.0e-6, "CV amount 0 changes nothing");
    // Switch on Split: the same signal moves the Split instead, and leaves the fold alone
    p = solo (OutSaw);
    p.cvFrom = PatSidechain; p.cvAmount = 1.0f; p.cvDest = CvSplit; p.split = 0.2f; p.fold = 0.4f;
    CHECK (sawError (rawWaves (p, 45, level (0.3f)), 0.5, 1.0) < 0.01, "CV +0.3 moves Split from 0.2 to 0.5");
    CHECK (sawError (rawWaves (p, 45, level (-1.0f)), 0.0, 1.0) < 0.01, "CV cannot push Split below 0");
    CHECK (sawError (rawWaves (p, 45, level (1.0f)), 1.2, 1.0) < 0.01, "CV can push Split past 100%%");
    same = solo (OutSaw); same.fold = 0.4f;
    CHECK (difference (rawWaves (p, 45, level (-1.0f))[OutWave], rawWaves (same, 45)[OutWave]) < 1.0e-6, "Split mode leaves the wavefolder alone");
}

// ------------------------------------------------------------------------------------------------ through-zero FM

static void testThroughZero()
{
    auto level = [] (float volts) { return [volts] (double) { return volts; }; };
    Params p = solo (OutTri);
    p.fmFrom = PatSidechain; p.fmCoupling = FmDc; p.fmDepth = 1.0f;

    // A steady -0.5 at full depth asks for -1.5 times the frequency: through-zero plays it backwards
    {
        const auto v = renderNote (p, 45, 1.0, 0.5, 1.0f, level (-0.5f));
        CHECK (std::fabs (risingCrossingsHz (v) - 165.0) < 0.5, "through-zero: %.1f Hz (1.5 x 110)", risingCrossingsHz (v));
        Player pl (p, 45, level (-0.5f));
        pl.e.setScopeActive (true);
        pl.run (p, 0.5);
        pl.e.takeCoreDirections();
        pl.run (p, 0.1);
        const int dirs = pl.e.takeCoreDirections();
        CHECK (dirs == 2, "the core is running backwards (%d)", dirs);
        const auto w = scopes (pl.e, 4096);
        int wrong = 0;
        for (size_t i = 1; i < w[0].size(); ++i)
        {
            const double ph = phaseOf (w, i);
            if (! clearOfEdges (ph)) continue;
            const double slope = (double) w[OutTri][i] - w[OutTri][i - 1];
            if ((w[OutSquare][i] > 0.0f && slope > 0.0) || (w[OutSquare][i] < 0.0f && slope < 0.0)) ++wrong;
        }
        CHECK (wrong == 0, "backwards: the triangle falls while the square is high (%d samples wrong)", wrong);
    }
    // ... and Trad stops at 0 Hz
    {
        Params t = p;
        t.fmMode = FmTrad;
        const auto v = renderNote (t, 45, 1.0, 0.5, 1.0f, level (-0.5f));
        const double moved = rms (v);
        CHECK (moved < 0.01, "Trad: stopped (what is left after the DC filter: %.4f rms)", moved);
        const auto half = renderNote (t, 45, 1.0, 0.5, 1.0f, level (-0.1f));
        CHECK (std::fabs (risingCrossingsHz (half) - 55.0) < 0.4, "Trad above zero: %.1f Hz (half of 110)", risingCrossingsHz (half));
    }
    // Passing through 0 Hz: a slow 20 Hz sine swings the frequency from -1 to +3 times. The core's position, read back
    // sample by sample, follows it, forwards and backwards, with no jump
    {
        const Signal sine = [] (double t) { return (float) (0.4 * std::sin (6.283185307179586 * 20.0 * t)); };
        Player pl (p, 57, sine);
        pl.e.setScopeActive (true);
        pl.run (p, 0.5);
        pl.e.takeCoreDirections();
        pl.run (p, 0.1);
        CHECK (pl.e.takeCoreDirections() == 3, "the core runs both ways");
        const auto w = scopes (pl.e, 4096);
        const long end = pl.clock;
        double bestErr = 1.0e9;
        for (int lag = 0; lag <= 6; ++lag)
        {
            double err = 0.0;
            for (size_t i = 1; i < w[0].size(); ++i)
            {
                double d = phaseOf (w, i) - phaseOf (w, i - 1);
                d -= std::round (d);
                const double t = (double) (end - 4096 + (long) i - lag) / kSr;
                const double want = 220.0 * (1.0 + 5.0 * 0.4 * std::sin (6.283185307179586 * 20.0 * t)) / kSr;
                if (! clearOfEdges (phaseOf (w, i), 0.05) || ! clearOfEdges (phaseOf (w, i - 1), 0.05)) continue;
                err = std::max (err, std::fabs (d - want));
            }
            bestErr = std::min (bestErr, err);
        }
        std::printf ("through zero: the core's step, sample by sample, is within %.5f of the asked one (full step 0.0138)\n", bestErr);
        CHECK (bestErr < 0.0008, "through zero follows the asked frequency (%.5f)", bestErr);
    }
    // Through-zero keeps the pitch; Trad (which cannot go below zero) pulls it up
    {
        Params f = solo (OutSine);
        f.fmFrom = PatSource; f.fmDepth = 0.55f;      // +-1.5 times
        const auto tz = renderNote (f, 45, 1.0, 0.5);
        f.fmMode = FmTrad;
        const auto trad = renderNote (f, 45, 1.0, 0.5);
        CHECK (std::fabs (fundamentalHz (tz, 80.0, 150.0) - 110.0) < 0.3, "through-zero FM from a sine keeps the pitch (%.2f Hz)", fundamentalHz (tz, 80.0, 150.0));
        CHECK (std::fabs (fundamentalHz (trad, 80.0, 150.0) - 110.0) > 1.0, "Trad moves it (%.2f Hz)", fundamentalHz (trad, 80.0, 150.0));
        CHECK (difference (trad, tz) > 0.2, "Trad and through-zero sound different");
        f.fmMode = FmThroughZero; f.fmDepth = 0.0f;
        CHECK (difference (renderNote (f, 45, 0.5), renderNote (solo (OutSine), 45, 0.5)) == 0.0, "FM depth 0 changes nothing but the saw");
    }
}

// ------------------------------------------------------------------------------------------------ AC / DC coupling

static void testCoupling()
{
    auto level = [] (float volts) { return [volts] (double) { return volts; }; };
    Params p = solo (OutTri);
    p.fmFrom = PatSidechain; p.fmDepth = 1.0f; p.fmCoupling = FmDc;
    const double dc = risingCrossingsHz (renderNote (p, 45, 1.0, 1.0, 1.0f, level (0.2f)));
    p.fmCoupling = FmAc;
    const double ac = risingCrossingsHz (renderNote (p, 45, 1.0, 1.0, 1.0f, level (0.2f)));
    std::printf ("an offset of 0.2 in the FM input: DC coupled %.2f Hz, AC coupled %.2f Hz (note 110 Hz)\n", dc, ac);
    CHECK (std::fabs (dc - 220.0) < 0.5, "DC keeps the offset: the pitch doubles (%.2f)", dc);
    CHECK (std::fabs (ac - 110.0) < 0.3, "AC removes the offset (%.2f)", ac);
    // An audio-rate signal passes both ways alike
    {
        const Signal tone = [] (double t) { return (float) (0.1 * std::sin (6.283185307179586 * 100.0 * t)); };
        Params s = solo (OutSine);
        s.fmFrom = PatSidechain; s.fmDepth = 1.0f;
        const auto a = renderNote (s, 57, 1.0, 1.0, 1.0f, tone);
        s.fmCoupling = FmDc;
        const auto d = renderNote (s, 57, 1.0, 1.0, 1.0f, tone);
        for (double f : { 120.0, 220.0, 320.0 })
            CHECK (std::fabs (component (a, f) - component (d, f)) < 0.01, "AC and DC at 100 Hz: component at %.0f Hz %.3f vs %.3f", f, component (a, f), component (d, f));
    }
    // DC + through-zero with nothing patched: the FM knob raises the pitch, up to an octave (manual, page 9)
    {
        Params n = solo (OutTri);
        n.fmCoupling = FmDc; n.fmDepth = 1.0f;
        const double full = risingCrossingsHz (renderNote (n, 45, 1.0));
        n.fmDepth = 0.5f;
        const double half = risingCrossingsHz (renderNote (n, 45, 1.0));
        n.fmDepth = 1.0f; n.fmCoupling = FmAc;
        const double inAc = risingCrossingsHz (renderNote (n, 45, 1.0));
        n.fmCoupling = FmDc; n.fmMode = FmTrad;
        const double inTrad = risingCrossingsHz (renderNote (n, 45, 1.0));
        CHECK (std::fabs (full - 220.0) < 0.5 && std::fabs (half - 137.5) < 0.4, "knob raises the pitch: %.1f and %.1f Hz", full, half);
        CHECK (std::fabs (inAc - 110.0) < 0.3 && std::fabs (inTrad - 110.0) < 0.3, "not in AC (%.1f) or Trad (%.1f)", inAc, inTrad);
    }
}

// ------------------------------------------------------------------------------------------------ saw polarity

static void testSawPolarity()
{
    auto level = [] (float volts) { return [volts] (double) { return volts; }; };
    Params p = solo (OutSaw);
    p.fmFrom = PatSidechain; p.fmCoupling = FmDc;        // the FM knob stays at 0
    CHECK (sawError (rawWaves (p, 45, level (-0.5f)), 0.0, -1.0) < 0.01, "FM input below zero turns the saw over");
    CHECK (sawError (rawWaves (p, 45, level (0.5f)), 0.0, 1.0) < 0.01, "above zero it is the right way up");
    p.split = 0.5f;
    CHECK (sawError (rawWaves (p, 45, level (-0.5f)), 0.5, -1.0) < 0.01, "the split saw turns over too");
    p.split = 0.0f; p.fmCoupling = FmAc;
    CHECK (sawError (rawWaves (p, 45, level (-0.5f), 1.5), 0.0, 1.0) < 0.01, "AC: a steady voltage is removed, the saw comes back");
    // The other outputs are not turned over
    p.fmCoupling = FmDc;
    {
        const auto a = rawWaves (p, 45, level (-0.5f)), b = rawWaves (solo (OutSaw), 45);
        CHECK (difference (a[OutTri], b[OutTri]) < 1.0e-6 && difference (a[OutSquare], b[OutSquare]) < 1.0e-6
                   && difference (a[OutSine], b[OutSine]) < 1.0e-6, "triangle, square and sine stay as they are");
    }
    // A slow bipolar LFO turns it over and back
    {
        Params l = solo (OutSaw);
        l.fmFrom = PatLfo; l.fmCoupling = FmDc; l.lfoWave = LfoSquare; l.lfoRate = 4.0f;
        const auto a = renderNote (l, 45, 1.0), b = renderNote (solo (OutSaw), 45, 1.0);
        int pos = 0, neg = 0;
        for (size_t at = 0; at + 2400 <= a.size(); at += 2400)
        {
            double dot = 0.0, n = 0.0;
            for (size_t i = at; i < at + 2400; ++i) { dot += (double) a[i] * b[i]; n += (double) b[i] * b[i]; }
            if (dot > 0.8 * n) ++pos;
            if (dot < -0.8 * n) ++neg;
        }
        CHECK (pos >= 5 && neg >= 5, "LFO: %d stretches the right way up, %d turned over", pos, neg);
    }
}

// ------------------------------------------------------------------------------------------------ sync

// Where the Source saw jumps down: its new cycle, which is the sync pulse.
static std::vector<size_t> pulses (const Waves& w)
{
    std::vector<size_t> at;
    const auto& s = w[(size_t) Engine::kScopeSource];
    for (size_t i = 8; i + 8 < s.size(); ++i)
        if (s[i] - s[i - 1] < -1.0f) at.push_back (i);
    return at;
}
static int slopeSign (const std::vector<float>& v, size_t from) { return v[from + 1] > v[from] ? 1 : -1; }

static void testHardSync()
{
    auto level = [] (float volts) { return [volts] (double) { return volts; }; };
    Params p = solo (OutTri);
    p.syncFrom = SyncSource; p.srcWave = SourceSaw; p.coarse = 17.0f;
    const char* names[3] = { "Up", "Follow", "Down" };
    for (int backwards = 0; backwards < 2; ++backwards)
    {
        Params q = p;
        Signal sc;
        if (backwards) { q.fmFrom = PatSidechain; q.fmCoupling = FmDc; q.fmDepth = 1.0f; sc = level (-0.4f); }   // -1 x: backwards
        for (int dir = SyncUp; dir <= SyncDown; ++dir)
        {
            q.syncDir = dir;
            const auto w = rawWaves (q, 45, sc);
            const auto at = pulses (w);
            int up = 0, down = 0, kept = 0, away = 0;
            for (size_t i : at)
            {
                if (std::fabs (w[OutTri][i + 2]) > 0.2f) ++away;
                const int after = slopeSign (w[OutTri], i + 2), before = slopeSign (w[OutTri], i - 4);
                (after > 0 ? up : down) += 1;
                if (after == before) ++kept;
            }
            CHECK (at.size() >= 6 && away == 0, "%s%s: %d resets, %d not at 0 volts", names[dir], backwards ? " backwards" : "", (int) at.size(), away);
            if (dir == SyncUp)     CHECK (down == 0, "Up%s: rises after every reset (%d fell)", backwards ? ", running backwards" : "", down);
            if (dir == SyncDown)   CHECK (up == 0, "Down%s: falls after every reset (%d rose)", backwards ? ", running backwards" : "", up);
            if (dir == SyncFollow) CHECK (kept >= (int) at.size() - 1, "Follow%s: keeps its direction (%d of %d)", backwards ? " backwards" : "", kept, (int) at.size());
        }
    }
    // Locked to the pulse, from each place it can come from
    {
        Params s = solo (OutTri);
        s.coarse = 17.0f; s.syncDir = SyncUp;
        const Signal tone = [] (double t) { return (float) std::sin (6.283185307179586 * 165.0 * t); };
        const double free = risingCrossingsHz (renderNote (s, 45, 1.0));
        CHECK (std::fabs (free - hz (62)) < 0.4, "free: %.2f Hz", free);
        s.syncFrom = SyncSidechain;
        const double fromSide = fundamentalHz (renderNote (s, 45, 1.0, 0.5, 1.0f, tone), 100.0, 400.0);
        CHECK (std::fabs (fromSide - 165.0) < 0.4, "hard sync from the side chain: %.2f Hz", fromSide);
        CHECK (std::fabs (risingCrossingsHz (renderNote (s, 45, 1.0)) - free) < 0.4, "no side chain signal: free");
        s.syncFrom = SyncSource;
        const double fromSource = fundamentalHz (renderNote (s, 45, 1.0), 80.0, 250.0);
        CHECK (std::fabs (fromSource - 110.0) < 0.4, "hard sync from the Source: %.2f Hz", fromSource);
        s.syncFrom = SyncLfo; s.lfoRate = 30.0f;
        const double fromLfo = fundamentalHz (renderNote (s, 45, 2.0), 22.0, 45.0);
        CHECK (std::fabs (fromLfo - 30.0) < 0.2, "hard sync from the LFO: %.2f Hz", fromLfo);
        // The Signal Router: the positive half of the FM signal, squared up, even with the FM knob at 0
        s.syncFrom = SyncOff; s.router = RouterSync; s.fmFrom = PatSidechain;
        const double byRouter = fundamentalHz (renderNote (s, 45, 1.0, 0.5, 1.0f, tone), 100.0, 400.0);
        CHECK (std::fabs (byRouter - 165.0) < 0.4, "Router to sync: %.2f Hz", byRouter);
        s.router = RouterOff;
        CHECK (std::fabs (risingCrossingsHz (renderNote (s, 45, 1.0, 0.5, 1.0f, tone)) - free) < 0.4, "Router off: no sync");
        s.router = RouterSync; s.syncFrom = SyncSource;
        const double patched = fundamentalHz (renderNote (s, 45, 1.0, 0.5, 1.0f, tone), 80.0, 250.0);
        CHECK (std::fabs (patched - 110.0) < 0.4, "a lead in the sync input replaces the router (%.2f Hz)", patched);
    }
}

static void testSoftSync()
{
    Params p = solo (OutTri);
    p.softFrom = SyncSource; p.srcWave = SourceSaw; p.coarse = 4.3f;
    {
        const auto w = rawWaves (p, 45);
        const auto at = pulses (w);
        int turned = 0, counted = 0, jumped = 0;
        for (size_t i : at)
        {
            if (std::fabs (w[OutTri][i]) > 0.85f) continue;          // (too near a corner to read the slope)
            ++counted;
            if (slopeSign (w[OutTri], i - 4) != slopeSign (w[OutTri], i + 2)) ++turned;
            if (std::fabs (w[OutTri][i + 2] - w[OutTri][i - 3]) > 0.2f) ++jumped;
        }
        CHECK (counted >= 4 && turned == counted, "soft sync turns the triangle round (%d of %d)", turned, counted);
        CHECK (jumped == 0, "... without moving it (%d jumps)", jumped);
    }
    // From the side chain and the LFO too
    {
        Params s = solo (OutTri);
        const Signal tone = [] (double t) { return (float) std::sin (6.283185307179586 * 165.0 * t); };
        s.softFrom = SyncSidechain; s.coarse = 7.0f;
        Params f = s; f.softFrom = SyncOff;
        CHECK (difference (renderNote (s, 45, 0.5, 0.25, 1.0f, tone), renderNote (f, 45, 0.5)) > 0.3, "soft sync from the side chain");
        s.softFrom = SyncLfo; s.lfoRate = 30.0f;
        CHECK (difference (renderNote (s, 45, 0.5), renderNote (f, 45, 0.5)) > 0.3, "soft sync from the LFO");
    }
    // The Charge Direction button: each press turns the core round once; holding and letting go do nothing
    {
        const Params off = solo (OutTri);
        Params on = off; on.reverse = true;
        Player normal (off, 45), held (off, 45), tapped (off, 45);
        normal.e.setScopeActive (true); held.e.setScopeActive (true);
        normal.run (off, 0.2037); held.run (off, 0.2037); tapped.run (off, 0.2037);     // (not at a corner of the triangle)
        const double blk = (double) kBlock / kSr;
        normal.run (off, blk); held.run (on, blk); tapped.run (on, blk);
        const auto a = scopes (normal.e, 2 * kBlock), b = scopes (held.e, 2 * kBlock);
        const size_t press = (size_t) kBlock;
        CHECK (slopeSign (b[OutTri], press - 6) != slopeSign (b[OutTri], press + 4) && slopeSign (a[OutTri], press - 6) == slopeSign (a[OutTri], press + 4),
               "the button turns the triangle round");
        const auto h = held.run (on, 0.3), t = tapped.run (off, 0.3), n = normal.run (off, 0.3);
        CHECK (h == t, "holding and releasing the button change nothing more");
        CHECK (difference (h, n) > 0.2, "and the turn lasts");
        Player loaded (on, 45), plain (off, 45);
        CHECK (loaded.run (on, 0.2) == plain.run (off, 0.2), "a project saved with the button down does not reverse on loading");
    }
}

// ------------------------------------------------------------------------------------------------ patch bay and router

static void testRoutes()
{
    const char* names[] = { "off", "Source", "side chain", "LFO", "envelope", "velocity", "mod wheel", "aftertouch",
                            "square", "saw", "triangle", "sine", "wave" };
    const Signal tone = [] (double t) { return (float) (0.7 * std::sin (6.283185307179586 * 177.0 * t)); };
    auto play = [&] (const Params& p)
    {
        Player pl (p, 45, tone, 0.8f);
        pl.e.modWheel (0.6f);
        pl.e.aftertouch (0.6f);
        return pl.run (p, 0.6);
    };
    Params base;
    base.fold = 0.4f; base.split = 0.2f; base.fmCoupling = FmDc;
    for (float& m : base.level) m = 0.3f;
    base.fmFrom = PatOff;
    Params feel = base;
    feel.fmDepth = 0.4f; feel.cvAmount = 0.8f;
    const auto plain = play (feel);
    for (int s = PatSource; s < kNumPatch; ++s)
    {
        for (int dest = 0; dest < 3; ++dest)
        {
            Params p = feel;
            if (dest == 0) p.fmFrom = s; else { p.cvFrom = s; if (dest == 2) p.cvDest = CvSplit; }
            const auto on = play (p);
            CHECK (finite (on) && peak (on) < 2.0, "%s to %d: finite and bounded (peak %.2f)", names[s], dest, peak (on));
            const double d = difference (on, plain);
            CHECK (d > 0.02, "%s to %s changes the sound (%.3f)", names[s], dest == 0 ? "FM" : (dest == 1 ? "Wavefold" : "Split"), d);
        }
    }
    // The router to CV: the FM signal also moves the CV destination, before the FM knob; a lead in CV replaces it
    {
        Params p = base;
        p.fmFrom = PatSource; p.cvAmount = 0.8f;                 // FM knob at 0
        const auto off = play (p);
        p.router = RouterCv;
        const auto on = play (p);
        CHECK (difference (on, off) > 0.1, "Router to CV is heard with the FM knob at 0 (%.3f)", difference (on, off));
        p.cvFrom = PatEnvelope;
        const auto replaced = play (p);
        p.router = RouterOff;
        CHECK (play (p) == replaced, "a lead in the CV input replaces the router");
        p.cvFrom = PatOff; p.router = RouterCv; p.cvAmount = 0.0f;
        CHECK (difference (play (p), off) < 1.0e-6, "... and CV amount 0 silences the router's feed");
    }
    // Own outputs patched back at full: stays finite
    {
        double worst = 0.0;
        bool ok = true;
        for (int s = PatSquare; s <= PatWave; ++s)
        {
            Params p;
            for (float& m : p.level) m = 0.4f;
            p.fmFrom = s; p.cvFrom = s; p.fmDepth = 1.0f; p.cvAmount = 1.0f; p.fold = 0.7f; p.router = RouterSync;
            for (int mode = 0; mode < 2; ++mode)
            {
                p.fmMode = mode; p.fmCoupling = mode;
                const auto v = renderNote (p, 57, 0.5);
                ok = ok && finite (v);
                worst = std::max (worst, peak (v));
            }
        }
        CHECK (ok && worst < 2.0, "own outputs patched back at full: finite, loudest %.2f", worst);
    }
}

// ------------------------------------------------------------------------------------------------ aliasing

static void testAliasing()
{
    struct Case { const char* name; Params p; int note; double base; double limit[3]; };     // limit per quality 2x, 4x, 8x
    std::vector<Case> cases;
    auto add = [&] (const char* name, const Params& p, int note, double base, double l2, double l4, double l8)
    {
        cases.push_back ({ name, p, note, base, { l2, l4, l8 } });
    };
    // Plain waves, high up
    add ("square C6",          solo (OutSquare), 84, hz (84), -48, -66, -75);
    add ("saw C6",             solo (OutSaw),    84, hz (84), -47, -65, -75);
    add ("saw C7",             solo (OutSaw),    96, hz (96), -44, -62, -75);
    add ("triangle C7",        solo (OutTri),    96, hz (96), -72, -78, -78);
    add ("sine C7",            solo (OutSine),   96, hz (96), -80, -80, -80);
    { Params p = solo (OutSaw); p.split = 0.5f;  add ("split saw half C6", p, 84, 2.0 * hz (84), -44, -62, -75); }
    { Params p = solo (OutSaw); p.split = 0.27f; add ("split saw 27% C6", p, 84, hz (84), -45, -63, -75); }
    { Params p = solo (OutWave); p.fold = 0.5f;  add ("wavefold half C5", p, 72, hz (72), -62, -72, -75); }
    { Params p = solo (OutWave); p.fold = 1.0f;  add ("wavefold full C4", p, 60, hz (60), -62, -75, -78); }
    // Through-zero FM from a sine at the note, passing through 0 Hz at the higher depths: the sound repeats at the note,
    // so anything else is aliasing
    {
        struct Fm { const char* name; float depth; int note; int out; double l2, l4, l8; };
        static const Fm fm[] = {
            { "TZ FM 45% C3, sine",     0.45f, 48, OutSine, -75, -75, -75 }, { "TZ FM 45% C4, sine",     0.45f, 60, OutSine, -75, -75, -75 },
            { "TZ FM 45% C5, sine",     0.45f, 72, OutSine, -75, -75, -75 }, { "TZ FM 70% C3, triangle", 0.7f,  48, OutTri,  -75, -75, -75 },
            { "TZ FM 70% C4, triangle", 0.7f,  60, OutTri,  -75, -75, -75 }, { "TZ FM 70% C5, triangle", 0.7f,  72, OutTri,  -75, -75, -75 },
            { "TZ FM 100% C3, saw",     1.0f,  48, OutSaw,  -50, -68, -78 }, { "TZ FM 100% C4, saw",     1.0f,  60, OutSaw,  -47, -65, -77 },
            { "TZ FM 100% C5, saw",     1.0f,  72, OutSaw,  -44, -62, -75 }, { "TZ FM 100% C5, wave",    1.0f,  72, OutWave, -40, -55, -65 } };
        for (const auto& c : fm)
        {
            Params p = solo (c.out);
            p.fmFrom = PatSource; p.fmDepth = c.depth;
            if (c.out == OutWave) p.fold = 0.5f;
            add (c.name, p, c.note, hz (c.note), c.l2, c.l4, c.l8);
        }
    }
    // Hard sync and soft sync against an oscillator at the note
    { Params p = solo (OutSaw); p.syncFrom = SyncSource; p.coarse = 19.0f; p.syncDir = SyncUp;   add ("hard sync saw C4", p, 60, hz (60), -47, -66, -75); }
    { Params p = solo (OutTri); p.syncFrom = SyncSource; p.coarse = 19.0f; p.syncDir = SyncDown; add ("hard sync tri C5", p, 72, hz (72), -72, -75, -75); }
    { Params p = solo (OutSquare); p.syncFrom = SyncSource; p.coarse = 16.0f; add ("hard sync square C4", p, 60, 0.5 * hz (60), -45, -62, -72); }
    { Params p = solo (OutTri); p.softFrom = SyncSource; p.coarse = 7.0f;  add ("soft sync tri C4", p, 60, 0.5 * hz (60), -75, -75, -75); }
    { Params p = solo (OutSaw); p.softFrom = SyncSource; p.coarse = 7.0f;  add ("soft sync saw C5", p, 72, 0.5 * hz (72), -47, -66, -75); }
    // The saw turned over at audio rate by the sine, with the FM knob at 0
    { Params p = solo (OutSaw); p.fmFrom = PatSource; add ("saw polarity flips C5", p, 72, hz (72), -38, -56, -75); }

    std::printf ("aliasing: everything that is not a harmonic, against the harmonics (dB):\n  %-30s    2x      4x      8x\n", "");
    for (auto& c : cases)
    {
        double got[3];
        for (int q = 0; q < 3; ++q)
        {
            Params p = c.p;
            p.quality = q;
            got[q] = aliasDb (renderNote (p, c.note, 0.8, 0.5), c.base);
        }
        std::printf ("  %-30s %6.1f  %6.1f  %6.1f\n", c.name, got[0], got[1], got[2]);
        for (int q = 0; q < 3; ++q)
            CHECK (got[q] < c.limit[q], "%s at %dx: aliasing %.1f dB (limit %.0f)", c.name, Engine::factorFor (q), got[q], c.limit[q]);
    }
}

// ------------------------------------------------------------------------------------------------ first load, levels

static void testDefaults()
{
    const Params p;
    const auto v = renderNote (p, 60, 1.0, 0.0, 100.0f / 127.0f);
    const double r = rms (v);
    std::printf ("first load, one note C4: rms %.3f, peak %.2f\n", r, peak (v));
    CHECK (r > 0.05 && peak (v) < 0.9, "the first-load sound is clear (rms %.3f, peak %.2f)", r, peak (v));
    CHECK (rms (v, 0, (size_t) (0.1 * kSr)) > 0.05, "and starts at once");
    {
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        for (int n : { 48, 55, 60, 64 }) e.noteOn (n, 1.0f);
        const auto w = render (e, p, 1.0);
        CHECK (peak (w) < 1.0, "a four-note chord stays below full scale (%.2f)", peak (w));
        const float lamp = e.takeOutputPeak();
        CHECK (std::fabs (lamp - peak (w)) < 0.001, "the output lamps see the peak (%.3f)", lamp);
        CHECK (e.takeOutputPeak() == 0.0f, "and start again from zero");
    }
    Params q = p;
    for (float& m : q.level) m = 0.0f;
    CHECK (peak (renderNote (q, 60, 0.3)) < 1.0e-6, "all levels at 0: silent");
    for (float& m : q.level) m = 1.0f;
    q.voices = 7;
    Engine e;
    e.setParams (q);
    e.prepare (kSr, kBlock);
    for (int n = 0; n < 8; ++n) e.noteOn (36 + 5 * n, 1.0f);
    const auto w = render (e, q, 1.0);
    std::printf ("8 notes, all five levels full: peak %.2f\n", peak (w));
    CHECK (peak (w) < 6.0, "8 notes at full levels: peak %.2f", peak (w));
}

// ------------------------------------------------------------------------------------------------ switches and knobs

static void testNoClicks()
{
    // Every switch, thrown back and forth while a note sounds, listening to each smooth-edged output. A click is a step
    // bigger than the sound itself makes with the switch left in either position.
    struct Switch { const char* name; std::function<void (Params&, int)> set; };
    const std::vector<Switch> switches = {
        { "AC/DC",           [] (Params& p, int i) { p.fmCoupling = i; } },
        { "Trad/Through-zero", [] (Params& p, int i) { p.fmMode = i; } },
        { "Router off/CV",   [] (Params& p, int i) { p.router = i ? RouterCv : RouterOff; } },
        { "CV destination",  [] (Params& p, int i) { p.cvDest = i; } },
        { "FM lead",         [] (Params& p, int i) { p.fmFrom = i ? PatLfo : PatSource; } },
        { "CV lead",         [] (Params& p, int i) { p.cvFrom = i ? PatEnvelope : PatOff; } },
        { "Source wave",     [] (Params& p, int i) { p.srcWave = i ? SourceTri : SourceSine; } },
        { "Charge Direction", [] (Params& p, int i) { p.reverse = i != 0; } },
        { "LFO switch",      [] (Params& p, int i) { p.lfoMode = i != 0; } },
        { "Env/Drone",       [] (Params& p, int i) { p.ampMode = i; } },
    };
    for (int o : { OutSine, OutTri, OutWave })
    {
        double worstRatio = 0.0;
        const char* worstName = "";
        for (const auto& s : switches)
        {
            Params p = solo (o);
            p.ampMode = AmpEnv; p.envAttack = 0.0f; p.envSustain = 1.0f;
            p.fmFrom = PatSource; p.fmDepth = 0.3f; p.cvAmount = 0.5f; p.fold = 0.3f; p.lfoRate = 3.0f; p.split = 0.2f;
            double steady = 0.0;
            for (int i = 0; i < 2; ++i)
            {
                Params q = p;
                s.set (q, i);
                steady = std::max (steady, maxStep (renderNote (q, 48, 0.6, 0.6)));
            }
            Player pl (p, 48);
            pl.run (p, 0.6);
            std::vector<float> all;
            for (int t = 0; t < 24; ++t)
            {
                s.set (p, t & 1);
                const auto v = pl.run (p, 0.037);
                all.insert (all.end(), v.begin(), v.end());
            }
            const double ratio = maxStep (all) / std::max (steady, 1.0e-9);
            if (ratio > worstRatio) { worstRatio = ratio; worstName = s.name; }
            CHECK (finite (all) && maxStep (all) < 1.35 * steady + 0.003, "%s, %s output: biggest step %.4f (steady %.4f)", s.name, kOutName[o], maxStep (all), steady);
        }
        std::printf ("switches thrown while playing (%s): the biggest step is %.2f x the steady sound's, at %s\n", kOutName[o], worstRatio, worstName);
    }
    // Quality and Voices
    {
        Params p = solo (OutSine);
        p.ampMode = AmpEnv; p.envAttack = 0.0f; p.envSustain = 1.0f;
        Player pl (p, 48);
        const double steady = maxStep (pl.run (p, 0.6), 4000);
        std::vector<float> all;
        for (int t = 0; t < 24; ++t)
        {
            p.quality = (t / 2) % 3;
            p.voices = t % 5 == 4 ? 0 : 3;
            const auto v = pl.run (p, 0.037);
            all.insert (all.end(), v.begin(), v.end());
        }
        CHECK (maxStep (all) < 1.35 * steady + 0.003, "Quality and Voices changes: %.4f (steady %.4f)", maxStep (all), steady);
    }
    // Knobs jumped from one end to the other: smoothed
    for (int o : { OutSine, OutWave })
    {
        Params k = solo (o);
        k.fold = 0.3f; k.cvFrom = PatSidechain;
        Player pl (k, 48, [] (double) { return 0.4f; });
        const double base = maxStep (pl.run (k, 0.6), 4000);
        std::vector<float> jumps;
        for (int t = 0; t < 8; ++t)
        {
            k.volume = (t & 1) ? 0.2f : std::sqrt (0.5f);
            k.level[o] = (t & 2) ? 0.2f : 1.0f;
            const auto v = pl.run (k, 0.07);
            jumps.insert (jumps.end(), v.begin(), v.end());
        }
        CHECK (maxStep (jumps) < 1.5 * base + 0.002, "%s: Volume and level jumps are smoothed (%.4f vs %.4f)", kOutName[o], maxStep (jumps), base);
        if (o == OutWave)
        {
            k.volume = std::sqrt (0.5f); k.level[o] = 1.0f;
            double ends = 0.0;
            for (int i = 0; i < 2; ++i)
            {
                Params q = k; q.fold = i ? 0.7f : 0.2f; q.cvAmount = i ? 0.5f : 0.0f;
                ends = std::max (ends, maxStep (renderNote (q, 48, 0.5, 0.5, 1.0f, [] (double) { return 0.4f; })));
            }
            std::vector<float> f;
            for (int t = 0; t < 8; ++t)
            {
                k.fold = (t & 1) ? 0.7f : 0.2f; k.cvAmount = (t & 2) ? 0.5f : 0.0f;
                const auto v = pl.run (k, 0.07);
                f.insert (f.end(), v.begin(), v.end());
            }
            CHECK (maxStep (f) < 1.5 * ends + 0.002, "Wavefold and CV amount jumps are smoothed (%.4f vs %.4f)", maxStep (f), ends);
        }
    }

    // Heavy random automation of everything, with a noisy side chain, at several project rates
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        std::mt19937 g (9u + (unsigned) rate);
        std::uniform_real_distribution<float> u (0.0f, 1.0f);
        auto pick = [&] (int n) { return std::min (n - 1, (int) (u (g) * (float) n)); };
        Params a;
        Engine ea;
        ea.setParams (a);
        ea.prepare (rate, 512);
        double worst = 0.0;
        bool ok = true;
        std::vector<float> buf (512), side (512);
        float* ch[1] = { buf.data() };
        const int blocks = rate > 100000.0 ? 250 : 500;
        for (int b = 0; b < blocks; ++b)
        {
            auto often = [&] { return u (g) < 0.15f; };
            if (often()) a.coarse = (u (g) - 0.5f) * 96.0f;
            if (often()) a.fine = u (g) * 2.0f - 1.0f;
            if (often()) a.lfoMode = u (g) < 0.2f;
            if (often()) a.split = u (g);
            if (often()) a.fold = u (g);
            if (often()) a.fmDepth = u (g);
            if (often()) a.fmCoupling = pick (2);
            if (often()) a.fmMode = pick (2);
            if (often()) a.router = pick (3);
            if (often()) a.cvDest = pick (2);
            if (often()) a.cvAmount = u (g);
            if (often()) a.syncDir = pick (3);
            if (often()) a.reverse = u (g) < 0.5f;
            if (often()) a.fmFrom = pick (kNumPatch);
            if (often()) a.syncFrom = pick (4);
            if (often()) a.softFrom = pick (4);
            if (often()) a.cvFrom = pick (kNumPatch);
            if (often()) a.srcRatio = pick (kNumRatios);
            if (often()) a.srcFine = u (g) * 2.0f - 1.0f;
            if (often()) a.srcWave = pick (4);
            if (often()) a.srcKeys = u (g) < 0.7f;
            if (often()) a.lfoRate = 0.02f + u (g) * 29.98f;
            if (often()) a.lfoWave = pick (6);
            if (often()) a.scGain = u (g) * 24.0f;
            for (float& m : a.level) if (often()) m = u (g);
            if (often()) a.volume = u (g) * 0.7f;
            if (often()) a.envAttack = u (g) * 0.5f;
            if (often()) a.envRelease = u (g) * 0.6f;
            if (u (g) < 0.03f) a.ampMode = pick (2);
            if (u (g) < 0.05f) a.voices = pick (8);
            if (often()) a.glide = u (g) < 0.5f ? 0.0f : u (g);
            if (u (g) < 0.05f) a.quality = pick (3);
            if (u (g) < 0.05f) a.snap = pick (3);
            if (u (g) < 0.05f) a.scale = pick (29);
            if (u (g) < 0.05f) a.key = pick (12);
            if (u (g) < 0.2f) ea.noteOn (30 + pick (60), u (g));
            if (u (g) < 0.15f) ea.noteOff (30 + pick (60));
            if (u (g) < 0.02f) ea.allNotesOff();
            if (u (g) < 0.1f) ea.pitchBend (u (g) * 4.0f - 2.0f);
            if (u (g) < 0.1f) ea.modWheel (u (g));
            if (u (g) < 0.1f) ea.aftertouch (u (g));
            for (float& s : side) s = u (g) * 2.0f - 1.0f;
            if (b % 97 == 41) side[7] = std::nanf ("");
            ea.setParams (a);
            ea.process (ch, 1, 512, side.data());
            if (! finite (buf)) ok = false;
            worst = std::max (worst, peak (buf));
        }
        std::printf ("heavy random automation of every setting at %.0f Hz: finite %s, loudest peak %.2f\n", rate, ok ? "yes" : "NO", worst);
        CHECK (ok && worst < 8.0, "heavy automation: finite and bounded (peak %.2f)", worst);
    }
}

// Quality settings sound the same (level and pitch)
static void testQuality()
{
    Params p;
    double r[3];
    for (int q = 0; q < 3; ++q) { p.quality = q; r[q] = rms (renderNote (p, 57, 0.5)); }
    CHECK (std::fabs (dB (r[0] / r[1])) < 0.5 && std::fabs (dB (r[2] / r[1])) < 0.3,
           "2x, 4x, 8x levels: %.2f, 0, %.2f dB", dB (r[0] / r[1]), dB (r[2] / r[1]));
}

// Skipping the outputs nobody listens to changes nothing that is heard.
static void testTrim()
{
    for (int t = 0; t < 5; ++t)
    {
        Params p;
        if (t == 1) { for (float& m : p.level) m = 0.0f; p.level[OutTri] = 0.8f; p.fmFrom = PatSine; p.fmDepth = 0.3f; }
        if (t == 2) { p.syncFrom = SyncSource; p.level[OutSaw] = 0.6f; p.cvFrom = PatLfo; p.cvAmount = 0.7f; }
        if (t == 3) { for (float& m : p.level) m = 0.0f; p.level[OutSquare] = 0.8f; p.cvFrom = PatWave; p.cvDest = CvSplit; p.cvAmount = 1.0f; p.fmFrom = PatWave; p.fmDepth = 0.5f; }
        if (t == 4) { p.softFrom = SyncSource; p.fmDepth = 0.2f; p.level[OutWave] = 0.0f; }
        std::vector<float> v[2];
        for (int k = 0; k < 2; ++k)
        {
            Engine e;
            e.setTrim (k == 0);
            e.setParams (p);
            e.prepare (kSr, kBlock);
            e.noteOn (50, 0.9f);
            e.noteOn (62, 0.9f);
            v[k] = render (e, p, 0.5);
        }
        double d = 0.0;
        for (size_t i = 0; i < v[0].size(); ++i) d = std::max (d, (double) std::fabs (v[0][i] - v[1][i]));
        CHECK (d < 1.0e-6, "set-up %d: skipping unused outputs changes nothing (%g)", t, d);
    }
}

static void testLfo()
{
    // Rate: the position after t seconds is rate x t
    for (float rate : { 0.02f, 1.0f, 7.3f, 30.0f })
    {
        Params p;
        p.lfoRate = rate;
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        render (e, p, 2.5);
        const double want = std::fmod ((double) rate * 2.5, 1.0);
        double err = std::fabs ((double) e.lfoPhase() - want);
        err = std::min (err, 1.0 - err);
        CHECK (err < 0.01, "LFO %.2f Hz: position %.3f, expected %.3f", rate, e.lfoPhase(), want);
    }
    // The waves, read every 10 ms over 4 s at 1 Hz
    for (int w = 0; w <= LfoRandom; ++w)
    {
        Params p;
        p.lfoWave = w; p.lfoRate = 1.0f;
        Engine e;
        e.setParams (p);
        e.prepare (kSr, 480);
        std::vector<float> v, buf (480);
        float* ch[1] = { buf.data() };
        for (int k = 0; k < 400; ++k) { e.setParams (p); e.process (ch, 1, 480); v.push_back (e.lfoValue()); }
        const double hi = *std::max_element (v.begin(), v.end()), lo = *std::min_element (v.begin(), v.end());
        CHECK (finite (v) && hi <= 1.001 && lo >= -1.001 && hi - lo > 0.5, "LFO wave %d: range %.2f .. %.2f", w, lo, hi);
        int jumps = 0;
        for (size_t i = 1; i < v.size(); ++i) if (std::fabs (v[i] - v[i - 1]) > 0.3f) ++jumps;
        if (w == LfoRandom) CHECK (jumps >= 1 && jumps <= 5, "random: a new value once a cycle (%d jumps in 4 s)", jumps);
        if (w == LfoSine || w == LfoTri) CHECK (jumps == 0, "LFO wave %d is smooth (%d jumps)", w, jumps);
    }
}

static void testVoices()
{
    for (int menu : { 0, 3, 7 })
    {
        Params p;
        p.voices = menu;
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        for (int k = 0; k < 9; ++k) e.noteOn (48 + 3 * k, 0.8f);
        auto v = render (e, p, 0.3);
        const int want = std::min (9, menu + 1);
        CHECK (e.runningVoices() == want, "voices menu %d: %d running, expected %d", menu, e.runningVoices(), want);
        CHECK (finite (v) && peak (v) < 4.0, "voices menu %d: bounded (peak %.2f)", menu, peak (v));
        e.allNotesOff();
        render (e, p, 6.0);
        CHECK (e.runningVoices() == 0, "voices menu %d: after release %d voices still run", menu, e.runningVoices());
    }
    // stealing: a fifth note on 4 voices fades the oldest out: no click
    {
        Params p;
        p.envAttack = 0.0f;
        for (float& m : p.level) m = 0.0f;
        p.level[OutSine] = 1.0f;
        p.fmFrom = PatOff;
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        for (int k = 0; k < 4; ++k) e.noteOn (48 + 5 * k, 1.0f);
        auto steady = render (e, p, 0.5);
        e.noteOn (80, 1.0f);
        auto after = render (e, p, 0.1);
        auto settled = render (e, p, 0.4);          // the new chord (the high note has bigger steps of its own)
        const double s0 = maxStep (settled, (size_t) (0.1 * kSr)), s1 = maxStep (after);
        CHECK (s1 < 1.2 * s0 + 0.002, "stealing: biggest step %.4f (steady %.4f)", s1, s0);
        CHECK (e.runningVoices() == 4, "stealing keeps 4 voices (%d)", e.runningVoices());
        std::printf ("voices: stealing a voice: biggest step %.4f (steady %.4f)\n", s1, s0);
    }
    // Mono: last note wins; releasing it goes back to the one still held
    {
        Params p = solo (OutTri);
        p.ampMode = AmpEnv; p.voices = 0;
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        e.noteOn (57, 1.0f);
        e.noteOn (64, 1.0f);
        render (e, p, 0.3);
        auto a = render (e, p, 0.5);
        e.noteOff (64);
        render (e, p, 0.1);
        auto b = render (e, p, 0.5);
        CHECK (std::fabs (risingCrossingsHz (a) - hz (64)) < 0.5 && std::fabs (risingCrossingsHz (b) - hz (57)) < 0.5,
               "mono: %.1f Hz then %.1f Hz", risingCrossingsHz (a), risingCrossingsHz (b));
        CHECK (e.runningVoices() == 1, "mono: one voice (%d)", e.runningVoices());
    }
    // Drone: sounds with no note, at note 48
    {
        Params p = solo (OutTri);
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        render (e, p, 0.3);
        auto v = render (e, p, 0.5);
        CHECK (rms (v) > 0.05 && std::fabs (risingCrossingsHz (v) - hz (48)) < 0.3, "drone with no note: rms %.3f at %.1f Hz", rms (v), risingCrossingsHz (v));
    }
    // Env: silent with no note; velocity changes the loudness by the Velocity amount
    {
        Params p;
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        auto v = render (e, p, 0.3);
        CHECK (peak (v) == 0.0, "env with no note: silent (%g)", peak (v));
        p.velocity = 1.0f;
        const double loud = rms (renderNote (p, 60, 0.5, 0.4, 1.0f)), soft = rms (renderNote (p, 60, 0.5, 0.4, 0.5f));
        CHECK (std::fabs (dB (soft / loud) - dB (0.5)) < 0.3, "velocity 100%%: half velocity is %.1f dB", dB (soft / loud));
        p.velocity = 0.0f;
        const double l2 = rms (renderNote (p, 60, 0.5, 0.4, 1.0f)), s2 = rms (renderNote (p, 60, 0.5, 0.4, 0.2f));
        CHECK (std::fabs (dB (s2 / l2)) < 0.05, "velocity 0%%: same loudness (%.2f dB)", dB (s2 / l2));
    }
}

static double cpuPercent (const Params& p, int notes, bool scopeOn, double seconds = 6.0)
{
    Engine e;
    e.setParams (p);
    e.prepare (48000.0, 512);
    e.setScopeActive (scopeOn);
    for (int k = 0; k < notes; ++k) e.noteOn (40 + 5 * k, 0.9f);
    std::vector<float> buf (512), side (512);
    for (size_t i = 0; i < side.size(); ++i) side[i] = (float) std::sin (6.283185307179586 * (double) i / 109.0);
    float* ch[1] = { buf.data() };
    for (int b = 0; b < 20; ++b) e.process (ch, 1, 512, side.data());
    const int blocks = (int) (seconds * 48000.0 / 512.0);
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < blocks; ++b) { e.setParams (p); e.process (ch, 1, 512, side.data()); }
    const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    return secs / seconds * 100.0;
}

static std::vector<float> renderAt (const Params& p, double sr, int note, double len, double skip, float wheel = 0.0f,
                                    int chord = 0)
{
    Engine e;
    e.setParams (p);
    e.modWheel (wheel);
    e.prepare (sr, kBlock);
    e.noteOn (note, 100.0f / 127.0f);
    if (chord > 0) { e.noteOn (note + 7, 100.0f / 127.0f); e.noteOn (note + 12, 100.0f / 127.0f); e.noteOn (note + 16, 100.0f / 127.0f); }
    std::vector<float> v ((size_t) ((len + skip) * sr));
    for (size_t pos = 0; pos < v.size(); pos += kBlock)
    {
        const int n = (int) std::min<size_t> (kBlock, v.size() - pos);
        float* ch[1] = { v.data() + pos };
        e.process (ch, 1, n);
    }
    return std::vector<float> (v.begin() + (long) (skip * sr), v.end());
}

static void testPresets()
{
    using namespace presets;
    CHECK (kNumPresets == 14 && kNumManual == 7, "Init, 7 from the manual and 6 more (%d)", kNumPresets);
    for (int i = 0; i < kNumPresets; ++i)
        for (int j = i + 1; j < kNumPresets; ++j)
            CHECK (std::string (name (i)) != name (j), "preset names %d and %d are the same", i, j);
    CHECK (renderAt (get (0), kSr, 60, 0.3, 0.0) == renderAt (Params(), kSr, 60, 0.3, 0.0), "Init is the first-load sound");

    const Params def;
    std::printf ("presets (C4, velocity 100; dB against Init, 48 kHz; peak of a four-note chord):\n");
    for (int i = 0; i < kNumPresets; ++i)
    {
        const Params p = get (i);
        CHECK (p.snap == def.snap && p.scale == def.scale && p.key == def.key && p.quality == def.quality,
               "preset %d (%s) touches Pitch Snap, Scale, Key or Quality", i, name (i));
        CHECK (! isPatched (p, PatSidechain), "preset %d (%s) needs the side chain", i, name (i));
        auto unit = [] (float v) { return v >= 0.0f && v <= 1.0f; };
        bool ok = std::fabs (p.coarse) <= 48 && std::fabs (p.fine) <= 1 && p.srcRatio >= 0 && p.srcRatio < kNumRatios
               && std::fabs (p.srcFine) <= 1 && p.srcWave >= 0 && p.srcWave <= 3 && unit (p.split) && unit (p.fold)
               && unit (p.fmDepth) && unit (p.cvAmount) && p.fmCoupling >= 0 && p.fmCoupling <= 1 && p.fmMode >= 0 && p.fmMode <= 1
               && p.router >= 0 && p.router <= 2 && p.cvDest >= 0 && p.cvDest <= 1 && p.syncDir >= 0 && p.syncDir <= 2
               && p.fmFrom >= 0 && p.fmFrom < kNumPatch && p.cvFrom >= 0 && p.cvFrom < kNumPatch && p.syncFrom >= 0 && p.syncFrom <= 3
               && p.softFrom >= 0 && p.softFrom <= 3 && p.lfoRate >= 0.02f && p.lfoRate <= 30.0f && p.lfoWave >= 0 && p.lfoWave <= 5
               && unit (p.volume) && unit (p.envAttack) && unit (p.envDecay) && unit (p.envSustain) && unit (p.envRelease)
               && unit (p.velocity) && p.voices >= 0 && p.voices <= 7 && unit (p.glide);
        for (float m : p.level) ok = ok && unit (m);
        CHECK (ok, "preset %d (%s): a setting is out of range", i, name (i));

        const bool drone = p.ampMode == AmpDrone;
        const bool struck = ! drone && p.envSustain < 0.25f;
        const double skip = struck ? 0.0 : 0.6;
        const double len = struck ? 0.3 : (drone ? 12.5 : 2.0);
        double d60 = 0.0;
        for (double rate : { 44100.0, 48000.0, 96000.0 })
            for (int note : { 36, 60, 84 })
            {
                if (rate != 48000.0 && note != 60) continue;
                const auto v = renderAt (p, rate, note, len, skip);
                const auto r = renderAt (init(), rate, note, len, skip);
                const double d = dB (rms (v) / rms (r));
                // (a self-patched sound changes with the note: Feedback Seagulls is quieter high up)
                const double limit = note == 60 ? 1.5 : (std::string (name (i)) == "Feedback Seagulls" ? 7.0 : 3.0);
                CHECK (finite (v) && peak (v) < 0.7, "preset %d (%s) at %.0f Hz, note %d: peak %.2f", i, name (i), rate, note, peak (v));
                CHECK (std::fabs (d) < limit, "preset %d (%s) at %.0f Hz, note %d: %+.1f dB against Init", i, name (i), rate, note, d);
                if (rate == 48000.0 && note == 60) d60 = d;
            }
        const double chord = peak (renderAt (p, kSr, 48, 3.0, 0.0, 0.0f, 1));
        CHECK (chord < 1.0, "preset %d (%s): a four-note chord peaks at %.2f", i, name (i), chord);
        std::printf ("  %-20s %+5.1f dB, chord peak %.2f\n", name (i), d60, chord);
        CHECK (rms (renderAt (p, kSr, 60, 1.0, 0.0)) > 0.03, "preset %d (%s): quiet in the first second", i, name (i));
        const auto v4 = renderAt (p, kSr, 60, std::min (len, 2.0), skip);
        for (int q : { 0, 2 })
        {
            Params pq = p; pq.quality = q;
            const double d = dB (rms (renderAt (pq, kSr, 60, std::min (len, 2.0), skip)) / rms (v4));
            CHECK (std::fabs (d) < 1.5, "preset %d (%s) at quality %d: %+.2f dB from 4x", i, name (i), q, d);
        }
        CHECK (renderAt (p, kSr, 60, 0.3, 0.2) == renderAt (p, kSr, 60, 0.3, 0.2), "preset %d is not repeatable", i);
    }
    // The manual's examples are set up as its pages say
    CHECK (get (1).fmMode == FmTrad && get (1).level[OutSaw] > 0, "East Coast Voice: Trad, the saw");
    CHECK (get (2).fmMode == FmTrad && get (3).fmMode == FmThroughZero && get (2).fmFrom == PatSource && get (3).fmFrom == PatSource,
           "the two FM patches differ in the switch");
    CHECK (get (4).fmFrom == PatLfo && get (4).level[OutSaw] > 0, "Saw Polarity: LFO into FM, the saw");
    CHECK (get (5).router == RouterCv && get (5).cvDest == CvWavefold && get (5).fold == 0.0f && get (5).cvAmount == 1.0f
               && get (5).fmCoupling == FmAc, "TZ Origami as the manual lists it");
    CHECK (get (6).cvFrom == PatSine && get (6).fmFrom == PatWave && get (6).level[OutTri] > 0, "Feedback Seagulls: patched to itself");
    CHECK (get (7).router == RouterSync && get (7).syncDir == SyncFollow && get (7).srcWave == SourceSquare, "Chug-Chug: router to sync");
}

static void testCpu()
{
    // The heaviest set-up: all five outputs, through-zero FM and both syncs, the folder moved by CV.
    Params busy;
    for (float& m : busy.level) m = 0.5f;
    busy.fmFrom = PatSource; busy.fmDepth = 0.6f; busy.split = 0.3f; busy.fold = 0.7f;
    busy.syncFrom = SyncSource; busy.softFrom = SyncLfo; busy.lfoRate = 20.0f;
    busy.cvFrom = PatTri; busy.cvAmount = 0.5f; busy.voices = 7;
    std::printf ("cpu (%% of one core, 48 kHz, 512-sample blocks, heaviest set-up):\n");
    std::printf ("  quality   1 voice   4 voices   8 voices   per voice\n");
    double c4at4 = 0.0, c8at4 = 0.0, c8at8 = 0.0;
    for (int q = 0; q < 3; ++q)
    {
        busy.quality = q;
        const double c1 = cpuPercent (busy, 1, false), c4 = cpuPercent (busy, 4, false), c8 = cpuPercent (busy, 8, false);
        std::printf ("  %dx        %5.2f     %5.2f      %5.2f      %5.2f\n", Engine::factorFor (q), c1, c4, c8, c8 / 8.0);
        if (q == 1) { c4at4 = c4; c8at4 = c8; }
        if (q == 2) c8at8 = c8;
    }
    Params first;
    std::printf ("  first-load sound, 4x, 4 voices: %.2f\n", cpuPercent (first, 4, false));
    CHECK (c4at4 < 12.0, "4 voices at 4x cost %.2f%% (limit 12%%)", c4at4);
    CHECK (c8at4 < 22.0, "8 voices at 4x cost %.2f%% (limit 22%%)", c8at4);
    CHECK (c8at8 < 45.0, "8 voices at 8x cost %.2f%% (limit 45%%)", c8at8);
    const double ci = cpuPercent (first, 0, false);
    std::printf ("  no note playing (Env, panel closed): %.2f\n", ci);
    CHECK (ci < 1.0, "no note playing costs %.2f%% (only the smoothing runs)", ci);
    std::printf ("  no note playing, panel open (one voice runs for the scopes): %.2f\n", cpuPercent (first, 0, true));
}

int main()
{
    testPitchRules();
    testFrequencies();
    testWaves();
    testCv();
    testThroughZero();
    testCoupling();
    testSawPolarity();
    testHardSync();
    testSoftSync();
    testRoutes();
    testAliasing();
    testLfo();
    testVoices();
    testDefaults();
    testNoClicks();
    testQuality();
    testTrim();
    testPresets();
    testCpu();
    std::printf ("engine tests: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
