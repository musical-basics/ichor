// The struck source: where its partials lie and how fast each dies, held against published measurements (docs/KEYS.md); hammer, damper, pedal; no clicks, no surprises, the same every time.
#include "dsp/Engine.h"
#include <complex>
#include <cstdio>
#include <ctime>
#include <memory>
#include <vector>
using namespace ichor;
static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

using Params = std::array<float, P::kStrikeCount>;
static Params plain(int type) {
    Params p; for (int i = 0; i < P::kStrikeCount; ++i) p[(size_t) i] = paramDef(P::strike(i)).def;
    p[P::StrOn] = 1; p[P::StrType] = (float) type; p[P::StrWidth] = 0; p[P::StrKnock] = 0; p[P::StrLevel] = 1; return p;
}
struct Sound { std::vector<float> l, r; };
static Sound play(const Params& p, int key, double held, double after = 0, double sr = 48000, bool pedal = false, int block = 32, uint32_t seed = 1) {
    StrikeOsc s; s.prepare(sr); s.noteOn(p.data(), key, noteToHz((float) key), seed);
    const int up = (int) (held * sr), n = up + (int) (after * sr); Sound o; o.l.resize((size_t) n); o.r.resize((size_t) n);
    for (int i = 0; i < n;) { int m = std::min(block, n - i); if (i < up) m = std::min(m, up - i); s.render(p.data(), noteToHz((float) key), i >= up && ! pedal, pedal, o.l.data() + i, o.r.data() + i, m); i += m; }
    return o;
}
// Level of one frequency around a moment, dB
static double level(const std::vector<float>& x, double hz, double at, double window = 0.12, double sr = 48000) {
    const int n = (int) (window * sr), a = std::max(0, (int) (at * sr) - n / 2); std::complex<double> s = 0; double w = 0;
    for (int i = 0; i < n && a + i < (int) x.size(); ++i) { const double h = 0.5 - 0.5 * std::cos(2 * M_PI * (i + 0.5) / n); s += (double) x[(size_t) (a + i)] * h * std::polar(1.0, -2 * M_PI * hz * i / sr); w += h; }
    return 20 * std::log10(2 * std::abs(s) / std::max(w, 1e-9) + 1e-12);
}
static double fall(const std::vector<float>& x, double hz, double from, double to) { return (level(x, hz, from) - level(x, hz, to)) / (to - from); }      // dB a second
static double peakNear(const std::vector<float>& x, double hz) {                                                                                         // the frequency there really is
    double best = -300, at = hz; for (double f = hz * 0.985; f < hz * 1.03; f *= 1.0002) if (const double v = level(x, f, 0.6, 1.0); v > best) { best = v; at = f; } return at;
}
static double rms(const std::vector<float>& x, double from, double to, double sr = 48000) { double s = 0; int n = 0; for (int i = (int) (from * sr); i < (int) (to * sr) && i < (int) x.size(); ++i, ++n) s += (double) x[(size_t) i] * x[(size_t) i]; return 10 * std::log10(s / std::max(1, n) + 1e-30); }
static double drop20(const std::vector<float>& x) { const double top = std::max(rms(x, 0.01, 0.06), rms(x, 0.03, 0.08)); for (double t = 0.05; t < (double) x.size() / 48000 - 0.05; t += 0.02) if (rms(x, t, t + 0.05) < top - 20) return t; return 99; }

int main() {
    // ---- strings: stiffness. Anderson and Strong 2005 (nine keys of a grand), Fletcher 1964 (an upright: key 59 and the highest)
    {
        const std::pair<int, double> known[] { { 21, 4.53e-4 }, { 28, 2.31e-4 }, { 36, 1.30e-4 }, { 45, 1.11e-4 }, { 52, 1.10e-4 }, { 79, 1.67e-3 } };
        auto p = plain(SkString); p[P::StrStrings] = 1; p[P::StrBeat] = 0; p[P::StrHard] = 1;
        for (const auto& [key, B] : known) {
            const auto x = play(p, key, 1.2).l; const double f = noteToHz((float) key); const int n = key < 60 ? 10 : 5;
            const double f1 = peakNear(x, f), fn = peakNear(x, n * f * std::sqrt((1 + B * n * n) / (1 + B))), q = fn / f1 / n, b = (q * q - 1) / (n * n - q * q);
            CHECK(b > B * 0.6 && b < B * 1.7, "key %d: stiffness %.2e, published %.2e", key, b, B);
        }
        p[P::StrStretch] = 0; const auto x = play(p, 60, 1.2).l; CHECK(std::abs(peakNear(x, 8 * 261.6256) / 8 / 261.6256 - 1) < 2e-4, "STRETCH 0 is not in whole multiples");
    }
    // ---- strings: every partial its own speed. Weinreich: 8 dB a second at 311 Hz, then less than a quarter of it; Wogram: 20 dB in 3.8 s (C3), 1.7 to 3.5 s in the middle
    {
        auto p = plain(SkString); p[P::StrHard] = 0.7f; const auto x = play(p, 63, 9).l; const double f = noteToHz(63), first = fall(x, f, 0.2, 1.2), late = fall(x, f, 6, 8.5);
        CHECK(first > 6.5 && first < 9.5, "E flat 4 loses %.1f dB a second at first, measured 8", first); CHECK(late < first * 0.33, "and %.1f later on", late);
        double before = first; for (const int n : { 3, 6 }) { const double B = 3.6e-4, d = fall(x, n * f * std::sqrt((1 + B * n * n) / (1 + B)), 0.2, 0.7); CHECK(d > before * 1.15, "partial %d dies no faster: %.1f after %.1f", n, d, before); before = d; }
        double last = 1e9; for (const int key : { 36, 48, 60, 72, 84, 96 }) { const double t = drop20(play(p, key, 9).l); CHECK(t < last, "key %d rings %.2f s, no shorter than the one below (%.2f)", key, t, last); if (key == 48) CHECK(t > 2.8 && t < 4.6, "C3: 20 dB in %.1f s, measured 3.8", t); if (key == 60) CHECK(t > 1.5 && t < 3.5, "C4: 20 dB in %.1f s, measured 1.7 to 3.5", t); last = t; }
        p[P::StrDecay] = 2; CHECK(std::abs(fall(play(p, 63, 3).l, f, 0.2, 1.2) / first - 0.5) < 0.12, "RING 2 is not half as fast");
    }
    // ---- tines and reeds: Q as measured (Shear 2011 on a Rhodes; recordings of a Wurlitzer 200A, scattered from 1025 to 2874)
    for (const auto& [type, key, q0, q1] : { std::tuple(SkTine, 39, 800., 1150.), { SkTine, 63, 1000., 1700. }, { SkTine, 87, 1500., 2300. }, { SkReed, 54, 1400., 1900. }, { SkReed, 78, 1400., 1900. } }) {
        auto p = plain(type); p[P::StrBite] = 0.05f; p[P::StrStrings] = 1; const double f = noteToHz((float) key), q = M_PI * f * 8.686 / fall(play(p, key, 3).l, f, 0.4, 2.4);
        CHECK(q > q0 && q < q1, "%s, key %d: Q %.0f", strikeNames()[(size_t) type].c_str(), key, q);
    }
    {   // the bell of a tine: there at the start, gone soon; aimed at its middle the pickup gives the octave
        auto p = plain(SkTine); p[P::StrHard] = 0.8f; auto x = play(p, 60, 2).l; const double f = 261.6256; CHECK(level(x, 7.11 * f, 0.03, 0.04) > level(x, f, 0.03, 0.04) - 34, "no bell: %.1f dB", level(x, 7.11 * f, 0.03, 0.04) - level(x, f, 0.03, 0.04));
        CHECK(fall(x, 7.11 * f, 0.05, 0.45) > 8 * fall(x, f, 0.05, 0.45), "the bell stays");
        p[P::StrBite] = 0.4f; p[P::StrAim] = 0; x = play(p, 60, 1).l; CHECK(level(x, 2 * f, 0.3) > level(x, f, 0.3) + 20, "AIM 0 is not the octave"); p[P::StrAim] = 0.5f; x = play(p, 60, 1).l; CHECK(level(x, 2 * f, 0.3) < level(x, f, 0.3), "AIM 50 %% is the octave");
    }
    // ---- hammer: harder is brighter, not louder; every key about as strong; the bite of a pickup makes overtones
    for (int type = 0; type < 4; ++type) {
        std::array<double, 2> bright {}; int i = 0;
        for (const float h : { 0.2f, 0.8f }) { auto p = plain(type); p[P::StrHard] = h; const auto x = play(p, 60, 0.5).l; bright[(size_t) i++] = level(x, (type == SkTine ? 7.11 : (type == SkReed ? 6.7 : 4.0095)) * 261.6256, 0.06, 0.08) - level(x, 261.6256, 0.06, 0.08); }
        CHECK(bright[1] > bright[0] + 8, "%s: HARD 80 %% is only %.1f dB brighter", strikeNames()[(size_t) type].c_str(), bright[1] - bright[0]);
        double lo = 99, hi = -99; for (int key = 28; key <= 100; key += 6) for (const float h : { 0.f, 0.5f, 1.f }) { auto p = plain(type); p[P::StrHard] = h; const auto x = play(p, key, 0.3).l; const double v = rms(x, 0, 0.12); lo = std::min(lo, v); hi = std::max(hi, v); float peak = 0; for (float s : x) peak = std::max(peak, std::abs(s)); CHECK(peak < 2.2f, "%s, key %d, HARD %.1f: peak %.2f", strikeNames()[(size_t) type].c_str(), key, (double) h, (double) peak); }
        CHECK(hi - lo < 12, "%s: %.1f dB between keys", strikeNames()[(size_t) type].c_str(), hi - lo);
    }
    for (const int type : { SkTine, SkReed }) { std::array<double, 2> v {}; int i = 0; for (const float b : { 0.15f, 0.65f }) { auto p = plain(type); p[P::StrBite] = b; const auto x = play(p, 60, 0.5).l; v[(size_t) i++] = level(x, 3 * 261.6256, 0.2) - level(x, 261.6256, 0.2); } CHECK(v[1] > v[0] + 15, "BITE does nothing for %s", strikeNames()[(size_t) type].c_str()); }
    // ---- damper and pedal
    {
        auto p = plain(SkString); const auto at = [&](int key, bool pedal) { const auto x = play(p, key, 1, 1, 48000, pedal).l; return rms(x, 0.9, 1) - rms(x, 1.25, 1.35); };
        CHECK(at(60, false) > 25, "the damper takes only %.1f dB", at(60, false)); CHECK(at(60, true) < 5, "the pedal does not hold: %.1f dB", at(60, true)); CHECK(at(96, false) < 25 && std::abs(at(96, false) - at(96, true)) < 3, "the top strings have a damper");
        const auto x = play(p, 48, 1, 0.4).l; const double hi = level(x, 6 * 130.81 * std::sqrt(1 + 1.2e-4 * 36), 0.95, 0.05) - level(x, 6 * 130.81 * std::sqrt(1 + 1.2e-4 * 36), 1.1, 0.05), lo = level(x, 130.81, 0.95, 0.05) - level(x, 130.81, 1.1, 0.05); CHECK(hi > lo + 3, "the damper takes high partials no sooner: %.1f and %.1f", hi, lo);
        p[P::StrHalo] = 0; const auto dry = play(p, 60, 0.2, 5, 48000, true).l; p[P::StrHalo] = 1; const auto wet = play(p, 60, 0.2, 5, 48000, true).l; CHECK(rms(wet, 4, 5) > rms(dry, 4, 5) + 3, "no strings answer to the pedal: %.1f dB", rms(wet, 4, 5) - rms(dry, 4, 5));
        const auto shut = play(p, 60, 2).l; p[P::StrHalo] = 0; CHECK(play(p, 60, 2).l == shut, "strings answer without the pedal");
    }
    // ---- the knock follows the key and is gone soon; WIDTH 0 is mono
    {
        auto p = plain(SkString); p[P::StrKnock] = 1; const auto with = play(p, 60, 1); p[P::StrKnock] = 0; const auto without = play(p, 60, 1).l; std::vector<float> d(with.l); for (size_t i = 0; i < d.size(); ++i) d[i] -= without[i];
        CHECK(rms(d, 0, 0.05) > rms(without, 0, 0.05) - 14, "no knock: %.1f dB", rms(d, 0, 0.05) - rms(without, 0, 0.05)); CHECK(rms(d, 0.4, 0.5) < rms(d, 0, 0.05) - 45, "the knock stays"); CHECK(with.l == with.r, "WIDTH 0 is not mono");
    }
    // ---- the same every time, in blocks of any size; at every sample rate much the same
    for (int type = 0; type < 4; ++type) {
        auto p = plain(type); p[P::StrKnock] = 0.6f; p[P::StrBite] = 0.5f; p[P::StrWidth] = 1; const auto a = play(p, 50, 0.4, 0.3), b = play(p, 50, 0.4, 0.3); CHECK(a.l == b.l && a.r == b.r, "type %d: another sound the second time", type);
        const auto c = play(p, 50, 0.4, 0.3, 48000, false, 7); double e = 0, s = 0; for (size_t i = 0; i < a.l.size(); ++i) { e += std::pow((double) a.l[i] - c.l[i], 2); s += std::pow((double) a.l[i], 2); } CHECK(e < s * 1e-8, "type %d: blocks of 7 differ by %.1f dB", type, 10 * std::log10(e / s + 1e-30));
        const double ref = rms(a.l, 0, 0.3); for (const double sr : { 22050., 44100., 96000., 192000. }) { const double v = rms(play(p, 50, 0.4, 0, sr).l, 0, 0.3, sr); CHECK(std::abs(v - ref) < 1.0, "type %d at %.0f Hz: %.1f dB louder", type, sr, v - ref); }
    }
    // ---- anything anyone can set: finite, bounded, no matter how the knobs jump
    {
        Rng r; r.seed(5); float worst = 0;
        for (int round = 0; round < 300; ++round) {
            const auto any = [&](Params& p) { for (int k = 1; k < P::kStrikeCount; ++k) { const auto& d = paramDef(P::strike(k)); const float u = r.uni(); p[(size_t) k] = u < 0.2f ? d.min : (u > 0.8f ? d.max : toPlain(P::strike(k), r.uni())); } };
            Params p {}; p[P::StrOn] = 1; any(p); const int key = (int) (r.uni() * 127); StrikeOsc s; s.prepare(round % 3 == 0 ? 96000 : 44100); s.noteOn(p.data(), key, noteToHz((float) key), r.next()); float hz = noteToHz((float) key), L[kCtl], R[kCtl];
            for (int b = 0; b < 120; ++b) { if (r.uni() < 0.1f) any(p); if (r.uni() < 0.2f) hz = noteToHz(r.uni() * 150); if (r.uni() < 0.03f) s.noteOn(p.data(), (int) (r.uni() * 127), hz, r.next(), r.uni() < 0.5f); s.render(p.data(), hz, r.uni() < 0.2f, r.uni() < 0.5f, L, R, 1 + (int) (r.uni() * 31)); { if (! std::isfinite(L[0] + R[0])) { CHECK(false, "round %d is not finite", round); b = 999; } const float now = std::max(std::abs(L[0]), std::abs(R[0])); worst = std::max(worst, now); } }
        }
        CHECK(worst < 12, "peak %.1f", (double) worst); std::printf("wildest peak %.2f\n", (double) worst);
    }
    // ---- in the synth: off changes nothing, on it sounds; the pedal reaches it; struck again in mono without a jump; what it costs
    {
        const auto run = [](Patch p, bool pedal, bool again, double seconds = 1.5) {
            auto e = std::make_unique<Engine>(); auto ev = std::make_unique<EventList>(); e->prepare(48000); e->loadPatch(p); std::vector<float> l((size_t) (seconds * 48000)), r(l.size());
            for (int pos = 0; pos + 64 <= (int) l.size(); pos += 64) { ev->clear(); if (pos == 0) { if (pedal) ev->push({ 0, NoteEvent::Sustain, 0, 1 }); ev->push({ 0, NoteEvent::On, 48, 0.8f }); } if (pos == 9600) ev->push(again ? NoteEvent { 0, NoteEvent::On, 48, 0.8f } : NoteEvent { 0, NoteEvent::Off, 48, 0 }); Transport t; t.playing = true; t.ppq = pos / 24000.0; e->process(l.data() + pos, r.data() + pos, 64, *ev, t); }
            return l;
        };
        Patch p; p.values[(size_t) P::osc(0, P::OscOn)] = 0; CHECK(rms(run(p, false, false), 0, 0.2) < -150, "something sounds"); p.values[(size_t) P::strike(P::StrOn)] = 1; p.values[(size_t) P::env(0, P::EnvRelease)] = 2;
        CHECK(rms(run(p, false, false), 0, 0.2) > -40, "it does not sound"); CHECK(rms(run(p, true, false), 1, 1.4) > rms(run(p, false, false), 1, 1.4) + 25, "the pedal does not hold it");
        p.values[(size_t) P::glo(P::GloVoiceMode)] = 1; const auto x = run(p, false, true); float jump = 0, usual = 0; for (size_t i = 1; i < 14400; ++i) { const float d = std::abs(x[i] - x[i - 1]); if (i > 9590 && i < 9620) jump = std::max(jump, d); else usual = std::max(usual, d); } CHECK(jump <= usual * 1.2f, "struck again: a jump of %.4f, usually %.4f", (double) jump, (double) usual);
        Patch q; for (int k = 0; k < P::kStrikeCount; ++k) q.values[(size_t) P::strike(k)] = paramDef(P::strike(k)).max; q.values[(size_t) P::strike(P::StrOn)] = 0; const Patch init; CHECK(run(q, true, false) == run(init, true, false), "switched off it changes the sound");
        Patch back; std::string err; q.values[(size_t) P::strike(P::StrOn)] = 1; CHECK(back.fromText(q.toText(), &err) && back.values == q.values, "text: %s", err.c_str());
    }
    // ---- in mono another key takes over while the one before still rings: neither side jumps, whatever stands elsewhere for the new key; partials it does not have leave no constant behind
    for (int type = 0; type < 4; ++type) for (int mode = 0; mode < 3; ++mode) {
        constexpr int keys[] { 45, 50, 57, 62, 50, 38, 69, 50, 28, 90, 33 }, each = 24000; auto p = plain(type); p[P::StrDecay] = 4; p[P::StrHard] = 0.1f; p[P::StrLevel] = paramDef(P::strike(P::StrLevel)).def; p[P::StrWidth] = mode == 0 ? 0.5f : (mode == 1 ? 1.f : 0.f);
        StrikeOsc s; s.prepare(48000); std::vector<float> x[2];
        for (int k = 0; k < 11; ++k) {
            if (mode == 2) { p[P::StrBite] = k % 2 ? 0.7f : 0.1f; p[P::StrAim] = k % 2 ? 0.2f : 0.8f; p[P::StrHard] = k % 2 ? 0.6f : 0.1f; }        // the pickup stands elsewhere
            const float hz = noteToHz((float) keys[k]); s.noteOn(p.data(), keys[k], hz, (uint32_t) k + 1, k > 0); float L[kCtl], R[kCtl];
            for (int n = 0; n < each; n += kCtl) { s.render(p.data(), hz, false, true, L, R, kCtl); x[0].insert(x[0].end(), L, L + kCtl); x[1].insert(x[1].end(), R, R + kCtl); }
        }
        float worst = 0; int at = 0; const int len = (int) x[0].size() / 11;
        for (const auto& c : x) for (int k = 1; k < 11; ++k) {
            const auto step = [&](int from, int to) { float m = 0; for (int i = from; i < to; ++i) m = std::max(m, std::abs(c[(size_t) i] - c[(size_t) i - 1])); return m; };
            const int e = k * len; if (const float v = step(e, e + 2) / std::max(step(e - 2400, e), step(e + 1440, e + 9600)); v > worst) { worst = v; at = k; }
        }
        CHECK(worst < 2, "%s, %s: from key %d to %d one side jumps %.1f times as far as anywhere around", strikeNames()[(size_t) type].c_str(), mode == 2 ? "another BITE" : (mode == 1 ? "WIDTH 100" : "WIDTH 50"), keys[at - 1], keys[at], (double) worst);
    }
    {
        auto p = plain(SkString); p[P::StrDecay] = 8; p[P::StrDamp] = 0; p[P::StrHard] = 1; p[P::StrPos] = 0.03f; p[P::StrBite] = 0; p[P::StrHalo] = 1; StrikeOsc s; s.prepare(48000); float L[kCtl], R[kCtl]; double c = 0; int n = 0;
        s.noteOn(p.data(), 28, noteToHz(28), 1); for (int i = 0; i < 9600; i += kCtl) s.render(p.data(), noteToHz(28), false, true, L, R, kCtl);
        s.noteOn(p.data(), 100, noteToHz(100), 2, true); for (int i = 0; i < 48000; i += kCtl) { s.render(p.data(), noteToHz(100), false, true, L, R, kCtl); if (i >= 24000) for (float v : L) { c += v; ++n; } }
        CHECK(std::abs(c / n) < 5e-4, "a constant of %.4f is left of the low note", c / n);
    }
    // ---- a reed close to its pickup makes peaks faster than the limiter: no single note of it comes nearer than 1 dB to full scale at the volume a new sound has
    {
        float worst = 0; int at = 0;
        for (int round = 0; round < 48; ++round) {
            Patch p; const auto set = [&](int k, float v) { p.values[(size_t) P::strike(k)] = v; }; p.values[(size_t) P::osc(0, P::OscOn)] = 0; p.values[(size_t) P::glo(P::GloVelSens)] = 1; const int key = 24 + 6 * (round % 12);
            set(P::StrOn, 1); set(P::StrType, SkReed); set(P::StrLevel, 1); set(P::StrBite, 1); set(P::StrPan, round / 12 % 2 ? 1.f : -1.f); set(P::StrKnock, round / 24 ? 1.f : 0.f); set(P::StrHard, round % 5 ? 1.f : 0.f); set(P::StrAim, (float) (round % 3) * 0.5f); set(P::StrWidth, 1); set(P::StrStrings, 3);
            auto e = std::make_unique<Engine>(); auto ev = std::make_unique<EventList>(); e->prepare(48000); e->loadPatch(p); std::vector<float> l(24000), r(24000);
            for (int pos = 0; pos + 64 <= 24000; pos += 64) { ev->clear(); if (pos == 0) ev->push({ 0, NoteEvent::On, key, 1.f }); Transport t; e->process(l.data() + pos, r.data() + pos, 64, *ev, t); }
            for (size_t i = 0; i < l.size(); ++i) if (const float v = std::max(std::abs(l[i]), std::abs(r[i])); v > worst) { worst = v; at = key; }
        }
        CHECK(worst < 0.891f && worst > 0.3f, "key %d of a reed comes out at %.2f dBFS", at, 20 * std::log10((double) worst));
    }
    {
        StrikeOsc s[8]; auto p = plain(SkString); p[P::StrWidth] = 1; p[P::StrKnock] = 0.5f; for (int i = 0; i < 8; ++i) { s[i].prepare(48000); s[i].noteOn(p.data(), 36 + 4 * i, noteToHz((float) (36 + 4 * i)), 1); }
        float L[kCtl], R[kCtl], keep = 0; const auto t0 = std::clock(); for (int b = 0; b < 1500; ++b) for (int i = 0; i < 8; ++i) { s[i].render(p.data(), noteToHz((float) (36 + 4 * i)), false, true, L, R, kCtl); keep += L[3]; }
        const double share = 100 * (double) (std::clock() - t0) / CLOCKS_PER_SEC; std::printf("eight strings with the pedal down: %.1f %% of one core (%g)\n", share, (double) keep * 0);
        const auto t1 = std::clock(); for (int b = 0; b < 200; ++b) s[0].noteOn(p.data(), 28, noteToHz(28), 1); std::printf("one blow: %.0f microseconds\n", 1e6 / 200 * (double) (std::clock() - t1) / CLOCKS_PER_SEC);
    }
    std::printf("%d failures\n", fails);
    return fails != 0;
}
