#include "Theme.h"

namespace ui {
namespace {

using juce::Colour;
namespace Colours = juce::Colours;
using juce::Graphics;
using juce::Path;
using juce::PathStrokeType;
using Rect = juce::Rectangle<float>;
using Pt = juce::Point<float>;

constexpr float kPi = juce::MathConstants<float>::pi;
constexpr float kArcStart = kPi * 1.25f, kArcEnd = kPi * 2.75f;      // clockwise from 12 o'clock, 270 degree sweep

Colour muted(Colour c) { return c.withMultipliedSaturation(0.25f).withMultipliedAlpha(0.45f); }

// Text colour that stays readable on a saturated fill.
Colour inkOn(Colour fill) { return fill.getPerceivedBrightness() > 0.52f ? Colour(0xff101216) : Colours::white; }

Path strokedArc(Pt c, float radius, float from, float to, float thickness, bool rounded) {
    Path p, out;
    p.addCentredArc(c.x, c.y, radius, radius, 0, from, to, true);
    PathStrokeType(thickness, PathStrokeType::curved, rounded ? PathStrokeType::rounded : PathStrokeType::butt).createStrokedPath(out, p);
    return out;
}

// One line, shrunk slightly and then squeezed rather than cut off; ellipsis only as a last resort.
void drawLine(Graphics& g, const juce::String& text, Rect r, juce::Font f, juce::Justification j) {
    const float full = juce::GlyphArrangement::getStringWidth(f, text), room = r.getWidth();
    if (full > room) {
        f.setHorizontalScale(juce::jmax(0.78f, room / full));
        if (juce::GlyphArrangement::getStringWidth(f, text) > room + 1.f) { g.setFont(f); g.drawText(text, r, j, true); return; }
    }
    // laid out by hand: Graphics::drawText drops the last glyph when a text fits exactly
    juce::GlyphArrangement line;
    line.addLineOfText(f, text, 0, 0);
    line.justifyGlyphs(0, line.getNumGlyphs(), r.getX(), r.getY(), r.getWidth(), r.getHeight(), j);
    line.draw(g);
}

float textSizeFor(float height) { return juce::jlimit(10.f, 13.f, height * 0.5f); }

struct Span { float lo, hi; };
Span arcSpan(const ModArc& a, float value) {
    const float lo = a.bipolar ? value - std::abs(a.depth) : juce::jmin(value, value + a.depth);
    const float hi = a.bipolar ? value + std::abs(a.depth) : juce::jmax(value, value + a.depth);
    return { juce::jlimit(0.f, 1.f, lo), juce::jlimit(0.f, 1.f, hi) };
}

} // namespace

Colour Theme::sourceColour(int s) const {
    using namespace ichor;
    // 0, +1, -1, +2, -2 ... keeps source 1 exactly on the palette colour
    auto vary = [](Colour c, int i) {
        const float step = (float) ((i + 1) / 2) * ((i & 1) != 0 ? 1.f : -1.f);
        const Colour h = c.withRotatedHue(step * 0.021f);
        return i % 3 == 1 ? h.brighter(0.14f) : (i % 3 == 2 ? h.darker(0.10f) : h);
    };
    if (s >= SrcEnv1 && s <= SrcEnv4) return vary(env, s - SrcEnv1);
    if (s >= SrcLfo1 && s <= SrcLfo8) return vary(lfo, s - SrcLfo1);
    if (s >= SrcMacro1 && s <= SrcMacro8) return vary(macro, s - SrcMacro1);
    if (s >= SrcStep1 && s <= SrcStep4) return vary(lfo.interpolatedWith(env, 0.5f), s - SrcStep1);
    return other;
}

void Theme::paintFxItem(Graphics& g, Rect r, bool on, bool selected, bool hover) const {
    const float c = juce::jmin(corner, r.getHeight() * 0.35f);
    g.setColour(selected ? raised.interpolatedWith(fx, 0.22f) : (hover ? raised.brighter(0.08f) : raised.withMultipliedAlpha(on ? 1.f : 0.6f)));
    g.fillRoundedRectangle(r, c);
    g.setColour(selected ? fx : (on ? fx.withAlpha(0.35f) : line.withMultipliedAlpha(0.6f)));
    g.drawRoundedRectangle(r.reduced(0.5f), c, 1);
}

// Sizes are em heights in pixels, like CSS.
juce::Font Theme::font(float size, Weight w) const {
    const char* style = w == Weight::Light ? "Light" : (w == Weight::Medium ? "Medium" : (w == Weight::Bold ? "Bold" : "Regular"));
    return juce::Font(juce::FontOptions("Helvetica Neue", style, size).withPointHeight(size));
}
juce::Font Theme::numberFont(float size) const {      // Helvetica Neue's figures are all the same width
    return juce::Font(juce::FontOptions("Helvetica Neue", "Medium", size).withPointHeight(size).withFeatureEnabled("tnum"));
}

// ---- surfaces ----
void Theme::paintBackground(Graphics& g, Rect all) const { g.setColour(bg); g.fillRect(all); }

void Theme::paintPanel(Graphics& g, Rect r, Colour) const {
    g.setColour(panel); g.fillRoundedRectangle(r, corner);
    g.setColour(line.withMultipliedAlpha(0.55f)); g.drawRoundedRectangle(r.reduced(stroke * 0.5f), corner, stroke);
}

void Theme::paintDisplay(Graphics& g, Rect r) const {
    g.setColour(display); g.fillRoundedRectangle(r, corner);
    g.setColour(line.withMultipliedAlpha(0.45f)); g.drawRoundedRectangle(r.reduced(stroke * 0.5f), corner, stroke);
}

// ---- knob ----
void Theme::paintKnob(Graphics& g, Rect r, const KnobState& s) const {
    const float d = juce::jmin(r.getWidth(), r.getHeight());
    if (d < 8) return;
    const Pt c = r.getCentre();
    const float band = juce::jlimit(2.f, 6.f, d * 0.08f);              // room for the modulation arcs, reserved even when unused
    const float t = juce::jlimit(2.f, 5.f, d * 0.068f);
    const float outer = d * 0.5f - 0.5f;
    const float rv = outer - band - 0.8f - t * 0.5f;
    const float body = rv - t * 0.5f - juce::jlimit(1.2f, 4.f, d * 0.05f);
    auto angle = [](float v) { return kArcStart + (kArcEnd - kArcStart) * juce::jlimit(0.f, 1.f, v); };
    const Colour tint = s.enabled ? s.own : muted(s.own);

    if (s.dropTarget) {
        g.setColour(s.colour.withAlpha(0.22f)); g.fillEllipse(Rect(rv * 2 + t, rv * 2 + t).withCentre(c));
        g.setColour(s.colour); g.fillPath(strokedArc(c, outer - 0.8f, kArcStart, kArcEnd, 1.6f, true));
    }

    g.setColour(line.withMultipliedAlpha(s.enabled ? 0.9f : 0.5f));
    g.fillPath(strokedArc(c, rv, kArcStart, kArcEnd, t, false));

    const float from = s.bipolar ? 0.5f : 0.f;
    const float lo = angle(juce::jmin(from, s.value)), hi = angle(juce::jmax(from, s.value));
    if (hi - lo > 0.012f) { g.setColour(tint); g.fillPath(strokedArc(c, rv, lo, hi, t, false)); }

    if (! s.arcs.empty()) {
        const int n = juce::jmin(4, (int) s.arcs.size());
        const float pitch = juce::jmin(band / (float) n, juce::jmax(2.6f, band * 0.5f));
        for (int i = 0; i < n; ++i) {
            const auto& a = s.arcs[(size_t) i];
            const Span sp = arcSpan(a, s.value);
            const float mid = (sp.lo + sp.hi) * 0.5f, half = juce::jmax(0.008f, (sp.hi - sp.lo) * 0.5f);
            const float ra = rv + t * 0.5f + 0.9f + pitch * ((float) i + 0.5f);
            g.setColour(s.enabled ? a.colour : muted(a.colour));
            g.fillPath(strokedArc(c, ra, angle(mid - half), angle(mid + half), juce::jlimit(1.2f, 2.6f, pitch * 0.78f), false));
        }
    }

    const Colour cap = s.hover || s.dragging ? raised.brighter(0.14f) : raised;
    g.setColour(s.enabled ? cap : raised.withMultipliedAlpha(0.6f)); g.fillEllipse(Rect(body * 2, body * 2).withCentre(c));
    g.setColour(s.hover || s.dragging ? line.brighter(0.35f) : line.withMultipliedAlpha(0.8f));
    g.drawEllipse(Rect(body * 2 - 1, body * 2 - 1).withCentre(c), 1.f);

    const float a = angle(s.value), pw = juce::jlimit(1.5f, 3.f, d * 0.042f);
    const Pt dir(std::sin(a), -std::cos(a));
    g.setColour(s.enabled ? (s.dragging ? tint.brighter(0.4f) : text) : textDim.withMultipliedAlpha(0.6f));
    Path tick; tick.startNewSubPath(c + dir * (body * 0.42f)); tick.lineTo(c + dir * (body * 0.88f));
    g.strokePath(tick, PathStrokeType(pw, PathStrokeType::curved, PathStrokeType::rounded));

    if (s.modulated && s.enabled) {
        const float al = angle(s.live), rd = t * 0.5f + 0.9f;
        const Pt p = c + Pt(std::sin(al), -std::cos(al)) * rv;
        g.setColour(bg); g.fillEllipse(Rect((rd + 1.1f) * 2, (rd + 1.1f) * 2).withCentre(p));
        g.setColour(text); g.fillEllipse(Rect(rd * 2, rd * 2).withCentre(p));
    }
}

// ---- fader ----
static float faderCap(Rect r, bool vertical) { return juce::jlimit(6.f, 11.f, (vertical ? r.getWidth() : r.getHeight()) * 0.42f); }
float Theme::faderTravel(Rect r, bool vertical) const { return (vertical ? r.getHeight() : r.getWidth()) - faderCap(r, vertical) - 2; }
void Theme::paintFader(Graphics& g, Rect r, const KnobState& s, bool vertical) const {
    const float across = vertical ? r.getWidth() : r.getHeight();
    const float thumbLen = faderCap(r, vertical), thumbWide = juce::jlimit(8.f, 24.f, across * 0.82f);
    const float t = juce::jlimit(3.f, 5.f, across * 0.2f);
    const Rect run = vertical ? r.reduced(0, thumbLen * 0.5f + 1) : r.reduced(thumbLen * 0.5f + 1, 0);
    const float mid = vertical ? r.getCentreX() : r.getCentreY();
    auto pos = [&](float v) { v = juce::jlimit(0.f, 1.f, v); return vertical ? run.getBottom() - v * run.getHeight() : run.getX() + v * run.getWidth(); };
    auto bar = [&](float v0, float v1, float centre, float thick) {
        const float a = juce::jmin(pos(v0), pos(v1)), b = juce::jmax(pos(v0), pos(v1));
        return vertical ? Rect(centre - thick * 0.5f, a, thick, b - a) : Rect(a, centre - thick * 0.5f, b - a, thick);
    };
    const Colour tint = s.enabled ? s.own : muted(s.own);

    if (s.dropTarget) {
        g.setColour(s.colour.withAlpha(0.18f)); g.fillRoundedRectangle(r, corner);
        g.setColour(s.colour); g.drawRoundedRectangle(r.reduced(0.75f), corner, 1.5f);
    }
    g.setColour(line.withMultipliedAlpha(s.enabled ? 0.9f : 0.5f)); g.fillRoundedRectangle(bar(0, 1, mid, t), t * 0.5f);
    if (s.bipolar) {
        const float z = pos(0.5f), len = t + 5;
        g.setColour(textDim.withMultipliedAlpha(0.7f));
        g.fillRect(vertical ? Rect(mid - len * 0.5f, z - 0.5f, len, 1) : Rect(z - 0.5f, mid - len * 0.5f, 1, len));
    }
    g.setColour(tint); g.fillRoundedRectangle(bar(s.bipolar ? 0.5f : 0.f, s.value, mid, t), t * 0.5f);

    const int n = juce::jmin(3, (int) s.arcs.size());
    for (int i = 0; i < n; ++i) {
        const auto& a = s.arcs[(size_t) i];
        Span sp = arcSpan(a, s.value);
        if (sp.hi - sp.lo < 0.015f) sp = { sp.lo - 0.008f, sp.hi + 0.008f };
        g.setColour(s.enabled ? a.colour : muted(a.colour));
        const float off = t * 0.5f + 2.f + 2.6f * (float) i;
        g.fillRect(bar(sp.lo, sp.hi, vertical ? mid + off : mid - off, 1.7f));
    }

    const Pt centre = vertical ? Pt(mid, pos(s.value)) : Pt(pos(s.value), mid);
    const Rect thumb = (vertical ? Rect(thumbWide, thumbLen) : Rect(thumbLen, thumbWide)).withCentre(centre);
    const float tc = juce::jmin(2.5f, corner);
    g.setColour(bg.withAlpha(0.8f)); g.fillRoundedRectangle(thumb.expanded(1), tc + 1);
    g.setColour(! s.enabled ? raised : (s.hover || s.dragging ? raised.brighter(0.45f) : raised.brighter(0.25f))); g.fillRoundedRectangle(thumb, tc);
    g.setColour(s.enabled ? (s.dragging ? tint.brighter(0.4f) : text) : textDim.withMultipliedAlpha(0.6f));
    g.fillRect(vertical ? thumb.withSizeKeepingCentre(thumbWide - 4, 1.4f) : thumb.withSizeKeepingCentre(1.4f, thumbWide - 4));

    if (s.modulated && s.enabled) {
        const float rd = t * 0.5f + 0.8f;
        const Pt p = vertical ? Pt(mid, pos(s.live)) : Pt(pos(s.live), mid);
        g.setColour(bg); g.fillEllipse(Rect((rd + 1) * 2, (rd + 1) * 2).withCentre(p));
        g.setColour(text); g.fillEllipse(Rect(rd * 2, rd * 2).withCentre(p));
    }
}

// ---- buttons ----
void Theme::paintToggle(Graphics& g, Rect r, const juce::String& label, bool on, bool hover, Colour tint) const {
    if (label.isEmpty()) {
        const float d = juce::jmin(r.getWidth(), r.getHeight(), 22.f);
        const Rect box = Rect(d, d).withCentre(r.getCentre());
        if (on || hover) { g.setColour(on ? tint.withAlpha(hover ? 0.26f : 0.17f) : raised); g.fillEllipse(box); }
        paintIcon(g, Icon::Power, box.reduced(d * 0.24f), on ? tint : (hover ? text : textDim));
        return;
    }
    r = r.reduced(0.5f);
    const float c = juce::jmin(corner, r.getHeight() * 0.5f);
    g.setColour(on ? tint.withAlpha(hover ? 0.30f : 0.20f) : (hover ? raised.brighter(0.1f) : raised)); g.fillRoundedRectangle(r, c);
    g.setColour(on ? tint.withAlpha(0.85f) : line); g.drawRoundedRectangle(r, c, 1.f);
    g.setColour(on ? tint.interpolatedWith(text, 0.55f) : (hover ? text : textDim));
    drawLine(g, label, r.reduced(juce::jmin(5.f, r.getWidth() * 0.08f), 0), font(textSizeFor(r.getHeight()), Weight::Medium), juce::Justification::centred);
}

void Theme::paintButton(Graphics& g, Rect r, const juce::String& label, bool active, bool hover, Colour tint) const {
    r = r.reduced(0.5f);
    const float c = juce::jmin(corner, r.getHeight() * 0.5f);
    const Colour fill = active ? (hover ? tint.brighter(0.15f) : tint) : (hover ? raised.brighter(0.12f) : raised);
    g.setColour(fill); g.fillRoundedRectangle(r, c);
    if (! active) { g.setColour(hover ? line.brighter(0.3f) : line); g.drawRoundedRectangle(r, c, 1.f); }
    g.setColour(active ? inkOn(fill) : text);
    drawLine(g, label, r.reduced(juce::jmin(6.f, r.getWidth() * 0.08f), 0), font(textSizeFor(r.getHeight()), Weight::Medium), juce::Justification::centred);
}

void Theme::paintChoice(Graphics& g, Rect r, const juce::String& label, bool hover, Colour tint) const {
    r = r.reduced(0.5f);
    const float c = juce::jmin(corner, r.getHeight() * 0.5f), h = r.getHeight();
    g.setColour(hover ? raised.brighter(0.1f) : raised); g.fillRoundedRectangle(r, c);
    g.setColour(hover ? tint.withAlpha(0.7f) : line); g.drawRoundedRectangle(r, c, 1.f);
    Rect in = r.reduced(juce::jlimit(4.f, 8.f, h * 0.35f), 0);
    const float size = textSizeFor(h);
    if (in.getWidth() > 34 && (in.getWidth() > 70 || juce::GlyphArrangement::getStringWidth(font(size, Weight::Medium), label) * 0.8f < in.getWidth() - 12)) {
        const float s = juce::jlimit(6.f, 9.f, h * 0.36f);
        paintIcon(g, Icon::Down, in.removeFromRight(s).withSizeKeepingCentre(s, s), hover ? text : textDim);
        in.removeFromRight(3);
    }
    g.setColour(text);
    drawLine(g, label, in, font(size, Weight::Medium), juce::Justification::centredLeft);
}

void Theme::paintTab(Graphics& g, Rect r, const juce::String& label, bool selected, bool hover) const {
    if (selected || hover) {
        g.setColour(selected ? raised : raised.withMultipliedAlpha(0.5f));
        g.fillRoundedRectangle(r.reduced(1), corner);
    }
    if (selected) { g.setColour(accent); g.fillRoundedRectangle(Rect(juce::jmin(r.getWidth() - 12, 28.f), 2).withCentre({ r.getCentreX(), r.getBottom() - 3 }), 1); }
    g.setColour(selected ? text : (hover ? text.withMultipliedAlpha(0.85f) : textDim));
    drawLine(g, label, r.reduced(6, 1), font(textSizeFor(r.getHeight()), Weight::Medium), juce::Justification::centred);
}

void Theme::paintChip(Graphics& g, Rect r, const juce::String& label, bool selected, bool hover, float level01, int routes, Colour colour) const {
    r = r.reduced(0.5f);
    const float h = r.getHeight(), c = juce::jmin(corner, h * 0.4f);
    g.setColour(selected ? raised.interpolatedWith(colour, 0.26f) : (hover ? raised.brighter(0.1f) : raised)); g.fillRoundedRectangle(r, c);
    g.setColour(selected ? colour : (hover ? colour.withAlpha(0.6f) : line)); g.drawRoundedRectangle(r, c, selected ? 1.3f : 1.f);

    // live level along the bottom edge
    const float mh = juce::jlimit(2.f, 3.f, h * 0.12f);
    const Rect meter(r.getX() + c + 1, r.getBottom() - mh - 2.f, r.getWidth() - 2 * c - 2, mh);
    g.setColour(colour.withAlpha(0.22f)); g.fillRoundedRectangle(meter, mh * 0.5f);
    if (level01 > 0.004f) { g.setColour(colour); g.fillRoundedRectangle(meter.withWidth(juce::jmax(mh, meter.getWidth() * juce::jmin(1.f, level01))), mh * 0.5f); }

    Rect in = r.reduced(5, 0).withTrimmedBottom(mh + (h > 20 ? 1.f : 0.f));
    if (r.getWidth() >= 62) { paintIcon(g, Icon::Grip, in.removeFromLeft(6).withSizeKeepingCentre(6, juce::jmin(10.f, h * 0.5f)), hover ? text : textDim.withMultipliedAlpha(0.7f)); in.removeFromLeft(3); }
    if (routes > 0) {
        const float d = juce::jmin(13.f, h * 0.62f);
        if (r.getWidth() >= 46) {
            const Rect badge = in.removeFromRight(d).withSizeKeepingCentre(d, d);
            in.removeFromRight(2);
            g.setColour(colour); g.fillEllipse(badge);
            g.setColour(inkOn(colour)); g.setFont(numberFont(juce::jmax(8.5f, d * 0.72f))); g.drawText(juce::String(routes), badge, juce::Justification::centred, false);
        } else {
            g.setColour(colour); g.fillEllipse(Rect(4, 4).withCentre({ r.getRight() - 5, r.getY() + 5 }));
        }
    }
    g.setColour(selected || hover ? text : text.withMultipliedAlpha(0.85f));
    drawLine(g, label, in, font(juce::jlimit(10.f, 13.f, h * 0.48f), Weight::Medium), juce::Justification::centred);
}

// ---- icons ----
Path iconPath(Icon icon, Rect area) {
    // drawn on a 16 x 16 grid
    Path line, out;
    auto stroke = [&](float w) {
        Path s;
        PathStrokeType(w, PathStrokeType::curved, PathStrokeType::rounded).createStrokedPath(s, line);
        out.addPath(s); line.clear();
    };
    auto poly = [&](std::initializer_list<Pt> pts, bool close) {
        bool first = true;
        for (const auto& p : pts) { if (first) line.startNewSubPath(p); else line.lineTo(p); first = false; }
        if (close) line.closeSubPath();
    };
    auto dot = [&](float x, float y, float r) { out.addEllipse(x - r, y - r, r * 2, r * 2); };

    switch (icon) {
        case Icon::Power:
            line.addCentredArc(8, 8.6f, 6, 6, 0, kPi * 0.22f, kPi * 1.78f, true); poly({ { 8, 1.6f }, { 8, 7.4f } }, false); stroke(1.9f); break;
        case Icon::Left:  poly({ { 10.5f, 3 }, { 5.5f, 8 }, { 10.5f, 13 } }, false); stroke(2.1f); break;
        case Icon::Right: poly({ { 5.5f, 3 }, { 10.5f, 8 }, { 5.5f, 13 } }, false); stroke(2.1f); break;
        case Icon::Down:  poly({ { 3, 5.5f }, { 8, 10.5f }, { 13, 5.5f } }, false); stroke(2.1f); break;
        case Icon::Star:       line.addStar({ 8, 8.4f }, 5, 3.0f, 6.6f); stroke(1.4f); break;
        case Icon::StarFilled: line.addStar({ 8, 8.4f }, 5, 3.0f, 6.6f); out = line; line.clear(); line.addStar({ 8, 8.4f }, 5, 3.0f, 6.6f); stroke(1.4f); break;
        case Icon::Folder:
            poly({ { 2, 12.8f }, { 2, 3.4f }, { 6.2f, 3.4f }, { 7.8f, 5.2f }, { 14, 5.2f }, { 14, 12.8f } }, true); stroke(1.5f); break;
        case Icon::Save:
            poly({ { 2.4f, 2.4f }, { 10.8f, 2.4f }, { 13.6f, 5.2f }, { 13.6f, 13.6f }, { 2.4f, 13.6f } }, true);
            poly({ { 5.2f, 2.6f }, { 5.2f, 5.8f }, { 9.8f, 5.8f }, { 9.8f, 2.6f } }, false);
            poly({ { 4.8f, 13.4f }, { 4.8f, 9.2f }, { 11.2f, 9.2f }, { 11.2f, 13.4f } }, false); stroke(1.4f); break;
        case Icon::Trash:
            poly({ { 2.6f, 4.2f }, { 13.4f, 4.2f } }, false); poly({ { 6, 4 }, { 6, 2.2f }, { 10, 2.2f }, { 10, 4 } }, false);
            poly({ { 4, 4.4f }, { 4.6f, 13.8f }, { 11.4f, 13.8f }, { 12, 4.4f } }, false);
            poly({ { 6.8f, 6.8f }, { 6.9f, 11.4f } }, false); poly({ { 9.2f, 6.8f }, { 9.1f, 11.4f } }, false); stroke(1.4f); break;
        case Icon::Close: poly({ { 3.6f, 3.6f }, { 12.4f, 12.4f } }, false); poly({ { 12.4f, 3.6f }, { 3.6f, 12.4f } }, false); stroke(1.9f); break;
        case Icon::Grip:
            for (float y : { 2.8f, 8.f, 13.2f }) { dot(5, y, 1.5f); dot(11, y, 1.5f); }
            break;
        case Icon::Plus: poly({ { 8, 2.8f }, { 8, 13.2f } }, false); poly({ { 2.8f, 8 }, { 13.2f, 8 } }, false); stroke(1.9f); break;
        case Icon::Search: line.addEllipse(2.4f, 2.4f, 8.4f, 8.4f); poly({ { 10, 10 }, { 13.8f, 13.8f } }, false); stroke(1.7f); break;
        case Icon::Dice:
            line.addRoundedRectangle(2.2f, 2.2f, 11.6f, 11.6f, 2.6f); stroke(1.4f);
            dot(5.4f, 5.4f, 1.15f); dot(10.6f, 5.4f, 1.15f); dot(8, 8, 1.15f); dot(5.4f, 10.6f, 1.15f); dot(10.6f, 10.6f, 1.15f); break;
        case Icon::Menu: for (float y : { 3.8f, 8.f, 12.2f }) poly({ { 2.4f, y }, { 13.6f, y } }, false); stroke(1.7f); break;
    }
    // uniform scale, so an icon never looks stretched
    const float s = juce::jmin(area.getWidth(), area.getHeight()) / 16.f;
    out.applyTransform(juce::AffineTransform::scale(s).translated(area.getCentreX() - 8 * s, area.getCentreY() - 8 * s));
    return out;
}

void paintIcon(Graphics& g, Icon icon, Rect area, Colour colour) { g.setColour(colour); g.fillPath(iconPath(icon, area)); }

} // namespace ui
