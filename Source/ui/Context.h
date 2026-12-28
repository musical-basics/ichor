#pragma once
#include "Theme.h"
#include "plugin/PluginProcessor.h"

namespace ui {

// ~30 Hz tick while the editor is showing. Repaint only when what you show has changed.
class FrameClock {
public:
    struct Listener { virtual ~Listener() = default; virtual void frame() = 0; };
    void add(Listener* l) { listeners.add(l); }
    void remove(Listener* l) { listeners.remove(l); }
    void tick() { listeners.call([](Listener& l) { l.frame(); }); }
private:
    juce::ListenerList<Listener> listeners;
};

// Shared selection so separate widgets stay in step. Broadcasts synchronously on change.
class Selection : public juce::ChangeBroadcaster {
public:
    int source() const { return src; }             // highlighted ModSource, SrcNone if none
    void setSource(int s) { if (s != src) { src = s; sendSynchronousChangeMessage(); } }
    int fxUnit() const { return fxu; }
    void setFxUnit(int u) { if (u != fxu) { fxu = u; sendSynchronousChangeMessage(); } }
private:
    int src = ichor::SrcLfo1, fxu = ichor::P::FxDist;
};

struct Ctx {
    IchorProcessor& proc;
    const Theme& theme;
    FrameClock& clock;
    Selection& selection;
    std::function<void(int)> switchLayout;         // async; destroys the calling layout
    std::function<int()> currentLayout;
};

} // namespace ui
