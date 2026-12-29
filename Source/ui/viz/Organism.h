// Where things are in the Organism picture, so that tests can look at the drawn pixels in the right place.
#pragma once
#include "Visual.h"

namespace ui::viz {

struct OrganismMap {
    using Pt = juce::Point<float>;
    Pt centre;                                      // of the cell, in component pixels
    float unit = 1;                                 // component pixels per design pixel; everything below is in component pixels
    float wall = 0, skin = 0, outline = 0;          // radii: main filter (0 while off), body, foot of the output's spikes
    float reach = 0;                                // longest possible spike
    float pace = 0;                                 // outside the outline a radius is an age: pixels per second
    struct Echo { int side = 0; double seconds = 0; float radius = 0, strength = 0; };       // strength: gain of this repeat, 1 = as loud as the first
    std::vector<Echo> echoes;
    struct Actor { int source = 0; Pt centre; float radius = 0; };
    std::vector<Actor> actors;
    struct Coat { int unit = 0; float radius = 0; };
    std::vector<Coat> coats;                        // effects that are on, inside out
    struct Seed { int kind = 0; Pt centre; float radius = 0; };
    std::vector<Seed> seeds;                        // sound sources: 0..2 oscillators, 3 sub, 4 noise

    static float angle(float hz);                   // from the bottom, radians
    Pt at(int side, float hz, float radius) const { const float a = angle(hz); return centre + Pt((side == 0 ? -1.f : 1.f) * std::sin(a), std::cos(a)) * radius; }
};

class OrganismVisual : public Visual {
public:
    using Visual::Visual;
    virtual OrganismMap map() const = 0;
};

} // namespace ui::viz
