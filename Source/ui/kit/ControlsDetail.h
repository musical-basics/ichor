// Pieces shared by the Controls*.cpp files. Layouts may use them too: PushButton, TextField, Overlay, showMenu, drawFit, dragSource.
#pragma once
#include "Controls.h"

namespace ui::detail {

// Where bubbles, inline editors and dialogs live: the enclosing Layout (so they scale with it), else the top-level component.
juce::Component& overlayHost(juce::Component&);

// Themed asynchronous menu next to `target`. Nothing runs if the target dies while the menu is open.
void showMenu(juce::PopupMenu&, juce::Component& target, int visibleItem = 0);
void showMenuAt(juce::PopupMenu&, juce::Component& target, juce::Rectangle<int> localArea);

juce::String paramTitle(int param);                              // "Osc A Cutoff"
juce::String valueText(int param, float norm);                   // "1.20 kHz"
// Which table an oscillator plays: the chosen one, or the sound's own while OWN is on and there is one.
bool playsOwnTable(Ctx&, int osc);
juce::String tableName(Ctx&, int osc);
bool leaveOwnTable(Ctx&, int param);                             // param is an oscillator's table choice and it played its own: back to the chosen one
juce::String depthText(float amount, bool bipolar);              // "+25 %" or "±25 %"
juce::String sourceName(Ctx&, int source);                       // macros use the name the user gave them
std::optional<float> parseTyped(int param, juce::String, float currentPlain);   // a bare number is read in the unit on display
bool isCentred(int param);                                       // range is symmetrical around zero
bool defaultsToBipolar(int source, int dest);
int routeBetween(Ctx&, int source, int dest);                    // slot or -1

// Starts dragging a modulation source, as a ModChip does. Call from mouseDrag; does nothing until the mouse has moved a little.
void dragSource(Ctx&, juce::Component& from, int source, const juce::MouseEvent&);

// Menus. `pick` runs on the message thread only while `owner` is alive.
void addSourceItems(juce::PopupMenu&, Ctx&, juce::Component& owner, int current, std::function<void(int)> pick, bool withNone = false);
void addDestinationItems(juce::PopupMenu&, Ctx&, juce::Component& owner, int current, std::function<void(int)> pick);
void addChoiceItems(juce::PopupMenu&, juce::Component& owner, int param, int current, std::function<void(int)> pick);
juce::PopupMenu routeMenu(Ctx&, juce::Component& owner, int slot, std::function<void()> editDepth);

// One line of text, slightly squeezed before it is ever cut.
void drawFit(juce::Graphics&, const juce::String&, juce::Rectangle<float>, juce::Font, juce::Justification, float minScale = 0.78f);
float textWidth(const juce::Font&, const juce::String&);

// Small read-out that floats next to a control.
class Bubble : public juce::Component {
public:
    explicit Bubble(const Theme&);
    void show(juce::Component& anchor, const juce::String& text, juce::Colour);
    void paint(juce::Graphics&) override;
private:
    const Theme& theme; juce::String text; juce::Colour colour;
};

// Inline text editor over a control. Return commits; Escape or a click elsewhere cancels.
class TextEntry : public juce::Component {
public:
    TextEntry(const Theme&, const juce::String& initial, std::function<void(const juce::String&)> commit);
    ~TextEntry() override;
    // Creates one in `slot`, which must be owned by (or below) `anchor`.
    static void open(std::unique_ptr<TextEntry>& slot, const Theme&, juce::Component& anchor, const juce::String& initial,
                     std::function<void(const juce::String&)> commit);
    void resized() override;
    juce::TextEditor editor;
private:
    void finish(bool ok);
    std::function<void(const juce::String&)> commit;
    std::unique_ptr<TextEntry>* slot = nullptr;
    bool finished = false;
};

// Theme-painted push buttons that are not bound to a parameter.
class PushButton : public juce::Component, public juce::SettableTooltipClient {
public:
    enum class Kind { Button, Choice, IconOnly };
    PushButton(Ctx&, Kind, juce::Colour tint);
    std::function<void()> onClick;
    void set(const juce::String& text, bool active = false, bool dim = false);
    void setIcon(Icon i) { icon = i; repaint(); }
    void setTint(juce::Colour c) { tint = c; repaint(); }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
private:
    Ctx& ctx; Kind kind; juce::Colour tint; juce::String text; Icon icon = Icon::Close; bool active = false, dim = false;
};

// Text editor in a rounded field that lights up with focus.
class TextField : public juce::Component {
public:
    explicit TextField(const Theme&);
    void paint(juce::Graphics&) override;
    void resized() override { editor.setBounds(getLocalBounds().reduced(1)); }
    void focusOfChildComponentChanged(FocusChangeType) override { repaint(); }
    juce::TextEditor editor;
private:
    const Theme& theme;
};

// Name + category form for saving, with an explicit overwrite step.
class SavePanel : public juce::Component {
public:
    SavePanel(Ctx&, std::function<void()> close);
    void paint(juce::Graphics&) override;
    void resized() override;
    void focusName();
    static constexpr int kWidth = 340, kHeight = 188;
private:
    void save(bool overwrite);
    void showMessage(const juce::String&, bool offerOverwrite);
    Ctx& ctx; std::function<void()> close;
    TextField field; juce::TextEditor& name; PushButton category, ok, cancel;
    juce::String chosen, message; bool confirming = false;
};

// Dims the layout and centres one panel on it. Click outside or Escape closes.
class Overlay : public juce::Component {
public:
    Overlay(const Theme&, std::unique_ptr<juce::Component> content, juce::Point<int> preferredSize, std::function<void()> close);
    static void open(std::unique_ptr<Overlay>& slot, const Theme&, juce::Component& owner, std::unique_ptr<juce::Component> content,
                     juce::Point<int> preferredSize);
    static void closeAsync(std::unique_ptr<Overlay>& slot, juce::Component& owner);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;
    juce::Component& panel() { return *content; }
private:
    const Theme& theme; std::unique_ptr<juce::Component> content; juce::Point<int> preferred; std::function<void()> close;
};

// True if a pop-up panel hides the component completely, so that there is no point in animating it.
bool behindPanel(const juce::Component&);

} // namespace ui::detail
