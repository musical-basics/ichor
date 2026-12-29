// Shared widgets, part 1: everything bound to a parameter, mod-source chips, matrix, FX rack, presets.
//
// Sizes in layout pixels, "comfortable (minimum)":
//   Knob            48x62 and up (28x30). Width sets the dial; allow width + 13 for the label. Below 30 high the label goes
//                   and the value shows in a bubble. Rows align when all knobs get the same size.
//   Fader           vertical 26x100 (16x60), horizontal 140x20 (70x16); label on its own line from 26 high.
//                   No label text = no label drawn (unlike Knob, which falls back to ParamDef::label).
//   Toggle          power icon 20x20 (14x14), text 48x20 (34x16)
//   Choice          110x22 (48x16); with arrows add 40 to the width (arrows need 56)
//   NumberBox       label below 42x34 (32x30), label inside 80x20 (54x16), number only under 54 wide
//   RateKnob        as Knob
//   ModChip         76x24 (40x18); route count as a number from 46 wide, grip from 62, custom macro name from 64
//   MacroKnob       stacked 70x90 (48x56, name hidden below 62 high), side by side 130x44 (100x32) when width >= 1.5 x height
//   MatrixView      640 to 1000 wide (480); 20 header + 26 per row, scrolls
//   FxPanel         380x144 and up shows group captions for most units (200x90; units with 8+ dials want 260x116)
//   FxOrderList     vertical 150x340 (100x240; two columns if shorter and at least 120 wide),
//                   horizontal 900x44 (660x24; two rows if narrower and at least 34 high)
//   PresetBar       320x26 (180x20; INIT from about 250 wide)
//   PresetBrowser   760x500 (390x300; the description moves below the list under 620 wide). Set onClose before setBounds.
//   LayoutSwitcher  150x24 (80x18)     Tabs  70x26 per tab (44x20)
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
    juce::String getTooltip() override;          // text given to setTooltip() comes first, then name, value and sources

protected:
    KnobState state() const;
    IchorParam& param() const { return ctx.proc.param(index); }
    void frame() override;
    virtual bool showsValue() const { return false; }              // true: the widget prints its value itself, no bubble needed
    virtual juce::Rectangle<int> liveArea() const { return getLocalBounds(); }     // what live modulation changes
    virtual juce::Point<float> dragScale() const;                  // normalised change per pixel moved right / up
    bool isHovered() const;
    bool isAdjusting() const;                                      // value (not depth) drag in progress
    void step(int delta);                                          // one position of a stepped parameter, wraps
    void setValue(float norm);                                     // one complete host gesture
    void paintRouteDots(juce::Graphics&, juce::Rectangle<float>) const;    // for widgets that can't draw modulation arcs
    Ctx& ctx; int index; juce::Colour tint; bool dimmed = false;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void parameterValueChanged(int, float) override;
    void parameterGestureChanged(int, bool) override {}
    void refreshRoutes();
    void updateBubble();
    void showContextMenu();
    void editText(int param);
    struct Impl; std::unique_ptr<Impl> impl;
};

class Knob : public ParamWidget {
public:
    // label: empty = ParamDef::label. Shows the label under the knob; the value replaces it while hovering/dragging.
    Knob(Ctx&, int param, juce::Colour tint, const juce::String& label = {});
    void setParam(int) override;
    void setLabel(const juce::String&);
    void paint(juce::Graphics&) override;
    bool showLabel = true;
private:
    bool showsValue() const override;
    juce::Rectangle<int> liveArea() const override;
    juce::Rectangle<float> dial() const;
    juce::Rectangle<float> labelArea() const;
    juce::String customLabel;
};

class Fader : public ParamWidget {
public:
    Fader(Ctx&, int param, juce::Colour tint, bool vertical, const juce::String& label = {});
    void paint(juce::Graphics&) override;
private:
    bool showsValue() const override;
    juce::Point<float> dragScale() const override;
    juce::Rectangle<float> track(juce::Rectangle<float>* labelArea = nullptr, juce::Rectangle<float>* valueArea = nullptr) const;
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
    bool showsValue() const override { return true; }
    juce::String text;
};

class Choice : public ParamWidget {          // popup list; optional < > arrows; long lists get submenus/columns
public:
    Choice(Ctx&, int param, juce::Colour tint, bool arrows = false);
    juce::String prefix;                     // drawn before the value, e.g. "Filter: "
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override {}
    void mouseDoubleClick(const juce::MouseEvent&) override {}
    void mouseMove(const juce::MouseEvent&) override { if (arrows) repaint(); }
private:
    static constexpr int kOwnTableItem = 9999;
    void frame() override;
    bool showsValue() const override { return true; }
    int arrowWidth() const;
    int tableOf() const;                     // the oscillator whose table this chooses, or -1; it then offers the sound's own table too
    bool arrows, own = false;
};

class NumberBox : public ParamWidget {       // vertical-drag number: OCT / SEM / FIN / VOICES
public:
    NumberBox(Ctx&, int param, juce::Colour tint, const juce::String& label = {});
    void paint(juce::Graphics&) override;
private:
    bool showsValue() const override { return true; }
    juce::String label;
};

// Rate control that swaps between a Hz knob and a synced-division knob when the sync parameter changes.
class RateKnob : public juce::Component, private FrameClock::Listener {
public:
    RateKnob(Ctx&, int hzParam, int divParam, int syncParam, juce::Colour tint, const juce::String& label = {});
    ~RateKnob() override;
    void setParams(int hzParam, int divParam, int syncParam);
    void setDimmed(bool);
    void setTint(juce::Colour);
    void resized() override;
private:
    void frame() override;
    Ctx& ctx; Knob hz, div; int sync;
};

// Draggable modulation source. Click selects (Selection::setSource). Shows live level and route count, "scale by" uses included.
class ModChip : public juce::Component, public juce::SettableTooltipClient, private FrameClock::Listener, private juce::ChangeListener {
public:
    ModChip(Ctx&, int modSource);
    ~ModChip() override;
    std::function<void()> onClick;
    bool shortName = false;                                        // "M1" even if the macro has a name and there is room for it
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    juce::String getTooltip() override;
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
    // Largest dial to use. Give panels that stand side by side the same limit, or units with few dials get far larger ones.
    void setMaxDial(float pixels);
private:
    Ctx& ctx; int unit; bool header; struct Impl; std::unique_ptr<Impl> impl;
};

// Reorderable list of all units with power toggles; click selects (Selection::setFxUnit).
class FxOrderList : public juce::Component, private juce::ChangeListener, private FrameClock::Listener {
public:
    FxOrderList(Ctx&, bool vertical);
    ~FxOrderList() override;
    juce::Rectangle<float> placeOf(int position) const;      // of the item at this position in the chain
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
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
    void parentHierarchyChanged() override;         // takes keyboard focus when it appears
    void visibilityChanged() override;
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
