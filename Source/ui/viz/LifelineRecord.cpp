#include "LifelineRecord.h"

namespace ui::viz {

using namespace ichor;
using juce::jlimit;
using juce::jmax;
using juce::jmin;

namespace {

// How far the middle of each of the three spectrum windows (Watch) lies before its end, and the stretch that carries most of its weight.
constexpr double kLag[3] { 0.0365, 0.0183, 0.0046 }, kFrom[3] { 0.108, 0.054, 0.0135 }, kTo[3] { 0.0137, 0.0068, 0.0017 };
constexpr double kProvisional = 0.045;                    // a column is final once its sound has been heard this long

struct Blend { int a, b; float mix; };                    // which windows a band comes from
Blend blend(int band) {
    const float hz = bandHz((float) band), x = std::log2(hz / 150.f) * 2.f + 0.5f, y = std::log2(hz / 800.f) * 2.f + 0.5f;
    if (y > 0) return { 1, 2, jmin(1.f, y) };
    return { 0, 1, jlimit(0.f, 1.f, x) };
}
const std::array<Blend, kBands>& blends() { static const auto t = [] { std::array<Blend, kBands> b {}; for (int i = 0; i < kBands; ++i) b[(size_t) i] = blend(i); return b; }(); return t; }

uint8_t pack(float db) { return (uint8_t) jlimit(0, 255, juce::roundToInt((db - kSilence) * 2.f)); }
const std::array<float, 256>& powers() { static const auto t = [] { std::array<float, 256> p {}; for (size_t i = 0; i < 256; ++i) p[i] = std::pow(10.f, ((float) i * 0.5f + kSilence) * 0.1f); return p; }(); return t; }

} // namespace

Watch::Frames Life::upTo(double t, double seconds) const {
    if (frames.empty() || t < 0) return {};
    const size_t last = (size_t) jlimit(0, (int) frames.size() - 1, (int) (t / dt)), n = jmin(last + 1, (size_t) jmax(1.0, seconds / dt));
    return { frames.data() + (last + 1 - n), n };
}

void Life::clearSlot(int slot) {
    const auto s = (size_t) slot;
    for (auto& f : frames) f.routed[s] = f.fxRouted[s] = 0;
    for (auto& p : pulls) p.lo[s] = p.hi[s] = 0;
}

void Recorder::forget() { now = {}; before = {}; held.clear(); voices.clear(); lastOn = lastUp = -1e9; lead = 0; asleep = false; settled = 0; }
void Recorder::pause() { now.open = false; held.clear(); voices.clear(); lastOn = lastUp = -1e9; lead = 0; asleep = false; }

void Recorder::begin(double at, bool turned) {
    if (now.exists() && ! keepBefore) std::swap(now, before);
    // the vectors keep their memory from life to life
    now.id = ++ids; now.from = at; now.span = firstSpan; now.dt = firstSpan / Life::kColumns;
    now.sound.clear(); now.frames.clear(); now.pulls.clear(); now.starts.clear(); now.stages.clear();
    now.sound.reserve(Life::kColumns + 1); now.frames.reserve(Life::kColumns + 1); now.pulls.reserve(Life::kColumns + 1);
    now.keyUp = now.voicesEnd = -1; now.heard = now.length = 0; now.open = true; now.turned = turned; now.loudest = 0; now.gain = 1;
    settled = 0; framed = 0; asleep = false; lastFrame = at;
}

void Recorder::halve() {
    const auto& p = powers();
    const size_t n = now.sound.size() / 2;
    for (size_t i = 0; i < n; ++i) {
        const auto a = now.sound[2 * i], b = now.sound[2 * i + 1];
        auto& s = now.sound[i];
        const auto mean = [](float x, float y) { return std::sqrt((x * x + y * y) * 0.5f); };
        s.tone = b.tone; s.left = mean(a.left, b.left); s.right = mean(a.right, b.right); s.dry = mean(a.dry, b.dry);
        for (size_t k = 0; k < (size_t) kBands; ++k) s.bands[k] = a.bands[k] == b.bands[k] ? a.bands[k] : pack(10.f * std::log10((p[a.bands[k]] + p[b.bands[k]]) * 0.5f));
        if (i > 0) now.frames[i] = now.frames[2 * i + 1]; else now.frames[0] = now.frames[1];
        const auto u = now.pulls[2 * i], v = now.pulls[2 * i + 1];
        for (size_t k = 0; k < u.lo.size(); ++k) { now.pulls[i].lo[k] = jmin(u.lo[k], v.lo[k]); now.pulls[i].hi[k] = jmax(u.hi[k], v.hi[k]); }
    }
    now.sound.resize(n); now.frames.resize(n); now.pulls.resize(n);
    now.dt *= 2; framed = (framed + 1) / 2;
}

void Recorder::reach(double t) {
    const auto columns = [&] { return jmax(1, (int) std::ceil(t / now.dt - 1e-6)); };
    const auto add = [&] {
        now.sound.emplace_back();
        now.frames.push_back(now.frames.empty() ? Probe::Frame() : Probe::Frame(now.frames.back()));
        Life::Pull p; if (now.pulls.empty()) { p.lo.fill(0); p.hi.fill(0); } else p.lo = p.hi = now.pulls.back().hi;
        now.pulls.push_back(p);
    };
    while (columns() > Life::kColumns) { while (now.sound.size() % 2 != 0 || now.sound.empty()) add(); halve(); }
    while ((int) now.sound.size() < columns()) add();
}

void Recorder::event(const Probe::Event& e) {
    const double t = seconds(e.at);
    if (e.type == Probe::Event::On) {
        const bool overlaps = ! held.empty() || (e.legato != 0 && t - lastUp < 1e-6);
        held.insert(e.note); voices.insert(e.note);
        const bool arp = ctx.proc.param(P::arp(P::ArpOn)).getValue() >= 0.5f;
        const bool chord = now.open && ! now.starts.empty() && t - lastOn <= kTogether;
        const bool joins = now.open && (overlaps || t - lastOn < (arp ? 2.5 : kPhrase));
        if (! chord && ! joins) begin(t, false);
        if (chord) now.starts.back().keys.push_back(e.key);
        else now.starts.push_back({ t - now.from, { e.key }, e.velocity, e.legato != 0 });
        lowest = held.size() == 1 && ! chord ? e.key : jmin(lowest, e.key);
        if (! chord) lastOn = t;
        now.keyUp = now.voicesEnd = -1;
    }
    else if (e.type == Probe::Event::Off) { if (held.erase(e.note) > 0 && held.empty()) { lastUp = t; if (now.open) now.keyUp = t - now.from; } }
    else if (voices.erase(e.note) > 0 && voices.empty() && now.open) now.voicesEnd = t - now.from;
}

void Recorder::frame(const Probe::Frame& f, bool again) {
    const double end = seconds(f.end), start = jmax(lastFrame, now.from);
    if (! now.open || asleep || end <= now.from) { lastFrame = end; return; }

    // stages of the newest note; when it ends before older ones, those do not count as new
    if (! again && f.note > lead && ! now.starts.empty()) { lead = f.note; leadStage = -1; }
    if (! again && f.note == lead && f.note != 0 && ! now.starts.empty()) {
        const int stage = f.voices[0].stage;
        if (stage != leadStage && stage != Envelope::Release && stage != Envelope::Idle) {
            const int index = (int) now.starts.size() - 1; const auto& s = now.starts.back();
            const bool goesOn = leadStage < 0 && s.legato && ! now.stages.empty() && now.stages.back().stage == stage;                              // legato: the envelope does not start again
            if (goesOn) { const int old = now.stages.back().start; for (auto& x : now.stages) if (x.start == old) x.start = index; }
            if (leadStage < 0 && stage > Envelope::Attack && ! s.legato) now.stages.push_back({ s.at, Envelope::Attack, index });         // too short to be seen by a frame
            if (! goesOn) now.stages.push_back({ leadStage < 0 && stage <= Envelope::Attack ? s.at : jmax(s.at, (start + end) * 0.5 - now.from), stage, index });
        }
        leadStage = stage;
    }

    reach(end - now.from);
    const int a = framed == 0 ? 0 : (int) ((start - now.from) / now.dt + 1e-6), b = (int) std::ceil((end - now.from) / now.dt - 1e-6);
    for (int c = a; c < jmin(b, (int) now.frames.size()); ++c) {
        auto& p = now.pulls[(size_t) c];
        now.frames[(size_t) c] = f;
        for (int s = 0; s < kNumModSlots; ++s) {
            const auto k = (size_t) s; const int d = ctx.proc.route(s).dest;
            const float v = d >= 0 && ! perVoice(d) ? f.fxRouted[k] : f.routed[k];
            p.lo[k] = c >= framed ? v : jmin(p.lo[k], v); p.hi[k] = c >= framed ? v : jmax(p.hi[k], v);
        }
        framed = jmax(framed, c + 1);
    }
    lastFrame = end;
}

const Bands& Recorder::spectrum(int64_t k) {
    auto& s = spectra[(size_t) (k % (int64_t) spectra.size())];
    if (s.at != k) { s.at = k; watch.bandsAt(TapOut, (double) k * kHop, s.bands); }
    return s.bands;
}

void Recorder::listen() {
    if (! now.open) return;
    const double clockNow = watch.now(), sr = watch.sampleRate();
    if (asleep) {
        if (watch.level(TapOut) < gainToDb(kQuiet) + 2.f) return;
        asleep = false; lastFrame = clockNow;
        reach(clockNow - now.from); settled = jmax(settled, clockNow - now.from - 0.05);
    }
    reach(clockNow - now.from);
    now.length = clockNow - now.from;

    const int first = (int) (settled / now.dt), count = (int) now.sound.size();
    const double back = jmin(32768.0 / sr - 0.03, clockNow - now.from - (double) first * now.dt + 0.125);
    const int n = jmax(16, (int) (back * sr));
    for (auto* v : { &l, &r, &dl, &dr }) v->resize((size_t) n);
    for (auto* v : { &sumL, &sumR, &sumDry }) { v->resize((size_t) n + 1); (*v)[0] = 0; }
    watch.audio(TapOut, clockNow, n, l.data(), r.data());
    for (size_t i = 0; i < (size_t) n; ++i) { sumL[i + 1] = sumL[i] + (double) (l[i] * l[i]); sumR[i + 1] = sumR[i] + (double) (r[i] * r[i]); }
    watch.audio(TapFxIn, clockNow, n, l.data(), r.data()); watch.audio(TapDirect, clockNow, n, dl.data(), dr.data());
    for (size_t i = 0; i < (size_t) n; ++i) { const auto q = [](float x) { return (double) (x * x); }; sumDry[i + 1] = sumDry[i] + (q(l[i]) + q(r[i]) + q(dl[i]) + q(dr[i])) * 0.5; }
    // mean square between two engine times
    const auto mean = [&](const std::vector<double>& sum, double from, double to) {
        const int b = jlimit(1, n, n - (int) std::lround((clockNow - to) * sr)), a = jlimit(0, b - 1, n - (int) std::lround((clockNow - from) * sr));
        return jmax(0.0, (sum[(size_t) b] - sum[(size_t) a]) / (double) (b - a));
    };
    const double key = (double) noteToHz((float) lowest);
    const int64_t newest = (int64_t) (clockNow / kHop);

    for (int c = first; c < count; ++c) {
        auto& s = now.sound[(size_t) c];
        const double left = now.from + (double) c * now.dt, right = jmin(clockNow, left + now.dt), t = (left + right) * 0.5;
        if (clockNow - t > back - 0.02) { if (c > 0) s = now.sound[(size_t) c - 1]; continue; }                      // the picture stood still for too long
        // Over whole cycles of the lowest tone, or the outline would show the waveform. Weighted like a triangle, the moment itself most; notes do not leak into each other.
        double tone = key;
        if (c > 0 && now.sound[(size_t) c - 1].tone > 0) {
            const auto& q = now.sound[(size_t) c - 1]; const int top = *std::max_element(q.bands.begin(), q.bands.end());
            if (top > 0) for (int k = 0; k + 1 < kBands; ++k) if (q.bands[(size_t) k] > top - 20 && q.bands[(size_t) k] >= q.bands[(size_t) k + 1]) { if (const double hz = (double) bandHz((float) k); hz < key * 0.8) tone = jmax(16.0, hz); break; }
            tone = (double) q.tone + (tone - (double) q.tone) * (1 - std::exp(-now.dt / 0.04));
        }
        s.tone = (float) tone;
        const double cycle = 1.0 / tone, half = cycle * jmax(1.0, std::ceil(0.012 / cycle)) * 0.5;
        double low = 0, high = clockNow; for (const auto& x : now.starts) { const double at = now.from + x.at; if (at <= t) low = jmin(at, left); else { high = jmax(at, right); break; } }
        const auto around = [&](const std::vector<double>& sum) {
            double total = 0; for (const double o : { -0.5, 0.0, 0.5 }) { const double mid = jlimit(low, high, t + o * half); total += (o < 0 || o > 0 ? 0.25 : 0.5) * mean(sum, jmax(low, jmin(left, mid - half)), jmin(high, jmax(right, mid + half))); }
            return total;
        };
        const double ml = around(sumL), mr = around(sumR), here = (ml + mr) * 0.5;
        s.left = (float) std::sqrt(ml); s.right = (float) std::sqrt(mr); s.dry = (float) std::sqrt(around(sumDry));
        if (s.level() < kQuiet) { s.bands.fill(0); continue; }

        // The spectrum comes from windows of 20 to 170 ms. Each is read where its middle lies on this moment and scaled to the loudness of this moment.
        const Bands* lower[3]; const Bands* upper[3]; float x[3], shift[3];
        for (size_t w = 0; w < 3; ++w) {
            const double at = jmin((double) newest, (t + kLag[w]) / kHop); const auto k = (int64_t) at;
            lower[w] = &spectrum(k); upper[w] = &spectrum(jmin(newest, k + 1)); x[w] = (float) (at - (double) k);
            const double end = at * kHop, there = (mean(sumL, end - kFrom[w], end - kTo[w]) + mean(sumR, end - kFrom[w], end - kTo[w])) * 0.5;
            shift[w] = jlimit(-40.f, 24.f, (float) (10.0 * std::log10((here + 1e-12) / (there + 1e-12))));
        }
        for (size_t k = 0; k < (size_t) kBands; ++k) {
            const auto& m = blends()[k];
            const auto value = [&](int w) { const auto i = (size_t) w; const float p = (*lower[i])[k]; return p + ((*upper[i])[k] - p) * x[i] + shift[i]; };
            s.bands[k] = pack(m.mix <= 0 ? value(m.a) : (m.mix >= 1 ? value(m.b) : value(m.a) + (value(m.b) - value(m.a)) * m.mix));
        }
        now.heard = jmax(now.heard, right - now.from);
        now.loudest = jmax(now.loudest, s.level());
    }
    settled = jmax(settled, jmin((double) count * now.dt, now.length - kProvisional));
    settled = std::floor(settled / now.dt + 1e-9) * now.dt;
    float most = 0, dry = 0, out = 0;
    for (const auto& s : now.sound) most = jmax(most, s.dry);
    for (const auto& s : now.sound) if (s.dry > most * 0.6f) { dry += s.dry; out += s.level(); }
    if (dry > 0) now.gain = out / dry;

    // silence
    const double quiet = now.length - now.heard;
    if (quiet > 1.5) { if (voices.empty()) now.open = false; else asleep = true; }
}

void Recorder::room() {
    if (! now.open || asleep) return;
    const double need = now.length - now.heard > 0.2 ? now.heard : clock - now.from;
    if (need < now.span) return;
    const bool arp = ctx.proc.param(P::arp(P::ArpOn)).getValue() >= 0.5f;
    const double each = need / (double) jmax((size_t) 1, now.starts.size());
    const bool crowded = now.starts.size() >= 4 && (arp || each / (now.span * 2) * pixels < 60);
    const bool goesOn = ! voices.empty() || clock - lastOn < jmax(kPhrase, 2.5 * each);
    if (! crowded || ! goesOn) { while (now.span <= need) now.span *= 2; return; }

    // The page is full. What came in since belongs to the next one.
    const double span = now.span, at = now.from + span, wanted = std::exchange(firstSpan, span);
    std::vector<Life::Start> starts; std::vector<Life::Stage> stages;
    while (! now.starts.empty() && now.starts.back().at >= span) { starts.insert(starts.begin(), now.starts.back()); starts.front().at -= span; now.starts.pop_back(); }
    while (! now.stages.empty() && now.stages.back().at >= span) { stages.insert(stages.begin(), now.stages.back()); stages.front().at -= span; stages.front().start = jmax(0, stages.front().start - (int) now.starts.size()); now.stages.pop_back(); }
    now.open = false;
    begin(at, true);
    firstSpan = wanted; now.starts = starts; now.stages = stages;
    for (const auto& f : watch.fresh()) frame(f, true);
}

void Recorder::update() {
    if (std::abs(watch.sampleRate() - rate) > 0.5 || watch.now() < clock) { rate = watch.sampleRate(); pause(); for (auto& s : spectra) s.at = -1; }
    clock = watch.now();
    const auto& events = watch.events(); size_t e = 0;
    for (const auto& f : watch.fresh()) { for (; e < events.size() && events[e].at < f.end; ++e) event(events[e]); frame(f); }
    for (; e < events.size(); ++e) event(events[e]);
    room(); listen(); room();
}

} // namespace ui::viz
