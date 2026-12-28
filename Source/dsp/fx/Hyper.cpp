// Hyper: up to 8 micro-detuned delay voices spread in stereo. Dimension: a static widener that only adds
// side signal, so the mono sum is untouched.
#include "ModFxUtil.h"

namespace ichor {
using namespace modfx;
namespace {

constexpr int kVoices = 8;
constexpr double kMaxCents = 45, kMaxSwing = 0.007;       // DETUNE 1; seconds
constexpr double kBase[kVoices]  { 0.0085, 0.0112, 0.0097, 0.0131, 0.0089, 0.0121, 0.0104, 0.0142 };
constexpr double kSpeed[kVoices] { 1.0, 0.891, 1.127, 0.943, 1.061, 0.837, 1.193, 0.971 };
constexpr double kPhase[kVoices] { 0.0, 0.5, 0.27, 0.77, 0.135, 0.635, 0.405, 0.905 };

class Hyper final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        sr = sampleRate;
        line.prepare((0.0142 + kMaxSwing) * sr + kCtl);
        side.prepare(0.03 * sr);
        fast.set(0.005, sr); slow.set(0.015, sr); track.set(0.08, sr);
        hp = (float) (1.0 - std::exp(-2.0 * (double) kPi * 100.0 / sr));
        reset();
    }
    void reset() override {
        line.clear(); side.clear();
        for (int v = 0; v < kVoices; ++v) phase[v] = kPhase[v];
        low = 0;
        midSide = midMid = 0; lean.v = 0;
        fresh = true;
    }
    void process(float* L, float* R, int n, const float* p, const Transport&) override {
        sanitize(L, n); sanitize(R, n);
        const double rate = within((double) p[P::HypRate], 0.01, 10.0);
        const double detune = within((double) p[P::HypDetune], 0.0, 1.0);
        const int voices = asInt(within(p[P::HypVoices], 1.f, (float) kVoices));
        const double mixTarget = within((double) p[P::FxMix], 0.0, 1.0);

        // Excursion that gives the wanted peak detune at this rate, bending over towards kMaxSwing at slow rates.
        const double want = (std::exp2(kMaxCents * detune * detune / 1200.0) - 1.0) / (2.0 * (double) kPi * rate);
        const double excursion = sr * want / std::sqrt(1.0 + (want / kMaxSwing) * (want / kMaxSwing));
        const double size = sr * (0.0025 + 0.0155 * within((double) p[P::HypDimSize], 0.0, 1.0));
        const double dimTarget = 0.8 * within((double) p[P::HypDimMix], 0.0, 1.0);
        if (fresh) { swing.snap(excursion); room.snap(size); dim.v = dimTarget; }
        const double w0 = swing.value(), w1 = swing.next(excursion, slow[n]);

        for (int i = 0; i < n; ++i) { const float v[2] { L[i], R[i] }; line.put(i, v); }

        Taps taps;
        alignas(16) float sum[2 * kCtl] {}, wet[2][kCtl];
        const double level = std::pow((double) voices, -0.5);
        for (int v = 0; v < kVoices; ++v) {
            double pan = 0;                                // the first pair sits widest, later pairs further in
            if (v < voices && voices > 1) {
                const int pairs = (voices + 1) / 2, rank = v / 2;
                const bool centreVoice = (voices & 1) && v == voices - 1;
                pan = centreVoice ? 0 : (v & 1 ? 0.92 : -0.92) * (0.4 + 0.6 * (double) (pairs - rank) / (double) pairs);
            }
            const double a = (pan + 1) * 0.25 * (double) kPi, amp = v < voices ? level * 1.41421356237 : 0;
            const double tl = amp * std::cos(a), tr = amp * std::sin(a);
            if (fresh) { gl[v].v = tl; gr[v].v = tr; }
            const double l0 = gl[v].v, r0 = gr[v].v;
            const Ramp ga(l0, gl[v].next(tl, slow[n]), n), gb(r0, gr[v].next(tr, slow[n]), n);

            const double inc = rate * kSpeed[v] * n / sr, a0 = phase[v], a1 = a0 + inc;
            phase[v] = wrap01(a1);
            const double mid = kBase[v] * sr;
            const double end = mid + w1 * sinCycles(a1);
            if (fresh) last[v] = mid + w0 * sinCycles(a0);
            const double start = last[v];
            last[v] = end;
            if (v >= voices && l0 == 0 && r0 == 0) continue;
            const DelayArc arc(start, mid + 0.5 * (w0 + w1) * sinCycles(a0 + 0.5 * inc), end, n);
            arc.fill(taps, 2);
            for (int i = 0; i < n; ++i) {
                const float* q = line.around(i, taps.whole[i]);
                const float h0 = taps.h0[i], h1 = taps.h1[i], h2 = taps.h2[i], h3 = taps.h3[i];
                sum[2 * i]     += ga.at(i) * (h0 * q[0] + h1 * q[2] + h2 * q[4] + h3 * q[6]);
                sum[2 * i + 1] += gb.at(i) * (h0 * q[1] + h1 * q[3] + h2 * q[5] + h3 * q[7]);
            }
        }
        line.advance(n);
        for (int i = 0; i < n; ++i) { wet[0][i] = sum[2 * i]; wet[1][i] = sum[2 * i + 1]; }

        const double before = out.value();
        out.aim(mixTarget, fast[n], fresh, blendGains);
        const double m1 = out.value(), m0 = fresh ? m1 : before;
        out.apply(L, R, wet[0], wet[1], n);

        // Dimension. Fades out with the last eighth of MIX so that MIX 0 stays transparent.
        // Whatever part of the side signal is in phase with the mid acts as a pan, so it is measured and taken out:
        // otherwise a held note leans to one side by an amount that depends on its pitch.
        const double g0 = dim.v * std::min(1.0, 8 * m0), g1 = dim.next(dimTarget, fast[n]) * std::min(1.0, 8 * m1);
        const double z0 = room.value(), z1 = room.next(size, slow[n]);
        const Ramp amount(0.70710678 * g0, 0.70710678 * g1, n);
        const DelayArc tapA(z0, 0.5 * (z0 + z1), z1, n), tapB(1.62 * z0, 0.81 * (z0 + z1), 1.62 * z1, n);
        alignas(16) float mid[kCtl], wide[kCtl];
        for (int i = 0; i < n; ++i) { mid[i] = 0.5f * (L[i] + R[i]); side.put(i, &mid[i]); }
        if (g0 != 0 || g1 != 0) {
            float ms = 0, mm = 0;
            for (int i = 0; i < n; ++i) {
                float fa, fb;
                const int ka = tapA.at(i, fa), kb = tapB.at(i, fb);
                const float d = hermite(side.around(i, ka), fa) - hermite(side.around(i, kb), fb);
                low += hp * (d - low);
                wide[i] = d - low;
                ms += mid[i] * wide[i];
                mm += mid[i] * mid[i];
            }
            midSide += ((double) ms / n - midSide) * track[n];
            midMid += ((double) mm / n - midMid) * track[n];
            const double from = lean.v;
            const Ramp pan(from, lean.next(within(midSide / (midMid + 1e-12), -2.5, 2.5), slow[n]), n);
            for (int i = 0; i < n; ++i) {
                const float s = amount.at(i) * (wide[i] - pan.at(i) * mid[i]);
                L[i] += s;
                R[i] -= s;
            }
            flush(low);
        } else {
            low = 0;
            midSide = midMid = 0; lean.v = 0;
        }
        side.advance(n);
        fresh = false;
    }

private:
    double sr = 44100;
    DelayLine<2> line;
    DelayLine<1> side;
    double phase[kVoices] {}, last[kVoices] {};
    float low = 0, hp = 0;
    double midSide = 0, midMid = 0;
    Glide fast, slow, track;
    Smooth2 swing, room;
    Smooth dim, lean, gl[kVoices], gr[kVoices];
    MixStage out;
    bool fresh = true;
};

} // namespace
std::unique_ptr<FxUnit> makeHyper() { return std::make_unique<Hyper>(); }
} // namespace ichor
