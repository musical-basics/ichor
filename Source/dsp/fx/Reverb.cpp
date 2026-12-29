// Plate / Hall / Room / Shimmer.
//
//   in -> predelay -(+)-> LO CUT, input LP -> 3-stage 16-channel diffuser -(+)-> 16 delay lines --+--> taps -> width, mix
//                    ^                                                       ^--- Hadamard <-- decay/damping
//                    +--------------- octave up (Shimmer) <--------------------------------------+
//
// The diffuser is purely feed-forward (delays, sign flips and Hadamard mixes: 4096 paths per channel), so it has no
// all-pass ringing. EVERY delay in the diffuser and in the tank carries the loss that belongs to its own length, so the
// response is a flat energy flow times one exponential: DECAY is the RT60 by construction, whatever SIZE is.
#include "SpaceUtil.h"

namespace ichor {
namespace {
using namespace space;

constexpr int kLines = 16, kStages = 3;
constexpr float kNepers60 = 6.9077553f;      // ln(1000): amplitude nepers in 60 dB
constexpr double kMaxPre = 0.5;
constexpr float kMaxSpin = 0.0025f;          // seconds of delay modulation at full depth

struct Spec {
    float lineLo, lineHi;        // shortest / longest tank line at scale 1, seconds
    float sizeLo, sizeHi;        // scale at SIZE 0 / 1, exponential in between
    float stage[kStages];        // diffuser stage spans at scale 1, seconds
    float front;                 // > 1 bunches the diffuser delays towards zero: faster onset
    float early, diff, tank;     // output taps: after stage 1 / after the diffuser / tank
    float damp;                  // extra decay rate at the DAMP frequency, relative to 1 / DECAY
    float shimmer;               // power gain of the octave-up loop
};
constexpr Spec kSpecs[4] {
    { 0.020f, 0.094f, 0.65f, 1.65f, { 0.0260f, 0.0150f, 0.0083f }, 1.5f, 0.0f, 0.7f, 1.0f, 0.8f, 0.0f },     // Plate
    { 0.047f, 0.108f, 0.55f, 1.50f, { 0.0540f, 0.0340f, 0.0220f }, 1.0f, 0.12f, 0.75f, 1.0f, 1.2f, 0.0f },     // Hall
    { 0.014f, 0.050f, 0.65f, 1.80f, { 0.0190f, 0.0105f, 0.0057f }, 1.3f, 0.5f, 0.8f, 1.0f, 1.0f, 0.0f },     // Room
    { 0.045f, 0.106f, 0.55f, 1.50f, { 0.0530f, 0.0310f, 0.0190f }, 1.0f, 0.0f, 0.5f, 1.0f, 1.2f, 0.4f },     // Shimmer
};

// Line lengths as positions 0..1 on a log scale between lineLo and lineHi. Found by random search for the flattest
// late spectrum and the lowest autocorrelation over all types and sizes.
constexpr float kLinePos[kLines] { 0.794f, 0.687f, 0.176f, 0.484f, 0.000f, 0.588f, 0.861f, 0.578f,
                                   0.344f, 0.283f, 1.000f, 0.420f, 0.091f, 0.923f, 0.183f, 0.755f };
constexpr float kLineSign[kLines] { 1, -1, -1, 1, -1, 1, 1, 1, 1, 1, -1, -1, 1, -1, 1, -1 };
constexpr float kTapSign[kLines]  { 1, 1, -1, 1, 1, -1, -1, -1, 1, -1, 1, 1, -1, 1, 1, -1 };

using Bank = std::array<std::array<float, kCtl>, kLines>;

// Unscaled 16-point Hadamard transform across the lines, vectorised over time.
inline void hadamard(Bank& x, int n) {
    for (int h = 1; h < kLines; h *= 4)                           // radix 4
        for (int i = 0; i < kLines; i += 4 * h)
            for (int j = i; j < i + h; ++j) {
                float* __restrict a = x[(size_t) j].data();
                float* __restrict b = x[(size_t) (j + h)].data();
                float* __restrict c = x[(size_t) (j + 2 * h)].data();
                float* __restrict d = x[(size_t) (j + 3 * h)].data();
                for (int k = 0; k < n; ++k) {
                    const float s0 = a[k] + b[k], s1 = a[k] - b[k], s2 = c[k] + d[k], s3 = c[k] - d[k];
                    a[k] = s0 + s2; b[k] = s1 + s3; c[k] = s0 - s2; d[k] = s1 - s3;
                }
            }
}

// Per-line SPIN rate factors: no common period.
constexpr float kLfoSpread[kLines] { 0.927f, 1.187f, 0.841f, 1.054f, 1.219f, 0.789f, 0.993f, 1.131f,
                                     0.868f, 1.093f, 0.953f, 1.203f, 0.812f, 1.022f, 0.899f, 1.160f };

// Sine of a phase 0..1; ample for an LFO.
inline float lfoSin(float ph) {
    const float x = 2.f * ph - 1.f, y = -4.f * x * (1.f - std::abs(x));
    return y * (0.775f + 0.225f * std::abs(y));
}

class Reverb final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        sr = sampleRate;
        const auto fs = (float) sr;
        float maxLine = 0, maxStage[kStages] {};
        for (const auto& s : kSpecs) {
            maxLine = std::max(maxLine, s.lineHi * s.sizeHi);
            for (int k = 0; k < kStages; ++k) maxStage[k] = std::max(maxStage[k], s.stage[k] * s.sizeHi);
        }
        pre.allocate(2, (int) (kMaxPre * sr) + 2);
        tank.allocate(kLines, (int) ((maxLine + kMaxSpin) * fs) + 8);
        for (int k = 0; k < kStages; ++k) stage[k].allocate(kLines, (int) (maxStage[k] * fs) + 2);
        for (int c = 0; c < 2; ++c) grain[c] = 2 * (int) (0.5f * (c ? 0.103f : 0.087f) * fs);
        for (int q = 0; q < 2; ++q) {                             // 4th-order Butterworth low-pass
            const float g = warp(std::min(7000.f, 0.18f * fs), sr), k = q ? 0.76537f : 1.84776f, d = 1.f / (1.f + g * (k + g));
            octB[q] = g * g * d; octA1[q] = 2.f * (g * g - 1.f) * d; octA2[q] = (1.f - g * k + g * g) * d;
        }
        grainJitter = (uint32_t) (0.03f * fs);
        octave.allocate(2, grain[1] + (int) grainJitter + 2 * kCtl);
        fast.set(sr, 0.006);
        slow.set(sr, 0.02);
        lazy.set(sr, 0.1);
        reset();
    }

    void reset() override {
        pre.clear();
        clearTank();
        for (size_t k = 0; k < kLines; ++k) lfo[k] = std::fmod((float) k * 0.4375f, 1.f);
        for (int c = 0; c < 2; ++c) grainPos[c] = grainOff[c][0] = grainOff[c][1] = 0;
        rng = {};
        quiet = quietLimit();
        fresh = true;
    }

    double memory(const float* p, const Transport&) const override { return 0.5 + (double) clampSafe(p[P::RevPredelay], 0, (float) kMaxPre); }

    void process(float* L, float* R, int n, const float* p, const Transport&) override {
        const int wantType = asInt(clampSafe(p[P::RevType], 0, 3));
        const float mix = clampSafe(p[P::RevMix], 0, 1);

        std::array<std::array<float, kCtl>, 2> in, x;
        uint32_t any = 0;
        for (int i = 0; i < n; ++i) {
            const auto k = (size_t) i;
            in[0][k] = safeIn(L[i]);
            in[1][k] = safeIn(R[i]);
            any |= bits(in[0][k]) | bits(in[1][k]);
        }
        if (any == 0 && quiet >= quietLimit()) {               // nothing left anywhere: idle
            if (! fresh) reset();
            for (int i = 0; i < n; ++i) { L[i] = finiteOrZero(L[i]) * dryGain(mix); R[i] = finiteOrZero(R[i]) * dryGain(mix); }
            return;
        }

        // ---- type changes: fade the wet out, start the new space empty, fade its input in ----
        if (fresh) { type = wantType; inPos = outPos = 1; leaving = false; }
        if (wantType != type) leaving = true;
        const float dutyStep = (float) (n / (0.02 * sr));
        if (leaving && outPos <= 0) {
            type = wantType;
            clearTank();
            snapSpace = true;
            leaving = false;
            inPos = 0; outPos = 1;
        }
        const float inG0 = inPos, outG0 = FadeTap::shape(outPos);
        if (leaving) outPos = std::max(0.f, outPos - dutyStep);
        else inPos = std::min(1.f, inPos + dutyStep);
        const float inDg = (inPos - inG0) / (float) n, outDg = (FadeTap::shape(outPos) - outG0) / (float) n;
        const Spec& s = kSpecs[type];

        // ---- smoothed controls ----
        const bool snap = fresh || snapSpace;
        const float decay = clampSafe(p[P::RevDecay], 0.1f, 30.f);
        go(logT, std::log(decay), n, slow, fresh);
        go(logDamp, std::log(clampSafe(p[P::RevDamp], 500, 20000)), n, slow, fresh);
        go(size, clampSafe(p[P::RevSize], 0, 1), n, lazy, fresh);
        const float rate = clampSafe(p[P::RevModRate], 0.05f, 5.f), depth = clampSafe(p[P::RevModDepth], 0, 1);
        // Fast rates get proportionally less excursion, so SPIN never turns into vibrato.
        go(spin, depth * std::sqrt(depth) * std::min(kMaxSpin, 0.002f / rate) * (float) sr, n, lazy, fresh);

        const float t60 = std::exp(logT.v), damp = std::exp(logDamp.v);
        // Very short decays belong to small spaces; this also keeps the first pass audible.
        const float shrink = std::min(1.f, std::pow(t60 / 0.8f, 0.6f));
        const float scale = s.sizeLo * std::pow(s.sizeHi / s.sizeLo, size.v) * shrink;

        // ---- tank delays and losses ----
        moveLines(s, scale, rate, n, snap);
        // The octave loop feeds energy back, and its grains hold it for a while: shorten the tank so the total decays in t60.
        const float grainLoss = std::exp(-kNepers60 / t60 * 0.065f);
        const float tankT = t60 * (1.f - 0.45f * s.shimmer * std::min(1.f, 3.f * grainLoss));
        lineLosses(s, tankT, damp, snap, n);

        const float meanLine = meanBase / (float) sr;
        const float rate2 = 2 * kNepers60 / tankT;                // power decay rate
        const float flow = 1.f / (std::exp(rate2 * meanLine) - 1.f);   // steady-state power gain of the tank
        // Level the output for a one-second burst: a compromise between held chords and short hits.
        const float burst = flow * (1.f - std::exp(-rate2));
        float through = 1, early = 1;                             // power that survives the diffuser
        for (int k = 0; k < kStages; ++k) {
            const float x0 = rate2 * s.stage[k] * scale * 2.f / (1.f + s.front);
            through *= (1.f - std::exp(-x0)) / x0;
            if (k == 0) early = through;
        }
        const float level = 1.3f / std::sqrt(s.early * s.early * early + through * (s.diff * s.diff + s.tank * s.tank * burst));

        go(sm[Dry], dryGain(mix), n, fast, fresh);
        go(sm[Wet], wetGain(mix), n, fast, fresh);
        go(sm[Level], level, n, slow, snap);
        go(sm[Width], clampSafe(p[P::RevWidth], 0, 1), n, fast, fresh);
        go(sm[LowCut], warp(clampSafe(p[P::RevLowCut], 20, 2000), sr), n, slow, fresh);
        go(sm[InLp], onePole(warp(std::min(2.5f * damp, 0.45f * (float) sr), sr)), n, slow, fresh);
        go(sm[Shim], s.shimmer > 0 ? std::min(1.f, grainLoss * std::sqrt(s.shimmer / (0.75f * flow))) : 0.f, n, slow, snap);

        // ---- tank outputs ----
        Bank y;
        for (int l = 0; l < kLines; ++l) {
            const auto k = (size_t) l;
            tank.readFrac(l, d0[k], (float) ((d1[k] - d0[k]) / n), n, y[k].data());
        }
        applyLosses(y, n);
        std::array<std::array<float, kCtl>, 2> tapT {}, tapE {}, tapD {};
        sumTaps(y, n, 0.70711f, tapT);

        // ---- input ----
        predelay(in, x, clampSafe(p[P::RevPredelay], 0, 0.5f), n);
        if (s.shimmer > 0) shimmer(tapT, x, n);
        inputFilters(x, n, inG0, inDg);

        // ---- diffuser ----
        Bank u;
        diffuse(s, scale, tankT, x, u, tapE, n, snap);
        sumTaps(u, n, 0.70711f, tapD);

        // ---- recirculate ----
        hadamard(y, n);
        uint32_t live = 0;
        for (int l = 0; l < kLines; ++l) {
            float* __restrict a = y[(size_t) l].data();
            const float* __restrict b = u[(size_t) l].data();
            for (int i = 0; i < n; ++i) { a[i] = flush(b[i] + 0.25f * a[i]); live |= bits(a[i]); }
            tank.write(l, a, n);
        }
        tank.advance(n);
        quiet = live == 0 && any == 0 ? std::min(quiet + n, quietLimit()) : 0;

        // ---- output ----
        for (int i = 0; i < n; ++i) {
            const auto k = (size_t) i;
            const float g = sm[Level].at(i) * (outG0 + outDg * (float) (i + 1));
            const float l = g * (s.early * tapE[0][k] + s.diff * tapD[0][k] + s.tank * tapT[0][k]);
            const float r = g * (s.early * tapE[1][k] + s.diff * tapD[1][k] + s.tank * tapT[1][k]);
            const float mid = 0.5f * (l + r), sd = 0.5f * (l - r) * sm[Width].at(i);
            const float d = sm[Dry].at(i), w = sm[Wet].at(i);
            L[i] = finiteOrZero(L[i]) * d + (mid + sd) * w;
            R[i] = finiteOrZero(R[i]) * d + (mid - sd) * w;
        }
        fresh = snapSpace = false;
    }

private:
    enum { Dry, Wet, Level, Width, LowCut, InLp, Shim, kNumSmooth };

    static void go(Smooth& s, float target, int n, const Glide& g, bool snap) { if (snap) s.snap(target); else s.step(target, n, g); }

    int quietLimit() const { return std::max(pre.length(), tank.length()) + 3 * stage[0].length() + octave.length(); }

    void clearTank() {
        tank.clear();
        octave.clear();
        for (auto& b : stage) b.clear();
        lossState.fill(0);
        for (auto& f : hpA) f = 0;
        for (auto& f : hpB) f = 0;
        for (auto& f : lpA) f = 0;
        for (auto& v : octLp) for (auto& f : v) f = 0;
        setPos = 1;
    }

    // Lines slide to a new SIZE at no more than 10% speed change (a short, gentle pitch bend in the tail).
    void moveLines(const Spec& s, float scale, float rate, int n, bool snap) {
        const float fs = (float) sr;
        if (snap) {
            const float ratio = std::log(s.lineHi / s.lineLo);
            for (size_t k = 0; k < kLines; ++k) base[k] = scale * (len[k] = s.lineLo * std::exp(ratio * kLinePos[k]) * fs);
        }
        const float lim = 0.1f * (float) n, turn = snap ? 0.f : rate * (float) n / fs, amp = spin.v;
        std::array<float, kLines> wob;
        for (size_t k = 0; k < kLines; ++k) {
            base[k] += std::min(lim, std::max(-lim, len[k] * scale - base[k]));
            float ph = lfo[k] + turn * kLfoSpread[k];
            ph -= (float) (int) ph;
            lfo[k] = ph;
            wob[k] = amp * lfoSin(ph);
        }
        float sum = 0;
        for (size_t k = 0; k < kLines; ++k) {
            sum += base[k];
            const double d = std::max((double) base[k] + (double) wob[k], (double) (kCtl + 5));
            d0[k] = snap ? d : d1[k];
            d1[k] = d;
        }
        meanBase = sum / kLines;
    }

    // y = a x + b y1 per line. DC gain is the plain DECAY loss; the pole is solved so that the loss at DAMP is the wanted
    // number of dB PER SECOND, which makes the high-frequency RT60 independent of the line lengths and of SIZE.
    void lineLosses(const Spec& s, float t60, float damp, bool snap, int n) {
        const std::array<float, 3> key { t60, damp, meanBase };
        lossRamp = false;
        if (! snap && key == lossKey) return;
        lossKey = key;
        const float fs = (float) sr, alpha = kNepers60 / t60;
        const float fd = std::min(damp, 0.45f * fs);
        const float extra = kNepers60 * (s.damp / t60 + 1.f / 9.f);
        const float cd = std::cos(kTwoPi * fd / fs), cm = std::cos(kTwoPi * 800.f / fs);
        auto pole = [&](float sec) {
            const float r = decayExp(-2.f * extra * sec), q = (1.f - r * cd) / std::max(1.f - r, 1e-5f);
            return 1.f / (q + std::sqrt(std::max(q * q - 1.f, 0.f)));
        };
        // Give back what the damping filter takes at 800 Hz (up to 20%), so DECAY stays true mid-band.
        const float sec = meanBase / fs, pm = pole(sec);
        const float mid = -0.5f * std::log((1 - pm) * (1 - pm) / (1 - 2 * pm * cm + pm * pm)) / sec;
        const float core = std::max(alpha - mid, 0.8f * alpha);
        for (int l = 0; l < kLines; ++l) {
            const auto k = (size_t) l;
            const float t = base[k] / fs, pl = pole(t);
            const float a = kLineSign[k] * decayExp(-core * t) * (1.f - pl);
            if (snap) { lossA[k] = a; lossB[k] = pl; }
            dA[k] = (a - lossA[k]) / (float) n;
            dB[k] = (pl - lossB[k]) / (float) n;
        }
        lossRamp = true;
    }

    void applyLosses(Bank& y, int n) { if (lossRamp) applyLosses<true>(y, n); else applyLosses<false>(y, n); }

    template <bool Ramp> void applyLosses(Bank& y, int n) {
        constexpr int kG = 8;                                    // lines per pass: hides the recursion latency
        for (int l = 0; l < kLines; l += kG) {
            float a[kG], b[kG], da[kG], db[kG], z[kG];
            for (int k = 0; k < kG; ++k) {
                const auto i = (size_t) (l + k);
                a[k] = lossA[i]; b[k] = lossB[i]; da[k] = dA[i]; db[k] = dB[i]; z[k] = lossState[i];
            }
            float* __restrict x = y[(size_t) l].data();
            for (int i = 0; i < n; ++i)
                for (int k = 0; k < kG; ++k) {
                    if constexpr (Ramp) { a[k] += da[k]; b[k] += db[k]; }
                    z[k] = x[k * kCtl + i] * a[k] + z[k] * b[k];
                    x[k * kCtl + i] = z[k];
                }
            for (int k = 0; k < kG; ++k) {
                const auto i = (size_t) (l + k);
                lossA[i] = a[k]; lossB[i] = b[k]; lossState[i] = flush(z[k]);
            }
        }
    }

    // Left and right use the same lines with orthogonal sign patterns: dense and uncorrelated.
    static void sumTaps(const Bank& y, int n, float g, std::array<std::array<float, kCtl>, 2>& out) {
        std::array<float, kCtl> a {}, b {};
        for (size_t l = 0; l < kLines; ++l) {
            float* __restrict o = l & 1 ? b.data() : a.data();
            const float* __restrict v = y[l].data();
            const float sg = kTapSign[l];
            for (int i = 0; i < n; ++i) o[i] += sg * v[i];
        }
        for (size_t i = 0; i < (size_t) n; ++i) { out[0][i] = g * (a[i] + b[i]); out[1][i] = g * (a[i] - b[i]); }
    }

    void predelay(const std::array<std::array<float, kCtl>, 2>& in, std::array<std::array<float, kCtl>, 2>& x, float sec, int n) {
        const int d = (int) std::lround(sec * sr);
        if (fresh) preTap.snap(d);
        else if (preTap.pos >= 1 && d != preTap.cur) { preTap.next = d; preTap.pos = 0; }
        for (int c = 0; c < 2; ++c) {
            pre.write(c, in[(size_t) c].data(), n);
            pre.read(c, preTap.cur, n, x[(size_t) c].data());
        }
        if (preTap.pos < 1) {
            const float f0 = FadeTap::shape(preTap.pos);
            preTap.pos = std::min(1.f, preTap.pos + (float) (n / (0.03 * sr)));
            const float df = (FadeTap::shape(preTap.pos) - f0) / (float) n;
            float b[kCtl];
            for (int c = 0; c < 2; ++c) {
                float* o = x[(size_t) c].data();
                pre.read(c, preTap.next, n, b);
                for (int i = 0; i < n; ++i) o[i] += (b[i] - o[i]) * (f0 + df * (float) (i + 1));
            }
            if (preTap.pos >= 1) preTap.cur = preTap.next;
        }
        pre.advance(n);
    }

    // 12 dB/oct high-pass (LO CUT, also keeps DC out of the tank) and a gentle low-pass that follows DAMP.
    void inputFilters(std::array<std::array<float, kCtl>, 2>& x, int n, float g0, float dg) {
        // Trapezoidal SVF, solved for the band-pass with ramped coefficients: a short recursion.
        constexpr float k = 1.41421f;
        const Smooth &lo = sm[LowCut], &hi = sm[InLp];
        const float da = 1.f / (1.f + lo.a * (k + lo.a)), db = 1.f / (1.f + lo.v * (k + lo.v)), rn = 1.f / (float) n;
        const float p0 = lo.a * da, q0 = p0 * lo.a, dp = (lo.v * db - p0) * rn, dq = (lo.v * db * lo.v - q0) * rn;
        float s1[2] { hpA[0], hpA[1] }, s2[2] { hpB[0], hpB[1] }, s3[2] { lpA[0], lpA[1] };
        for (int i = 0; i < n; ++i) {
            const float t = (float) (i + 1), g = lo.a + lo.inc * t, h = hi.a + hi.inc * t, in = g0 + dg * t;
            const float mx = p0 + dp * t, m1 = 1.f - k * mx - (q0 + dq * t);
            for (size_t c = 0; c < 2; ++c) {
                const float v = x[c][(size_t) i], bp = mx * (v - s2[c]) + m1 * s1[c], gb = g * bp;
                const float hp = v - k * bp - (gb + s2[c]);
                s1[c] = 2.f * bp - s1[c];
                s2[c] += 2.f * gb;
                const float w = (hp - s3[c]) * h, o = w + s3[c];
                s3[c] = o + w;
                x[c][(size_t) i] = o * in;
            }
        }
        for (int c = 0; c < 2; ++c) { hpA[c] = flush(s1[c]); hpB[c] = flush(s2[c]); lpA[c] = flush(s3[c]); }
    }

    struct DelaySet {
        std::array<std::array<int, kLines>, kStages> d;
        std::array<std::array<float, kLines>, kStages> g;        // signed loss of each delay, for `loss`
        float scale = 0, loss = -1;
        void lose(float l) {
            if (l == loss) return;
            loss = l;
            for (size_t st = 0; st < kStages; ++st)
                for (size_t k = 0; k < kLines; ++k) g[st][k] = ((k * 5 + st * 3) & 4 ? -0.25f : 0.25f) * decayExp(-l * (float) d[st][k]);
        }
    };

    static void makeSet(DelaySet& q, const Spec& s, float scale, double sampleRate) {
        Rng layout;
        layout.seed(kDiffuserSeed);
        for (int k = 0; k < 200; ++k) layout.next();
        for (int st = 0; st < kStages; ++st) {
            int order[kLines];
            for (int l = 0; l < kLines; ++l) order[l] = l;
            for (int l = kLines - 1; l > 0; --l) std::swap(order[l], order[(int) (layout.next() % (uint32_t) (l + 1))]);
            for (int l = 0; l < kLines; ++l) {
                const float u = ((float) order[l] + layout.uni()) / kLines;
                q.d[(size_t) st][(size_t) l] = (int) std::lround(s.stage[st] * scale * std::pow(u, s.front) * (float) sampleRate);
            }
        }
        q.scale = scale;
        q.loss = -1;
    }

    void diffuse(const Spec& s, float scale, float t60, const std::array<std::array<float, kCtl>, 2>& x, Bank& u,
                 std::array<std::array<float, kCtl>, 2>& tapE, int n, bool snap) {
        if (snap) { makeSet(set[0], s, scale, sr); setPos = 1; }
        else if (setPos >= 1 && std::abs(scale - set[0].scale) > 0.05f * set[0].scale) { makeSet(set[1], s, scale, sr); setPos = 0; }
        const float loss = kNepers60 / (t60 * (float) sr);
        if (snap) set[0].lose(loss);
        if (setPos == 0) set[1].lose(loss);
        const DelaySet was[2] { set[0], set[1] };
        set[0].lose(loss);
        if (setPos < 1) set[1].lose(loss);

        // Equal-power crossfade between two delay sets while SIZE moves (feed-forward, so it cannot build up).
        float f0 = 0, f1 = 0, e0 = 1, e1 = 1;
        const bool fading = setPos < 1;
        if (fading) {
            f0 = std::sin(0.5f * kPi * setPos); e0 = std::cos(0.5f * kPi * setPos);
            setPos = std::min(1.f, setPos + (float) (n / (0.06 * sr)));
            f1 = std::sin(0.5f * kPi * setPos); e1 = setPos >= 1 ? 0.f : std::cos(0.5f * kPi * setPos);
        }

        for (size_t l = 0; l < kLines; ++l) {
            const float g = (l & 2 ? -0.35355f : 0.35355f);      // 1 / sqrt(8): unit power per input channel
            const auto& src = x[l & 1];
            for (size_t i = 0; i < (size_t) n; ++i) u[l][i] = g * src[i];
        }
        const float in = 1.f / (float) n;
        for (int st = 0; st < kStages; ++st) {
            const auto q = (size_t) st;
            for (int l = 0; l < kLines; ++l) {
                const auto k = (size_t) l;
                stage[st].write(l, u[k].data(), n);
                const float a = e0 * was[0].g[q][k], b = e1 * set[0].g[q][k];
                stage[st].readGain(l, set[0].d[q][k], n, a, (b - a) * in, u[k].data());
                if (fading) {
                    const float c = f0 * was[1].g[q][k], e = f1 * set[1].g[q][k];
                    stage[st].readAdd(l, set[1].d[q][k], n, c, (e - c) * in, u[k].data());
                }
            }
            stage[st].advance(n);
            hadamard(u, n);
            if (st == 0 && s.early > 0)
                for (size_t i = 0; i < (size_t) n; ++i) { tapE[0][i] = 2.f * (u[3][i] + u[12][i]); tapE[1][i] = 2.f * (u[6][i] - u[9][i]); }
        }
        if (fading && setPos >= 1) set[0] = set[1];
    }

    // Two crossfaded heads per side reading at double speed. The delay shrinks by exactly one sample per sample, so there
    // is no interpolation; a 24 dB/oct low-pass in front keeps the octave alias-free. The result re-enters ahead of the
    // diffuser, which smears the grains, and its loop power gain is held below 1 for any DECAY and SIZE.
    void shimmer(const std::array<std::array<float, kCtl>, 2>& tap, std::array<std::array<float, kCtl>, 2>& x, int n) {
        float b2[2][kCtl], z4[2][4];
        for (int c = 0; c < 2; ++c) for (int q = 0; q < 4; ++q) z4[c][q] = octLp[c][q];
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c) {
                float v = tap[(size_t) c][(size_t) i];
                for (int q = 0; q < 2; ++q) {
                    float &sa = z4[c][2 * q], &sb = z4[c][2 * q + 1];
                    const float in = octB[q] * v, y = in + sa;
                    sa = 2.f * in - octA1[q] * y + sb;
                    sb = in - octA2[q] * y;
                    v = y;
                }
                b2[c][i] = flush(v);
            }
        for (int c = 0; c < 2; ++c) {
            const int len2 = grain[c], half = len2 / 2;
            const float* b = b2[c];
            for (int q = 0; q < 4; ++q) octLp[c][q] = flush(z4[c][q]);
            octave.write(c, b, n);
            float* o = x[(size_t) (1 - c)].data();               // the octave crosses sides
            int ph = grainPos[c];
            // ph runs over half a grain; the heads swap roles when it wraps. Window: sin^2, linear inside a call.
            for (int i = 0; i < n;) {
                const int m = std::min(n - i, half - ph);
                float h1[kCtl], h2[kCtl];
                octave.readDouble(c, len2 - ph - i + grainOff[c][0], m, h1);
                octave.readDouble(c, half - ph - i + grainOff[c][1], m, h2);
                const float w0 = std::sin(kPi * (float) ph / (float) len2), w1 = std::sin(kPi * (float) (ph + m) / (float) len2);
                const float a0 = w0 * w0, da = (w1 * w1 - a0) / (float) m;
                for (int k = 0; k < m; ++k) {
                    const float v = sm[Shim].at(i + k) * (h2[k] + (h1[k] - h2[k]) * (a0 + da * (float) k));
                    o[i + k] += v / (1.f + 0.25f * std::abs(v));  // ceiling 4
                }
                i += m;
                ph += m;
                if (ph >= half) {                                // new grain, from a random offset: no comb at the grain rate
                    ph = 0;
                    grainOff[c][1] = grainOff[c][0];
                    grainOff[c][0] = (int) (rng.next() % grainJitter);
                }
            }
            grainPos[c] = ph;
        }
        octave.advance(n);
    }

    static constexpr uint32_t kDiffuserSeed = 0x51ED27u;

    double sr = 48000;
    RingBank pre, tank, octave;
    RingBank stage[kStages];
    Glide fast, slow, lazy;
    Smooth logT, logDamp, size, spin, sm[kNumSmooth];
    FadeTap preTap;
    std::array<DelaySet, 2> set;
    float setPos = 1;
    std::array<float, kLines> len {}, base {}, lfo {}, lossA {}, lossB {}, dA {}, dB {}, lossState {};
    std::array<double, kLines> d0 {}, d1 {};
    float meanBase = 1;
    std::array<float, 3> lossKey {};
    bool lossRamp = false;
    float hpA[2] {}, hpB[2] {}, lpA[2] {}, octLp[2][4] {}, octB[2] {}, octA1[2] {}, octA2[2] {};
    int grain[2] { 2, 2 }, grainPos[2] {}, grainOff[2][2] {};
    uint32_t grainJitter = 1;
    Rng rng;
    int type = 0, quiet = 0;
    float inPos = 1, outPos = 1;             // type-change fades of the tank input and of the wet output
    bool leaving = false;
    bool fresh = true, snapSpace = false;
};

} // namespace

std::unique_ptr<FxUnit> makeReverb() { return std::make_unique<Reverb>(); }

} // namespace ichor
