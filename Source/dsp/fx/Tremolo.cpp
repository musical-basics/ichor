// Tremolo, equal-power auto-pan and a 16-step trance gate. One LFO cycle is one gate step.
#include "ModFxUtil.h"

namespace ichor {
using namespace modfx;
namespace {

enum Mode : int { MTremolo, MAutoPan, MGate };

constexpr int kSteps = 16, kPatterns = 6;
struct GatePattern { float length; float level[kSteps]; };     // length: open part of a step, 1 ties neighbours
constexpr GatePattern kPattern[kPatterns] {
    { 0.50f, { 1, 1, 1, 1,  1, 1, 1, 1,  1, 1, 1, 1,  1, 1, 1, 1 } },                  // straight chop
    { 1.00f, { 0, 1, 1, 1,  0, 1, 1, 1,  0, 1, 1, 1,  0, 1, 1, 1 } },                  // off-beat pump
    { 0.72f, { 1, 0, 1, 1,  1, 0, 1, 1,  1, 0, 1, 1,  1, 0, 1, 1 } },                  // gallop
    { 0.80f, { 1, 0, 1, 1,  0, 1, 1, 0,  1, 0, 1, 1,  0, 1, 1, 0 } },                  // classic trance
    { 0.90f, { 1, 0, 0, 1,  0, 0, 1, 0,  1, 0, 0, 1,  0, 0, 1, 0 } },                  // tresillo 3-3-2
    { 0.65f, { 1, .55f, 0, 1,  .55f, 0, 1, .55f,  0, 1, .55f, 1,  0, 1, .7f, 1 } }     // syncopated, accented
};

class Tremolo final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        sr = sampleRate;
        fast.set(0.005, sr);
        edgeLfo = (float) (1.0 - std::exp(-1.0 / (0.0004 * sr)));
        edgeGate = (float) (1.0 - std::exp(-1.0 / (0.0010 * sr)));
        reset();
    }
    void reset() override { lfo = {}; fresh = true; }

    void process(float* L, float* R, int n, const float* p, const Transport& t) override {
        sanitize(L, n); sanitize(R, n);
        const int mode = asInt(within(p[P::TreMode], 0.f, 2.f));
        const bool sync = asBool(p[P::TreSync]);
        const int div = asInt(within(p[P::TreDiv], 0.f, 20.f));
        const double hz = LfoClock::hz(p[P::TreRate], sync, div, t);
        const auto ph = lfo.advance(n, sr, hz, sync, div, t, 1.0, kSteps);

        const double target[4] { within((double) p[P::FxMix], 0.0, 1.0), within((double) p[P::TreDepth], 0.0, 1.0),
                                 within((double) p[P::TreShape], 0.0, 1.0), within((double) p[P::TreStereo], 0.0, 1.0) };
        Ramp r[4];
        for (int k = 0; k < 4; ++k) {
            if (fresh) knob[k].v = target[k];
            const double a = knob[k].v;
            r[k] = Ramp(a, knob[k].next(target[k], fast[n]), n);
        }
        const Ramp &mix = r[0], &depth = r[1], &stereo = r[3];
        const double shape = knob[2].v;

        alignas(16) float g[2][kCtl];
        const float inc = (float) ((ph.b - ph.a) / n);
        if (mode == MGate) {
            // SHAPE walks through the patterns: a zone around each one is pure, in between two of them blend.
            const float x = (float) shape * (float) (kPatterns - 1);
            const int k = std::min((int) x, kPatterns - 2);
            const float blend = std::clamp((x - (float) k - 0.3f) * 2.5f, 0.f, 1.f);
            const auto &a = kPattern[k], &b = kPattern[k + 1];
            const float length = lerp(a.length, b.length, blend);
            const float start = (float) ph.a;
            for (int i = 0; i < n; ++i) {
                const float pos = start + inc * (float) i;
                const int step = (int) pos;
                const bool open = pos - (float) step < length || length >= 1.f;
                const float v = open ? lerp(a.level[step & (kSteps - 1)], b.level[step & (kSteps - 1)], blend) : 0.f;
                const float w = lerp(v, 1.f - v, stereo.at(i)), d = depth.at(i);
                g[0][i] = 1.f + d * (v - 1.f);
                g[1][i] = 1.f + d * (w - 1.f);
            }
        } else {
            // Drive that turns the sine into a square whose edges last about 3 ms at any rate.
            const double steepest = std::max(1.0, 1.0 / (2.0 * (double) kPi * hz * 0.0012));
            const double k1 = std::pow(1.0 + steepest, shape) - 1.0;
            const Ramp push(fresh ? k1 : drive, k1, n);
            drive = k1;
            const float start = (float) wrap01(ph.a);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i) {
                    const float offset = c == 0 ? 0.f : 0.5f * stereo.at(i), k = push.at(i);
                    // Tremolo starts a cycle at full level, auto-pan starts it in the centre.
                    const float s = sinCycles(start + inc * (float) (i + 1) + offset + (mode == MTremolo ? 0.25f : 0.f));
                    const float y = s * std::sqrt((1.f + k * k) / (1.f + k * k * s * s));
                    if (mode == MTremolo) {
                        g[c][i] = 1.f + depth.at(i) * 0.5f * (y - 1.f);
                    } else {
                        const float a = 0.25f * kPi * depth.at(i) * y, q = a * a;
                        const float sn = a * (1.f + q * (-1.f / 6.f + q * (1.f / 120.f - q * (1.f / 5040.f))));
                        const float cs = 1.f + q * (-0.5f + q * (1.f / 24.f - q * (1.f / 720.f)));
                        g[c][i] = c == 0 ? cs - sn : cs + sn;
                    }
                }
        }

        // Two short poles round off gate edges and absorb jumps in host position or mode.
        const float e = mode == MGate ? edgeGate : edgeLfo;
        float* ch[2] { L, R };
        for (int c = 0; c < 2; ++c) {
            float a = fresh ? g[c][0] : s1[c], b = fresh ? a : s2[c];
            for (int i = 0; i < n; ++i) {
                a += e * (g[c][i] - a);
                b += e * (a - b);
                ch[c][i] *= 1.f + mix.at(i) * (b - 1.f);
            }
            if (knob[1].v == 0 && std::abs(a - 1.f) < 1e-5f && std::abs(b - 1.f) < 1e-5f) a = b = 1;   // DEPTH 0 is unity
            s1[c] = a; s2[c] = b;
        }
        fresh = false;
    }

private:
    double sr = 44100;
    LfoClock lfo;
    Glide fast;
    Smooth knob[4];
    double drive = 0;
    float s1[2] {}, s2[2] {}, edgeLfo = 1, edgeGate = 1;
    bool fresh = true;
};

} // namespace
std::unique_ptr<FxUnit> makeTremolo() { return std::make_unique<Tremolo>(); }
} // namespace ichor
