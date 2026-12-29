// The same song must come out the same: random numbers that belong to the place in the song, and exports that start clean.
#include "dsp/Engine.h"
#include <cstdio>
#include <memory>
#include <string>
#include <vector>
using namespace ichor;
static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static void set(Patch& p, const char* id, float v) { const int i = paramIndex(id); CHECK(i >= 0, "no param %s", id); if (i >= 0) p.values[(size_t) i] = v; }

struct Note { double on, off; int key; float vel; };           // in beats
using Song = std::vector<Note>;
using Audio = std::vector<float>;

struct Host {
    std::unique_ptr<Engine> e = std::make_unique<Engine>(); std::unique_ptr<EventList> ev = std::make_unique<EventList>();
    double sr, bpm; int block; std::vector<float> l, r;
    explicit Host(double rate = 48000, double tempo = 120, int size = 512) : sr(rate), bpm(tempo), block(size), l(8192), r(8192) { e->prepare(sr); }
    void load(const Patch& p) { e->loadPatch(p); }

    // Plays the song from one beat to another; whatever it says about the transport, the notes come.
    Audio play(const Song& s, double from, double to, bool playing = true) {
        Audio out; const double perBeat = 60 * sr / bpm; const auto total = (int64_t) std::llround((to - from) * perBeat);
        auto at = [&](double beat) { return (int64_t) std::ceil((beat - from) * perBeat - 1e-6); };
        Transport t; t.bpm = bpm; t.playing = playing;
        for (int64_t pos = 0; pos < total;) {
            const int n = (int) std::min<int64_t>(block, total - pos);
            std::vector<std::pair<int64_t, NoteEvent>> now;
            for (const auto& x : s) {
                if (const auto a = at(x.off); a >= pos && a < pos + n) now.push_back({ a * 2, { (int) (a - pos), NoteEvent::Off, x.key, 0 } });
                if (const auto a = at(x.on); a >= pos && a < pos + n) now.push_back({ a * 2 + 1, { (int) (a - pos), NoteEvent::On, x.key, x.vel } });
            }
            std::stable_sort(now.begin(), now.end(), [](auto& a, auto& b) { return a.first < b.first; });
            ev->clear(); for (auto& x : now) ev->push(x.second);
            t.ppq = from + (double) pos / perBeat;
            e->process(l.data(), r.data(), n, *ev, t);
            for (int i = 0; i < n; ++i) { out.push_back(l[(size_t) i]); out.push_back(r[(size_t) i]); }
            pos += n;
        }
        ev->clear(); return out;
    }
    // Like Vessel: told that it is offline, prepared, a few silent blocks with the song standing still, then the song.
    Audio bounce(const Song& s, double from, double to, int silentBlocks = 3) {
        e->setOffline(true); e->prepare(sr); Transport t; t.bpm = bpm;
        for (int i = 0; i < silentBlocks; ++i) e->process(l.data(), r.data(), block, *ev, t);
        auto a = play(s, from, to); e->setOffline(false); return a;
    }
    float draw(int key, double beat, bool playing = true, int offset = 0, bool rest = true) {        // the RANDOM source of a note
        Transport t; t.bpm = bpm; ev->clear(); if (rest) e->process(l.data(), r.data(), 512, *ev, t);
        t.playing = playing; t.ppq = beat - offset * bpm / (60 * sr);
        ev->push({ offset, NoteEvent::On, key, 0.8f }); ev->push({ offset + 1, NoteEvent::Off, key, 0 });
        e->process(l.data(), r.data(), offset + 8, *ev, t); ev->clear();
        return e->ui.source[SrcRandom].load();
    }
};

static double difference(const Audio& a, const Audio& b) {      // dB below the signal; -300 if equal to the bit
    if (a.size() != b.size()) return 100;
    double d = 0, s = 0; for (size_t i = 0; i < a.size(); ++i) { d += (a[i] - b[i]) * (double) (a[i] - b[i]); s += a[i] * (double) a[i]; }
    return d == 0 ? -300 : 10 * std::log10(d / (s + 1e-20));
}
static double level(const Audio& a) { double s = 0; for (float x : a) s += x * x; return 10 * std::log10(s / (double) a.size() + 1e-20); }

static Song tune() {
    Song s; const int keys[] { 36, 48, 51, 55, 43, 60, 63, 36 };
    for (int i = 0; i < 16; ++i) s.push_back({ i * 0.5, i * 0.5 + 0.4, keys[i % 8], 0.5f + 0.03f * (float) i });
    for (int k : { 60, 64, 67 }) s.push_back({ 2, 5.3, k, 0.7f });
    return s;
}
// Everything random and everything that remembers, at once.
static Patch wild(uint32_t seed) {
    Rng r; r.seed(seed * 7919 + 13); Patch p;
    for (int i = 0; i < kNumParams; ++i) {
        const auto& d = paramDef(i);
        if (d.id.rfind("global.", 0) == 0 || d.id.rfind("arp.", 0) == 0 || d.id.rfind("env1.", 0) == 0 || d.id.rfind("fx.util.", 0) == 0) continue;
        if (d.id.find(".table") != std::string::npos) { p.values[(size_t) i] = (float) (int) (r.uni() * 4); continue; }
        if (r.uni() < 0.6f) p.values[(size_t) i] = toPlain(i, r.uni());
    }
    set(p, "osc1.on", 1); set(p, "osc1.level", 0.7f); set(p, "global.volume", -9);
    for (int i = 0; i < 6; ++i) p.routes[(size_t) i] = { 1 + (int) (r.uni() * (kNumSources - 1)), (int) (r.uni() * 300), 0, r.uni() < 0.5f };
    for (int i = 0; i < 6; ++i) if (! paramDef(p.routes[(size_t) i].dest).modulatable) p.routes[(size_t) i] = {};
    if (seed % 3 == 0) { set(p, "arp.on", 1); set(p, "arp.mode", ArpRandom); set(p, "arp.chance", 0.6f); set(p, "arp.octaves", 2); }
    if (seed % 4 == 1) { set(p, "global.mode", VmMono); set(p, "global.glide", 0.1f); }
    p.fxOrder = Patch().fxOrder; return p;
}

static void exports() {
    const Song s = tune(); double loudest = -200; int silent = 0;
    for (uint32_t k = 0; k < 24; ++k) for (const float vary : { 0.f, 1.f }) {
        Patch p = wild(k); set(p, "global.vary", vary);
        Host first, used; first.load(p); used.load(p);
        used.ev->push({ 5, NoteEvent::ModWheel, 0, 0.f });
        used.play(s, 3, 6.7, false); used.play(s, 0.77, 3 + k * 0.1); used.play({ { 0, 9, 50, 1 } }, 0, 0.4, true);          // somebody works on the song, and stops with a key down
        const auto a = first.bounce(s, 0, 9, 0), b = used.bounce(s, 0, 9, 5), c = used.bounce(s, 0, 9, 40);
        CHECK(difference(a, b) == -300 && difference(b, c) == -300, "patch %u, VARY %g: exports differ by %.1f and %.1f dB", k, (double) vary, difference(a, b), difference(b, c));
        const double l = level(a); loudest = std::max(loudest, l); silent += l < -80;
        used.play(s, 0, 2); const auto d = used.bounce(s, 4, 6, 1), e = first.bounce(s, 4, 6, 9);
        CHECK(difference(d, e) == -300, "patch %u, VARY %g: sections differ by %.1f dB", k, (double) vary, difference(d, e));
    }
    CHECK(silent < 10 && loudest > -40, "the patches of this test are silent (%d of 48)", silent);
}

static void positions() {
    Patch p; set(p, "osc1.rand", 1);
    // The same place in the song gives the same number, whatever the host's blocks, rate and tempo; other places and keys give others.
    std::vector<float> all;
    for (int i = 0; i < 400; ++i) {
        const double beat = (i % 2 ? i / 4.0 : i / 3.0) - 5; float want = -1;
        for (const double sr : { 44100., 48000., 96000. }) for (const double bpm : { 60., 97.3, 174. }) {
            static std::vector<std::unique_ptr<Host>> hosts;             // building an engine takes a while
            Host* h = nullptr; for (auto& x : hosts) if (x->sr == sr && x->bpm == bpm) h = x.get();
            if (h == nullptr) { hosts.push_back(std::make_unique<Host>(sr, bpm)); h = hosts.back().get(); h->load(p); }
            for (const int offset : { 0, 1, 77, 500 }) {
                const double late = std::fmod(i * 0.37, 1.0) * bpm / (60 * sr);          // a note sounds up to one sample after its time
                const float d = h->draw(60, beat + late, true, offset); if (want < 0) want = d;
                CHECK(d == want, "beat %.3f at %g Hz, %g bpm, offset %d: %f, not %f", beat, sr, bpm, offset, (double) d, (double) want);
            }
        }
        all.push_back(want);
    }
    double mean = 0, var = 0, next = 0; for (float x : all) mean += x / (double) all.size();
    for (size_t i = 0; i < all.size(); ++i) { var += (all[i] - mean) * (all[i] - mean) / (double) all.size(); if (i) next += (all[i] - mean) * (all[i - 1] - mean) / (double) all.size(); }
    std::printf("400 places: mean %.3f, variance %.4f (even: 0.0833), neighbours %.3f\n", mean, var, next / var);
    CHECK(std::abs(mean - 0.5) < 0.06 && std::abs(var - 1 / 12.) < 0.015 && std::abs(next / var) < 0.15, "numbers are not spread evenly");

    Host h; h.load(p);
    CHECK(h.draw(60, 4) != h.draw(61, 4), "two keys share a number");
    const float a = h.draw(60, 8), again = h.draw(60, 8, true, 0, false), later = h.draw(60, 8);
    CHECK(a != again && a == later, "same key twice at one place: %f %f, and after a loop %f", (double) a, (double) again, (double) later);
    { // the song goes back from beat 8 to beat 4 in the middle of a block
        Host x; x.load(p); const float first = x.draw(60, 4), inside = x.draw(60, 7.98); Transport t; t.bpm = 120; t.playing = true; t.ppq = 7.99; t.loopTo = 8; t.loopLength = 4;
        for (const auto& [beat, want] : { std::pair(8.0, first), std::pair(7.98, inside) }) {
            t.ppq = beat - 0.01; x.ev->push({ (int) std::ceil(0.01 * 24000), NoteEvent::On, 60, 0.8f }); x.ev->push({ 300, NoteEvent::Off, 60, 0 }); x.e->process(x.l.data(), x.r.data(), 512, *x.ev, t); x.ev->clear();
            const float d = x.e->ui.source[SrcRandom].load(); CHECK(d == want, "a loop inside a block, beat %g: %f, not %f", beat, (double) d, (double) want);
        } }
    { // a chord: the order in which its keys arrive does not matter
        Host x, y; x.load(p); y.load(p); const Song up { { 1, 2, 60, 0.8f }, { 1, 2, 64, 0.8f } }, down { { 1, 2, 64, 0.8f }, { 1, 2, 60, 0.8f } };
        const double d = difference(x.bounce(up, 0, 3), y.bounce(down, 0, 3)); CHECK(d < -100, "order of a chord changes it by %.1f dB", d); }
    // Standing still, or with VARY, every note is new.
    CHECK(h.draw(60, 8, false) != h.draw(60, 8, false), "no variation with the song stopped");
    set(p, "global.vary", 1); h.load(p); h.play({}, 0, 0.1); CHECK(h.draw(60, 8) != h.draw(60, 8), "VARY does not vary");
}

static void sectionsAndBlocks() {
    Patch p; set(p, "osc1.rand", 1); set(p, "osc1.unison", 5); set(p, "noise.on", 1); set(p, "noise.level", 0.3f);
    Song s; for (int i = 0; i < 12; ++i) s.push_back({ i * 1.0, i + 0.5, 48 + i, 0.8f });
    Host h(48000, 120, 480); h.load(p); const auto whole = h.bounce(s, 0, 12), part = h.bounce(s, 4, 12); const Audio end(whole.end() - (long) part.size(), whole.end());
    std::printf("a section against the whole: %.1f dB\n", difference(end, part)); CHECK(difference(end, part) < -80, "a section differs from the whole by %.1f dB", difference(end, part));
    set(p, "noise.on", 0); h.load(p); const auto a = h.bounce(s, 0, 12);
    for (const int size : { 64, 100, 512, 1000 }) { Host o(48000, 120, size); o.load(p); const double d = difference(a, o.bounce(s, 0, 12)); std::printf("blocks of %d against 480: %.1f dB\n", size, d); CHECK(d < -30, "blocks of %d change the sound by %.1f dB", size, d); }
    set(p, "global.vary", 1); h.load(p); const auto one = h.play(s, 0, 4), two = h.play(s, 0, 4); std::printf("for comparison, VARY, played twice: %.1f dB\n", difference(one, two));
    CHECK(difference(one, two) > -20, "VARY plays twice the same: %.1f dB", difference(one, two));
}

static void controllers() {                                      // a host brings the controllers along before an export starts: the section must sound as in the whole song
    Patch p; set(p, "osc1.rand", 1); p.values[(size_t) P::osc(0, P::OscFiltOn)] = 1; set(p, "osc1.cutoff", 400); set(p, "env1.release", 0.3f);
    p.routes[0] = { SrcModWheel, P::osc(0, P::OscCutoff), 0, false }; set(p, "amt1", 0.4f); p.routes[1] = { SrcAftertouch, P::osc(0, P::OscRes), 0, false }; set(p, "amt2", 0.5f);
    const Song s { { 4, 4.5, 48, 0.8f }, { 5, 5.2, 55, 0.8f } }; const auto send = [](Host& h) {
        h.ev->push({ 0, NoteEvent::Sustain, 0, 1 }); h.ev->push({ 0, NoteEvent::ModWheel, 0, 90 / 127.f }); h.ev->push({ 0, NoteEvent::PitchBend, 0, 0.5f }); h.ev->push({ 0, NoteEvent::Aftertouch, 0, 0.7f }); };
    const auto silent = [](Host& h, bool playing, int blocks) { Transport t; t.bpm = h.bpm; t.playing = playing; for (int i = 0; i < blocks; ++i) { h.e->process(h.l.data(), h.r.data(), h.block, *h.ev, t); h.ev->clear(); } };
    Host song(48000, 120, 480), part(48000, 120, 480), later(48000, 120, 480), without(48000, 120, 480); for (auto* h : { &song, &part, &later, &without }) h->load(p);
    song.e->setOffline(true); song.e->prepare(48000); send(song); silent(song, true, 1); song.play({}, 0.02, 4); const auto whole = song.play(s, 4, 8);
    const auto section = [&](Host& h, bool before) { h.e->setOffline(true); h.e->prepare(48000); silent(h, false, 2); if (before) send(h); silent(h, false, 8); if (! before) send(h); };
    section(part, true); const auto a = part.play(s, 4, 8); CHECK(difference(whole, a) < -60, "controllers sent before the start: %.1f dB", difference(whole, a));
    { // in the very block in which the song starts
        section(later, false); auto n = std::make_unique<EventList>(*later.ev); Transport t; t.bpm = 120; t.playing = true; t.ppq = 4 - 480 / 24000.; later.e->process(later.l.data(), later.r.data(), 480, *n, t); later.ev->clear();
        const auto b = later.play(s, 4, 8); CHECK(difference(whole, b) < -60, "controllers sent with the start: %.1f dB", difference(whole, b)); }
    section(without, true); without.ev->push({ 0, NoteEvent::Sustain, 0, 0 }); without.ev->push({ 0, NoteEvent::ModWheel, 0, 0 }); without.ev->push({ 0, NoteEvent::PitchBend, 0, 0 }); silent(without, false, 1);
    const auto c = without.play(s, 4, 8); std::printf("controllers held at the start of a section: %.1f dB off; for comparison without them %.1f dB\n", difference(whole, a), difference(whole, c)); CHECK(difference(whole, c) > -10, "this test does not hear the controllers");
    section(part, true); const auto again = part.play(s, 4, 8); CHECK(difference(a, again) == -300, "exports with controllers differ by %.1f dB", difference(a, again));
}

static float peak(const Audio& a, size_t from = 0) { float p = 0; for (size_t i = from; i < a.size(); ++i) p = std::max(p, std::abs(a[i])); return p; }
static Patch moving(float vary) {                              // every effect that runs on by itself, and free LFOs on the pitch, a filter, an effect and the arpeggiator
    Patch p; for (const char* id : { "fx.hyper.on", "fx.dist.on", "fx.flanger.on", "fx.phaser.on", "fx.chorus.on", "fx.shift.on", "fx.trem.on", "fx.crush.on", "fx.delay.on", "fx.reverb.on", "osc2.on", "noise.on" }) set(p, id, 1);
    set(p, "fx.flanger.sync", 0); set(p, "fx.phaser.sync", 0); set(p, "fx.trem.sync", 0); set(p, "fx.dist.drive", 0.4f); set(p, "fx.delay.feedback", 0.3f); set(p, "fx.reverb.decay", 0.6f); set(p, "fx.shift.freq", 3); set(p, "fx.shift.mix", 0.4f);
    for (int i = 0; i < 4; ++i) { p.values[(size_t) P::lfo(i, P::LfoModeP)] = i < 3 ? LfoFree : LfoTrigger; p.values[(size_t) P::lfo(i, P::LfoSync)] = 0; p.values[(size_t) P::lfo(i, P::LfoRate)] = 0.37f + 0.6f * (float) i; }
    p.routes[0] = { SrcLfo1, P::osc(0, P::OscPos), 0, true }; p.routes[1] = { SrcLfo1 + 1, P::osc(1, P::OscFine), 0, true }; p.routes[2] = { SrcLfo1 + 2, P::fx(P::FxFlanger, P::FlaDepth), 0, true }; p.routes[3] = { SrcLfo1 + 3, P::fx(P::FxDist, P::DistDrive), 0, false }; p.routes[4] = { SrcLfo1, P::arp(P::ArpGate), 0, true };
    for (int i = 0; i < 5; ++i) p.values[(size_t) P::amt(i)] = 0.3f;
    set(p, "global.vary", vary); return p;
}
static void starts() {                                           // the song starts, somebody listens
    const Song s = tune(); const auto stop = [](Host& h) { Transport t; t.bpm = h.bpm; h.ev->clear(); h.ev->push({ 0, NoteEvent::AllOff, 0, 0 }); h.e->process(h.l.data(), h.r.data(), h.block, *h.ev, t); h.ev->clear(); };
    for (const bool withArp : { false, true }) {
        Patch p = moving(0); if (withArp) { set(p, "arp.on", 1); set(p, "arp.mode", ArpRandom); }
        Host session, file; session.load(p); file.load(p); const auto exported = file.bounce(s, 0, 9);
        session.play(s, 1.3, 4.9); session.play(s, 0, 3.1, false); stop(session); session.play({}, 0, 0.1, false); const auto rest = session.play({}, 0, 24, false); CHECK(peak(rest, rest.size() * 9 / 10) < 1e-5f, "this test is not silent before the start");
        const auto heard = session.play(s, 0, 9); CHECK(difference(heard, exported) == -300, "what is heard and what is exported differ by %.1f dB", difference(heard, exported));
        stop(session); session.play({}, 0, 24, false); const auto nothing = session.play({}, 0, 2); CHECK(peak(nothing) < 1e-4f, "the start itself can be heard: %g", (double) peak(nothing));
        session.load(moving(1)); session.play(s, 1.3, 4.9); stop(session); session.play({}, 0, 24, false); CHECK(difference(session.play(s, 0, 9), exported) > -20, "with VARY nothing should begin again");
    }
    { // A tail is still sounding: the start leaves it alone.
        Host a, b; for (auto* h : { &a, &b }) { h->load(moving(0)); h->play(s, 0, 3); stop(*h); h->play({}, 0, 0.7, false); }
        const auto with = a.play({}, 0, 4), without = b.play({}, 0, 4, false); CHECK(peak(with) > 1e-3f && difference(with, without) == -300, "a start changes the tail by %.1f dB", difference(with, without)); }
    { // An echo that is still to come counts as sounding, however long the pause before it.
        Patch p; set(p, "fx.delay.on", 1); set(p, "fx.delay.sync", 0); set(p, "fx.delay.timel", 1.9f); set(p, "fx.delay.timer", 1.9f); set(p, "fx.delay.feedback", 0); set(p, "fx.delay.mix", 0.5f);
        Host h; h.load(p); h.play({ { 0, 0.1, 60, 0.8f } }, 0, 1, false); const auto echo = h.play({}, 0, 4); CHECK(peak(echo) > 0.01f, "the start swallows an echo"); }
    for (const bool offline : { false, true }) { // keys that are held for the arpeggiator while nothing sounds
        Patch p; set(p, "arp.on", 1); set(p, "arp.div", 0); set(p, "arp.gate", 0.02f); set(p, "env1.release", 0.01f); Host h; h.load(p); h.e->setOffline(offline); h.e->prepare(48000); h.play({}, 0, 0.1, false);
        h.play({ { 0, 99, 60, 0.8f } }, 0, 3, false); CHECK(peak(h.play({}, 0, 40)) > 0.01f, "the start takes the keys away from the arpeggiator"); }
    int quiet = 0; for (uint32_t k = 0; k < 24; ++k) for (const int sound : { 1, 2 }) { // whatever the sound: no thump, neither at the start of the song nor of an export
        Patch p = wild(k); p.sound = sound; set(p, "global.vary", 0); set(p, "arp.on", 0); Host h; h.load(p); h.play(s, 0, 2); stop(h); h.play({}, 0, 30, false); const auto before = h.play({}, 0, 1, false), after = h.play({}, 0, 1); quiet += peak(before) < 1e-5f;
        if (peak(before) < 1e-5f) CHECK(peak(after) < 1e-4f, "patch %u, sound %d: the start makes a noise of %g", k, sound, (double) peak(after));
        const auto rest = h.bounce({}, 0, 1); if (peak(before) < 1e-5f) CHECK(peak(rest) < 1e-4f, "patch %u, sound %d: an export begins with a noise of %g", k, sound, (double) peak(rest)); }
    CHECK(quiet > 30, "only %d of 48 patches of this test become silent", quiet);
}

static void firstExport() {                                     // A plugin that was just loaded exports what it exports later on. Vessel's way: silence and a reset before every export, the first note a little late.
    const int sources[] { SrcVelocity, SrcNote, SrcRandom, SrcEnv1 + 1, SrcLfo1, SrcLfo1 + 1 };
    for (const int source : sources) for (const float vary : { 0.f, 1.f }) {
        Patch p; set(p, "global.vary", vary); set(p, "fx.dist.on", 1); set(p, "fx.dist.drive", 0.3f); set(p, "fx.filter.on", 1); set(p, "fx.filter.cutoff", 900); set(p, "lfo2.mode", LfoFree); set(p, "lfo1.delay", 0.05f); set(p, "lfo1.rise", 0.2f); set(p, "amt1", 0.3f); set(p, "amt2", 0.3f);
        p.routes[0] = { source, P::fx(P::FxFilter, P::FfCutoff), 0, true }; p.routes[1] = { source, P::fx(P::FxDist, P::DistDrive), 0, false };
        Song s; for (int i = 0; i < 8; ++i) s.push_back({ i + 0.007, i + 0.9, 36 + i * 5 % 12, 0.8f });
        Host h; h.load(p); Audio out[3]; int lead = 9;
        for (auto& a : out) { h.e->setOffline(true); h.e->prepare(h.sr); h.play({}, 0, 0.3, false); h.e->reset(); h.play({}, 0, 0.02 * lead++, false); a = h.play(s, 0, 8); }
        CHECK(difference(out[0], out[1]) == -300 && difference(out[1], out[2]) == -300, "source %s, VARY %g: the first export differs from the second by %.1f dB, that from the third by %.1f dB", modSourceInfo(source).id, (double) vary, difference(out[0], out[1]), difference(out[1], out[2]));
    }
}

static void arp() {
    std::array<float, P::kArpCount> v; for (int i = 0; i < P::kArpCount; ++i) v[(size_t) i] = paramDef(P::arp(i)).def;
    v[P::ArpOn] = 1; v[P::ArpModeP] = ArpRandom; const std::array<ArpStep, kArpSteps> steps {};
    const auto run = [&](std::vector<int> chord, int from, int to, int block, bool repeatable) {        // pitch of every step, -1 where CHANCE left it out
        auto a = std::make_unique<Arpeggiator>(); a->prepare(48000); a->setRepeatable(repeatable); auto in = std::make_unique<EventList>(), out = std::make_unique<EventList>();
        const double div = divisionBeats(asInt(v[P::ArpDiv])), perBeat = 24000; std::vector<int> got((size_t) ((to - from) / div), -1);
        for (int k : chord) in->push({ 0, NoteEvent::On, k, 0.8f });
        Transport t; t.playing = true;
        for (int pos = 0; pos < (int) ((to - from) * perBeat); pos += block) {
            t.ppq = from + pos / perBeat; a->process(*in, block, v.data(), steps, t, *out); in->clear();
            for (int i = 0; i < out->n; ++i) if (const auto& e = out->e[(size_t) i]; e.type == NoteEvent::On) { const auto at = (size_t) std::lround((pos + e.offset) / perBeat / div); if (at < got.size()) got[at] = e.note; }
        }
        return got;
    };
    for (const float chance : { 1.f, 0.6f }) for (const auto& chord : { std::vector<int> { 60 }, { 60, 64 }, { 60, 72 }, { 60, 63, 67 }, { 48, 55, 60, 63, 67 } }) for (const float octaves : { 1.f, 2.f, 3.f }) {
        v[P::ArpChance] = chance; v[P::ArpOctaves] = octaves;
        const auto whole = run(chord, 0, 64, 512, true), part = run(chord, 13, 64, 77, true), again = run(chord, 0, 64, 480, true);
        CHECK(whole == again, "arp: another block size, another tune"); CHECK(std::equal(part.begin(), part.end(), whole.end() - (long) part.size()), "arp: a section is not the whole's");
        std::array<int, 128> n {}; int twice = 0, played = 0; for (size_t i = 0; i < whole.size(); ++i) if (whole[i] >= 0) { ++n[(size_t) whole[i]]; ++played; twice += i > 0 && whole[i] == whole[i - 1]; }
        CHECK(std::abs((double) played / (double) whole.size() - chance) < 0.08, "arp: CHANCE %g plays %d of %zu", (double) chance, played, whole.size());
        if (chord.size() > 1) CHECK(twice == 0, "arp: %d notes repeated", twice);
        int least = 9999; for (int o = 0; o < (int) octaves; ++o) for (int k : chord) least = std::min(least, n[(size_t) (k + 12 * o)]);
        CHECK(least > played / ((int) chord.size() * (int) octaves) / 3, "arp: a key hardly ever comes (%d of %d)", least, played);
    }
}

static void versions() {
    Patch p; CHECK(p.sound == kSound && p.values[(size_t) P::gloMore(P::GmVary)] == 0, "a new sound is of today");
    Patch old; CHECK(old.fromText("ichor 1\nname = x\n"), "old text"); CHECK(old.sound == 1 && old.values[(size_t) P::gloMore(P::GmVary)] == 1, "a text without a number is from before");
    Patch back; back.fromText(old.toText()); CHECK(back.sound == 1 && back.values == old.values, "an old sound stays old"); back.fromText(p.toText()); CHECK(back.sound == kSound && back.values == p.values, "a new one stays new");
    old.values[(size_t) P::gloMore(P::GmVary)] = 0; back.fromText(old.toText()); CHECK(back.sound == 1 && back.values == old.values, "VARY switched off in an old sound comes back");
    CHECK(P::gloMore(P::GmVary) == kNumParams - 1 && paramDef(kNumParams - 1).id == "global.vary", "VARY is the last parameter");
}

static void tables() {                                            // automation asks for a table that nobody has built
    const int wanted = WavetableBank::count() - 1; Patch p; Host h; h.load(p); h.e->setOffline(true); h.e->prepare(48000);
    CHECK(WavetableBank::instance().get(wanted) == nullptr, "the table of this test is there already");
    h.e->setParamNorm(P::osc(0, P::OscTable), toNorm(P::osc(0, P::OscTable), (float) wanted)); h.play({}, 0, 0.01);
    CHECK(WavetableBank::instance().get(wanted) != nullptr, "an export goes on without the table");
}

int main() {
    versions(); tables(); positions(); sectionsAndBlocks(); controllers(); arp(); starts(); firstExport(); exports();
    std::printf("%s (%d)\n", fails ? "FAILED" : "all repeat tests passed", fails); return fails != 0;
}
