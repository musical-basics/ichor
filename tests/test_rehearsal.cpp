// The engine that plays a sound beforehand must not be heard: not a sample of the others changes, whatever it plays and whenever.
#include "dsp/Rehearsal.h"
#include "dsp/Resample.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <functional>
#include <thread>
using namespace ichor;
static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

// A sound that uses much of the engine, random numbers included.
static Patch sound(int k, bool vary, const std::shared_ptr<const TableData>& own = nullptr) {
    Patch p; Rng r(77u + (uint32_t) k);
    for (int o = 0; o < kNumOsc; ++o) { p.values[(size_t) P::osc(o, P::OscOn)] = 1; p.values[(size_t) P::osc(o, P::OscTable)] = (float) ((k * 7 + o * 5) % 50); p.values[(size_t) P::osc(o, P::OscWarp1)] = (float) ((k * 3 + o) % 26); p.values[(size_t) P::osc(o, P::OscWarp1Amt)] = 0.4f;
        p.values[(size_t) P::osc(o, P::OscUnison)] = (float) (1 + (k + o) % 7); p.values[(size_t) P::osc(o, P::OscFiltOn)] = 1; p.values[(size_t) P::osc(o, P::OscFiltType)] = (float) ((k * 5 + o) % kNumFilterTypes); p.values[(size_t) P::osc(o, P::OscCutoff)] = 900; }
    p.values[(size_t) P::noise(P::NoiOn)] = 1; p.values[(size_t) P::gloMore(P::GmVary)] = vary;
    for (int u = 0; u < P::kNumFx; ++u) p.values[(size_t) P::fx(u, P::FxOn)] = r.uni() > 0.5f;
    if (own != nullptr) { p.tables[0] = own; p.values[(size_t) P::oscMore(0, P::OmOwn)] = 1; }
    return p;
}

static std::vector<float> play(const std::vector<Patch>& sounds, double rate, const std::function<void(const Patch&)>& before) {
    Engine e; e.prepare(rate); std::vector<float> out;
    Transport t; t.playing = true;
    for (const auto& p : sounds) {
        before(p); e.loadPatch(p);
        for (int b = 0; b < 60; ++b) {
            EventList m; if (b % 20 == 0) m.push({ b % 3 * 11, NoteEvent::On, 36 + b / 4, 0.8f }); if (b % 20 == 15) m.push({ 7, NoteEvent::Off, 36 + (b - 15) / 4, 0 });
            float L[128], R[128]; e.process(L, R, 128, m, t); t.ppq += 128 * t.bpm / (60 * rate);
            out.insert(out.end(), L, L + 128); out.insert(out.end(), R, R + 128);
        }
    }
    return out;
}

int main() {
    auto data = std::make_shared<TableData>(); data->frames = 4; data->harmonics = 40; data->amp.assign(160, 180); data->phase.assign(160, 30); data->amp[0] = 255;
    std::vector<Patch> sounds; for (int k = 0; k < 8; ++k) sounds.push_back(sound(k, k % 2 == 0, k % 3 == 0 ? data : nullptr));

    for (const double rate : { 44100.0, 96000.0 }) {
        const auto alone = play(sounds, rate, [](const Patch&) {});
        double energy = 0; for (const float x : alone) energy += x * x; CHECK(energy > 1 && std::isfinite(energy), "the test itself is silent");
        Rehearsal r;
        CHECK(play(sounds, rate, [&](const Patch& p) { r.play(p, rate); }) == alone, "a rehearsal before every sound changes the output at %.0f Hz", rate);
        // several at once, of other sounds and rates, while the audible one plays
        std::atomic<bool> stop { false }; std::vector<std::thread> crowd; std::atomic<int> plays { 0 };
        for (int k = 0; k < 3; ++k) crowd.emplace_back([&, k] { for (int i = k; ! stop; ++i) { r.play(sounds[(size_t) i % sounds.size()], i % 5 == 0 ? 48000 : rate); ++plays; } });
        const bool same = play(sounds, rate, [](const Patch&) {}) == alone;
        while (plays < 12) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        stop = true; for (auto& c : crowd) c.join();
        CHECK(same, "rehearsals beside it change the output at %.0f Hz", rate);
    }
    Rehearsal none; none.play(sounds[0], 0);                    // before the host has said how fast: nothing to do

    // a sound's own table is built once for everybody who plays it, and goes with the last of them
    auto a = sharedTable(data), b = sharedTable(data); CHECK(a != nullptr && a == b, "own table built twice");
    CHECK(sharedTable(std::make_shared<TableData>(*data)) != a, "two tables taken for one");
    std::weak_ptr<const Wavetable> gone = a; a.reset(); b.reset(); CHECK(gone.expired(), "own table stays for ever");
    CHECK(sharedTable(std::make_shared<TableData>()) == nullptr, "a table out of nothing");
    std::printf("rehearsal: %d failures\n", fails);
    return fails != 0;
}
