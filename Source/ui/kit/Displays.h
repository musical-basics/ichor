// Shared widgets, part 2: interactive graphs and performance strip.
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
    enum Which { OscA, OscB, OscC, Main, Fx };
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
    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
private:
    void frame() override;
    Ctx& ctx; int env; struct Impl; std::unique_ptr<Impl> impl;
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

class EqView : public juce::Component, private FrameClock::Listener {          // three draggable bands over a live spectrum
public:
    explicit EqView(Ctx&);
    ~EqView() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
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
