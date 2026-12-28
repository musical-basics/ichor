// Stereo-linked feed-forward compressor, and a three-band upward + downward mode.
#include "DriveUtil.h"

namespace ichor {
namespace {
using namespace drv;

constexpr float kKnee = 6.f;
constexpr double kSplitLow = 110, kSplitHigh = 2400;

// Soft-knee hinge: 0 below, x above, quadratic across the knee.
inline float hinge(float x, float knee) {
    const float h = 0.5f * knee, t = std::max(0.f, std::min(x + h, knee));
    return x >= h ? x : t * t / (2.f * knee);
}

// Four TPT Butterworth filters with a shared cutoff, one per lane.
constexpr float kButter = 1.41421356f;
struct Butter4 {
    V4 s1 {}, s2 {};
    void reset() { s1 = s2 = V4 {}; }
    struct Coef { V4 a1, a2, a3; };
    void tick(const Coef& c, V4 x, V4& band, V4& low) {
        const V4 v3 = x - s2;
        band = c.a1 * s1 + c.a2 * v3;
        low = s2 + c.a2 * s1 + c.a3 * v3;
        s1 = 2.f * band - s1; s2 = 2.f * low - s2;
    }
};
Butter4::Coef butter(double hz, double sr) {
    const float g = svfG(hz, sr), a1 = 1.f / (1.f + g * (g + kButter));
    return { splat(a1), splat(g * a1), splat(g * g * a1) };
}

// 24 dB/oct Linkwitz-Riley tree. The low band passes the allpass the upper split applies to the rest, so the three bands add
// up to an allpass: flat magnitude whenever the band gains are equal.
struct Splitter {
    Butter4 st[4];
    Butter4::Coef cl {}, ch {};
    void prepare(double sr) { cl = butter(kSplitLow, sr); ch = butter(kSplitHigh, sr); }
    void reset() { for (auto& f : st) f.reset(); }
    void run(const float* L, const float* R, float (*out)[2][kCtl], int n) {
        Butter4 f[4] { st[0], st[1], st[2], st[3] };
        for (int i = 0; i < n; ++i) {
            V4 b, w;
            const V4 in { L[i], R[i], L[i], R[i] };
            f[0].tick(cl, in, b, w);
            const V4 h0 = in - kButter * b - w, x1 { w[0], w[1], h0[2], h0[3] };
            f[1].tick(cl, x1, b, w);
            const V4 h1 = x1 - kButter * b - w, x2 { w[0], w[1], h1[2], h1[3] };
            f[2].tick(ch, x2, b, w);
            const V4 h2 = x2 - kButter * b - w, x3 { w[2], w[3], h2[2], h2[3] }, all = h2 + w - kButter * b;
            f[3].tick(ch, x3, b, w);
            const V4 h3 = x3 - kButter * b - w;
            out[0][0][i] = all[0]; out[0][1][i] = all[1];
            out[1][0][i] = w[0];   out[1][1][i] = w[1];
            out[2][0][i] = h3[2];  out[2][1][i] = h3[3];
        }
        for (int k = 0; k < 4; ++k) { flush(f[k].s1); flush(f[k].s2); st[k] = f[k]; }
    }
};

class Compressor final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        sr = sampleRate; clock.prepare(sr, 0.004); multi.prepare(sr, 0.010); split.prepare(sr);
        const float hold[3] { 0.070f, 0.018f, 0.006f };
        for (int l = 0; l < 3; ++l) fall[l] = coef(hold[l]);
        lastAtk = lastRel = -1;
        reset();
    }
    void reset() override { mix.reset(); multi.reset(); clearParams(); clearSingle(); clearMulti(); }

    void process(float* L, float* R, int n, const float* p, const Transport&) override {
        if (n <= 0) return;
        sanitize(L, n); sanitize(R, n);
        const float decay = clock(n);
        const Ramp mx = mix.next(std::clamp(p[P::CompMix], 0.f, 1.f), decay, n);
        const bool sounding = mx.a > 0.f || mix.v > 0.f;
        // Multiband carries crossover phase even when idle, so its fade also covers MIX reaching 0.
        const Ramp mu = multi.next(asBool(p[P::CompMulti]) && sounding, n);
        const bool useMulti = mu.a > 0.f || multi.v > 0.f, useSingle = mu.a < 1.f || multi.v < 1.f;
        if (! sounding && ! useMulti) { clearParams(); clearSingle(); clearMulti(); return; }

        const float atk = std::clamp(p[P::CompAttack], 0.0001f, 0.5f), rel = std::clamp(p[P::CompRelease], 0.005f, 2.f);
        if (atk != lastAtk || rel != lastRel) times(atk, rel);
        const Ramp th = thresh.next(std::clamp(p[P::CompThresh], -60.f, 0.f), decay, n, 1e-3f);
        const Ramp sl = slope.next(1.f - 1.f / std::max(1.f, p[P::CompRatio]), decay, n);
        const Ramp ga = gain.next(std::clamp(p[P::CompGain], -12.f, 30.f), decay, n, 1e-3f);

        float sL[kCtl], sR[kCtl];
        if (useMulti) runMulti(L, R, sL, sR, n, p, decay, th, sl, ga, mx); else clearMulti();
        if (useSingle) runSingle(L, R, n, th, sl, ga, mx); else clearSingle();
        if (useMulti) for (int i = 0; i < n; ++i) { const float g = mu.at(i); L[i] += g * (sL[i] - L[i]); R[i] += g * (sR[i] - R[i]); }
        if (useMulti && ! useSingle) { std::copy_n(sL, n, L); std::copy_n(sR, n, R); }
    }

private:
    double sr = 44100;
    SmoothClock clock;
    Smooth mix, thresh, slope, gain, band[3];
    Fade multi;
    Splitter split;
    float lastAtk = -1, lastRel = -1;
    float aAtk = 0, aRel = 0, held = 0, reduce = 0;             // single band, gain reduction in dB
    float mAtk[3] {}, mRel[3] {}, fall[3] {}, level[3] {}, gDb[3] {};    // multiband: low, mid, high

    float coef(float seconds) const { return (float) (1.0 - std::exp(-1.0 / ((double) seconds * sr))); }
    void times(float atk, float rel) {
        lastAtk = atk; lastRel = rel;
        aAtk = coef(atk); aRel = coef(rel);
        const float ka[3] { 2.2f, 1.2f, 0.7f }, kr[3] { 1.8f, 1.2f, 0.8f };
        for (int l = 0; l < 3; ++l) { mAtk[l] = coef(std::max(0.0003f, atk * ka[l])); mRel[l] = coef(rel * kr[l]); }
    }
    void clearParams() { thresh.reset(); slope.reset(); gain.reset(); for (auto& b : band) b.reset(); }
    void clearSingle() { held = reduce = 0; }
    void clearMulti() { split.reset(); for (int l = 0; l < 3; ++l) level[l] = gDb[l] = 0; }

    void runSingle(float* L, float* R, int n, const Ramp& th, const Ramp& sl, const Ramp& ga, const Ramp& mx) {
        float g[kCtl];
        for (int i = 0; i < n; ++i) {
            const float db = kDbPerLog2 * fastLog2(std::max(std::abs(L[i]), std::abs(R[i])) + 1e-7f);
            g[i] = sl.at(i) * hinge(db - th.at(i), kKnee);
        }
        // Decoupled smoothing: a peak hold that falls with REL, followed by the ATK lowpass.
        float h = held, r = reduce;
        for (int i = 0; i < n; ++i) {
            h = std::max(g[i], h + aRel * (g[i] - h));
            r += aAtk * (h - r);
            g[i] = r;
        }
        held = h < 1e-6f ? 0.f : h; reduce = r < 1e-6f ? 0.f : r;
        for (int i = 0; i < n; ++i) {
            const float a = 1.f + mx.at(i) * (fastExp2((ga.at(i) - g[i]) * (1.f / kDbPerLog2)) - 1.f);
            L[i] *= a; R[i] *= a;
        }
    }

    void runMulti(const float* L, const float* R, float* oL, float* oR, int n, const float* p, float decay,
                  const Ramp& th, const Ramp& sl, const Ramp& ga, const Ramp& mx) {
        // How far each band's window sits below THRESH, and the peak level a chord typically has in that band.
        constexpr float offs[3] { -8, -10, -14 }, nominal[3] { -7, -5, -11 };
        constexpr float gap = 10.f, maxLift = 30.f, toLog = 1.f / kDbPerLog2;
        constexpr int ids[3] { P::CompLow, P::CompMid, P::CompHigh };
        float x[3][2][kCtl], g[3][kCtl], lv[3][kCtl];
        split.run(L, R, x, n);

        for (int b = 0; b < 3; ++b) for (int i = 0; i < n; ++i) g[b][i] = std::max(std::abs(x[b][0][i]), std::abs(x[b][1][i]));
        for (int i = 0; i < n; ++i) for (int b = 0; b < 3; ++b) lv[b][i] = level[b] = std::max(g[b][i], level[b] + fall[b] * (g[b][i] - level[b]));
        for (int b = 0; b < 3; ++b) {
            const float off = offs[b], nom = nominal[b];
            for (int i = 0; i < n; ++i) {
                const float s = sl.at(i), top = th.at(i) + off, depth = std::min(1.f, th.at(i) * (-1.f / 12.f));
                const float down = 1.f - (1.f - s) * (1.f - s), lift = 0.9f * s * depth;      // RATIO squared above, RATIO below
                const float db = kDbPerLog2 * fastLog2(lv[b][i] + 1e-7f);
                const float cut = down * hinge(db - top, 8.f), up = std::min(maxLift, lift * hinge(top - gap - db, 8.f));
                const float makeup = 0.9f * down * depth * std::max(0.f, nom - top);
                // Fades to no gain change towards silence: tails still die, and a note after a rest does not start boosted.
                const float open = std::max(0.f, std::min(1.f, (db + 84.f) * (1.f / 22.f)));
                lv[b][i] = open * (makeup + up - cut);
            }
        }
        for (int i = 0; i < n; ++i) for (int b = 0; b < 3; ++b)
            lv[b][i] = gDb[b] += (lv[b][i] < gDb[b] ? mAtk[b] : mRel[b]) * (lv[b][i] - gDb[b]);
        for (int b = 0; b < 3; ++b) {
            const Ramp trim = band[b].next(std::clamp(p[ids[b]], -24.f, 24.f), decay, n, 1e-3f);
            for (int i = 0; i < n; ++i) g[b][i] = 1.f + mx.at(i) * (fastExp2((lv[b][i] + trim.at(i) + ga.at(i)) * toLog) - 1.f);
        }
        for (int i = 0; i < n; ++i) {
            oL[i] = x[0][0][i] * g[0][i] + x[1][0][i] * g[1][i] + x[2][0][i] * g[2][i];
            oR[i] = x[0][1][i] * g[0][i] + x[1][1][i] * g[1][i] + x[2][1][i] * g[2][i];
        }
        for (int b = 0; b < 3; ++b) { flush(level[b]); if (std::abs(gDb[b]) < 1e-6f) gDb[b] = 0; }
    }
};

} // namespace

std::unique_ptr<FxUnit> makeCompressor() { return std::make_unique<Compressor>(); }

} // namespace ichor
