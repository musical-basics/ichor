// Three stages of dirt in a row, each of its own kind. Between two of them a moving filter, and a compressor in three bands that lifts what is quiet and presses what is
// loud, so that the next stage always has something to bite on. What lies below KEEP LOW goes past all of it. Everything runs at the oversampled rate.
#include "Shaper.h"

namespace ichor {
namespace {
using namespace drv;

// 24 dB/oct Linkwitz-Riley halves, stereo pairs in one vector: { L, R, L, R }.
constexpr float kButter = 1.41421356f;
struct Pole2 {
    struct Coef { V4 a1, a2, a3; };
    V4 s1 {}, s2 {};
    void tick(const Coef& c, V4 x, V4& band, V4& low) {
        const V4 v3 = x - s2;
        band = c.a1 * s1 + c.a2 * v3;
        low = s2 + c.a2 * s1 + c.a3 * v3;
        s1 = 2.f * band - s1; s2 = 2.f * low - s2;
    }
    void settle() { flush(s1); flush(s2); }
    static Coef at(double hz, double sr) { return pair(hz, hz, sr); }
    static Coef pair(double first, double second, double sr) {
        const float g = svfG(first, sr), h = svfG(second, sr), a = 1.f / (1.f + g * (g + kButter)), b = 1.f / (1.f + h * (h + kButter));
        return { V4 { a, a, b, b }, V4 { g * a, g * a, h * b, h * b }, V4 { g * g * a, g * g * a, h * h * b, h * h * b } };
    }
};

// Splits at one frequency: low + high is an allpass.
struct Split {
    Pole2 f[2]; float at = -1; Pole2::Coef c {};
    void reset() { for (auto& q : f) q = {}; at = -1; }
    void tune(float hz, double sr) { if (std::abs(hz - at) > 1e-3f * hz) { at = hz; c = Pole2::at(hz, sr); } }
    void run(const float* L, const float* R, float* lL, float* lR, float* hL, float* hR, int N) {
        Pole2 p = f[0], q = f[1];
        for (int i = 0; i < N; ++i) {
            V4 b, w;
            const V4 in { L[i], R[i], L[i], R[i] };
            p.tick(c, in, b, w);
            const V4 h = in - kButter * b - w, x { w[0], w[1], h[2], h[3] };
            q.tick(c, x, b, w);
            const V4 top = x - kButter * b - w;
            lL[i] = w[0]; lR[i] = w[1]; hL[i] = top[2]; hR[i] = top[3];
        }
        p.settle(); q.settle(); f[0] = p; f[1] = q;
    }
};

// Upwards and downwards in three bands. Gains are worked out once per sample of the host and drawn straight in between.
class Squash {
public:
    void prepare(double shaperRate, int samplesPerGroup) {
        rate = shaperRate; group = samplesPerGroup;
        low = Pole2::at(kLowHz, rate); high = Pole2::at(kHighHz, rate); top = Pole2::at(kTopHz, rate);
        constexpr float hold[3] { 0.030f, 0.012f, 0.005f };
        for (int b = 0; b < 3; ++b) fall[b] = coef(hold[b]);
        reset();
    }
    void reset() { for (auto& p : f) p = {}; for (int b = 0; b < 3; ++b) { level[b] = db[b] = 0; gain[b] = 1; } lastTime = -1; }

    void run(float* L, float* R, int N, const Ramp& up, const Ramp& down, const Ramp& tilt, float time) {
        if (time != lastTime) {
            lastTime = time;
            constexpr float slow[3] { 2.f, 1.f, 0.6f };
            for (int b = 0; b < 3; ++b) { press[b] = coef(0.0004f * std::exp2(5.f * time) * slow[b]); release[b] = coef(0.008f * std::exp2(5.f * time) * slow[b]); }
        }
        // x[band][channel]
        float x[3][2][kMaxLen];
        Pole2 q[5] { f[0], f[1], f[2], f[3], f[4] };
        for (int i = 0; i < N; ++i) {
            V4 b, w;
            const V4 raw { L[i], R[i], L[i], R[i] };
            q[4].tick(top, raw, b, w);                                                       // nothing above 14 kHz goes round again
            const V4 in = w;
            q[0].tick(low, in, b, w);
            const V4 h0 = in - kButter * b - w, x1 { w[0], w[1], h0[2], h0[3] };
            q[1].tick(low, x1, b, w);
            const V4 h1 = x1 - kButter * b - w, x2 { w[0], w[1], h1[2], h1[3] };
            q[2].tick(high, x2, b, w);
            const V4 h2 = x2 - kButter * b - w, x3 { w[2], w[3], h2[2], h2[3] }, all = h2 + w - kButter * b;
            q[3].tick(high, x3, b, w);
            const V4 h3 = x3 - kButter * b - w;
            x[0][0][i] = all[0]; x[0][1][i] = all[1]; x[1][0][i] = w[0]; x[1][1][i] = w[1]; x[2][0][i] = h3[2]; x[2][1][i] = h3[3];
        }
        for (int k = 0; k < 5; ++k) { q[k].settle(); f[k] = q[k]; }

        const float inv = 1.f / (float) group;
        for (int i = 0, s = 0; i < N; i += group, ++s) {
            const float u = up.at(s) * 0.8f, d = down.at(s) * 0.92f, t = tilt.at(s);
            for (int b = 0; b < 3; ++b) {
                float peak = 0;
                for (int j = i; j < i + group; ++j) peak = std::max(peak, std::max(std::abs(x[b][0][j]), std::abs(x[b][1][j])));
                level[b] = std::max(peak, level[b] + fall[b] * (peak - level[b]));
                const float in = kDbPerLog2 * fastLog2(level[b] + 1e-7f), over = in - kAim[b];
                const float open = std::max(0.f, std::min(1.f, (in + 78.f) * (1.f / 24.f)));     // towards silence nothing is lifted: tails still die
                const float want = open * (std::min(30.f, u * std::max(0.f, -kWindow - over)) - d * (std::max(0.f, over) - kMakeup));
                db[b] += (want < db[b] ? press[b] : release[b]) * (want - db[b]);
                const float to = fastExp2((db[b] + t * (float) (b - 1)) * (1.f / kDbPerLog2)), from = gain[b], by = (to - from) * inv;
                for (int j = 0; j < group; ++j) { const float g = from + by * (float) (j + 1); x[b][0][i + j] *= g; x[b][1][i + j] *= g; }
                gain[b] = to;
            }
        }
        for (int i = 0; i < N; ++i) { L[i] = x[0][0][i] + x[1][0][i] + x[2][0][i]; R[i] = x[0][1][i] + x[1][1][i] + x[2][1][i]; }
        for (int b = 0; b < 3; ++b) { flush(level[b]); if (std::abs(db[b]) < 1e-6f) db[b] = 0; }
    }

private:
    static constexpr double kLowHz = 240, kHighHz = 2400, kTopHz = 14000;
    // Peak level of a band above which it is pressed, dBFS; what pressing gives back; how far below the first lifting begins.
    static constexpr float kAim[3] { -21, -19, -23 }, kMakeup = 8, kWindow = 4;
    double rate = 176400; int group = 4;
    Pole2 f[5]; Pole2::Coef low {}, high {}, top {};
    float fall[3] {}, press[3] {}, release[3] {}, level[3] {}, db[3] {}, gain[3] { 1, 1, 1 }, lastTime = -1;
    float coef(float seconds) const { return (float) (1.0 - std::exp(-(double) group / ((double) seconds * rate))); }
};

// One shaper; a change of its kind fades from the old one to the new.
class Stage {
public:
    void prepare(double shaperRate, int samplesPerGroup, double sr) { os = samplesPerGroup; for (auto& c : core) c.prepare(shaperRate, os); on.prepare(sr, 0.008); step = (float) (1.0 / (0.008 * shaperRate)); reset(); }
    void reset() { for (auto& c : core) c.reset(c.mode); fading = false; fresh = true; on.reset(); drive.reset(); }

    // type: 0 off, else a distortion mode + 1. in place
    void run(float* L, float* R, int N, int n, int type, float driveTo, float decay, const Makeup& table) {
        const Ramp o = on.next(type > 0, n);
        const Ramp d = drive.next(driveTo, decay, n);
        if (o.a <= 0.f && on.v <= 0.f) { if (! fresh) { for (auto& c : core) c.reset(c.mode); fading = false; fresh = true; } return; }
        ShaperCore& a = core[cur];
        ShaperCore& b = core[1 - cur];
        if (type > 0 && ! fading && type - 1 != a.mode) {
            if (fresh) a.reset(type - 1);
            else { b.reset(type - 1); b.adoptEnvelope(a); fading = true; at = -1.25f; }
        }
        if (fresh) { a.settleInSilence(d.a, 0); fresh = false; }
        float wL[kMaxLen], wR[kMaxLen];
        shape(a, L, R, wL, wR, N, d, table);
        if (fading) {
            float vL[kMaxLen], vR[kMaxLen];
            shape(b, L, R, vL, vR, N, d, table);
            for (int i = 0; i < N; ++i) {
                const float t = std::clamp(at + step * (float) (i + 1), 0.f, 1.f), w = t * t * (3.f - 2.f * t);
                wL[i] += w * (vL[i] - wL[i]); wR[i] += w * (vR[i] - wR[i]);
            }
            at += step * (float) N;
            if (at >= 1.f) { cur = 1 - cur; fading = false; }
        }
        if (o.a >= 1.f && on.v >= 1.f) { std::copy_n(wL, N, L); std::copy_n(wR, N, R); return; }
        for (int i = 0; i < N; ++i) { const float g = o.a + o.d * (float) (i + 1) / (float) os; L[i] += g * (wL[i] - L[i]); R[i] += g * (wR[i] - R[i]); }
    }

private:
    ShaperCore core[2]; int cur = 0, os = 4; bool fading = false, fresh = true; float at = 0, step = 0;
    Fade on; Smooth drive;
    void shape(ShaperCore& c, const float* L, const float* R, float* oL, float* oR, int N, const Ramp& d, const Makeup& table) {
        const float* in[2] { L, R }; float* o[2] { oL, oR };
        c.run(in, o, N, d.a, drive.v, 0, 0);
        const float gA = table.gain(c.mode, d.a, 0), by = (table.gain(c.mode, drive.v, 0) - gA) / (float) N;
        for (int i = 0; i < N; ++i) { const float g = gA + by * (float) (i + 1); oL[i] *= g; oR[i] *= g; }
    }
};

class Grinder final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        sr = sampleRate;
        os = sr < 60000 ? 4 : (sr < 120000 ? 2 : 1);
        osr = sr * os;
        table = &makeup();
        for (auto* h : { &upA, &dnA }) h->design(std::min(20000.0 / (2 * sr), 0.24));
        for (auto* h : { &upB, &dnB }) h->design(std::min(22000.0 / (4 * sr), 0.24));
        clock.prepare(sr, 0.004); quick.prepare(sr, 0.0015); engage.prepare(sr, 0.005);
        for (auto& s : stage) s.prepare(osr, os, sr);
        for (auto& g : gap) { g.on.prepare(sr, 0.008); g.squash.prepare(osr, os); }
        reset();
    }
    void reset() override { mix.reset(); engage.reset(); clearWet(); active = false; }
    double memory(const float*, const Transport&) const override { return 0.5; }

    void process(float* L, float* R, int n, const float* p, const Transport&) override {
        if (n <= 0) return;
        sanitize(L, n); sanitize(R, n);
        const float decay = clock(n), fast = quick(n);
        const Ramp mx = mix.next(std::clamp(p[P::GriMix], 0.f, 1.f), decay, n);
        const Ramp en = engage.next(mx.a > 0.f || mix.v > 0.f, n);
        if (en.a <= 0.f && engage.v <= 0.f) { if (active) { clearWet(); active = false; } return; }
        active = true;

        const int N = n * os;
        float x[2][kMaxLen], low[2][kMaxLen], dry[2][kMaxLen];
        up(L, R, x[0], x[1], n);
        const float hz = std::exp2(keep.next(std::log2(std::clamp(p[P::GriKeep], 20.f, 400.f)), decay, n, 1e-4f).a);
        before.tune(hz, osr); after.tune(hz, osr);
        before.run(x[0], x[1], low[0], low[1], x[0], x[1], N);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < N; ++i) dry[c][i] = low[c][i] + x[c][i];

        int type[kGrind];
        for (int s = 0; s < kGrind; ++s) type[s] = std::clamp(asInt(p[P::GriType1 + 2 * s]), 0, (int) kNumModes);
        const Ramp f = freq.next(std::log2(std::clamp(p[P::GriFreq], 20.f, 20000.f)), fast, n, 1e-4f), sp = spread.next(std::clamp(p[P::GriSpread], -48.f, 48.f) / 12.f, fast, n, 1e-4f);
        const Ramp re = res.next(std::clamp(p[P::GriRes], 0.f, 1.f), fast, n);
        const Ramp u = lift.next(std::clamp(p[P::GriUp], 0.f, 1.f), decay, n), d = down.next(std::clamp(p[P::GriDown], 0.f, 1.f), decay, n), ti = tilt.next(std::clamp(p[P::GriTilt], -24.f, 24.f), decay, n, 1e-3f);
        const float ms = time.next(std::clamp(p[P::GriTime], 0.f, 1.f), decay, n, 1e-3f).a;
        const int kind = std::clamp(asInt(p[P::GriFilt]), 0, kNumGrindFilters - 1);

        int gaps = 0;
        for (int s = 0; s < kGrind; ++s) {
            stage[s].run(x[0], x[1], N, n, type[s], std::clamp(p[P::GriDrive1 + 2 * s], 0.f, 1.f), decay, *table);
            if (s == kGrind - 1) break;
            bool more = false; for (int k = s + 1; k < kGrind; ++k) more |= type[k] > 0;
            Gap& g = gap[s];
            const bool want = type[s] > 0 && more;
            const Ramp o = g.on.next(want, n);
            if (o.a <= 0.f && g.on.v <= 0.f) { if (g.used) { g.svf.reset(); g.squash.reset(); g.used = false; } continue; }
            g.used = true;
            float y[2][kMaxLen]; std::copy_n(x[0], N, y[0]); std::copy_n(x[1], N, y[1]);
            // the filter of the second gap stands SPREAD away from the first; with only one gap in use that one is the first
            const float away = (float) (gaps++);
            const bool moving = f.moving() || sp.moving() || re.moving() || kind != g.kind;
            const SvfMix to = coefs(kind, freq.v + away * spread.v, res.v);
            const SvfMix from = moving && g.kind >= 0 ? g.last : to;
            if (kind != GfOff || g.kind > GfOff) svfRun(g.svf, y[0], y[1], N, from, to, moving);
            g.last = to; g.kind = kind;
            g.squash.run(y[0], y[1], N, u, d, ti, ms);
            if (o.a >= 1.f && g.on.v >= 1.f) { std::copy_n(y[0], N, x[0]); std::copy_n(y[1], N, x[1]); }
            else for (int i = 0; i < N; ++i) { const float w = o.a + o.d * (float) (i + 1) / (float) os; for (int c = 0; c < 2; ++c) x[c][i] += w * (y[c][i] - x[c][i]); }
        }

        // Dirt makes new low tones between its partials. They stay out of what KEEP LOW holds clean.
        float none[2][kMaxLen];
        after.run(x[0], x[1], none[0], none[1], x[0], x[1], N);
        const Ramp ou = out.next(std::clamp(p[P::GriOut], -60.f, 24.f), decay, n, 1e-3f);
        const float gA = fastExp2(ou.a * (1.f / kDbPerLog2)), by = (fastExp2(out.v * (1.f / kDbPerLog2)) - gA) / (float) N, md = mx.d / (float) os;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < N; ++i) {
            const float m = mx.a + md * (float) (i + 1), wet = low[c][i] + (gA + by * (float) (i + 1)) * x[c][i];
            x[c][i] = dry[c][i] + m * (wet - dry[c][i]);
        }
        downTo(x[0], x[1], n);
        if (en.a >= 1.f && engage.v >= 1.f) { std::copy_n(x[0], n, L); std::copy_n(x[1], n, R); }
        else for (int i = 0; i < n; ++i) { const float g = en.at(i); L[i] += g * (x[0][i] - L[i]); R[i] += g * (x[1][i] - R[i]); }
    }

private:
    static constexpr int kGrind = P::kGrindStages;
    struct Gap { Fade on; Svf svf; Squash squash; SvfMix last {}; int kind = -1; bool used = false; };
    double sr = 44100, osr = 176400;
    int os = 4;
    const Makeup* table = nullptr;
    Halfband<8> upA, dnA;
    Halfband<4> upB, dnB;
    SmoothClock clock, quick;
    Smooth mix, freq, spread, res, lift, down, tilt, time, keep, out;
    Fade engage;
    Split before, after;
    Stage stage[kGrind];
    Gap gap[kGrind - 1];
    bool active = false;

    void clearWet() {
        upA.reset(); upB.reset(); dnA.reset(); dnB.reset(); before.reset(); after.reset();
        for (auto* s : { &freq, &spread, &res, &lift, &down, &tilt, &time, &keep, &out }) s->reset();
        for (auto& s : stage) s.reset();
        for (auto& g : gap) { g.on.reset(); g.svf.reset(); g.squash.reset(); g.kind = -1; g.used = false; }
    }
    void up(const float* L, const float* R, float* oL, float* oR, int n) {
        if (os == 1) { std::copy_n(L, n, oL); std::copy_n(R, n, oR); return; }
        if (os == 2) { upA.up(L, R, oL, oR, n); return; }
        float tL[kCtl * 2], tR[kCtl * 2];
        upA.up(L, R, tL, tR, n);
        upB.up(tL, tR, oL, oR, 2 * n);
    }
    void downTo(float* L, float* R, int n) {
        if (os == 4) dnB.down(L, R, L, R, 2 * n);
        if (os >= 2) dnA.down(L, R, L, R, n);
    }
    SvfMix coefs(int kind, float log2Hz, float r) const { const auto c = grindFilter(kind, r); return { svfG(std::clamp(std::exp2(log2Hz), 30.f, 16000.f), osr), c.k, c.m0, c.m1, c.m2 }; }
};

} // namespace

GrindFilterShape grindFilter(int kind, float r) {
    switch (kind) {
        case GfPeak:  { const float k = 1.f / (1.f + 5.f * r), h = std::pow(10.f, 0.3f + 0.9f * r); return { k, 1, k * (h - 1.f), 0 }; }         // up to +24 dB
        case GfBand:  { const float k = 1.4f * std::exp2(-4.f * r); return { k, 0, k * std::exp2(1.2f * r), 0 }; }
        case GfNotch: { const float k = 2.f * std::exp2(-2.5f * (1.f - r)); return { k, 1, -k, 0 }; }                                                // RES widens the hole
        case GfLow:   { const float k = 1.41421356f * std::exp2(-3.6f * r), c = std::exp2(-0.9f * r); return { k, 0, 0, c }; }
        case GfHigh:  { const float k = 1.41421356f * std::exp2(-3.6f * r), c = std::exp2(-0.9f * r); return { k, c, -k * c, -c }; }
        default:      return { 1.41421356f, 1, 0, 0 };
    }
}

std::unique_ptr<FxUnit> makeGrinder() { return std::make_unique<Grinder>(); }

} // namespace ichor
