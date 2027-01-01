// 14-mode distortion. Everything between the up- and downsampler (filters, shaper, dry path) runs at 4x / 2x / 1x so
// that dry and wet stay phase aligned, and every shaper is evaluated as a segment mean (first-order antiderivative).
// KEEP LOW: the whole signal drives the shaper, but of what the shaper changes only the part above the line is heard. So a low tone stays where it is, in level
// and phase, whatever DRIVE, BIAS and OUT do, and the partials it makes up there still come out of it.
#include "Shaper.h"

namespace ichor {
namespace {
using namespace drv;

class Distortion final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        sr = sampleRate;
        os = sr < 60000 ? 4 : (sr < 120000 ? 2 : 1);
        osr = sr * os;
        table = &makeup();
        for (auto* h : { &upA, &dnA }) h->design(std::min(20000.0 / (2 * sr), 0.24));
        for (auto* h : { &upB, &dnB }) h->design(std::min(22000.0 / (4 * sr), 0.24));
        clock.prepare(sr, 0.004);
        engage.prepare(sr, 0.005); pre.prepare(sr, 0.006); post.prepare(sr, 0.006); keeping.prepare(sr, 0.006);
        fadeStep = (float) (1.0 / (0.008 * sr)); fadeLead = (float) (0.010 / 0.008);
        for (auto& c : core) c.prepare(osr, os);
        reset();
    }
    void reset() override { mix.reset(); engage.reset(); clearWet(); active = false; quiet = modern; }
    void setSound(int version) override { modern = version >= 2; if (fresh) quiet = modern; }
    void startQuiet() override { quiet = true; }
    void setKeep(float hz) override { keepHz = std::clamp(hz, 20.f, 400.f); }

    void process(float* L, float* R, int n, const float* p, const Transport&) override {
        if (n <= 0) return;
        sanitize(L, n); sanitize(R, n);
        const float decay = clock(n);
        const Ramp mx = mix.next(std::clamp(p[P::DistMix], 0.f, 1.f), decay, n);
        const Ramp en = engage.next(mx.a > 0.f || mix.v > 0.f, n);
        if (en.a <= 0.f && engage.v <= 0.f) { if (active) { clearWet(); active = false; } return; }
        active = true;

        const int N = n * os;
        const int want = std::clamp(asInt(p[P::DistMode]), 0, kNumModes - 1);
        const Ramp dr = drive.next(std::clamp(p[P::DistDrive], 0.f, 1.f), decay, n);
        const Ramp bi = bias.next(std::clamp(p[P::DistBias], -1.f, 1.f), decay, n);
        const Ramp ou = out.next(std::clamp(p[P::DistOut], -60.f, 24.f), decay, n, 1e-3f);

        float cL[kMaxLen], cR[kMaxLen];                 // clean, oversampled
        up(L, R, cL, cR, n);

        float fL[kMaxLen], fR[kMaxLen];
        std::copy_n(cL, N, fL); std::copy_n(cR, N, fR);
        const int where = asInt(p[P::DistFilt]);
        const Ramp prR = pre.next(where == 1, n), poR = post.next(where == 2, n);
        const bool preOn = prR.a > 0.f || pre.v > 0.f, postOn = poR.a > 0.f || post.v > 0.f;
        SvfMix from {}, to {};
        bool moving = false;
        if (preOn || postOn) filterCoefs(p, decay, n, from, to, moving);
        else { freq.reset(); morph.reset(); q.reset(); }
        if (preOn) filter(preS, fL, fR, N, from, to, moving, prR.a, pre.v); else preS.reset();

        ShaperCore& a = core[cur];
        ShaperCore& b = core[1 - cur];
        if (! fading && want != a.mode) {
            if (fresh) a.reset(want);
            else { b.reset(want); b.adoptEnvelope(a); fading = true; fadePos = -fadeLead; }
        }
        if (fresh && quiet) a.settleInSilence(dr.a, bi.a);
        fresh = false;

        const float outA = dbToGainFast(ou.a), outB = dbToGainFast(out.v);
        float wL[kMaxLen], wR[kMaxLen];
        runCore(a, fL, fR, wL, wR, N, dr, bi, outA, outB);
        if (fading) {
            float vL[kMaxLen], vR[kMaxLen];
            runCore(b, fL, fR, vL, vR, N, dr, bi, outA, outB);
            const float step = fadeStep / (float) os;
            for (int i = 0; i < N; ++i) {
                const float t = std::clamp(fadePos + step * (float) (i + 1), 0.f, 1.f), w = t * t * (3.f - 2.f * t);
                wL[i] += w * (vL[i] - wL[i]); wR[i] += w * (vR[i] - wR[i]);
            }
            fadePos += step * (float) N;
            if (fadePos >= 1.f) { cur = 1 - cur; fading = false; }
        }
        if (postOn) filter(postS, wL, wR, N, from, to, moving, poR.a, post.v); else postS.reset();

        const Ramp ke = keeping.next(keepHz > 20.f, n);
        if (ke.a > 0.f || keeping.v > 0.f) keepLow(cL, cR, wL, wR, N, decay, n, ke);
        else if (keepUsed) { for (auto& s : keepS) s.reset(); keepAt.reset(); keepUsed = false; }

        // The dry signal gets the same two-point mean the shapers have, so partial MIX does not comb.
        const float md = mx.d / (float) os;
        float pl = dp[0], pr = dp[1];
        dp[0] = cL[N - 1]; dp[1] = cR[N - 1];
        for (int i = 0; i < N; ++i) {
            const float m = mx.a + md * (float) (i + 1);
            const float dl = 0.5f * (cL[i] + pl), drr = 0.5f * (cR[i] + pr);
            pl = cL[i]; pr = cR[i];
            wL[i] = dl + m * (wL[i] - dl); wR[i] = drr + m * (wR[i] - drr);
        }
        down(wL, wR, n);

        if (en.a >= 1.f && engage.v >= 1.f) { std::copy_n(wL, n, L); std::copy_n(wR, n, R); }
        else for (int i = 0; i < n; ++i) { const float g = en.at(i); L[i] += g * (wL[i] - L[i]); R[i] += g * (wR[i] - R[i]); }
    }

private:
    double sr = 44100, osr = 176400;
    int os = 4;
    const Makeup* table = nullptr;
    Halfband<8> upA, dnA;                               // sr <-> 2 sr, 20 kHz passband
    Halfband<4> upB, dnB;                               // 2 sr <-> 4 sr
    SmoothClock clock;
    Smooth mix, drive, bias, freq, morph, q, out;
    Fade engage, pre, post, keeping;
    Svf preS, postS, keepS[4];
    Smooth keepAt;
    float keepHz = 20;
    bool keepUsed = false;
    ShaperCore core[2];
    int cur = 0;                                        // core[cur] plays, the other one fades in on a mode change
    bool fading = false, fresh = true, active = false;
    bool modern = true, quiet = true;                   // quiet: start without the thump. Older sounds (Patch::sound 1) have it when the plugin is loaded, as before
    float fadePos = 0, fadeStep = 0, fadeLead = 1, dp[2] {};

    static float dbToGainFast(float db) { return fastExp2(db * (1.f / kDbPerLog2)); }

    void clearWet() {
        upA.reset(); upB.reset(); dnA.reset(); dnB.reset(); preS.reset(); postS.reset();
        drive.reset(); bias.reset(); freq.reset(); morph.reset(); q.reset(); out.reset(); pre.reset(); post.reset();
        for (auto& c : core) c.reset(c.mode);
        fading = false; fresh = true; dp[0] = dp[1] = 0;
        for (auto& s : keepS) s.reset();
        keepAt.reset(); keeping.reset(); keepUsed = false;
    }
    // wet = clean + what the shaper changed, without its lows. The high-pass is a Butterworth of the 8th order: an octave below the line the change is 48 dB down.
    void keepLow(const float* cL, const float* cR, float* wL, float* wR, int N, float decay, int n, const Ramp& on) {
        constexpr float damping[4] { 1.96157056f, 1.66293922f, 1.11114047f, 0.390180644f };
        const Ramp f = keepAt.next(std::log2(keepHz), decay, n, 1e-4f);
        const float gA = svfG(std::exp2(f.a), osr), gB = f.moving() ? svfG(std::exp2(keepAt.v), osr) : gA;
        float eL[kMaxLen], eR[kMaxLen], hL[kMaxLen], hR[kMaxLen];
        float pl = dp[0], pr = dp[1];
        for (int i = 0; i < N; ++i) { eL[i] = wL[i] - 0.5f * (cL[i] + pl); eR[i] = wR[i] - 0.5f * (cR[i] + pr); pl = cL[i]; pr = cR[i]; }
        std::copy_n(eL, N, hL); std::copy_n(eR, N, hR);
        for (int s = 0; s < 4; ++s) { const float k = damping[s]; svfRun(keepS[s], hL, hR, N, { gA, k, 1, -k, -1 }, { gB, k, 1, -k, -1 }, f.moving()); }
        const float step = on.d / (float) os;
        for (int i = 0; i < N; ++i) { const float g = on.a + step * (float) (i + 1); wL[i] += g * (hL[i] - eL[i]); wR[i] += g * (hR[i] - eR[i]); }
        keepUsed = true;
    }
    void up(const float* L, const float* R, float* oL, float* oR, int n) {
        if (os == 1) { std::copy_n(L, n, oL); std::copy_n(R, n, oR); return; }
        if (os == 2) { upA.up(L, R, oL, oR, n); return; }
        float tL[kCtl * 2], tR[kCtl * 2];
        upA.up(L, R, tL, tR, n);
        upB.up(tL, tR, oL, oR, 2 * n);
    }
    void down(float* L, float* R, int n) {
        if (os == 4) dnB.down(L, R, L, R, 2 * n);
        if (os >= 2) dnA.down(L, R, L, R, n);
    }
    void filterCoefs(const float* p, float decay, int n, SvfMix& from, SvfMix& to, bool& moving) {
        const Ramp f = freq.next(std::log2(std::clamp(p[P::DistFreq], 20.f, 20000.f)), decay, n, 1e-4f);
        const Ramp m = morph.next(std::clamp(p[P::DistMorph], 0.f, 1.f), decay, n);
        const Ramp r = q.next(std::clamp(p[P::DistQ], 0.f, 1.f), decay, n);
        moving = f.moving() || m.moving() || r.moving();
        to = coefs(freq.v, morph.v, q.v);
        from = moving ? coefs(f.a, m.a, r.a) : to;
    }
    SvfMix coefs(float log2Hz, float m, float res) const {
        const float k = 2.f * std::exp2(-4.32f * res);  // Q 0.5 .. 10
        const float lo = std::max(0.f, 1.f - 2.f * m), hi = std::max(0.f, 2.f * m - 1.f), mid = 1.f - lo - hi;
        return { svfG(std::exp2(log2Hz), osr), k, hi, k * (mid - hi), lo - hi };
    }
    static void filter(Svf& s, float* L, float* R, int N, const SvfMix& from, const SvfMix& to, bool moving, float wA, float wB) {
        if (wA >= 1.f && wB >= 1.f) { svfRun(s, L, R, N, from, to, moving); return; }
        float tL[kMaxLen], tR[kMaxLen];
        std::copy_n(L, N, tL); std::copy_n(R, N, tR);
        svfRun(s, tL, tR, N, from, to, moving);
        const float step = (wB - wA) / (float) N;
        for (int i = 0; i < N; ++i) { const float g = wA + step * (float) (i + 1); L[i] += g * (tL[i] - L[i]); R[i] += g * (tR[i] - R[i]); }
    }
    void runCore(ShaperCore& c, const float* L, const float* R, float* oL, float* oR, int N, const Ramp& dr, const Ramp& bi, float outA, float outB) {
        const float* in[2] { L, R };
        float* o[2] { oL, oR };
        c.run(in, o, N, dr.a, drive.v, bi.a, bias.v);
        const float gA = outA * table->gain(c.mode, dr.a, bi.a), gB = outB * table->gain(c.mode, drive.v, bias.v);
        const float step = (gB - gA) / (float) N;
        for (int i = 0; i < N; ++i) { const float g = gA + step * (float) (i + 1); oL[i] *= g; oR[i] *= g; }
    }
};

} // namespace

std::unique_ptr<FxUnit> makeDistortion() { return std::make_unique<Distortion>(); }

} // namespace ichor
