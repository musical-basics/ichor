// Lifeline: WHEN does the sound change? One note, or a phrase of short ones, unrolled from the key press to silence. The body is the sound that
// was really heard: its thickness the loudness (left above, right below), its strands the pitch regions from the lows in the core to the highs
// at the skin, their brightness the energy there. Below, on the same time axis, the few modulators that moved it most.
#include "LifelineRecord.h"
#include "Visual.h"
#include "ui/kit/ControlsDetail.h"

namespace ui::viz {
namespace {

using namespace ichor;
using detail::drawFit;
using detail::textWidth;
using juce::Colour;
using juce::Graphics;
using juce::Justification;
using juce::jlimit;
using juce::jmax;
using juce::jmin;
using juce::Path;
using juce::String;
using Rect = juce::Rectangle<float>;
using Pt = juce::Point<float>;

constexpr float kGutter = 128, kTop = 28, kAxis = 20;                              // names on the left; labels above the body; time scale below everything
constexpr int kRows = 5;                                                          // ribbons at most, Env 1 included
constexpr int kStrands = 34;                                                      // per side

bool isEnv(int s) { return s >= SrcEnv1 && s <= SrcEnv4; }
bool isLfo(int s) { return s >= SrcLfo1 && s <= SrcLfo8; }
bool isMacro(int s) { return s >= SrcMacro1 && s <= SrcMacro8; }

String keyName(int k) { return juce::MidiMessage::getMidiNoteName(k, true, true, 3); }
String seconds(double t) { return t < 0.0995 ? String(juce::roundToInt(t * 1000)) + " ms" : (t < 0.9995 ? String(juce::roundToInt(t * 100) * 10) + " ms" : String(t, t < 9.95 ? 2 : 1) + " s"); }
String percent(float v) { return String(juce::roundToInt(v * 100)) + " %"; }
String bare(const String& name) { return name.startsWith("the ") ? name.substring(4) : name; }

// The filters whose cutoff can be drawn as a line through the spectrum.
struct Cut { int param; };
const std::vector<Cut>& cuts() {
    static const auto t = [] {
        std::vector<Cut> v { { P::filt(P::FltCutoff) } };
        for (int i = 0; i < kNumOsc; ++i) v.push_back({ P::osc(i, P::OscCutoff) });
        v.push_back({ P::fx(P::FxFilter, P::FfCutoff) }); v.push_back({ P::fx(P::FxFilter2, P::FfCutoff) });
        return v;
    }();
    return t;
}
const Cut* cutOf(int param) { for (const auto& c : cuts()) if (c.param == param) return &c; return nullptr; }

// ---- a source and what it moves ----
struct Mover { int source = SrcNone; std::vector<int> slots; float weight = 0; float lo = 0, hi = 0; };      // slots: strongest first; lo, hi: range of the first one's share

class Lifeline final : public Visual {
public:
    Lifeline(Ctx& c, Watch& w) : Visual(c, w), rec(c, w) {}

    void structureChanged() override { stale = true; }
    void shown(bool on) override { if (on) stale = true; else { rec.pause(); leave(); } }

    void advance() override {
        poll();
        if (pinned != 0 && (idle += watch.elapsed()) > 4) pinned = 0;                  // the mouse was left lying there: back to what is being played
        rec.pixels = axisWidth(); rec.keepBefore = pinned != 0 && rec.now.id != pinned;
        const uint32_t was = rec.now.id, showed = shownId; const double settled = rec.settled, length = rec.now.length, heard = rec.now.heard; const size_t events = signature();
        rec.update();
        if (rec.now.id != was) replan(); else adjust();
        shownId = life().id;
        if (shownId != showed) all = true;
        if (&life() == &rec.now) {
            if (rec.now.length > length || rec.now.heard > heard) dirtyFrom = jmin(dirtyFrom, settled);
            if (signature() != events) labels = true;
        }
        follow(); ease();
        if (pointer) hover = find(*pointer);
        refresh(length);
        speak();
    }

    void mouseEnter(const juce::MouseEvent& e) override { mouseMove(e); }
    void mouseMove(const juce::MouseEvent& e) override {
        sync();
        pointer = e.position; idle = 0;
        const Hit h = find(*pointer);
        if (h.kind != Hit::None && life().exists() && pinned == 0) pinned = life().id;
        if (h.kind == Hit::None) pinned = 0;
        if (h != hover || h.kind == Hit::Moment || h.kind == Hit::Row) repaint(stage());
        hover = h;
        setMouseCursor(edits(h) != kNothing ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        speak();
    }
    void mouseExit(const juce::MouseEvent&) override { sync(); leave(); repaint(stage()); }
    void mouseUp(const juce::MouseEvent& e) override { sync(); if (e.mouseWasDraggedSinceMouseDown() || ! onEdit) return; if (const int p = edits(find(e.position)); p != kNothing) onEdit(p); }

private:
    void leave() { pointer.reset(); hover = {}; pinned = 0; }

    // ================================================================ what will act
    // Runs the modulators without sound for one note, so the picture knows what to expect before it is played.
    struct Forecast { std::vector<Probe::Frame> frames; double dt = 0.004, keyUp = 0, end = 0, span = 2; std::vector<Life::Stage> stages; } forecast;

    void poll() {                                         // settings can change without a word (host automation)
        for (int i = 0; i < kNumParams; ++i) { const float v = ctx.proc.param(i).getValue(); if (std::abs(v - knobs[(size_t) i]) > 0) { knobs[(size_t) i] = v; stale = true; } }
        if (! stale) return;
        stale = false;
        const Patch p = ctx.proc.capture();
        if (p.name != sound || changed(p)) { rec.forget(); sound = p.name; ref = kRef; }
        else for (int s = 0; s < kNumModSlots; ++s) if (! (routes[(size_t) s] == p.routes[(size_t) s])) {
            // what the slot did before the edit was not done to what it moves now
            rec.now.clearSlot(s); rec.before.clearSlot(s);
            for (auto& m : movers) m.slots.erase(std::remove(m.slots.begin(), m.slots.end(), s), m.slots.end());
            movers.erase(std::remove_if(movers.begin(), movers.end(), [](const Mover& m) { return m.slots.empty(); }), movers.end());
        }
        routes = p.routes;
        foresee(p);
        if (! rec.now.exists()) { replan(); span = forecast.span; }
        all = true;
    }
    bool changed(const Patch& p) const { int n = 0; for (size_t i = 0; i < routes.size(); ++i) n += routes[i].active() && ! (routes[i] == p.routes[i]); return n > 1; }

    void foresee(const Patch& p) {
        const auto v = [&](int e, int q) { return (double) p.values[(size_t) P::env(e, q)]; };
        const double grown = v(0, P::EnvDelay) + v(0, P::EnvAttack) + v(0, P::EnvHold) + (v(0, P::EnvSustain) < 0.98 ? v(0, P::EnvDecay) : 0.0);
        double s = 2; while (s < 16 && s < (grown + jmin(2.0, v(0, P::EnvRelease))) * 0.8) s *= 2;                 // room for the shape; a held note finds more when it needs it
        const double up = jmin(s * 0.75, jmax(0.9, grown * 1.25));
        const bool arp = p.values[(size_t) P::arp(P::ArpOn)] >= 0.5f;
        if (arp) {                                        // whole bars, so that a pattern lands in the same place on every page
            const double beat = 60.0 / jmax(20.0, (double) watch.latest().bpm), step = beat * (double) divisionBeats(juce::roundToInt(p.values[(size_t) P::arp(P::ArpDiv)]));
            s = beat * 4; while (s > 0.5 && step / s * axisWidth() < 40) s *= 0.5; while (s < 16 && step / s * axisWidth() > 110) s *= 2;
        }
        forecast.span = s; forecast.keyUp = up; forecast.stages.clear(); forecast.frames.clear();
        constexpr int kSteps = 512; const double sr = kSteps * kCtl / s;
        forecast.dt = s / kSteps;
        auto st = std::make_unique<Structure>(); st->routes = p.routes; for (size_t i = 0; i < (size_t) kNumLfo; ++i) st->lfo[i].bake(p.lfoShapes[i]);
        std::array<float, kNumParams> norm; for (int i = 0; i < kNumParams; ++i) norm[(size_t) i] = toNorm(i, p.values[(size_t) i]);
        ModContext c; c.baseNorm = norm.data(); c.basePlain = p.values.data(); c.st = st.get(); c.wheel = watch.latest().src[SrcModWheel]; c.t.bpm = watch.latest().bpm;
        auto bank = std::make_unique<ModBank>(); bank->prepare(sr);
        std::array<GlobalLfoPhase, kNumLfo> free; for (auto& f : free) f.prepare(sr);
        bank->noteOn(c, 60, 0.8f, 0.5f, false, true);
        int stage = -1;
        for (int i = 0; i < kSteps; ++i) {
            const double t = (i + 1) * forecast.dt;
            if (t - forecast.dt < forecast.keyUp && t >= forecast.keyUp) bank->noteOff();
            for (size_t k = 0; k < (size_t) kNumLfo; ++k) c.freePhase[k] = free[k].process(&bank->val[(size_t) P::lfo((int) k, 0)], c.t, kCtl);
            bank->process(c, nullptr, kCtl);
            Probe::Frame f; f.end = 1; f.note = 1; f.velocity = 0.8f; f.src = f.fxSrc = bank->src; f.routed = f.fxRouted = bank->routed;
            for (int k = 0; k < kNumMacro; ++k) f.src[(size_t) (SrcMacro1 + k)] = f.fxSrc[(size_t) (SrcMacro1 + k)] = bank->val[(size_t) P::macro(k)];
            f.voices[0] = { 1, 60, (int) bank->env[0].stage(), 60, bank->env[0].value() };
            f.numDest = bank->numDest; for (size_t k = 0; k < (size_t) bank->numDest; ++k) { f.dest[k] = bank->dest[k]; f.base[k] = norm[(size_t) bank->dest[k]]; f.offset[k] = bank->offset[k]; }
            if (f.voices[0].stage != stage) { stage = f.voices[0].stage; if (forecast.stages.empty() && stage > Envelope::Attack) forecast.stages.push_back({ 0, Envelope::Attack, 0 }); forecast.stages.push_back({ stage == Envelope::Release ? forecast.keyUp : i * forecast.dt, stage, 0 }); }
            forecast.frames.push_back(f);
            if (stage != Envelope::Idle) forecast.end = t;
        }
        rec.firstSpan = s;
        balance();
    }

    // How loud the oscillators, the sub, the noise and the strike are set, compared with the loudest of them, as the ear judges it.
    std::array<float, 6> loud {};
    void balance() {
        const int level[] { P::osc(0, P::OscLevel), P::osc(1, P::OscLevel), P::osc(2, P::OscLevel), P::sub(P::SubLevel), P::noise(P::NoiLevel), P::strike(P::StrLevel) }, on[] { P::osc(0, P::OscOn), P::osc(1, P::OscOn), P::osc(2, P::OscOn), P::sub(P::SubOn), P::noise(P::NoiOn), P::strike(P::StrOn) };
        float most = 0;
        for (size_t i = 0; i < loud.size(); ++i) { loud[i] = 0; if (isOn(on[i])) for (const auto& f : forecast.frames) loud[i] = jmax(loud[i], toPlain(level[i], influence.liveNorm(level[i], { &f, 1 }))); most = jmax(most, loud[i]); }
        for (auto& m : loud) m = most > 0 ? std::pow(m / most, 0.6f) : 0.f;
    }
    // Does it matter where this parameter stands?
    float relevance(int p) const {
        const auto on = [&](int q) { return isOn(q) ? 1.f : 0.f; };
        if (p < P::SubBase) {
            const int o = p / P::kOscCount, q = p % P::kOscCount;
            if (q >= P::OscFiltOn && q <= P::OscFiltKey) return loud[(size_t) o] * on(P::osc(o, P::OscFiltOn));
            if (q == P::OscWarp1Amt || q == P::OscWarp2Amt) return loud[(size_t) o] * (ctx.proc.param(p - 1).plain() > 0.5f ? 1.f : 0.f);
            return q == P::OscLevel ? on(P::osc(o, P::OscOn)) : loud[(size_t) o];
        }
        if (p < P::NoiseBase) return p == P::sub(P::SubLevel) ? on(P::sub(P::SubOn)) : loud[3];
        if (p < P::FiltBase) return p == P::noise(P::NoiLevel) ? on(P::noise(P::NoiOn)) : loud[4];
        if (p >= P::StrikeBase && p < P::StrikeBase + P::kStrikeCount) return p == P::strike(P::StrLevel) ? on(P::strike(P::StrOn)) : loud[5];
        if (p < P::EnvBase) return on(P::filt(P::FltOn));
        if (p < P::ArpBase) return 0.35f;                 // moves a modulator, and through it the sound
        if (p < P::GloBase) return on(P::arp(P::ArpOn));
        if (p < P::FxBase) return 1;
        if (p >= P::StepBase && p < P::FxMoreBase) return 0.35f;
        for (int u = 0; u < P::kNumFx; ++u) if (p >= P::fxBase(u) && p < P::fxBase(u) + P::kFxCounts[u]) return on(P::fx(u, P::FxOn));
        return 1;
    }
    // How big a change is to the ear, about 0..1: pitch in semitones, cutoffs in octaves, the rest as a share of the knob's range.
    float size(int p, float lo, float hi) const {
        if (hi - lo < 1e-4f) return 0;
        const auto& d = paramDef(p); const float knob = ctx.proc.param(p).getValue(), a = toPlain(p, knob + lo), b = toPlain(p, knob + hi);
        if (d.unit == Unit::Semi) return jmin(1.f, std::abs(b - a) / 4.f);
        if (d.unit == Unit::Cents) return jmin(1.f, std::abs(b - a) / 400.f * 4.f);
        if (d.unit == Unit::Hz && d.min >= 10.f) return jmin(1.f, std::abs(std::log2(jmax(1.f, b) / jmax(1.f, a))) / 5.f);
        return jmin(1.f, hi - lo);
    }
    bool fixed(int s) const { return s == SrcVelocity || s == SrcNote || s == SrcRandom || s == SrcAlternate || s == SrcConstant; }

    // Who does the moving in a slot: its source, or what scales it when the source stands still.
    int mover(const ModRoute& r) const { const bool still_ = fixed(r.source) || isMacro(r.source); return still_ && r.aux != SrcNone && ! fixed(r.aux) && ! isMacro(r.aux) ? r.aux : r.source; }

    std::vector<Mover> rank(const std::array<std::pair<float, float>, kNumModSlots>& range) const {
        std::vector<Mover> v;
        for (int s = 0; s < kNumModSlots; ++s) {
            const auto r = ctx.proc.route(s); const int who = mover(r);
            const auto [lo, hi] = range[(size_t) s];
            if (! r.active() || fixed(who) || who == SrcEnv1) continue;
            const float w = size(r.dest, lo, hi) * relevance(r.dest);
            if (w < 0.015f) continue;
            auto it = std::find_if(v.begin(), v.end(), [&](const Mover& m) { return m.source == who; });
            if (it == v.end()) { v.push_back({ who, { s }, w, lo, hi }); continue; }
            if (w > it->weight) { it->slots.insert(it->slots.begin(), s); it->weight = w; it->lo = lo; it->hi = hi; } else it->slots.push_back(s);
        }
        std::stable_sort(v.begin(), v.end(), [](const Mover& a, const Mover& b) { return a.weight > b.weight; });
        return v;
    }
    static float share(const Probe::Frame& f, int slot, int dest) { return (perVoice(dest) ? f.routed : f.fxRouted)[(size_t) slot]; }

    std::array<std::pair<float, float>, kNumModSlots> expected() const {
        std::array<std::pair<float, float>, kNumModSlots> r {};
        for (int s = 0; s < kNumModSlots; ++s) { auto& [lo, hi] = r[(size_t) s]; bool first = true; for (const auto& f : forecast.frames) { const float v = f.routed[(size_t) s]; lo = first ? v : jmin(lo, v); hi = first ? v : jmax(hi, v); first = false; } }
        return r;
    }
    std::array<std::pair<float, float>, kNumModSlots> recorded(const Life& l) const {
        std::array<std::pair<float, float>, kNumModSlots> r; r.fill({ 1e9f, -1e9f });          // nothing seen yet
        bool first = true;
        for (size_t i = 0; i < l.pulls.size(); ++i) { if (l.frames[i].end == 0) continue; const auto& p = l.pulls[i]; for (size_t s = 0; s < r.size(); ++s) { r[s].first = first ? p.lo[s] : jmin(r[s].first, p.lo[s]); r[s].second = first ? p.hi[s] : jmax(r[s].second, p.hi[s]); } first = false; }
        return r;
    }

    // Which ribbons to show.
    void replan() {
        // On the next page of a phrase what moved on the last one counts, otherwise what the settings promise.
        auto range = rec.now.turned && ! rec.before.frames.empty() ? recorded(rec.before) : expected();
        if (rec.now.exists()) { const auto r = recorded(rec.now); for (size_t s = 0; s < r.size(); ++s) { range[s].first = jmin(range[s].first, r[s].first); range[s].second = jmax(range[s].second, r[s].second); } }
        movers = rank(range);
        hidden = jmax(0, (int) movers.size() - (kRows - 1));
        if (hidden > 0) movers.resize(kRows - 1);
        all = true; ranked = rec.now.length;
    }
    // While a note sounds the order stays. Something unexpected (a wheel, an edit) joins, or takes the weakest place.
    void adjust() {
        if (! rec.now.open || std::abs(rec.now.length - ranked) < 0.2) return;
        ranked = rec.now.length;
        const auto range = recorded(rec.now); const auto seen = rank(range);
        for (auto& m : movers) {
            const auto& [lo, hi] = range[(size_t) m.slots.front()];
            if (lo < m.lo - 0.002f || hi > m.hi + 0.002f) { m.lo = jmin(m.lo, lo); m.hi = jmax(m.hi, hi); all = true; }
            for (const auto& q : seen) if (q.source == m.source) { m.weight = jmax(m.weight, q.weight); for (const int slot : q.slots) if (std::find(m.slots.begin(), m.slots.end(), slot) == m.slots.end()) m.slots.push_back(slot); }
        }
        for (const auto& q : seen) {
            if (q.weight < 0.03f || std::any_of(movers.begin(), movers.end(), [&](const Mover& m) { return m.source == q.source; })) continue;
            if ((int) movers.size() < kRows - 1) movers.push_back(q);
            else if (q.weight > movers.back().weight * 1.5f) movers.back() = q;
            else continue;
            all = true;
        }
        hidden = jmax(hidden, (int) seen.size() - (int) movers.size());
    }

    // ================================================================ where things are
    static constexpr float axisLeft() { return kGutter; }
    float axisWidth() const { return jmax(100.f, (float) getWidth() - kGutter); }
    float bottom() const { return (float) stage().getBottom() - kAxis; }
    float rowHeight() const { return jlimit(30.f, 37.5f, 150.f / (float) (1 + movers.size())); }              // few ribbons may be broad
    float thickest() const { return jmin(23.f, rowHeight() * 0.66f); }
    float rowsTop() const { return bottom() - rowHeight() * (float) (1 + movers.size()); }
    float rowY(int i) const { return rowsTop() + rowHeight() * ((float) i + 0.5f); }
    float half() const { return jmin(165.f, (rowsTop() - 10.f - kTop) * 0.5f); }
    float middle() const { return kTop + (rowsTop() - 10.f - kTop) * 0.5f; }
    float x(double t) const { return axisLeft() + (float) (t / span) * axisWidth(); }
    double time(float px) const { return (double) ((px - axisLeft()) / axisWidth()) * span; }

    // Twice as thick is twice as loud to the ear (10 dB).
    float thickness(float rms) const { return jmin(1.f, std::pow(rms / ref, 0.602f)); }
    // Lows at the core, highs at the skin. The scale starts a little below the lowest tone.
    static constexpr float kTopBand = (float) kBands - 3.f;
    float unitOf(float band) const { return jlimit(0.f, 1.f, (band - base) / (kTopBand - base)); }
    float bandOf(float unit) const { return base + unit * (kTopBand - base); }

    // What is on show: the newest life, or the one being studied.
    const Life& life() const { return pinned != 0 && rec.before.id == pinned ? rec.before : rec.now; }
    const Life* ghost() const { return &life() == &rec.now && rec.before.exists() ? &rec.before : nullptr; }
    // The newest few milliseconds are still being measured.
    static double drawn(const Life& l) { return l.open && l.voicesEnd < 0 ? jmax(0.0, l.length - 0.012) : l.length; }
    static bool phrase(const Life& l) { return l.turned || l.starts.size() > 3; }
    // Between two notes of a phrase nothing has ended yet.
    static bool ended(const Life& l) {
        if (l.voicesEnd < 0) return false;
        if (! l.open || ! phrase(l) || l.starts.empty()) return true;
        const double last = l.starts.back().at, each = l.starts.size() > 1 ? (last - l.starts.front().at) / (double) (l.starts.size() - 1) : 0.0;
        return l.length - last > jmax(0.6, each * 2.5);
    }
    static bool silent(const Life& l) { return ended(l) && (! l.open || l.length - l.heard > 0.35); }
    static bool voiced(const Life& l, double t) { return ! l.frames.empty() && l.frames[(size_t) l.column(t)].note != 0; }
    size_t signature() const { const auto& l = rec.now; return l.starts.size() * 1009 + l.stages.size() * 31 + (l.keyUp >= 0 ? 1u : 0u) + (ended(l) ? 2u : 0u) + (silent(l) ? 4u : 0u); }

    // ================================================================ keeping still
    // The lowest tone of the sound relative to the key, from the oscillators that are on.
    float lowestTone() const {
        float low = 1e9f; const auto plain = [&](int p) { return ctx.proc.param(p).plain(); };
        for (int i = 0; i < kNumOsc; ++i) if (isOn(P::osc(i, P::OscOn)) && plain(P::osc(i, P::OscLevel)) > 0.01f) low = jmin(low, plain(P::osc(i, P::OscOctave)) * 12 + plain(P::osc(i, P::OscSemi)) + plain(P::osc(i, P::OscPitch)));
        if (isOn(P::sub(P::SubOn)) && plain(P::sub(P::SubLevel)) > 0.01f) low = jmin(low, plain(P::sub(P::SubOctave)) * 12 + plain(P::sub(P::SubSemi)));
        if (isOn(P::strike(P::StrOn)) && plain(P::strike(P::StrLevel)) > 0.01f) low = jmin(low, 0.f);
        return (low > 1e8f ? 0.f : low) + plain(P::glo(P::GloTranspose));
    }
    void follow() {
        const auto& l = life();
        if (pinned == 0 || std::abs(span - target) > 1e-9) target = l.exists() ? l.span : forecast.span;         // the axis stands still under the mouse
        // The scale fits the note before, so that repeated notes can be compared; it only ever gives way to something louder.
        if (l.id != scaledFor) { scaledFor = l.id; if (! l.turned && rec.before.exists() && pinned == 0) ref = jmax(0.05f, rec.before.loudest * 1.1f); all = true; }
        // What does not fit makes room at once, the margin follows gently: a new loudest moment must not make the body twitch.
        if (const float roomy = l.loudest * 1.02f; roomy > ref * 1.0005f) { ref = jmax(l.loudest, ref + (roomy - ref) * jmin(1.f, (float) watch.elapsed() * 9.f)); all = true; }
        int low = 200; for (const auto& s : l.starts) for (const int k : s.keys) low = jmin(low, k);
        const float want = jlimit(0.f, 50.f, hzBand(noteToHz((low < 200 ? (float) low : 60.f) + lowestTone())) - 5.f);
        if (l.turned ? want < base - 0.01f : std::abs(want - base) > 0.01f) { base = want; all = true; }
    }
    void ease() {
        const double d = std::log2(target / span);
        if (std::abs(d) < 1e-9) return;
        const double by = jmax(std::abs(d) * watch.elapsed() * 6.0, watch.elapsed() * 0.12);         // slower and slower, but it does arrive
        span = std::abs(d) <= by ? target : span * std::exp2(d > 0 ? by : -by);
        all = true;
    }
    void refresh(double before) {
        if (all) { repaint(stage()); labels = false; return; }
        const auto& l = life();
        if (&l != &rec.now) return;
        if (std::exchange(labels, false)) { repaint(0, 0, getWidth(), (int) kTop); repaint(0, (int) kTop, (int) kGutter, (int) bottom()); dirtyFrom = jmin(dirtyFrom, jmax(0.0, before - 0.2)); }
        if (dirtyFrom > 1e8) return;
        const int a = (int) x(jmin(dirtyFrom, before)) - 8, b = (int) x(l.length) + 20;
        repaint(a, 0, b - a, stage().getHeight());
    }

    // ================================================================ the film: body and ribbons, one column of pixels per moment
    using Ramp = std::array<juce::PixelARGB, 256>;
    void ramps() {
        const auto& t = ctx.theme; const Colour bg = t.bg, hot = t.accent.interpolatedWith(t.text, 0.85f);
        const auto mix = [](Colour a, Colour b, float x) { return a.interpolatedWith(b, jlimit(0.f, 1.f, x)); };
        for (size_t e = 0; e < ramp.size(); ++e) for (size_t i = 0; i < 256; ++i) {
            const float v = (float) i / 255.f;
            const Colour note = v < 0.6f ? mix(bg, t.accent, v / 0.6f) : mix(t.accent, hot, (v - 0.6f) / 0.4f);
            ramp[e][i] = mix(note, mix(bg, t.text, std::pow(v, 0.75f) * 0.85f), (float) e / (float) (ramp.size() - 1)).getPixelARGB();
        }
        for (size_t i = 0; i < 256; ++i) old[i] = mix(bg, t.textDim, (float) i / 255.f * 0.4f).getPixelARGB();
    }

    // The light of every strand at one moment.
    void strands(const Life& l, size_t column, std::array<float, kStrands>& out) const {
        const auto& bands = l.sound[column].bands; const float wide = (kTopBand - base) / kStrands;
        for (int n = 0; n < kStrands; ++n) {              // the strongest tone in its region
            const float lo = base + wide * (float) n; float v = 0;
            for (int k = jmax(0, (int) std::ceil(lo - 0.5f)); k <= jmin(kBands - 1, (int) std::floor(lo + wide + 0.5f)); ++k) if (bands[(size_t) k] > 0) v = jmax(v, glow((float) bands[(size_t) k] * 0.5f + kSilence, (float) k));
            out[(size_t) n] = v;
        }
    }
    // How much of what is heard is no longer the note itself: compares the output with what the voices hand to the effects.
    static float echo(const Life& l, const Life::Sound& s, double t) {
        if (l.voicesEnd >= 0 && t > l.voicesEnd) return 1;
        const float level = s.level();
        return level > 0 ? jlimit(0.f, 1.f, (0.75f - s.dry * l.gain / level) / 0.6f) : 0.f;
    }

    void render(int from, int to) {                       // pixel columns
        juce::Image::BitmapData px(film, juce::Image::BitmapData::readWrite);
        const int W = px.width, H = px.height; from = jlimit(0, W, from); to = jlimit(0, W, to);
        if (from >= to) return;
        const Life& l = life(); const Life* g = ghost();
        const float s = scale, cy = middle() * s, tall = half() * s;
        const double each = span / (double) W;
        for (int yy = 0; yy < H; ++yy) std::memset(px.getPixelPointer(from, yy), 0, (size_t) (to - from) * sizeof(juce::PixelARGB));

        std::array<float, kStrands> at {}; int cachedA = -1; const Life* cachedOf = nullptr;
        const auto heights = [&](const Life& of, double t) {              // between two columns
            const double c = jmax(0.0, t / of.dt - 0.5); const size_t a = (size_t) jmin((double) of.sound.size() - 1, c), b = jmin(of.sound.size() - 1, a + 1); const float f = (float) jmin(1.0, c - (double) a);
            return std::pair { lerp(thickness(of.sound[a].left), thickness(of.sound[b].left), f) * tall, lerp(thickness(of.sound[a].right), thickness(of.sound[b].right), f) * tall };
        };
        const Colour skin = ctx.theme.accent.interpolatedWith(ctx.theme.text, 0.45f), pale = ctx.theme.text.withMultipliedAlpha(0.7f), past = ctx.theme.textDim.withMultipliedAlpha(0.55f);
        const auto dab = [&](int xx, int yy, Colour c, float a) { if (yy >= 0 && yy < H && a > 0.004f) { auto& p = *(juce::PixelARGB*) px.getPixelPointer(xx, yy); p.blend(c.withMultipliedAlpha(a).getPixelARGB()); } };
        // one column of a line that goes from height h to h2, half as thick as w, on either side of the core
        const auto stroke = [&](int xx, int side, float h, float h2, float w, Colour c, float a) {
            // by the distance from the line, so that steep parts are as thin and as smooth as flat ones; at a jump no further than it goes
            const float slope = std::sqrt(1.f + (h2 - h) * (h2 - h)), upright = 1.f / slope, spill = jmin((w + 0.5f) * slope, 2 * w + 3.f), lo = jmin(h, h2) - spill, hi = jmax(h, h2) + spill;
            for (int i = jmax(0, (int) lo); i <= (int) hi; ++i) dab(xx, side == 0 ? (int) cy - 1 - i : (int) cy + i, c, jlimit(0.f, 1.f, w + 0.5f - std::abs((float) i + 0.5f - h) * upright) * a);
        };
        const double end = l.exists() && ! l.sound.empty() ? jmin(drawn(l), l.heard) : 0.0;

        for (int row = 0; row <= (int) movers.size(); ++row) spaces[(size_t) row] = l.exists() && row > 0 ? spacing(l, row) : 1e6f;
        // the filter that is moved most
        const auto lineOf = tracks(false); const Cut* line = lineOf.empty() || spaces[(size_t) rowOf(lineOf.front().source)] < 1.6f * kClose ? nullptr : cutOf(lineOf.front().param); int cachedLine = -1; float lineA = 0, lineB = 0;

        for (int xx = from; xx < to; ++xx) {
            const double t = ((double) xx + 0.5) * each; const int c0 = l.exists() ? l.column(t) : 0;
            const bool own = t < end, before = ! own && g != nullptr && t < g->heard && t > jmax(end, l.open && ! silent(l) ? drawn(l) : 0.0) + each * 12 * (double) s;
            if (own || before) {
                const Life& of = own ? l : *g;
                const auto [up, down] = heights(of, t); const auto [up2, down2] = heights(of, t + each);
                const int c = of.column(t); if (c != cachedA || cachedOf != &of) { strands(of, (size_t) c, at); cachedA = c; cachedOf = &of; }
                const float e = own ? echo(of, of.sound[(size_t) c], t) : 0.f;
                const auto& colours = own ? ramp[(size_t) juce::roundToInt(e * (float) (ramp.size() - 1))] : old;
                for (int side = 0; side < 2; ++side) {
                    const float h = jmax(side == 0 ? up : down, 0.6f * s), slope = (side == 0 ? up2 - up : down2 - down) / h, gap = h / (float) kStrands;       // gap: from strand to strand, in pixels
                    const float apart = jlimit(0.f, 1.f, (gap - 1.2f * s) / (1.6f * s));                       // too narrow to tell apart: an even glow
                    std::array<float, kStrands> width, narrow, base0, more;                                     // per strand: half its width, how much a slope narrows it, light between and on the strands
                    for (size_t n = 0; n < (size_t) kStrands; ++n) {
                        const float v = at[n], steep = slope * ((float) n + 0.5f) * gap;
                        width[n] = (0.35f + 1.25f * v) * s * jmin(1.4f, gap / (4.f * s)) + 0.5f; narrow[n] = gap / std::sqrt(1.f + steep * steep);
                        base0[n] = 255.f * v * (apart * 0.16f + (1 - apart) * 0.6f) + 0.5f; more[n] = 255.f * v * apart * 0.84f;
                    }
                    const int step = side == 0 ? -px.lineStride : px.lineStride, first = side == 0 ? (int) cy - 1 : (int) cy, rows = jmin((int) std::ceil(h), side == 0 ? first + 1 : H - first);
                    auto* pixel = px.getPixelPointer(xx, first); const float perRow = 1.f / gap;
                    for (int i = 0; i < rows; ++i, pixel += step) {
                        const float u = ((float) i + 0.5f) * perRow; const auto n = (size_t) jmin(kStrands - 1, (int) u);
                        const float on = jlimit(0.f, 1.f, width[n] - std::abs(u - (float) n - 0.5f) * narrow[n]);
                        *(juce::PixelARGB*) pixel = colours[(size_t) jmin(255, (int) (base0[n] + more[n] * on))];
                    }
                    // the skin: how loud it is
                    stroke(xx, side, h, side == 0 ? up2 : down2, 0.6f * s, own ? skin.interpolatedWith(pale, e) : past, own ? 0.85f : 0.7f);
                }
            }
            if (own && line != nullptr && (! perVoice(line->param) || voiced(l, t))) {
                if (c0 != cachedLine) { cachedLine = c0; const auto unit = [&](size_t i) { return unitOf(hzBand(cutHz(*line, l.frames[i]))); }; lineA = unit((size_t) c0); const size_t next = jmin(l.frames.size() - 1, (size_t) c0 + 1); lineB = ! perVoice(line->param) || l.frames[next].note != 0 ? unit(next) : lineA; }
                const auto [up, down] = heights(l, t); const auto [up2, down2] = heights(l, t + each);
                const float f = (float) (t / l.dt - (double) c0), f2 = jmin(1.f, f + (float) (each / l.dt)), a = lerp(lineA, lineB, f), b = lerp(lineA, lineB, f2);
                for (int side = 0; side < 2; ++side) {
                    const float h = (side == 0 ? up : down) * a, h2 = (side == 0 ? up2 : down2) * b;
                    stroke(xx, side, h, h2, 2.2f * s, ctx.theme.bg, 0.6f);                     // a dark seam, then the line
                    stroke(xx, side, h, h2, 0.85f * s, ctx.theme.sourceColour(lineOf.front().source), 1);
                }
            }
            if (own && g != nullptr && ! phrase(l) && ! phrase(*g) && t < g->heard) {         // the outline of the note before, for comparison
                const auto [up, down] = heights(*g, t); const auto [up2, down2] = heights(*g, t + each);
                stroke(xx, 0, up, up2, 0.5f * s, past, 0.8f); stroke(xx, 1, down, down2, 0.5f * s, past, 0.8f);
            }
            if (l.exists() && t < drawn(l) && ! l.frames.empty()) ribbons(px, xx, (size_t) l.column(t), t);
        }
    }

    // A ribbon is as thick as its source pushes far at that moment, between its lowest and its highest.
    void ribbons(juce::Image::BitmapData& px, int xx, size_t i, double t) {
        const Life& l = life(); const float s = scale;
        for (int row = 0; row <= (int) movers.size(); ++row) {
            if (over(l, row, t)) continue;
            auto [a, b] = reading(l, row, i);
            if (const float apart = spaces[(size_t) row]; apart < kClose) {
                const auto reach = (size_t) std::ceil(jmax(1.f, apart * 0.6f) / axisWidth() * (float) (span / l.dt));
                for (size_t k = i > reach ? i - reach : 0; k <= jmin(l.pulls.size() - 1, i + reach); ++k) { const auto [c, d] = reading(l, row, k); a = jmin(a, c); b = jmax(b, d); }
            }
            const Colour c = ctx.theme.sourceColour(rowSource(row)).withMultipliedAlpha(row == 0 ? 0.85f : 1.f);
            const float cy = rowY(row) * s, thin = (0.6f + a * (thickest() * 0.5f - 0.6f)) * s, thick = (0.6f + b * (thickest() * 0.5f - 0.6f)) * s;
            for (int yy = jmax(0, (int) (cy - thick - 1)); yy <= jmin(px.height - 1, (int) (cy + thick + 1)); ++yy) {
                const float d = std::abs((float) yy + 0.5f - cy), v = (jlimit(0.f, 1.f, thin - d + 0.5f) + jlimit(0.f, 1.f, thick - d + 0.5f)) * 0.5f;
                if (v > 0) *(juce::PixelARGB*) px.getPixelPointer(xx, yy) = c.withMultipliedAlpha(v).getPixelARGB();
            }
        }
    }
    int rowSource(int row) const { return row == 0 ? (int) SrcEnv1 : movers[(size_t) row - 1].source; }
    int rowOf(int source) const { for (size_t i = 0; i < movers.size(); ++i) if (movers[i].source == source) return (int) i + 1; return 0; }
    int rowDest(int row) const { return row == 0 ? kLoudness : ctx.proc.route(movers[(size_t) row - 1].slots.front()).dest; }
    // How far apart the peaks of a ribbon are, in pixels. When they get too close to follow, the ribbon shows the range it sweeps instead.
    float spacing(const Life& l, int row) const { const auto v = peaks(l, row); return v.size() < 6 ? 1e6f : (x(v.back()) - x(v.front())) / (float) (v.size() - 1); }
    static constexpr float kClose = 5;

    std::pair<float, float> reading(const Life& l, int row, size_t i) const {         // 0..1, lowest and highest within the column
        if (row == 0) { const float v = l.frames[i].note != 0 ? l.frames[i].src[SrcEnv1] : 0.f; return { v, v }; }
        const auto& m = movers[(size_t) row - 1]; const float range = jmax(1e-4f, m.hi - m.lo); const auto k = (size_t) m.slots.front();
        return { jlimit(0.f, 1.f, (l.pulls[i].lo[k] - m.lo) / range), jlimit(0.f, 1.f, (l.pulls[i].hi[k] - m.lo) / range) };
    }
    // Nothing left to move: the voices have ended, or for the effects, silence.
    bool over(const Life& l, int row, double t) const { return row == 0 || perVoice(rowDest(row)) ? ! voiced(l, t) : l.voicesEnd >= 0 && t > jmax(l.voicesEnd, l.heard); }

    void develop() {
        const int w = juce::roundToInt(axisWidth() * scale), h = juce::roundToInt(bottom() * scale);
        if (film.getWidth() != w || film.getHeight() != h) { film = juce::Image(juce::Image::ARGB, w, h, true); all = true; }
        if (all) { ramps(); render(0, w); }
        else if (dirtyFrom < 1e8) render((int) (dirtyFrom / span * w) - 2, (int) (life().length / span * w) + juce::roundToInt(14 * scale));
        dirtyFrom = 1e9; all = false;
    }

    // ================================================================ drawing
    void picture(Graphics& g) override {
        const float s = jlimit(0.5f, 4.f, g.getInternalContext().getPhysicalPixelScaleFactor());
        if (std::abs(s - scale) > 1e-4f) { scale = s; all = true; }
        const bool real = life().exists();
        if (const size_t key = signature() * 31 + life().id * 977 + (size_t) (span * 1000); all || labelled != key) { every = list(); texts = placed(every); labelled = key; }
        if (real) {
            develop();
            const auto part = [&](Rect r, float alpha) {
                const juce::Graphics::ScopedSaveState keep(g);
                if (! g.reduceClipRegion(r.getSmallestIntegerContainer())) return;
                g.setOpacity(alpha); g.setImageResamplingQuality(Graphics::lowResamplingQuality);
                g.drawImageTransformed(film, juce::AffineTransform::scale(1.f / scale).translated(axisLeft(), 0));
            };
            const auto right = (float) getWidth();
            if (hover.kind == Hit::None) part({ axisLeft(), 0, right - axisLeft(), bottom() }, 1);
            else {
                part({ axisLeft(), 0, right - axisLeft(), std::round(rowsTop()) }, lightBody());
                if (hover.kind == Hit::Moment) part({ x(hover.t) - 12, 0, 24, std::round(rowsTop()) }, 1);
                for (int row = 0; row <= (int) movers.size(); ++row) part({ axisLeft(), std::round(rowsTop()) + rowHeight() * (float) row, right - axisLeft(), rowHeight() }, lightRow(row));
            }
        }
        else foretell(g);
        marks(g);
        if (real) { traces(g); threads(g); }
        names(g); axis(g); cursor(g);
    }
    float lightBody() const { return hover.kind == Hit::Row || hover.kind == Hit::Trace ? 0.5f : (hover.kind == Hit::Moment ? 0.6f : 1.f); }
    float lightRow(int row) const {
        switch (hover.kind) {
            case Hit::Row: return hover.index == row ? 1.f : 0.25f;
            case Hit::Stage: case Hit::Note: return row == 0 ? 1.f : 0.25f;
            case Hit::Trace: { if (row == 0) return 0.25f; for (const int slot : movers[(size_t) row - 1].slots) if (ctx.proc.route(slot).dest == hover.index) return 1.f; return 0.25f; }
            case Hit::Moment: return acting(row) ? 1.f : 0.25f;
            case Hit::More: case Hit::None: default: return 1.f;
        }
    }
    // Does this ribbon count at the moment pointed at?
    bool acting(int row) const { const int s = rowSource(row); return std::any_of(why.begin(), why.end(), [s](const Reason& r) { return r.cause.source == s || r.cause.scaledBy == s; }); }

    // What stands on the left: which key this is the life of, and what each ribbon moves.
    void names(Graphics& g) {
        const auto& t = ctx.theme; const auto& l = life(); const float room = kGutter - 12;
        if (g.clipRegionIntersects({ 0, 0, (int) kGutter, (int) rowsTop() })) {
            juce::StringArray lines; String below;
            if (! l.exists()) { lines.add("Next"); lines.add("note"); below = "forecast"; }
            else if (phrase(l)) {
                lines.add(isOn(P::arp(P::ArpOn)) ? "Arp" : "Phrase");
                int lo = 200, hi = 0; for (const auto& s : l.starts) for (const int k : s.keys) { lo = jmin(lo, k); hi = jmax(hi, k); }
                if (hi > 0) below = lo == hi ? keyName(lo) : keyName(lo) + " to " + keyName(hi);
            }
            else {
                std::vector<int> keys; for (const auto& s : l.starts) for (const int k : s.keys) if (std::find(keys.begin(), keys.end(), k) == keys.end()) keys.push_back(k);
                std::sort(keys.rbegin(), keys.rend());
                if (keys.size() > 5) lines.add(String((int) keys.size()) + " keys"); else for (const int k : keys) lines.add(keyName(k));
                if (silent(l) && l.heard > 0) below = "heard for " + seconds(l.heard);
            }
            const float size = lines.size() <= 1 ? (lines[0].length() > 4 ? 31.f : 40.f) : (lines.size() <= 3 ? 27.f : 19.f), h = size * 1.02f;
            float y = middle() - h * (float) lines.size() * 0.5f;
            g.setColour(l.exists() ? t.text : t.textDim);
            for (const auto& s : lines) { drawFit(g, s, { -1, y, room, h }, t.font(size, Weight::Bold), Justification::centredLeft); y += h; }
            g.setColour(t.textDim); drawFit(g, below, { 0, y + 3, room, 14 }, t.font(11.5f, Weight::Medium), Justification::centredLeft);
        }
        for (int row = 0; row <= (int) movers.size(); ++row) {
            const float y = rowY(row), light = lightRow(row) < 1 ? 0.4f : 1.f;
            g.setColour(t.text.withMultipliedAlpha(light)); drawFit(g, detail::sourceName(ctx, rowSource(row)), { 0, y - 14, room, 15 }, t.font(13, Weight::Medium), Justification::centredLeft);
            g.setColour(t.textDim.withMultipliedAlpha(light)); drawFit(g, rowText(row), { 0, y + 1, room, 13 }, t.font(11, Weight::Medium), Justification::centredLeft);
        }
        if (hidden > 0) { g.setColour(hover.kind == Hit::More ? t.text : t.textDim); drawFit(g, "+" + String(hidden) + " more", { 0, bottom() + 4, room, 14 }, t.font(11, Weight::Medium), Justification::centredLeft); }
    }
    static String shortName(int p) { return bare(Influence::name(p)).replace("warp 1 amount", "warp 1").replace("warp 2 amount", "warp 2"); }
    // What a ribbon moves; while a moment is pointed at, where it stood then.
    String rowText(int row) const {
        const int dest = rowDest(row); const auto& l = life();
        if (hover.t >= 0 && l.exists() && hover.t < l.length && ! over(l, row, hover.t)) {
            const auto f = l.upTo(hover.t, l.dt);
            if (! f.empty()) return dest == kLoudness ? "loudness " + percent(f.back().src[SrcEnv1]) : shortName(dest) + " " + influence.heard(dest, influence.liveNorm(dest, f), f);
        }
        if (row == 0) return "loudness";
        const int more = (int) movers[(size_t) row - 1].slots.size() - 1;
        return shortName(dest) + (more > 0 ? " +" + String(more) : String());
    }

    // ---- stages and keys ----
    struct Label { double at = 0, until = -1; String name, value; int weight = 1; int stage = 0; int start = -1; float px = 0, w = 0; };     // px: where the text begins
    static constexpr int kKey = 100, kEcho = 101, kEnd = 102;                                                       // `stage` beyond Envelope::Stage
    std::vector<Label> list() const {
        std::vector<Label> v; const Life& l = life(); const bool real = l.exists();
        const auto env = [&](int p, const Probe::Frame* f) { return toPlain(P::env(0, p), f != nullptr ? influence.liveNorm(P::env(0, p), { f, 1 }) : ctx.proc.param(P::env(0, p)).getValue()); };
        if (real && phrase(l)) { for (size_t i = 0; i < l.starts.size(); ++i) { String s; for (const int k : l.starts[i].keys) s << (s.isEmpty() ? "" : " ") << keyName(k); v.push_back({ l.starts[i].at, -1, l.starts[i].keys.size() > 3 ? String((int) l.starts[i].keys.size()) + " keys" : s, {}, 2, kKey, (int) i }); } }
        else {
            const auto& stages = real ? l.stages : forecast.stages; const double up = real ? l.keyUp : forecast.keyUp, gone = real ? l.voicesEnd : forecast.end;
            const int newest = real && ! l.stages.empty() ? l.stages.back().start : 0;                        // the stages are those of the newest note, as are the modulators
            if (real && l.starts.size() > 1) for (size_t i = 0; i < l.starts.size(); ++i) { String s; for (const int k : l.starts[i].keys) s << (s.isEmpty() ? "" : " ") << keyName(k); v.push_back({ l.starts[i].at, -1, s, {}, 4, kKey, (int) i }); }
            for (size_t i = 0; i < stages.size(); ++i) {
                if (stages[i].start != newest) continue;
                const auto& s = stages[i]; const Probe::Frame* f = real && ! l.frames.empty() ? &l.frames[(size_t) l.column(s.at + l.dt)] : nullptr;
                const float hold = env(P::EnvSustain, f); const bool flat = hold > 0.98f;
                const double next = i + 1 < stages.size() ? stages[i + 1].at : (up > s.at ? up : -1);
                const auto measured = [&](int p) { if (! real) return seconds((double) env(p, f)); if (next < 0) return String(); const double d = next - s.at, set = (double) env(p, f); return seconds(std::abs(d - set) < jmax(0.002, set * 0.02) ? set : d); };
                switch ((Envelope::Stage) s.stage) {
                    case Envelope::Delay: if (env(P::EnvDelay, f) > 0.0005f) v.push_back({ s.at, next, "Wait", measured(P::EnvDelay), 1, s.stage, s.start }); break;
                    case Envelope::Attack: v.push_back({ s.at, next, "Attack", measured(P::EnvAttack), 3, s.stage, s.start }); break;
                    case Envelope::Hold: if (env(P::EnvHold, f) > 0.0005f && ! flat) v.push_back({ s.at, next, "Hold", measured(P::EnvHold), 1, s.stage, s.start }); break;
                    case Envelope::Decay: if (! flat) { v.push_back({ s.at, next, "Decay", measured(P::EnvDecay), 2, s.stage, s.start }); break; } [[fallthrough]];
                    case Envelope::Sustain:
                        if (flat && ! v.empty() && v.back().stage == Envelope::Sustain) break;                      // a decay that has nowhere to fall is part of holding on
                        v.push_back({ s.at, up > s.at ? up : -1, hold < 0.01f ? "Faded out" : "Sustain", hold < 0.01f ? String() : percent(hold), 2, Envelope::Sustain, s.start }); break;
                    case Envelope::Release: case Envelope::Idle: default: break;
                }
            }
            if (up >= 0 && (real || v.empty() || v.back().name != "Faded out")) v.push_back({ up, gone, "Release", ! real ? seconds((double) env(P::EnvRelease, nullptr)) : (gone >= 0 ? released(gone - up) : String()), 4, Envelope::Release, 0 });
        }
        if (real && ended(l) && l.length - l.voicesEnd > 0.06 && l.heard - l.voicesEnd > 0.06 && tailName().isNotEmpty()) v.push_back({ l.voicesEnd, silent(l) ? l.heard : -1, tailName(), silent(l) ? seconds(l.heard - l.voicesEnd) : String(), 4, kEcho, 0 });
        if (real && silent(l)) v.push_back({ l.heard, -1, "Silence", {}, 3, kEnd, 0 });
        std::stable_sort(v.begin(), v.end(), [](const Label& a, const Label& b) { return a.at < b.at; });
        if (real && silent(l)) {                          // what the envelope does after the last sound is not worth a mark
            const auto end = std::find_if(v.begin(), v.end(), [](const Label& a) { return a.stage == kEnd; }); const double at = end->at;
            v.erase(end + 1, v.end());
            v.erase(std::remove_if(v.begin(), v.end(), [at](const Label& a) { return a.stage == Envelope::Sustain && a.value.isEmpty() && at - a.at < 0.15; }), v.end());
        }
        return v;
    }
    String released(double d) const { const double set = (double) ctx.proc.param(P::env(0, P::EnvRelease)).plain(); return seconds(std::abs(d - set) < jmax(0.002, set * 0.02) ? set : d); }
    // The effects that can go on after a note. Empty: none is on, what little remains is only the end of the note.
    String tailName() const {
        const auto rings = [&](int u) { return isOn(P::fx(u, P::FxOn)) && live(P::fx(u, P::FxMix)) > 0.005f; };
        const bool d = rings(P::FxDelay), r = rings(P::FxReverb);
        if (d || r) return d && r ? "Delay and reverb" : (d ? "Delay" : "Reverb");
        for (const int u : { (int) P::FxHyper, (int) P::FxFlanger, (int) P::FxPhaser, (int) P::FxChorus, (int) P::FxShift }) if (rings(u)) return bare(String(fxName(u))).upToFirstOccurrenceOf(" /", false, false);
        return {};
    }
    // Every text starts at its mark; where marks crowd, texts move aside and the weakest give way.
    std::vector<Label> placed(std::vector<Label> v) const {
        const auto& t = ctx.theme; const float right = (float) getWidth();
        v.erase(std::remove_if(v.begin(), v.end(), [&](const Label& a) { return a.at > span * 1.0001; }), v.end());
        const bool notes = life().exists() && phrase(life());
        for (auto& a : v) a.w = textWidth(t.font(a.stage == kKey ? 11.f : 12.f, Weight::Medium), a.name) + (a.value.isEmpty() ? 0.f : 4 + textWidth(t.font(12, Weight::Medium), a.value));
        for (;;) {
            float at = axisLeft(); size_t worst = v.size(); bool tight = false;
            for (size_t i = 0; i < v.size(); ++i) { v[i].px = jmax(x(v[i].at) - (v[i].at > 0 ? 1.f : 0.f), at); at = v[i].px + v[i].w + (notes ? 8.f : 13.f); }
            for (size_t i = v.size(); i-- > 0;) { const float limit = (i + 1 < v.size() ? v[i + 1].px - (notes ? 8.f : 13.f) : right) - v[i].w; if (v[i].px > limit) v[i].px = limit; if (v[i].px < axisLeft() - 0.5f) tight = true; }
            for (size_t i = 0; i < v.size(); ++i) if (std::abs(v[i].px - x(v[i].at)) > (notes ? 10.f : 130.f)) { tight = true; }
            if (! tight || v.empty()) return v;
            // the least important of those that stand away from their mark
            for (size_t i = 0; i < v.size(); ++i) if (std::abs(v[i].px - x(v[i].at)) > 1.5f || (i + 1 < v.size() && std::abs(v[i + 1].px - x(v[i + 1].at)) > 1.5f)) if (worst == v.size() || v[i].weight < v[worst].weight || (notes && v[i].weight == v[worst].weight && i % 2 == 1 && worst % 2 == 0)) worst = i;
            v.erase(v.begin() + (std::ptrdiff_t) (worst == v.size() ? v.size() - 1 : worst));
        }
    }
    void marks(Graphics& g) {
        const auto& t = ctx.theme; const Life& l = life(); const bool real = l.exists();
        if (const Life* o = ghost()) {                    // what the grey shape is
            const double to = jmin(o->heard, span), from = jmax(l.length, l.heard);
            const String s = l.turned || o->turned ? "the page before" : "the note before"; const auto f = t.font(11, Weight::Medium); const float w = textWidth(f, s);
            if (x(to) - x(from) > w + 40) { float low = 0; for (float px = x(to) - w - 10; px < x(to); px += 4) low = jmax(low, skin(*o, time(px), false)); g.setColour(t.textDim.withMultipliedAlpha(0.8f)); drawFit(g, s, { x(to) - w - 6, middle() + low + 6, w + 1, 14 }, f, Justification::centredLeft); }
        }
        float last = -10;
        const auto line = [&](double at, float alpha) {
            const float px = x(at); if (px > (float) getWidth()) return;
            g.setColour(t.text.withAlpha(alpha)); g.fillRect(Rect(px - 0.5f, 22, 1, 7));
            if (px - last < 3) return;                    // two lines side by side would look like a bar
            last = px;
            g.setColour(t.text.withAlpha(alpha * 0.42f)); g.fillRect(Rect(px - 0.5f, 29, 1, rowY(0) - 29));
        };
        for (const auto& a : every) line(a.at, 0.9f);
        for (const auto& a : texts) {
            const bool lit = hover.kind == Hit::None || hover.kind == Hit::Moment || hover.kind == Hit::More || ((hover.kind == Hit::Stage || hover.kind == Hit::Note) && std::abs(hover.t0 - a.at) < 1e-9 && hover.index == a.stage) || (hover.kind == Hit::Row && hover.index == 0);
            const auto f = t.font(a.stage == kKey ? 11.f : 12.f, Weight::Medium); const float w = textWidth(f, a.name), px = x(a.at);
            g.setColour(t.text.withMultipliedAlpha((real ? 1.f : 0.7f) * (lit ? 1.f : 0.4f))); drawFit(g, a.name, { a.px, 0, w + 1, 16 }, f, Justification::centredLeft);
            g.setColour(t.textDim.withMultipliedAlpha(lit ? 1.f : 0.4f)); if (a.value.isNotEmpty()) drawFit(g, a.value, { a.px + w + 4, 0, a.w - w - 3, 16 }, f, Justification::centredLeft);
            if (std::abs(a.px - px) > 2) { g.setColour(t.text.withAlpha(0.45f)); g.drawLine(a.px + 1, 17, px, 22.5f, 1.f); }
            else { g.setColour(t.text.withAlpha(0.9f)); g.fillRect(Rect(px - 0.5f, 17, 1, 6)); }
        }
    }

    // ---- the moved filters, as lines through the spectrum ----
    struct Track { int param, source; };
    // One line at a time stays readable: that of the strongest ribbon, or of the one pointed at.
    std::vector<Track> tracks(bool pointed = true) const {
        std::vector<Track> v;
        for (const auto& m : movers) for (const int slot : m.slots) { const int d = ctx.proc.route(slot).dest; if (cutOf(d) != nullptr && std::none_of(v.begin(), v.end(), [d](const Track& q) { return q.param == d; })) v.push_back({ d, m.source }); }
        if (pointed && hover.kind == Hit::Row && hover.index > 0) std::stable_partition(v.begin(), v.end(), [this](const Track& q) { return moves(hover.index, q.param); });
        if (pointed && hover.kind == Hit::Trace) std::stable_partition(v.begin(), v.end(), [this](const Track& q) { return q.param == hover.index; });
        if (v.size() > 1) v.resize(1);
        return v;
    }
    // Where the filter really cuts: the cutoff, shifted by key tracking.
    float cutHz(const Cut& c, const Probe::Frame& f) const {
        const float hz = toPlain(c.param, influence.liveNorm(c.param, { &f, 1 })) * influence.keyShift(c.param, { &f, 1 });
        return jlimit(20.f, 20000.f, hz);
    }
    float skin(const Life& l, double t, bool upper) const { const double c = jmax(0.0, t / l.dt - 0.5); const size_t a = (size_t) jmin((double) l.sound.size() - 1, c), b = jmin(l.sound.size() - 1, a + 1); const auto h = [&](size_t i) { return thickness(upper ? l.sound[i].left : l.sound[i].right); }; return lerp(h(a), h(b), (float) jmin(1.0, c - (double) a)) * half(); }
    float trackY(const Life& l, const Cut& c, double t, bool upper) const { return middle() + (upper ? -1.f : 1.f) * unitOf(hzBand(cutHz(c, l.frames[(size_t) l.column(t)]))) * skin(l, t, upper); }
    void traces(Graphics& g) {
        const Life& l = life(); if (l.frames.empty() || lightBody() >= 1) return;                   // otherwise it is part of the film
        const auto clip = g.getClipBounds().toFloat();
        for (const auto& q : tracks()) {
            if (spacing(l, rowOf(q.source)) < 1.6f * kClose) continue;
            const Cut& c = *cutOf(q.param); const double end = jmin(l.heard, drawn(l), perVoice(q.param) && l.voicesEnd >= 0 ? l.voicesEnd : 1e9);
            const float from = jmax(axisLeft(), clip.getX() - 3), to = jmin(x(end), clip.getRight() + 3), step = 1.f;
            if (to - from < 1) continue;
            const bool lit = hover.kind == Hit::Moment || (hover.kind == Hit::Trace && hover.index == q.param) || (hover.kind == Hit::Row && moves(hover.index, q.param));
            for (const bool upper : { true, false }) {
                Path p; bool first = true;
                for (float px = std::floor(from - axisLeft()) + axisLeft() + 0.5f; px <= to; px += step) { if (perVoice(q.param) && ! voiced(l, jmax(0.0, time(px)))) { first = true; continue; } const float y = trackY(l, c, jmax(0.0, time(px)), upper); if (first) p.startNewSubPath(px, y); else p.lineTo(px, y); first = false; }
                g.setColour(ctx.theme.bg.withAlpha(lit ? 0.55f : 0.2f)); g.strokePath(p, juce::PathStrokeType(3.6f, juce::PathStrokeType::curved));
                g.setColour(ctx.theme.sourceColour(q.source).withMultipliedAlpha(lit ? 1.f : 0.3f)); g.strokePath(p, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved));
            }
        }
    }
    bool moves(int row, int param) const { if (row <= 0) return false; for (const int slot : movers[(size_t) row - 1].slots) if (ctx.proc.route(slot).dest == param) return true; return false; }

    // ---- strings from the peaks of one ribbon to what it moves ----
    int focus() const { if (hover.kind == Hit::Row) return hover.index; if (hover.kind == Hit::Trace) { for (int r = 1; r <= (int) movers.size(); ++r) if (moves(r, hover.index)) return r; return 0; } return hover.kind == Hit::None || hover.kind == Hit::Moment ? (movers.empty() ? 0 : 1) : 0; }
    std::vector<double> peaks(const Life& l, int row) const {
        std::vector<double> v; double top = -1; size_t a = 0, b = 0; bool rising = true; double low = 2;
        const size_t n = (size_t) l.column(jmin(l.heard, l.length)) + 1;
        for (size_t i = 0; i < n && i < l.pulls.size(); ++i) {
            const double r = reading(l, row, i).second;
            if (rising) { if (r > top + 0.02) { top = r; a = b = i; } else if (r > top - 0.02) b = i; else if (r < top - 0.3) { v.push_back(((double) (a + b) * 0.5 + 0.5) * l.dt); rising = false; low = r; } }
            else { low = jmin(low, r); if (r > low + 0.3) { rising = true; top = r; a = b = i; } }
        }
        return v;
    }
    void threads(Graphics& g) {
        const int row = focus(); const Life& l = life();
        if (row == 0 || l.frames.empty()) return;
        const auto at = peaks(l, row); const auto clip = g.getClipBounds().toFloat();
        if (at.size() > (hover.kind == Hit::Row ? 60u : 24u)) return;                                               // a fence would hide more than it shows
        const Cut* cut = nullptr; for (const int slot : movers[(size_t) row - 1].slots) if (cut == nullptr) cut = cutOf(ctx.proc.route(slot).dest);
        const Colour c = ctx.theme.sourceColour(rowSource(row));
        for (const double t : at) {
            const float px = x(t); if (px < axisLeft() + 10 || px < clip.getX() - 5 || px > clip.getRight() + 5 || over(l, row, t)) continue;
            const float to = cut != nullptr ? trackY(l, *cut, t, false) : middle() + skin(l, t, false), from = rowY(row) - (float) reading(l, row, (size_t) l.column(t)).second * thickest() * 0.5f + 1;
            g.setColour(ctx.theme.bg.withAlpha(0.6f)); g.fillRect(Rect(px - 1.5f, to, 3, from - to));
            g.setColour(c); g.fillRect(Rect(px - 0.5f, to, 1, from - to)); g.fillEllipse(Rect(5, 5).withCentre({ px, to }));
        }
    }

    // ---- before the first note: what the settings will do, hollow and dashed ----
    void foretell(Graphics& g) {
        const auto& t = ctx.theme; if (forecast.frames.empty() || ! g.clipRegionIntersects({ (int) axisLeft(), (int) kTop, getWidth(), (int) (bottom() - kTop) })) return;
        const double end = jmin(forecast.end, span); const int n = jmax(2, (int) ((x(end) - axisLeft()) / 1.5f));
        const auto outline = [&](float cy, float tall, Colour c, float width, const auto& value) {
            for (const float side : { -1.f, 1.f }) {
                Path p, q; p.startNewSubPath(axisLeft(), cy);
                for (int i = 0; i <= n; ++i) { const double at = end * i / n; p.lineTo(x(at), cy + side * tall * value(forecast.frames[(size_t) jlimit(0, (int) forecast.frames.size() - 1, (int) (at / forecast.dt))])); }
                const float dash[] { 3.f, 3.f }; juce::PathStrokeType(width).createDashedStroke(q, p, dash, 2);
                g.setColour(c); g.fillPath(q);
            }
        };
        outline(middle(), half() * 0.8f, t.textDim, 1.3f, [](const Probe::Frame& f) { return std::pow(f.src[SrcEnv1], 0.602f); });
        for (const auto& q : tracks()) outline(middle(), half() * 0.8f, t.sourceColour(q.source), 1.3f, [&](const Probe::Frame& f) { return std::pow(f.src[SrcEnv1], 0.602f) * unitOf(hzBand(cutHz(*cutOf(q.param), f))); });
        for (int row = 0; row <= (int) movers.size(); ++row) {
            const auto c = t.sourceColour(rowSource(row)).withMultipliedAlpha(lightRow(row) < 1 ? 0.3f : 0.85f);
            if (row == 0) { outline(rowY(0), thickest() * 0.5f, c, 1.f, [](const Probe::Frame& f) { return f.src[SrcEnv1]; }); continue; }
            const auto& m = movers[(size_t) row - 1]; const float range = jmax(1e-4f, m.hi - m.lo);
            outline(rowY(row), thickest() * 0.5f, c, 1.f, [&](const Probe::Frame& f) { return jlimit(0.f, 1.f, (f.routed[(size_t) m.slots.front()] - m.lo) / range); });
        }
    }

    void axis(Graphics& g) {
        const auto& t = ctx.theme; if (! g.clipRegionIntersects({ (int) axisLeft(), (int) bottom(), getWidth(), (int) kAxis })) return;
        double step = 0.01; const double steps[] { 2, 2.5, 2 }; for (int i = 0; step / span * axisWidth() < 84; ++i) step *= steps[i % 3];
        g.setColour(t.textDim);
        for (int i = 0; i * step <= span * 1.0001; ++i) {
            const double v = i * step; const float px = x(v); const String s = i == 0 ? String(life().turned ? "0 s" : "key down") : (v < 0.9995 && step < 0.0995 ? String(juce::roundToInt(v * 1000)) + " ms" : String(v, step < 0.95 ? (step < 0.045 ? 2 : 1) : 0) + " s");
            const float w = textWidth(t.font(11, Weight::Medium), s), left = jmin(px - (i == 0 ? 0.f : w * 0.5f), (float) getWidth() - w - 1);
            if (hover.t >= 0 && left < x(hover.t) + 26 && left + w > x(hover.t) - 26) continue;                    // the moment pointed at stands here
            drawFit(g, s, { jmin(px - (i == 0 ? 0.f : w * 0.5f), (float) getWidth() - w - 1), bottom() + 4, w + 1, 14 }, t.font(11, Weight::Medium), Justification::centredLeft);
        }
    }
    void cursor(Graphics& g) {
        const Life& l = life(); if (hover.t < 0 || ! l.exists() || l.frames.empty()) return;
        const auto& t = ctx.theme; const float px = x(hover.t); const auto f = t.font(11.5f, Weight::Bold);
        g.setColour(t.bg.withAlpha(0.6f)); g.fillRect(Rect(px - 1.5f, kTop, 3, bottom() - kTop));
        g.setColour(t.text); g.fillRect(Rect(px - 0.5f, kTop, 1, bottom() + 3 - kTop));
        for (const auto& q : tracks()) if (! perVoice(q.param) || voiced(l, hover.t)) for (const bool upper : { true, false }) {
            const Pt at(px, trackY(l, *cutOf(q.param), hover.t, upper));
            g.setColour(t.bg); g.fillEllipse(Rect(10, 10).withCentre(at)); g.setColour(t.sourceColour(q.source)); g.fillEllipse(Rect(7, 7).withCentre(at));
        }
        const String s = seconds(hover.t); const float w = textWidth(f, s) + 1, at = jlimit(axisLeft(), (float) getWidth() - w, px - w * 0.5f);
        g.setColour(t.text); drawFit(g, s, { at, bottom() + 4, w, 14 }, f, Justification::centredLeft);
    }

    // ================================================================ pointing
    struct Hit {
        enum Kind { None, Moment, Row, Stage, Note, Trace, More } kind = None;
        int index = 0;                                    // Row: which; Stage: Envelope::Stage or kEcho, kEnd; Note: which start; Trace: the filter's parameter
        double t = -1, t0 = -1;                           // the moment pointed at; where the stage begins
        bool operator==(const Hit& o) const { return kind == o.kind && index == o.index && std::abs(t - o.t) < 1e-9 && std::abs(t0 - o.t0) < 1e-9; }
    };
    static constexpr int kNothing = -1000;

    Hit find(Pt p) const {
        const Life& l = life(); const bool real = l.exists();
        double t = p.x >= axisLeft() ? time(p.x) : -1.0; if (! real || t > l.length) t = -1;
        if (p.y >= bottom()) return p.x < kGutter && hidden > 0 && p.y < bottom() + kAxis ? Hit { Hit::More, 0, -1, -1 } : Hit {};
        if (p.y >= rowsTop()) return { Hit::Row, jlimit(0, (int) movers.size(), (int) ((p.y - rowsTop()) / rowHeight())), t, -1 };
        if (p.y < kTop - 4) { for (const auto& a : texts) if (p.x >= a.px - 4 && p.x <= a.px + a.w + 6) return { a.stage == kKey ? Hit::Note : Hit::Stage, a.stage == kKey ? a.start : a.stage, -1, a.at }; return {}; }
        if (t < 0) return {};
        for (const auto& q : tracks()) if (! perVoice(q.param) || voiced(l, t)) for (const bool upper : { true, false }) if (std::abs(trackY(l, *cutOf(q.param), t, upper) - p.y) < 6) return { Hit::Trace, q.param, t, -1 };
        return { Hit::Moment, 0, t, -1 };
    }

    struct Reason { float weight; int param; Cause cause; };
    // Everything that shapes the sound at a moment, strongest first.
    std::vector<Reason> reasons(double t) const {
        std::vector<Reason> v; const auto f = life().upTo(t, 1.0); if (f.empty()) return v;
        std::vector<int> params { kLoudness };
        for (int s = 0; s < kNumModSlots; ++s) if (const auto r = ctx.proc.route(s); r.active() && relevance(r.dest) > 0.36f && std::find(params.begin(), params.end(), r.dest) == params.end()) params.push_back(r.dest);
        for (const int p : params) for (auto& c : influence.causes(p, f)) {
            float w = p == kLoudness ? c.weight : relevance(p) * jmax(size(p, c.low, c.high), 0.5f * size(p, jmin(0.f, c.now), jmax(0.f, c.now)));
            if (p == kLoudness && c.source == SrcEnv1) { const float level = f.back().src[SrcEnv1], earlier = f[f.size() - jmin(f.size(), (size_t) (0.05 / life().dt) + 1)].src[SrcEnv1]; w = std::abs(level - earlier) < 0.01f ? 0.1f + 0.4f * (1 - f.back().src[SrcEnv1]) : 1.f; }
            if (w > 0.02f) v.push_back({ w, p, c });
        }
        std::stable_sort(v.begin(), v.end(), [](const Reason& a, const Reason& b) { return a.weight > b.weight; });
        return v;
    }
    // Two slots that connect the same things would read as the same sentence twice.
    static bool repeats(const std::vector<Reason>& v, const Reason& r) {
        for (const auto& q : v) { if (&q == &r) return false; if (q.param == r.param && q.cause.source == r.cause.source) return true; }
        return false;
    }
    // As many sentences as the quiet line has room for.
    String joined(const std::vector<String>& v, const String& lead = {}) const {
        const auto f = ctx.theme.font(12.f, Weight::Medium); String s;
        for (const auto& t : v) { const String next = s.isEmpty() ? lead + t : s + "  " + t; if (s.isNotEmpty() && textWidth(f, next) > (float) getWidth()) break; s = next; }
        return s;
    }
    static int editorOf(int source, int slot) {
        if (isEnv(source)) return P::env(source - SrcEnv1, P::EnvAttack);
        if (isLfo(source)) return P::lfo(source - SrcLfo1, P::LfoRate);
        if (isMacro(source)) return P::macro(source - SrcMacro1);
        return P::amt(jmax(0, slot));
    }
    int edits(const Hit& h) const {
        switch (h.kind) {
            case Hit::Row: return h.index == 0 ? P::env(0, P::EnvAttack) : editorOf(rowSource(h.index), movers[(size_t) h.index - 1].slots.front());
            case Hit::Trace: return h.index;
            case Hit::Stage:
                if (h.index == kEcho) return isOn(P::fx(P::FxReverb, P::FxOn)) ? P::fx(P::FxReverb, P::RevDecay) : (isOn(P::fx(P::FxDelay, P::FxOn)) ? P::fx(P::FxDelay, P::DelFeedback) : kNothing);
                return h.index == kEnd ? kNothing : P::env(0, h.index == Envelope::Delay ? P::EnvDelay : (h.index == Envelope::Attack ? P::EnvAttack : (h.index == Envelope::Hold ? P::EnvHold : (h.index == Envelope::Decay ? P::EnvDecay : (h.index == Envelope::Sustain ? P::EnvSustain : P::EnvRelease)))));
            case Hit::Note: return isOn(P::arp(P::ArpOn)) ? P::arp(P::ArpOn) : kNothing;
            case Hit::More: return P::AmtBase;
            case Hit::Moment: { if (! voiced(life(), h.t)) return edits({ Hit::Stage, kEcho, -1, -1 }); const auto r = reasons(h.t); return r.empty() ? kNothing : r.front().param; }
            case Hit::None: default: return kNothing;
        }
    }

    void speak() {
        const Life& l = life(); const bool real = l.exists();
        if (hover.kind == Hit::None) { speakNow(); return; }
        spokenStage = -1;
        why = hover.kind == Hit::Moment ? reasons(hover.t) : std::vector<Reason>();
        const String when = hover.t >= 0 ? "At " + seconds(hover.t) + ": " : String();
        if (hover.kind == Hit::Moment) {
            if (! voiced(l, hover.t)) {
                const float down = gainToDb(l.sound[(size_t) l.column(hover.t)].level() / jmax(1e-6f, l.loudest));
                std::vector<String> also; for (const int u : { (int) P::FxDelay, (int) P::FxReverb }) if (isOn(P::fx(u, P::FxOn))) also.push_back(influence.sentence(P::fx(u, P::FxMix), l.upTo(hover.t, 1.0)));
                say(when + "the note has ended. This is " + (tailName().isEmpty() ? String("the last of it") : tailName().toLowerCase()) + ", " + String(juce::roundToInt(-down)) + " dB below the loudest moment.", joined(also)); return;
            }
            const auto& r = why; std::vector<String> rest; for (size_t i = 1; i < r.size() && rest.size() < 3; ++i) if (! repeats(r, r[i])) rest.push_back(r[i].cause.text);
            say(r.empty() ? when + "nothing is moving the sound." : when + r.front().cause.text, joined(rest, "Then: ")); return;
        }
        if (hover.kind == Hit::Row || hover.kind == Hit::Trace) {
            const int dest = hover.kind == Hit::Trace ? hover.index : rowDest(hover.index), src = hover.kind == Hit::Trace ? (int) SrcNone : rowSource(hover.index);
            if (! real) {
                std::vector<String> also; if (hover.index > 0) for (const int slot : movers[(size_t) hover.index - 1].slots) also.push_back(Influence::name(ctx.proc.route(slot).dest));
                String to; for (size_t i = 0; i < also.size() && i < 4; ++i) to << (i == 0 ? "" : (i + 1 == also.size() ? " and " : ", ")) << also[i]; if (also.size() > 4) to << " and " << (int) also.size() - 4 << " more";
                say(hover.index == 0 ? String("Env 1 will shape the loudness of the next note like this.") : capital(influence.source(src)) + " will move " + to + (isLfo(src) ? ", " + influence.rate(src - SrcLfo1) : String()) + ".", "Click to edit it."); return;
            }
            const double t = hover.t >= 0 ? hover.t : (l.voicesEnd >= 0 ? jmax(0.0, (l.keyUp > 0 ? l.keyUp : l.voicesEnd) - 0.002) : l.length); const auto f = l.upTo(t, 1.0);
            std::vector<String> first, more;
            for (const auto& c : influence.causes(dest, f)) (src == SrcNone || c.source == src || (hover.index > 0 && c.slot == movers[(size_t) hover.index - 1].slots.front()) ? first : more).push_back(c.text);
            if (hover.index > 0 && src != SrcNone) for (const int slot : movers[(size_t) hover.index - 1].slots) if (const int d = ctx.proc.route(slot).dest; d != dest) for (const auto& c : influence.causes(d, f)) if (c.slot == slot) first.push_back(c.text);
            String head = when;
            if (hover.kind == Hit::Trace) {
                const auto& c = *cutOf(dest); const float set = toPlain(dest, influence.liveNorm(dest, f)), real_ = cutHz(c, f.back());
                head << Influence::name(dest) << " is at " << influence.value(dest, influence.liveNorm(dest, f)) << (std::abs(std::log2(real_ / set)) > 0.08f ? ", which for this key cuts at " + influence.value(dest, toNorm(dest, real_)) : String()) << ".";
                say(capital(head), joined(first)); return;
            }
            if (first.empty()) first.push_back(capital(influence.source(src)) + " leaves " + Influence::name(dest) + " alone here.");
            const String one = first.front(); first.erase(first.begin()); first.insert(first.end(), more.begin(), more.end());
            say(head + one, joined(first, "Also: ")); return;
        }
        if (hover.kind == Hit::More) {
            String s; int n = 0; auto all_ = rank(real ? recorded(l) : expected()); for (const auto& m : all_) if (std::none_of(movers.begin(), movers.end(), [&](const Mover& q) { return q.source == m.source; })) s << (n++ == 0 ? "" : ", ") << influence.source(m.source);
            say(s.isEmpty() ? String("These hardly moved the sound.") : "These moved the sound less: " + s + ".", still()); return;
        }
        if (hover.kind == Hit::Note) {
            if (! juce::isPositiveAndBelow(hover.index, (int) l.starts.size())) return;
            const auto& s = l.starts[(size_t) hover.index]; String k; for (const int q : s.keys) k << (k.isEmpty() ? "" : ", ") << keyName(q);
            say(k + (s.keys.size() > 1 ? " start here" : " starts here") + (s.at > 0 ? ", " + seconds(s.at) + (l.turned ? " into this page" : " after the first key") : String()) + ", hit at " + percent(s.velocity) + ".", influence.sentence(kLoudness, l.upTo(s.at + 0.02, 0.02))); return;
        }
        speakStage();
    }
    void speakStage() {
        const Life& l = life(); const bool real = l.exists(); Label a; for (const auto& q : list()) if (q.stage == hover.index && std::abs(q.at - hover.t0) < 1e-9) a = q;
        const float sustain = real && ! l.frames.empty() ? toPlain(P::env(0, P::EnvSustain), influence.liveNorm(P::env(0, P::EnvSustain), l.upTo(a.at + l.dt, l.dt))) : ctx.proc.param(P::env(0, P::EnvSustain)).plain();
        const String knob = "This is Env 1. Click to change ", in = a.value.isEmpty() ? String(".") : " in " + a.value + ".";
        switch (hover.index) {
            case Envelope::Delay: say("The note waits " + a.value + " after the key press before it starts.", knob + "DELAY."); break;
            case Envelope::Attack: say("Attack: from the key press the note rises to its full level" + in, knob + "ATTACK."); break;
            case Envelope::Hold: say("Hold: the note stays at its full level for " + a.value + ".", knob + "HOLD."); break;
            case Envelope::Decay: say("Decay: the note falls to " + percent(sustain) + in, knob + "DECAY."); break;
            case Envelope::Sustain:
                if (sustain < 0.01f) say("The note has faded out by itself, although the key is still down.", "SUSTAIN of Env 1 is at 0 %. Click to change it.");
                else say("Sustain: the note stays at " + percent(sustain) + " for as long as the key is down" + (real && a.until > 0 ? ", here " + seconds(a.until - a.at) + "." : String(".")), knob + "SUSTAIN."); break;
            case Envelope::Release: say("Release: the key goes up here and the note fades out" + in, knob + "RELEASE."); break;
            case kEcho: say("The note itself has ended here. What you still hear is " + tailName().toLowerCase() + (a.value.isEmpty() ? "." : ", for another " + a.value + "."), "Drawn without colour, because nothing of it comes from the note any more."); break;
            case kEnd: say("From here on nothing can be heard, " + seconds(l.heard) + " after the key press" + (l.keyUp < 0 || l.keyUp > l.heard ? ", although the key is still down." : "."), "The output has fallen below -72 dB."); break;
            default: break;
        }
    }
    // What shaped the sound without moving: a remark, not a ribbon.
    String still() const {
        std::vector<int> v; for (int s = 0; s < kNumModSlots; ++s) if (const auto r = ctx.proc.route(s); r.active()) for (const int q : { r.source, r.aux }) if (q != SrcNone && q != SrcConstant && (fixed(q) || isMacro(q)) && std::none_of(movers.begin(), movers.end(), [q](const Mover& m) { return m.source == q; }) && std::find(v.begin(), v.end(), q) == v.end()) v.push_back(q);
        if (v.empty()) return {};
        String s; for (size_t i = 0; i < v.size() && i < 8; ++i) s << (i == 0 ? "" : ", ") << influence.source(v[i]);
        return "Set once for the whole note, without moving: " + s + ".";
    }
    static String capital(const String& s) { return s.substring(0, 1).toUpperCase() + s.substring(1); }

    // Nothing pointed at: what is happening now.
    void speakNow() {
        const Life& l = life(); const String how = "Thickness is loudness, left ear above, right ear below. The strands run from the low tones in the core to the high ones at the skin.";
        if (! l.exists()) { say("Play a note. Env 1 will shape its loudness like this.", movers.empty() ? "The dashed lines are a forecast from the settings. Nothing else moves this sound." : "The dashed lines are a forecast from the settings: " + String((int) movers.size() + hidden) + (movers.size() + (size_t) hidden == 1 ? " more modulator" : " more modulators") + " will move the sound."); return; }
        if (silent(l) || ! l.open) {
            if (l.heard <= 0) { say("Nothing could be heard.", "The voices played, but no sound came out."); return; }
            const double held = l.keyUp > 0 ? l.keyUp : l.heard, tail = l.heard - l.voicesEnd;
            if (phrase(l)) say(String((int) l.starts.size()) + " notes" + (l.turned ? " on this page." : " in " + seconds(l.heard) + "."), how);
            else say("Held for " + seconds(held) + ", heard for " + seconds(l.heard) + (tail > 0.05 && tailName().isNotEmpty() ? ": the last " + seconds(tail) + " are " + tailName().toLowerCase() + "." : "."), how);
            return;
        }
        if (ended(l)) { const String over_ = phrase(l) ? "The last note has ended." : "The note has ended."; say(tailName().isEmpty() ? over_ : over_ + " What you still hear is " + tailName().toLowerCase() + ".", how); return; }
        if (phrase(l)) {                                  // the same words for every note, or they could not be read
            const auto v = [&](int p) { return ctx.proc.param(P::env(0, p)).plain(); }; const float hold = v(P::EnvSustain);
            String s = "Env 1 shapes every note: up in " + seconds((double) v(P::EnvAttack)) + ", " + (hold > 0.98f ? "held at full level" : (hold < 0.01f ? "faded out within " : "down to " + percent(hold) + " in ") + seconds((double) v(P::EnvDecay))) + ", gone " + seconds((double) v(P::EnvRelease)) + " after the key goes up.";
            std::vector<String> who; for (const auto& m : movers) if (who.size() < 3) who.push_back(capital(influence.source(m.source)) + " moves " + Influence::name(ctx.proc.route(m.slots.front()).dest) + (isLfo(m.source) ? ", " + influence.rate(m.source - SrcLfo1) : String()) + ".");
            say(s, joined(who)); return;
        }
        const int stage = watch.latest().voices[0].stage;                                                          // running numbers four times a second are enough
        if (spokenStage == stage && l.length - spokenAt < 0.25 && l.length >= spokenAt) return;
        spokenStage = stage; spokenAt = l.length;
        const auto r = reasons(l.length); std::vector<String> rest; for (const auto& q : r) if (q.param != kLoudness && q.cause.moving && rest.size() < 2 && ! repeats(r, q)) rest.push_back(q.cause.text);
        say(influence.sentence(kLoudness), joined(rest));
    }

    static constexpr float kRef = 0.158f;                 // -16 dB: the thickest the first note of a sound gets, unless it is louder
    Recorder rec;
    std::array<float, kNumParams> knobs {}; std::array<ModRoute, kNumModSlots> routes {}; std::string sound; bool stale = true;
    std::vector<Mover> movers; int hidden = 0;
    double span = 2, target = 2, dirtyFrom = 1e9, ranked = 0; float ref = kRef, base = 10, scale = 1; bool all = true, labels = false;
    std::vector<Label> every, texts; size_t labelled = 0;   // all marks, and the texts that found room
    juce::Image film; std::array<float, kRows> spaces {}; std::array<Ramp, 9> ramp; Ramp old;
    std::optional<Pt> pointer; Hit hover; std::vector<Reason> why; uint32_t pinned = 0, shownId = 0, scaledFor = 0; double idle = 0, spokenAt = -1; int spokenStage = -1;
};

} // namespace

std::unique_ptr<Visual> makeLifeline(Ctx& c, Watch& w) { return std::make_unique<Lifeline>(c, w); }

} // namespace ui::viz
