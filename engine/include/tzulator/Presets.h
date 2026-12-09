// Tzulator engine: the factory presets (the Preset menu). Plain C++, no plugin code. Header only.
//
// Entry 0 is Init (every control at its default). Entries 1..7 remake the seven patch examples of the module's manual
// (pages 22 to 28) with what TZULATOR has: there is no filter, the envelope plays the part of the envelope generator
// and VCA, the keys are the keyboard, and the Source oscillator is the "secondary oscillator". The rest are my own
// designs. Entries are only ever added at the END of the list: the Preset menu's choice is saved with a project, so the
// order of existing entries must never change.
//
// A preset sets every control that makes the sound (each one it does not mention goes back to its default, except the
// output levels, which start at zero). It never changes Pitch Snap, Scale, Key or Quality: those are the player's own
// set-up and stay as they are. No preset needs the side chain or any other setting in Logic.
//
// Level matched: each preset's Volume is chosen so one note (C4, velocity 100) plays about as loud as Init (the engine
// test checks it at several notes, sample rates and qualities).

#pragma once
#include "Params.h"

namespace tzulator
{
namespace presets
{
    constexpr int kNumPresets = 14;      // Init + 7 from the manual + 6 of my own
    constexpr int kNumManual = 7;        // entries 1..7

    inline const char* name (int i)
    {
        static const char* const names[kNumPresets] = {
            "Init",
            "East Coast Voice", "Traditional FM", "Through-Zero FM", "Saw Polarity", "TZ Origami", "Feedback Seagulls",
            "Chug-Chug",
            "Split Octave Lead", "Zero Bell", "Fold Bass", "Sync Sweep", "Turning Organ", "Folding Tide" };
        return (i >= 0 && i < kNumPresets) ? names[i] : "";
    }

    // Init: exactly the defaults (Params() is the first-load sound, the same values as the plugin's control defaults).
    inline Params init() { return Params(); }

    inline Params get (int i)
    {
        Params p = init();
        if (i <= 0 || i >= kNumPresets) return p;
        for (float& l : p.level) l = 0.0f;       // every preset below sets its own levels
        float* level = p.level;

        switch (i)
        {
            case 1:   // East Coast Voice (manual): the sawtooth at audio rate, FM switch on Trad, opened by the envelope.
                      // (The module's patch also runs through a filter, which TZULATOR has not.)
                p.fmMode = FmTrad; p.fmFrom = PatOff;
                level[OutSaw] = 0.85f;
                p.envAttack = 0.12f; p.envDecay = 0.58f; p.envSustain = 0.55f; p.envRelease = 0.50f;
                break;

            case 2:   // Traditional FM (manual): a separate sine (the Source oscillator) frequency-modulates the
                      // oscillator; the frequency stops at 0 Hz.
                p.fmMode = FmTrad; p.fmDepth = 0.62f;
                level[OutSine] = 0.9f;
                p.envAttack = 0.12f; p.envDecay = 0.65f; p.envSustain = 0.60f; p.envRelease = 0.55f;
                break;

            case 3:   // Through-Zero FM (manual): the same patch with the switch on T.-Z.: compare the two.
                p.fmMode = FmThroughZero; p.fmDepth = 0.62f;
                level[OutSine] = 0.9f;
                p.envAttack = 0.12f; p.envDecay = 0.65f; p.envSustain = 0.60f; p.envRelease = 0.55f;
                break;

            case 4:   // Saw Polarity (manual): a bipolar LFO in the FM input turns the sawtooth over, whatever the FM
                      // knob says. (A little split makes each turn easier to hear.)
                p.fmFrom = PatLfo; p.fmCoupling = FmDc; p.fmDepth = 0.12f;
                p.lfoWave = LfoSine; p.lfoRate = 6.0f; p.split = 0.2f;
                level[OutSaw] = 0.95f;
                p.envAttack = 0.10f; p.envDecay = 0.60f; p.envSustain = 0.70f; p.envRelease = 0.50f;
                break;

            case 5:   // TZ Origami (manual): a sine into the FM input also moves the wavefold amount, through the
                      // Signal Router. Wavefold fader at its minimum, FM knob at 2 o'clock, CV knob fully up.
                p.fmDepth = 0.70f; p.router = RouterCv; p.cvDest = CvWavefold; p.cvAmount = 1.0f;
                p.fold = 0.0f;
                level[OutWave] = 1.0f;
                p.envAttack = 0.12f; p.envDecay = 0.65f; p.envSustain = 0.65f; p.envRelease = 0.55f;
                break;

            case 6:   // Feedback Seagulls (manual): the oscillator patched back into itself. The Wave output into the FM
                      // input, the Sine into CV, listening to the Triangle.
                p.fmMode = FmTrad; p.fmFrom = PatWave; p.fmDepth = 1.0f; p.cvFrom = PatSine; p.cvAmount = 0.6f;
                p.fold = 0.75f; p.coarse = 12.0f;
                level[OutTri] = 0.9f;
                p.envAttack = 0.30f; p.envDecay = 0.65f; p.envSustain = 0.70f; p.envRelease = 0.60f;
                break;

            case 7:   // Chug-Chug (manual): a square from the second oscillator an octave down drives the FM input at
                      // full, and the Signal Router also sends it to hard sync.
                p.srcWave = SourceSquare; p.srcRatio = 1; p.fmDepth = 1.0f; p.router = RouterSync;
                p.syncDir = SyncFollow; p.coarse = -19.0f; p.fold = 0.5f;
                level[OutSaw] = 0.9f; level[OutWave] = 0.85f; level[OutSquare] = 0.5f;
                p.envAttack = 0.0f; p.envDecay = 0.50f; p.envSustain = 0.45f; p.envRelease = 0.45f;
                break;

            case 8:   // Split Octave Lead: the LFO moves the saw's Split through the CV input. Mono with glide.
                p.fmFrom = PatOff; p.cvFrom = PatLfo; p.cvDest = CvSplit; p.cvAmount = 0.30f; p.split = 0.35f;
                p.lfoWave = LfoTri; p.lfoRate = 0.60f;
                level[OutSaw] = 0.95f; level[OutSquare] = 0.45f;
                p.voices = 0; p.glide = 0.45f;
                p.envAttack = 0.08f; p.envDecay = 0.55f; p.envSustain = 0.75f; p.envRelease = 0.45f;
                break;

            case 9:   // Zero Bell: through-zero FM from a sine a minor seventh and an octave up, struck.
                p.srcRatio = 8; p.fmDepth = 0.55f;
                level[OutSine] = 0.9f;
                p.envAttack = 0.0f; p.envDecay = 0.72f; p.envSustain = 0.0f; p.envRelease = 0.68f; p.velocity = 0.7f;
                break;

            case 10:  // Fold Bass: the envelope pushes the wavefolder. Mono.
                p.fmFrom = PatOff; p.coarse = -12.0f; p.fold = 0.10f;
                p.cvFrom = PatEnvelope; p.cvDest = CvWavefold; p.cvAmount = 0.55f;
                level[OutWave] = 1.0f; level[OutSine] = 0.6f;
                p.voices = 0; p.velocity = 0.65f;
                p.envAttack = 0.04f; p.envDecay = 0.55f; p.envSustain = 0.35f; p.envRelease = 0.40f;
                break;

            case 11:  // Sync Sweep: hard sync to the note, the oscillator tuned above it, a slow LFO moving the Split.
                p.fmFrom = PatOff; p.syncFrom = SyncSource; p.syncDir = SyncUp; p.coarse = 17.0f;
                p.cvFrom = PatLfo; p.cvDest = CvSplit; p.cvAmount = 0.45f; p.split = 0.45f; p.lfoRate = 0.30f;
                level[OutSaw] = 0.9f; level[OutTri] = 0.65f;
                p.envAttack = 0.10f; p.envDecay = 0.60f; p.envSustain = 0.70f; p.envRelease = 0.50f;
                break;

            case 12:  // Turning Organ: soft sync from an oscillator at a fifth above turns the triangle round.
                p.fmFrom = PatOff; p.softFrom = SyncSource; p.srcRatio = 4;
                level[OutTri] = 0.85f; level[OutSquare] = 0.2f;
                p.envAttack = 0.06f; p.envDecay = 0.50f; p.envSustain = 0.90f; p.envRelease = 0.38f; p.velocity = 0.2f;
                break;

            case 13:  // Folding Tide: a drone (plays the last note, no keys needed). Gentle through-zero FM a fifth up,
                      // and a very slow LFO opening and closing the folder.
                p.srcRatio = 4; p.srcFine = 0.04f; p.fmDepth = 0.22f; p.fold = 0.40f;
                p.cvFrom = PatLfo; p.cvAmount = 0.40f; p.lfoWave = LfoTri; p.lfoRate = 0.08f;
                p.coarse = -12.0f; p.ampMode = AmpDrone;
                level[OutWave] = 0.8f; level[OutSine] = 0.35f;
                break;

            default:
                break;
        }

        // Volume, matched to Init (see the top of this file).
        static const float volume[kNumPresets] = { 0.6f, 0.697f, 0.569f, 0.646f, 0.6514f, 0.6161f, 0.8361f,
                                                   0.6064f, 0.6959f, 0.6255f, 0.6778f, 0.6144f, 0.5208f, 0.4977f };
        p.volume = volume[i];
        return p;
    }
} // namespace presets
} // namespace tzulator
