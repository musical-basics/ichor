// Whole-engine behaviour: notes, voices, modulation reach, robustness, speed.
#include "dsp/Engine.h"
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>
using namespace ichor;
static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct Rig {
    std::unique_ptr<Engine> e = std::make_unique<Engine>(); std::unique_ptr<EventList> ev = std::make_unique<EventList>();
    std::vector<float> l, r; Transport t; double sr;
    explicit Rig(double rate = 48000) : sr(rate) { e->prepare(rate); }
    Rig& note(int n, float v = 0.8f, int at = 0) { ev->push({ at, NoteEvent::On, n, v }); return *this; }
    Rig& off(int n, int at = 0) { ev->push({ at, NoteEvent::Off, n, 0 }); return *this; }
    void run(double seconds, int block = 256) {
        l.clear(); r.clear(); int left = (int) (seconds * sr); std::vector<float> a((size_t) block), b((size_t) block);
        while (left > 0) { const int n = std::min(block, left); e->process(a.data(), b.data(), n, *ev, t); ev->clear(); l.insert(l.end(), a.begin(), a.begin() + n); r.insert(r.end(), b.begin(), b.begin() + n); t.ppq += n * t.bpm / (60 * sr); left -= n; }
    }
    double rms() const { double s = 0; for (float x : l) s += x * x; return std::sqrt(s / (double) l.size()); }
    float peak() const { float p = 0; for (float x : l) p = std::max(p, std::abs(x)); for (float x : r) p = std::max(p, std::abs(x)); return p; }
    double pitch() const {      // autocorrelation with parabolic peak
        const int n = (int) l.size() / 2; double best = 0; int lag = 0; std::vector<double> c((size_t) (sr / 30));
        for (int k = (int) (sr / 2000); k < (int) c.size(); ++k) { double s = 0; for (int i = 0; i < n; i += 3) s += l[(size_t) i] * l[(size_t) (i + k)]; c[(size_t) k] = s; best = std::max(best, s); }
        for (int k = (int) (sr / 2000) + 1; k + 1 < (int) c.size(); ++k) if (c[(size_t) k] > 0.93 * best && c[(size_t) k] >= c[(size_t) k - 1] && c[(size_t) k] >= c[(size_t) k + 1]) { lag = k; break; }
        if (lag == 0) return 0;
        const double a = c[(size_t) lag - 1], b = c[(size_t) lag], d = c[(size_t) lag + 1];
        return sr / (lag + 0.5 * (a - d) / (a - 2 * b + d));
    }
};
static void set(Patch& p, const char* id, float v) { const int i = paramIndex(id); CHECK(i >= 0, "no param %s", id); if (i >= 0) p.values[(size_t) i] = v; }

int main() {
    { Rig r; r.run(0.2); CHECK(r.peak() < 1e-6f, "idle engine is not silent: %g", r.peak()); }
    for (double sr : { 44100., 96000. }) {
        Rig r(sr); r.note(69).run(1); CHECK(r.peak() > 0.05f, "init patch too quiet %f", r.peak());
        CHECK(std::abs(1200 * std::log2(r.pitch() / 440)) < 3, "A4 at %.0f is %.2f Hz", sr, r.pitch());
        r.off(69).run(0.5); r.run(0.2); CHECK(r.peak() < 1e-4f, "stuck after note off: %g", r.peak()); CHECK(r.e->ui.voices == 0, "voice not freed");
    }
    { Rig r; Patch p; set(p, "global.polyphony", 4); r.e->loadPatch(p); for (int i = 0; i < 9; ++i) r.note(40 + i); r.run(0.1); CHECK(r.e->ui.voices == 4, "polyphony %d", r.e->ui.voices.load()); }
    { Rig r; Patch p; set(p, "global.mode", VmMono); r.e->loadPatch(p); r.run(0.05); r.note(57).run(0.3); r.note(69).run(0.4); CHECK(r.e->ui.voices == 1, "mono voices"); CHECK(std::abs(r.pitch() - 440) < 2, "mono pitch %f", r.pitch());
      r.off(69).run(0.4); CHECK(std::abs(r.pitch() - 220) < 1.5, "mono returns to held key %f", r.pitch()); r.off(57).run(0.5); r.run(0.1); CHECK(r.peak() < 1e-4f, "mono stuck"); }
    { Rig r; Patch p; set(p, "global.mode", VmLegato); set(p, "global.glide", 0.2f); r.e->loadPatch(p); r.run(0.05); r.note(57).run(0.3); r.note(69).run(0.05); CHECK(r.pitch() < 435, "no glide"); r.run(0.2); r.run(0.4); CHECK(std::abs(r.pitch() - 440) < 2, "glide end %f", r.pitch()); }
    { Rig r; r.ev->push({ 0, NoteEvent::Sustain, 0, 1 }); r.note(60).run(0.2); r.off(60).run(0.5); CHECK(r.peak() > 0.05f, "sustain pedal"); r.ev->push({ 0, NoteEvent::Sustain, 0, 0 }); r.run(0.5); r.run(0.1); CHECK(r.peak() < 1e-4f, "pedal up"); }
    { Rig r; Patch p; set(p, "arp.on", 1); set(p, "arp.gate", 0.3f); r.e->loadPatch(p); r.run(0.05); r.ev->push({ 0, NoteEvent::Sustain, 0, 1 }); r.note(60).note(64).note(67).run(1.5);
      CHECK(r.e->ui.voices <= 2, "pedal piles up arp notes: %d voices", r.e->ui.voices.load()); r.off(60).off(64).off(67).run(0.4); r.run(0.1); CHECK(r.peak() < 1e-4f, "arp stuck under pedal"); }
    { // Host stopped: a held arp chord must sound the same as from the top of a playing song, whenever the key is pressed.
      auto phaseAfter = [](bool playing) { Rig r; Patch p; set(p, "arp.on", 1); set(p, "lfo1.mode", LfoFree); set(p, "lfo1.div", 3); r.e->loadPatch(p); r.t.playing = playing; if (! playing) r.run(0.733);
          r.t.ppq = 0; r.note(60, 0.8f, playing ? 0 : 100).run(0.9); return r.e->ui.lfoPhase[0].load(); };
      const float a = phaseAfter(true), b = phaseAfter(false); CHECK(std::abs(a - b) < 0.004f, "stopped arp: LFO phase %f, playing %f", b, a); }
    for (const char* dest : { "osc1.pitch", "global.pitch" }) {      // smooth, not snapped: a macro parked between semitones stays there
        Rig r; Patch p; p.routes[0] = { SrcMacro1, paramIndex(dest), SrcNone, false }; p.values[(size_t) P::amt(0)] = 0.125f; p.values[(size_t) P::macro(0)] = 0.625f;
        r.e->loadPatch(p); r.note(57).run(0.1); r.run(0.5); CHECK(std::abs(1200 * std::log2(r.pitch() / 220) - 750) < 3, "%s: %.1f cents, want 750", dest, 1200 * std::log2(r.pitch() / 220)); }
    { Rig r; r.ev->push({ 0, NoteEvent::PitchBend, 0, 1 }); r.note(69).run(0.1); r.run(0.5); CHECK(std::abs(r.pitch() - 493.88) < 2, "bend %f", r.pitch()); }

    // Routes that control other routes, in both slot orders: the cutoff must end up where the whole chain puts it.
    {
        struct R { int src, dest; float amount; };      // dest < 0: amount of the route -dest in this list (1-based)
        struct C { const char* name; std::vector<R> routes; std::vector<float> macros; float want; };
        const int cut = P::osc(0, P::OscCutoff);
        const C cases[] {
            { "amount of an amount",          { { SrcMacro1, -2, 0.5f }, { SrcMacro2, -3, 0 }, { SrcMacro3, cut, 0 } }, { 1, 0.25f, 1 }, 0.5f },
            { "amount brought down to 0",     { { SrcMacro1, -2, -0.25f }, { SrcMacro2, -3, 0.5f }, { SrcMacro3, cut, 0.2f } }, { 1, 1, 1 }, 0.2f },
            { "amount of a route to a macro", { { SrcMacro1, -2, 0.25f }, { SrcMacro2, P::macro(2), 0 }, { SrcMacro3, cut, 0.4f } }, { 1, 1, 0 }, 0.2f },
            { "macro to macro to macro",      { { SrcMacro1, P::macro(1), 1 }, { SrcMacro2, P::macro(2), 1 }, { SrcMacro3, cut, 0.4f } }, { 0.5f, 0, 0 }, 0.2f },
            { "macro to amount",              { { SrcMacro1, P::macro(1), 1 }, { SrcMacro2, -3, 0.5f }, { SrcMacro3, cut, 0 } }, { 0.5f, 0, 1 }, 0.5f },
        };
        for (auto& c : cases) for (const bool reversed : { false, true }) {
            Rig r; Patch p; const int n = (int) c.routes.size(); auto slot = [&](int i) { return reversed ? n - 1 - i : i; };
            for (int i = 0; i < n; ++i) { const auto& q = c.routes[(size_t) i]; p.routes[(size_t) slot(i)] = { q.src, q.dest < 0 ? P::amt(slot(-q.dest - 1)) : q.dest, SrcNone, false }; p.values[(size_t) P::amt(slot(i))] = q.amount; }
            for (size_t i = 0; i < c.macros.size(); ++i) p.values[(size_t) P::macro((int) i)] = c.macros[i];
            p.values[(size_t) cut] = 200; r.e->loadPatch(p); r.note(60).run(0.2);
            const float got = r.e->ui.modOffset[(size_t) cut].load(); CHECK(std::abs(got - c.want) < 0.005f, "%s%s: cutoff moved %.3f, want %.3f", c.name, reversed ? " (reversed slots)" : "", got, c.want);
        }
        // Routes that control each other cannot settle, but must stay in range and keep running.
        Rig r; Patch p; p.routes[0] = { SrcLfo1, P::amt(1), SrcMacro1, true }; p.routes[1] = { SrcMacro2, P::amt(0), SrcNone, true }; p.routes[2] = { SrcMacro1, P::macro(1), SrcNone, true }; p.routes[3] = { SrcMacro2, P::macro(0), SrcNone, true }; p.routes[4] = { SrcMacro1, cut, SrcNone, true };
        for (int i = 0; i < 5; ++i) p.values[(size_t) P::amt(i)] = i & 1 ? -1.f : 1.f;
        r.e->loadPatch(p); r.note(60).run(0.5); CHECK(std::isfinite(r.peak()) && r.peak() < 4, "feedback between routes: peak %f", r.peak());
    }

    // Every continuous destination responds to a macro through the matrix.
    for (int d = 0; d < kNumParams; ++d) {
        if (! paramDef(d).modulatable) continue;
        Rig r; Patch p; p.routes[31] = { SrcMacro8, d, SrcNone, false }; p.values[(size_t) P::amt(31)] = defaultNorm(d) > 0.5f ? -0.4f : 0.4f; p.values[(size_t) P::macro(7)] = 1;
        if (d == P::macro(7) || d == P::amt(31)) continue;
        r.e->loadPatch(p); r.note(60).run(0.02); r.run(0.02);
        CHECK(std::abs(r.e->ui.modOffset[(size_t) d].load()) > 0.3f, "destination %s not reached", paramDef(d).id.c_str());
    }

    // Randomised abuse: every parameter, structure swaps from another thread, odd block sizes.
    std::vector<std::thread> pool;
    std::atomic<int> bad { 0 };
    for (uint32_t seed = 1; seed <= 8; ++seed) pool.emplace_back([seed, &bad] {
        Rig r(seed % 2 ? 44100 : 96000); Rng g; g.seed(seed * 977u);
        std::atomic<bool> stop { false };
        std::thread ui([&] { Rng u; u.seed(seed + 5000u); while (! stop) { Patch p; for (int k = 0; k < kNumModSlots; ++k) { int d = (int) (u.uni() * (kNumParams - 1)); if (paramDef(d).modulatable) p.routes[(size_t) k] = { (int) (u.uni() * (kNumSources - 1)), d, (int) (u.uni() * 40) < 28 ? SrcNone : SrcLfo2, u.uni() > .5f }; }
            for (int i = 0; i < P::kNumFx; ++i) std::swap(p.fxOrder[(size_t) i], p.fxOrder[(size_t) (u.uni() * (float) P::kNumFx) % P::kNumFx]); r.e->setStructure(p); WavetableBank::instance().buildWanted(); std::this_thread::sleep_for(std::chrono::milliseconds(3)); } });
        for (int step = 0; step < 220; ++step) {
            for (int k = 0; k < 40; ++k) r.e->setParamNorm((int) (g.uni() * (float) kNumParams) % kNumParams, g.uni());
            r.e->setParamNorm(P::glo(P::GloVolume), 0.75f);
            const bool limited = seed <= 5;            // with the limiter off, stacked gain stages may legitimately get loud
            r.e->setParamNorm(P::glo(P::GloLimiter), limited ? 1.f : 0.f);
            for (int k = 0; k < 3; ++k) r.ev->push({ k * 3, g.uni() > .45f ? NoteEvent::On : NoteEvent::Off, 24 + (int) (g.uni() * 80), 0.1f + 0.9f * g.uni() });
            r.t.bpm = 40 + 200 * g.uni(); r.t.playing = g.uni() > .4f;
            r.run(0.02, 1 + (int) (g.uni() * 700));
            for (size_t i = 0; i < r.l.size(); ++i) if (! std::isfinite(r.l[i] + r.r[i]) || (limited && step > 0 && std::max(std::abs(r.l[i]), std::abs(r.r[i])) > 1.f)) { ++bad; std::printf("FAIL fuzz seed %u step %d value %g\n", seed, step, r.l[i]); stop = true; ui.join(); return; }
        }
        r.ev->push({ 0, NoteEvent::AllOff, 0, 0 }); r.e->setParamNorm(P::arp(P::ArpOn), 0);
        r.run(0.1); stop = true; ui.join();
    });
    for (auto& t : pool) t.join();
    fails += bad;

    { Rig r; Patch p; for (const char* o : { "osc1", "osc2", "osc3" }) { const std::string s(o); set(p, (s + ".on").c_str(), 1); set(p, (s + ".unison").c_str(), 7); set(p, (s + ".filter").c_str(), 1); set(p, (s + ".cutoff").c_str(), 3000); }
      set(p, "filter.on", 1); set(p, "filter.cutoff", 4000); set(p, "fx.reverb.on", 1); set(p, "fx.delay.on", 1); set(p, "fx.chorus.on", 1); r.e->loadPatch(p); for (int i = 0; i < 8; ++i) r.note(48 + 3 * i);
      const auto t0 = std::chrono::steady_clock::now(); r.run(2, 128); std::printf("heavy patch (8 voices x 3 osc x 7 unison, 4 filters each, 3 FX): %.1f%% of one core\n", 50 * std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()); }
    std::printf("engine: %d failures\n", fails);
    return fails != 0;
}
