// Where the parts of the River are drawn, in the picture's own coordinates. For the tests, which measure pixels there.
#pragma once
#include "Visual.h"

namespace ui::viz {

struct RiverMap {
    struct Place { juce::String name; int in, out; float x, left, right, top, bottom; };      // in, out: ichor::Tap on either side
    virtual ~RiverMap() = default;
    virtual std::vector<Place> places() const = 0;               // everything the sound passes through, upstream first
    // The widest stretch that shows nothing but this tap, all frequencies from bottom to top. Empty if the tap is not in the picture.
    virtual juce::Rectangle<float> water(int tap) const = 0;
    virtual float spring() const = 0;                            // where the sound begins
    static constexpr float kSpeed = 900.f;                       // pixels a second, everywhere
};

} // namespace ui::viz
