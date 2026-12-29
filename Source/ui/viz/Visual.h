// Base of the live pictures of the sound. A picture is a plain component drawn through the Theme, so any layout can host it.
#pragma once
#include "Influence.h"

namespace ui::viz {

class Visual : public juce::Component {
public:
    Visual(Ctx&, Watch&);
    // A click on something: open the place where this parameter is edited.
    std::function<void(int param)> onEdit;
    // Called about 30 times a second while on screen, after the Watch has taken in what is new. Repaint only what changed.
    virtual void advance() = 0;
    // Routes, shapes, effect order or the whole sound have changed. Also called before the first advance().
    virtual void structureChanged() {}
    // The picture has just been brought on screen (true) or hidden (false). Nothing was recorded while it was hidden.
    virtual void shown(bool) {}

    // Two lines below every picture: one sentence, and a quieter one for the rest.
    static constexpr int kCaption = 46;
    void paint(juce::Graphics&) final;               // the picture, then the caption
protected:
    virtual void picture(juce::Graphics&) = 0;       // draws inside stage()
    juce::Rectangle<int> stage() const { return getLocalBounds().withTrimmedBottom(kCaption); }
    void say(const juce::String& sentence, const juce::String& more = {});     // repaints only the caption, only if it changed

    // Colours of the parts of the sound, the same in every picture.
    juce::Colour tapColour(int tap) const;
    bool isOn(int param) const { return ctx.proc.param(param).getValue() >= 0.5f; }
    // Live value (knob plus modulation) in plain units.
    float live(int param) const { return ichor::toPlain(param, influence.liveNorm(param)); }
    // Effects that are on, in the order the sound passes through them.
    std::vector<int> activeFx() const;

    Ctx& ctx; Watch& watch; Influence influence;
private:
    juce::String line, rest;
};

std::unique_ptr<Visual> makeRiver(Ctx&, Watch&);         // where the sound changes
std::unique_ptr<Visual> makeLifeline(Ctx&, Watch&);      // when it changes
std::unique_ptr<Visual> makeOrganism(Ctx&, Watch&);      // who is changing it

struct VisualInfo { const char* name; const char* question; std::unique_ptr<Visual> (*make)(Ctx&, Watch&); };
constexpr int kNumVisuals = 3;
const std::array<VisualInfo, kNumVisuals>& visuals();

} // namespace ui::viz
