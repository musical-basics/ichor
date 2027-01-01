// Layout 1, "Classic": the workstation. One page per job, and the modulation dock and keyboard never leave the screen.
//
//   1240 x 832     header 40 | page 500 | dock 206 | keyboard 66
//
// Two ideas carry the look. A signal rail runs down the left of every voice: the power buttons sit on it as nodes, so an oscillator's own
// filter hangs from its oscillator and nothing else. And every dial is a drop on a hairline scale whose tip points at the value.
#include "ui/Layout.h"
#include "ui/kit/Controls.h"
#include "ui/kit/ControlsDetail.h"
#include "ui/kit/Displays.h"

namespace ui {
namespace {

using namespace ichor;
using juce::Colour;
using juce::Graphics;
using juce::Path;
using juce::PathStrokeType;
using juce::String;
using Just = juce::Justification;
using Rect = juce::Rectangle<float>;
using Area = juce::Rectangle<int>;
using Pt = juce::Point<float>;

constexpr float kPi = juce::MathConstants<float>::pi;
constexpr float kSweepFrom = kPi * 1.25f, kSweepTo = kPi * 2.75f;      // 270 degrees, clockwise from 12 o'clock

// ==================================================================================================================== theme

Path arc(Pt c, float radius, float from, float to, float thickness) {
    Path p, out;
    p.addCentredArc(c.x, c.y, radius, radius, 0, from, to, true);
    PathStrokeType(thickness, PathStrokeType::curved, PathStrokeType::butt).createStrokedPath(out, p);
    return out;
}
Pt onCircle(Pt c, float angle, float radius) { return c + Pt(std::sin(angle), -std::cos(angle)) * radius; }

// A drop whose tip points up from the origin. `tip` is its reach, `body` the radius of the round part.
Path dropPath(float body, float tip) {
    const float open = std::acos(juce::jlimit(0.1f, 0.98f, body / tip));       // where straight flanks would touch the body
    const float a = open * 1.06f;
    const Pt right = onCircle({}, a, body);
    const float soft = tip * 0.10f;                                            // rounds the very tip
    Path p;
    p.startNewSubPath(right);
    p.addCentredArc(0, 0, body, body, 0, a, 2 * kPi - a);
    p.quadraticTo(-body * 0.30f, -tip * 0.76f, -soft, -tip + soft * 0.8f);
    p.quadraticTo(0, -tip - soft * 0.5f, soft, -tip + soft * 0.8f);
    p.quadraticTo(body * 0.30f, -tip * 0.76f, right.x, right.y);
    p.closeSubPath();
    return p;
}

class ClassicTheme final : public Theme {
public:
    ClassicTheme() {
        bg = Colour(0xff0b1321); panel = Colour(0xff101b2d); raised = Colour(0xff1c2a42); line = Colour(0xff2c3d5a);
        text = Colour(0xffe9eef7); textDim = Colour(0xff92a1bb); accent = Colour(0xff8fa8f8); warn = Colour(0xffff6b57);
        display = Colour(0xff070d18); grid = Colour(0xff18243a);
        osc = { Colour(0xff62c4f5), Colour(0xffeaa348), Colour(0xffef7d9d) };       // ice, brass, rose
        sub = noise = Colour(0xffa9b9d2); filter = Colour(0xffdbe5f5); fx = Colour(0xff97a9fa);
        env = Colour(0xffe3df6e); lfo = Colour(0xff5fdcae); macro = Colour(0xffcf8ff0); other = Colour(0xffa9b9d2);
        corner = 3; stroke = 1;
    }

    juce::Font font(float size, Weight w) const override {
        if (w == Weight::Medium || w == Weight::Bold) return juce::Font(juce::FontOptions("DIN Alternate", "Bold", size).withPointHeight(size * 1.06f));
        return juce::Font(juce::FontOptions("Avenir Next", w == Weight::Light ? "Regular" : "Medium", size).withPointHeight(size));
    }
    juce::Font numberFont(float size) const override { return juce::Font(juce::FontOptions("DIN Alternate", "Bold", size).withPointHeight(size * 1.08f)); }

    Colour off(Colour c) const { return c.interpolatedWith(textDim, 0.65f).interpolatedWith(bg, 0.58f); }

    void paintPanel(Graphics& g, Rect r, Colour tint) const override {
        if (tint == fx) return;                   // FX units stand in the rack between hairlines, without a box
        g.setColour(panel); g.fillRoundedRectangle(r, corner);
        g.setColour(line); g.drawRoundedRectangle(r.reduced(0.5f), corner, 1);
    }
    void paintDisplay(Graphics& g, Rect r) const override {
        g.setColour(display); g.fillRoundedRectangle(r, corner);
        g.setColour(line.withMultipliedAlpha(0.38f)); g.drawRoundedRectangle(r.reduced(0.5f), corner, 1);
    }

    void paintKnob(Graphics& g, Rect r, const KnobState& s) const override {
        const float d = juce::jmin(r.getWidth(), r.getHeight());
        if (d < 8) return;
        const Pt c = r.getCentre();
        const bool hot = s.hover || s.dragging;
        const float lane = juce::jlimit(2.f, 5.f, d * 0.072f);                      // modulation depth, outside the scale
        const float w = juce::jlimit(1.8f, 3.2f, d * 0.05f);
        const float rs = d * 0.5f - 0.5f - lane - 1.f - w * 0.5f;                   // the scale
        const float tip = rs - w * 0.5f - juce::jlimit(1.f, 2.2f, d * 0.03f), body = tip * 0.70f;
        const auto angle = [](float v) { return kSweepFrom + (kSweepTo - kSweepFrom) * juce::jlimit(0.f, 1.f, v); };
        const Colour tint = s.enabled ? s.colour : off(s.colour);
        const Colour scale = line.brighter(s.enabled ? 0.25f : 0.f).withMultipliedAlpha(s.enabled ? 1.f : 0.6f);

        if (s.dropTarget) {
            g.setColour(s.colour.withAlpha(0.20f)); g.fillEllipse(Rect(rs * 2, rs * 2).withCentre(c));
            g.setColour(s.colour); g.fillPath(arc(c, d * 0.5f - 1.2f, kSweepFrom, kSweepTo, 1.8f));
        }

        // scale: a hairline with end marks, plus tenths once there is room for them
        g.setColour(scale); g.fillPath(arc(c, rs, kSweepFrom, kSweepTo, 1.f));
        const int marks = d >= 54 ? 10 : (s.bipolar ? 2 : 1);
        for (int i = 0; i <= marks; ++i) {
            const float a = angle((float) i / (float) marks), in = w * 0.5f + ((i == 0 || i == marks || i * 2 == marks) ? 1.8f : 0.8f);
            g.drawLine({ onCircle(c, a, rs - in), onCircle(c, a, rs + w * 0.5f) }, 1.f);
        }
        const float from = s.bipolar ? 0.5f : 0.f, lo = angle(juce::jmin(from, s.value)), hi = angle(juce::jmax(from, s.value));
        if (hi - lo > 0.012f) { g.setColour(tint); g.fillPath(arc(c, rs, lo, hi, w)); }

        if (const int n = juce::jmin(3, (int) s.arcs.size()); n > 0) {
            const float pitch = juce::jmin(lane / (float) n, juce::jmax(2.2f, lane * 0.55f));
            for (int i = 0; i < n; ++i) {
                const auto& m = s.arcs[(size_t) i];
                const float a = juce::jlimit(0.f, 1.f, m.bipolar ? s.value - std::abs(m.depth) : juce::jmin(s.value, s.value + m.depth));
                const float b = juce::jlimit(0.f, 1.f, m.bipolar ? s.value + std::abs(m.depth) : juce::jmax(s.value, s.value + m.depth));
                const float mid = (a + b) * 0.5f, half = juce::jmax(0.01f, (b - a) * 0.5f);
                g.setColour(s.enabled ? m.colour : off(m.colour));
                g.fillPath(arc(c, rs + w * 0.5f + 1.f + pitch * ((float) i + 0.5f), angle(mid - half), angle(mid + half), juce::jlimit(1.1f, 2.4f, pitch * 0.78f)));
            }
        }

        // the drop
        const float at = angle(s.value);
        const auto turn = juce::AffineTransform::rotation(at).translated(c);
        const Path drop = dropPath(body, tip);
        const Colour cap = raised.interpolatedWith(text, s.enabled ? (hot ? 0.24f : 0.12f) : 0.f);
        g.setColour(cap); g.fillPath(drop, turn);
        g.setColour(s.enabled ? cap.interpolatedWith(text, 0.22f) : line.withMultipliedAlpha(0.7f)); g.strokePath(drop, PathStrokeType(1.f), turn);
        g.setColour(s.enabled ? (s.dragging ? tint.brighter(0.4f) : text) : textDim.withMultipliedAlpha(0.55f));
        Path mark; mark.startNewSubPath(onCircle(c, at, body * 0.50f)); mark.lineTo(onCircle(c, at, tip * 0.90f));
        g.strokePath(mark, PathStrokeType(juce::jlimit(1.5f, 2.6f, d * 0.038f), PathStrokeType::curved, PathStrokeType::rounded));

        if (s.modulated && s.enabled) {
            const Pt p = onCircle(c, angle(s.live), rs);
            const float rd = w * 0.5f + 0.8f;
            g.setColour(bg); g.fillEllipse(Rect((rd + 1.2f) * 2, (rd + 1.2f) * 2).withCentre(p));
            g.setColour(text); g.fillEllipse(Rect(rd * 2, rd * 2).withCentre(p));
        }
    }

    void paintFader(Graphics& g, Rect r, const KnobState& s, bool vertical) const override {
        if (vertical) { Theme::paintFader(g, r, s, vertical); return; }
        const float y = r.getCentreY(), x0 = r.getX() + 4, w = r.getWidth() - 8;
        const auto pos = [&](float v) { return x0 + juce::jlimit(0.f, 1.f, v) * w; };
        const Colour tint = s.enabled ? s.colour : off(s.colour);
        if (s.dropTarget) { g.setColour(s.colour.withAlpha(0.2f)); g.fillRoundedRectangle(r, corner); }
        g.setColour(line.brighter(s.enabled ? 0.25f : 0.f)); g.fillRect(Rect(x0, y - 0.5f, w, 1));
        for (const float v : { 0.f, 0.5f, 1.f }) g.fillRect(Rect(pos(v) - 0.5f, y - (v == 0.5f ? 4.f : 2.5f), 1, v == 0.5f ? 8.f : 5.f));
        const float a = pos(s.bipolar ? 0.5f : 0.f), b = pos(s.value);
        g.setColour(tint); g.fillRect(Rect(juce::jmin(a, b), y - 1.5f, std::abs(b - a), 3));
        for (int i = 0; i < juce::jmin(3, (int) s.arcs.size()); ++i) {
            const auto& m = s.arcs[(size_t) i];
            const float lo = pos(m.bipolar ? s.value - std::abs(m.depth) : juce::jmin(s.value, s.value + m.depth)), hi = pos(m.bipolar ? s.value + std::abs(m.depth) : juce::jmax(s.value, s.value + m.depth));
            g.setColour(m.colour); g.fillRect(Rect(lo, y - 5.f - 2.4f * (float) i, juce::jmax(2.f, hi - lo), 1.6f));
        }
        const float h = juce::jlimit(9.f, 15.f, r.getHeight() * 0.68f);
        g.setColour(bg); g.fillRect(Rect(6, h + 2).withCentre({ b, y }));
        g.setColour(! s.enabled ? textDim.withMultipliedAlpha(0.5f) : (s.hover || s.dragging ? text.brighter() : text)); g.fillRect(Rect(3, h).withCentre({ b, y }));
        if (s.modulated && s.enabled) { g.setColour(text); g.fillEllipse(Rect(5, 5).withCentre({ pos(s.live), y })); }
    }

    float faderTravel(Rect r, bool vertical) const override { return vertical ? Theme::faderTravel(r, vertical) : r.getWidth() - 8; }

    void paintToggle(Graphics& g, Rect r, const String& label, bool on, bool hover, Colour tint) const override {
        if (label.isEmpty()) {                    // a node on the signal rail
            const float d = juce::jmin(r.getWidth(), r.getHeight(), 20.f);
            const Rect disc = Rect(d - 1, d - 1).withCentre(r.getCentre());
            g.setColour(on ? (hover ? tint.brighter(0.2f) : tint) : (hover ? raised : bg)); g.fillEllipse(disc);
            if (! on) { g.setColour(hover ? textDim : line.brighter(0.35f)); g.drawEllipse(disc.reduced(0.5f), 1.2f); }
            paintIcon(g, Icon::Power, disc.reduced(d * 0.24f), on ? bg : (hover ? text : textDim));
            return;
        }
        r = r.reduced(0.5f);
        g.setColour(on ? raised.interpolatedWith(tint, hover ? 0.36f : 0.24f) : raised.withMultipliedAlpha(hover ? 1.f : 0.55f)); g.fillRoundedRectangle(r, corner);
        if (on) { g.setColour(tint); g.fillRect(r.reduced(corner, 0).removeFromBottom(2)); }
        g.setColour(on ? text.interpolatedWith(tint, 0.35f) : (hover ? text : textDim));
        detail::drawFit(g, label, r.reduced(3, 0), font(textSize(r), Weight::Medium), Just::centred);
    }
    void paintButton(Graphics& g, Rect r, const String& label, bool active, bool hover, Colour tint) const override {
        r = r.reduced(0.5f);
        g.setColour(active ? (hover ? tint.brighter(0.15f) : tint) : raised.brighter(hover ? 0.12f : 0.f)); g.fillRoundedRectangle(r, corner);
        g.setColour(active ? bg : text);
        detail::drawFit(g, label, r.reduced(juce::jmin(6.f, r.getWidth() * 0.08f), 0), font(textSize(r), Weight::Medium), Just::centred);
    }
    void paintChoice(Graphics& g, Rect r, const String& label, bool hover, Colour tint) const override {
        g.setColour(raised.withMultipliedAlpha(hover ? 1.f : 0.62f)); g.fillRoundedRectangle(r, corner);
        if (hover) { g.setColour(tint.withAlpha(0.8f)); g.fillRect(r.reduced(corner, 0).removeFromBottom(1)); }
        Rect in = r.withTrimmedLeft(juce::jlimit(4.f, 8.f, r.getWidth() * 0.09f)).withTrimmedRight(5);
        if (in.getWidth() > 34) { paintIcon(g, Icon::Down, in.removeFromRight(7).withSizeKeepingCentre(7, 7), hover ? text : textDim); in.removeFromRight(4); }
        g.setColour(text);
        detail::drawFit(g, label, in, font(textSize(r), Weight::Medium), Just::centredLeft);
    }
    void paintTab(Graphics& g, Rect r, const String& label, bool selected, bool hover) const override {
        const auto f = font(13.5f, Weight::Medium);
        g.setColour(selected ? text : (hover ? text.withMultipliedAlpha(0.85f) : textDim));
        detail::drawFit(g, label, r.reduced(4, 0), f, Just::centred);
        if (selected || hover) { g.setColour(selected ? accent : line); g.fillRect(Rect(r.getWidth() - 16, 2).withCentre({ r.getCentreX(), r.getBottom() - 1 })); }
    }

    // Level stands on the left edge like a small meter; a source that drives something is lettered brighter
    // and carries one pip per route (a number would read as part of "LFO 2").
    void paintChip(Graphics& g, Rect r, const String& label, bool selected, bool hover, float level01, int routes, Colour colour) const override {
        r = r.reduced(0.5f);
        g.setColour(selected ? raised.interpolatedWith(colour, 0.30f) : raised.withMultipliedAlpha(hover ? 1.f : 0.62f)); g.fillRoundedRectangle(r, corner);
        if (selected) { g.setColour(colour); g.drawRoundedRectangle(r.reduced(0.5f), corner, 1.2f); }
        Rect in = r.reduced(3, 3);
        const Rect meter = in.removeFromLeft(2.6f);
        g.setColour(colour.withAlpha(0.28f)); g.fillRect(meter);
        if (level01 > 0.004f) { g.setColour(colour); g.fillRect(meter.withTrimmedTop(meter.getHeight() * (1 - juce::jmin(1.f, level01)))); }
        in.removeFromLeft(2);
        const float size = juce::jlimit(10.f, 13.f, r.getHeight() * 0.52f);
        if (routes > 0) {
            const Rect pips = in.removeFromRight(3);
            in.removeFromRight(1.5f);
            const int n = juce::jmin(4, routes);
            const float step = juce::jmin(4.2f, pips.getHeight() / (float) n), pip = juce::jmin(3.f, step * 0.85f);
            g.setColour(selected ? text : colour);
            for (int i = 0; i < n; ++i) g.fillEllipse(Rect(pip, pip).withCentre({ pips.getCentreX(), pips.getCentreY() + ((float) i - (float) (n - 1) * 0.5f) * step }));
        }
        g.setColour(selected || hover ? text : (routes > 0 || r.getWidth() >= 100 ? text.interpolatedWith(colour, 0.30f) : textDim));
        detail::drawFit(g, label, in, font(size, Weight::Medium), Just::centred);
    }

private:
    static float textSize(Rect r) { return juce::jlimit(10.f, 13.f, r.getHeight() * 0.53f); }
};

const ClassicTheme& look(const Ctx& c) { return static_cast<const ClassicTheme&>(c.theme); }

// ==================================================================================================================== building blocks

// A main control: large dial with its value always written out in numerals.
class BigDial final : public ParamWidget {
public:
    BigDial(Ctx& c, int p, Colour t, const String& l = {}) : ParamWidget(c, p, t), label(l.isEmpty() ? String(paramDef(p).label) : l) {}
    void paint(Graphics& g) override {
        const auto b = getLocalBounds().toFloat();
        const auto s = state();
        constexpr float kLabel = 12.f, kValue = 16.f, kOpen = 0.86f;            // the scale is open at the bottom, so the numerals move up into the gap
        const float d = juce::jmin(b.getWidth(), (b.getHeight() - kLabel - kValue) / kOpen);
        const float top = (b.getHeight() - d * kOpen - kLabel - kValue) * 0.5f;
        ctx.theme.paintKnob(g, { b.getCentreX() - d * 0.5f, top, d, d }, s);
        const float y = top + d * kOpen;
        g.setColour(s.enabled ? ctx.theme.text : ctx.theme.textDim.withMultipliedAlpha(0.6f));
        detail::drawFit(g, detail::valueText(index, param().getValue()), { 0, y, b.getWidth(), kValue }, ctx.theme.numberFont(d > 70 ? 16.f : 14.5f), Just::centred);
        g.setColour(ctx.theme.textDim.withMultipliedAlpha(s.enabled ? 1.f : 0.6f));
        detail::drawFit(g, label, { 0, y + kValue, b.getWidth(), kLabel }, ctx.theme.font(10.5f, Weight::Medium), Just::centred);
    }
private:
    bool showsValue() const override { return true; }
    String label;
};

// A region of the panel: owns its widgets, prints captions and rules, and dims each section with its power switch.
class Block : public juce::Component, protected FrameClock::Listener {
public:
    explicit Block(Ctx& c) : ctx(c), theme(look(c)) { ctx.clock.add(this); setInterceptsMouseClicks(false, true); }
    ~Block() override { ctx.clock.remove(this); }

    void paint(Graphics& g) override {
        for (const auto& r : rules) { g.setColour(theme.line.withMultipliedAlpha(0.8f)); g.fillRect(r); }
        for (const auto& c : captions) {
            const bool on = c.section < 0 || sections[(size_t) c.section].on == 1;
            g.setColour(on ? c.colour : theme.off(c.colour));
            detail::drawFit(g, c.text, c.area.toFloat(), theme.font(c.size, Weight::Medium), c.just);
        }
    }

protected:
    template <class W, class... A> W& add(Area where, A&&... args) {
        auto w = std::make_unique<W>(ctx, std::forward<A>(args)...);
        W& ref = *w;
        ref.setBounds(where);
        addAndMakeVisible(ref);
        if (section >= 0) sections[(size_t) section].members.push_back(&ref);
        widgets.push_back(std::move(w));
        return ref;
    }
    Knob& knob(Area where, int param, Colour tint, const String& label = {}) { return add<Knob>(where, param, tint, label); }

    struct Need { int param; float atLeast = 0.5f; };
    // Everything added until the next call belongs to this section and dims unless all needs are met: a switch on, a mode other than Off...
    int beginSection(std::vector<Need> switches) { sections.push_back({ std::move(switches), {}, -1 }); return section = (int) sections.size() - 1; }
    void endSections() { section = -1; refresh(); }
    bool isOn(int s) const { return sections[(size_t) s].on == 1; }

    void caption(const String& t, Area where, Colour c, float size = 10.5f, Just j = Just::centredLeft) { captions.push_back({ t, where, size, c, j, section }); }
    void ruleH(int x, int y, int w) { rules.push_back({ x, y, w, 1 }); }
    void ruleV(int x, int y, int h) { rules.push_back({ x, y, 1, h }); }

    void frame() override { refresh(); }

    Ctx& ctx; const ClassicTheme& theme;

private:
    struct Section { std::vector<Need> needs; std::vector<juce::Component*> members; int on; };
    struct Caption { String text; Area area; float size; Colour colour; Just just; int section; };

    void refresh() {
        bool changed = false;
        for (auto& s : sections) {
            const int on = std::all_of(s.needs.begin(), s.needs.end(), [this](const Need& n) { return ctx.proc.param(n.param).plain() >= n.atLeast; });
            if (on == s.on) continue;
            s.on = on; changed = true;
            for (auto* m : s.members) {
                if (auto* p = dynamic_cast<ParamWidget*>(m)) p->setDimmed(! on);
                else if (auto* r = dynamic_cast<RateKnob*>(m)) r->setDimmed(! on);
            }
        }
        if (changed) repaint();
    }

    std::vector<std::unique_ptr<juce::Component>> widgets;
    std::vector<Section> sections; std::vector<Caption> captions; std::vector<Area> rules;
    int section = -1;
};

constexpr int kRail = 10, kIn = 26;            // rail axis and content edge inside a voice column
constexpr int kPageH = 500;

// Column k of n equal ones across `w`.
Area split(int x, int w, int n, int k, int y, int h) { const int a = k * w / n, b = (k + 1) * w / n; return { x + a, y, b - a, h }; }

// One stretch of the rail between two nodes; `foot` turns its end inwards, closing off what belongs to the column.
void paintRail(Graphics& g, float y0, float y1, Colour c, float foot = 0) {
    g.setColour(c);
    g.fillRect(Rect((float) kRail - 0.75f, y0, 1.5f, y1 - y0));
    if (foot > 0) g.fillRect(Rect((float) kRail - 0.75f, y1 - 1.5f, foot, 1.5f));
}

// ==================================================================================================================== OSC page

// One complete voice: wavetable, tuning, unison, warp, and its own filter below on the same rail.
class OscColumn final : public Block {
public:
    static constexpr int kContent = 296, kWidth = kIn + kContent;
    OscColumn(Ctx& c, int i) : Block(c), hue(c.theme.osc[(size_t) i]) {
        const auto o = [i](int p) { return P::osc(i, p); };
        constexpr int x = kIn, w = kContent, right = x + w - 78;
        const Need on { o(P::OscOn) };
        add<Toggle>({ 0, 2, 20, 20 }, on.param, hue);

        voice = beginSection({ on });
        caption(String::charToString((juce::juce_wchar) ('A' + i)), { x, 0, 24, 24 }, hue, 25.f);
        add<Choice>({ x + 24, 1, w - 24, 22 }, o(P::OscTable), hue, true);
        add<WavetableView>({ x, 30, w, 102 }, i, WavetableView::Style::Stack3D);

        add<BigDial>({ x, 138, 78, 78 }, o(P::OscPos), hue, "POSITION");
        add<BigDial>({ right, 138, 78, 78 }, o(P::OscLevel), hue, "LEVEL");
        const int pitch[] { P::OscOctave, P::OscSemi, P::OscFine };
        const char* pitchNames[] { "OCT", "SEMI", "FINE" };
        for (int k = 0; k < 3; ++k) add<NumberBox>({ x + 84 + k * 44, 137, 40, 34 }, o(pitch[k]), hue, pitchNames[k]);
        add<Toggle>({ x + 84, 176, 56, 19 }, o(P::OscKeytrack), hue, "KEY");
        add<Toggle>({ x + 84, 198, 56, 19 }, P::anew(i), hue, "RESTART");
        knob({ x + 146, 172, 66, 47 }, o(P::OscPitch), hue);

        // unison | placement; the longer words get the wider cells
        const int spread[] { P::OscDetune, P::OscBlend, P::OscWidth }, place[] { P::OscPan, P::OscPhase, P::OscPhaseRand };
        constexpr int cells[] { 0, 45, 89, 130, 171, 212, 254, w };
        const auto cell = [&](int k) { return Area(x + cells[k], 222, cells[k + 1] - cells[k], 50); };
        add<NumberBox>(cell(0).withTrimmedTop(15).withWidth(40), o(P::OscUnison), hue, "UNISON");
        for (int k = 0; k < 3; ++k) knob(cell(k + 4), o(place[k]), hue);
        ruleV(x + cells[4], 230, 32);
        beginSection({ on, { o(P::OscUnison), 1.5f } });          // these do nothing for a single voice
        for (int k = 0; k < 3; ++k) knob(cell(k + 1), o(spread[k]), hue);

        for (int k = 0; k < 2; ++k) {
            const int wx = x + k * w / 2, mode = o(k == 0 ? P::OscWarp1 : P::OscWarp2);
            beginSection({ on });
            caption(k == 0 ? "WARP 1" : "WARP 2", { wx, 279, 90, 13 }, theme.textDim);
            add<Choice>({ wx, 294, 96, 22 }, mode, hue);
            beginSection({ on, { mode } });
            knob({ wx + 98, 278, 50, 46 }, o(k == 0 ? P::OscWarp1Amt : P::OscWarp2Amt), hue, "AMT");
        }
        ruleH(x, 332, w);

        // its filter
        beginSection({ on });
        add<Toggle>({ 0, 341, 20, 20 }, o(P::OscFiltOn), hue);
        caption("TO", { x + 182, 340, 18, 22 }, theme.textDim);
        add<Choice>({ x + w - 96, 340, 96, 22 }, o(P::OscRoute), hue);
        filter = beginSection({ on, { o(P::OscFiltOn) } });
        caption("FILTER", { x, 340, 42, 22 }, theme.text, 12.f);
        add<Choice>({ x + 42, 340, 134, 22 }, o(P::OscFiltType), hue, true);
        add<FilterView>({ x, 368, w - 86, 78 }, i, hue);
        add<BigDial>({ right, 368, 78, 78 }, o(P::OscCutoff), hue);
        const int fr[] { P::OscRes, P::OscDrive, P::OscVar, P::OscFiltMix, P::OscFiltKey };
        for (int k = 0; k < 5; ++k) knob(split(x, w, 5, k, 450, 50), o(fr[k]), hue);
        endSections();
    }
    void paint(Graphics& g) override {
        paintRail(g, 22, 341, isOn(voice) ? hue : theme.line);
        paintRail(g, 361, kPageH - 1, isOn(filter) ? hue : theme.line, 10);
        Block::paint(g);
    }
private:
    Colour hue; int voice = 0, filter = 0;
};

// Sub and noise on the way into the shared filter.
class BusColumn final : public Block {
public:
    static constexpr int kContent = 194, kWidth = kIn + kContent;
    explicit BusColumn(Ctx& c) : Block(c) {
        constexpr int x = kIn, w = kContent;
        const Colour a = theme.sub, m = theme.filter;
        add<Toggle>({ 0, 2, 20, 20 }, P::sub(P::SubOn), a);
        sub = beginSection({ { P::sub(P::SubOn) } });
        caption("SUB", { x, 1, 40, 22 }, theme.text, 12.f);
        add<Choice>({ x + 40, 1, 72, 22 }, P::sub(P::SubShape), a);
        add<Choice>({ x + 116, 1, 78, 22 }, P::sub(P::SubRoute), a);
        add<NumberBox>({ x, 43, 42, 35 }, P::sub(P::SubOctave), a, "OCT");
        add<NumberBox>({ x + 46, 43, 42, 35 }, P::sub(P::SubSemi), a, "SEMI");
        add<Toggle>({ x, 26, 88, 15 }, P::anew(kNumOsc), a, "RESTART");
        knob({ x + 94, 28, 50, 50 }, P::sub(P::SubPan), a);
        knob({ x + 144, 28, 50, 50 }, P::sub(P::SubLevel), a);
        ruleH(x, 86, w);

        endSections();
        add<Toggle>({ 0, 95, 20, 20 }, P::noise(P::NoiOn), a);
        noise = beginSection({ { P::noise(P::NoiOn) } });
        caption("NOISE", { x, 94, 40, 22 }, theme.text, 12.f);
        add<Choice>({ x + 40, 94, 72, 22 }, P::noise(P::NoiType), a);
        add<Choice>({ x + 116, 94, 78, 22 }, P::noise(P::NoiRoute), a);
        const int nr[] { P::NoiTone, P::NoiWidth, P::NoiKeytrack, P::NoiPan, P::NoiLevel };
        for (int k = 0; k < 5; ++k) knob(split(x, w, 5, k, 121, 50), P::noise(nr[k]), a);
        ruleH(x, 180, w);

        endSections();
        add<Toggle>({ 0, 189, 20, 20 }, P::filt(P::FltOn), m);
        main = beginSection({ { P::filt(P::FltOn) } });
        caption("MAIN FILTER", { x, 188, 72, 22 }, theme.text, 12.f);
        add<Choice>({ x + 72, 188, w - 72, 22 }, P::filt(P::FltType), m, true);
        add<FilterView>({ x, 216, w, 146 }, FilterView::Main, m);
        add<BigDial>({ x + 8, 368, 78, 78 }, P::filt(P::FltCutoff), m);
        add<BigDial>({ x + w - 86, 368, 78, 78 }, P::filt(P::FltRes), m, "RESONANCE");
        const int fr[] { P::FltDrive, P::FltVar, P::FltMix, P::FltKey };
        for (int k = 0; k < 4; ++k) knob(split(x, w, 4, k, 450, 50), P::filt(fr[k]), m);
        endSections();
    }
    void paint(Graphics& g) override {
        paintRail(g, 22, 95, isOn(sub) ? theme.sub : theme.line);
        paintRail(g, 115, 189, isOn(sub) || isOn(noise) ? theme.sub : theme.line);
        paintRail(g, 209, kPageH - 1, isOn(main) ? theme.filter : theme.line, 10);
        Block::paint(g);
    }
private:
    int sub = 0, noise = 0, main = 0;
};

class OscPage final : public juce::Component {
public:
    explicit OscPage(Ctx& c) : cols { { { c, 0 }, { c, 1 }, { c, 2 } } }, bus(c) {
        setInterceptsMouseClicks(false, true);
        for (int i = 0; i < 3; ++i) { cols[(size_t) i].setBounds(i * 332, 0, OscColumn::kWidth, kPageH); addAndMakeVisible(cols[(size_t) i]); }
        bus.setBounds(996, 0, BusColumn::kWidth, kPageH);
        addAndMakeVisible(bus);
    }
private:
    std::array<OscColumn, 3> cols; BusColumn bus;
};

// ==================================================================================================================== FX page

// One unit of the rack. The equaliser and the filter bring their curve when there is room for it.
class RackUnit final : public juce::Component {
public:
    RackUnit(Ctx& c, int unit) : panel(c, unit) {
        setInterceptsMouseClicks(false, true);
        addAndMakeVisible(panel);
        if (unit == P::FxEq) view = std::make_unique<EqView>(c);
        if (P::fxKind(unit) == P::FxFilter) view = std::make_unique<FilterView>(c, FilterView::whichFx(unit), c.theme.fx);
        if (unit == P::FxGrind) view = std::make_unique<GrindView>(c, c.theme.fx);
        if (unit == P::FxMouth) { shapes = std::make_unique<MouthShapes>(c, c.theme.fx); addAndMakeVisible(*shapes); }
        if (view) addChildComponent(*view);
    }
    void resized() override {
        auto r = getLocalBounds();
        if (shapes) { shapes->setBounds(r.removeFromBottom(juce::jlimit(20, 76, r.getHeight() * 28 / 100)).reduced(6, 0)); r.removeFromBottom(4); }      // the order is what the unit is about: always there
        if (view) {
            const bool beside = r.getWidth() >= 440 && r.getHeight() >= 100;
            view->setVisible(beside);
            if (beside) { view->setBounds(r.removeFromRight(r.getWidth() * (r.getWidth() > 700 ? 50 : 42) / 100).withTrimmedTop(10)); r.removeFromRight(8); }
        }
        panel.setBounds(r);
    }
    void setMaxDial(float d) { panel.setMaxDial(d); }
private:
    FxPanel panel; std::unique_ptr<juce::Component> view; std::unique_ptr<MouthShapes> shapes;
};

// Left: the chain, always all units. Right: a rack that holds what is in use, in chain order, as large as the space allows.
// A unit switched off stays in the rack until the page is left, so it can be compared; an unused one appears while it is selected.
class FxPage final : public Block, private juce::ChangeListener {
public:
    explicit FxPage(Ctx& c) : Block(c), order(c, true), spectrum(c, ScopeView::Mode::Spectrum, c.theme.accent), wave(c, ScopeView::Mode::Wave, c.theme.accent) {
        caption("SIGNAL CHAIN", { kOutset, 0, kList, 18 }, theme.textDim);
        order.setBounds(kOutset - 1, 22, kList + 2, kPageH - 22);
        addAndMakeVisible(order);
        for (int u = 0; u < P::kNumFx; ++u) { units[(size_t) u] = std::make_unique<RackUnit>(c, u); addChildComponent(*units[(size_t) u]); }
        addChildComponent(spectrum); addChildComponent(wave);
        ctx.selection.addChangeListener(this);
        ctx.proc.structureChanged.addChangeListener(this);
        ctx.proc.presets().addChangeListener(this);
        used = onBits();
    }
    ~FxPage() override {
        ctx.proc.presets().removeChangeListener(this);
        ctx.proc.structureChanged.removeChangeListener(this);
        ctx.selection.removeChangeListener(this);
    }
    void resized() override { arrange(); }
    void visibilityChanged() override { if (isVisible()) { used = onBits(); arrange(); } }
    void paint(Graphics& g) override {
        Block::paint(g);
        g.setColour(theme.line);
        for (const auto& u : units) if (u->isVisible()) g.fillRect(u->getBounds().withHeight(1));
        if (! scope.isEmpty()) g.fillRect(scope.withHeight(1));
        g.setColour(theme.fx); g.fillRect(marker);
        if (! scope.isEmpty()) {
            g.setColour(theme.textDim); detail::drawFit(g, "OUTPUT", scope.withHeight(28).withTrimmedLeft(8).toFloat(), theme.font(10.5f, Weight::Medium), Just::centredLeft);
        }
    }

    static constexpr int kOutset = 2;             // the list draws its items slightly inside its bounds, so the page starts a little further left

private:
    static constexpr int kList = 178, kGapX = 20, kGapY = 14;
    static constexpr size_t kMostUnits = 16;

    int onBits() const { int m = 0; for (int u = 0; u < P::kNumFx; ++u) if (ctx.proc.param(P::fx(u, P::FxOn)).getValue() >= 0.5f) m |= 1 << u; return m; }
    void frame() override { if (const int m = used | onBits(); m != used) { used = m; arrange(); } }
    void changeListenerCallback(juce::ChangeBroadcaster* b) override { if (b == &ctx.proc.presets()) used = onBits(); arrange(); }

    void arrange() {
        int shown = used | (1 << ctx.selection.fxUnit());
        std::vector<int> list;
        for (const int u : ctx.proc.fxOrder()) if ((shown >> u) & 1) list.push_back(u);
        for (size_t i = list.size(); list.size() > kMostUnits && i-- > 0;)            // a full rack leaves out the end of the chain, until it is selected on the left
            if (const int u = list[i]; u != ctx.selection.fxUnit()) { shown &= ~(1 << u); list.erase(list.begin() + (std::ptrdiff_t) i); }
        const int n = (int) list.size();
        const int cols = n <= 6 ? 2 : (n <= 12 ? 3 : 4), rows = n <= 4 ? 2 : (n <= 9 ? 3 : 4);
        const Area rack(kOutset + kList + 24, 0, getWidth() - kOutset - kList - 24, getHeight());
        const auto cell = [&](int i, int span) {
            const int c = i % cols, r = i / cols;
            const int x0 = c * (rack.getWidth() + kGapX) / cols, x1 = (c + span) * (rack.getWidth() + kGapX) / cols - kGapX;
            const int y0 = r * (rack.getHeight() + kGapY) / rows, y1 = (r + 1) * (rack.getHeight() + kGapY) / rows - kGapY;
            return Area(x0, y0, x1 - x0, y1 - y0).translated(rack.getX(), rack.getY());
        };
        for (int u = 0; u < P::kNumFx; ++u) units[(size_t) u]->setVisible((shown >> u) & 1);
        int at = 0;
        for (const int u : list) {
            const int span = n == 1 ? 2 : 1;               // a single unit takes the whole top row
            units[(size_t) u]->setMaxDial(rows == 2 ? 62.f : (rows == 3 ? 42.f : 34.f));
            units[(size_t) u]->setBounds(cell(at, span));
            if (u == ctx.selection.fxUnit()) marker = cell(at, span).withHeight(2);
            at += span;
        }
        // whatever is left shows the output
        scope = {};
        if (at < cols * rows) scope = cell(at, cols - at % cols);
        const bool room = ! scope.isEmpty(), two = scope.getWidth() > 560;
        spectrum.setVisible(room); wave.setVisible(two);
        if (room) {
            auto r = scope.withTrimmedTop(28);
            if (two) { wave.setBounds(r.removeFromRight(r.getWidth() / 2 - kGapX / 2)); r.removeFromRight(kGapX); }
            spectrum.setBounds(r);
        }
        repaint();
    }

    FxOrderList order; std::array<std::unique_ptr<RackUnit>, P::kNumFx> units; ScopeView spectrum, wave;
    int used = 0; Area marker, scope;
};

// ==================================================================================================================== MATRIX page

constexpr int kSideX = 868, kSideW = 348;          // right-hand column shared by the matrix and the arp + global pages

// The routing table, and beside it the destinations people reach for, so a chip from the dock can be dropped without leaving the page.
class MatrixPage final : public Block {
public:
    explicit MatrixPage(Ctx& c) : Block(c), table(c) {
        table.setBounds(0, 0, kSideX - 22, 20 + 18 * 26);          // whole rows only
        addAndMakeVisible(table);
        ruleV(kSideX - 12, 0, kPageH);

        caption("QUICK TARGETS", { kSideX, 0, 120, 18 }, theme.textDim);
        caption("Drop a source on a dial", { kSideX + 120, 0, kSideW - 120, 18 }, theme.textDim, 10.5f, Just::centredRight);
        for (int i = 0; i < 3; ++i) {
            const auto o = [i](int p) { return P::osc(i, p); };
            const int on = o(P::OscOn), filt = o(P::OscFiltOn);
            row(i, String::charToString((juce::juce_wchar) ('A' + i)), 25.f, theme.osc[(size_t) i], { on },
                { { o(P::OscPos), "POS", { on } }, { o(P::OscPitch), "PITCH", { on } }, { o(P::OscWarp1Amt), "WARP 1", { on, o(P::OscWarp1) } }, { o(P::OscLevel), "LEVEL", { on } },
                  { o(P::OscCutoff), "CUTOFF", { on, filt } }, { o(P::OscRes), "RES", { on, filt } } });
        }
        const auto mix = [](int unit) { return P::fx(unit, P::FxMix); };
        const auto power = [](int unit) { return P::fx(unit, P::FxOn); };
        const int main = P::filt(P::FltOn);
        row(3, "BUS", 12.f, theme.filter, {},
            { { P::sub(P::SubLevel), "SUB", { P::sub(P::SubOn) } }, { P::noise(P::NoiLevel), "NOISE", { P::noise(P::NoiOn) } }, { P::filt(P::FltCutoff), "CUTOFF", { main } },
              { P::filt(P::FltRes), "RES", { main } }, { P::filt(P::FltDrive), "DRIVE", { main } }, { P::glo(P::GloVolume), "VOLUME", {} } });
        row(4, "FX", 12.f, theme.fx, {},
            { { P::fx(P::FxDist, P::DistDrive), "DRIVE", { power(P::FxDist) } }, { P::fx(P::FxFilter, P::FfCutoff), "CUTOFF", { power(P::FxFilter) } }, { mix(P::FxChorus), "CHORUS", { power(P::FxChorus) } },
              { mix(P::FxDelay), "DELAY", { power(P::FxDelay) } }, { P::fx(P::FxDelay, P::DelFeedback), "FEED", { power(P::FxDelay) } }, { mix(P::FxReverb), "REVERB", { power(P::FxReverb) } } });
        endSections();
    }
private:
    struct Target { int param; const char* label; std::vector<int> switches; };
    static std::vector<Need> needsFor(const std::vector<int>& switches) { std::vector<Need> n; for (const int p : switches) n.push_back({ p }); return n; }
    void row(int r, const String& name, float size, Colour hue, const std::vector<int>& owner, const std::vector<Target>& targets) {
        const int h = 94, y = 20 + r * h;
        if (r > 0) ruleH(kSideX, y, kSideW);
        beginSection(needsFor(owner));
        caption(name, { kSideX, y + 18, 30, 50 }, hue, size);
        for (int k = 0; k < (int) targets.size(); ++k) {
            const auto& t = targets[(size_t) k];
            beginSection(needsFor(t.switches));
            knob({ kSideX + 30 + k * 53, y + 16, 53, 66 }, t.param, hue, t.label);
        }
    }
    MatrixView table;
};

// ==================================================================================================================== ARP + GLOBAL page

class PerformPage final : public Block {
public:
    explicit PerformPage(Ctx& c) : Block(c) {
        const Colour a = theme.accent;
        const auto arp = [](int p) { return P::arp(p); };
        const auto glo = [](int p) { return P::glo(p); };

        const Need on { arp(P::ArpOn) }, pattern { arp(P::ArpPattern) };
        add<Toggle>({ 0, 2, 20, 20 }, on.param, a);
        beginSection({ on });
        caption("ARPEGGIATOR", { kIn, 0, 118, 24 }, theme.text, 16.f);
        add<Choice>({ 156, 1, 156, 22 }, arp(P::ArpModeP), a, true);
        add<Choice>({ 320, 1, 104, 22 }, arp(P::ArpDiv), a, true);
        add<Toggle>({ 436, 1, 64, 22 }, arp(P::ArpLatch), a, "LATCH");
        add<Toggle>({ 640, 1, 108, 22 }, pattern.param, a, "STEP PATTERN");
        beginSection({ on, pattern });
        add<NumberBox>({ 756, 1, 90, 22 }, arp(P::ArpLength), a, "STEPS");
        add<ArpView>({ 0, 34, 846, 342 });
        beginSection({ on });
        const int row[] { P::ArpGate, P::ArpSwing, P::ArpOctaves, P::ArpTranspose, P::ArpChance, P::ArpVelAmt };
        const char* names[] { "GATE", "SWING", "OCTAVES", "TRANSPOSE", "CHANCE", "VELOCITY" };
        for (int k = 0; k < 6; ++k) add<BigDial>({ k * 141, 397, 141, 103 }, arp(row[k]), a, names[k]);
        endSections();

        ruleV(kSideX - 12, 0, kPageH);
        constexpr int x = kSideX;
        caption("GLOBAL", { x, 0, 120, 24 }, theme.text, 16.f);
        add<BigDial>({ x, 34, 128, 138 }, glo(P::GloVolume), a, "VOLUME");
        add<MeterView>({ x + 140, 34, 26, 138 }, true);
        add<ScopeView>({ x + 178, 34, 170, 106 }, ScopeView::Mode::Wave, a);
        add<Toggle>({ x + 178, 150, 88, 22 }, glo(P::GloLimiter), a, "LIMITER");
        add<Toggle>({ x + 272, 150, 76, 22 }, P::gloMore(P::GmVary), a, "VARY");
        ruleH(x, 190, kSideW);

        caption("VOICES", { x, 200, 120, 16 }, theme.textDim);
        add<Choice>({ x, 246, 128, 22 }, glo(P::GloVoiceMode), a);
        add<NumberBox>({ x, 277, 128, 22 }, glo(P::GloPolyphony), a, "POLYPHONY");
        add<Choice>({ x, 308, 128, 22 }, glo(P::GloGlideMode), a).prefix = "Glide: ";
        add<BigDial>({ x + 140, 232, 104, 103 }, glo(P::GloGlide), a, "GLIDE TIME");
        add<BigDial>({ x + 244, 232, 104, 103 }, glo(P::GloVelSens), a, "VELOCITY");
        ruleH(x, 354, kSideW);

        caption("PITCH", { x, 364, 120, 16 }, theme.textDim);
        add<NumberBox>({ x, 411, 128, 22 }, glo(P::GloTranspose), a, "TRANSPOSE");
        add<NumberBox>({ x, 442, 128, 22 }, glo(P::GloBendUp), a, "BEND UP");
        add<NumberBox>({ x, 473, 128, 22 }, glo(P::GloBendDown), a, "BEND DOWN");
        add<BigDial>({ x + 140, 397, 104, 103 }, glo(P::GloTune), a, "TUNE");
        add<BigDial>({ x + 244, 397, 104, 103 }, glo(P::GloPitch), a, "PITCH");
    }
};

// ==================================================================================================================== dock

// Every source in one line. The envelope and LFO chips double as the tabs of the editors below them.
class Dock final : public Block, private juce::ChangeListener {
public:
    static constexpr int kHeight = 190;
    explicit Dock(Ctx& c) : Block(c), envView(c, 0), lfoView(c, 0) {
        for (int i = 0; i < kNumEnv; ++i) add<ModChip>(envChip(i), SrcEnv1 + i);
        for (int i = 0; i < kNumLfo; ++i) add<ModChip>(lfoChip(i), SrcLfo1 + i);
        for (int i = 0; i < 8; ++i) add<ModChip>(Area(kMacroX + i * 376 / 7, 0, 50, 22), SrcVelocity + i);

        envView.setBounds(0, kTop, 314, kGraph); addAndMakeVisible(envView);
        lfoView.setBounds(kLfoX, kTop, 444, kGraph); addAndMakeVisible(lfoView);

        const char* en[] { "DELAY", "ATTACK", "HOLD", "DECAY", "SUSTAIN", "RELEASE" };
        for (int k = 0; k < 6; ++k) envKnobs[(size_t) k] = &knob({ k * 314 / 6, kKnobs, 52, 50 }, P::env(0, P::EnvDelay + k), theme.env, en[k]);

        constexpr int x = kLfoX;
        rate = &add<RateKnob>({ x, kKnobs, 60, 50 }, P::lfo(0, P::LfoRate), P::lfo(0, P::LfoDiv), P::lfo(0, P::LfoSync), theme.lfo);
        sync = &add<Toggle>({ x + 66, kKnobs + 2, 84, 21 }, P::lfo(0, P::LfoSync), theme.lfo, "SYNC");
        mode = &add<Choice>({ x + 66, kKnobs + 27, 84, 21 }, P::lfo(0, P::LfoModeP), theme.lfo);
        const int row[] { P::LfoPhase, P::LfoDelay, P::LfoRise, P::LfoSmooth };
        for (int k = 0; k < 4; ++k) lfoKnobs[(size_t) k] = &knob({ x + 160 + k * 71, kKnobs, 71, 50 }, P::lfo(0, row[k]), theme.lfo);

        for (int i = 0; i < kNumMacro; ++i) add<MacroKnob>(Area(kMacroX + (i % 4) * 106, 28 + (i / 4) * 82, 104, 80), i);
        ruleV(322, 0, kHeight); ruleV(782, 0, kHeight);
        ctx.selection.addChangeListener(this);
        follow();
    }
    ~Dock() override { ctx.selection.removeChangeListener(this); }

    void paint(Graphics& g) override {
        Block::paint(g);
        // ties the chip to the editor that shows it
        const auto tie = [&](Area chip, int src) { g.setColour(theme.sourceColour(src)); g.fillRect(chip.withY(chip.getBottom() + 1).withHeight(kTop - chip.getBottom() - 1).reduced(3, 0).withTrimmedTop(3)); };
        tie(envChip(env), SrcEnv1 + env);
        tie(lfoChip(lfo), SrcLfo1 + lfo);
    }

private:
    static constexpr int kLfoX = 330, kMacroX = 790, kTop = 28, kGraph = 108, kKnobs = 140;
    static Area envChip(int i) { return { i * 79, 0, 77, 22 }; }
    static Area lfoChip(int i) { return { kLfoX + i * 56, 0, 52, 22 }; }

    void changeListenerCallback(juce::ChangeBroadcaster*) override { follow(); }
    void follow() {                              // the editors show whatever source was selected last, from anywhere
        const int s = ctx.selection.source();
        if (s >= SrcEnv1 && s <= SrcEnv4) {
            env = s - SrcEnv1;
            envView.setEnv(env);
            for (int k = 0; k < 6; ++k) { envKnobs[(size_t) k]->setParam(P::env(env, P::EnvDelay + k)); envKnobs[(size_t) k]->setTint(theme.sourceColour(s)); }
        }
        if (s >= SrcLfo1 && s <= SrcLfo8) {
            lfo = s - SrcLfo1;
            lfoView.setLfo(lfo);
            rate->setParams(P::lfo(lfo, P::LfoRate), P::lfo(lfo, P::LfoDiv), P::lfo(lfo, P::LfoSync));
            sync->setParam(P::lfo(lfo, P::LfoSync));
            mode->setParam(P::lfo(lfo, P::LfoModeP));
            const int row[] { P::LfoPhase, P::LfoDelay, P::LfoRise, P::LfoSmooth };
            for (int k = 0; k < 4; ++k) lfoKnobs[(size_t) k]->setParam(P::lfo(lfo, row[k]));
            const Colour hue = theme.sourceColour(s);
            rate->setTint(hue); sync->setTint(hue); mode->setTint(hue);
            for (auto* k : lfoKnobs) k->setTint(hue);
        }
        repaint();
    }

    EnvView envView; LfoView lfoView;
    std::array<Knob*, 6> envKnobs {}; std::array<Knob*, 4> lfoKnobs {};
    RateKnob* rate = nullptr; Toggle* sync = nullptr; Choice* mode = nullptr;
    int env = 0, lfo = 0;
};

// ==================================================================================================================== frame

class Header final : public Block {
public:
    explicit Header(Ctx& c) : Block(c), tabs(c, { "OSC", "STRIKE", "FX", "MATRIX", "STEPS", "ARP + GLOBAL" }), presets(c), layoutMenu(c) {
        tabs.setBounds(134, 0, 464, 40); addAndMakeVisible(tabs);
        presets.setBounds(608, 7, 302, 26); addAndMakeVisible(presets);
        layoutMenu.setBounds(924, 8, 116, 24); addAndMakeVisible(layoutMenu);
        volume = &knob({ 1054, 4, 32, 32 }, P::glo(P::GloVolume), theme.accent);
        volume->showLabel = false;
        add<MeterView>({ 1092, 12, 136, 16 }, false);
    }
    void paint(Graphics& g) override {
        g.fillAll(theme.panel);
        g.setColour(theme.line); g.fillRect(0, getHeight() - 1, getWidth(), 1);
        g.setColour(theme.accent); g.fillPath(dropPath(5.6f, 11.f), juce::AffineTransform::translation(21, 23));
        g.setColour(theme.text); g.setFont(theme.font(20.f, Weight::Bold).withExtraKerningFactor(0.18f));
        g.drawText("ICHOR", Area(36, 0, 96, 40), Just::centredLeft, false);
        Block::paint(g);
    }
    Tabs tabs;
private:
    PresetBar presets; LayoutSwitcher layoutMenu; Knob* volume = nullptr;
};

class Footer final : public Block {
public:
    explicit Footer(Ctx& c) : Block(c), keys(c, true) {
        keys.setBounds(0, 0, 978, 50); addAndMakeVisible(keys);
        const Colour a = theme.accent;
        add<Choice>({ 1022, 2, 94, 21 }, P::glo(P::GloVoiceMode), a);
        add<NumberBox>({ 1022, 27, 94, 21 }, P::glo(P::GloPolyphony), a, "VOICES");
        knob({ 1118, 0, 49, 50 }, P::glo(P::GloGlide), a);
        knob({ 1167, 0, 49, 50 }, P::glo(P::GloVelSens), a, "VEL");
    }
private:
    KeyboardStrip keys;
};

class ClassicLayout final : public Layout {
public:
    static constexpr int kWidth = 1240, kHeight = 832;
    explicit ClassicLayout(Ctx& c) : Layout(c), header(c), osc(c), strike(c, c.theme.accent), fx(c), matrix(c), steps(c, c.theme.accent), perform(c), dock(c), footer(c) {
        setSize(kWidth, kHeight);
        header.setBounds(0, 0, kWidth, 40);
        for (auto* p : all()) { p->setBounds(12, 50, kWidth - 24, kPageH); addChildComponent(p); }
        fx.setBounds(fx.getBounds().withLeft(12 - FxPage::kOutset));
        dock.setBounds(12, kDockY + 8, kWidth - 24, Dock::kHeight);
        footer.setBounds(12, 774, kWidth - 24, 50);
        for (juce::Component* p : { (juce::Component*) &header, (juce::Component*) &dock, (juce::Component*) &footer }) addAndMakeVisible(p);
        header.tabs.onChange = [this](int i) { show(i); };
        show(0);
    }
    void paint(Graphics& g) override {
        Layout::paint(g);
        const auto& t = ctx.theme;
        g.setColour(t.panel); g.fillRect(0, kDockY, kWidth, kHeight - kDockY);
        g.setColour(t.line); g.fillRect(0, kDockY, kWidth, 1);
        g.setColour(t.line.withMultipliedAlpha(0.8f)); g.fillRect(12, kDockY + 205, kWidth - 24, 1);
    }
    juce::StringArray pages() const override { return { "Osc", "Strike", "FX", "Matrix", "Steps", "Arp Global" }; }
    void showPage(int i) override { header.tabs.select(i); }
private:
    static constexpr int kDockY = 560;
    std::array<juce::Component*, 6> all() { return { &osc, &strike, &fx, &matrix, &steps, &perform }; }
    void show(int page) { const auto p = all(); for (int i = 0; i < (int) p.size(); ++i) p[(size_t) i]->setVisible(i == page); }

    Header header; OscPage osc; StrikePanel strike; FxPage fx; MatrixPage matrix; StepsPanel steps; PerformPage perform; Dock dock; Footer footer;
};

} // namespace

LayoutInfo classicLayout() {
    return { "Classic", "Everything where your hands expect it", ClassicLayout::kWidth, ClassicLayout::kHeight,
             [] { return std::unique_ptr<Theme>(std::make_unique<ClassicTheme>()); },
             [](Ctx& c) { return std::unique_ptr<Layout>(std::make_unique<ClassicLayout>(c)); } };
}

} // namespace ui
