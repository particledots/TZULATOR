#include "Parameters.h"
#include <tzulator/Params.h>
#include <tzulator/Scales.h>

namespace TzParams
{

juce::StringArray patchChoices()
{
    return { "Off", "Source", "Side chain", "LFO", "Envelope", "Velocity", "Mod wheel", "Aftertouch",
             "Square", "Saw", "Triangle", "Sine", "Wave" };
}

juce::StringArray syncChoices()
{
    return { "Off", "Source", "Side chain", "LFO" };
}

juce::StringArray ratioChoices()
{
    return { "0.25", "0.5", "1", "1.41", "1.5", "2", "2.5", "3", "3.5", "4", "5", "6", "7", "8", "11", "16" };
}

juce::NormalisableRange<float> lfoRateRange()
{
    juce::NormalisableRange<float> r (0.02f, 30.0f, 0.0f);
    r.setSkewForCentre (1.5f);
    return r;
}

juce::String percentText (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }

juce::String semitoneText (float v)
{
    const bool whole = std::fabs (v - std::round (v)) < 0.005f;
    const juce::String num = whole ? juce::String (juce::roundToInt (v)) : juce::String (v, 2);
    return (v > 0.0049f ? "+" : "") + num + " st";
}

juce::String centText (float semitones)
{
    const int c = juce::roundToInt (semitones * 100.0f);
    return (c > 0 ? "+" : "") + juce::String (c) + " ct";
}

juce::String ratioText (int index)
{
    const auto r = ratioChoices();
    return juce::String::fromUTF8 ("\xc3\x97 ") + r[juce::jlimit (0, r.size() - 1, index)];
}

juce::String rateText (float hz) { return juce::String (hz, hz < 10.0f ? 2 : 1) + " Hz"; }

juce::String timeText (float knob)
{
    const float s = 0.001f * std::pow (10000.0f, knob);           // same mapping as the engine: 1 ms .. 10 s
    return s < 1.0f ? juce::String (juce::roundToInt (s * 1000.0f)) + " ms" : juce::String (s, 2) + " s";
}

juce::String glideText (float knob)
{
    if (knob <= 0.0f) return "off";
    const float s = 0.002f * std::pow (1000.0f, knob);            // same mapping as the engine: 2 ms .. 2 s
    return s < 1.0f ? juce::String (juce::roundToInt (s * 1000.0f)) + " ms" : juce::String (s, 2) + " s";
}

juce::String volumeText (float v)
{
    const float g = v * v * 2.0f;                                 // same mapping as the engine
    return g <= 0.00001f ? juce::String ("-inf dB") : juce::String (juce::Decibels::gainToDecibels (g), 1) + " dB";
}

juce::String gainText (float db) { return juce::String (db, db < 0.05f ? 0 : 1) + " dB"; }

namespace
{
    using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;

    void addRange (Layout& l, const char* id, const juce::String& name, juce::NormalisableRange<float> range, float def,
                   juce::String (*text) (float))
    {
        l.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name, std::move (range), def,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction ([text] (float v, int) { return text (v); })));
    }
    void addFloat (Layout& l, const char* id, const juce::String& name, float lo, float hi, float def, juce::String (*text) (float))
    {
        addRange (l, id, name, juce::NormalisableRange<float> (lo, hi, 0.0f), def, text);
    }
    void addChoice (Layout& l, const char* id, const juce::String& name, const juce::StringArray& items, int def)
    {
        l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, items, def));
    }
    void addBool (Layout& l, const char* id, const juce::String& name, bool def)
    {
        l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def));
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    Layout l;
    const tzulator::Params d;                 // the engine's defaults are the first-load sound

    addFloat  (l, coarse, "Coarse", -48.0f, 48.0f, d.coarse, semitoneText);
    addFloat  (l, fine, "Fine", -1.0f, 1.0f, d.fine, centText);
    addBool   (l, lfoMode, "LFO mode", d.lfoMode);
    addFloat  (l, split, "Split", 0.0f, 1.0f, d.split, percentText);
    addFloat  (l, fold, "Wavefold", 0.0f, 1.0f, d.fold, percentText);

    addFloat  (l, fmDepth, "FM depth", 0.0f, 1.0f, d.fmDepth, percentText);
    addChoice (l, fmCoupling, "FM coupling", { "AC", "DC" }, d.fmCoupling);
    addChoice (l, fmMode, "FM mode", { "Trad", "Through-zero" }, d.fmMode);
    addChoice (l, router, "Signal Router", { "To sync", "Off", "To CV" }, d.router);
    addChoice (l, cvDest, "CV goes to", { "Wavefold", "Split" }, d.cvDest);
    addFloat  (l, cvAmount, "CV amount", 0.0f, 1.0f, d.cvAmount, percentText);
    addChoice (l, syncDir, "Hard sync direction", { "Up", "Follow", "Down" }, d.syncDir);
    addBool   (l, reverse, "Charge Direction", d.reverse);

    addChoice (l, fmFrom, "FM from", patchChoices(), d.fmFrom);
    addChoice (l, syncFrom, "Hard sync from", syncChoices(), d.syncFrom);
    addChoice (l, softFrom, "Soft sync from", syncChoices(), d.softFrom);
    addChoice (l, cvFrom, "CV from", patchChoices(), d.cvFrom);

    addChoice (l, srcRatio, "Source ratio", ratioChoices(), d.srcRatio);
    addFloat  (l, srcFine, "Source fine", -1.0f, 1.0f, d.srcFine, centText);
    addChoice (l, srcWave, "Source wave", { "Sine", "Triangle", "Saw", "Square" }, d.srcWave);
    addBool   (l, srcKeys, "Source keys", d.srcKeys);

    addRange  (l, lfoRate, "LFO rate", lfoRateRange(), d.lfoRate, rateText);
    addChoice (l, lfoWave, "LFO wave", { "Sine", "Triangle", "Ramp up", "Ramp down", "Square", "Random" }, d.lfoWave);
    addFloat  (l, scGain, "Side chain gain", 0.0f, 24.0f, d.scGain, gainText);

    const char* const levelNames[5] = { "Square level", "Saw level", "Triangle level", "Sine level", "Wavefold level" };
    for (int o = 0; o < 5; ++o)
        addFloat (l, level[o], levelNames[o], 0.0f, 1.0f, d.level[o], percentText);
    addFloat  (l, volume, "Volume", 0.0f, 1.0f, d.volume, volumeText);

    addFloat  (l, envAttack,  "Attack",  0.0f, 1.0f, d.envAttack, timeText);
    addFloat  (l, envDecay,   "Decay",   0.0f, 1.0f, d.envDecay, timeText);
    addFloat  (l, envSustain, "Sustain", 0.0f, 1.0f, d.envSustain, percentText);
    addFloat  (l, envRelease, "Release", 0.0f, 1.0f, d.envRelease, timeText);
    addFloat  (l, velocity, "Velocity", 0.0f, 1.0f, d.velocity, percentText);
    addChoice (l, ampMode, "Amp", { "Env", "Drone" }, d.ampMode);

    addChoice (l, voices, "Voices", { "Mono", "2", "3", "4", "5", "6", "7", "8" }, d.voices);
    addFloat  (l, glide, "Glide", 0.0f, 1.0f, d.glide, glideText);
    addChoice (l, pitchSnap, "Pitch Snap", { "Off", "Semitones", "Steps" }, d.snap);
    juce::StringArray scaleNames { "Off" };
    for (int i = 0; i < tzulator::scales::kNumScales; ++i)
        scaleNames.add (tzulator::scales::kScales[i].name);
    addChoice (l, pitchScale, "Pitch Scale", scaleNames, d.scale);
    addChoice (l, pitchKey, "Key", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, d.key);
    addChoice (l, quality, "Quality", { "2x", "4x", "8x" }, d.quality);

    return l;
}

} // namespace TzParams
