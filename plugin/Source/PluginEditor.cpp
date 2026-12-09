#include "PluginEditor.h"

using namespace TzStyle;
using Kind = TzSegments::Kind;
using J = juce::Justification;

namespace
{
    // Section geometry (panel units), shared by the controls and the artwork. The numbers are the approved draft's.
    constexpr float kAY = 94.0f, kAH = 80.0f;                     // row A: side chain, Source osc, LFO
    constexpr float kBY = 188.0f, kBH = 114.0f;                   // row B: the patch bay
    constexpr float kCY = 316.0f, kCH = 104.0f, kCvH = 192.0f;    // row C: sync, FM, CV (CV reaches down past row D)
    constexpr float kDY = 432.0f, kDH = 76.0f;                    // row D: the oscillator
    constexpr float kBus1 = 518.0f;                               // the core's line to the five shapes
    constexpr float kEY = 528.0f, kEH = 164.0f, kBus2 = 702.0f;   // row E: the five outputs and their levels
    constexpr float kFY = 714.0f, kFH = 82.0f;                    // row F: voices, envelope, output
    constexpr float kCoreX = 150.0f, kOutX = 640.0f;
    constexpr float kRouterY = kCY + 87.0f;                       // the Signal Router switch's middle

    struct Column { float x; int patch; const char* name; };
    constexpr float kXSc = 110.0f, kXSrc = 166.0f, kXLfo = 500.0f;    // the three outside sources' lines
    constexpr Column kColumns[] = {
        { kXSc, tzulator::PatSidechain, "SIDE CH" }, { kXSrc, tzulator::PatSource, "SOURCE" },
        { 242.0f, tzulator::PatSquare, "SQUARE" }, { 286.0f, tzulator::PatTri, "TRI" }, { 328.0f, tzulator::PatSine, "SINE" },
        { 370.0f, tzulator::PatSaw, "SAW" }, { 412.0f, tzulator::PatWave, "WAVE" }, { kXLfo, tzulator::PatLfo, "LFO" },
        { 546.0f, tzulator::PatEnvelope, "ENV" }, { 590.0f, tzulator::PatVelocity, "VEL" },
        { 634.0f, tzulator::PatModWheel, "WHEEL" }, { 678.0f, tzulator::PatAftertouch, "TOUCH" } };
    constexpr float kRowY[4] = { 230.0f, 248.0f, 266.0f, 284.0f };    // TO FM, TO SYNC, TO SOFT, TO CV

    // The five output sections in the order of enum tzulator::Output, and where each one's lines meet them.
    struct Shape { float x, w; const char* title; float in; float centre() const { return x + w * 0.5f; } };
    constexpr Shape kShapes[5] = { { 14.5f, 107.5f, "SQUARE", 100 }, { 362, 158, "SAWTOOTH", 482 }, { 130, 108, "TRI", 184 },
                                   { 246, 108, "SINE", 322 }, { 528, 177.5f, "WAVEFOLD", 646 } };

    // The scopes: the five outputs (as enum Output), the mix, the Source oscillator, the LFO.
    enum ScopeView { vSquare, vSaw, vTri, vSine, vWave, vMix, vSource, vLfo, vCount };
    const juce::Rectangle<float> kScopes[vCount] = {
        { 22, 540, 92.5f, 90 }, { 370, 540, 142, 52 }, { 138, 540, 92, 90 }, { 254, 540, 92, 90 }, { 536, 540, 161.5f, 52 },
        { 518, 730, 100, 40 }, { 330, 104, 118, 60 }, { 618, 104, 76, 60 } };
    constexpr float kScopeAmp[vCount] = { 0.30f, 0.36f, 0.30f, 0.30f, 0.36f, 0.40f, 0.36f, 0.36f };    // x the box height

    constexpr float kEnvX = 214.0f, kEnvStep = 44.0f, kVelX = 400.0f, kEnvCy = 740.0f;
    constexpr float kOutLampX = 534.0f, kOutLampStep = 17.0f, kOutLampY = 783.0f;
    constexpr float kOutThresholds[5] = { -36.0f, -24.0f, -12.0f, -6.0f, 0.0f };     // dB
    constexpr float kLevelY = 662.0f;
    // The frame of a section with its title set into the top line.
    void frame (juce::Graphics& g, float x, float y, float w, float h, const juce::String& title, float offset = 18.0f)
    {
        g.setColour (gold());
        g.drawRoundedRectangle (x, y, w, h, 10.0f, 0.9f);
        const float tw = widthOf (title, capsFont());
        const float tx = x + offset;
        g.setColour (panel());
        g.fillRect (tx - 6.0f, y - 5.0f, tw + 12.0f, 10.0f);
        textIn (g, title, capsFont(), tx, y + 4.0f, goldText(), juce::Justification::centredLeft);
    }

    void dot (juce::Graphics& g, float x, float y)
    {
        g.setColour (gold());
        g.fillEllipse (x - 1.8f, y - 1.8f, 3.6f, 3.6f);
    }

    void node (juce::Graphics& g, float x, float y)
    {
        g.setColour (panel());
        g.fillEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f);
        g.setColour (gold());
        g.drawEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f, 0.9f);
    }

    void stroke (juce::Graphics& g, float x1, float y1, float x2, float y2)
    {
        g.setColour (gold());
        if (x1 == x2) g.fillRect (x1 - 0.45f, juce::jmin (y1, y2), 0.9f, std::fabs (y2 - y1));
        else          g.fillRect (juce::jmin (x1, x2), y1 - 0.45f, std::fabs (x2 - x1), 0.9f);
    }

    void arrow (juce::Graphics& g, float x, float y, char towards = 'd')
    {
        juce::Path p;
        if (towards == 'd')      { p.startNewSubPath (x - 3.0f, y - 5.0f); p.lineTo (x, y); p.lineTo (x + 3.0f, y - 5.0f); }
        else if (towards == 'l') { p.startNewSubPath (x + 5.0f, y - 3.0f); p.lineTo (x, y); p.lineTo (x + 5.0f, y + 3.0f); }
        else                     { p.startNewSubPath (x - 5.0f, y - 3.0f); p.lineTo (x, y); p.lineTo (x - 5.0f, y + 3.0f); }
        g.setColour (gold());
        g.strokePath (p, juce::PathStrokeType (0.9f));
    }

    // A line running down that hops over every line it crosses (given by their heights, top first).
    void downWithHops (juce::Graphics& g, float x, float y1, float y2, std::initializer_list<float> over)
    {
        juce::Path p;
        p.startNewSubPath (x, y1);
        for (float r : over)
            if (r > y1 && r < y2)
            {
                p.lineTo (x, r - 4.0f);
                p.addCentredArc (x, r, 4.0f, 4.0f, 0.0f, 0.0f, juce::MathConstants<float>::pi, false);
            }
        p.lineTo (x, y2);
        g.setColour (gold());
        g.strokePath (p, juce::PathStrokeType (0.9f));
    }

    // A built-in connection (dashed): what a switch connects until something is patched there.
    void dashed (juce::Graphics& g, std::initializer_list<juce::Point<float>> points)
    {
        const float dashes[2] = { 3.0f, 3.0f };
        g.setColour (gold());
        const auto* p = points.begin();
        for (size_t i = 0; i + 1 < points.size(); ++i)
            g.drawDashedLine ({ p[i], p[i + 1] }, dashes, 2, 0.9f);
    }

    void label (juce::Graphics& g, const char* s, float x, float y, juce::Justification j = juce::Justification::centred,
                juce::Colour c = text())
    {
        textIn (g, juce::String::fromUTF8 (s), labelFont(), x, y, c, j);
    }

    void rowTitle (juce::Graphics& g, const char* s, float x, float y, juce::Justification j = juce::Justification::centredLeft)
    {
        textIn (g, s, rowFont(), x, y, goldText(), j);
    }

    void smallText (juce::Graphics& g, const juce::String& s, float x, float y, float size, float spacing,
                    juce::Justification j = juce::Justification::centred, juce::Colour c = muted())
    {
        textIn (g, s, font (size, false, spacing), x, y, c, j);
    }

    void scopeBox (juce::Graphics& g, juce::Rectangle<float> r)
    {
        g.setColour (juce::Colour (0xFF0F0F11));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (gold().withAlpha (0.45f));
        g.drawRoundedRectangle (r.reduced (0.4f), 4.0f, 0.8f);
        g.setColour (text().withAlpha (0.10f));
        g.fillRect (r.getX() + 4.0f, r.getCentreY() - 0.3f, r.getWidth() - 8.0f, 0.6f);
    }

    // The Coarse value on the panel (one decimal at most, so it fits between the two knobs).
    juce::String coarseText (float v)
    {
        const float r = std::round (v * 10.0f) / 10.0f;
        const bool whole = std::fabs (r - std::round (r)) < 0.005f;
        return (r > 0.049f ? "+" : "") + (whole ? juce::String (juce::roundToInt (r)) : juce::String (r, 1)) + " st";
    }

    juce::String hzText (float hz)
    {
        const int decimals = hz < 0.1f ? 3 : (hz < 10.0f ? 2 : 1);
        return juce::String (hz, decimals) + " Hz";
    }

    // One cycle of an LFO shape, for the LFO's picture (phase 0..1, value -1..+1).
    float lfoShape (int wave, float p)
    {
        switch (wave)
        {
            case tzulator::LfoSine:     return std::sin (juce::MathConstants<float>::twoPi * p);
            case tzulator::LfoTri:      return p < 0.25f ? 4.0f * p : (p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f);
            case tzulator::LfoRampUp:   return 2.0f * p - 1.0f;
            case tzulator::LfoRampDown: return 1.0f - 2.0f * p;
            case tzulator::LfoSquare:   return p < 0.5f ? 1.0f : -1.0f;
            default:
            {
                const float steps[6] = { 0.35f, -0.7f, 0.9f, -0.15f, -0.9f, 0.55f };     // a picture of "random steps"
                return steps[juce::jlimit (0, 5, (int) (p * 6.0f))];
            }
        }
    }
}

// ================================================================================================ panel

TzulatorPanel::TzulatorPanel (TzulatorAudioProcessor& p) : proc (p)
{
    setLookAndFeel (&lnf);
    using namespace TzParams;
    auto& state = proc.getValueTreeState();

    // The fixed artwork, drawn once into a stored picture
    backdrop.setBounds (0, 0, panelW, panelH);
    backdrop.setInterceptsMouseClicks (false, false);
    backdrop.setBufferedToImage (true);
    addAndMakeVisible (backdrop);

    // Header: Zoom
    for (int i = 0; i < TzulatorAudioProcessor::kNumZooms; ++i)
        zoomMenu.addItem ("ZOOM " + juce::String (juce::roundToInt (TzulatorAudioProcessor::kZooms[i] * 100.0f)) + "%", i + 1);
    zoomMenu.setSelectedId (proc.getZoom() + 1, juce::dontSendNotification);
    zoomMenu.setBounds (604, 14, 96, 22);
    zoomMenu.setName ("Zoom");
    zoomMenu.onChange = [this]
    {
        const int z = zoomMenu.getSelectedId() - 1;
        if (z >= 0 && onZoomChosen) onZoomChosen (z);
    };
    addAndMakeVisible (zoomMenu);

    // Preset row: the Preset menu (Init + the factory presets) and the Quality menu
    presetMenu.setName ("Preset");
    for (int i = 0; i < proc.getNumPrograms(); ++i)
        presetMenu.addItem (proc.getProgramName (i), i + 1);
    presetMenu.setBounds (30, 59, 460, 22);
    addAndMakeVisible (presetMenu);
    presetMenu.onChange = [this]
    {
        const int id = presetMenu.getSelectedId();
        if (id > 0) { proc.setCurrentProgram (id - 1); shownPresetId = id - 1; }
    };
    updatePresetMenu();
    qualityMenu = &menu (quality, "Quality", { 590, 59, 100, 22 });
    qualityMenu->changeItemText (3, "8x heavy");                      // the list's third entry (8x) is the CPU-hungry one

    // Row A: side chain, Source oscillator, LFO
    knob (scGain, 52, 128, 15);
    knob (srcRatio, 166, 128, 15);
    knob (srcFine, 216, 128, 15);
    segs (srcWave, { "SINE", "TRI", "SAW", "SQUARE" }, { 248, 101, 66, 54 }, Kind::List, 13.5f);
    segs (srcKeys, { "KEYS" }, { 246, 156, TzSegments::optionWidth ("KEYS"), 14 }, Kind::Option);
    knob (lfoRate, 500, 128, 15);
    menu (lfoWave, "LFO wave", { 526, 118, 82, 20 });

    // Row B: the patch bay. A lamp where each destination's row crosses a source's line
    const char* rows[4] = { fmFrom, syncFrom, softFrom, cvFrom };
    for (int r = 0; r < 4; ++r)
        for (const auto& c : kColumns)
        {
            // The two syncs take only the Source oscillator, the side chain or the LFO (same numbers as in the patch list).
            if ((r == 1 || r == 2) && c.patch != tzulator::PatSource && c.patch != tzulator::PatSidechain
                && c.patch != tzulator::PatLfo)
                continue;
            lamp (rows[r], c.patch, c.x, kRowY[r]);
        }

    // Row C: sync, FM, CV
    segs (syncDir, { "UP", "FOLLOW", "DOWN" }, { 25, kCY + 26, 70, 45 }, Kind::List);
    {
        auto* param = dynamic_cast<juce::RangedAudioParameter*> (state.getParameter (reverse));
        jassert (param != nullptr);
        keep (reverse, std::make_unique<TzButton> (*param), { 166, kCY + 30, 32, 32 });
    }
    knob (fmDepth, 260, kCY + 42, 17);
    segs (fmCoupling, { "AC", "DC" }, { 298, kCY + 14, 210, 20 }, Kind::Pill);
    segs (fmMode, { "TRAD", "THRU-ZERO" }, { 298, kCY + 40, 210, 20 }, Kind::Pill);
    segs (router, { "SYNC", "OFF", "CV" }, { 298, kRouterY - 10, 210, 20 }, Kind::Pill);
    knob (cvAmount, 570, kCY + 87, 19);
    segs (cvDest, { "WAVEFOLD", "SPLIT" }, { 605, kCY + 78, 92, 36 }, Kind::List, 18.0f);

    // Row D: the oscillator
    knob (coarse, 54, kDY + 34, 22);
    knob (fine, 128, kDY + 34, 15);
    segs (lfoMode, { "LFO" }, { 154, kDY + 14, TzSegments::optionWidth ("LFO"), 14 }, Kind::Option);
    segs (pitchSnap, { "OFF", "SEMI", "STEPS" }, { 286, kDY + 14, 226, 20 }, Kind::Pill);
    scaleMenu = &menu (pitchScale, "Scale", { 286, kDY + 44, 180, 20 });
    scaleMenu->changeItemText (1, "Scale Off");                       // so the closed menu says what is off
    menu (pitchKey, "Key", { 470, kDY + 44, 42, 20 });

    // Row E: the five outputs and their levels
    knob (split, 398, 613, 15);
    keep (fold, std::make_unique<TzFader> (state, fold), { 538, 608, 156, 20 });
    for (int o = 0; o < 5; ++o)
        knob (level[o], kShapes[o].centre(), kLevelY, 15);

    // Row F: voices, envelope, output
    menu (voices, "Voices", { 24, 736, 82, 20 });
    knob (glide, 142, 742, 15);
    const char* env[4] = { envAttack, envDecay, envSustain, envRelease };
    for (int k = 0; k < 4; ++k)
        knob (env[k], kEnvX + kEnvStep * (float) k, kEnvCy, 15);
    knob (velocity, kVelX, kEnvCy, 15);
    segs (ampMode, { "ENV", "DRONE" }, { 429, 727, 66, 40 }, Kind::List, 20.0f);
    knob (volume, 660, 744, 16);

    // ---------------------------------------------------------------- the live parts
    // Scopes (redrawn every tick; the picture's data comes from updateScope)
    for (int v = 0; v < vCount; ++v)
    {
        traces[(size_t) v].assign (2 * (size_t) (juce::roundToInt (kScopes[v].getWidth()) - 8) + 1, 0.0f);     // two points per unit
        const juce::String owner = v == vSource ? srcWave : (v == vLfo ? lfoWave : "");
        lives.push_back ({ "scope" + juce::String (v), kScopes[v].expanded (1.0f), [] { return juce::String(); },
                           [this, v, owner] (juce::Graphics& g, const juce::String&)
                           {
                               const auto& t = traces[(size_t) v];
                               const auto sc = kScopes[v];
                               const float amp = kScopeAmp[v];
                               const float a = owner.isNotEmpty() && isDimmed (owner) ? dimAlpha : 1.0f;
                               auto yOf = [&] (float x) { return sc.getCentreY() - juce::jlimit (-1.36f, 1.36f, x) * sc.getHeight() * amp; };
                               juce::Path path;
                               for (size_t i = 0; i < t.size(); ++i)
                               {
                                   const juce::Point<float> pt (sc.getX() + 4.0f + 0.5f * (float) i, yOf (t[i]));
                                   if (i == 0) path.startNewSubPath (pt); else path.lineTo (pt);
                               }
                               g.setColour (text().withAlpha (0.85f * a));
                               g.strokePath (path, juce::PathStrokeType (1.2f));
                               if (v == vLfo)       // a dot where the LFO is now
                               {
                                   const float ph = proc.getEngine().lfoPhase();
                                   const float x = sc.getX() + 4.0f + ph * 0.5f * (float) (t.size() - 1);
                                   const int wave = juce::roundToInt (proc.getValueTreeState().getRawParameterValue (TzParams::lfoWave)->load());
                                   g.setColour (TzStyle::lamp().withMultipliedAlpha (a));
                                   g.fillEllipse (x - 2.4f, yOf (lfoShape (wave, ph)) - 2.4f, 4.8f, 4.8f);
                               }
                           }, {} });
    }

    // The two connections that switches move (only true connections are drawn)
    lives.push_back ({ "cvLine", { 504.0f, kCY + kCvH - 2.0f, 182.0f, kEY - kCY - kCvH + 2.0f },
                       [this] { return juce::String (proc.readParams().cvDest == tzulator::CvSplit ? "split" : "wave"); },
                       [] (juce::Graphics& g, const juce::String& s)
                       {
                           if (s == "wave")
                           {
                               stroke (g, 680, kCY + kCvH, 680, kEY);
                               arrow (g, 680, kEY - 0.5f);
                           }
                           else          // to the sawtooth's Split, hopping over the core's line
                           {
                               const float y = kCY + kCvH + 4.0f;
                               stroke (g, 540, kCY + kCvH, 540, y);
                               stroke (g, 510, y, 540, y);
                               downWithHops (g, 510, y - 0.4f, kEY, { kBus1 });
                               arrow (g, 510, kEY - 0.5f);
                           }
                       }, {} });
    lives.push_back ({ "routerLine", { 112.0f, 343.0f, 188.0f, 65.0f },
                       [this]
                       {
                           const auto P = proc.readParams();
                           return juce::String (P.router == tzulator::RouterSync && P.fmFrom != tzulator::PatOff
                                                && P.syncFrom == tzulator::SyncOff ? "on" : "");
                       },
                       [] (juce::Graphics& g, const juce::String& s)
                       {
                           if (s.isEmpty()) return;
                           dashed (g, { { 298.0f, kRouterY }, { 126.0f, kRouterY }, { 126.0f, kCY + 33 }, { 117.0f, kCY + 33 } });
                       }, {} });
    lives.push_back ({ "routerLine", { 508.0f, kRouterY - 5.0f, 40.0f, 10.0f },
                       [this]
                       {
                           const auto P = proc.readParams();
                           return juce::String (P.router == tzulator::RouterCv && P.fmFrom != tzulator::PatOff
                                                && P.cvFrom == tzulator::PatOff ? "on" : "");
                       },
                       [] (juce::Graphics& g, const juce::String& s)
                       {
                           if (s.isEmpty()) return;
                           dashed (g, { { 508.0f, kRouterY }, { 544.0f, kRouterY } });
                           arrow (g, 546.0f, kRouterY, 'r');
                       }, {} });

    // Which way the core is running
    lives.push_back ({ "core", { 154.0f, kDY + 42.0f, 90.0f, 32.0f },
                       [this] { return juce::String (forwardsFor > 0 ? "1" : "0") + (backwardsFor > 0 ? "1" : "0"); },
                       [] (juce::Graphics& g, const juce::String& s)
                       {
                           const char* names[2] = { "FORWARDS", "BACKWARDS" };
                           for (int i = 0; i < 2; ++i)
                           {
                               const bool on = s[i] == '1';
                               const float y = kDY + 50.0f + 16.0f * (float) i;
                               drawLamp (g, 162.0f, y, on, on ? 3.2f : 3.0f);
                               smallText (g, names[i], 171.0f, y + 3.6f, 10.0f, 0.8f, J::centredLeft, on ? text() : muted());
                           }
                       }, {} });

    // The names of the controls that can be dimmed (they dim with their control)
    const auto centre = J (J::centred), left = J (J::centredLeft);
    caption (scGain, "GAIN", 52, 156, centre, 10.0f, 1.2f, text());
    caption (srcRatio, "RATIO", 166, 156, centre, 10.0f, 1.2f, text());
    caption (srcFine, "FINE", 216, 156, centre, 10.0f, 1.2f, text());
    caption (lfoRate, "RATE", 500, 156, centre, 10.0f, 1.2f, text());
    caption (syncDir, "HARD SYNC", 26, kCY + 20, left, 9.0f, 0.8f, muted());
    caption (fmDepth, "DEPTH", 260, kCY + 74, centre, 10.0f, 1.2f, text());
    caption (router, "ROUTER: FM INPUT ALSO GOES TO", 403, kCY + 72, centre, 9.0f, 0.8f, muted());
    caption (cvAmount, "AMOUNT", 570, kCY + 118, centre, 10.0f, 1.2f, text());
    caption (cvDest, "GOES TO", 612, kCY + 72, left, 9.0f, 0.8f, muted());
    caption (voices, "NOTES", 65, 772, centre, 10.0f, 1.2f, text());
    caption (envAttack, "ATK", kEnvX, 771, centre, 10.0f, 1.2f, text());
    caption (envDecay, "DEC", kEnvX + kEnvStep, 771, centre, 10.0f, 1.2f, text());
    caption (envSustain, "SUS", kEnvX + 2 * kEnvStep, 771, centre, 10.0f, 1.2f, text());
    caption (envRelease, "REL", kEnvX + 3 * kEnvStep, 771, centre, 10.0f, 1.2f, text());
    caption (velocity, "VELOCITY", kVelX, 771, centre, 10.0f, 1.2f, text());

    // Value texts
    auto P = [this] { return proc.readParams(); };
    value (scGain, 52, 168, 44, centre, [P] { return gainText (P().scGain); });
    value (srcRatio, 166, 168, 40, centre, [P] { return ratioText (P().srcRatio); });
    value (srcFine, 216, 168, 44, centre, [P] { return centText (P().srcFine); });
    value (lfoRate, 500, 168, 48, centre, [P] { return rateText (P().lfoRate); });
    value (fmDepth, 260, kCY + 86, 44, centre, [P] { return percentText (P().fmDepth); });
    value (cvAmount, 570, kCY + 130, 44, centre, [P] { return percentText (P().cvAmount); });
    // the Coarse offset really played (after Pitch Snap / Scale), or in LFO mode the speed in Hz
    value (coarse, 92, kDY + 57, 40, centre, [this, P]
           { return P().lfoMode ? hzText (proc.getEngine().playedHz()) : coarseText (proc.getEngine().playedCoarse()); });
    value (fine, 128, kDY + 72.5f, 44, centre, [P] { return centText (P().fine); });
    value (split, 420, 623, 30, left, [P] { return percentText (P().split); });
    value (fold, 692, 606, 30, J (J::centredRight), [P] { return percentText (P().fold); });
    value (glide, 142, 785, 48, centre, [P] { return glideText (P().glide); });
    value (envAttack, kEnvX, 784, 43, centre, [P] { return timeText (P().envAttack); });
    value (envDecay, kEnvX + kEnvStep, 784, 43, centre, [P] { return timeText (P().envDecay); });
    value (envSustain, kEnvX + 2 * kEnvStep, 784, 43, centre, [P] { return percentText (P().envSustain); });
    value (envRelease, kEnvX + 3 * kEnvStep, 784, 43, centre, [P] { return timeText (P().envRelease); });
    value (velocity, kVelX, 784, 40, centre, [P] { return percentText (P().velocity); });
    value (volume, 660, 788, 56, centre, [P] { return volumeText (P().volume); });

    // The five levels: a value right of each knob and a lamp left of it
    for (int o = 0; o < 5; ++o)
    {
        const float cx = kShapes[o].centre();
        const char* id = TzParams::level[o];
        value (id, cx + 22.0f, 671, 26, left, [P, o] { return percentText (P().level[o]); });
        lives.push_back ({ id, { cx - 33.0f, kLevelY - 8.0f, 16.0f, 16.0f },
                           [P, o] { return juce::String (P().level[o] > 0.0f ? "on" : "off"); },
                           [cx] (juce::Graphics& g, const juce::String& s)
                           { drawLamp (g, cx - 25.0f, kLevelY, s == "on", s == "on" ? 3.2f : 3.0f); }, {} });
    }

    // The side chain's "IN" lamp: lit while sound arrives
    lives.push_back ({ scGain, { 86.0f, 113.0f, 20.0f, 28.0f },
                       [this] { return juce::String (sideLevel > 0.003f ? "on" : "off") + (isDimmed (TzParams::scGain) ? "d" : ""); },
                       [] (juce::Graphics& g, const juce::String& s)
                       {
                           const float a = s.endsWithChar ('d') ? dimAlpha : 1.0f;
                           const bool on = s.startsWith ("on");
                           drawLamp (g, 96.0f, 122.0f, on, on ? 3.2f : 3.0f, a);
                           smallText (g, "IN", 96.0f, 138.0f, 9.0f, 0.8f, J::centred, muted().withMultipliedAlpha (a));
                       }, {} });

    // The output level lamps
    lives.push_back ({ "output", { kOutLampX - 7.0f, kOutLampY - 7.0f, 4.0f * kOutLampStep + 14.0f, 14.0f },
                       [this]
                       {
                           const float db = juce::Decibels::gainToDecibels (outLevel, -100.0f);
                           int n = 0;
                           while (n < 5 && db > kOutThresholds[n]) ++n;
                           return juce::String (n);
                       },
                       [] (juce::Graphics& g, const juce::String& s)
                       {
                           for (int i = 0; i < 5; ++i)
                               drawLamp (g, kOutLampX + kOutLampStep * (float) i, kOutLampY, i < s.getIntValue(), 2.6f);
                       }, {} });

    updateDimming();
    proc.setScopeActive (true);          // the engine records the scopes while the panel is open
    timerCallback();
    startTimerHz (30);
}

TzulatorPanel::~TzulatorPanel()
{
    proc.setScopeActive (false);
    stopTimer();
    setLookAndFeel (nullptr);
}

juce::Component* TzulatorPanel::findControl (const juce::String& id) const
{
    for (const auto& [name, c] : byId)
        if (name == id) return c;
    return nullptr;
}

juce::String TzulatorPanel::shownText (const juce::String& id) const
{
    for (const auto& l : lives)
        if (l.id == id) return l.shown;
    return {};
}

void TzulatorPanel::keep (const juce::String& name, std::unique_ptr<juce::Component> c, juce::Rectangle<float> r)
{
    c->setBounds (r.toNearestInt());
    c->setName (name);
    addAndMakeVisible (*c);
    byId.push_back ({ name, c.get() });
    owned.push_back (std::move (c));
}

void TzulatorPanel::knob (const char* id, float cx, float cy, float ring)
{
    // the bounds hold the gold range arc too (it is drawn by the knob, so it dims with it)
    keep (id, std::make_unique<TzKnob> (proc.getValueTreeState(), id),
          { cx - ring - 2.0f, cy - ring - 2.0f, 2.0f * ring + 4.0f, 2.0f * ring + 4.0f });
}

void TzulatorPanel::segs (const char* id, juce::StringArray labels, juce::Rectangle<float> r, Kind kind, float rowH)
{
    auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.getValueTreeState().getParameter (id));
    jassert (p != nullptr);
    keep (id, std::make_unique<TzSegments> (*p, std::move (labels), kind, rowH), r);
}

TzMenu& TzulatorPanel::menu (const char* id, const juce::String& name, juce::Rectangle<float> r)
{
    auto m = std::make_unique<TzMenu> (proc.getValueTreeState(), id, name);
    auto& ref = *m;
    keep (id, std::move (m), r);
    ref.setName (name);
    return ref;
}

void TzulatorPanel::lamp (const char* id, int v, float cx, float cy)
{
    auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.getValueTreeState().getParameter (id));
    jassert (p != nullptr);
    keep (juce::String (id) + ":" + juce::String (v), std::make_unique<TzRouteLamp> (*p, v),
          { cx - TzRouteLamp::kLampX, cy - 7.0f, TzRouteLamp::widthFor ({}), 14.0f });
}

// A control's name with its baseline at y, dimmed with its control.
void TzulatorPanel::caption (const char* id, const char* words, float x, float y, J just, float size, float spacing,
                             juce::Colour colour)
{
    const juce::String owner (id), s_ (words);
    const float w = std::ceil (textWidth (s_, size, false, spacing)) + 4.0f;
    const float left = just == J (J::centred) ? x - w * 0.5f : x - 2.0f;
    lives.push_back ({ owner + "/name", { left, y - size, w, size + 3.0f },
                       [this, owner] { return juce::String (isDimmed (owner) ? "d" : "l"); },
                       [x, y, s_, just, size, spacing, colour] (juce::Graphics& g, const juce::String& s)
                       {
                           textIn (g, s_, font (size, false, spacing), x, y, colour.withMultipliedAlpha (s == "d" ? dimAlpha : 1.0f), just);
                       }, {} });
}

// A value text with its baseline at y, dimmed with its control. x is its centre, start or end, as 'just' says.
void TzulatorPanel::value (const char* id, float x, float y, float width, J just, std::function<juce::String()> textNow)
{
    const juce::String name (id);
    const float left = just == J (J::centred) ? x - width * 0.5f : (just == J (J::centredRight) ? x - width : x);
    lives.push_back ({ name, { left - 1.0f, y - 9.0f, width + 2.0f, 12.0f },
                       [this, name, textNow] { return textNow() + (isDimmed (name) ? "\n" : ""); },
                       [x, y, just] (juce::Graphics& g, const juce::String& s)
                       {
                           const bool dim = s.endsWithChar ('\n');
                           smallText (g, dim ? s.dropLastCharacters (1) : s, x, y, 9.5f, 0.3f, just,
                                      muted().withMultipliedAlpha (dim ? dimAlpha : 1.0f));
                       }, {} });
}

void TzulatorPanel::attachPopups (juce::Component* parent)
{
    for (auto& c : owned)
        if (auto* k = dynamic_cast<juce::Slider*> (c.get()))
            k->setPopupDisplayEnabled (true, true, parent);
}

bool TzulatorPanel::isDimmed (const juce::String& id) const
{
    auto* c = findControl (id);
    return c != nullptr && dimOf (*c) < 1.0f;
}

// A control that does nothing at the moment is dimmed (it still works, so it can be set up in advance).
void TzulatorPanel::updateDimming()
{
    const auto P = proc.readParams();
    auto dim = [this] (const juce::String& id, bool off)
    {
        if (auto* c = findControl (id)) setDim (*c, off);
    };
    using namespace TzParams;
    dim (scGain, ! tzulator::isPatched (P, tzulator::PatSidechain));
    const bool noSource = ! tzulator::isPatched (P, tzulator::PatSource);
    for (const char* id : { srcRatio, srcFine, srcWave, srcKeys }) dim (id, noSource);
    const bool noLfo = ! tzulator::isPatched (P, tzulator::PatLfo);
    for (const char* id : { lfoRate, lfoWave }) dim (id, noLfo);
    const bool noFm = P.fmFrom == tzulator::PatOff;
    // (with nothing patched, DC and Through-zero together make the FM knob raise the pitch)
    dim (fmDepth, noFm && ! (P.fmCoupling == tzulator::FmDc && P.fmMode == tzulator::FmThroughZero));
    dim (router, noFm);
    const bool noCv = P.cvFrom == tzulator::PatOff && ! (P.router == tzulator::RouterCv && ! noFm);
    dim (cvAmount, noCv);
    dim (cvDest, noCv);
    dim (syncDir, P.syncFrom == tzulator::SyncOff && ! (P.router == tzulator::RouterSync && ! noFm));
    const bool drone = P.ampMode == tzulator::AmpDrone;               // Drone: no envelope, no velocity, one voice
    for (const char* id : { envAttack, envDecay, envSustain, envRelease, TzParams::velocity, TzParams::voices })
        dim (id, drone);
}

// Reads the newest part of one wave's recording and turns it into points: two cycles, held still. These waves can be
// folded, split, turned over and frequency-modulated, so a plain "start where it crosses the middle" is not enough: of
// all the places where the guide wave crosses its middle going up, the one whose two cycles look most like the picture
// shown last time is taken. In LFO mode the slow recording is shown whole instead.
void TzulatorPanel::updateScope (int view, bool slow, int end)
{
    auto& line = traces[(size_t) view];
    const int w = (int) line.size() - 1;
    const auto P = proc.readParams();
    if (view == vLfo)
    {
        for (int i = 0; i <= w; ++i)
            line[(size_t) i] = lfoShape (P.lfoWave, juce::jmin (0.9999f, (float) i / (float) w));
        return;
    }
    const int which = view == vMix ? tzulator::Engine::kScopeMix : (view == vSource ? tzulator::Engine::kScopeSource : view);
    if (slow && view <= vMix)
    {
        // LFO mode: the slow recording (about the last 2 seconds), shown whole, newest on the right
        constexpr int S = tzulator::Engine::kSlowScopeSize;
        float sl[S];
        if (view < vMix)
            proc.getEngine().scopeCopySlow (view, sl, S);
        else
        {
            // the mix: the five slow recordings at their levels, scaled to fit
            float one[S];
            std::fill (sl, sl + S, 0.0f);
            for (int o = 0; o < tzulator::kNumOutputs; ++o)
            {
                proc.getEngine().scopeCopySlow (o, one, S);
                for (int i = 0; i < S; ++i) sl[i] += P.level[o] * one[i];
            }
            float top = 1.0e-4f;
            for (float v : sl) top = std::max (top, std::fabs (v));
            for (float& v : sl) v *= 0.95f / top;
        }
        for (int i = 0; i <= w; ++i)
        {
            const double pos = (double) (S - 1) * (double) i / (double) w;
            const int k = juce::jlimit (0, S - 2, (int) pos);
            const float fr = (float) (pos - (double) k);
            line[(size_t) i] = sl[k] + (sl[k + 1] - sl[k]) * fr;
        }
        return;
    }

    constexpr int N = 2048;
    float raw[N], src[N], tri[N];
    auto& engine = proc.getEngine();
    engine.scopeCopy (which, raw, N, end);
    engine.scopeCopy (tzulator::Engine::kScopeSource, src, N, end);
    engine.scopeCopy (tzulator::OutTri, tri, N, end);

    // the places where a wave crosses its middle going up
    auto crossings = [] (const float* v, std::vector<double>& at)
    {
        at.clear();
        double mean = 0.0;
        for (int i = 0; i < N; ++i) mean += (double) v[i];
        mean /= (double) N;
        bool below = (double) v[0] < mean - 0.02;
        for (int i = 1; i < N; ++i)
        {
            if ((double) v[i] < mean - 0.02) below = true;
            else if (below && (double) v[i] >= mean)
            {
                at.push_back ((double) (i - 1) + (mean - v[i - 1]) / std::max (1.0e-9, (double) v[i] - v[i - 1]));
                below = false;
            }
        }
    };
    std::vector<double> at;
    crossings (src, at);
    const double srcPeriod = at.size() > 1 ? (at.back() - at.front()) / (double) (at.size() - 1) : 0.0;

    // how long one cycle of the picture is: the core's own, unless the Source decides it (through a sync)
    const double rate = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0;
    const double corePeriod = rate / juce::jmax (1.0, (double) engine.playedHz());
    const bool bySync = P.syncFrom == tzulator::SyncSource
                        || (P.router == tzulator::RouterSync && P.fmFrom == tzulator::PatSource && P.syncFrom == tzulator::SyncOff);
    const bool bySoft = P.softFrom == tzulator::SyncSource;
    double period = corePeriod;
    if (srcPeriod > 0.0 && (view == vSource || bySync)) period = srcPeriod;
    else if (srcPeriod > 0.0 && bySoft)                 period = 2.0 * srcPeriod;
    const double window = juce::jlimit (32.0, (double) (N - 8), 2.0 * period);
    const bool fromSource = view == vSource || ((bySync || bySoft) && srcPeriod > 0.0);
    if (! fromSource) crossings (tri, at);

    auto sample = [&raw] (double pos)
    {
        const int k = juce::jlimit (0, N - 2, (int) pos);
        const float fr = (float) juce::jlimit (0.0, 1.0, pos - (double) k);
        return raw[k] + (raw[k + 1] - raw[k]) * fr;
    };
    double peakV = 0.0;
    for (float v : raw) peakV = std::max (peakV, (double) std::fabs (v));
    float gain = 1.0f;
    if (view == vMix)
    {
        // the mix is scaled to fit (it can be quiet or loud); the scale follows slowly
        const float want = peakV > 1.0e-4 ? (float) (0.95 / peakV) : mixGain;
        mixGain += 0.3f * (juce::jlimit (0.5f, 200.0f, want) - mixGain);
        gain = mixGain;
    }

    // start a quarter cycle before the triangle's middle: its lowest point, where a cycle begins
    const double back = fromSource ? 0.0 : 0.25 * corePeriod;
    double start = (double) (N - 2) - window, best = 1.0e30;
    int tried = 0;
    for (auto c = at.rbegin(); c != at.rend() && tried < 24; ++c)
    {
        const double s = *c - back;
        if (s < 0.0 || s + window > (double) (N - 2)) continue;
        ++tried;
        double error = 0.0;
        for (int i = 0; i <= w; i += 4)
        {
            const double d = (double) (sample (s + window * (double) i / (double) w) * gain - line[(size_t) i]);
            error += d * d;
        }
        if (error < best * 0.98) { best = error; start = s; }
    }
    for (int i = 0; i <= w; ++i)
        line[(size_t) i] = sample (start + window * (double) i / (double) w) * gain;
}

juce::Array<juce::Rectangle<int>> TzulatorPanel::liveAreas() const
{
    juce::Array<juce::Rectangle<int>> a;
    for (const auto& l : lives) a.add (l.area.getSmallestIntegerContainer());
    return a;
}

// The Preset menu shows the entry chosen last ("Custom" for a project saved before presets existed).
void TzulatorPanel::updatePresetMenu()
{
    const int shown = proc.shownPreset();
    if (shown >= 0)
        presetMenu.setSelectedId (shown + 1, juce::dontSendNotification);
    else
    {
        presetMenu.setSelectedId (0, juce::dontSendNotification);
        presetMenu.setText ("Custom", juce::dontSendNotification);
    }
    shownPresetId = shown;
}

void TzulatorPanel::timerCallback()
{
    if (proc.shownPreset() != shownPresetId) updatePresetMenu();
    {
        // "8x heavy" and "Scale Off" also on the closed menus (the control's own link puts in the plain name)
        const auto P = proc.readParams();
        const std::pair<TzMenu*, int> named[] = { { qualityMenu, P.quality }, { scaleMenu, P.scale } };
        for (const auto& [m, index] : named)
        {
            const auto t = m->getItemText (index);
            if (m->getText() != t) m->setText (t, juce::dontSendNotification);
        }
    }
    updateDimming();
    outLevel = std::max (proc.getEngine().takeOutputPeak(), outLevel * 0.82f);
    sideLevel = std::max (proc.getEngine().takeSidechainPeak(), sideLevel * 0.82f);
    const int dirs = proc.getEngine().takeCoreDirections();
    forwardsFor = (dirs & 1) != 0 ? 4 : juce::jmax (0, forwardsFor - 1);
    backwardsFor = (dirs & 2) != 0 ? 4 : juce::jmax (0, backwardsFor - 1);
    const bool slow = proc.readParams().lfoMode;
    const int end = proc.getEngine().scopePosition();
    for (int v = 0; v < vCount; ++v)
        updateScope (v, slow, end);
    tickAreas.clearQuick();
    for (auto& l : lives)
    {
        const auto now = l.state();
        const bool scope = l.id.startsWith ("scope");
        if (scope || now != l.shown)
        {
            l.shown = now;
            tickAreas.add (l.area.getSmallestIntegerContainer());
            repaint (tickAreas.getLast());
        }
    }
}

void TzulatorPanel::paintOverChildren (juce::Graphics& g)
{
    for (const auto& l : lives)
        if (g.clipRegionIntersects (l.area.getSmallestIntegerContainer()))
            l.draw (g, l.shown);
}

// ------------------------------------------------------------------------------------------------ fixed artwork

std::vector<juce::Rectangle<float>> TzulatorPanel::textBoxes()
{
    std::vector<juce::Rectangle<float>> boxes;
    textLog() = &boxes;
    juce::Image img (juce::Image::ARGB, panelW, panelH, true);
    juce::Graphics g (img);
    paintArt (g);
    for (const auto& l : lives)
        l.draw (g, l.shown);
    textLog() = nullptr;
    return boxes;
}

void TzulatorPanel::paintArt (juce::Graphics& g)
{
    g.setColour (panel());
    g.fillRoundedRectangle (0.0f, 0.0f, (float) panelW, (float) panelH, 14.0f);

    // Header: the title between two gold ornament lines
    textIn (g, "TZULATOR", titleFont(), 360.0f, titleBaseline, goldText(), J::centred);
    g.setColour (gold());
    g.fillRect (128.0f, 25.6f, ornamentLeftEnd - 128.0f, 0.8f);
    g.fillRect (ornamentRightStart, 25.6f, 590.0f - ornamentRightStart, 0.8f);
    for (float x : { ornamentLeftEnd, ornamentRightStart })
    {
        juce::Path diamond;
        diamond.addQuadrilateral (x, 22.5f, x + 3.5f, 26.0f, x, 29.5f, x - 3.5f, 26.0f);
        g.fillPath (diamond);
    }
    smallText (g, "PARTICLEDOTS", 22.0f, 30.0f, 9.5f, 2.0f, J::centredLeft);

    // Preset row
    frame (g, 14.5f, 52.0f, 691.0f, 36.0f, juce::String::fromUTF8 ("PRESET \xc2\xb7 QUALITY"));
    textIn (g, "QUALITY", font (10.0f, false, 1.2f), 578.0f, 74.0f, goldText(), J::centredRight);

    // Row A: the outside sources
    frame (g, 14.5f, kAY, 107.5f, kAH, "SIDE CHAIN");
    frame (g, 130.0f, kAY, 332.0f, kAH, "SOURCE OSC");
    scopeBox (g, kScopes[vSource]);
    frame (g, 470.0f, kAY, 235.5f, kAH, "LFO");
    scopeBox (g, kScopes[vLfo]);

    // Row B: the patch bay. A source's line runs down; a destination's row runs across.
    frame (g, 14.5f, kBY, 691.0f, kBH, "PATCH");
    for (const auto& c : kColumns)
    {
        if (c.x == kXSc || c.x == kXSrc || c.x == kXLfo)
        {
            stroke (g, c.x, kAY + kAH, c.x, kRowY[3]);
            node (g, c.x, kAY + kAH);
            const bool left = c.x == kXSc;
            smallText (g, c.name, left ? c.x - 6 : c.x + 6, kBY + 24, 9.0f, 0.6f, left ? J::centredRight : J::centredLeft);
        }
        else
        {
            smallText (g, c.name, c.x, kBY + 24, 9.0f, 0.6f);
            stroke (g, c.x, kBY + 29, c.x, kRowY[3]);
        }
    }
    const char* names[4] = { "TO FM", "TO SYNC", "TO SOFT", "TO CV" };
    for (int r = 0; r < 4; ++r)
    {
        rowTitle (g, names[r], 26.0f, kRowY[r] + 4.0f);
        stroke (g, 88.0f, kRowY[r], r == 1 || r == 2 ? kXLfo : 678.0f, kRowY[r]);
    }

    // Row C: sync, FM, CV
    frame (g, 14.5f, kCY, 201.5f, kCH, "SYNC");
    frame (g, 224.0f, kCY, 296.0f, kCH, "FM");
    frame (g, 528.0f, kCY, 177.5f, kCvH, "CV");
    // the patch rows run down into their destinations, hopping over the rows below them
    downWithHops (g, 349, kRowY[0], kCY, { kRowY[1], kRowY[2], kRowY[3] });    // TO FM
    arrow (g, 349, kCY - 0.5f);
    downWithHops (g, 138, kRowY[1], kCY + 33, { kRowY[2], kRowY[3] });         // TO SYNC
    stroke (g, 116, kCY + 33, 138, kCY + 33);
    arrow (g, 116, kCY + 33, 'l');
    downWithHops (g, 182, kRowY[2], kCY + 28, { kRowY[3] });                   // TO SOFT
    arrow (g, 182, kCY + 28);
    stroke (g, 568, kRowY[3], 568, kCY + 66);                                  // TO CV, into the amount
    arrow (g, 568, kCY + 66);
    dot (g, 349, kRowY[0]);
    dot (g, 138, kRowY[1]);
    dot (g, 182, kRowY[2]);
    dot (g, 568, kRowY[3]);
    smallText (g, "REVERSE", 182, kCY + 76, 10.0f, 1.2f, J::centred, text());

    // Row D: the oscillator, fed by sync and FM
    frame (g, 14.5f, kDY, 505.5f, kDH, "OSCILLATOR");
    for (float x : { 170.0f, 349.0f })
    {
        stroke (g, x, kCY + kCH, x, kDY);
        arrow (g, x, kDY - 0.5f);
    }
    label (g, "COARSE", 54, kDY + 68);
    label (g, "FINE", 128, kDY + 62);
    smallText (g, "CORE", 158, kDY + 40, 9.0f, 0.8f, J::centredLeft);

    // Row E: the core's line splits into the five shapes
    stroke (g, 100, kBus1, 646, kBus1);
    stroke (g, kCoreX, kDY + kDH, kCoreX, kBus1);
    dot (g, kCoreX, kBus1);
    for (const auto& sh : kShapes)
    {
        stroke (g, sh.in, kBus1, sh.in, kEY);
        arrow (g, sh.in, kEY - 0.5f);
        if (sh.in > 100 && sh.in < 646) dot (g, sh.in, kBus1);
        frame (g, sh.x, kEY, sh.w, kEH, sh.title);
    }
    for (int v : { vSquare, vSaw, vTri, vSine, vWave }) scopeBox (g, kScopes[v]);
    label (g, "SPLIT", 420, 610, J::centredLeft);
    label (g, "FOLD", 540, 606, J::centredLeft);
    for (const auto& sh : kShapes)
        smallText (g, "LEVEL", sh.centre() + 22.0f, 659, 8.5f, 0.6f, J::centredLeft);

    // Row F: each output's level runs down into the mix, which leaves through Volume
    float firstX = kShapes[0].centre();
    stroke (g, firstX, kBus2, kOutX, kBus2);
    for (const auto& sh : kShapes)
    {
        stroke (g, sh.centre(), kEY + kEH, sh.centre(), kBus2);
        if (sh.centre() > firstX) dot (g, sh.centre(), kBus2);
    }
    frame (g, 14.5f, kFY, 161.5f, kFH, "VOICES");
    frame (g, 184.0f, kFY, 316.0f, kFH, "ENVELOPE");
    frame (g, 508.0f, kFY, 197.5f, kFH, "OUTPUT");
    stroke (g, kOutX, kBus2, kOutX, kFY);
    arrow (g, kOutX, kFY - 0.5f);
    dot (g, kOutX, kBus2);
    label (g, "GLIDE", 142, 772);
    scopeBox (g, kScopes[vMix]);
    label (g, "VOLUME", 660, 775);
}

// ================================================================================================ editor

TzulatorAudioProcessorEditor::TzulatorAudioProcessorEditor (TzulatorAudioProcessor& p)
    : juce::AudioProcessorEditor (p), proc (p), panel (p)
{
    addAndMakeVisible (panel);
    panel.setBounds (0, 0, panelW, panelH);
    panel.attachPopups (this);
    panel.onZoomChosen = [this] (int z) { applyZoom (z); };
    setResizable (false, false);
    applyZoom (proc.getZoom());
}

void TzulatorAudioProcessorEditor::applyZoom (int z)
{
    proc.setZoom (z);
    const float s = TzulatorAudioProcessor::kZooms[proc.getZoom()];
    setSize (juce::roundToInt ((float) panelW * s), juce::roundToInt ((float) panelH * s));
}

void TzulatorAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (window());
}

void TzulatorAudioProcessorEditor::resized()
{
    const float s = (float) getWidth() / (float) panelW;
    panel.setTransform (juce::AffineTransform::scale (s));
}
