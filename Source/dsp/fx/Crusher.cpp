// Bit and rate reduction with sample-clock jitter and a tone lowpass.
#include "DriveUtil.h"

namespace ichor {
namespace {
using namespace drv;

class Crusher final : public FxUnit {
public:
    void prepare(double sampleRate) override { sr = sampleRate; clock.prepare(sr, 0.003); reset(); }
    void reset() override { mix.reset(); clearWet(); active = false; }

    void process(float* L, float* R, int n, const float* p, const Transport&) override {
        if (n <= 0) return;
        sanitize(L, n); sanitize(R, n);
        const float decay = clock(n);
        const Ramp mx = mix.next(std::clamp(p[P::CruMix], 0.f, 1.f), decay, n);
        if (mx.a <= 0.f && mix.v <= 0.f) { if (active) { clearWet(); active = false; } return; }
        active = true;

        const Ramp bi = bits.next(std::clamp(p[P::CruBits], 1.f, 16.f), decay, n, 1e-3f);
        const Ramp ra = rate.next(std::log2(std::clamp(p[P::CruRate], 100.f, 48000.f)), decay, n, 1e-4f);
        const Ramp ji = jitter.next(std::clamp(p[P::CruJitter], 0.f, 1.f), decay, n);
        const Ramp to = tone.next(std::log2(std::clamp(p[P::CruTone], 20.f, 20000.f)), decay, n, 1e-4f);

        const Levels lA = levels(bi.a), lB = levels(bits.v);
        const float hzA = std::exp2(ra.a), hzB = ra.moving() ? std::exp2(rate.v) : hzA;
        const float incA = std::min(1.f, hzA / (float) sr), incB = std::min(1.f, hzB / (float) sr);
        const float thruA = through(hzA), thruB = through(hzB);
        const float inv = 1.f / (float) n;

        float w[2][kCtl];
        for (int c = 0; c < 2; ++c) {
            const float* x = c ? R : L;
            Chan& s = ch[c];
            for (int i = 0; i < n; ++i) {
                const float t = (float) (i + 1) * inv;
                const Levels lv { lerp(lA.count, lB.count, t), lerp(lA.rise, lB.rise, t) };
                const float th = lerp(thruA, thruB, t);
                float y = 0;
                if (th < 1.f) {
                    const float inc = lerp(incA, incB, t);
                    s.phase += inc;
                    y = s.held;
                    if (s.phase >= s.period) {
                        // The clock edge falls between two samples: sample there and average the step over the sample period,
                        // so held steps land at their true time instead of adding clock-rounding whistles.
                        const float late = std::min(1.f, (s.phase - s.period) / inc);
                        s.phase -= s.period;
                        if (s.phase >= 1.f) s.phase = 0;
                        const float next = quantise(lerp(x[i], s.prev, late), lv);
                        y = lerp(s.held, next, late);
                        s.held = next;
                        s.period = 1.f + 0.85f * ji.at(i) * s.rng.bi();
                    }
                }
                if (th > 0.f) y = lerp(y, quantise(x[i], lv), th);
                s.prev = x[i];
                w[c][i] = y;
            }
        }

        const float openA = open(to.a), openB = open(tone.v);
        if (openA < 1.f || openB < 1.f) {
            const SvfMix mB = toneCoefs(tone.v), mA = to.moving() ? toneCoefs(to.a) : mB;
            float fL[kCtl], fR[kCtl];
            std::copy_n(w[0], n, fL); std::copy_n(w[1], n, fR);
            svfRun(filt, fL, fR, n, mA, mB, to.moving());
            for (int i = 0; i < n; ++i) {
                const float o = lerp(openA, openB, (float) (i + 1) * inv);
                w[0][i] = lerp(fL[i], w[0][i], o); w[1][i] = lerp(fR[i], w[1][i], o);
            }
        } else filt.reset();

        for (int i = 0; i < n; ++i) { const float m = mx.at(i); L[i] += m * (w[0][i] - L[i]); R[i] += m * (w[1][i] - R[i]); }
    }

private:
    // count = steps per unit, rise = 0 mid-tread (silence stays silent) .. 1 mid-rise (even 1 bit speaks at low level)
    struct Levels { float count, rise; };
    struct Chan { float phase = 0, period = 1, held = 0, prev = 0; Rng rng; };
    double sr = 44100;
    SmoothClock clock;
    Smooth mix, bits, rate, jitter, tone;
    Svf filt;
    Chan ch[2];
    bool active = false;

    void clearWet() {
        bits.reset(); rate.reset(); jitter.reset(); tone.reset(); filt.reset();
        for (int c = 0; c < 2; ++c) { ch[c] = {}; ch[c].rng.seed(0x1234567u + 0x9E3779B9u * (uint32_t) c); }
    }
    static Levels levels(float b) {
        return { std::exp2(b - 1.f), std::clamp((5.f - b) / 3.f, 0.f, 1.f) };
    }
    static float quantise(float x, const Levels& v) {
        const float a = std::abs(x) * v.count;
        const float tread = (float) (int) (a + 0.5f);
        const float rise = ((float) (int) a + 0.5f) * std::min(1.f, a * 25.f);
        const float q = lerp(tread, rise, v.rise) / v.count;
        return x < 0.f ? -q : q;
    }
    // The top of the RATE range and anything close to the host rate is "no reduction".
    float through(float hz) const {
        const float a = std::clamp((hz - 40000.f) / 7000.f, 0.f, 1.f);
        const float b = std::clamp((hz / (float) sr - 0.85f) / 0.14f, 0.f, 1.f);
        return std::max(a, b);
    }
    static float open(float log2Hz) { return std::clamp((std::exp2(log2Hz) - 18000.f) / 1900.f, 0.f, 1.f); }
    SvfMix toneCoefs(float log2Hz) const { return { svfG(std::exp2(log2Hz), sr), 1.41421356f, 0, 0, 1 }; }
};

} // namespace

std::unique_ptr<FxUnit> makeCrusher() { return std::make_unique<Crusher>(); }

} // namespace ichor
