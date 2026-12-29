// Shared widgets, part 2: interactive graphs and performance strip.
//
// Sizes in design pixels. "min" still works and reads well, "good" is where labels and larger handles appear.
//                                 min         good
//   WavetableView Stack3D         120 x 70    240 x 140+      a wide shape suits it best, about 2:1
//   WavetableView Single, Filled   80 x 40    160 x 90+
//   WavetableView Ribbon           80 x 16    240 x 40+       taller than wide turns it upright
//   FilterView                    120 x 70    240 x 140+      frequency labels from 200 x 90
//   EnvView                       160 x 80    300 x 140+      time labels from 120 high
//   LfoView                       150 x 80    300 x 140+      shapes with 32+ points want 300 wide
//   ArpView                       260 x 80    420 x 110+      semitone numbers from 17 px per step; shows 16 to 32 steps by width,
//                                                             two rows when steps get narrow and it is 140+ high
//   EqView                        180 x 80    320 x 150+
//   ScopeView                      90 x 36    200 x 80+
//   MeterView vertical             12 x 60     22 x 90+       horizontal: 80 x 12, 140 x 18+
//   KeyboardStrip                 260 x 40    900 x 70+       wheels take about 0.65 x height of the width; at most 52 white keys
//
// All graphs: drag = edit, shift = fine (LfoView: ignore the grid), double-click = default. They paint their own background with
// Theme::paintDisplay, so give them their full bounds and no extra frame. Below 24 x 24 only that background is drawn.
#pragma once
#include "ui/Context.h"

namespace ui {

// Wavetable display that follows the live (modulated) position and warp-free shape.
// Drag vertically changes WT POS. Click-free: tables come from WavetableBank::ensure().
class WavetableView : public juce::Component, private FrameClock::Listener {
public:
    enum class Style { Stack3D, Single, Filled, Ribbon };     // 3D frame stack / current cycle line / solid fill / flat heat ribbon of all frames
    WavetableView(Ctx&, int osc, Style);
    ~WavetableView() override;
    void setOsc(int);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
private:
    void frame() override;
    Ctx& ctx; int osc; Style style; struct Impl; std::unique_ptr<Impl> impl;
};

// Response curve; drag = cutoff (x) and resonance (y). Draws a second, dimmer live curve when modulated.
class FilterView : public juce::Component, private FrameClock::Listener {
public:
    enum Which { OscA, OscB, OscC, Main, Fx, Fx2 };
    static int whichFx(int unit) { return unit == ichor::P::FxFilter2 ? Fx2 : Fx; }
    FilterView(Ctx&, int which, juce::Colour tint);
    ~FilterView() override;
    void setWhich(int, juce::Colour tint);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
private:
    void frame() override;
    Ctx& ctx; int which; juce::Colour tint; struct Impl; std::unique_ptr<Impl> impl;
};

// DAHDSR with draggable handles (time, level, curve on segment drag) and a live playhead.
class EnvView : public juce::Component, private FrameClock::Listener {
public:
    EnvView(Ctx&, int env);
    ~EnvView() override;
    void setEnv(int);
    void setDimmed(bool);                          // for envelopes that shape nothing yet
    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
private:
    void frame() override;
    Ctx& ctx; int env; bool dim = false; struct Impl; std::unique_ptr<Impl> impl;
};

// Breakpoint editor: double-click adds/removes, drag moves (snaps to grid, shift = free), drag a segment to bend it,
// Option-drag paints steps, right-click: shape presets, grid size, copy/paste, flip, reverse, randomise. Live playhead.
class LfoView : public juce::Component, private FrameClock::Listener, private juce::ChangeListener {
public:
    LfoView(Ctx&, int lfo);
    ~LfoView() override;
    void setLfo(int);
    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
private:
    void frame() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    Ctx& ctx; int lfo; struct Impl; std::unique_ptr<Impl> impl;
};

// Step grid: bar height = velocity, row below = semitones, click toggles, tie marker, current step lit.
class ArpView : public juce::Component, private FrameClock::Listener, private juce::ChangeListener {
public:
    explicit ArpView(Ctx&);
    ~ArpView() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
private:
    void frame() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    Ctx& ctx; struct Impl; std::unique_ptr<Impl> impl;
};

class EqView : public juce::Component, private FrameClock::Listener {          // three draggable bands over a live spectrum; wheel over a band = Q
public:
    explicit EqView(Ctx&);
    ~EqView() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
private:
    void frame() override;
    Ctx& ctx; struct Impl; std::unique_ptr<Impl> impl;
};

class ScopeView : public juce::Component, private FrameClock::Listener {
public:
    enum class Mode { Wave, Spectrum };          // wave is trigger-aligned
    ScopeView(Ctx&, Mode, juce::Colour);
    ~ScopeView() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;       // click toggles mode
private:
    void frame() override;
    Ctx& ctx; Mode mode; juce::Colour colour; struct Impl; std::unique_ptr<Impl> impl;
};

class MeterView : public juce::Component, private FrameClock::Listener {       // stereo peak + limiter activity
public:
    MeterView(Ctx&, bool vertical);
    ~MeterView() override;
    void paint(juce::Graphics&) override;
private:
    void frame() override;
    Ctx& ctx; bool vertical; float l = 0, r = 0, lim = 1;
    float holdL = 0, holdR = 0; int waitL = 0, waitR = 0, idle = 0; uint32_t lastWrite = 0;
};

// Themed piano (mouse plays through proc.keyboard()), highlights sounding keys, plus pitch and mod wheels if withWheels.
class KeyboardStrip : public juce::Component, private FrameClock::Listener {
public:
    KeyboardStrip(Ctx&, bool withWheels);
    ~KeyboardStrip() override;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    void frame() override;
    Ctx& ctx; bool wheels; struct Impl; std::unique_ptr<Impl> impl;
};

} // namespace ui
