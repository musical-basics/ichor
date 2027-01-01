// Layout 2, "Flow": the signal path is the interface.
//
// Five lanes run left to right through shared stage columns (wave, warp, unison, filter, level). Each lane is one coloured
// cable that leaves through its route tag and really goes where the sound goes: into the main filter, past it into the effects,
// or straight to the output. Colour means a voice lane or a modulation source; everything after the lanes merge is ink.
//
// The diagram (cells, cables, stations) is painted by the layout itself; widgets sit on top of it.
#include "ui/Layout.h"
#include "ui/kit/Controls.h"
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
using Box = juce::Rectangle<int>;
using Rect = juce::Rectangle<float>;
using Pt = juce::Point<float>;
using Just = juce::Justification;

constexpr float kPi = juce::MathConstants<float>::pi;
constexpr int kLanes = 5;
enum LaneId { LaneA, LaneB, LaneC, LaneSub, LaneNoise };

Colour mix(Colour a, Colour b, float t) { return a.interpolatedWith(b, juce::jlimit(0.f, 1.f, t)); }

// ================================================================ theme
struct FlowTheme final : Theme {
    FlowTheme() {
        bg = Colour(0xfff1ede2); panel = Colour(0xfffaf7f0); raised = Colour(0xffffffff); line = Colour(0xffc8c1b0);
        text = Colour(0xff1b1e24); textDim = Colour(0xff5b5850); accent = Colour(0xff2f4468); warn = Colour(0xffc2331b);
        display = Colour(0xfffffefa); grid = Colour(0xffe7e2d6);
        osc = { Colour(0xff3049dc), Colour(0xffcb3c15), Colour(0xff1a7f3d) };        // the lfo family fans out between A and C
        sub = Colour(0xff7c44b8); noise = Colour(0xff80592f); filter = Colour(0xff2b303a); fx = Colour(0xff2b303a);
        env = Colour(0xffbd8500); lfo = Colour(0xff04808e); macro = Colour(0xffcf2c86); other = Colour(0xff6b675f);
        corner = 3.f; stroke = 1.f;
    }
    // White text wherever it reads well (about 4:1 and up), ink on the light hues.
    static Colour onColour(Colour fill) {
        auto linear = [](float v) { return v <= 0.03928f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
        const float lum = 0.2126f * linear(fill.getFloatRed()) + 0.7152f * linear(fill.getFloatGreen()) + 0.0722f * linear(fill.getFloatBlue());
        return lum > 0.21f ? Colour(0xff1b1e24) : juce::Colours::white;
    }
    Colour faded(Colour c) const { return mix(c.withMultipliedSaturation(0.35f), bg, 0.62f); }

    // One colour for all macros: a different hue per macro would leave the palette.
    Colour sourceColour(int s) const override { return s >= SrcMacro1 && s <= SrcMacro8 ? macro : Theme::sourceColour(s); }

    juce::Font font(float size, Weight w) const override {
        const char* style = w == Weight::Light ? "Regular" : (w == Weight::Regular ? "Medium" : (w == Weight::Medium ? "Demi Bold" : "Bold"));
        return juce::Font(juce::FontOptions("Avenir Next", style, size).withPointHeight(size));
    }
    juce::Font numberFont(float size) const override {
        return juce::Font(juce::FontOptions("Avenir Next", "Demi Bold", size).withPointHeight(size).withFeatureEnabled("tnum"));
    }

    void paintPanel(Graphics& g, Rect r, Colour) const override {
        g.setColour(panel); g.fillRoundedRectangle(r, corner);
        g.setColour(text); g.drawRoundedRectangle(r.reduced(0.6f), corner, 1.2f);
    }
    void paintDisplay(Graphics& g, Rect r) const override {
        g.setColour(display); g.fillRoundedRectangle(r, 2.f);
        g.setColour(line.withMultipliedAlpha(0.8f)); g.drawRoundedRectangle(r.reduced(0.5f), 2.f, 1.f);
    }

    // Flat disc, inked rim up to the value, one ink pointer.
    void paintKnob(Graphics& g, Rect r, const KnobState& s) const override {
        const float d = juce::jmin(r.getWidth(), r.getHeight());
        if (d < 8) return;
        const Pt c = r.getCentre();
        const float band = juce::jlimit(2.4f, 6.f, d * 0.085f), rim = juce::jlimit(2.6f, 7.f, d * 0.095f);
        const float outer = d * 0.5f - 0.4f, edge = outer - band - 0.4f, disc = edge - rim;
        const Colour hue = s.enabled ? s.colour : faded(s.colour);
        auto angle = [](float v) { return kPi * 1.25f + kPi * 1.5f * juce::jlimit(0.f, 1.f, v); };
        auto arc = [&](float radius, float a, float b, float w, Colour col) {
            Path p; p.addCentredArc(c.x, c.y, radius, radius, 0, a, b, true);
            g.setColour(col); g.strokePath(p, juce::PathStrokeType(w, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        };
        if (s.dropTarget) {
            g.setColour(s.colour.withAlpha(0.22f)); g.fillEllipse(Rect(edge * 2, edge * 2).withCentre(c));
            arc(outer - 1.f, angle(0), angle(1), 2.f, s.colour);          // open at the bottom, clear of the label
        }
        arc(edge - rim * 0.5f, angle(0), angle(1), rim, s.enabled ? mix(display, hue, 0.24f) : mix(bg, line, 0.55f));
        const float from = s.bipolar ? 0.5f : 0.f, lo = angle(juce::jmin(from, s.value)), hi = angle(juce::jmax(from, s.value));
        if (hi - lo > 0.012f) arc(edge - rim * 0.5f, lo, hi, rim, hue);
        if (s.bipolar) arc(edge - rim * 0.5f, angle(0.5f) - 0.6f / edge, angle(0.5f) + 0.6f / edge, rim, s.enabled ? text : textDim.withMultipliedAlpha(0.6f));

        const Rect face = Rect(disc * 2, disc * 2).withCentre(c);
        g.setColour(! s.enabled ? mix(bg, raised, 0.35f) : (s.hover || s.dragging ? mix(raised, hue, 0.16f) : raised)); g.fillEllipse(face);
        g.setColour(s.enabled ? mix(text, raised, 0.12f) : line); g.drawEllipse(face.reduced(0.5f), s.enabled ? 1.1f : 1.f);

        const float a = angle(s.value);
        const Pt dir(std::sin(a), -std::cos(a));
        g.setColour(s.enabled ? text : textDim.withMultipliedAlpha(0.55f));
        g.drawLine({ c + dir * (disc * 0.05f), c + dir * (edge - rim * 0.12f) }, juce::jlimit(1.6f, 3.2f, d * 0.045f));

        const int n = juce::jmin(4, (int) s.arcs.size());
        const float pitch = n > 0 ? juce::jmin(band / (float) n, juce::jmax(2.6f, band * 0.55f)) : 0;
        for (int i = 0; i < n; ++i) {
            const auto& m = s.arcs[(size_t) i];
            const float v0 = m.bipolar ? s.value - std::abs(m.depth) : juce::jmin(s.value, s.value + m.depth), v1 = m.bipolar ? s.value + std::abs(m.depth) : juce::jmax(s.value, s.value + m.depth);
            const float mid = (juce::jlimit(0.f, 1.f, v0) + juce::jlimit(0.f, 1.f, v1)) * 0.5f, half = juce::jmax(0.01f, (juce::jlimit(0.f, 1.f, v1) - juce::jlimit(0.f, 1.f, v0)) * 0.5f);
            arc(edge + 0.8f + pitch * ((float) i + 0.5f), angle(mid - half), angle(mid + half), juce::jlimit(1.4f, 3.f, pitch * 0.8f), s.enabled ? m.colour : faded(m.colour));
        }
        if (s.modulated && s.enabled) {
            const float al = angle(s.live), rd = juce::jmax(2.f, rim * 0.46f);
            const Pt p = c + Pt(std::sin(al), -std::cos(al)) * (edge - rim * 0.5f);
            g.setColour(raised); g.fillEllipse(Rect(rd * 2 + 1.6f, rd * 2 + 1.6f).withCentre(p));
            g.setColour(text); g.fillEllipse(Rect(rd * 2 - 0.4f, rd * 2 - 0.4f).withCentre(p));
        }
    }

    void paintFader(Graphics& g, Rect r, const KnobState& s, bool vertical) const override {
        const float across = vertical ? r.getWidth() : r.getHeight(), t = juce::jlimit(3.f, 9.f, across * 0.24f), thumb = juce::jlimit(8.f, 28.f, across * 0.72f), grip = thumb > 22 ? 5.f : 4.f;
        const Rect run = vertical ? r.reduced(0, 3) : r.reduced(3, 0);
        const float mid = vertical ? r.getCentreX() : r.getCentreY();
        const Colour hue = s.enabled ? s.colour : faded(s.colour);
        auto pos = [&](float v) { v = juce::jlimit(0.f, 1.f, v); return vertical ? run.getBottom() - v * run.getHeight() : run.getX() + v * run.getWidth(); };
        auto bar = [&](float v0, float v1, float centre, float w) {
            const float a = juce::jmin(pos(v0), pos(v1)), b = juce::jmax(pos(v0), pos(v1));
            return vertical ? Rect(centre - w * 0.5f, a, w, b - a) : Rect(a, centre - w * 0.5f, b - a, w);
        };
        if (s.dropTarget) { g.setColour(s.colour.withAlpha(0.2f)); g.fillRect(r); }
        g.setColour(s.enabled ? mix(display, hue, 0.24f) : mix(bg, line, 0.55f)); g.fillRect(bar(0, 1, mid, t));
        g.setColour(hue); g.fillRect(bar(s.bipolar ? 0.5f : 0.f, s.value, mid, t));
        if (s.bipolar) { g.setColour(textDim); g.fillRect(vertical ? Rect(mid - t, pos(0.5f) - 0.5f, t * 2, 1) : Rect(pos(0.5f) - 0.5f, mid - t, 1, t * 2)); }
        for (int i = 0; i < juce::jmin(3, (int) s.arcs.size()); ++i) {
            const auto& m = s.arcs[(size_t) i];
            const float v0 = m.bipolar ? s.value - std::abs(m.depth) : s.value, off = t * 0.5f + 2.f + 2.6f * (float) i;
            g.setColour(s.enabled ? m.colour : faded(m.colour)); g.fillRect(bar(v0, m.bipolar ? s.value + std::abs(m.depth) : s.value + m.depth, vertical ? mid + off : mid - off, 1.8f));
        }
        const float at = pos(s.value);
        const Rect k = vertical ? Rect(thumb, grip).withCentre({ mid, at }) : Rect(grip, thumb).withCentre({ at, mid });
        g.setColour(display); g.fillRect(k.expanded(1.2f));
        g.setColour(s.enabled ? (s.hover || s.dragging ? hue : text) : textDim.withMultipliedAlpha(0.5f)); g.fillRect(k);
        if (s.modulated && s.enabled) {
            const Pt p = vertical ? Pt(mid, pos(s.live)) : Pt(pos(s.live), mid);
            g.setColour(raised); g.fillEllipse(Rect(t + 3.6f, t + 3.6f).withCentre(p));
            g.setColour(text); g.fillEllipse(Rect(t + 1.2f, t + 1.2f).withCentre(p));
        }
    }

    static float labelSize(float height) { return juce::jlimit(10.f, 13.f, height * 0.52f); }

    void paintToggle(Graphics& g, Rect r, const String& label, bool on, bool hover, Colour tint) const override {
        if (label.isEmpty()) {
            const float d = juce::jmin(r.getWidth(), r.getHeight(), 22.f);
            const Rect box = Rect(d, d).withCentre(r.getCentre()).reduced(0.5f);
            const bool inverse = tint.getPerceivedBrightness() > 0.9f;                 // on a lane's solid tab
            if (on) { g.setColour(tint.withMultipliedAlpha(hover ? 0.85f : 1.f)); g.fillEllipse(box); }
            else { g.setColour(hover ? text : textDim); g.drawEllipse(box.reduced(0.6f), 1.2f); }
            paintIcon(g, Icon::Power, box.reduced(d * 0.22f), on ? (inverse ? text : onColour(tint)) : (hover ? text : textDim));
            return;
        }
        r = r.reduced(0.5f);
        const float c = juce::jmin(corner, r.getHeight() * 0.5f);
        g.setColour(on ? tint.withMultipliedAlpha(hover ? 0.88f : 1.f) : (hover ? raised : display)); g.fillRoundedRectangle(r, c);
        g.setColour(on ? tint : (hover ? textDim : line.darker(0.12f))); g.drawRoundedRectangle(r, c, 1.f);
        g.setColour(on ? onColour(tint) : textDim);
        drawFit(g, label, r.reduced(3, 0), font(juce::jlimit(10.f, 12.f, r.getHeight() * 0.52f), Weight::Medium), Just::centred);
    }

    void paintButton(Graphics& g, Rect r, const String& label, bool active, bool hover, Colour tint) const override { paintToggle(g, r, label, active, hover, tint); }

    // A form field: white, with an ink rule under the value.
    void paintChoice(Graphics& g, Rect r, const String& label, bool hover, Colour tint) const override {
        g.setColour(raised); g.fillRect(r);
        g.setColour(line.withMultipliedAlpha(0.75f)); g.drawRect(r, 1.f);
        g.setColour(hover ? tint : text); g.fillRect(r.withTop(r.getBottom() - (hover ? 2.f : 1.4f)));
        const auto f = font(labelSize(r.getHeight()), Weight::Medium);
        Rect in = r.reduced(juce::jmin(7.f, r.getHeight() * 0.3f), 0);
        if (in.getWidth() > 60 || (in.getWidth() > 34 && detail::textWidth(f, label) * 0.9f < in.getWidth() - 11)) {
            paintIcon(g, Icon::Down, in.removeFromRight(8).withSizeKeepingCentre(8, 8), hover ? text : textDim);
            in.removeFromRight(3);
        }
        g.setColour(text); drawFit(g, label, in, f, Just::centredLeft);
    }

    // Index tabs down the side of the drawer.
    void paintTab(Graphics& g, Rect r, const String& label, bool selected, bool hover) const override {
        r = r.reduced(0, 1.5f);
        if (selected) { g.setColour(text); g.fillRect(r); }
        else { g.setColour(hover ? raised : mix(bg, line, 0.28f)); g.fillRect(r); }
        g.setColour(selected ? juce::Colours::white : (hover ? text : textDim));
        drawFit(g, label, r.reduced(9, 0), font(11.5f, Weight::Medium), Just::centredLeft);
    }

    // The chip is its own meter: the pastel fill is the live level.
    void paintChip(Graphics& g, Rect r, const String& label, bool selected, bool hover, float level01, int routes, Colour hue) const override {
        g.setColour(raised); g.fillRect(r);
        const Rect in = r.withTrimmedLeft(4);
        g.setColour(mix(raised, hue, 0.30f)); g.fillRect(in.withWidth(in.getWidth() * juce::jlimit(0.f, 1.f, level01)));
        g.setColour(selected ? hue : (hover ? hue : line)); g.drawRect(r, selected ? 2.f : 1.f);
        g.setColour(hue); g.fillRect(r.withWidth(4));
        Rect t = in.reduced(3, 0);
        if (routes > 0) {
            const float d = juce::jmin(13.f, r.getHeight() * 0.56f);
            if (r.getWidth() >= 50) {
                const Rect badge = t.removeFromRight(d).withSizeKeepingCentre(d, d);
                g.setColour(hue); g.fillEllipse(badge);
                g.setColour(onColour(hue)); g.setFont(numberFont(juce::jmax(9.f, d * 0.72f))); g.drawText(String(routes), badge, Just::centred, false);
                t.removeFromRight(2);
            } else { g.setColour(hue); g.fillEllipse(Rect(4, 4).withCentre({ r.getRight() - 5, r.getY() + 5 })); }
        }
        g.setColour(text); drawFit(g, label, t, font(juce::jlimit(10.f, 12.5f, r.getHeight() * 0.46f), Weight::Medium), Just::centred);
    }
};

const FlowTheme& flow(const Theme& t) { return static_cast<const FlowTheme&>(t); }

// ================================================================ helpers
bool isOn(Ctx& c, int p) { return c.proc.param(p).getValue() >= 0.5f; }
int choiceOf(Ctx& c, int p) { return juce::roundToInt(c.proc.param(p).plain()); }
float liveNorm(Ctx& c, int p) { return juce::jlimit(0.f, 1.f, c.proc.param(p).getValue() + c.proc.synth().ui.modOffset[(size_t) p].load(std::memory_order_relaxed)); }

// Owns widgets and hands out references.
class Shelf {
public:
    explicit Shelf(juce::Component& o) : owner(o) {}
    template <class T, class... A> T& add(A&&... a) {
        auto p = std::make_unique<T>(std::forward<A>(a)...);
        T& r = *p; owner.addAndMakeVisible(r); items.push_back(std::move(p)); return r;
    }
private:
    juce::Component& owner; std::vector<std::unique_ptr<juce::Component>> items;
};

void caption(Graphics& g, const Theme& t, const String& s, Rect r, Just j = Just::centredLeft, float size = 10.f) {
    g.setColour(t.textDim); drawFit(g, s, r, t.font(size, Weight::Medium), j);
}

// Puts a knob at the bottom of an area with exactly the height its dial needs, so that labels in a row share one baseline.
void seat(juce::Component& knob, Box area, int maxDial = 1000) {
    const float d = juce::jmin((float) juce::jmin(maxDial, area.getWidth()), ((float) area.getHeight() - 13.f) / 0.92f);
    const int h = juce::jmin(area.getHeight(), (int) std::ceil(d * 0.92f + 13.f)), w = juce::jmin(area.getWidth(), juce::jmax((int) std::ceil(d), 52));
    knob.setBounds(area.getCentreX() - w / 2, area.getBottom() - h, w, h);
}
String routeCount(Ctx& c, int source) {
    const auto n = (int) c.proc.routesFrom(source).size();
    return n == 0 ? String("not routed yet") : (n == 1 ? String("moves 1 control") : "moves " + String(n) + " controls");
}

// Where a lane goes. The cable starts at its tip.
class RouteTag final : public ParamWidget {
public:
    RouteTag(Ctx& c, int p, Colour hue) : ParamWidget(c, p, hue) { setMouseCursor(juce::MouseCursor::PointingHandCursor); setTooltip("Where this lane goes"); }
    void paint(Graphics& g) override {
        const auto& t = flow(ctx.theme);
        const auto r = getLocalBounds().toFloat();
        const float tip = r.getHeight() * 0.36f;
        Path p; p.startNewSubPath(r.getX(), r.getY()); p.lineTo(r.getRight() - tip, r.getY()); p.lineTo(r.getRight(), r.getCentreY()); p.lineTo(r.getRight() - tip, r.getBottom()); p.lineTo(r.getX(), r.getBottom()); p.closeSubPath();
        g.setColour(dimmed ? mix(t.bg, t.line, isHovered() ? 0.75f : 0.5f) : mix(tint, t.text, isHovered() ? 0.25f : 0.f)); g.fillPath(p);
        static const char* names[] { "FILTER", "FX", "OUT" };
        g.setColour(dimmed ? t.textDim : FlowTheme::onColour(tint));
        drawFit(g, names[juce::jlimit(0, 2, juce::roundToInt(param().plain()))], r.withTrimmedRight(tip * 0.8f).reduced(3, 0), t.font(10.5f, Weight::Bold), Just::centred);
        paintRouteDots(g, r.withTrimmedRight(tip));
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) { ParamWidget::mouseDown(e); return; }
        const int now = juce::roundToInt(param().plain());
        juce::PopupMenu m;
        detail::addChoiceItems(m, *this, index, now, [this](int i) { setValue(toNorm(index, (float) i)); });
        detail::showMenu(m, *this, now + 1);
    }
    void mouseDrag(const juce::MouseEvent&) override {}
    void mouseDoubleClick(const juce::MouseEvent&) override {}
private:
    bool showsValue() const override { return true; }
};

// Small drawings for the sources that have no wavetable: sub shape, noise character, noise tone tilt.
class Glyph final : public juce::Component, private FrameClock::Listener {
public:
    enum Kind { SubWave, NoiseGrain, ToneTilt };
    Glyph(Ctx& c, Kind k, Colour h) : ctx(c), kind(k), hue(h) { setInterceptsMouseClicks(false, false); ctx.clock.add(this); }
    ~Glyph() override { ctx.clock.remove(this); }
    void paint(Graphics& g) override {
        const auto& t = flow(ctx.theme);
        const auto all = getLocalBounds().toFloat();
        t.paintDisplay(g, all);
        const auto r = all.reduced(5, 6);
        const Colour c = isOn(ctx, kind == SubWave ? P::sub(P::SubOn) : P::noise(P::NoiOn)) ? hue : t.faded(hue);
        g.setColour(t.grid); g.fillRect(Rect(all.getX() + 1, r.getCentreY() - 0.5f, all.getWidth() - 2, 1));
        Path p;
        const int n = juce::jmax(8, (int) r.getWidth() * 2);
        juce::Random rnd(7 + choiceOf(ctx, P::noise(P::NoiType)));
        float walk = 0, last = 0;
        for (int i = 0; i <= n; ++i) {
            const float x = (float) i / (float) n;
            const float y = juce::jlimit(-1.f, 1.f, kind == SubWave ? shape(x) : (kind == NoiseGrain ? grain(rnd, x, i, walk, last) : tilt(x)));
            const Pt q(r.getX() + x * r.getWidth(), r.getCentreY() - y * r.getHeight() * 0.5f);
            i == 0 ? p.startNewSubPath(q) : p.lineTo(q);
        }
        if (kind != NoiseGrain) {
            Path f(p); const float base = kind == SubWave ? r.getCentreY() : r.getBottom();
            f.lineTo(r.getRight(), base); f.lineTo(r.getX(), base); f.closeSubPath();
            g.setColour(c.withMultipliedAlpha(0.18f)); g.fillPath(f);
        }
        g.setColour(c); g.strokePath(p, juce::PathStrokeType(kind == NoiseGrain ? 1.1f : 1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
private:
    float shape(float x) const {
        const float tri = x < 0.25f ? 4 * x : (x < 0.75f ? 2 - 4 * x : 4 * x - 4), s = std::sin(2 * kPi * x);
        switch (choiceOf(ctx, P::sub(P::SubShape))) {
            case 0: return s;
            case 1: return 0.5f * (tri + s);
            case 2: return tri;
            case 3: return x <= 0 || x >= 1 ? 0.f : 1 - 2 * x;
            case 4: return x <= 0 || x >= 1 ? 0.f : (x < 0.5f ? 1.f : -1.f);
            default: return x <= 0 || x >= 1 ? 0.f : (x < 0.25f ? 1.f : -1.f);
        }
    }
    float grain(juce::Random& rnd, float x, int i, float& walk, float& last) const {
        const float w = rnd.nextFloat() * 2 - 1;
        switch (choiceOf(ctx, P::noise(P::NoiType))) {
            case 1: walk = walk * 0.80f + w * 0.42f; return walk;                               // pink
            case 2: walk = walk * 0.95f + w * 0.24f; return walk;                               // brown
            case 3: { const float v = (w - last) * 0.5f; last = w; return v; }                   // blue
            case 4: { const float v = (i % 2 == 0 ? 0.85f : -0.85f) * std::abs(w); return v; }   // violet
            case 5: return w * 0.14f + (rnd.nextFloat() > 0.94f ? w * 1.2f : 0.f);               // vinyl
            case 6: return w * 0.42f;                                                           // tape hiss
            case 7: return rnd.nextFloat() > 0.88f ? w * 1.6f : 0.f;                             // crackle
            case 8: walk = walk * 0.7f + w * 0.3f; return walk * (0.5f + 0.9f * std::sin(kPi * x));   // wind
            case 9: if (i % 6 == 0) last = std::round(w * 3) / 3; return last;                   // digital
            case 10: return 0.4f * (std::sin(x * 61) + std::sin(x * 97 + 1) + 0.6f * w);         // metallic
            case 11: walk = walk * 0.6f + w * 0.4f; return walk * (0.25f + 0.8f * std::pow(std::sin(kPi * x * 1.5f), 2.f));   // ocean
            default: return w * 0.9f;
        }
    }
    float tilt(float x) const { return (liveNorm(ctx, P::noise(P::NoiTone)) - 0.5f) * 3.2f * (x - 0.5f); }
    void frame() override {
        const float now = kind == SubWave ? (float) choiceOf(ctx, P::sub(P::SubShape)) * 2 + (float) isOn(ctx, P::sub(P::SubOn))
                                          : (kind == NoiseGrain ? (float) choiceOf(ctx, P::noise(P::NoiType)) : liveNorm(ctx, P::noise(P::NoiTone))) * 2 + (float) isOn(ctx, P::noise(P::NoiOn));
        if (std::abs(now - shown) > 0.004f) { shown = now; repaint(); }
    }
    Ctx& ctx; Kind kind; Colour hue; float shown = -1;
};

// ================================================================ geometry
constexpr int kWidth = 1280, kHeight = 820, kEdge = 14;
constexpr int kFlowTop = 68, kFlowBottom = 468, kLaneWidth = 860;
constexpr int kFoot = 42;                        // height of the detail row in an open lane
constexpr int kLaneGap = 5, kSimpleHeight = 46, kCompactHeight = 50;
constexpr int kOpenHeight = (kFlowBottom - kFlowTop) - 2 * kSimpleHeight - 2 * kCompactHeight - 4 * kLaneGap;

enum Stage { Wave, Warp, Unison, Filter, Level, kStages };
struct Span { int x, w; int end() const { return x + w; } };
constexpr int kTab = 36, kTagX = 810, kTagWidth = 50;
constexpr Span kStage[kStages] { { 0, 280 }, { 292, 108 }, { 412, 96 }, { 520, 196 }, { 728, 74 } };       // relative to the lane; Wave includes the tab

const Box kFilterCard { 922, 88, 160, kFlowBottom - 88 }, kFxCard { 1096, 88, 114, kFlowBottom - 88 }, kOutCard { 1222, 88, 44, kFlowBottom - 88 };
const Box kVoices { 838, 8, 74, 28 };
constexpr int kChipsY = 478, kChipsHeight = 24, kDrawerY = 510, kDrawerHeight = 236, kKeysY = 756, kKeysHeight = 52;

// ================================================================ lanes
class Lane : public juce::Component, public juce::SettableTooltipClient {
public:
    Lane(Ctx& c, int laneId, Colour h, String n, int on, int level, int pan, int route)
        : ctx(c), id(laneId), hue(h), name(std::move(n)), onParam(on), levelParam(level), routeParam(route), shelf(*this),
          power(shelf.add<Toggle>(c, on, juce::Colours::white)), fader(shelf.add<Fader>(c, level, h, true, "LEVEL")), levelKnob(shelf.add<Knob>(c, level, h)), panKnob(shelf.add<Knob>(c, pan, h)), tag(shelf.add<RouteTag>(c, route, h)) {}
    std::function<void(int)> onFocus;
    bool active() const { return isOn(ctx, onParam); }
    int route() const { return choiceOf(ctx, routeParam); }
    Colour hueOf() const { return hue; }
    // How loud the lane is right now, 0..1: its level after modulation times the amp envelope.
    float activity() const { return active() ? std::sqrt(liveNorm(ctx, levelParam) * juce::jlimit(0.f, 1.f, ctx.proc.synth().ui.source[SrcEnv1].load(std::memory_order_relaxed))) : 0.f; }
    virtual bool canOpen() const { return false; }
    void setOpen(bool o) { open = o; setTooltip(canOpen() && ! o ? "Click to open oscillator " + name : String()); setMouseCursor(canOpen() && ! o ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); resized(); }
    bool isOpen() const { return open; }
    virtual void refresh() { const bool off = ! active(); for (ParamWidget* w : { (ParamWidget*) &fader, (ParamWidget*) &levelKnob, (ParamWidget*) &panKnob, (ParamWidget*) &tag }) w->setDimmed(off); repaint(); }
    virtual bool hasStage(Stage) const { return true; }

    Box cell(Stage s) const { return { kStage[s].x, 0, kStage[s].w, getHeight() }; }
    Box inner(Stage s) const {
        const int pad = open ? 8 : (getHeight() - (canOpen() ? 42 : 40)) / 2;
        return cell(s).withTrimmedLeft(s == Wave ? kTab + 8 : 6).withTrimmedRight(6).reduced(0, pad);
    }

    void paint(Graphics& g) override {
        const auto& t = flow(ctx.theme);
        const bool on = active();
        for (int s = 0; s < kStages; ++s) {
            if (! hasStage((Stage) s)) continue;
            const auto r = cell((Stage) s).toFloat();
            const bool live = on && stageLive((Stage) s);
            g.setColour(on ? t.panel : mix(t.bg, t.panel, 0.45f)); g.fillRoundedRectangle(r, t.corner);
            g.setColour(live ? hue : (on ? mix(t.line, hue, 0.35f) : t.line)); g.drawRoundedRectangle(r.reduced(0.7f), t.corner, live ? 1.4f : 1.f);
        }
        const Rect tab(0, 0, kTab, (float) getHeight());
        Path p; p.addRoundedRectangle(tab.getX(), tab.getY(), tab.getWidth(), tab.getHeight(), t.corner, t.corner, true, false, true, false);
        g.setColour(on ? hue : mix(t.bg, t.line, 0.42f)); g.fillPath(p);
        g.setColour(on ? FlowTheme::onColour(hue) : mix(t.textDim, hue, 0.5f));
        const bool letter = name.length() == 1;
        drawFit(g, name, letter ? tab.withHeight(open ? 40.f : 27.f).withTrimmedTop(open ? 6.f : 3.f).withTrimmedRight(open ? 0.f : 9.f) : tab.withHeight(24).withTrimmedTop(4).reduced(2, 0), t.font(letter ? (open ? 27.f : 20.f) : 10.f, Weight::Bold), Just::centred);
        if (canOpen() && ! open) paintIcon(g, Icon::Down, Rect(9, 9).withCentre({ 26.f, 16.f }), (on ? FlowTheme::onColour(hue) : t.textDim).withMultipliedAlpha(isMouseOver(true) ? 1.f : 0.7f));
    }
    void resized() override {
        power.setBounds(Box(0, 0, kTab, getHeight()).removeFromTop(open ? 66 : getHeight() - 4).removeFromBottom(18).withSizeKeepingCentre(18, 18));
        tag.setBounds(kTagX, getHeight() / 2 - 9, kTagWidth, 18);
        auto r = inner(Level);
        fader.setVisible(open); levelKnob.setVisible(! open);
        if (open) { seat(panKnob, r.removeFromBottom(kFoot)); r.removeFromBottom(6); fader.setBounds(r.reduced(9, 0)); }
        else { levelKnob.setBounds(r.removeFromLeft(r.getWidth() / 2)); panKnob.setBounds(r); }
        place();
    }
    void mouseEnter(const juce::MouseEvent&) override { repaint(0, 0, kTab, getHeight()); }
    void mouseExit(const juce::MouseEvent&) override { repaint(0, 0, kTab, getHeight()); }
    void mouseUp(const juce::MouseEvent& e) override { if (canOpen() && ! open && e.mouseWasClicked() && onFocus) onFocus(id); }

protected:
    virtual void place() = 0;
    virtual bool stageLive(Stage) const { return true; }
    Ctx& ctx; const int id; const Colour hue; const String name; const int onParam, levelParam, routeParam;
    bool open = false;
    Shelf shelf;
    Toggle& power; Fader& fader; Knob &levelKnob, &panKnob; RouteTag& tag;
};

String shortWarp(int mode) {
    if (mode == WarpSineRemap) return "REMAP";
    if (mode == WarpQuantize) return "QUANT";
    return String(warpNames()[(size_t) mode]).toUpperCase();
}

class OscLane final : public Lane {
public:
    OscLane(Ctx& c, int o)
        : Lane(c, o, c.theme.osc[(size_t) o], String::charToString((juce::juce_wchar) ('A' + o)), P::osc(o, P::OscOn), P::osc(o, P::OscLevel), P::osc(o, P::OscPan), P::osc(o, P::OscRoute)),
          osc(o),
          table(knobless<Choice>(P::OscTable, true)), tableSmall(knobless<Choice>(P::OscTable, false)),
          stack(shelf.add<WavetableView>(c, o, WavetableView::Style::Stack3D)), single(shelf.add<WavetableView>(c, o, WavetableView::Style::Filled)),
          pos(knob(P::OscPos)), oct(box(P::OscOctave)), semi(box(P::OscSemi)), fine(box(P::OscFine)), pitch(knob(P::OscPitch)), key(shelf.add<Toggle>(c, P::osc(o, P::OscKeytrack), hue, "KEY")), restart(shelf.add<Toggle>(c, P::anew(o), hue, "RESTART")),
          phase(knob(P::OscPhase)), rand(knob(P::OscPhaseRand)),
          warp { &knobless<Choice>(P::OscWarp1, false), &knobless<Choice>(P::OscWarp2, false) }, amount { &knob(P::OscWarp1Amt), &knob(P::OscWarp2Amt) },
          voices(shelf.add<NumberBox>(c, P::osc(o, P::OscUnison), hue, "VOICES")), detune(knob(P::OscDetune)), blend(knob(P::OscBlend)), width(knob(P::OscWidth)),
          filtOn(shelf.add<Toggle>(c, P::osc(o, P::OscFiltOn), hue)), filtType(knobless<Choice>(P::OscFiltType, true)), curve(shelf.add<FilterView>(c, o, hue)),
          cutoff(knob(P::OscCutoff)), res(knob(P::OscRes)), drive(knob(P::OscDrive)), var(knob(P::OscVar)), fmix(knob(P::OscFiltMix)), fkey(knob(P::OscFiltKey)) {}

    bool canOpen() const override { return true; }
    int warpMode(int slot) const { return choiceOf(ctx, P::osc(osc, slot == 0 ? P::OscWarp1 : P::OscWarp2)); }
    bool filterOn() const { return isOn(ctx, P::osc(osc, P::OscFiltOn)); }
    bool stacked() const { return choiceOf(ctx, P::osc(osc, P::OscUnison)) > 1; }
    // Vertical centre of a warp slot, for links from other lanes.
    int warpY(int slot) const { return open ? warp[(size_t) slot]->getBounds().getCentreY() : getHeight() / 2 + (slot == 0 ? -8 : 8); }

    void refresh() override {
        Lane::refresh();
        const bool on = active(), f = on && filterOn();
        for (ParamWidget* w : std::initializer_list<ParamWidget*> { &table, &tableSmall, &pos, &oct, &semi, &fine, &pitch, &key, &restart, &phase, &rand, &voices }) w->setDimmed(! on);
        for (ParamWidget* w : std::initializer_list<ParamWidget*> { &detune, &blend, &width }) w->setDimmed(! on || ! stacked());
        for (ParamWidget* w : std::initializer_list<ParamWidget*> { &filtType, &cutoff, &res, &drive, &var, &fmix, &fkey }) w->setDimmed(! f);
        filtOn.setDimmed(! on);
        for (int i = 0; i < 2; ++i) {
            warp[(size_t) i]->setDimmed(! on);
            amount[(size_t) i]->setDimmed(! on || warpMode(i) == WarpOff);
            amount[(size_t) i]->setLabel(open ? String("AMOUNT") : (warpMode(i) == WarpOff ? "WARP " + String(i + 1) : shortWarp(warpMode(i))));
        }
    }

protected:
    bool stageLive(Stage s) const override {
        if (s == Warp) return warpMode(0) != WarpOff || warpMode(1) != WarpOff;
        if (s == Unison) return stacked();
        if (s == Filter) return filterOn();
        return true;
    }
    void place() override {
        for (juce::Component* w : std::initializer_list<juce::Component*> { &table, &stack, &oct, &semi, &fine, &pitch, &key, &restart, &phase, &rand, warp[0], warp[1], &blend, &width, &filtType, &drive, &var, &fmix, &fkey }) w->setVisible(open);
        for (juce::Component* w : std::initializer_list<juce::Component*> { &tableSmall, &single }) w->setVisible(! open);
        auto w = inner(Wave), p = inner(Warp), u = inner(Unison), f = inner(Filter);
        if (open) {
            // three rows shared by every stage: selectors, the main control with its graph, details
            auto rows = [](Box& r) { auto top = r.removeFromTop(22); r.removeFromTop(6); auto foot = r.removeFromBottom(kFoot); r.removeFromBottom(6); return std::pair(top, foot); };
            auto [wTop, wFoot] = rows(w);
            restart.setBounds(wTop.removeFromRight(54)); wTop.removeFromRight(4);
            key.setBounds(wTop.removeFromRight(36)); wTop.removeFromRight(4);
            table.setBounds(wTop);
            seat(pos, w.removeFromRight(80)); w.removeFromRight(4);
            stack.setBounds(w);
            for (auto* b : { &oct, &semi, &fine }) { b->setBounds(wFoot.removeFromLeft(34).withTrimmedTop(6)); wFoot.removeFromLeft(3); }
            seat(pitch, wFoot.removeFromLeft(44));
            seat(rand, wFoot.removeFromRight(36)); seat(phase, wFoot.removeFromRight(38));

            for (int i = 0; i < 2; ++i) {
                auto half = i == 0 ? p.withHeight(p.getHeight() / 2 - 3) : p.withTop(p.getBottom() - p.getHeight() / 2 + 3);
                warp[(size_t) i]->setBounds(half.removeFromTop(22)); half.removeFromTop(2);
                seat(*amount[(size_t) i], half);
            }
            auto [uTop, uFoot] = rows(u);
            voices.setBounds(uTop);
            seat(detune, u, 76);
            seat(blend, uFoot.removeFromLeft(uFoot.getWidth() / 2)); seat(width, uFoot);

            auto [fTop, fFoot] = rows(f);
            filtOn.setBounds(fTop.removeFromLeft(22)); fTop.removeFromLeft(4); filtType.setBounds(fTop);
            seat(cutoff, f.removeFromRight(72)); f.removeFromRight(4);
            curve.setBounds(f);
            const int step = fFoot.getWidth() / 5;
            int i = 0; for (auto* k : { &res, &drive, &var, &fmix, &fkey }) seat(*k, { fFoot.getX() + step * i++, fFoot.getY(), step, fFoot.getHeight() });
        } else {
            single.setBounds(w.removeFromLeft(78)); w.removeFromLeft(5);
            pos.setBounds(w.removeFromRight(42)); w.removeFromRight(3);
            tableSmall.setBounds(w.withSizeKeepingCentre(w.getWidth(), 22));
            amount[0]->setBounds(p.removeFromLeft(p.getWidth() / 2)); amount[1]->setBounds(p);
            detune.setBounds(u.removeFromRight(44)); voices.setBounds(u.removeFromLeft(36).withTrimmedTop(6));
            filtOn.setBounds(f.removeFromLeft(20).withSizeKeepingCentre(20, 20)); f.removeFromLeft(4);
            res.setBounds(f.removeFromRight(40)); cutoff.setBounds(f.removeFromRight(44)); f.removeFromRight(2);
            curve.setBounds(f);
        }
        refresh();
    }

private:
    Knob& knob(int p) { return shelf.add<Knob>(ctx, P::osc(osc, p), hue); }
    NumberBox& box(int p) { return shelf.add<NumberBox>(ctx, P::osc(osc, p), hue); }
    template <class T> T& knobless(int p, bool arrows) { return shelf.add<T>(ctx, P::osc(osc, p), hue, arrows); }

    const int osc;
    Choice &table, &tableSmall; WavetableView &stack, &single;
    Knob& pos; NumberBox &oct, &semi, &fine; Knob& pitch; Toggle &key, &restart; Knob &phase, &rand;
    std::array<Choice*, 2> warp; std::array<Knob*, 2> amount;
    NumberBox& voices; Knob &detune, &blend, &width;
    Toggle& filtOn; Choice& filtType; FilterView& curve; Knob &cutoff, &res, &drive, &var, &fmix, &fkey;
};

class SubLane final : public Lane {
public:
    explicit SubLane(Ctx& c) : Lane(c, LaneSub, c.theme.sub, "SUB", P::sub(P::SubOn), P::sub(P::SubLevel), P::sub(P::SubPan), P::sub(P::SubRoute)),
        glyph(shelf.add<Glyph>(c, Glyph::SubWave, hue)), shape(shelf.add<Choice>(c, P::sub(P::SubShape), hue)),
        oct(shelf.add<NumberBox>(c, P::sub(P::SubOctave), hue)), semi(shelf.add<NumberBox>(c, P::sub(P::SubSemi), hue)), restart(shelf.add<Toggle>(c, P::anew(kNumOsc), hue, "RESTART")) {}
    bool hasStage(Stage s) const override { return s == Wave || s == Level; }
    void refresh() override { Lane::refresh(); for (ParamWidget* w : std::initializer_list<ParamWidget*> { &shape, &oct, &semi, &restart }) w->setDimmed(! active()); glyph.repaint(); }
protected:
    void place() override {
        auto w = inner(Wave);
        glyph.setBounds(w.removeFromLeft(84)); w.removeFromLeft(6);
        semi.setBounds(w.removeFromRight(34).withTrimmedTop(5)); w.removeFromRight(4);
        oct.setBounds(w.removeFromRight(34).withTrimmedTop(5)); w.removeFromRight(6);
        w = w.withSizeKeepingCentre(w.getWidth(), 41);
        shape.setBounds(w.removeFromTop(21)); restart.setBounds(w.removeFromBottom(17));
    }
private:
    Glyph& glyph; Choice& shape; NumberBox &oct, &semi; Toggle& restart;
};

class NoiseLane final : public Lane {
public:
    explicit NoiseLane(Ctx& c) : Lane(c, LaneNoise, c.theme.noise, "NOISE", P::noise(P::NoiOn), P::noise(P::NoiLevel), P::noise(P::NoiPan), P::noise(P::NoiRoute)),
        glyph(shelf.add<Glyph>(c, Glyph::NoiseGrain, hue)), tilt(shelf.add<Glyph>(c, Glyph::ToneTilt, hue)), type(shelf.add<Choice>(c, P::noise(P::NoiType), hue)),
        width(shelf.add<Knob>(c, P::noise(P::NoiWidth), hue)), tone(shelf.add<Knob>(c, P::noise(P::NoiTone), hue)), key(shelf.add<Knob>(c, P::noise(P::NoiKeytrack), hue)) {}
    bool hasStage(Stage s) const override { return s != Warp; }
    void refresh() override { Lane::refresh(); for (ParamWidget* w : std::initializer_list<ParamWidget*> { &type, &width, &tone, &key }) w->setDimmed(! active()); glyph.repaint(); tilt.repaint(); }
protected:
    void place() override {
        auto w = inner(Wave), f = inner(Filter);
        glyph.setBounds(w.removeFromLeft(84)); w.removeFromLeft(6);
        type.setBounds(w.withSizeKeepingCentre(w.getWidth(), 22));
        width.setBounds(inner(Unison).removeFromRight(44));
        f.removeFromLeft(24);
        key.setBounds(f.removeFromRight(40)); tone.setBounds(f.removeFromRight(44)); f.removeFromRight(2);
        tilt.setBounds(f);
    }
private:
    Glyph &glyph, &tilt; Choice& type; Knob &width, &tone, &key;
};

// ================================================================ drawer pages
class EnvPage final : public juce::Component {
public:
    explicit EnvPage(Ctx& c) : ctx(c), shelf(*this) {
        for (int i = 0; i < kNumEnv; ++i) {
            const auto hue = c.theme.sourceColour(SrcEnv1 + i);
            views[(size_t) i] = &shelf.add<EnvView>(c, i);
            for (int k = 0; k < 6; ++k) knobs[(size_t) i][(size_t) k] = &shelf.add<Knob>(c, P::env(i, P::EnvDelay + k), hue);
        }
    }
    void resized() override {
        for (int i = 0; i < kNumEnv; ++i) {
            auto r = column(i);
            r.removeFromTop(20);
            auto row = r.removeFromBottom(46); r.removeFromBottom(8);
            views[(size_t) i]->setBounds(r);
            for (int k = 0; k < 6; ++k) knobs[(size_t) i][(size_t) k]->setBounds(row.getX() + row.getWidth() * k / 6, row.getY(), row.getWidth() * (k + 1) / 6 - row.getWidth() * k / 6, row.getHeight());
        }
    }
    void paint(Graphics& g) override {
        for (int i = 0; i < kNumEnv; ++i) {
            const auto head = column(i).removeFromTop(16).toFloat();
            g.setColour(ctx.theme.text); drawFit(g, "Envelope " + String(i + 1), head, ctx.theme.font(12.f, Weight::Medium), Just::centredLeft);
            caption(g, ctx.theme, i == 0 ? String("shapes the loudness") : routeCount(ctx, SrcEnv1 + i), head, Just::centredRight, 10.5f);
        }
    }
private:
    Box column(int i) const { const int gap = 16, w = (getWidth() - 3 * gap) / kNumEnv; return { i * (w + gap), 0, w, getHeight() }; }
    Ctx& ctx; Shelf shelf; std::array<EnvView*, kNumEnv> views {}; std::array<std::array<Knob*, 6>, kNumEnv> knobs {};
};

class LfoPage final : public juce::Component, private juce::ChangeListener {
public:
    explicit LfoPage(Ctx& c) : ctx(c), shelf(*this), view(shelf.add<LfoView>(c, 0)), sync(shelf.add<Toggle>(c, P::lfo(0, P::LfoSync), c.theme.lfo, "SYNC")), mode(shelf.add<Choice>(c, P::lfo(0, P::LfoModeP), c.theme.lfo)),
        rate(shelf.add<RateKnob>(c, P::lfo(0, P::LfoRate), P::lfo(0, P::LfoDiv), P::lfo(0, P::LfoSync), c.theme.lfo)) {
        constexpr int ids[] { P::LfoPhase, P::LfoDelay, P::LfoRise, P::LfoSmooth };
        for (size_t i = 0; i < 4; ++i) knobs[i] = &shelf.add<Knob>(c, P::lfo(0, ids[i]), c.theme.lfo);
        ctx.proc.structureChanged.addChangeListener(this);
        if (const int s = c.selection.source(); s >= SrcLfo1 && s <= SrcLfo8) select(s - SrcLfo1);
    }
    ~LfoPage() override { ctx.proc.structureChanged.removeChangeListener(this); }
    void select(int i) {
        if (i == lfo) return;
        lfo = i;
        constexpr int ids[] { P::LfoPhase, P::LfoDelay, P::LfoRise, P::LfoSmooth };
        const auto hue = ctx.theme.sourceColour(SrcLfo1 + i);
        view.setLfo(i); sync.setParam(P::lfo(i, P::LfoSync)); mode.setParam(P::lfo(i, P::LfoModeP));
        for (size_t k = 0; k < 4; ++k) { knobs[k]->setParam(P::lfo(i, ids[k])); knobs[k]->setTint(hue); }
        rate.setParams(P::lfo(i, P::LfoRate), P::lfo(i, P::LfoDiv), P::lfo(i, P::LfoSync));
        repaint();
    }
    int selected() const { return lfo; }
    void resized() override {
        auto r = getLocalBounds(); r.removeFromLeft(kThumbs + 14);
        auto side = r.removeFromRight(216); r.removeFromRight(14);
        view.setBounds(r);
        side.removeFromTop(20);
        auto top = side.removeFromTop(104);
        rate.setBounds(top.removeFromLeft(104)); top.removeFromLeft(12);
        top = top.withSizeKeepingCentre(top.getWidth(), 58);
        sync.setBounds(top.removeFromTop(24)); mode.setBounds(top.removeFromBottom(24));
        side = side.removeFromBottom(70);
        for (int i = 0; i < 4; ++i) knobs[(size_t) i]->setBounds(side.getX() + i * side.getWidth() / 4, side.getY(), side.getWidth() / 4, side.getHeight());
    }
    void paint(Graphics& g) override {
        const auto& t = flow(ctx.theme);
        for (int i = 0; i < kNumLfo; ++i) {
            const auto r = thumb(i).toFloat();
            const bool sel = i == lfo;
            const auto hue = t.sourceColour(SrcLfo1 + i);
            t.paintDisplay(g, r);
            if (sel) { g.setColour(hue.withAlpha(0.14f)); g.fillRect(r.reduced(1)); g.setColour(hue); g.drawRect(r, 2.f); }
            const auto in = r.reduced(7, 9).withTrimmedLeft(11);
            Path p; const auto& s = ctx.proc.lfoShape(i);
            for (int k = 0; k <= 60; ++k) { const float x = (float) k / 60.f; const Pt q(in.getX() + x * in.getWidth(), in.getBottom() - shapeEval(s, x) * in.getHeight()); k == 0 ? p.startNewSubPath(q) : p.lineTo(q); }
            g.setColour(sel ? hue : mix(hue, t.display, 0.25f)); g.strokePath(p, juce::PathStrokeType(1.5f));
            g.setColour(sel ? t.text : t.textDim); g.setFont(t.numberFont(11.f)); g.drawText(String(i + 1), r.reduced(6, 4), Just::topLeft, false);
        }
        g.setColour(t.text); drawFit(g, "LFO " + String(lfo + 1), Rect((float) getWidth() - 216, 0, 216, 16), t.font(12.f, Weight::Medium), Just::centredLeft);
        caption(g, t, routeCount(ctx, SrcLfo1 + lfo), Rect((float) getWidth() - 216, 0, 216, 16), Just::centredRight, 10.5f);
    }
    void mouseDown(const juce::MouseEvent& e) override { for (int i = 0; i < kNumLfo; ++i) if (thumb(i).contains(e.getPosition())) { ctx.selection.setSource(SrcLfo1 + i); select(i); } }
    void mouseDrag(const juce::MouseEvent& e) override { for (int i = 0; i < kNumLfo; ++i) if (thumb(i).contains(e.getMouseDownPosition())) detail::dragSource(ctx, *this, SrcLfo1 + i, e); }
private:
    static constexpr int kThumbs = 134;
    Box thumb(int i) const { const int h = (getHeight() - 3 * 6) / 4; return { (i % 2) * 70, (i / 2) * (h + 6), 64, h }; }
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }
    Ctx& ctx; Shelf shelf; int lfo = 0;
    LfoView& view; Toggle& sync; Choice& mode; RateKnob& rate; std::array<Knob*, 4> knobs {};
};

class MatrixPage final : public juce::Component {
public:
    explicit MatrixPage(Ctx& c) : matrix(c) { addAndMakeVisible(matrix); }
    void resized() override { matrix.setBounds(getLocalBounds()); }
private:
    MatrixView matrix;
};

class ArpPage final : public juce::Component, private FrameClock::Listener {
public:
    explicit ArpPage(Ctx& c) : ctx(c), shelf(*this), on(shelf.add<Toggle>(c, P::arp(P::ArpOn), c.theme.accent, "ARP")), latch(shelf.add<Toggle>(c, P::arp(P::ArpLatch), c.theme.accent, "LATCH")), pattern(shelf.add<Toggle>(c, P::arp(P::ArpPattern), c.theme.accent, "PATTERN")),
        mode(shelf.add<Choice>(c, P::arp(P::ArpModeP), c.theme.accent, true)), steps(shelf.add<ArpView>(c)) {
        for (int p : { P::ArpDiv, P::ArpGate, P::ArpSwing, P::ArpOctaves, P::ArpTranspose, P::ArpChance }) play.push_back(&shelf.add<Knob>(c, P::arp(p), c.theme.accent));
        for (int p : { P::ArpLength, P::ArpVelAmt }) pat.push_back(&shelf.add<Knob>(c, P::arp(p), c.theme.accent));
        ctx.clock.add(this);
    }
    ~ArpPage() override { ctx.clock.remove(this); }
    void resized() override {
        auto r = getLocalBounds();
        auto top = r.removeFromTop(66); r.removeFromTop(8);
        steps.setBounds(r);
        auto left = top.removeFromLeft(160);
        auto a = left.removeFromTop(30); on.setBounds(a.removeFromLeft(77)); a.removeFromLeft(6); latch.setBounds(a);
        mode.setBounds(left.removeFromBottom(26));
        auto right = top.removeFromRight(230);
        for (int i = (int) pat.size(); --i >= 0;) pat[(size_t) i]->setBounds(right.removeFromRight(64));
        pattern.setBounds(right.withSizeKeepingCentre(84, 26));
        top.reduce(18, 0);
        for (size_t i = 0; i < play.size(); ++i) play[i]->setBounds(top.getX() + (int) i * top.getWidth() / (int) play.size(), top.getY(), top.getWidth() / (int) play.size(), top.getHeight());
    }
private:
    void frame() override {
        const int now = (isOn(ctx, P::arp(P::ArpOn)) ? 1 : 0) | (isOn(ctx, P::arp(P::ArpPattern)) ? 2 : 0);
        if (now == bits) return;
        bits = now;
        for (auto* k : play) k->setDimmed((now & 1) == 0);
        for (auto* k : pat) k->setDimmed(now != 3);
        mode.setDimmed((now & 1) == 0); latch.setDimmed((now & 1) == 0); pattern.setDimmed((now & 1) == 0);
    }
    Ctx& ctx; Shelf shelf; Toggle &on, &latch, &pattern; Choice& mode; ArpView& steps; std::vector<Knob*> play, pat; int bits = -1;
};

class GlobalPage final : public juce::Component {
public:
    explicit GlobalPage(Ctx& c) : ctx(c), shelf(*this) {
        const auto k = c.theme.accent;
        mode = &shelf.add<Choice>(c, P::glo(P::GloVoiceMode), k); poly = &shelf.add<Knob>(c, P::glo(P::GloPolyphony), k, "VOICES"); vel = &shelf.add<Knob>(c, P::glo(P::GloVelSens), k, "VELOCITY");
        glideMode = &shelf.add<Choice>(c, P::glo(P::GloGlideMode), k); glide = &shelf.add<Knob>(c, P::glo(P::GloGlide), k, "TIME");
        tune = &shelf.add<Knob>(c, P::glo(P::GloTune), k); trans = &shelf.add<Knob>(c, P::glo(P::GloTranspose), k, "TRANSPOSE"); pitch = &shelf.add<Knob>(c, P::glo(P::GloPitch), k);
        up = &shelf.add<NumberBox>(c, P::glo(P::GloBendUp), k, "BEND UP"); down = &shelf.add<NumberBox>(c, P::glo(P::GloBendDown), k, "BEND DOWN");
        volume = &shelf.add<Knob>(c, P::glo(P::GloVolume), k); limit = &shelf.add<Toggle>(c, P::glo(P::GloLimiter), k, "LIMITER"); vary = &shelf.add<Toggle>(c, P::gloMore(P::GmVary), k, "VARY");
    }
    void resized() override {
        // dials above, selectors below, both on common lines
        auto row = [](Box& b) { auto r = b.removeFromBottom(26); b.removeFromBottom(22); return r; };
        auto spread = [](Box b, std::initializer_list<juce::Component*> ks) { const int w = b.getWidth() / (int) ks.size(); for (auto* k : ks) seat(*k, b.removeFromLeft(w), 88); };
        auto a = group(0); mode->setBounds(row(a)); spread(a, { poly, vel });
        a = group(1); glideMode->setBounds(row(a)); spread(a, { glide });
        a = group(2); { auto b = row(a); up->setBounds(b.removeFromLeft(b.getWidth() / 2 - 5)); b.removeFromLeft(10); down->setBounds(b); } spread(a, { tune, trans, pitch });
        a = group(3); { auto b = row(a); limit->setBounds(b.removeFromLeft(b.getWidth() / 2 - 5)); b.removeFromLeft(10); vary->setBounds(b); } seat(*volume, a, 112);
    }
    void paint(Graphics& g) override {
        const char* names[] { "Voices", "Glide", "Pitch", "Output" };
        for (int i = 0; i < 4; ++i) {
            const auto r = area(i).toFloat();
            g.setColour(ctx.theme.text); drawFit(g, names[i], r.withHeight(16), ctx.theme.font(12.f, Weight::Medium), Just::centredLeft);
            if (i > 0) { g.setColour(ctx.theme.line); g.fillRect(Rect(r.getX() - 14, 0, 1, (float) getHeight())); }
        }
    }
private:
    Box area(int i) const { constexpr int w[] { 196, 124, 304, 0 }; int x = 0; for (int k = 0; k < i; ++k) x += w[k] + 28; return { x, 0, i == 3 ? getWidth() - x : w[i], getHeight() }; }
    Box group(int i) const { return area(i).withTrimmedTop(24); }
    Ctx& ctx; Shelf shelf;
    Choice *mode, *glideMode; Knob *poly, *vel, *glide, *tune, *trans, *pitch, *volume; NumberBox *up, *down; Toggle *limit, *vary;
};

// The selected effect: controls on the left, what it does to the sound on the right.
class FxPage final : public juce::Component {
public:
    explicit FxPage(Ctx& c) : ctx(c) { show(c.selection.fxUnit()); }
    void show(int u) {
        if (u == unit) return;
        unit = u;
        power = std::make_unique<Toggle>(ctx, P::fx(u, P::FxOn), ctx.theme.fx);
        panel = std::make_unique<FxPanel>(ctx, u, false);
        if (u == P::FxEq) graph = std::make_unique<EqView>(ctx);
        else if (P::fxKind(u) == P::FxFilter) graph = std::make_unique<FilterView>(ctx, FilterView::whichFx(u), ctx.theme.fx);
        else if (u == P::FxMouth) graph = std::make_unique<MouthView>(ctx, ctx.theme.fx);
        else if (u == P::FxGrind) graph = std::make_unique<GrindView>(ctx, ctx.theme.fx);
        else graph = std::make_unique<ScopeView>(ctx, ScopeView::Mode::Spectrum, ctx.theme.accent);
        for (auto* k : { (juce::Component*) power.get(), (juce::Component*) panel.get(), graph.get() }) addAndMakeVisible(k);
        resized(); repaint();
    }
    void resized() override {
        if (getWidth() < 100) return;
        auto r = getLocalBounds();
        auto right = r.removeFromRight(kGraph); r.removeFromRight(16);
        right.removeFromTop(20); graph->setBounds(right);
        auto head = r.removeFromTop(24); power->setBounds(head.removeFromLeft(22).withHeight(22)); r.removeFromTop(4);
        panel->setBounds(r);
    }
    void paint(Graphics& g) override {
        const auto& t = ctx.theme;
        g.setColour(t.text); drawFit(g, fxName(unit), Rect(30, 0, 260, 22), t.font(15.f, Weight::Medium), Just::centredLeft);
        caption(g, t, unit == P::FxEq ? "Drag a band; wheel changes its width" : (P::fxKind(unit) == P::FxFilter ? "Drag for cutoff and resonance" : (unit == P::FxMouth ? "Click a shape to change it" : (unit == P::FxGrind ? "Drag the filters between the stages" : "Output spectrum; click for the waveform"))), Rect((float) (getWidth() - kGraph), 0, (float) kGraph, 14), Just::centredLeft, 10.5f);
    }
private:
    static constexpr int kGraph = 300;
    Ctx& ctx; int unit = -1; std::unique_ptr<Toggle> power; std::unique_ptr<FxPanel> panel; std::unique_ptr<juce::Component> graph;
};

// ================================================================ the layout
class FlowLayout final : public Layout, private FrameClock::Listener, private juce::ChangeListener {
public:
    enum Drawer { Envelopes, Lfos, Strike, Steps, Matrix, Arp, Global, Effect, kDrawers };

    explicit FlowLayout(Ctx& c)
        : Layout(c), shelf(*this), presets(shelf.add<PresetBar>(c)), scope(shelf.add<ScopeView>(c, ScopeView::Mode::Wave, c.theme.accent)), switcher(shelf.add<LayoutSwitcher>(c)),
          mainOn(shelf.add<Toggle>(c, P::filt(P::FltOn), c.theme.filter)), mainType(shelf.add<Choice>(c, P::filt(P::FltType), c.theme.filter, true)), mainCurve(shelf.add<FilterView>(c, FilterView::Main, c.theme.filter)),
          order(shelf.add<FxOrderList>(c, true)), meter(shelf.add<MeterView>(c, true)), volume(shelf.add<Knob>(c, P::glo(P::GloVolume), c.theme.accent, "VOL")), limiter(shelf.add<Toggle>(c, P::glo(P::GloLimiter), c.theme.accent, "LIMIT")),
          tabs(shelf.add<Tabs>(c, juce::StringArray { "Envelopes", "LFOs", "Strike", "Steps", "Matrix", "Arp", "Global", "Effect" }, true)), keys(shelf.add<KeyboardStrip>(c, true)) {
        for (int i = 0; i < kNumOsc; ++i) lanes[(size_t) i] = oscs[(size_t) i] = &shelf.add<OscLane>(c, i);
        lanes[LaneSub] = &shelf.add<SubLane>(c); lanes[LaneNoise] = &shelf.add<NoiseLane>(c);
        for (auto* l : lanes) l->onFocus = [this](int i) { setFocus(i); };
        for (int p : { P::FltCutoff, P::FltRes, P::FltDrive, P::FltVar, P::FltMix, P::FltKey }) mainKnobs.push_back(&shelf.add<Knob>(c, P::filt(p), c.theme.filter));

        for (int s = 1; s < kNumSources; ++s) {
            if (s >= SrcMacro1 && s <= SrcMacro8) continue;
            auto& chip = shelf.add<ModChip>(c, s);
            chip.onClick = [this, s] {                       // the matrix highlights the source instead
                if (drawer == Matrix) return;
                if (s >= SrcEnv1 && s <= SrcEnv4) tabs.select(Envelopes);
                if (s >= SrcLfo1 && s <= SrcLfo8) tabs.select(Lfos);
                if (s >= SrcStep1 && s <= SrcStep4) tabs.select(Steps);
            };
            chips.push_back(&chip);
        }
        for (int i = 0; i < kNumMacro; ++i) macros.push_back(&shelf.add<MacroKnob>(c, i));

        pagesById = { &shelf.add<EnvPage>(c), &shelf.add<LfoPage>(c), &shelf.add<StrikePanel>(c, c.theme.accent), &shelf.add<StepsPanel>(c, c.theme.accent, 2), &shelf.add<MatrixPage>(c), &shelf.add<ArpPage>(c), &shelf.add<GlobalPage>(c), &shelf.add<FxPage>(c) };
        tabs.onChange = [this](int i) { setDrawer(i); };
        order.addMouseListener(this, false);
        ctx.selection.addChangeListener(this);
        ctx.proc.structureChanged.addChangeListener(this);
        ctx.clock.add(this);
        setDrawer(Envelopes);
        setSize(kWidth, kHeight);
    }
    ~FlowLayout() override {
        ctx.clock.remove(this);
        ctx.proc.structureChanged.removeChangeListener(this);
        ctx.selection.removeChangeListener(this);
        order.removeMouseListener(this);
    }

    juce::StringArray pages() const override { return { "Envelopes", "LFOs", "Strike", "Steps", "Matrix", "Arp", "Global", "Effect", "Effect EQ", "Effect Filter", "Osc B open", "Osc C open", "Effect Mouth", "Effect Grinder" }; }
    void showPage(int p) override {
        const auto name = pages()[p];
        if (name == "Effect EQ") ctx.selection.setFxUnit(P::FxEq);
        if (name == "Effect Filter") ctx.selection.setFxUnit(P::FxFilter);
        if (name == "Effect Mouth") ctx.selection.setFxUnit(P::FxMouth);
        if (name == "Effect Grinder") ctx.selection.setFxUnit(P::FxGrind);
        const bool b = name == "Osc B open", other = name == "Osc C open";
        setFocus(b ? LaneB : (other ? LaneC : LaneA));
        tabs.select(p < (int) kDrawers ? p : (b ? (int) Envelopes : (other ? (int) Lfos : (int) Effect)));
    }

    void resized() override;
    void paint(Graphics&) override;
    void mouseUp(const juce::MouseEvent& e) override { if (e.eventComponent == &order && e.mouseWasClicked() && ! e.mods.isPopupMenu() && e.x > 26) tabs.select(Effect); }

private:
    struct Wire { Path path; std::vector<Box> parts; Colour hue; bool on = false; float level = 0; int lane = -1; };      // lane -1: the merged signal

    void setFocus(int lane) {
        if (lane == focus) return;
        focus = lane; placeLanes(); buildWires(); repaint();
    }
    void setDrawer(int d) { drawer = d; for (int i = 0; i < kDrawers; ++i) pagesById[(size_t) i]->setVisible(i == d); }
    void placeLanes();
    void buildWires();
    std::array<int, kLanes> bestTracks(const std::array<std::vector<Pt>, kLanes>&) const;
    void refresh();
    uint64_t stateBits() const;
    void frame() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void drawWire(Graphics&, const Wire&) const;
    void station(Graphics&, Rect) const;

    Shelf shelf;
    PresetBar& presets; ScopeView& scope; LayoutSwitcher& switcher;
    std::array<Lane*, kLanes> lanes {}; std::array<OscLane*, kNumOsc> oscs {};
    Toggle& mainOn; Choice& mainType; FilterView& mainCurve; std::vector<Knob*> mainKnobs;
    FxOrderList& order; MeterView& meter; Knob& volume; Toggle& limiter;
    std::vector<ModChip*> chips; std::vector<MacroKnob*> macros;
    Tabs& tabs; std::array<juce::Component*, kDrawers> pagesById {}; KeyboardStrip& keys;

    int focus = LaneA, drawer = Envelopes, fxUnit = -1, voices = -1; uint64_t bits = 0;
    std::vector<Wire> wires;                       // thin ones first
    std::vector<Rect> stations;
    struct Link { Path path, arrow; Colour hue; }; std::vector<Link> links;      // one lane modulating another
};

void FlowLayout::placeLanes() {
    int y = kFlowTop;
    for (int i = 0; i < kLanes; ++i) {
        const int h = i >= LaneSub ? kSimpleHeight : (i == focus ? kOpenHeight : kCompactHeight);
        lanes[(size_t) i]->setBounds(kEdge, y, kLaneWidth, h);
        lanes[(size_t) i]->setOpen(i == focus);
        y += h + kLaneGap;
    }
}

void FlowLayout::resized() {
    presets.setBounds(kEdge + kStage[Warp].x, 8, kStage[Level].end() - kStage[Warp].x, 28);
    switcher.setBounds(kWidth - kEdge - 140, 10, 140, 24);
    scope.setBounds(kFilterCard.getX(), 5, 192, 34);
    placeLanes();

    auto c = kFilterCard.reduced(8);
    mainOn.setBounds(c.removeFromTop(20).removeFromLeft(20)); c.removeFromTop(8);
    mainType.setBounds(c.removeFromTop(22)); c.removeFromTop(8);
    auto small = c.removeFromBottom(47); c.removeFromBottom(8);
    auto big = c.removeFromBottom(97); c.removeFromBottom(8);
    mainCurve.setBounds(c);
    seat(*mainKnobs[0], big.removeFromLeft(90)); seat(*mainKnobs[1], big, 50);
    for (int i = 0; i < 4; ++i) seat(*mainKnobs[(size_t) i + 2], { small.getX() + i * small.getWidth() / 4, small.getY(), small.getWidth() / 4, small.getHeight() });

    order.setBounds(kFxCard.withTrimmedLeft(21).withTrimmedRight(4).withTrimmedTop(26).withHeight(14 * 24));

    c = kOutCard.reduced(4, 8).withTrimmedTop(16).withTrimmedBottom(14);           // the cable comes in at the bottom
    limiter.setBounds(c.removeFromBottom(18)); c.removeFromBottom(8);
    seat(volume, c.removeFromBottom(47)); c.removeFromBottom(8);
    meter.setBounds(c.withSizeKeepingCentre(22, c.getHeight()));

    const int gap = 4, group = 14;
    const float w = (float) (kWidth - 2 * kEdge - 3 * group - 20 * gap) / 24.f;
    float x = kEdge;
    for (int i = 0; i < (int) chips.size(); ++i) {
        chips[(size_t) i]->setBounds(Rect(x, kChipsY, w, kChipsHeight).toNearestInt());
        x += w + (float) (i == 3 || i == 11 || i == 19 ? group : gap);
    }

    const Box macroCard(976, kDrawerY, kWidth - kEdge - 976, kDrawerHeight);
    tabs.setBounds(kEdge, kDrawerY, 80, kDrawerHeight);
    const Box content(kEdge + 80, kDrawerY, macroCard.getX() - 10 - kEdge - 80, kDrawerHeight);
    for (auto* p : pagesById) p->setBounds(content.reduced(12, 10));
    pagesById[Matrix]->setBounds(content.reduced(12, 4));                                    // eight whole rows
    auto m = macroCard.reduced(8, 8).withTrimmedTop(16);
    for (int i = 0; i < kNumMacro; ++i) macros[(size_t) i]->setBounds(Box(m.getX() + (i % 4) * m.getWidth() / 4, m.getY() + (i / 4) * (m.getHeight() / 2 + 3), m.getWidth() / 4, m.getHeight() / 2 - 3).reduced(3, 0));
    keys.setBounds(kEdge, kKeysY, kWidth - 2 * kEdge, kKeysHeight);
    refresh(); buildWires();
}

// ---- cables ----
namespace {
bool cross(Pt a, Pt b, Pt c, Pt d) {          // axis-aligned segments
    const bool ab = std::abs(a.y - b.y) < 0.1f, cd = std::abs(c.y - d.y) < 0.1f;
    if (ab == cd) return false;
    if (! ab) { std::swap(a, c); std::swap(b, d); }
    return c.x > juce::jmin(a.x, b.x) + 0.5f && c.x < juce::jmax(a.x, b.x) - 0.5f && a.y > juce::jmin(c.y, d.y) + 0.5f && a.y < juce::jmax(c.y, d.y) - 0.5f;
}
constexpr float kFirstTrack = 883.f, kTrack = 6.5f;
}

// Which vertical track each lane takes between the lanes and the main filter: the order with the fewest crossings.
std::array<int, kLanes> FlowLayout::bestTracks(const std::array<std::vector<Pt>, kLanes>& routes) const {
    std::array<int, kLanes> order5 { 0, 1, 2, 3, 4 }, best = order5;
    int least = 1 << 20;
    do {
        auto r = routes;
        for (int i = 0; i < kLanes; ++i) { r[(size_t) i][1].x = r[(size_t) i][2].x = kFirstTrack + kTrack * (float) order5[(size_t) i]; }
        int n = 0;
        for (int i = 0; i < kLanes; ++i) for (int j = i + 1; j < kLanes; ++j) {
            const int weight = lanes[(size_t) i]->active() && lanes[(size_t) j]->active() ? 8 : 1;
            for (size_t a = 1; a < r[(size_t) i].size(); ++a) for (size_t b = 1; b < r[(size_t) j].size(); ++b) if (cross(r[(size_t) i][a - 1], r[(size_t) i][a], r[(size_t) j][b - 1], r[(size_t) j][b])) n += weight;
        }
        if (n < least) { least = n; best = order5; }
    } while (std::next_permutation(order5.begin(), order5.end()));
    return best;
}

void FlowLayout::buildWires() {
    wires.clear(); stations.clear(); links.clear();
    const auto& t = flow(ctx.theme);
    std::array<float, kLanes> y {};
    std::array<std::vector<int>, 3> going;
    for (int i = 0; i < kLanes; ++i) { y[(size_t) i] = (float) lanes[(size_t) i]->getBounds().getCentreY(); going[(size_t) juce::jlimit(0, 2, lanes[(size_t) i]->route())].push_back(i); }

    const float left = (float) (kEdge + kTagX + kTagWidth) - 2.f, pitch = 7.f;
    std::array<std::vector<Pt>, kLanes> routes;
    auto add = [&](int lane, std::vector<Pt> rest) {
        std::vector<Pt> p { { left, y[(size_t) lane] }, { 0, y[(size_t) lane] }, { 0, rest[0].y } };
        p.insert(p.end(), rest.begin(), rest.end());
        routes[(size_t) lane] = std::move(p);
    };
    auto anyOn = [&](const std::vector<int>& v) { return std::any_of(v.begin(), v.end(), [&](int i) { return lanes[(size_t) i]->active(); }); };

    // Into the main filter: the middle sounding lane runs dead straight and the others join it side by side.
    if (const auto& v = going[RouteFilter]; ! v.empty()) {
        std::vector<int> sounding; for (size_t k = 0; k < v.size(); ++k) if (lanes[(size_t) v[k]]->active()) sounding.push_back((int) k);
        const int middle = sounding.empty() ? (int) v.size() / 2 : sounding[(sounding.size() - 1) / 2];
        float first = y[(size_t) v[(size_t) middle]] - pitch * (float) middle;
        if (const float top = (float) kFilterCard.getY() + 12; first < top) first = top + 26;                // a real bend rather than a kink
        first = juce::jmin(first, (float) kFilterCard.getBottom() - 14 - pitch * (float) (v.size() - 1));
        for (size_t k = 0; k < v.size(); ++k) add(v[k], { { (float) kFilterCard.getX(), first + pitch * (float) k } });
        stations.push_back(Rect(9, pitch * (float) (v.size() - 1) + 12).withCentre({ (float) kFilterCard.getX(), first + pitch * (float) (v.size() - 1) * 0.5f }));
    }
    // Past it: a corridor above the cards, direct lanes on the outside.
    const auto &toFx = going[RouteFx], &direct = going[RouteDirect];
    const float rail = (float) kFxCard.getX() + 10, corridor = (float) kFxCard.getY() - 12;
    const int n = (int) (toFx.size() + direct.size());
    for (size_t k = 0; k < toFx.size(); ++k) {
        const float cy = corridor - pitch * (float) (toFx.size() - 1 - k), x = rail + pitch * (float) (toFx.size() - 1 - k);
        add(toFx[k], { { x, cy }, { x, (float) kFxCard.getY() } });
    }
    for (size_t k = 0; k < direct.size(); ++k) {
        const float cy = corridor - pitch * (float) (n - 1 - (int) k), x = (float) kOutCard.getCentreX() + pitch * ((float) (direct.size() - 1 - k) - (float) (direct.size() - 1) * 0.5f);
        add(direct[k], { { x, cy }, { x, (float) kOutCard.getY() } });
    }
    if (! toFx.empty()) stations.push_back(Rect(pitch * (float) (toFx.size() - 1) + 12, 9).withCentre({ rail + pitch * (float) (toFx.size() - 1) * 0.5f, (float) kFxCard.getY() }));
    if (! direct.empty()) stations.push_back(Rect(pitch * (float) (direct.size() - 1) + 12, 9).withCentre({ (float) kOutCard.getCentreX(), (float) kOutCard.getY() }));

    const auto track = bestTracks(routes);
    // `straight`: its straight parts, so that a level change repaints the cable and not the widgets it runs around
    auto wire = [&](Path p, const std::vector<std::pair<Pt, Pt>>& straight, Colour hue, bool on, int lane) {
        Wire w; w.path = std::move(p);
        for (const auto& [a, b] : straight) w.parts.push_back(Rect(a, b).expanded(6).getSmallestIntegerContainer()); w.hue = on ? hue : mix(t.faded(hue), t.textDim, 0.25f); w.on = on; w.lane = lane;
        wires.push_back(std::move(w));
    };
    for (int i = 0; i < kLanes; ++i) {
        auto& r = routes[(size_t) i];
        r[1].x = r[2].x = kFirstTrack + kTrack * (float) track[(size_t) i];
        Path p; p.startNewSubPath(r[0]);
        std::vector<std::pair<Pt, Pt>> parts;
        for (size_t k = 1; k < r.size(); ++k) if (r[k].getDistanceFrom(r[k - 1]) > 0.3f) { p.lineTo(r[k]); parts.push_back({ r[k - 1], r[k] }); }
        wire(p.createPathWithRoundedCorners(7.f), parts, lanes[(size_t) i]->hueOf(), lanes[(size_t) i]->active(), i);
        // through the lane itself
        Path in; float x = (float) (kEdge + kStage[Wave].end());
        parts.clear();
        auto bit = [&](int to) { const Pt a(x, y[(size_t) i]), b((float) (kEdge + to), y[(size_t) i]); in.startNewSubPath(a); in.lineTo(b); parts.push_back({ a, b }); };
        for (int s = Warp; s < kStages; ++s) if (lanes[(size_t) i]->hasStage((Stage) s)) { bit(kStage[s].x); x = (float) (kEdge + kStage[s].end()); }
        bit(kTagX);
        wire(in, parts, lanes[(size_t) i]->hueOf(), lanes[(size_t) i]->active(), i);
    }
    // After the merge everything is ink.
    const bool filtered = anyOn(going[RouteFilter]), any = filtered || anyOn(toFx);
    const float fy = (float) kFxCard.getY() + 13, end = (float) kFxCard.getBottom() - 10;
    const Pt start((float) kFilterCard.getRight(), fy), in(rail, fy), top(rail, toFx.empty() ? fy : (float) kFxCard.getY()), bottom(rail, end), exit((float) kOutCard.getX(), end);
    Path trunk;
    if (toFx.empty()) { trunk.startNewSubPath(start); trunk.lineTo(in); }               // one cable round the corner
    else { Path stub; stub.startNewSubPath(start); stub.lineTo(in); wire(stub, { { start, in } }, t.fx, filtered, -1); trunk.startNewSubPath(top); }
    trunk.lineTo(bottom); trunk.lineTo(exit);
    wire(trunk.createPathWithRoundedCorners(6.f), { { start, in }, { top, bottom }, { bottom, exit } }, t.fx, any, -1);
    stations.push_back(Rect(9, 14).withCentre({ (float) kOutCard.getX(), end })); stations.push_back(Rect(9, 14).withCentre({ (float) kFxCard.getX(), fy }));
    auto depth = [this](const Wire& w) { return ! w.on ? 0 : (w.lane >= 0 && lanes[(size_t) w.lane]->route() != RouteFilter ? 1 : 2); };      // short runs into the filter stay unbroken
    std::stable_sort(wires.begin(), wires.end(), [&](const Wire& a, const Wire& b) { return depth(a) < depth(b); });

    // FM, AM and RM between lanes: from the source's wave down (or up) the gap into the warp stage.
    for (int i = 0; i < kNumOsc; ++i) for (int slot = 0; slot < 2; ++slot) {
        const int m = oscs[(size_t) i]->warpMode(slot);
        if (m < WarpFmA || ! lanes[(size_t) i]->active()) continue;
        const int from = m <= WarpFmNoise ? m - WarpFmA : (m - WarpAmA) % 3;
        if (from == i) continue;
        const float x = (float) (kEdge + kStage[Wave].end()) + 2.5f + 1.8f * (float) from, y1 = (float) (lanes[(size_t) i]->getY() + oscs[(size_t) i]->warpY(slot)), x1 = (float) (kEdge + kStage[Warp].x);
        Path p; p.startNewSubPath(x, y[(size_t) from]); p.lineTo(x, y1); p.lineTo(x1 - 3, y1);
        Path a; a.addTriangle(x1 - 5.5f, y1 - 3.5f, x1 - 5.5f, y1 + 3.5f, x1, y1);
        links.push_back({ p.createPathWithRoundedCorners(3.f), a, lanes[(size_t) from]->active() ? lanes[(size_t) from]->hueOf() : t.faded(lanes[(size_t) from]->hueOf()) });
    }
}

void FlowLayout::drawWire(Graphics& g, const Wire& w) const {
    if (std::none_of(w.parts.begin(), w.parts.end(), [&g](const Box& b) { return g.clipRegionIntersects(b); })) return;      // its bounds take in half the page
    const juce::PathStrokeType::JointStyle j = juce::PathStrokeType::curved;
    if (! w.on) { g.setColour(w.hue); g.strokePath(w.path, juce::PathStrokeType(1.4f, j)); return; }
    const float width = w.lane < 0 ? 7.f : 5.f;
    if (w.lane >= 0) { g.setColour(ctx.theme.bg); g.strokePath(w.path, juce::PathStrokeType(width + 3.f, j)); }      // keeps crossings readable
    g.setColour(w.hue); g.strokePath(w.path, juce::PathStrokeType(width, j));
    const float core = (width - 2.8f) * (1.f - w.level);                                                        // an idle cable is hollow, sound fills it
    if (core > 0.25f) { g.setColour(mix(w.hue, juce::Colours::white, 0.82f)); g.strokePath(w.path, juce::PathStrokeType(core, j)); }
}

void FlowLayout::station(Graphics& g, Rect r) const {
    g.setColour(ctx.theme.raised); g.fillRoundedRectangle(r, 4.5f);
    g.setColour(ctx.theme.text); g.drawRoundedRectangle(r.reduced(0.8f), 3.8f, 1.6f);
}

void FlowLayout::paint(Graphics& g) {
    const auto& t = flow(ctx.theme);
    g.fillAll(t.bg);
    // masthead
    if (g.clipRegionIntersects({ 0, 0, 400, 46 })) {
        g.setColour(t.text);
        juce::Font f(t.font(25.f, Weight::Bold)); f.setExtraKerningFactor(0.16f);
        g.setFont(f); g.drawText("ICHOR", Rect(kEdge, 5, 200, 34), Just::centredLeft, false);
    }
    if (g.clipRegionIntersects(kVoices)) caption(g, t, voices == 1 ? String("1 voice") : String(juce::jmax(0, voices)) + " voices", kVoices.toFloat(), Just::centredRight, 11.f);
    // stage headings
    if (g.clipRegionIntersects({ 0, 44, kWidth, 24 })) {
        const char* names[] { "WAVE", "WARP", "UNISON", "FILTER", "LEVEL" };
        for (int s = 0; s < kStages; ++s) caption(g, t, names[s], Rect((float) (kEdge + kStage[s].x + (s == Wave ? kTab + 8 : 6)), 50, 90, 14));
        caption(g, t, "TO", Rect((float) (kEdge + kTagX + 4), 50, 40, 14));
    }
    // cards after the merge
    auto card = [&](Box b, bool on) {
        if (! g.clipRegionIntersects(b)) return;
        g.setColour(on ? t.panel : mix(t.bg, t.panel, 0.45f)); g.fillRoundedRectangle(b.toFloat(), t.corner);
        g.setColour(on ? t.text : mix(t.line, t.textDim, 0.3f)); g.drawRoundedRectangle(b.toFloat().reduced(0.7f), t.corner, on ? 1.4f : 1.f);
    };
    const bool filterOn = isOn(ctx, P::filt(P::FltOn));
    card(kFilterCard, filterOn); card(kFxCard, true); card(kOutCard, true);
    g.setColour(filterOn ? t.text : t.textDim); drawFit(g, "Main filter", Rect((float) kFilterCard.getX() + 34, (float) kFilterCard.getY() + 8, 110, 20), t.font(13.f, Weight::Medium), Just::centredLeft);
    g.setColour(t.text); drawFit(g, "Effects", Rect((float) kFxCard.getX() + 24, (float) kFxCard.getY() + 4, 80, 20), t.font(13.f, Weight::Medium), Just::centredLeft);
    drawFit(g, "Out", Rect((float) kOutCard.getX() + 2, (float) kOutCard.getY() + 5, 40, 18), t.font(13.f, Weight::Medium), Just::centred);

    for (const auto& w : wires) drawWire(g, w);
    for (const auto& l : links) {
        if (! g.clipRegionIntersects(l.path.getBounds().expanded(6).getSmallestIntegerContainer())) continue;
        g.setColour(t.bg); g.strokePath(l.path, juce::PathStrokeType(3.6f));
        g.setColour(l.hue); g.strokePath(l.path, juce::PathStrokeType(1.6f)); g.fillPath(l.arrow);
    }
    // stops at the effects that are on
    const float rail = (float) kFxCard.getX() + 10, rowH = (float) order.getHeight() / (float) P::kNumFx;
    if (g.clipRegionIntersects(kFxCard.withWidth(24)))
        for (int i = 0; i < P::kNumFx; ++i) {
            if (! isOn(ctx, P::fx(ctx.proc.fxOrder()[(size_t) i], P::FxOn))) continue;
            const Pt c(rail, (float) order.getY() + rowH * ((float) i + 0.5f));
            g.setColour(t.fx); g.fillRect(Rect(rail, c.y - 1.2f, 12, 2.4f));
            g.setColour(t.raised); g.fillEllipse(Rect(10, 10).withCentre(c));
            g.setColour(t.fx); g.drawEllipse(Rect(8.6f, 8.6f).withCentre(c), 2.f);
        }
    for (const auto& s : stations) if (g.clipRegionIntersects(s.expanded(2).getSmallestIntegerContainer())) station(g, s);
    // drawer and macros
    const Box drawerCard(kEdge + 80, kDrawerY, 976 - 10 - kEdge - 80, kDrawerHeight), macroCard(976, kDrawerY, kWidth - kEdge - 976, kDrawerHeight);
    for (const auto& b : { drawerCard, macroCard }) card(b, true);
    g.setColour(t.text); drawFit(g, "Macros", Rect((float) macroCard.getX() + 12, (float) macroCard.getY() + 10, 80, 16), t.font(12.f, Weight::Medium), Just::centredLeft);
}

// ---- state ----
uint64_t FlowLayout::stateBits() const {
    uint64_t h = 1469598103934665603ull;                       // FNV-1a over everything the diagram depends on
    auto add = [&h](int v) { h = (h ^ (uint64_t) (v + 1)) * 1099511628211ull; };
    add(isOn(ctx, P::filt(P::FltOn)));
    for (const auto* l : lanes) { add(l->active()); add(l->route()); }
    for (const auto* o : oscs) { add(o->warpMode(0)); add(o->warpMode(1)); add(o->filterOn()); add(o->stacked()); }
    for (int u = 0; u < P::kNumFx; ++u) add(isOn(ctx, P::fx(u, P::FxOn)));
    return h;
}

void FlowLayout::refresh() {
    bits = stateBits();
    for (auto* l : lanes) l->refresh();
    const bool f = isOn(ctx, P::filt(P::FltOn));
    mainType.setDimmed(! f); for (auto* k : mainKnobs) k->setDimmed(! f);
}

void FlowLayout::frame() {
    if (stateBits() != bits) { refresh(); buildWires(); repaint(0, 44, kWidth, kFlowBottom - 40); }
    const auto& ui = ctx.proc.synth().ui;
    const float out = std::sqrt(juce::jlimit(0.f, 1.f, 1.6f * juce::jmax(ui.peakL.load(std::memory_order_relaxed), ui.peakR.load(std::memory_order_relaxed))));
    if (const int v = ui.voices.load(std::memory_order_relaxed); v != voices) { voices = v; repaint(kVoices); }
    for (auto& w : wires) {
        if (! w.on) continue;
        const float v = std::round(12.f * (w.lane >= 0 ? lanes[(size_t) w.lane]->activity() : out)) / 12.f;
        if (std::abs(v - w.level) > 0.01f) { w.level = v; for (const auto& r : w.parts) repaint(r); }
    }
}

void FlowLayout::changeListenerCallback(juce::ChangeBroadcaster* b) {
    if (b == &ctx.proc.structureChanged) { repaint(kFxCard); pagesById[Envelopes]->repaint(); return; }
    if (const int s = ctx.selection.source(); s >= SrcLfo1 && s <= SrcLfo8) static_cast<LfoPage*>(pagesById[Lfos])->select(s - SrcLfo1);
    if (ctx.selection.fxUnit() != fxUnit) { fxUnit = ctx.selection.fxUnit(); static_cast<FxPage*>(pagesById[Effect])->show(fxUnit); }
}

} // namespace

LayoutInfo flowLayout() {
    return { "Flow", "Follow the signal from left to right", kWidth, kHeight,
             []() -> std::unique_ptr<Theme> { return std::make_unique<FlowTheme>(); },
             [](Ctx& c) -> std::unique_ptr<Layout> { return std::make_unique<FlowLayout>(c); } };
}

} // namespace ui
