// Every control of TZULATOR, as Logic sees it.
//
// IMPORTANT: these ids, their order, ranges and menu lists are fixed from the first build (0.1.0) and must never
// change. Saved projects and automation refer to them. TzulatorCheck keeps a copy of the list and fails if it differs.
// If something must be added one day, add it at the END with ParameterID version 2.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace TzParams
{
    // Oscillator
    inline constexpr const char* coarse      = "coarse";
    inline constexpr const char* fine        = "fine";
    inline constexpr const char* lfoMode     = "lfoMode";
    inline constexpr const char* split       = "split";
    inline constexpr const char* fold        = "fold";
    // FM, CV and sync
    inline constexpr const char* fmDepth     = "fmDepth";
    inline constexpr const char* fmCoupling  = "fmCoupling";
    inline constexpr const char* fmMode      = "fmMode";
    inline constexpr const char* router      = "router";
    inline constexpr const char* cvDest      = "cvDest";
    inline constexpr const char* cvAmount    = "cvAmount";
    inline constexpr const char* syncDir     = "syncDir";
    inline constexpr const char* reverse     = "reverse";
    // The patch bay
    inline constexpr const char* fmFrom      = "fmFrom";
    inline constexpr const char* syncFrom    = "syncFrom";
    inline constexpr const char* softFrom    = "softFrom";
    inline constexpr const char* cvFrom      = "cvFrom";
    // Source oscillator
    inline constexpr const char* srcRatio    = "srcRatio";
    inline constexpr const char* srcFine     = "srcFine";
    inline constexpr const char* srcWave     = "srcWave";
    inline constexpr const char* srcKeys     = "srcKeys";
    // LFO and side chain
    inline constexpr const char* lfoRate     = "lfoRate";
    inline constexpr const char* lfoWave     = "lfoWave";
    inline constexpr const char* scGain      = "scGain";
    // Output levels
    inline constexpr const char* levelSquare = "levelSquare";
    inline constexpr const char* levelSaw    = "levelSaw";
    inline constexpr const char* levelTri    = "levelTri";
    inline constexpr const char* levelSine   = "levelSine";
    inline constexpr const char* levelWave   = "levelWave";
    inline constexpr const char* volume      = "volume";
    // Amp
    inline constexpr const char* envAttack   = "envAttack";
    inline constexpr const char* envDecay    = "envDecay";
    inline constexpr const char* envSustain  = "envSustain";
    inline constexpr const char* envRelease  = "envRelease";
    inline constexpr const char* velocity    = "velocity";
    inline constexpr const char* ampMode     = "ampMode";
    // Playing
    inline constexpr const char* voices      = "voices";
    inline constexpr const char* glide       = "glide";
    inline constexpr const char* pitchSnap   = "pitchSnap";
    inline constexpr const char* pitchScale  = "pitchScale";
    inline constexpr const char* pitchKey    = "pitchKey";
    inline constexpr const char* quality     = "quality";

    // The five levels in the order of enum tzulator::Output (square, saw, triangle, sine, wave).
    inline constexpr const char* level[5] = { levelSquare, levelSaw, levelTri, levelSine, levelWave };

    juce::StringArray patchChoices();       // what can feed FM and CV (enum tzulator::Patch)
    juce::StringArray syncChoices();        // what can feed hard and soft sync (enum tzulator::SyncFrom)
    juce::StringArray ratioChoices();       // the Source oscillator's ratios

    // The LFO rate knob's range: 0.02 .. 30 Hz, with 1.5 Hz in the middle.
    juce::NormalisableRange<float> lfoRateRange();

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // How values are written, in Logic and on the panel.
    juce::String percentText (float v);
    juce::String semitoneText (float v);
    juce::String centText (float semitones);
    juce::String ratioText (int index);
    juce::String rateText (float hz);
    juce::String timeText (float knob);        // envelope times
    juce::String glideText (float knob);
    juce::String volumeText (float v);
    juce::String gainText (float db);
}
