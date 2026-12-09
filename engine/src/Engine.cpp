#include "tzulator/Engine.h"
#include "tzulator/Pitch.h"

#include <algorithm>
#include <cmath>

// Voices, notes, envelope, smoothing, Quality switching and scopes are copied from Triune's engine; the side chain
// handling is COMPLICATOR's. The patch bay, source oscillator and LFO are TESALATOR's. The sound path of a voice is new
// (the through-zero formula is COMPLICATOR's).

namespace tzulator
{
namespace
{
    // FM depth at full: the frequency moves by up to +-5 times itself for a full-size input.
    constexpr float kFmRange = 5.0f;
    // Each output into the sum is scaled by this, so the five levels leave headroom.
    constexpr float kMixScale = 0.35f;
    // The corner of the AC coupling of the FM input, in Hz.
    constexpr double kAcCorner = 5.0;
    // The saw turns over when the FM input falls below -kPolLow, and back when it rises above -kPolHigh.
    constexpr float kPolLow = 0.002f, kPolHigh = 0.001f;
    // A full CV signal with CV amount at full moves the Wavefold fader by this much of its travel (so a fader below
    // 90 % can be pulled right down, which mutes the wave output) and the Split by its whole travel.
    constexpr float kCvFold = 0.9f;
    constexpr float kSplitTop = 1.5f;
    // The wavefolder: the triangle is turned up from 1x (fader down) to 6x (fader up), 8x at most with CV. Below the
    // bottom of the travel the output fades out over kMuteSpan. Near the top it gets up to 1.4x louder.
    constexpr float kFoldGain = 5.0f, kFoldMax = 8.0f, kMuteSpan = 0.03f, kFoldLoud = 0.4f;
    // The note of the Source oscillator when it does not follow the keys (MIDI 48, about 130.8 Hz).
    constexpr int kFreeNote = 48;
    // The side chain after Gain is kept within this. Sync inputs fire on rising through kSyncLevel and re-arm at or
    // below kSyncRearm.
    constexpr float kBoundSidechain = 4.0f;
    constexpr float kSyncLevel = 0.02f, kSyncRearm = 0.0f;
    constexpr int kHardFromRouter = 4;       // hard sync fed by the FM input (after the choices of the patch bay)

    inline float noteToHz (float note) { return 440.0f * std::exp2 ((note - 69.0f) * (1.0f / 12.0f)); }
    inline float envTime (float knob) { return 0.001f * std::pow (10000.0f, std::clamp (knob, 0.0f, 1.0f)); }   // 1 ms .. 10 s
    inline float smoothCoef (double seconds, double rate) { return (float) (1.0 - std::exp (-1.0 / (seconds * rate))); }
    // Glide knob to time: 0 = off, then 2 ms .. 2 s (exponential, so the short times get most of the knob).
    inline float glideSeconds (float knob) { return 0.002f * std::pow (1000.0f, std::clamp (knob, 0.0f, 1.0f)); }
    // A small, fast random number generator (xorshift32).
    inline float rand01 (uint32_t& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (s >> 8) * (1.0f / 16777216.0f); }
    inline int clampInt (int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
}

float Engine::Envelope::next (float attackStep, float decayCoef, float sustain, float releaseCoef)
{
    switch (stage)
    {
        case Attack:
            level += attackStep;
            if (level >= 1.0f) { level = 1.0f; stage = Decay; }
            break;
        case Decay:
        case Sustain:
            level = sustain + (level - sustain) * decayCoef;
            if (stage == Decay && std::fabs (level - sustain) < 1.0e-4f) stage = Sustain;
            break;
        case Release:
            level *= releaseCoef;
            if (level < 1.0e-5f) { level = 0.0f; stage = Idle; }
            break;
        case Idle:
        default:
            level = 0.0f;
            break;
    }
    return level;
}

Engine::Engine()
{
    for (auto& buf : scopeBuf)
        for (auto& v : buf)
            v.store (0.0f, std::memory_order_relaxed);
    for (auto& buf : slowBuf)
        for (auto& v : buf)
            v.store (0.0f, std::memory_order_relaxed);
}

int Engine::voiceLimit() const
{
    if (params.ampMode == AmpDrone) return 1;
    return clampInt (params.voices + 1, 1, kMaxVoices);
}

void Engine::prepare (double sampleRate, int /*maxBlockSize*/)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    for (int k = 0; k < 3; ++k) decim[k].prepare (sr, 1 << (k + 1));    // 2x, 4x, 8x
    factor = factorFor (params.quality);
    decimIdx = factor == 2 ? 0 : (factor == 4 ? 1 : 2);
    osRate = sr * factor;
    qGain = 1.0f;
    qStep = (float) (1.0 / (0.004 * sr));            // 4 ms fade when the quality changes
    stealStep = (float) (1.0 / (0.003 * sr));        // 3 ms fade of a stolen voice
    routeStep = (float) (1.0 / (0.006 * sr));        // 6 ms cross-fade of a changed patch

    const float knob = smoothCoef (0.015, sr);
    auto start = [knob] (Smooth& s, float v) { s.coef = knob; s.v = v; };
    start (sCoarse, params.coarse);
    start (sFine, params.fine);
    start (sSrcFine, params.srcFine);
    start (sFmDepth, params.fmDepth);
    start (sSplit, params.split);
    start (sFold, params.fold);
    start (sCvAmt, params.cvAmount);
    start (sDc, params.fmCoupling == FmDc ? 1.0f : 0.0f);
    start (sTz, params.fmMode == FmThroughZero ? 1.0f : 0.0f);
    start (sToSplit, params.cvDest == CvSplit ? 1.0f : 0.0f);
    start (sScGain, params.scGain);
    for (int o = 0; o < kNumOutputs; ++o) start (sLevel[o], params.level[o]);
    start (sVolume, params.volume);
    sBend.coef = smoothCoef (0.005, sr); sBend.v = bendTarget;
    sWheel.coef = smoothCoef (0.01, sr); sWheel.v = wheel;
    sTouch.coef = smoothCoef (0.01, sr); sTouch.v = touch;
    velCoef = smoothCoef (0.002, sr);
    ampCoef = smoothCoef (0.001, sr);
    lfoCoef = smoothCoef (0.0004, sr);               // rounds the corners of the square, ramp and random waves
    dcCoef = (float) (1.0 - 2.0 * 3.14159265358979 * 5.0 / sr);   // removes DC (below about 5 Hz)
    slowEvery = std::max (1, (int) std::lround (kSlowScopeSeconds * sr / kSlowScopeSize));

    rFm = { clampInt (params.fmFrom, 0, kNumPatch - 1), clampInt (params.fmFrom, 0, kNumPatch - 1), 1.0f };
    rCv = { clampInt (cvSource (params), 0, kCvFromRouter), clampInt (cvSource (params), 0, kCvFromRouter), 1.0f };
    reverseWas = params.reverse;              // (a project saved with the button down does not reverse on loading)
    reversePending = false;
    acCoef = 1.0 - 2.0 * 3.14159265358979 * kAcCorner / osRate;
    lastLimit = voiceLimit();
    reset();
}

void Engine::setFactor (int f)
{
    factor = f;
    decimIdx = f == 2 ? 0 : (f == 4 ? 1 : 2);
    osRate = sr * factor;
    acCoef = 1.0 - 2.0 * 3.14159265358979 * kAcCorner / osRate;
    decim[decimIdx].reset();
    silentFor = 0;
    qHold = decim[decimIdx].numTaps() / factor + 8;
}

void Engine::reset()
{
    for (auto& v : voices)
    {
        v.osc.reset();
        v.source.reset();
        v.foldPrimed = false;
        v.acX = v.acY = 0.0;
        v.fmPrev = 0.0f;
        v.routerEdge = Edge();
        for (auto& h : v.hist) for (float& l : h) l = 0.0f;
        v.histPos = 0;
        v.q = QCache();
        v.env = Envelope();
        v.amp = 0.0f;
        v.gate = false; v.stealing = false; v.fade = 1.0f; v.pendingNote = -1;
        v.played = false; v.pitch = (double) v.note;
    }
    for (auto& d : decim) d.reset();
    dcX = dcY = 0.0f;
    silentFor = 0;
    qHold = 0;
    stackSize = 0;
    lfoPos = 0.0;
    lfoSmoothed = lfoLast = 0.0f;
    lfoRng = 0x2545F491u;
    lfoHeld = 2.0f * rand01 (lfoRng) - 1.0f;
    for (float& h : scHist) h = 0.0f;
    scEdge = Edge();
    lfoEdge = Edge();
    reversePending = false;
}

float Engine::quantizedCoarse (QCache& q, float coarse, int baseNote) const
{
    if (params.snap == pitch::SnapOff && params.scale == 0)
        return std::clamp (coarse, -pitch::kCoarseRange, pitch::kCoarseRange);
    if (std::fabs (q.coarse - coarse) > 1.0e-4f || q.base != baseNote || q.snap != params.snap
        || q.scale != params.scale || q.key != params.key)
    {
        q.coarse = coarse; q.base = baseNote; q.snap = params.snap; q.scale = params.scale; q.key = params.key;
        q.result = pitch::quantize (coarse, params.snap, params.scale, params.key, baseNote);
    }
    return q.result;
}

float Engine::lfoRaw() const
{
    const float p = (float) lfoPos;
    switch (params.lfoWave)
    {
        case LfoTri:      return p < 0.25f ? 4.0f * p : (p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f);
        case LfoRampUp:   return 2.0f * p - 1.0f;
        case LfoRampDown: return 1.0f - 2.0f * p;
        case LfoSquare:   return p < 0.5f ? 1.0f : -1.0f;
        case LfoRandom:   return lfoHeld;
        case LfoSine:
        default:          return std::sin (6.28318530717958647692f * p);
    }
}

// ------------------------------------------------------------------------------------------------ notes

void Engine::assignNote (Voice& V, int note)
{
    V.note = note;
    if (! V.played) V.pitch = (double) note;     // nothing to glide from yet
    V.played = true;
}

void Engine::startVoice (int v, int note, float vel)
{
    Voice& V = voices[v];
    V.age = ++ageCounter;
    scopeVoice = v;
    // A voice that is still sounding with another note fades out first (no click), then starts the new note.
    if (V.env.level > 1.0e-3f && V.note != note)
    {
        V.stealing = true;
        V.pendingNote = note;
        V.pendingVel = vel;
        V.gate = true;
        return;
    }
    V.stealing = false;
    V.pendingNote = -1;
    V.fade = 1.0f;
    assignNote (V, note);
    V.vel = vel;
    if (V.env.stage == Envelope::Idle) V.velNow = vel;
    V.gate = true;
    V.env.gateOn();
}

void Engine::noteOn (int note, float vel)
{
    note = clampInt (note, 0, 127);
    vel = std::clamp (vel, 0.0f, 1.0f);
    const int limit = voiceLimit();

    if (limit == 1)
    {
        // Mono (and Drone): one voice, last note wins; a new note restarts the envelope from where it is (no click).
        int w = 0;
        for (int i = 0; i < stackSize; ++i)
            if (noteStack[i] != note) noteStack[w++] = noteStack[i];
        stackSize = w;
        if (stackSize < 128) noteStack[stackSize++] = note;
        Voice& V = voices[0];
        assignNote (V, note);
        V.vel = vel;
        if (V.env.stage == Envelope::Idle) V.velNow = vel;
        V.gate = true;
        V.stealing = false;
        V.fade = 1.0f;
        V.env.gateOn();
        V.age = ++ageCounter;
        scopeVoice = 0;
        return;
    }

    // Poly. 1. The same note still sounding (held or releasing): play it again on that voice.
    for (int v = 0; v < limit; ++v)
    {
        Voice& V = voices[v];
        const int n = V.stealing ? V.pendingNote : V.note;
        if (n == note && (V.gate || V.env.stage != Envelope::Idle))
        {
            if (V.stealing) { V.pendingVel = vel; V.gate = true; V.age = ++ageCounter; scopeVoice = v; }
            else startVoice (v, note, vel);
            return;
        }
    }
    // 2. A silent voice (the one silent longest); 3. the oldest released voice; 4. the oldest held voice.
    int best = -1;
    for (int pass = 0; pass < 3 && best < 0; ++pass)
    {
        unsigned bestAge = ~0u;
        for (int v = 0; v < limit; ++v)
        {
            const Voice& V = voices[v];
            const bool ok = pass == 0 ? (V.env.stage == Envelope::Idle && ! V.stealing)
                          : pass == 1 ? ! V.gate
                          : true;
            if (ok && V.age < bestAge) { bestAge = V.age; best = v; }
        }
    }
    startVoice (std::max (0, best), note, vel);
}

void Engine::noteOff (int note)
{
    if (voiceLimit() == 1)
    {
        int w = 0;
        bool found = false;
        for (int i = 0; i < stackSize; ++i)
        {
            if (noteStack[i] == note) { found = true; continue; }
            noteStack[w++] = noteStack[i];
        }
        stackSize = w;
        if (! found) return;
        Voice& V = voices[0];
        if (stackSize > 0) assignNote (V, noteStack[stackSize - 1]);   // back to the previous held note (no new attack)
        else { V.gate = false; V.env.gateOff(); }
        return;
    }
    for (auto& V : voices)
    {
        if (V.stealing && V.pendingNote == note && V.gate)
        {
            // released before it started: let the old note finish fading and do not start this one
            V.pendingNote = -1;
            V.gate = false;
        }
        else if (! V.stealing && V.gate && V.note == note)
        {
            V.gate = false;
            V.env.gateOff();
        }
    }
}

void Engine::allNotesOff()
{
    stackSize = 0;
    for (auto& V : voices)
    {
        V.gate = false;
        V.pendingNote = -1;
        V.env.gateOff();
    }
}

// ------------------------------------------------------------------------------------------------ audio

void Engine::scopeCopy (int which, float* dst, int n, int end) const
{
    n = clampInt (n, 0, kScopeSize);
    const int w = end >= 0 ? end : scopeWrite.load (std::memory_order_acquire);
    const auto& buf = scopeBuf[clampInt (which, 0, kNumScopes - 1)];
    for (int i = 0; i < n; ++i)
        dst[i] = buf[(size_t) ((w - n + i) & (kScopeSize - 1))].load (std::memory_order_relaxed);
}

void Engine::scopeCopySlow (int which, float* dst, int n) const
{
    n = clampInt (n, 0, kSlowScopeSize);
    const int w = slowWrite.load (std::memory_order_acquire);
    const auto& buf = slowBuf[clampInt (which, 0, kNumOutputs - 1)];
    for (int i = 0; i < n; ++i)
        dst[i] = buf[(size_t) ((w - n + i) & (kSlowScopeSize - 1))].load (std::memory_order_relaxed);
}

void Engine::process (float* const* out, int numChannels, int numSamples, const float* sidechain)
{
    const Params& P = params;
    const float attackStep = 1.0f / (envTime (P.envAttack) * (float) sr);
    const float decayCoef = std::exp (-4.0f / (envTime (P.envDecay) * (float) sr));
    const float releaseCoef = std::exp (-4.0f / (envTime (P.envRelease) * (float) sr));
    const float sustain = std::clamp (P.envSustain, 0.0f, 1.0f);
    const bool drone = P.ampMode == AmpDrone;
    const float velAmt = std::clamp (P.velocity, 0.0f, 1.0f);
    const int wantedFactor = factorFor (P.quality);
    const bool scope = scopeActive.load (std::memory_order_relaxed);

    // A change of voice count (or Mono / Drone): voices beyond the new limit are released and fade out.
    const int limit = voiceLimit();
    if (limit != lastLimit)
    {
        for (int v = limit; v < kMaxVoices; ++v) { voices[v].gate = false; voices[v].pendingNote = -1; voices[v].env.gateOff(); }
        if (limit == 1)
        {
            stackSize = 0;
            if (voices[0].gate && ! voices[0].stealing) noteStack[stackSize++] = voices[0].note;
            if (voices[0].stealing) { voices[0].stealing = false; voices[0].fade = 1.0f; voices[0].pendingNote = -1; }
        }
        if (scopeVoice >= limit) scopeVoice = 0;
        lastLimit = limit;
    }

    // The patch bay: a changed choice starts a short cross-fade.
    auto patch = [] (Route& r, int wanted)
    {
        wanted = clampInt (wanted, 0, kCvFromRouter);
        if (wanted != r.now && r.fade >= 1.0f) { r.before = r.now; r.now = wanted; r.fade = 0.0f; }
    };
    const int fmWanted = clampInt (P.fmFrom, 0, kNumPatch - 1);
    const int cvWanted = clampInt (cvSource (P), 0, kCvFromRouter);
    const int softFrom = clampInt (P.softFrom, SyncOff, SyncLfo);
    int hardFrom = clampInt (P.syncFrom, SyncOff, SyncLfo);
    if (hardFrom == SyncOff && P.router == RouterSync) hardFrom = kHardFromRouter;
    const int syncDir = clampInt (P.syncDir, SyncUp, SyncDown);
    const int srcWave = clampInt (P.srcWave, SourceSine, SourceSquare);
    const int srcBit = srcWave == SourceTri ? UseTri : (srcWave == SourceSaw ? UseSaw : (srcWave == SourceSquare ? UsePulse : UseSine));
    const float ratio = kRatios[clampInt (P.srcRatio, 0, kNumRatios - 1)];
    const bool glideOn = P.glide > 0.0f;
    const double glideCoef = glideOn ? 1.0 - std::exp (-3.0 / (glideSeconds (P.glide) * sr)) : 1.0;   // about there after the glide time
    const double lfoInc = std::clamp ((double) P.lfoRate, 0.0, 100.0) / sr;

    // The Charge Direction button: each press reverses every running voice once.
    if (P.reverse && ! reverseWas) reversePending = true;
    reverseWas = P.reverse;

    float osr = (float) osRate;
    float os[kMaxFactor], scOs[kMaxFactor], scSync[kMaxFactor], lfoOs[kMaxFactor], lfoSync[kMaxFactor];
    float scopeNow[kNumScopes] = {};
    float peakOut = 0.0f, peakSc = 0.0f;
    int directions = 0;

    for (int i = 0; i < numSamples; ++i)
    {
        // ---- a changed Quality: fade out, switch the oversampling while silent, fade in again
        if (wantedFactor != factor)
        {
            qGain -= qStep;
            if (qGain <= 0.0f) { qGain = 0.0f; setFactor (wantedFactor); osr = (float) osRate; }
        }
        else if (qHold > 0)
            --qHold;
        else if (qGain < 1.0f)
            qGain = std::min (1.0f, qGain + qStep);
        const float invFactor = 1.0f / (float) factor;

        // ---- controls, once per project-rate sample (every continuous control is smoothed; shared by all voices)
        patch (rFm, fmWanted);
        patch (rCv, cvWanted);
        for (Route* r : { &rFm, &rCv })
            if (r->fade < 1.0f) r->fade = std::min (1.0f, r->fade + routeStep);

        const float bend = sBend.next (bendTarget);
        const float coarse = sCoarse.next (P.coarse);
        const float fine = sFine.next (P.fine);
        const float srcFine = sSrcFine.next (P.srcFine);
        const float fmKnob = std::clamp (sFmDepth.next (P.fmDepth), 0.0f, 1.0f);
        const float fmDepth = fmKnob * fmKnob * kFmRange;                 // squared: fine control near zero
        const float splitKnob = std::clamp (sSplit.next (P.split), 0.0f, 1.0f);
        const float foldKnob = std::clamp (sFold.next (P.fold), 0.0f, 1.0f);
        const float cvAmt = std::clamp (sCvAmt.next (P.cvAmount), 0.0f, 1.0f);
        const float dcMix = sDc.next (P.fmCoupling == FmDc ? 1.0f : 0.0f);
        const float tzMix = sTz.next (P.fmMode == FmThroughZero ? 1.0f : 0.0f);
        const float toSplit = sToSplit.next (P.cvDest == CvSplit ? 1.0f : 0.0f);
        const float scGain = std::pow (10.0f, 0.05f * sScGain.next (P.scGain));
        const float wheelV = sWheel.next (wheel);
        const float touchV = sTouch.next (touch);
        float level[kNumOutputs];
        for (int o = 0; o < kNumOutputs; ++o) { const float l = sLevel[o].next (P.level[o]); level[o] = l * l * kMixScale; }

        // With nothing in the FM input, DC coupling and through-zero, the FM knob raises the pitch (up to an octave).
        const float unpatched = (rFm.now == PatOff ? rFm.fade : 0.0f) + (rFm.before == PatOff ? 1.0f - rFm.fade : 0.0f);
        const float fmBias = fmKnob * fmKnob * std::min (1.0f, unpatched) * dcMix * tzMix;

        // ---- the LFO
        lfoPos += lfoInc;
        if (lfoPos >= 1.0)
        {
            lfoPos -= std::floor (lfoPos);
            lfoHeld = 2.0f * rand01 (lfoRng) - 1.0f;
        }
        lfoLast = lfoSmoothed;
        lfoSmoothed += lfoCoef * (lfoRaw() - lfoSmoothed);
        for (int j = 0; j < factor; ++j)
        {
            lfoOs[j] = lfoLast + (lfoSmoothed - lfoLast) * (float) (j + 1) * invFactor;
            lfoSync[j] = lfoEdge.next (lfoOs[j], kSyncLevel, kSyncRearm);
        }

        // ---- the side chain: keep the last four samples (cubic interpolation, one sample of delay)
        float scNow = sidechain != nullptr ? sidechain[i] * scGain : 0.0f;
        if (! (std::fabs (scNow) < 1.0e6f)) scNow = 0.0f;
        scNow = std::clamp (scNow, -kBoundSidechain, kBoundSidechain);
        peakSc = std::max (peakSc, std::fabs (scNow));
        scHist[0] = scHist[1]; scHist[1] = scHist[2]; scHist[2] = scHist[3]; scHist[3] = scNow;
        {
            const float s0 = scHist[0], s1 = scHist[1], s2 = scHist[2], s3 = scHist[3];
            const float a = -0.5f * s0 + 1.5f * s1 - 1.5f * s2 + 0.5f * s3;
            const float b = s0 - 2.5f * s1 + 2.0f * s2 - 0.5f * s3;
            const float c = -0.5f * s0 + 0.5f * s2;
            for (int j = 0; j < factor; ++j)
            {
                const float t = (float) j * invFactor;
                scOs[j] = ((a * t + b) * t + c) * t + s1;
                scSync[j] = scEdge.next (scOs[j], kSyncLevel, kSyncRearm);
            }
        }

        // ---- which outputs anybody listens to (the others are not computed)
        auto fromRoutes = [this] (int code)
        {
            for (const Route* r : { &rFm, &rCv })
                if (r->now == code || (r->fade < 1.0f && r->before == code)) return true;
            return false;
        };
        const bool sourcePatched = fromRoutes (PatSource) || hardFrom == SyncSource || softFrom == SyncSource;
        bool listened[kNumOutputs];
        for (int o = 0; o < kNumOutputs; ++o)
            listened[o] = ! trim || level[o] > 1.0e-7f || fromRoutes (PatSquare + o);

        for (int j = 0; j < factor; ++j) os[j] = 0.0f;
        int nRunning = 0;

        for (int v = 0; v < kMaxVoices; ++v)
        {
            Voice& V = voices[v];
            const bool isScope = scope && v == scopeVoice;
            const bool droneVoice = drone && v == 0;
            if (V.env.stage == Envelope::Idle && ! V.stealing && ! droneVoice && ! isScope && V.amp < 1.0e-5f)
            {
                V.amp = 0.0f;
                continue;
            }
            ++nRunning;

            // envelope, steal fade and velocity
            float e = V.env.next (attackStep, decayCoef, sustain, releaseCoef);
            if (V.stealing)
            {
                V.fade -= stealStep;
                if (V.fade <= 0.0f)
                {
                    V.fade = 1.0f;
                    V.stealing = false;
                    V.env = Envelope();
                    e = 0.0f;
                    V.amp = 0.0f;
                    if (V.pendingNote >= 0)
                    {
                        assignNote (V, V.pendingNote);
                        V.vel = V.pendingVel;
                        V.velNow = V.vel;
                        V.pendingNote = -1;
                        V.env.gateOn();
                    }
                }
            }
            V.velNow += velCoef * (V.vel - V.velNow);
            const float velGain = 1.0f - velAmt * (1.0f - V.velNow);
            const float ampTarget = droneVoice ? 1.0f : e * velGain;
            V.amp += ampCoef * (ampTarget - V.amp);
            const float amp = V.amp * (V.stealing ? V.fade : 1.0f);

            // Glide: the voice's pitch slides towards its note
            if (glideOn)
            {
                V.pitch += glideCoef * ((double) V.note - V.pitch);
                if (std::fabs ((double) V.note - V.pitch) < 1.0e-4) V.pitch = (double) V.note;
            }
            else
                V.pitch = (double) V.note;

            // the two oscillators' frequencies. The Source follows the notes (not Coarse or Fine, so those change its
            // ratio to the oscillator, as turning one of two real oscillators would).
            const float q = quantizedCoarse (V.q, coarse, V.note);
            const float at = (float) V.pitch;
            float f = noteToHz (at + q + fine + bend);
            if (P.lfoMode) f = std::min (f / kLfoDivide, kLfoTop);
            const float srcHz = ratio * noteToHz ((P.srcKeys ? at + bend : (float) kFreeNote) + srcFine);
            if (v == scopeVoice) { shownCoarse.store (q, std::memory_order_relaxed); shownHz.store (f, std::memory_order_relaxed); }

            const bool runSource = sourcePatched || isScope || ! trim;
            const double srcInc = std::clamp ((double) srcHz / (double) osr, 0.0, 0.25);
            const double baseInc = (double) f / (double) osr;

            const bool needSine = listened[OutSine] || isScope;
            const bool needWave = listened[OutWave] || isScope;

            for (int j = 0; j < factor; ++j)
            {
                float src = 0.0f, wrap = -1.0f;
                if (runSource)
                {
                    CoreOut c;
                    wrap = V.source.process (srcInc, 0.5f, -1.0f, c, srcBit);
                    src = srcWave == SourceTri ? c.tri : (srcWave == SourceSaw ? c.saw : (srcWave == SourceSquare ? c.pulse : c.sine));
                }

                // what a patch lead from 'code' carries right now
                float fmIn = 0.0f;                  // the signal at the FM input, after the AC/DC switch
                // (the output computed factor - 1 samples ago; each output runs one sample late, so the loop is "factor" long)
                const float* back = V.hist[(V.histPos - (factor - 1) + kMaxFactor) % kMaxFactor];
                auto signal = [&] (int code) -> float
                {
                    switch (code)
                    {
                        case PatSource:     return src;
                        case PatSidechain:  return scOs[j];
                        case PatLfo:        return lfoOs[j];
                        case PatEnvelope:   return e;
                        case PatVelocity:   return V.velNow;
                        case PatModWheel:   return wheelV;
                        case PatAftertouch: return touchV;
                        case PatSquare:     return back[OutSquare];
                        case PatSaw:        return back[OutSaw];
                        case PatTri:        return back[OutTri];
                        case PatSine:       return back[OutSine];
                        case PatWave:       return back[OutWave];
                        case kCvFromRouter: return fmIn;
                        case PatOff:
                        default:            return 0.0f;
                    }
                };
                auto input = [&] (const Route& r) -> float
                {
                    const float now = signal (r.now);
                    if (r.fade >= 1.0f) return now;
                    const float was = signal (r.before);
                    return was + r.fade * (now - was);
                };

                // the FM input and its AC/DC switch
                {
                    const float raw = input (rFm);
                    const double ac = (double) raw - V.acX + acCoef * V.acY;
                    V.acX = (double) raw;
                    V.acY = std::fabs (ac) < 1.0e-15 ? 0.0 : ac;
                    fmIn = (float) (V.acY + (double) dcMix * ((double) raw - V.acY));
                }

                // FM: Trad stops at 0 Hz, through-zero carries on below it (the core runs backwards)
                const double g = baseInc * (1.0 + (double) (fmDepth * fmIn + fmBias));
                const double trad = std::max (0.0, g);
                const double inc = std::clamp (trad + (double) tzMix * (g - trad), -0.25, 0.25);

                // the CV input
                const float cv = cvAmt > 0.0f ? input (rCv) * cvAmt : 0.0f;
                const float split = std::clamp (splitKnob + cv * toSplit, 0.0f, kSplitTop);

                // sync, the button, and the saw's polarity
                OscEvents ev;
                ev.hardDir = syncDir;
                const float routerAt = V.routerEdge.next (fmIn, kSyncLevel, kSyncRearm);
                switch (hardFrom)
                {
                    case SyncSource:      ev.hardAt = wrap; break;
                    case SyncSidechain:   ev.hardAt = scSync[j]; break;
                    case SyncLfo:         ev.hardAt = lfoSync[j]; break;
                    case kHardFromRouter: ev.hardAt = routerAt; break;
                    default:              break;
                }
                switch (softFrom)
                {
                    case SyncSource:    ev.softAt = wrap; break;
                    case SyncSidechain: ev.softAt = scSync[j]; break;
                    case SyncLfo:       ev.softAt = lfoSync[j]; break;
                    default:            break;
                }
                if (reversePending && i == 0 && j == 0) ev.softAt = 0.5f;
                {
                    const bool turned = V.osc.polarity() < 0.0f;
                    const float level0 = turned ? -kPolHigh : -kPolLow;
                    if (turned ? fmIn > level0 : fmIn < level0)
                    {
                        const float step = fmIn - V.fmPrev;
                        const float frac = std::fabs (step) > 1.0e-9f ? (level0 - V.fmPrev) / step : 0.0f;
                        ev.polAt = std::clamp (1.0f - frac, 0.0f, 0.99999f);
                        ev.pol = turned ? 1.0f : -1.0f;
                    }
                    V.fmPrev = fmIn;
                }

                OscOut m;
                V.osc.process (inc, split, ev, needSine, m);

                // the wavefolder: the triangle, turned up and folded. CV can push the fader past either end; below the
                // bottom end the output fades out.
                float wave = 0.0f;
                if (needWave)
                {
                    const float amount = foldKnob + cv * kCvFold * (1.0f - toSplit);
                    const float gain = std::clamp (1.0f + kFoldGain * amount, 1.0f, kFoldMax);
                    const double pre = (double) (gain * m.tri);
                    if (! V.foldPrimed) { V.folder.reset (pre); V.foldPrimed = true; }
                    const float open = std::clamp ((amount + kMuteSpan) / kMuteSpan, 0.0f, 1.0f);
                    const float loud = 1.0f + kFoldLoud * std::clamp ((amount - 0.7f) * (1.0f / 0.3f), 0.0f, 1.0f);
                    wave = (float) V.folder.next (pre) * open * loud;
                }
                else
                    V.foldPrimed = false;

                const float y[kNumOutputs] = { m.square, m.saw, m.tri, m.sine, wave };
                float sum = 0.0f;
                V.histPos = (V.histPos + 1) % kMaxFactor;
                for (int o = 0; o < kNumOutputs; ++o) { V.hist[V.histPos][o] = y[o]; sum += level[o] * y[o]; }
                os[j] += amp * sum;

                if (isScope) directions |= V.osc.direction() > 0 ? 1 : 2;
                if (j == 0 && isScope)
                {
                    for (int o = 0; o < kNumOutputs; ++o) scopeNow[o] = y[o];
                    scopeNow[kScopeSource] = src;
                }
            }
        }
        running = nRunning;

        // Nothing running for longer than the filter is long: its memory is all zeros, so its output is 0 (CPU).
        silentFor = nRunning > 0 ? 0 : silentFor + 1;
        float y = silentFor > decim[decimIdx].numTaps() / factor + 4 ? 0.0f : decim[decimIdx].process (os);
        if (! std::isfinite (y))                     // should never happen; if it does, start clean rather than howl
        {
            reset();
            y = 0.0f;
        }
        if (qHold > 0) { dcX = y; dcY = y; }         // (just after a change of quality: no thump from the DC filter)
        const float hp = y - dcX + dcCoef * dcY;     // DC filter (an off-centre wave carries DC)
        dcX = y; dcY = hp;

        const float vol = sVolume.next (P.volume);
        const float sample = hp * (vol * vol * 2.0f) * qGain;   // Volume: 0 = silent, 0.71 = 0 dB, 1 = +6 dB
        for (int c = 0; c < numChannels; ++c)
            out[c][i] = sample;
        peakOut = std::max (peakOut, std::fabs (sample));

        if (scope)
        {
            scopeNow[kScopeMix] = hp;
            const int w = scopeWrite.load (std::memory_order_relaxed);
            for (int o = 0; o < kNumScopes; ++o) scopeBuf[o][(size_t) w].store (scopeNow[o], std::memory_order_relaxed);
            scopeWrite.store ((w + 1) & (kScopeSize - 1), std::memory_order_release);
            if (++slowCount >= slowEvery)
            {
                slowCount = 0;
                const int sw = slowWrite.load (std::memory_order_relaxed);
                for (int o = 0; o < kNumOutputs; ++o) slowBuf[o][(size_t) sw].store (scopeNow[o], std::memory_order_relaxed);
                slowWrite.store ((sw + 1) & (kSlowScopeSize - 1), std::memory_order_release);
            }
        }
    }

    reversePending = false;
    if (directions != 0) dirSeen.fetch_or (directions, std::memory_order_relaxed);
    shownLfoPhase.store ((float) lfoPos, std::memory_order_relaxed);
    shownLfoValue.store (lfoSmoothed, std::memory_order_relaxed);
    if (peakOut > outPeak.load (std::memory_order_relaxed)) outPeak.store (peakOut, std::memory_order_relaxed);
    if (peakSc > scPeak.load (std::memory_order_relaxed)) scPeak.store (peakSc, std::memory_order_relaxed);
}

} // namespace tzulator
