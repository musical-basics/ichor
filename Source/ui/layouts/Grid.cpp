// LAYOUT 5, "Grid": the whole synth on one printed patch sheet, no tabs.
//
// Everything sits on one module: six tiles of 234 px across, three cells of 74 x 24 in each, rows every 26 px. A tile spans whole
// tiles, a control spans whole cells, so every column lines up from the top of the sheet to the bottom.
//
//   ICHOR  preset          | what the patch is        | meter  layout
//   A      position level  table warps pitch  tuning  | its filter
//   B      ..                                         | ..
//   C      ..                                         | ..
//   SUB    | NOISE         | MACROS                   | MAIN FILTER
//   ENV 1  | ENV 2         | ENV 3     | ENV 4        | MATRIX, 12 rows
//   LFO index, editor      | FX chain, opened unit    | |
//   ARP                    | output and voice, keys   | STEP PATTERN
//
// Colour means function: blue makes sound, coral filters, straw and olive modulate, lilac is FX, green is played by hand.
// Cells at their default value print quietly and changed ones print bright, so the sheet reads as "what is this patch".
#include "ui/Layout.h"
#include "ui/kit/Controls.h"
#include "ui/kit/ControlsDetail.h"
#include "ui/kit/Displays.h"

namespace ui {
namespace {

using namespace ichor;
using juce::Colour;
using juce::Graphics;
using juce::Justification;
using juce::Path;
using juce::String;
using Rect = juce::Rectangle<float>;
using Recti = juce::Rectangle<int>;
using Pt = juce::Point<float>;

constexpr float kPi = juce::MathConstants<float>::pi;

// ================================================================ the module
constexpr int kWidth = 1440, kHeight = 900;
constexpr int kMargin = 8, kTop = 9, kGutter = 4, kPad = 4;
constexpr int kCellW = 74, kCellH = 24, kGap = 2, kRow = kCellH + kGap;
constexpr int kTile = 2 * kPad + 3 * kCellW + 2 * kGap;                      // 234

constexpr int cellX(int col) { return kMargin + col / 3 * (kTile + kGutter) + kPad + col % 3 * (kCellW + kGap); }
constexpr int tileH(int rows) { return 2 * kPad + rows * kRow - kGap; }
// A block of cells. `top` is where the tile's first row starts.
Recti cells(int top, int col, int row, int cols = 1, int rows = 1) {
    return { cellX(col), top + row * kRow, cellX(col + cols - 1) + kCellW - cellX(col), rows * kRow - kGap };
}

constexpr int kHeaderTop = kTop + kPad;
constexpr int kBandTop[4] { kTop + 36 + kPad, kTop + 36 + 88 + kPad, kTop + 36 + 176 + kPad, kTop + 36 + 264 + kPad };
constexpr int kEnvTop = kTop + 36 + 352 + kPad, kMidTop = kEnvTop + tileH(6) + kGutter, kLowTop = kMidTop + tileH(7) + kGutter;
static_assert(kLowTop - kPad + tileH(5) + kTop == kHeight && cellX(17) + kCellW + kPad + kMargin == kWidth);

// ================================================================ theme
Colour blend(Colour a, Colour b, float t) { return a.interpolatedWith(b, t); }

// A rectangular dial: the value sweeps clockwise from the bottom left corner to the bottom right one.
struct Gauge {
    explicit Gauge(Rect a) : r(a), c(a.getCentre()), low(kPi - std::atan2(a.getWidth(), a.getHeight())), high(std::atan2(a.getWidth(), a.getHeight())) {}
    float angle(float v) const { return (2.f * juce::jlimit(0.f, 1.f, v) - 1.f) * low; }
    Pt edge(float a) const {
        const float s = std::sin(a), k = -std::cos(a);
        const float t = juce::jmin(r.getWidth() * 0.5f / juce::jmax(1e-4f, std::abs(s)), r.getHeight() * 0.5f / juce::jmax(1e-4f, std::abs(k)));
        return { c.x + s * t, c.y + k * t };
    }
    // Along the edge from one angle to another, through the corners in between.
    void trace(Path& p, float a, float b, bool start) const {
        start ? p.startNewSubPath(edge(a)) : p.lineTo(edge(a));
        for (const float corner : { -high, high }) if (corner > a + 1e-3f && corner < b - 1e-3f) p.lineTo(edge(corner));
        p.lineTo(edge(b));
    }
    Path wedge(float a, float b) const { Path p; p.startNewSubPath(c); trace(p, a, b, false); p.closeSubPath(); return p; }
    Rect r; Pt c; float low, high;
};

class GridTheme final : public Theme {
public:
    GridTheme() {
        bg = Colour(0xff191716); panel = Colour(0xff272422); raised = Colour(0xff35312d); line = Colour(0xff4a453f);
        text = Colour(0xfff1ebe1); textDim = Colour(0xffa89f93); display = Colour(0xff1c1a18); grid = Colour(0xff312d2a);
        const Colour source(0xff8db7d6), filterC(0xffe39a86), effect(0xffb9a6da), hand(0xff8cc8ac);
        osc = { source, source, source }; sub = noise = source;
        filter = filterC; fx = effect;
        env = Colour(0xffe3c07a); lfo = Colour(0xffc3cb7e);
        macro = other = accent = hand;
        warn = Colour(0xffe5806c);
        corner = 0.f; stroke = 1.f;
    }

    juce::Font font(float size, Weight w) const override {
        static const String family = pickFamily({ "Avenir Next Condensed", "Arial Narrow", "Helvetica Neue" });
        const char* style = w == Weight::Light ? "Regular" : (w == Weight::Regular ? "Regular" : (w == Weight::Medium ? "Medium" : "Demi Bold"));
        return juce::Font(juce::FontOptions(family, style, size).withPointHeight(size));
    }
    juce::Font numberFont(float size) const override {
        static const String family = pickFamily({ "DIN Alternate", "Helvetica Neue" });      // figures of one width, plain zeros
        return juce::Font(juce::FontOptions(family, family == "DIN Alternate" ? "Bold" : "Medium", size).withPointHeight(size));
    }

    void paintPanel(Graphics& g, Rect r, Colour) const override {
        g.setColour(panel); g.fillRect(r);
        g.setColour(line); g.drawRect(r, 1.f);
    }
    void paintDisplay(Graphics& g, Rect r) const override {
        g.setColour(display); g.fillRect(r);
        g.setColour(line.withMultipliedAlpha(0.55f)); g.drawRect(r, 1.f);
    }

    void paintKnob(Graphics& g, Rect r, const KnobState& s) const override { paintDial(g, r, s, std::abs(s.value - (s.bipolar ? 0.5f : 0.f)) > 0.004f); }

    // quiet (not loud): the setting is where the synth put it, so it is drawn without emphasis.
    void paintDial(Graphics& g, Rect r, const KnobState& s, bool loud) const {
        if (r.getWidth() < 8 || r.getHeight() < 8) return;
        const float d = juce::jmin(r.getWidth(), r.getHeight());
        const float band = d >= 34.f ? 5.f : 3.f;                            // lane for modulation ranges, kept free when unused
        const bool gauge = d >= 34.f, hot = s.hover || s.dragging;            // a gauge leaves its bottom open for the value
        const Gauge dial(r.reduced(band));
        const Colour tint = s.enabled ? s.colour : blend(s.colour, panel, 0.6f);
        loud = (loud || s.modulated || hot) && s.enabled;

        g.setColour(display.withMultipliedAlpha(s.enabled ? 1.f : 0.6f));
        gauge ? g.fillPath(dial.wedge(-dial.low, dial.low)) : g.fillRect(dial.r);
        if (s.dropTarget) { g.setColour(s.colour.withAlpha(0.3f)); g.fillPath(dial.wedge(-dial.low, dial.low)); }

        const float zero = s.bipolar ? 0.f : -dial.low, at = dial.angle(s.value), now = dial.angle(s.live);
        if (std::abs(at - zero) > 0.01f) {
            g.setColour(blend(tint, display, hot ? 0.12f : (loud ? 0.26f : 0.58f)));
            g.fillPath(dial.wedge(juce::jmin(zero, at), juce::jmax(zero, at)));
        }
        g.setColour(hot ? line.brighter(0.5f) : line.withMultipliedAlpha(s.enabled ? 1.f : 0.6f));
        if (gauge) { Path rim; dial.trace(rim, -dial.low, dial.low, true); g.strokePath(rim, juce::PathStrokeType(1.f)); }
        else g.drawRect(dial.r, 1.f);

        if (s.modulated && s.enabled) {                                      // the hand moves, a tick stays at the setting
            g.setColour(tint); g.drawLine({ blendPt(dial.c, dial.edge(at), 0.62f), dial.edge(at) }, 1.f);
        }
        g.setColour(! s.enabled ? textDim.withMultipliedAlpha(0.5f) : (loud ? text : textDim));
        g.drawLine({ dial.c, dial.edge(now) }, gauge ? 2.f : 1.5f);

        if (! s.arcs.empty()) {
            const int n = juce::jmin(band > 4.f ? 3 : 2, (int) s.arcs.size());
            const float lane = band / (float) n;
            for (int i = 0; i < n; ++i) {
                const auto& a = s.arcs[(size_t) i];
                float lo = a.bipolar ? s.value - std::abs(a.depth) : juce::jmin(s.value, s.value + a.depth);
                float hi = a.bipolar ? s.value + std::abs(a.depth) : juce::jmax(s.value, s.value + a.depth);
                lo = juce::jlimit(0.f, 0.98f, lo); hi = juce::jlimit(lo + 0.02f, 1.f, hi);
                const Gauge ring(r.reduced(band).expanded(lane * ((float) i + 0.5f)));
                Path p; ring.trace(p, ring.angle(lo), ring.angle(hi), true);
                g.setColour(s.enabled ? a.colour : blend(a.colour, panel, 0.6f));
                g.strokePath(p, juce::PathStrokeType(n == 1 ? juce::jmin(2.5f, lane - 0.5f) : lane - 0.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
            }
        }
        if (s.dropTarget) { g.setColour(s.colour); g.drawRect(r, 1.5f); }
    }

    void paintFader(Graphics& g, Rect r, const KnobState& s, bool vertical) const override {
        const float across = vertical ? r.getWidth() : r.getHeight(), t = juce::jlimit(4.f, 8.f, across * 0.36f);
        const Rect run = vertical ? r.reduced(0, 2) : r.reduced(2, 0);
        const float mid = vertical ? r.getCentreX() : r.getCentreY();
        auto pos = [&](float v) { v = juce::jlimit(0.f, 1.f, v); return vertical ? run.getBottom() - v * run.getHeight() : run.getX() + v * run.getWidth(); };
        auto bar = [&](float v0, float v1, float centre, float thick) {
            const float a = juce::jmin(pos(v0), pos(v1)), b = juce::jmax(pos(v0), pos(v1));
            return vertical ? Rect(centre - thick * 0.5f, a, thick, b - a) : Rect(a, centre - thick * 0.5f, b - a, thick);
        };
        const Colour tint = s.enabled ? s.colour : blend(s.colour, panel, 0.72f);
        if (s.dropTarget) { g.setColour(s.colour.withAlpha(0.2f)); g.fillRect(r); }
        g.setColour(display); g.fillRect(bar(0, 1, mid, t));
        g.setColour(line.withMultipliedAlpha(0.7f)); g.drawRect(bar(0, 1, mid, t), 1.f);
        g.setColour(blend(tint, display, 0.2f)); g.fillRect(bar(s.bipolar ? 0.5f : 0.f, s.value, mid, t));
        if (s.bipolar) { g.setColour(textDim); g.fillRect(vertical ? Rect(mid - t * 0.5f - 2, pos(0.5f) - 0.5f, t + 4, 1) : Rect(pos(0.5f) - 0.5f, mid - t * 0.5f - 2, 1, t + 4)); }
        for (size_t i = 0; i < juce::jmin<size_t>(2, s.arcs.size()); ++i) {
            const auto& a = s.arcs[i];
            const float lo = juce::jlimit(0.f, 1.f, a.bipolar ? s.value - std::abs(a.depth) : s.value), hi = juce::jlimit(0.f, 1.f, a.bipolar ? s.value + std::abs(a.depth) : s.value + a.depth);
            g.setColour(a.colour); g.fillRect(bar(lo, hi, mid + (vertical ? 1.f : -1.f) * (t * 0.5f + 2.f + 2.5f * (float) i), 1.5f));
        }
        const float len = juce::jmin(across - 2.f, t + 8.f);
        const Rect thumb = (vertical ? Rect(len, 3.f) : Rect(3.f, len)).withCentre(vertical ? Pt(mid, pos(s.modulated ? s.live : s.value)) : Pt(pos(s.modulated ? s.live : s.value), mid));
        g.setColour(s.enabled ? text : textDim.withMultipliedAlpha(0.5f)); g.fillRect(thumb.constrainedWithin(r));
    }

    void paintToggle(Graphics& g, Rect r, const String& label, bool on, bool hover, Colour tint) const override {
        if (label.isEmpty()) {
            const float d = juce::jmin(r.getWidth(), r.getHeight());
            const Rect box = Rect(d, d).withCentre(r.getCentre()).reduced(d > 20 ? 2.f : 0.f);
            g.setColour(on ? (hover ? tint.brighter(0.15f) : tint) : (hover ? raised.brighter(0.15f) : raised)); g.fillRect(box);
            if (! on) { g.setColour(line); g.drawRect(box, 1.f); }
            paintIcon(g, Icon::Power, box.reduced(box.getWidth() * 0.22f), on ? bg : (hover ? text : textDim));
            return;
        }
        g.setColour(on ? tint : (hover ? raised.brighter(0.12f) : raised)); g.fillRect(r);
        if (! on) { g.setColour(line); g.drawRect(r, 1.f); }
        g.setColour(on ? bg : (hover ? text : textDim));
        detail::drawFit(g, label, r.reduced(4, 0), font(fit(r), Weight::Bold), Justification::centred);
    }
    void paintButton(Graphics& g, Rect r, const String& label, bool active, bool hover, Colour tint) const override {
        g.setColour(active ? (hover ? tint.brighter(0.15f) : tint) : (hover ? raised.brighter(0.15f) : raised)); g.fillRect(r);
        if (! active) { g.setColour(hover ? line.brighter(0.4f) : line); g.drawRect(r, 1.f); }
        g.setColour(active ? bg : text);
        detail::drawFit(g, label, r.reduced(4, 0), font(fit(r), active ? Weight::Bold : Weight::Medium), Justification::centred);
    }
    void paintChoice(Graphics& g, Rect r, const String& label, bool hover, Colour) const override {
        g.setColour(hover ? raised.brighter(0.15f) : raised); g.fillRect(r);
        Rect in = r.reduced(6, 0);
        if (r.getWidth() >= 64) { caret(g, in.removeFromRight(7).withSizeKeepingCentre(7, 4), hover ? text : textDim); in.removeFromRight(4); }
        g.setColour(text);
        detail::drawFit(g, label, in, font(fit(r), Weight::Medium), Justification::centredLeft);
    }
    void paintTab(Graphics& g, Rect r, const String& label, bool selected, bool hover) const override {
        if (selected || hover) { g.setColour(selected ? raised : raised.withMultipliedAlpha(0.5f)); g.fillRect(r); }
        if (selected) { g.setColour(accent); g.fillRect(r.withHeight(2)); }
        g.setColour(selected || hover ? text : textDim);
        detail::drawFit(g, label, r.reduced(6, 0), font(fit(r), Weight::Medium), Justification::centred);
    }
    // A strip with its live level drawn along the bottom edge. Sources that go nowhere stay quiet.
    void paintChip(Graphics& g, Rect r, const String& label, bool selected, bool hover, float level01, int routes, Colour colour) const override {
        const bool used = routes > 0 || label == "ENV 1";                    // envelope 1 drives the amplitude without a route
        g.setColour(selected ? blend(raised, colour, 0.32f) : (hover ? raised.brighter(0.15f) : raised)); g.fillRect(r);
        g.setColour(used || selected ? colour : blend(colour, raised, 0.6f)); g.fillRect(r.withWidth(3));
        const Rect meter = r.withTrimmedLeft(3).removeFromBottom(2);
        if (level01 > 0.004f) { g.setColour(used || selected ? colour : blend(colour, raised, 0.45f)); g.fillRect(meter.withWidth(meter.getWidth() * juce::jmin(1.f, level01))); }
        Rect in = r.withTrimmedLeft(7).withTrimmedRight(4).withTrimmedBottom(1);
        if (routes > 0) {
            const String n(routes);
            const auto f = numberFont(10.f);
            g.setColour(selected ? text : colour);
            detail::drawFit(g, n, in.removeFromRight(detail::textWidth(f, n) + 1), f, Justification::centredRight);
            in.removeFromRight(2);
        }
        g.setColour(used || selected || hover ? text : textDim);
        detail::drawFit(g, label, in, font(juce::jlimit(10.f, 12.f, r.getHeight() * 0.58f), Weight::Medium), Justification::centredLeft);
    }

    static void caret(Graphics& g, Rect r, Colour c) {
        Path p; p.addTriangle(r.getX(), r.getY(), r.getRight(), r.getY(), r.getCentreX(), r.getBottom());
        g.setColour(c); g.fillPath(p);
    }

private:
    static float fit(Rect r) { return juce::jlimit(10.f, 13.f, r.getHeight() * 0.5f); }
    static Pt blendPt(Pt a, Pt b, float t) { return a + (b - a) * t; }
    static String pickFamily(std::initializer_list<const char*> wanted) {
        for (const auto* f : wanted) if (! juce::Font::findAllTypefaceStyles(f).isEmpty()) return f;
        return juce::Font::getDefaultSansSerifFontName();
    }
};

// ================================================================ cells: the kit's parameter widgets, drawn as entries of the sheet
constexpr float kLabelSize = 10.5f, kValueSize = 11.5f, kLine = 12.f;
constexpr float kOff = 0.7f;                                                 // strength of the text of a switched-off section

// Short, column-friendly form of a value.
String reading(int param, float norm) {
    const auto& d = paramDef(param);
    String s = detail::valueText(param, norm);
    if (d.choices != nullptr || d.curve == Curve::Bool || d.unit == Unit::Pan) return s.removeCharacters(d.unit == Unit::Pan ? " " : "");
    if (d.unit == Unit::Cents) s = s.upToFirstOccurrenceOf(".", false, false);
    if (d.unit == Unit::Semi || d.unit == Unit::Octave) s = s.upToFirstOccurrenceOf(" ", false, false);
    if (s.getFloatValue() == 0.f) s = s.trimCharactersAtStart("+-");          // zero has no sign
    return s.replace(" kHz", "k").replace(" deg", String::fromUTF8("\xc2\xb0")).removeCharacters(" ");
}

// Small (one row): square dial, label over value. Tall and big (two or three rows): label on top, a gauge across the whole cell
// and the value in the gauge's open bottom.
class Cell final : public ParamWidget {
public:
    Cell(Ctx& c, int p, Colour t, const String& l = {}) : ParamWidget(c, p, t), label(l) {}
    void paint(Graphics& g) override {
        const auto& t = ctx.theme;
        const auto s = state();
        auto r = getLocalBounds().toFloat();
        const bool touched = std::abs(param().getValue() - param().getDefaultValue()) > 1e-4f, hot = s.hover || s.dragging;
        const auto dial = [&](Rect a) { static_cast<const GridTheme&>(t).paintDial(g, a, s, touched); };
        const Colour ink = ! s.enabled ? t.textDim.withMultipliedAlpha(kOff) : (touched || hot || s.modulated ? t.text : t.textDim);
        const Colour name = s.enabled ? (hot ? t.text : t.textDim) : t.textDim.withMultipliedAlpha(kOff);
        const String title = label.isEmpty() ? String(paramDef(index).label) : label;
        const auto lf = t.font(kLabelSize, Weight::Medium);
        if (getHeight() < 40) {
            dial(r.removeFromLeft(r.getHeight()));
            r.removeFromLeft(4);
            g.setColour(name); detail::drawFit(g, title, r.removeFromTop(kLine), lf, Justification::centredLeft);
            g.setColour(ink); detail::drawFit(g, reading(index, param().getValue()), r, t.numberFont(kValueSize), Justification::centredLeft);
            return;
        }
        const bool big = getHeight() > 60;
        g.setColour(name); detail::drawFit(g, title, r.removeFromTop(kLine), big ? t.font(11.f, Weight::Bold) : lf, Justification::centred);
        r.removeFromTop(1);
        dial(r);
        g.setColour(ink);
        detail::drawFit(g, reading(index, param().getValue()), r.removeFromBottom(big ? 17.f : 13.f), t.numberFont(big ? 13.5f : kValueSize), Justification::centred);
    }
private:
    bool showsValue() const override { return true; }
    String label;
};

// Choice as a labelled entry.
class Pick final : public Choice {
public:
    // isHeading: the label is the name of the tile
    Pick(Ctx& c, int p, Colour t, const String& l = {}, bool isHeading = false) : Choice(c, p, t), label(l), heading(isHeading) {}
    void paint(Graphics& g) override {
        const auto& t = ctx.theme;
        const auto s = state();
        const bool touched = std::abs(param().getValue() - param().getDefaultValue()) > 1e-4f;
        auto r = getLocalBounds().toFloat();
        g.setColour(s.hover ? t.raised.brighter(0.15f) : t.raised.withMultipliedAlpha(s.enabled ? 1.f : 0.55f)); g.fillRect(r);
        const bool arrow = r.getWidth() >= 60.f;
        if (arrow) GridTheme::caret(g, r.withTrimmedRight(5).removeFromRight(6).withSizeKeepingCentre(6, 3.5f), s.enabled ? t.textDim : t.textDim.withMultipliedAlpha(0.5f));
        r = r.withTrimmedLeft(5).withTrimmedRight(arrow ? 4.f : 1.f);
        g.setColour(heading && s.enabled ? t.text : (s.enabled || heading ? t.textDim : t.textDim.withMultipliedAlpha(kOff)));
        detail::drawFit(g, label.isEmpty() ? String(paramDef(index).label) : label, r.removeFromTop(kLine), t.font(heading ? 11.5f : kLabelSize, heading ? Weight::Bold : Weight::Medium), Justification::centredLeft);
        g.setColour(! s.enabled ? t.textDim.withMultipliedAlpha(kOff) : (touched || s.hover ? t.text : t.textDim.interpolatedWith(t.text, 0.4f)));
        detail::drawFit(g, reading(index, param().getValue()), r.withTrimmedRight(arrow ? 8.f : 0.f).translated(0, -0.5f), t.font(11.5f, Weight::Medium), Justification::centredLeft);
        paintRouteDots(g, getLocalBounds().toFloat());
    }
private:
    String label; bool heading;
};

// Toggle as an entry: lamp, name, On/Off. As a heading it is the name of the tile with its power switch.
class Switch final : public Toggle {
public:
    Switch(Ctx& c, int p, Colour t, const String& l = {}, bool isHeading = false) : Toggle(c, p, t), label(l), heading(isHeading) {}
    void paint(Graphics& g) override {
        const auto& t = ctx.theme;
        const auto s = state();
        const bool on = s.value >= 0.5f;
        auto r = getLocalBounds().toFloat();
        const auto box = r.removeFromLeft(r.getHeight());
        if (heading) {
            t.paintToggle(g, box, {}, on, s.hover, tint);
            r.removeFromLeft(4);
            g.setColour(on ? t.text : t.textDim); detail::drawFit(g, label, r, t.font(13.f, Weight::Bold), Justification::centredLeft);
            return;
        }
        const bool half = r.getHeight() < 16;
        const auto lamp = box.reduced(half ? 0.5f : 6.f);
        g.setColour(on ? (s.enabled ? tint : blend(tint, t.panel, 0.7f)) : t.display); g.fillRect(lamp);
        g.setColour(s.hover ? t.textDim : t.line); if (! on || s.hover) g.drawRect(lamp, 1.f);
        r.removeFromLeft(4);
        if (half) {                                                          // one line: the lamp says whether it is on
            g.setColour(! s.enabled ? t.textDim.withMultipliedAlpha(kOff) : (s.hover ? t.text : t.textDim));
            detail::drawFit(g, label, r, t.font(kLabelSize, Weight::Medium), Justification::centredLeft);
            return;
        }
        g.setColour(s.enabled ? t.textDim : t.textDim.withMultipliedAlpha(kOff));
        detail::drawFit(g, label.isEmpty() ? String(paramDef(index).label) : label, r.removeFromTop(kLine), t.font(kLabelSize, Weight::Medium), Justification::centredLeft);
        const bool touched = on != (param().getDefaultValue() >= 0.5f);
        g.setColour(! s.enabled ? t.textDim.withMultipliedAlpha(kOff) : (touched || s.hover ? t.text : t.textDim));
        detail::drawFit(g, on ? "On" : "Off", r, t.numberFont(kValueSize), Justification::centredLeft);
        paintRouteDots(g, getLocalBounds().toFloat());
    }
private:
    String label; bool heading;
};

// ================================================================ small displays of its own
// One LFO in the index: chip (drag it, see its level and routes) over a live thumbnail of the shape.
class LfoThumb final : public juce::Component, private FrameClock::Listener, private juce::ChangeListener {
public:
    LfoThumb(Ctx& c, int i) : ctx(c), lfo(i), chip(c, SrcLfo1 + i) {
        addAndMakeVisible(chip);
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        ctx.clock.add(this); ctx.selection.addChangeListener(this); ctx.proc.structureChanged.addChangeListener(this);
        refresh();
    }
    ~LfoThumb() override { ctx.proc.structureChanged.removeChangeListener(this); ctx.selection.removeChangeListener(this); ctx.clock.remove(this); }
    void resized() override { chip.setBounds(0, 0, getWidth(), 18); trace(); }
    void paint(Graphics& g) override {
        const auto& t = ctx.theme;
        const auto a = area();
        const bool mine = ctx.selection.source() == SrcLfo1 + lfo;
        const Colour full = t.sourceColour(SrcLfo1 + lfo), c = used || mine ? full : blend(full, t.panel, 0.62f);
        g.setColour(t.display); g.fillRect(a);
        g.setColour(c.withMultipliedAlpha(0.22f)); g.fillPath(fill);
        g.setColour(c); g.strokePath(line, juce::PathStrokeType(1.3f));
        if (x >= 0) { g.setColour(used || mine ? t.text : t.textDim.withMultipliedAlpha(kOff)); g.fillRect(Rect(x - 0.5f, a.getY(), 1.f, a.getHeight())); }
        if (mine) { g.setColour(full); g.drawRect(a, 1.f); }
    }
    void mouseDown(const juce::MouseEvent&) override {}
    void mouseUp(const juce::MouseEvent& e) override { if (! e.mouseWasDraggedSinceMouseDown()) ctx.selection.setSource(SrcLfo1 + lfo); }
    void mouseDrag(const juce::MouseEvent& e) override { detail::dragSource(ctx, *this, SrcLfo1 + lfo, e); }
private:
    Rect area() const { return getLocalBounds().toFloat().withTrimmedTop(18); }
    void refresh() {
        used = ! ctx.proc.routesFrom(SrcLfo1 + lfo).empty();
        if (const auto& s = ctx.proc.lfoShape(lfo); ! (s == shape) || line.isEmpty()) { shape = s; trace(); }
        repaint();
    }
    void trace() {
        line.clear(); fill.clear();
        const auto a = area().reduced(1.f, 3.f);
        if (a.getWidth() < 4 || a.getHeight() < 4) return;
        const int n = (int) a.getWidth() * 2;
        for (int i = 0; i <= n; ++i) {
            const float u = (float) i / (float) n;
            const Pt p(a.getX() + u * a.getWidth(), a.getBottom() - shapeEval(shape, u) * a.getHeight());
            i == 0 ? line.startNewSubPath(p) : line.lineTo(p);
        }
        fill = line; fill.lineTo(a.getRight(), a.getBottom() + 3.f); fill.lineTo(a.getX(), a.getBottom() + 3.f); fill.closeSubPath();
    }
    void frame() override {
        const auto a = area().reduced(1.f, 0);
        const float now = a.getX() + juce::jlimit(0.f, 1.f, ctx.proc.synth().ui.lfoPhase[(size_t) lfo].load(std::memory_order_relaxed)) * a.getWidth();
        if (std::abs(now - x) < 0.5f) return;
        for (const float at : { x, now }) if (at >= 0) repaint(Rect(at - 2.f, a.getY(), 4.f, a.getHeight()).getSmallestIntegerContainer());
        x = now;
    }
    void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }
    Ctx& ctx; const int lfo; ModChip chip; LfoShape shape; Path line, fill; bool used = false; float x = -1;
};

// Mix amounts, drawn over the kit's FX list (it is a child of the list and lets the mouse through).
class MixLanes final : public juce::Component, private FrameClock::Listener {
public:
    MixLanes(Ctx& c, const FxOrderList& l) : ctx(c), list(l) { setInterceptsMouseClicks(false, false); ctx.clock.add(this); }
    ~MixLanes() override { ctx.clock.remove(this); }
    void paint(Graphics& g) override {
        const auto& t = ctx.theme;
        for (int i = 0; i < P::kNumFx; ++i) {
            const auto r = lane(i);
            const bool on = shown[(size_t) i] >= 0;
            g.setColour(t.line.withMultipliedAlpha(on ? 0.8f : 0.4f)); g.fillRect(r);
            if (on) { g.setColour(t.fx); g.fillRect(r.withWidth(r.getWidth() * shown[(size_t) i])); }
        }
    }
private:
    Rect lane(int i) const {
        const auto c = list.placeOf(i);
        return { c.getX() + 26.f, c.getBottom() - juce::jmin(6.f, c.getHeight() * 0.23f), c.getWidth() - 32.f, c.getHeight() < 24.f ? 1.5f : 2.f };
    }
    void frame() override {
        const auto& order = ctx.proc.fxOrder();
        for (int i = 0; i < P::kNumFx; ++i) {
            const int u = order[(size_t) i], mix = P::fx(u, P::FxMix);
            const float v = ctx.proc.param(P::fx(u, P::FxOn)).getValue() < 0.5f ? -1.f
                          : juce::jlimit(0.f, 1.f, ctx.proc.param(mix).getValue() + ctx.proc.synth().ui.modOffset[(size_t) mix].load(std::memory_order_relaxed));
            if (std::abs(v - shown[(size_t) i]) > 0.01f) { shown[(size_t) i] = v; repaint(lane(i).getSmallestIntegerContainer()); }
        }
    }
    Ctx& ctx; const FxOrderList& list; std::array<float, P::kNumFx> shown {};
};

// The note at the top of the sheet: what the preset is, in its author's words.
class PatchNote final : public juce::Component, public juce::SettableTooltipClient, private juce::ChangeListener {
public:
    explicit PatchNote(Ctx& c) : ctx(c) { ctx.proc.presets().addChangeListener(this); refresh(); }
    ~PatchNote() override { ctx.proc.presets().removeChangeListener(this); }
    void paint(Graphics& g) override {
        g.setColour(ctx.theme.textDim); g.setFont(ctx.theme.font(11.f, Weight::Regular));
        g.drawFittedText(note, getLocalBounds(), Justification::centredLeft, 2, 0.9f);
    }
private:
    void refresh() {
        const auto& pm = ctx.proc.presets();
        const int i = pm.current();
        const String all = juce::isPositiveAndBelow(i, (int) pm.all().size()) ? pm.all()[(size_t) i].description : String();
        note = all.containsChar('.') ? all.upToFirstOccurrenceOf(".", true, false) : all;
        setTooltip(all);
        repaint();
    }
    void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }
    Ctx& ctx; String note;
};

String shapeTitle(const String& n) {                                         // "sawup" -> "Saw up", "stairs4" -> "Stairs 4"
    String s = n.substring(0, 1).toUpperCase() + n.substring(1);
    const int digits = s.indexOfAnyOf("0123456789");
    if (digits > 0) return s.substring(0, digits) + " " + s.substring(digits);
    return s.startsWith("Saw") ? "Saw " + s.substring(3) : s;
}

// Heading of the LFO editor and its shape menu in one.
class ShapeMenu final : public detail::PushButton {
public:
    ShapeMenu(Ctx& c, Colour t) : PushButton(c, Kind::Choice, t), theme(c.theme) {}
    void show(const String& s, Colour c) { name = s; colour = c; repaint(); }
    void paint(Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        g.setColour(isMouseOver() ? theme.raised.brighter(0.15f) : theme.raised); g.fillRect(r);
        GridTheme::caret(g, r.withTrimmedRight(5).removeFromRight(6).withSizeKeepingCentre(6, 3.5f), theme.textDim);
        r = r.withTrimmedLeft(5).withTrimmedRight(4);
        g.setColour(theme.textDim); detail::drawFit(g, "SHAPE", r.removeFromTop(kLine), theme.font(kLabelSize, Weight::Medium), Justification::centredLeft);
        g.setColour(colour); detail::drawFit(g, name, r.translated(0, -0.5f), theme.font(11.5f, Weight::Bold), Justification::centredLeft);
    }
private:
    const Theme& theme; String name; Colour colour;
};

// ================================================================ widgets that follow a condition
// Dims widgets whose section (or whose voice count, warp mode ...) is off. A gate is open while its parameter is above its minimum.
class Gates {
public:
    void add(ParamWidget& w, int gateA, int gateB = -1) { items.push_back({ &w, gateA, gateB, -1 }); }
    void update(Ctx& c) {
        auto open = [&](int p) { return p < 0 || c.proc.param(p).getValue() > 1e-4f; };
        for (auto& i : items) if (const int on = open(i.a) && open(i.b); on != i.last) { i.last = on; i.w->setDimmed(on == 0); }
    }
private:
    struct Item { ParamWidget* w; int a, b, last; };
    std::vector<Item> items;
};

// ================================================================ one opened FX unit, four cells wide and six rows high
// Every unit has its own fixed drawing on the module; Mix is always bottom right.
class FxSheet final : public juce::Component, private FrameClock::Listener {
public:
    FxSheet(Ctx& c, int u) : ctx(c), unit(u) {
        using namespace P;
        const int S = 1, M = 2, L = 3;                        // rows
        switch (fxKind(unit)) {
            case FxHyper:   dial(HypRate, 0, 0, L); dial(HypDetune, 1, 0, L); dial(HypVoices, 2, 0, L); dial(HypDimSize, 0, 3, L, "DIM SIZE"); dial(HypDimMix, 1, 3, L, "DIM MIX"); break;
            case FxDist:    pick(DistMode, 0, 0); pick(DistFilt, 0, 1, "FILTER"); dial(DistDrive, 1, 0, L); dial(DistBias, 2, 0, L); dial(DistOut, 3, 0, L, "OUTPUT"); dial(DistKeep, 0, 2, S);
                            dial(DistFreq, 0, 3, L, "", DistFilt); dial(DistMorph, 1, 3, L, "", DistFilt); dial(DistQ, 2, 3, L, "", DistFilt); break;
            case FxFlanger: flip(FlaSync, 0, 0); rate(FlaRate, FlaDiv, FlaSync, 1, 0); dial(FlaDepth, 2, 0, L); dial(FlaStereo, 3, 0, L); dial(FlaDelay, 0, 3, L); dial(FlaFeedback, 1, 3, L, "FEEDBACK"); break;
            case FxPhaser:  flip(PhaSync, 0, 0); pick(PhaStages, 0, 1); rate(PhaRate, PhaDiv, PhaSync, 1, 0); dial(PhaDepth, 2, 0, L); dial(PhaStereo, 3, 0, L); dial(PhaFreq, 0, 3, L); dial(PhaFeedback, 1, 3, L, "FEEDBACK"); break;
            case FxChorus:  flip(ChoSync, 0, 0); rate(ChoRate, ChoDiv, ChoSync, 1, 0); dial(ChoDepth, 2, 0, L); dial(ChoFeedback, 3, 0, L, "FEEDBACK"); dial(ChoDelay1, 0, 3, L); dial(ChoDelay2, 1, 3, L); dial(ChoTone, 2, 3, L); break;
            case FxDelay:   pick(DelMode, 0, 0); flip(DelSync, 0, 1); dial(DelDuck, 0, 2, S); rate(DelTimeL, DelDivL, DelSync, 1, 0, "LEFT"); rate(DelTimeR, DelDivR, DelSync, 2, 0, "RIGHT"); dial(DelFeedback, 3, 0, L, "FEEDBACK");
                            dial(DelLowCut, 0, 3, L, "LOW CUT"); dial(DelHighCut, 1, 3, L, "HIGH CUT"); dial(DelWidth, 2, 3, L); break;
            case FxComp:    dial(CompThresh, 0, 0, L, "THRESHOLD"); dial(CompRatio, 1, 0, L); dial(CompAttack, 2, 0, L, "ATTACK"); dial(CompRelease, 3, 0, L, "RELEASE"); dial(CompGain, 0, 3, L); flip(CompMulti, 1, 3);
                            dial(CompHigh, 2, 3, S, "", CompMulti); dial(CompMid, 2, 4, S, "", CompMulti); dial(CompLow, 2, 5, S, "", CompMulti); break;
            case FxReverb:  pick(RevType, 0, 0); dial(RevModRate, 0, 1, S); dial(RevModDepth, 0, 2, S, "DEPTH"); dial(RevSize, 1, 0, L); dial(RevDecay, 2, 0, L); dial(RevPredelay, 3, 0, L, "PREDELAY");
                            dial(RevLowCut, 0, 3, L, "LOW CUT"); dial(RevDamp, 1, 3, L); dial(RevWidth, 2, 3, L); break;
            case FxEq:      view(std::make_unique<EqView>(ctx));
                            pick(EqLowType, 0, 3); dial(EqLowFreq, 1, 3, S, "LOW FREQ"); lowGain = dial(EqLowGain, 2, 3, S); dial(EqLowQ, 3, 3, S);
                            dial(EqMidFreq, 1, 4, S, "MID FREQ"); dial(EqMidGain, 2, 4, S); dial(EqMidQ, 3, 4, S);
                            pick(EqHighType, 0, 5); dial(EqHighFreq, 1, 5, S, "HIGH FREQ"); highGain = dial(EqHighGain, 2, 5, S); dial(EqHighQ, 3, 5, S); dial(EqMix, 0, 4, S); break;
            case FxFilter:  view(std::make_unique<FilterView>(ctx, FilterView::whichFx(unit), ctx.theme.fx));
                            dial(FfCutoff, 1, 3, L); pick(FfType, 0, 3); dial(FfDrive, 0, 4, S); dial(FfVar, 0, 5, S); dial(FfRes, 2, 3, L); break;
            case FxCrush:   dial(CruBits, 0, 0, L); dial(CruRate, 1, 0, L); dial(CruJitter, 2, 0, L); dial(CruTone, 3, 0, L); break;
            case FxTrem:    pick(TreMode, 0, 0); flip(TreSync, 0, 1); rate(TreRate, TreDiv, TreSync, 1, 0); dial(TreDepth, 2, 0, L); dial(TreShape, 3, 0, L); dial(TreStereo, 0, 3, L); break;
            case FxShift:   pick(ShiMode, 0, 0); dial(ShiFreq, 1, 0, L); dial(ShiFeedback, 2, 0, L, "FEEDBACK"); dial(ShiStereo, 3, 0, L); break;
            case FxUtil:    dial(UtiWidth, 0, 0, L); dial(UtiBassMono, 1, 0, L); dial(UtiPan, 2, 0, L); dial(UtiGain, 3, 0, L); break;
            case FxDisp:    dial(DisFreq, 0, 0, L, "FREQUENCY"); dial(DisAmount, 1, 0, L); dial(DisPinch, 2, 0, L); break;
            case FxMouth:   pick(MouClock, 0, 0, "MOVE BY"); pick(MouDiv, 1, 0, "STEP"); pick(MouRestart, 2, 0, "AGAIN"); dial(MouCount, 3, 0, S); put(std::make_unique<MouthShapes>(ctx, ctx.theme.fx), at(0, 1, 2).getUnion(at(3, 1, 2)));
                            dial(MouPos, 0, 3, S, "PLACE"); dial(MouGlide, 1, 3, S); dial(MouSize, 2, 3, S); dial(MouSharp, 3, 3, S); dial(MouDrive, 0, 4, M); dial(MouBody, 1, 4, M); dial(MouOut, 2, 4, M); dial(FxMix, 3, 4, M); break;
            case FxGrind:   pick(GriType1, 0, 0); pick(GriType2, 0, 1); pick(GriType3, 0, 2); dial(GriDrive1, 1, 0, S); dial(GriDrive2, 1, 1, S); dial(GriDrive3, 1, 2, S); pick(GriFilt, 2, 0, "FILTER"); dial(GriRes, 3, 0, S); dial(GriFreq, 2, 1, M); dial(GriSpread, 3, 1, M);
                            dial(GriUp, 0, 3, L); dial(GriDown, 1, 3, L); dial(GriTime, 2, 3, S); dial(GriTilt, 2, 4, S); dial(GriKeep, 2, 5, S); dial(GriOut, 3, 3, S); dial(FxMix, 3, 4, M); break;
            default: break;
        }
        if (unit != FxEq && unit != FxMouth && unit != FxGrind) dial(FxMix, 3, 3, L);
        frame();
        ctx.clock.add(this);
    }
    ~FxSheet() override { ctx.clock.remove(this); }
private:
    static Recti at(int col, int row, int rows) { return cells(0, 8 + col, row, 1, rows).translated(-cellX(8), 0); }
    template <class W> W& put(std::unique_ptr<W> w, Recti r) {
        auto& ref = *w;
        ref.setBounds(r); addAndMakeVisible(ref); owned.push_back(std::move(w));
        return ref;
    }
    Cell* dial(int p, int col, int row, int size, const char* label = "", int gate = -1) {
        auto& c = put(std::make_unique<Cell>(ctx, P::fx(unit, p), ctx.theme.fx, label), at(col, row, size));
        gates.add(c, P::fx(unit, P::FxOn), gate < 0 ? -1 : P::fx(unit, gate));
        return &c;
    }
    void pick(int p, int col, int row, const char* label = "") { gates.add(put(std::make_unique<Pick>(ctx, P::fx(unit, p), ctx.theme.fx, label), at(col, row, 1)), P::fx(unit, P::FxOn)); }
    void flip(int p, int col, int row) { gates.add(put(std::make_unique<Switch>(ctx, P::fx(unit, p), ctx.theme.fx), at(col, row, 1)), P::fx(unit, P::FxOn)); }
    void rate(int hz, int div, int sync, int col, int row, const char* label = "") { pairs.push_back({ dial(hz, col, row, 3, label), dial(div, col, row, 3, label), P::fx(unit, sync) }); }
    void view(std::unique_ptr<juce::Component> v) { put(std::move(v), at(0, 0, 3).getUnion(at(3, 0, 3))); }

    void frame() override {
        gates.update(ctx);
        for (auto& p : pairs) { const bool s = ctx.proc.param(p.sync).getValue() >= 0.5f; p.hz->setVisible(! s); p.div->setVisible(s); }
        const bool on = ctx.proc.param(P::fx(unit, P::FxOn)).getValue() >= 0.5f;
        if (lowGain != nullptr) lowGain->setDimmed(! on || ctx.proc.param(P::fx(P::FxEq, P::EqLowType)).plain() > 1.5f);         // a cut has no gain
        if (highGain != nullptr) highGain->setDimmed(! on || ctx.proc.param(P::fx(P::FxEq, P::EqHighType)).plain() > 1.5f);
    }
    struct Pair { Cell *hz, *div; int sync; };
    Ctx& ctx; const int unit;
    std::vector<std::unique_ptr<juce::Component>> owned;
    std::vector<Pair> pairs; Gates gates;
    Cell *lowGain = nullptr, *highGain = nullptr;
};

// ================================================================ the sheet
class GridLayout final : public Layout, private FrameClock::Listener, private juce::ChangeListener {
public:
    explicit GridLayout(Ctx& c) : Layout(c) {
        header();
        for (int i = 0; i < kNumOsc; ++i) oscillator(i);
        subAndNoise(); macros(); mainFilter(); envelopes(); lfos(); effects(); arpeggiator(); output(); matrix(); stepPatterns();
        ctx.selection.addChangeListener(this);
        ctx.proc.structureChanged.addChangeListener(this);
        ctx.proc.presets().addChangeListener(this);
        ctx.clock.add(this);
        presetChanged(); selectionChanged(); routesChanged(); frame();
    }
    ~GridLayout() override {
        ctx.clock.remove(this);
        ctx.proc.presets().removeChangeListener(this);
        ctx.proc.structureChanged.removeChangeListener(this);
        ctx.selection.removeChangeListener(this);
    }

    // Everything is on one screen; the extra entries open each FX unit in its tile.
    juce::StringArray pages() const override {
        juce::StringArray s { "Main" };
        for (int u = 0; u < P::kNumFx; ++u) s.add("FX " + String(fxKey(u)));
        s.add("Strike");
        return s;
    }
    void showPage(int p) override { if (p > 0 && p <= P::kNumFx) ctx.selection.setFxUnit(p - 1); if (p > 0) showStrike(p > P::kNumFx); }

    void paint(Graphics& g) override {
        const auto& t = ctx.theme;
        g.fillAll(t.bg);
        for (const auto& tile : tiles) {
            if (! g.clipRegionIntersects(tile.area)) continue;
            g.setColour(t.panel); g.fillRect(tile.area);
            g.setColour(blend(tile.tint, t.panel, tile.on ? 0.15f : 0.7f)); g.fillRect(tile.area.withHeight(2));
        }
        g.setColour(t.line.withMultipliedAlpha(0.7f));
        for (const auto& r : rules) g.fillRect(r);
        for (const auto& w : words) {
            if (! g.clipRegionIntersects(w.area)) continue;
            const bool on = w.gate < 0 || ctx.proc.param(w.gate).getValue() >= 0.5f;
            g.setColour(on ? w.colour : blend(w.colour, t.panel, 0.55f));
            const Graphics::ScopedSaveState s(g);
            Rect r = w.area.toFloat();
            if (w.upright) {
                g.addTransform(juce::AffineTransform::rotation(-kPi * 0.5f, r.getCentreX(), r.getCentreY()));
                r = Rect(r.getHeight(), r.getWidth()).withCentre(r.getCentre());
            }
            detail::drawFit(g, w.text, r, w.font, w.place);
        }
    }

private:
    struct Tile { Recti area; Colour tint; int gate = -1, gate2 = -1; bool on = true; };
    struct Word { String text; Recti area; juce::Font font; Colour colour; Justification place; int gate = -1; bool upright = false; };

    // ---- building blocks ----
    template <class W, class... A> W& add(Recti r, A&&... args) {
        auto w = std::make_unique<W>(ctx, std::forward<A>(args)...);
        auto& ref = *w;
        addAndMakeVisible(ref); ref.setBounds(r); owned.push_back(std::move(w));
        return ref;
    }
    void tile(int top, int firstTile, int numTiles, int rows, Colour tint, int gate = -1, int gate2 = -1) {
        tiles.push_back({ { kMargin + firstTile * (kTile + kGutter), top - kPad, numTiles * (kTile + kGutter) - kGutter, tileH(rows) }, tint, gate, gate2 });
    }
    void rule(int top, int tileIndex, int rows) { rules.push_back({ cellX(tileIndex * 3) - 7, top + 3, 1, rows * kRow - kGap - 3 }); }
    Cell& dial(Recti r, int p, Colour c, int gate = -1, int gate2 = -1, const String& label = {}) { auto& w = add<Cell>(r, p, c, label); gates.add(w, gate, gate2); return w; }
    Pick& pick(Recti r, int p, Colour c, int gate = -1, int gate2 = -1, const String& label = {}) { auto& w = add<Pick>(r, p, c, label); gates.add(w, gate, gate2); return w; }
    Switch& flip(Recti r, int p, Colour c, int gate = -1, const String& label = {}) { auto& w = add<Switch>(r, p, c, label); gates.add(w, gate); return w; }

    // Narrow strip at the left of a sound row: name above, power switch below.
    void strip(int top, int col, const String& name, Colour c, int onParam, int gate, bool upright) {
        const int x = cellX(col);
        words.push_back({ name, { x, top + 2, 24, 48 }, upright ? ctx.theme.font(11.5f, Weight::Bold) : ctx.theme.font(34.f, Weight::Bold), c, upright ? Justification::centredRight : Justification::centred, gate, upright });
        add<Toggle>({ x, top + 2 * kRow, 24, 24 }, onParam, c);
    }
    static Recti graph(int top, int col) { return { cellX(col) + 28, top, kTile - 2 * kPad - 28, 3 * kRow - kGap }; }

    // ---- tiles ----
    void header() {
        words.push_back({ "ICHOR", cells(kHeaderTop, 0, 0, 2), ctx.theme.font(27.f, Weight::Bold).withExtraKerningFactor(0.14f), ctx.theme.text, Justification::centredLeft });
        add<PresetBar>(cells(kHeaderTop, 2, 0, 4));
        add<PatchNote>(cells(kHeaderTop - 3, 6, 0, 6).withHeight(30));
        add<MeterView>(cells(kHeaderTop, 12, 0, 3).reduced(0, 3), false);
        add<LayoutSwitcher>(cells(kHeaderTop, 16, 0, 2));
    }

    void oscillator(int i) {
        using namespace P;
        const int top = kBandTop[i], on = osc(i, OscOn), fon = osc(i, OscFiltOn);
        const Colour c = ctx.theme.osc[(size_t) i], f = ctx.theme.filter;
        const String letter = String::charToString((juce::juce_wchar) ('A' + i));
        auto o = [i](int p) { return osc(i, p); };
        auto at = [=](int col, int row, int cols = 1, int rows = 1) { return cells(top, col, row, cols, rows); };

        tile(top, 0, 4, 3, c, on);
        strip(top, 0, letter, c, on, on, false);
        add<WavetableView>(graph(top, 0), i, WavetableView::Style::Stack3D);
        dial(at(3, 0, 1, 3), o(OscPos), c, on, -1, "POSITION");
        dial(at(4, 0, 1, 3), o(OscLevel), c, on);
        dial(at(5, 0), o(OscPan), c, on);
        flip(at(5, 1).removeFromTop(11).withTrimmedLeft(6), o(OscKeytrack), c, on, "KEYTRACK");
        flip(at(5, 1).removeFromBottom(11).withTrimmedLeft(6), anew(i), c, on, "RESTART");
        pick(at(5, 2), o(OscRoute), c, on);
        gates.add(add<Choice>(at(6, 0, 2), o(OscTable), c, true), on); dial(at(8, 0), o(OscPitch), c, on);
        pick(at(6, 1, 2), o(OscWarp1), c, on); dial(at(8, 1), o(OscWarp1Amt), c, on, o(OscWarp1));
        pick(at(6, 2, 2), o(OscWarp2), c, on); dial(at(8, 2), o(OscWarp2Amt), c, on, o(OscWarp2));
        dial(at(9, 0), o(OscOctave), c, on, -1, "OCTAVE"); dial(at(10, 0), o(OscSemi), c, on, -1, "SEMI"); dial(at(11, 0), o(OscFine), c, on, -1, "FINE");
        dial(at(9, 1), o(OscUnison), c, on); dial(at(10, 1), o(OscDetune), c, on, o(OscUnison)); dial(at(11, 1), o(OscBlend), c, on, o(OscUnison));
        dial(at(9, 2), o(OscWidth), c, on, o(OscUnison)); dial(at(10, 2), o(OscPhase), c, on); dial(at(11, 2), o(OscPhaseRand), c, on, -1, "RANDOM");
        for (const int r : { 1, 2, 3 }) rule(top, r, 3);

        tile(top, 4, 2, 3, f, fon, on);
        strip(top, 12, "FILTER " + letter, f, fon, fon, true);
        add<FilterView>(graph(top, 12), i, f);
        dial(at(15, 0, 1, 3), o(OscCutoff), f, on, fon);
        pick(at(16, 0), o(OscFiltType), f, on, fon); dial(at(17, 0), o(OscRes), f, on, fon);
        dial(at(16, 1), o(OscDrive), f, on, fon); dial(at(17, 1), o(OscVar), f, on, fon);
        dial(at(16, 2), o(OscFiltMix), f, on, fon); dial(at(17, 2), o(OscFiltKey), f, on, fon, "KEYTRACK");
        rule(top, 5, 3);
    }

    void subAndNoise() {
        using namespace P;
        const int top = kBandTop[3];
        const Colour c = ctx.theme.sub;
        auto at = [=](int col, int row, int cols = 1, int rows = 1) { return cells(top, col, row, cols, rows); };
        // power, then a pick that carries the name of the tile
        auto heading = [&](int col, const String& name, int on, int type) {
            const auto r = at(col, 0);
            add<Toggle>(r.withWidth(24), on, c);
            gates.add(add<Pick>(r.withTrimmedLeft(26), type, c, name, true), on);
        };
        tile(top, 0, 1, 3, c, sub(SubOn));
        heading(0, "SUB", sub(SubOn), sub(SubShape));
        dial(at(0, 1), sub(SubPan), c, sub(SubOn)); pick(at(0, 2), sub(SubRoute), c, sub(SubOn));
        dial(at(1, 0, 1, 3), sub(SubLevel), c, sub(SubOn));
        dial(at(2, 0), sub(SubOctave), c, sub(SubOn), -1, "OCTAVE"); dial(at(2, 1), sub(SubSemi), c, sub(SubOn), -1, "SEMI"); flip(at(2, 2), anew(kNumOsc), c, sub(SubOn));

        tile(top, 1, 1, 3, c, noise(NoiOn));
        heading(3, "NOISE", noise(NoiOn), noise(NoiType));
        dial(at(3, 1), noise(NoiPan), c, noise(NoiOn)); pick(at(3, 2), noise(NoiRoute), c, noise(NoiOn));
        dial(at(4, 0, 1, 3), noise(NoiLevel), c, noise(NoiOn));
        dial(at(5, 0), noise(NoiTone), c, noise(NoiOn)); dial(at(5, 1), noise(NoiWidth), c, noise(NoiOn)); dial(at(5, 2), noise(NoiKeytrack), c, noise(NoiOn), -1, "KEYTRACK");
    }

    void macros() {
        const int top = kBandTop[3];
        tile(top, 2, 2, 3, ctx.theme.macro);
        for (int i = 0; i < kNumMacro; ++i) {                                // four to a row, a cell and a half each
            const int col = i % 4;
            auto& m = add<MacroKnob>({ cellX(6 + col / 2 * 3) + col % 2 * 114, top + i / 4 * 39, 112, 37 }, i);
            for (auto* child : m.getChildren()) if (auto* l = dynamic_cast<juce::Label*>(child)) macroNames[(size_t) i] = l;
        }
        rule(top, 3, 3);
    }

    void mainFilter() {
        using namespace P;
        const int top = kBandTop[3], on = filt(FltOn);
        const Colour f = ctx.theme.filter;
        auto at = [=](int col, int row, int cols = 1, int rows = 1) { return cells(top, col, row, cols, rows); };
        tile(top, 4, 2, 3, f, on);
        strip(top, 12, "MAIN", f, on, on, true);
        add<FilterView>(graph(top, 12), FilterView::Main, f);
        dial(at(15, 0, 1, 3), filt(FltCutoff), f, on);
        pick(at(16, 0), filt(FltType), f, on); dial(at(17, 0), filt(FltRes), f, on);
        dial(at(16, 1), filt(FltDrive), f, on); dial(at(17, 1), filt(FltVar), f, on);
        dial(at(16, 2), filt(FltMix), f, on); dial(at(17, 2), filt(FltKey), f, on, -1, "KEYTRACK");
        rule(top, 5, 3);
    }

    void envelopes() {
        using namespace P;
        for (int i = 0; i < kNumEnv; ++i) {
            const Colour c = ctx.theme.sourceColour(SrcEnv1 + i);
            tile(kEnvTop, i, 1, 6, ctx.theme.env);
            const auto wide = cells(kEnvTop, i * 3, 0, 3);
            add<ModChip>(cells(kEnvTop, i * 3, 0).withHeight(20), (int) SrcEnv1 + i);
            envWord[(size_t) i] = words.size();
            words.push_back({ {}, cells(kEnvTop, i * 3 + 1, 0, 2).withHeight(20).withTrimmedLeft(4), ctx.theme.font(11.f, Weight::Medium), ctx.theme.textDim, Justification::centredLeft });
            envViews[(size_t) i] = &add<EnvView>(wide.withTop(kEnvTop + 22).withHeight(80), i);
            int k = 0;
            for (const auto& [p, name] : { std::pair(EnvDelay, "DELAY"), std::pair(EnvAttack, "ATTACK"), std::pair(EnvHold, "HOLD"), std::pair(EnvDecay, "DECAY"), std::pair(EnvSustain, "SUSTAIN"), std::pair(EnvRelease, "RELEASE") }) {
                envCells[(size_t) i][(size_t) k] = &add<Cell>(cells(kEnvTop, i * 3 + k % 3, 4 + k / 3), env(i, p), c, name);
                ++k;
            }
        }
    }

    void lfos() {
        using namespace P;
        const int top = kMidTop;
        auto at = [=](int col, int row, int cols = 1, int rows = 1) { return cells(top, col, row, cols, rows); };
        const Colour c = ctx.theme.lfo;
        tile(top, 0, 2, 7, c);
        for (int i = 0; i < kNumLfo; ++i) add<LfoThumb>({ cellX(i / 4), top + i % 4 * 46, kCellW, 42 }, i);
        shape = &add<ShapeMenu>(at(2, 0), c);
        shape->setTooltip("Shape presets. Right-click the graph for grid, copy, flip and random.");
        shape->onClick = [this] {
            juce::PopupMenu m;
            for (const auto& n : LfoShape::names()) m.addItem(shapeTitle(n), [safe = juce::Component::SafePointer<GridLayout>(this), n] { if (safe) safe->ctx.proc.setLfoShape(safe->lfoShown, LfoShape::named(n)); });
            detail::showMenu(m, *shape);
        };
        lfoCells = { &add<Cell>(at(3, 0), lfo(0, LfoRate), c), &add<Cell>(at(3, 0), lfo(0, LfoDiv), c), &add<Switch>(at(4, 0), lfo(0, LfoSync), c), &add<Pick>(at(5, 0), lfo(0, LfoModeP), c),
                     &add<Cell>(at(2, 6), lfo(0, LfoPhase), c), &add<Cell>(at(3, 6), lfo(0, LfoDelay), c), &add<Cell>(at(4, 6), lfo(0, LfoRise), c), &add<Cell>(at(5, 6), lfo(0, LfoSmooth), c) };
        lfoView = &add<LfoView>(at(2, 1, 4, 5), 0);
    }

    void effects() {
        const int top = kMidTop;
        tile(top, 2, 2, 7, ctx.theme.fx);
        auto& list = add<FxOrderList>(Recti(cellX(6) - 1, top - 1, 2 * kCellW + kGap + 2, 7 * kRow), true);
        auto lanes = std::make_unique<MixLanes>(ctx, list);
        lanes->setBounds(list.getLocalBounds());
        list.addAndMakeVisible(*lanes);
        owned.push_back(std::move(lanes));
    }

    void arpeggiator() {
        using namespace P;
        const int top = kLowTop, on = arp(ArpOn), pat = arp(ArpPattern);
        const Colour c = ctx.theme.accent;
        auto at = [=](int col, int row, int cols = 1, int rows = 1) { return cells(top, col, row, cols, rows); };
        tile(top, 0, 2, 5, c, on);
        add<Switch>(at(0, 0), on, c, "ARP", true);
        pick(at(1, 0), arp(ArpModeP), c, on); dial(at(2, 0), arp(ArpDiv), c, on); dial(at(3, 0), arp(ArpGate), c, on); dial(at(4, 0), arp(ArpOctaves), c, on, -1, "OCTAVES"); dial(at(5, 0), arp(ArpSwing), c, on);
        add<ArpView>(at(0, 1, 6, 3));
        flip(at(0, 4), pat, c, on); dial(at(1, 4), arp(ArpLength), c, on, pat); dial(at(2, 4), arp(ArpVelAmt), c, on, pat, "VELOCITY");
        dial(at(3, 4), arp(ArpChance), c, on); dial(at(4, 4), arp(ArpTranspose), c, on, -1, "TRANSPOSE"); flip(at(5, 4), arp(ArpLatch), c, on);
    }

    void output() {
        using namespace P;
        const int top = kLowTop;
        const Colour c = ctx.theme.accent;
        auto at = [=](int col, int row, int cols = 1, int rows = 1) { return cells(top, col, row, cols, rows); };
        tile(top, 2, 2, 5, c);
        add<ScopeView>(at(6, 0, 2, 3), ScopeView::Mode::Wave, c);
        dial(at(8, 0, 1, 2), glo(GloVolume), c); flip(at(8, 2), gloMore(GmVary), c, -1, "VARY");
        pick(at(9, 0), glo(GloVoiceMode), c); dial(at(10, 0), glo(GloPolyphony), c, -1, -1, "VOICES"); flip(at(11, 0), glo(GloLimiter), c, -1, "LIMITER");
        pick(at(9, 1), glo(GloGlideMode), c, -1, -1, "GLIDE MODE"); dial(at(10, 1), glo(GloGlide), c); dial(at(11, 1), glo(GloVelSens), c, -1, -1, "VEL SENS");
        dial(at(9, 2), glo(GloTune), c); dial(at(10, 2), glo(GloTranspose), c, -1, -1, "TRANSPOSE"); dial(at(11, 2), glo(GloPitch), c);
        rule(top, 3, 3);
        // bend ranges sit beside the wheel they belong to
        dial(at(6, 3), glo(GloBendUp), c, -1, -1, "BEND UP"); dial(at(6, 4), glo(GloBendDown), c, -1, -1, "BEND DOWN");
        add<KeyboardStrip>(at(7, 3, 5, 2), true);
    }

    void matrix() {
        const int top = kEnvTop, height = kLowTop - kGutter - 2 * kPad - top;
        tiles.push_back({ { kMargin + 4 * (kTile + kGutter), top - kPad, 2 * kTile + kGutter, height + 2 * kPad }, blend(ctx.theme.env, ctx.theme.lfo, 0.5f) });
        const Recti row = cells(top, 12, 0, 6);
        for (int i = 0; i < 8; ++i) {                                        // sources without a tile of their own
            const int x0 = row.getX() + i * (row.getWidth() + kGap) / 8, x1 = row.getX() + (i + 1) * (row.getWidth() + kGap) / 8 - kGap;
            add<ModChip>({ x0, top, x1 - x0, 20 }, (int) SrcVelocity + i);
        }
        add<MatrixView>(row.withTop(top + 22).withHeight(height - 22 + 2));
    }

    // The pattern that was picked last, under the matrix it feeds; or, in the same tile, what is struck.
    void stepPatterns() {
        using namespace P;
        const int top = kLowTop; const Colour c = ctx.theme.sourceColour(SrcStep1), s = ctx.theme.accent;
        auto at = [=](int col, int row, int cols = 1, int rows = 1) { return cells(top, col, row, cols, rows); };
        auto button = [&](const char* text, const char* tip, bool strikes) {
            auto& b = add<detail::PushButton>(at(17, 0), detail::PushButton::Kind::Button, s); b.set(text); b.setTooltip(tip); b.onClick = [this, strikes] { showStrike(strikes); }; return &b;
        };
        lowTile = tiles.size(); tile(top, 4, 2, 5, c);
        const auto chips = at(12, 0, 3);
        for (int i = 0; i < kNumStepLanes; ++i) { const int x0 = chips.getX() + i * (chips.getWidth() + kGap) / 4, x1 = chips.getX() + (i + 1) * (chips.getWidth() + kGap) / 4 - kGap; stepSide.push_back(&add<ModChip>({ x0, top, x1 - x0, 20 }, (int) SrcStep1 + i)); }
        stepView = &add<StepView>(at(12, 1, 6, 3), 0);
        stepCells = { &add<Cell>(at(15, 0), step(0, StLength), c, "STEPS"), &add<Cell>(at(16, 0), step(0, StGlide), c, "GLIDE"), &add<Pick>(at(12, 4, 2), step(0, StClock), c, "MOVE BY"), &add<Pick>(at(14, 4, 2), step(0, StDiv), c, "TIME"), &add<Pick>(at(16, 4, 2), step(0, StRestart), c, "AGAIN") };
        stepSide.push_back(stepView); for (auto* k : stepCells) stepSide.push_back(k);
        stepSide.push_back(button("STRIKE", "Something that is hit once and rings by itself: string, tine, reed or pluck", true));

        strikeSide = { &add<Switch>(at(12, 0, 2), strike(StrOn), s, "STRIKE", true), button("STEPS", "The four step patterns", false), &add<StrikeView>(at(14, 1, 4, 2), s) };
        auto& type = add<Pick>(at(14, 0, 2), strike(StrType), s); auto& route = add<Pick>(at(16, 0), strike(StrRoute), s); strikeCells = { &type, &route };
        for (int i = 0; i < StrikePanel::kKnobs; ++i) {                      // three to the left of the picture, twelve below it and beside
            const auto r = i < 2 ? at(12 + i, 1) : (i < 4 ? at(10 + i, 2) : (i < 10 ? at(8 + i, 3) : at(2 + i, 4)));
            strikeCells.push_back(&add<Cell>(r, StrikePanel::param(i), s));
        }
        for (auto* k : strikeCells) strikeSide.push_back(k);
    }
    void showStrike(bool on) {
        strikeShown = on; for (auto* k : stepSide) k->setVisible(! on); for (auto* k : strikeSide) k->setVisible(on);
        auto& t = tiles[lowTile]; t.tint = on ? ctx.theme.accent : ctx.theme.sourceColour(SrcStep1 + stepShown); t.gate = on ? P::strike(P::StrOn) : -1; t.on = ! on || ctx.proc.param(t.gate).getValue() >= 0.5f; repaint(t.area);
    }

    // ---- keeping up ----
    void frame() override {
        gates.update(ctx);
        if (strikeShown) for (auto* k : strikeCells) k->setDimmed(! StrikePanel::used(ctx, k->paramIndex()));
        stepCells[4]->setDimmed(juce::roundToInt(ctx.proc.param(P::step(stepShown, P::StClock)).plain()) != ScHits);
        for (auto& t : tiles) {
            auto open = [&](int p) { return p < 0 || ctx.proc.param(p).getValue() >= 0.5f; };
            if (const bool on = open(t.gate) && open(t.gate2); on != t.on) { t.on = on; repaint(t.area); }
        }
        const bool synced = ctx.proc.param(P::lfo(lfoShown, P::LfoSync)).getValue() >= 0.5f;
        lfoCells[0]->setVisible(! synced); lfoCells[1]->setVisible(synced);
    }
    void selectionChanged() {
        if (const int s = ctx.selection.source(); s >= SrcLfo1 && s <= SrcLfo8) lfoShown = s - SrcLfo1;
        else if (s >= SrcStep1 && s <= SrcStep4 && s != sourceSeen && strikeShown) showStrike(false);
        sourceSeen = ctx.selection.source();
        if (const int s = sourceSeen; s >= SrcStep1 && s <= SrcStep4 && s - SrcStep1 != stepShown) {
            stepShown = s - SrcStep1; stepView->setLane(stepShown);
            static constexpr int own[5] { P::StLength, P::StGlide, P::StClock, P::StDiv, P::StRestart };
            for (size_t i = 0; i < 5; ++i) { stepCells[i]->setParam(P::step(stepShown, own[i])); stepCells[i]->setTint(ctx.theme.sourceColour(s)); }
        }
        const Colour c = ctx.theme.sourceColour(SrcLfo1 + lfoShown);
        static constexpr int params[8] { P::LfoRate, P::LfoDiv, P::LfoSync, P::LfoModeP, P::LfoPhase, P::LfoDelay, P::LfoRise, P::LfoSmooth };
        for (size_t i = 0; i < 8; ++i) { lfoCells[i]->setParam(P::lfo(lfoShown, params[i])); lfoCells[i]->setTint(c); }
        lfoView->setLfo(lfoShown);
        shape->show("LFO " + String(lfoShown + 1), c);
        if (const int u = ctx.selection.fxUnit(); u != fxShown) {
            fxShown = u;
            sheet.reset(); power.reset();
            power = std::make_unique<Switch>(ctx, P::fx(u, P::FxOn), ctx.theme.fx, String(fxName(u)).toUpperCase(), true);
            power->setBounds(cells(kMidTop, 8, 0, 4)); addAndMakeVisible(*power);
            sheet = std::make_unique<FxSheet>(ctx, u);
            sheet->setBounds(cells(kMidTop, 8, 1, 4, 6)); addAndMakeVisible(*sheet);
        }
        frame();
    }
    // Envelopes 2 to 4 only matter once they are routed somewhere.
    void routesChanged() {
        for (int i = 0; i < kNumEnv; ++i) {
            const auto routes = ctx.proc.routesFrom(SrcEnv1 + i);
            const bool used = i == 0 || ! routes.empty();
            String goes = i == 0 ? "Amplitude" : (used ? detail::paramTitle(ctx.proc.route(routes.front()).dest) : String("Not routed"));      // what it drives
            if (const int more = (int) routes.size() - (i == 0 ? 0 : 1); more > 0) goes << "  +" << more;
            if (i > 0 && used && ctx.proc.route(routes.front()).source != SrcEnv1 + i) goes = "Scales " + goes;
            if (auto& w = words[envWord[(size_t) i]]; w.text != goes) { w.text = goes; repaint(w.area); }
            envViews[(size_t) i]->setDimmed(! used);
            for (auto* c : envCells[(size_t) i]) c->setDimmed(! used);
        }
        quietenMacros();
    }
    void quietenMacros() {                                                   // names nobody has given stay in the background
        for (int i = 0; i < kNumMacro; ++i)
            if (auto* l = macroNames[(size_t) i]) l->setColour(juce::Label::textColourId, ctx.proc.macroName(i) == "Macro " + String(i + 1) && ctx.proc.routesFrom(SrcMacro1 + i).empty() ? ctx.theme.textDim : ctx.theme.text);
    }
    // A new sound opens its first running effect, unless the one on show is running too.
    void presetChanged() {
        const auto name = ctx.proc.presets().currentName();
        if (name == preset) return;
        preset = name;
        auto runs = [this](int u) { return ctx.proc.param(P::fx(u, P::FxOn)).getValue() >= 0.5f; };
        showStrike(ctx.proc.param(P::strike(P::StrOn)).getValue() >= 0.5f);
        if (runs(ctx.selection.fxUnit())) return;
        for (const int u : ctx.proc.fxOrder()) if (runs(u)) { ctx.selection.setFxUnit(u); return; }
    }
    void changeListenerCallback(juce::ChangeBroadcaster* from) override {
        if (from == &ctx.selection) selectionChanged();
        else if (from == &ctx.proc.presets()) presetChanged();
        else routesChanged();
    }

    String preset;

    std::vector<std::unique_ptr<juce::Component>> owned;
    std::vector<Tile> tiles; std::vector<Recti> rules; std::vector<Word> words;
    Gates gates;
    std::array<EnvView*, kNumEnv> envViews {};
    std::array<std::array<Cell*, 6>, kNumEnv> envCells {}; std::array<size_t, kNumEnv> envWord {};
    std::array<ParamWidget*, 8> lfoCells {}; std::array<juce::Label*, kNumMacro> macroNames {};
    LfoView* lfoView = nullptr; ShapeMenu* shape = nullptr;
    StepView* stepView = nullptr; std::array<ParamWidget*, 5> stepCells {};
    std::vector<juce::Component*> stepSide, strikeSide; std::vector<ParamWidget*> strikeCells; bool strikeShown = false; int sourceSeen = -1; size_t lowTile = 0;
    int lfoShown = 0, stepShown = 0, fxShown = -1;
    std::unique_ptr<Switch> power; std::unique_ptr<FxSheet> sheet;
};

} // namespace

LayoutInfo gridLayout() {
    return { "Grid", "Everything at once", kWidth, kHeight, [] () -> std::unique_ptr<Theme> { return std::make_unique<GridTheme>(); },
             [](Ctx& c) -> std::unique_ptr<Layout> { return std::make_unique<GridLayout>(c); } };
}

} // namespace ui
