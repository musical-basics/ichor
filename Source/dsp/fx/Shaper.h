// The shapers behind the distortion modes, with their level matching: used by the Distortion and by every stage of the Grinder. Every shaper is evaluated as a
// segment mean (first-order antiderivative) and runs at the oversampled rate.
#pragma once
#include "DriveUtil.h"
#include <cstring>

namespace ichor::drv {

enum Mode : int { Tube, SoftClip, HardClip, Diode1, Diode2, LinearFold, SineFold, ZeroSquare, Rectify, Asym, Tape, Fuzz,
                  SineShape, Exciter, kNumModes };
constexpr int kMaxOs = 4, kMaxLen = kCtl * kMaxOs;

struct DriveRange { float lo, hi; };                    // input gain in dB at DRIVE 0 and 1
constexpr DriveRange kDrive[kNumModes] {
    { -3, 34 }, { -5, 40 }, { 1, 42 }, { 2, 52 }, { 2, 34 }, { 1, 26 }, { 3, 33 }, { 0, 0 }, { 0, 0 }, { 2, 38 },
    { -4, 28 }, { 14, 60 }, { 0, 0 }, { 8, 44 } };

inline float onePole(float& s, float x, float k) { s += k * (x - s); return s; }

// One shaper with all of its memory, stereo. Input is the raw signal at the shaper rate, output is DC-free and not level matched.
class ShaperCore {
public:
    int mode = Tube;

    void prepare(double shaperRate, int samplesPerGroup) {
        rate = shaperRate; group = samplesPerGroup;
        const double base = rate / group;
        attack = (float) coef(0.0003, base); release = (float) coef(0.12, base);
        dcSlow = coef(0.0227, base); dcFast = coef(0.003, base);        // 7 Hz, and 53 Hz while settling
        settle = (int) (0.010 * base);
        reset(mode);
    }
    void reset(int newMode) {
        mode = newMode; fresh = true; age = 0; env = V4 {};
        for (int c = 0; c < 2; ++c) { body[c] = xp[c] = up[c] = 0; dc[c] = 0; for (float& v : s[c]) v = 0; }
    }
    void adoptEnvelope(const ShaperCore& o) { env = o.env; body[0] = o.body[0]; body[1] = o.body[1]; }

    // Straight after reset(): goes on as if silence had lasted for a long time. A shaper that sits off centre puts out a constant then, and removing that from
    // zero on takes some 50 ms, which is a thump.
    void settleInSilence(float d, float b) {
        float zero[kMaxLen] {}, l[kMaxLen], r[kMaxLen]; const float* const in[2] { zero, zero }; float* const out[2] { l, r };
        const int N = kMaxLen / group * group; std::fill_n(gain, N, driveGain(d)); std::fill_n(drive, N, d); std::fill_n(bias, N, b); for (auto& c : e) std::fill_n(c, N, 0.f);
        for (int k = 0; k < 4; ++k) { shape(in, out, N, d); fresh = false; }
        for (int c = 0; c < 2; ++c) dc[c] = out[c][N - 1];
        age = settle;
    }

    // N must be a multiple of the group size. d and b are DRIVE 0..1 and BIAS -1..1 at the start and end of the call.
    void run(const float* const* in, float* const* out, int N, float d0, float d1, float b0, float b1) {
        const float gA = driveGain(d0), gB = driveGain(d1);
        const float inv = 1.f / (float) N;
        for (int i = 0; i < N; ++i) {
            const float t = (float) (i + 1) * inv;
            gain[i] = lerp(gA, gB, t); drive[i] = lerp(d0, d1, t); bias[i] = lerp(b0, b1, t);
        }
        if (group == 4) envelope<4>(in, N); else if (group == 2) envelope<2>(in, N); else envelope<1>(in, N);
        shape(in, out, N, d1);
        if (group == 4) removeDc<4>(out, N); else if (group == 2) removeDc<2>(out, N); else removeDc<1>(out, N);
        for (auto& ch : s) for (float& v : ch) flush(v);
        age = std::min(age + N / group, settle);
        fresh = false;
    }

private:
    double rate = 176400, dcSlow = 0, dcFast = 0, dc[2] {};
    int group = 4, settle = 0, age = 0;
    bool fresh = true;
    float attack = 0, release = 0;
    V4 env {};                                                          // peaks: L+, L-, R+, R-
    float body[2] {}, xp[2] {}, up[2] {}, s[2][8] {};
    float gain[kMaxLen], drive[kMaxLen], bias[kMaxLen], e[2][kMaxLen], x[2][kMaxLen + 1], u[2][kMaxLen + 1];

    static double coef(double seconds, double r) { return 1.0 - std::exp(-1.0 / (seconds * r)); }
    float pole(float hz) const { return 1.f - fastExp2(-9.06472028f * hz / (float) rate); }
    float driveGain(float d) const { const auto& r = kDrive[mode]; return fastExp2((r.lo + (r.hi - r.lo) * d) * (1.f / kDbPerLog2)); }

    // Follows the positive and the negative peak and keeps the SMALLER one, linearly interpolated from group to group.
    // Offsets and gates scaled by it can never push a lopsided waveform entirely over to one side.
    template <int G> void envelope(const float* const* in, int N) {
        V4 v = env;
        const V4 a = splat(attack), r = splat(release);
        for (int i = 0; i < N; i += G) {
            V4 pk {};
            for (int j = i; j < i + G; ++j) { const V4 q { in[0][j], -in[0][j], in[1][j], -in[1][j] }; pk = q > pk ? q : pk; }
            v += (pk > v ? a : r) * (pk - v);
            for (int c = 0; c < 2; ++c) {
                const float from = body[c], to = std::min(v[2 * c], v[2 * c + 1]);
                for (int j = 0; j < G; ++j) e[c][i + j] = from + (to - from) * ((float) (j + 1) / (float) G);
                body[c] = to;
            }
        }
        flush(v);
        env = v;
    }
    template <int G> void removeDc(float* const* y, int N) {
        for (int c = 0; c < 2; ++c) {
            double v = dc[c];
            float* o = y[c];
            for (int i = 0; i < N; i += G) {
                float m = 0;
                for (int j = 0; j < G; ++j) m += o[i + j];
                const double next = v + (age + i / G < settle ? dcFast : dcSlow) * ((double) (m * (1.f / (float) G)) - v);
                const float from = (float) v, span = (float) (next - v);
                for (int j = 0; j < G; ++j) o[i + j] -= from + span * ((float) (j + 1) / (float) G);
                v = next;
            }
            flush(v);
            dc[c] = v;
        }
    }

    // Shaper inputs hold the previous sample at [0] and this call at [1..N].
    void link(float (&buf)[2][kMaxLen + 1], float* last, int N) {
        for (int c = 0; c < 2; ++c) { buf[c][0] = fresh ? buf[c][1] : last[c]; last[c] = buf[c][N]; }
    }
    // gain * (in + body * (offs + biasScale * BIAS)) + fixed
    void load(const float* const* in, int N, float offs, float biasScale, float fixed = 0.f) {
        for (int c = 0; c < 2; ++c) {
            const float* v = in[c]; const float* ec = e[c]; float* o = x[c] + 1;
            for (int i = 0; i < N; ++i) o[i] = gain[i] * (v[i] + ec[i] * (offs + biasScale * bias[i])) + fixed;
        }
        link(x, xp, N);
    }
    template <class F> static void each(int N, F&& f) { for (int c = 0; c < 2; ++c) for (int i = 0; i < N; ++i) f(c, i); }
    template <class F> static void mean(const float (&b)[2][kMaxLen + 1], float* const* y, int N, F&& f) {
        for (int c = 0; c < 2; ++c) { const float* q = b[c]; float* o = y[c]; for (int i = 0; i < N; ++i) o[i] = f(q[i + 1], q[i]); }
    }
    // Recursive filters: both channels in one loop so their latencies overlap.
    template <class F> void filters(int N, F&& f) {
        float t[2][8];
        std::memcpy(t, s, sizeof t);
        for (int i = 0; i < N; ++i) { f(0, i, t[0]); f(1, i, t[1]); }
        std::memcpy(s, t, sizeof t);
    }

    void shape(const float* const* in, float* const* y, int N, float d) {
        const auto soft = [](float a, float b) { return meanSoft(a, b); };
        switch (mode) {
            case Tube: {
                // Two triode-like stages: the first sits off centre and its grid shifts with level, Miller loss between them.
                load(in, N, 0.2f, 0.75f, 0.35f);
                const float k = pole(9500.f);
                mean(x, y, N, soft);
                filters(N, [&](int c, int i, float* st) { u[c][i + 1] = onePole(st[0], y[c][i] - 0.33f, k); });
                each(N, [&](int c, int i) { u[c][i + 1] = u[c][i + 1] * (1.f + 1.6f * drive[i]) - 0.2f; });
                link(u, up, N);
                mean(u, y, N, soft);
                break;
            }
            case SoftClip: load(in, N, 0, 0.9f); mean(x, y, N, soft); break;
            case HardClip: load(in, N, 0, 0.9f); mean(x, y, N, [](float a, float b) { return meanClip(a, b, -1.f, 1.f); }); break;
            case Diode1:   load(in, N, 0, 0.9f); mean(x, y, N, [](float a, float b) { return meanRoot(a, b); }); break;
            case Asym:     load(in, N, 0.4f, 0.5f); mean(x, y, N, [](float a, float b) { return meanClip(a, b, -1.f, 0.35f); }); break;
            case Diode2:
                // Series diodes: nothing passes until the signal exceeds a share of its own peak, then it clips.
                load(in, N, 0, 0.6f);
                each(N, [&](int c, int i) {
                    const float a = x[c][i + 1], b = x[c][i], v = gain[i] * e[c][i] * (0.06f + 0.5f * drive[i]);
                    u[c][i + 1] = 1.5f * (0.5f * (a + b) - meanClip(a, b, -v, v));
                });
                link(u, up, N);
                mean(u, y, N, soft);
                break;
            case LinearFold:
                each(N, [&](int c, int i) { x[c][i + 1] = gain[i] * in[c][i] + bias[i]; });
                link(x, xp, N);
                mean(x, y, N, [](float a, float b) { return meanTri(a, b); });
                break;
            case SineFold:
                each(N, [&](int c, int i) { x[c][i + 1] = (1.f / kTwoPi) * gain[i] * in[c][i] + 0.25f * bias[i]; });
                link(x, xp, N);
                mean(x, y, N, [](float a, float b) { return meanSin(a, b); });
                break;
            case ZeroSquare:
                // Towards a square that follows the input level, then past it: the wave itself is subtracted, which leaves the
                // jump at every zero crossing and hollows out the peaks.
                load(in, N, 0, 0.9f);
                each(N, [&](int c, int i) {
                    const float a = x[c][i + 1], b = x[c][i], w = drive[i] * (1.7f - 0.7f * drive[i]);
                    const float clean = 0.5f * (a + b) - 0.9f * e[c][i] * bias[i];
                    y[c][i] = (1.f - 2.f * w) * clean + w * 1.05f * e[c][i] * meanSign(a, b);
                });
                break;
            case Rectify:
                // First half of DRIVE: clean -> full-wave (octave up). Second half rectifies again around the middle (two octaves).
                load(in, N, 0, 0.8f);
                each(N, [&](int c, int i) {
                    const float a = x[c][i + 1], b = x[c][i], w = std::min(1.f, 0.06f + 1.88f * drive[i]);
                    u[c][i + 1] = lerp(0.5f * (a + b), meanAbs(a, b), w);
                });
                link(u, up, N);
                each(N, [&](int c, int i) {
                    const float w = std::max(0.f, 2.f * drive[i] - 1.f), half = e[c][i] * 0.55f;
                    y[c][i] = lerp(u[c][i + 1], 2.f * meanAbs(u[c][i + 1] - half, u[c][i] - half), w);
                });
                break;
            case Tape: {
                // Pre-emphasis -> hysteresis (play operator) -> gentle saturation -> exact de-emphasis -> head bump, top loss.
                constexpr float lift = 1.8f;
                const float kp = pole(2800.f), kt = pole(16000.f - 10500.f * d), deem = 1.f / (1.f + lift * (1.f - kp));
                const float gb = kPi * 75.f / (float) rate, kb = 1.1f, a1 = 1.f / (1.f + gb * (gb + kb)), bump = (0.18f + 0.3f * d) * kb;
                each(N, [&](int c, int i) { x[c][i + 1] = gain[i] * (in[c][i] + 0.6f * e[c][i] * bias[i]); });
                each(N, [&](int c, int i) { u[c][i + 1] = gain[i] * e[c][i] * (0.05f + 0.3f * drive[i]); });
                filters(N, [&](int c, int i, float* st) {
                    const float v = x[c][i + 1], w = u[c][i + 1], hot = v + lift * (v - onePole(st[0], v, kp));
                    st[1] = std::max(hot - w, std::min(hot + w, st[1]));
                    x[c][i + 1] = st[1];
                });
                link(x, xp, N);
                mean(x, y, N, soft);
                filters(N, [&](int c, int i, float* st) {
                    float v = (y[c][i] + lift * (1.f - kp) * st[2]) * deem;
                    onePole(st[2], v, kp);
                    v = onePole(st[6], onePole(st[3], v, kt), kt);
                    const float v1 = a1 * (st[4] + gb * (v - st[5])), v2 = st[5] + gb * v1;
                    st[4] = 2.f * v1 - st[4]; st[5] = 2.f * v2 - st[5];
                    y[c][i] = v + bump * v1;
                });
                break;
            }
            case Fuzz: {
                // Starved two-stage fuzz: gate, saturate off centre, sagging coupling cap, hard clip, scooped tone stack.
                each(N, [&](int c, int i) { x[c][i + 1] = in[c][i] + e[c][i] * (0.18f + 0.7f * bias[i]); });
                link(x, xp, N);
                each(N, [&](int c, int i) {
                    const float a = x[c][i + 1], b = x[c][i], gate = 0.010f - 0.006f * drive[i];
                    u[c][i + 1] = gain[i] * (0.5f * (a + b) - meanClip(a, b, -gate, gate));
                });
                link(u, up, N);
                mean(u, y, N, soft);
                const float kc = pole(140.f), kl = pole(320.f), kh = pole(1700.f), kt = pole(7500.f), km = pole(8000.f);
                filters(N, [&](int c, int i, float* st) { const float v = onePole(st[5], y[c][i], km); x[c][i + 1] = 1.7f * (v - onePole(st[0], v, kc)); });
                for (int c = 0; c < 2; ++c) { x[c][0] = fresh ? x[c][1] : s[c][4]; s[c][4] = x[c][N]; }
                mean(x, y, N, [](float a, float b) { return meanClip(a, b, -0.8f, 1.f); });
                filters(N, [&](int c, int i, float* st) {
                    const float v = y[c][i];
                    y[c][i] = onePole(st[3], onePole(st[1], v, kl) + 0.75f * (v - onePole(st[2], v, kh)), kt);
                });
                break;
            }
            case SineShape:
                // A sine ripple riding on a straight transfer curve: the fundamental stays, glassy sidebands appear on top.
                each(N, [&](int c, int i) { x[c][i + 1] = (0.5f + 6.5f * drive[i] * drive[i]) * in[c][i] + 0.25f * bias[i]; });
                each(N, [&](int c, int i) { u[c][i + 1] = in[c][i]; });
                link(x, xp, N); link(u, up, N);
                each(N, [&](int c, int i) {
                    y[c][i] = 0.5f * (u[c][i + 1] + u[c][i]) + (0.03f + 0.27f * drive[i]) * meanSin(x[c][i + 1], x[c][i]);
                });
                break;
            default: {
                // Exciter: only the top is driven, and only what it generates above the corner is added back.
                const float kh = pole(4200.f * fastExp2(-1.7f * d));
                filters(N, [&](int c, int i, float* st) {
                    float h = in[c][i] - onePole(st[0], in[c][i], kh);
                    x[c][i + 1] = h - onePole(st[1], h, kh);
                });
                each(N, [&](int c, int i) { x[c][i + 1] = gain[i] * x[c][i + 1] + 0.45f + 0.8f * bias[i]; });
                each(N, [&](int c, int i) { u[c][i + 1] = in[c][i]; });
                link(x, xp, N); link(u, up, N);
                mean(x, y, N, soft);
                filters(N, [&](int c, int i, float* st) { x[c][i + 1] = y[c][i] - onePole(st[2], y[c][i], kh); });
                each(N, [&](int c, int i) {
                    y[c][i] = 0.5f * (u[c][i + 1] + u[c][i]) + (0.08f + 1.1f * drive[i]) * e[c][i] * x[c][i + 1];
                });
                break;
            }
        }
    }
};

// Level matching: the loudness change of every mode over DRIVE x BIAS, measured once per process on a saw and a sine at the
// level one synth voice reaches the rack with. Keeping this measured means a retuned shaper cannot drift out of match.
struct Makeup {
    static constexpr int kD = 9, kB = 5;
    float db[kNumModes][kD][kB] {};

    Makeup() {
        constexpr double fs = 24000;
        constexpr int period = 200, warm = 8, measure = 3, block = 100;
        float saw[period], sine[period];
        for (int i = 0; i < period; ++i) {
            saw[i] = 0.4f * (2.f * ((float) i + 0.5f) / (float) period - 1.f);
            sine[i] = 0.4f * std::sin(kTwoPi * 2.f * (float) i / (float) period);
        }
        // +4 dB high shelf, a coarse stand-in for K-weighting
        struct Meter { float s = 0; double sum = 0; void add(float v, bool on) { const float w = v + 0.585f * (v - onePole(s, v, 0.33f)); if (on) sum += (double) w * w; } };
        double ref[2];
        for (int c = 0; c < 2; ++c) {
            Meter m;
            for (int i = 0; i < period * (warm + measure); ++i) m.add((c ? sine : saw)[i % period], i >= period * warm);
            ref[c] = m.sum;
        }
        ShaperCore core;
        core.prepare(fs, 1);
        for (int mode = 0; mode < kNumModes; ++mode)
            for (int di = 0; di < kD; ++di)
                for (int bi = 0; bi < kB; ++bi) {
                    const float d = (float) di / (kD - 1), b = 2.f * (float) bi / (kB - 1) - 1.f;
                    core.reset(mode);
                    Meter m[2];
                    float oL[block], oR[block];
                    float* out[2] { oL, oR };
                    for (int pos = 0; pos < period * (warm + measure); pos += block) {
                        const float* in[2] { saw + pos % period, sine + pos % period };
                        core.run(in, out, block, d, d, b, b);
                        for (int i = 0; i < block; ++i) for (int c = 0; c < 2; ++c) m[c].add(out[c][i], pos >= period * warm);
                    }
                    const double g = 5.0 * (std::log10(ref[0] / std::max(m[0].sum, 1e-9)) + std::log10(ref[1] / std::max(m[1].sum, 1e-9)));
                    db[mode][di][bi] = (float) std::clamp(g, -40.0, 24.0);
                }
    }
    float gain(int mode, float d, float b) const {
        const float x = d * (kD - 1), y = (b + 1.f) * 0.5f * (kB - 1);
        const int i = std::min((int) x, kD - 2), j = std::min((int) y, kB - 2);
        const auto& t = db[mode];
        const float v = lerp(lerp(t[i][j], t[i][j + 1], y - (float) j), lerp(t[i + 1][j], t[i + 1][j + 1], y - (float) j), x - (float) i);
        return fastExp2(v * (1.f / kDbPerLog2));
    }
};
inline const Makeup& makeup() { static const Makeup m; return m; }

} // namespace ichor::drv
