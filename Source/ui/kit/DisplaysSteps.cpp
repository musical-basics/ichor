// Displays for what is new since 1.2.0: step patterns, Strike, the Mouth and the Grinder.
#include "Controls.h"
#include "ControlsDetail.h"
#include "DisplaysUtil.h"
#include "dsp/Strike.h"
#include "dsp/fx/Mouth.h"

namespace ui {

using namespace disp;
using namespace ichor::P;

// ================================================================ StepView
struct StepView::Impl {
    enum Zone { None, Bar, Slide };
    static constexpr int N = ichor::kLaneSteps;
    SharedShades shades;
    ichor::StepLane lane; bool edited = false;
    int length = 0, live = -1; float glide = 0; bool used = false;
    Zone drag = None; int step = 0; bool slideTo = false; float was = 0; Pt last;

    struct Grid { Rect area; int shown = 8; float w = 0, foot = 0; };
    Grid grid(Rect all) const {
        Grid g; g.area = plotIn(all, 1.f, 5.f, 1.f, 3.f);
        g.shown = jlimit(length, (int) N, jmax(8, length));
        g.w = g.area.getWidth() / (float) g.shown;
        g.foot = jlimit(8.f, 15.f, g.area.getHeight() * 0.16f);
        return g;
    }
    static Rect cell(const Grid& g, int i) { return { g.area.getX() + (float) i * g.w, g.area.getY(), g.w, g.area.getHeight() }; }
    static Rect bar(const Grid& g, int i) { return cell(g, i).withTrimmedBottom(g.foot + 3.f).reduced(jlimit(0.7f, 2.f, g.w * 0.05f), 0); }
    static int at(const Grid& g, Pt p) { return jlimit(0, g.shown - 1, (int) std::floor((p.x - g.area.getX()) / g.w)); }
    static float valueAt(const Grid& g, Pt p, bool fine) {
        const auto b = bar(g, 0); const float v = jlimit(0.f, 1.f, (b.getBottom() - p.y) / b.getHeight());
        return fine ? v : std::round(v * 20.f) / 20.f;
    }
    void put(int i, float v) { if (! juce::approximatelyEqual(lane.v[(size_t) i], v)) { lane.v[(size_t) i] = v; edited = true; } }
    void put(int i, bool slides) { if (lane.slide[(size_t) i] != slides) { lane.slide[(size_t) i] = slides; edited = true; } }
};

StepView::StepView(Ctx& c, int l) : ctx(c), lane(l), impl(std::make_unique<Impl>()) {
    impl->lane = ctx.proc.stepLane(lane);
    impl->length = ichor::asInt(basePlain(ctx, step(lane, StLength)));
    ctx.proc.structureChanged.addChangeListener(this);
    ctx.clock.add(this);
}
StepView::~StepView() {
    ctx.clock.remove(this);
    ctx.proc.structureChanged.removeChangeListener(this);
    if (impl->edited) ctx.proc.setStepLane(lane, impl->lane);
}
void StepView::setLane(int l) {
    auto& m = *impl; if (l == lane) return;
    if (std::exchange(m.edited, false)) ctx.proc.setStepLane(lane, m.lane);
    lane = l; m.drag = Impl::None; m.live = -1; m.lane = ctx.proc.stepLane(lane); m.length = -1; repaint();
}
void StepView::changeListenerCallback(juce::ChangeBroadcaster*) {
    auto& m = *impl;
    if (m.drag != Impl::None || m.edited) return;
    if (const auto now = ctx.proc.stepLane(lane); ! (now == m.lane)) { m.lane = now; repaint(); }
}
void StepView::frame() {
    auto& m = *impl;
    if (std::exchange(m.edited, false)) { ctx.proc.setStepLane(lane, m.lane); repaint(); }
    if (! onPage(*this)) return;
    const int length = ichor::asInt(basePlain(ctx, step(lane, StLength))), live = telemetry(ctx).voices.load(std::memory_order_relaxed) > 0 ? telemetry(ctx).laneStep[(size_t) lane].load(std::memory_order_relaxed) : -1;
    const float glide = basePlain(ctx, step(lane, StGlide)); const bool used = ! ctx.proc.routesFrom(ichor::SrcStep1 + lane).empty();
    if (length == m.length && live == m.live && juce::approximatelyEqual(glide, m.glide) && used == m.used) return;
    m.length = length; m.live = live; m.glide = glide; m.used = used;
    repaint();
}

void StepView::paint(Graphics& g) {
    const auto& m = *impl; const auto& t = ctx.theme; const auto all = getLocalBounds().toFloat();
    if (tooSmall(g, t, all)) return;
    const auto o = m.grid(all); const Colour tint = m.used ? t.sourceColour(ichor::SrcStep1 + lane) : mix(t.sourceColour(ichor::SrcStep1 + lane), t.textDim, 0.6f);
    {
        const Screen clip(g, t, all);
        for (int i = 0; i < o.shown; ++i) {
            const auto cell = Impl::cell(o, i), bar = Impl::bar(o, i); const bool in = i < m.length, lit = i == m.live && in, slides = m.lane.slide[(size_t) i];
            const float dim = in ? 1.f : 0.22f, v = m.lane.v[(size_t) i], from = m.lane.v[(size_t) ((i + m.length - 1) % jmax(1, m.length))];
            if (i % 4 == 0 && i > 0) { g.setColour(t.line); g.fillRect(Rect(cell.getX() - 0.5f, cell.getY(), 1.f, cell.getHeight())); }
            g.setColour(t.grid.withMultipliedAlpha(in ? (i / 4 % 2 == 0 ? 1.f : 0.72f) : 0.35f)); g.fillRect(bar);
            // the value over the length of the step: a glide starts where the step before it stood
            const auto y = [&](float q) { return bar.getBottom() - q * bar.getHeight(); }; const float to = slides && in ? jmax(0.02f, m.glide) * bar.getWidth() : 0.f;
            Path top; if (slides && in) { top.startNewSubPath(bar.getX(), y(from)); top.lineTo(bar.getX() + to, y(v)); } else top.startNewSubPath(bar.getX(), y(v));
            top.lineTo(bar.getRight(), y(v));
            Path fill(top); fill.lineTo(bar.getRight(), bar.getBottom()); fill.lineTo(bar.getX(), bar.getBottom()); fill.closeSubPath();
            const Colour c = lit ? mix(tint, t.text, 0.45f) : tint;
            g.setColour(c.withMultipliedAlpha(dim * (lit ? 0.55f : 0.3f))); g.fillPath(fill);
            g.setColour(c.withMultipliedAlpha(dim)); g.strokePath(top, pen(line(t, lit ? 2.6f : 1.9f)));
            // below it: does it glide?
            const Rect foot(bar.getX(), cell.getBottom() - o.foot, bar.getWidth(), o.foot);
            g.setColour(slides ? c.withMultipliedAlpha(dim * 0.8f) : t.grid.withMultipliedAlpha(dim * 0.8f)); 
            if (slides) { Path wedge; wedge.addTriangle(foot.getX(), foot.getBottom(), foot.getRight(), foot.getBottom(), foot.getRight(), foot.getY()); g.fillPath(wedge); } else g.fillRect(foot);
        }
        if (m.length < o.shown) { const auto end = Impl::cell(o, m.length - 1); g.setColour(t.textDim); g.fillRect(Rect(end.getRight() - 0.75f, end.getY(), 1.5f, end.getHeight())); }
    }
    if (m.drag == Impl::Bar) paintReadout(g, t, String(m.step + 1) + ": " + String(juce::roundToInt(m.lane.v[(size_t) m.step] * 100.f)) + " %", { Impl::cell(o, m.step).getCentreX(), m.last.y }, all);
}

void StepView::mouseDown(const juce::MouseEvent& e) {
    auto& m = *impl; const auto g = m.grid(getLocalBounds().toFloat()); const int i = Impl::at(g, e.position);
    ctx.selection.setSource(ichor::SrcStep1 + lane);
    if (e.mods.isPopupMenu()) {
        const juce::Component::SafePointer<StepView> self(this);
        auto edit = [self](auto&& change) { return [self, change] { if (self != nullptr) { change(*self->impl); self->impl->edited = true; self->frame(); } }; };
        using Fn = float (*)(int, int); juce::PopupMenu menu;
        menu.addSectionHeader("Pattern " + String(lane + 1));
        auto fill = [&](const char* name, Fn f) { menu.addItem(name, edit([f](Impl& x) { for (int k = 0; k < Impl::N; ++k) x.lane.v[(size_t) k] = jlimit(0.f, 1.f, f(k, jmax(1, x.length))); })); };
        fill("Up", [](int k, int n) { return (float) (k % n) / (float) jmax(1, n - 1); }); fill("Down", [](int k, int n) { return 1.f - (float) (k % n) / (float) jmax(1, n - 1); });
        fill("On and off", [](int k, int) { return k % 2 == 0 ? 1.f : 0.f; }); fill("Random", [](int, int) { return juce::Random::getSystemRandom().nextFloat(); });
        menu.addSeparator();
        menu.addItem("All glide", edit([](Impl& x) { x.lane.slide.fill(true); })); menu.addItem("None glide", edit([](Impl& x) { x.lane.slide.fill(false); }));
        auto turn = [](int by) { return [by](Impl& x) { const auto old = x.lane; const int n = jmax(1, x.length); for (int k = 0; k < n; ++k) { const auto a = (size_t) k, b = (size_t) ((k + by + n) % n); x.lane.v[a] = old.v[b]; x.lane.slide[a] = old.slide[b]; } }; };
        menu.addSeparator(); menu.addItem("Rotate left", edit(turn(1))); menu.addItem("Rotate right", edit(turn(-1)));
        menu.addItem("Turn over", edit([](Impl& x) { for (auto& v : x.lane.v) v = 1.f - v; }));
        detail::showMenuAt(menu, *this, { e.x, e.y, 1, 1 });
        return;
    }
    m.step = i; m.last = e.position;
    if (e.position.y > Impl::bar(g, i).getBottom() + 1.f) { m.drag = Impl::Slide; m.slideTo = ! m.lane.slide[(size_t) i]; m.put(i, m.slideTo); }
    else { m.drag = Impl::Bar; m.was = Impl::valueAt(g, e.position, e.mods.isShiftDown()); m.put(i, m.was); }
    repaint();
}
void StepView::mouseDrag(const juce::MouseEvent& e) {
    auto& m = *impl; if (m.drag == Impl::None) return;
    const auto g = m.grid(getLocalBounds().toFloat()); const int i = Impl::at(g, e.position), from = m.step; m.last = e.position;
    const float v = Impl::valueAt(g, e.position, e.mods.isShiftDown());
    for (int k = from;; k += i > from ? 1 : -1) {              // a fast hand skips steps: they lie on the line between
        if (m.drag == Impl::Slide) m.put(k, m.slideTo); else if (k != from || i == from) m.put(k, i == from ? v : juce::jmap((float) (k - from) / (float) (i - from), m.was, v));
        if (k == i) break;
    }
    m.step = i; m.was = v; repaint();
}
void StepView::mouseUp(const juce::MouseEvent&) { impl->drag = Impl::None; frame(); changeListenerCallback(nullptr); repaint(); }

// ================================================================ StepsPanel
struct StepsPanel::Lane {
    Lane(Ctx& c, int i, Colour t) : chip(c, ichor::SrcStep1 + i), clock(c, step(i, StClock), t), div(c, step(i, StDiv), t), restart(c, step(i, StRestart), t), view(c, i), length(c, step(i, StLength), t, "STEPS"), glide(c, step(i, StGlide), t, "GLIDE") {}
    ModChip chip; Choice clock, div, restart; StepView view; Knob length, glide; int shown = -1;
};
StepsPanel::StepsPanel(Ctx& c, Colour t, int cols) : ctx(c), columns(cols) {
    for (int i = 0; i < ichor::kNumStepLanes; ++i) {
        lanes.push_back(std::make_unique<Lane>(c, i, t)); auto& l = *lanes.back(); l.clock.prefix = "By: ";
        for (juce::Component* k : { (juce::Component*) &l.chip, (juce::Component*) &l.clock, (juce::Component*) &l.div, (juce::Component*) &l.restart, (juce::Component*) &l.view, (juce::Component*) &l.length, (juce::Component*) &l.glide }) addAndMakeVisible(k);
    }
    ctx.clock.add(this); frame();
}
StepsPanel::~StepsPanel() { ctx.clock.remove(this); }
String StepsPanel::stepWords(int clock) { return clock == ichor::ScHits ? "Glide: " : "Step: "; }
void StepsPanel::frame() {                                                 // what a setting means depends on what moves the pattern
    for (int i = 0; i < (int) lanes.size(); ++i) {
        auto& l = *lanes[(size_t) i]; const int clock = ichor::asInt(basePlain(ctx, step(i, StClock))); if (clock == l.shown) continue;
        l.shown = clock; l.div.prefix = stepWords(clock); l.div.repaint(); l.restart.prefix = "Again: "; l.restart.setVisible(clock == ichor::ScHits);
    }
}
void StepsPanel::resized() {
    const int rows = (int) lanes.size() / columns, gapX = 20, gapY = getHeight() / rows > 130 ? 16 : 8;
    for (int i = 0; i < (int) lanes.size(); ++i) {
        const int c = i % columns, r = i / columns, x0 = c * (getWidth() + gapX) / columns, x1 = (c + 1) * (getWidth() + gapX) / columns - gapX, y0 = r * (getHeight() + gapY) / rows, y1 = (r + 1) * (getHeight() + gapY) / rows - gapY;
        juce::Rectangle<int> a(x0, y0, x1 - x0, y1 - y0); auto& l = *lanes[(size_t) i]; const bool wide = a.getWidth() > 560;
        auto left = a.removeFromLeft(wide ? 138 : 108); a.removeFromLeft(wide ? 14 : 8);
        const int row = juce::jlimit(18, 24, (left.getHeight() - 9) / 4), gap = juce::jmin(6, (left.getHeight() - 4 * row) / 3);
        for (juce::Component* k : { (juce::Component*) &l.chip, (juce::Component*) &l.clock, (juce::Component*) &l.div, (juce::Component*) &l.restart }) { k->setBounds(left.removeFromTop(row)); left.removeFromTop(gap); }
        auto right = a.removeFromRight(wide ? 148 : 92); a.removeFromRight(wide ? 14 : 6); right = right.withSizeKeepingCentre(right.getWidth(), juce::jmin(right.getHeight(), wide ? 84 : 58));
        l.length.setBounds(right.removeFromLeft(right.getWidth() / 2)); l.glide.setBounds(right); l.view.setBounds(a);
    }
}

// ================================================================ Strike
struct StrikeView::Impl {
    static constexpr int kColumns = 24; static constexpr float kSeconds = 4.f, kOctaves = 6.2f, kDepth = 66.f;                       // dB from full to gone
    std::array<float, kStrikeCount> p {}; bool fresh = true;
    std::array<std::array<ichor::StrikeOsc::Line, 64>, kColumns> grid {}; int lines = 0; float top = 0;
    static float when(int column) { const float x = (float) column / (float) (kColumns - 1); return kSeconds * x * x; }
    void strike() {
        ichor::StrikeOsc s; s.prepare(44100); s.noteOn(p.data(), 60, ichor::noteToHz(60), 1);
        std::array<float, ichor::kCtl> l, r; for (int i = 0; i < 12; ++i) s.render(p.data(), ichor::noteToHz(60), false, false, l.data(), r.data(), ichor::kCtl);          // the hammer has left
        top = 1e-6f; for (int c = 0; c < kColumns; ++c) { lines = s.lines(when(c), grid[(size_t) c]); if (c == 0) for (int i = 0; i < lines; ++i) top = jmax(top, grid[0][(size_t) i].level); }
    }
};
StrikeView::StrikeView(Ctx& c, Colour t) : ctx(c), tint(t), impl(std::make_unique<Impl>()) { setInterceptsMouseClicks(false, false); ctx.clock.add(this); }
StrikeView::~StrikeView() { ctx.clock.remove(this); }
void StrikeView::frame() {
    auto& m = *impl; if (! onPage(*this)) return;
    std::array<float, kStrikeCount> p; for (int i = 0; i < kStrikeCount; ++i) p[(size_t) i] = livePlain(ctx, strike(i));
    p[StrOn] = isOn(ctx, strike(StrOn)); for (const int i : { (int) StrPan, (int) StrLevel, (int) StrWidth, (int) StrKnock, (int) StrRoute, (int) StrRelease, (int) StrHalo }) p[(size_t) i] = 0;      // not in the picture
    if (! m.fresh && p == m.p) return;
    m.p = p; m.fresh = false; m.strike(); repaint();
}
void StrikeView::paint(Graphics& g) {
    auto& m = *impl; const auto& t = ctx.theme; const auto all = getLocalBounds().toFloat();
    if (tooSmall(g, t, all)) return;
    if (m.fresh) frame();
    const Screen clip(g, t, all); const auto plot = plotIn(all, 8, 8, 8, all.getHeight() > 120.f ? 20.f : 8.f); const Colour c = m.p[StrOn] > 0.5f ? tint : dimmed(t, tint);
    const auto x = [&](float seconds) { return plot.getX() + plot.getWidth() * std::sqrt(seconds / Impl::kSeconds); };
    for (const float s : { 0.1f, 0.5f, 1.f, 2.f }) {
        g.setColour(t.grid); g.fillRect(Rect(x(s), all.getY(), 1.f, all.getHeight()));
        if (plot.getBottom() < all.getBottom() - 16.f) { g.setColour(t.textDim); detail::drawFit(g, String(s, s < 1 ? 1 : 0) + " s", { x(s) + 4, all.getBottom() - 17, 36, 14 }, t.font(11.f, Weight::Regular), juce::Justification::centredLeft); }
    }
    const float thick = jlimit(1.2f, 5.f, plot.getHeight() / 60.f);
    for (int i = 0; i < m.lines; ++i) {
        const float octave = std::log2(jmax(1.f, m.grid[0][(size_t) i].ratio)); if (octave > Impl::kOctaves) continue;
        juce::ColourGradient fade(c, plot.getTopLeft(), c, plot.getTopRight(), false); fade.clearColours(); float most = 0;
        for (int k = 0; k < Impl::kColumns; ++k) {
            const float shown = jlimit(0.f, 1.f, 1.f + ichor::gainToDb(jmax(1e-6f, m.grid[(size_t) k][(size_t) i].level / m.top)) / Impl::kDepth); most = jmax(most, shown);
            fade.addColour((double) k / (Impl::kColumns - 1), c.withMultipliedAlpha(shown * shown));
        }
        if (most <= 0.02f) continue;
        g.setGradientFill(fade); g.fillRect(Rect(plot.getX(), plot.getBottom() - plot.getHeight() * octave / Impl::kOctaves - thick, plot.getWidth(), thick * (0.4f + 0.6f * most)));
    }
}

int StrikePanel::param(int i) { constexpr int order[kKnobs] { StrHard, StrPos, StrKnock, StrBite, StrAim, StrDecay, StrDamp, StrStretch, StrStrings, StrBeat, StrRelease, StrHalo, StrLevel, StrPan, StrWidth }; return strike(order[jlimit(0, kKnobs - 1, i)]); }
bool StrikePanel::used(Ctx& c, int index) {
    if (! isOn(c, strike(StrOn))) return false;
    const int type = ichor::asInt(basePlain(c, strike(StrType))), k = index - strike(0); const bool beam = type == ichor::SkTine || type == ichor::SkReed;
    if (k == StrAim) return beam && basePlain(c, strike(StrBite)) > 0.f;
    if (k == StrPos) return type != ichor::SkReed;
    if (k == StrDamp || k == StrStretch || k == StrHalo) return ! beam;
    return k != StrBeat || basePlain(c, strike(StrStrings)) > 1.5f;
}
struct StrikePanel::Parts {
    Parts(Ctx& c, Colour t) : on(c, strike(StrOn), t, "STRIKE"), type(c, strike(StrType), t, true), route(c, strike(StrRoute), t), view(c, t) { route.prefix = "To: "; for (int i = 0; i < kKnobs; ++i) knobs.push_back(std::make_unique<Knob>(c, param(i), t)); }
    Toggle on; Choice type, route; StrikeView view; std::vector<std::unique_ptr<Knob>> knobs;
};
StrikePanel::StrikePanel(Ctx& c, Colour t) : ctx(c), parts(std::make_unique<Parts>(c, t)) {
    auto& m = *parts; for (juce::Component* k : { (juce::Component*) &m.on, (juce::Component*) &m.type, (juce::Component*) &m.route, (juce::Component*) &m.view }) addAndMakeVisible(k);
    for (auto& k : m.knobs) addAndMakeVisible(*k);
    ctx.clock.add(this); frame();
}
StrikePanel::~StrikePanel() { ctx.clock.remove(this); }
void StrikePanel::frame() {
    auto& m = *parts; for (auto& k : m.knobs) k->setDimmed(! used(ctx, k->paramIndex()));
    const bool sounds = isOn(ctx, strike(StrOn)); m.type.setDimmed(! sounds); m.route.setDimmed(! sounds);
}
void StrikePanel::resized() {
    auto& m = *parts; auto a = getLocalBounds(); const bool low = getHeight() < 300;
    if (low) {
        auto left = a.removeFromLeft(jmin(260, getWidth() * 3 / 10)); a.removeFromLeft(14);
        auto top = left.removeFromTop(24); left.removeFromTop(8); m.on.setBounds(top.removeFromLeft(86)); top.removeFromLeft(6); m.type.setBounds(top);
        m.route.setBounds(left.removeFromBottom(24)); left.removeFromBottom(8); m.view.setBounds(left);
    } else {
        auto top = a.removeFromTop(26); a.removeFromTop(10); m.on.setBounds(top.removeFromLeft(100)); top.removeFromLeft(10); m.type.setBounds(top.removeFromLeft(170)); m.route.setBounds(top.removeFromRight(150));
    }
    const int across = ! low && getWidth() / kKnobs >= 70 ? kKnobs : 5, rows = kKnobs / across, h = low ? a.getHeight() / rows : jmin(96, a.getHeight() / 5);
    auto grid = low ? a : a.removeFromBottom(h * rows); if (! low) { a.removeFromBottom(12); m.view.setBounds(a); }
    for (int i = 0; i < kKnobs; ++i) { const int c = i % across, r = i / across, x0 = grid.getWidth() * c / across, x1 = grid.getWidth() * (c + 1) / across; m.knobs[(size_t) i]->setBounds(grid.getX() + x0 + 3, grid.getY() + r * h + 2, x1 - x0 - 6, h - 4); }
}

// ================================================================ MouthView
namespace {
std::array<float, kMouCount> livePlains(Ctx& ctx) { std::array<float, kMouCount> p; for (int i = 0; i < kMouCount; ++i) p[(size_t) i] = livePlain(ctx, fx(FxMouth, i)); return p; }
void fillSpectrum(Graphics& g, const Theme& t, const Spectrum& s, Rect plot, float floor) {
    Path p = s.outline(plot, 0.f, -72.f); p.lineTo(plot.getRight(), floor + 4.f); p.lineTo(plot.getX(), floor + 4.f); p.closeSubPath(); g.setColour(t.textDim.withMultipliedAlpha(0.22f)); g.fillPath(p);
}
// Lips, seen from the front: how wide and how open. From the way these sounds are made, not measured.
struct Lips { float wide, open; };
constexpr Lips kLips[ichor::kNumMouths] { { 0.78f, 0.03f }, { 0.34f, 0.24f }, { 0.58f, 0.34f }, { 0.46f, 0.48f }, { 0.56f, 0.70f }, { 0.76f, 0.92f }, { 0.92f, 0.76f }, { 0.92f, 0.52f }, { 0.94f, 0.34f }, { 1.f, 0.2f }, { 0.5f, 0.3f }, { 1.f, 0.4f } };
void paintLips(Graphics& g, Rect r, int shape, Colour c, float w, Colour hole) {
    const auto l = kLips[(size_t) jlimit(0, ichor::kNumMouths - 1, shape)]; const Pt m = r.getCentre(); const float a = r.getWidth() * 0.5f * l.wide, b = jmax(1.2f, r.getHeight() * 0.5f * l.open);
    Path p; p.startNewSubPath(m.x - a, m.y); p.cubicTo(m.x - a * 0.5f, m.y - b * 1.33f, m.x + a * 0.5f, m.y - b * 1.33f, m.x + a, m.y); p.cubicTo(m.x + a * 0.5f, m.y + b * 1.33f, m.x - a * 0.5f, m.y + b * 1.33f, m.x - a, m.y); p.closeSubPath();
    g.setColour(hole); g.fillPath(p); g.setColour(c); g.strokePath(p, pen(w));
    if (shape == ichor::kNumMouths - 1) { Graphics::ScopedSaveState s(g); g.reduceClipRegion(p); for (int i = -3; i <= 3; ++i) g.fillRect(Rect(m.x + (float) i * a * 0.28f - 0.5f, m.y - b, 1.f, 2 * b)); g.fillRect(Rect(m.x - a, m.y - 0.5f, 2 * a, 1.f)); }
}
} // namespace

// One place in the order: click for the list of shapes, wheel for the next one. Everything else (modulation, menus) is a ParamWidget's.
struct MouthShapes::Slot final : public ParamWidget {
    Slot(Ctx& c, int i, Colour t) : ParamWidget(c, fx(FxMouth, MouShape1 + i), t), at(i) { setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    bool showsValue() const override { return true; }
    void show(bool isIn, bool isNow, bool isOn) { if (isIn != in || isNow != now || isOn != on) { in = isIn; now = isNow; on = isOn; repaint(); } }
    void paint(Graphics& g) override {
        const auto& t = ctx.theme; const auto r = getLocalBounds().toFloat(); const int shape = jlimit(0, ichor::kNumMouths - 1, ichor::asInt(livePlain(ctx, index)));
        g.setColour(now ? t.raised : t.panel.withMultipliedAlpha(in ? 1.f : 0.5f)); g.fillRect(r);
        if (isHovered()) { g.setColour(t.text.withAlpha(0.07f)); g.fillRect(r); }
        const Colour tone = on ? tint : dimmed_(t, tint), ink = ! in ? t.textDim.withMultipliedAlpha(0.35f) : (now ? tone : t.text.withMultipliedAlpha(on ? 0.75f : 0.45f));
        const String name(ichor::mouthNames()[(size_t) shape]);
        if (r.getHeight() < 34.f) {                                   // a flat cell: lips beside the name
            auto row = r.reduced(4, 0); if (row.getWidth() > 56.f) paintLips(g, row.removeFromLeft(row.getWidth() * 0.4f).withSizeKeepingCentre(jmin(20.f, row.getWidth() * 0.5f), r.getHeight() * 0.62f), shape, ink, line(t, 1.2f), t.display);
            g.setColour(ink); detail::drawFit(g, name, row, t.font(jlimit(8.5f, 11.f, r.getHeight() * 0.5f), Weight::Medium), juce::Justification::centred);
        } else {
            auto low = r; const auto label = low.removeFromBottom(jmin(20.f, r.getHeight() * 0.34f)), number = low.removeFromTop(jmin(15.f, r.getHeight() * 0.22f)).reduced(6, 0);
            paintLips(g, low.withSizeKeepingCentre(jmin(low.getWidth() * 0.62f, low.getHeight() * 1.5f), low.getHeight() * 0.78f), shape, ink, line(t, now ? 2.2f : 1.5f), t.display);
            if (r.getHeight() > 70.f) { g.setColour(t.textDim.withMultipliedAlpha(in ? 0.8f : 0.3f)); detail::drawFit(g, String(at + 1), number.translated(0, 3), t.numberFont(10.f), juce::Justification::centredLeft); }
            g.setColour(ink); detail::drawFit(g, name, label, t.font(jlimit(9.f, 13.f, label.getHeight() * 0.7f), Weight::Medium), juce::Justification::centred);
        }
        if (now) { g.setColour(tone); g.fillRect(r.withHeight(2.f)); }
        paintRouteDots(g, r);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) { ParamWidget::mouseDown(e); return; }
        if (! e.mods.isLeftButtonDown()) return;
        if (at >= ichor::asInt(basePlain(ctx, fx(FxMouth, MouCount)))) ctx.proc.setParamPlain(fx(FxMouth, MouCount), (float) (at + 1));           // a shape beyond the end joins the order
        juce::PopupMenu m; m.addSectionHeader("Shape " + String(at + 1)); const int current = ichor::asInt(basePlain(ctx, index));
        detail::addChoiceItems(m, *this, index, current, [this](int v) { ctx.proc.setParamPlain(index, (float) v); });
        detail::showMenu(m, *this, current + 1);
    }
    void mouseDrag(const juce::MouseEvent&) override {}
    void mouseDoubleClick(const juce::MouseEvent&) override {}
    static Colour dimmed_(const Theme& t, Colour c) { return disp::dimmed(t, c); }
    const int at; bool in = true, now = false, on = false;
};

MouthShapes::MouthShapes(Ctx& c, Colour t) : ctx(c) {
    for (int i = 0; i < ichor::kMouthSlots; ++i) { slots.push_back(std::make_unique<Slot>(c, i, t)); addAndMakeVisible(*slots.back()); }
    ctx.clock.add(this);
}
MouthShapes::~MouthShapes() { ctx.clock.remove(this); }
void MouthShapes::resized() {                                             // one row, or two where the cells would get narrow
    const int n = (int) slots.size(), rows = getWidth() / n < 42 && getHeight() >= 34 ? 2 : 1, per = n / rows, gap = getWidth() / per > 60 ? 4 : 2;
    for (int i = 0; i < n; ++i) {
        const int c = i % per, r = i / per, x0 = c * (getWidth() + gap) / per, x1 = (c + 1) * (getWidth() + gap) / per - gap, y0 = r * (getHeight() + gap) / rows, y1 = (r + 1) * (getHeight() + gap) / rows - gap;
        slots[(size_t) i]->setBounds(x0, y0, x1 - x0, y1 - y0);
    }
}
ichor::MouthPlace MouthShapes::place(Ctx& ctx, const std::array<float, kMouCount>& p) {
    if (ichor::asInt(p[MouClock]) == 0) return ichor::mouthPlace(p.data(), {});
    const int packed = telemetry(ctx).mouthPlace.load(std::memory_order_relaxed); return { packed & 7, packed >> 3 & 7, (float) (packed >> 6) / 255.f };
}
void MouthShapes::frame() {
    if (! onPage(*this)) return;
    const auto p = livePlains(ctx); const auto q = place(ctx, p); const int count = jlimit(1, ichor::kMouthSlots, ichor::asInt(p[MouCount])), now = q.blend >= 0.5f ? q.to : q.from; const bool on = isOn(ctx, fx(FxMouth, MouOn));
    for (int i = 0; i < (int) slots.size(); ++i) slots[(size_t) i]->show(i < count, i < count && i == now, on);
}

struct MouthView::Impl { Spectrum spectrum; std::array<float, kMouCount> p {}; ichor::MouthPlace place; bool on = false; };
MouthView::MouthView(Ctx& c, Colour t) : ctx(c), tint(t), shapes(c, t), impl(std::make_unique<Impl>()) { impl->p = livePlains(ctx); addAndMakeVisible(shapes); ctx.clock.add(this); }
MouthView::~MouthView() { ctx.clock.remove(this); }
void MouthView::resized() { shapes.setBounds(getLocalBounds().removeFromBottom(jlimit(38, 112, getHeight() * 3 / 10))); }
void MouthView::frame() {
    auto& m = *impl; if (! onPage(*this)) return;
    const auto p = livePlains(ctx); const bool moved = m.spectrum.update(telemetry(ctx), ctx.proc.getSampleRate()), on = isOn(ctx, fx(FxMouth, MouOn)); const auto q = MouthShapes::place(ctx, p);
    if (! moved && p == m.p && on == m.on && q.from == m.place.from && q.to == m.place.to && juce::approximatelyEqual(q.blend, m.place.blend)) return;
    m.p = p; m.place = q; m.on = on; repaint();
}
void MouthView::paint(Graphics& g) {
    const auto& m = *impl; const auto& t = ctx.theme; const auto area = getLocalBounds().toFloat().withBottom((float) shapes.getY() - 6.f);
    if (tooSmall(g, t, area)) return;
    const Colour c = m.on ? tint : dimmed(t, tint); const Screen clip(g, t, area); const auto plot = plotIn(area, 0, 6, 0, 4); paintFrequencyGrid(g, t, plot);
    fillSpectrum(g, t, m.spectrum, plot, area.getBottom());
    Path curve; const double sr = ctx.proc.getSampleRate() > 0 ? ctx.proc.getSampleRate() : 48000;
    for (float x = 0; x <= plot.getWidth(); x += 1.5f) { const float hz = xToHz(plot.getX() + x, plot), y = juce::jmap(jlimit(-42.f, 40.f, ichor::mouthDb(m.p.data(), m.place, hz, sr)), -40.f, 38.f, plot.getBottom(), plot.getY()); x <= 0 ? curve.startNewSubPath(plot.getX(), y) : curve.lineTo(plot.getX() + x, y); }
    Path fill(curve); fill.lineTo(plot.getRight(), area.getBottom()); fill.lineTo(plot.getX(), area.getBottom()); fill.closeSubPath();
    g.setColour(c.withMultipliedAlpha(0.14f)); g.fillPath(fill); g.setColour(c); g.strokePath(curve, pen(line(t, 1.8f)));
}

// ================================================================ GrindView
struct GrindView::Impl {
    Spectrum spectrum; std::array<float, 5> shown {}; int grabbed = -1; Gesture a, b; float x0 = 0, y0 = 0;
    static float octaves(float hz) { return std::log2(hz); }
};
GrindView::GrindView(Ctx& c, Colour t) : ctx(c), tint(t), impl(std::make_unique<Impl>()) { ctx.clock.add(this); }
GrindView::~GrindView() { ctx.clock.remove(this); }
namespace {
// Where the filters stand right now, or by their knobs alone. The second exists only if all three stages are in use.
struct Between { int kind; float res, hz[2]; int filters; bool on; };
Between between(Ctx& ctx, bool live) {
    auto v = [&](int p) { return live ? livePlain(ctx, fx(FxGrind, p)) : basePlain(ctx, fx(FxGrind, p)); }; int used = 0; for (int s = 0; s < kGrindStages; ++s) used += v(GriType1 + 2 * s) > 0.5f;
    const float f = v(GriFreq); return { ichor::asInt(v(GriFilt)), v(GriRes), { f, jlimit(30.f, 16000.f, f * std::exp2(v(GriSpread) / 12.f)) }, jmax(0, used - 1), v(GriOn) >= 0.5f };
}
float filterDb(int kind, float res, float centre, float hz) {
    const auto s = ichor::grindFilter(kind, res); const std::complex<float> j(0, hz / centre), d = 1.f / (j * j + s.k * j + 1.f); return ichor::gainToDb(std::abs(s.m0 + (s.m1 * j + s.m2) * d));
}
} // namespace
void GrindView::frame() {
    auto& m = *impl; if (! onPage(*this)) return;
    const auto b = between(ctx, true); const std::array<float, 5> now { (float) b.kind + 100.f * (float) b.filters + (b.on ? 1000.f : 0.f), b.res, b.hz[0], b.hz[1], 0 };
    if (! m.spectrum.update(telemetry(ctx), ctx.proc.getSampleRate()) && now == m.shown) return;
    m.shown = now; repaint();
}
void GrindView::paint(Graphics& g) {
    const auto& m = *impl; const auto& t = ctx.theme; const auto all = getLocalBounds().toFloat();
    if (tooSmall(g, t, all)) return;
    const auto live = between(ctx, true), knobs = between(ctx, false); const Colour c = live.on && live.filters > 0 ? tint : dimmed(t, tint);
    const Screen clip(g, t, all); const auto plot = plotIn(all, 0, 8, 0, 6); paintFrequencyGrid(g, t, plot);
    fillSpectrum(g, t, m.spectrum, plot, all.getBottom());
    const float keep = hzToX(livePlain(ctx, fx(FxGrind, GriKeep)), plot); g.setColour(t.textDim.withMultipliedAlpha(0.12f)); g.fillRect(plot.withRight(keep)); g.setColour(t.textDim.withMultipliedAlpha(0.6f)); g.fillRect(Rect(keep, all.getY(), 1.f, all.getHeight()));
    if (plot.getHeight() > 100.f) { g.setColour(t.textDim); detail::drawFit(g, "stays clean", { plot.getX() + 6, plot.getBottom() - 20, jmax(10.f, keep - plot.getX() - 10), 14 }, t.font(11.f, Weight::Regular), juce::Justification::centredLeft); }
    const auto y = [&](float db) { return juce::jmap(jlimit(-40.f, 30.f, db), -36.f, 28.f, plot.getBottom(), plot.getY()); };
    for (int k = jmax(1, live.filters); --k >= 0;) {
        const Colour ink = k == 0 ? c : mix(c, t.text, 0.55f); Path curve;
        for (float x = 0; x <= plot.getWidth(); x += 1.5f) { const float v = y(filterDb(live.kind, live.res, live.hz[k], xToHz(plot.getX() + x, plot))); x <= 0 ? curve.startNewSubPath(plot.getX(), v) : curve.lineTo(plot.getX() + x, v); }
        if (k == 0) { Path fill(curve); fill.lineTo(plot.getRight(), all.getBottom()); fill.lineTo(plot.getX(), all.getBottom()); fill.closeSubPath(); g.setColour(ink.withMultipliedAlpha(0.13f)); g.fillPath(fill); }
        g.setColour(ink.withMultipliedAlpha(k == 0 ? 1.f : 0.7f)); g.strokePath(curve, pen(line(t, k == 0 ? 1.9f : 1.3f)));
        const Pt at(hzToX(knobs.hz[k], plot), y(filterDb(knobs.kind, knobs.res, knobs.hz[k], knobs.hz[k]))); paintHandle(g, t, at, k == 0 ? 6.f : 4.5f, ink, m.grabbed == k);
        if (plot.getHeight() > 100.f) { g.setColour(ink); detail::drawFit(g, k == 0 ? "1 > 2" : "2 > 3", { at.x + 9, at.y - 17, 50, 14 }, t.numberFont(10.f), juce::Justification::centredLeft); }
    }
}
void GrindView::mouseDown(const juce::MouseEvent& e) {
    auto& m = *impl; const auto plot = plotIn(getLocalBounds().toFloat(), 0, 8, 0, 6); const auto b = between(ctx, false);
    if (e.getNumberOfClicks() == 2) { resetParam(ctx, fx(FxGrind, GriFreq)); resetParam(ctx, fx(FxGrind, GriSpread)); return; }
    const float d0 = std::abs(hzToX(b.hz[0], plot) - e.position.x), d1 = std::abs(hzToX(b.hz[1], plot) - e.position.x);
    m.grabbed = b.filters > 1 && d1 < d0 ? 1 : 0; m.x0 = baseNorm(ctx, fx(FxGrind, m.grabbed == 0 ? GriFreq : GriSpread)); m.y0 = baseNorm(ctx, fx(FxGrind, GriRes));
    m.a.begin(ctx.proc.param(fx(FxGrind, m.grabbed == 0 ? GriFreq : GriSpread))); m.b.begin(ctx.proc.param(fx(FxGrind, GriRes))); repaint();
}
void GrindView::mouseDrag(const juce::MouseEvent& e) {
    auto& m = *impl; if (m.grabbed < 0) return;
    const auto plot = plotIn(getLocalBounds().toFloat(), 0, 8, 0, 6); const float octaves = (float) e.getDistanceFromDragStartX() / plot.getWidth() * std::log2(kHighHz / kLowHz) * fine(e);
    m.a.set(m.x0 + octaves / (m.grabbed == 0 ? std::log2(12000.f / 60.f) : 4.f)); m.b.set(m.y0 - (float) e.getDistanceFromDragStartY() / plot.getHeight() * fine(e)); repaint();
}
void GrindView::mouseUp(const juce::MouseEvent&) { impl->a.end(); impl->b.end(); impl->grabbed = -1; repaint(); }

} // namespace ui
