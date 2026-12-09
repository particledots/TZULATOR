// The TZULATOR panel in the "gold sections" look. Laid out at 720 x 806 units like the approved draft (2026-12-09) and
// scaled to the window by the Zoom menu (75% to 200%, saved with the project).
//
// Drawing is split in two so the panel stays light to draw (as in TESALATOR):
//   - the fixed artwork (frames, titles, labels, the patch bay's lines, the flow lines) is a child component drawn once
//     into a stored picture (again only when the window opens or the zoom changes);
//   - 30 times a second only the live parts are redrawn: the scopes, the lamps, the two connections that switches move,
//     and any value text that has changed. Nothing is drawn while the window is closed.

#pragma once

#include "PluginProcessor.h"
#include "Controls.h"
#include <array>

class TzulatorPanel : public juce::Component, private juce::Timer
{
public:
    explicit TzulatorPanel (TzulatorAudioProcessor&);
    ~TzulatorPanel() override;

    void paintOverChildren (juce::Graphics&) override;
    void attachPopups (juce::Component* parent);
    void tickNow() { timerCallback(); }     // for the check program: what the timer does 30 times a second

    std::function<void (int)> onZoomChosen;
    juce::ComboBox& getZoomMenu() { return zoomMenu; }

    // For the check program: the fixed artwork layer, and the areas that can be redrawn 30 times a second (panel units).
    juce::Component& getBackdrop() { return backdrop; }
    juce::Array<juce::Rectangle<int>> liveAreas() const;
    // For the check program: what the last tick asked to have redrawn (panel units).
    const juce::Array<juce::Rectangle<int>>& lastTickAreas() const { return tickAreas; }
    // For the check program: the box of every text the artwork and the live parts draw now (panel units).
    std::vector<juce::Rectangle<float>> textBoxes();
    // For the check program: a control by its parameter id ("id:value" for a patch lamp), and the Preset menu.
    juce::Component* findControl (const juce::String& id) const;
    juce::ComboBox& getPresetMenu() { return presetMenu; }
    // For the check program: what a live part shows now ("" if there is none for that id).
    juce::String shownText (const juce::String& id) const;
    // For the check program: a scope's line (-1..+1), in the order square, saw, triangle, sine, wave, mix, source, LFO.
    const std::vector<float>& scopeLine (int view) const { return traces[(size_t) view]; }

    static constexpr int kNumScopeViews = 8;

private:
    struct Backdrop : public juce::Component
    {
        void paint (juce::Graphics& g) override { TzulatorPanel::paintArt (g); }
    };
    // One live part: where it is, how to draw it, and what it depends on (redrawn when that changes).
    struct Live
    {
        juce::String id;                                    // the control it belongs to
        juce::Rectangle<float> area;
        std::function<juce::String()> state;                // what is shown now
        std::function<void (juce::Graphics&, const juce::String&)> draw;
        juce::String shown;
    };

    static void paintArt (juce::Graphics&);
    void timerCallback() override;
    void keep (const juce::String& name, std::unique_ptr<juce::Component>, juce::Rectangle<float>);
    void knob (const char* id, float cx, float cy, float ring);
    void segs (const char* id, juce::StringArray labels, juce::Rectangle<float> r, TzSegments::Kind kind, float rowH = 15.0f);
    TzMenu& menu (const char* id, const juce::String& name, juce::Rectangle<float> r);
    void lamp (const char* id, int value, float cx, float cy);
    void caption (const char* id, const char* words, float x, float y, juce::Justification, float size, float spacing,
                  juce::Colour);
    void value (const char* id, float x, float y, float width, juce::Justification, std::function<juce::String()> text);
    void updateScope (int view, bool slow, int end);
    void updateDimming();
    void updatePresetMenu();
    bool isDimmed (const juce::String& id) const;

    TzulatorAudioProcessor& proc;
    TzLookAndFeel lnf;
    Backdrop backdrop;
    std::vector<std::unique_ptr<juce::Component>> owned;
    std::vector<std::pair<juce::String, juce::Component*>> byId;
    std::vector<Live> lives;
    juce::Array<juce::Rectangle<int>> tickAreas;
    juce::ComboBox presetMenu, zoomMenu;
    TzMenu* qualityMenu = nullptr;
    TzMenu* scaleMenu = nullptr;
    int shownPresetId = -2;                                    // what the Preset menu shows (see updatePresetMenu)
    std::array<std::vector<float>, kNumScopeViews> traces;     // each scope's line, -1..+1
    float mixGain = 1.0f;
    float outLevel = 0.0f, sideLevel = 0.0f;                   // the lamps' levels (rise at once, fall gently)
    int forwardsFor = 0, backwardsFor = 0;                     // ticks the CORE lamps stay lit
};

class TzulatorAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit TzulatorAudioProcessorEditor (TzulatorAudioProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    TzulatorPanel& getPanel() { return panel; }

private:
    void applyZoom (int zoomIndex);
    TzulatorAudioProcessor& proc;
    TzulatorPanel panel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TzulatorAudioProcessorEditor)
};
