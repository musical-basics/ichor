#include "DisplaysUtil.h"
#include <bitset>

namespace ui {

using namespace disp;
using namespace ichor::P;

// ================================================================ EqView
struct EqView::Impl {
    using Values = std::array<float, kEqCount>;
    struct Band { int type, freq, gain, q, cutType; const char* name; };                  // cutType: type value without a gain, -1 if none
    static constexpr Band bands[3] { { EqLowType, EqLowFreq, EqLowGain, EqLowQ, 2, "L" }, { -1, EqMidFreq, EqMidGain, EqMidQ, -1, "M" }, { EqHighType, EqHighFreq, EqHighGain, EqHighQ, 2, "H" } };
    static constexpr float kRange = 27.f;

    Values base {}, live {};
    int sound = 0;                                 // older sounds have an older equalizer, and are drawn as they are
    bool on = false, modulated = false, dirty = true, known = false;
    Path baseLine, liveLine; Rect shape;
    Spectrum spectrum;
    SharedShades shades;
    int hover = -1, drag = -1;
    Gesture x, y; Pt raw, last;

    bool cut(int b) const { return bands[b].cutType >= 0 && ichor::asInt(base[(size_t) bands[b].type]) == bands[b].cutType; }
    int vertical(int b) const { return cut(b) ? bands[b].q : bands[b].gain; }              // what dragging up and down changes
    static float yOf(float db, Rect r) { return juce::jmap(db, kRange, -kRange, r.getY(), r.getBottom()); }
    Pt node(int b, Rect r) const {
        const float up = cut(b) ? 0.f : base[(size_t) bands[b].gain];
        return { within(r.getX() + 8.f, r.getRight() - 8.f, hzToX(base[(size_t) bands[b].freq], r)), within(r.getY() + 8.f, r.getBottom() - 8.f, yOf(up, r)) };
    }
    int hit(Pt p, Rect r) const {
        int best = -1; float d = 18.f;
        for (int b = 0; b < 3; ++b) if (const float k = p.getDistanceFrom(node(b, r)); k < d) { d = k; best = b; }
        return best;
    }
    static Path curve(const Values& v, Rect r, double sr, int sound) {
        const ichor::EqCurve eq(v.data(), sr, sound);
        const int n = jlimit(40, 700, (int) (r.getWidth() * 0.75f));
        Path p; p.preallocateSpace(n * 3 + 8);
        for (int i = 0; i < n; ++i) {
            const float x = r.getX() + r.getWidth() * (float) i / (float) (n - 1);
            const float y = jlimit(r.getY() - 4.f, r.getBottom() + 4.f, yOf(eq.db(xToHz(x, r)), r));
            i == 0 ? p.startNewSubPath(x, y) : p.lineTo(x, y);
        }
        return p;
    }
};

EqView::EqView(Ctx& c) : ctx(c), impl(std::make_unique<Impl>()) { frame(); ctx.clock.add(this); }
EqView::~EqView() { ctx.clock.remove(this); }

void EqView::frame() {
    if (! onPage(*this)) return;
    auto& m = *impl;
    Impl::Values base, live; float moved = 0, apart = 0;
    for (size_t i = 0; i < (size_t) kEqCount; ++i) {
        const int p = fx(FxEq, (int) i);
        base[i] = basePlain(ctx, p); live[i] = livePlain(ctx, p);
        const float scale = 1.f / jmax(1e-3f, std::abs(base[i]) + 0.1f);
        moved = jmax(moved, std::abs(base[i] - m.base[i]) * scale, std::abs(live[i] - m.live[i]) * scale);
        apart = jmax(apart, std::abs(live[i] - base[i]) * scale);
    }
    const bool on = isOn(ctx, fx(FxEq, FxOn)), modulated = apart > 0.002f;
    bool change = on != m.on || modulated != m.modulated;
    if (const int sound = ctx.proc.soundVersion(); sound != m.sound) { m.sound = sound; m.dirty = change = true; }
    if (moved > 0.0015f || modulated != m.modulated) { m.base = base; m.live = live; m.dirty = change = true; }
    m.on = on; m.modulated = modulated; m.known = true;
    if (m.spectrum.update(telemetry(ctx), ctx.proc.getSampleRate())) change = true;
    if (change) repaint();
}

void EqView::paint(Graphics& g) {
    auto& m = *impl;
    if (! m.known) frame();
    const auto& t = ctx.theme;
    const auto all = getLocalBounds().toFloat(), r = all.reduced(2.f);
    if (tooSmall(g, t, all)) return;
    const Colour c = m.on ? t.fx : dimmed(t, t.fx);
    const bool large = all.getHeight() > 140.f;
    if (m.dirty || m.shape != r) {
        const double sr = ctx.proc.getSampleRate() > 1000 ? ctx.proc.getSampleRate() : 48000.0;
        m.baseLine = Impl::curve(m.base, r, sr, m.sound);
        m.liveLine = m.modulated ? Impl::curve(m.live, r, sr, m.sound) : Path();
        m.shape = r; m.dirty = false;
    }
    {
        const Screen clip(g, t, all);
        paintFrequencyGrid(g, t, r);
        for (const float db : { 24.f, 12.f, 0.f, -12.f, -24.f }) {
            if (db != 0.f && r.getHeight() < 70.f) continue;
            g.setColour(t.grid.withMultipliedAlpha(db == 0.f ? 1.f : 0.5f)); g.fillRect(Rect(r.getX(), Impl::yOf(db, r) - 0.5f, r.getWidth(), 1.f));
            if (r.getHeight() < 130.f || r.getWidth() < 240.f || db == 24.f || db == -24.f) continue;
            g.setFont(t.numberFont(9.f)); g.setColour(t.textDim.withMultipliedAlpha(0.8f));
            g.drawText(db > 0 ? "+" + String((int) db) : String((int) db), Rect(r.getX() + 5.f, Impl::yOf(db, r) - 12.f, 30.f, 11.f), juce::Justification::centredLeft, false);
        }
        Path s = m.spectrum.outline(r, 6.f, -84.f);
        s.lineTo(r.getRight(), r.getBottom() + 4.f); s.lineTo(r.getX(), r.getBottom() + 4.f); s.closeSubPath();
        m.shades->fill(g, *this, s, Shades::ramp(t.textDim.withAlpha(0.34f), r.getY(), t.textDim.withAlpha(0.10f), r.getBottom()));

        Path f(m.baseLine); f.lineTo(r.getRight(), Impl::yOf(0, r)); f.lineTo(r.getX(), Impl::yOf(0, r)); f.closeSubPath();
        g.setColour(c.withMultipliedAlpha(0.18f)); g.fillPath(f);
        if (m.modulated) { g.setColour(mix(c, t.text, 0.25f).withMultipliedAlpha(0.6f)); strokeSheer(g, m.liveLine, line(t, 1.2f)); }
        g.setColour(c); g.strokePath(m.baseLine, pen(line(t, large ? 2.2f : 1.7f)));
        const float size = large ? 7.5f : 5.f;
        for (int b = 0; b < 3; ++b) {
            const Pt p = m.node(b, r);
            const bool hot = b == (m.drag >= 0 ? m.drag : m.hover);
            paintHandle(g, t, p, size, c, hot);
            if (! large) continue;
            g.setFont(t.font(10.f, Weight::Bold)); g.setColour(t.display);
            g.drawText(Impl::bands[b].name, Rect(p.x - 8.f, p.y - 8.f, 16.f, 16.f), juce::Justification::centred, false);
        }
    }
    if (m.drag >= 0) {
        const auto& b = Impl::bands[m.drag];
        const int v = m.vertical(m.drag);
        paintReadout(g, t, valueText(ctx, fx(FxEq, b.freq)) + "   " + (v == b.q ? "Q " : "") + valueText(ctx, fx(FxEq, v)), m.node(m.drag, r), all);
    }
}

void EqView::mouseMove(const juce::MouseEvent& e) {
    const int h = impl->hit(e.position, plotIn(getLocalBounds().toFloat(), 2.f, 2.f, 2.f, 2.f));
    if (h == impl->hover) return;
    impl->hover = h;
    setMouseCursor(h >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    repaint();
}
void EqView::mouseExit(const juce::MouseEvent&) { if (impl->hover >= 0) { impl->hover = -1; repaint(); } }

void EqView::mouseDown(const juce::MouseEvent& e) {
    auto& m = *impl;
    if (e.mods.isPopupMenu()) return;
    m.drag = m.hit(e.position, plotIn(getLocalBounds().toFloat(), 2.f, 2.f, 2.f, 2.f));
    if (m.drag < 0) return;
    const auto& b = Impl::bands[m.drag];
    const int px = fx(FxEq, b.freq), py = fx(FxEq, m.vertical(m.drag));
    if (e.getNumberOfClicks() == 2) { resetParam(ctx, px); resetParam(ctx, py); m.drag = -1; frame(); return; }
    m.raw = { baseNorm(ctx, px), baseNorm(ctx, py) }; m.last = e.position;
    m.x.begin(ctx.proc.param(px)); m.y.begin(ctx.proc.param(py));
    repaint();
}
void EqView::mouseDrag(const juce::MouseEvent& e) {
    auto& m = *impl;
    if (m.drag < 0) return;
    const auto d = (e.position - m.last) * fine(e); m.last = e.position;
    const float h = (float) jmax(1, getHeight()) - 4.f;
    m.raw += Pt(d.x / (float) jmax(1, getWidth() - 4), -d.y / (m.cut(m.drag) ? h : h * 48.f / (2 * Impl::kRange)));       // +-24 dB in a +-27 dB graph
    m.x.set(m.raw.x); m.y.set(m.raw.y);
    frame(); repaint();
}
void EqView::mouseUp(const juce::MouseEvent&) { impl->x.end(); impl->y.end(); impl->drag = -1; repaint(); }
void EqView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    const int b = impl->hit(e.position, plotIn(getLocalBounds().toFloat(), 2.f, 2.f, 2.f, 2.f));
    if (b < 0 || impl->drag >= 0) return;
    const int q = fx(FxEq, Impl::bands[b].q);
    setOnce(ctx, q, baseNorm(ctx, q) + wheelStep(e, w));
    frame();
}

// ================================================================ ScopeView
struct ScopeView::Impl {
    Spectrum spectrum;
    SharedShades shades;
    std::vector<float> trace, audio, smooth;                 // trace: the samples on screen
    float gain = 1; uint32_t lastWrite = 0; int stale = 0; bool silent = true;

    // Picks a stretch that starts on a rising zero crossing and looks most like the previous one, so chords stand still too.
    bool update(const ichor::Engine::Telemetry& t, double sampleRate) {
        const double sr = sampleRate > 1000 ? sampleRate : 48000;
        const uint32_t write = t.scopeWrite.load(std::memory_order_acquire);
        if (write == lastWrite) {
            if (silent || ++stale < 10) return false;
            std::fill(trace.begin(), trace.end(), 0.f); silent = true;     // the host stopped calling us
            return true;
        }
        lastWrite = write; stale = 0;
        const int window = jlimit(512, 2600, (int) (0.025 * sr)), search = jmin(window * 2, 7200 - window), total = window + search;
        constexpr uint32_t mask = ichor::Engine::Telemetry::kScope - 1;
        audio.resize((size_t) total); smooth.resize((size_t) total);
        float peak = 0;
        for (int i = 0; i < total; ++i) {
            const auto k = (size_t) ((write - (uint32_t) total + (uint32_t) i) & mask);
            audio[(size_t) i] = 0.5f * (t.scopeL[k].load(std::memory_order_relaxed) + t.scopeR[k].load(std::memory_order_relaxed));
            peak = jmax(peak, std::abs(audio[(size_t) i]));
        }
        const bool fresh = (int) trace.size() != window;
        if (fresh) trace.assign((size_t) window, 0.f);
        if (peak < 1e-5f) { if (silent && ! fresh) return false; std::fill(trace.begin(), trace.end(), 0.f); silent = true; return true; }

        const float a = 1.f - std::exp(-juce::MathConstants<float>::twoPi * 500.f / (float) sr);
        float s1 = 0, s2 = 0;
        for (size_t i = 0; i < (size_t) total; ++i) { s1 += (audio[i] - s1) * a; smooth[i] = s1; }
        for (size_t i = (size_t) total; i-- > 0;) { s2 += (smooth[i] - s2) * a; smooth[i] = s2; }       // backwards too, so the trigger is not late
        int start = search; float best = 1e30f;
        const float quiet = peak * 0.02f; bool armed = false;
        for (int i = 1; i < search; ++i) {
            if (smooth[(size_t) i] < -quiet) armed = true;
            if (! armed || smooth[(size_t) i] < 0) continue;
            armed = false;
            float diff = 0;
            for (int k = 0; k < window; k += 7) { const float d = audio[(size_t) (i + k)] - trace[(size_t) k]; diff += d * d; }
            if (silent) diff = (float) (search - i);                       // nothing to match yet: take the newest
            if (diff < best) { best = diff; start = i; }
        }
        std::copy(audio.begin() + start, audio.begin() + start + window, trace.begin());
        const float goal = jlimit(1.f, 5.f, 0.85f / peak);                 // lifts quiet sounds, still shows fades
        gain = silent ? goal : gain + (goal - gain) * (goal < gain ? 0.5f : 0.05f);
        silent = false;
        return true;
    }
};

ScopeView::ScopeView(Ctx& c, Mode md, Colour col) : ctx(c), mode(md), colour(col), impl(std::make_unique<Impl>()) {
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    ctx.clock.add(this);
}
ScopeView::~ScopeView() { ctx.clock.remove(this); }

void ScopeView::frame() {
    if (! onPage(*this)) return;
    const double sr = ctx.proc.getSampleRate();
    if (mode == Mode::Wave ? impl->update(telemetry(ctx), sr) : impl->spectrum.update(telemetry(ctx), sr)) repaint();
}

namespace {
// A dense trace as one simple outline. Stroking it instead gives a shape that crosses itself at every sample, which is many times slower to fill.
class Band {
public:
    Band(float left, float width) : x0(left), lo((size_t) jmax(2, (int) std::ceil(width / kStep) + 1), 1e6f), hi(lo.size(), -1e6f) {}
    void add(Pt a, Pt b) {                                                  // from left to right
        const float from = (a.x - x0) / kStep, to = jmax(from + 1e-4f, (b.x - x0) / kStep);
        const int last = (int) lo.size() - 1;
        for (int c = jlimit(0, last, (int) std::floor(from + 0.5f)); c <= jlimit(0, last, (int) std::floor(to + 0.5f)); ++c)
            for (const float edge : { (float) c - 0.5f, (float) c + 0.5f }) {
                const float v = a.y + (b.y - a.y) * jlimit(0.f, 1.f, (edge - from) / (to - from));
                lo[(size_t) c] = jmin(lo[(size_t) c], v); hi[(size_t) c] = jmax(hi[(size_t) c], v);
            }
    }
    Path outline(float radius) const {                                      // everything within `radius` of the trace
        const int size = (int) lo.size(), reach = (int) (radius / kStep);
        std::vector<float> top(lo.size(), 1e6f), bottom(lo.size(), -1e6f);
        for (int d = -reach; d <= reach; ++d) {
            const float x = (float) d * kStep, grow = std::sqrt(jmax(0.f, radius * radius - x * x));
            for (int c = jmax(0, -d); c < jmin(size, size - d); ++c) {
                top[(size_t) c] = jmin(top[(size_t) c], lo[(size_t) (c + d)] - grow); bottom[(size_t) c] = jmax(bottom[(size_t) c], hi[(size_t) (c + d)] + grow);
            }
        }
        Path p; p.preallocateSpace(size * 6 + 8);
        p.startNewSubPath(x0, top[0]);
        for (int c = 1; c < size; ++c) p.lineTo(x0 + (float) c * kStep, top[(size_t) c]);
        for (int c = size - 1; c >= 0; --c) p.lineTo(x0 + (float) c * kStep, bottom[(size_t) c]);
        p.closeSubPath();
        return p;
    }
private:
    static constexpr float kStep = 0.5f;
    float x0; std::vector<float> lo, hi;
};
}

void ScopeView::paint(Graphics& g) {
    auto& m = *impl;
    const auto& t = ctx.theme;
    const auto all = getLocalBounds().toFloat(), r = all.reduced(2.f);
    if (tooSmall(g, t, all)) return;
    const float w = line(t, all.getHeight() > 140.f ? 1.9f : 1.5f);
    const Screen clip(g, t, all);
    if (mode == Mode::Spectrum) {
        paintFrequencyGrid(g, t, r);
        Path p = m.spectrum.outline(r, 0.f, -84.f), f(p);
        f.lineTo(r.getRight(), r.getBottom() + 4.f); f.lineTo(r.getX(), r.getBottom() + 4.f); f.closeSubPath();
        m.shades->fill(g, *this, f, Shades::ramp(colour.withMultipliedAlpha(0.5f), r.getY(), colour.withMultipliedAlpha(0.06f), r.getBottom()));
        g.setColour(colour); g.strokePath(p, pen(w));
        return;
    }
    g.setColour(t.grid);
    g.fillRect(Rect(all.getX(), r.getCentreY() - 0.5f, all.getWidth(), 1.f));
    g.setColour(t.grid.withMultipliedAlpha(0.55f));
    for (int i = 1; i < 8; ++i) if (i % 2 == 0 || r.getWidth() > 260.f) g.fillRect(Rect(r.getX() + r.getWidth() * (float) i / 8.f - 0.5f, all.getY(), 1.f, all.getHeight()));

    const auto y = [&](float v) { return r.getCentreY() - jlimit(-1.f, 1.f, v * m.gain) * r.getHeight() * 0.47f; };
    const int n = m.silent ? 0 : (int) m.trace.size();
    Band band(r.getX(), r.getWidth());
    if (n < 2) band.add({ r.getX(), r.getCentreY() }, { r.getRight(), r.getCentreY() });
    else for (int i = 1; i < n; ++i) {
        const auto at = [&](int k) { return Pt(r.getX() + r.getWidth() * (float) k / (float) (n - 1), y(m.trace[(size_t) k])); };
        band.add(at(i - 1), at(i));
    }
    g.setColour(colour.withMultipliedAlpha(0.22f)); g.fillPath(band.outline(w * 0.5f + 1.5f));
    g.setColour(colour); g.fillPath(band.outline(w * 0.5f));
}

void ScopeView::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu()) return;
    mode = mode == Mode::Wave ? Mode::Spectrum : Mode::Wave;
    frame(); repaint();
}

// ================================================================ MeterView
namespace {
constexpr float kMeterLow = -54.f, kMeterHigh = 3.f;
float meterPos(float gain) { return jlimit(0.f, 1.f, (ichor::gainToDb(gain) - kMeterLow) / (kMeterHigh - kMeterLow)); }
}

MeterView::MeterView(Ctx& c, bool v) : ctx(c), vertical(v) { ctx.clock.add(this); }
MeterView::~MeterView() { ctx.clock.remove(this); }

void MeterView::frame() {
    if (! onPage(*this)) return;
    const auto& t = telemetry(ctx);
    const uint32_t write = t.scopeWrite.load(std::memory_order_relaxed);
    idle = write == lastWrite ? jmin(idle + 1, 100) : 0;                   // telemetry freezes when the host stops processing
    lastWrite = write;
    const bool dead = idle > 6;
    const float nl = meterPos(dead ? 0.f : t.peakL.load(std::memory_order_relaxed)), nr = meterPos(dead ? 0.f : t.peakR.load(std::memory_order_relaxed));
    auto fall = [](float now, float next) { return next >= now ? next : jmax(next, now - 0.045f); };
    auto hold = [](float level, float& at, int& wait) { if (level >= at) { at = level; wait = 36; } else if (wait > 0) --wait; else at = jmax(level, at - 0.02f); };
    const float l1 = fall(l, nl), r1 = fall(r, nr), gain = dead ? 1.f : t.limiterGain.load(std::memory_order_relaxed);
    const float lim1 = gain < lim ? gain : lim + (gain - lim) * 0.25f, h0 = holdL, h1 = holdR;
    hold(l1, holdL, waitL); hold(r1, holdR, waitR);
    const float px = 0.4f / (float) jmax(1, vertical ? getHeight() : getWidth());
    const bool change = std::abs(l1 - l) > px || std::abs(r1 - r) > px || std::abs(lim1 - lim) > 0.002f || h0 != holdL || h1 != holdR || ((l1 == 0) != (l == 0)) || ((r1 == 0) != (r == 0));
    if (! change) return;
    l = l1; r = r1; lim = lim1;
    repaint();
}

void MeterView::paint(Graphics& g) {
    const auto& t = ctx.theme;
    const auto all = getLocalBounds().toFloat();
    if (jmin(all.getWidth(), all.getHeight()) < 8.f || jmax(all.getWidth(), all.getHeight()) < 24.f) return;
    const Screen clip(g, t, all);
    const float across = vertical ? all.getWidth() : all.getHeight(), lampSize = jlimit(4.f, 8.f, across * 0.3f), gap = jlimit(1.f, 3.f, across * 0.08f);
    auto in = all.reduced(jlimit(2.f, 4.f, across * 0.14f));

    // limiter lamp at the loud end: brighter with more gain reduction
    const auto lamp = vertical ? in.removeFromTop(lampSize) : in.removeFromRight(lampSize);
    vertical ? in.removeFromTop(gap) : in.removeFromRight(gap);
    const float cut = -ichor::gainToDb(jlimit(1e-3f, 1.f, lim));
    g.setColour(cut > 0.05f ? t.warn.withAlpha(jlimit(0.f, 1.f, 0.45f + cut * 0.12f)) : t.grid);
    g.fillRoundedRectangle(lamp, jmin(2.f, lampSize * 0.4f));

    const Colour low = t.accent, high = t.warn;
    const float zero = meterPos(1.f), warm = meterPos(ichor::dbToGain(-14.f));
    juce::ColourGradient shade = vertical ? juce::ColourGradient(low, 0, in.getBottom(), high, 0, in.getY(), false) : juce::ColourGradient(low, in.getX(), 0, high, in.getRight(), 0, false);
    shade.addColour(warm, low); shade.addColour(zero, mix(low, high, 0.9f));
    for (int c = 0; c < 2; ++c) {
        const float size = ((vertical ? in.getWidth() : in.getHeight()) - gap) * 0.5f, level = c == 0 ? l : r, peak = c == 0 ? holdL : holdR;
        const auto lane = vertical ? Rect(in.getX() + (float) c * (size + gap), in.getY(), size, in.getHeight()) : Rect(in.getX(), in.getY() + (float) c * (size + gap), in.getWidth(), size);
        const float corner = jmin(2.f, size * 0.4f);
        g.setColour(t.grid); g.fillRoundedRectangle(lane, corner);
        if (level > 0) { g.setGradientFill(shade); g.fillRoundedRectangle(vertical ? lane.withTop(lane.getBottom() - level * lane.getHeight()) : lane.withWidth(level * lane.getWidth()), corner); }
        if (peak > 0.004f) {
            g.setColour(peak >= zero ? t.warn : t.text);
            g.fillRect(vertical ? Rect(lane.getX(), lane.getBottom() - peak * lane.getHeight() - 0.5f, size, 1.5f).constrainedWithin(lane)
                                : Rect(lane.getX() + peak * lane.getWidth() - 1.f, lane.getY(), 1.5f, size).constrainedWithin(lane));
        }
    }
    g.setColour(t.text.withAlpha(0.30f));                                 // 0 dB
    if (vertical) g.fillRect(Rect(in.getX(), in.getBottom() - zero * in.getHeight() - 0.5f, in.getWidth(), 1.f));
    else g.fillRect(Rect(in.getX() + zero * in.getWidth() - 0.5f, in.getY(), 1.f, in.getHeight()));
}

// ================================================================ KeyboardStrip
namespace {

constexpr int kWhiteNotes[7] { 0, 2, 4, 5, 7, 9, 11 };
constexpr int kNumWhite = 75;                                            // MIDI 0..127
bool isBlack(int note) { const int n = note % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }

class Keys final : public juce::Component {
public:
    explicit Keys(Ctx& c) : ctx(c) { setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    ~Keys() override { play(-1, 0); }

    void frame() {
        std::bitset<128> now;
        for (int n = lowest(); n <= highest(); ++n) now[(size_t) n] = ctx.proc.keyboard().isNoteOnForChannels(0xffff, n);
        if (now == down) return;
        for (int n = lowest(); n <= highest(); ++n) if (now[(size_t) n] != down[(size_t) n]) repaint(key(n).expanded(2.f, 0).getSmallestIntegerContainer());
        down = now;
    }
    void resized() override {
        count = jlimit(7, 52, juce::roundToInt((float) getWidth() / jlimit(13.f, 27.f, (float) getHeight() * 0.22f)));
        place();
    }
    void paint(Graphics& g) override {
        if (getWidth() < 40 || getHeight() < 12) return;
        const auto& t = ctx.theme;
        const auto [dark, light] = std::minmax({ t.text, t.bg, t.panel, t.raised, t.display }, [](Colour a, Colour b) { return a.getPerceivedBrightness() < b.getPerceivedBrightness(); });
        const bool night = t.bg.getPerceivedBrightness() < 0.5f;
        const Colour ivory = mix(light, dark, night ? 0.16f : 0.02f), ebony = mix(dark, light, night ? 0.05f : 0.10f), hit = t.accent;
        const float corner = jlimit(0.f, 4.f, t.corner * 0.6f);
        g.setColour(night ? dark : mix(ivory, dark, 0.38f)); g.fillRect(getLocalBounds());        // gaps between the keys
        for (int pass = 0; pass < 2; ++pass)
            for (int n = lowest(); n <= highest(); ++n) {
                if (isBlack(n) != (pass == 1)) continue;
                const auto k = key(n);
                if (! g.clipRegionIntersects(k.expanded(1.f).getSmallestIntegerContainer())) continue;
                const bool on = down[(size_t) n];
                Path p;
                if (pass == 0) {
                    p.addRoundedRectangle(k.getX() + 0.5f, k.getY(), k.getWidth() - 1.f, k.getHeight(), corner, corner, false, false, true, true);
                    const Colour face = on ? mix(ivory, hit, 0.75f) : ivory;
                    g.setGradientFill(juce::ColourGradient::vertical(mix(face, dark, 0.13f), k.getY(), face, k.getY() + k.getHeight() * 0.25f));
                    g.fillPath(p);
                    g.setColour(mix(face, dark, on ? 0.10f : 0.22f)); g.fillRect(Rect(k.getX() + 0.5f + corner * 0.5f, k.getBottom() - (on ? 1.f : 2.5f), k.getWidth() - 1.f - corner, on ? 1.f : 1.5f));
                    if (n % 12 == 0 && k.getWidth() >= 11.f && k.getHeight() >= 36.f) {
                        g.setFont(t.numberFont(jlimit(9.5f, 10.5f, k.getWidth() * 0.55f)));
                        g.setColour(mix(face, dark, on ? 0.75f : 0.62f));
                        g.drawText("C" + String(n / 12 - 2), k.withTop(k.getBottom() - 16.f).withHeight(12.f).expanded(4.f, 0), juce::Justification::centred, false);
                    }
                } else {
                    g.setColour(dark.withAlpha(0.35f)); g.fillRect(k.withTrimmedTop(2.f).translated(1.2f, 1.5f));
                    p.addRoundedRectangle(k.getX(), k.getY(), k.getWidth(), k.getHeight(), corner * 0.7f, corner * 0.7f, false, false, true, true);
                    const Colour face = on ? mix(ebony, hit, 0.85f) : ebony;
                    g.setColour(face); g.fillPath(p);
                    const auto top = k.reduced(k.getWidth() * 0.16f, 0).withTrimmedBottom(k.getHeight() * (on ? 0.06f : 0.11f));
                    g.setColour(mix(face, light, on ? 0.18f : 0.13f)); g.fillRoundedRectangle(top.withTop(k.getY() - 2.f), corner * 0.5f);
                }
            }
    }
    void mouseDown(const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) { dragging = true; mouseDrag(e); } }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (! dragging) return;
        const Pt p(within(0.f, (float) getWidth() - 1.f, e.position.x), within(0.f, (float) getHeight() - 1.f, e.position.y));
        int note = -1;
        for (const bool black : { true, false }) for (int n = lowest(); n <= highest() && note < 0; ++n) if (isBlack(n) == black && key(n).contains(p)) note = n;
        if (note >= 0) play(note, jlimit(0.12f, 1.f, 0.2f + 0.85f * p.y / key(note).getHeight()));
    }
    void mouseUp(const juce::MouseEvent&) override { dragging = false; play(-1, 0); }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) override {        // scroll sideways through the octaves
        if (count >= kNumWhite || dragging) return;
        scroll += (std::abs(w.deltaX) > std::abs(w.deltaY) ? -w.deltaX : w.deltaY) * (w.isReversed ? -1.f : 1.f);
        if (std::abs(scroll) < 0.35f) return;
        shift = jlimit(-5, 5, shift + (scroll > 0 ? 1 : -1)); scroll = 0;
        place(); down.reset(); frame(); repaint();
    }
private:
    void place() {
        const int centred = (int) std::floor(((float) (5 * 7 + 3) - (float) count * 0.5f) / 7.f + 0.5f) * 7;      // whole octaves around middle C
        first = jlimit(0, kNumWhite - count, centred + shift * 7);
        while (shift != 0 && jlimit(0, kNumWhite - count, centred + (shift > 0 ? shift - 1 : shift + 1) * 7) == first) shift += shift > 0 ? -1 : 1;
    }
    int lowest() const { return 12 * (first / 7) + kWhiteNotes[first % 7]; }
    int highest() const { const int w = first + count - 1, n = 12 * (w / 7) + kWhiteNotes[w % 7]; return jmin(127, n); }
    Rect key(int note) const {
        static constexpr int white[12] { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
        static constexpr float lean[12] { 0, -0.10f, 0, 0.10f, 0, 0, -0.13f, 0, 0, 0, 0.13f, 0 };
        const float w = (float) getWidth() / (float) count, x = (float) (note / 12 * 7 + white[note % 12] - first) * w;
        if (! isBlack(note)) return { x, 0, w, (float) getHeight() };
        return { x + w * (1.f + lean[note % 12] - 0.3f), 0, w * 0.6f, (float) getHeight() * 0.62f };
    }
    void play(int note, float velocity) {
        if (note == held) return;
        auto& k = ctx.proc.keyboard();
        if (held >= 0) k.noteOff(1, held, 0.f);
        held = note;
        if (held >= 0) k.noteOn(1, held, velocity);
        if (getWidth() > 0) frame();
    }
    Ctx& ctx;
    std::bitset<128> down;
    int count = 7, first = 35, shift = 0, held = -1; float scroll = 0; bool dragging = false;
};

class Wheel final : public juce::Component, public juce::SettableTooltipClient {
public:
    Wheel(Ctx& c, bool isPitch) : ctx(c), pitch(isPitch) {
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        setTooltip(pitch ? "Pitch wheel" : "Mod wheel");
    }
    ~Wheel() override { if (pitch && state != Follow) ctx.proc.uiPitchBend(0); }      // never leave the synth bent

    void frame() {
        float next = value;
        if (state == Spring) {
            next = std::abs(value) < 0.03f ? 0.f : value * 0.4f;
            ctx.proc.uiPitchBend(next);
            if (next == 0.f) { state = Settle; wait = 6; }
        } else if (state != Hold) {
            // Afterwards the wheel shows what the engine has, so hardware moves are visible. Give our last move time to arrive.
            const float live = telemetry(ctx).source[(size_t) (pitch ? ichor::SrcPitchBend : ichor::SrcModWheel)].load(std::memory_order_relaxed);
            if (state == Settle && (--wait <= 0 || std::abs(live - value) < 0.01f)) state = Follow;
            if (state == Follow) next = live;
        }
        show(next);
    }
    void paint(Graphics& g) override {
        const auto& t = ctx.theme;
        const auto all = getLocalBounds().toFloat();
        if (all.getWidth() < 8.f || all.getHeight() < 16.f) return;
        t.paintDisplay(g, all);
        const auto r = all.reduced(jlimit(2.f, 4.f, all.getWidth() * 0.14f));
        const float corner = jmin(t.corner * 0.7f, r.getWidth() * 0.3f);
        {
            const Graphics::ScopedSaveState s(g);
            Path body; body.addRoundedRectangle(r, corner); g.reduceClipRegion(body);
            const bool night = t.bg.getPerceivedBrightness() < 0.5f;
            const Colour edge = night ? mix(t.raised, t.bg, 0.65f) : mix(t.raised, t.text, 0.24f);
            juce::ColourGradient round = juce::ColourGradient::vertical(edge, r.getY(), edge, r.getBottom());
            round.addColour(0.5, night ? mix(t.raised, t.text, 0.10f) : t.raised);
            g.setGradientFill(round); g.fillRect(r);
            // ridges wrap around the cylinder and turn with the value
            const float turn = (pitch ? value : value * 2.f - 1.f) * 0.95f;
            g.setColour(night ? t.bg.withAlpha(0.55f) : t.text.withAlpha(0.22f));
            for (int i = -14; i <= 14; ++i) {
                const float a = (float) i * 0.22f + turn;
                if (std::abs(a) < 1.5f) g.fillRect(Rect(r.getX(), r.getCentreY() - std::sin(a) * r.getHeight() * 0.5f - 0.5f, r.getWidth(), jmax(0.6f, 1.5f * std::cos(a))));
            }
            const float y = r.getCentreY() - std::sin(turn) * r.getHeight() * 0.5f;
            g.setColour(state == Hold || isMouseOver() ? mix(t.accent, t.text, 0.3f) : t.accent);
            g.fillRoundedRectangle(r.getX() + 1.f, y - 1.75f, r.getWidth() - 2.f, 3.5f, 1.5f);
        }
        if (pitch) {                                                                     // centre marks
            g.setColour(t.textDim);
            g.fillRect(Rect(all.getX(), all.getCentreY() - 0.5f, r.getX() - all.getX(), 1.f)); g.fillRect(Rect(r.getRight(), all.getCentreY() - 0.5f, all.getRight() - r.getRight(), 1.f));
        }
    }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) return;
        state = Hold; raw = value; lastY = e.position.y;
        if (! pitch && e.getNumberOfClicks() == 2) { raw = 0; send(0); }
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (state != Hold) return;
        raw += (lastY - e.position.y) * fine(e) * (pitch ? 2.2f : 1.1f) / (float) jmax(1, getHeight()); lastY = e.position.y;
        send(jlimit(pitch ? -1.f : 0.f, 1.f, raw));
    }
    void mouseUp(const juce::MouseEvent&) override {
        if (state != Hold) return;
        state = pitch ? Spring : Settle; wait = 6;
        repaint();
    }
private:
    enum State { Follow, Hold, Spring, Settle };
    void send(float v) { pitch ? ctx.proc.uiPitchBend(v) : ctx.proc.uiModWheel(v); show(v); }
    void show(float v) { if (std::abs(v - value) > 0.002f || (v != value && (v == 0.f || std::abs(v) == 1.f))) { value = v; repaint(); } }
    Ctx& ctx; const bool pitch;
    State state = Follow; float value = 0, raw = 0, lastY = 0; int wait = 0;
};

} // namespace

struct KeyboardStrip::Impl {
    explicit Impl(Ctx& c) : keys(c), bend(c, true), mod(c, false) {}
    Keys keys; Wheel bend, mod;
    juce::Rectangle<int> bed;
};

KeyboardStrip::KeyboardStrip(Ctx& c, bool withWheels) : ctx(c), wheels(withWheels), impl(std::make_unique<Impl>(c)) {
    addAndMakeVisible(impl->keys);
    if (wheels) { addAndMakeVisible(impl->bend); addAndMakeVisible(impl->mod); }
    ctx.clock.add(this);
}
KeyboardStrip::~KeyboardStrip() { ctx.clock.remove(this); }

void KeyboardStrip::frame() {
    if (! onPage(*this)) return;
    impl->keys.frame();
    if (wheels) { impl->bend.frame(); impl->mod.frame(); }
}

void KeyboardStrip::resized() {
    auto r = getLocalBounds();
    if (wheels) {
        const int w = jlimit(14, 30, juce::roundToInt((float) getHeight() * 0.26f)), gap = jmax(3, w / 5);
        impl->bend.setBounds(r.removeFromLeft(w)); r.removeFromLeft(gap);
        impl->mod.setBounds(r.removeFromLeft(w)); r.removeFromLeft(gap + 3);
    }
    impl->bed = r;
    impl->keys.setBounds(r.reduced(2));
}

void KeyboardStrip::paint(Graphics& g) { ctx.theme.paintDisplay(g, impl->bed.toFloat()); }

} // namespace ui
