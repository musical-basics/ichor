// Layout 4, "Stage": for playing first. Black, off-white, one vermilion. No panels: alignment does that job.
// A rail on the left picks the page; every page has the same skeleton (title, name row, picture, dials) and the dock of
// modulation sources and macros below it. Colour marks what is alive: the wavetable, modulation, macros that do something.
#include "ui/Layout.h"
#include "ui/kit/ControlsDetail.h"
#include "ui/kit/Displays.h"
#include "ui/viz/Visual.h"
#include "dsp/SubNoise.h"
#include <atomic>

namespace ui {
namespace {

using namespace ichor;
using detail::drawFit;
using detail::PushButton;
using detail::textWidth;
using juce::Colour;
using juce::Component;
using juce::Graphics;
using juce::Justification;
using juce::jlimit;
using juce::jmax;
using juce::jmin;
using juce::Path;
using juce::String;
using Rect = juce::Rectangle<float>;
using Pt = juce::Point<float>;
using Area = juce::Rectangle<int>;

constexpr int kWidth = 1160, kHeight = 740;
constexpr int kMargin = 28, kRail = 88, kLeft = 148, kWide = kWidth - kMargin - kLeft;      // content column: 148 .. 1132
constexpr int kBody = 88, kBodyHeight = 520;                                               // deep pages: below the title, above the dock
constexpr int kBleed = 16;                                                                 // pages reach this far past the column so graphs with inner padding can line up with it
constexpr int kOscWide = 630, kFiltLeft = 669;                                             // two-column pages: 0 .. 630 and 669 .. 984
constexpr float kPi = juce::MathConstants<float>::pi;

// ================================================================ look
struct Ring { float band, thick, radius, inner; };
Ring ringFor(float d) {
    const float band = jlimit(2.f, 7.f, d * 0.07f), thick = jlimit(2.5f, 15.f, d * 0.105f), radius = d * 0.5f - 0.5f - band - thick * 0.5f;
    return { band, thick, radius, radius - thick * 0.5f };
}
float visible(float d) { return 2.f * ringFor(d).radius + ringFor(d).thick; }                // width of the ring itself
float knobAngle(float v) { return kPi * (1.25f + 1.5f * jlimit(0.f, 1.f, v)); }

class StageTheme final : public Theme {
public:
    bool centred = false;            // choices centred under a dial, where they stand in for its label
    bool alwaysLive = false;         // chips keep their colour even when no route count is given (matrix rows)

    StageTheme() {
        bg = display = Colour(0xff000000); panel = Colour(0xff141413); raised = Colour(0xff1c1c1b); line = Colour(0xff353432); grid = Colour(0xff201f1e);
        text = Colour(0xfff4f0e8); textDim = Colour(0xff9b9790); accent = Colour(0xffff4a1c); warn = Colour(0xffff7a55);
        osc = { accent, Colour(0xfff0e6d6), Colour(0xffc48a74) };
        sub = noise = filter = fx = Colour(0xffd9d4ca);
        env = Colour(0xfff0e6d6); lfo = Colour(0xfff59c80); macro = accent; other = textDim;
        corner = 0.f; stroke = 1.15f;
    }

    // One colour for all macros: a different hue per macro would leave the palette.
    Colour sourceColour(int s) const override { return s >= SrcMacro1 && s <= SrcMacro8 ? macro : Theme::sourceColour(s); }

    juce::Font font(float size, Weight w) const override {
        return Theme::font(size, w).withExtraKerningFactor(size >= 26.f ? -0.032f : (size >= 15.f ? -0.012f : 0.012f));
    }
    juce::Font numberFont(float size) const override { return Theme::numberFont(size).withExtraKerningFactor(size >= 20.f ? -0.03f : 0.f); }

    void paintPanel(Graphics& g, Rect r, Colour) const override { g.setColour(panel); g.fillRect(r); }
    void paintDisplay(Graphics& g, Rect r) const override { g.setColour(display); g.fillRect(r); }

    void paintKnob(Graphics& g, Rect r, const KnobState& s) const override {
        const float d = jmin(r.getWidth(), r.getHeight());
        if (d < 8) return;
        const Pt c = r.getCentre();
        const Ring k = ringFor(d);
        auto arc = [&](float from, float to, float radius, float thick, Colour col) {
            Path p; p.addCentredArc(c.x, c.y, radius, radius, 0, from, to, true);
            g.setColour(col); g.strokePath(p, juce::PathStrokeType(thick, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        };
        const bool hot = s.hover || s.dragging;
        const Colour tint = s.enabled ? s.colour : Colour(0xff4b4945);
        if (s.dropTarget) { g.setColour(s.colour.withAlpha(0.25f)); g.fillEllipse(Rect(k.inner * 2, k.inner * 2).withCentre(c)); }
        arc(knobAngle(0), knobAngle(1), k.radius, k.thick, s.dropTarget ? s.colour.withAlpha(0.55f) : (hot ? Colour(0xff403e3b) : (s.enabled ? Colour(0xff2a2927) : Colour(0xff1d1c1b))));
        const float from = s.bipolar ? 0.5f : 0.f, a = knobAngle(jmin(from, s.value)), b = knobAngle(jmax(from, s.value));
        if (b - a > 0.012f) arc(a, b, k.radius, k.thick, tint);

        const int n = jmin(3, (int) s.arcs.size());
        const float pitch = jmin(k.band / (float) jmax(1, n), 3.4f);
        for (int i = 0; i < n; ++i) {
            const auto& m = s.arcs[(size_t) i];
            const float lo = jlimit(0.f, 1.f, m.bipolar ? s.value - std::abs(m.depth) : jmin(s.value, s.value + m.depth));
            const float hi = jlimit(0.f, 1.f, m.bipolar ? s.value + std::abs(m.depth) : jmax(s.value, s.value + m.depth));
            const float mid = (lo + hi) * 0.5f, half = jmax(0.012f, (hi - lo) * 0.5f);
            arc(knobAngle(mid - half), knobAngle(mid + half), k.radius + k.thick * 0.5f + 1.f + pitch * ((float) i + 0.5f), jmax(1.3f, pitch * 0.72f), s.enabled ? m.colour : Colour(0xff4b4945));
        }
        // pointer: one stroke across the ring, reaching a little inside it
        auto across = [&](float v, float inside, float width, Colour col) {
            const float t = knobAngle(v); const Pt dir(std::sin(t), -std::cos(t));
            g.setColour(col); g.drawLine({ c + dir * (k.inner - inside), c + dir * (k.radius + k.thick * 0.5f) }, width);
        };
        const float w = jlimit(1.6f, 3.4f, d * 0.032f);
        across(s.value, jmax(1.5f, k.thick * 0.42f), w + 2.f, bg);
        across(s.value, jmax(1.5f, k.thick * 0.42f), w, s.enabled ? text : textDim.withMultipliedAlpha(0.7f));
        if (s.modulated && s.enabled) {
            const float t = knobAngle(s.live), q = jlimit(1.6f, 3.6f, k.thick * 0.3f);
            const Pt p = c + Pt(std::sin(t), -std::cos(t)) * k.radius;
            g.setColour(bg); g.fillEllipse(Rect((q + 1.4f) * 2, (q + 1.4f) * 2).withCentre(p));
            g.setColour(text); g.fillEllipse(Rect(q * 2, q * 2).withCentre(p));
        }
    }

    void paintFader(Graphics& g, Rect r, const KnobState& s, bool vertical) const override {
        const float mid = vertical ? r.getCentreX() : r.getCentreY(), across = vertical ? r.getWidth() : r.getHeight(), thick = jlimit(3.f, 6.f, across * 0.22f);
        const Rect run = vertical ? r.reduced(0, 3) : r.reduced(3, 0);
        auto pos = [&](float v) { v = jlimit(0.f, 1.f, v); return vertical ? run.getBottom() - v * run.getHeight() : run.getX() + v * run.getWidth(); };
        auto bar = [&](float v0, float v1, float centre, float t) {
            const float a = jmin(pos(v0), pos(v1)), b = jmax(pos(v0), pos(v1));
            return vertical ? Rect(centre - t * 0.5f, a, t, b - a) : Rect(a, centre - t * 0.5f, b - a, t);
        };
        if (s.dropTarget) { g.setColour(s.colour.withAlpha(0.25f)); g.fillRect(r); }
        g.setColour(line.withMultipliedAlpha(s.enabled ? 1.f : 0.45f)); g.fillRect(bar(0, 1, mid, 1.f));
        if (s.bipolar) g.fillRect(vertical ? Rect(mid - 4, pos(0.5f) - 0.5f, 8, 1) : Rect(pos(0.5f) - 0.5f, mid - 4, 1, 8));
        if (s.enabled) { g.setColour(s.colour); g.fillRect(bar(s.bipolar ? 0.5f : 0.f, s.value, mid, thick)); }
        for (int i = 0; i < jmin(2, (int) s.arcs.size()); ++i) {
            const auto& a = s.arcs[(size_t) i];
            g.setColour(a.colour); g.fillRect(bar(a.bipolar ? s.value - std::abs(a.depth) : s.value, s.value + (a.bipolar ? std::abs(a.depth) : a.depth), mid + (vertical ? 1.f : -1.f) * (thick * 0.5f + 2.f + 2.5f * (float) i), 1.6f));
        }
        const float len = jlimit(9.f, 22.f, across * 0.66f), w = s.hover || s.dragging ? 4.f : 3.f;
        const Rect thumb = (vertical ? Rect(len, w) : Rect(w, len)).withCentre(vertical ? Pt(mid, pos(s.value)) : Pt(pos(s.value), mid));
        g.setColour(bg); g.fillRect(thumb.expanded(1.5f));
        g.setColour(s.enabled ? text : Colour(0xff4b4945)); g.fillRect(thumb);
        if (s.modulated && s.enabled) { g.setColour(text); g.fillEllipse(Rect(5, 5).withCentre(vertical ? Pt(mid, pos(s.live)) : Pt(pos(s.live), mid))); }
    }

    void paintToggle(Graphics& g, Rect r, const String& label, bool on, bool hover, Colour) const override {
        if (label.isEmpty()) {
            const float d = jmin(r.getWidth(), r.getHeight(), 30.f);
            paintIcon(g, Icon::Power, Rect(d, d).withCentre(r.getCentre()).reduced(d * 0.17f), on ? (hover ? accent.brighter(0.25f) : accent) : (hover ? text : Colour(0xff6f6c67)));
            return;
        }
        const float size = jlimit(10.f, 13.f, r.getHeight() * 0.56f), box = std::round(size * 0.68f);
        const Rect sq(r.getX() + 1, std::round(r.getCentreY() - box * 0.5f), box, box);
        if (on) { g.setColour(hover ? accent.brighter(0.25f) : accent); g.fillRect(sq); }
        else { g.setColour(hover ? text : Colour(0xff6f6c67)); g.drawRect(sq, 1.2f); }
        g.setColour(on || hover ? text : textDim);
        drawFit(g, label, r.withLeft(sq.getRight() + 5), font(size, Weight::Medium), Justification::centredLeft);
    }

    void paintButton(Graphics& g, Rect r, const String& label, bool active, bool hover, Colour tint) const override {
        const Colour fill = active ? (hover ? tint.brighter(0.2f) : tint) : (hover ? Colour(0xff33312f) : Colour(0xff222120));
        g.setColour(fill); g.fillRect(r);
        g.setColour(active ? bg : (hover ? text : text.withMultipliedAlpha(0.86f)));
        drawFit(g, label, r.reduced(jmin(6.f, r.getWidth() * 0.08f), 0), font(jlimit(10.f, 13.f, r.getHeight() * 0.5f), Weight::Medium), Justification::centred);
    }

    // Text and a chevron, nothing else; taller means larger type, up to display size.
    // "TITLE\nvalue" shows the value, or the title when the value is Off.
    void paintChoice(Graphics& g, Rect r, const String& all, bool hover, Colour) const override {
        const bool off = all.endsWith("\nOff");
        const String label = off ? all.upToFirstOccurrenceOf("\n", false, false) : all.fromLastOccurrenceOf("\n", false, false);
        if (alwaysLive) r.removeFromLeft(5);
        const float h = r.getHeight(), size = h <= 26.f ? jlimit(10.f, 13.f, h * 0.55f) : jmin(60.f, h * 0.68f);
        const auto f = font(size, size >= 20.f ? Weight::Bold : Weight::Medium);
        const float chev = jlimit(7.f, 18.f, size * (size >= 20.f ? 0.42f : 0.62f)), gap = jlimit(5.f, 12.f, size * 0.32f), room = r.getWidth() - chev - gap - 1;
        const float w = jmin(room, textWidth(f, label) + 0.5f), x = centred ? r.getX() + jmax(0.f, (r.getWidth() - w - gap - chev) * 0.5f) : r.getX();
        g.setColour(hover ? accent : (off ? textDim : text));
        drawFit(g, label, { x, r.getY(), w + 0.5f, h }, f, Justification::centredLeft);
        paintIcon(g, Icon::Down, Rect(chev, chev).withCentre({ x + w + gap + chev * 0.5f, r.getCentreY() + size * 0.06f }), hover ? accent : textDim);
    }

    void paintTab(Graphics& g, Rect r, const String& label, bool selected, bool hover) const override {
        g.setColour(selected || hover ? text : textDim);
        drawFit(g, label, r, font(jlimit(11.f, 17.f, r.getHeight() * 0.5f), Weight::Medium), Justification::centredLeft);
        if (selected) { g.setColour(accent); g.fillRect(r.removeFromBottom(2)); }
    }

    // A word standing on its own level meter. Sources that drive nothing stay grey.
    void paintChip(Graphics& g, Rect r, const String& label, bool selected, bool hover, float level, int routes, Colour colour) const override {
        const bool live = routes > 0 || alwaysLive || selected;
        g.setColour(selected ? Colour(0xff34322f) : (hover ? Colour(0xff292826) : Colour(0xff171716))); g.fillRect(r);
        auto rule = r.removeFromBottom(2);
        g.setColour(live ? colour.withAlpha(0.28f) : Colour(0xff2e2d2b)); g.fillRect(rule);
        if (level > 0.004f) { g.setColour(live ? colour : Colour(0xff66635e)); g.fillRect(rule.withWidth(rule.getWidth() * jmin(1.f, level))); }
        auto in = r.reduced(r.getWidth() >= 62 ? 6.f : 4.f, 0);
        if (routes > 0 && r.getWidth() >= 62) {          // on a narrow chip "LFO 1" next to a count is unreadable; the colour says enough
            const auto f = numberFont(10.f);
            const String n(routes);
            g.setColour(colour); drawFit(g, n, in.removeFromRight(textWidth(f, n) + 1), f, Justification::centredRight);
            in.removeFromRight(2);
        }
        g.setColour(live || hover ? text : textDim);
        drawFit(g, label, in, font(jlimit(10.f, 13.f, r.getHeight() * 0.54f), Weight::Medium), Justification::centredLeft);
    }
};

// The same synth seen through a slightly different theme, for single widgets that need another weight.
struct Variant {
    StageTheme theme; Ctx ctx;
    Variant(Ctx& c, const std::function<void(StageTheme&)>& tune) : ctx { c.proc, theme, c.clock, c.selection, c.switchLayout, c.currentLayout } { tune(theme); }
    JUCE_DECLARE_NON_COPYABLE(Variant)
};
struct Variants {
    explicit Variants(Ctx& c)
        : keys(c, [](StageTheme& t) { t.text = Colour(0xffa5a29b); t.raised = Colour(0xff2a2927); t.textDim = Colour(0xff55534f); }),
          meter(c, [](StageTheme& t) { t.accent = Colour(0xffd9d4ca); t.warn = Colour(0xffff4a1c); }),
          hero(c, [](StageTheme& t) { t.stroke = 1.45f; }),
          rail(c, [](StageTheme& t) { t.grid = Colour(0xff1a1918); }),
          centred(c, [](StageTheme& t) { t.centred = true; }),
          rows(c, [](StageTheme& t) { t.alwaysLive = true; }),
          order(c, [](StageTheme& t) { t.raised = Colour(0xff121211); t.line = Colour(0x00000000); t.fx = t.accent; }),
          bare(c, [](StageTheme& t) { t.line = Colour(0x00000000); }) {}
    Variant keys, meter, hero, rail, centred, rows, order, bare;
};

// ================================================================ controls with their value in view
String minus(const String& s) { return s.replaceCharacter('-', (juce::juce_wchar) 0x2212); }

// "1.20 kHz" as a number with its unit below, inside the ring.
void paintValue(Graphics& g, const Theme& t, Rect ring, int param, float norm, bool enabled) {
    const float inner = ringFor(ring.getWidth()).inner;
    if (inner < 14.f) return;
    const String full = detail::valueText(param, norm), number = minus(full.upToFirstOccurrenceOf(" ", false, false)), unit = full.fromFirstOccurrenceOf(" ", false, false);
    const bool split = unit.isNotEmpty() && inner >= 18.f;
    const auto nf = t.numberFont(jlimit(11.f, 40.f, inner * (split ? 0.62f : 0.66f))), uf = t.font(jlimit(10.f, 15.f, inner * 0.3f), Weight::Medium);
    const float nh = nf.getHeight() * 0.86f, uh = uf.getHeight() * 0.95f, total = nh + (split ? uh : 0.f);
    const Pt c = ring.getCentre();
    const Rect area = Rect(inner * 1.72f, total).withCentre({ c.x, c.y + (split ? inner * 0.06f : 0.f) });
    g.setColour(enabled ? t.text : t.textDim.withMultipliedAlpha(0.62f));
    drawFit(g, number, area.withHeight(nh), nf, Justification::centred, 0.7f);
    if (split) { g.setColour(t.textDim.withMultipliedAlpha(enabled ? 1.f : 0.62f)); drawFit(g, unit, area.withTop(area.getBottom() - uh), uf, Justification::centred); }
}

constexpr float kLabel = 16.f, kLabelLift = 0.08f;       // the ring is open below, so the label moves up into it
float dialSize(Rect b, bool labelled) { return jmin(b.getWidth(), (b.getHeight() - (labelled ? kLabel : 0.f)) / (1.f - kLabelLift)); }

class Dial final : public ParamWidget {
public:
    Dial(Ctx& c, int p, Colour t, const String& l = {}) : ParamWidget(c, p, t), label(l) {}
    bool labelled = true;
    void paint(Graphics& g) override {
        const auto b = getLocalBounds().toFloat();
        const float d = dialSize(b, labelled);
        const auto ring = Rect(d, d).withX(b.getCentreX() - d * 0.5f);
        const auto s = state();
        ctx.theme.paintKnob(g, ring, s);
        paintValue(g, ctx.theme, ring, index, s.value, s.enabled);
        if (! labelled) return;
        g.setColour(! s.enabled ? ctx.theme.textDim.withMultipliedAlpha(0.62f) : (s.hover || s.dragging ? ctx.theme.text : ctx.theme.textDim));
        drawFit(g, label.isEmpty() ? String(paramDef(index).label) : label, { 0, d * (1 - kLabelLift), b.getWidth(), kLabel }, ctx.theme.font(d >= 140.f ? 14.f : 12.f, Weight::Medium), Justification::centred);
    }
private:
    bool showsValue() const override { return ringFor(dialSize(getLocalBounds().toFloat(), labelled)).inner >= 14.f; }
    String label;
};

// Numbers set as type: drag up and down. Label on the same line as a dial's label, or to the left when low.
class Numeral final : public ParamWidget {
public:
    Numeral(Ctx& c, int p, const String& l, float s, bool flushLeft = false) : ParamWidget(c, p, c.theme.text), label(l), size(s), flush(flushLeft) { setMouseCursor(juce::MouseCursor::UpDownResizeCursor); }
    void paint(Graphics& g) override {
        const auto& t = ctx.theme;
        const auto s = state();
        auto r = getLocalBounds().toFloat();
        const bool inline_ = r.getHeight() < size * 1.7f;
        const auto nf = t.font(size, Weight::Bold), lf = t.font(12.f, Weight::Medium);
        const float v = std::round(param().plain() * 10.f) / 10.f;
        const String number = minus((paramDef(index).min < 0 && v > 0 ? "+" : "") + (std::abs(v - std::round(v)) < 0.05f ? String(juce::roundToInt(v)) : String(v, 1)));
        const Rect lab = inline_ ? r.removeFromLeft(textWidth(lf, label) + 7) : r.removeFromBottom(kLabel);
        const float fade = s.enabled ? 1.f : 0.62f;
        g.setColour((s.hover || s.dragging ? t.text : t.textDim).withMultipliedAlpha(fade));
        drawFit(g, label, inline_ ? lab.translated(0, size * 0.10f) : lab, lf, inline_ || flush ? Justification::centredLeft : Justification::centred);
        g.setColour(! s.enabled ? t.textDim.withMultipliedAlpha(fade) : (s.dropTarget ? s.colour : (s.dragging ? t.accent : t.text)));
        drawFit(g, number, r.translated(flush ? -size * 0.05f : 0.f, 0), nf, inline_ || flush ? Justification::centredLeft : Justification::centred);
        if (s.modulated) { g.setColour(s.arcs.front().colour); g.fillRect(Rect(textWidth(nf, number), 2.f).withX(inline_ || flush ? r.getX() : r.getCentreX() - textWidth(nf, number) * 0.5f).withY(r.getCentreY() + size * 0.5f)); }
    }
private:
    bool showsValue() const override { return true; }
    String label; float size; bool flush;
};

// Every option of a list parameter in sight: one click, no menu.
class OpenChoice final : public ParamWidget {
public:
    OpenChoice(Ctx& c, int p, int r, float s) : ParamWidget(c, p, c.theme.accent), rows(r), size(s) { setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    void paint(Graphics& g) override {
        const auto& t = ctx.theme;
        const auto s = state();
        const int now = juce::roundToInt(param().plain());
        for (int i = 0; i < count(); ++i) {
            g.setColour(i == now ? (s.enabled ? t.text : t.textDim) : (i == over && s.hover ? Colour(0xffc9c4bb) : (s.enabled ? Colour(0xff6c6964) : Colour(0xff45433f))));
            drawFit(g, String((*paramDef(index).choices)[(size_t) i]), cell(i), t.font(size, Weight::Bold), Justification::centredLeft);
        }
        paintRouteDots(g, getLocalBounds().toFloat());
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) { ParamWidget::mouseDown(e); return; }
        if (const int i = at(e.position); i >= 0) setValue(toNorm(index, (float) i));
    }
    void mouseDrag(const juce::MouseEvent&) override {}
    void mouseDoubleClick(const juce::MouseEvent&) override {}
    void mouseMove(const juce::MouseEvent& e) override { if (const int i = at(e.position); i != over) { over = i; repaint(); } }
private:
    bool showsValue() const override { return true; }
    int count() const { return (int) paramDef(index).choices->size(); }
    Rect cell(int i) const {
        const float w = (float) getWidth() / (float) ((count() + rows - 1) / rows), h = (float) getHeight() / (float) rows;
        return { w * (float) (i / rows), h * (float) (i % rows), w, h };
    }
    int at(Pt p) const { for (int i = 0; i < count(); ++i) if (cell(i).contains(p)) return i; return -1; }
    int rows, over = -1; float size;
};

// Free-running or synced rate, whichever applies.
class RateDial final : public Component, private FrameClock::Listener {
public:
    RateDial(Ctx& c, int h, int d, int s, Colour t) : ctx(c), hz(c, h, t), div(c, d, t), sync(s) { addChildComponent(hz); addChildComponent(div); frame(); ctx.clock.add(this); }
    ~RateDial() override { ctx.clock.remove(this); }
    void setParams(int h, int d, int s) { hz.setParam(h); div.setParam(d); sync = s; frame(); }
    void setTint(Colour c) { hz.setTint(c); div.setTint(c); }
    void resized() override { hz.setBounds(getLocalBounds()); div.setBounds(getLocalBounds()); }
private:
    void frame() override { const bool on = ctx.proc.param(sync).getValue() >= 0.5f; hz.setVisible(! on); div.setVisible(on); }
    Ctx& ctx; Dial hz, div; int sync;
};

// < > for a list parameter, for stepping through it with the ear.
class Stepper final : public Component {
public:
    Stepper(Ctx& c, int p) : ctx(c), index(p), back(c, PushButton::Kind::IconOnly, c.theme.accent), forward(c, PushButton::Kind::IconOnly, c.theme.accent) {
        back.setIcon(Icon::Left); forward.setIcon(Icon::Right);
        back.setTooltip("Previous"); forward.setTooltip("Next");
        back.onClick = [this] { move(-1); }; forward.onClick = [this] { move(1); };
        addAndMakeVisible(back); addAndMakeVisible(forward);
    }
    void setParam(int p) { index = p; }
    void resized() override { auto r = getLocalBounds(); back.setBounds(r.removeFromLeft(r.getWidth() / 2)); forward.setBounds(r); }
private:
    void move(int by) {
        if (detail::leaveOwnTable(ctx, index)) return;
        const auto& d = paramDef(index); const int n = (int) (d.max - d.min) + 1, v = juce::roundToInt(ctx.proc.param(index).plain() - d.min);
        ctx.proc.setParamPlain(index, d.min + (float) (((v + by) % n + n) % n));
    }
    Ctx& ctx; int index; PushButton back, forward;
};

// Toggles are a square and a word; this is how wide that is.
int toggleWidth(const Theme& t, const String& s) { return (int) std::ceil(textWidth(t.font(12.3f, Weight::Medium), s)) + 16; }

// ================================================================ words that choose
// A row or column of words; the chosen one is lit. A small square after a word means "this is on".
class Words final : public Component {
public:
    struct Item { String text; bool on = false; Colour mark; String note; };
    Words(const Theme& t, float s, float g, bool v = false) : theme(t), size(s), gap(g), vertical(v) { setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    std::function<void(int)> onChange;
    float indent = 0;                 // column only: space left of the words, where the chosen one gets a bar
    void set(std::vector<Item> i) {
        const auto same = [](const Item& a, const Item& b) { return a.text == b.text && a.on == b.on && a.note == b.note; };
        if (i.size() == items.size() && std::equal(i.begin(), i.end(), items.begin(), same)) return;
        items = std::move(i); repaint();
    }
    void choose(int i) { if (i != chosen) { chosen = i; repaint(); } }
    int current() const { return chosen; }
    void shrink() { setSize((int) std::ceil(width()), getHeight()); }
    float width() const { return items.empty() ? 0.f : cell((int) items.size() - 1).getRight() - gap + markSize() + 4; }

    void paint(Graphics& g) override {
        const auto f = theme.font(size, size >= 20.f ? Weight::Bold : Weight::Medium);
        for (int i = 0; i < (int) items.size(); ++i) {
            const auto& it = items[(size_t) i];
            auto r = cell(i);
            const bool sel = i == chosen;
            if (vertical && indent > 0 && sel) { g.setColour(theme.accent); g.fillRect(Rect(0, r.getCentreY() - size * 0.55f, 5, size * 1.1f)); }
            r.removeFromLeft(vertical ? indent : 0.f);
            if (it.note.isNotEmpty()) {
                const auto nf = theme.font(12.f, Weight::Medium);
                g.setColour(sel ? theme.text : (i == hover ? theme.text : theme.textDim));
                drawFit(g, it.note, r.removeFromBottom(16), nf, Justification::centredLeft);
                r = r.removeFromBottom(size * 1.06f);
            }
            const Colour rest = size >= 20.f ? Colour(0xff6c6964) : theme.textDim;
            g.setColour(sel ? theme.text : (i == hover ? Colour(0xffc9c4bb) : rest));
            g.setFont(f);
            const float w = textWidth(f, it.text);
            drawFit(g, it.text, r.withWidth(jmin(r.getWidth(), w + 1)), f, Justification::centredLeft);
            if (it.on) { const float m = markSize(); g.setColour(it.mark); g.fillRect(Rect(r.getX() + w + 3, r.getCentreY() - size * 0.36f, m, m)); }
        }
    }
    void mouseDown(const juce::MouseEvent& e) override { if (const int i = at(e.position); i >= 0) { choose(i); if (onChange) onChange(i); } }
    void mouseMove(const juce::MouseEvent& e) override { if (const int i = at(e.position); i != hover) { hover = i; repaint(); } }
    void mouseExit(const juce::MouseEvent&) override { hover = -1; repaint(); }
private:
    float markSize() const { return jlimit(4.f, 7.f, size * 0.24f); }
    Rect cell(int i) const {
        const auto b = getLocalBounds().toFloat();
        if (vertical) { const float h = b.getHeight() / (float) items.size(); return { 0, h * (float) i, b.getWidth(), h }; }
        const auto f = theme.font(size, size >= 20.f ? Weight::Bold : Weight::Medium);
        float x = 0; for (int k = 0; k < i; ++k) x += textWidth(f, items[(size_t) k].text) + gap;
        return { x, 0, textWidth(f, items[(size_t) i].text) + gap, b.getHeight() };
    }
    int at(Pt p) const { for (int i = 0; i < (int) items.size(); ++i) if (cell(i).contains(p)) return i; return -1; }
    const Theme& theme; float size, gap; bool vertical; std::vector<Item> items; int chosen = 0, hover = -1;
};

// ================================================================ page skeleton
struct Gate { int param; float min = 0.5f; };              // passes while the parameter is at least this

class Page : public Component, private FrameClock::Listener {
public:
    explicit Page(Ctx& c) : ctx(c) { setInterceptsMouseClicks(false, true); head.setInterceptsMouseClicks(false, true); ctx.clock.add(this); }
    ~Page() override { ctx.clock.remove(this); }
    Component head;                                        // title line, beside the preset bar
    virtual void sub(int) {}                               // chooses one of the page's own views

    template <class W, class... A> W& addTo(Component& parent, Area r, A&&... a) {
        auto w = std::make_unique<W>(std::forward<A>(a)...); auto& ref = *w;
        parent.addAndMakeVisible(ref); ref.setBounds(r); owned.push_back(std::move(w));
        return ref;
    }
    // Areas are in column coordinates: x 0 is the left edge of the content column.
    template <class W, class... A> W& add(Area r, A&&... a) { return addTo<W>(*this, r.translated(kBleed, 0), std::forward<A>(a)...); }
    template <class W, class... A> W& addView(A&&... a) { return addTo<W>(*this, { 0, 0, kWide + 2 * kBleed, kBodyHeight }, std::forward<A>(a)...); }
    Toggle& addPower(int x, int param) { return add<Toggle>({ x - 5, 4, 28, 28 }, ctx, param, ctx.theme.accent); }
    void write(const String& s, Area r) { notes.push_back({ s, r.translated(kBleed, 0).toFloat() }); }
    void gate(std::vector<Gate> g, std::vector<ParamWidget*> w) { gates.push_back({ std::move(g), std::move(w), -1 }); }
    void paint(Graphics& g) override {
        g.setColour(ctx.theme.text);
        for (const auto& n : notes) drawFit(g, n.text, n.area, ctx.theme.font(25.f, Weight::Bold), Justification::centredLeft);
    }
protected:
    virtual void tick() {}
    bool passes(const Gate& g) const { return ctx.proc.param(g.param).plain() >= g.min; }
    void frame() override {
        for (auto& s : gates) {
            const int on = std::all_of(s.gates.begin(), s.gates.end(), [this](const Gate& g) { return passes(g); });
            if (on == s.last) continue;
            s.last = on;
            for (auto* w : s.widgets) w->setDimmed(on == 0);
        }
        tick();
    }
    void regate() { for (auto& s : gates) s.last = -1; frame(); }
    struct Section { std::vector<Gate> gates; std::vector<ParamWidget*> widgets; int last; };
    struct Note { String text; Rect area; };
    Ctx& ctx; std::vector<std::unique_ptr<Component>> owned; std::vector<Section> gates; std::vector<Note> notes;
};

// One of n dials between x0 and x1, spaced so that the outer rings touch both edges. `like`: height of a row whose columns to share.
Area spread(int x0, int x1, int n, int i, int y, int h, int like = 0) {
    float pitch = (float) (x1 - x0) / (float) n;
    for (int k = 0; k < 4; ++k) pitch = ((float) (x1 - x0) - visible(dialSize({ 0, 0, pitch, (float) (like > 0 ? like : h) }, true))) / (float) jmax(1, n - 1);
    const float d = dialSize({ 0, 0, pitch, (float) (like > 0 ? like : h) }, true), centre = (float) x0 + visible(d) * 0.5f + pitch * (float) i;
    const int w = jmin((int) pitch - 1, (int) d + 20);
    return { juce::roundToInt(centre - (float) w * 0.5f), y, w, h };
}
// Where the label of a dial of this area is written.
Area labelOf(Area dial) { const float d = dialSize(dial.toFloat(), true); return { dial.getX(), dial.getY() + juce::roundToInt(d * (1 - kLabelLift)) - 2, dial.getWidth(), 20 }; }

const Colour kInk(0xffe2ddd2), kSoft(0xff96928a);        // arcs of the controls that matter most on a page, and of the others

std::vector<Words::Item> oscWords(Ctx& c, bool withNames) {
    std::vector<Words::Item> w;
    for (int i = 0; i < kNumOsc; ++i)
        w.push_back({ String::charToString((juce::juce_wchar) ('A' + i)), c.proc.param(P::osc(i, P::OscOn)).getValue() >= 0.5f, c.theme.osc[(size_t) i],
                      withNames ? detail::tableName(c, i) : String() });
    return w;
}

// ================================================================ PLAY
// Category, name and description of the current sound. Click the name for the browser.
class NamePlate final : public Component, public juce::SettableTooltipClient, private juce::ChangeListener, private FrameClock::Listener, private juce::AudioProcessorListener {
public:
    explicit NamePlate(Ctx& c) : ctx(c) { ctx.proc.presets().addChangeListener(this); ctx.proc.addListener(this); ctx.clock.add(this); setRepaintsOnMouseActivity(true); refresh(); }
    ~NamePlate() override { ctx.clock.remove(this); ctx.proc.removeListener(this); ctx.proc.presets().removeChangeListener(this); }
    std::function<void()> onBrowse;
    void paint(Graphics& g) override {
        const auto& t = ctx.theme;
        g.setColour(t.textDim); drawFit(g, credit, { 0, 0, (float) getWidth(), 18 }, t.font(13.f, Weight::Medium), Justification::centredLeft);
        const float room = (float) getWidth() - 22;
        float size = 70.f;
        while (size > 30.f && textWidth(t.font(size, Weight::Bold), name) > room) size -= 1.f;
        const auto f = t.font(size, Weight::Bold);
        const float w = jmin(room, textWidth(f, name) + 1);
        g.setColour(isMouseOver() && nameArea().contains(getMouseXYRelative()) ? t.accent : t.text);
        drawFit(g, name, Rect(-size * 0.045f, 20, w + 2, 74), f, Justification::centredLeft);        // optical left edge
        if (edited) { g.setColour(t.accent); g.fillRect(Rect(w + 4, 57 - size * 0.34f, 9, 9)); }
        text.draw(g, { 0, 101, (float) getWidth(), 67 });
    }
    void resized() override { setText(); }
    void mouseUp(const juce::MouseEvent& e) override { if (nameArea().contains(e.getPosition()) && nameArea().contains(e.getMouseDownPosition()) && onBrowse) onBrowse(); }
private:
    Area nameArea() const { return { 0, 20, getWidth(), 74 }; }
    // Three lines at most: slightly smaller type first, then an ellipsis with the whole text in the tooltip.
    void setText() {
        String shown = description;
        for (float size = 13.5f;;) {
            juce::AttributedString s;
            s.append(shown, ctx.theme.font(size, Weight::Regular), Colour(0xffb9b5ac));
            s.setWordWrap(juce::AttributedString::byWord); s.setLineSpacing(3.5f);
            text.createLayout(s, (float) jmax(1, getWidth()));
            if (getWidth() < 100 || text.getNumLines() <= 3 || ! shown.containsChar(' ')) break;
            if (size > 12.5f) { size -= 0.5f; continue; }
            shown = shown.upToLastOccurrenceOf(" ", false, false) + String::fromUTF8("\xe2\x80\xa6");
        }
        setTooltip(shown == description ? String() : description);
        repaint();
    }
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override { touched.store(true, std::memory_order_relaxed); }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override { touched.store(true, std::memory_order_relaxed); }
    void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }
    void frame() override {          // comparing whole patches is not free: only after a change, a few times a second at most
        if (++sinceCheck < 10 || ! isVisible() || ! touched.exchange(false, std::memory_order_relaxed)) return;
        sinceCheck = 0;
        if (const bool e = ctx.proc.presets().isEdited(); e != edited) { edited = e; repaint(); }
    }
    void refresh() {
        auto& pm = ctx.proc.presets();
        name = pm.currentName(); edited = pm.isEdited();
        String category, author;
        if (const int i = pm.current(); juce::isPositiveAndBelow(i, (int) pm.all().size())) {
            const auto& p = pm.all()[(size_t) i]; category = p.category; author = p.author; description = p.description;
        } else { const auto p = ctx.proc.capture(); description = String::fromUTF8(p.description.c_str()); author = String::fromUTF8(p.author.c_str()); category = String::fromUTF8(p.category.c_str()); }
        if (name == "Init") category = "Starting point";
        if (name == "Init" && description.isEmpty()) description = "A single saw with nothing else switched on. Pick a sound from the list, or open OSC and build one.";
        credit = category + (author.isNotEmpty() ? String::fromUTF8("  \xe2\x80\x94  ") + author : String());
        setText();
    }
    Ctx& ctx; String name, credit, description; juce::TextLayout text; bool edited = false; std::atomic<bool> touched { false }; int sinceCheck = 0;
};

// Every sound as a plain list; one click plays it. Arrow keys work once it has been clicked.
class SetList final : public Component, private juce::ListBoxModel, private juce::ChangeListener {
public:
    explicit SetList(Ctx& c) : ctx(c), filter(c, PushButton::Kind::Choice, c.theme.accent) {
        list.setModel(this); list.setRowHeight(kRow); list.setOutlineThickness(0);
        list.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        list.setWantsKeyboardFocus(false); list.getViewport()->setWantsKeyboardFocus(false); list.getViewport()->setScrollBarThickness(6);
        setWantsKeyboardFocus(true);
        filter.onClick = [this] { pickFilter(); };
        addAndMakeVisible(filter); addAndMakeVisible(list);
        ctx.proc.presets().addChangeListener(this);
        rebuild();
    }
    ~SetList() override { ctx.proc.presets().removeChangeListener(this); list.setModel(nullptr); }
    void resized() override { auto r = getLocalBounds(); filter.setBounds(r.removeFromTop(26)); list.setBounds(r.removeFromBottom(r.getHeight() / kRow * kRow)); shown = -2; follow(); }
    bool keyPressed(const juce::KeyPress& k) override {
        const int by = k == juce::KeyPress::downKey ? 1 : (k == juce::KeyPress::upKey ? -1 : 0);
        if (by == 0) return false;
        int r = rowOf(ctx.proc.presets().current());
        if (r < 0) r = by > 0 ? -1 : (int) rows.size();
        do r += by; while (juce::isPositiveAndBelow(r, (int) rows.size()) && rows[(size_t) r].preset < 0);
        if (juce::isPositiveAndBelow(r, (int) rows.size())) ctx.proc.presets().load(rows[(size_t) r].preset);
        return true;
    }
private:
    struct Entry { int preset; String text; };              // preset -1: a category heading
    struct Row final : public Component {
        explicit Row(SetList& o) : owner(o) { setRepaintsOnMouseActivity(true); }
        void paint(Graphics& g) override {
            if (! juce::isPositiveAndBelow(row, (int) owner.rows.size())) return;
            const auto& t = owner.ctx.theme; const auto& e = owner.rows[(size_t) row];
            auto r = getLocalBounds().toFloat().withTrimmedRight(10);
            if (e.preset < 0) { g.setColour(t.textDim); drawFit(g, e.text, r.withTrimmedTop(5), t.font(12.f, Weight::Medium), Justification::centredLeft); return; }
            auto& pm = owner.ctx.proc.presets();
            const bool now = pm.current() == e.preset, over = isMouseOver();
            if (juce::isPositiveAndBelow(e.preset, (int) pm.all().size()) && pm.isFavourite(e.preset)) paintIcon(g, Icon::StarFilled, r.removeFromRight(11).withSizeKeepingCentre(10, 10), t.textDim);
            if (now) { g.setColour(t.accent); g.fillRect(Rect(0, r.getCentreY() - 7, 4, 14)); r.removeFromLeft(12); }
            g.setColour(now || over ? t.text : Colour(0xffb0aca4));
            drawFit(g, e.text, r, t.font(15.f, now ? Weight::Bold : Weight::Regular), Justification::centredLeft);
        }
        void mouseDown(const juce::MouseEvent&) override {
            if (! juce::isPositiveAndBelow(row, (int) owner.rows.size())) return;
            if (const int p = owner.rows[(size_t) row].preset; p >= 0) { owner.grabKeyboardFocus(); owner.ctx.proc.presets().load(p); }
        }
        SetList& owner; int row = -1;
    };
    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem(int, Graphics&, int, int, bool) override {}
    Component* refreshComponentForRow(int row, bool, Component* existing) override {
        auto* r = static_cast<Row*>(existing);
        if (! juce::isPositiveAndBelow(row, getNumRows())) { delete r; return nullptr; }
        if (r == nullptr) r = new Row(*this);
        r->row = row; r->repaint();
        return r;
    }
    void changeListenerCallback(juce::ChangeBroadcaster*) override { rebuild(); }
    int rowOf(int preset) const { for (int i = 0; i < (int) rows.size(); ++i) if (preset >= 0 && rows[(size_t) i].preset == preset) return i; return -1; }
    void follow() {          // keeps the current sound in view with its neighbours above and below
        const int r = rowOf(ctx.proc.presets().current()), y = r * kRow, h = list.getHeight(), top = list.getViewport()->getViewPositionY();
        if (std::exchange(shown, r) == r || r < 0 || h <= 0 || (y >= top && y + kRow <= top + h)) return;
        list.getViewport()->setViewPosition(0, jmax(0, (r - h / kRow / 2) * kRow));
    }
    void rebuild() {
        const auto& pm = ctx.proc.presets(); const auto& all = pm.all();
        std::vector<Entry> now; String section;
        for (int i = 0; i < (int) all.size(); ++i) {
            const auto& p = all[(size_t) i];
            const String group = p.factory ? p.category : String("Your sounds");
            if (only == kFavourites ? ! pm.isFavourite(i) : (only.isNotEmpty() && group != only)) continue;
            if (only.isEmpty() && group != section) { section = group; now.push_back({ -1, group }); }
            now.push_back({ i, p.name });
        }
        rows = std::move(now);
        filter.set(only.isEmpty() ? "All sounds" : only);
        list.updateContent(); list.repaint(); follow();
    }
    void pickFilter() {
        juce::PopupMenu m;
        auto item = [&](const String& label, const String& value) { m.addItem(label, true, only == value, [safe = SafePointer<SetList>(this), value] { if (safe) { safe->only = value; safe->shown = -2; safe->rebuild(); } }); };
        item("All sounds", {}); item(kFavourites, kFavourites); m.addSeparator();
        for (const auto& n : categoryNames()) if (n != "User") item(String(n), String(n));
        item("Your sounds", "Your sounds");
        detail::showMenu(m, filter);
    }
    static constexpr const char* kFavourites = "Favourites";
    static constexpr int kRow = 28;
    Ctx& ctx; PushButton filter; juce::ListBox list; std::vector<Entry> rows; String only; int shown = -2;
};

// Preset actions as icons. Same behaviour as the kit's preset bar, whose name field would repeat the title.
class PresetTools final : public Component, private juce::ChangeListener {
public:
    explicit PresetTools(Ctx& c) : ctx(c), buttons { { { c, PushButton::Kind::IconOnly, c.theme.accent }, { c, PushButton::Kind::IconOnly, c.theme.accent }, { c, PushButton::Kind::IconOnly, c.theme.accent },
                                                       { c, PushButton::Kind::IconOnly, c.theme.accent }, { c, PushButton::Kind::IconOnly, c.theme.accent }, { c, PushButton::Kind::Button, c.theme.accent } } } {
        const Icon icons[] { Icon::Left, Icon::Right, Icon::Star, Icon::Save, Icon::Search };
        const char* tips[] { "Previous preset", "Next preset", "Favourite", "Save as a user preset", "Search all presets", "Start from the initial patch" };
        for (size_t i = 0; i < buttons.size(); ++i) { if (i < 5) buttons[i].setIcon(icons[i]); buttons[i].setTooltip(tips[i]); addAndMakeVisible(buttons[i]); }
        buttons[5].set("INIT");
        auto& pm = ctx.proc.presets();
        buttons[0].onClick = [&pm] { pm.step(-1); };
        buttons[1].onClick = [&pm] { pm.step(1); };
        buttons[2].onClick = [&pm] { if (const int p = pm.current(); juce::isPositiveAndBelow(p, (int) pm.all().size())) pm.setFavourite(p, ! pm.isFavourite(p)); };
        buttons[3].onClick = [this] {
            auto panel = std::make_unique<detail::SavePanel>(ctx, [this] { detail::Overlay::closeAsync(overlay, *this); });
            auto* p = panel.get();
            detail::Overlay::open(overlay, ctx.theme, *this, std::move(panel), { detail::SavePanel::kWidth, detail::SavePanel::kHeight });
            p->focusName();
        };
        buttons[4].onClick = [this] { browse(); };
        buttons[5].onClick = [this, &pm] {
            if (! pm.isEdited()) { pm.loadInit(); return; }
            juce::PopupMenu m;
            m.addSectionHeader("Unsaved changes will be lost");
            m.addItem("Load the initial patch", [safe = SafePointer<PresetTools>(this)] { if (safe) safe->ctx.proc.presets().loadInit(); });
            m.addItem("Keep the current sound", [] {});
            detail::showMenu(m, buttons[5]);
        };
        pm.addChangeListener(this);
        refresh();
    }
    ~PresetTools() override { ctx.proc.presets().removeChangeListener(this); }
    void browse() {
        auto b = std::make_unique<PresetBrowser>(ctx);
        b->onClose = [this] { detail::Overlay::closeAsync(overlay, *this); };
        detail::Overlay::open(overlay, ctx.theme, *this, std::move(b), { 860, 560 });
    }
    void close() { overlay.reset(); }
    void resized() override {
        auto r = getLocalBounds();
        buttons[5].setBounds(r.removeFromRight(44).reduced(0, 2));
        for (size_t i = 0; i < 5; ++i) { buttons[i].setBounds(r.removeFromLeft(26)); r.removeFromLeft(6); }
    }
private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }
    void refresh() {
        auto& pm = ctx.proc.presets(); const int p = pm.current();
        const bool known = juce::isPositiveAndBelow(p, (int) pm.all().size()), fav = known && pm.isFavourite(p);
        buttons[2].setIcon(fav ? Icon::StarFilled : Icon::Star); buttons[2].set({}, fav); buttons[2].setEnabled(known);
    }
    Ctx& ctx; std::array<PushButton, 6> buttons; std::unique_ptr<detail::Overlay> overlay;
};

class PlayPage final : public Page {
public:
    static constexpr int kList = 204, kStage = kWide - kList - 28, kTall = 474, kFloor = 462;      // kFloor: where hero, letters and list all end
    PlayPage(Ctx& c, Variants& v)
        : Page(c), plate(add<NamePlate>({ 0, 0, kStage, 168 }, c)), picker(add<Words>({ 0, 176, 104, kFloor - 176 }, c.theme, 36.f, 0.f, true)),
          hero(add<WavetableView>({ 106, 170, kStage - 106 + 12, kTall - 170 }, v.hero.ctx, 0, WavetableView::Style::Stack3D)),
          tools(add<PresetTools>({ kWide - kList - 8, 0, kList + 8, 26 }, c)) {
        add<SetList>({ kWide - kList, 38, kList, kFloor - 38 }, c);
        picker.onChange = [this](int i) { if (onOsc) onOsc(i); };
        plate.onBrowse = [this] { tools.browse(); };
    }
    std::function<void(int)> onOsc;
    void showOsc(int i) { picker.choose(i); hero.setOsc(i); }
    void browse(bool open) { if (open) tools.browse(); else tools.close(); }
private:
    void tick() override { picker.set(oscWords(ctx, true)); }
    NamePlate& plate; Words& picker; WavetableView& hero; PresetTools& tools;
};

// ================================================================ OSC
class OscView final : public Page {
public:
    OscView(Ctx& c, Variants& v)
        : Page(c), table(add<Choice>({ 38, 0, 230, 36 }, c, at(P::OscTable), c.theme.accent)), step(add<Stepper>({ 270, 4, 46, 28 }, c, at(P::OscTable))),
          wave(add<WavetableView>({ -12, 40, kOscWide + 24, 240 }, v.hero.ctx, 0, WavetableView::Style::Stack3D)),
          filter(add<FilterView>({ kFiltLeft, 46, kWide - kFiltLeft, 228 }, c, 0, c.theme.accent)) {
        std::vector<ParamWidget*> all { &table }, filt, voices;
        auto keep = [this](ParamWidget& w, int p) -> ParamWidget* { bound.push_back({ &w, p }); return &w; };
        auto area = [](int col, bool top) { return col < 6 ? spread(0, kOscWide, 6, col, top ? kTop : kLow, top ? kTopH : kLowH, kTopH) : spread(kFiltLeft, kWide, 3, col - 6, top ? kTop : kLow, top ? kTopH : kLowH, kTopH); };
        auto dial = [&](std::vector<ParamWidget*>& group, int col, bool top, int p, Colour ink) { auto& d = add<Dial>(area(col, top), c, at(p), ink); group.push_back(keep(d, p)); return &d; };
        keep(table, P::OscTable);
        keep(addPower(0, at(P::OscOn)), P::OscOn);
        for (const auto& [p, x, w, l] : { std::tuple(P::OscOctave, 332, 76, "OCT"), std::tuple(P::OscSemi, 416, 92, "SEMI"), std::tuple(P::OscFine, 516, 114, "FINE") })
            all.push_back(keep(add<Numeral>({ x, 0, w, 36 }, c, at(p), String(l), 25.f), p));

        pos = dial(all, 0, true, P::OscPos, c.theme.accent);
        for (int w = 0; w < 2; ++w) {
            const int mode = w == 0 ? P::OscWarp1 : P::OscWarp2, amount = w == 0 ? P::OscWarp1Amt : P::OscWarp2Amt;
            const auto a = area(1 + w, true), label = labelOf(a);
            warp[w] = &add<Dial>(a.withBottom(label.getY()), c, at(amount), kInk);
            warp[w]->labelled = false;
            auto& name = add<Choice>(label, v.centred.ctx, at(mode), c.theme.accent);
            name.prefix = w == 0 ? "WARP 1\n" : "WARP 2\n";
            keep(*warp[w], amount); all.push_back(keep(name, mode));
        }
        dial(all, 3, true, P::OscPitch, kInk); dial(all, 4, true, P::OscPan, kSoft); dial(all, 5, true, P::OscLevel, kInk);
        dial(all, 0, false, P::OscUnison, kSoft); dial(voices, 1, false, P::OscDetune, kSoft); dial(voices, 2, false, P::OscBlend, kSoft); dial(voices, 3, false, P::OscWidth, kSoft);
        dial(all, 4, false, P::OscPhase, kSoft); dial(all, 5, false, P::OscPhaseRand, kSoft);
        restart = &add<Toggle>({ 507, kLow - 21, 80, 20 }, c, P::anew(0), c.theme.accent, "RESTART");      // between PHASE and RAND, whose starting point it calls back
        all.push_back(restart);

        keep(addPower(kFiltLeft, at(P::OscFiltOn)), P::OscFiltOn);
        filt.push_back(keep(add<Choice>({ kFiltLeft + 38, 0, kWide - kFiltLeft - 38, 36 }, c, at(P::OscFiltType), c.theme.accent), P::OscFiltType));
        cutoff = dial(filt, 6, true, P::OscCutoff, kInk); dial(filt, 7, true, P::OscRes, kInk); dial(filt, 8, true, P::OscDrive, kSoft);
        dial(filt, 6, false, P::OscVar, kSoft); dial(filt, 7, false, P::OscFiltMix, kSoft); dial(filt, 8, false, P::OscFiltKey, kSoft);
        sound = std::move(all); shape = std::move(filt); unison = std::move(voices);
        show(0);
    }
    void show(int o) {
        for (auto& [w, p] : bound) w->setParam(P::osc(o, p));
        restart->setParam(P::anew(o));
        const auto tint = ctx.theme.osc[(size_t) o];
        step.setParam(P::osc(o, P::OscTable)); wave.setOsc(o); filter.setWhich(o, tint); pos->setTint(tint); cutoff->setTint(tint);
        gates.clear();
        const Gate on { P::osc(o, P::OscOn) };
        gate({ on }, sound);
        gate({ on, { P::osc(o, P::OscFiltOn) } }, shape);
        gate({ on, { P::osc(o, P::OscUnison), 1.5f } }, unison);
        for (int w = 0; w < 2; ++w) gate({ on, { P::osc(o, w == 0 ? P::OscWarp1 : P::OscWarp2) } }, { warp[w] });
        regate();
    }
private:
    static constexpr int kTop = 290, kTopH = 113, kLow = 426, kLowH = 88;
    static int at(int p) { return P::osc(0, p); }
    std::vector<std::pair<ParamWidget*, int>> bound; std::vector<ParamWidget*> sound, shape, unison; Dial* pos = nullptr; Dial* cutoff = nullptr; Dial* warp[2] {}; Toggle* restart = nullptr;
    Choice& table; Stepper& step; WavetableView& wave; FilterView& filter;
};

// One cycle of the sub, rendered by the oscillator itself; its height follows the level.
class SubWave final : public Component, private FrameClock::Listener {
public:
    explicit SubWave(Ctx& c) : ctx(c) { setInterceptsMouseClicks(false, false); frame(); ctx.clock.add(this); }
    ~SubWave() override { ctx.clock.remove(this); }
    void paint(Graphics& g) override {
        const auto r = getLocalBounds().toFloat();
        const auto y = [&](float v) { return r.getCentreY() - v * height * r.getHeight() * 0.46f; };
        Path p;
        for (size_t i = 0; i < cycle.size(); ++i) { const Pt q(r.getWidth() * (float) i / (float) (cycle.size() - 1), y(cycle[i])); i == 0 ? p.startNewSubPath(q) : p.lineTo(q); }
        const Colour c = on ? ctx.theme.accent : Colour(0xff55524e);
        Path fill(p); fill.lineTo(r.getRight(), r.getCentreY()); fill.lineTo(0, r.getCentreY()); fill.closeSubPath();
        g.setColour(ctx.theme.grid); g.fillRect(r.withSizeKeepingCentre(r.getWidth(), 1.f));
        g.setColour(c.withMultipliedAlpha(0.16f)); g.fillPath(fill);
        g.setColour(c); g.strokePath(p, juce::PathStrokeType(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    }
private:
    void frame() override {
        const int s = juce::roundToInt(ctx.proc.param(P::sub(P::SubShape)).plain());
        const float h = ctx.proc.param(P::sub(P::SubLevel)).plain(); const bool o = ctx.proc.param(P::sub(P::SubOn)).plain() >= 0.5f;
        if (s != shape) {
            constexpr double rate = 48000;
            std::array<float, P::kSubCount> p {}; p[P::SubOn] = 1; p[P::SubShape] = (float) (shape = s); p[P::SubLevel] = 1;
            SubOsc sub; sub.prepare(rate); sub.noteOn(p.data());
            std::array<float, kCtl> l, r;
            for (int k = 0; k < 4; ++k)                                        // the last of four cycles, once everything has settled
                for (size_t i = 0; i < cycle.size(); i += kCtl) sub.render(p.data(), (float) (rate / (double) cycle.size()), l.data(), r.data(), cycle.data() + i, kCtl);
        } else if (std::abs(h - height) < 1e-4f && o == on) return;
        height = h; on = o; repaint();
    }
    Ctx& ctx; std::array<float, 1024> cycle {}; int shape = -1; float height = 0; bool on = false;
};

class SubNoiseView final : public Page {
public:
    explicit SubNoiseView(Ctx& c) : Page(c) {
        constexpr int half = (kWide - 40) / 2, second = 236, y = 318, h = 190, small = 90;
        auto side = [&](int x, const char* title, int on, int type, int columns, int level, int route) {
            write(title, { x + 38, 0, 190, 36 });
            addPower(x, on);
            auto& out = add<Choice>({ x + second, 6, 160, 24 }, c, route, c.theme.accent);
            out.prefix = "Route: ";
            return std::vector<ParamWidget*> { &out, &add<OpenChoice>({ x, 58, second * columns, 6 * 37 }, c, type, 6, 25.f), &add<Dial>({ x - 8, y, h, h }, c, level, c.theme.accent) };
        };
        auto cell = [&](int x, int i) { return spread(x + second, x + half, 2, i % 2, y + (i / 2) * (h - small), small); };
        auto s = side(0, "Sub", P::sub(P::SubOn), P::sub(P::SubShape), 1, P::sub(P::SubLevel), P::sub(P::SubRoute));
        s.push_back(&add<Numeral>(cell(0, 0), c, P::sub(P::SubOctave), "OCT", 44.f)); s.push_back(&add<Numeral>(cell(0, 1), c, P::sub(P::SubSemi), "SEMI", 44.f));
        s.push_back(&add<Dial>(cell(0, 2), c, P::sub(P::SubPan), kSoft));
        s.push_back(&add<Toggle>(cell(0, 3).withSizeKeepingCentre(80, 22), c, P::anew(kNumOsc), c.theme.accent, "RESTART"));
        add<SubWave>({ second, 62, half - second, 214 }, c);
        gate({ { P::sub(P::SubOn) } }, s);
        auto n = side(half + 40, "Noise", P::noise(P::NoiOn), P::noise(P::NoiType), 2, P::noise(P::NoiLevel), P::noise(P::NoiRoute));
        int i = 0;
        for (const int p : { P::NoiTone, P::NoiWidth, P::NoiPan, P::NoiKeytrack }) { n.push_back(&add<Dial>(cell(half + 40, i), c, P::noise(p), i == 0 ? kInk : kSoft)); ++i; }
        gate({ { P::noise(P::NoiOn) } }, n);
    }
};

class OscPage final : public Page {
public:
    OscPage(Ctx& c, Variants& v)
        : Page(c), osc(addView<OscView>(c, v)), rest(addView<SubNoiseView>(c)), words(addTo<Words>(head, { 0, 0, 396, 48 }, c.theme, 40.f, 26.f)),
          route(addTo<Choice>(head, { 410, 12, 138, 24 }, c, P::osc(0, P::OscRoute), c.theme.accent)), key(addTo<Toggle>(head, { 556, 13, 86, 22 }, c, P::osc(0, P::OscKeytrack), c.theme.accent, "KEYTRACK")) {
        route.prefix = "Route: ";
        words.onChange = [this](int i) { sub(i); };
        tick(); sub(0);
    }
    std::function<void(int)> onOsc;
    void sub(int i) override {
        words.choose(i);
        osc.setVisible(i < kNumOsc); rest.setVisible(i >= kNumOsc); route.setVisible(i < kNumOsc); key.setVisible(i < kNumOsc);
        if (i >= kNumOsc) return;
        osc.show(i); route.setParam(P::osc(i, P::OscRoute)); key.setParam(P::osc(i, P::OscKeytrack));
        gates.clear(); gate({ { P::osc(i, P::OscOn) } }, { &route, &key }); regate();
        if (onOsc) onOsc(i);
    }
private:
    void tick() override {
        auto w = oscWords(ctx, false);
        w.push_back({ "Sub + Noise", passes({ P::sub(P::SubOn) }) || passes({ P::noise(P::NoiOn) }), ctx.theme.textDim, {} });
        words.set(std::move(w));
    }
    OscView& osc; SubNoiseView& rest; Words& words; Choice& route; Toggle& key;
};

// ================================================================ STRIKE
// How it is hit and what rings on the upper row, how it ends and where it goes on the lower one; both share their columns.
class StrikePage final : public Page {
public:
    explicit StrikePage(Ctx& c) : Page(c) {
        auto& title = addTo<Words>(head, { 0, 0, 300, 48 }, c.theme, 40.f, 0.f);
        title.set({ { "Strike", false, {}, {} } }); title.shrink();
        addTo<Toggle>(head, { title.getRight() + 2, 9, 32, 32 }, c, P::strike(P::StrOn), c.theme.accent);
        add<StrikeView>({ 230, 0, kWide - 230, kPicture }, c, c.theme.accent);
        auto& out = add<Choice>({ 0, kPicture - 24, 200, 24 }, c, P::strike(P::StrRoute), c.theme.accent); out.prefix = "Route: ";
        gate({ { P::strike(P::StrOn) } }, { &add<OpenChoice>({ 0, 4, 200, 4 * 40 }, c, P::strike(P::StrType), 4, 27.f), &out });
        for (int i = 0; i < StrikePanel::kKnobs; ++i) {
            const int p = StrikePanel::param(i);
            dials.push_back(&add<Dial>(spread(4, kWide - 4, 8, i % 8, kPicture + 20 + i / 8 * 120, 112), c, p, i == 0 ? c.theme.accent : (i < 8 ? kInk : kSoft)));
        }
        tick();
    }
private:
    static constexpr int kPicture = 266;
    void tick() override { for (int i = 0; i < (int) dials.size(); ++i) dials[(size_t) i]->setDimmed(! StrikePanel::used(ctx, StrikePanel::param(i))); }
    std::vector<Dial*> dials;
};

// ================================================================ FILTER + AMP
void pageTitle(Page& p, Ctx& c, const char* s) { p.addTo<Words>(p.head, { 0, 0, 500, 48 }, c.theme, 40.f, 0.f).set({ { s, false, {}, {} } }); }

class FilterPage final : public Page {
public:
    explicit FilterPage(Ctx& c) : Page(c) {
        constexpr int graph = 278, y = 342, h = 172, small = 80;
        pageTitle(*this, c, "Filter + Amp");
        addPower(0, P::filt(P::FltOn));
        std::vector<ParamWidget*> w { &add<Choice>({ 38, 0, 230, 36 }, c, P::filt(P::FltType), c.theme.accent) };
        add<Stepper>({ 270, 4, 46, 28 }, c, P::filt(P::FltType));
        add<FilterView>({ 0, 46, kOscWide, graph }, c, FilterView::Main, c.theme.accent);
        // two large and two columns of small dials, one gap between all of them, leaving a wider one before the envelope
        const float big = dialSize({ 0, 0, 400, (float) h }, true), vb = visible(big), vs = visible(dialSize({ 0, 0, 400, (float) small }, true)), gap = 46;
        const float centres[] { vb * 0.5f, vb * 1.5f + gap, vb * 2 + gap * 2 + vs * 0.5f, vb * 2 + gap * 3 + vs * 1.5f };
        auto at = [&](int col, int top, int wide, int high) { return Area(juce::roundToInt(centres[col]) - wide / 2, top, wide, high); };
        w.push_back(&add<Dial>(at(0, y, (int) big, h), c, P::filt(P::FltCutoff), c.theme.accent));
        w.push_back(&add<Dial>(at(1, y, (int) big, h), c, P::filt(P::FltRes), kInk, "RESONANCE"));
        int i = 0;
        for (const int p : { P::FltDrive, P::FltVar, P::FltMix, P::FltKey }) { w.push_back(&add<Dial>(at(2 + i % 2, y + (i / 2) * (h - small), 96, small), c, P::filt(p), kSoft)); ++i; }
        gate({ { P::filt(P::FltOn) } }, w);

        write("Amp envelope", { kFiltLeft, 0, kWide - kFiltLeft, 36 });
        add<EnvView>({ kFiltLeft, 46, kWide - kFiltLeft, graph }, c, 0);
        i = 0;
        for (const auto& [p, l] : { std::pair(P::EnvAttack, "ATTACK"), std::pair(P::EnvDecay, "DECAY"), std::pair(P::EnvSustain, "SUSTAIN"), std::pair(P::EnvRelease, "RELEASE"), std::pair(P::EnvDelay, "DELAY"), std::pair(P::EnvHold, "HOLD") }) {
            add<Dial>(spread(kFiltLeft, kWide, 3, i % 3, y + (i / 3) * (h - small), small), c, P::env(0, p), i < 4 ? kInk : kSoft, l); ++i;
        }
    }
};

// ================================================================ MOD
class SourcesView final : public Page, private juce::ChangeListener {
public:
    SourcesView(Ctx& c, Variants& v)
        : Page(c), envs(add<Words>({ 134, 0, 200, 36 }, c.theme, 25.f, 22.f)), env(add<EnvView>({ 0, 46, kHalf, 354 }, c, 0)),
          lfos(add<Words>({ kLfo + 66, 0, 340, 36 }, c.theme, 25.f, 22.f)), lfo(add<LfoView>({ kLfo, 46, kHalf, 354 }, c, 0)),
          rate(add<RateDial>(cell(kLfo, 0), c, P::lfo(0, P::LfoRate), P::lfo(0, P::LfoDiv), P::lfo(0, P::LfoSync), c.theme.accent)) {
        write("Envelope", { 0, 0, 130, 36 }); write("LFO", { kLfo, 0, 60, 36 });
        int i = 0;
        for (const auto& [p, l] : { std::pair(P::EnvDelay, "DELAY"), std::pair(P::EnvAttack, "ATTACK"), std::pair(P::EnvHold, "HOLD"), std::pair(P::EnvDecay, "DECAY"), std::pair(P::EnvSustain, "SUSTAIN"), std::pair(P::EnvRelease, "RELEASE") })
            envDials.push_back({ &add<Dial>(cell(0, i++), c, P::env(0, p), kInk, l), p });
        const auto two = cell(kLfo, 1);
        lfoDials.push_back({ &add<Toggle>(two.withSizeKeepingCentre(52, 22).withY(two.getY() + 16), c, P::lfo(0, P::LfoSync), c.theme.accent, "SYNC"), P::LfoSync });
        lfoDials.push_back({ &add<Choice>(two.withHeight(24).withY(two.getY() + 42), v.centred.ctx, P::lfo(0, P::LfoModeP), c.theme.accent), P::LfoModeP });
        i = 2;
        for (const int p : { P::LfoPhase, P::LfoDelay, P::LfoRise, P::LfoSmooth }) lfoDials.push_back({ &add<Dial>(cell(kLfo, i++), c, P::lfo(0, p), kInk), p });
        envs.onChange = [this](int n) { ctx.selection.setSource(SrcEnv1 + n); };
        lfos.onChange = [this](int n) { ctx.selection.setSource(SrcLfo1 + n); };
        ctx.selection.addChangeListener(this);
        ctx.proc.structureChanged.addChangeListener(this);
        changeListenerCallback(nullptr);
    }
    ~SourcesView() override { ctx.proc.structureChanged.removeChangeListener(this); ctx.selection.removeChangeListener(this); }
private:
    static constexpr int kHalf = (kWide - 40) / 2, kLfo = kHalf + 40;
    static Area cell(int x, int i) { return spread(x, x + kHalf, 6, i, 420, 94); }
    void changeListenerCallback(juce::ChangeBroadcaster*) override {
        const int s = ctx.selection.source();
        if (s >= SrcEnv1 && s <= SrcEnv4) { const int n = s - SrcEnv1; envs.choose(n); env.setEnv(n); for (auto& [w, p] : envDials) w->setParam(P::env(n, p)); }
        if (s >= SrcLfo1 && s <= SrcLfo8) {
            const int n = s - SrcLfo1; lfos.choose(n); lfo.setLfo(n);
            for (auto& [w, p] : lfoDials) w->setParam(P::lfo(n, p));
            rate.setParams(P::lfo(n, P::LfoRate), P::lfo(n, P::LfoDiv), P::lfo(n, P::LfoSync)); rate.setTint(ctx.theme.sourceColour(s));
        }
        auto numbers = [this](int first, int n) {
            std::vector<Words::Item> w;
            for (int i = 0; i < n; ++i) w.push_back({ String(i + 1), first + i == SrcEnv1 || ! ctx.proc.routesFrom(first + i).empty(), ctx.theme.sourceColour(first + i), {} });      // envelope 1 is always the amp
            return w;
        };
        envs.set(numbers(SrcEnv1, kNumEnv)); lfos.set(numbers(SrcLfo1, kNumLfo));
    }
    Words& envs; EnvView& env; Words& lfos; LfoView& lfo; RateDial& rate;
    std::vector<std::pair<ParamWidget*, int>> envDials, lfoDials;
};

// Four step patterns, one under the other: what moves it on the left, the steps, how many and how they glide on the right.
class StepsPage final : public Page {
public:
    StepsPage(Ctx& c, Variants&) : Page(c) {
        for (int i = 0; i < kNumStepLanes; ++i) {
            const int y = i * (kRow + 12); auto at = [i](int p) { return P::step(i, p); };
            write(String(i + 1), { 0, y - 2, 30, 34 });
            add<ModChip>({ 34, y + 2, 96, 24 }, c, SrcStep1 + i);
            add<Choice>({ 0, y + 38, 130, 24 }, c, at(P::StClock), c.theme.accent).prefix = "Move by: ";
            step[(size_t) i] = &add<Choice>({ 0, y + 64, 130, 24 }, c, at(P::StDiv), c.theme.accent);
            again[(size_t) i] = &add<Choice>({ 0, y + 90, 130, 24 }, c, at(P::StRestart), c.theme.accent);
            add<StepView>({ 146, y, 640, kRow }, c, i);
            add<Dial>({ 798, y + 6, 92, kRow - 10 }, c, at(P::StLength), kInk, "STEPS"); add<Dial>({ 892, y + 6, 92, kRow - 10 }, c, at(P::StGlide), kSoft, "GLIDE");
        }
        tick();
    }
private:
    static constexpr int kRow = 121;
    void tick() override {                                       // what a setting means depends on what moves the pattern
        for (int i = 0; i < kNumStepLanes; ++i) {
            const auto k = (size_t) i; const int clock = juce::roundToInt(ctx.proc.param(P::step(i, P::StClock)).plain());
            if (clock == shown[k]) continue;
            shown[k] = clock; step[k]->prefix = clock == ScHits ? "Glide over: " : "One step: "; step[k]->repaint();
            again[k]->prefix = "From 1 after: "; again[k]->setVisible(clock == ScHits);
        }
    }
    std::array<Choice*, kNumStepLanes> step {}, again {}; std::array<int, kNumStepLanes> shown { -1, -1, -1, -1 };
};

class ModPage final : public Page {
public:
    ModPage(Ctx& c, Variants& v)
        : Page(c), sources(addView<SourcesView>(c, v)), steps(addView<StepsPage>(c, v)), matrix(add<MatrixView>({ 0, 0, kWide, 20 + 19 * 26 }, v.rows.ctx)),          // header and whole rows
          words(addTo<Words>(head, { 0, 0, 500, 48 }, c.theme, 40.f, 26.f)) {
        words.set({ { "Shapes", false, {}, {} }, { "Steps", false, {}, {} }, { "Matrix", false, {}, {} } });
        words.onChange = [this](int i) { sub(i); };
        sub(0);
    }
    void sub(int i) override { words.choose(i); sources.setVisible(i == 0); steps.setVisible(i == 1); matrix.setVisible(i == 2); }
private:
    SourcesView& sources; StepsPage& steps; MatrixView& matrix; Words& words;
};

// ================================================================ FX
class FxPage final : public Page, private juce::ChangeListener {
public:
    FxPage(Ctx& c, Variants& v)
        : Page(c), title(addTo<Words>(head, { 0, 0, 400, 48 }, c.theme, 40.f, 0.f)), power(addTo<Toggle>(head, { 0, 9, 32, 32 }, c, P::fx(0, P::FxOn), c.theme.accent)),
          eq(add<EqView>(kPicture, v.order.ctx)), filter(add<FilterView>(kPicture, c, FilterView::Fx, c.theme.accent)), scope(add<ScopeView>(kPicture, c, ScopeView::Mode::Spectrum, c.theme.accent)),
          mouth(add<MouthView>(kPicture, c, c.theme.accent)), grind(add<GrindView>(kPicture, c, c.theme.accent)) {
        add<FxOrderList>({ -2, 0, 194, kBodyHeight }, v.order.ctx, true);
        ctx.selection.addChangeListener(this);
        changeListenerCallback(nullptr);
    }
    ~FxPage() override { ctx.selection.removeChangeListener(this); }
    void sub(int u) override { if (u >= 0) ctx.selection.setFxUnit(u); }
    // The unit's panel is the kit's; its dials get their values written into the rings like everywhere else.
    void paintOverChildren(Graphics& g) override { if (panel) values(g, *panel); }
private:
    static constexpr int kPanelHeight = 116, kTallPanel = 212;               // makes every unit one row of large dials; the Grinder has too many for one
    inline static const Area kPicture { 230, 0, kWide - 230, kBodyHeight - kPanelHeight - 22 }, kPanel { kBleed + 230 - 4, kBodyHeight - kPanelHeight, kWide - 230 + 8, kPanelHeight };
    void changeListenerCallback(juce::ChangeBroadcaster*) override {
        const int u = ctx.selection.fxUnit();
        if (u == unit) return;
        unit = u;
        title.set({ { fxName(u), false, {}, {} } });
        title.shrink();
        power.setParam(P::fx(u, P::FxOn)); power.setTopLeftPosition(title.getRight() + 2, power.getY());
        eq.setVisible(u == P::FxEq); filter.setVisible(P::fxKind(u) == P::FxFilter); mouth.setVisible(u == P::FxMouth); grind.setVisible(u == P::FxGrind);
        scope.setVisible(! eq.isVisible() && ! filter.isVisible() && ! mouth.isVisible() && ! grind.isVisible());
        if (filter.isVisible()) filter.setWhich(FilterView::whichFx(u), ctx.theme.accent);
        panel = std::make_unique<FxPanel>(ctx, u, false);
        addAndMakeVisible(*panel);
        settle(u == P::FxGrind ? kTallPanel - kPanelHeight : 0);
        grind.setBounds(kPicture.withTrimmedBottom(kTallPanel - kPanelHeight).translated(kBleed, 0));
    }
    // The panel centres its groups. Take the slack off both sides so they start at the column edge instead.
    void settle(int taller) {
        auto r = kPanel.withTop(kPanel.getY() - taller);
        auto shape = [this] { std::vector<Area> a; for (auto* c : panel->getChildren()) a.push_back(c->getBounds() - panel->getChildren().getFirst()->getPosition()); return a; };
        panel->setBounds(r);
        for (const auto wanted = shape(); r.getWidth() > 100;) {
            const auto next = r.withWidth(r.getWidth() - 2);
            panel->setBounds(next);
            if (shape() != wanted) break;
            r = next;
        }
        // Cells of a fractional width round into each other by a pixel; the nearest width with whole cells does not.
        auto clash = [this] { const auto& k = panel->getChildren(); for (int i = 1; i < k.size(); ++i) for (int j = 0; j < i; ++j) if (k[i]->getBounds().intersects(k[j]->getBounds())) return true; return false; };
        panel->setBounds(r);
        for (int less = 1; less < 16 && clash(); ++less) panel->setBounds(r.withWidth(r.getWidth() - less));
    }
    void values(Graphics& g, const Component& in) const {
        for (auto* c : in.getChildren()) {
            if (! c->isVisible()) continue;
            if (const auto* k = dynamic_cast<const Knob*>(c)) {
                const auto b = getLocalArea(k, k->getLocalBounds()).toFloat();
                const float d = jmin(b.getWidth(), (b.getHeight() - 13.f) / 0.92f);           // Knob::dial()
                const bool on = passes({ P::fx(unit, P::FxOn) }) && (P::fxKind(unit) != P::FxComp || k->paramIndex() < P::fx(unit, P::CompLow) || k->paramIndex() > P::fx(unit, P::CompHigh) || passes({ P::fx(unit, P::CompMulti) }));
                paintValue(g, ctx.theme, { b.getCentreX() - d * 0.5f, b.getY() + (b.getHeight() - d * 0.92f - 13.f) * 0.5f, d, d }, k->paramIndex(), ctx.proc.param(k->paramIndex()).getValue(), on);
            } else values(g, *c);
        }
    }
    Words& title; Toggle& power; EqView& eq; FilterView& filter; ScopeView& scope; MouthView& mouth; GrindView& grind; std::unique_ptr<FxPanel> panel; int unit = -1;
};

// ================================================================ ARP
class ArpPage final : public Page {
public:
    explicit ArpPage(Ctx& c) : Page(c) {
        add<ArpView>({ -8, 46, kWide + 16, 322 }, c);
        const int latch = toggleWidth(c.theme, "LATCH"), pattern = toggleWidth(c.theme, "PATTERN");
        auto& title = addTo<Words>(head, { 0, 0, 300, 48 }, c.theme, 40.f, 0.f);
        title.set({ { "Arpeggiator", false, {}, {} } }); title.shrink();
        addTo<Toggle>(head, { title.getRight() + 2, 9, 32, 32 }, c, P::arp(P::ArpOn), c.theme.accent);
        std::vector<ParamWidget*> w { &add<Choice>({ 0, 0, 262, 36 }, c, P::arp(P::ArpModeP), c.theme.accent), &add<Toggle>({ kWide - pattern - latch - 32, 8, latch, 22 }, c, P::arp(P::ArpLatch), c.theme.accent, "LATCH"),
                                      &add<Toggle>({ kWide - pattern, 8, pattern, 22 }, c, P::arp(P::ArpPattern), c.theme.accent, "PATTERN") };
        int i = 0;
        for (const auto& [p, l] : { std::pair(P::ArpDiv, "RATE"), std::pair(P::ArpGate, "GATE"), std::pair(P::ArpSwing, "SWING"), std::pair(P::ArpOctaves, "OCTAVES"), std::pair(P::ArpChance, "CHANCE"),
                                    std::pair(P::ArpTranspose, "TRANSPOSE"), std::pair(P::ArpLength, "STEPS"), std::pair(P::ArpVelAmt, "VELOCITY") }) {
            auto& d = add<Dial>(spread(0, kWide, 8, i, 392, 122), c, P::arp(p), i == 0 ? c.theme.accent : (i < 4 ? kInk : kSoft), l);
            if (i++ < 6) w.push_back(&d); else gate({ { P::arp(P::ArpOn) }, { P::arp(P::ArpPattern) } }, { &d });
        }
        gate({ { P::arp(P::ArpOn) } }, w);
    }
};

// ================================================================ GLOBAL
class GlobalPage final : public Page {
public:
    explicit GlobalPage(Ctx& c) : Page(c) {
        pageTitle(*this, c, "Global");
        write("Output", { 0, 0, 200, 36 });
        const int limiter = toggleWidth(c.theme, "LIMITER");
        add<Toggle>({ kWide - limiter, 8, limiter, 22 }, c, P::glo(P::GloLimiter), c.theme.accent, "LIMITER");
        const int vary = toggleWidth(c.theme, "VARY");
        add<Toggle>({ kWide - limiter - 14 - vary, 8, vary, 22 }, c, P::gloMore(P::GmVary), c.theme.accent, "VARY");
        add<ScopeView>({ 0, 46, kWide, 220 }, c, ScopeView::Mode::Wave, c.theme.accent);
        constexpr int glide = 268, tuning = 424, bend = 818, top = 300, row = 384, h = 124;
        for (const auto& [x, s] : { std::pair(0, "Voices"), std::pair(glide, "Glide"), std::pair(tuning, "Tuning"), std::pair(bend, "Pitch bend") }) write(s, { x, top, 200, 32 });
        add<Choice>({ 0, top + 38, 180, 24 }, c, P::glo(P::GloVoiceMode), c.theme.accent);
        add<Choice>({ glide, top + 38, 130, 24 }, c, P::glo(P::GloGlideMode), c.theme.accent);
        auto dial = [&](int x, int p, Colour ink, const char* l) { add<Dial>({ x - 8, row, 117, h }, c, P::glo(p), ink, l); };           // x: left edge of the ring
        auto number = [&](int x, int w, int p, const char* l) { add<Numeral>({ x, row, w, h }, c, P::glo(p), l, 50.f, true); };
        number(0, 100, P::GloPolyphony, "POLYPHONY"); dial(114, P::GloVelSens, kInk, "VELOCITY");
        dial(glide, P::GloGlide, kInk, "TIME");
        number(tuning, 104, P::GloTranspose, "TRANSPOSE"); dial(tuning + 118, P::GloPitch, kInk, "PITCH"); dial(tuning + 240, P::GloTune, kInk, "FINE TUNE");
        number(bend, 80, P::GloBendUp, "UP"); number(bend + 90, 76, P::GloBendDown, "DOWN");
    }
};

// ================================================================ SEE
// Live pictures of how the sound is made. The engine is only listened to while this page is open.
class SeePage final : public Page {
public:
    explicit SeePage(Ctx& c) : Page(c), watch(c), words(addTo<Words>(head, { 0, 0, 660, 48 }, c.theme, 40.f, 26.f)) {
        std::vector<Words::Item> names;
        for (const auto& v : viz::visuals()) {
            names.push_back({ v.name, false, {}, {} });
            auto p = v.make(c, watch);
            p->onEdit = [this](int param) { if (onEdit) onEdit(param); };
            addChildComponent(*p); p->setBounds(kBleed, 0, kWide, kBodyHeight);
            pictures.push_back(std::move(p));
        }
        words.set(std::move(names));
        words.onChange = [this](int i) { sub(i); };
        c.proc.structureChanged.addChangeListener(&edits);
        c.proc.presets().addChangeListener(&edits);
        sub(0);
    }
    ~SeePage() override { ctx.proc.presets().removeChangeListener(&edits); ctx.proc.structureChanged.removeChangeListener(&edits); }
    std::function<void(int)> onEdit;
    void sub(int i) override {
        if (chosen >= 0 && isVisible()) pictures[(size_t) chosen]->close();
        chosen = i; words.choose(i);
        for (int k = 0; k < (int) pictures.size(); ++k) pictures[(size_t) k]->setVisible(k == i);
        if (isVisible()) open();
    }
    void visibilityChanged() override { if (isVisible()) open(); else { pictures[(size_t) chosen]->close(); watch.setActive(false); } }
private:
    void open() { watch.setActive(true); rate = watch.sampleRate(); watch.update(); pictures[(size_t) chosen]->open(); }
    void tick() override {
        if (! isVisible() || chosen < 0) return;
        watch.update();
        if (std::abs(watch.sampleRate() - rate) > 0.5) { watch.setActive(false); open(); }           // the host changed it: the clock starts again
        pictures[(size_t) chosen]->step();
    }
    struct Edits final : juce::ChangeListener {
        explicit Edits(SeePage& p) : page(p) {}
        void changeListenerCallback(juce::ChangeBroadcaster*) override { if (page.isVisible()) page.pictures[(size_t) page.chosen]->step(true); }
        SeePage& page;
    };
    viz::Watch watch; Words& words; std::vector<std::unique_ptr<viz::Visual>> pictures; int chosen = -1; double rate = 0; Edits edits { *this };
};

// ================================================================ macros
// Large and centred on the play page, small with a drag handle in the dock. Macros nothing listens to are grey.
class Macro final : public Component, private juce::ChangeListener {
public:
    Macro(Ctx& c, int i) : ctx(c), index(i), dial(c, P::macro(i), c.theme.accent), chip(c, SrcMacro1 + i) {
        dial.labelled = false; chip.shortName = true;
        name.setEditable(false, true, false); name.setBorderSize({}); name.setMinimumHorizontalScale(0.7f);
        name.setColour(juce::Label::textWhenEditingColourId, c.theme.text); name.setColour(juce::Label::backgroundWhenEditingColourId, c.theme.raised);
        name.setTooltip("Double-click to rename");
        name.onTextChange = [this] { const auto t = name.getText().trim(); ctx.proc.setMacroName(index, t.isEmpty() ? "Macro " + String(index + 1) : t); };
        addAndMakeVisible(dial); addAndMakeVisible(name); addAndMakeVisible(chip);
        ctx.proc.structureChanged.addChangeListener(this);
        refresh();
    }
    ~Macro() override { ctx.proc.structureChanged.removeChangeListener(this); }
    void setLarge(bool l) { large = l; refresh(); resized(); }
    static float ring(float height) { return visible(dialSize({ 0, 0, 400, height - 22 }, false)); }          // when large
    void resized() override {
        auto r = getLocalBounds();
        chip.setVisible(! large);
        name.setFont(ctx.theme.font(large ? 16.f : 12.f, large ? Weight::Bold : Weight::Medium));
        name.setJustificationType(large ? Justification::centred : Justification::centredLeft);
        if (large) { name.setBounds(r.removeFromBottom(22)); dial.setBounds(r); return; }
        dial.setBounds(r.removeFromLeft(r.getHeight())); r.removeFromLeft(6); r.removeFromRight(8);
        name.setBounds(r.removeFromTop(18)); chip.setBounds(r.removeFromBottom(21));
    }
private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }
    void refresh() {
        bool used = false;
        for (int s = 0; s < kNumModSlots; ++s) { const auto r = ctx.proc.route(s); used = used || (r.active() && (r.source == SrcMacro1 + index || r.aux == SrcMacro1 + index)); }
        dial.setDimmed(! used);
        name.setColour(juce::Label::textColourId, used ? ctx.theme.text : ctx.theme.textDim.withMultipliedAlpha(0.82f));
        if (! name.isBeingEdited()) name.setText(ctx.proc.macroName(index), juce::dontSendNotification);
    }
    Ctx& ctx; int index; bool large = false; Dial dial; juce::Label name; ModChip chip;
};

// ================================================================ the layout
class StageLayout final : public Layout, private FrameClock::Listener, private juce::ChangeListener {
public:
    explicit StageLayout(Ctx& c)
        : Layout(c), variants(c), rail(c.theme, 17.f, 0.f, true), scope(variants.rail.ctx, ScopeView::Mode::Wave, c.theme.accent), meter(variants.meter.ctx, false),
          volume(c, P::glo(P::GloVolume), kSoft), layouts(c), bar(variants.bare.ctx), keys(variants.keys.ctx, true) {
        rail.indent = (float) kMargin;
        rail.onChange = [this](int i) { go(i); };
        for (Component* x : { (Component*) &rail, (Component*) &scope, (Component*) &meter, (Component*) &volume, (Component*) &layouts, (Component*) &bar, (Component*) &keys }) addAndMakeVisible(x);

        auto play = std::make_unique<PlayPage>(c, variants); auto osc = std::make_unique<OscPage>(c, variants);
        play->onOsc = [this, o = osc.get()](int i) { oscShown = i; o->sub(i); };
        osc->onOsc = [this, p = play.get()](int i) { oscShown = i; p->showOsc(i); };
        playPage = play.get(); oscPage = osc.get();
        auto see = std::make_unique<SeePage>(c);
        see->onEdit = [this](int p) { edit(p); };
        pageList.push_back(std::move(play)); pageList.push_back(std::move(see)); pageList.push_back(std::move(osc)); pageList.push_back(std::make_unique<StrikePage>(c)); pageList.push_back(std::make_unique<FilterPage>(c)); pageList.push_back(std::make_unique<ModPage>(c, variants));
        pageList.push_back(std::make_unique<FxPage>(c, variants)); pageList.push_back(std::make_unique<ArpPage>(c)); pageList.push_back(std::make_unique<GlobalPage>(c));
        for (auto& p : pageList) { addChildComponent(p->head); addChildComponent(*p); }

        for (int s : { (int) SrcEnv1, (int) SrcEnv2, (int) SrcEnv3, (int) SrcEnv4, (int) SrcLfo1, (int) SrcLfo2, (int) SrcLfo3, (int) SrcLfo4, (int) SrcLfo5, (int) SrcLfo6, (int) SrcLfo7, (int) SrcLfo8, (int) SrcStep1, (int) SrcStep2, (int) SrcStep3, (int) SrcStep4,
                       (int) SrcVelocity, (int) SrcNote, (int) SrcModWheel, (int) SrcPitchBend, (int) SrcAftertouch, (int) SrcRandom, (int) SrcAlternate, (int) SrcConstant }) { chips.push_back(std::make_unique<ModChip>(c, s)); addAndMakeVisible(*chips.back()); }
        for (int i = 0; i < kNumMacro; ++i) { macros.push_back(std::make_unique<Macro>(c, i)); addAndMakeVisible(*macros.back()); }
        c.clock.add(this);
        c.proc.presets().addChangeListener(this);
        oscPage->sub(0);
        go(0);
        c.clock.tick();          // every section dimmed or lit before the first paint
    }
    ~StageLayout() override { ctx.proc.presets().removeChangeListener(this); ctx.clock.remove(this); }

    juce::StringArray pages() const override { juce::StringArray a; for (const auto& s : kScreens) a.add(s.name); return a; }
    void showPage(int i) override {
        if (! juce::isPositiveAndBelow(i, (int) std::size(kScreens))) return;
        const auto& s = kScreens[i];
        go(s.page);
        if (s.page == Play) playPage->browse(s.sub == 1); else pageList[(size_t) s.page]->sub(s.sub);
    }

    void paint(Graphics& g) override {
        Layout::paint(g);
        g.setColour(ctx.theme.text);
        drawFit(g, "ICHOR", { (float) kMargin, 26, (float) kRail, 26 }, ctx.theme.font(25.f, Weight::Bold), Justification::centredLeft);
    }

    void resized() override {
        rail.setBounds(0, 92, kMargin + kRail, 9 * 37);
        volume.setBounds(kMargin - 8, 482, kRail + 16, 112);
        scope.setBounds(kMargin, 612, kRail, 44);
        meter.setBounds(kMargin, 664, kRail, 13);
        layouts.setBounds(kMargin, 689, 116, 24);
        bar.setBounds(kWidth - kMargin - 300, kMargin + 8, 300, 28);
        for (auto& p : pageList) { p->head.setBounds(kLeft, kMargin - 2, 660, 48); p->setBounds(kLeft - kBleed, kBody, kWide + 2 * kBleed, kBodyHeight); }
        pageList[0]->head.setBounds({}); pageList[0]->setBounds(kLeft - kBleed, kMargin, kWide + 2 * kBleed, PlayPage::kTall);
        keys.setBounds(kLeft, 662, kWide, 50);
        // 24 chips in four groups: envelopes, LFOs, step patterns, playing
        float x = (float) kLeft;
        const float gap = 3, between = 11, w = ((float) kWide - 20 * gap - 3 * between) / 24.f;
        for (size_t i = 0; i < chips.size(); ++i) {
            chips[i]->setBounds(Rect(x, 630, w, 24).toNearestInt());
            x += w + (i == 3 || i == 11 || i == 15 ? between : gap);
        }
        place();
    }

private:
    struct Screen { const char* name; int page, sub; };
    enum PageId { Play, See, Osc, Strike, Filter, Mod, Fx, Arp, Global };                                  // the order of the rail
    static constexpr Screen kScreens[] { { "Play", Play, 0 }, { "Browser", Play, 1 }, { "River", See, 0 }, { "Lifeline", See, 1 }, { "Organism", See, 2 }, { "Osc A", Osc, 0 }, { "Osc B", Osc, 1 }, { "Osc C", Osc, 2 }, { "Sub Noise", Osc, 3 }, { "Strike", Strike, 0 },
                                         { "Filter Amp", Filter, 0 }, { "Mod Shapes", Mod, 0 }, { "Mod Steps", Mod, 1 }, { "Mod Matrix", Mod, 2 }, { "FX", Fx, -1 }, { "FX EQ", Fx, P::FxEq }, { "FX Filter", Fx, P::FxFilter }, { "FX Mouth", Fx, P::FxMouth }, { "FX Grinder", Fx, P::FxGrind }, { "Arp", Arp, 0 }, { "Global", Global, 0 } };
    // Opens the page where a parameter lives.
    void edit(int p) {
        auto open = [this](PageId id, int sub) { go(id); pageList[(size_t) id]->sub(sub); };
        p = P::homeOf(p);
        if (p == viz::kLoudness || (p >= P::FiltBase && p < P::EnvBase)) go(Filter);
        else if (p < P::SubBase) open(Osc, p / P::kOscCount);
        else if (p < P::FiltBase) open(Osc, kNumOsc);
        else if (p < P::LfoBase) { ctx.selection.setSource(SrcEnv1 + (p - P::EnvBase) / P::kEnvCount); open(Mod, 0); }
        else if (p < P::MacroBase) { ctx.selection.setSource(SrcLfo1 + (p - P::LfoBase) / P::kLfoCount); open(Mod, 0); }
        else if (p < P::AmtBase) go(Play);
        else if (p < P::ArpBase) open(Mod, 2);
        else if (p >= P::StepBase && p < P::FxMoreBase) { ctx.selection.setSource(SrcStep1 + (p - P::StepBase) / P::kStepCount); open(Mod, 1); }
        else if (p >= P::StrikeBase && p < P::StrikeBase + P::kStrikeCount) go(Strike);
        else if (p < P::GloBase) go(Arp);
        else if (p < P::FxBase) go(Global);
        else for (int u = 0; u < P::kNumFx; ++u) if (p >= P::fxBase(u) && p < P::fxBase(u) + P::kFxCounts[u]) open(Fx, u);
    }
    void go(int p) {
        page = p;
        rail.choose(p);
        if (p != 0) playPage->browse(false);
        for (int i = 0; i < (int) pageList.size(); ++i) { pageList[(size_t) i]->setVisible(i == p); pageList[(size_t) i]->head.setVisible(i == p && i > 0); }
        bar.setVisible(p != 0); keys.setVisible(p == 0);
        for (auto& c : chips) c->setVisible(p != 0);
        place();
        if (p == 0) showSounding();
    }
    // The play page never opens on a silent oscillator when another one is sounding.
    void showSounding() {
        auto on = [this](int o) { return ctx.proc.param(P::osc(o, P::OscOn)).getValue() >= 0.5f; };
        if (! on(oscShown)) for (int i = 0; i < kNumOsc; ++i) if (on(i)) { oscPage->sub(i); return; }
    }
    void place() {
        for (int i = 0; i < (int) macros.size(); ++i) {
            const float ring = Macro::ring(134), pitch = ((float) kWide - ring) / 7.f;                    // outer rings touch the column edges
            const int x0 = kLeft + kWide * i / kNumMacro - 4, x1 = kLeft + kWide * (i + 1) / kNumMacro - 4, w = (int) pitch - 1;
            macros[(size_t) i]->setLarge(page == 0);
            macros[(size_t) i]->setBounds(page == 0 ? Area(juce::roundToInt((float) kLeft + ring * 0.5f + pitch * (float) i) - w / 2, 512, w, 134) : Area(x0, 666, x1 - x0, 46));
        }
    }
    void frame() override {
        auto on = [this](int p) { return ctx.proc.param(p).getValue() >= 0.5f; };
        bool fx = false; for (int u = 0; u < P::kNumFx; ++u) fx = fx || on(P::fx(u, P::FxOn));
        const auto mark = ctx.theme.accent;
        rail.set({ { "Play", false, mark, {} }, { "See", false, mark, {} }, { "Osc", false, mark, {} }, { "Strike", on(P::strike(P::StrOn)), mark, {} }, { "Filter", on(P::filt(P::FltOn)), mark, {} }, { "Mod", false, mark, {} }, { "FX", fx, mark, {} }, { "Arp", on(P::arp(P::ArpOn)), mark, {} }, { "Global", false, mark, {} } });
    }
    void changeListenerCallback(juce::ChangeBroadcaster*) override {
        const auto name = ctx.proc.presets().currentName();
        if (std::exchange(lastName, name) != name && page != Osc) showSounding();
    }

    Variants variants;
    Words rail; ScopeView scope; MeterView meter; Dial volume; LayoutSwitcher layouts; PresetBar bar; KeyboardStrip keys;
    std::vector<std::unique_ptr<Page>> pageList; PlayPage* playPage = nullptr; OscPage* oscPage = nullptr;
    std::vector<std::unique_ptr<ModChip>> chips; std::vector<std::unique_ptr<Macro>> macros;
    int page = 0, oscShown = 0; String lastName;
};

} // namespace

LayoutInfo stageLayout() {
    return { "Stage", "Play first: one big sound, eight macros, depth a click away", kWidth, kHeight, [] () -> std::unique_ptr<Theme> { return std::make_unique<StageTheme>(); },
             [](Ctx& c) -> std::unique_ptr<Layout> { return std::make_unique<StageLayout>(c); } };
}

} // namespace ui
