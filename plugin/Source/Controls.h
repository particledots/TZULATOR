// The panel's own controls: knobs, switches (pill rows, lamp lists, option lamps), patch lamps, menus, and the look.
// Copied from TESALATOR. New here: the horizontal Wavefold fader and the momentary Charge Direction button.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Style.h"

class TzLookAndFeel : public juce::LookAndFeel_V4
{
public:
    TzLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    // The Wavefold fader: a slot with a cream cap, as on the module.
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override { return 10; }
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return TzStyle::menuFont(); }
    juce::Font getPopupMenuFont() override { return TzStyle::font (13.0f); }
    juce::Font getSliderPopupFont (juce::Slider&) override { return TzStyle::font (13.0f); }
    juce::Font getLabelFont (juce::Label&) override { return TzStyle::menuFont(); }

    // The room a closed menu has for its text (panel units): the text is centred left of the arrow and must not reach it.
    static float menuTextRoom (const juce::ComboBox& box) { return (float) box.getWidth() - 20.0f; }
};

// A knob bound to one parameter: a black skirt with a cream cap and a dark pointer line, inside its gold range arc.
// The bounds are the arc's square plus 2 units, so the whole ring can be grabbed.
class TzKnob : public juce::Slider
{
public:
    TzKnob (juce::AudioProcessorValueTreeState&, const char* paramId);
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// A horizontal fader bound to one parameter.
class TzFader : public juce::Slider
{
public:
    TzFader (juce::AudioProcessorValueTreeState&, const char* paramId);
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// A round push button bound to an on/off parameter: on while it is held down, off when let go.
class TzButton : public juce::Component
{
public:
    explicit TzButton (juce::RangedAudioParameter&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { press(); }
    void mouseUp (const juce::MouseEvent&) override { release(); }
    void press();               // what the mouse does (also used by the check program)
    void release();
    bool isDown() const { return on; }
private:
    juce::RangedAudioParameter& param;
    bool on = false, held = false;
    juce::ParameterAttachment attachment;
};

// A switch bound to one parameter, drawn in one of three ways:
//   Pill:   a row of choices in a gold pill; the chosen one is lit by a blue lamp. Segments are as wide as their labels need.
//   List:   choices stacked with a lamp each.
//   Option: one on/off lamp with its label.
class TzSegments : public juce::Component
{
public:
    enum class Kind { Pill, List, Option };
    TzSegments (juce::RangedAudioParameter&, juce::StringArray labels, Kind kind, float rowHeight = 15.0f);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    const juce::StringArray& getLabels() const { return labels; }
    // True when every label fits its segment / row (for the check program).
    bool labelsFit() const;
    // The width a pill needs at least for its labels; the width an Option needs.
    static float pillMinWidth (const juce::StringArray&);
    static float optionWidth (const juce::String& label);

private:
    std::vector<float> pillEdges() const;      // x of every segment border, 0 .. width
    juce::RangedAudioParameter& param;
    juce::StringArray labels;
    Kind kind;
    float rowH;
    int selected = 0;
    juce::ParameterAttachment attachment;
};

// One lamp of the patch bay, bound to a choice parameter: lit when the parameter is at 'value'. Clicking it patches that
// source; clicking it while lit unplugs the row (value 0). It may carry a label to the right of the lamp.
// All the lamps of a row share one parameter, so a row takes one source.
class TzRouteLamp : public juce::Component
{
public:
    TzRouteLamp (juce::RangedAudioParameter&, int value, juce::String label = {});
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { click(); }
    void click();                                  // what a mouse click does (also used by the check program)
    bool isLit() const { return selected == value; }
    static constexpr float kLampX = 7.0f;          // the lamp's centre, from the component's left edge
    static float widthFor (const juce::String& label);
private:
    juce::RangedAudioParameter& param;
    int value;
    juce::String label;
    int selected = 0;
    juce::ParameterAttachment attachment;
};

// A drop-down menu bound to a choice parameter.
class TzMenu : public juce::ComboBox
{
public:
    TzMenu (juce::AudioProcessorValueTreeState&, const char* paramId, const juce::String& name);
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
};
