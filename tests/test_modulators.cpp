// Envelope and LFO behaviour: timing, shape, continuity, block-size invariance, phase accuracy, cost.
#include "dsp/Modulators.h"
#include <chrono>
#include <cstdio>
#include <vector>
using namespace ichor;
using namespace ichor::P;

static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static const double kRates[] { 44100, 48000, 96000, 192000 };
using EnvArr = std::array<float, kEnvCount>;
using LfoArr = std::array<float, kLfoCount>;

static EnvArr envP(float d, float a, float h, float dec, float s, float r, float ac = 0, float dc = 0, float rc = 0) {
    return { d, a, h, dec, s, r, ac, dc, rc };
}
static LfoArr lfoP(float hz, int mode, float phase = 0, float rise = 0, float delay = 0, float smooth = 0) {
    return { hz, 0, (float) 9, (float) mode, phase, rise, delay, smooth };
}
static LfoArr syncP(int div, int mode, float phase = 0) { auto p = lfoP(1, mode, phase); p[LfoSync] = 1; p[LfoDiv] = (float) div; return p; }

static float bendRef(float t, float c) { LfoShape s; s.pts = { { 0, 0, c }, { 1, 1, 0 } }; return shapeEval(s, t); }

static double maxStep(const std::vector<float>& v, size_t from = 1) {
    double m = 0;
    for (size_t i = std::max<size_t>(from, 1); i < v.size(); ++i) m = std::max(m, (double) std::abs(v[i] - v[i - 1]));
    return m;
}
static void run(Envelope& e, const EnvArr& p, std::vector<float>& out, int n, int block = kCtl) {
    while (n > 0) {
        const int k = std::min(n, block); const size_t at = out.size();
        out.resize(at + (size_t) k);
        const float r = e.process(p.data(), out.data() + at, k);
        CHECK(r == out.back() && r == e.value(), "return value %g, last sample %g, value() %g", r, out.back(), e.value());
        n -= k;
    }
}

static void envelopeTiming() {
    double worst = 0;
    for (double sr : kRates) {
        // stage() is polled every sample, so boundaries are seen to the sample
        const double secs[5] { 0.013, 0.0271, 0.0077, 0.153, 0.0912 };
        const auto p = envP((float) secs[0], (float) secs[1], (float) secs[2], (float) secs[3], 0.4f, (float) secs[4], 0.3f, -0.6f, -0.5f);
        Envelope e; e.prepare(sr); e.noteOn(true);
        const Envelope::Stage order[] { Envelope::Attack, Envelope::Hold, Envelope::Decay, Envelope::Sustain };
        int i = 0; double due = 0;
        for (int k = 0; k < 4; ++k) {
            due += secs[k] * sr;
            while (e.stage() != order[k] && i < 1000000) { e.process(p.data(), nullptr, 1); ++i; }
            worst = std::max(worst, std::abs(i - due));
            CHECK(std::abs(i - due) <= 1.0, "sr %g stage %d ended at %d, due %.2f", sr, k, i, due);
        }
        CHECK(std::abs(e.value() - 0.4f) < 1e-6f, "sustain level %g", e.value());
        e.noteOff(); i = 0;
        while (e.active() && i < 1000000) { e.process(p.data(), nullptr, 1); ++i; }
        worst = std::max(worst, std::abs(i - secs[4] * sr));
        CHECK(std::abs(i - secs[4] * sr) <= 1.0, "sr %g release %d samples, due %.2f", sr, i, secs[4] * sr);
        CHECK(e.value() == 0.f, "release ends at %g", e.value());
    }
    // the longest stage, where rounding accumulates most
    Envelope e; e.prepare(192000); e.noteOn(true);
    const auto p = envP(0, 20, 0, 20, 0, 20); int calls = 0;
    while (e.stage() != Envelope::Hold && e.stage() != Envelope::Decay && calls < 1000000) { e.process(p.data(), nullptr, kCtl); ++calls; }
    CHECK(std::abs(calls * kCtl - 3840000) <= kCtl, "20 s attack took %d samples", calls * kCtl);
    std::printf("envelope   stage boundaries: worst error %.2f samples (44.1 to 192 kHz)\n", worst);
}

static void envelopeCurves() {
    double worst = 0;
    for (float c : { -1.f, -0.5f, -0.1f, 0.f, 0.1f, 0.5f, 1.f }) {
        const double sr = 48000; const int N = 4800;
        const auto p = envP(0, 0.1f, 0, 0.1f, 0.25f, 0.1f, c, c, c);
        Envelope e; e.prepare(sr); e.noteOn(true);
        std::vector<float> v; run(e, p, v, 2 * N + 100, 29);
        const float held = e.value(); e.noteOff();
        run(e, p, v, N, 32);
        for (int i = 1; i < N; i += 7) {
            const float b = bendRef((float) i / (float) N, c);
            worst = std::max(worst, (double) std::abs(v[(size_t) i - 1] - b));
            worst = std::max(worst, (double) std::abs(v[(size_t) (N + i) - 1] - (1 - 0.75f * b)));
            worst = std::max(worst, (double) std::abs(v[(size_t) (2 * N + 100 + i) - 1] - held * (1 - b)));
        }
    }
    CHECK(worst < 2e-5, "curve deviates from shapeEval by %g", worst);
    std::printf("envelope   curves against shapeEval: worst difference %.1e\n", worst);
}

static void envelopeInvariance() {
    double worst = 0;
    for (const auto& p : { envP(0.001f, 0.002f, 0.0005f, 0.003f, 0.3f, 0.004f, -0.7f, -0.5f, 0.4f), envP(0, 0, 0, 0, 0.5f, 0), envP(0, 0.0301f, 0, 0.2f, 0, 0.07f, 1, -1, -1) }) {
        std::vector<float> ref;
        for (int block : { 1, 3, 7, 16, 31, 32, 0 }) {
            Envelope e; e.prepare(44100); e.noteOn(true);
            std::vector<float> v; Rng rng;
            for (int part = 0; part < 2; ++part) {
                for (int left = 6000; left > 0;) { const int k = std::min(left, block ? block : 1 + (int) (rng.uni() * 31.99f)); run(e, p, v, k, k); left -= k; }
                e.noteOff();
            }
            if (ref.empty()) ref = v;
            for (size_t i = 0; i < v.size(); ++i) worst = std::max(worst, (double) std::abs(v[i] - ref[i]));
            Envelope q; q.prepare(44100); q.noteOn(true);             // out == null must agree
            for (int i = 0; i < 6000; i += 25) { q.process(p.data(), nullptr, 25); CHECK(std::abs(q.value() - ref[(size_t) i + 24]) < 1e-5f, "null out differs at %d: %g %g", i, q.value(), ref[(size_t) i + 24]); }
        }
    }
    CHECK(worst < 1e-5, "block size changes the output by %g", worst);
    std::printf("envelope   block sizes 1..32 and random: worst difference %.1e\n", worst);
}

static void envelopeEdges() {
    for (double sr : kRates) {
        const double ramp = 0.0003 * sr, limit = 1.001 / ramp;
        // everything at zero: a 0.3 ms ramp up, then sustain; 0.3 ms down
        for (float c : { -1.f, 0.f, 1.f }) {
            const auto p = envP(0, 0, 0, 0, 1, 0, c, c, c);
            Envelope e; e.prepare(sr); e.noteOn(true);
            std::vector<float> v { 0.f }; run(e, p, v, 100);
            CHECK(e.stage() == Envelope::Sustain && v.back() == 1.f, "zero stages: stage %d level %g", e.stage(), v.back());
            e.noteOff(); e.noteOff(); run(e, p, v, 100);
            CHECK(! e.active() && v.back() == 0.f, "zero release");
            CHECK(maxStep(v) <= limit, "sr %g curve %g: zero attack/release steps by %g, limit %g", sr, c, maxStep(v), limit);
        }
        // all stages inside one call
        const auto q = envP(0.00002f, 0, 0.00002f, 0, 0.5f, 0);
        Envelope e; e.prepare(sr); e.noteOn(true); std::vector<float> v { 0.f };
        run(e, q, v, 200); CHECK(std::abs(v.back() - 0.5f) < 1e-6f, "short stages reach %g", v.back());
        CHECK(maxStep(v) <= limit, "short stages step by %g", maxStep(v));
    }
    // note-off in every early stage starts from the current level
    const auto p = envP(0.01f, 0.01f, 0.01f, 0.01f, 0.5f, 0.05f, 0.5f, -0.5f, -0.5f);
    for (int at : { 100, 700, 1100, 1500 }) {
        Envelope e; e.prepare(48000); e.noteOn(true); std::vector<float> v { 0.f };
        run(e, p, v, at); const float l = e.value(); e.noteOff(); e.noteOff();
        CHECK(e.stage() == Envelope::Release && e.value() == l, "note-off at %d: stage %d", at, e.stage());
        run(e, p, v, 1000); e.noteOff(); run(e, p, v, 1401);              // a repeated note-off must not restart it
        CHECK(! e.active(), "release from %d still running", at);
        CHECK(maxStep(v) < 0.02, "note-off at %d steps by %g", at, maxStep(v));
    }
    Envelope e; e.prepare(48000); e.noteOff();
    CHECK(! e.active() && e.process(p.data(), nullptr, 32) == 0.f, "note-off while idle");
    e.noteOn(true); e.process(p.data(), nullptr, 32); e.kill();
    CHECK(! e.active() && e.value() == 0.f, "kill");
    // a sustain change just before the decay ends, across every alignment of calls and stage boundary
    const auto d1 = envP(0, 0, 0, 0.01f, 0, 0.1f); auto d2 = d1; d2[EnvSustain] = 1;
    for (int before = 470; before < 500; ++before) for (int block : { 1, 5, 32 }) {
        Envelope g; g.prepare(48000); g.noteOn(true); std::vector<float> v;
        run(g, d1, v, before, 1); v.clear(); run(g, d2, v, 1000, block);
        bool rising = true; for (size_t i = 60; i < v.size(); ++i) rising &= v[i] >= v[i - 1];
        CHECK(rising && maxStep(v) < 0.02 && v.back() > 0.999f, "sustain change at %d, calls of %d: step %g, end %g", before, block, maxStep(v), v.back());
    }
    // the same with a decay that ends exactly on a call boundary: 32 samples each for attack and decay
    auto x1 = envP(0, 1.f / 2048, 0, 1.f / 2048, 0, 0.1f); auto x2 = x1; x2[EnvSustain] = 1;
    Envelope g; g.prepare(65536); g.noteOn(true); std::vector<float> v;
    run(g, x1, v, 32); run(g, x1, v, 16); run(g, x2, v, 16); CHECK(g.stage() == Envelope::Sustain, "exact decay end: stage %d", g.stage());
    const size_t end = v.size(); run(g, x2, v, 64); CHECK(v[end] > v[end - 1], "sustain glide restarts at the end of the decay: %g then %g", v[end - 1], v[end]);
}

static void envelopeContinuity() {
    // retrigger at every stage
    double worst = 0;
    for (double sr : kRates) {
        const auto p = envP(0, 0.005f, 0.002f, 0.05f, 0.6f, 0.1f, -0.5f, -0.5f, -0.5f);
        for (int at = 1; at < (int) (0.08 * sr); at += 97) for (bool off : { false, true }) {
            Envelope e; e.prepare(sr); e.noteOn(true); std::vector<float> v { 0.f };
            run(e, p, v, at); if (off) { e.noteOff(); run(e, p, v, (int) (0.02 * sr)); }
            e.noteOn(false); run(e, p, v, (int) (0.02 * sr));
            worst = std::max(worst, maxStep(v) * sr / 44100);
        }
    }
    CHECK(worst < 0.021, "retrigger steps by %g", worst);
    std::printf("envelope   retrigger anywhere: largest step %.4f per sample at 44.1k (its own 5 ms attack: %.4f)\n", worst, 4 / (1 - std::exp(-4.0)) / 220.5);

    // every parameter thrown around at random between calls, with random notes
    for (double sr : kRates) {
        Envelope e; e.prepare(sr); Rng r; r.seed(77); std::vector<float> v { 0.f };
        EnvArr p = envP(0, 0.01f, 0, 0.1f, 0.5f, 0.1f);
        for (int i = 0; i < 200000; ++i) {
            if (r.uni() < 0.2f) for (int k = 0; k < kEnvCount; ++k) if (r.uni() < 0.4f) {
                const float u = r.uni() < 0.3f ? std::round(r.uni()) : r.uni();
                p[(size_t) k] = k == EnvSustain ? u : (k >= EnvACurve ? u * 2 - 1 : (r.uni() < 0.2f ? 20.f : 0.05f) * u * u * u * u);
            }
            if (r.uni() < 0.03f) e.noteOn(false);
            if (r.uni() < 0.03f) e.noteOff();
            const int n = 1 + (int) (r.uni() * 31.99f); float buf[kCtl];
            e.process(p.data(), buf, n); v.insert(v.end(), buf, buf + n);
            CHECK(e.stageProgress() >= 0.f && e.stageProgress() <= 1.f, "progress %g", e.stageProgress());
            if (v.size() > 1u << 16) { for (float x : v) CHECK(x >= 0.f && x <= 1.f, "out of range %g", x);
                const double m = maxStep(v); CHECK(m < 1.0 / (0.0003 * sr) + 1.0 / (0.002 * sr) + 1e-4, "sr %g random modulation steps by %g", sr, m);
                worst = std::max(worst, m * sr / 44100); v.erase(v.begin(), v.end() - 1); }
        }
    }
    std::printf("envelope   random parameter jumps: largest step %.4f per sample at 44.1k (0.3 ms ramp: %.4f)\n", worst, 1 / 13.23);

    // sustain jump while held, and progress kept when the time changes half way
    Envelope e; e.prepare(48000); e.noteOn(true); auto p = envP(0, 0, 0, 0, 0, 1); std::vector<float> v;
    run(e, p, v, 200); p[EnvSustain] = 1; v.clear(); run(e, p, v, 2000);
    CHECK(maxStep(v) < 0.0106 && v.back() == 1.f, "sustain jump: step %g, end %g", maxStep(v), v.back());
    p = envP(0, 1, 0, 1, 0, 1); e.noteOn(true);
    for (int i = 0; i < 24000; i += 32) e.process(p.data(), nullptr, 32);
    CHECK(std::abs(e.stageProgress() - 0.5f) < 1e-4f && std::abs(e.value() - 0.5f) < 1e-4f, "half way %g", e.value());
    p[EnvAttack] = 0.1f; int n = 0; while (e.stage() == Envelope::Attack) { e.process(p.data(), nullptr, 1); ++n; }
    CHECK(std::abs(n - 2400) <= 1, "after 1 s -> 0.1 s the second half took %d samples, due 2400", n);

    EnvArr bad; bad.fill(NAN); e.noteOn(true); float buf[kCtl];
    for (int i = 0; i < 50; ++i) { e.process(bad.data(), buf, 32); for (float x : buf) CHECK(std::isfinite(x), "NaN parameters leak"); }
    bad.fill(1e30f); e.noteOn(false); for (int i = 0; i < 50; ++i) CHECK(std::isfinite(e.process(bad.data(), buf, 32)), "huge parameters leak");
}

// ---------------------------------------------------------------- LFO

static LfoTable table(const char* n) { LfoTable t; t.bake(LfoShape::named(n)); return t; }

static void lfoFrequency() {
    const auto saw = table("sawup"); double worst = 0;
    const auto wraps = [](Lfo& l, const LfoArr& p, const LfoTable& s, const Transport& t, GlobalLfoPhase* g, double sr, double secs, int n) {
        // Unwrapped phase over the whole run. Rates stay below half a cycle per call.
        double turns = 0, last = 0; const auto calls = (int64_t) (secs * sr / n);
        for (int64_t i = 0; i <= calls; ++i) {
            const float f = g ? g->process(p.data(), t, n) : 0.f; l.process(p.data(), s, t, f, n);
            const double ph = l.phase(); if (i) { double d = ph - last; d -= std::floor(d); turns += d; } last = ph;
        }
        return turns / ((double) calls * n / sr);
    };
    for (double sr : { 44100.0, 192000.0 }) for (int n : { 1, 13, 32 }) for (float hz : { 0.01f, 0.37f, 5.f, 100.f }) {
        const double secs = hz < 0.1f ? 60 : 10;
        for (int mode : { LfoFree, LfoTrigger }) {
            const auto p = lfoP(hz, mode); Lfo l; l.prepare(sr); l.noteOn(p.data()); GlobalLfoPhase g; g.prepare(sr);
            const double f = wraps(l, p, saw, {}, mode == LfoFree ? &g : nullptr, sr, secs, n);
            worst = std::max(worst, std::abs(f / hz - 1)); CHECK(std::abs(f / hz - 1) < 2e-6 + 1e-6 / (secs * hz), "%g Hz mode %d n %d runs at %.8g", hz, mode, n, f);
        }
    }
    for (int d = 0; d < (int) divisionNames().size(); ++d) for (double bpm : { 40.0, 300.0 }) {
        const double hz = bpm / 60.0 / (std::round(divisionBeats(d) * 48.0) / 48.0);
        const auto p = syncP(d, LfoTrigger); Lfo l; l.prepare(48000); l.noteOn(p.data()); Transport t; t.bpm = bpm;
        const double f = wraps(l, p, saw, t, nullptr, 48000, 30, 32);
        worst = std::max(worst, std::abs(f / hz - 1)); CHECK(std::abs(f / hz - 1) < 1e-6, "%s at %g bpm runs at %.8g, due %.8g", divisionNames()[(size_t) d].c_str(), bpm, f, hz);
    }
    std::printf("lfo        frequency, all modes, 0.01 to 100 Hz and all divisions at 40/300 bpm: worst relative error %.1e\n", worst);

    // One-Shot: one pass in 1/rate seconds, then the last value forever
    for (float phase : { 0.f, 0.25f, 1.f }) {
        const auto p = lfoP(2, LfoOneShot, phase); Lfo l; l.prepare(48000); l.noteOn(p.data()); float prev = -1;
        for (int i = 0; i < 48000; i += 32) {
            const float v = l.process(p.data(), saw, {}, 0.3f, 32), due = std::min(1.f, phase + (float) i / 24000.f);
            CHECK(std::abs(v - due) < 1e-4f && v >= prev, "one-shot at %d: %g, due %g", i, v, due); prev = v;
        }
        CHECK(prev == 1.f, "one-shot holds %g", prev);
        l.noteOn(p.data()); CHECK(std::abs(l.process(p.data(), saw, {}, 0, 32) - phase) < 1e-6f, "one-shot restart");
    }
}

static void lfoLock() {
    // ten minutes against the song position, in the voice (Trigger) and in the global phase
    double worst = 0, worstTrig = 0;
    for (int d : { 0, 5, 8, 9, 11, 14, 17, 19, 20 }) for (double bpm : { 127.3, 300.0 }) {
        const double sr = 44100, beats = std::round(divisionBeats(d) * 48.0) / 48.0, perSample = bpm / 60 / sr;
        const auto p = syncP(d, LfoTrigger); const auto tab = table("sawup");
        GlobalLfoPhase g; g.prepare(sr); Lfo l; l.prepare(sr); l.noteOn(p.data());
        for (int64_t s = 0; s < (int64_t) (600 * sr); s += 32) {
            const Transport t { bpm, (double) s * perSample, true };
            double due = (double) s * perSample / beats; due -= std::floor(due);
            const auto dist = [&](double a) { const double x = std::abs(a - due); return std::min(x, 1 - x); };
            worst = std::max(worst, dist(g.process(p.data(), t, 32)));
            l.process(p.data(), tab, t, 0, 32); worstTrig = std::max(worstTrig, dist(l.phase()));
        }
    }
    CHECK(worst < 1e-6 && worstTrig < 1e-6, "phase drift after 10 min: free %g, trigger %g cycles", worst, worstTrig);
    std::printf("lfo        10 minutes synced: worst phase error %.1e (Free), %.1e (Trigger) cycles\n", worst, worstTrig);

    // stop: carries on without a jump. start, loop, negative position, tempo change: follows the song
    const auto p = syncP(9, LfoFree); GlobalLfoPhase g; g.prepare(48000); const double inc = 32 * 2.0 / 48000;
    double ppq = 5.0; float last = 0;
    for (int i = 0; i < 500; ++i, ppq += inc) last = g.process(p.data(), { 120, ppq, true }, 32);
    for (int i = 0; i < 2000; ++i) { const float v = g.process(p.data(), { 120, ppq, false }, 32); double d = v - last; d -= std::floor(d);
        CHECK(std::abs(d - inc) < 1e-6, "stopping the transport moves the phase by %g", d); last = v; }
    CHECK(std::abs(g.process(p.data(), { 120, 8.25, true }, 32) - 0.25f) < 1e-6f, "start does not lock");
    CHECK(std::abs(g.process(p.data(), { 120, 4.75, true }, 32) - 0.75f) < 1e-6f, "loop jump");
    CHECK(std::abs(g.process(p.data(), { 90, -0.25, true }, 32) - 0.75f) < 1e-6f, "negative position");
    last = g.process(p.data(), { 90, 0.0, true }, 32);
    for (int i = 1; i < 10; ++i) CHECK(std::abs(g.process(p.data(), { 120, 0.0, true }, 32) - (float) (32 * 1.5 / 48000 + (i - 1) * inc)) < 1e-6f, "stuck position freezes the phase");
    for (double bad : { (double) NAN, (double) INFINITY, 1e300 }) for (double bpm : { 120.0, 0.0, -5.0, (double) NAN, (double) INFINITY }) {
        const float v = g.process(p.data(), { bpm, bad, true }, 32); CHECK(v >= 0 && v < 1, "bad transport gives %g", v); }
}

static void lfoShaping() {
    const double sr = 48000; const auto sq = table("square"), saw = table("sawup"), tri = table("triangle");
    // PHASE offsets every mode
    for (int mode : { LfoFree, LfoTrigger, LfoOneShot }) { const auto p = lfoP(1, mode, 0.3f); Lfo l; l.prepare(sr); l.noteOn(p.data());
        const float v = l.process(p.data(), saw, {}, 0.2f, 32); CHECK(std::abs(v - (mode == LfoFree ? 0.5f : 0.3f)) < 1e-5f, "phase offset in mode %d gives %g", mode, v); }
    // Trigger restarts; Free ignores the note
    { const auto p = syncP(9, LfoTrigger); Lfo l; l.prepare(sr); l.noteOn(p.data()); for (int i = 0; i < 77; ++i) l.process(p.data(), saw, {}, 0, 32);
      l.noteOn(p.data()); CHECK(l.process(p.data(), saw, { 120, 3.7, true }, 0.6f, 32) == 0.f, "synced trigger does not restart"); }
    // DELAY is silent, the shape starts when it ends, RISE is a straight scale
    for (int mode : { LfoTrigger, LfoOneShot }) for (int n : { 1, 11, 32 }) {
        const auto p = lfoP(1, mode, 0, 0.2f, 0.1f); Lfo l; l.prepare(sr); l.noteOn(p.data()); double worst = 0;
        for (int i = 0; i < 40000; i += n) { const double t = i / sr - 0.1, due = t <= 0 ? 0 : std::min(1.0, t / 0.2) * t;
            const float v = l.process(p.data(), saw, {}, 0, n); worst = std::max(worst, std::abs(v - due)); if (t < -1e-6) CHECK(v == 0.f, "delay leaks %g", v); }
        CHECK(worst < 1e-4, "delay/rise off by %g, n %d", worst, n);
    }
    // rate modulation never jumps the phase
    { Rng r; Lfo l; l.prepare(sr); auto p = lfoP(1, LfoTrigger); l.noteOn(p.data()); double last = 0; float hz = 1, was = 1;
      for (int i = 0; i < 20000; ++i) { l.process(p.data(), saw, {}, 0, 32); double d = l.phase() - last; d -= std::floor(d); if (i) CHECK(std::abs(d - was * 32 / sr) < 1e-5, "rate change jumps by %g", d);
          last = l.phase(); was = hz; hz = r.uni() < 0.5f ? 0.01f : 100.f * r.uni(); p[LfoRate] = hz; } }

    // SMOOTH: 0 is transparent; the 10..90 % time of a step grows evenly
    { Lfo a; a.prepare(sr); auto p = lfoP(3, LfoTrigger); a.noteOn(p.data()); int k = 0;
      for (int i = 0; i < 4000; ++i) { const float v = a.process(p.data(), sq, {}, 0, 32); if (v != sq.at(a.phase())) ++k; } CHECK(k == 0, "smooth 0 is not transparent"); }
    std::printf("lfo        smooth, 10-90%% time of a hard step:");
    double prev = 0;
    for (float s : { 0.1f, 0.25f, 0.5f, 0.75f, 1.f }) {
        double at[2] {}; double sizes[2] {};
        for (int pass = 0; pass < 2; ++pass) { const int n = pass ? 32 : 1; const auto p = lfoP(1, LfoOneShot, 0, 0, 0, s); Lfo l; l.prepare(sr); l.noteOn(p.data()); double lo = 0, hi = 0; float last = 1, big = 0;
            for (int i = 0; i < 4 * 48000; i += n) { const float v = l.process(p.data(), sq, {}, 0, n); big = std::max(big, std::abs(v - last)); last = v;
                if (v <= 0.9f && hi == 0) hi = i / sr; if (v <= 0.1f && lo == 0) lo = i / sr; }
            at[pass] = lo - hi; sizes[pass] = big; }
        std::printf("  %.2f: %.1f ms", s, at[0] * 1000);
        CHECK(at[0] > prev * 1.5, "smooth %g is not slower", s); prev = at[0];
        CHECK(std::abs(at[1] - at[0]) < 0.0015 + 0.02 * at[0], "smooth %g depends on call size: %g %g", s, at[0], at[1]);
        CHECK(s < 0.25f || sizes[1] < 0.2, "smooth %g still steps by %g", s, sizes[1]);
    }
    std::printf("\n");
    // a new note must not slew from the old one; a Free LFO under a mono retrigger must not tick
    { const auto p = lfoP(1, LfoTrigger, 0, 0, 0, 1); Lfo l; l.prepare(sr); l.noteOn(p.data()); for (int i = 0; i < 1000; ++i) l.process(p.data(), sq, {}, 0, 32);
      l.noteOn(p.data()); CHECK(l.process(p.data(), sq, {}, 0, 32) == 1.f, "note starts from a stale smoother"); }
    { const auto p = lfoP(4, LfoFree, 0, 0, 0, 0.5f); GlobalLfoPhase g; g.prepare(sr); Lfo a, b; a.prepare(sr); b.prepare(sr); a.noteOn(p.data()); b.noteOn(p.data());
      for (int i = 0; i < 3000; ++i) { const float f = g.process(p.data(), {}, 32); if (i % 41 == 40) b.noteOn(p.data());
          CHECK(a.process(p.data(), sq, {}, f, 32) == b.process(p.data(), sq, {}, f, 32), "free LFO ticks on retrigger at %d", i); } }

    // anything goes
    Rng r; Lfo l; l.prepare(44100); GlobalLfoPhase g; g.prepare(44100); LfoArr p = lfoP(1, 0);
    for (int i = 0; i < 300000; ++i) {
        for (int k = 0; k < kLfoCount; ++k) if (r.uni() < 0.05f) { const auto& d = paramDef(lfo(0, k)); p[(size_t) k] = r.uni() < 0.3f ? (r.uni() < 0.5f ? d.min : d.max) : toPlain(lfo(0, k), r.uni()); }
        if (r.uni() < 0.02f) l.noteOn(p.data());
        const Transport t { r.uni() * 400, r.bi() * 1e4, r.uni() < 0.5f }; const int n = 1 + (int) (r.uni() * 31.99f);
        const float v = l.process(p.data(), tri, t, g.process(p.data(), t, n), n);
        CHECK(v >= 0 && v <= 1 && l.phase() >= 0 && l.phase() <= 1, "random parameters give %g at phase %g", v, l.phase());
    }
    p.fill(NAN); l.noteOn(p.data()); for (int i = 0; i < 9; ++i) CHECK(std::isfinite(l.process(p.data(), tri, {}, NAN, 32)), "NaN leaks");
}

static void cost() {
    using clk = std::chrono::steady_clock; float buf[kCtl]; volatile float sink = 0;
    const auto time = [&](auto&& f, int calls) { double best = 1e9; for (int r = 0; r < 5; ++r) { const auto a = clk::now(); for (int i = 0; i < calls; ++i) f(i); best = std::min(best, std::chrono::duration<double, std::nano>(clk::now() - a).count() / calls); } return best; };
    Envelope e; e.prepare(48000); const auto p = envP(0, 20, 0, 20, 0.5f, 20, 0.5f, -0.5f, -0.5f); auto q = p;
    e.noteOn(true); const double ramp = time([&](int) { e.process(p.data(), buf, 32); sink = buf[31]; }, 4000);
    e.noteOn(true); const double nul = time([&](int) { sink = e.process(p.data(), nullptr, 32); }, 4000);
    e.noteOn(true); auto z = p; z[EnvAttack] = 0; for (int i = 0; i < 9; ++i) e.process(z.data(), buf, 32);
    const double moving = time([&](int i) { q[EnvSustain] = (float) (i & 1); e.process(q.data(), buf, 32); sink = buf[31]; }, 4000);
    z[EnvDecay] = 0; e.noteOn(true); for (int i = 0; i < 9; ++i) e.process(z.data(), buf, 32);
    const double held = time([&](int) { e.process(z.data(), buf, 32); sink = buf[31]; }, 4000);
    const auto tab = table("sine"); const auto lp = lfoP(3, LfoTrigger, 0, 1, 0, 0.5f); Lfo l; l.prepare(48000); l.noteOn(lp.data());
    const double lf = time([&](int) { sink = l.process(lp.data(), tab, {}, 0, 32); }, 40000);
    std::printf("cost       envelope %.2f ns/sample in a curved stage, %.2f with sustain gliding in decay, %.2f sustaining; %.0f ns per call without out; lfo %.0f ns per call\n",
                ramp / 32, moving / 32, held / 32, nul, lf);
#ifdef __OPTIMIZE__
    CHECK(ramp / 32 < 4.0, "envelope costs %.2f ns/sample", ramp / 32);      // goal is 2 on Apple silicon; slack for loaded machines
#endif
}

int main() {
    envelopeTiming(); envelopeCurves(); envelopeInvariance(); envelopeEdges(); envelopeContinuity();
    lfoFrequency(); lfoLock(); lfoShaping(); cost();
    std::printf(fails ? "%d FAILURES\n" : "all modulator tests passed\n", fails);
    return fails ? 1 : 0;
}
