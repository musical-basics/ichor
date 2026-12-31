#include "Visual.h"
#include "ui/kit/ControlsDetail.h"

namespace ui::viz {

using namespace ichor;

Visual::Visual(Ctx& c, Watch& w) : ctx(c), watch(w), influence(c, w) {}

void Visual::open() {
    seen = ctx.proc.structureRevision();
    structureChanged(); shown(true); advance();
    ready = true;
}

void Visual::step(bool changed) {
    if (const auto now = ctx.proc.structureRevision(); changed || ! ready || now != seen) { seen = now; structureChanged(); }
    advance();
    ready = true;
}

void Visual::paint(juce::Graphics& g) {
    // The system may ask for a repaint at any moment: straight after the page is opened, or between a preset change and the next step().
    sync();
    if (g.clipRegionIntersects(stage())) {
        const juce::Graphics::ScopedSaveState s(g);
        if (g.reduceClipRegion(stage())) picture(g);
    }
    auto r = getLocalBounds().removeFromBottom(kCaption).toFloat();
    if (! g.clipRegionIntersects(r.toNearestInt())) return;
    r.removeFromTop(8);
    g.setColour(ctx.theme.text);
    detail::drawFit(g, line, r.removeFromTop(20), ctx.theme.font(15.f, Weight::Medium), juce::Justification::centredLeft);
    g.setColour(ctx.theme.textDim);
    detail::drawFit(g, rest, r.removeFromTop(17), ctx.theme.font(12.f, Weight::Medium), juce::Justification::centredLeft);
}

void Visual::say(const juce::String& sentence, const juce::String& more) {
    if (sentence == line && more == rest) return;
    line = sentence; rest = more;
    repaint(getLocalBounds().removeFromBottom(kCaption));
}

juce::Colour Visual::tapColour(int tap) const {
    const auto& t = ctx.theme;
    if (tap >= TapOsc && tap < TapOsc + kNumOsc) return t.osc[(size_t) (tap - TapOsc)];
    if (tap >= TapOscOut && tap < TapOscOut + kNumOsc) return t.osc[(size_t) (tap - TapOscOut)];
    if (tap == TapSub) return t.sub;
    if (tap == TapNoise) return t.noise;
    if (tap == TapStrike) return t.accent;
    if (tap == TapMainIn || tap == TapMainOut) return t.filter;
    if (tap == TapOut) return t.text;
    return t.fx;
}

std::vector<int> Visual::activeFx() const {
    std::vector<int> v;
    for (const int u : ctx.proc.fxOrder()) if (isOn(P::fx(u, P::FxOn))) v.push_back(u);
    return v;
}

const std::array<VisualInfo, kNumVisuals>& visuals() {
    static const std::array<VisualInfo, kNumVisuals> v { { { "River", "Where does the sound change?", makeRiver }, { "Lifeline", "When does it change?", makeLifeline }, { "Organism", "Who is changing it?", makeOrganism } } };
    return v;
}

} // namespace ui::viz
