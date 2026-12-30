// A formant filter whose mouth shapes stand in an order of one's own: position, hits, or the time inside a note choose the shape.
#include "DriveUtil.h"
#include "Mouth.h"
#include "../Modulators.h"

namespace ichor {
namespace {
using namespace drv;

constexpr int kFormants = 5;

// F1 to F3 of the vowels: averages of the men in Peterson and Barney (1952), Control methods used in a study of the vowels, JASA 24. F4, F5, levels, widths, the closed
// mouth (M) and TEETH are ours. level: brings the shapes to one loudness (M stays 4 dB below, TEETH 1 dB) on a clipped sawtooth of 44 to 87 Hz, checked by tests/test_mouth.cpp.
struct Shape { float hz[kFormants], db[kFormants], level; };
constexpr Shape kShapes[kNumMouths] {
    { { 250, 900, 2200, 3000, 3900 },    { 0, -24, -30, -34, -38 },  1.6f },       // M
    { { 300, 870, 2240, 3300, 4000 },    { 0, -10, -22, -26, -30 },  7.5f },       // OO
    { { 440, 1020, 2240, 3300, 4100 },   { 0, -7, -18, -22, -26 },   10.6f },       // UH
    { { 500, 840, 2410, 3300, 4100 },    { 0, -5, -18, -20, -26 },   11.9f },       // OH
    { { 570, 840, 2410, 3300, 4200 },    { 0, -3, -16, -18, -24 },   12.6f },       // AW
    { { 730, 1090, 2440, 3400, 4300 },   { 0, -3, -12, -14, -20 },   14.1f },       // AH
    { { 660, 1720, 2410, 3500, 4400 },   { 0, -5, -9, -12, -18 },    14.1f },       // A
    { { 530, 1840, 2480, 3500, 4400 },   { 0, -6, -9, -12, -18 },    12.4f },       // EH
    { { 390, 1990, 2550, 3600, 4500 },   { 0, -8, -10, -13, -18 },   10.2f },       // IH
    { { 270, 2290, 3010, 3700, 4700 },   { 0, -9, -8, -11, -16 },    6.3f },       // EE
    { { 490, 1350, 1690, 3300, 4100 },   { 0, -5, -6, -16, -22 },    11.8f },       // ER
    { { 1500, 2900, 4300, 5800, 7600 },  { -8, 0, 0, -2, -4 },       16 }        // TEETH
};
constexpr float kWidthHz[kFormants] { 70, 95, 140, 190, 250 };
constexpr float kBodyHz = 170;

struct Figure { float oct[kFormants], db[kFormants], level; };          // a shape, or anything between two of them
Figure between(int a, int b, float t) {
    const Shape &x = kShapes[a], &y = kShapes[b];
    Figure f;
    for (int i = 0; i < kFormants; ++i) { f.oct[i] = lerp(std::log2(x.hz[i]), std::log2(y.hz[i]), t); f.db[i] = lerp(x.db[i], y.db[i], t); }
    f.level = lerp(x.level, y.level, t);
    return f;
}

struct Coefs { V4 a1[3], a2[3], a3[3], band[3], low[3]; };              // lanes: formant 1 L R, formant 2 L R | 3, 4 | 5, body

void design(Coefs& c, const Figure& f, float size, float sharp, float body, double sr) {
    const float width = 2.4f * std::exp2(-3.6f * sharp), lift = 3.f + 10.f * sharp;
    for (int i = 0; i <= kFormants; ++i) {
        const bool chest = i == kFormants;
        const int j = chest ? 0 : i;
        const float hz = chest ? kBodyHz : std::min(std::exp2(f.oct[j] + size / 12.f), (float) (0.45 * sr));
        const float k = chest ? 1.41421356f : std::min(1.6f, kWidthHz[j] * width * std::max(1.f, hz / 2500.f) / hz);
        const float g = svfG(hz, sr), a1 = 1.f / (1.f + g * (g + k)), sign = i & 1 ? -1.f : 1.f;     // alternating: no hole between neighbours
        const float amp = chest ? 0.f : sign * k * dbToGain(f.db[j] + f.level + lift);
        for (int ch = 0; ch < 2; ++ch) {
            const int v = i / 2, lane = (i & 1) * 2 + ch;
            c.a1[v][lane] = a1; c.a2[v][lane] = g * a1; c.a3[v][lane] = g * g * a1;
            c.band[v][lane] = amp; c.low[v][lane] = chest ? 2.f * body : 0.f;
        }
    }
}

class Mouth final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        sr = sampleRate;
        clock.prepare(sr, 0.003); engage.prepare(sr, 0.005); shapeClock.prepare(sr, 0.0025);
        reset();
    }
    void reset() override { mix.reset(); engage.reset(); clearWet(); active = false; }

    void process(float* L, float* R, int n, const float* p, const Transport& t) override {
        if (n <= 0) return;
        sanitize(L, n); sanitize(R, n);
        const float decay = clock(n);
        const Ramp mx = mix.next(std::clamp(p[P::MouMix], 0.f, 1.f), decay, n);
        const Ramp en = engage.next(mx.a > 0.f || mix.v > 0.f, n);
        if (en.a <= 0.f && engage.v <= 0.f) { if (active) { clearWet(); active = false; } return; }
        active = true;

        // Where the mouth is going, and one step of the way there: shapes that jump do so within a few milliseconds.
        const MouthPlace m = mouthPlace(p, t);
        const Figure to = between(std::clamp(asInt(p[P::MouShape1 + m.from]), 0, kNumMouths - 1), std::clamp(asInt(p[P::MouShape1 + m.to]), 0, kNumMouths - 1), m.blend);
        const float keep = shapeClock(n);
        if (fresh) now = to;
        else {
            for (int i = 0; i < kFormants; ++i) { now.oct[i] = to.oct[i] + (now.oct[i] - to.oct[i]) * keep; now.db[i] = to.db[i] + (now.db[i] - to.db[i]) * keep; }
            now.level = to.level + (now.level - to.level) * keep;
        }
        size.next(std::clamp(p[P::MouSize], -24.f, 24.f), decay, n, 1e-3f);
        sharp.next(std::clamp(p[P::MouSharp], 0.f, 1.f), decay, n);
        body.next(std::clamp(p[P::MouBody], 0.f, 1.f), decay, n);
        const Ramp dr = drive.next(std::clamp(p[P::MouDrive], 0.f, 1.f), decay, n);
        const Ramp ou = out.next(std::clamp(p[P::MouOut], -60.f, 24.f), decay, n, 1e-3f);

        Coefs next; design(next, now, size.v, sharp.v, body.v, sr);
        if (fresh) { cur = next; for (auto& v : s1) v = V4 {}; for (auto& v : s2) v = V4 {}; last[0] = L[0]; last[1] = R[0]; fresh = false; }
        Coefs c = cur, d;
        const float inv = 1.f / (float) n;
        for (int v = 0; v < 3; ++v) {
            d.a1[v] = (next.a1[v] - c.a1[v]) * inv; d.a2[v] = (next.a2[v] - c.a2[v]) * inv; d.a3[v] = (next.a3[v] - c.a3[v]) * inv;
            d.band[v] = (next.band[v] - c.band[v]) * inv; d.low[v] = (next.low[v] - c.low[v]) * inv;
        }
        cur = next;

        const float gA = fastExp2(ou.a * (1.f / kDbPerLog2)), gB = fastExp2(out.v * (1.f / kDbPerLog2));
        for (int i = 0; i < n; ++i) {
            // DRIVE bends the sound before it enters the mouth; made up for in level.
            const float w = dr.at(i), pre = 1.f + 15.f * w * w, post = (1.f + 0.55f * (pre - 1.f)) / pre;
            const float xl = post * soft(pre * L[i], pre * last[0], w), xr = post * soft(pre * R[i], pre * last[1], w);
            last[0] = L[i]; last[1] = R[i];
            const V4 x { xl, xr, xl, xr };
            V4 sum {};
            for (int v = 0; v < 3; ++v) {
                c.a1[v] += d.a1[v]; c.a2[v] += d.a2[v]; c.a3[v] += d.a3[v]; c.band[v] += d.band[v]; c.low[v] += d.low[v];
                const V4 v3 = x - s2[v], v1 = c.a1[v] * s1[v] + c.a2[v] * v3, v2 = s2[v] + c.a2[v] * s1[v] + c.a3[v] * v3;
                s1[v] = 2.f * v1 - s1[v]; s2[v] = 2.f * v2 - s2[v];
                sum += c.band[v] * v1 + c.low[v] * v2;
            }
            const float g = (gA + (gB - gA) * inv * (float) (i + 1)), a = mx.at(i) * en.at(i);
            L[i] += a * (g * (sum[0] + sum[2]) - L[i]); R[i] += a * (g * (sum[1] + sum[3]) - R[i]);
        }
        for (int v = 0; v < 3; ++v) { flush(s1[v]); flush(s2[v]); }
    }

private:
    double sr = 44100;
    SmoothClock clock, shapeClock;
    Smooth mix, size, sharp, body, drive, out;
    Fade engage;
    Figure now {};
    Coefs cur {};
    V4 s1[3] {}, s2[3] {};
    float last[2] {};
    bool fresh = true, active = false;

    static float soft(float a, float b, float w) { return w <= 0.f ? a : lerp(a, meanSoft(a, b), std::min(1.f, 8.f * w)); }
    void clearWet() { size.reset(); sharp.reset(); body.reset(); drive.reset(); out.reset(); fresh = true; }
};

} // namespace

MouthPlace mouthPlace(const float* p, const Transport& t) {
    const int count = std::clamp(asInt(p[P::MouCount]), 1, kMouthSlots), clock = asInt(p[P::MouClock]);
    const float pos = std::clamp(p[P::MouPos], 0.f, 1.f), glide = std::clamp(p[P::MouGlide], 0.f, 1.f);
    MouthPlace m;
    if (clock <= 0) {
        // GLIDE 1: slides evenly from shape to shape. 0: stays on each one and changes over halfway to the next.
        const float x = pos * (float) (count - 1); const int i = std::min((int) x, std::max(0, count - 2));
        m.from = i; m.to = std::min(i + 1, count - 1);
        m.blend = std::clamp((x - (float) i - 0.5f) / std::max(glide, 0.02f) + 0.5f, 0.f, 1.f);
    } else {
        // POSITION turns the order: at 0 it begins with the first shape.
        const auto s = stepPlace(clock - 1, count, asInt(p[P::MouDiv]), glide, t.hits[(size_t) std::clamp(asInt(p[P::MouRestart]), 0, kNumRestarts - 1)], t.sinceHit, t);
        const int turn = asInt(pos * (float) (count - 1));
        m.from = (s.before + turn) % count; m.to = (s.step + turn) % count; m.blend = s.blend;
    }
    return m;
}

float mouthDb(const float* p, const MouthPlace& m, float hz, double sr) {
    const Figure f = between(std::clamp(asInt(p[P::MouShape1 + m.from]), 0, kNumMouths - 1), std::clamp(asInt(p[P::MouShape1 + m.to]), 0, kNumMouths - 1), m.blend);
    Coefs c; design(c, f, p[P::MouSize], p[P::MouSharp], p[P::MouBody], sr);
    const double w = std::tan(3.14159265358979 * std::clamp((double) hz, 5.0, sr * 0.49) / sr);
    double re = 0, im = 0;
    for (int i = 0; i <= kFormants; ++i) {
        const int v = i / 2, lane = (i & 1) * 2;
        const double a1 = c.a1[v][lane], g = c.a2[v][lane] / a1, k = (1 / a1 - 1) / g - g, x = w / g;       // band: jx / (1 - x^2 + jkx), low: 1 / (...)
        const double dr = 1 - x * x, di = k * x, q = 1 / (dr * dr + di * di), b = c.band[v][lane], l = c.low[v][lane];
        re += q * (l * dr + b * x * di); im += q * (b * x * dr - l * di);
    }
    return (float) (10 * std::log10(re * re + im * im + 1e-12)) + p[P::MouOut];
}

std::unique_ptr<FxUnit> makeMouth() { return std::make_unique<Mouth>(); }

} // namespace ichor
