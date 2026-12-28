#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace ui {

// Keeps a whole layout as an image, so that a frame costs what actually changed.
// macOS asks for one rectangle around everything that was repainted. With an LFO moving bottom left and the meter top right that is the
// whole window, thirty times a second, on the host's message thread. Here only the changed parts are drawn again, each on its own so
// that everything else is skipped early, and the window gets a plain copy.
class BackingImage final : public juce::CachedComponentImage {
public:
    explicit BackingImage(juce::Component& c) : owner(c) {}         // c must be opaque
    void paint(juce::Graphics&) override;
    bool invalidateAll() override { stale = { owner.getLocalBounds() }; return true; }
    bool invalidate(const juce::Rectangle<int>&) override;
    void releaseResources() override { image = {}; }
private:
    juce::Component& owner; juce::Image image; float imageScale = 0; std::vector<juce::Rectangle<int>> stale;
};

} // namespace ui
