// Two tools of the Organism picture: the map from sound to angle with a stereo analyser on it, and a pixel canvas for thousands of small marks.
#pragma once
#include "Organism.h"
#include <Accelerate/Accelerate.h>
#include <simd/simd.h>

namespace ui::viz::organism {

using Pt = juce::Point<float>;
using Rect = juce::Rectangle<float>;
using juce::Colour;
using juce::jlimit;
using juce::jmax;
using juce::jmin;

// ---- the map: bass at the bottom, treble at the top; side 0 is the left channel on the left, side 1 the right one ----
constexpr float kLowHz = 25.f, kHighHz = 19500.f, kFrom = 0.14f, kTo = 3.0016f;       // radians from the bottom
constexpr int kSteps = 384;                                                            // per side, 40 an octave
inline float octaves() { static const float o = std::log2(kHighHz / kLowHz); return o; }
inline float stepOf(float hz) { return std::log2(jmax(1.f, hz) / kLowHz) / octaves() * (float) kSteps - 0.5f; }
inline float hzOf(float step) { return kLowHz * std::exp2((step + 0.5f) / (float) kSteps * octaves()); }
inline float angleOfStep(float step) { return kFrom + (kTo - kFrom) * jlimit(0.f, 1.f, (step + 0.5f) / (float) kSteps); }
inline Pt ray(int side, float angle) { return { (side == 0 ? -1.f : 1.f) * std::sin(angle), std::cos(angle) }; }

struct Spectrum {
    std::array<std::array<float, kSteps>, 2> db;                                       // of a full-scale sine
    float peak = kSilence;
    bool silent = true;
    Spectrum() { clear(); }
    void clear() { for (auto& s : db) s.fill(kSilence); peak = kSilence; silent = true; }
    // The strongest value next to a frequency: a partial spread by unison or cut by the window still reads its level.
    float near(int side, float step) const { const int i = juce::roundToInt(step); float m = kSilence; for (int k = jmax(0, i - 1); k <= jmin(kSteps - 1, i + 1); ++k) m = jmax(m, db[(size_t) side][(size_t) k]); return m; }
    float near(float step) const { return jmax(near(0, step), near(1, step)); }
};

// Left and right in one complex transform; long windows for the bass, short ones above, each leaning towards now.
class Ear {
public:
    Ear() : setup(vDSP_create_fftsetup(13, kFFTRadix2)) {
        for (int s = 0; s < 3; ++s) {
            auto& z = sizes[(size_t) s]; z.order = 13 - s; z.n = 1 << z.order;
            for (auto* v : { &z.window, &z.re, &z.im }) v->resize((size_t) z.n);
            for (auto& p : z.power) p.resize((size_t) z.n / 2);
            const int rise = z.n * 4 / 5; float sum = 0;
            for (int i = 0; i < z.n; ++i) {
                const float x = i < rise ? ((float) i + 0.5f) / (float) rise : ((float) (z.n - i) - 0.5f) / (float) (z.n - rise), w = std::sin(x * juce::MathConstants<float>::halfPi);
                z.window[(size_t) i] = w * w; sum += w * w;
            }
            z.scale = 1.f / (sum * sum);                                               // (2 / sum)^2, and / 4 for taking the channels apart
        }
    }
    ~Ear() { vDSP_destroy_fftsetup(setup); }

    void listen(const Watch& w, int tap, double end, Spectrum& out) {
        const int by = jmax(1, juce::roundToInt(w.sampleRate() / 48000.0)), n = kLongest * by;
        const float rate = (float) w.sampleRate() / (float) by;
        if (std::abs(rate - tuned) > 0.01f) tune(rate);
        out.clear();
        if (! w.audio(tap, end, n, l.data(), r.data())) return;
        float a = 0, b = 0; vDSP_maxmgv(l.data(), 1, &a, (vDSP_Length) n); vDSP_maxmgv(r.data(), 1, &b, (vDSP_Length) n);
        if (jmax(a, b) < 1e-5f) return;
        if (by > 1) for (int i = 0; i < kLongest; ++i) {
            float x = 0, y = 0; for (int k = 0; k < by; ++k) { x += l[(size_t) (i * by + k)]; y += r[(size_t) (i * by + k)]; }
            l[(size_t) i] = x / (float) by; r[(size_t) i] = y / (float) by;
        }
        for (auto& z : sizes) run(z);
        for (size_t side = 0; side < 2; ++side) {
            std::array<float, kSteps> v;
            for (size_t i = 0; i < kSteps; ++i) {
                const auto& h = hands[i];
                v[i] = 1e-12f + h.share * sizes[h.size].read(side, h.at[0]) + (h.share < 1.f ? (1 - h.share) * sizes[h.size + 1].read(side, h.at[1]) : 0.f);
            }
            const int count = kSteps; vvlog10f(out.db[side].data(), v.data(), &count);
            const float ten = 10; vDSP_vsmul(out.db[side].data(), 1, &ten, out.db[side].data(), 1, kSteps);
            float top; vDSP_maxv(out.db[side].data(), 1, &top, kSteps); out.peak = jmax(out.peak, top);
        }
        out.silent = false;
    }

private:
    static constexpr int kLongest = 8192;
    struct Reach { int lo = 1, hi = 0; float at = 1; };                                // a run of bins, or a place between two when the run is empty
    struct Size {
        int n = 0, order = 0; float scale = 0; std::vector<float> window, re, im; std::array<std::vector<float>, 2> power; int from = 1, to = 1;
        float read(size_t side, const Reach& in) const {
            const float* p = power[side].data();
            if (in.hi > in.lo) { float m = 0; for (int i = in.lo; i <= in.hi; ++i) m = jmax(m, p[i]); return m; }
            const int i = (int) in.at; const float x = in.at - (float) i;
            const float a = std::sqrt(p[i - 1]), b = std::sqrt(p[i]), d = std::sqrt(p[i + 1]), e = std::sqrt(p[i + 2]);
            const float v = jmax(0.f, b + 0.5f * x * (d - a + x * (2 * a - 5 * b + 4 * d - e + x * (3 * (b - d) + e - a))));
            return v * v;
        }
    };
    struct Hand { size_t size = 0; float share = 1; std::array<Reach, 2> at; };
    std::array<Size, 3> sizes; std::array<Hand, kSteps> hands; FFTSetup setup; float tuned = 0;
    std::vector<float> l = std::vector<float>(kLongest * 8), r = std::vector<float>(kLongest * 8);

    void tune(float rate) {
        tuned = rate;
        for (auto& z : sizes) { z.from = z.n; z.to = 1; }
        for (int i = 0; i < kSteps; ++i) {
            const float hz = hzOf((float) i);
            const float x = std::log2(hz / 220.f) * 2.f + 0.5f, y = std::log2(hz / 1400.f) * 2.f + 0.5f;          // hand over within half an octave
            auto& h = hands[(size_t) i];
            h.size = y > 0 ? 1 : 0; h.share = 1.f - jlimit(0.f, 1.f, y > 0 ? y : x);
            if (y >= 1) { h.size = 2; h.share = 1; }
            for (size_t k = 0; k < 2; ++k) {
                auto& z = sizes[jmin((size_t) 2, h.size + k)];
                const float per = rate / (float) z.n, top = (float) (z.n / 2 - 4);
                auto& q = h.at[k];
                q.lo = (int) std::ceil(jmin(top, hzOf((float) i - 0.5f) / per)); q.hi = (int) std::floor(jmin(top, hzOf((float) i + 0.5f) / per)); q.at = jlimit(1.f, top, hz / per);
                if (k == 0 || h.share < 1) { z.from = jmin(z.from, jmax(1, (int) q.at - 2)); z.to = jmax(z.to, jmin(z.n / 2 - 1, jmax((int) q.at, q.hi) + 3)); }
            }
        }
    }
    void run(Size& z) {
        const size_t skip = (size_t) (kLongest - z.n);
        vDSP_vmul(l.data() + skip, 1, z.window.data(), 1, z.re.data(), 1, (vDSP_Length) z.n);
        vDSP_vmul(r.data() + skip, 1, z.window.data(), 1, z.im.data(), 1, (vDSP_Length) z.n);
        DSPSplitComplex c { z.re.data(), z.im.data() };
        vDSP_fft_zip(setup, &c, 1, (vDSP_Length) z.order, FFT_FORWARD);
        z.power[0][0] = z.power[1][0] = 0;
        for (int k = z.from; k <= z.to; ++k) {
            const auto a = (size_t) k, b = (size_t) (z.n - k);
            const float rp = z.re[a] + z.re[b], rm = z.re[a] - z.re[b], ip = z.im[a] + z.im[b], im = z.im[a] - z.im[b];
            z.power[0][a] = z.scale * (rp * rp + im * im); z.power[1][a] = z.scale * (ip * ip + rm * rm);
        }
    }
    JUCE_DECLARE_NON_COPYABLE(Ear)
};

// ---- the canvas ----
// Marks are mixed with the paper beforehand and keep whichever is further from it, so overlapping marks never pile up and polylines have no seams.
// The four bytes of a pixel, wide enough to calculate with.
using Wide = simd_int4;
struct Tone { Wide v {}; };                          // blue, green, red, opaque, as they lie in memory

class Ink {
public:
    void begin(Rect area, float pixels, Colour paper) {
        const int nw = jmax(1, (int) std::ceil(area.getWidth() * pixels)), nh = jmax(1, (int) std::ceil(area.getHeight() * pixels));
        if (picture.getWidth() != nw || picture.getHeight() != nh) picture = juce::Image(juce::Image::ARGB, nw, nh, false);
        w = nw; h = nh; scale = pixels; origin = area.getPosition();
        base = wide(paper); dark = paper.getPerceivedBrightness() < 0.5f; blank = narrow(base);
        data = std::make_unique<juce::Image::BitmapData>(picture, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y) std::fill_n(row(y), w, blank);
    }
    void end() { data.reset(); }
    const juce::Image& image() const { return picture; }

    Tone tone(Colour c, float strength = 1.f) const {
        const float a = jlimit(0.f, 1.f, strength * c.getFloatAlpha());
        const Wide to = wide(c); Tone t;
        for (int i = 0; i < 4; ++i) t.v[i] = base[i] + juce::roundToInt((float) (to[i] - base[i]) * a);
        return t;
    }
    void dot(Pt p, float radius, const Tone& t) {
        const float x = (p.x - origin.x) * scale, y = (p.y - origin.y) * scale, r = radius * scale, o = r + 0.5f;
        const int x0 = jmax(0, (int) std::floor(x - o)), x1 = jmin(w - 1, (int) (x + o)), y0 = jmax(0, (int) std::floor(y - o)), y1 = jmin(h - 1, (int) (y + o));
        const float weak = jmin(1.f, r * 1.6f);                                        // smaller than a pixel: fainter instead
        for (int j = y0; j <= y1; ++j) {
            auto* d = row(j); const float dy = (float) j + 0.5f - y;
            for (int i = x0; i <= x1; ++i) { const float dx = (float) i + 0.5f - x, q = dx * dx + dy * dy; if (q < o * o) put(d[i], t, (int) (256.f * weak * jmin(1.f, o - std::sqrt(q)))); }
        }
    }
    // Straight, with ends cut across. Neighbouring pieces of a curve share their end points.
    void line(Pt a, Pt b, float width, const Tone& t) { stroke(a, b, width, [&](uint32_t& d, int cover) { put(d, t, cover); }); }
    // The same as blank paper, to lift what crosses over off what lies below.
    void line(Pt a, Pt b, float width) { stroke(a, b, width, [&](uint32_t& d, int cover) { fade(d, cover); }); }
    // Back to blank paper inside a circle.
    void clear(Pt c, float radius) {
        const float x = (c.x - origin.x) * scale, y = (c.y - origin.y) * scale, r = radius * scale;
        for (int j = jmax(0, (int) (y - r)); j <= jmin(h - 1, (int) (y + r)); ++j) for (int i = jmax(0, (int) (x - r)); i <= jmin(w - 1, (int) (x + r)); ++i) {
            const float dx = (float) i + 0.5f - x, dy = (float) j + 0.5f - y, in = r + 0.5f - std::sqrt(dx * dx + dy * dy);
            if (in > 0) fade(row(j)[i], (int) (256.f * jmin(1.f, in)));
        }
    }

private:
    template <class Mark> void stroke(Pt a, Pt b, float width, Mark&& mark) {
        float ax = (a.x - origin.x) * scale, ay = (a.y - origin.y) * scale, bx = (b.x - origin.x) * scale, by = (b.y - origin.y) * scale;
        const bool steep = std::abs(by - ay) > std::abs(bx - ax);
        if (steep) { std::swap(ax, ay); std::swap(bx, by); }
        if (ax > bx) { std::swap(ax, bx); std::swap(ay, by); }
        ax -= 0.3f; bx += 0.3f;
        const float slope = (by - ay) / jmax(0.6f, bx - ax), half = jmax(0.5f, 0.5f * width * scale) * std::sqrt(1 + slope * slope);
        const float weak = jmin(1.f, width * scale);
        const int along = steep ? h : w, across = steep ? w : h;
        for (int i = jmax(0, (int) std::ceil(ax - 0.5f)); i < along && (float) i + 0.5f < bx; ++i) {
            const float m = ay + slope * ((float) i + 0.5f - ax), lo = m - half, hi = m + half;
            for (int j = jmax(0, (int) std::floor(lo)); j < across && (float) j < hi; ++j) {
                const float cover = jmin((float) j + 1, hi) - jmax((float) j, lo);
                if (cover > 0) mark(steep ? row(i)[j] : row(j)[i], (int) (256.f * weak * jmin(1.f, cover)));
            }
        }
    }
    uint32_t* row(int y) const { return reinterpret_cast<uint32_t*>(data->getLinePointer(y)); }
    static Wide wide(Colour c) { return { c.getBlue(), c.getGreen(), c.getRed(), 255 }; }
    static Wide wide(uint32_t d) { simd_uchar4 v; std::memcpy(&v, &d, 4); return simd_int(v); }
    static uint32_t narrow(Wide v) { const simd_uchar4 b = simd_uchar(v); uint32_t d; std::memcpy(&d, &b, 4); return d; }
    void fade(uint32_t& d, int cover) const { const Wide old = wide(d); d = narrow(old + ((base - old) * cover >> 8)); }
    void put(uint32_t& d, const Tone& t, int cover) const {
        const Wide v = base + ((t.v - base) * cover >> 8), old = wide(d);
        d = narrow(dark ? simd_max(v, old) : simd_min(v, old));
    }
    juce::Image picture; std::unique_ptr<juce::Image::BitmapData> data;
    int w = 0, h = 0; float scale = 1; Pt origin; Wide base {}; bool dark = true; uint32_t blank = 0xff000000u;
};

} // namespace ui::viz::organism
