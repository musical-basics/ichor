// Checks that the live pictures (Source/ui/viz) show what the engine really does. Run with ichor_shots --viztest.
#pragma once
#include "ui/viz/Visual.h"
#include <cstdio>

// Plays the plugin and shows it to a picture, 30 exact frames a second, without an editor.
class VizRig {
public:
    VizRig() : ctx { proc, theme, clock, selection, [](int) {}, [] { return 0; } }, watch(ctx), influence(ctx, watch) {
        proc.setRateAndBufferSizeDetails(48000, 160); proc.prepareToPlay(48000, 160); watch.setActive(true);
    }
    void load(const ichor::Patch& p) { proc.apply(p); juce::MessageManager::getInstance()->runDispatchLoopUntil(5); }
    void open(ui::viz::Visual& v) { v.setSize(984, 520); shown = &v; v.open(); }
    void down(int note, float velocity = 0.8f) { midi.addEvent(juce::MidiMessage::noteOn(1, note, velocity), 0); }
    void up(int note) { midi.addEvent(juce::MidiMessage::noteOff(1, note), 0); }
    void wheel(float v) { midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, juce::roundToInt(v * 127)), 0); }
    // Plays on; every frame the watch is updated, then the picture, then eachFrame.
    void run(double seconds, const std::function<void()>& eachFrame = {}) {
        for (int f = 0; f < juce::roundToInt(seconds * 30); ++f) {
            for (int i = 0; i < 10; ++i) { juce::AudioBuffer<float> b(2, 160); proc.processBlock(b, midi); midi.clear(); }
            watch.update();
            if (shown != nullptr) shown->step();
            if (eachFrame) eachFrame();
        }
    }
    // What is on screen, on the theme's background.
    juce::Image picture(float scale = 1.f) const {
        juce::Image im(juce::Image::RGB, juce::roundToInt((float) shown->getWidth() * scale), juce::roundToInt((float) shown->getHeight() * scale), true);
        juce::Graphics g(im); g.fillAll(theme.bg); g.addTransform(juce::AffineTransform::scale(scale)); shown->paintEntireComponent(g, true);
        return im;
    }

    IchorProcessor proc; ui::Theme theme; ui::FrameClock clock; ui::Selection selection; ui::Ctx ctx;
    ui::viz::Watch watch; ui::viz::Influence influence;
private:
    juce::MidiBuffer midi; ui::viz::Visual* shown = nullptr;
};

inline void set(ichor::Patch& p, const char* id, float plain) { const int i = ichor::paramIndex(id); jassert(i >= 0); p.values[(size_t) i] = plain; }

struct Checks {
    const char* name; int fails = 0;
    void operator()(bool ok, const juce::String& what) { if (! ok) { ++fails; std::printf("FAIL %s: %s\n", name, what.toRawUTF8()); } }
};

int testWatch();         // the shared groundwork
int testRiver();
int testLifeline();
int testOrganism();
constexpr int kMostWindows = 15;      // real windows in one run, for the two tests that need any
void allowWindows(int most);          // tools/shots.cpp: the program ends rather than open one more. 0 unless a test says otherwise
int windowsOpened();
int testAbrupt();         // repaints and mouse events at the worst moments
int testWindow();         // the same in a real window; by name only
int testLayouts(const juce::String& which);   // the same for every page of every layout; by name only, these need a temporary home folder
int testGraphs();            // graphs keep up when the sound is replaced under them
int testRestores();          // the host restores sounds on its own thread meanwhile
int testLayoutWindow(int only);
int vizTests(const juce::String& only);
