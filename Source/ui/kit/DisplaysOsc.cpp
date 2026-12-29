#include "DisplaysUtil.h"
#include "dsp/Resample.h"

namespace ui {

using namespace disp;
using namespace ichor::P;
namespace P = ichor::P;

// ================================================================ WavetableView
struct WavetableView::Impl {
    const ichor::Wavetable* table = nullptr;
    int tableIndex = -1;
    std::shared_ptr<const ichor::TableData> ownData; std::shared_ptr<const ichor::Wavetable> own;      // the sound's own table, if that is what plays
    float base = -1, live = -1;
    bool on = false;
    Gesture gesture;
    float raw = 0; Pt mouse;
    SharedShades shades;

    // ---- 3D stack ----
    // A real perspective about one vanishing point, so spacing, width and height all shrink together. The stack is an image
    // rendered once per table and size with a floating horizon: hidden parts are never drawn, so it needs no opaque
    // fill and works on any themed background. The horizons are kept to slot the live cycle in at the right depth.
    struct Row { float yMid = 0, amp = 0, x0 = 0, x1 = 0; };
    static constexpr float kFar = 0.72f, kStep = 0.5f;               // scale of the last frame; column width in px
    juce::Image stack;
    const ichor::Wavetable* stackTable = nullptr;
    Colour stackTint; Rect stackPlot; float stackScale = 0; Pt stackAt;
    int rows = 0, cols = 0;
    std::vector<float> horizon;                                       // [row][column]: highest y drawn by rows 0..row
    Rect plot;

    Row rowAt(float depth) const {
        const float amp0 = plot.getHeight() * 0.25f, w0 = plot.getWidth() * 0.84f;
        const float s = 1.f / (1.f + depth * (1.f / kFar - 1.f)), t = (1.f - s) / (1.f - kFar);
        Row r;
        r.amp = amp0 * s;
        r.yMid = juce::jmap(t, plot.getBottom() - amp0, plot.getY() + amp0 * kFar);
        r.x0 = juce::jmap(t, plot.getX(), plot.getRight() - w0 * kFar);
        r.x1 = r.x0 + w0 * s;
        return r;
    }
    float columnX(int c) const { return plot.getX() + (float) c * kStep; }

    // Screen y of one cycle in every column it covers.
    void trace(float depth, std::vector<float>& ys, int& first, int& last) const {
        static constexpr int N = 1024;
        std::array<float, N> cycle;
        table->display(depth, cycle.data(), N);
        const Row r = rowAt(depth);
        first = jmax(0, (int) std::ceil((r.x0 - plot.getX()) / kStep));
        last = jmin(cols - 1, (int) std::floor((r.x1 - plot.getX()) / kStep));
        const float scale = (float) (N - 1) / (r.x1 - r.x0);
        for (int c = first; c <= last; ++c) {
            const float u = jlimit(0.f, (float) N - 1.001f, (columnX(c) - r.x0) * scale);
            const auto i = (size_t) u;
            ys[(size_t) c] = r.yMid - r.amp * (cycle[i] + (cycle[i + 1] - cycle[i]) * (u - (float) i));
        }
    }

    // Splits a trace into the stretches in front of the horizon; adds each to `lines` and, closed downwards, to `faces`.
    void visible(const std::vector<float>& ys, int first, int last, const float* above, float floorY, float lift, Path& lines, Path& faces) const {
        for (int c = first; c <= last;) {
            if (ys[(size_t) c] >= above[c]) { ++c; continue; }
            const int from = c;
            while (c <= last && ys[(size_t) c] < above[c]) ++c;
            lines.startNewSubPath(columnX(from), ys[(size_t) from]);
            for (int i = from + 1; i < c; ++i) lines.lineTo(columnX(i), ys[(size_t) i]);
            faces.startNewSubPath(columnX(from), ys[(size_t) from]);
            for (int i = from + 1; i < c; ++i) faces.lineTo(columnX(i), ys[(size_t) i]);
            for (int i = c - 1; i >= from; --i) faces.lineTo(columnX(i), jmax(ys[(size_t) i], jmin(above[i] - lift, floorY)));
            faces.closeSubPath();
        }
    }

    void buildStack(Rect area, float scale, Pt at, Colour tint, const Theme& t) {
        stackPlot = plot = area; stackScale = scale; stackAt = at; stackTint = tint; stackTable = table;
        cols = jmax(2, (int) (plot.getWidth() / kStep) + 1);
        rows = jlimit(9, 32, (int) (plot.getHeight() * 0.57f / 5.6f));
        horizon.assign((size_t) (rows * cols), 1e6f);
        std::vector<float> ys((size_t) cols), top((size_t) cols, 1e6f);

        const int w = jmax(1, juce::roundToInt((area.getRight() + 3.f) * scale)), h = jmax(1, juce::roundToInt((area.getBottom() + 3.f) * scale));
        stack = juce::Image(juce::Image::ARGB, w, h, true);
        Graphics g(stack);
        g.addTransform(juce::AffineTransform::translation(-at.x, -at.y).scaled(scale));
        const float weight = line(t, plot.getHeight() > 140.f ? 1.1f : 0.9f);
        for (int k = 0; k < rows; ++k) {
            const float depth = (float) k / (float) (rows - 1);
            int first = 0, last = 0;
            trace(depth, ys, first, last);
            const Row r = rowAt(depth);
            Path lines, faces;
            visible(ys, first, last, top.data(), r.yMid + r.amp, 0.f, lines, faces);
            const float fade = std::pow(1.f - depth, 0.8f);
            const float solid = 0.06f + 0.16f * fade;
            g.setGradientFill(juce::ColourGradient::vertical(tint.withMultipliedAlpha(solid), r.yMid - r.amp, tint.withMultipliedAlpha(solid * 0.12f), r.yMid + r.amp)); g.fillPath(faces);
            g.setColour(tint.withMultipliedAlpha(0.24f + 0.36f * fade)); strokeSheer(g, lines, weight);
            for (int c = first; c <= last; ++c) top[(size_t) c] = jmin(top[(size_t) c], ys[(size_t) c]);
            std::copy(top.begin(), top.end(), horizon.begin() + k * cols);
        }
    }

    void paintStack(Graphics& g, const PixelGrid& grid, Rect area, Colour tint, Colour hot, const Theme& t) {
        const Pt at = grid.snap({});
        if (stackTable != table || stackPlot != area || stackScale != grid.scale || at.getDistanceFrom(stackAt) > 0.02f || stackTint != tint || stack.isNull()) buildStack(area, grid.scale, at, tint, t);

        std::vector<float> ys((size_t) cols), open((size_t) cols, 1e6f);
        int first = 0, last = 0;
        trace(live, ys, first, last);
        const int inFront = (int) std::ceil(live * (float) (rows - 1) - 1e-4f) - 1;      // last row nearer than the live cycle
        const float* above = inFront >= 0 ? horizon.data() + inFront * cols : open.data();
        const Row r = rowAt(live);
        Path lines, faces, ghost;
        visible(ys, first, last, above, r.yMid + r.amp, 0.7f, lines, faces);
        {
            const Graphics::ScopedSaveState s(g);                    // rows behind the live cycle must not show through it
            Path outside(faces); outside.addRectangle(area.expanded(4.f)); outside.setUsingNonZeroWinding(false);
            g.reduceClipRegion(outside);
            g.setOpacity(1.f);
            g.drawImageTransformed(stack, grid.place(stackAt));
        }
        {
            const Graphics::ScopedSaveState s(g);                    // tint the face, but not the bare edge sticking out past the row in front
            if (inFront >= 0) g.reduceClipRegion(area.withRight(rowAt((float) inFront / (float) (rows - 1)).x1).getSmallestIntegerContainer());
            g.setColour(hot.withMultipliedAlpha(0.18f)); g.fillPath(faces);
        }
        ghost.startNewSubPath(columnX(first), ys[(size_t) first]);
        for (int c = first + 1; c <= last; ++c) ghost.lineTo(columnX(c), ys[(size_t) c]);
        g.setColour(hot.withMultipliedAlpha(0.55f)); strokeSheer(g, ghost, line(t, 1.2f));
        g.setColour(hot); g.strokePath(lines, pen(line(t, plot.getHeight() > 140.f ? 2.4f : 1.8f)));
    }

    // ---- single cycle ----
    Path cycle(Rect r) const {
        const int n = jlimit(64, 1600, (int) (r.getWidth() * 2.f));
        std::vector<float> v((size_t) n);
        table->display(live, v.data(), n);
        Path p; p.preallocateSpace(n * 3 + 8);
        for (int i = 0; i < n; ++i) {
            const Pt q(r.getX() + r.getWidth() * (float) i / (float) (n - 1), r.getCentreY() - v[(size_t) i] * r.getHeight() * 0.5f);
            i == 0 ? p.startNewSubPath(q) : p.lineTo(q);
        }
        return p;
    }

    // ---- ribbon ----
    juce::Image ribbon, ribbonOnGrid;                                 // the second is the first at screen resolution
    float ribbonScale = 0; Rect ribbonArea;
    const ichor::Wavetable* ribbonTable = nullptr; Colour ribbonTint; bool ribbonTall = false;

    void buildRibbon(bool tall, Colour tint, const Theme& t) {
        ribbonTable = table; ribbonTint = tint; ribbonTall = tall;
        constexpr int along = 256, across = 128;
        ribbon = juce::Image(juce::Image::RGB, tall ? across : along, tall ? along : across, false);
        std::array<Colour, 256> lut;
        for (int i = 0; i < 256; ++i) {
            const float v = (float) i / 255.f;
            lut[(size_t) i] = v < 0.72f ? mix(t.display, tint, std::pow(v / 0.72f, 1.35f)) : mix(tint, t.text, (v - 0.72f) / 0.28f * 0.62f);
        }
        const juce::Image::BitmapData px(ribbon, juce::Image::BitmapData::writeOnly);
        std::array<float, across> v;
        for (int a = 0; a < along; ++a) {
            table->display((float) a / (float) (along - 1), v.data(), across);
            for (int b = 0; b < across; ++b) {
                const Colour c = lut[(size_t) jlimit(0, 255, juce::roundToInt((v[(size_t) b] * 0.5f + 0.5f) * 255.f))];
                tall ? px.setPixelColour(b, along - 1 - a, c) : px.setPixelColour(a, b, c);
            }
        }
    }
};

WavetableView::WavetableView(Ctx& c, int o, Style s) : ctx(c), osc(o), style(s), impl(std::make_unique<Impl>()) {
    setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    ctx.clock.add(this);
}
WavetableView::~WavetableView() { ctx.clock.remove(this); }

void WavetableView::setOsc(int o) { if (o != osc) { impl->gesture.end(); osc = o; frame(); repaint(); } }

void WavetableView::frame() {
    if (! onPage(*this)) return;
    auto& m = *impl;
    const int index = ichor::asInt(basePlain(ctx, P::osc(osc, OscTable)));
    const float base = baseNorm(ctx, P::osc(osc, OscPos)), live = liveNorm(ctx, P::osc(osc, OscPos));
    const bool on = isOn(ctx, P::osc(osc, OscOn));
    auto mine = isOn(ctx, P::oscMore(osc, P::OmOwn)) ? ctx.proc.ownTable(osc) : nullptr;
    if (mine != m.ownData) {
        m.ownData = std::move(mine);
        m.own = m.ownData != nullptr ? ichor::buildTable(*m.ownData) : nullptr;
        m.stackTable = m.ribbonTable = nullptr;                  // the next table may stand where a freed one stood
        m.table = m.own.get(); m.tableIndex = -1; m.live = -1;
    }
    if (m.own == nullptr && (index != m.tableIndex || m.table == nullptr)) { m.table = ichor::WavetableBank::instance().ensure(index); m.tableIndex = index; m.live = -1; }
    if (on == m.on && base == m.base && std::abs(live - m.live) < 0.0015f && (live == m.live || (live > 0 && live < 1))) return;
    m.on = on; m.base = base; m.live = live;
    repaint();
}

void WavetableView::paint(Graphics& g) {
    auto& m = *impl;
    if (m.table == nullptr) frame();
    if (m.table == nullptr) { ctx.theme.paintDisplay(g, getLocalBounds().toFloat()); return; }
    const auto& t = ctx.theme;
    const auto all = getLocalBounds().toFloat();
    if (tooSmall(g, t, all)) return;
    const Colour full = t.osc[(size_t) osc], tint = m.on ? full : dimmed(t, full), hot = mix(tint, t.text, m.on ? 0.35f : 0.15f);
    {
        const Screen clip(g, t, all);
        const float pad = jlimit(4.f, 12.f, jmin(all.getWidth(), all.getHeight()) * 0.055f);
        const auto r = all.reduced(pad);
        if (r.getWidth() < 8.f || r.getHeight() < 8.f) return;
        const PixelGrid grid(g, *this);
        if (style == Style::Stack3D) m.paintStack(g, grid, r, tint, hot, t);
        else if (style == Style::Ribbon) {
            const bool tall = r.getHeight() > r.getWidth();
            if (m.ribbonTable != m.table || m.ribbonTint != tint || m.ribbonTall != tall || m.ribbon.isNull()) { m.buildRibbon(tall, tint, t); m.ribbonScale = 0; }
            if (m.ribbonScale != grid.scale || m.ribbonArea != all) {
                m.ribbonScale = grid.scale; m.ribbonArea = all;
                m.ribbonOnGrid = juce::Image(juce::Image::RGB, (int) std::ceil(all.getWidth() * grid.scale) + 1, (int) std::ceil(all.getHeight() * grid.scale) + 1, true);
                Graphics big(m.ribbonOnGrid);
                big.setImageResamplingQuality(Graphics::highResamplingQuality);
                big.drawImage(m.ribbon, m.ribbonOnGrid.getBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
            }
            g.setOpacity(1.f);
            g.drawImageTransformed(m.ribbonOnGrid, grid.place(grid.snap({})));
            const auto in = all.reduced(3.f);
            auto marker = [&](float pos, Colour c, float w, float head) {
                Path p;
                if (tall) {
                    const float y = in.getBottom() - pos * in.getHeight();
                    p.addRectangle(all.getX(), y - w * 0.5f, all.getWidth(), w);
                    if (head > 0) { p.addTriangle(all.getX(), y - head, all.getX(), y + head, all.getX() + head * 1.3f, y); p.addTriangle(all.getRight(), y - head, all.getRight(), y + head, all.getRight() - head * 1.3f, y); }
                } else {
                    const float x = in.getX() + pos * in.getWidth();
                    p.addRectangle(x - w * 0.5f, all.getY(), w, all.getHeight());
                    if (head > 0) { p.addTriangle(x - head, all.getY(), x + head, all.getY(), x, all.getY() + head * 1.3f); p.addTriangle(x - head, all.getBottom(), x + head, all.getBottom(), x, all.getBottom() - head * 1.3f); }
                }
                g.setColour(t.display.withAlpha(0.75f)); g.strokePath(p, pen(2.4f));
                g.setColour(c); g.fillPath(p);
            };
            if (std::abs(m.base - m.live) > 0.002f) marker(m.base, t.textDim, 1.2f, 0.f);
            marker(m.live, t.text, line(t, 2.f), 5.f);
        } else {
            g.setColour(t.grid);
            g.fillRect(Rect(all.getX(), r.getCentreY() - 0.5f, all.getWidth(), 1.f));
            g.setColour(t.grid.withMultipliedAlpha(0.55f));
            for (int i = 1; i < 4; ++i) g.fillRect(Rect(r.getX() + r.getWidth() * (float) i * 0.25f - 0.5f, all.getY(), 1.f, all.getHeight()));
            const auto in = r.reduced(0, r.getHeight() * 0.05f);
            const Path p = m.cycle(in);
            Path fill(p); fill.lineTo(in.getRight(), in.getCentreY()); fill.lineTo(in.getX(), in.getCentreY()); fill.closeSubPath();
            const bool solid = style == Style::Filled;
            const Colour edge = tint.withMultipliedAlpha(solid ? 0.95f : 0.20f);
            m.shades->fill(g, *this, fill, { edge, tint.withMultipliedAlpha(solid ? 0.45f : 0.02f), edge, in.getY(), in.getBottom() });
            g.setColour(solid ? hot : tint); g.strokePath(p, pen(line(t, all.getHeight() > 140.f ? 2.2f : 1.7f)));
        }
    }
    if (m.gesture.active()) paintReadout(g, t, "WT POS  " + valueText(ctx, P::osc(osc, OscPos)), { all.getRight(), all.getY() }, all);
}

void WavetableView::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu()) return;
    const int p = P::osc(osc, OscPos);
    if (e.getNumberOfClicks() == 2) { impl->gesture.end(); resetParam(ctx, p); frame(); repaint(); return; }
    impl->raw = baseNorm(ctx, p); impl->mouse = e.position;
    impl->gesture.begin(ctx.proc.param(p));
    repaint();
}
void WavetableView::mouseDrag(const juce::MouseEvent& e) {
    auto& m = *impl;
    if (! m.gesture.active()) return;
    const auto d = e.position - m.mouse; m.mouse = e.position;
    const bool tall = getHeight() > getWidth();
    float step = -d.y / jmax(style == Style::Ribbon && tall ? 1.f : 140.f, (float) getHeight());
    if (style == Style::Ribbon && ! tall) step += d.x / (float) jmax(1, getWidth());       // the marker follows the mouse
    m.raw += step * fine(e);
    m.gesture.set(m.raw);
    m.raw = jlimit(-0.15f, 1.15f, m.raw);
    frame(); repaint();
}
void WavetableView::mouseUp(const juce::MouseEvent&) { impl->gesture.end(); repaint(); }

// ================================================================ FilterView
struct FilterView::Impl {
    struct Ids { int on, type, cutoff, res, drive, var, mix, owner; } id {};      // owner: switch of the section around it, -1 if none
    ichor::FilterParams base, live;
    bool on = false, modulated = false, dirty = true, known = false;
    Gesture cutoff, res;
    SharedShades shades;
    Pt raw, last;
    Path baseLine, baseBand, liveLine, liveBand; Rect shape;
    static constexpr float kTop = 24.f, kBottom = -48.f;

    static bool same(const ichor::FilterParams& a, const ichor::FilterParams& b) {
        return a.type == b.type && std::abs(a.cutoff - b.cutoff) <= 0.0008f * b.cutoff && std::abs(a.res - b.res) < 0.001f && std::abs(a.drive - b.drive) < 0.001f
            && std::abs(a.var - b.var) < 0.001f && std::abs(a.mix - b.mix) < 0.001f;
    }
    static float y(float db, Rect r) { return juce::jmap(db, kTop, kBottom, r.getY(), r.getBottom()); }
    // Response line. Where comb teeth get narrower than the line itself it follows their tips and `band` takes the area they fill.
    static void curve(const ichor::FilterParams& p, Rect r, double sr, Path& out, Path& band) {
        constexpr int per = 3, reach = 9;                                       // samples per pixel, half window in pixels
        const int cols = jlimit(24, 900, (int) r.getWidth()), n = cols * per + 1;
        std::vector<float> v((size_t) n), hi((size_t) cols), lo((size_t) cols);
        std::vector<int> turns((size_t) n + 1, 0);
        const auto xAt = [&](float i) { return r.getX() + r.getWidth() * i / (float) (n - 1); };
        for (int i = 0; i < n; ++i) {
            const float db = ichor::filterMagnitudeDb(p, xToHz(xAt((float) i), r), sr);
            v[(size_t) i] = jlimit(r.getY() + 1.f, r.getBottom() + 4.f, y(std::isfinite(db) ? db : kBottom, r));
        }
        for (int i = 1; i < n; ++i) turns[(size_t) i + 1] = turns[(size_t) i] + (i + 1 < n && (v[(size_t) i] - v[(size_t) i - 1]) * (v[(size_t) i + 1] - v[(size_t) i]) < 0 ? 1 : 0);
        out.clear(); band.clear(); out.preallocateSpace(n * 3 + 8);
        std::vector<char> dense((size_t) cols);
        for (int c = 0; c < cols; ++c) {
            const int from = jmax(0, (c - reach) * per), to = jmin(n - 1, (c + reach + 1) * per);
            dense[(size_t) c] = turns[(size_t) to + 1] - turns[(size_t) from + 1] >= 5;
            const auto [a, b] = std::minmax_element(v.begin() + from, v.begin() + to + 1);
            hi[(size_t) c] = *a; lo[(size_t) c] = *b;
        }
        for (const char gap : { (char) 0, (char) 1 })                             // one clean switch-over: close short gaps, then drop short runs
            for (int c = 0; c < cols;) {
                const int from = c;
                while (c < cols && dense[(size_t) c] == gap) ++c;
                if (c - from < 14 && from > 0 && c < cols) std::fill(dense.begin() + from, dense.begin() + c, (char) (1 - gap));
                if (c == from) ++c;
            }
        auto smooth = [&](std::vector<float>& e) {
            const auto was = e;
            for (int c = 0; c < cols; ++c) {
                float sum = 0; int count = 0;
                for (int k = jmax(0, c - reach); k <= jmin(cols - 1, c + reach); ++k) if (dense[(size_t) k]) { sum += was[(size_t) k]; ++count; }
                if (count > 0) e[(size_t) c] = sum / (float) count;
            }
        };
        for (int pass = 0; pass < 2; ++pass) { smooth(hi); smooth(lo); }
        out.startNewSubPath(xAt(0), v[0]);
        for (int c = 0; c < cols;) {
            if (! dense[(size_t) c]) { for (int k = 1; k <= per; ++k) out.lineTo(xAt((float) (c * per + k)), v[(size_t) (c * per + k)]); ++c; continue; }
            const int from = c;
            while (c < cols && dense[(size_t) c]) { out.lineTo(xAt((float) (c * per) + 1.5f), hi[(size_t) c]); ++c; }
            band.startNewSubPath(xAt((float) (from * per) + 1.5f), hi[(size_t) from]);
            for (int k = from + 1; k < c; ++k) band.lineTo(xAt((float) (k * per) + 1.5f), hi[(size_t) k]);
            for (int k = c - 1; k >= from; --k) band.lineTo(xAt((float) (k * per) + 1.5f), lo[(size_t) k]);
            band.closeSubPath();
        }
    }
};

FilterView::FilterView(Ctx& c, int w, Colour tn) : ctx(c), which(-1), impl(std::make_unique<Impl>()) {
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    setWhich(w, tn);
    ctx.clock.add(this);
}
FilterView::~FilterView() { ctx.clock.remove(this); }

void FilterView::setWhich(int w, Colour c) {
    auto& m = *impl;
    m.cutoff.end(); m.res.end();
    tint = c;
    if (w != which) {
        which = w;
        if (w == Main) m.id = { filt(FltOn), filt(FltType), filt(FltCutoff), filt(FltRes), filt(FltDrive), filt(FltVar), filt(FltMix), -1 };
        else if (w == Fx || w == Fx2) { const int u = w == Fx ? FxFilter : FxFilter2; m.id = { fx(u, FfOn), fx(u, FfType), fx(u, FfCutoff), fx(u, FfRes), fx(u, FfDrive), fx(u, FfVar), fx(u, FfMix), -1 }; }
        else { const int o = jlimit(0, ichor::kNumOsc - 1, w); auto i = [o](int p) { return P::osc(o, p); };
               m.id = { i(OscFiltOn), i(OscFiltType), i(OscCutoff), i(OscRes), i(OscDrive), i(OscVar), i(OscFiltMix), i(OscOn) }; }
        m.dirty = true; m.known = false;
    }
    frame(); repaint();
}

void FilterView::frame() {
    if (! onPage(*this)) return;
    auto& m = *impl;
    auto read = [&](auto&& value) { return ichor::FilterParams { ichor::asInt(value(ctx, m.id.type)), value(ctx, m.id.cutoff), value(ctx, m.id.res), value(ctx, m.id.drive), value(ctx, m.id.var), value(ctx, m.id.mix) }; };
    const auto base = read(basePlain), live = read(livePlain);
    const bool on = isOn(ctx, m.id.on) && (m.id.owner < 0 || isOn(ctx, m.id.owner)), modulated = ! Impl::same(live, base);
    const bool moved = ! Impl::same(base, m.base) || (modulated && ! Impl::same(live, m.live));
    if (! moved && on == m.on && modulated == m.modulated && m.known) return;
    if (moved || modulated != m.modulated) { m.base = base; m.live = live; m.dirty = true; }
    m.on = on; m.modulated = modulated; m.known = true;
    repaint();
}

void FilterView::paint(Graphics& g) {
    auto& m = *impl;
    if (! m.known) frame();
    const auto& t = ctx.theme;
    const auto all = getLocalBounds().toFloat(), r = all.reduced(2.f);
    if (tooSmall(g, t, all)) return;
    const Colour c = m.on ? tint : dimmed(t, tint);
    if (m.dirty || m.shape != r) {
        const double sr = ctx.proc.getSampleRate() > 1000 ? ctx.proc.getSampleRate() : 48000.0;
        Impl::curve(m.base, r, sr, m.baseLine, m.baseBand);
        if (m.modulated) Impl::curve(m.live, r, sr, m.liveLine, m.liveBand);
        m.shape = r; m.dirty = false;
    }
    const float x = within(r.getX() + 5.f, r.getRight() - 5.f, hzToX(m.base.cutoff, r));
    Pt knob;
    {
        const Screen clip(g, t, all);
        paintFrequencyGrid(g, t, r);
        for (const float db : { 12.f, 0.f, -12.f, -24.f, -36.f }) {
            if (db != 0.f && r.getHeight() < 100.f) continue;
            g.setColour(t.grid.withMultipliedAlpha(db == 0.f ? 1.f : 0.45f));
            g.fillRect(Rect(r.getX(), Impl::y(db, r) - 0.5f, r.getWidth(), 1.f));
        }
        auto fill = [&](const Path& line, float alpha) {
            Path f(line); f.lineTo(r.getRight(), r.getBottom() + 4.f); f.lineTo(r.getX(), r.getBottom() + 4.f); f.closeSubPath();
            m.shades->fill(g, *this, f, Shades::ramp(c.withMultipliedAlpha(alpha), r.getY(), c.withMultipliedAlpha(alpha * 0.12f), r.getBottom()));
        };
        fill(m.baseLine, 0.38f);
        m.shades->fill(g, *this, m.baseBand, Shades::ramp(c.withMultipliedAlpha(0.55f), r.getY(), c.withMultipliedAlpha(0.12f), r.getBottom()));
        if (m.modulated) {
            const Colour l = mix(c, t.text, 0.25f);
            g.setColour(l.withMultipliedAlpha(0.18f)); g.fillPath(m.liveBand);
            g.setColour(l.withMultipliedAlpha(0.6f)); strokeSheer(g, m.liveLine, line(t, 1.2f));
        }
        g.setColour(c); g.strokePath(m.baseLine, pen(line(t, all.getHeight() > 140.f ? 2.2f : 1.7f)));

        const double sr = ctx.proc.getSampleRate() > 1000 ? ctx.proc.getSampleRate() : 48000.0;
        const float db = ichor::filterMagnitudeDb(m.base, xToHz(x, r), sr);
        knob = { x, within(r.getY() + 7.f, r.getBottom() - 7.f, Impl::y(std::isfinite(db) ? db : Impl::kBottom, r)) };
        g.setColour(c.withMultipliedAlpha(0.35f)); g.fillRect(Rect(x - 0.5f, knob.y, 1.f, r.getBottom() - knob.y));
        paintHandle(g, t, knob, all.getHeight() > 140.f ? 4.5f : 3.5f, c, m.cutoff.active());
    }
    if (m.cutoff.active()) paintReadout(g, t, valueText(ctx, m.id.cutoff) + "   RES " + valueText(ctx, m.id.res), knob, all);
}

void FilterView::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu()) return;
    auto& m = *impl;
    if (e.getNumberOfClicks() == 2) { m.cutoff.end(); m.res.end(); resetParam(ctx, m.id.cutoff); resetParam(ctx, m.id.res); frame(); return; }
    m.raw = { baseNorm(ctx, m.id.cutoff), baseNorm(ctx, m.id.res) }; m.last = e.position;
    m.cutoff.begin(ctx.proc.param(m.id.cutoff)); m.res.begin(ctx.proc.param(m.id.res));
    repaint();
}
void FilterView::mouseDrag(const juce::MouseEvent& e) {
    auto& m = *impl;
    if (! m.cutoff.active()) return;
    const auto d = (e.position - m.last) * fine(e); m.last = e.position;
    m.raw += Pt(d.x / (float) jmax(1, getWidth()), -d.y / jmax(110.f, (float) getHeight() * 0.8f));
    m.cutoff.set(m.raw.x); m.res.set(m.raw.y);
    m.raw = { jlimit(-0.2f, 1.2f, m.raw.x), jlimit(-0.2f, 1.2f, m.raw.y) };
    frame(); repaint();
}
void FilterView::mouseUp(const juce::MouseEvent&) { impl->cutoff.end(); impl->res.end(); repaint(); }
void FilterView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    if (impl->cutoff.active()) return;
    setOnce(ctx, impl->id.res, baseNorm(ctx, impl->id.res) + wheelStep(e, w));
    frame();
}

} // namespace ui
