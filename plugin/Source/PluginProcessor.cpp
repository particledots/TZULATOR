#include "PluginProcessor.h"
#include "PluginEditor.h"

TzulatorAudioProcessor::TzulatorAudioProcessor()
    : AudioProcessor (BusesProperties()
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                        .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "Parameters", TzParams::createLayout())
{
    auto p = [this] (const char* id) { return apvts.getRawParameterValue (id); };
    namespace id = TzParams;
    coarse = p (id::coarse); fine = p (id::fine); lfoMode = p (id::lfoMode); split = p (id::split); fold = p (id::fold);
    fmDepth = p (id::fmDepth); fmCoupling = p (id::fmCoupling); fmMode = p (id::fmMode); router = p (id::router);
    cvDest = p (id::cvDest); cvAmount = p (id::cvAmount); syncDir = p (id::syncDir); reverse = p (id::reverse);
    fmFrom = p (id::fmFrom); syncFrom = p (id::syncFrom); softFrom = p (id::softFrom); cvFrom = p (id::cvFrom);
    srcRatio = p (id::srcRatio); srcFine = p (id::srcFine); srcWave = p (id::srcWave); srcKeys = p (id::srcKeys);
    lfoRate = p (id::lfoRate); lfoWave = p (id::lfoWave); scGain = p (id::scGain);
    for (int o = 0; o < 5; ++o) level[o] = p (id::level[o]);
    volume = p (id::volume);
    envA = p (id::envAttack); envD = p (id::envDecay); envS = p (id::envSustain); envR = p (id::envRelease);
    velocity = p (id::velocity); ampMode = p (id::ampMode);
    voices = p (id::voices); glide = p (id::glide); snap = p (id::pitchSnap); scale = p (id::pitchScale);
    key = p (id::pitchKey); quality = p (id::quality);
}

tzulator::Params TzulatorAudioProcessor::readParams() const
{
    auto f = [] (const std::atomic<float>* a) { return a->load (std::memory_order_relaxed); };
    auto i = [] (const std::atomic<float>* a) { return juce::roundToInt (a->load (std::memory_order_relaxed)); };

    tzulator::Params P;
    P.coarse = f (coarse); P.fine = f (fine); P.lfoMode = f (lfoMode) > 0.5f; P.split = f (split); P.fold = f (fold);
    P.fmDepth = f (fmDepth); P.fmCoupling = i (fmCoupling); P.fmMode = i (fmMode); P.router = i (router);
    P.cvDest = i (cvDest); P.cvAmount = f (cvAmount); P.syncDir = i (syncDir); P.reverse = f (reverse) > 0.5f;
    P.fmFrom = i (fmFrom); P.syncFrom = i (syncFrom); P.softFrom = i (softFrom); P.cvFrom = i (cvFrom);
    P.srcRatio = i (srcRatio); P.srcFine = f (srcFine); P.srcWave = i (srcWave); P.srcKeys = f (srcKeys) > 0.5f;
    P.lfoRate = f (lfoRate); P.lfoWave = i (lfoWave); P.scGain = f (scGain);
    for (int o = 0; o < 5; ++o) P.level[o] = f (level[o]);
    P.volume = f (volume);
    P.envAttack = f (envA); P.envDecay = f (envD); P.envSustain = f (envS); P.envRelease = f (envR);
    P.velocity = f (velocity); P.ampMode = i (ampMode);
    P.voices = i (voices); P.glide = f (glide); P.snap = i (snap); P.scale = i (scale); P.key = i (key);
    P.quality = i (quality);
    return P;
}

namespace
{
    // The four controls a preset leaves alone: the player's own pitch and quality set-up.
    bool isPlayersSetting (const juce::String& id)
    {
        return id == TzParams::pitchSnap || id == TzParams::pitchScale || id == TzParams::pitchKey || id == TzParams::quality;
    }
}

void TzulatorAudioProcessor::applyParams (const tzulator::Params& P)
{
    namespace id = TzParams;
    auto set = [this] (const char* name, float value)
    {
        jassert (! isPlayersSetting (name));
        if (auto* p = apvts.getParameter (name))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    };
    auto choice = [&set] (const char* name, int value) { set (name, (float) value); };
    auto flag = [&set] (const char* name, bool value) { set (name, value ? 1.0f : 0.0f); };

    set (id::coarse, P.coarse);          set (id::fine, P.fine);
    flag (id::lfoMode, P.lfoMode);
    set (id::split, P.split);            set (id::fold, P.fold);
    set (id::fmDepth, P.fmDepth);
    choice (id::fmCoupling, P.fmCoupling);
    choice (id::fmMode, P.fmMode);       choice (id::router, P.router);
    choice (id::cvDest, P.cvDest);       set (id::cvAmount, P.cvAmount);
    choice (id::syncDir, P.syncDir);     flag (id::reverse, P.reverse);
    choice (id::fmFrom, P.fmFrom);       choice (id::syncFrom, P.syncFrom);
    choice (id::softFrom, P.softFrom);   choice (id::cvFrom, P.cvFrom);
    choice (id::srcRatio, P.srcRatio);   set (id::srcFine, P.srcFine);
    choice (id::srcWave, P.srcWave);     flag (id::srcKeys, P.srcKeys);
    set (id::lfoRate, P.lfoRate);        choice (id::lfoWave, P.lfoWave);
    set (id::scGain, P.scGain);
    for (int o = 0; o < tzulator::kNumOutputs; ++o) set (id::level[o], P.level[o]);
    set (id::volume, P.volume);
    set (id::envAttack, P.envAttack);    set (id::envDecay, P.envDecay);
    set (id::envSustain, P.envSustain);  set (id::envRelease, P.envRelease);
    set (id::velocity, P.velocity);      choice (id::ampMode, P.ampMode);
    choice (id::voices, P.voices);       set (id::glide, P.glide);
}

void TzulatorAudioProcessor::setCurrentProgram (int index)
{
    index = juce::jlimit (0, getNumPrograms() - 1, index);
    if (index == 0)
    {
        // "Init": every control back to its default, except the player's own pitch and quality set-up.
        for (auto* base : getParameters())
            if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (base))
                if (! isPlayersSetting (p->paramID))
                    p->setValueNotifyingHost (p->getDefaultValue());
    }
    else
        applyParams (tzulator::presets::get (index));
    programIndex = index;
    presetShown = index;
}

void TzulatorAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.setParams (readParams());
    engine.prepare (sampleRate, samplesPerBlock);
    setLatencySamples (juce::roundToInt (engine.latencySamples()));
    sidechainCopy.setSize (1, juce::jmax (samplesPerBlock, 8192), false, false, true);
}

bool TzulatorAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    if (layouts.inputBuses.isEmpty())
        return true;
    const auto in = layouts.getChannelSet (true, 0);
    return in.isDisabled() || in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void TzulatorAudioProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn())                          engine.noteOn (m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff())                    engine.noteOff (m.getNoteNumber());
    else if (m.isPitchWheel())                 engine.pitchBend ((float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f);
    else if (m.isControllerOfType (1))         engine.modWheel ((float) m.getControllerValue() / 127.0f);
    else if (m.isChannelPressure())            engine.aftertouch ((float) m.getChannelPressureValue() / 127.0f);
    else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff();
}

void TzulatorAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    engine.setParams (readParams());

    auto out = getBusBuffer (buffer, false, 0);
    const int numCh = out.getNumChannels();
    const int n = buffer.getNumSamples();
    if (numCh == 0 || n == 0) { midi.clear(); return; }

    // The side chain shares memory with the output, so it is mixed to mono and put aside first.
    const float* side = nullptr;
    if (getBusCount (true) > 0 && getBus (true, 0)->isEnabled())
    {
        auto in = getBusBuffer (buffer, true, 0);
        const int inCh = in.getNumChannels();
        if (inCh > 0)
        {
            if (sidechainCopy.getNumSamples() < n) sidechainCopy.setSize (1, n, false, false, true);
            float* d = sidechainCopy.getWritePointer (0);
            juce::FloatVectorOperations::copy (d, in.getReadPointer (0), n);
            if (inCh > 1)
            {
                juce::FloatVectorOperations::add (d, in.getReadPointer (1), n);
                juce::FloatVectorOperations::multiply (d, 0.5f, n);
            }
            side = d;
        }
    }

    float* chans[2] = { out.getWritePointer (0), out.getWritePointer (numCh > 1 ? 1 : 0) };
    const int useCh = numCh > 1 ? 2 : 1;

    // Render up to each MIDI event, then apply it, so notes start exactly where they are in the bar.
    auto render = [&] (int from, int to)
    {
        float* seg[2] = { chans[0] + from, chans[1] + from };
        engine.process (seg, useCh, to - from, side != nullptr ? side + from : nullptr);
    };
    int pos = 0;
    for (const auto meta : midi)
    {
        const int at = juce::jlimit (0, n, meta.samplePosition);
        if (at > pos) { render (pos, at); pos = at; }
        handleMidi (meta.getMessage());
    }
    if (pos < n) render (pos, n);
    for (int c = 2; c < numCh; ++c)
        out.clear (c, 0, n);
    midi.clear();
}

juce::AudioProcessorEditor* TzulatorAudioProcessor::createEditor()
{
    return new TzulatorAudioProcessorEditor (*this);
}

void TzulatorAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("zoom", zoom.load(), nullptr);
    if (presetShown.load() >= 0)
        state.setProperty ("preset", presetShown.load(), nullptr);       // which Preset menu entry was chosen last
    if (auto xml = state.createXml())
    {
        xml->setAttribute ("pluginVersion", JucePlugin_VersionString);
        copyXmlToBinary (*xml, destData);
    }
}

void TzulatorAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            const auto tree = juce::ValueTree::fromXml (*xml);
            apvts.replaceState (tree);
            if (tree.hasProperty ("zoom")) setZoom ((int) tree["zoom"]);
            // A saved state with no "preset" entry: the menu then shows "Custom".
            const int shown = tree.hasProperty ("preset") ? juce::jlimit (0, getNumPrograms() - 1, (int) tree["preset"]) : -1;
            presetShown = shown;
            programIndex = juce::jmax (0, shown);
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TzulatorAudioProcessor();
}
