// Layout 3, "Console": the synth as a mixing desk. Every sound source is a channel strip that reads top to bottom
// (source window, tuning, warp, unison, its own filter, pan, bus, fader), so the balance of a patch is visible along the faders.
// The strips area swaps between MIX, FX (racks in chain order) and PATCHBAY; the master strip and the modulation section stay put.
#include "ui/Layout.h"
#include "ui/kit/ControlsDetail.h"
#include "ui/kit/Displays.h"

namespace ui {
namespace {

using namespace ichor;
using detail::drawFit;
using juce::Colour;
using juce::Graphics;
using juce::Path;
using juce::String;
using Rect = juce::Rectangle<float>;
using Pt = juce::Point<float>;
using Box = juce::Rectangle<int>;

Colour mix(Colour a, Colour b, float t) { return a.interpolatedWith(b, t); }

// ================================================================ look
// Two families of things: controls are solid (charcoal knobs, bone caps, lit keys), read-outs are amber on dark glass.
class ConsoleTheme final : public Theme {
public:
    enum Channel { ChA, ChB, ChC, ChSub, ChNoise, ChFilter, ChMaster, kNumChannels };
    std::array<Colour, kNumChannels> cap { Colour(0xffc0503e), Colour(0xff5b93a3), Colour(0xff94a354), Colour(0xffd3a040),
                                           Colour(0xffa79f92), Colour(0xffd97c3c), Colour(0xffe9dfca) };
    Colour amber { 0xffffb650 }, bone { 0xffece2cd }, ink { 0xff211b14 }, wood { 0xff5b3d28 };

    ConsoleTheme() {
        bg = Colour(0xff1a1816); panel = Colour(0xff38342f); raised = Colour(0xff4b463f); line = Colour(0xff5f584e);
        text = Colour(0xfff1e8d6); textDim = Colour(0xffc4b9a6); accent = Colour(0xfff5a93f); warn = Colour(0xffe8604a);
        display = Colour(0xff15100b); grid = Colour(0xff33271a);
        osc = { amber, amber, amber };
        sub = cap[ChSub]; noise = cap[ChNoise]; filter = amber; fx = Colour(0xfff4a840);
        env = Colour(0xfff0cb6b); lfo = Colour(0xff93c3a2); macro = Colour(0xffdf8f7d); other = Colour(0xffcfc3ad);
        corner = 3.f; stroke = 1.f;
    }

    // A condensed humanist sans, set a little larger than asked: its capitals stay legible at engraving size.
    juce::Font font(float size, Weight w = Weight::Regular) const override {
        const char* style = w == Weight::Light ? "Regular" : (w == Weight::Regular ? "Medium" : (w == Weight::Medium ? "Demi Bold" : "Bold"));
        const float s = size * 1.1f;
        return juce::Font(juce::FontOptions("Avenir Next Condensed", style, s).withPointHeight(s)).withExtraKerningFactor(0.025f);
    }
    juce::Font numberFont(float size) const override {
        const float s = size * 1.1f;
        return juce::Font(juce::FontOptions("Avenir Next Condensed", "Demi Bold", s).withPointHeight(s).withFeatureEnabled("tnum"));
    }

    // ---- surfaces ----
    void paintBackground(Graphics& g, Rect all) const override {
        g.setColour(bg); g.fillRect(all);
        for (const Rect cheek : { all.withWidth(8), all.withLeft(all.getRight() - 8) }) { g.setColour(wood); g.fillRect(cheek); }
        g.setColour(wood.brighter(0.25f)); g.fillRect(all.withWidth(1).withX(7)); g.fillRect(all.withWidth(1).withX(all.getRight() - 8));
    }
    // One module's metalwork: lit along the top and left, in shadow along the bottom and right.
    void plate(Graphics& g, Rect r, bool on = true) const {
        g.setColour(on ? panel : mix(panel, bg, 0.28f)); g.fillRoundedRectangle(r, 2.f);
        g.setColour(juce::Colours::white.withAlpha(on ? 0.10f : 0.05f)); g.fillRect(r.withHeight(1).reduced(2, 0)); g.fillRect(r.withWidth(1).reduced(0, 2));
        g.setColour(juce::Colours::black.withAlpha(0.35f)); g.fillRect(r.withTop(r.getBottom() - 1).reduced(2, 0)); g.fillRect(r.withLeft(r.getRight() - 1).reduced(0, 2));
    }
    static void groove(Graphics& g, Rect lineOfOnePixel) {
        g.setColour(juce::Colours::black.withAlpha(0.42f)); g.fillRect(lineOfOnePixel);
        g.setColour(juce::Colours::white.withAlpha(0.08f)); g.fillRect(lineOfOnePixel.getWidth() > lineOfOnePixel.getHeight() ? lineOfOnePixel.translated(0, 1) : lineOfOnePixel.translated(1, 0));
    }
    void paintPanel(Graphics& g, Rect r, Colour tint) const override {
        if (tint == fx) return;                 // rack units sit on a plate the rack has already drawn
        plate(g, r);
    }
    void paintDisplay(Graphics& g, Rect r) const override {
        g.setColour(juce::Colours::white.withAlpha(0.09f)); g.fillRoundedRectangle(r, corner);
        g.setColour(Colour(0xff0c0906)); g.fillRoundedRectangle(r.withTrimmedBottom(1), corner);
        g.setColour(display); g.fillRoundedRectangle(r.reduced(1).withTrimmedTop(1), corner - 1);
    }

    // ---- knob: skirt, cap and a bone pointer over an engraved scale; modulation runs around the scale ----
    static constexpr float kFrom = juce::MathConstants<float>::pi * 1.25f, kSweep = juce::MathConstants<float>::pi * 1.5f;
    static float angle(float v) { return kFrom + kSweep * juce::jlimit(0.f, 1.f, v); }
    static Pt polar(Pt c, float r, float a) { return { c.x + r * std::sin(a), c.y - r * std::cos(a) }; }
    static Path arc(Pt c, float r, float a, float b, float w) {
        Path p, out; p.addCentredArc(c.x, c.y, r, r, 0, a, b, true);
        juce::PathStrokeType(w).createStrokedPath(out, p); return out;
    }
    static Rect disc(Pt c, float r) { return Rect(2 * r, 2 * r).withCentre(c); }
    static juce::Range<float> span(const ModArc& a, float v) {
        const float lo = a.bipolar ? v - std::abs(a.depth) : juce::jmin(v, v + a.depth), hi = a.bipolar ? v + std::abs(a.depth) : juce::jmax(v, v + a.depth);
        return { juce::jlimit(0.f, 1.f, lo), juce::jlimit(0.f, 1.f, hi) };
    }

    void paintKnob(Graphics& g, Rect r, const KnobState& s) const override {
        const float d = juce::jmin(r.getWidth(), r.getHeight());
        if (d < 8) return;
        const Pt c = r.getCentre();
        const float R = d * 0.5f, ring = juce::jlimit(3.2f, 9.f, d * 0.11f), skirt = R - ring, top = skirt * 0.66f;
        const float fade = s.enabled ? 1.f : 0.45f;

        if (s.dropTarget) {
            g.setColour(s.colour.withAlpha(0.28f)); g.fillEllipse(disc(c, R));
            g.setColour(s.colour); g.drawEllipse(disc(c, R - 0.75f), 1.5f);
        }
        // scale: marks up to the value are bright, the rest engraved
        const int marks = d >= 70 ? 21 : 11;
        const bool routed = ! s.arcs.empty();
        for (int i = 0; i < marks; ++i) {
            const float v = (float) i / (float) (marks - 1), a = angle(v);
            const bool major = i % (marks == 21 ? 10 : 5) == 0;
            const bool lit = s.bipolar ? (v - 0.5f) * (s.value - 0.5f) >= 0 && std::abs(v - 0.5f) <= std::abs(s.value - 0.5f) + 0.004f : v <= s.value + 0.004f;
            const float outer = routed ? R - 2.4f : R - 0.4f, inner = major ? skirt + 0.9f : juce::jmin(outer - 0.8f, skirt + ring * 0.42f);
            g.setColour(textDim.withAlpha((lit ? 0.95f : 0.38f) * fade));
            const float w = juce::jlimit(1.f, 1.7f, d * 0.02f);
            g.drawLine({ polar(c, inner, a), polar(c, outer, a) }, w);
        }
        if (routed) {
            const int n = juce::jmin(3, (int) s.arcs.size());
            const float w = juce::jlimit(1.3f, 2.4f, ring * 0.36f);
            for (int i = n; --i >= 0;) {
                const auto& m = s.arcs[(size_t) i];
                const auto sp = span(m, s.value);
                const float mid = (sp.getStart() + sp.getEnd()) * 0.5f, half = juce::jmax(0.012f, sp.getLength() * 0.5f);
                g.setColour(m.colour.withMultipliedAlpha(fade));
                g.fillPath(arc(c, R - w * 0.5f - (float) i * (w + 0.6f), angle(mid - half), angle(mid + half), w));
            }
        }
        // body
        const Colour sk = Colour(0xff25211d), coloured = s.own, neutral = raised.brighter(0.10f);
        g.setColour(juce::Colours::black.withAlpha(0.30f * fade)); g.fillEllipse(disc(c.translated(0, juce::jmax(1.f, d * 0.03f)), skirt + 0.6f));
        g.setColour(s.enabled ? (s.hover || s.dragging ? sk.brighter(0.10f) : sk) : mix(sk, panel, 0.45f)); g.fillEllipse(disc(c, skirt));
        g.setColour(juce::Colours::white.withAlpha(0.13f * fade)); g.drawEllipse(disc(c, skirt - 0.5f), 1.f);
        // large knobs carry a coloured cap for their channel; the macros, which belong to none, get bone
        const bool channel = d >= 50 && std::find(cap.begin(), cap.end(), coloured) != cap.end(), pale = d >= 50 && ! channel && ! s.dropTarget && coloured != fx && coloured != amber;
        Colour face = channel ? mix(coloured, sk, 0.12f) : (pale ? bone.darker(0.06f) : neutral);
        if (s.dropTarget) face = mix(s.colour, sk, 0.25f);      // takes the colour of the source about to land on it
        else if (! s.enabled) face = mix(face.withMultipliedSaturation(0.35f), panel, 0.55f);
        else if (s.hover || s.dragging) face = face.brighter(0.12f);
        g.setGradientFill(juce::ColourGradient::vertical(face.brighter(0.13f), c.y - top, face.darker(0.16f), c.y + top)); g.fillEllipse(disc(c, top));
        g.setColour(juce::Colours::black.withAlpha(0.35f)); g.drawEllipse(disc(c, top), 1.f);
        // pointer
        const float a = angle(s.value), pw = juce::jlimit(1.9f, 4.2f, d * 0.055f);
        const Colour light = s.enabled ? text : mix(textDim, panel, 0.45f);
        auto pointer = [&](float from, float to, Colour colour) { g.setColour(colour); g.drawLine({ polar(c, from, a), polar(c, to, a) }, pw); };
        if (pale) { pointer(top * 0.22f, top, ink); pointer(top, skirt - 1.6f, light); }
        else pointer(top * 0.22f, skirt - 1.6f, light);
        if (s.modulated && s.enabled) {
            const float rd = juce::jlimit(1.7f, 3.f, ring * 0.42f);
            const Pt at = polar(c, skirt + ring * 0.45f, angle(s.live));
            g.setColour(panel.darker(0.5f)); g.fillEllipse(disc(at, rd + 1.1f));
            g.setColour(text); g.fillEllipse(disc(at, rd));
        }
    }

    // ---- fader ----
    static float capLength(Rect r) { return juce::jlimit(14.f, 34.f, r.getHeight() * 0.2f); }
    static Rect faderRun(Rect r) { return r.reduced(0, capLength(r) * 0.5f + 1); }          // where the cap's centre line travels

    float faderTravel(Rect r, bool vertical) const override { return vertical ? faderRun(r).getHeight() : Theme::faderTravel(r, vertical); }
    void paintFader(Graphics& g, Rect r, const KnobState& s, bool vertical) const override {
        if (s.dropTarget) {
            g.setColour(s.colour.withAlpha(0.2f)); g.fillRoundedRectangle(r, corner);
            g.setColour(s.colour); g.drawRoundedRectangle(r.reduced(0.75f), corner, 1.5f);
        }
        const Colour slot(0xff0f0c0a), body = s.enabled ? (s.hover || s.dragging ? bone.brighter(0.25f) : bone) : mix(bone, panel, 0.68f);
        const Colour tint = s.enabled ? s.colour : mix(s.colour.withMultipliedSaturation(0.3f), panel, 0.5f);
        auto arcs = [&](auto&& draw) {
            for (int i = 0; i < juce::jmin(3, (int) s.arcs.size()); ++i) {
                auto sp = span(s.arcs[(size_t) i], s.value);
                g.setColour(s.arcs[(size_t) i].colour.withMultipliedAlpha(s.enabled ? 1.f : 0.4f));
                draw(i, sp.getStart(), juce::jmax(sp.getEnd(), sp.getStart() + 0.012f));
            }
        };
        if (vertical) {
            const Rect run = faderRun(r);
            const float x = r.getCentreX(), wide = juce::jlimit(12.f, 26.f, r.getWidth() * 0.78f), len = capLength(r);
            auto y = [&](float v) { return run.getBottom() - juce::jlimit(0.f, 1.f, v) * run.getHeight(); };
            const Rect well = Rect(7, r.getHeight()).withCentre(r.getCentre());
            g.setColour(juce::Colours::white.withAlpha(0.10f)); g.fillRoundedRectangle(well.translated(0.75f, 0.75f), 3.f);
            g.setColour(slot); g.fillRoundedRectangle(well.reduced(0.75f, 0), 2.6f);

            const Rect grip = Rect(wide, len).withCentre({ x, y(s.value) });
            g.setColour(juce::Colours::black.withAlpha(0.38f)); g.fillRoundedRectangle(grip.translated(0, 2.5f).expanded(0.5f, 0), 3.f);
            g.setColour(body); g.fillRoundedRectangle(grip, 2.5f);
            const float lip = len * 0.2f;       // finger dish between two raised ends
            const Rect dish = grip.reduced(0, lip);
            juce::ColourGradient hollow = juce::ColourGradient::vertical(body.darker(0.34f), dish.getY(), body.brighter(0.05f), dish.getBottom());
            hollow.addColour(0.5, body.darker(0.13f));
            g.setGradientFill(hollow); g.fillRect(dish);
            g.setColour(juce::Colours::black.withAlpha(0.25f)); g.drawRoundedRectangle(grip.reduced(0.5f), 2.5f, 1.f);
            g.setColour(s.enabled ? mix(tint, ink, 0.12f) : tint); g.fillRect(grip.withSizeKeepingCentre(wide, 4.f));
            g.setColour(ink.withAlpha(s.enabled ? 1.f : 0.6f)); g.fillRect(grip.withSizeKeepingCentre(wide, 1.4f));
            // modulation runs on a rail beside the cap, so the cap never hides it
            const float rail = grip.getRight() + 2.4f;
            arcs([&](int i, float a, float b) { if (i < 2) g.fillRect(Rect(rail - 1.2f + (i == 0 ? 0.f : 2.f), y(b), i == 0 ? 2.4f : 1.f, y(a) - y(b))); });
            if (s.modulated && s.enabled) { g.setColour(panel.darker(0.5f)); g.fillEllipse(disc({ rail, y(s.live) }, 3.1f)); g.setColour(text); g.fillEllipse(disc({ rail, y(s.live) }, 2.1f)); }
        } else {
            const float h = r.getHeight(), len = juce::jlimit(7.f, 12.f, h * 0.5f), y = r.getCentreY();
            const Rect run = r.reduced(len * 0.5f + 1, 0);
            auto x = [&](float v) { return run.getX() + juce::jlimit(0.f, 1.f, v) * run.getWidth(); };
            const Rect well = Rect(r.getWidth(), 4).withCentre(r.getCentre());
            g.setColour(juce::Colours::white.withAlpha(0.10f)); g.fillRoundedRectangle(well.translated(0, 0.8f), 2.f);
            g.setColour(slot); g.fillRoundedRectangle(well, 2.f);
            const float zero = x(s.bipolar ? 0.5f : 0.f), at = x(s.value);
            if (s.bipolar) { g.setColour(textDim.withAlpha(s.enabled ? 0.7f : 0.35f)); g.fillRect(Rect(zero - 0.5f, y - h * 0.3f, 1, h * 0.6f)); }
            g.setColour(tint); g.fillRect(Rect(juce::jmin(zero, at), y - 1.5f, std::abs(at - zero), 3));
            arcs([&](int i, float a, float b) { g.fillRect(Rect(x(a), y - 5.5f - 2.4f * (float) i, x(b) - x(a), 1.7f)); });
            const Rect grip = Rect(len, juce::jmin(18.f, h * 0.78f)).withCentre({ at, y });
            g.setColour(juce::Colours::black.withAlpha(0.35f)); g.fillRoundedRectangle(grip.translated(0, 1.5f), 2.f);
            g.setColour(body); g.fillRoundedRectangle(grip, 2.f);
            g.setColour(ink.withAlpha(s.enabled ? 1.f : 0.6f)); g.fillRect(grip.withSizeKeepingCentre(1.4f, grip.getHeight()));
            if (s.modulated && s.enabled) { g.setColour(text); g.fillEllipse(disc({ x(s.live), y }, 2.2f)); }
        }
    }

    // ---- keys ----
    static Colour inkOn(Colour face, Colour dark, Colour light) { return face.getPerceivedBrightness() > 0.55f ? dark : light; }
    void key(Graphics& g, Rect r, Colour face, bool down) const {
        const float c = juce::jmin(2.5f, r.getHeight() * 0.25f);
        g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillRoundedRectangle(r, c);
        const Rect f = r.reduced(1).withTrimmedBottom(down ? 0.f : 1.f);
        g.setColour(face); g.fillRoundedRectangle(f, c - 0.5f);
        g.setColour(juce::Colours::white.withAlpha(down ? 0.22f : 0.12f)); g.fillRect(f.withHeight(1).reduced(1.5f, 0));
    }
    void legend(Graphics& g, const String& s, Rect r, Colour c, float size, Weight w = Weight::Medium, juce::Justification j = juce::Justification::centred) const {
        g.setColour(c); drawFit(g, s, r, font(size, w), j, 0.74f);
    }
    static float keySize(Rect r) { return juce::jlimit(10.f, 12.5f, r.getHeight() * 0.5f); }

    void paintToggle(Graphics& g, Rect r, const String& label, bool on, bool hover, Colour tint) const override {
        if (label.isEmpty()) {                  // round lamp switch
            const float d = juce::jmin(r.getWidth(), r.getHeight(), 20.f);
            const Pt c = r.getCentre();
            g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillEllipse(disc(c, d * 0.5f));
            const Colour face = on ? (hover ? tint.brighter(0.15f) : tint) : (hover ? raised.brighter(0.12f) : raised);
            g.setColour(face); g.fillEllipse(disc(c, d * 0.5f - 1.f));
            paintIcon(g, Icon::Power, disc(c, d * 0.25f), on ? inkOn(face, ink, text) : (hover ? text : textDim));
            return;
        }
        const Colour face = on ? (hover ? tint.brighter(0.15f) : tint) : (hover ? raised.brighter(0.10f) : raised);
        key(g, r, face, on);
        legend(g, label, r.reduced(3, 0).withTrimmedBottom(1), on ? inkOn(face, ink, text) : (hover ? text : textDim), keySize(r));
    }
    void paintButton(Graphics& g, Rect r, const String& label, bool active, bool hover, Colour tint) const override {
        const Colour face = active ? (hover ? tint.brighter(0.15f) : tint) : (hover ? raised.brighter(0.10f) : raised);
        key(g, r, face, active);
        legend(g, label, r.reduced(3, 0).withTrimmedBottom(1), active ? inkOn(face, ink, text) : text, keySize(r));
    }
    void paintTab(Graphics& g, Rect r, const String& label, bool selected, bool hover) const override {
        r = r.reduced(1.5f, 0);
        key(g, r, selected ? bone : (hover ? raised.brighter(0.10f) : raised), selected);
        legend(g, label, r.reduced(6, 0).withTrimmedBottom(1), selected ? ink : text, 13.f, Weight::Bold);
    }
    // an amber window
    void paintChoice(Graphics& g, Rect r, const String& label, bool hover, Colour) const override {
        paintDisplay(g, r);
        if (hover) { g.setColour(amber.withAlpha(0.55f)); g.drawRoundedRectangle(r.reduced(0.5f), corner, 1.f); }
        Rect in = r.reduced(juce::jlimit(5.f, 8.f, r.getHeight() * 0.3f), 0);
        const auto f = font(juce::jlimit(10.f, 13.f, r.getHeight() * 0.54f), Weight::Medium);
        if (in.getWidth() > 30 && detail::textWidth(f, label) * 0.86f < in.getWidth() - 10) {
            paintIcon(g, Icon::Down, in.removeFromRight(7).withSizeKeepingCentre(7, 7), amber.withAlpha(hover ? 1.f : 0.6f));
            in.removeFromRight(3);
        }
        g.setColour(hover ? amber.brighter(0.25f) : amber); drawFit(g, label, in, f, juce::Justification::centredLeft, 0.74f);
    }
    // A modulation source is a jack: an open socket until something is plugged into it, then it carries the number of routes.
    void paintChip(Graphics& g, Rect r, const String& label, bool selected, bool hover, float level, int routes, Colour colour) const override {
        const Colour face = selected ? mix(raised, colour, 0.30f) : (hover ? raised.brighter(0.10f) : raised);
        key(g, r, face, false);
        if (selected) { g.setColour(colour); g.drawRoundedRectangle(r.reduced(0.75f), 2.5f, 1.5f); }
        const float h = r.getHeight(), bar = 2.f;
        const Rect meter(r.getX() + 4, r.getBottom() - 4.5f, r.getWidth() - 8, bar);
        g.setColour(juce::Colours::black.withAlpha(0.38f)); g.fillRect(meter);
        if (level > 0.004f) { g.setColour(colour); g.fillRect(meter.withWidth(meter.getWidth() * juce::jmin(1.f, level))); }
        Rect in = r.reduced(4, 0).withTrimmedTop(1).withTrimmedBottom(4);
        if (r.getWidth() >= 44) {
            const float jd = juce::jmin(13.f, h - 7);
            const Pt c = in.removeFromLeft(jd).getCentre();
            in.removeFromLeft(2);
            if (routes > 0) {
                g.setColour(colour); g.fillEllipse(disc(c, jd * 0.5f));
                legend(g, String(routes), disc(c, jd * 0.5f), ink, juce::jmax(8.5f, jd * 0.73f), Weight::Bold);
            } else {
                g.setColour(Colour(0xff0f0c0a)); g.fillEllipse(disc(c, jd * 0.5f - 1.f));
                g.setColour(colour.withAlpha(0.85f)); g.drawEllipse(disc(c, jd * 0.5f - 1.4f), 1.6f);
            }
        } else if (routes > 0) { g.setColour(colour); g.fillEllipse(disc({ r.getRight() - 5, r.getY() + 5 }, 2.f)); }
        legend(g, label, in, selected || hover ? text : mix(textDim, text, 0.5f), juce::jlimit(10.f, 12.f, h * 0.47f));
    }

    // small capitals cut into the metal
    void engrave(Graphics& g, const String& s, Box r, juce::Justification j = juce::Justification::centred, float size = 10.f, bool strong = false, float alpha = 1.f) const {
        const auto f = font(size, strong ? Weight::Bold : Weight::Medium).withExtraKerningFactor(strong ? 0.08f : 0.04f);
        g.setColour(juce::Colours::black.withAlpha(0.4f * alpha)); drawFit(g, s, r.toFloat().translated(0, -1), f, j, 0.74f);
        g.setColour((strong ? text : textDim).withMultipliedAlpha(alpha)); drawFit(g, s, r.toFloat(), f, j, 0.74f);
    }
};

const ConsoleTheme& look(const Ctx& c) { return static_cast<const ConsoleTheme&>(c.theme); }

// ================================================================ helpers
std::vector<Box> cells(Box r, int n, int gap) {
    std::vector<Box> out;
    for (int i = 0; i < n; ++i) {
        const int a = r.getX() + i * (r.getWidth() + gap) / n, b = r.getX() + (i + 1) * (r.getWidth() + gap) / n - gap;
        out.push_back({ a, r.getY(), b - a, r.getHeight() });
    }
    return out;
}
float plainOf(Ctx& c, int p) { return c.proc.param(p).plain(); }
bool isOn(Ctx& c, int p) { return plainOf(c, p) >= 0.5f; }

// NumberBox as an amber read-out.
class Readout final : public NumberBox {
public:
    Readout(Ctx& c, int p, const String& l = {}) : NumberBox(c, p, look(c).amber, l), name(l.isEmpty() ? String(paramDef(p).label) : l) {}
    void paint(Graphics& g) override {
        const auto& t = look(ctx);
        const auto s = state();
        auto r = getLocalBounds().toFloat();
        if (! s.enabled) g.beginTransparencyLayer(0.5f);
        const bool below = r.getHeight() >= 30;
        if (below) t.legend(g, name, r.removeFromBottom(13), t.textDim, 10.f);
        t.paintDisplay(g, r);
        if (s.dropTarget || s.hover || s.dragging) { g.setColour((s.dropTarget ? s.colour : t.amber).withAlpha(s.dropTarget ? 1.f : 0.55f)); g.drawRoundedRectangle(r.reduced(0.5f), t.corner, 1.f); }
        auto in = r.reduced(5, 0);
        if (! below && r.getWidth() >= 46) t.legend(g, name, in, t.textDim, 10.f, Weight::Medium, juce::Justification::centredLeft);
        const auto& d = paramDef(index);
        const float v = param().plain();
        String text = d.curve == Curve::Int || d.unit == Unit::Cents ? String(juce::roundToInt(v)) : detail::valueText(index, param().getValue()).removeCharacters(" ");
        if (d.min < 0 && v >= 0.5f) text = "+" + text;
        g.setColour(s.dragging ? t.amber.brighter(0.4f) : t.amber);
        drawFit(g, text, in, t.numberFont(juce::jlimit(10.5f, 14.f, r.getHeight() * 0.62f)), ! below && r.getWidth() >= 46 ? juce::Justification::centredRight : juce::Justification::centred);
        if (s.modulated) {
            const float x0 = r.getX() + 4, w = r.getWidth() - 8, a = juce::jmin(s.value, s.live), b = juce::jmax(s.value, s.live);
            g.setColour(s.arcs.front().colour); g.fillRect(Rect(x0 + a * w, r.getBottom() - 3.5f, juce::jmax(2.f, (b - a) * w), 1.6f));
        }
        if (! s.enabled) g.endTransparencyLayer();
    }
private:
    String name;
};

// Bus assignment: one key per destination, the lit one is where the channel goes.
class BusKeys final : public ParamWidget {
public:
    BusKeys(Ctx& c, int p) : ParamWidget(c, p, look(c).amber) {}
    void paint(Graphics& g) override {
        const auto& t = look(ctx);
        const int now = juce::roundToInt(param().plain());
        const auto mouse = getMouseXYRelative();
        for (int i = 0; i < 3; ++i) {
            const auto r = area(i);
            const bool on = i == now, hover = isHovered() && r.contains(mouse);
            const Colour lamp = dimmed ? mix(t.amber.withMultipliedSaturation(0.4f), t.panel, 0.55f) : t.amber;
            const Colour face = on ? lamp : (hover ? t.raised.brighter(0.10f) : (dimmed ? mix(t.raised, t.panel, 0.5f) : t.raised));
            t.key(g, r.toFloat(), face, on);
            static constexpr const char* longNames[] { "FILTER", "FX", "OUT" };
            static constexpr const char* shortNames[] { "FLT", "FX", "OUT" };
            t.legend(g, (r.getWidth() >= 38 ? longNames : shortNames)[i], r.toFloat().reduced(2, 0).withTrimmedBottom(1), on ? t.ink : t.textDim.withMultipliedAlpha(dimmed ? 0.55f : 1.f), 10.f);
        }
        paintRouteDots(g, getLocalBounds().toFloat());
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) { ParamWidget::mouseDown(e); return; }
        if (e.mods.isLeftButtonDown()) for (int i = 0; i < 3; ++i) if (area(i).contains(e.getPosition())) setValue(toNorm(index, (float) i));
    }
    void mouseDrag(const juce::MouseEvent&) override {}
    void mouseDoubleClick(const juce::MouseEvent&) override {}
    void mouseMove(const juce::MouseEvent&) override { repaint(); }
private:
    bool showsValue() const override { return true; }
    Box area(int i) const { const int h = (getHeight() + 2) / 3; return { 0, i * h, getWidth(), h - 2 }; }
};

// What the sub or the noise channel makes: one drawn window per channel, like the wavetable windows beside it.
class SourceWindow final : public juce::Component, private FrameClock::Listener {
public:
    SourceWindow(Ctx& c, bool isNoise) : ctx(c), noise(isNoise) { ctx.clock.add(this); frame(); }
    ~SourceWindow() override { ctx.clock.remove(this); }
    void paint(Graphics& g) override {
        const auto& t = look(ctx);
        const auto all = getLocalBounds().toFloat(), r = all.reduced(5, 9);
        t.paintDisplay(g, all);
        g.setColour(t.grid); g.fillRect(Rect(all.getX() + 1, all.getCentreY() - 0.5f, all.getWidth() - 2, 1));
        const int n = noise ? (int) r.getWidth() * 2 : 240;
        Path p;
        const auto v = noise ? noiseTrace(n) : subTrace(n);
        for (int i = 0; i < n; ++i) {
            const Pt q(r.getX() + r.getWidth() * (float) i / (float) (n - 1), r.getCentreY() - juce::jlimit(-1.f, 1.f, v[(size_t) i]) * r.getHeight() * 0.5f);
            i == 0 ? p.startNewSubPath(q) : p.lineTo(q);
        }
        const Colour c = on ? t.amber : mix(mix(t.amber, t.textDim, 0.6f), t.display, 0.5f);
        if (! noise) {
            Path f(p); f.lineTo(r.getRight(), r.getCentreY()); f.lineTo(r.getX(), r.getCentreY()); f.closeSubPath();
            g.setColour(c.withMultipliedAlpha(0.16f)); g.fillPath(f);
        }
        g.setColour(c); g.strokePath(p, juce::PathStrokeType(noise ? 1.1f : 1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
private:
    void frame() override {
        const int k = juce::roundToInt(plainOf(ctx, noise ? P::noise(P::NoiType) : P::sub(P::SubShape)));
        const bool o = isOn(ctx, noise ? P::noise(P::NoiOn) : P::sub(P::SubOn));
        if (k != kind || o != on) { kind = k; on = o; repaint(); }
    }
    std::vector<float> subTrace(int n) const {
        std::vector<float> v((size_t) n);
        for (int i = 0; i < n; ++i) {
            const float x = 1.5f * (float) i / (float) (n - 1), ph = x - std::floor(x), s = std::sin(ph * juce::MathConstants<float>::twoPi);
            const float tri = 1.f - 4.f * std::abs(std::fmod(ph + 0.25f, 1.f) - 0.5f);
            const float shapes[] { s, 0.5f * (s + tri), tri, 1.f - 2.f * ph, ph < 0.5f ? 1.f : -1.f, ph < 0.25f ? 1.f : -1.f };
            v[(size_t) i] = 0.92f * shapes[juce::jlimit(0, 5, kind)];
        }
        return v;
    }
    std::vector<float> noiseTrace(int n) const {      // a fixed picture of each type's character
        std::vector<float> v((size_t) n);
        uint32_t seed = 20077u + (uint32_t) kind * 977u;
        auto rnd = [&seed] { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 8388608.f - 1.f; };
        float a = 0, b = 0, last = 0, hold = 0;
        for (int i = 0; i < n; ++i) {
            const float w = rnd(), x = (float) i / (float) n, pi = juce::MathConstants<float>::pi;
            float y = w;
            switch (kind) {
                case 1: a += 0.22f * (w - a); y = 1.15f * a + 0.35f * w; break;                                   // pink
                case 2: a += 0.10f * (w - a); b += 0.35f * (a - b); y = 3.4f * b; break;                          // brown
                case 3: y = 0.62f * (w - last); last = w; break;                                                  // blue
                case 4: y = (i % 2 == 0 ? 1.f : -1.f) * (0.6f + 0.35f * w); break;                                // violet
                case 5: y = 0.12f * w + (std::abs(w) > 0.955f ? (w > 0 ? 0.9f : -0.9f) : 0.f); break;             // vinyl
                case 6: y = 0.36f * w; break;                                                                     // tape hiss
                case 7: y = std::abs(w) > 0.90f ? w : 0.f; break;                                                 // crackle
                case 8: a += 0.06f * (w - a); y = 2.6f * a * (0.6f + 0.5f * std::sin(pi * 2 * x)); break;         // wind
                case 9: if (i % 7 == 0) hold = w; y = 0.9f * hold; break;                                         // digital
                case 10: y = 0.5f * std::sin(x * 71.f) + 0.3f * std::sin(x * 113.f) + 0.2f * w; break;            // metallic
                case 11: y = w * (0.15f + 0.75f * std::pow(std::sin(pi * x), 2.f)); break;                        // ocean
                default: break;
            }
            v[(size_t) i] = y;
        }
        return v;
    }
    Ctx& ctx; const bool noise; int kind = -1; bool on = false;
};

// Which channels feed the filter bus.
class BusInputs final : public juce::Component, public juce::SettableTooltipClient, private FrameClock::Listener {
public:
    explicit BusInputs(Ctx& c) : ctx(c) { setTooltip("Channels assigned to the filter bus"); ctx.clock.add(this); frame(); }
    ~BusInputs() override { ctx.clock.remove(this); }
    void paint(Graphics& g) override {
        const auto& t = look(ctx);
        static constexpr const char* names[] { "A", "B", "C", "SUB", "NOISE" };
        const float h = (float) getHeight() / 5.f;
        for (int i = 0; i < 5; ++i) {
            const Rect row(0, h * (float) i, (float) getWidth(), h);
            const bool lit = (mask >> i) & 1;
            const Pt c(row.getX() + 5, row.getCentreY());
            g.setColour(juce::Colours::black.withAlpha(0.5f)); g.fillEllipse(ConsoleTheme::disc(c, 4.5f));
            g.setColour(lit ? t.cap[(size_t) i] : t.raised); g.fillEllipse(ConsoleTheme::disc(c, 3.4f));
            t.legend(g, names[i], row.withTrimmedLeft(14), lit ? t.text : t.textDim.withMultipliedAlpha(0.75f), 10.f, Weight::Medium, juce::Justification::centredLeft);
        }
    }
private:
    void frame() override {
        int m = 0;
        for (int i = 0; i < 5; ++i) {
            const int on = i < 3 ? P::osc(i, P::OscOn) : (i == 3 ? P::sub(P::SubOn) : P::noise(P::NoiOn)), route = i < 3 ? P::osc(i, P::OscRoute) : (i == 3 ? P::sub(P::SubRoute) : P::noise(P::NoiRoute));
            if (isOn(ctx, on) && juce::roundToInt(plainOf(ctx, route)) == RouteFilter) m |= 1 << i;
        }
        if (m != mask) { mask = m; repaint(); }
    }
    Ctx& ctx; int mask = -1;
};

// ================================================================ modules
// Base of every panel on the desk: owns its widgets, draws the metalwork and dims what is switched off.
class Module : public juce::Component, protected FrameClock::Listener {
public:
    explicit Module(Ctx& c) : ctx(c) { ctx.clock.add(this); }
    ~Module() override { ctx.clock.remove(this); }
    void paint(Graphics& g) override {
        const auto& t = look(ctx);
        t.plate(g, getLocalBounds().toFloat(), lit);
        for (const auto& r : grooves) ConsoleTheme::groove(g, r.toFloat());
        for (const auto& l : legends) t.engrave(g, l.text, l.area, l.just, l.size, l.strong, lit ? 1.f : (l.strong ? 0.75f : 0.6f));
    }
protected:
    template <class W, class... Args> W& make(Box at, Args&&... args) {
        auto w = std::make_unique<W>(ctx, std::forward<Args>(args)...);
        auto& ref = *w;
        addAndMakeVisible(ref); ref.setBounds(at);
        owned.push_back(std::move(w));
        return ref;
    }
    // Knobs of one row share a size, so their labels line up.
    Knob& knob(Box at, int p, Colour tint, const String& l = {}) { return make<Knob>(at, p, tint, l); }
    void write(const String& s, Box at, juce::Justification j = juce::Justification::centred, float size = 10.f, bool strong = false) { legends.push_back({ at, s, j, size, strong }); }
    void rule(int y, int x = 0, int w = -1) { grooves.push_back({ x, y, w < 0 ? getWidth() : w, 1 }); }
    virtual int state() const { return 0; }                    // everything that decides what is dimmed
    virtual void apply(int) {}
    void frame() override { if (const int s = state(); s != shown) { shown = s; apply(s); repaint(); } }

    struct Legend { Box area; String text; juce::Justification just; float size; bool strong; };
    Ctx& ctx; bool lit = true;
    std::vector<Legend> legends; std::vector<Box> grooves;
private:
    std::vector<std::unique_ptr<juce::Component>> owned;
    int shown = -1;
};

// Rows shared by all strips, so the desk reads across as well as down.
namespace row {
constexpr int height = 746, source = 26, window = 49, windowH = 74, hero = 126, heroH = 64, tune = 198, warp = 252, unison = 323, filter = 376;
constexpr int caption = 561, fader = 575, faderH = 165, key = 706, keyH = 34, busH = 92;
constexpr int rules[] { 194, 248, 320, 372, 557 };
}

class Strip : public Module {
public:
    Strip(Ctx& c, const String& title, ConsoleTheme::Channel ch, int width, int onParam) : Module(c), name(title), channel(ch), on(onParam) { setSize(width, row::height); }
    void paint(Graphics& g) override {
        Module::paint(g);
        const auto& t = look(ctx);
        const Colour c = lit ? t.cap[channel] : mix(t.cap[channel].withMultipliedSaturation(0.5f), t.panel, 0.6f);
        g.setColour(juce::Colours::black.withAlpha(0.4f)); g.fillRoundedRectangle(Rect(7, 6, 6, 15), 1.5f);
        g.setColour(c); g.fillRoundedRectangle(Rect(7.5f, 6.5f, 5, 13.5f), 1.f);
        g.setColour(lit ? t.text : t.textDim.withMultipliedAlpha(0.75f));
        drawFit(g, name, Rect(18, 4, (float) getWidth() - 24, 19), t.font(13.f, Weight::Bold).withExtraKerningFactor(0.07f), juce::Justification::centredLeft);
        const float fade = lit ? 1.f : 0.55f;
        const auto run = ConsoleTheme::faderRun(slot);
        const float x = slot.getCentreX(), half = slot.getWidth() * 0.5f;
        auto tick = [&](float v, float length, float alpha) {
            const float y = run.getBottom() - v * run.getHeight() - 0.5f;
            g.setColour(t.textDim.withAlpha(alpha * fade)); g.fillRect(Rect(x - length, y, length - 5, 1)); g.fillRect(Rect(x + 5, y, length - 5, 1));
        };
        const int fine = ((int) marks.size() - 1) * between;
        if (g.clipRegionIntersects(slot.expanded(2).getSmallestIntegerContainer())) for (int i = 0; i <= fine; ++i) i % between == 0 ? tick((float) i / (float) fine, half, 0.65f) : tick((float) i / (float) fine, half * 0.62f, 0.32f);
        for (size_t i = 0; i < marks.size() && slot.getX() > 20; ++i)
            t.legend(g, marks[i], Rect(2, run.getBottom() - (float) i / (float) (marks.size() - 1) * run.getHeight() - 7, slot.getX() - 5, 14), t.textDim.withMultipliedAlpha(fade), 10.f, Weight::Medium, juce::Justification::centredRight);
    }
protected:
    Colour tint() const { return look(ctx).cap[channel]; }
    int state() const override { return on < 0 || isOn(ctx, on) ? 1 : 0; }
    // Scale marks from bottom to top, evenly spaced; numbers appear when there is room beside the fader.
    ParamWidget& fader(int x, int p, const String& legend, std::vector<const char*> scale, int finePerMark) {
        const Box at(x, row::fader, 34, row::faderH);
        slot = at.toFloat(); marks = std::move(scale); between = finePerMark;
        write(legend, { x - 4, row::caption, 42, 13 });
        return make<Fader>(at, p, tint(), true);
    }
    String name; ConsoleTheme::Channel channel; int on;
private:
    Rect slot; std::vector<const char*> marks; int between = 1;
};
const std::vector<const char*> kPercent { "0", "25", "50", "75", "100" };

// ---------------------------------------------------------------- oscillator
class OscStrip final : public Strip {
public:
    static constexpr int kWidth = 192;
    OscStrip(Ctx& c, int i) : Strip(c, String("OSC ") + String::charToString((juce::juce_wchar) ('A' + i)), (ConsoleTheme::Channel) i, kWidth, P::osc(i, P::OscOn)), o(i) {
        const auto& t = look(ctx);
        const Colour ch = tint(), plain = t.amber;
        const int x = 7, w = kWidth - 14;
        auto id = [i](int p) { return P::osc(i, p); };
        auto dims = [this](ParamWidget& p) -> ParamWidget& { channelWidgets.push_back(&p); return p; };

        dims(make<Choice>({ x, row::source, w, 20 }, id(P::OscTable), plain, true));
        make<WavetableView>({ x, row::window, w, row::windowH }, i, WavetableView::Style::Stack3D);
        dims(knob({ x, row::hero, 68, row::heroH }, id(P::OscPos), ch, "POSITION"));
        const auto side = cells({ x + 74, row::hero + 17, w - 74, 47 }, 2, 4);
        dims(make<Toggle>({ x + 74, row::hero, w - 74, 16 }, P::anew(i), t.amber, "RESTART"));
        dims(knob(side[0], id(P::OscPhase), plain));
        dims(knob(side[1], id(P::OscPhaseRand), plain, "RANDOM"));

        const int box = 31;
        for (int k = 0; k < 3; ++k) dims(make<Readout>({ x + k * (box + 3), row::tune + 13, box, 33 }, id(P::OscOctave + k), k == 0 ? "OCT" : (k == 1 ? "SEMI" : "FINE")));
        dims(knob({ x + 3 * (box + 3), row::tune, 42, 46 }, id(P::OscPitch), plain));
        dims(make<Toggle>({ x + w - box, row::tune + 13, box, 20 }, id(P::OscKeytrack), t.amber, "KEY"));
        write("TRACK", { x + w - box - 1, row::tune + 33, box + 2, 13 });

        const auto warp = cells({ x, row::warp, w, 64 }, 2, 8);
        for (int k = 0; k < 2; ++k) {
            dims(make<Choice>(warp[(size_t) k].withHeight(19), id(k == 0 ? P::OscWarp1 : P::OscWarp2), plain));
            warpAmount[k] = &knob(warp[(size_t) k].withTrimmedTop(20), id(k == 0 ? P::OscWarp1Amt : P::OscWarp2Amt), plain, k == 0 ? "WARP 1" : "WARP 2");
        }

        const auto uni = cells({ x, row::unison, w, 45 }, 4, 4);
        dims(make<Readout>(uni[0].withTrimmedTop(12), id(P::OscUnison)));
        for (int k = 0; k < 3; ++k) unison[k] = &knob(uni[(size_t) k + 1], id(P::OscDetune + k), plain);

        dims(make<Toggle>({ x, row::filter, 46, 20 }, id(P::OscFiltOn), t.amber, "FILTER"));
        auto filt = [this](ParamWidget& p) { filterWidgets.push_back(&p); };
        filt(make<Choice>({ x + 48, row::filter, 70, 20 }, id(P::OscFiltType), plain));
        filt(make<Readout>({ x + 120, row::filter, w - 120, 20 }, id(P::OscFiltKey), "KEY"));
        make<FilterView>({ x, 399, w, 67 }, i, plain);
        filt(knob({ x, 468, 84, 86 }, id(P::OscCutoff), ch));
        const auto top = cells({ x + 88, 468, w - 88, 43 }, 2, 2), low = cells({ x + 88, 511, w - 88, 43 }, 2, 2);
        filt(knob(top[0], id(P::OscRes), plain)); filt(knob(top[1], id(P::OscDrive), plain));
        filt(knob(low[0], id(P::OscVar), plain)); filt(knob(low[1], id(P::OscFiltMix), plain));

        for (const int y : row::rules) rule(y);
        dims(fader(x + 20, id(P::OscLevel), "LEVEL", kPercent, 5));
        write("BUS", { x + 64, row::caption, 46, 13 });
        dims(make<BusKeys>({ x + 64, row::fader, 46, row::busH }, id(P::OscRoute)));
        dims(knob({ x + 114, row::fader + 8, 64, 78 }, id(P::OscPan), plain));
        make<Toggle>({ x + 64, row::key, w - 64, row::keyH }, id(P::OscOn), ch, "ON");
    }
private:
    int state() const override {
        auto v = [this](int p) { return plainOf(ctx, P::osc(o, p)); };
        return (v(P::OscOn) >= 0.5f ? 1 : 0) | (v(P::OscFiltOn) >= 0.5f ? 2 : 0) | (v(P::OscWarp1) >= 0.5f ? 4 : 0) | (v(P::OscWarp2) >= 0.5f ? 8 : 0) | (v(P::OscUnison) >= 1.5f ? 16 : 0);
    }
    void apply(int s) override {
        lit = s & 1;
        for (auto* p : channelWidgets) p->setDimmed(! lit);
        for (auto* p : filterWidgets) p->setDimmed(! lit || ! (s & 2));
        warpAmount[0]->setDimmed(! lit || ! (s & 4)); warpAmount[1]->setDimmed(! lit || ! (s & 8));
        for (auto* p : unison) p->setDimmed(! lit || ! (s & 16));
    }
    const int o;
    std::vector<ParamWidget*> channelWidgets, filterWidgets;
    ParamWidget *warpAmount[2] {}, *unison[3] {};
};

// ---------------------------------------------------------------- sub and noise
class SlimStrip final : public Strip {
public:
    static constexpr int kWidth = 70;
    SlimStrip(Ctx& c, bool isNoise) : Strip(c, isNoise ? "NOISE" : "SUB", isNoise ? ConsoleTheme::ChNoise : ConsoleTheme::ChSub, kWidth, isNoise ? P::noise(P::NoiOn) : P::sub(P::SubOn)) {
        const auto& t = look(ctx);
        const Colour ch = tint(), plain = t.amber;
        const int x = 6, w = kWidth - 12;
        auto dims = [this](ParamWidget& p) { widgets.push_back(&p); };
        dims(make<Choice>({ x, row::source, w, 20 }, isNoise ? P::noise(P::NoiType) : P::sub(P::SubShape), plain));
        make<SourceWindow>({ x, row::window, w, row::windowH }, isNoise);
        std::vector<int> ids = isNoise ? std::vector<int> { P::noise(P::NoiTone), P::noise(P::NoiWidth), P::noise(P::NoiKeytrack), P::noise(P::NoiPan) }
                                       : std::vector<int> { P::sub(P::SubOctave), P::sub(P::SubSemi), P::sub(P::SubPan) };
        const std::vector<int> slots = isNoise ? std::vector<int> { row::hero, 233, 340, 447 } : std::vector<int> { row::hero, 287, 447 };
        for (size_t i = 0; i < ids.size(); ++i) dims(knob({ x, slots[i], w, i == 0 ? row::heroH : 66 }, ids[i], i == 0 ? ch : plain, ids[i] == P::sub(P::SubSemi) ? "SEMI" : ""));
        if (! isNoise) dims(make<Toggle>({ x, 388, w, 20 }, P::anew(kNumOsc), t.amber, "RESTART"));
        rule(row::rules[0]); rule(row::rules[4]);
        dims(fader(x - 4, isNoise ? P::noise(P::NoiLevel) : P::sub(P::SubLevel), "LEVEL", kPercent, 5));
        write("BUS", { x + 33, row::caption, 26, 13 });
        dims(make<BusKeys>({ x + 33, row::fader, 26, row::busH }, isNoise ? P::noise(P::NoiRoute) : P::sub(P::SubRoute)));
        make<Toggle>({ x + 33, row::key, 26, row::keyH }, on, ch, "ON");
    }
private:
    void apply(int s) override { lit = s != 0; for (auto* p : widgets) p->setDimmed(! lit); }
    std::vector<ParamWidget*> widgets;
};

// ---------------------------------------------------------------- filter bus
class FilterStrip final : public Strip {
public:
    static constexpr int kWidth = 136;
    explicit FilterStrip(Ctx& c) : Strip(c, "FILTER BUS", ConsoleTheme::ChFilter, kWidth, P::filt(P::FltOn)) {
        const auto& t = look(ctx);
        const Colour ch = tint(), plain = t.amber;
        const int x = 7, w = kWidth - 14;
        auto dims = [this](ParamWidget& p) { widgets.push_back(&p); };
        dims(make<Choice>({ x, row::source, w, 20 }, P::filt(P::FltType), plain));
        make<FilterView>({ x, row::window, w, row::windowH }, FilterView::Main, plain);
        dims(knob({ x, row::hero + 4, w, 118 }, P::filt(P::FltCutoff), ch));
        dims(knob({ x, 264, w, 92 }, P::filt(P::FltRes), ch));
        const auto low = cells({ x, 388, w, 66 }, 2, 4);
        dims(knob(low[0], P::filt(P::FltDrive), plain)); dims(knob(low[1], P::filt(P::FltVar), plain));
        dims(knob({ x + 31, 474, 60, 66 }, P::filt(P::FltKey), plain));
        rule(row::rules[3]); rule(row::rules[4]);
        dims(fader(x + 20, P::filt(P::FltMix), "MIX", kPercent, 5));
        write("INPUTS", { x + 64, row::caption, w - 64, 13 }, juce::Justification::centredLeft);
        make<BusInputs>({ x + 64, row::fader, w - 64, row::busH });
        make<Toggle>({ x + 64, row::key, w - 64, row::keyH }, on, ch, "ON");
    }
private:
    void apply(int s) override { lit = s != 0; for (auto* p : widgets) p->setDimmed(! lit); }
    std::vector<ParamWidget*> widgets;
};

// ---------------------------------------------------------------- effects chain and master output; stays on every page
class MasterStrip final : public Strip {
public:
    static constexpr int kWidth = 118;
    explicit MasterStrip(Ctx& c) : Strip(c, "MASTER", ConsoleTheme::ChMaster, kWidth, -1) {
        const int x = 6, w = kWidth - 12;
        make<ScopeView>({ x, row::source, w, row::window + row::windowH - row::source }, ScopeView::Mode::Wave, look(ctx).amber);
        write("FX CHAIN", { x, row::hero, w, 14 });
        chain = &make<FxOrderList>({ x, row::hero + 15, w, 14 * 29 }, true);
        chain->addMouseListener(this, false);
        rule(row::rules[4]);
        fader(x + 20, P::glo(P::GloVolume), "VOLUME", { "-60", "-48", "-36", "-24", "-12", "0", "+12" }, 2);
        write("OUT", { x + 58, row::caption, w - 58, 13 });
        make<MeterView>({ x + 68, row::fader, 28, row::key - row::fader - 6 }, true);
        make<Toggle>({ x + 58, row::key, w - 58, row::keyH }, P::glo(P::GloLimiter), look(ctx).amber, "LIMIT");
    }
    ~MasterStrip() override { chain->removeMouseListener(this); }
    std::function<void()> onOpenRack;                       // double-click on an effect's name
    void mouseDoubleClick(const juce::MouseEvent& e) override { if (e.eventComponent == chain && e.x > 26 && onOpenRack) onOpenRack(); }
private:
    FxOrderList* chain = nullptr;
};

// ================================================================ pages
class MixPage final : public juce::Component {
public:
    explicit MixPage(Ctx& c) : a(c, 0), b(c, 1), cc(c, 2), sub(c, false), noise(c, true), filter(c) {
        int x = 0;
        for (juce::Component* s : { (juce::Component*) &a, (juce::Component*) &b, (juce::Component*) &cc, (juce::Component*) &sub, (juce::Component*) &noise, (juce::Component*) &filter }) {
            addAndMakeVisible(s); s->setTopLeftPosition(x, 0); x += s->getWidth() + 3;
        }
        setSize(x - 3, row::height);
    }
private:
    OscStrip a, b, cc; SlimStrip sub, noise; FilterStrip filter;
};

// One effect in the rack: its place in the chain, its controls and, where it helps, its response curve.
class RackUnit final : public juce::Component, private juce::ChangeListener, private FrameClock::Listener {
public:
    static constexpr int kGutter = 22;
    RackUnit(Ctx& c, int u) : ctx(c), unit(u), panel(c, u) {
        addAndMakeVisible(panel);
        panel.setMaxDial(38);                       // the units stand in one rack, so their dials should match
        panel.addMouseListener(this, true);
        if (u == P::FxEq) view = std::make_unique<EqView>(c);
        if (P::fxKind(u) == P::FxFilter) view = std::make_unique<FilterView>(c, FilterView::whichFx(u), look(c).amber);
        if (u == P::FxMouth) view = std::make_unique<MouthShapes>(c, look(c).amber);
        if (view) addAndMakeVisible(*view);
        ctx.selection.addChangeListener(this); ctx.clock.add(this);
    }
    ~RackUnit() override { ctx.clock.remove(this); ctx.selection.removeChangeListener(this); }
    void place(int position, Box at) { if (position != pos) { pos = position; repaint(); } setBounds(at); }
    void resized() override {
        auto r = getLocalBounds().withTrimmedLeft(kGutter);
        if (view) { view->setBounds(r.removeFromRight(unit == P::FxEq ? 196 : (unit == P::FxMouth ? 180 : 150)).reduced(0, 6).withTrimmedRight(6)); }
        panel.setBounds(r);
    }
    void paint(Graphics& g) override {
        const auto& t = look(ctx);
        const auto all = getLocalBounds().toFloat();
        t.plate(g, all, on);
        ConsoleTheme::groove(g, Rect((float) kGutter - 1, 5, 1, all.getHeight() - 10));
        if (ctx.selection.fxUnit() == unit) { g.setColour(t.bone); g.fillRoundedRectangle(Rect(4, 6, 14, 18), 2.f); }
        t.legend(g, String(pos + 1), Rect(2, 6, 18, 18), ctx.selection.fxUnit() == unit ? t.ink : t.textDim, 11.f, Weight::Bold);
    }
    void mouseDown(const juce::MouseEvent&) override { ctx.selection.setFxUnit(unit); }
private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }
    void frame() override { if (const bool o = isOn(ctx, P::fx(unit, P::FxOn)); o != on) { on = o; repaint(); } }
    Ctx& ctx; const int unit; FxPanel panel; std::unique_ptr<juce::Component> view; int pos = 0; bool on = true;
};

class FxPage final : public juce::Component, private juce::ChangeListener {
public:
    FxPage(Ctx& c, int width) : ctx(c) {
        for (int u = 0; u < P::kNumFx; ++u) { units.push_back(std::make_unique<RackUnit>(c, u)); addAndMakeVisible(*units.back()); }
        ctx.proc.structureChanged.addChangeListener(this);
        setSize(width, row::height);
    }
    ~FxPage() override { ctx.proc.structureChanged.removeChangeListener(this); }
    void resized() override { arrange(); }
private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { arrange(); }
    void arrange() {
        const auto& order = ctx.proc.fxOrder();
        constexpr int gap = 3, per = (P::kNumFx + 1) / 2;
        const auto racks = cells(getLocalBounds(), 2, gap);
        for (int side = 0; side < 2; ++side) {
            const int rows = std::min(per, P::kNumFx - side * per);
            auto weight = [&](int i) { const int u = order[(size_t) (side * per + i)]; return u == P::FxEq || u == P::FxGrind ? 1.55f : 1.f; };       // these need two rows of dials
            float total = 0; for (int i = 0; i < rows; ++i) total += weight(i);
            const auto r = racks[(size_t) side];
            const float room = (float) (r.getHeight() - gap * (rows - 1));
            float y = 0;
            for (int i = 0; i < rows; ++i) {
                const float h = room * weight(i) / total;
                const int y0 = juce::roundToInt(y), y1 = juce::roundToInt(y + h);
                units[(size_t) order[(size_t) (side * per + i)]]->place(side * per + i, { r.getX(), r.getY() + y0, r.getWidth(), y1 - y0 });
                y += h + gap;
            }
        }
    }
    Ctx& ctx; std::vector<std::unique_ptr<RackUnit>> units;
};

class MatrixModule final : public Module {
public:
    MatrixModule(Ctx& c, int w, int h) : Module(c) {
        setSize(w, h);
        write("MODULATION MATRIX", { 10, 5, 200, 18 }, juce::Justification::centredLeft, 12.f, true);
        make<MatrixView>({ 8, 28, w - 16, 20 + 15 * 26 });
    }
};

class ArpModule final : public Module {
public:
    ArpModule(Ctx& c, int w, int h) : Module(c) {
        setSize(w, h);
        const auto& t = look(ctx);
        const Colour plain = t.amber;
        make<Toggle>({ 10, 7, 20, 20 }, P::arp(P::ArpOn), t.amber);
        write("ARPEGGIATOR", { 36, 7, 110, 20 }, juce::Justification::centredLeft, 12.f, true);
        auto dims = [this](ParamWidget& p) -> ParamWidget& { widgets.push_back(&p); return p; };
        dims(make<Choice>({ 150, 7, 130, 20 }, P::arp(P::ArpModeP), plain, true));
        dims(make<Choice>({ 288, 7, 96, 20 }, P::arp(P::ArpDiv), plain, true));
        dims(make<Toggle>({ 392, 7, 52, 20 }, P::arp(P::ArpLatch), t.amber, "LATCH"));
        dims(make<Toggle>({ 448, 7, 64, 20 }, P::arp(P::ArpPattern), t.amber, "PATTERN"));
        const auto top = cells({ 10, 54, 208, 66 }, 4, 4);
        dims(knob(top[0], P::arp(P::ArpGate), plain)); dims(knob(top[1], P::arp(P::ArpSwing), plain));
        dims(knob(top[2], P::arp(P::ArpChance), plain)); steps.push_back(&knob(top[3], P::arp(P::ArpVelAmt), plain));
        const auto low = cells({ 10, 142, 208, 36 }, 3, 6);
        dims(make<Readout>(low[0], P::arp(P::ArpOctaves), "OCTAVES")); dims(make<Readout>(low[1], P::arp(P::ArpTranspose), "TRANSPOSE")); steps.push_back(&make<Readout>(low[2], P::arp(P::ArpLength)));
        grid = &make<ArpView>({ 228, 34, w - 238, h - 42 });
    }
private:
    int state() const override { return (isOn(ctx, P::arp(P::ArpOn)) ? 1 : 0) | (isOn(ctx, P::arp(P::ArpPattern)) ? 2 : 0); }
    void apply(int s) override { lit = s & 1; for (auto* p : widgets) p->setDimmed(! lit); for (auto* p : steps) p->setDimmed(s != 3); }
    std::vector<ParamWidget*> widgets, steps; ArpView* grid = nullptr;
};

class GlobalModule final : public Module {
public:
    GlobalModule(Ctx& c, int width, int height) : Module(c) {
        setSize(width, height);
        const auto& t = look(ctx);
        const Colour plain = t.amber;
        write("GLOBAL", { 10, 5, 110, 18 }, juce::Justification::centredLeft, 12.f, true);
        auto g = [](int p) { return P::glo(p); };
        // one baseline: windows sit on the same line as the knobs' legends
        const int k = 22, kh = 62, y = 48, h = 36;
        auto choice = [&](int x, int w, int p, const String& legend) { make<Choice>({ x, y, w, h - 13 }, p, plain); write(legend, { x, y + h - 13, w, 13 }); };
        choice(10, 98, g(P::GloVoiceMode), "VOICE MODE");
        make<Readout>({ 114, y, 62, h }, g(P::GloPolyphony), "POLYPHONY");
        make<Toggle>({ 114, 22, 62, 20 }, P::gloMore(P::GmVary), plain, "VARY");
        knob({ 202, k, 62, kh }, g(P::GloGlide), plain);
        choice(270, 104, g(P::GloGlideMode), "GLIDE MODE");
        make<Readout>({ 400, y, 58, h }, g(P::GloBendUp), "BEND UP"); make<Readout>({ 464, y, 58, h }, g(P::GloBendDown), "BEND DOWN");
        knob({ 532, k, 62, kh }, g(P::GloVelSens), plain, "VELOCITY");
        knob({ 620, k, 62, kh }, g(P::GloTune), plain);
        make<Readout>({ 692, y, 66, h }, g(P::GloTranspose), "TRANSPOSE");
        knob({ 768, k, 72, kh }, g(P::GloPitch), plain);
        for (const int x : { 188, 386, 606 }) grooves.push_back({ x, 28, 1, 52 });
    }
};

class StepsPage final : public juce::Component {
public:
    StepsPage(Ctx& c, int width) : theme(look(c)), steps(c, look(c).amber) {
        addAndMakeVisible(steps); setSize(width, row::height); steps.setBounds(getLocalBounds().withTrimmedTop(26).reduced(12, 10));
    }
    void paint(Graphics& g) override {
        const auto& t = theme; t.plate(g, getLocalBounds().toFloat(), true);
        t.legend(g, "STEP PATTERNS", Rect(12, 8, 300, 18), t.text, 12.f, Weight::Bold, juce::Justification::centredLeft);
    }
private:
    const ConsoleTheme& theme; StepsPanel steps;
};

class StrikePage final : public juce::Component {
public:
    StrikePage(Ctx& c, int width) : theme(look(c)), strike(c, look(c).amber) {
        addAndMakeVisible(strike); setSize(width, row::height); strike.setBounds(getLocalBounds().reduced(14, 12));
    }
    void paint(Graphics& g) override { theme.plate(g, getLocalBounds().toFloat(), true); }
private:
    const ConsoleTheme& theme; StrikePanel strike;
};

class PatchPage final : public juce::Component {
public:
    PatchPage(Ctx& c, int width) : matrix(c, width, 446), arp(c, width, 206), global(c, width, 88) {
        int y = 0;
        for (juce::Component* m : { (juce::Component*) &matrix, (juce::Component*) &arp, (juce::Component*) &global }) { addAndMakeVisible(m); m->setTopLeftPosition(0, y); y += m->getHeight() + 3; }
        setSize(width, row::height);
    }
private:
    MatrixModule matrix; ArpModule arp; GlobalModule global;
};

// ================================================================ modulation section
class ModSection final : public Module, private juce::ChangeListener {
public:
    static constexpr int kWidth = 270, kHeight = 804;
    explicit ModSection(Ctx& c) : Module(c) {
        setSize(kWidth, kHeight);
        const int x = 8, w = kWidth - 16;
        const auto& t = look(ctx);
        const auto left = juce::Justification::centredLeft;

        write("ENVELOPE 1", { x + 1, 5, 160, 18 }, left, 12.f, true);
        auto r = cells({ x, 26, w, 22 }, kNumEnv, 4);
        for (int i = 0; i < kNumEnv; ++i) make<ModChip>(r[(size_t) i], SrcEnv1 + i).onClick = [this, i] { showEnv(i); };
        envView = &make<EnvView>({ x, 54, w, 118 }, 0);
        const auto e = cells({ x, 176, w, 50 }, 6, 0);
        for (int i = 0; i < 6; ++i) envKnobs[i] = &knob(e[(size_t) i], P::env(0, i), t.amber);

        rule(233);
        write("LFO 1", { x + 1, 239, 90, 18 }, left, 12.f, true);
        write("AMPLIFIER", { x + w - 90, 6, 89, 18 }, juce::Justification::centredRight);
        sync = &make<Toggle>({ x + 112, 238, 46, 20 }, P::lfo(0, P::LfoSync), t.amber, "SYNC");
        mode = &make<Choice>({ x + 162, 238, w - 162, 20 }, P::lfo(0, P::LfoModeP), t.amber);
        for (int i = 0; i < kNumLfo; ++i) {
            r = cells({ x, 262 + (i / 4) * 25, w, 22 }, 4, 4);
            make<ModChip>(r[(size_t) (i % 4)], SrcLfo1 + i).onClick = [this, i] { showLfo(i); };
        }
        lfoView = &make<LfoView>({ x, 315, w, 118 }, 0);
        const auto l = cells({ x, 437, w, 50 }, 5, 0);
        rate = &make<RateKnob>(l[0], P::lfo(0, P::LfoRate), P::lfo(0, P::LfoDiv), P::lfo(0, P::LfoSync), t.amber);
        const int order[] { P::LfoPhase, P::LfoDelay, P::LfoRise, P::LfoSmooth };
        for (int i = 0; i < 4; ++i) lfoKnobs[i] = &knob(l[(size_t) i + 1], P::lfo(0, order[i]), t.amber);

        rule(494);
        write("PERFORMANCE", { x + 1, 498, 120, 16 }, left, 12.f, true);
        for (int i = 0; i < 8; ++i) { r = cells({ x, 517 + (i / 4) * 25, w, 22 }, 4, 4); make<ModChip>(r[(size_t) (i % 4)], SrcVelocity + i); }

        rule(572);
        write("MACROS", { x + 1, 576, 120, 16 }, left, 12.f, true);
        for (int i = 0; i < kNumMacro; ++i) { r = cells({ x, 595 + (i / 4) * 104, w, 100 }, 4, 4); make<MacroKnob>(r[(size_t) (i % 4)], i); }

        ctx.selection.addChangeListener(this);
        follow();
    }
    ~ModSection() override { ctx.selection.removeChangeListener(this); }
private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { follow(); }
    void follow() {                                             // the editors show whatever source was picked last, wherever it was picked
        const int s = ctx.selection.source();
        if (s >= SrcEnv1 && s <= SrcEnv4) showEnv(s - SrcEnv1);
        if (s >= SrcLfo1 && s <= SrcLfo8) showLfo(s - SrcLfo1);
    }
    void showEnv(int i) {
        if (i == envShown) return;
        envShown = i; envView->setEnv(i);
        for (int k = 0; k < 6; ++k) envKnobs[k]->setParam(P::env(i, k));
        legends[0].text = "ENVELOPE " + String(i + 1); legends[2].text = i == 0 ? "AMPLIFIER" : "";
        repaint();
    }
    void showLfo(int i) {
        if (i == lfoShown) return;
        lfoShown = i; lfoView->setLfo(i);
        sync->setParam(P::lfo(i, P::LfoSync)); mode->setParam(P::lfo(i, P::LfoModeP));
        rate->setParams(P::lfo(i, P::LfoRate), P::lfo(i, P::LfoDiv), P::lfo(i, P::LfoSync));
        const int order[] { P::LfoPhase, P::LfoDelay, P::LfoRise, P::LfoSmooth };
        for (int k = 0; k < 4; ++k) lfoKnobs[k]->setParam(P::lfo(i, order[k]));
        legends[1].text = "LFO " + String(i + 1);
        repaint();
    }
    int envShown = 0, lfoShown = 0;
    EnvView* envView = nullptr; LfoView* lfoView = nullptr; RateKnob* rate = nullptr; ParamWidget *sync = nullptr, *mode = nullptr;
    Knob *envKnobs[6] {}, *lfoKnobs[4] {};
};

// ================================================================ the desk
class ConsoleLayout final : public Layout {
public:
    static constexpr int kWidth = 1280, kHeight = 860;
    explicit ConsoleLayout(Ctx& c)
        : Layout(c), tabs(c, { "MIX", "STRIKE", "FX", "STEPS", "PATCHBAY" }), presets(c), switcher(c), mixPage(c), master(c), mod(c),
          strikePage(c, mixPage.getWidth()), fxPage(c, mixPage.getWidth()), stepsPage(c, mixPage.getWidth()), patchPage(c, mixPage.getWidth()), keys(c, true) {
        for (juce::Component* x : { (juce::Component*) &tabs, (juce::Component*) &presets, (juce::Component*) &switcher, (juce::Component*) &mixPage, (juce::Component*) &master, (juce::Component*) &mod, (juce::Component*) &keys })
            addAndMakeVisible(x);
        addChildComponent(strikePage); addChildComponent(fxPage); addChildComponent(stepsPage); addChildComponent(patchPage);
        master.onOpenRack = [this] { tabs.select(2); };
        tabs.onChange = [this](int i) { mixPage.setVisible(i == 0); strikePage.setVisible(i == 1); fxPage.setVisible(i == 2); stepsPage.setVisible(i == 3); patchPage.setVisible(i == 4); };
    }
    void resized() override {
        const int top = 48, left = 8;
        for (juce::Component* p : { (juce::Component*) &mixPage, (juce::Component*) &strikePage, (juce::Component*) &fxPage, (juce::Component*) &stepsPage, (juce::Component*) &patchPage }) p->setTopLeftPosition(left, top);
        master.setTopLeftPosition(mixPage.getRight() + 3, top);
        mod.setTopLeftPosition(getWidth() - 8 - ModSection::kWidth, top);
        const int right = mod.getX();
        keys.setBounds(left, top + row::height + 6, master.getRight() - left, kHeight - top - row::height - 14);
        tabs.setBounds(150, 9, 316, 30);
        presets.setBounds(476, 10, master.getRight() - 476, 28);
        switcher.setBounds(right + ModSection::kWidth - 150, 12, 150, 24);
    }
    void paint(Graphics& g) override {
        Layout::paint(g);
        const auto& t = look(ctx);
        g.setColour(t.text);
        drawFit(g, "ICHOR", Rect(20, 9, 120, 30), t.font(21.f, Weight::Bold).withExtraKerningFactor(0.22f), juce::Justification::centredLeft);
    }
    juce::StringArray pages() const override { return { "Mix", "Strike", "FX", "Steps", "Patchbay" }; }
    void showPage(int i) override { tabs.select(i); }
private:
    Tabs tabs; PresetBar presets; LayoutSwitcher switcher;
    MixPage mixPage; MasterStrip master; ModSection mod; StrikePage strikePage; FxPage fxPage; StepsPage stepsPage; PatchPage patchPage; KeyboardStrip keys;
};

} // namespace

LayoutInfo consoleLayout() {
    return { "Console", "A mixing desk: one strip per source, faders in a row", ConsoleLayout::kWidth, ConsoleLayout::kHeight,
             [] { return std::unique_ptr<Theme>(std::make_unique<ConsoleTheme>()); }, [](Ctx& c) { return std::unique_ptr<Layout>(std::make_unique<ConsoleLayout>(c)); } };
}

} // namespace ui
