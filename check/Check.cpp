// TzulatorCheck: runs the plugin layer without a host.
//
//   1. The list of controls is exactly the stored one (golden/layout-0.1.0.txt: ids, order, version, ranges, defaults,
//      menu lists). From 0.1.0 on nothing may be renamed, reordered, re-ranged or removed; new controls only at the end.
//   2. Saved projects: this version's state comes back exactly (with the zoom), and a project saved by every earlier
//      version (golden/state-<version>.xml, written once by that version) loads with every control as it was saved.
//      (The comparison with a frozen copy of an earlier engine begins with the first version that changes the engine.)
//   3. The programs (Preset menu): Init sets every control to its default, each factory preset sets exactly what the
//      engine's Presets.h says; none touches Pitch Snap, Scale, Key or Quality; the chosen preset is saved with the
//      project.
//   4. Quality 2x / 4x / 8x: every setting is audible at the same loudness; changing it while playing does not click;
//      the first load makes a clear sound on the first note.
//   5. MIDI and side chain through the plugin: notes start where they are in the block; pitch bend, mod wheel and
//      aftertouch arrive; the side chain is read before the output overwrites it; with nothing patched it is ignored.
//   6. The panel: opens at every zoom with the right window size; "TZULATOR" fits between its ornaments at every zoom
//      (measured in the drawn pixels); every text fits, none touches another or a control; no controls overlap; every
//      menu entry and switch label fits; the right things are dimmed; the patch lamps, the fader, the Charge Direction
//      button, the core lamps, the scopes and the menus work; the panel stops recording when it closes.
//   7. Drawing: the fixed artwork is a stored picture; the live update costs much less than drawing the whole panel.
//   8. Heavy random automation through the plugin stays finite and bounded.
//   9. CPU of the whole plugin layer.
//
// The build workflow runs it on every push and fails if any check fails. "--snapshot <folder>" writes panel pictures.

#include "PluginEditor.h"
#include "PluginProcessor.h"
#include <tzulator/Presets.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

using namespace tzulator;

static int checks = 0, failures = 0;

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

static constexpr int kShippedControls = 42;                   // 0.1.0
static const char* const kVersions[] = { "0.1.0" };           // every version whose saved state is stored in golden/
static constexpr int kGoldenPreset = 5;                       // the preset chosen in state-0.1.0.xml (then every control moved)

static std::vector<juce::RangedAudioParameter*> allParams (TzulatorAudioProcessor& proc)
{
    std::vector<juce::RangedAudioParameter*> v;
    for (auto* base : proc.getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (base))
            v.push_back (p);
    return v;
}

static float realValue (juce::RangedAudioParameter* p) { return p->convertFrom0to1 (p->getValue()); }
static void setReal (juce::RangedAudioParameter* p, float v) { p->setValueNotifyingHost (p->convertTo0to1 (v)); }
static juce::RangedAudioParameter* param (TzulatorAudioProcessor& proc, const char* id)
{
    return dynamic_cast<juce::RangedAudioParameter*> (proc.getValueTreeState().getParameter (id));
}
static void set (TzulatorAudioProcessor& proc, const char* id, float v) { setReal (param (proc, id), v); }

// ------------------------------------------------------------------------------------------------ 1. the control list

static juce::StringArray dumpLayout (TzulatorAudioProcessor& proc)
{
    juce::StringArray lines;
    int i = 0;
    for (auto* p : allParams (proc))
    {
        const auto& r = p->getNormalisableRange();
        juce::String line;
        line << i++ << " " << p->paramID << " v" << p->getVersionHint() << " | " << p->getName (100)
             << " | range " << juce::String (r.start, 4) << ".." << juce::String (r.end, 4) << " step " << juce::String (r.interval, 4)
             << " skew " << juce::String (r.skew, 4)
             << " | default " << juce::String (p->convertFrom0to1 (p->getDefaultValue()), 4);
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p)) line << " | choices " << c->choices.joinIntoString (";");
        if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr) line << " | switch";
        lines.add (line);
    }
    return lines;
}

static void testControlList (TzulatorAudioProcessor& proc, const juce::File& goldenDir)
{
    const auto now = dumpLayout (proc);
    juce::StringArray old;
    old.addLines (goldenDir.getChildFile ("layout-0.1.0.txt").loadFileAsString());
    old.removeEmptyStrings();
    CHECK (old.size() == kShippedControls, "reference list has %d controls", old.size());
    CHECK (now.size() >= old.size(), "control count %d is smaller than the shipped %d", now.size(), old.size());
    int same = 0;
    for (int i = 0; i < old.size() && i < now.size(); ++i)
    {
        if (old[i] == now[i]) ++same;
        else std::printf ("control %d differs:\n   shipped: %s\n   now:     %s\n", i, old[i].toRawUTF8(), now[i].toRawUTF8());
    }
    CHECK (same == old.size(), "%d of %d controls identical to 0.1.0 (ids, order, version, range, default, menus)", same, old.size());
    for (int i = old.size(); i < now.size(); ++i)
        CHECK (now[i].contains (" v2 "), "control added after 0.1.0 must be version 2: %s", now[i].toRawUTF8());
    // ids: no hyphens, spaces or accents
    for (auto* p : allParams (proc))
        CHECK (p->paramID.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"), "id %s", p->paramID.toRawUTF8());
    std::printf ("control list: %d controls, first %d identical to 0.1.0\n", now.size(), same);
}

// Written once per version (an existing file is never replaced): the control list of 0.1.0, and a saved state in the
// shape this version writes, a preset chosen and then every control at a random value.
static void writeGolden (const juce::File& goldenDir)
{
    goldenDir.createDirectory();
    const auto list = goldenDir.getChildFile ("layout-0.1.0.txt");
    if (! list.existsAsFile() && juce::String (JucePlugin_VersionString) == "0.1.0")
    {
        TzulatorAudioProcessor proc;
        list.replaceWithText (dumpLayout (proc).joinIntoString ("\n") + "\n", false, false, "\n");
        std::printf ("wrote %s\n", list.getFullPathName().toRawUTF8());
    }
    const auto f = goldenDir.getChildFile (juce::String ("state-") + JucePlugin_VersionString + ".xml");
    if (f.existsAsFile()) { std::printf ("%s exists: not replaced\n", f.getFullPathName().toRawUTF8()); return; }
    TzulatorAudioProcessor proc;
    proc.setCurrentProgram (kGoldenPreset);
    std::mt19937 g (2026u);
    for (auto* p : allParams (proc))
        p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
    proc.setZoom (3);
    juce::MemoryBlock block;
    proc.getStateInformation (block);
    if (auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize()))
    {
        xml->writeTo (f);
        std::printf ("wrote %s\n", f.getFullPathName().toRawUTF8());
    }
}

// ------------------------------------------------------------------------------------------------ 2. saved projects

static void compareAll (TzulatorAudioProcessor& a, TzulatorAudioProcessor& b, const char* what)
{
    auto pa = allParams (a), pb = allParams (b);
    CHECK (pa.size() == pb.size(), "%s: control count", what);
    int different = 0;
    for (size_t i = 0; i < pa.size() && i < pb.size(); ++i)
        if (std::fabs (realValue (pa[i]) - realValue (pb[i])) > 1.0e-4f)
        {
            ++different;
            std::printf ("  %s: %s is %g, expected %g\n", what, pa[i]->paramID.toRawUTF8(), realValue (pb[i]), realValue (pa[i]));
        }
    CHECK (different == 0, "%s: %d controls changed", what, different);
}

static void testSavedProjects (const juce::File& goldenDir)
{
    // This version: every control random, a zoom chosen
    {
        TzulatorAudioProcessor a;
        std::mt19937 g (31u);
        for (auto* p : allParams (a)) p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
        a.setZoom (4);
        juce::MemoryBlock block;
        a.getStateInformation (block);
        TzulatorAudioProcessor b;
        b.setStateInformation (block.getData(), (int) block.getSize());
        compareAll (a, b, "project saved by this version");
        CHECK (b.getZoom() == 4, "zoom saved with the project (%d)", b.getZoom());
    }
    // Every earlier version: its stored state file, loaded control by control
    for (const char* version : kVersions)
    {
        const auto f = goldenDir.getChildFile (juce::String ("state-") + version + ".xml");
        auto xml = juce::XmlDocument::parse (f);
        CHECK (xml != nullptr, "stored state of %s exists (%s)", version, f.getFullPathName().toRawUTF8());
        if (xml == nullptr) continue;
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (*xml, block);
        TzulatorAudioProcessor loaded;
        loaded.setStateInformation (block.getData(), (int) block.getSize());
        int checked = 0, wrong = 0;
        for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
        {
            auto* p = param (loaded, e->getStringAttribute ("id").toRawUTF8());
            if (p == nullptr) { ++wrong; std::printf ("  %s: control %s is gone\n", version, e->getStringAttribute ("id").toRawUTF8()); continue; }
            ++checked;
            const float want = (float) e->getDoubleAttribute ("value");
            if (std::fabs (realValue (p) - want) > 1.0e-4f) { ++wrong; std::printf ("  %s: %s is %g, saved %g\n", version, p->paramID.toRawUTF8(), realValue (p), want); }
        }
        CHECK (checked >= kShippedControls && wrong == 0, "project saved by %s: %d controls restored, %d wrong", version, checked, wrong);
        CHECK (loaded.getZoom() == (xml->hasAttribute ("zoom") ? xml->getIntAttribute ("zoom") : TzulatorAudioProcessor::kDefaultZoom), "%s: zoom", version);
        // the Preset menu shows the preset that was chosen
        CHECK (loaded.shownPreset() == kGoldenPreset, "%s: the Preset menu shows %d (%d)", version, kGoldenPreset, loaded.shownPreset());
        std::printf ("saved project of %s: %d controls restored exactly\n", version, checked);
    }
    // A fresh instance plays at 4x and opens at 100 %
    TzulatorAudioProcessor fresh;
    CHECK (fresh.readParams().quality == 1 && Engine::factorFor (fresh.readParams().quality) == 4, "default Quality is 4x");
    CHECK (fresh.getZoom() == TzulatorAudioProcessor::kDefaultZoom && TzulatorAudioProcessor::kZooms[fresh.getZoom()] == 1.0f, "default zoom 100%%");
}

// ------------------------------------------------------------------------------------------------ 3. Init

static bool sameSettings (const Params& a, const Params& b)
{
    auto near = [] (float x, float y) { return std::fabs (x - y) < 1.0e-4f; };    // (stored as 0..1, so a rounding apart)
    bool same = near (a.coarse, b.coarse) && near (a.fine, b.fine) && a.lfoMode == b.lfoMode && near (a.split, b.split)
        && near (a.fold, b.fold) && near (a.fmDepth, b.fmDepth) && a.fmCoupling == b.fmCoupling && a.fmMode == b.fmMode
        && a.router == b.router && a.cvDest == b.cvDest && near (a.cvAmount, b.cvAmount) && a.syncDir == b.syncDir
        && a.reverse == b.reverse && a.fmFrom == b.fmFrom && a.syncFrom == b.syncFrom && a.softFrom == b.softFrom
        && a.cvFrom == b.cvFrom && a.srcRatio == b.srcRatio && near (a.srcFine, b.srcFine) && a.srcWave == b.srcWave
        && a.srcKeys == b.srcKeys && near (a.lfoRate, b.lfoRate) && a.lfoWave == b.lfoWave && near (a.scGain, b.scGain)
        && near (a.volume, b.volume) && near (a.envAttack, b.envAttack) && near (a.envDecay, b.envDecay)
        && near (a.envSustain, b.envSustain) && near (a.envRelease, b.envRelease) && near (a.velocity, b.velocity)
        && a.ampMode == b.ampMode && a.voices == b.voices && near (a.glide, b.glide) && a.snap == b.snap
        && a.scale == b.scale && a.key == b.key && a.quality == b.quality;
    for (int o = 0; o < kNumOutputs; ++o) same = same && near (a.level[o], b.level[o]);
    return same;
}

static void testInit()
{
    TzulatorAudioProcessor proc;
    CHECK (sameSettings (Params(), proc.readParams()), "the control defaults are the engine's first-load settings");
    CHECK (proc.getProgramName (0) == "Init", "the first program is Init");
    std::mt19937 g (100u);
    for (auto* p : allParams (proc)) p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
    for (auto* p : allParams (proc)) p->setValueNotifyingHost (p->getDefaultValue());
    CHECK (sameSettings (Params(), proc.readParams()), "every control returns to its default (double-click)");
}

// Each factory preset sets exactly the engine's preset values (as stored by the controls) and leaves the player's
// Pitch Snap, Scale, Key and Quality alone, whatever they were.
static void testPresets()
{
    TzulatorAudioProcessor fresh;
    CHECK (fresh.getNumPrograms() == presets::kNumPresets && fresh.getCurrentProgram() == 0 && fresh.shownPreset() == 0,
           "%d programs, Init chosen at first", fresh.getNumPrograms());
    int wrongNames = 0, wrong = 0;
    for (int i = 0; i < presets::kNumPresets; ++i)
    {
        if (fresh.getProgramName (i) != presets::name (i)) ++wrongNames;
        TzulatorAudioProcessor proc;
        std::mt19937 g (200u + (unsigned) i);
        for (auto* p : allParams (proc)) p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
        const Params before = proc.readParams();
        proc.setCurrentProgram (i);
        const Params got = proc.readParams();
        Params want = presets::get (i);
        const bool kept = got.snap == before.snap && got.scale == before.scale && got.key == before.key && got.quality == before.quality;
        want.snap = got.snap; want.scale = got.scale; want.key = got.key; want.quality = got.quality;
        const bool same = sameSettings (want, got);
        if (! same || ! kept || proc.getCurrentProgram() != i || proc.shownPreset() != i)
            if (++wrong < 5) std::printf ("  preset %d (%s): values %s, Snap/Scale/Key/Quality %s\n", i, presets::name (i),
                                          same ? "right" : "WRONG", kept ? "kept" : "CHANGED");
    }
    CHECK (wrongNames == 0, "%d program names differ from the presets", wrongNames);
    CHECK (wrong == 0, "%d presets set the wrong values or touch Snap / Scale / Key / Quality", wrong);

    // the chosen preset, and an edit made afterwards, are saved with the project
    TzulatorAudioProcessor a;
    a.setCurrentProgram (4);
    set (a, "coarse", 5.0f);
    juce::MemoryBlock block;
    a.getStateInformation (block);
    TzulatorAudioProcessor b;
    b.setStateInformation (block.getData(), (int) block.getSize());
    CHECK (b.shownPreset() == 4 && b.getCurrentProgram() == 4, "the chosen preset is saved with the project (%d)", b.shownPreset());
    CHECK (std::fabs (realValue (param (b, "coarse")) - 5.0f) < 1.0e-3f, "an edit after choosing a preset is kept");
    std::printf ("presets: %d programs (Init + %d), each sets its values, none touches Snap / Scale / Key / Quality, saved with the project\n",
                 presets::kNumPresets, presets::kNumPresets - 1);
}

// ------------------------------------------------------------------------------------------------ audio helpers

struct Runner
{
    TzulatorAudioProcessor proc;
    double rate;
    int block;
    int channels = 2;
    bool side = false;
    juce::AudioBuffer<float> buffer { 2, 1 };
    juce::MidiBuffer midi;
    std::vector<float> out;
    std::function<float (long)> sideSignal;
    long clock = 0;

    explicit Runner (double sr = 48000.0, int blockSize = 256, bool withSidechain = false)
        : rate (sr), block (blockSize), side (withSidechain)
    {
        if (side)
        {
            auto layout = proc.getBusesLayout();
            layout.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();
            proc.setBusesLayout (layout);
        }
        proc.setRateAndBufferSizeDetails (sr, blockSize);
        proc.prepareToPlay (sr, blockSize);
        channels = std::max (proc.getTotalNumInputChannels(), proc.getTotalNumOutputChannels());
        buffer.setSize (channels, blockSize);
    }
    void noteOn (int note, int sample = 0, int vel = 100) { midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) vel), sample); }
    void noteOff (int note, int sample = 0) { midi.addEvent (juce::MidiMessage::noteOff (1, note), sample); }
    void run (int blocks)
    {
        for (int b = 0; b < blocks; ++b)
        {
            buffer.clear();
            if (side && sideSignal)
                for (int i = 0; i < block; ++i)
                {
                    const float v = sideSignal (clock + i);
                    buffer.setSample (0, i, v);                 // the side chain shares these channels with the output
                    buffer.setSample (1, i, v);
                }
            proc.processBlock (buffer, midi);
            midi.clear();
            clock += block;
            const float* l = buffer.getReadPointer (0);
            out.insert (out.end(), l, l + block);
        }
    }
};

static double rmsOf (const std::vector<float>& v, size_t from, size_t to)
{
    double a = 0.0;
    for (size_t i = from; i < to && i < v.size(); ++i) a += (double) v[i] * v[i];
    return std::sqrt (a / (double) std::max<size_t> (1, to - from));
}
static double maxStepOf (const std::vector<float>& v, size_t from, size_t to)
{
    double m = 0.0;
    for (size_t i = from + 1; i < to && i < v.size(); ++i) m = std::max (m, (double) std::fabs (v[i] - v[i - 1]));
    return m;
}
static double diffOf (const std::vector<float>& a, const std::vector<float>& b, size_t from)
{
    double d = 0.0;
    size_t n = std::min (a.size(), b.size());
    for (size_t i = from; i < n; ++i) d += (double) (a[i] - b[i]) * (a[i] - b[i]);
    return std::sqrt (d / (double) std::max<size_t> (1, n - from));
}
static bool finiteAndBounded (const std::vector<float>& v, double limit, double& maxAbs)
{
    maxAbs = 0.0;
    for (float x : v) { if (! std::isfinite (x)) return false; maxAbs = std::max (maxAbs, (double) std::fabs (x)); }
    return maxAbs < limit;
}

// ------------------------------------------------------------------------------------------------ 4. quality

static void setBusy (TzulatorAudioProcessor& proc)
{
    set (proc, "fmDepth", 0.3f);
    set (proc, "syncFrom", 1.0f);
    set (proc, "cvFrom", 3.0f);
    set (proc, "cvAmount", 0.4f);
    set (proc, "split", 0.3f);
    set (proc, "levelSaw", 0.5f);
    set (proc, "ampMode", 1.0f);          // Drone: steady
}

static void testQuality()
{
    double level[3] = {};
    for (int q = 0; q < 3; ++q)
    {
        Runner r;
        setBusy (r.proc);
        set (r.proc, "quality", (float) q);
        r.noteOn (48);
        r.run (200);
        level[q] = rmsOf (r.out, 4000, r.out.size());
        double mx;
        CHECK (finiteAndBounded (r.out, 4.0, mx), "quality %d: finite and bounded (max %g)", q, mx);
        CHECK (level[q] > 0.01, "quality %d: sound (%g)", q, level[q]);
    }
    for (int q : { 0, 2 })
    {
        const double dB = 20.0 * std::log10 (level[q] / level[1]);
        CHECK (std::fabs (dB) < 1.5, "quality %d is %+.2f dB from 4x", q, dB);
        std::printf ("quality %s level vs 4x: %+.2f dB\n", q == 0 ? "2x" : "8x", dB);
    }
    // Changing the quality while a note sounds: no click, the sound comes back at the same level
    Runner ref;
    setBusy (ref.proc);
    ref.noteOn (45);
    ref.run (300);
    Runner r;
    setBusy (r.proc);
    r.noteOn (45);
    r.run (20);
    for (int q : { 1, 0, 2, 1, 2, 0, 1, 0, 2, 2, 0, 1 })
    {
        set (r.proc, "quality", (float) q);
        r.run (24);
    }
    double mx;
    CHECK (finiteAndBounded (r.out, 4.0, mx), "quality changes: finite and bounded (%g)", mx);
    const double stepRef = maxStepOf (ref.out, 2000, ref.out.size()), stepSw = maxStepOf (r.out, 2000, r.out.size());
    CHECK (stepSw < 1.5 * stepRef + 0.01, "quality changes: biggest step %.4f vs %.4f steady", stepSw, stepRef);
    std::printf ("quality changes while playing: biggest step %.4f (steady %.4f)\n", stepSw, stepRef);

    // The first load makes a clear sound with one note
    Runner first;
    first.noteOn (60);
    first.run (100);
    const double lv = rmsOf (first.out, 4000, first.out.size());
    std::printf ("first load, one note C4 at velocity 100: %.1f dB RMS\n", 20.0 * std::log10 (lv));
    CHECK (lv > 0.03, "first load makes a clear sound (rms %.4f)", lv);
}

// ------------------------------------------------------------------------------------------------ 5. MIDI and side chain

static void testMidiAndSidechain()
{
    // A note starts exactly where it is in the block
    {
        Runner r (48000.0, 512);
        r.noteOn (60, 300);
        r.run (2);
        const double before = rmsOf (r.out, 0, 300), after = rmsOf (r.out, 300, 700);
        CHECK (before < 1.0e-6 && after > 0.005, "a note at sample 300: silent before (%g), sounding after (%g)", before, after);
    }
    // Pitch bend, mod wheel and aftertouch arrive
    {
        auto play = [] (const juce::MidiMessage* extra, int fmFrom)
        {
            Runner r;
            set (r.proc, "fmFrom", (float) fmFrom);
            set (r.proc, "fmDepth", fmFrom != 1 ? 0.5f : 0.0f);
            set (r.proc, "fmCoupling", 1.0f);          // DC, so a steady wheel position is heard
            if (extra != nullptr) r.midi.addEvent (*extra, 0);
            r.noteOn (57, 1);
            r.run (60);
            return std::make_pair (r.out, r.proc.getEngine().playedHz());
        };
        const auto bend = juce::MidiMessage::pitchWheel (1, 16383);
        const auto wheel = juce::MidiMessage::controllerEvent (1, 1, 127);
        const auto touch = juce::MidiMessage::channelPressureChange (1, 127);
        CHECK (diffOf (play (nullptr, 1).first, play (&bend, 1).first, 2000) > 0.01, "pitch bend changes the sound");
        CHECK (diffOf (play (nullptr, PatModWheel).first, play (&wheel, PatModWheel).first, 2000) > 0.01, "the mod wheel reaches the patch bay");
        CHECK (diffOf (play (nullptr, PatAftertouch).first, play (&touch, PatAftertouch).first, 2000) > 0.01, "aftertouch reaches the patch bay");
    }
    // The side chain: accepted layouts, read before the output overwrites it, ignored when nothing is patched from it
    {
        TzulatorAudioProcessor p;
        auto layout = p.getBusesLayout();
        auto ok = [&] (juce::AudioChannelSet in, juce::AudioChannelSet out)
        {
            layout.inputBuses.getReference (0) = in;
            layout.outputBuses.getReference (0) = out;
            return p.checkBusesLayoutSupported (layout);
        };
        const auto off = juce::AudioChannelSet::disabled(), mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
        CHECK (ok (off, stereo) && ok (mono, stereo) && ok (stereo, stereo) && ok (off, mono), "side chain off, mono or stereo; output mono or stereo");

        const auto tone = [] (long i) { return 0.8f * (float) std::sin (2.0 * 3.14159265358979 * 217.0 * (double) i / 48000.0); };
        auto play = [&] (int fmFrom, bool withSignal)
        {
            Runner r (48000.0, 256, true);
            set (r.proc, "fmFrom", (float) fmFrom);
            set (r.proc, "fmDepth", 0.5f);
            if (withSignal) r.sideSignal = tone;
            r.noteOn (57);
            r.run (80);
            return std::make_pair (r.out, r.proc.getEngine().takeSidechainPeak());
        };
        const auto patchedSilent = play (PatSidechain, false), patched = play (PatSidechain, true);
        const auto unpatchedSilent = play (PatOff, false), unpatched = play (PatOff, true);
        CHECK (diffOf (patchedSilent.first, patched.first, 2000) > 0.02, "the side chain patched to FM changes the sound");
        CHECK (diffOf (unpatchedSilent.first, unpatched.first, 0) < 1.0e-6, "with nothing patched the side chain is not heard");
        CHECK (patched.second > 0.5f, "the side chain level reaches its lamp (%g)", patched.second);
        std::printf ("midi and side chain: notes sample accurate; bend, wheel, aftertouch and side chain all arrive\n");
    }
}

// ------------------------------------------------------------------------------------------------ 6. panel

static void collect (juce::Component& c, std::vector<juce::Component*>& out)
{
    out.push_back (&c);
    for (auto* child : c.getChildren()) collect (*child, out);
}

static std::vector<juce::Component*> controlsOf (TzulatorPanel& panel)
{
    std::vector<juce::Component*> controls;
    for (auto* c : panel.getChildren())
        if (c != &panel.getBackdrop())
            controls.push_back (c);
    return controls;
}

// Texts: on the panel, none touching another, none on a control. Returns how many texts there are.
static int checkTexts (TzulatorPanel& panel, const char* what)
{
    using namespace TzStyle;
    const auto boxes = panel.textBoxes();
    int outside = 0, touching = 0, onControl = 0;
    auto show = [] (const juce::Rectangle<float>& r) { return r.toString(); };
    for (size_t i = 0; i < boxes.size(); ++i)
    {
        const auto& b = boxes[i];
        if (b.getX() < 4.0f || b.getRight() > (float) panelW - 4.0f || b.getY() < 0.0f || b.getBottom() > (float) panelH) ++outside;
        for (size_t j = i + 1; j < boxes.size(); ++j)
            if (b.reduced (0.3f).intersects (boxes[j].reduced (0.3f)))
                if (++touching < 8) std::printf ("  %s: texts touch: %s and %s\n", what, show (b).toRawUTF8(), show (boxes[j]).toRawUTF8());
        for (auto* c : controlsOf (panel))
        {
            const auto r = c->getBounds().toFloat();
            bool hit;
            if (dynamic_cast<TzKnob*> (c) != nullptr)
            {
                const auto m = r.getCentre();
                const float ring = r.getWidth() * 0.5f - 2.0f;
                const auto near = b.getConstrainedPoint (m);
                hit = near.getDistanceFrom (m) < ring - 0.5f;
            }
            else
                hit = b.reduced (0.3f).intersects (r.reduced (1.0f));
            if (hit && ++onControl < 8)
                std::printf ("  %s: text %s lies on control %s %s\n", what, show (b).toRawUTF8(), c->getName().toRawUTF8(), c->getBounds().toString().toRawUTF8());
        }
    }
    CHECK (outside == 0 && touching == 0 && onControl == 0, "%s: %d texts: %d off the panel, %d pairs touching, %d on a control",
           what, (int) boxes.size(), outside, touching, onControl);
    return (int) boxes.size();
}

static void testPanel()
{
    using namespace TzStyle;
    const float w = titleWidth();
    CHECK (w > 60.0f && w <= titleRight - titleLeft, "title width %.1f fits the title area (%.0f)", w, titleRight - titleLeft);
    std::printf ("title \"TZULATOR\": %.1f of %.0f panel units\n", w, titleRight - titleLeft);

    // Every zoom: window size, and the title in the drawn pixels
    for (int z = 0; z < TzulatorAudioProcessor::kNumZooms; ++z)
    {
        TzulatorAudioProcessor proc;
        proc.setZoom (z);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        const float s = TzulatorAudioProcessor::kZooms[z];
        CHECK (ed->getWidth() == juce::roundToInt (panelW * s) && ed->getHeight() == juce::roundToInt (panelH * s),
               "zoom %.0f%%: window %d x %d", s * 100.0f, ed->getWidth(), ed->getHeight());
        const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        CHECK (img.isValid() && img.getWidth() == ed->getWidth(), "zoom %.0f%%: the panel draws", s * 100.0f);
        int spill = 0, inside = 0;
        for (int y = (int) (10 * s); y < (int) (40 * s); ++y)
        {
            for (int x = (int) std::ceil (titleLeft * s); x < (int) (titleRight * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++inside;
            for (int x = (int) std::ceil ((ornamentLeftEnd + 4.5f) * s); x < (int) ((titleLeft - 0.5f) * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
            for (int x = (int) std::ceil ((titleRight + 0.5f) * s); x < (int) ((ornamentRightStart - 4.5f) * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
        }
        CHECK (inside > 60 && spill == 0, "zoom %.0f%%: title drawn inside its ornaments (%d lit pixels inside, %d outside)", s * 100.0f, inside, spill);
    }

    TzulatorAudioProcessor proc;
    std::unique_ptr<juce::AudioProcessorEditor> edBase (proc.createEditor());
    auto* ed = dynamic_cast<TzulatorAudioProcessorEditor*> (edBase.get());
    if (ed == nullptr) { CHECK (false, "the panel opens"); return; }
    auto& panel = ed->getPanel();
    CHECK (panel.getBackdrop().getCachedComponentImage() != nullptr, "the panel's fixed artwork is stored as a picture");
    const int texts = checkTexts (panel, "first load");

    // Controls: inside the panel, not overlapping, labels and menu entries fit
    std::vector<juce::Component*> all;
    collect (panel, all);
    int menus = 0, tooWide = 0, switches = 0, notFit = 0, outside = 0, overlapping = 0;
    const auto controls = controlsOf (panel);
    for (auto* c : controls)
    {
        if (c->getX() < 0 || c->getY() < 0 || c->getRight() > panelW || c->getBottom() > panelH) ++outside;
        if (auto* cb = dynamic_cast<juce::ComboBox*> (c))
        {
            ++menus;
            const float room = TzLookAndFeel::menuTextRoom (*cb);
            for (int i = 0; i < cb->getNumItems(); ++i)
            {
                const float t = widthOf (cb->getItemText (i), menuFont());
                if (t > room && ++tooWide < 4) std::printf ("  menu text too wide: %s (%.1f of %.1f)\n", cb->getItemText (i).toRawUTF8(), t, room);
            }
        }
        if (auto* sg = dynamic_cast<TzSegments*> (c))
        {
            ++switches;
            if (! sg->labelsFit() && ++notFit < 4) std::printf ("  switch labels do not fit: %s\n", sg->getLabels().joinIntoString (",").toRawUTF8());
        }
    }
    for (size_t i = 0; i < controls.size(); ++i)
        for (size_t j = i + 1; j < controls.size(); ++j)
            if (controls[i]->getBounds().intersects (controls[j]->getBounds()))
                if (++overlapping < 6) std::printf ("  controls overlap: %s (%s) and %s (%s)\n",
                    controls[i]->getName().toRawUTF8(), controls[i]->getBounds().toString().toRawUTF8(),
                    controls[j]->getName().toRawUTF8(), controls[j]->getBounds().toString().toRawUTF8());
    CHECK (outside == 0, "%d controls outside the panel", outside);
    CHECK (overlapping == 0, "%d pairs of controls overlap", overlapping);
    CHECK (tooWide == 0, "%d menu entries too wide (of %d menus)", tooWide, menus);
    CHECK (notFit == 0, "%d switches whose labels do not fit (of %d)", notFit, switches);
    std::printf ("panel: %d texts and %d controls, none touching or overlapping; %d menus and %d switches whose texts all fit\n",
                 texts, (int) controls.size(), menus, switches);

    // Every control of the list is on the panel
    int missing = 0;
    for (auto* p : allParams (proc))
    {
        const juce::String id = p->paramID;
        bool found = panel.findControl (id) != nullptr;
        for (int v = 1; v < kNumPatch && ! found; ++v) found = panel.findControl (id + ":" + juce::String (v)) != nullptr;
        if (! found && ++missing < 5) std::printf ("  not on the panel: %s\n", id.toRawUTF8());
    }
    CHECK (missing == 0, "%d controls not on the panel", missing);
    // The patch bay: every source on the FM and CV rows; Source, side chain and LFO on the two sync rows
    int lamps = 0;
    for (const char* id : { "fmFrom", "cvFrom", "syncFrom", "softFrom" })
        for (int v = 1; v < kNumPatch; ++v)
            if (panel.findControl (juce::String (id) + ":" + juce::String (v)) != nullptr) ++lamps;
    CHECK (lamps == 2 * (kNumPatch - 1) + 2 * 3, "patch bay: %d lamps", lamps);

    // At first load (Source into FM, nothing else) these are dimmed
    auto dimmedNow = [&]
    {
        juce::StringArray d;
        for (auto* c : controlsOf (panel)) if (TzStyle::dimOf (*c) < 0.99f) d.add (c->getName());
        d.sort (false);
        return d.joinIntoString (" ");
    };
    CHECK (dimmedNow() == "LFO wave cvAmount cvDest lfoRate scGain syncDir", "dimmed at first load: %s", dimmedNow().toRawUTF8());
    {
        auto& pm = panel.getPresetMenu();
        CHECK (pm.isEnabled() && pm.getNumItems() == presets::kNumPresets && pm.getText() == "Init",
               "Preset menu: %d entries, shows %s", pm.getNumItems(), pm.getText().toRawUTF8());
    }
    auto lit = [&] (const char* id) { return TzStyle::dimOf (*panel.findControl (id)) > 0.99f; };

    // Patch lamps: a click patches the source, a second click unplugs; sections follow
    auto click = [&] (const char* id)
    {
        if (auto* l = dynamic_cast<TzRouteLamp*> (panel.findControl (id))) l->click();
        else CHECK (false, "patch lamp %s exists", id);
        panel.tickNow();
    };
    auto value = [&] (const char* id) { return juce::roundToInt (realValue (param (proc, id))); };
    click ("fmFrom:2");
    CHECK (value ("fmFrom") == PatSidechain && lit ("scGain") && ! lit ("srcRatio"), "side chain to FM: its gain wakes, the Source osc sleeps");
    click ("fmFrom:2");
    CHECK (value ("fmFrom") == PatOff && ! lit ("fmDepth") && ! lit ("router") && ! lit ("scGain"), "unplugged: FM depth and Router dim");
    set (proc, "fmCoupling", 1.0f);
    panel.tickNow();
    CHECK (lit ("fmDepth"), "unplugged, DC and Through-zero: the FM knob works (it raises the pitch)");
    set (proc, "fmCoupling", 0.0f);
    click ("syncFrom:1");
    CHECK (value ("syncFrom") == SyncSource && lit ("srcRatio") && lit ("srcWave") && lit ("syncDir"), "Source to Sync wakes the Source osc");
    click ("syncFrom:1");
    click ("syncFrom:2");
    CHECK (value ("syncFrom") == SyncSidechain && lit ("scGain"), "side chain to Sync");
    click ("syncFrom:2");
    CHECK (value ("syncFrom") == SyncOff && ! lit ("syncDir"), "unplugged: the hard sync direction dims");
    click ("softFrom:3");
    CHECK (value ("softFrom") == SyncLfo && lit ("lfoRate") && lit ("lfoWave"), "LFO to Soft sync wakes the LFO");
    click ("softFrom:3");
    click ("cvFrom:3");
    CHECK (value ("cvFrom") == PatLfo && lit ("lfoRate") && lit ("cvAmount") && lit ("cvDest"), "LFO to CV wakes the LFO and the CV section");
    click ("cvFrom:3");
    CHECK (value ("cvFrom") == PatOff && ! lit ("cvAmount") && ! lit ("lfoRate"), "unplugged again");
    click ("fmFrom:1");
    CHECK (value ("fmFrom") == PatSource && lit ("srcRatio") && lit ("router"), "Source to FM");

    // The two connections that switches move
    CHECK (panel.shownText ("cvLine") == "wave" && panel.shownText ("routerLine").isEmpty(), "CV goes to Wavefold; Router off: no dashed line");
    set (proc, "cvDest", 1.0f);
    set (proc, "router", 2.0f);
    panel.tickNow();
    CHECK (panel.shownText ("cvLine") == "split" && lit ("cvAmount"), "CV goes to Split; Router to CV wakes the CV section");
    set (proc, "router", 0.0f);
    panel.tickNow();
    CHECK (panel.shownText ("routerLine") == "on" && lit ("syncDir"), "Router to sync: its line, and the sync direction wakes");
    set (proc, "router", 1.0f);
    set (proc, "cvDest", 0.0f);

    set (proc, "ampMode", 1.0f);
    panel.tickNow();
    CHECK (! lit ("envAttack") && ! lit ("velocity") && ! lit ("voices"), "Drone dims the envelope, Velocity and Voices");
    set (proc, "ampMode", 0.0f);
    panel.tickNow();
    CHECK (lit ("envAttack") && lit ("voices"), "Env lights them again");

    // The Charge Direction button: on while held, off when let go
    if (auto* b = dynamic_cast<TzButton*> (panel.findControl ("reverse")))
    {
        b->press();
        CHECK (value ("reverse") == 1 && b->isDown() && proc.readParams().reverse, "button held: on");
        b->release();
        CHECK (value ("reverse") == 0 && ! b->isDown() && ! proc.readParams().reverse, "button let go: off");
    }
    else CHECK (false, "the Charge Direction button exists");

    // The Wavefold fader
    if (auto* f = dynamic_cast<TzFader*> (panel.findControl ("fold")))
    {
        f->setValue (0.8, juce::sendNotificationSync);
        panel.tickNow();
        CHECK (std::fabs (realValue (param (proc, "fold")) - 0.8f) < 1.0e-3f && panel.shownText ("fold") == "80%",
               "the fader moves Wavefold (%s)", panel.shownText ("fold").toRawUTF8());
        const double left = f->getPositionOfValue (0.0), right = f->getPositionOfValue (1.0);
        CHECK (std::fabs (left - 10.0) < 0.6 && std::fabs (right - (f->getWidth() - 10.0)) < 0.6, "fader travel %.1f .. %.1f", left, right);
        f->setValue (0.35, juce::sendNotificationSync);
    }
    else CHECK (false, "the Wavefold fader exists");

    // Values on the panel follow the controls; LFO mode shows Hz under Coarse
    set (proc, "coarse", 7.0f);
    set (proc, "pitchSnap", 0.0f);
    {
        juce::AudioBuffer<float> b (2, 512);
        juce::MidiBuffer m;
        proc.prepareToPlay (48000.0, 512);
        for (int i = 0; i < 20; ++i) { b.clear(); proc.processBlock (b, m); }
    }
    panel.tickNow();
    CHECK (panel.shownText ("coarse") == "+7 st", "Coarse shows +7 st (%s)", panel.shownText ("coarse").toRawUTF8());
    set (proc, "lfoMode", 1.0f);
    {
        juce::AudioBuffer<float> b (2, 512);
        juce::MidiBuffer m;
        for (int i = 0; i < 20; ++i) { b.clear(); proc.processBlock (b, m); }
    }
    panel.tickNow();
    CHECK (panel.shownText ("coarse").endsWith ("Hz"), "LFO mode: Coarse shows the speed in Hz (%s)", panel.shownText ("coarse").toRawUTF8());
    set (proc, "lfoMode", 0.0f);

    // The longest values still fit: every knob at each end
    for (const float end : { 0.0f, 1.0f })
    {
        for (auto* p : allParams (proc))
            if (dynamic_cast<juce::AudioParameterFloat*> (p) != nullptr) p->setValueNotifyingHost (end);
        set (proc, "srcRatio", end > 0.5f ? 15.0f : 3.0f);
        panel.tickNow();
        checkTexts (panel, end > 0.5f ? "every knob at maximum" : "every knob at minimum");
    }
    for (const float v : { -47.3f, 23.7f })
    {
        set (proc, "coarse", v);
        juce::AudioBuffer<float> b (2, 512);
        juce::MidiBuffer m;
        for (int i = 0; i < 40; ++i) { b.clear(); proc.processBlock (b, m); }
        panel.tickNow();
        checkTexts (panel, "Coarse with decimals");
    }

    // Choosing a preset from the menu applies it; the menu follows a preset chosen in Logic; and with every preset the
    // texts still fit
    {
        auto& pm = panel.getPresetMenu();
        pm.setSelectedId (6, juce::sendNotificationSync);          // TZ Origami
        CHECK (proc.getCurrentProgram() == 5 && value ("router") == RouterCv && value ("cvAmount") == 1,
               "choosing TZ Origami in the Preset menu applies it (%d)", proc.getCurrentProgram());
        proc.setCurrentProgram (12);
        panel.tickNow();
        CHECK (pm.getText() == presets::name (12), "the Preset menu follows a preset chosen in Logic (%s)", pm.getText().toRawUTF8());
        proc.setCurrentProgram (13);
        panel.tickNow();
        CHECK (! lit ("envAttack") && ! lit ("voices"), "Folding Tide (Drone) dims the envelope and Voices");
        for (int i = 0; i < presets::kNumPresets; ++i)
        {
            proc.setCurrentProgram (i);
            panel.tickNow();
            checkTexts (panel, presets::name (i));
        }
        proc.setCurrentProgram (0);
        panel.tickNow();
    }

    // The core lamps and the scopes, while playing
    {
        Runner r (48000.0, 512);
        std::unique_ptr<juce::AudioProcessorEditor> open (r.proc.createEditor());
        auto* e = dynamic_cast<TzulatorAudioProcessorEditor*> (open.get());
        auto& pn = e->getPanel();
        auto play = [&] (int ticks) { for (int i = 0; i < ticks; ++i) { r.run (3); pn.tickNow(); } };
        set (r.proc, "levelSaw", 0.5f);
        r.noteOn (57);
        play (12);
        CHECK (pn.shownText ("core") == "10", "playing the first-load sound: forwards only (%s)", pn.shownText ("core").toRawUTF8());
        set (r.proc, "fmDepth", 0.8f);
        play (12);
        CHECK (pn.shownText ("core") == "11", "deep through-zero FM: both ways (%s)", pn.shownText ("core").toRawUTF8());
        set (r.proc, "fmDepth", 0.0f);
        play (12);
        // the pictures hold still: the same shape tick after tick, for every output
        int moving = 0;
        for (int v : { 0, 1, 2, 3, 4, 6 })
        {
            const auto before = pn.scopeLine (v);
            play (1);
            const auto& now = pn.scopeLine (v);
            double d = 0.0, size = 0.0;
            for (size_t i = 0; i < now.size(); ++i) { d += std::fabs (now[i] - before[i]); size = std::max (size, (double) std::fabs (now[i])); }
            CHECK (size > 0.5, "scope %d shows a wave (%.2f)", v, size);
            if (d / (double) now.size() > 0.08) { ++moving; std::printf ("  scope %d moves: %.3f\n", v, d / (double) now.size()); }
        }
        CHECK (moving == 0, "%d scopes do not hold still", moving);
    }

    // Quality menu
    juce::ComboBox* quality = nullptr;
    for (auto* c : controls) if (auto* cb = dynamic_cast<juce::ComboBox*> (c)) if (cb->getName() == "Quality") quality = cb;
    set (proc, "quality", 1.0f);
    CHECK (quality != nullptr && quality->getNumItems() == 3 && quality->getItemText (2) == "8x heavy", "Quality menu: 2x, 4x, 8x heavy");

    // The closed menus say what is chosen in words
    set (proc, "quality", 2.0f);
    panel.tickNow();
    CHECK (quality != nullptr && quality->getText() == "8x heavy", "closed Quality menu reads %s", quality->getText().toRawUTF8());
    set (proc, "quality", 1.0f);
    panel.tickNow();
    for (auto* c : controls)
        if (auto* cb = dynamic_cast<juce::ComboBox*> (c))
            if (cb->getName() == "Scale")
            {
                CHECK (cb->getText() == "Scale Off", "closed Scale menu reads %s", cb->getText().toRawUTF8());
                set (proc, "pitchScale", 1.0f);
                panel.tickNow();
                CHECK (cb->getText() != "Scale Off" && cb->getText().isNotEmpty(), "and follows the scale (%s)", cb->getText().toRawUTF8());
                set (proc, "pitchScale", 0.0f);
                panel.tickNow();
                CHECK (cb->getText() == "Scale Off", "and back (%s)", cb->getText().toRawUTF8());
            }

    // Zoom menu
    auto& zoom = panel.getZoomMenu();
    CHECK (zoom.getNumItems() == 5 && zoom.getItemText (1) == "ZOOM 100%", "Zoom menu: %d entries", zoom.getNumItems());
    zoom.setSelectedId (4, juce::sendNotificationSync);
    CHECK (proc.getZoom() == 3 && ed->getWidth() == juce::roundToInt (panelW * 1.5f), "choosing Zoom 150%% resizes the window (%d)", ed->getWidth());

    // The panel records the scopes only while it is open: with no note, one voice runs for the scopes; closed, none
    {
        Runner r;
        std::unique_ptr<juce::AudioProcessorEditor> open (r.proc.createEditor());
        r.run (10);
        CHECK (r.proc.getEngine().runningVoices() == 1, "panel open, no note: one voice runs for the scopes (%d)", r.proc.getEngine().runningVoices());
        CHECK (rmsOf (r.out, 0, r.out.size()) < 1.0e-6, "... silently");
        open.reset();
        r.run (10);
        CHECK (r.proc.getEngine().runningVoices() == 0, "panel closed, no note: nothing runs (%d)", r.proc.getEngine().runningVoices());
    }
}

// ------------------------------------------------------------------------------------------------ 7. drawing cost

// What is timed as "the live update" is exactly what the timer asks to have redrawn while notes are playing: every
// scope, plus any lamp or value that changed since the tick before.
static void testDrawingCost()
{
    for (const int z : { 1, 4 })
    {
        Runner r (48000.0, 512);
        auto& proc = r.proc;
        proc.setZoom (z);
        std::unique_ptr<juce::AudioProcessorEditor> edBase (proc.createEditor());
        auto* ed = dynamic_cast<TzulatorAudioProcessorEditor*> (edBase.get());
        if (ed == nullptr) { CHECK (false, "the panel opens"); return; }
        const float s = TzulatorAudioProcessor::kZooms[z];
        auto& panel = ed->getPanel();
        for (int note : { 48, 55, 60, 64 })
            r.noteOn (note);
        r.run (40);
        panel.tickNow();
        r.run (3);                      // about a thirtieth of a second later
        panel.tickNow();
        const auto areas = panel.lastTickAreas();
        const int all = panel.liveAreas().size();
        CHECK (areas.size() >= 8 && areas.size() <= 17 && areas.size() < all,
               "zoom %.0f%%: a tick while playing redraws the scopes and little else (%d of %d live parts)", s * 100.0f, areas.size(), all);

        juce::Image img (juce::Image::ARGB, ed->getWidth(), ed->getHeight(), true);
        juce::RectangleList<int> live;
        for (const auto& a : areas)
            live.add (a.toFloat().transformedBy (juce::AffineTransform::scale (s)).getSmallestIntegerContainer());
        auto timeIt = [&] (bool liveOnly, int n)
        {
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i)
            {
                juce::Graphics g (img);
                if (liveOnly) g.reduceClipRegion (live);
                ed->paintEntireComponent (g, true);
            }
            return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / n;
        };
        auto& backdrop = panel.getBackdrop();
        backdrop.setBufferedToImage (false);
        timeIt (false, 3);
        const double whole = timeIt (false, 20);
        backdrop.setBufferedToImage (true);
        timeIt (true, 3);
        const double tick = timeIt (true, 60);
        std::printf ("drawing at zoom %.0f%%: live update %.2f ms (%d parts), whole panel every time %.2f ms\n",
                     s * 100.0f, tick, areas.size(), whole);
        CHECK (tick < 0.6 * whole, "zoom %.0f%%: the live update (%.2f ms) is much lighter than drawing the whole panel (%.2f ms)", s * 100.0f, tick, whole);
        CHECK (tick < 6.0, "zoom %.0f%%: the live update takes %.2f ms (limit 6 ms; 30 updates a second)", s * 100.0f, tick);
    }
}

// ------------------------------------------------------------------------------------------------ 8. automation

static void testAutomation()
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        Runner r (rate, 512, true);
        std::mt19937 g (77u + (unsigned) rate);
        std::mt19937 noise (5u);
        r.sideSignal = [&noise] (long) { return std::uniform_real_distribution<float> (-1.0f, 1.0f) (noise); };
        auto ps = allParams (r.proc);
        for (int b = 0; b < 400; ++b)
        {
            for (auto* p : ps)
                if (std::uniform_int_distribution<int> (0, 5) (g) == 0)
                    p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
            if (b % 7 == 0) r.noteOn (36 + std::uniform_int_distribution<int> (0, 48) (g), 100);
            if (b % 11 == 0) r.noteOff (36 + std::uniform_int_distribution<int> (0, 48) (g), 200);
            if (b % 37 == 0) r.proc.setCurrentProgram ((b / 37) % presets::kNumPresets);
            r.run (1);
        }
        double mx;
        CHECK (finiteAndBounded (r.out, 20.0, mx), "automation at %.0f Hz: finite, max %g", rate, mx);
        std::printf ("heavy automation through the plugin, every control, %.0f Hz: max output %.2f\n", rate, mx);
    }
    // A block larger than the one announced, and an empty block
    {
        Runner r (48000.0, 64);
        juce::AudioBuffer<float> big (2, 4000);
        juce::MidiBuffer m;
        m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 10);
        big.clear();
        r.proc.processBlock (big, m);
        juce::AudioBuffer<float> none (2, 0);
        r.proc.processBlock (none, m);
        CHECK (big.getMagnitude (0, 0, 4000) > 0.01f && std::isfinite (big.getSample (0, 3999)), "an over-long block plays");
    }
}

// ------------------------------------------------------------------------------------------------ 9. CPU

static void testCpu()
{
    for (int q = 0; q < 3; ++q)
    {
        Runner r (48000.0, 512);
        set (r.proc, "quality", (float) q);
        for (int k = 0; k < 4; ++k) r.noteOn (48 + 4 * k);
        r.run (4);
        const auto t0 = std::chrono::steady_clock::now();
        const int blocks = (int) (6.0 * 48000.0 / 512.0);
        for (int b = 0; b < blocks; ++b) { r.buffer.clear(); r.proc.processBlock (r.buffer, r.midi); }
        const double c = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() / 6.0 * 100.0;
        std::printf ("plugin cpu (%% of one core, 48 kHz, 512 block), first-load sound, 4 notes, %dx: %.2f\n", Engine::factorFor (q), c);
        if (q == 1) CHECK (c < 12.0, "4 notes at 4x cost %.2f%% (limit 12%%)", c);
    }
}

// ------------------------------------------------------------------------------------------------ pictures

static void writeSnapshots (const juce::File& dir)
{
    dir.createDirectory();
    auto shoot = [&] (Runner& r, const juce::String& name, int zoom, std::vector<int> notes, int blocks = 60)
    {
        r.proc.setZoom (zoom);
        std::unique_ptr<juce::AudioProcessorEditor> editor (r.proc.createEditor());
        for (int n : notes) r.noteOn (n);
        for (int b = 0; b < blocks; b += 6)
        {
            r.run (6);
            if (auto* e = dynamic_cast<TzulatorAudioProcessorEditor*> (editor.get())) e->getPanel().tickNow();
        }
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        juce::PNGImageFormat png;
        juce::FileOutputStream out (dir.getChildFile (name));
        out.setPosition (0);
        out.truncate();
        png.writeImageToStream (image, out);
    };
    { Runner r; shoot (r, "panel-first-load-100.png", 1, { 45 }); }
    { Runner r; shoot (r, "panel-first-load-200.png", 4, { 48, 55, 64 }); }
    // the approved draft's setting: the TZ Origami example
    { Runner r; r.proc.setCurrentProgram (5); shoot (r, "panel-preset-tz-origami-100.png", 1, { 45 }, 200); }
    { Runner r (48000.0, 256, true);
      r.sideSignal = [] (long i) { return 0.7f * (float) std::sin (2.0 * 3.14159265358979 * 110.0 * (double) i / 48000.0); };
      set (r.proc, "fmFrom", 2.0f); set (r.proc, "fmDepth", 0.3f); set (r.proc, "cvFrom", 4.0f); set (r.proc, "cvAmount", 0.7f);
      set (r.proc, "cvDest", 1.0f); set (r.proc, "split", 0.2f); set (r.proc, "levelSaw", 0.6f); set (r.proc, "levelSquare", 0.4f);
      set (r.proc, "levelTri", 0.4f);
      shoot (r, "panel-sidechain-split-75.png", 0, { 40 }); }
    { Runner r; set (r.proc, "router", 0.0f); set (r.proc, "coarse", 7.3f); set (r.proc, "pitchSnap", 1.0f);
      set (r.proc, "pitchScale", 28.0f); set (r.proc, "softFrom", 3.0f); set (r.proc, "lfoRate", 30.0f); set (r.proc, "levelSaw", 0.7f);
      shoot (r, "panel-router-sync-125.png", 2, { 45 }); }
    { Runner r; set (r.proc, "ampMode", 1.0f); set (r.proc, "quality", 2.0f); set (r.proc, "lfoMode", 1.0f);
      set (r.proc, "coarse", 24.0f); shoot (r, "panel-drone-lfo-8x-150.png", 3, {}, 400); }
    // some factory presets
    { Runner r; r.proc.setCurrentProgram (1); shoot (r, "panel-preset-east-coast-100.png", 1, { 48, 55, 60 }); }
    { Runner r; r.proc.setCurrentProgram (4); shoot (r, "panel-preset-saw-polarity-100.png", 1, { 48 }, 200); }
    { Runner r; r.proc.setCurrentProgram (7); shoot (r, "panel-preset-chug-chug-125.png", 2, { 40 }); }
    { Runner r; r.proc.setCurrentProgram (13); shoot (r, "panel-preset-folding-tide-150.png", 3, {}, 400); }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    juce::File goldenDir (TZULATOR_GOLDEN_DIR);
    for (int i = 1; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        if (a == "--snapshot" && i + 1 < argc) { writeSnapshots (juce::File (argv[i + 1])); return 0; }
        if (a == "--write-golden") { writeGolden (goldenDir); return 0; }
    }

    {
        TzulatorAudioProcessor proc;
        testControlList (proc, goldenDir);
    }
    testSavedProjects (goldenDir);
    testInit();
    testPresets();
    testQuality();
    testMidiAndSidechain();
    testPanel();
    testDrawingCost();
    testAutomation();
    testCpu();

    std::printf ("plugin checks: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
