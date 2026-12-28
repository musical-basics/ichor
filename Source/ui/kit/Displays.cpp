// Shared drawing and analysis helpers of the graph widgets. The widgets themselves are in
// DisplaysOsc.cpp (wavetable, filter), DisplaysMod.cpp (envelope, LFO, arp) and DisplaysPerf.cpp (EQ, scope, meter, keys).
#include "DisplaysUtil.h"

namespace ui::disp {

float wheelStep(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    const float d = std::abs(w.deltaX) > std::abs(w.deltaY) ? -w.deltaX : w.deltaY;
    const float limited = jlimit(-0.12f, 0.12f, (w.isReversed ? -d : d) * 0.25f);
    return limited * fine(e);
}

void paintReadout(Graphics& g, const Theme& t, const String& text, Pt at, Rect bounds) {
    const bool small = bounds.getHeight() < 140.f || bounds.getWidth() < 200.f;
    const auto f = t.numberFont(small ? 10.f : 11.f);
    const float w = std::ceil(juce::GlyphArrangement::getStringWidth(f, text)) + (small ? 8.f : 12.f), h = small ? 15.f : 18.f;
    Rect r(at.x < bounds.getCentreX() ? bounds.getRight() - w - 3.f : bounds.getX() + 3.f, bounds.getY() + 3.f, w, h);
    if (! small) {
        r = { at.x - w * 0.5f, at.y - h - 11.f, w, h };
        if (r.getY() < bounds.getY() + 2.f) r.setY(at.y + 13.f);
        r = r.constrainedWithin(bounds.reduced(3.f));
    }
    const float c = jmin(t.corner, 5.f);
    g.setColour(t.raised.withAlpha(small ? 0.88f : 0.96f)); g.fillRoundedRectangle(r, c);
    g.setColour(t.line); g.drawRoundedRectangle(r.reduced(0.5f), c, 1.f);
    g.setColour(t.text); g.setFont(f); g.drawText(text, r, juce::Justification::centred, false);
}

void paintHandle(Graphics& g, const Theme& t, Pt p, float r, Colour c, bool hot) {
    if (hot) { g.setColour(c.withMultipliedAlpha(0.28f)); dot(g, p, r + 5.f); }
    g.setColour(t.display); dot(g, p, r + 1.6f);
    g.setColour(hot ? mix(c, t.text, 0.45f) : c); dot(g, p, r);
}

PixelGrid::PixelGrid(Graphics& g, const juce::Component& c) : scale(jmax(0.05f, g.getInternalContext().getPhysicalPixelScaleFactor())) {
    const auto* top = c.getTopLevelComponent();
    origin = top->getLocalPoint(&c, Pt()) * (scale / jmax(0.05f, juce::Component::getApproximateScaleFactorForComponent(&c)));
}

void Shades::fill(Graphics& g, const juce::Component& c, const Path& path, const Ramp& r) {
    const auto b = path.getBounds();
    if (b.isEmpty() || r.y1 - r.y0 < 0.5f || ! g.clipRegionIntersects(b.getSmallestIntegerContainer())) return;
    const PixelGrid grid(g, c);
    constexpr float pad = 6.f;                                                 // the end colours carry on past the ramp
    const int w = ((int) (b.getWidth() * grid.scale) + 6 + 63) / 64 * 64, h = (int) std::ceil((r.y1 - r.y0 + 2 * pad) * grid.scale) + 2;
    const uint32_t ka = r.top.getARGB(), km = r.middle.getARGB(), kb = r.bottom.getARGB();
    auto it = std::find_if(entries.begin(), entries.end(), [&](const Entry& e) { return e.a == ka && e.m == km && e.b == kb && e.h == h && e.w >= w && e.w <= w * 2; });
    if (it == entries.end()) {
        if (entries.size() >= 40) entries.erase(std::min_element(entries.begin(), entries.end(), [](const Entry& x, const Entry& y) { return x.used < y.used; }));
        Entry e { ka, km, kb, w, h, 0, juce::Image(juce::Image::ARGB, w, h, true) };
        juce::ColourGradient ramp(r.top, 0.f, pad * grid.scale, r.bottom, 0.f, (r.y1 - r.y0 + pad) * grid.scale, false);
        ramp.addColour(0.5, r.middle);
        Graphics ig(e.image); ig.setGradientFill(ramp); ig.fillAll();
        entries.push_back(std::move(e)); it = entries.end() - 1;
    }
    it->used = ++clock;
    const Graphics::ScopedSaveState s(g);
    g.reduceClipRegion(path);
    g.setOpacity(1.f);
    g.drawImageTransformed(it->image, grid.place(grid.snap({ b.getX() - 1.f / grid.scale, r.y0 - pad })));
}

void paintFrequencyGrid(Graphics& g, const Theme& t, Rect plot) {
    static constexpr float lines[] { 30, 40, 50, 100, 200, 300, 400, 500, 1000, 2000, 3000, 4000, 5000, 10000 };
    const bool dense = plot.getWidth() > 260.f;
    for (const float hz : lines) {
        const bool decade = hz == 100.f || hz == 1000.f || hz == 10000.f;
        if (! decade && ! dense) continue;
        g.setColour(decade ? t.grid : t.grid.withMultipliedAlpha(0.45f));
        g.fillRect(Rect(hzToX(hz, plot) - 0.5f, plot.getY(), 1.f, plot.getHeight()));
    }
    if (plot.getWidth() < 200.f || plot.getHeight() < 90.f) return;
    g.setFont(t.numberFont(9.f)); g.setColour(t.textDim.withMultipliedAlpha(0.8f));
    for (const auto& [hz, name] : { std::pair { 100.f, "100" }, { 1000.f, "1k" }, { 10000.f, "10k" } })
        g.drawText(name, Rect(hzToX(hz, plot) + 4.f, plot.getBottom() - 14.f, 30.f, 11.f), juce::Justification::centredLeft, false);
}

// ---- Spectrum ----
namespace {

// In-place radix-2 FFT, size 4096.
struct Fft {
    static constexpr int kOrder = 12, N = 1 << kOrder;
    std::array<std::complex<float>, N / 2> tw;
    std::array<uint16_t, N> rev;
    std::array<float, N> window;
    Fft() {
        for (int i = 0; i < N / 2; ++i) tw[(size_t) i] = std::polar(1.f, -juce::MathConstants<float>::twoPi * (float) i / (float) N);
        for (int i = 0; i < N; ++i) {
            int r = 0; for (int b = 0; b < kOrder; ++b) r |= ((i >> b) & 1) << (kOrder - 1 - b);
            rev[(size_t) i] = (uint16_t) r;
            window[(size_t) i] = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * (float) i / (float) N);
        }
    }
    void run(std::complex<float>* x) const {
        for (int i = 0; i < N; ++i) if (const int r = rev[(size_t) i]; i < r) std::swap(x[i], x[r]);
        for (int half = 1, stride = N / 2; half < N; half *= 2, stride /= 2)
            for (int start = 0; start < N; start += 2 * half)
                for (int k = 0; k < half; ++k) {
                    const auto w = tw[(size_t) (k * stride)], b = x[start + k + half];
                    const std::complex<float> v(b.real() * w.real() - b.imag() * w.imag(), b.real() * w.imag() + b.imag() * w.real());
                    x[start + k + half] = x[start + k] - v; x[start + k] += v;
                }
    }
};

} // namespace

bool Spectrum::update(const ichor::Engine::Telemetry& t, double sampleRate) {
    static_assert(Fft::N == kSize && kSize < ichor::Engine::Telemetry::kScope);
    static const Fft fft;
    const uint32_t write = t.scopeWrite.load(std::memory_order_acquire);
    const bool running = write != lastWrite && sampleRate > 1000;
    lastWrite = write;
    if (! running && quiet) return false;

    std::array<float, kColumns> target;
    target.fill(kFloor);
    if (running) {
        bins.resize((size_t) kSize);
        constexpr uint32_t mask = ichor::Engine::Telemetry::kScope - 1;
        float peak = 0;
        for (uint32_t i = 0; i < (uint32_t) kSize; ++i) {
            const auto k = (size_t) ((write - (uint32_t) kSize + i) & mask);
            const float v = 0.5f * (t.scopeL[k].load(std::memory_order_relaxed) + t.scopeR[k].load(std::memory_order_relaxed));
            peak = jmax(peak, std::abs(v));
            bins[i] = v * fft.window[i];
        }
        if (peak > 1e-6f) {
            fft.run(bins.data());
            auto db = [this](int i) { i = jlimit(1, kSize / 2 - 1, i); return 10.f * std::log10(std::norm(bins[(size_t) i]) * (16.f / ((float) kSize * (float) kSize)) + 1e-12f); };
            const float perBin = (float) sampleRate / (float) kSize, span = std::pow(kHighHz / kLowHz, 0.5f / (float) (kColumns - 1));
            for (int c = 0; c < kColumns; ++c) {
                const float at = kLowHz * std::pow(kHighHz / kLowHz, (float) c / (float) (kColumns - 1)) / perBin;
                const int lo = (int) std::ceil(at / span), hi = (int) std::floor(at * span);
                float v = kFloor;
                if (hi - lo >= 1) for (int i = lo; i <= hi; ++i) v = jmax(v, db(i));
                else {                                                 // fewer than two bins per column: cubic between bins
                    const int i = (int) at; const float x = at - (float) i;
                    const float a = db(i - 1), b = db(i), d = db(i + 1), e = db(i + 2);
                    v = b + 0.5f * x * (d - a + x * (2 * a - 5 * b + 4 * d - e + x * (3 * (b - d) + e - a)));
                }
                target[(size_t) c] = jlimit(kFloor, 24.f, v);
            }
        }
    }
    float highest = kFloor;
    for (size_t c = 0; c < (size_t) kColumns; ++c) {
        const auto at = [&](int k) { return target[(size_t) jlimit(0, kColumns - 1, (int) c + k)]; };          // about 1/6 octave wide
        const float goal = (at(-2) + 2 * at(-1) + 3 * at(0) + 2 * at(1) + at(2)) / 9.f;
        level[c] += (goal - level[c]) * (goal > level[c] ? 0.55f : 0.16f);
        highest = jmax(highest, level[c]);
    }
    quiet = highest < -110.f;
    return true;
}

Path Spectrum::outline(Rect plot, float topDb, float bottomDb) const {
    Path p;
    p.preallocateSpace(kColumns * 3 + 8);
    const float octaves = std::log2(kHighHz / kLowHz), mid = std::log2(1000.f / kLowHz);
    for (int c = 0; c < kColumns; ++c) {
        const float x = (float) c / (float) (kColumns - 1);
        const float db = level[(size_t) c] + 3.f * (x * octaves - mid);
        const Pt q(plot.getX() + x * plot.getWidth(), jlimit(plot.getY(), plot.getBottom() + 3.f, juce::jmap(db, topDb, bottomDb, plot.getY(), plot.getBottom())));
        c == 0 ? p.startNewSubPath(q) : p.lineTo(q);
    }
    return p;
}

} // namespace ui::disp
