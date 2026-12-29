#include "DisplaysUtil.h"

namespace ui {

using namespace disp;
using namespace ichor::P;
namespace P = ichor::P;
using ichor::LfoShape;
using ichor::ShapePoint;

namespace {

// Same bend as shapeEval() and Envelope.
float bend(float t, float c) {
    if (std::abs(c) < 1e-3f) return t;
    const float k = c * 8.f;
    return (std::exp(k * t) - 1.f) / (std::exp(k) - 1.f);
}

float distanceTo(Pt p, Pt a, Pt b) {
    const auto d = b - a;
    const float len = d.x * d.x + d.y * d.y, t = len > 0 ? jlimit(0.f, 1.f, ((p.x - a.x) * d.x + (p.y - a.y) * d.y) / len) : 0.f;
    return p.getDistanceFrom(a + d * t);
}

// Bent segment from a to b, distance from p.
float distanceToBend(Pt p, Pt a, Pt b, float c) {
    constexpr int n = 24;
    float best = 1e9f; Pt prev = a;
    for (int i = 1; i <= n; ++i) {
        const float t = (float) i / (float) n;
        const Pt q(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * bend(t, c));
        best = jmin(best, distanceTo(p, prev, q));
        prev = q;
    }
    return best;
}

void addBend(Path& path, Pt a, Pt b, float c) {
    const int n = std::abs(c) < 1e-3f ? 1 : jlimit(6, 90, (int) ((std::abs(b.x - a.x) + std::abs(b.y - a.y)) / 3.f));
    for (int i = 1; i <= n; ++i) { const float t = (float) i / (float) n; path.lineTo(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * bend(t, c)); }
}

void fillUnder(Graphics& g, Shades& shades, const juce::Component& owner, const Path& curve, float x0, float x1, float top, float floorY, Colour c, float alpha) {
    Path f(curve); f.lineTo(x1, floorY); f.lineTo(x0, floorY); f.closeSubPath();
    shades.fill(g, owner, f, Shades::ramp(c.withMultipliedAlpha(alpha), top, c.withMultipliedAlpha(alpha * 0.15f), floorY));
}

void paintPlayhead(Graphics& g, const Theme& t, Pt p, float top, float bottom, Colour c) {
    g.setColour(mix(c, t.text, 0.4f).withMultipliedAlpha(0.35f)); g.fillRect(Rect(p.x - 0.5f, top, 1.f, bottom - top));
    g.setColour(c.withMultipliedAlpha(0.30f)); dot(g, p, 7.f);
    g.setColour(t.text); dot(g, p, 3.2f);
}

juce::Rectangle<int> strip(float x, int height) { return Rect(x - 10.f, 0, 20.f, (float) height).getSmallestIntegerContainer(); }

} // namespace

// ================================================================ EnvView
struct EnvView::Impl {
    enum Part { None, HDelay, HAttack, HHold, HDecay, HRelease, SAttack, SDecay, SSustain, SRelease };
    struct Shape { float delay = 0, attack = 0, hold = 0, decay = 0, sustain = 0, release = 0, ac = 0, dc = 0, rc = 0; bool operator==(const Shape&) const = default;
                   float total() const { return delay + attack + hold + decay + release; } } now;
    struct Geo { Rect plot; float perSec = 1, x0 = 0, delay = 0, attack = 0, hold = 0, decay = 0, sustain = 0, release = 0, level = 0; };

    float range = 0, goal = 0;            // seconds shown across the timed part of the axis; range glides to goal
    Part hover = None, drag = None;
    bool inside = false;
    Gesture a, b;
    SharedShades shades;
    Pt raw, last;
    Pt head; bool playing = false; float rest = 0;      // playhead, and how far it has slid along the sustain line

    static Shape read(Ctx& c, int env) {
        auto v = [&](int p) { return basePlain(c, P::env(env, p)); };
        return { v(EnvDelay), v(EnvAttack), v(EnvHold), v(EnvDecay), v(EnvSustain), v(EnvRelease), v(EnvACurve), v(EnvDCurve), v(EnvRCurve) };
    }
    static float niceRange(float total, float current) {
        const float need = jmax(0.04f, total * 1.03f);
        if (current >= need && need > current * 0.6f) return current;            // already a good fit: leave the axis alone
        for (float decade = 0.01f;; decade *= 10.f)
            for (const float m : { 1.f, 1.25f, 1.6f, 2.f, 2.5f, 3.2f, 4.f, 5.f, 6.3f, 8.f }) if (decade * m >= need) return decade * m;
    }
    Geo geo(Rect all) const {
        Geo o;
        const bool labels = all.getHeight() >= 120.f;
        o.plot = plotIn(all, 10.f, 11.f, 10.f, labels ? 19.f : 9.f);
        const float held = o.plot.getWidth() * 0.15f;
        o.perSec = (o.plot.getWidth() - held) / jmax(0.001f, range);
        o.x0 = o.plot.getX();
        o.delay = o.x0 + now.delay * o.perSec;
        o.attack = o.delay + now.attack * o.perSec;
        o.hold = o.attack + now.hold * o.perSec;
        o.decay = o.hold + now.decay * o.perSec;
        o.sustain = o.decay + held;
        o.release = o.sustain + now.release * o.perSec;
        o.level = o.plot.getBottom() - now.sustain * o.plot.getHeight();
        return o;
    }
    // Handles that would sit on top of each other are spread out sideways so each can be grabbed.
    Pt handle(const Geo& o, Part p) const {
        const float gap = 15.f, top = o.plot.getY(), floorY = o.plot.getBottom();
        const float hold = jmax(o.hold, o.attack + gap);
        switch (p) {
            case HDelay: return { o.delay, floorY };
            case HAttack: return { o.attack, top };
            case HHold: return { hold, top };
            case HDecay: return { o.level - top < gap ? jmax(o.decay, hold + gap) : jmax(o.decay, o.attack + 4.f), o.level };
            case HRelease: return { floorY - o.level < gap ? jmax(o.release, o.sustain + gap) : o.release, floorY };
            default: return {};
        }
    }
    float distanceToSegment(const Geo& o, Part s, Pt p) const {
        const float top = o.plot.getY(), floorY = o.plot.getBottom();
        switch (s) {
            case SAttack: return distanceToBend(p, { o.delay, floorY }, { o.attack, top }, now.ac);
            case SDecay: return distanceToBend(p, { o.hold, top }, { o.decay, o.level }, now.dc);
            case SSustain: return distanceTo(p, { o.decay, o.level }, { o.sustain, o.level });
            case SRelease: return distanceToBend(p, { o.sustain, o.level }, { o.release, floorY }, now.rc);
            default: return 1e9f;
        }
    }
    Part hit(const Geo& o, Pt p) const {
        Part best = None; float d = 12.f;
        for (const Part h : { HAttack, HDecay, HRelease, HHold, HDelay }) if (const float x = p.getDistanceFrom(handle(o, h)); x < d) { d = x; best = h; }
        if (best != None) return best;
        d = 11.f;
        for (const Part s : { SAttack, SDecay, SSustain, SRelease }) if (const float x = distanceToSegment(o, s, p); x < d) { d = x; best = s; }
        return best;
    }
    static std::pair<int, int> params(Part p) {        // horizontal / only parameter, vertical parameter
        switch (p) {
            case HDelay: return { EnvDelay, -1 };
            case HAttack: return { EnvAttack, -1 };
            case HHold: return { EnvHold, -1 };
            case HDecay: return { EnvDecay, EnvSustain };
            case HRelease: return { EnvRelease, -1 };
            case SAttack: return { EnvACurve, -1 };
            case SDecay: return { EnvDCurve, -1 };
            case SSustain: return { EnvSustain, -1 };
            case SRelease: return { EnvRCurve, -1 };
            default: return { -1, -1 };
        }
    }
    static bool timed(Part p) { return p >= HDelay && p <= HRelease; }
};

EnvView::EnvView(Ctx& c, int e) : ctx(c), env(e), impl(std::make_unique<Impl>()) { frame(); ctx.clock.add(this); }
EnvView::~EnvView() { ctx.clock.remove(this); }

void EnvView::setDimmed(bool d) { if (d != dim) { dim = d; repaint(); } }

void EnvView::setEnv(int e) {
    if (e == env) return;
    auto& m = *impl;
    m.a.end(); m.b.end(); m.drag = m.hover = Impl::None; m.playing = false; m.rest = 0;
    env = e; m.range = 0;
    frame(); repaint();
}

void EnvView::frame() {
    if (! onPage(*this)) return;
    auto& m = *impl;
    bool all = false;
    if (const auto s = Impl::read(ctx, env); ! (s == m.now)) { m.now = s; all = true; }

    // Time axis. While a handle is held it never shrinks; it only stretches when the end of the envelope leaves the graph.
    const float total = m.now.total();
    if (m.range <= 0) { m.range = m.goal = Impl::niceRange(total, 0); all = true; }
    else if (m.drag == Impl::None) m.goal = Impl::niceRange(total, m.goal);
    else m.goal = jmax(m.range, total > m.range * 0.995f ? total * 1.12f : m.range);
    if (m.range != m.goal) {
        m.range += (m.goal - m.range) * (m.drag == Impl::None ? 0.35f : 0.18f);
        if (std::abs(m.range - m.goal) < 0.004f * m.goal) m.range = m.goal;
        all = true;
    }
    if (Impl::timed(m.drag)) {                             // held past the right edge: keep going
        const auto o = m.geo(getLocalBounds().toFloat());
        if (const float over = m.last.x - o.plot.getRight(); over > 0) {
            m.raw.x += jmin(over, 60.f) * 0.12f / o.perSec;
            const int p = P::env(env, Impl::params(m.drag).first);
            m.raw.x = jmin(m.raw.x, ichor::paramDef(p).max);
            m.a.set(ichor::toNorm(p, m.raw.x));
            all = true;
        }
    }

    const auto& t = telemetry(ctx);
    const auto o = m.geo(getLocalBounds().toFloat());
    const int stage = t.envStage[(size_t) env].load(std::memory_order_relaxed);
    const float at = jlimit(0.f, 1.f, t.envProgress[(size_t) env].load(std::memory_order_relaxed));
    const float level = jlimit(0.f, 1.f, t.source[(size_t) (ichor::SrcEnv1 + env)].load(std::memory_order_relaxed));
    using E = ichor::Envelope;
    m.rest = stage == E::Sustain ? m.rest + (1.f - m.rest) * 0.07f : 0.f;
    float x = 0;
    switch (stage) {
        case E::Delay: x = juce::jmap(at, o.x0, o.delay); break;
        case E::Attack: x = juce::jmap(at, o.delay, o.attack); break;
        case E::Hold: x = juce::jmap(at, o.attack, o.hold); break;
        case E::Decay: x = juce::jmap(at, o.hold, o.decay); break;
        case E::Sustain: x = juce::jmap(m.rest, o.decay, o.sustain); break;
        case E::Release: x = juce::jmap(at, o.sustain, o.release); break;
        default: break;
    }
    const bool playing = stage != E::Idle;
    const Pt head(x, o.plot.getBottom() - level * o.plot.getHeight());
    if (playing != m.playing || (playing && head.getDistanceFrom(m.head) > 0.3f)) {
        if (! all) { if (m.playing) repaint(strip(m.head.x, getHeight())); if (playing) repaint(strip(head.x, getHeight())); }
        m.playing = playing; m.head = head;
    }
    if (all) repaint();
}

void EnvView::paint(Graphics& g) {
    auto& m = *impl;
    if (m.range <= 0) frame();
    const auto& t = ctx.theme;
    const auto all = getLocalBounds().toFloat();
    if (tooSmall(g, t, all)) return;
    const auto o = m.geo(all);
    const Colour own = t.sourceColour(ichor::SrcEnv1 + env), c = dim ? dimmed(t, own) : own;
    const float top = o.plot.getY(), floorY = o.plot.getBottom();
    const bool large = all.getHeight() > 140.f;
    {
        const Screen clip(g, t, all);
        g.setColour(t.grid.withMultipliedAlpha(0.35f)); g.fillRect(Rect(o.decay, all.getY(), o.sustain - o.decay, all.getHeight()));

        // time grid: runs from the start, pauses for the sustain, continues through the release
        float step = 0.001f;
        for (int i = 0; i < 24 && step * o.perSec < 46.f; ++i) step *= i % 3 == 1 ? 2.5f : 2.f;           // 1 2 5 10 20 50 ... ms
        g.setFont(t.numberFont(9.f));
        auto ticks = [&](float from, float to, bool text) {
            for (int i = 1; from + (float) i * step * o.perSec < to && i < 200; ++i) {
                const float x = from + (float) i * step * o.perSec, s = (float) i * step;
                g.setColour(t.grid.withMultipliedAlpha(0.8f)); g.fillRect(Rect(x - 0.5f, all.getY(), 1.f, floorY - all.getY()));
                if (! text || all.getHeight() < 120.f || x + 16.f > to) continue;
                g.setColour(t.textDim.withMultipliedAlpha(0.8f));
                g.drawText(s < 0.9995f ? String(juce::roundToInt(s * 1000.f)) + " ms" : String(s, s < 9.95f && std::abs(s - std::round(s)) > 0.01f ? 1 : 0) + " s",
                           Rect(x - 24.f, all.getBottom() - 14.f, 48.f, 11.f), juce::Justification::centred, false);
            }
        };
        ticks(o.x0, o.decay, true); ticks(o.sustain, all.getRight(), false);
        g.setColour(t.grid.withMultipliedAlpha(0.6f)); g.fillRect(Rect(all.getX(), (top + floorY) * 0.5f, all.getWidth(), 1.f));
        g.setColour(t.grid); g.fillRect(Rect(all.getX(), floorY, all.getWidth(), 1.f));

        Path curve;
        curve.startNewSubPath(o.x0, floorY); curve.lineTo(o.delay, floorY);
        addBend(curve, { o.delay, floorY }, { o.attack, top }, m.now.ac);
        curve.lineTo(o.hold, top);
        addBend(curve, { o.hold, top }, { o.decay, o.level }, m.now.dc);
        curve.lineTo(o.sustain, o.level);
        addBend(curve, { o.sustain, o.level }, { o.release, floorY }, m.now.rc);
        fillUnder(g, *m.shades, *this, curve, o.x0, o.release, top, floorY, c, 0.32f);
        const float w = line(t, large ? 2.2f : 1.7f);
        const auto active = m.drag != Impl::None ? m.drag : m.hover;
        if (active >= Impl::SAttack) {
            Path s; Pt from, to; float cv = 0;
            if (active == Impl::SAttack) { from = { o.delay, floorY }; to = { o.attack, top }; cv = m.now.ac; }
            else if (active == Impl::SDecay) { from = { o.hold, top }; to = { o.decay, o.level }; cv = m.now.dc; }
            else if (active == Impl::SSustain) { from = { o.decay, o.level }; to = { o.sustain, o.level }; }
            else { from = { o.sustain, o.level }; to = { o.release, floorY }; cv = m.now.rc; }
            s.startNewSubPath(from); addBend(s, from, to, cv);
            g.setColour(c.withMultipliedAlpha(0.35f)); strokeSheer(g, s, w + 6.f);
        }
        g.setColour(c); g.strokePath(curve, pen(w));
        const float r = large ? 4.5f : 3.5f;
        const bool spare = m.inside || m.drag != Impl::None;               // handles of unused stages appear when the mouse is near
        for (const auto h : { Impl::HDelay, Impl::HHold, Impl::HRelease, Impl::HDecay, Impl::HAttack }) {
            const bool unused = (h == Impl::HDelay && m.now.delay < 1e-4f) || (h == Impl::HHold && m.now.hold < 1e-4f);
            const Pt p = m.handle(o, h);
            if (unused && ! spare) continue;
            if (unused && active != h) { g.setColour(t.display); dot(g, p, r); g.setColour(c.withMultipliedAlpha(0.7f)); ring(g, p, r - 0.5f, 1.2f); }
            else paintHandle(g, t, p, r, c, active == h);
        }
        if (m.playing) paintPlayhead(g, t, m.head, top, floorY, c);
    }
    if (m.drag != Impl::None) {
        const auto [x, y] = Impl::params(m.drag);
        auto entry = [&](int p) { const int i = P::env(env, p); return String(ichor::paramDef(i).label) + " " + valueText(ctx, i); };
        paintReadout(g, t, y < 0 ? entry(x) : entry(x) + "   " + entry(y), m.drag < Impl::SAttack ? m.handle(o, m.drag) : m.last, all);
    }
}

void EnvView::mouseMove(const juce::MouseEvent& e) {
    auto& m = *impl;
    const auto h = m.hit(m.geo(getLocalBounds().toFloat()), e.position);
    if (h == m.hover && m.inside) return;
    m.hover = h; m.inside = true;
    setMouseCursor(h == Impl::None ? juce::MouseCursor::NormalCursor : (h >= Impl::SAttack ? juce::MouseCursor::UpDownResizeCursor
                 : (h == Impl::HDecay ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::LeftRightResizeCursor)));
    repaint();
}
void EnvView::mouseExit(const juce::MouseEvent&) { impl->hover = Impl::None; impl->inside = false; repaint(); }

void EnvView::mouseDown(const juce::MouseEvent& e) {
    auto& m = *impl;
    if (e.mods.isPopupMenu()) return;
    m.drag = m.hit(m.geo(getLocalBounds().toFloat()), e.position);
    if (m.drag == Impl::None) return;
    const auto [x, y] = Impl::params(m.drag);
    m.last = e.position;
    m.raw = { basePlain(ctx, P::env(env, x)), y >= 0 ? basePlain(ctx, P::env(env, y)) : 0.f };
    m.a.begin(ctx.proc.param(P::env(env, x)));
    if (y >= 0) m.b.begin(ctx.proc.param(P::env(env, y)));
    repaint();
}

void EnvView::mouseDrag(const juce::MouseEvent& e) {
    auto& m = *impl;
    if (m.drag == Impl::None || ! m.a.active()) return;
    const auto o = m.geo(getLocalBounds().toFloat());
    const auto d = (e.position - m.last) * fine(e); m.last = e.position;
    const float up = -d.y / o.plot.getHeight();
    const auto [x, y] = Impl::params(m.drag);
    auto apply = [&](Gesture& g, int p, float& v) {
        const int i = P::env(env, p); const auto& def = ichor::paramDef(i);
        const float slack = Impl::timed(m.drag) && p != EnvSustain ? 40.f / o.perSec : 0.2f;     // lets the handle meet the mouse again after overshooting
        v = jlimit(def.min - slack, def.max + slack, v);
        g.set(ichor::toNorm(i, jlimit(def.min, def.max, v)));
    };
    if (Impl::timed(m.drag)) m.raw.x += d.x / o.perSec;
    else if (m.drag == Impl::SSustain) m.raw.x += up;
    else m.raw.x += up * (m.drag == Impl::SAttack ? -1.8f : 1.8f);            // the line follows the mouse
    apply(m.a, x, m.raw.x);
    if (y >= 0) { m.raw.y += up; apply(m.b, y, m.raw.y); }
    m.now = Impl::read(ctx, env);
    repaint();
}

void EnvView::mouseUp(const juce::MouseEvent& e) {
    auto& m = *impl;
    m.a.end(); m.b.end(); m.drag = Impl::None;
    m.hover = contains(e.getPosition()) ? m.hit(m.geo(getLocalBounds().toFloat()), e.position) : Impl::None;
    repaint();
}

void EnvView::mouseDoubleClick(const juce::MouseEvent& e) {
    auto& m = *impl;
    m.a.end(); m.b.end(); m.drag = Impl::None;
    const auto h = m.hit(m.geo(getLocalBounds().toFloat()), e.position);
    if (h == Impl::None || e.mods.isPopupMenu()) return;
    const auto [x, y] = Impl::params(h);
    resetParam(ctx, P::env(env, x));
    if (y >= 0) resetParam(ctx, P::env(env, y));
    frame(); repaint();
}

// ================================================================ LFO shape editing
namespace {

constexpr float kSameX = 1e-5f;

// Adds a point on the curve without changing its form. Returns its index, or -1 where a step already is.
int insertOnCurve(LfoShape& s, float x) {
    auto& p = s.pts;
    for (size_t i = 0; i < p.size(); ++i) {
        if (std::abs(p[i].x - x) < kSameX) {
            if (i + 1 < p.size() && std::abs(p[i + 1].x - x) < kSameX) return -1;
            ShapePoint q = p[i];
            if (i + 1 == p.size()) { p[i - 1].c = p.size() > 1 ? p[i - 1].c : 0; q.c = 0; p.insert(p.begin() + (std::ptrdiff_t) i, q); return (int) i; }
            p[i].c = 0; q.x = p[i].x; p.insert(p.begin() + (std::ptrdiff_t) i + 1, q);
            return (int) i + 1;
        }
        if (i + 1 < p.size() && x > p[i].x && x < p[i + 1].x) {
            const float t = (x - p[i].x) / (p[i + 1].x - p[i].x), c = p[i].c;          // both parts of an exponential are exponentials
            const ShapePoint q { x, ichor::shapeEval(s, x), c * (1.f - t) };
            p[i].c = c * t;
            p.insert(p.begin() + (std::ptrdiff_t) i + 1, q);
            return (int) i + 1;
        }
    }
    return -1;
}

void dropRedundant(LfoShape& s) {
    auto& p = s.pts;
    for (size_t i = 1; i < p.size() && p.size() > 2;) {
        const bool twin = std::abs(p[i].x - p[i - 1].x) < kSameX && std::abs(p[i].y - p[i - 1].y) < 1e-4f;
        if (twin) { p.erase(p.begin() + (std::ptrdiff_t) i - 1); continue; }
        if (i + 1 < p.size()) {
            const bool flat = std::abs(p[i].y - p[i - 1].y) < 1e-4f && std::abs(p[i].y - p[i + 1].y) < 1e-4f;
            const bool hidden = std::abs(p[i].x - p[i - 1].x) < kSameX && std::abs(p[i].x - p[i + 1].x) < kSameX;
            if (flat || hidden) { p.erase(p.begin() + (std::ptrdiff_t) i); continue; }
        }
        ++i;
    }
    p.front().x = 0; p.back().x = 1; p.back().c = 0;
}

// Replaces x0..x1 with a flat step; the curve on both sides keeps its form. False if that needs too many points.
bool paintStep(LfoShape& s, float x0, float x1, float y) {
    LfoShape r = s;
    auto at = [&r](float x, bool last) {
        int found = -1;
        for (size_t i = 0; i < r.pts.size(); ++i) if (std::abs(r.pts[i].x - x) < kSameX) { found = (int) i; if (! last) break; }
        return found;
    };
    for (const float x : { x0, x1 }) if (at(x, false) < 0) insertOnCurve(r, x);
    const int a = at(x0, false), b = at(x1, true);
    if (a < 0 || b < 0) return false;
    LfoShape out; out.pts.clear();
    for (const auto& p : r.pts) if (p.x < x0 - kSameX) out.pts.push_back(p);
    if (x0 > kSameX) out.pts.push_back({ x0, r.pts[(size_t) a].y, 0 });
    out.pts.push_back({ x0, y, 0 });
    out.pts.push_back({ x1, y, 0 });
    if (x1 < 1.f - kSameX) out.pts.push_back({ x1, r.pts[(size_t) b].y, r.pts[(size_t) b].c });
    for (const auto& p : r.pts) if (p.x > x1 + kSameX) out.pts.push_back(p);
    dropRedundant(out);
    if (out.pts.size() > (size_t) ichor::kMaxShapePoints) return false;
    s = out;
    return true;
}

LfoShape reversed(const LfoShape& s) {
    LfoShape r; r.pts.clear();
    const auto& p = s.pts;
    for (size_t k = p.size(); k-- > 0;) r.pts.push_back({ 1.f - p[k].x, p[k].y, k > 0 ? -p[k - 1].c : 0.f });
    r.pts.front().x = 0; r.pts.back().x = 1;
    return r;
}

constexpr const char* kClipTag = "ichor-lfo ";
String toClip(const LfoShape& s) {
    String o(kClipTag);
    for (const auto& p : s.pts) o << String(p.x, 6) << "," << String(p.y, 6) << "," << String(p.c, 6) << "; ";
    return o.trimEnd();
}
std::optional<LfoShape> fromClip(const String& text) {
    if (! text.startsWith(kClipTag) || text.length() > 8000) return {};
    LfoShape s; s.pts.clear();
    for (const auto& item : juce::StringArray::fromTokens(text.fromFirstOccurrenceOf(kClipTag, false, false), ";", "")) {
        const auto f = juce::StringArray::fromTokens(item.trim(), ",", "");
        if (f.size() < 2) continue;
        const ShapePoint p { jlimit(0.f, 1.f, f[0].getFloatValue()), jlimit(0.f, 1.f, f[1].getFloatValue()), jlimit(-1.f, 1.f, f[2].getFloatValue()) };
        if (! s.pts.empty() && p.x < s.pts.back().x) return {};
        s.pts.push_back(p);
    }
    if (s.pts.size() < 2 || s.pts.size() > (size_t) ichor::kMaxShapePoints) return {};
    s.pts.front().x = 0; s.pts.back().x = 1;
    return s;
}

String prettyShapeName(const std::string& n) {
    static const std::map<std::string, const char*> names { { "sine", "Sine" }, { "triangle", "Triangle" }, { "sawup", "Saw Up" }, { "sawdown", "Saw Down" }, { "square", "Square" },
        { "pulse25", "Pulse 25 %" }, { "sidechain", "Sidechain" }, { "stairs4", "Stairs 4" }, { "stairs8", "Stairs 8" }, { "trance", "Trance Gate" }, { "random8", "Random 8" }, { "random16", "Random 16" } };
    const auto i = names.find(n);
    return i != names.end() ? String(i->second) : String(n);
}

// Grid choice is shared by every LFO graph so it survives switching LFO, page or layout. 0 = off.
int gridColumns = 8, gridRows = 4;

} // namespace

// ================================================================ LfoView
struct LfoView::Impl {
    enum Kind { Nothing, Point, Segment, Edge, Steps };         // Edge: vertical part of a hard step
    struct Hit { Kind kind = Nothing; int i = -1; bool operator==(const Hit&) const = default; };
    LfoShape shape, heard;                                       // on screen, and as last exchanged with the processor
    SharedShades shades;
    Hit hover, drag;
    int twin = -1;                                               // other point at the same place, picked by the first sideways move
    Pt offset, last; float raw = 0;
    int lastColumn = -1; float lastY = 0;
    bool uncommitted = false, changed = false;
    float phase = -1; Pt head;

    static Rect plot(Rect all) { return plotIn(all, 8.f, 9.f, 8.f, 9.f); }
    static Pt screen(const ShapePoint& p, Rect r) { return { r.getX() + p.x * r.getWidth(), r.getBottom() - p.y * r.getHeight() }; }
    static float snap(float v, int n) { return n > 0 ? std::round(v * (float) n) / (float) n : v; }

    Hit hit(Pt p, Rect r) {
        Hit best; float d = 11.f; twin = -1;
        const auto& pts = shape.pts;
        for (size_t i = 0; i < pts.size(); ++i) {
            const float x = p.getDistanceFrom(screen(pts[i], r));
            if (best.kind == Point && best.i == (int) i - 1 && std::abs(x - d) < 0.01f) twin = (int) i;
            else if (x < d) { d = x; best = { Point, (int) i }; twin = -1; }
        }
        if (best.kind != Nothing) return best;
        d = 13.f;
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            const bool edge = pts[i + 1].x - pts[i].x < 1e-4f;
            const float x = distanceToBend(p, screen(pts[i], r), screen(pts[i + 1], r), pts[i].c);
            if (x < d) { d = x; best = { edge ? Edge : Segment, (int) i }; }
        }
        if (best.kind == Edge && (best.i == 0 || best.i + 2 == (int) pts.size())) best = {};      // steps at the very ends cannot move
        return best;
    }
    void movePoint(int i, float x, float y) {
        auto& pts = shape.pts;
        const int n = (int) pts.size();
        auto& p = pts[(size_t) i];
        p.x = i == 0 ? 0.f : (i == n - 1 ? 1.f : jlimit(pts[(size_t) i - 1].x, pts[(size_t) i + 1].x, x));
        p.y = jlimit(0.f, 1.f, y);
    }
    void edited() { uncommitted = changed = true; }
    // The sound was replaced, perhaps in the middle of a drag: its shape wins over an edit of the old one.
    bool follow(const LfoShape& now) {
        if (now == heard) return false;
        shape = heard = now; drag = hover = {}; twin = -1; uncommitted = false; changed = true;
        return true;
    }
    void commit(IchorProcessor& p, int index) {
        if (! follow(p.lfoShape(index)) && std::exchange(uncommitted, false)) { heard = shape; p.setLfoShape(index, shape); }
    }
};

LfoView::LfoView(Ctx& c, int l) : ctx(c), lfo(l), impl(std::make_unique<Impl>()) {
    impl->shape = impl->heard = ctx.proc.lfoShape(lfo);
    ctx.proc.structureChanged.addChangeListener(this);
    ctx.clock.add(this);
}
LfoView::~LfoView() {
    ctx.clock.remove(this);
    ctx.proc.structureChanged.removeChangeListener(this);
    impl->commit(ctx.proc, lfo);
}

void LfoView::setLfo(int l) {
    if (l == lfo) return;
    auto& m = *impl;
    m.commit(ctx.proc, lfo);
    m.drag = m.hover = {}; m.phase = -1;
    lfo = l; m.shape = m.heard = ctx.proc.lfoShape(lfo);
    frame(); repaint();
}

void LfoView::changeListenerCallback(juce::ChangeBroadcaster*) { if (impl->follow(ctx.proc.lfoShape(lfo))) repaint(); }

void LfoView::frame() {
    auto& m = *impl;
    m.commit(ctx.proc, lfo);                                                 // at most once per frame while dragging
    if (! onPage(*this)) return;
    const float phase = jlimit(0.f, 1.f, telemetry(ctx).lfoPhase[(size_t) lfo].load(std::memory_order_relaxed));
    const auto r = Impl::plot(getLocalBounds().toFloat());
    const Pt head = Impl::screen({ phase, ichor::shapeEval(m.shape, phase), 0 }, r);
    if (std::exchange(m.changed, false)) { m.phase = phase; m.head = head; repaint(); return; }
    if (m.phase >= 0 && head.getDistanceFrom(m.head) < 0.3f) return;
    if (m.phase >= 0) repaint(strip(m.head.x, getHeight()));
    repaint(strip(head.x, getHeight()));
    m.phase = phase; m.head = head;
}

void LfoView::paint(Graphics& g) {
    auto& m = *impl;
    const auto& t = ctx.theme;
    const auto all = getLocalBounds().toFloat(), r = Impl::plot(all);
    if (tooSmall(g, t, all)) return;
    const Colour c = t.sourceColour(ichor::SrcLfo1 + lfo);
    const bool large = all.getHeight() > 140.f;
    const auto active = m.drag.kind != Impl::Nothing ? m.drag : m.hover;
    const auto& pts = m.shape.pts;
    {
        const Screen clip(g, t, all);
        if (gridColumns > 0) for (int i = 0; i <= gridColumns; ++i) {
            const bool main = i % jmax(1, gridColumns / 4) == 0 && gridColumns % 4 == 0;
            g.setColour(t.grid.withMultipliedAlpha(main ? 1.f : 0.5f));
            g.fillRect(Rect(r.getX() + r.getWidth() * (float) i / (float) gridColumns - 0.5f, all.getY(), 1.f, all.getHeight()));
        }
        const int rows = gridRows > 0 ? gridRows : 2;
        for (int i = 0; i <= rows; ++i) {
            g.setColour(t.grid.withMultipliedAlpha(i * 2 == rows || i == 0 || i == rows ? 1.f : 0.5f));
            g.fillRect(Rect(all.getX(), r.getY() + r.getHeight() * (float) i / (float) rows - 0.5f, all.getWidth(), 1.f));
        }
        if (active.kind == Impl::Steps && active.i >= 0) {
            const int n = gridColumns > 0 ? gridColumns : 16;
            g.setColour(c.withMultipliedAlpha(0.14f)); g.fillRect(Rect(r.getX() + r.getWidth() * (float) active.i / (float) n, all.getY(), r.getWidth() / (float) n, all.getHeight()));
        }
        Path curve; curve.startNewSubPath(Impl::screen(pts.front(), r));
        for (size_t i = 0; i + 1 < pts.size(); ++i) addBend(curve, Impl::screen(pts[i], r), Impl::screen(pts[i + 1], r), pts[i].c);
        fillUnder(g, *m.shades, *this, curve, r.getX(), r.getRight(), r.getY(), r.getBottom(), c, 0.32f);
        const float w = line(t, large ? 2.2f : 1.7f);
        if ((active.kind == Impl::Segment || active.kind == Impl::Edge) && active.i + 1 < (int) pts.size()) {
            const auto &a = pts[(size_t) active.i], &b = pts[(size_t) active.i + 1];
            Path s; s.startNewSubPath(Impl::screen(a, r)); addBend(s, Impl::screen(a, r), Impl::screen(b, r), a.c);
            g.setColour(c.withMultipliedAlpha(0.35f)); strokeSheer(g, s, w + 6.f);
        }
        g.setColour(c); g.strokePath(curve, pen(w));
        const float spacing = r.getWidth() / (float) pts.size();
        const float size = jlimit(1.8f, large ? 4.2f : 3.2f, spacing * 0.22f);
        for (size_t i = 0; i < pts.size(); ++i) paintHandle(g, t, Impl::screen(pts[i], r), active == Impl::Hit { Impl::Point, (int) i } ? jmax(size, 3.4f) : size, c, active == Impl::Hit { Impl::Point, (int) i });
        if (m.phase >= 0) paintPlayhead(g, t, m.head, r.getY(), r.getBottom(), c);
    }
    auto percent = [](float v) { return String(juce::roundToInt(v * 100.f)) + " %"; };
    if (m.drag.kind == Impl::Point) { const auto& p = pts[(size_t) m.drag.i]; paintReadout(g, t, String(p.x, 3) + "   " + percent(p.y), Impl::screen(p, r), all); }
    else if (m.drag.kind == Impl::Segment) paintReadout(g, t, "CURVE " + String(juce::roundToInt(pts[(size_t) m.drag.i].c * 100.f)), m.last, all);
    else if (m.drag.kind == Impl::Edge) paintReadout(g, t, String(pts[(size_t) m.drag.i].x, 3), m.last, all);
    else if (m.drag.kind == Impl::Steps) paintReadout(g, t, percent(m.lastY), m.last, all);
}

void LfoView::mouseMove(const juce::MouseEvent& e) {
    auto& m = *impl;
    const auto r = Impl::plot(getLocalBounds().toFloat());
    auto h = m.hit(e.position, r);
    if (e.mods.isAltDown()) { const int n = gridColumns > 0 ? gridColumns : 16; h = { Impl::Steps, jlimit(0, n - 1, (int) ((e.position.x - r.getX()) / r.getWidth() * (float) n)) }; }
    if (h == m.hover) return;
    m.hover = h;
    setMouseCursor(h.kind == Impl::Point ? juce::MouseCursor::DraggingHandCursor : (h.kind == Impl::Segment ? juce::MouseCursor::UpDownResizeCursor
                 : (h.kind == Impl::Edge ? juce::MouseCursor::LeftRightResizeCursor : (h.kind == Impl::Steps ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor))));
    repaint();
}
void LfoView::mouseExit(const juce::MouseEvent&) { if (impl->hover.kind != Impl::Nothing) { impl->hover = {}; repaint(); } }

void LfoView::mouseDown(const juce::MouseEvent& e) {
    auto& m = *impl;
    const auto r = Impl::plot(getLocalBounds().toFloat());
    if (e.mods.isPopupMenu()) {
        m.drag = {};
        const juce::Component::SafePointer<LfoView> self(this);
        auto apply = [self](const LfoShape& s) { if (self != nullptr) { self->impl->shape = s; self->impl->hover = {}; self->impl->edited(); self->frame(); } };
        juce::PopupMenu shapes, columns, rows, menu;
        for (const auto& n : LfoShape::names()) shapes.addItem(prettyShapeName(n), [apply, n] { apply(LfoShape::named(n)); });
        auto grid = [self](juce::PopupMenu& to, int& value, std::initializer_list<int> choices) {
            for (const int n : choices) to.addItem(n == 0 ? String("Off") : String(n), true, value == n, [self, &value, n] { value = n; if (self != nullptr) self->repaint(); });
        };
        grid(columns, gridColumns, { 0, 2, 3, 4, 6, 8, 12, 16, 24, 32 });
        grid(rows, gridRows, { 0, 2, 3, 4, 6, 8, 12, 16, 24 });
        menu.addSubMenu("Shape", shapes);
        menu.addSubMenu("Grid columns", columns);
        menu.addSubMenu("Grid rows", rows);
        menu.addSeparator();
        menu.addItem("Copy", [self] { if (self != nullptr) juce::SystemClipboard::copyTextToClipboard(toClip(self->impl->shape)); });
        const auto clip = fromClip(juce::SystemClipboard::getTextFromClipboard());
        menu.addItem("Paste", clip.has_value(), false, [apply, clip] { if (clip) apply(*clip); });
        menu.addSeparator();
        menu.addItem("Flip vertically", [self, apply] { if (self != nullptr) { auto s = self->impl->shape; for (auto& p : s.pts) p.y = 1.f - p.y; apply(s); } });
        menu.addItem("Reverse", [self, apply] { if (self != nullptr) apply(reversed(self->impl->shape)); });
        menu.addItem("Randomise levels", [self, apply] {
            if (self == nullptr) return;
            auto s = self->impl->shape; auto& rnd = juce::Random::getSystemRandom();
            for (size_t i = 0; i < s.pts.size(); ++i) {                   // both ends of a flat step move together
                const bool flat = i > 0 && std::abs(self->impl->shape.pts[i].y - self->impl->shape.pts[i - 1].y) < 1e-4f;
                s.pts[i].y = flat ? s.pts[i - 1].y : rnd.nextFloat();
            }
            apply(s);
        });
        menu.addItem("Random steps", [apply] {
            LfoShape s; s.pts.clear(); auto& rnd = juce::Random::getSystemRandom();
            const int n = gridColumns > 0 ? gridColumns : 8;
            for (int i = 0; i < n; ++i) { const float y = rnd.nextFloat(); s.pts.push_back({ (float) i / (float) n, y, 0 }); s.pts.push_back({ (float) (i + 1) / (float) n, y, 0 }); }
            apply(s);
        });
        menu.addSeparator();
        for (const char* hint : { "Double-click: add or remove a point", "Drag a line: bend it", "Option-drag: draw steps", "Shift: ignore the grid" }) menu.addItem(String(hint), false, false, nullptr);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition().withDeletionCheck(*this));
        return;
    }
    m.last = e.position;
    if (e.mods.isAltDown()) { m.drag = { Impl::Steps, -1 }; m.lastColumn = -1; mouseDrag(e); return; }
    m.drag = m.hit(e.position, r);
    if (m.drag.kind == Impl::Point) m.offset = Impl::screen(m.shape.pts[(size_t) m.drag.i], r) - e.position;
    else if (m.drag.kind == Impl::Segment) m.raw = m.shape.pts[(size_t) m.drag.i].c;
    else if (m.drag.kind == Impl::Edge) m.offset = Impl::screen(m.shape.pts[(size_t) m.drag.i], r) - e.position;
    if (m.drag.kind != Impl::Nothing) repaint();
}

void LfoView::mouseDrag(const juce::MouseEvent& e) {
    auto& m = *impl;
    const auto r = Impl::plot(getLocalBounds().toFloat());
    auto& pts = m.shape.pts;
    const bool free = e.mods.isShiftDown();
    const auto delta = e.position - m.last;
    auto toShape = [&](Pt p) { return Pt(jlimit(0.f, 1.f, (p.x - r.getX()) / r.getWidth()), jlimit(0.f, 1.f, (r.getBottom() - p.y) / r.getHeight())); };

    if (m.drag.kind == Impl::Steps) {
        const int n = gridColumns > 0 ? gridColumns : 16;
        const Pt at = toShape(e.position);
        const int column = jlimit(0, n - 1, (int) (at.x * (float) n));
        const float y = free ? at.y : Impl::snap(at.y, gridRows);
        const int from = m.lastColumn < 0 ? column : m.lastColumn;
        bool ok = true;
        for (int k = from;; k += column > from ? 1 : -1) {              // fill the columns a fast move skipped
            const float yy = column == from || k == column ? y : (k == from ? m.lastY : juce::jmap((float) (k - from) / (float) (column - from), m.lastY, y));
            if (k != from || column == from) ok = paintStep(m.shape, (float) k / (float) n, (float) (k + 1) / (float) n, free ? yy : Impl::snap(yy, gridRows)) && ok;
            if (k == column) break;
        }
        m.lastColumn = column; m.lastY = y; m.drag.i = column;
        juce::ignoreUnused(ok);                                          // over 64 points: that step is simply not drawn
        m.edited();
    } else if (m.drag.kind == Impl::Point) {
        if (m.twin >= 0 && std::abs(e.position.x - e.mouseDownPosition.x) > 1.5f) { if (e.position.x > e.mouseDownPosition.x) m.drag.i = m.twin; m.twin = -1; }
        const Pt at = toShape(e.position + m.offset);
        m.movePoint(m.drag.i, free ? at.x : Impl::snap(at.x, gridColumns), free ? at.y : Impl::snap(at.y, gridRows));
        m.edited();
    } else if (m.drag.kind == Impl::Segment) {
        auto& a = pts[(size_t) m.drag.i]; const auto& b = pts[(size_t) m.drag.i + 1];
        const float up = -delta.y / r.getHeight() * (free ? 0.2f : 1.f) * 1.8f;
        m.raw = jlimit(-1.f, 1.f, m.raw + (b.y >= a.y ? -up : up));
        a.c = std::abs(m.raw) < 0.03f ? 0.f : m.raw;                     // easy to get back to a straight line
        m.edited();
    } else if (m.drag.kind == Impl::Edge) {
        auto &a = pts[(size_t) m.drag.i], &b = pts[(size_t) m.drag.i + 1];
        const float x = toShape(e.position + m.offset).x;
        a.x = b.x = jlimit(pts[(size_t) m.drag.i - 1].x, pts[(size_t) m.drag.i + 2].x, free ? x : Impl::snap(x, gridColumns));
        m.edited();
    } else return;
    m.last = e.position;
    repaint();
}

void LfoView::mouseUp(const juce::MouseEvent& e) {
    auto& m = *impl;
    if (m.drag.kind == Impl::Nothing && ! m.uncommitted) return;
    m.drag = {};
    m.hover = contains(e.getPosition()) ? m.hit(e.position, Impl::plot(getLocalBounds().toFloat())) : Impl::Hit {};
    frame(); repaint();
}

void LfoView::mouseDoubleClick(const juce::MouseEvent& e) {
    auto& m = *impl;
    if (e.mods.isPopupMenu() || e.mods.isAltDown()) return;
    const auto r = Impl::plot(getLocalBounds().toFloat());
    auto& pts = m.shape.pts;
    const auto h = m.hit(e.position, r);
    m.drag = {};
    if (h.kind == Impl::Point) {
        if (h.i > 0 && h.i + 1 < (int) pts.size()) { pts.erase(pts.begin() + h.i); m.hover = {}; m.edited(); }
    } else if (pts.size() < (size_t) ichor::kMaxShapePoints) {
        const bool free = e.mods.isShiftDown();
        float x = jlimit(0.f, 1.f, (e.position.x - r.getX()) / r.getWidth()), y = jlimit(0.f, 1.f, (r.getBottom() - e.position.y) / r.getHeight());
        if (! free) { x = Impl::snap(x, gridColumns); y = Impl::snap(y, gridRows); }
        if (const int i = insertOnCurve(m.shape, x); i >= 0) {
            m.movePoint(i, x, y);
            m.hover = { Impl::Point, i };                                // not a drag: the button is already up when this arrives
            m.edited();
        }
    }
    repaint();
}

// ================================================================ ArpView
struct ArpView::Impl {
    enum Zone { None, Bar, Tie, Semi };
    static constexpr int N = ichor::kArpSteps;
    SharedShades shades;
    std::array<ichor::ArpStep, N> steps;
    std::array<bool, N> edited {};
    int length = 0, live = -2; bool active = false;
    Zone drag = None; int step = -1, lastStep = -1; bool moved = false;
    float lastVel = 0; int startSemis = 0; bool tieTo = false; Pt last;

    struct Grid { Rect area; int shown = 16, perRow = 16, rows = 1; float w = 0, h = 0, tie = 0, semi = 0; };
    Grid grid(Rect all) const {
        Grid g; g.area = plotIn(all, 6.f, 5.f, 6.f, 5.f);
        const int needed = jlimit(8, N, (length + 7) / 8 * 8);
        g.shown = jlimit(needed, jmax(needed, (int) N), (int) (g.area.getWidth() / 24.f) / 8 * 8);
        g.rows = g.shown >= 16 && g.area.getWidth() / (float) g.shown < 15.f && g.area.getHeight() >= 130.f ? 2 : 1;
        g.perRow = g.shown / g.rows;
        g.w = g.area.getWidth() / (float) g.perRow;
        g.h = (g.area.getHeight() - (float) (g.rows - 1) * 8.f) / (float) g.rows;
        g.tie = jmin(jlimit(7.f, 12.f, g.h * 0.09f), g.h * 0.18f);
        g.semi = jmin(jlimit(12.f, 20.f, g.h * 0.15f), g.h * 0.3f);
        return g;
    }
    static Rect cell(const Grid& g, int i) { return { g.area.getX() + (float) (i % g.perRow) * g.w, g.area.getY() + (float) (i / g.perRow) * (g.h + 8.f), g.w, g.h }; }
    static Rect bar(const Grid& g, int i) { return cell(g, i).withTrimmedBottom(g.tie + g.semi + 3.f).reduced(jlimit(0.7f, 2.5f, g.w * 0.09f), 0); }
    static int at(const Grid& g, Pt p) {
        const int row = jlimit(0, g.rows - 1, (int) ((p.y - g.area.getY()) / (g.h + 8.f))), col = jlimit(0, g.perRow - 1, (int) ((p.x - g.area.getX()) / g.w));
        return row * g.perRow + col;
    }
    static Zone zone(const Grid& g, int i, Pt p) {
        const float up = cell(g, i).getBottom() - p.y;
        return up < g.semi + 1.f ? Semi : (up < g.semi + g.tie + 3.f ? Tie : Bar);
    }
    void put(int i, ichor::ArpStep s) { if (! (steps[(size_t) i] == s)) { steps[(size_t) i] = s; edited[(size_t) i] = true; } }
    bool commit(IchorProcessor& p) {
        bool any = false;
        for (int i = 0; i < N; ++i) if (std::exchange(edited[(size_t) i], false)) { p.setArpStep(i, steps[(size_t) i]); any = true; }
        return any;
    }
};

ArpView::ArpView(Ctx& c) : ctx(c), impl(std::make_unique<Impl>()) {
    for (int i = 0; i < Impl::N; ++i) impl->steps[(size_t) i] = ctx.proc.arpStep(i);
    impl->length = ichor::asInt(basePlain(ctx, arp(ArpLength)));
    ctx.proc.structureChanged.addChangeListener(this);
    ctx.clock.add(this);
}
ArpView::~ArpView() {
    ctx.clock.remove(this);
    ctx.proc.structureChanged.removeChangeListener(this);
    impl->commit(ctx.proc);
}

void ArpView::changeListenerCallback(juce::ChangeBroadcaster*) {
    auto& m = *impl;
    if (m.drag != Impl::None) return;
    bool changed = false;
    for (int i = 0; i < Impl::N; ++i)
        if (const auto s = ctx.proc.arpStep(i); ! m.edited[(size_t) i] && ! (s == m.steps[(size_t) i])) { m.steps[(size_t) i] = s; changed = true; }
    if (changed) repaint();
}

void ArpView::frame() {
    auto& m = *impl;
    if (m.commit(ctx.proc)) repaint();
    if (! onPage(*this)) return;
    const int length = ichor::asInt(basePlain(ctx, arp(ArpLength)));
    const bool active = isOn(ctx, arp(ArpOn)) && isOn(ctx, arp(ArpPattern));
    const int live = active ? telemetry(ctx).arpStep.load(std::memory_order_relaxed) : -1;
    if (length != m.length || active != m.active) { m.length = length; m.active = active; m.live = live; repaint(); return; }
    if (live == m.live) return;
    const auto g = m.grid(getLocalBounds().toFloat());
    for (const int i : { m.live, live }) if (i >= 0 && i < g.shown) repaint(Impl::cell(g, i).expanded(1.f, 5.f).getSmallestIntegerContainer());
    m.live = live;
}

void ArpView::paint(Graphics& g) {
    const auto& m = *impl;
    Shades& shades = *impl->shades;
    const auto& t = ctx.theme;
    const auto all = getLocalBounds().toFloat();
    if (tooSmall(g, t, all)) return;
    const auto o = m.grid(all);
    const Colour base = m.active ? t.accent : mix(t.accent, t.textDim, 0.45f);
    {
        const Screen clip(g, t, all);
        const bool faint = ! m.active && m.drag == Impl::None;                  // the steps only play with the arp and its pattern on
        if (faint) g.beginTransparencyLayer(0.42f);
        g.setFont(t.numberFont(jlimit(8.f, 11.f, o.w * 0.42f)));
        for (int i = 0; i < o.shown; ++i) {
            const auto& s = m.steps[(size_t) i];
            const auto cell = Impl::cell(o, i), bar = Impl::bar(o, i);
            if (! g.clipRegionIntersects(cell.expanded(o.w, 0).getSmallestIntegerContainer())) continue;
            const float dim = i < m.length ? 1.f : 0.28f;
            const bool lit = i == m.live;
            const float corner = jmin(t.corner * 0.6f, bar.getWidth() * 0.3f, 4.f);
            const Colour c = lit ? mix(base, t.text, 0.4f) : base;
            if (lit) { g.setColour(base.withMultipliedAlpha(0.18f)); g.fillRect(cell.expanded(0, 4.f)); }
            if (i % 4 == 0 && i % o.perRow != 0) { g.setColour(t.line.withMultipliedAlpha(0.8f)); g.fillRect(Rect(cell.getX() - 0.5f, cell.getY(), 1.f, cell.getHeight())); }

            // velocity bar
            g.setColour(t.grid.withMultipliedAlpha(dim * (i / 4 % 2 == 0 ? 1.f : 0.7f))); g.fillRoundedRectangle(bar, corner);
            const auto fill = bar.withTrimmedTop(bar.getHeight() * (1.f - s.vel));
            if (s.on) {
                Path shape; shape.addRoundedRectangle(fill, corner);
                shades.fill(g, *this, shape, Shades::ramp(c.withMultipliedAlpha(dim), bar.getY(), c.withMultipliedAlpha(dim * 0.55f), bar.getBottom()));
                g.setColour(mix(c, t.text, 0.35f).withMultipliedAlpha(dim)); g.fillRoundedRectangle(fill.withHeight(jmin(2.f, jmax(1.f, fill.getHeight()))), 1.f);
            } else { g.setColour(t.textDim.withMultipliedAlpha(dim * 0.35f)); g.drawRoundedRectangle(fill.reduced(0.5f), corner, 1.f); }

            // tie: a link into the next step
            const float ty = bar.getBottom() + 1.5f + o.tie * 0.5f;
            if (s.tie && s.on) {
                g.setColour(c.withMultipliedAlpha(dim));
                g.fillRoundedRectangle(Rect(cell.getCentreX() - 2.f, ty - 1.75f, o.w + 4.f, 3.5f), 1.75f);
                dot(g, { cell.getCentreX(), ty }, jmin(3.2f, o.w * 0.3f));
            } else { g.setColour(t.textDim.withMultipliedAlpha(0.4f * dim)); dot(g, { cell.getCentreX(), ty }, 1.2f); }

            // semitones
            const auto semi = cell.withTop(cell.getBottom() - o.semi).reduced(jlimit(0.7f, 2.f, o.w * 0.08f), 0);
            g.setColour(t.grid.withMultipliedAlpha(dim * 0.8f)); g.fillRoundedRectangle(semi, jmin(corner, 3.f));
            if (s.semis != 0) {
                const float half = semi.getHeight() * 0.5f, h = half * (float) s.semis / 24.f;
                if (o.w >= 17.f) { g.setColour(c.withMultipliedAlpha(dim * 0.28f)); g.fillRoundedRectangle(semi, jmin(corner, 3.f)); }      // the number says how far
                else { g.setColour(c.withMultipliedAlpha(dim * 0.9f)); g.fillRect(h > 0 ? Rect(semi.getX(), semi.getCentreY() - h, semi.getWidth(), h) : Rect(semi.getX(), semi.getCentreY(), semi.getWidth(), -h)); }
            }
            if (o.w >= 17.f) {
                g.setColour((s.semis != 0 ? t.text : t.textDim.withMultipliedAlpha(0.7f)).withMultipliedAlpha(i < m.length ? 1.f : 0.4f));
                g.drawText(s.semis > 0 ? "+" + String(s.semis) : String(s.semis), semi.expanded(2.f, 0), juce::Justification::centred, false);
            }
        }
        if (m.length < o.shown) {                                              // end of the pattern
            const auto end = Impl::cell(o, m.length - 1);
            g.setColour(t.textDim); g.fillRect(Rect(end.getRight() - 0.75f, end.getY(), 1.5f, end.getHeight()));
        }
        if (faint) g.endTransparencyLayer();
    }
    if (m.drag != Impl::None && m.moved && m.step >= 0 && m.step < o.shown && m.drag != Impl::Tie) {
        const auto& s = m.steps[(size_t) m.step];
        const auto cell = Impl::cell(o, m.step);
        paintReadout(g, t, m.drag == Impl::Bar ? "VEL " + String(juce::roundToInt(s.vel * 100.f)) + " %" : (s.semis > 0 ? "+" : "") + String(s.semis) + " st",
                     { cell.getCentreX(), m.drag == Impl::Bar ? m.last.y : cell.getBottom() - o.semi }, all);
    }
}

void ArpView::mouseDown(const juce::MouseEvent& e) {
    auto& m = *impl;
    const auto g = m.grid(getLocalBounds().toFloat());
    const int i = Impl::at(g, e.position);
    const auto zone = Impl::zone(g, i, e.position);
    if (e.mods.isPopupMenu()) {
        const juce::Component::SafePointer<ArpView> self(this);
        auto edit = [self](auto&& change) { return [self, change] { if (self != nullptr) { change(*self->impl); self->frame(); self->repaint(); } }; };
        juce::PopupMenu menu, semis;
        const auto s = m.steps[(size_t) i];
        for (const int n : { 24, 12, 7, 5, 4, 3, 0, -5, -7, -12, -24 })
            semis.addItem(n > 0 ? "+" + String(n) : String(n), true, s.semis == n, edit([i, n](Impl& x) { auto v = x.steps[(size_t) i]; v.semis = n; x.put(i, v); }));
        menu.addSectionHeader("Step " + String(i + 1));
        menu.addItem("Tie to next step", true, s.tie, edit([i](Impl& x) { auto v = x.steps[(size_t) i]; v.tie = ! v.tie; x.put(i, v); }));
        menu.addSubMenu("Transpose", semis);
        menu.addSeparator();
        auto rotate = [](int by) { return [by](Impl& x) { const auto was = x.steps; const int n = jmax(1, x.length); for (int k = 0; k < n; ++k) x.put(k, was[(size_t) ((k + by + n) % n)]); }; };
        menu.addItem("Rotate left", edit(rotate(1)));
        menu.addItem("Rotate right", edit(rotate(-1)));
        menu.addItem("Randomise velocities", edit([](Impl& x) { for (int k = 0; k < Impl::N; ++k) { auto v = x.steps[(size_t) k]; v.vel = 0.35f + 0.65f * juce::Random::getSystemRandom().nextFloat(); x.put(k, v); } }));
        menu.addItem("Reset all steps", edit([](Impl& x) { for (int k = 0; k < Impl::N; ++k) x.put(k, {}); }));
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition().withDeletionCheck(*this));
        return;
    }
    m.step = m.lastStep = i; m.moved = false; m.last = e.position; m.drag = zone;
    auto s = m.steps[(size_t) i];
    m.lastVel = s.vel; m.startSemis = s.semis;
    if (zone == Impl::Tie) { m.tieTo = ! s.tie; s.tie = m.tieTo; if (m.tieTo) s.on = true; m.put(i, s); }
    if (zone == Impl::Semi && e.getNumberOfClicks() == 2) { s.semis = 0; m.startSemis = 0; m.put(i, s); }
    repaint();
}

void ArpView::mouseDrag(const juce::MouseEvent& e) {
    auto& m = *impl;
    if (m.drag == Impl::None) return;
    if (! m.moved && e.position.getDistanceFrom(e.mouseDownPosition) < 3.f) return;
    const bool first = ! std::exchange(m.moved, true);
    const auto g = m.grid(getLocalBounds().toFloat());
    m.last = e.position;
    if (m.drag == Impl::Semi) {
        auto s = m.steps[(size_t) m.step];
        s.semis = jlimit(-24, 24, m.startSemis + juce::roundToInt((e.mouseDownPosition.y - e.position.y) / 6.f));
        m.put(m.step, s);
        repaint(); return;
    }
    // Bars and ties are painted across steps; shift stays on the first one.
    int i = e.mods.isShiftDown() ? m.step : Impl::at(g, e.position);
    if (g.rows > 1 && i / g.perRow != m.step / g.perRow) i = m.step / g.perRow * g.perRow + i % g.perRow;      // stay in the row where the drag began
    const auto bar = Impl::bar(g, i);
    const float vel = jlimit(0.02f, 1.f, (bar.getBottom() - e.position.y) / bar.getHeight());
    const int from = first ? i : m.lastStep;
    for (int k = from;; k += i > from ? 1 : -1) {
        auto s = m.steps[(size_t) k];
        if (m.drag == Impl::Tie) { s.tie = m.tieTo; if (m.tieTo) s.on = true; }
        else { s.vel = k == i ? vel : (k == from ? s.vel : juce::jmap((float) (k - from) / (float) (i - from), m.lastVel, vel)); s.on = true; }
        m.put(k, s);
        if (k == i) break;
    }
    m.lastStep = m.step = i; m.lastVel = vel;
    repaint();
}

void ArpView::mouseUp(const juce::MouseEvent&) {
    auto& m = *impl;
    if (m.drag == Impl::Bar && ! m.moved) { auto s = m.steps[(size_t) m.step]; s.on = ! s.on; m.put(m.step, s); }
    m.drag = Impl::None; m.moved = false;
    frame(); changeListenerCallback(nullptr); repaint();         // changes to the sound were left aside during the drag
}

} // namespace ui
