// What 1.4.0 added for the low end: RESTART (the wave begins anew on every struck note) and KEEP LOW in the distortions.
#include "FxBench.h"
#include "dsp/Engine.h"
#include <memory>

struct Note { double on, off; int key; };              // in seconds
static Vec play(const Patch& p, const std::vector<Note>& s, double length, int block = 32, double sr = 48000, const std::function<void(Engine&, double)>& before = {}) {
    auto e = std::make_unique<Engine>(); auto ev = std::make_unique<EventList>(); e->prepare(sr); e->loadPatch(p);
    Vec l(4096), r(4096), out; const auto total = (int64_t) (length * sr);
    for (int64_t pos = 0; pos < total;) {
        const int n = (int) std::min<int64_t>(block, total - pos); ev->clear(); if (before) before(*e, (double) pos / sr);
        for (int off = 1; off >= 0; --off) for (const auto& x : s) { const auto a = (int64_t) std::llround((off ? x.off : x.on) * sr); if (a >= pos && a < pos + n) ev->push({ (int) (a - pos), off ? NoteEvent::Off : NoteEvent::On, x.key, 1.f }); }
        std::stable_sort(ev->e.begin(), ev->e.begin() + ev->n, [](const NoteEvent& a, const NoteEvent& b) { return a.offset < b.offset; });
        Transport t; t.bpm = 120; t.playing = true; t.ppq = (double) pos / sr * 2;
        e->process(l.data(), r.data(), n, *ev, t); out.insert(out.end(), l.begin(), l.begin() + n); pos += n;
    }
    return out;
}
static void set(Patch& p, int i, float v) { p.values[(size_t) i] = v; }
static Patch plain(int source, bool restart, int mode = VmMono) {
    Patch p; for (int o = 0; o < kNumOsc; ++o) set(p, P::osc(o, P::OscOn), o == source);
    set(p, P::sub(P::SubOn), source == kNumOsc); set(p, P::sub(P::SubOctave), 0); set(p, P::sub(P::SubRoute), 2);
    if (source < kNumOsc) { set(p, P::osc(source, P::OscRoute), 2); set(p, P::osc(source, P::OscPhase), 90); set(p, P::osc(source, P::OscPhaseRand), 0); }
    set(p, P::anew(source), restart); set(p, P::glo(P::GloVoiceMode), (float) mode); set(p, P::glo(P::GloLimiter), 0); set(p, P::env(0, P::EnvAttack), 0.002f); return p;
}
// The farthest any stroke of the first one's key lies from the first one, from 8 ms (or later) after it on, as a share of the peak. The output takes away what lies below 5 Hz and
// remembers a little of the wave before (it dies with exp(-t / 32 ms), nothing else is left after the hand-over); so what counts is what is left after a tenth of a second.
static double apart(const Vec& v, const std::vector<Note>& s, double seconds, double sr = 48000, double from = 0.13) {
    const auto at = [&](const Note& n) { return (size_t) std::llround(n.on * sr); }; double worst = 0, top = 0;
    for (size_t i = (size_t) (from * sr); i < (size_t) (seconds * sr); ++i) for (const auto& n : s) if (n.key == s[0].key) { top = std::max(top, (double) std::abs(v[at(s[0]) + i])); worst = std::max(worst, (double) std::abs(v[at(n) + i] - v[at(s[0]) + i])); }
    return worst / top;
}
// Loudest millisecond above 1.5 kHz, in dB below the peak of the sound. For tones without anything up there.
static double click(Vec v, double sr = 48000) {
    const double top = peak(v), a = std::exp(-2 * PI * 1500 / sr); for (int k = 0; k < 6; ++k) { double low = v[0]; for (auto& x : v) { low = a * low + (1 - a) * x; x = (float) (x - low); } }
    double e = 0, worst = 0; const size_t w = (size_t) (sr / 1000); for (size_t i = 0; i < v.size(); ++i) { e += (double) v[i] * v[i]; if (i >= w) e -= (double) v[i - w] * v[i - w]; worst = std::max(worst, e); }
    return db(std::sqrt(worst / (double) w) / top);
}

static void strokes() {
    std::printf("RESTART: how far the strokes of one key lie from each other, a share of the peak\n");
    const std::vector<Note> touching { { 0.1, 0.3137, 28 }, { 0.3137, 0.5291, 28 }, { 0.5291, 0.7753, 28 }, { 0.7753, 1.1, 28 } }, over { { 0.1, 0.3537, 28 }, { 0.3137, 0.5391, 33 }, { 0.5291, 0.8, 28 }, { 0.7753, 1.0053, 35 }, { 0.9917, 1.3, 28 } };
    for (int source = 0; source <= kNumOsc; ++source) for (const int mode : { (int) VmMono, (int) VmLegato }) {
        const double off = apart(play(plain(source, false, mode), touching, 1.2), touching, 0.2), on = apart(play(plain(source, true, mode), touching, 1.2), touching, 0.2), early = apart(play(plain(source, true, mode), touching, 1.2), touching, 0.2, 48000, 0.008);
        std::printf("  %s, %s: off %.2f, on %.4f, from 8 ms on %.3f\n", source == kNumOsc ? "sub" : "oscillator", mode == VmMono ? "mono" : "legato", off, on, early);
        CHECK(off > 0.5, "the test does not hear a wave that runs on"); CHECK(on < 0.004 && early < 0.15, "the strokes differ by %.4f, early %.3f", on, early);
    }
    { const double on = apart(play(plain(kNumOsc, true), over, 1.4), over, 0.2); CHECK(on < 0.004, "overlapping strokes in Mono differ by %.4f", on); }
    for (const double sr : { 44100.0, 96000.0, 192000.0 }) for (const int block : { 7, 64, 512 }) { const double on = apart(play(plain(kNumOsc, true), touching, 1.2, block, sr), touching, 0.2, sr); CHECK(on < 0.006, "%.0f Hz, blocks of %d: the strokes differ by %.4f", sr, block, on); }
    // what must not change
    CHECK(play(plain(kNumOsc, true, VmLegato), { { 0.1, 0.4, 28 }, { 0.3, 0.6, 31 } }, 0.8) == play(plain(kNumOsc, false, VmLegato), { { 0.1, 0.4, 28 }, { 0.3, 0.6, 31 } }, 0.8), "a tied note in Legato is not a stroke");
    CHECK(play(plain(0, true, VmPoly), over, 1.2) == play(plain(0, false, VmPoly), over, 1.2), "in Poly every note has always begun anew");
    CHECK(play(plain(1, true), { { 0.1, 0.5, 28 } }, 0.8) == play(plain(1, false), { { 0.1, 0.5, 28 } }, 0.8), "a note after silence has always begun anew");
}

// A stroke on a sounding sub must not knock louder than one after silence: loudest 5 ms above 200 Hz, over sixteen places in the wave.
static void knock() {
    const auto above = [](const Vec& v, size_t from, size_t to) { Vec y(v); const double g = std::tan(PI * 200 / 48000); for (double q : { 0.5176, 0.7071, 1.9319 }) { double s1 = 0, s2 = 0; const double k = 1 / q, h = 1 / (1 + g * (g + k)); for (auto& x : y) { const double hp = (x - (g + k) * s1 - s2) * h, bp = g * hp + s1, lp = g * bp + s2; s1 = g * hp + bp; s2 = g * bp + lp; x = (float) hp; } }
        double worst = 0; for (size_t i = from; i + 240 < to; i += 48) worst = std::max(worst, rms(y, i, i + 240)); return db(worst / peak(v)); };
    double on = -200; const double first = above(play(plain(kNumOsc, true), { { 0.5, 1, 31 } }, 1), 23000, 26000);
    for (int i = 0; i < 16; ++i) { const double t = 0.5 + i * 0.0013; on = std::max(on, above(play(plain(kNumOsc, true), { { 0, t, 31 }, { t, 1, 31 } }, 1), (size_t) ((t - 0.01) * 48000), (size_t) ((t + 0.05) * 48000))); }
    std::printf("Knock of a stroke above 200 Hz: %.1f dB under the peak after silence, at most %.1f on a sounding sub\n", first, on); CHECK(on < first + 1, "a stroke on a sounding sub knocks");
}

static void freePhases() {
    // Random phases belong to the place in the song: a stroke on a sounding voice gets the ones it would have had after silence.
    Patch p = plain(0, true); set(p, P::osc(0, P::OscPhaseRand), 1); set(p, P::osc(0, P::OscUnison), 5); set(p, P::osc(0, P::OscTable), 0);
    const auto run = play(p, { { 0.1, 0.5, 40 }, { 0.5, 1, 40 } }, 1), alone = play(p, { { 0.5, 1, 40 } }, 1); double worst = 0; for (size_t i = 30240; i < 47000; ++i) worst = std::max(worst, (double) std::abs(run[i] - alone[i]));
    std::printf("Random phases, struck on a sounding voice and after silence: %.4f of the peak apart\n", worst / peak(alone)); CHECK(worst < 0.003 * peak(alone), "other phases");
}

static void clicks() {
    std::printf("Hand-over: loudest millisecond above 1.5 kHz, dB under the peak\n");
    for (const int source : { 0, kNumOsc }) {
        Patch on = plain(source, true), off = plain(source, false); double worst = -200; set(on, P::osc(0, P::OscTable), 0); set(off, P::osc(0, P::OscTable), 0);
        if (source == 0) for (auto* p : { &on, &off }) { set(*p, P::osc(0, P::OscFiltOn), 1); set(*p, P::osc(0, P::OscFiltType), (float) FtLP24); set(*p, P::osc(0, P::OscCutoff), 200); }
        for (int k = 0; k < 12; ++k) { const double t = 0.3 + k * 0.0021; for (const int next : { 28, 33 }) { const std::vector<Note> s { { 0, t, 28 }, { t, 1, next } }; auto v = play(on, s, 0.8); worst = std::max(worst, click(Vec(v.begin() + 9600, v.end()))); } }
        std::printf("  %s: %.0f\n", source == kNumOsc ? "sub" : "oscillator A", worst); CHECK(worst < -42, "the hand-over clicks: %.1f", worst);
    }
    // strokes closer than the hand-over, and a source that goes off in the middle of it
    std::vector<Note> roll; for (int i = 0; i < 40; ++i) roll.push_back({ 0.2 + i * 0.0013, 0.2 + i * 0.0013 + 0.001, 28 }); roll.push_back({ 0.3, 0.6, 28 });
    const auto v = play(plain(kNumOsc, true), roll, 0.8, 32); const double c = click(v); std::printf("  a roll of 1.3 ms: %.0f\n", c); CHECK(peak(v) < 1 && std::isfinite(peak(v)) && c < -30, "a roll breaks");
    const auto ref = play(plain(kNumOsc, true), { { 0.3, 0.6, 28 } }, 0.8); double far = 0; for (size_t i = 21000; i < 28000; ++i) far = std::max(far, (double) std::abs(v[i] - ref[i])); CHECK(far < 0.003 * peak(ref), "after the roll the wave stands elsewhere: %.4f", far);
    const auto cut = play(plain(0, true), { { 0.1, 0.3, 28 }, { 0.3, 0.8, 28 } }, 0.8, 32, 48000, [](Engine& e, double t) { e.setParamNorm(P::osc(0, P::OscOn), t < 0.301 || t > 0.5 ? 1.f : 0.f); });
    CHECK(rms(cut, 22000, 23900) < 1e-4 && rms(cut, 25000, 38000) > 0.05, "a source that went off in the hand-over: %.4f, %.4f", rms(cut, 22000, 23900), rms(cut, 25000, 38000));
}

// ---------------------------------------------------------------- KEEP LOW
static Stereo drive(Vec x, double sr, float keep, std::vector<std::pair<int, float>> values, int block = kCtl, const std::function<float(double)>& move = {}) {
    auto fx = makeDistortion(); fx->prepare(sr); fx->setKeep(keep); Values p = defaults(P::FxDist); for (const auto& [i, v] : values) p[(size_t) i] = v; Stereo s { x, x };
    run(*fx, s, p, block, [&](size_t i, Values&, Transport&) { if (move) fx->setKeep(move((double) i / sr)); }); return s;
}
static std::complex<double> tone(const Vec& v, double hz, double sr, size_t a, size_t n) { std::complex<double> s = 0; for (size_t i = 0; i < n; ++i) s += (double) v[a + i] * (1 - std::cos(2 * PI * (double) i / (double) n)) * std::polar(1.0, -2 * PI * hz * (double) (a + i) / sr); return s * 2.0 / (double) n; }

static void keeps() {
    std::printf("KEEP LOW at 150 Hz: a sine alone, all modes, DRIVE 0 to 1, BIAS 0 and 0.5, OUT -12 and +6\n");
    const int exciter = (int) (std::find(distModeNames().begin(), distModeNames().end(), "Exciter") - distModeNames().begin()); CHECK(exciter < (int) distModeNames().size(), "no Exciter");      // the only one that leaves lows alone by itself
    for (const double sr : { 48000.0, 96000.0, 192000.0 }) {
        const auto n = (size_t) (1.5 * sr); double level = 0, phase = 0, loose = 0, quietest = 200;
        for (const double hz : { 41.2, 49.0, 65.4 }) { const Vec x = sine(hz, sr, n, 0.5f); const auto was = tone(drive(x, sr, 20, { { P::DistMix, 0.0001f } }).l, hz, sr, n / 3, n / 2);
            for (int mode = 0; mode < (int) distModeNames().size(); ++mode) for (const float d : { 0.f, 0.5f, 1.f }) for (const float b : { 0.f, 0.5f }) {
                if (sr > 50000 && (d == 0.5f || b > 0)) continue;
                const std::vector<std::pair<int, float>> v { { P::DistMode, (float) mode }, { P::DistDrive, d }, { P::DistBias, b }, { P::DistOut, d > 0.6f ? 6.f : -12.f } };
                const auto y = drive(x, sr, 150, v).l; const auto is = tone(y, hz, sr, n / 3, n / 2) / was; level = std::max(level, std::abs(db(std::abs(is)))); phase = std::max(phase, std::abs(std::arg(is)) * 180 / PI);
                if (sr < 50000 && d == 1 && b == 0 && mode != exciter) { double up = 0; for (int h = 2; h < 40; ++h) up += std::pow(part(y, h * hz, sr, n / 3, n / 2), 2); quietest = std::min(quietest, db(std::sqrt(up) / 0.5)); loose = std::max(loose, std::abs(db(std::abs(tone(drive(x, sr, 20, v).l, hz, sr, n / 3, n / 2) / was)))); }
            } }
        std::printf("  %.0f Hz: level off by %.3f dB at most, phase by %.2f degrees", sr, level, phase); if (sr < 50000) std::printf("; without KEEP LOW by up to %.1f dB. New partials at full DRIVE: at least %.1f dB", loose, quietest); std::printf("\n");
        CHECK(level < 0.1 && phase < 0.5, "the low tone is not left alone"); if (sr < 50000) CHECK(quietest > -30, "no new partials: %.1f", quietest);
    }
}

static void keepMoves() {
    const double sr = 48000; const auto n = (size_t) (2 * sr); const Vec low = sine(41.2, sr, n, 0.5f); const std::vector<std::pair<int, float>> soft { { P::DistMode, 1 }, { P::DistDrive, 0.1f } };
    { auto fx = makeDistortion(); fx->prepare(sr); Stereo s { low, low }; run(*fx, s, defaults(P::FxDist)); CHECK(s.l == drive(low, sr, 20, {}).l, "20 Hz is not off"); }
    const double still = click(drive(low, sr, 100, soft).l), sw = click(drive(low, sr, 20, soft, kCtl, [](double t) { return std::fmod(t, 0.2) < 0.1 ? 20.f : 120.f; }).l), jump = click(drive(low, sr, 50, soft, kCtl, [](double t) { return std::fmod(t, 0.2) < 0.1 ? 50.f : 400.f; }).l);
    std::printf("Moved while it sounds: loudest millisecond above 1.5 kHz %.0f dB standing still, %.0f switched on and off, %.0f jumping between 50 and 400 Hz\n", still, sw, jump); CHECK(sw < std::max(still + 6, -50.0) && jump < std::max(still + 6, -50.0), "moving KEEP LOW clicks");
    { Vec x = saw(41.2, sr, n); std::fill(x.begin() + (long) n / 2, x.end(), 0.f); const auto y = drive(x, sr, 25, { { P::DistDrive, 1 } }).l; const double tail = db(peak(y, n / 2 + (size_t) (0.5 * sr))); std::printf("0.5 s after the sound: %.0f dBFS\n", tail); CHECK(tail < -90, "the tail does not end: %.1f", tail); }
    { const Vec x = saw(41.2, sr, n); const auto a = drive(x, sr, 120, { { P::DistDrive, 0.6f } }).l, b = drive(x, sr, 120, { { P::DistDrive, 0.6f } }, 0).l; double d = 0; for (size_t i = 4800; i < n; ++i) d = std::max(d, (double) std::abs(a[i] - b[i])); CHECK(d < 1e-3, "block sizes change the sound by %.5f", d); }
    { const Vec x = saw(41.2, sr, n); auto fx = makeDistortion(); fx->prepare(sr); fx->setKeep(100); Stereo s { x, x }; auto p = defaults(P::FxDist); const long before = allocations; run(*fx, s, std::move(p)); const long after = allocations; p = defaults(P::FxDist); CHECK(after == before, "%ld allocations", after - before);
      const auto t0 = std::chrono::steady_clock::now(); run(*fx, s, p); const double on = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); fx->setKeep(20); run(*fx, s, p); const auto t1 = std::chrono::steady_clock::now(); run(*fx, s, p); std::printf("Cost: %.2f %% of a core with KEEP LOW, %.2f %% without\n", on * 50, std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count() * 50); }
}

static void inTheSynth() {
    // Each of the two distortions follows its own number, and matrix routes reach it.
    const double f = 41.2034; const auto with = [&](int unit, float keep, float keepOther, float route) { Patch p = plain(kNumOsc, true); set(p, P::sub(P::SubRoute), 1); set(p, P::fx(unit, P::FxOn), 1); set(p, P::fx(unit, P::DistDrive), 1); set(p, P::fx(unit, P::DistOut), -12);
        set(p, P::fx(unit, P::DistKeep), keep); set(p, P::fx(unit == P::FxDist ? P::FxDist2 : P::FxDist, P::DistKeep), keepOther); if (route != 0) { p.routes[0] = { SrcConstant, P::fx(unit, P::DistKeep), SrcNone, false }; set(p, P::amt(0), route); }
        return db(part(play(p, { { 0, 1.5, 28 } }, 1.5), f, 48000, 24000, 46600)); };
    Patch bare = plain(kNumOsc, true); set(bare, P::sub(P::SubRoute), 1); const double clean = db(part(play(bare, { { 0, 1.5, 28 } }, 1.5), f, 48000, 24000, 46600));
    for (const int unit : { (int) P::FxDist, (int) P::FxDist2 }) { const double off = with(unit, 20, 200, 0) - clean, on = with(unit, 150, 20, 0) - clean, routed = with(unit, 20, 20, 0.7f) - clean; std::printf("%s in the synth: the low tone moves by %.2f dB, %.2f with KEEP LOW, %.2f with a route on it\n", fxName(unit), off, on, routed); CHECK(std::abs(off) > 3 && std::abs(on) < 0.1 && std::abs(routed) < 0.1, "wrong place"); }
    Patch p; std::string err; CHECK(p.fromText("ichor 1\nsound = 2\nfx.dist.keep = 120\nfx.dist2.keep = 60\nosc2.restart = On\nsub.restart = On\n", &err) && p.values[(size_t) P::fx(P::FxDist, P::DistKeep)] == 120 && p.values[(size_t) P::fx(P::FxDist2, P::DistKeep)] == 60 && p.values[(size_t) P::anew(1)] == 1 && p.values[(size_t) P::anew(kNumOsc)] == 1, "a text does not reach them: %s", err.c_str());
    Patch q; CHECK(q.fromText(p.toText(), &err) && q.values == p.values, "they do not survive their text"); CHECK(Patch().toText().find("restart") == std::string::npos && Patch().toText().find("keep") == std::string::npos, "the initial patch writes them down");
    CHECK(paramIndex("osc1.restart") == 505 && paramIndex("sub.restart") == 508 && paramIndex("fx.dist.keep") == 509 && paramIndex("fx.dist2.keep") == 510 && kNumParams == 511, "another place");
}

int main() { strokes(); knock(); freePhases(); clicks(); keeps(); keepMoves(); inTheSynth(); std::printf("%d failures\n", fails); return fails != 0; }
