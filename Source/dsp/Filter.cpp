#include "Filter.h"
#include <complex>
#include <cstring>

// Every algorithm is a zero-delay (trapezoidal) structure whose output gain compensation sits at
// the INPUT, so the state is always in output units and a sudden RES change cannot release a burst.
// Coefficients are ramped linearly inside a call. For the SVFs that is unconditionally stable: the
// state matrix is linear in the coefficients and a contraction (Euclidean norm) at both ends of the ramp.

namespace ichor {
namespace {

using F2 = float __attribute__((vector_size(8)));      // { left, right }
using F4 = float __attribute__((vector_size(16)));
using Cx = std::complex<double>;

constexpr int kMinRamp = 16;                           // shorter calls still ramp at this rate
constexpr int kFatCoef = 30, kFatState = 30;
constexpr float kNoLimit = 1e9f;

inline F2 both(float x) { return F2 { x, x }; }
inline F2 load(const float* p) { F2 v; std::memcpy(&v, p, sizeof v); return v; }
inline void store(float* p, F2 v) { std::memcpy(p, &v, sizeof v); }
inline F2 vabs(F2 x) { return __builtin_elementwise_abs(x); }
inline F2 vclamp(F2 x, float lim) { return __builtin_elementwise_min(__builtin_elementwise_max(x, both(-lim)), both(lim)); }
inline float unit(float x) { return x > 0.f ? std::min(x, 1.f) : 0.f; }                 // NaN -> 0

// tanh, within 2.4 %, exactly +-1 with zero slope at +-3
inline F2 softClip(F2 x) { x = vclamp(x, 3.f); const F2 a = x * x; return x * (27.f + a) / (27.f + 9.f * a); }

// Identity up to t, then bends towards 2t. Only touched by resonant peaks, so it is a predicted-away branch.
inline float knee(float x, float t) {
    const float a = std::fabs(x);
    if (a <= t) return x;
    const float o = (a - t) / t;
    return std::copysign(t + t * o / (1.f + o), x);
}
inline F2 limited(F2 x, float t) {
    const F2 a = vabs(x);
    if (__builtin_expect(a[0] > t || a[1] > t, 0)) return F2 { knee(x[0], t), knee(x[1], t) };
    return x;
}

inline F2 sin2pi(F2 p) {                               // any phase in cycles
    p -= __builtin_elementwise_roundeven(p);
    const F2 folded = __builtin_elementwise_copysign(both(0.5f), p) - p;
    p = __builtin_elementwise_abs(p) > both(0.25f) ? folded : p;
    const F2 x = p * kTwoPi, a = x * x;
    return x * (1.f + a * (-1.6666667e-1f + a * (8.3333310e-3f + a * (-1.9840874e-4f + a * 2.7525562e-6f))));
}

// ---------------------------------------------------------------- parameter laws

inline float cutoffLimit(double sr) { return (float) (0.49 * sr); }
inline float warp(float hz, double sr) { return std::tan(kPi * std::clamp(hz, 5.f, cutoffLimit(sr)) / (float) sr); }
inline float onePole(float hz, double sr) { return 1.f - std::exp(-kTwoPi * std::min(hz, cutoffLimit(sr)) / (float) sr); }

inline bool splitsStereo(int t) { return t == FtHP12 || t == FtHP24 || t == FtBP12 || t == FtBP24 || t == FtNotch || t == FtPeak || t == FtGritHP; }
inline bool hasFat(int t) { return t == FtLP6 || t == FtLP12 || t == FtLP24 || t == FtGritLP; }
inline bool isDelay(int t) { return t == FtCombP || t == FtCombM || t == FtFlange; }
inline float splitRatio(int t, float var, int ch) { return splitsStereo(t) && var > 0 ? std::exp2(var * (ch ? 0.75f : -0.75f)) : 1.f; }
constexpr float kFatHz = 130.f, kFatMax = 1.6f, kFatTrim = 0.2f;        // full FAT: +5.9 dB below, -2.4 dB above

// DRIVE: R * tanh(pre * x) / tanh(pre * R), trimmed because a squashed wave is denser than its input.
// Written as x * gain * tanh(pre x)/(pre x) so that both numbers can be ramped from the exactly linear pre = 0, gain = 1.
struct Drive { float pre, gain; };
inline Drive driveLaw(float d) {
    const float pre = 10.f * d * std::sqrt(d), c = std::min(0.5f * pre, 3.f), a = c * c;
    return { pre, 0.5f * pre / std::max(c, 1e-9f) * (27.f + 9.f * a) / (27.f + a) / (1.f + 0.05f * pre) };
}

// How far (in samples) nonlinear gains are extrapolated; less where the filter itself moves within a sample
inline float reachFor(float g) { return 1.5f / (1.f + 5.f * g * g); }

struct Section { float g[2], k, in, m0, m1, m2; };      // out = m0 x + m1 bp + m2 lp, SVF fed with in * x

int designSvf(int type, float fc, float res, float var, double sr, Section* s) {
    const float r = res * std::sqrt(std::sqrt(res));
    auto tune = [&](Section& q, float ratio) {
        q.g[0] = warp(fc * ratio * splitRatio(type, var, 0), sr);
        q.g[1] = splitsStereo(type) && var > 0 ? warp(fc * ratio * splitRatio(type, var, 1), sr) : q.g[0];
    };
    auto lp = [](Section& q, float Q, float in) { q.k = 1.f / Q; q.in = in; q.m0 = 0; q.m1 = 0; q.m2 = 1; };
    auto hp = [](Section& q, float Q, float in) { q.k = 1.f / Q; q.in = in; q.m0 = in; q.m1 = -q.k; q.m2 = -1; };
    auto bp = [](Section& q, float Q, float peak) { q.k = 1.f / Q; q.in = q.k * peak; q.m0 = 0; q.m1 = 1; q.m2 = 0; };
    auto notch = [](Section& q, float Q) { q.k = 1.f / Q; q.in = 1; q.m0 = 1; q.m1 = -q.k; q.m2 = 0; };
    tune(s[0], 1.f);
    const float octaves = 4.8073549f * r, boost = std::exp2(octaves);        // Q relative to Butterworth, up to x28
    const float tame = std::exp2(-0.3f * octaves);       // resonance comes with a lower passband instead of a louder output
    switch (type) {
        case FtLP6: {                                    // (1 + s) / (s^2 + ks + 1): one pole at RES 0, still 6 dB/oct when it rings
            const float Q = 0.5f * std::pow(24.f, r);
            lp(s[0], Q, std::pow(2.f * Q, -0.3f)); s[0].m1 = 1; return 1; }
        case FtLP12: lp(s[0], 0.70710678f * boost, tame); return 1;
        case FtHP12: hp(s[0], 0.70710678f * boost, tame); return 1;
        case FtBP12: bp(s[0], 0.6f * boost, std::sqrt(boost)); return 1;
        case FtNotch: notch(s[0], 0.5f * std::pow(16.f, res)); return 1;
        case FtPeak: {
            const float h = std::pow(10.f, 1.2f * res) - 1.f;
            bp(s[0], 1.f + 3.f * res, h); s[0].m0 = 1; return 1; }
        case FtMorph: {
            const float Q = 0.70710678f * boost, c = tame;
            const float wl = std::max(0.f, 1.f - 2.f * var), wh = std::max(0.f, 2.f * var - 1.f), wb = 1.f - wl - wh;
            hp(s[0], Q, c);
            s[0].m0 *= wh; s[0].m1 = s[0].m1 * wh + wb * (1.f + 0.41421356f / boost); s[0].m2 = wl - wh; return 1; }
        case FtLP24: case FtHP24: {                      // Butterworth pair; the sharp section takes the resonance
            const float Q1 = 0.54119610f * (1.f + 0.7f * r), Q2 = 1.30656296f * std::exp2(3.9068906f * r);
            const float c = std::pow(Q1 * Q2 / 0.70710678f, -0.3f);
            s[1] = s[0];
            if (type == FtLP24) { lp(s[0], Q1, c); lp(s[1], Q2, 1.f); }
            else { hp(s[0], Q1, c); hp(s[1], Q2, 1.f); }
            return 2; }
        case FtBP24: {
            const float Q = 0.6436f * 0.75f * boost;     // two equal sections are 1/0.6436 narrower than one
            s[1] = s[0];
            bp(s[0], Q, std::pow(boost, 0.4f)); bp(s[1], Q, 1.f); return 2; }
        default: {                                       // Dual Notch
            const float o = std::exp2(2.f * var);
            tune(s[0], 1.f / o); tune(s[1], o);
            notch(s[0], 0.5f * std::pow(16.f, res)); notch(s[1], s[0].k > 0 ? 1.f / s[0].k : 1.f); return 2; }
    }
}
inline bool svfLimits(int t) { return t != FtNotch && t != FtDualNotch; }     // notches never exceed unity

inline float ladderK(float res) { return 3.95f * (1.f - std::pow(1.f - res, 1.5f)) + 0.65f * std::pow(res, 12.f); }
inline float ladderComp(float var) { return 0.1f + 0.9f * var; }           // 1 = no bass loss at any RES
constexpr float kLadderScale = 0.5f;

// Diode ladder with the first capacitor halved: 2 / (s^4 + 8s^3 + 20s^2 + 16s + 2), oscillates at sqrt(2) for k = 17
constexpr float kDiodeScale = 0.22f;                     // low enough that the resonance stands over the note, not under it
struct Diode { float g, k, in, out; };
Diode designDiode(float fc, float res, float var, double sr) {
    Diode d;
    d.k = 17.5f * (1.f - std::pow(1.f - res, 1.6f));
    const float open = 1.f - res;                        // without resonance the response droops long before CUTOFF
    d.g = warp(fc, sr) * 0.70710678f * (1.f + 2.f * open * open * open);
    d.in = kDiodeScale * (1.f + d.k * (0.15f + 0.35f * var));
    d.out = std::pow(1.f + d.k, 0.42f) / kDiodeScale;
    return d;
}

constexpr float kGritBias = 0.1f;                         // uneven diodes: even harmonics
struct Grit { float g[2], k, clip; };
Grit designGrit(int type, float fc, float res, float drive, float var, double sr) {
    Grit q;
    const float r = 1.f - std::pow(1.f - res, 1.6f);
    q.k = r * (2.2f + 1.0f * drive);
    const float over = std::max(0.f, q.k - 2.f), tune = 1.f + over * (0.01f + 0.0335f * over);      // clipped oscillation runs flat (measured)
    for (int c = 0; c < 2; ++c) q.g[c] = warp(fc * tune * splitRatio(type, var, c), sr);
    q.clip = 0.75f - 0.25f * drive;
    return q;
}

struct Phaser { float G[4], fb, in, lp, hp; };
Phaser designPhaser(float fc, float res, float var, double sr) {
    Phaser q;
    for (int i = 0; i < 4; ++i) { const float g = warp(fc * std::exp2(1.4f * var * ((float) i - 1.5f)), sr); q.G[i] = g / (1.f + g); }
    q.fb = 0.93f * (1.f - (1.f - res) * (1.f - res));
    q.in = std::pow(1.f - q.fb, 0.3f);
    q.hp = onePole(0.12f * fc, sr); q.lp = onePole(8.f * fc, sr);
    return q;
}

struct Comb { float delay, fb, ff, in, lp, hp; };
Comb designComb(int type, float fc, float res, float var, double sr) {
    Comb q;
    const float f = std::clamp(fc, 16.f, cutoffLimit(sr));
    const float sign = type == FtCombM ? -1.f : 1.f, amount = 1.f - (1.f - res) * (1.f - res);
    const float fb = amount * (type == FtFlange ? 0.93f : 0.995f);
    q.fb = sign * fb; q.ff = sign;
    const float top = cutoffLimit(sr), dark = std::min(3.f * f, top);
    q.lp = var > 0 ? lerp(1.f, onePole(top * std::pow(dark / top, var), sr), std::min(1.f, 20.f * var)) : 1.f;
    q.hp = onePole((type == FtFlange ? 0.15f : 0.02f) * f, sr);          // keeps DC and rumble out of the loop
    // CUTOFF is the pitch of the combs (Comb - rings at odd harmonics, half a period per trip) and the
    // first notch of the flanger. The loop filters' phase at that frequency comes off the delay time.
    const float w = kTwoPi * f / (float) sr;
    const std::complex<float> z = std::polar(1.f, -w);
    const auto h = q.lp / (1.f - (1.f - q.lp) * z) * (1.f - q.hp) * (1.f - z) / (1.f - (1.f - q.hp) * z);
    // Constant loudness for broadband input; a dark loop loses its upper partials and may be hit harder
    const float loop = 1.f - fb * std::norm(q.lp / (1.f - (1.f - q.lp) * std::polar(1.f, -std::min(3.f * w, kPi))));
    q.in = 0.70710678f * (type == FtFlange ? std::pow(loop, 0.35f) : std::sqrt(loop));       // the flanger does not feed back its lows, so they need less taming
    q.delay = std::max(2.f, ((type == FtCombP ? kTwoPi : kPi) + std::arg(h)) / w);
    return q;
}

// Vowel: male (tenor) A E I O U, first four formants. Talkbox: first two formants from "oo" to "ee".
constexpr float kVowelHz[5][4] = { { 650, 1080, 2650, 2900 }, { 400, 1700, 2600, 3200 }, { 290, 1870, 2800, 3250 }, { 400, 800, 2600, 2800 }, { 350, 600, 2700, 2900 } };
constexpr float kVowelDb[5][4] = { { 0, -6, -7, -8 }, { 0, -14, -12, -14 }, { 0, -15, -18, -20 }, { 0, -10, -12, -12 }, { 0, -20, -17, -14 } };
constexpr float kVowelBw[5][4] = { { 80, 90, 120, 130 }, { 70, 80, 100, 120 }, { 40, 90, 100, 120 }, { 70, 80, 100, 130 }, { 40, 60, 100, 120 } };
constexpr float kTalkHz[5][2] = { { 300, 870 }, { 570, 840 }, { 730, 1090 }, { 530, 1840 }, { 270, 2290 } };

struct Bank { int count; float g[4], k[4], amp[4]; };
Bank designBank(int type, float fc, float res, float var, double sr) {
    Bank b;
    // Half an octave per octave around 1 kHz, flattening out at +-1.5 octaves so it stays a voice.
    const float shift = std::exp2(1.5f * std::tanh(std::log2(std::max(fc, 5.f) / 1000.f) / 3.f));
    const float x = var * 4.f;
    const int i = std::min((int) x, 3);
    const float t = x - (float) i;
    const size_t a = (size_t) i, z = a + 1;
    if (type == FtVowel) {
        const float width = 3.f * std::pow(0.15f, res);
        b.count = 4;
        for (size_t j = 0; j < 4; ++j) {
            const float hz = kVowelHz[a][j] * std::pow(kVowelHz[z][j] / kVowelHz[a][j], t);
            b.g[j] = warp(hz * shift, sr);
            b.k[j] = lerp(kVowelBw[a][j], kVowelBw[z][j], t) * width / hz;
            b.amp[j] = dbToGain(lerp(kVowelDb[a][j], kVowelDb[z][j], t) + 7.f + 7.f * res) * (j & 1 ? -1.f : 1.f);   // alternating sign: no hole between neighbours
        }
    } else {
        const float Q = 5.f * std::pow(5.f, res);
        b.count = 2;
        for (size_t j = 0; j < 2; ++j) {
            b.g[j] = warp(kTalkHz[a][j] * std::pow(kTalkHz[z][j] / kTalkHz[a][j], t) * shift, sr);
            b.k[j] = 1.f / Q;
            b.amp[j] = dbToGain(12.f + 8.f * res) * (j & 1 ? -0.8f : 1.f);
        }
    }
    return b;
}

struct Crush { float inc, step, fb, in; };
Crush designCrush(float fc, float res, float var, double sr) {
    const float fb = 0.85f * res;
    return { std::clamp(fc, 5.f, cutoffLimit(sr)) / (float) sr,
             var > 0 ? std::exp2(1.f - (16.f - 14.f * std::pow(var, 0.6f))) : 0.f, fb, std::pow(1.f - fb, 0.25f) };
}

struct Ring { float inc, shape, fb, out; };
Ring designRing(float fc, float res, float var, double sr) {
    return { std::clamp(fc, 1.f, cutoffLimit(sr)) / (float) sr, 30.f * var * var, 0.35f * res * res, 1.25f - 0.25f * std::sqrt(var) };
}

// ---------------------------------------------------------------- coefficient packing

void packSvf(const Section& s, float* c) {
    for (int ch = 0; ch < 2; ++ch) {
        const float g = s.g[ch], a1 = 1.f / (1.f + g * (g + s.k)), a2 = g * a1;
        const float v[7] { 2.f * a1 - 1.f, 2.f * a2, 2.f * g * a2, s.in, s.m0, 0.5f * s.m1, 0.5f * s.m2 };
        for (int i = 0; i < 7; ++i) c[2 * i + ch] = v[i];
    }
}

void design(const FilterParams& p, int type, double sr, float* c) {
    if (hasFat(type)) c[kFatCoef] = kFatMax * p.var;
    switch (type) {
        case FtLadder12: case FtLadder24: {
            const float k = ladderK(p.res);
            // A saturating ladder sings flat in proportion to how far RES is past the threshold, and near Nyquist the
            // extrapolated gains push it sharp. Both measured (tests: oscillation) and tuned out here.
            const float g0 = warp(p.cutoff, sr), g2 = g0 * g0;
            c[0] = g0 * (1.f + std::max(0.f, k - 4.f) * (0.046f - g2 / (1.f + 12.6f * g2)));
            c[1] = k; c[2] = kLadderScale * (1.f + k * ladderComp(p.var)); c[3] = reachFor(c[0]); return; }
        case FtDiode: {
            const Diode d = designDiode(p.cutoff, p.res, p.var, sr);
            const float g = d.g, a = 1.f + 2.f * g;
            const float b4 = 1.f / a, b3 = 1.f / (a - g * g * b4), b2 = 1.f / (a - g * g * b3), b1 = 1.f / (a - 2.f * g * g * b2);
            const float e4 = g * b4, e3 = g * b3, e2 = g * b2, e1 = 2.f * g * b1;
            // Solve the coupled nodes once for each unit state (columns 0..3) and for the input current (column 4)
            for (int j = 0; j < 5; ++j) {
                const float q4 = j == 3 ? b4 : 0, q3 = (j == 2 ? b3 : 0) + e3 * q4, q2 = (j == 1 ? b2 : 0) + e2 * q3, q1 = (j == 0 ? b1 : 0) + e1 * q2;
                const float v1 = q1 + (j == 4 ? e1 : 0), v2 = q2 + e2 * v1, v3 = q3 + e3 * v2, v4 = q4 + e4 * v3;
                const float v[4] { v1, v2, v3, v4 };
                for (int i = 0; i < 4; ++i) c[4 * j + i] = 2.f * v[i] - (i == j ? 1.f : 0.f);
                c[20 + j] = v4;
            }
            c[25] = d.k; c[26] = d.in; c[27] = d.out; c[28] = 1.f / (1.f + d.k * c[24]);
            return; }
        case FtGritLP: case FtGritHP: {
            const Grit q = designGrit(type, p.cutoff, p.res, p.drive, p.var, sr);
            c[0] = q.g[0]; c[1] = q.g[1]; c[2] = q.k; c[3] = 1.f / (q.clip * q.clip); return; }
        case FtCombP: case FtCombM: case FtFlange: {
            const Comb q = designComb(type, p.cutoff, p.res, p.var, sr);
            const float v[] { q.delay, q.fb, q.ff, q.in, q.lp, q.hp };
            std::copy(std::begin(v), std::end(v), c); return; }
        case FtPhaser8: {
            const Phaser q = designPhaser(p.cutoff, p.res, p.var, sr);
            const float v[] { q.G[0], q.G[1], q.G[2], q.G[3], q.fb, q.in, q.lp, q.hp };
            std::copy(std::begin(v), std::end(v), c); return; }
        case FtVowel: case FtTalkbox: {
            // Eight lanes: 4 formants x 2 channels, or (2 formants x 2 channels) x 2 stages
            const Bank b = designBank(type, p.cutoff, p.res, p.var, sr);
            for (int lane = 0; lane < 8; ++lane) {
                const int j = b.count == 4 ? lane >> 1 : (lane >> 1) & 1;
                const float a1 = 1.f / (1.f + b.g[j] * (b.g[j] + b.k[j])), a2 = b.g[j] * a1;
                c[lane] = a1; c[8 + lane] = a2; c[16 + lane] = b.g[j] * a2;
                c[24 + lane] = b.k[j] * (b.count == 4 || lane < 4 ? b.amp[j] : 1.f);
            }
            return; }
        case FtDownsample: {
            const Crush q = designCrush(p.cutoff, p.res, p.var, sr);
            c[0] = q.inc; c[1] = q.step; c[2] = q.fb; c[3] = q.in; return; }
        case FtRingMod: {
            const Ring q = designRing(p.cutoff, p.res, p.var, sr);
            c[0] = q.inc; c[1] = q.shape; c[2] = q.fb; c[3] = q.out; return; }
        default: {
            Section s[2];
            const int count = designSvf(type, p.cutoff, p.res, p.var, sr, s);
            for (int i = 0; i < count; ++i) packSvf(s[i], c + 14 * i); }
    }
}

// ---------------------------------------------------------------- algorithms
// c = coefficients at the start of the call, d = per-sample increments, st = state

template <int N> struct Ramp {                          // N pairs, one per channel
    F2 c[N], d[N];
    Ramp(const float* c0, const float* d0) { for (int i = 0; i < N; ++i) { c[i] = load(c0 + 2 * i); d[i] = load(d0 + 2 * i); } }
    void step() { for (int i = 0; i < N; ++i) c[i] += d[i]; }
};
template <int N> struct MonoRamp {                      // N coefficients shared by both channels
    float c[N], d[N];
    MonoRamp(const float* c0, const float* d0) { for (int i = 0; i < N; ++i) { c[i] = c0[i]; d[i] = d0[i]; } }
    void step() { for (int i = 0; i < N; ++i) c[i] += d[i]; }
    float operator[](int i) const { return c[i]; }
};

template <int Sections> void runSvf(const float* c, const float* d, float* st, float* L, float* R, int n, float limit) {
    Ramp<7 * Sections> q(c, d);
    F2 s[2 * Sections];
    for (int i = 0; i < 2 * Sections; ++i) s[i] = load(st + 2 * i);
    for (int i = 0; i < n; ++i) {
        q.step();
        F2 x { L[i], R[i] };
        for (int j = 0; j < Sections; ++j) {
            const F2* k = q.c + 7 * j;
            F2 &s1 = s[2 * j], &s2 = s[2 * j + 1];
            // Next states directly: shortest dependency chain. Node voltages are the mean of old and new state.
            const F2 in = x * k[3];
            const F2 n1 = k[1] * (in - s2) + k[0] * s1;
            const F2 n2 = (s2 + k[2] * (in - s2)) + k[1] * s1;
            x = k[4] * x + (k[5] * (n1 + s1) + k[6] * (n2 + s2));
            s1 = limited(n1, limit);
            s2 = n2;
        }
        L[i] = x[0]; R[i] = x[1];
    }
    for (int i = 0; i < 2 * Sections; ++i) store(st + 2 * i, s[i]);
}

// Transistor ladder: C dv/dt = tanh(previous) - tanh(v) per stage. tanh(v) is written as v * N/D, which makes the loop
// linear and solvable without a delay in the signal path. N/D comes from extrapolated states: a trapezoidal state lags
// its node by half a sample, plus one sample so that the divisions stay out of the recursion.
template <bool TwoPole> void runLadder(const float* c, const float* d, float* st, float* L, float* R, int n) {
    MonoRamp<4> q(c, d);
    F2 s0 = load(st), s1 = load(st + 2), s2 = load(st + 4), s3 = load(st + 6), xPrev = load(st + 8);
    F2 p0 = load(st + 10), p1 = load(st + 12), p2 = load(st + 14), p3 = load(st + 16), pu = load(st + 18);    // previous values
    F2 e0 = load(st + 20), e1 = load(st + 22), e2 = load(st + 24), e3 = load(st + 26), eu = load(st + 28);    // extrapolated ones
    for (int i = 0; i < n; ++i) {
        q.step();
        const float f = q[0], k = q[1];
        const F2 x = F2 { L[i], R[i] } * q[2];
        const F2 a0 = e0 * e0, a1 = e1 * e1, a2 = e2 * e2, a3 = e3 * e3, au = eu * eu;
        const float reach = q[3];
        const float d0 = 27.f + 27.f * f, d1 = 9.f + f;
        auto stage = [d0, d1](F2 a) { return 1.f / (d0 + d1 * a); };                       // 1 / (D + f N)
        const F2 r0 = stage(a0), r1 = stage(a1), r2 = stage(a2), r3 = stage(a3);
        const F2 c0 = (27.f + a0) * r0, c1 = (27.f + a1) * r1, c2 = (27.f + a2) * r2, c3 = (27.f + a3) * r3, g3 = (27.f + 9.f * a3) * r3;
        const float ff = f * f;
        const F2 c01 = c0 * c1, w2 = f * (g3 * c2), w1 = ff * ((g3 * c2) * c1), w0 = (ff * f) * ((g3 * c2) * c01);   // state -> output weights
        const F2 nu = 27.f + au, solve = nu / ((27.f + 9.f * au) + ((k * f) * nu) * w0);
        const F2 open = (g3 * s3 + w2 * s2) + (w1 * s1 + w0 * s0);
        const F2 u = vclamp(solve * (x - k * open), 1.f);                                 // whatever the estimate, the pair cannot steer more than its tail current
        const F2 y0 = c0 * s0 + (f * c0) * u, y1 = c1 * s1 + (f * c1) * y0, y2 = c2 * s2 + (f * c2) * y1, y3 = c3 * s3 + (f * c3) * y2;
        const F2 out = (TwoPole ? y1 : g3 * (s3 + f * y2)) * (1.f / kLadderScale);
        const F2 un = 0.5f * (x + xPrev) - k * s3;
        auto ahead = [reach](F2 now, F2 before) { return now + reach * (now - before); };
        e0 = ahead(s0, p0); e1 = ahead(s1, p1); e2 = ahead(s2, p2); e3 = ahead(s3, p3); eu = ahead(un, pu);
        p0 = s0; p1 = s1; p2 = s2; p3 = s3; pu = un; xPrev = x;
        const float f2 = 2.f * f;
        s0 += f2 * (u - y0); s1 += f2 * (y0 - y1); s2 += f2 * (y1 - y2); s3 += f2 * (y2 - y3);
        L[i] = out[0]; R[i] = out[1];
    }
    const F2 all[] { s0, s1, s2, s3, xPrev, p0, p1, p2, p3, pu, e0, e1, e2, e3, eu };
    for (int i = 0; i < 15; ++i) store(st + 2 * i, vclamp(all[i], 64.f));
}

// Four coupled RC stages do not factor into one-poles, so this one runs in state-space form: s' = A s + B u, out = C s + D u.
// Ramping A is safe for the same reason as in the SVF (it is a passive network at both ends).
void runDiode(const float* c, const float* d, float* st, float* L, float* R, int n) {
    F4 m[6], dm[6], sl, sr;
    std::memcpy(m, c, sizeof m); std::memcpy(dm, d, sizeof dm);
    std::memcpy(&sl, st, sizeof sl); std::memcpy(&sr, st + 4, sizeof sr);
    MonoRamp<5> q(c + 24, d + 24);                       // D, k, in, out, loop solution
    constexpr float bias = 0.12f;                        // the driving pair is never matched: a little second harmonic
    const float rest = softClip(both(bias))[0], b2 = bias * bias, den = 27.f + 9.f * b2;
    const float unitSlope = den * den / ((27.f + 3.f * b2) * den - 18.f * b2 * (27.f + b2));
    for (int i = 0; i < n; ++i) {
        q.step();
        for (int j = 0; j < 6; ++j) m[j] += dm[j];
        const F4 ol = m[5] * sl, orr = m[5] * sr;
        const F2 open { (ol[0] + ol[1]) + (ol[2] + ol[3]), (orr[0] + orr[1]) + (orr[2] + orr[3]) };
        const F2 x = F2 { L[i], R[i] } * q[2];
        const F2 u = (softClip((x - q[1] * open) * q[4] + bias) - rest) * unitSlope;
        sl = (m[0] * sl[0] + m[1] * sl[1]) + (m[2] * sl[2] + m[3] * sl[3]) + m[4] * u[0];
        sr = (m[0] * sr[0] + m[1] * sr[1]) + (m[2] * sr[2] + m[3] * sr[3]) + m[4] * u[1];
        const F2 out = (open + q[0] * u) * q[3];
        L[i] = out[0]; R[i] = out[1];
    }
    std::memcpy(st, &sl, sizeof sl); std::memcpy(st + 4, &sr, sizeof sr);
}

// Sallen-Key pair: positive feedback of the band-pass node v through clipping diodes, hp = x - 2v + k clip(v) - lp.
// Small signals ring (or oscillate), loud ones are caught by the diodes. v = A + B k clip(v) is solved in one step
// from the small-signal solution; that stays a memoryless function of A, so the resonance does not detune when it clips.
template <bool High> void runGrit(const float* c, const float* d, float* st, float* L, float* R, int n) {
    Ramp<2> q(c, d);
    F2 s1 = load(st), s2 = load(st + 2);
    for (int i = 0; i < n; ++i) {
        q.step();
        const F2 x { L[i], R[i] }, g = q.c[0];
        const float k = q.c[1][0], sharp = q.c[1][1];
        const F2 share = 1.f / (1.f + g * (2.f + g)), beta = k * (g * share), guess = 1.f / (1.f - beta);
        const F2 A = share * s1 + (g * share) * (x - s2);
        const F2 off = A * guess + kGritBias, a = off * off * sharp;
        const F2 N = 27.f + a, D = 27.f + 9.f * a;
        const F2 v1 = A * (D / (D - beta * N)), v2 = s2 + g * v1;
        const F2 out = High ? x - v2 - (2.f - k * (N / D)) * v1 : v2;
        s1 = limited(2.f * v1 - s1, 2.f);
        s2 = 2.f * v2 - s2;
        L[i] = out[0]; R[i] = out[1];
    }
    store(st, s1); store(st + 2, s2);
}

void runPhaser(const float* c, const float* d, float* st, float* L, float* R, int n) {
    MonoRamp<8> q(c, d);
    F2 s[8], y = load(st + 16), lp = load(st + 18), low = load(st + 20);
    for (int i = 0; i < 8; ++i) s[i] = load(st + 2 * i);
    for (int i = 0; i < n; ++i) {
        q.step();
        // Band-limited feedback, otherwise DC and the top octave (where the chain is in phase) pile up
        lp += q[6] * (y - lp); low += q[7] * (lp - low);
        const F2 x = limited(F2 { L[i], R[i] } * q[5] + q[4] * (lp - low), 1.2f);
        y = x;
        for (int j = 0; j < 8; ++j) {
            const float G2 = 2.f * q[j >> 1];
            const F2 in = y;
            y = (G2 - 1.f) * in + (2.f - G2) * s[j];
            s[j] += G2 * (in - s[j]);
        }
        const F2 out = 0.5f * (x + y);
        L[i] = out[0]; R[i] = out[1];
    }
    for (int i = 0; i < 8; ++i) store(st + 2 * i, s[i]);
    store(st + 16, y); store(st + 18, lp); store(st + 20, low);
}

template <bool Cascade> void runBank(const float* c, const float* d, float* st, float* L, float* R, int n) {
    float q[32], dq[32], s1[8], s2[8];
    std::memcpy(q, c, sizeof q); std::memcpy(dq, d, sizeof dq);
    std::memcpy(s1, st, sizeof s1); std::memcpy(s2, st + 8, sizeof s2);
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < 32; ++j) q[j] += dq[j];
        auto lanes = [&](int from, int to, const float* in, float* out) {
            for (int j = from; j < to; ++j) {
                const float v3 = in[j - from] * q[24 + j] - s2[j];
                const float v1 = q[j] * s1[j] + q[8 + j] * v3, v2 = s2[j] + q[8 + j] * s1[j] + q[16 + j] * v3;
                s1[j] = 2.f * v1 - s1[j]; s2[j] = 2.f * v2 - s2[j];
                out[j - from] = v1;
            }
        };
        const float in[8] { L[i], R[i], L[i], R[i], L[i], R[i], L[i], R[i] };
        float o[8];
        if constexpr (Cascade) {
            float mid[4];
            lanes(0, 4, in, mid); lanes(4, 8, mid, o);
            o[0] += o[2]; o[1] += o[3];
        } else {
            lanes(0, 8, in, o);
            o[0] = (o[0] + o[2]) + (o[4] + o[6]); o[1] = (o[1] + o[3]) + (o[5] + o[7]);
        }
        L[i] = knee(o[0], 1.5f); R[i] = knee(o[1], 1.5f);
    }
    std::memcpy(st, s1, sizeof s1); std::memcpy(st + 8, s2, sizeof s2);
}

void runCrush(const float* c, const float* d, float* st, float* L, float* R, int n) {
    MonoRamp<4> q(c, d);
    float phase = st[0];
    F2 held = load(st + 2), prev = load(st + 4), out = load(st + 6);
    for (int i = 0; i < n; ++i) {
        q.step();
        const F2 x { L[i], R[i] };
        phase += q[0];
        if (phase >= 1.f) {
            phase -= 1.f;
            const float late = std::min(1.f, phase / q[0]);          // sample at the exact clock edge, not the next host sample
            held = limited((x + late * (prev - x)) * q[3] - q[2] * held, 1.5f);
            out = q[1] > 0.f ? __builtin_elementwise_roundeven(held / q[1]) * q[1] : held;
        }
        prev = x;
        L[i] = out[0]; R[i] = out[1];
    }
    st[0] = phase; store(st + 2, held); store(st + 4, prev); store(st + 6, out);
}

void runRing(const float* c, const float* d, float* st, float* L, float* R, int n) {
    MonoRamp<4> q(c, d);
    float phase = st[0];
    F2 y1 = load(st + 2), y2 = load(st + 4), y3 = load(st + 6);
    for (int i = 0; i < n; ++i) {
        q.step();
        phase += q[0]; phase -= phase >= 1.f ? 1.f : 0.f;
        // RES bends the carrier phase with the output, which can only ever redistribute energy
        const F2 s = sin2pi((phase + 0.25f) + q[2] * vclamp(0.5f * (y2 + y3), 4.f));
        const F2 y = F2 { L[i], R[i] } * (s * (1.f + q[1]) / (1.f + q[1] * vabs(s))) * q[3];
        y3 = y2; y2 = y1; y1 = y;
        L[i] = y[0]; R[i] = y[1];
    }
    st[0] = phase; store(st + 2, y1); store(st + 4, y2); store(st + 6, y3);
}

void runFat(float c, float d, float pole, float* st, float* L, float* R, int n) {
    F2 lp = load(st);
    for (int i = 0; i < n; ++i) {
        c += d;
        const F2 x { L[i], R[i] };
        lp += pole * (x - lp);
        const F2 y = (x + c * lp) / (1.f + kFatTrim * c);
        L[i] = y[0]; R[i] = y[1];
    }
    store(st, lp);
}

} // namespace

// ---------------------------------------------------------------- StereoFilter

void StereoFilter::prepare(double sampleRate) {
    sr = sampleRate > 1000 ? sampleRate : 44100;
    uint32_t frames = 1;
    while ((double) frames < sr / 16.0 + 8) frames <<= 1;
    line.assign((size_t) frames * 2, 0.f);
    mask = frames - 1;
    fadeLen = (int) (0.005 * sr);
    reset();
}

void StereoFilter::reset() {
    for (auto& s : slots) start(s, s.type);
    active = 0; fadeLeft = 0; fresh = true;
}

void StereoFilter::start(Slot& s, int type) {
    s.type = type;
    s.fresh = true;
    s.st.fill(0.f);
    if (isDelay(type) && mask != 0) {
        // Forget the line without clearing it: only the interpolator's margin has to be real zeros
        for (uint32_t i = 1; i <= 4; ++i) { const size_t k = ((writePos - i) & mask) * 2; line[k] = line[k + 1] = 0.f; }
        valid = 4;
    }
}

void StereoFilter::runDelay(Slot& s, const float* c, const float* d, float* L, float* R, int n) {
    if (mask == 0) return;                               // not prepared
    MonoRamp<6> q(c, d);
    F2 lp = load(&s.st[0]), low = load(&s.st[2]);
    // The delay glides at a bounded rate: a big CUTOFF jump becomes a short pitch swoop instead of a scan through the line
    float delay = s.fresh ? s.tgt[0] : s.st[4];
    const float glide = std::clamp((s.tgt[0] - delay) / (float) n, -4.f, 4.f);
    float* buf = line.data();
    for (int i = 0; i < n; ++i) {
        q.step();
        delay += glide;
        const uint32_t whole = (uint32_t) delay;
        const float t = delay - (float) whole;
        F2 x {};
        if (whole + 2 <= valid) {                        // third-order Lagrange
            const float a = t + 1.f, b = t - 1.f, e = t - 2.f;
            auto tap = [&](uint32_t back) { return load(buf + ((writePos - back) & mask) * 2); };
            x = (tap(whole - 1) * (t * b * e * (-1.f / 6.f)) + tap(whole) * (a * b * e * 0.5f))
              + (tap(whole + 1) * (a * t * e * -0.5f) + tap(whole + 2) * (a * t * b * (1.f / 6.f)));
        }
        lp += q[4] * (x - lp); low += q[5] * (lp - low);
        const F2 back = lp - low;
        const F2 w = limited(F2 { L[i], R[i] } * q[3] + q[1] * back, 0.9f) + 1e-20f - 1e-20f;      // no denormals into the line
        store(buf + (writePos & mask) * 2, w);
        ++writePos; valid = std::min(valid + 1, mask);
        const F2 out = w + q[2] * back;
        L[i] = out[0]; R[i] = out[1];
    }
    store(&s.st[0], lp); store(&s.st[2], low); s.st[4] = delay;
}

void StereoFilter::run(Slot& s, float* L, float* R, int n, const FilterParams& p) {
    if (s.fresh || p.cutoff != s.last.cutoff || p.res != s.last.res || p.var != s.last.var || p.drive != s.last.drive || s.last.type != s.type) {
        design(p, s.type, sr, s.tgt.data());
        s.last = p; s.last.type = s.type;
    }
    if (s.fresh) s.cur = s.tgt;
    alignas(32) float d[kCoefs];
    const float inv = 1.f / (float) std::max(n, kMinRamp);
    for (size_t i = 0; i < kCoefs; ++i) d[i] = (s.tgt[i] - s.cur[i]) * inv;
    const float* c = s.cur.data();
    float* st = s.st.data();

    // An oscillating filter needs something to start from when the input is digital silence
    const bool sings = ((s.type == FtLadder12 || s.type == FtLadder24) && s.tgt[1] > 4.f) || (s.type == FtDiode && s.tgt[25] > 17.f)
                    || ((s.type == FtGritLP || s.type == FtGritHP) && s.tgt[2] > 2.f);
    if (sings && st[0] == 0.f && st[1] == 0.f && st[2] == 0.f && st[3] == 0.f) {
        st[0] = st[1] = 1e-3f;
        if (s.type == FtDiode) { st[1] = 0.f; st[4] = 1e-3f; }
    }

    switch (s.type) {
        case FtLP24: case FtHP24: case FtBP24: case FtDualNotch:
            runSvf<2>(c, d, st, L, R, n, svfLimits(s.type) ? 2.f : kNoLimit); break;
        case FtLadder12:   runLadder<true>(c, d, st, L, R, n); break;
        case FtLadder24:   runLadder<false>(c, d, st, L, R, n); break;
        case FtDiode:      runDiode(c, d, st, L, R, n); break;
        case FtGritLP:     runGrit<false>(c, d, st, L, R, n); break;
        case FtGritHP:     runGrit<true>(c, d, st, L, R, n); break;
        case FtCombP: case FtCombM: case FtFlange: runDelay(s, c, d, L, R, n); break;
        case FtPhaser8:    runPhaser(c, d, st, L, R, n); break;
        case FtVowel:      runBank<false>(c, d, st, L, R, n); break;
        case FtTalkbox:    runBank<true>(c, d, st, L, R, n); break;
        case FtDownsample: runCrush(c, d, st, L, R, n); break;
        case FtRingMod:    runRing(c, d, st, L, R, n); break;
        default:           runSvf<1>(c, d, st, L, R, n, svfLimits(s.type) ? 2.f : kNoLimit); break;
    }
    if (hasFat(s.type) && (s.cur[kFatCoef] != 0.f || s.tgt[kFatCoef] != 0.f))
        runFat(s.cur[kFatCoef], d[kFatCoef], onePole(kFatHz, sr), st + kFatState, L, R, n);

    if (n >= kMinRamp) s.cur = s.tgt;
    else for (size_t i = 0; i < kCoefs; ++i) s.cur[i] += d[i] * (float) n;
    s.fresh = false;

    int broken = 0;
    for (auto& v : s.st) {
        const float a = std::fabs(v);
        broken += ! (a < 1e7f);
        v = a < 1e-18f ? 0.f : v;
    }
    if (broken != 0) { start(s, s.type); std::fill_n(L, n, 0.f); std::fill_n(R, n, 0.f); }
}

void StereoFilter::process(float* L, float* R, int n, const FilterParams& in) {
    FilterParams p;
    p.type = std::clamp(in.type, 0, (int) kNumFilterTypes - 1);
    p.cutoff = in.cutoff > 5.f ? std::min(in.cutoff, cutoffLimit(sr)) : 5.f;
    p.res = unit(in.res); p.drive = unit(in.drive); p.var = unit(in.var); p.mix = unit(in.mix);

    constexpr float ceiling = 1000.f;
    int bad = 0;
    for (int i = 0; i < n; ++i) bad += ! (std::fabs(L[i]) <= ceiling) + ! (std::fabs(R[i]) <= ceiling);
    if (bad != 0) for (float* x : { L, R }) for (int i = 0; i < n; ++i) x[i] = std::isfinite(x[i]) ? std::clamp(x[i], -ceiling, ceiling) : 0.f;

    // A new type waits until a running crossfade is over. The delay types share one algorithm and simply ramp.
    if (fresh) start(slots[active], p.type);
    else if (p.type != slots[active].type) {
        if (isDelay(p.type) && isDelay(slots[active].type)) slots[active].type = p.type;
        else if (fadeLeft == 0) { active ^= 1; start(slots[active], p.type); fadeLeft = fadeLen; }
    }

    float dryL[kCtl], dryR[kCtl], oldL[kCtl], oldR[kCtl];
    if (fresh) mixCur = p.mix;
    const bool blend = mixCur != 1.f || p.mix != 1.f;
    if (blend) { std::copy_n(L, n, dryL); std::copy_n(R, n, dryR); }

    const float inv = 1.f / (float) std::max(n, kMinRamp);
    const bool settled = n >= kMinRamp;
    if (p.drive > 0.f || preCur > 0.f) {
        const Drive t = p.drive > 0.f ? driveLaw(p.drive) : Drive { 0.f, 1.f };
        if (fresh) { preCur = t.pre; gainCur = t.gain; }
        const float dPre = (t.pre - preCur) * inv, dGain = (t.gain - gainCur) * inv;
        for (int i = 0; i < n; ++i) {
            preCur += dPre; gainCur += dGain;
            const F2 x = vclamp(F2 { L[i], R[i] }, 3.f / std::max(preCur, 1e-3f)), y = x * preCur, a = y * y;
            const F2 out = x * gainCur * (27.f + a) / (27.f + 9.f * a);
            L[i] = out[0]; R[i] = out[1];
        }
        if (settled || std::fabs(t.pre - preCur) < 1e-4f) { preCur = t.pre; gainCur = t.gain; }
    } else { preCur = 0.f; gainCur = 1.f; }

    if (fadeLeft > 0) { std::copy_n(L, n, oldL); std::copy_n(R, n, oldR); }
    run(slots[active], L, R, n, p);
    if (fadeLeft > 0) {
        run(slots[active ^ 1], oldL, oldR, n, p);
        const float step = 1.f / (float) fadeLen;
        for (int i = 0; i < n; ++i) {
            const float t = (float) std::max(fadeLeft - 1 - i, 0) * step;
            L[i] += t * (oldL[i] - L[i]); R[i] += t * (oldR[i] - R[i]);
        }
        fadeLeft = std::max(0, fadeLeft - n);
    }

    if (blend) {
        const float dm = (p.mix - mixCur) * inv;
        float m = mixCur;
        for (int i = 0; i < n; ++i) { m += dm; L[i] = dryL[i] + m * (L[i] - dryL[i]); R[i] = dryR[i] + m * (R[i] - dryR[i]); }
        mixCur = settled || std::fabs(p.mix - m) < 1e-5f ? p.mix : m;
    }
    fresh = false;
}

// ---------------------------------------------------------------- response curve

float filterMagnitudeDb(const FilterParams& in, float hz, double sampleRate) {
    const double sr = sampleRate > 1000 ? sampleRate : 44100;
    const int type = std::clamp(in.type, 0, (int) kNumFilterTypes - 1);
    const float cutoff = in.cutoff > 5.f ? std::min(in.cutoff, cutoffLimit(sr)) : 5.f;
    const float res = unit(in.res), drive = unit(in.drive), var = unit(in.var);
    const double mix = unit(in.mix), f = std::clamp((double) hz, 0.1, 0.4999 * sr);
    const double wt = std::tan(kPi * f / sr);
    const Cx z = std::polar(1.0, -2.0 * kPi * f / sr), one(1, 0);          // z^-1
    auto lowpass = [&](double a) { return a / (one - (1 - a) * z); };
    double power = 0;
    for (int ch = 0; ch < 2; ++ch) {
        Cx h = one;
        double extra = 0;                                                    // energy that is not at the input frequency
        switch (type) {
            case FtLadder12: case FtLadder24: {
                const Cx p = one + Cx(0, wt / warp(cutoff, sr)), p2 = p * p;
                const double k = std::min(ladderK(res), 3.95f);
                h = (1.0 + (double) (ladderK(res) * ladderComp(var))) * (type == FtLadder12 ? p2 : one) / (p2 * p2 + k); break; }
            case FtDiode: {
                const Diode d = designDiode(cutoff, res, var, sr);
                const Cx s(0, wt / d.g);
                h = (double) (d.in * d.out) * 2.0 / ((((s + 8.0) * s + 20.0) * s + 16.0) * s + 2.0 + 2.0 * std::min(d.k, 16.8f)); break; }
            case FtGritLP: case FtGritHP: {
                const Grit q = designGrit(type, cutoff, res, drive, var, sr);
                const Cx s(0, wt / q.g[ch]);
                const double a = kGritBias * kGritBias / (q.clip * q.clip);  // diode gain at the bias point
                h = (type == FtGritHP ? s * s : one) / (s * s + std::max(0.03, 2.0 - q.k * (27 + a) / (27 + 9 * a)) * s + 1.0); break; }
            case FtCombP: case FtCombM: case FtFlange: {
                const Comb q = designComb(type, cutoff, res, var, sr);
                const double whole = std::floor(q.delay), t = q.delay - whole;
                const Cx tap = std::polar(1.0, -2.0 * kPi * f / sr * (whole - 1));
                const Cx read = tap * (-t * (t - 1) * (t - 2) / 6 + z * ((t + 1) * (t - 1) * (t - 2) / 2 + z * (-(t + 1) * t * (t - 2) / 2 + z * ((t + 1) * t * (t - 1) / 6))));
                const Cx lp = lowpass(q.lp), loop = read * lp * (one - lowpass(q.hp));
                h = (double) q.in * (one + (double) q.ff * loop) / (one - (double) q.fb * loop); break; }
            case FtPhaser8: {
                const Phaser q = designPhaser(cutoff, res, var, sr);
                Cx chain = one;
                for (float G : q.G) { const Cx s(0, wt * (1 - G) / G), a = (one - s) / (one + s); chain *= a * a; }
                const Cx lp = lowpass(q.lp);
                h = 0.5 * q.in * (one + chain) / (one - (double) q.fb * z * chain * lp * (one - lowpass(q.hp))); break; }
            case FtVowel: case FtTalkbox: {
                const Bank b = designBank(type, cutoff, res, var, sr);
                h = 0;
                for (int j = 0; j < b.count; ++j) {
                    const Cx s(0, wt / b.g[j]), bp = (double) b.k[j] * s / (s * s + (double) b.k[j] * s + 1.0);
                    h += (double) b.amp[j] * (b.count == 4 ? bp : bp * bp);
                }
                break; }
            case FtDownsample: {                                             // baseband part of the held signal, images not shown
                const Crush q = designCrush(cutoff, res, var, sr);
                const double x = kPi * f / (q.inc * sr);
                h = (std::sin(x) / x) * std::polar(1.0, -x) * (double) q.in / (one + (double) q.fb * std::polar(1.0, -2 * x)); break; }
            case FtRingMod: {                                                // nothing stays at f: show the sideband level with a marker on the carrier
                const Ring q = designRing(cutoff, res, var, sr);
                const double oct = std::log2(f / (q.inc * sr));
                h = 0; extra = 0.5 * q.out * q.out * (1.0 + 7.0 * std::exp(-60.0 * oct * oct)); break; }
            default: {
                Section s[2];
                const int count = designSvf(type, cutoff, res, var, sr, s);
                for (int i = 0; i < count; ++i) {
                    const Cx w(0, wt / s[i].g[ch]), lp = (double) s[i].in / (w * w + (double) s[i].k * w + 1.0);
                    h *= (double) s[i].m0 + ((double) s[i].m1 * w + (double) s[i].m2) * lp;
                } }
        }
        if (hasFat(type)) h *= (one + (double) (kFatMax * var) * lowpass(onePole(kFatHz, sr))) / (1.0 + (double) (kFatTrim * kFatMax * var));
        if (drive > 0) { const Drive d = driveLaw(drive); h *= (double) d.gain; extra *= d.gain * d.gain; }
        power += 0.5 * (std::norm((1 - mix) + mix * h) + mix * mix * extra);
    }
    return (float) (10.0 * std::log10(std::max(power, 1e-12)));
}

} // namespace ichor
