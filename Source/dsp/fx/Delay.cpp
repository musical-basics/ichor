// Stereo / ping-pong / cross / tape delay.
//
//   in --[route]--(+)--> ring --> read heads --> HI CUT --> LO CUT --+--> width, duck, mix
//                  ^------ soft limit <--- FEED <--[route]-----------+
//
// Clean modes only ever read at whole samples, so repeats stay bit-identical in tone at any feedback, and every change
// of time is a crossfade to a second head. Tape has a moving fractional head: time changes glide in pitch.
#include "SpaceUtil.h"

namespace ichor {
namespace {
using namespace space;

constexpr double kMaxSeconds = 8.0;          // synced times longer than this are halved until they fit
constexpr double kMinSeconds = 0.001;
constexpr double kFadeSeconds = 0.03;        // read-head crossfade
constexpr double kTapeMaxGlide = 1.0;        // a longer tape jump crossfades to kTapeApproach from the target, then glides
constexpr double kTapeApproach = 0.4;
constexpr float kTapeHz = 6500.f;            // record/playback loss, once per repeat
constexpr float kMaxMakeup = 1.25f;

enum Mode { Stereo, PingPong, Cross, Tape };

// Unity slope below 1, C1-continuous, never above 2.
inline float softLimit(float x) {
    const float a = std::abs(x), over = std::max(a - 1.f, 0.f);
    return std::copysign(std::min(a, 1.f) + over / (1.f + over), x);
}
// Symmetric (DC-free) tanh-like curve, unity slope at 0, ceiling 1.
inline float tapeSat(float x) {
    x = std::min(3.f, std::max(-3.f, x));
    return x * (27.f + x * x) / (27.f + 9.f * x * x);
}

class Delay final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        sr = sampleRate;
        ring.allocate(2, (int) std::ceil(kMaxSeconds * sr) + 2 * kCtl); zeroRun = 0;
        fast.set(sr, 0.006);
        tone.set(sr, 0.015);
        transport.set(sr, 0.015);
        fadeStep = (float) (1.0 / (kFadeSeconds * sr));
        reset();
    }

    void reset() override {
        if (zeroRun < ring.length()) ring.clear();             // else there is nothing in it but zeros
        for (auto& s : side) s = {};
        for (auto& ph : wowPh) ph = 0;
        env = 0; duckGain = 1;
        zeroRun = ring.length();
        fresh = true;
    }

    double memory(const float* p, const Transport& t) const override {
        const auto time = [&](int c) { return asBool(p[P::DelSync]) ? syncedSeconds(asInt(clampSafe(p[c ? P::DelDivR : P::DelDivL], 0, 20)), t.bpm) : (double) clampSafe(p[c ? P::DelTimeR : P::DelTimeL], 0, 2); };
        return time(0) + time(1) + 0.1;          // ping-pong needs both to come back to a side
    }

    void process(float* L, float* R, int n, const float* p, const Transport& t) override {
        const int mode = asInt(clampSafe(p[P::DelMode], 0, 3));
        const float mix = clampSafe(p[P::DelMix], 0, 1), feed = clampSafe(p[P::DelFeedback], 0, 1);
        const float duck = clampSafe(p[P::DelDuck], 0, 1);
        const bool tape = mode == Tape;

        std::array<std::array<float, kCtl>, 2> in, wet, rec;
        uint32_t any = 0;
        for (int i = 0; i < n; ++i) {
            in[0][(size_t) i] = safeIn(L[i]);
            in[1][(size_t) i] = safeIn(R[i]);
            any |= bits(in[0][(size_t) i]) | bits(in[1][(size_t) i]);
        }
        if (any == 0 && zeroRun >= ring.length()) {           // nothing left anywhere: idle
            if (! fresh) reset();
            for (int i = 0; i < n; ++i) { L[i] = finiteOrZero(L[i]) * dryGain(mix); R[i] = finiteOrZero(R[i]) * dryGain(mix); }
            return;
        }

        // ---- parameter targets ----
        const float gl = warp(clampSafe(p[P::DelLowCut], 20, 5000), sr), gh = warp(clampSafe(p[P::DelHighCut], 200, 20000), sr);
        const float gt = warp(kTapeHz, sr);
        // Scale the loop so that FEED 1 is exactly unity at the frequency the filters pass best.
        const float ge = tape ? 1.f / std::sqrt(1.f / (gh * gh) + 1.f / (gt * gt)) : gh, g0 = gl * ge;
        float peak = std::sqrt(g0 / (g0 + gl * gl) * gh * gh / (g0 + gh * gh));
        if (tape) peak *= gt / std::sqrt(g0 + gt * gt);
        float loop = feed * std::min(1.f / peak, kMaxMakeup);
        if (tape) loop *= 1.f + 0.06f * std::pow(feed, 12.f);    // just over unity: the saturation holds the level

        const float want[kNumSmooth] {
            dryGain(mix), wetGain(mix), loop, onePole(gl), onePole(gh), clampSafe(p[P::DelWidth], 0, 1), duck,
            mode == PingPong ? 0.70711f : 1.f,                   // in L -> line L
            mode == PingPong ? 0.70711f : 0.f,                   // in R -> line L
            mode == PingPong ? 0.f : 1.f,                        // in R -> line R
            mode == PingPong || mode == Cross ? 1.f : 0.f,       // feedback: 0 = same side, 1 = other side
            tape ? 1.f : 0.f
        };
        for (int k = 0; k < kNumSmooth; ++k) {
            if (fresh) sm[k].snap(want[k]);
            else sm[k].step(want[k], n, k >= FLow && k <= FHigh ? tone : fast);
        }

        // ---- read ----
        const bool sync = asBool(p[P::DelSync]);
        for (int c = 0; c < 2; ++c) {
            const double sec = sync ? syncedSeconds(asInt(clampSafe(p[c ? P::DelDivR : P::DelDivL], 0, 20)), t.bpm)
                                    : (double) clampSafe(p[c ? P::DelTimeR : P::DelTimeL], (float) kMinSeconds, 2.f);
            readHeads(c, sec * sr, tape, n, wet[(size_t) c].data());
        }
        filter(wet[0].data(), wet[1].data(), n, onePole(gt));

        // ---- record ----
        const auto &sLL = sm[InLL], &sRL = sm[InRL], &sRR = sm[InRR], &sX = sm[Swap], &sF = sm[Loop], &sT = sm[TapeAmt];
        const bool allClean = sT.v == 0.f && sT.a == 0.f;
        uint32_t written = 0;
        for (int i = 0; i < n; ++i) {
            const auto k = (size_t) i;
            const float x = sX.at(i), g = sF.at(i), l = wet[0][k], r = wet[1][k];
            const float fl = g * (l + (r - l) * x), fr = g * (r + (l - r) * x);
            const float il = in[0][k] * sLL.at(i) + in[1][k] * sRL.at(i), ir = in[1][k] * sRR.at(i);
            float a = il + softLimit(fl), b = ir + softLimit(fr);
            if (! allClean) {
                const float m = sT.at(i);
                a += (tapeSat(il + fl) - a) * m;
                b += (tapeSat(ir + fr) - b) * m;
            }
            rec[0][k] = a = flush(a);
            rec[1][k] = b = flush(b);
            written |= bits(a) | bits(b);
        }
        ring.write(0, rec[0].data(), n);
        ring.write(1, rec[1].data(), n);
        ring.advance(n);
        zeroRun = written == 0 ? std::min(zeroRun + n, ring.length()) : 0;

        // ---- width, duck, mix ----
        std::array<float, kCtl> dg;
        const bool ducking = sm[Duck].v > 0 || sm[Duck].a > 0;
        if (ducking) duckEnvelope(in[0].data(), in[1].data(), n, t.bpm, dg.data());
        for (int i = 0; i < n; ++i) {
            const auto k = (size_t) i;
            const float w = sm[Wet].at(i) * (ducking ? dg[k] : 1.f), d = sm[Dry].at(i);
            const float mid = 0.5f * (wet[0][k] + wet[1][k]), s = 0.5f * (wet[0][k] - wet[1][k]) * sm[Width].at(i);
            L[i] = finiteOrZero(L[i]) * d + (mid + s) * w;
            R[i] = finiteOrZero(R[i]) * d + (mid - s) * w;
        }
        fresh = false;
    }

private:
    enum { Dry, Wet, Loop, FLow, FHigh, Width, Duck, InLL, InRL, InRR, Swap, TapeAmt, kNumSmooth };

    struct Head { double d = 0, rate = 0, wow = 0; bool tape = false; };
    struct Side {
        Head cur, next;
        float fade = 1;                      // 0..1 from cur to next, 1 = settled on cur
        float lp = 0, hp = 0, tp = 0;        // filter states
    };

    static double syncedSeconds(int div, double bpm) {
        if (! (bpm >= 10.0 && bpm <= 2000.0)) bpm = bpm > 2000.0 ? 2000.0 : (bpm > 0 ? 10.0 : 120.0);
        double s = (double) divisionBeats(div) * 60.0 / bpm;
        while (s > kMaxSeconds * 1.000001) s *= 0.5;
        return std::max(s, kMinSeconds);
    }

    void startFade(Side& s, double d, bool tape, int c) {
        s.next = { d, 0, tape ? wowOffset(c, d) : 0, tape };
        s.fade = 0;
    }

    // Capstan wow plus a little pinch-roller flutter, in samples: about +-5 cents.
    double wowOffset(int c, double d) const {
        const float ph = c ? 0.09f : 0.f;    // the channels drift slightly apart
        const float w = 0.62f * std::sin(kTwoPi * (wowPh[0] + ph)) + 0.38f * std::sin(kTwoPi * (wowPh[1] + 2 * ph));
        const float f = std::sin(kTwoPi * (wowPh[2] + 3 * ph));
        return (double) w * std::min(0.00055 * sr, 0.12 * d) + (double) f * std::min(0.000017 * sr, 0.02 * d);
    }

    void readHeads(int c, double target, bool tape, int n, float* out) {
        Side& s = side[(size_t) c];
        const double whole = std::max(std::round(target), (double) kCtl);     // a call never reads what it is about to write
        if (c == 0 && (tape || s.cur.tape)) {
            static constexpr float hz[3] { 0.53f, 1.27f, 7.3f };
            for (int k = 0; k < 3; ++k) { wowPh[k] += hz[k] * (float) n / (float) sr; wowPh[k] -= std::floor(wowPh[k]); }
        }
        if (fresh) {
            s.cur = { tape ? target : whole, 0, tape ? wowOffset(c, target) : 0, tape };
            s.fade = 1;
        } else if (s.fade >= 1) {
            if (tape != s.cur.tape) startFade(s, tape ? target : whole, tape, c);
            else if (! tape && whole != s.cur.d) startFade(s, whole, false, c);
            else if (tape && std::abs(target - s.cur.d) > kTapeMaxGlide * sr)
                startFade(s, target + std::copysign(std::min(kTapeApproach * sr, 0.5 * target), s.cur.d - target), true, c);
        }

        readHead(s.cur, c, target, n, out);
        if (s.fade < 1) {
            float b[kCtl];
            readHead(s.next, c, target, n, b);
            const float f0 = FadeTap::shape(s.fade);
            s.fade = std::min(1.f, s.fade + fadeStep * (float) n);
            const float df = (FadeTap::shape(s.fade) - f0) / (float) n;
            for (int i = 0; i < n; ++i) out[i] += (b[i] - out[i]) * (f0 + df * (float) (i + 1));
            if (s.fade >= 1) s.cur = s.next;
        }
    }

    void readHead(Head& h, int c, double target, int n, float* out) {
        if (! h.tape) { ring.read(c, (int) h.d, n, out); return; }
        // Transport servo: approach the target exponentially, with the speed held between half and double.
        const double wantRate = std::min(0.5, std::max(-1.0, (target - h.d) / (0.12 * sr)));
        h.rate += (wantRate - h.rate) * (double) transport.c[(size_t) n];
        const double lo = kCtl + 5, hi = kMaxSeconds * sr;
        const double d0 = std::min(hi, std::max(lo, h.d + h.wow));
        h.d = std::min(hi, std::max(1.0, h.d + h.rate * n));
        h.wow = wowOffset(c, h.d);
        const double d1 = std::min(hi, std::max(lo, h.d + h.wow));
        ring.readFrac(c, d0, (float) std::min(1.0, std::max(-1.0, (d1 - d0) / n)), n, out);
    }

    void filter(float* l, float* r, int n, float tapeG) {
        const auto &lo = sm[FLow], &hi = sm[FHigh], &ta = sm[TapeAmt];
        float* x[2] { l, r };
        float lp[2] { side[0].lp, side[1].lp }, hp[2] { side[0].hp, side[1].hp }, tp[2] { side[0].tp, side[1].tp };
        for (int i = 0; i < n; ++i) {
            const float gh = hi.at(i), gl = lo.at(i);
            for (int c = 0; c < 2; ++c) {
                const float v = (x[c][i] - lp[c]) * gh, y = v + lp[c];
                lp[c] = y + v;
                const float u = (y - hp[c]) * gl, z = u + hp[c];
                hp[c] = z + u;
                x[c][i] = y - z;
            }
        }
        if (ta.v > 0 || ta.a > 0) {
            for (int i = 0; i < n; ++i) {
                const float m = ta.at(i);
                for (int c = 0; c < 2; ++c) {
                    const float v = (x[c][i] - tp[c]) * tapeG, y = v + tp[c];
                    tp[c] = y + v;
                    x[c][i] += (y - x[c][i]) * m;
                }
            }
        } else tp[0] = tp[1] = 0;
        for (int c = 0; c < 2; ++c) { auto& s = side[(size_t) c]; s.lp = flush(lp[c]); s.hp = flush(hp[c]); s.tp = flush(tp[c]); }
    }

    // Peak follower whose fall is paced by the tempo, mapped so that the gain recovers in an S-curve: about halfway
    // an eighth note after the dry signal stops, fully within a quarter.
    void duckEnvelope(const float* l, const float* r, int n, double bpm, float* g) {
        const double beat = 60.0 / (bpm >= 30.0 && bpm <= 400.0 ? bpm : 120.0);
        const float rel = (float) (1.0 - 1.0 / (0.2 * beat * sr)), smooth = 1.f - fast.c[1];
        for (int i = 0; i < n; ++i) {
            env = std::max(std::max(std::abs(l[i]), std::abs(r[i])), env * rel);
            const float x = env / (env + 0.06f);
            const float want = 1.f - sm[Duck].at(i) * std::min(1.f, 1.1f * x);
            duckGain = want + (duckGain - want) * smooth;
            g[i] = duckGain;
        }
        env = flush(env);
    }

    double sr = 48000;
    RingBank ring;
    Glide fast, tone, transport;
    float fadeStep = 0;
    std::array<Side, 2> side {};
    Smooth sm[kNumSmooth];
    float wowPh[3] {};
    float env = 0, duckGain = 1;
    int zeroRun = 0;                         // consecutive true-zero samples recorded
    bool fresh = true;                       // snap every smoother on the next call
};

} // namespace

std::unique_ptr<FxUnit> makeDelay() { return std::make_unique<Delay>(); }

} // namespace ichor
