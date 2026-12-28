// Look of one layout. Widgets never hard-code colours or shapes: they ask the theme.
// A layout subclasses Theme and overrides any draw hook to get its own character.
#pragma once
#include "core/Params.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace ui {

enum class Weight { Light, Regular, Medium, Bold };

struct ModArc { float depth = 0; juce::Colour colour; bool bipolar = false; };   // depth: signed, normalised units

struct KnobState {
    float value = 0;              // 0..1
    float live = 0;               // 0..1 including live modulation
    bool modulated = false;
    bool bipolar = false;         // draw the value arc from the centre
    bool hover = false, dragging = false, enabled = true;
    bool dropTarget = false;      // a mod source is being dragged over it
    juce::Colour colour;          // tint chosen by the owner (osc / filter / fx ...); the source's colour while dropTarget
    juce::Colour own;             // the owner's tint in every state
    std::vector<ModArc> arcs;     // one per matrix route into this parameter
};

class Theme {
public:
    virtual ~Theme() = default;

    // palette; defaults are a neutral dark scheme
    juce::Colour bg { 0xff14161a }, panel { 0xff1d2026 }, raised { 0xff282c34 }, line { 0xff363b45 };
    juce::Colour text { 0xffe8eaee }, textDim { 0xff8d94a1 }, accent { 0xff4fc3d9 }, warn { 0xffe5674f };
    juce::Colour display { 0xff0d0f12 }, grid { 0xff23272e };          // graph backgrounds
    std::array<juce::Colour, 3> osc { juce::Colour(0xff4fc3d9), juce::Colour(0xffe9a23b), juce::Colour(0xffb58af0) };
    juce::Colour sub { 0xff7fcf8a }, noise { 0xffa9b0bc }, filter { 0xffe8785e }, fx { 0xff6aa7f0 };
    juce::Colour env { 0xfff0c75e }, lfo { 0xff5ed0a8 }, macro { 0xffe77fb3 }, other { 0xffa9b0bc };   // modulation sources
    float corner = 5.f, stroke = 1.f;

    virtual juce::Colour sourceColour(int modSource) const;            // env/lfo/macro/other, slightly varied per index

    // type
    virtual juce::Font font(float size, Weight = Weight::Regular) const;       // labels and headings
    virtual juce::Font numberFont(float size) const;                           // values, tabular

    // surfaces
    virtual void paintBackground(juce::Graphics&, juce::Rectangle<float> all) const;
    virtual void paintPanel(juce::Graphics&, juce::Rectangle<float>, juce::Colour tint) const;
    virtual void paintDisplay(juce::Graphics&, juce::Rectangle<float>) const;   // behind every graph

    // controls
    virtual void paintKnob(juce::Graphics&, juce::Rectangle<float>, const KnobState&) const;
    virtual void paintFader(juce::Graphics&, juce::Rectangle<float>, const KnobState&, bool vertical) const;
    // Pixels the cap travels along `track`, so that it stays under the pointer. Override together with paintFader.
    virtual float faderTravel(juce::Rectangle<float> track, bool vertical) const;
    virtual void paintToggle(juce::Graphics&, juce::Rectangle<float>, const juce::String& text, bool on, bool hover, juce::Colour tint) const;
    virtual void paintButton(juce::Graphics&, juce::Rectangle<float>, const juce::String& text, bool active, bool hover, juce::Colour tint) const;
    virtual void paintChoice(juce::Graphics&, juce::Rectangle<float>, const juce::String& text, bool hover, juce::Colour tint) const;
    virtual void paintTab(juce::Graphics&, juce::Rectangle<float>, const juce::String& text, bool selected, bool hover) const;
    virtual void paintFxItem(juce::Graphics&, juce::Rectangle<float>, bool on, bool selected, bool hover) const;      // plate behind one entry of the FX order
    virtual void paintChip(juce::Graphics&, juce::Rectangle<float>, const juce::String& text, bool selected, bool hover, float level01, int routes, juce::Colour) const;
};

// Text-only power / arrow / star etc. as vector paths so no icon font is needed.
enum class Icon { Power, Left, Right, Down, Star, StarFilled, Folder, Save, Trash, Close, Grip, Plus, Search, Dice, Menu };
juce::Path iconPath(Icon, juce::Rectangle<float> area);
void paintIcon(juce::Graphics&, Icon, juce::Rectangle<float> area, juce::Colour);

} // namespace ui
