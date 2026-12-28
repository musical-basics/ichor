#include "WavetableOsc.h"
#include <bit>
#include <cstring>
#include <tuple>

namespace ichor {
namespace {

// ---- portable 4-lane helpers (compiler vector extensions, no arch intrinsics) ----
typedef float   F4 __attribute__((vector_size(16)));
typedef int32_t I4 __attribute__((vector_size(16)));
typedef uint32_t U4 __attribute__((vector_size(16)));

inline F4 load(const float* p) { F4 v; std::memcpy(&v, p, sizeof v); return v; }
inline I4 load(const int32_t* p) { I4 v; std::memcpy(&v, p, sizeof v); return v; }
inline void store(float* p, F4 v) { std::memcpy(p, &v, sizeof v); }
inline F4 splat(float x) { return F4 { x, x, x, x }; }
inline F4 toFloat(I4 v) { return __builtin_convertvector(v, F4); }
inline I4 toInt(F4 v) { return __builtin_convertvector(v, I4); }
inline F4 select(I4 m, F4 a, F4 b) { return (F4) ((m & (I4) a) | (~m & (I4) b)); }
inline F4 vmax(F4 a, F4 b) { return select(a > b, a, b); }
inline F4 vmin(F4 a, F4 b) { return select(a < b, a, b); }

constexpr float kPhaseToFloat = 1.f / 4294967296.f;
constexpr float kMipScale = (float) Wavetable::kFrameSize;
// Where, inside each octave, the crossfade to the next mip starts (1..2). The top harmonic is then at 0.44 of the
// sample rate; by the end of the fade it would touch Nyquist, and the next mip has taken over.
constexpr float kFadeStart = 1.75f;
constexpr float kSoftLimit = 0.25f * kFadeStart;        // softening may reduce a cycle to its fundamental, never silence it

alignas(16) constexpr float kSilence[8] {};

// ---- scalar maths written so the per-sample loops vectorise ----
inline float wrap01(float x) { const float y = x - (float) (int) x; return y < 0 ? y + 1.f : y; }

inline float sin2pi(float x) {              // sin(2 pi x), |error| < 4e-6
    x -= (float) (int) x;                   // -1..1
    x = x > 0.5f ? x - 1.f : (x < -0.5f ? x + 1.f : x);
    x = x > 0.25f ? 0.5f - x : (x < -0.25f ? -0.5f - x : x);
    const float z = x * kTwoPi, q = z * z;
    return z * (1.f + q * (-1.f / 6 + q * (1.f / 120 + q * (-1.f / 5040 + q * (1.f / 362880)))));
}
inline float sincPi(float z) {              // sin(pi z) / (pi z)
    const float a = std::abs(z) + 1e-4f;
    return sin2pi(0.5f * a) / (kPi * a);
}

// ---- band-limited step used at every phase discontinuity ----
constexpr int kStepWidth = 4;               // samples either side
struct StepTable {
    static constexpr int kPer = 128, kSize = kStepWidth * kPer;
    std::array<float, kSize + 2> step {}, slope {};
    StepTable() {
        constexpr double beta = 4.5, cut = 0.33;        // tuned on hard sync and mirror
        auto bessel = [](double x) { double s = 1, t = 1; for (int k = 1; k < 30; ++k) { t *= x * x / (4.0 * k * k); s += t; } return s; };
        auto h = [&](double t) {
            const double u = t / kStepWidth, w = u >= 1 ? 0 : bessel(beta * std::sqrt(1 - u * u)) / bessel(beta);
            const double a = 2 * 3.14159265358979323846 * cut * t;
            return w * (t < 1e-9 ? 1.0 : std::sin(a) / a);
        };
        constexpr int sub = 16;
        double acc = 0, total = 0;
        std::array<double, kSize + 1> part {};
        for (int i = 0; i < kSize; ++i) {
            for (int k = 0; k < sub; ++k) acc += h((i + (k + 0.5) / sub) / kPer);
            part[(size_t) i + 1] = acc;
        }
        total = 2 * acc;
        for (int i = 0; i <= kSize; ++i) {
            step[(size_t) i] = (float) (0.5 + part[(size_t) i] / total);
            slope[(size_t) i] = (float) (h((double) i / kPer) / (total / (sub * kPer)));
        }
        step[kSize + 1] = 1;
    }
    float at(float s) const {
        if (std::abs(s) >= (float) kStepWidth) return s > 0 ? 1.f : 0.f;
        const float a = std::abs(s) * kPer;
        const int i = (int) a;
        const float v = lerp(step[(size_t) i], step[(size_t) i + 1], a - (float) i);
        return s >= 0 ? v : 1.f - v;
    }
    float slopeAt(float s) const { return slope[(size_t) (std::min(std::abs(s), (float) kStepWidth) * kPer)]; }
};
const StepTable gStep;                      // built at load time, never on the audio thread

// ---- warp slots ----
struct WarpRun {
    int mode = WarpOff;
    float ease = 0;                         // 0 at rest, 1 from an eighth of the amount upwards
    float depth[2] {};                      // FM: depth in cycles at the start and end of the call
    alignas(16) float a[kCtl], b[kCtl];     // per-sample coefficients shared by every unison voice, see prepareWarp()
};

inline bool isGain(int m) { return m >= WarpAmA && m <= WarpRmC; }
inline bool hasEdges(int m) { return m == WarpSync || m == WarpSyncSoft || m == WarpPWM || m == WarpFlip || m == WarpMirror
                                   || (m >= WarpAsymP && m <= WarpAsymPM); }
inline bool movesPhase(int m) { return m != WarpOff && m != WarpFold && ! isGain(m); }
inline bool isBipolar(int m) { return m == WarpBendPM || m == WarpAsymPM; }
inline bool isFm(int m) { return m >= WarpFmA && m <= WarpFmNoise; }

// One slot as seen by the code that applies it to a list of points; the arrays run parallel to that list
struct WarpView {
    int mode;
    float ease;
    const float *a, *c, *limit;
};

// Everything one call needs, shared by all unison voices
struct Block {
    int n = 0, padded = 0, voices = 0;
    const uint32_t *phase = nullptr, *inc = nullptr;
    const float *gL = nullptr, *gR = nullptr, *gM = nullptr;
    std::array<int32_t, kMaxUnison> dInc {};
    std::array<float, kMaxUnison> dL {}, dR {}, dM {};
    bool stereo = true;                     // false: L/R are silent for the whole call
    const float* const* pointers = nullptr; // [mip * stride + frame]
    int stride = 2;
    const float* sizes = nullptr;
    bool morph = false, wide = false;       // between two frames / crossing several frames
    float fadeStart = kFadeStart;           // warped cycles sweep through the mips quickly and need a wider crossfade
    float soften = 1;                       // folding multiplies bandwidth, so it starts from a duller mip
    alignas(16) float frac[kCtl];
    alignas(16) int32_t frame[kCtl];
    WarpRun slot[2];                        // [0] shapes the table, [1] shapes the result
};

// ---- table reading ----
struct Taps { F4 m1, p0, p1, p2; };
inline Taps transpose(F4 a, F4 b, F4 c, F4 d) {
    const F4 ab0 = __builtin_shufflevector(a, b, 0, 4, 1, 5), ab1 = __builtin_shufflevector(a, b, 2, 6, 3, 7);
    const F4 cd0 = __builtin_shufflevector(c, d, 0, 4, 1, 5), cd1 = __builtin_shufflevector(c, d, 2, 6, 3, 7);
    return { __builtin_shufflevector(ab0, cd0, 0, 1, 4, 5), __builtin_shufflevector(ab0, cd0, 2, 3, 6, 7),
             __builtin_shufflevector(ab1, cd1, 0, 1, 4, 5), __builtin_shufflevector(ab1, cd1, 2, 3, 6, 7) };
}
// Four-point Lagrange: same cost as Hermite, images 14-19 dB lower on an oversampled table.
template <class V> struct Cubic {
    V c0, c1, c2, c3;
    Cubic(V m1, V p0, V p1, V p2)
        : c0(p0), c1(p1 - m1 * (1.f / 3) - p0 * 0.5f - p2 * (1.f / 6)), c2((m1 + p1) * 0.5f - p0),
          c3((p2 - m1) * (1.f / 6) + (p0 - p1) * 0.5f) {}
    V at(V t) const { return ((c3 * t + c2) * t + c1) * t + c0; }
    V slope(V t) const { return (c3 * t * 3.f + c2 * 2.f) * t + c1; }
};

template <bool Morph>
inline F4 lane(const float* a, const float* b, int i, float f) {
    const F4 x = load(a + i - 1);
    if constexpr (Morph) return x + (load(b + i - 1) - x) * f;
    else { (void) b; (void) f; return x; }
}

// One mip, one frame pair for the whole call: the no-warp fast path.
template <bool Morph>
void readUniform(const Block& b, int mip, uint32_t ph, uint32_t inc, int32_t dInc, float* out) {
    const float *a = b.pointers[mip * b.stride], *c = b.pointers[mip * b.stride + 1];
    const float size = b.sizes[mip];
    int bits = 0;
    while ((1 << bits) < (int) size) ++bits;
    const uint32_t d = (uint32_t) dInc;
    U4 p { ph, ph + inc + d, ph + 2 * inc + 3 * d, ph + 3 * inc + 6 * d };
    U4 step { 4 * inc + 10 * d, 4 * inc + 14 * d, 4 * inc + 18 * d, 4 * inc + 22 * d };
    const uint32_t grow = 16 * d;
    const int down = 32 - bits;
    for (int i = 0; i < b.padded; i += 4) {
        const U4 ix = p >> (uint32_t) down;
        const F4 t = toFloat((I4) ((p << (uint32_t) bits) >> 8u)) * (1.f / 16777216.f);
        const float* f = b.frac + i;
        const Taps x = transpose(lane<Morph>(a, c, (int) ix[0], f[0]), lane<Morph>(a, c, (int) ix[1], f[1]),
                                 lane<Morph>(a, c, (int) ix[2], f[2]), lane<Morph>(a, c, (int) ix[3], f[3]));
        store(out + i, Cubic<F4>(x.m1, x.p0, x.p1, x.p2).at(t));
        p += step;
        step += grow;
    }
}

// Table positions to read, up to kCtl at a time
struct Points { float *ph, *d, *soft; const float* frac; const int32_t* frame; };

template <bool Morph, bool Slope>
inline F4 readLanes(const Block& b, const float* frac, const int32_t* mip, const int32_t* row, F4 ph, F4& slope) {
    const F4 size { b.sizes[mip[0]], b.sizes[mip[1]], b.sizes[mip[2]], b.sizes[mip[3]] };
    const F4 x = ph * size;
    const I4 ix = toInt(x);
    const F4 t = x - toFloat(ix);
    auto get = [&](int k) {
        const float* const* r = b.pointers + row[k];
        return lane<Morph>(r[0], Morph ? r[1] : nullptr, ix[k], frac[k]);
    };
    const Taps v = transpose(get(0), get(1), get(2), get(3));
    const Cubic<F4> c(v.m1, v.p0, v.p1, v.p2);
    if constexpr (Slope) slope = c.slope(t) * size;
    return c.at(t);
}

// Mip chosen per sample from the local phase velocity d, so only the stretched part of a warped cycle gets duller.
template <bool Morph, bool Slope>
void readVarying(const Block& b, const Points& p, int count, float* out, float* slopeOut) {
    const float fadeScale = 1.f / (2.f - b.fadeStart);
    for (int i = 0; i < count; i += 4) {
        F4 ph = load(p.ph + i), v = load(p.d + i);
        ph -= toFloat(toInt(ph));
        ph = select(ph < 0.f, ph + 1.f, ph);
        v = vmax(v, -v);
        const F4 y = vmin(vmax(vmax(v, vmin(v * load(p.soft + i), splat(kSoftLimit))) * kMipScale, splat(0.5f)), splat(2047.f));
        const I4 bits = (I4) y, mip = (bits >> 23) - 126, row = mip * b.stride + load(p.frame + i);
        const F4 fade = vmax(((F4) ((bits & 0x7fffff) | 0x3f800000) - b.fadeStart) * fadeScale, splat(0.f));
        const int32_t m[4] { mip[0], mip[1], mip[2], mip[3] }, at[4] { row[0], row[1], row[2], row[3] };
        F4 s0 {}, s1 {};
        F4 x = readLanes<Morph, Slope>(b, p.frac + i, m, at, ph, s0);
        if (fade[0] + fade[1] + fade[2] + fade[3] > 0.f) {
            const int32_t up[4] { m[0] + 1, m[1] + 1, m[2] + 1, m[3] + 1 };
            const int32_t next[4] { at[0] + b.stride, at[1] + b.stride, at[2] + b.stride, at[3] + b.stride };
            x += (readLanes<Morph, Slope>(b, p.frac + i, up, next, ph, s1) - x) * fade;
            if constexpr (Slope) s0 += (s1 - s0) * fade;
        }
        store(out + i, x);
        if constexpr (Slope) store(slopeOut + i, s0 * v);
    }
}
void readPoints(const Block& b, const Points& p, int count, bool withSlope, float* out, float* slopeOut) {
    if (withSlope) (b.morph ? readVarying<true, true> : readVarying<false, true>)(b, p, count, out, slopeOut);
    else           (b.morph ? readVarying<true, false> : readVarying<false, false>)(b, p, count, out, slopeOut);
}

struct Sample { float value = 0, slope = 0; };      // slope: change per output sample

// ---- phase maps. ph in 0..1, d = signed phase velocity ----
inline void bendMap(float& ph, float& d, float k) {         // slope 1/k in the middle, k at both ends
    const float u = 2.f * ph - 1.f, a = std::abs(u), q = 1.f / (a + (1.f - a) * k);
    ph = 0.5f * (u * q + 1.f);
    d *= k * q * q;
}
inline void asymMap(float& ph, float& d, float k) {         // slope 1/k at the start, k at the end
    const float q = 1.f / (ph + (1.f - ph) * k);
    ph *= q;
    d *= k * q * q;
}
inline void sineMap(float& ph, float& d, float depth) {
    d *= 1.f + kTwoPi * depth * sin2pi(ph + 0.25f);
    ph += depth * sin2pi(ph);
}
inline void quantizeMap(float& ph, float steps, float mix) {
    const float lo = (float) (int) (ph * steps) / steps, hi = lo + 1.f / steps;
    ph += (0.5f * (lo + (hi > 1.f ? 1.f : hi)) - ph) * mix;
}
inline float syncWindow(float ph, float depth) {            // zero value and slope at both ends
    const float u = 2.f * ph - 1.f, q = 1.f - u * u * u * u;
    return 1.f + depth * (q * q - 1.f);
}
inline Sample foldMap(Sample x, float cycles, float mix) {
    // The sinc averages the fold over the distance travelled in one sample, which removes most of its aliasing.
    const float ax = cycles * x.value, sc = sincPi(cycles * x.slope);
    return { x.value + mix * (sin2pi(ax) * sc - x.value),
             x.slope * (1.f + mix * (kTwoPi * cycles * sin2pi(ax + 0.25f) * sc - 1.f)) };
}

inline float edgeVelocity(float d) { return std::clamp(std::abs(d), 1e-7f, 0.5f / kStepWidth); }

// Extra mip softening next to an edge: the product of the step and full-bandwidth content would fold.
inline float softenAt(float dist, float v, float ease) {
    const float s = dist / (v * 3.f * (float) kStepWidth), q = std::max(1.f - s * s, 0.f);
    return 1.f + ease * q * q;
}

// ---- one warp slot over a whole call ----
// Moves ph/d through the slot, sets gain where the mode has one, and flags samples next to an edge.
// Returns non-zero if any sample was flagged.
int32_t warpPhase(const WarpView& w, int n, float* __restrict ph, float* __restrict d, float* __restrict soft,
                  float* __restrict gain, int32_t* __restrict flag) {
    const float *__restrict a = w.a, *__restrict c = w.c, *__restrict limit = w.limit;
    const float ease = w.ease;
    int32_t any = 0;
    auto edge = [&](int i, float dist) {
        const float v = edgeVelocity(d[i]);
        const int32_t f = dist < (float) kStepWidth * v ? 1 : 0;
        flag[i] = f;
        any |= f;
        soft[i] *= softenAt(dist, v, ease);
    };
    auto toWrap = [](float x) { return x < 0.5f ? x : 1.f - x; };
    for (int i = 0; i < n; ++i) ph[i] = wrap01(ph[i]);
    switch (w.mode) {
        case WarpSync:
            for (int i = 0; i < n; ++i) { edge(i, toWrap(ph[i])); const float r = std::min(a[i], limit[i]); ph[i] *= r; d[i] *= r; }
            break;
        case WarpSyncSoft:
            for (int i = 0; i < n; ++i) {
                edge(i, toWrap(ph[i]));
                gain[i] = syncWindow(ph[i], c[i]);
                const float r = std::min(a[i], limit[i]); ph[i] *= r; d[i] *= r;
            }
            break;
        case WarpBendP: case WarpBendM: case WarpBendPM:
            for (int i = 0; i < n; ++i) bendMap(ph[i], d[i], std::clamp(a[i], 1.f / limit[i], limit[i]));
            break;
        case WarpAsymP: case WarpAsymM: case WarpAsymPM:
            for (int i = 0; i < n; ++i) { edge(i, toWrap(ph[i])); asymMap(ph[i], d[i], std::clamp(a[i], 1.f / limit[i], limit[i])); }
            break;
        case WarpPWM:
            for (int i = 0; i < n; ++i) {
                const float open = std::max(a[i], limit[i]);
                edge(i, std::min(toWrap(ph[i]), std::abs(ph[i] - open)));
                const float q = 1.f / open, x = ph[i] * q;
                ph[i] = x < 1.f ? x : 0.f;
                d[i] *= q;
            }
            break;
        case WarpFlip:
            for (int i = 0; i < n; ++i) { edge(i, std::min(toWrap(ph[i]), std::abs(ph[i] - a[i]))); gain[i] = ph[i] < a[i] ? 1.f : -1.f; }
            break;
        case WarpMirror:
            for (int i = 0; i < n; ++i) {
                const float m = a[i], back = std::max(1.f - m, 1e-6f);
                edge(i, std::min(toWrap(ph[i]), std::abs(ph[i] - m)));
                const bool fwd = ph[i] < m;
                const float q = 1.f / (fwd ? m : -back);
                ph[i] = (fwd ? ph[i] : ph[i] - 1.f) * q;
                d[i] *= q;
            }
            break;
        case WarpQuantize:
            for (int i = 0; i < n; ++i) quantizeMap(ph[i], a[i], c[i]);
            break;
        case WarpSineRemap:
            for (int i = 0; i < n; ++i) sineMap(ph[i], d[i], std::min(a[i], limit[i]));
            break;
        case WarpFmA: case WarpFmB: case WarpFmC: case WarpFmSub: case WarpFmNoise:
            for (int i = 0; i < n; ++i) { ph[i] += a[i] * limit[i]; d[i] += c[i] * limit[i]; }
            break;
        default: break;
    }
    return any;
}

// The branches of an edged warp that are audible at one instant. Near an edge the neighbouring branches carry on
// past it and are crossfaded with the band-limited step, which band-limits jumps and corners alike.
struct Leaf { float ph, d, soft, weight, dWeight; };
template <bool Slope>
int splitEdges(const WarpView& view, int i, float ph, float d, Leaf* out) {
    const int mode = view.mode;
    const float limit = view.limit[i];
    float a = view.a[i];
    ph = wrap01(ph);
    const float v0 = edgeVelocity(d), per = 1.f / v0;
    float dist = std::min(ph, 1.f - ph);
    if (mode == WarpPWM) a = std::max(a, limit);
    else if (mode == WarpSync || mode == WarpSyncSoft) a = std::min(a, limit);
    else if (mode >= WarpAsymP && mode <= WarpAsymPM) a = std::clamp(a, 1.f / limit, limit);
    if (mode == WarpPWM || mode == WarpFlip || mode == WarpMirror) dist = std::min(dist, std::abs(ph - a));
    const float soft = softenAt(dist, v0, view.ease);
    int count = 0;
    auto span = [&](float from, float to, float leafPh, float leafD, float g) {
        const float p = (ph - from) * per, q = (ph - to) * per;
        if (p < (float) -kStepWidth || q > (float) kStepWidth) return;
        const float w = gStep.at(p) - gStep.at(q), dw = Slope ? gStep.slopeAt(p) - gStep.slopeAt(q) : 0.f;
        out[count++] = { leafPh, leafD, soft, w * g, dw * g };
    };
    if (mode == WarpFlip) {
        Leaf l { ph, d, soft, 1, 0 };
        for (int k = -1; k <= 1; ++k) {
            const float p = (ph - (float) k - a) * per, q = (ph - (float) k - 1.f) * per;
            if (p < (float) -kStepWidth || q > (float) kStepWidth) continue;
            l.weight -= 2 * (gStep.at(p) - gStep.at(q));
            if constexpr (Slope) l.dWeight -= 2 * (gStep.slopeAt(p) - gStep.slopeAt(q));
        }
        out[0] = l;
        return 1;
    }
    float held = 1, dHeld = 0;
    for (int k = -1; k <= 1; ++k) {
        const float c = (float) k, x = ph - c;              // x: position measured from the start of cycle k
        switch (mode) {
            case WarpSync: case WarpSyncSoft: {
                span(c, c + 1, x * a, d * a, mode == WarpSync ? 1.f : syncWindow(ph, view.c[i]));
                break;
            }
            case WarpPWM: {
                const int before = count;
                span(c, c + a, x / a, d / a, 1);
                if (count > before) { held -= out[before].weight; dHeld -= out[before].dWeight; }
                break;
            }
            case WarpMirror: {
                const float back = std::max(1.f - a, 1e-6f);
                span(c, c + a, x / a, d / a, 1);
                span(c + a, c + 1, (1.f - x) / back, -d / back, 1);
                break;
            }
            default: {                                      // Asym: straight-line continuation past the ends
                float y = x, v = d;
                if (x < 0) { y = x / a; v = d / a; }
                else if (x > 1) { y = 1.f + (x - 1.f) * a; v = d * a; }
                else asymMap(y, v, a);
                span(c, c + 1, y, v, 1);
            }
        }
    }
    if (mode == WarpPWM) out[count++] = { 0, d / a, soft, held, dHeld };
    return count;
}

// Keeps extreme settings from pushing a high note's content past Nyquist. At 48 kHz the full amount range is available up to
// about 900 Hz for Sync, 240 Hz for PWM, 150 Hz for Bend and Asym, 800 Hz for Sine Remap, 380 Hz for FM and 1.1 kHz for Fold.
float limitFor(int mode, float inc, float fmDepth) {
    inc = std::max(inc, 1e-6f);
    switch (mode) {
        case WarpSync: case WarpSyncSoft: return std::max(1.f, 0.3f / inc);
        case WarpPWM:       return std::min(1.f, inc / 0.1f);
        case WarpBendP: case WarpBendM: case WarpBendPM:
        case WarpAsymP: case WarpAsymM: case WarpAsymPM: return std::max(1.f, 0.1f / inc);
        case WarpSineRemap: return std::max(0.f, (0.1f / inc - 1.f) / kTwoPi);
        case WarpFmA: case WarpFmB: case WarpFmC: case WarpFmSub: return std::min(1.f, 0.2f / (kTwoPi * inc * std::max(fmDepth, 1e-3f)));
        case WarpFold:      return std::max(0.25f, 0.3f / (kTwoPi * inc));
        default:            return 1;
    }
}
void rampLimit(const WarpRun& s, float inc0, float inc1, int n, int padded, float* out) {
    const float from = limitFor(s.mode, inc0, s.depth[0]);
    const float step = inc0 == inc1 && s.depth[0] == s.depth[1] ? 0.f : (limitFor(s.mode, inc1, s.depth[1]) - from) / (float) n;
    for (int i = 0; i < padded; ++i) out[i] = from + step * (float) std::min(i + 1, n);
}

void applyGainOrFold(const WarpView& w, int n, float* __restrict x, float* __restrict slope, bool trackSlope) {
    const float *__restrict a = w.a, *__restrict c = w.c, *__restrict limit = w.limit;
    if (w.mode == WarpFold) {
        for (int i = 0; i < n; ++i) { const Sample y = foldMap({ x[i], slope[i] }, std::min(a[i], limit[i]), c[i]); x[i] = y.value; slope[i] = y.slope; }
    }
    else if (isGain(w.mode)) {
        for (int i = 0; i < n; ++i) x[i] *= a[i];
        if (trackSlope) for (int i = 0; i < n; ++i) slope[i] *= a[i];
    }
}

inline bool usesGain(int m) { return m == WarpSyncSoft || m == WarpFlip; }

// Leaves of several output samples, evaluated together
struct LeafBatch {
    static constexpr int kSize = kCtl + 8;
    int count = 0;
    alignas(16) float ph[kSize], d[kSize], soft[kSize], weight[kSize], dWeight[kSize], frac[kSize];
    alignas(16) int32_t frame[kSize], owner[kSize];

    bool full() const { return count > kCtl - 8; }
    void add(const Leaf& l, float softness, int from, const Points& p) {
        const int k = count++;
        ph[k] = l.ph; d[k] = l.d; soft[k] = l.soft * softness; weight[k] = l.weight; dWeight[k] = l.dWeight;
        frac[k] = p.frac[from]; frame[k] = p.frame[from]; owner[k] = from;
    }
    int pad() {
        const int n = (count + 3) & ~3;
        for (int k = count; k < n; ++k) { ph[k] = d[k] = frac[k] = 0; soft[k] = 1; frame[k] = 0; }
        return n;
    }
    Points points() { return { ph, d, soft, frac, frame }; }
};

// Replaces every flagged sample with the weighted sum of its leaves. eval(batch, padded, x, slope) reads them.
template <bool Slope, class Eval>
void resolveEdges(const WarpView& w, int n, const Points& before, const int32_t* flag, float* x, float* slope, Eval&& eval) {
    LeafBatch batch;
    alignas(16) float v[LeafBatch::kSize], dv[LeafBatch::kSize];
    auto flush = [&] {
        eval(batch, batch.pad(), v, dv);
        for (int k = 0; k < batch.count; ++k) {
            const auto o = batch.owner[k];
            x[o] += v[k] * batch.weight[k];
            if constexpr (Slope) slope[o] += dv[k] * batch.weight[k] + v[k] * batch.dWeight[k];
        }
        batch.count = 0;
    };
    for (int i = 0; i < n; ++i) {
        if (! flag[i]) continue;
        if (batch.full()) flush();
        Leaf leaf[8];
        const int m = splitEdges<Slope>(w, i, before.ph[i], before.d[i], leaf);
        for (int k = 0; k < m; ++k) batch.add(leaf[k], before.soft[i], i, before);
        x[i] = 0;
        if constexpr (Slope) slope[i] = 0;
    }
    if (batch.count > 0) flush();
}

// Slot 0 applied to the raw table at n <= kCtl arbitrary points. Overwrites p.
void evalInner(const Block& b, const WarpView& w, const Points& p, int n, bool withSlope, float* x, float* slope) {
    const int mode = w.mode, padded = (n + 3) & ~3;
    const bool edged = hasEdges(mode), folds = mode == WarpFold;
    alignas(16) float ph[kCtl], d[kCtl], soft[kCtl], gain[kCtl];
    alignas(16) int32_t flag[kCtl];
    int32_t any = 0;
    if (movesPhase(mode)) {
        if (edged) {
            const size_t bytes = (size_t) padded * sizeof(float);
            std::memcpy(ph, p.ph, bytes); std::memcpy(d, p.d, bytes); std::memcpy(soft, p.soft, bytes);
        }
        any = warpPhase(w, padded, p.ph, p.d, p.soft, gain, flag);
    }
    readPoints(b, p, padded, withSlope || folds, x, slope);
    if (usesGain(mode)) {
        for (int i = 0; i < padded; ++i) x[i] *= gain[i];
        if (withSlope) for (int i = 0; i < padded; ++i) slope[i] *= gain[i];
    }
    if (any) {
        const Points before { ph, d, soft, p.frac, p.frame };
        auto read = [&](LeafBatch& leaves, int count, float* v, float* dv) { readPoints(b, leaves.points(), count, withSlope, v, dv); };
        if (withSlope) resolveEdges<true>(w, n, before, flag, x, slope, read);
        else           resolveEdges<false>(w, n, before, flag, x, slope, read);
    }
    applyGainOrFold(w, padded, x, slope, withSlope);
}

void renderWarped(const Block& b, int v, float* x) {
    const int n = b.padded;
    alignas(16) float ph[kCtl], d[kCtl], soft[kCtl], slope[kCtl], gain[kCtl];
    const uint32_t ph0 = b.phase[v], inc = b.inc[v], dInc = (uint32_t) b.dInc[(size_t) v];
    for (int i = 0; i < n; ++i) {
        const uint32_t k = (uint32_t) i, at = ph0 + k * inc + dInc * ((k * (k + 1)) >> 1);
        ph[i] = (float) (int32_t) (at >> 8) * (1.f / 16777216.f);
        d[i] = (float) (int32_t) (inc + dInc * k) * kPhaseToFloat;
        soft[i] = b.soften;
    }
    const WarpRun &in = b.slot[0], &out = b.slot[1];
    alignas(16) float inLimit[kCtl], outLimit[kCtl];
    const float inc0 = (float) inc * kPhaseToFloat, inc1 = (float) (inc + dInc * (uint32_t) b.n) * kPhaseToFloat;
    rampLimit(in, inc0, inc1, b.n, n, inLimit);
    rampLimit(out, inc0, inc1, b.n, n, outLimit);
    const WarpView inner { in.mode, in.ease, in.a, in.b, inLimit }, outer { out.mode, out.ease, out.a, out.b, outLimit };
    const Points p { ph, d, soft, b.frac, b.frame };
    const bool folds = out.mode == WarpFold, edged = hasEdges(out.mode);

    alignas(16) float outerPh[kCtl], outerD[kCtl], outerSoft[kCtl];
    alignas(16) int32_t flag[kCtl];
    int32_t any = 0;
    if (movesPhase(out.mode)) {
        if (edged) {
            std::memcpy(outerPh, ph, sizeof ph); std::memcpy(outerD, d, sizeof d); std::memcpy(outerSoft, soft, sizeof soft);
        }
        any = warpPhase(outer, n, ph, d, soft, gain, flag);
    }
    evalInner(b, inner, p, n, folds, x, slope);
    if (usesGain(out.mode)) for (int i = 0; i < n; ++i) x[i] *= gain[i];
    if (any)
        resolveEdges<false>(outer, b.n, { outerPh, outerD, outerSoft, b.frac, b.frame }, flag, x, slope,
                            [&](LeafBatch& leaves, int count, float* val, float* dv) {
            alignas(16) float a[kCtl], c[kCtl], limit[kCtl];
            for (int k = 0; k < count; ++k) {
                const auto o = k < leaves.count ? leaves.owner[k] : 0;
                a[k] = in.a[o]; c[k] = in.b[o]; limit[k] = inLimit[o];
            }
            evalInner(b, { in.mode, in.ease, a, c, limit }, leaves.points(), count, false, val, dv);
        });
    applyGainOrFold(outer, n, x, slope, false);
}

struct MipChoice { int mip; float octave; };        // octave: 1..2 position inside the mip's octave
inline MipChoice chooseMip(float inc) {
    const float y = std::clamp(inc * kMipScale, 0.5f, 2047.f);
    const int32_t bits = std::bit_cast<int32_t>(y);
    return { (bits >> 23) - 126, std::bit_cast<float>((bits & 0x7fffff) | 0x3f800000) };
}

// Adds every audible unison voice into L/R/M. Reads state only, so a call can be repeated with other warp settings.
void renderVoices(const Block& b, float* __restrict L, float* __restrict R, float* __restrict M) {
    alignas(16) float x[kCtl], upper[kCtl];
    std::fill(L, L + kCtl, 0.f); std::fill(R, R + kCtl, 0.f); std::fill(M, M + kCtl, 0.f);
    const bool warped = b.wide || movesPhase(b.slot[0].mode) || movesPhase(b.slot[1].mode)
                      || b.slot[0].mode == WarpFold || b.slot[1].mode == WarpFold;
    for (int v = 0; v < b.voices; ++v) {
        const auto k = (size_t) v;
        const uint32_t inc = b.inc[v], incEnd = inc + (uint32_t) b.dInc[k] * (uint32_t) (b.padded - 1);
        const float inc0 = (float) inc * kPhaseToFloat, inc1 = (float) incEnd * kPhaseToFloat;
        const MipChoice c0 = chooseMip(inc0), c1 = chooseMip(inc1);
        if (warped || c0.mip != c1.mip) renderWarped(b, v, x);
        else {
            const auto read = b.morph ? readUniform<true> : readUniform<false>;
            read(b, c0.mip, b.phase[v], inc, b.dInc[k], x);
            if (std::max(c0.octave, c1.octave) > kFadeStart) {
                read(b, c0.mip + 1, b.phase[v], inc, b.dInc[k], upper);
                const float step = (c1.octave - c0.octave) / (float) (b.padded - 1), from = c0.octave - kFadeStart;
                for (int i = 0; i < b.padded; ++i)
                    x[i] += (upper[i] - x[i]) * (std::max(from + step * (float) i, 0.f) * (1.f / (2.f - kFadeStart)));
            }
            for (const WarpRun& s : b.slot)
                if (isGain(s.mode)) for (int i = 0; i < b.padded; ++i) x[i] *= s.a[i];
        }
        const float gm = b.gM[v], dm = b.dM[k];
        if (b.stereo) {
            const float gl = b.gL[v], gr = b.gR[v], dl = b.dL[k], dr = b.dR[k];
            for (int i = 0; i < b.padded; ++i) {
                const float t = (float) (i + 1);
                L[i] += x[i] * (gl + dl * t);
                R[i] += x[i] * (gr + dr * t);
                M[i] += x[i] * (gm + dm * t);
            }
        }
        else for (int i = 0; i < b.padded; ++i) M[i] += x[i] * (gm + dm * (float) (i + 1));
    }
}

// ---- amounts to coefficients ----
struct Coef { float a = 0, b = 0; };
Coef coefFor(int mode, float amt) {
    switch (mode) {
        case WarpSync:      return { std::exp2(4.f * amt), 0 };
        case WarpSyncSoft:  { const float t = std::min(1.f, 8.f * amt); return { std::exp2(4.f * amt), t * t * (3 - 2 * t) }; }
        case WarpBendP: case WarpAsymP:   return { std::exp2(5.f * amt), 0 };
        case WarpBendM: case WarpAsymM:   return { std::exp2(-5.f * amt), 0 };
        case WarpBendPM: case WarpAsymPM: return { std::exp2(5.f * (2.f * amt - 1.f)), 0 };
        case WarpPWM:       return { 1.f - 0.95f * amt, 0 };
        case WarpFlip: case WarpMirror:   return { 1.f - 0.5f * amt, 0 };
        case WarpQuantize:  return { std::exp2(8.f - 7.f * amt), std::min(1.f, 16.f * amt) };
        case WarpFold:      { const float t = 1.f - std::min(1.f, 8.f * amt); return { 0.25f + 1.75f * amt, 1.f - t * t }; }
        case WarpSineRemap: return { 0.8f * amt, 0 };
        case WarpFmA: case WarpFmB: case WarpFmC: case WarpFmSub: case WarpFmNoise: return { 4.f * amt * amt, 0 };
        default:            return { amt, 0 };                                  // AM, RM: depth
    }
}

const float* busFor(int mode, const FmBuses& fm) {
    switch (mode) {
        case WarpFmA: case WarpAmA: case WarpRmA: return fm.osc[0];
        case WarpFmB: case WarpAmB: case WarpRmB: return fm.osc[1];
        case WarpFmC: case WarpAmC: case WarpRmC: return fm.osc[2];
        case WarpFmSub: return fm.sub;
        case WarpFmNoise: return fm.noise;
        default: return nullptr;
    }
}

// A unison stack can exceed +/-1. Transparent below that, never beyond +/-1.5, so an RM/AM loop cannot run away.
inline float tame(float x) {
    x = x > -16.f && x < 16.f ? x : 0.f;            // also catches NaN
    const float over = std::max(std::abs(x) - 1.f, 0.f), lim = std::abs(x) - over + over / (1.f + 2.f * over);
    return x < 0 ? -lim : lim;
}

void prepareWarp(WarpRun& s, int mode, float from, float to, const FmBuses& fm, int n, int padded, bool first, FmHistory& history) {
    const float rest = isBipolar(mode) ? 0.5f : 0.f;
    s.mode = from == rest && to == rest ? (int) WarpOff : mode;
    if (s.mode == WarpOff || first) history.valid = false;
    if (s.mode == WarpOff) return;
    const Coef c0 = coefFor(mode, from), c1 = from == to ? c0 : coefFor(mode, to);
    const float da = (c1.a - c0.a) / (float) n, db = (c1.b - c0.b) / (float) n;
    for (int i = 0; i < padded; ++i) {
        const float t = (float) std::min(i + 1, n);
        s.a[i] = c0.a + da * t;
        s.b[i] = c0.b + db * t;
    }
    const float* bus = busFor(mode, fm);
    if (bus == nullptr) return;
    constexpr int kPast = (int) std::tuple_size_v<decltype(history.x)>;
    float raw[kPast + kCtl];
    float* m = raw + kPast;
    for (int i = 0; i < n; ++i) m[i] = tame(bus[i]);
    for (int i = n; i < padded; ++i) m[i] = m[n - 1];
    if (mode == WarpFmNoise) {
        // Broadband anyway: smoothing it, or letting it drive the mip choice, would only dull the result.
        for (int i = 0; i < padded; ++i) { s.a[i] *= m[i]; s.b[i] = 0; }
    }
    else if (isFm(mode)) {
        s.depth[0] = c0.a; s.depth[1] = c1.a;
        for (int i = 0; i < kPast; ++i) raw[i] = history.valid ? history.x[(size_t) i] : m[0];
        // A modulator edge sweeps the phase through many cycles in a sample or two, which no mip can band-limit.
        // A 5-tap smoother (-3 dB at 0.11 of the sample rate) tames that and leaves room for a centred velocity.
        float smooth[kCtl + 2];
        for (int i = 0; i < padded + 2; ++i) {
            const float* q = raw + i;
            smooth[i] = (q[0] + q[4]) * (1.f / 16) + (q[1] + q[3]) * 0.25f + q[2] * 0.375f;
        }
        for (int i = 0; i < padded; ++i) {
            const float depth = s.a[i];
            s.a[i] = depth * smooth[i + 1];
            s.b[i] = depth * 0.5f * (smooth[i + 2] - smooth[i]) + da * smooth[i + 1];
        }
        for (int i = 0; i < kPast; ++i) history.x[(size_t) i] = raw[n + i];
        history.valid = true;
    }
    else if (mode <= WarpAmC) for (int i = 0; i < padded; ++i) s.a[i] = 1.f + s.a[i] * (0.5f * (1.f + m[i]) - 1.f);
    else                      for (int i = 0; i < padded; ++i) s.a[i] = 1.f + s.a[i] * (m[i] - 1.f);
}

// Everything that dulls the table eases in from rest, so that leaving neutral doesn't step the brightness
void settleMips(Block& b, const std::array<float, 2>& amount) {
    float warped = 0, fold = 0;
    for (size_t s = 0; s < 2; ++s) {
        const int m = b.slot[s].mode;
        const float t = isBipolar(m) ? std::abs(2.f * amount[s] - 1.f) : amount[s], ease = std::min(1.f, 8.f * t);
        b.slot[s].ease = ease;
        if (m == WarpFold) fold += 0.5f * ease + 2.5f * t;
        if (m == WarpFold || (movesPhase(m) && m != WarpQuantize && m != WarpFmNoise)) warped = std::max(warped, ease);
    }
    b.fadeStart = lerp(kFadeStart, 1.f, warped);
    b.soften = 1.f + fold;
}

inline float bounded(float x, float lo, float hi) { return x > lo ? (x < hi ? x : hi) : lo; }      // NaN -> lo
inline int choice(float x, int count) { return (int) bounded(x + 0.5f, 0.f, (float) (count - 1)); }

} // namespace

void WavetableOsc::prepare(double sampleRate) {
    sr = sampleRate > 0 ? sampleRate : 44100;
    residualLength = std::max(1, (int) (0.0015 * sr));
    lastTable = nullptr;
    cachedFrame = -1;
    phase.fill(0); inc.fill(0);
    gainL.fill(0); gainR.fill(0); gainM.fill(0);
    voices = sounding = 0;
    residualLeft = 0;
    fresh = true;
}

void WavetableOsc::layoutUnison(const float* p) {
    const std::array<float, 6> key { p[P::OscUnison], p[P::OscDetune], p[P::OscBlend], p[P::OscWidth], p[P::OscPan], p[P::OscPhaseRand] };
    if (voices > 0 && key == layoutKey) return;
    layoutKey = key;
    voices = 1 + choice(key[0] - 1.f, kMaxUnison);
    const float detune = bounded(key[1], 0, 1), blend = bounded(key[2], 0, 1), width = bounded(key[3], 0, 1);
    const float pan = bounded(key[4], -1, 1), rnd = bounded(key[5], 0, 1);

    // Level of centre and side voices: all equal at the default 0.75, centre only at 0, sides only at 1.
    const float side = blend < 0.75f ? std::sin(blend * (kPi / 1.5f)) : 1.f;
    const float centre = blend > 0.75f ? std::cos((blend - 0.75f) * kTwoPi) : 1.f;

    // Fixed irregularities so symmetric pairs don't beat in lockstep
    static constexpr float kSkew[kMaxUnison] { 0.f, 0.f, .031f, -.022f, -.027f, .036f, .019f, -.034f,
                                               -.038f, .012f, .026f, -.017f, -.011f, .029f, 0.f, 0.f };
    const int odd = voices & 1;
    float power = 0, sum = 0;
    for (int v = 0; v < voices; ++v) {
        const auto k = (size_t) v;
        const int ring = odd ? (v + 1) / 2 : v / 2;
        const float x = voices == 1 ? 0.f : (float) (odd ? 2 * ring : 2 * ring + 1) / (float) (voices - 1);     // 0..1 from the centre
        const float sign = ((v + odd) & 1) ? 1.f : -1.f;
        const float spread = std::min(1.f, x * std::sqrt(x) * (1.f + kSkew[k]));        // close to the classic supersaw spacing
        ratio[k] = std::exp2(sign * spread * detune / 12.f);
        const float place = sign * ((ring & 1) ? -1.f : 1.f) * std::sqrt(x) * width;    // alternate, so neither side is the sharp one
        const float at = bounded(pan + (1.f - std::abs(pan)) * place, -1.f, 1.f);
        const bool isCentre = odd ? v == 0 : v < 2;
        const float g = isCentre ? centre : side;
        unity[k] = g;
        const float turn = 0.125f * (at + 1.f);                                         // constant power, -3 dB in the centre
        panL[k] = sin2pi(0.25f - turn); panR[k] = sin2pi(turn);
        power += g * g; sum += g;
    }
    if (power < 1e-6f) { unity[0] = 1; power = sum = 1; }
    // Equal power, except that undetuned voices with aligned phases are copies and add in amplitude.
    const float a = kPi * rnd, sinc = a < 1e-3f ? 1.f : std::sin(a) / a, still = 1.f - std::min(1.f, detune / 0.02f);
    const float alike = sinc * sinc * still * still;
    const float norm = 1.f / std::sqrt(power + (sum * sum - power) * alike);
    for (int v = 0; v < voices; ++v) unity[(size_t) v] *= norm;
}

void WavetableOsc::noteOn(const float* p, uint32_t seed) {
    layoutUnison(p);
    Rng rng;
    rng.seed((seed ^ (seed >> 15)) * 2654435761u + 0x5bd1e995u);
    for (int i = 0; i < 4; ++i) rng.next();
    const double start = (double) bounded(p[P::OscPhase], 0, 360) / 360.0, rnd = (double) bounded(p[P::OscPhaseRand], 0, 1);
    for (auto& ph : phase) {
        const double c = start + rnd * (double) rng.uni();
        ph = (uint32_t) (uint64_t) ((c - std::floor(c)) * 4294967296.0);
    }
    const float level = bounded(p[P::OscLevel], 0, 1);
    for (size_t v = 0; v < (size_t) kMaxUnison; ++v) {
        const bool on = (int) v < voices;
        gainM[v] = on ? unity[v] : 0.f;
        gainL[v] = gainM[v] * level * panL[v];
        gainR[v] = gainM[v] * level * panR[v];
    }
    sounding = voices;
    pos = bounded(p[P::OscPos], 0, 1);
    mode = { choice(p[P::OscWarp1], kNumWarps), choice(p[P::OscWarp2], kNumWarps) };
    amount = { bounded(p[P::OscWarp1Amt], 0, 1), bounded(p[P::OscWarp2Amt], 0, 1) };
    fmPast = {};
    last = {}; residualLeft = 0;
    fresh = true;
}

void WavetableOsc::cacheFrames(const Wavetable& t, int frame) {
    const int second = std::min(frame + 1, t.frames - 1);
    for (int m = 0; m < Wavetable::kMips; ++m) frames[(size_t) m] = { t.frame(m, frame), t.frame(m, second) };
    for (size_t m = Wavetable::kMips; m < (size_t) kRows; ++m) frames[m] = { kSilence + 1, kSilence + 1 };
    cachedFrame = frame;
}

void WavetableOsc::render(const float* p, float hz, const FmBuses& fm, const Wavetable& table,
                          float* outL, float* outR, float* mono, int n) {
    n = std::clamp(n, 1, kCtl);
    alignas(16) float L[kCtl], R[kCtl], M[kCtl];
    Block b;
    b.n = n;
    b.padded = (n + 3) & ~3;

    // table and position
    bool swapped = false;
    if (&table != lastTable || table.data.data() != tableData || table.frames != tableFrames) {
        swapped = lastTable != nullptr && ! fresh;
        lastTable = &table; tableData = table.data.data(); tableFrames = table.frames;
        for (int m = 0; m < Wavetable::kMips; ++m) sizes[(size_t) m] = (float) table.mipSize(m);
        sizes[Wavetable::kMips] = sizes[Wavetable::kMips + 1] = 1;
        cachedFrame = -1;
    }
    const float span = (float) (table.frames - 1), newPos = bounded(p[P::OscPos], 0, 1);
    const float pos0 = pos * span, pos1 = newPos * span;
    pos = newPos;
    const int frame = (int) std::min(pos0, pos1), frameEnd = (int) std::max(pos0, pos1);
    b.morph = pos0 != pos1 || pos0 != (float) frame;
    b.wide = frameEnd != frame;
    for (int i = 0; i < b.padded; ++i) {
        const float x = std::max(pos0 + (pos1 - pos0) * ((float) std::min(i + 1, n) / (float) n) - (float) frame, 0.f);
        b.frame[i] = b.wide ? (int) x : 0;          // rounding must not reach a frame that isn't in the pointer table
        b.frac[i] = x - (float) b.frame[i];
    }
    const float* wide[kRows * 66];
    if (b.wide) {
        b.stride = std::min(frameEnd - frame + 2, 66);
        for (int m = 0; m < kRows; ++m)
            for (int f = 0; f < b.stride; ++f)
                wide[m * b.stride + f] = m < Wavetable::kMips ? table.frame(m, std::min(frame + f, table.frames - 1)) : kSilence + 1;
        b.pointers = wide;
    }
    else {
        if (frame != cachedFrame) cacheFrames(table, frame);
        b.pointers = frames[0].data();
    }
    b.sizes = sizes.data();

    // pitch and gain targets
    layoutUnison(p);
    const float newSemis = 12.f * p[P::OscOctave] + p[P::OscSemi] + p[P::OscPitch] + 0.01f * p[P::OscFine];
    if (newSemis != semis) { semis = newSemis; semisRatio = std::exp2(newSemis / 12.f); }
    const double base = (double) (asBool(p[P::OscKeytrack]) ? hz : 261.625565f) * (double) semisRatio / sr;
    const double cycles = base > 0 ? std::min(base, 0.49) : 0.0;
    const float level = bounded(p[P::OscLevel], 0, 1);

    PerVoice<uint32_t> incTo {};
    PerVoice<float> toL {}, toR {}, toM {};
    b.voices = sounding = std::max(sounding, voices);
    const float perSample = 1.f / (float) n;
    float loudest = 0;
    for (size_t v = 0; v < (size_t) sounding; ++v) {
        const bool on = (int) v < voices;
        incTo[v] = on ? (uint32_t) (std::min(cycles * (double) ratio[v], 0.49) * 4294967296.0 + 0.5) : inc[v];
        if (fresh || inc[v] == 0) inc[v] = incTo[v];
        b.dInc[v] = (int32_t) (((int64_t) incTo[v] - (int64_t) inc[v]) / n);
        toM[v] = on ? unity[v] : 0.f;
        toL[v] = toM[v] * level * panL[v];
        toR[v] = toM[v] * level * panR[v];
        b.dM[v] = (toM[v] - gainM[v]) * perSample;
        b.dL[v] = (toL[v] - gainL[v]) * perSample;
        b.dR[v] = (toR[v] - gainR[v]) * perSample;
        loudest = std::max(loudest, gainL[v] + gainR[v] + toL[v] + toR[v]);
    }
    b.stereo = loudest > 0;
    b.phase = phase.data(); b.inc = inc.data();
    b.gL = gainL.data(); b.gR = gainR.data(); b.gM = gainM.data();

    // warps. A mode change is rendered once more with the old settings to learn the exact size of the jump.
    const std::array<int, 2> newMode { choice(p[P::OscWarp1], kNumWarps), choice(p[P::OscWarp2], kNumWarps) };
    const std::array<float, 2> newAmount { bounded(p[P::OscWarp1Amt], 0, 1), bounded(p[P::OscWarp2Amt], 0, 1) };
    const bool modeChanged = newMode != mode && ! fresh;
    if (modeChanged && ! swapped) {
        Block one = b;
        one.n = 1; one.padded = 4;
        for (size_t s = 0; s < 2; ++s) { FmHistory keep = fmPast[s]; prepareWarp(one.slot[s], mode[s], amount[s], amount[s], fm, 1, 4, false, keep); }
        settleMips(one, amount);
        renderVoices(one, L, R, M);
        last = { L[0], R[0], M[0] };
        // the residual still being faded out is part of what was heard
        if (residualLeft > 0) for (size_t c = 0; c < 3; ++c) last[c] += residual[c] * (float) residualLeft / (float) residualLength;
    }
    for (size_t s = 0; s < 2; ++s) {
        const bool first = fresh || newMode[s] != mode[s];
        prepareWarp(b.slot[s], newMode[s], first ? newAmount[s] : amount[s], newAmount[s], fm, n, b.padded, first, fmPast[s]);
    }
    mode = newMode; amount = newAmount;
    settleMips(b, amount);

    renderVoices(b, L, R, M);

    if (swapped || modeChanged) {
        residual = { last[0] - L[0], last[1] - R[0], last[2] - M[0] };
        residualLeft = residualLength;
    }
    if (residualLeft > 0) {
        const float step = 1.f / (float) residualLength;
        for (int i = 0; i < n && residualLeft > 0; ++i, --residualLeft) {
            const float g = (float) residualLeft * step;
            L[i] += residual[0] * g; R[i] += residual[1] * g; M[i] += residual[2] * g;
        }
    }
    last = { L[n - 1], R[n - 1], M[n - 1] };

    // advance
    const uint32_t k = (uint32_t) n, tri = (k * (k + 1)) >> 1;
    for (size_t v = 0; v < (size_t) sounding; ++v) {
        phase[v] += k * inc[v] + tri * (uint32_t) b.dInc[v];
        inc[v] = incTo[v];
        gainL[v] = toL[v]; gainR[v] = toR[v]; gainM[v] = toM[v];
    }
    for (int v = voices; v < sounding; ++v) inc[(size_t) v] = 0;       // picks up the current pitch when it returns
    sounding = voices;
    fresh = false;

    std::memcpy(outL, L, (size_t) n * sizeof(float));
    std::memcpy(outR, R, (size_t) n * sizeof(float));
    std::memcpy(mono, M, (size_t) n * sizeof(float));
}

float WavetableOsc::displayPhase() const { return (float) (phase[0] >> 8) * (1.f / 16777216.f); }

} // namespace ichor
