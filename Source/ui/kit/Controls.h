// Shared widgets, part 1: everything bound to a parameter, mod-source chips, matrix, FX rack, presets.
#pragma once
#include "ui/Context.h"

namespace ui {

// Base of every parameter widget. Gives all of them, uniformly:
//  - binding to the host parameter with proper gestures, redraw on outside change and live modulation
//  - drag and drop target for ModChip (new route, default amount 0.25; bipolar for LFOs onto pitch/pan-like params)
//  - drag = change (shift = fine), wheel, double-click = default
//  - Option-drag = change the depth of the route from the selected source (creating it if needed)
//  - right-click menu: value entry, reset, add modulation from..., per-route depth/bipolar/remove
//  - value bubble while hovering/dragging, tooltip = full name + value + its modulation sources
class ParamWidget : public juce::Component, public juce::SettableTooltipClient, public juce::DragAndDropTarget,
                    protected FrameClock::Listener, private juce::ChangeListener, private juce::AudioProcessorParameter::Listener {
public:
    ParamWidget(Ctx&, int param, juce::Colour tint);
    ~ParamWidget() override;
    int paramIndex() const { return index; }
    void setTint(juce::Colour c) { tint = c; repaint(); }
    void setDimmed(bool d) { if (d != dimmed) { dimmed = d; repaint(); } }      // e.g. its section is switched off
    // Rebind to another parameter of the same kind (one env panel showing env 1..4).
    virtual void setParam(int newIndex);

    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragEnter(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

protected:
    KnobState state() const;
    IchorParam& param() const { return ctx.proc.param(index); }
    void frame() override;
    Ctx& ctx; int index; juce::Colour tint; bool dimmed = false;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void parameterValueChanged(int, float) override;
    void parameterGestureChanged(int, bool) override {}
    struct Impl; std::unique_ptr<Impl> impl;
};

class Knob : public ParamWidget {
public:
    // label: empty = ParamDef::label. Shows the label under the knob; the value replaces it while hovering/dragging.
    Knob(Ctx&, int param, juce::Colour tint, const juce::String& label = {});
    void setParam(int) override;
    void paint(juce::Graphics&) override;
    bool showLabel = true;
private:
    juce::String customLabel;
};

class Fader : public ParamWidget {
public:
    Fader(Ctx&, int param, juce::Colour tint, bool vertical, const juce::String& label = {});
    void paint(juce::Graphics&) override;
private:
    bool vertical; juce::String label;
};

class Toggle : public ParamWidget {          // text: empty = power icon
public:
    Toggle(Ctx&, int param, juce::Colour tint, const juce::String& text = {});
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override {}
    void mouseDoubleClick(const juce::MouseEvent&) override {}
private:
    juce::String text;
};

class Choice : public ParamWidget {          // popup list; optional < > arrows; long lists get submenus/columns
public:
    Choice(Ctx&, int param, juce::Colour tint, bool arrows = false);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override {}
    void mouseDoubleClick(const juce::MouseEvent&) override {}
private:
    bool arrows;
};

class NumberBox : public ParamWidget {       // vertical-drag number: OCT / SEM / FIN / VOICES
public:
    NumberBox(Ctx&, int param, juce::Colour tint, const juce::String& label = {});
    void paint(juce::Graphics&) override;
private:
    juce::String label;
};

// Rate control that swaps between a Hz knob and a synced-division knob when the sync parameter changes.
class RateKnob : public juce::Component, private FrameClock::Listener {
public:
    RateKnob(Ctx&, int hzParam, int divParam, int syncParam, juce::Colour tint, const juce::String& label = {});
    ~RateKnob() override;
    void setParams(int hzParam, int divParam, int syncParam);
    void resized() override;
private:
    void frame() override;
    Ctx& ctx; Knob hz, div; int sync;
};

// Draggable modulation source. Click selects (Selection::setSource). Shows live level and route count.
class ModChip : public juce::Component, public juce::SettableTooltipClient, private FrameClock::Listener, private juce::ChangeListener {
public:
    ModChip(Ctx&, int modSource);
    ~ModChip() override;
    std::function<void()> onClick;
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    static constexpr const char* kDragPrefix = "ichor-mod:";      // drag description is this + source index
private:
    void frame() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }
    Ctx& ctx; int source; float shown = -1;
};

class MacroKnob : public juce::Component, private juce::ChangeListener {   // knob + editable name + drag handle
public:
    MacroKnob(Ctx&, int macro);
    ~MacroKnob() override;
    void resized() override;
private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    Ctx& ctx; int index; Knob knob; juce::Label name; ModChip chip;
};

// 32-slot table: source, amount, destination, aux source, bipolar, remove. Destination menu grouped by section.
class MatrixView : public juce::Component, private juce::ChangeListener {
public:
    explicit MatrixView(Ctx&);
    ~MatrixView() override;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    struct Row; Ctx& ctx; juce::Viewport viewport; juce::Component content; std::vector<std::unique_ptr<Row>> rows;
};

// Controls of one FX unit, laid out to fit whatever size it is given (min ~200x90).
// Includes its power toggle and title if withHeader.
class FxPanel : public juce::Component {
public:
    FxPanel(Ctx&, int unit, bool withHeader = true);
    ~FxPanel() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    int unitIndex() const { return unit; }
private:
    Ctx& ctx; int unit; bool header; struct Impl; std::unique_ptr<Impl> impl;
};

// Reorderable list of the 14 units with power toggles; click selects (Selection::setFxUnit).
class FxOrderList : public juce::Component, private juce::ChangeListener, private FrameClock::Listener {
public:
    FxOrderList(Ctx&, bool vertical);
    ~FxOrderList() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void frame() override;
    Ctx& ctx; bool vertical; struct Impl; std::unique_ptr<Impl> impl;
};

// < name > with edited marker, favourite star, save, init, and opens the browser on click.
class PresetBar : public juce::Component, private juce::ChangeListener, private FrameClock::Listener {
public:
    explicit PresetBar(Ctx&);
    ~PresetBar() override;
    std::function<void()> onBrowse;                 // default: opens a PresetBrowser over the top-level layout
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent&) override;
private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void frame() override;
    Ctx& ctx; struct Impl; std::unique_ptr<Impl> impl;
};

// Category column, searchable list, favourites, description, delete for user presets. Arrow keys audition.
class PresetBrowser : public juce::Component, private juce::ChangeListener {
public:
    explicit PresetBrowser(Ctx&);
    ~PresetBrowser() override;
    std::function<void()> onClose;                  // shows a close button when set
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    Ctx& ctx; struct Impl; std::unique_ptr<Impl> impl;
};

// Compact "Layout: name" control that lists all five layouts.
class LayoutSwitcher : public juce::Component {
public:
    explicit LayoutSwitcher(Ctx&);
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
private:
    Ctx& ctx;
};

// Tab strip driven by the layout.
class Tabs : public juce::Component {
public:
    Tabs(Ctx&, juce::StringArray names, bool vertical = false);
    std::function<void(int)> onChange;
    int selected() const { return index; }
    void select(int i, bool notify = true);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
private:
    juce::Rectangle<int> tabArea(int) const;
    Ctx& ctx; juce::StringArray names; bool vertical; int index = 0, hover = -1;
};

} // namespace ui
