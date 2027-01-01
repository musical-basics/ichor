// Organism: who is changing the sound?
//
// The cell reads from the inside out, the way the sound travels. Angle is frequency everywhere: bass at the bottom, treble at the top,
// the left channel on the left and the right one on the right. Nucleus: the sources, each sending out its measured partials. Wall: the main
// filter, thick where it holds back. Skin: how far the amp is open. Coats: one ring per effect, pushed out where it adds and in where it takes
// away. Spikes: what comes out of the plugin, in the colour of whoever made it. Beyond the outline a radius is an age: echoes and reverb.
// On the left stand the actors: an LFO is its shape bent into an orbit, an envelope a shell drawn once per note, with an arm to what they pull.
#include "OrganismParts.h"
#include "ui/kit/ControlsDetail.h"
#include "ui/kit/DisplaysUtil.h"

namespace ui::viz {

using namespace ichor;
using namespace organism;
using detail::drawFit;
using juce::Graphics;
using juce::Justification;
using juce::Path;
using juce::String;

float OrganismMap::angle(float hz) { return angleOfStep(stepOf(hz)); }

namespace {

constexpr float kWide = 984, kTall = 474;                       // the picture is laid out in these and scaled to fit
constexpr Pt kCentre { 505, 237 };
const Rect kCell { 170, 0, 630, kTall };                        // drawn as pixels
constexpr float kGlyphX = 196, kPartsX = 806, kFar = 274;       // the actors' column, the list of parts, the end of the atmosphere
constexpr float kRest = 0.62f;                                  // size of the silent body
constexpr int kSeeds = 6, kSub = 3, kNoise = 4, kStrike = 5;
constexpr int PartWall = kSeeds, PartSkin = PartWall + 1, PartFx = PartSkin + 1, PartOut = PartFx + P::kNumFx;        // parts of the picture; the sources are 0..5
constexpr int kActor = 100;                                     // focus: kActor + source for an actor, else a part

bool isEnv(int s) { return s >= SrcEnv1 && s <= SrcEnv4; }
bool isLfo(int s) { return s >= SrcLfo1 && s <= SrcLfo8; }
float ease(float x) { x = jlimit(0.f, 1.f, x); return x * x * (3 - 2 * x); }
float loud(float db, float hz) { return std::pow(jlimit(0.f, 1.f, (glow(db, hzBand(hz)) - 0.2f) / 0.6f), 1.35f); }        // size of a partial: the 40 dB that matter
String percent(float v) { return String(juce::roundToInt(v * 100)) + " %"; }
String number(float v) { return v < 9.95f ? String(v, 1) : String(juce::roundToInt(v)); }
String signedDb(float v) { return (v < -0.05f ? String::fromUTF8("\xe2\x88\x92") : String("+")) + number(std::abs(v)) + " dB"; }

struct Stream { float hz = 0, step = 0, angle = 0, stagger = 0; int voice = 0, number = 0; std::array<float, 2> raw {}, out {}, pass {}; };      // raw, out: dB before and after the own filter. pass: 0..1 of it gets through the main filter

struct Response {                                               // of a filter, as it stands
    static constexpr int kPoints = 192;
    FilterParams set { -1 }; double rate = 0; std::array<float, kPoints> db {};
    bool update(const FilterParams& p, double sr) {
        auto same = [](float a, float b) { return std::abs(a - b) <= 1e-4f * jmax(1.f, std::abs(b)); };
        if (p.type == set.type && same(p.cutoff, set.cutoff) && same(p.res, set.res) && same(p.drive, set.drive) && same(p.var, set.var) && same(p.mix, set.mix) && sr == rate) return false;
        set = p; rate = sr;
        for (int i = 0; i < kPoints; ++i) db[(size_t) i] = filterMagnitudeDb(p, hzOf(((float) i + 0.5f) * kSteps / kPoints - 0.5f), sr);
        return true;
    }
    float at(float step) const { return db[(size_t) jlimit(0, kPoints - 1, (int) ((step + 0.5f) * kPoints / kSteps))]; }
};

struct Seed {                                                   // a sound source
    int kind = 0, route = 0; bool own = false;                  // own: its own filter is on
    Pt at; float r = 0, level = 0; double flow = 0;
    Spectrum raw, out; Response filter; std::vector<Stream> streams;
};

struct Coat {                                                   // an effect
    static constexpr int kBands = 96;
    int unit = 0; float r = 0; int before = TapFxIn;
    Spectrum out; std::array<std::array<float, kBands>, 2> now {}, low {}, high {};           // change in dB, and its range over the last moments
    int born = 0; float mean = 0, most = 0, mostHz = 0, swing = 0;      // most: where it can be heard, not where it is largest on paper
};

struct Grip { int part = -1, other = -1, param = -1, slot = -1; };                        // other: a source that is held instead of a part
struct Actor {
    int source = 0; bool large = false; float potential = 0, weight = 0, size = 0, pull = 0;
    Rect row; Pt at; std::vector<Grip> grips; String name, targets, note;
    float radius() const { return large ? 9.f + 13.f * size : 4.5f + 4.5f * size; }
};
struct Line { int part = 0; String name, value; Rect row; };

struct Moment { double at = -1; std::array<float, 2> level { kSilence, kSilence }; std::array<std::array<float, 32>, 2> bands; };
class Past {                                                    // what went into an effect with a memory, one entry a frame
public:
    void clear() { for (auto& m : ring) m.at = -1; }
    Moment& push() { head = (head + 1) % ring.size(); return ring[head]; }
    const Moment* find(double t) const {                        // the entry that covers a moment
        for (size_t k = 0; k < ring.size(); ++k) { const auto& m = ring[(head + ring.size() - k) % ring.size()]; if (m.at < 0) return nullptr; if (m.at <= t + 1e-6) return k == 0 && t - m.at > 0.05 ? nullptr : &m; }
        return nullptr;
    }
private:
    std::array<Moment, 160> ring; size_t head = 0;
};

class Organism final : public OrganismVisual {
public:
    Organism(Ctx& c, Watch& w) : OrganismVisual(c, w) { scatter(); }

    OrganismMap map() const override {
        const auto [k, o] = fit();
        OrganismMap m; m.centre = o + kCentre * k; m.unit = k; m.skin = skin * k; m.wall = wallOn ? wall * k : 0.f; m.outline = outline * k; m.reach = spikes() * k; m.pace = pace * k;
        for (const auto& e : echoes) { m.echoes.push_back(e); m.echoes.back().radius *= k; }
        for (const auto& a : cast) m.actors.push_back({ a.source, o + a.at * k, a.radius() * k });
        for (const auto& x : coats) m.coats.push_back({ x.unit, x.r * k });
        for (const auto& s : seeds) m.seeds.push_back({ s.kind, o + s.at * k, s.r * k });
        return m;
    }

    void structureChanged() override { build(); chooseCast(); measure(); refresh(); }
    void shown(bool on) override { if (on) { for (auto& p : seen) p.fill({}); delayPast.clear(); reverbPast.clear(); heardAt = -1; refresh(); } }

    void advance() override {
        ++frame;
        if (activeKey() != key) { build(); chooseCast(); }
        followPulls();
        if (frame % 15 == 0) chooseCast();
        measure();
        const bool moving = audible || std::abs(skin - drawnSkin) > 0.05f || settling;
        if (moving) { stale = true; drawnSkin = skin; repaint(area({ kGlyphX - 24, 0, kPartsX - 6 - kGlyphX + 24, kTall })); }
        else if (watch.running() && anyLfo) { stale = true; repaint(area({ kGlyphX - 24, 0, 48, kTall })); }       // only the moons move
        for (auto& a : cast) if (isEnv(a.source)) if (const auto n = stageName(a.source); n != a.note) { a.note = n; repaint(area(a.row)); }
        describeParts();
        speak();
    }

private:
    // ================================================================ what there is
    // Everything the structure depends on that is a parameter and not announced by structureChanged().
    uint64_t activeKey() const {
        uint64_t k = 1469598103934665603ull;
        auto add = [&](int v) { k = (k ^ (uint64_t) (uint32_t) v) * 1099511628211ull; };
        for (int i = 0; i < kNumOsc; ++i) { for (const int p : { P::OscOn, P::OscFiltOn, P::OscRoute, P::OscTable }) add(asInt(plain(P::osc(i, p)))); add(isOn(P::oscMore(i, P::OmOwn))); }
        for (const int p : { P::sub(P::SubOn), P::sub(P::SubRoute), P::sub(P::SubShape), P::noise(P::NoiOn), P::noise(P::NoiRoute), P::noise(P::NoiType), P::strike(P::StrOn), P::strike(P::StrRoute), P::strike(P::StrType), P::filt(P::FltOn), P::filt(P::FltType) }) add(asInt(plain(p)));
        for (const int u : ctx.proc.fxOrder()) if (isOn(P::fx(u, P::FxOn))) add(u + 1);
        return k;
    }
    float plain(int p) const { return toPlain(p, now(p)); }
    // Knob plus modulation at the newest moment.
    // Between notes envelopes and LFOs have nothing to act on, so per-voice parameters rest where knobs and macros put them.
    float now(int p) const {
        const auto& f = watch.latest(); const float knob = ctx.proc.param(p).getValue(); if (f.end == 0) return knob;
        if (f.note != 0 || ! perVoice(p)) return influence.liveNorm(p, Influence::Frames(&f, 1));
        float v = knob; for (int s = 0; s < kNumModSlots; ++s) if (const auto r = ctx.proc.route(s); r.active() && r.dest == p && ! isEnv(r.source) && ! isLfo(r.source)) v += f.routed[(size_t) s];
        return jlimit(0.f, 1.f, v);
    }

    void build() {
        key = activeKey();
        std::vector<Seed> next;
        auto add = [&](int kind, bool on, int route, bool own) { if (on) { Seed s; s.kind = kind; s.route = route; s.own = own; next.push_back(std::move(s)); } };
        for (int i = 0; i < kNumOsc; ++i) add(i, asBool(plain(P::osc(i, P::OscOn))), asInt(plain(P::osc(i, P::OscRoute))), asBool(plain(P::osc(i, P::OscFiltOn))));
        add(kSub, asBool(plain(P::sub(P::SubOn))), asInt(plain(P::sub(P::SubRoute))), false);
        add(kNoise, asBool(plain(P::noise(P::NoiOn))), asInt(plain(P::noise(P::NoiRoute))), false);
        add(kStrike, asBool(plain(P::strike(P::StrOn))), asInt(plain(P::strike(P::StrRoute))), false);
        const int n = (int) next.size();
        constexpr float size[] { 0, 30, 19, 18, 16.5f, 15.5f, 14.5f }, off[] { 0, 0, 21.5f, 24, 27, 29.5f, 31.5f };
        constexpr float place[7][6] { {}, { 0 }, { 0, 180 }, { 330, 210, 90 }, { 0, 270, 180, 90 }, { 342, 270, 198, 126, 54 }, { 330, 270, 210, 150, 90, 30 } };      // oscillators where arms from the left reach them without crossing another
        for (int i = 0; i < n; ++i) {
            const float a = juce::degreesToRadians(place[n][i]);
            next[(size_t) i].r = size[n]; next[(size_t) i].at = kCentre + Pt(std::sin(a), -std::cos(a)) * off[n];
        }
        seeds = std::move(next);
        nucleus = n == 0 ? 20.f : off[n] + size[n];
        wallOn = asBool(plain(P::filt(P::FltOn)));

        coats.clear();
        const auto order = activeFx(); const auto count = (float) order.size();
        const float pitch = order.empty() ? 0.f : jlimit(4.6f, 12.f, 66.f / count), depth = pitch * count;
        fullSkin = 142.f - 0.45f * jmax(0.f, depth - 36.f);
        int before = TapFxIn; float r = fullSkin + 6 + pitch * 0.5f; coatPitch = pitch;
        for (const int u : order) { Coat c; c.unit = u; c.r = r; c.before = before; before = tapAfter(u); r += pitch; coats.push_back(std::move(c)); }
        outline = fullSkin + 6 + depth + pitch * 0.35f;                                      // a ring pushed out as far as it goes stays inside
        for (size_t i = 0; i < (size_t) kNumLfo; ++i) shapes[i].bake(ctx.proc.lfoShape((int) i));
        listParts();
        stale = true;
    }
    float spikes() const { return kTall * 0.5f - 2 - outline; }

    int partOf(int p, int& other) const {
        other = -1; p = P::homeOf(p);
        if (p == kLoudness) return PartSkin;
        if (p < P::SubBase) return p / P::kOscCount;
        if (p < P::NoiseBase) return kSub;
        if (p < P::FiltBase) return kNoise;
        if (p >= P::StrikeBase && p < P::StrikeBase + P::kStrikeCount) return kStrike;
        if (p < P::EnvBase) return PartWall;
        if (p < P::LfoBase) { other = SrcEnv1 + (p - P::EnvBase) / P::kEnvCount; return -1; }
        if (p < P::MacroBase) { other = SrcLfo1 + (p - P::LfoBase) / P::kLfoCount; return -1; }
        if (p < P::AmtBase) { other = SrcMacro1 + p - P::MacroBase; return -1; }
        if (p < P::ArpBase) { other = ctx.proc.route(p - P::AmtBase).source; return -1; }
        if (p < P::GloBase) return -1;
        if (p < P::FxBase) return p == P::glo(P::GloVolume) || p == P::glo(P::GloLimiter) ? (int) PartOut : p == P::glo(P::GloVelSens) ? (int) PartSkin : 0;
        if (p >= P::StepBase && p < P::FxMoreBase) { other = SrcStep1 + (p - P::StepBase) / P::kStepCount; return -1; }
        for (int u = 0; u < P::kNumFx; ++u) if (p >= P::fxBase(u) && p < P::fxBase(u) + P::kFxCounts[u]) return PartFx + u;
        return -1;
    }

    // ================================================================ who there is
    void followPulls() {
        const auto& last = watch.latest();
        const size_t at = (size_t) (frame % (int) kWindow);
        const bool any = watch.sounding();
        for (int s = 0; s < kNumModSlots; ++s) {
            const auto r = ctx.proc.route(s); auto& p = pulls[(size_t) s]; auto& w = seen[(size_t) s];
            if (! r.active()) { p = {}; w.fill({}); continue; }
            const bool voice = perVoice(r.dest); const bool counts = any || (! voice && audible);
            auto share = [&](const Probe::Frame& f) { return counts ? (voice ? f.routed : f.fxRouted)[(size_t) s] : 0.f; };
            p.now = share(last); w[at] = { p.now, p.now };
            for (const auto& f : watch.fresh()) if (f.note != 0 || ! voice) { const float v = share(f); w[at].first = jmin(w[at].first, v); w[at].second = jmax(w[at].second, v); }
            float lo = w[at].first, hi = w[at].second; for (const auto& x : w) { lo = jmin(lo, x.first); hi = jmax(hi, x.second); }
            p.weight = jmax(hi - lo, 0.7f * std::abs(p.now)); p.moving = hi - lo > 0.008f;
        }
        for (size_t e = 0; e < (size_t) kNumEnv; ++e) {
            const float v = last.src[SrcEnv1 + e]; stir[e] = jmax(stir[e] * 0.86f, std::abs(v - envWas[e]) > 0.0015f ? 1.f : 0.f); envWas[e] = v;
        }
        for (auto& a : cast) {
            float weight = 0, pull = 0;
            for (const auto& g : a.grips) { const float n = strength(a, g); pull = jmax(pull, std::abs(n)); weight = jmax(weight, g.slot >= 0 ? pulls[(size_t) g.slot].weight : (any ? std::abs(n) : 0.f)); }
            a.weight = weight; a.pull = pull;
            const float want = std::sqrt(jmin(1.f, weight * 2));
            a.size += (want - a.size) * 0.16f;                  // the window is a second long already; this only keeps the glyph from twitching
        }
    }
    // The share right now, signed; for the amp its gain.
    float strength(const Actor& a, const Grip& g) const {
        if (g.slot >= 0) return pulls[(size_t) g.slot].now;
        const auto& f = watch.latest(); if (f.note == 0) return 0;
        return a.source == SrcEnv1 ? f.src[SrcEnv1] : 0.5f * plain(P::glo(P::GloVelSens)) * f.velocity;
    }

    void chooseCast() {
        std::vector<Actor> all;
        const auto& f = watch.latest();
        for (int s = 1; s < kNumSources; ++s) {
            Actor a; a.source = s;
            if (s == SrcEnv1) { a.grips.push_back({ PartSkin, -1, kLoudness, -1 }); a.potential = 2; }
            const float sens = ctx.proc.param(P::glo(P::GloVelSens)).getValue();
            if (s == SrcVelocity && sens > 0.01f) { a.grips.push_back({ PartSkin, -1, kLoudness, -1 }); a.potential = 0.1f * sens; }
            for (const int k : ctx.proc.routesFrom(s)) {
                const auto r = ctx.proc.route(k); Grip g; g.slot = k; g.param = r.dest;
                const float depth = std::abs(toPlain(P::amt(k), now(P::amt(k)))), aux = r.aux == SrcNone ? 1.f : std::abs(sourceNow(f, r.aux));
                const bool scales = r.source != s;
                if (scales) g.other = r.source; else g.part = partOf(r.dest, g.other);
                a.grips.push_back(g);
                const float typical = isEnv(s) || isLfo(s) ? 1.f : 0.7f * (scales ? 0.5f : 1.f) * (s == SrcModWheel || s == SrcAftertouch || s == SrcPitchBend || (s >= SrcMacro1 && s <= SrcMacro8) ? std::abs(sourceNow(f, s)) : 0.5f);
                a.potential = jmax(a.potential, depth * aux * typical * (g.part < 0 ? 0.4f : 1.f));
            }
            if (a.grips.empty()) continue;
            a.large = s == SrcEnv1 || ((isEnv(s) || isLfo(s)) && a.potential > 0.02f);
            all.push_back(std::move(a));
        }
        // Too many for the column: first closer together, then the weakest leave.
        std::stable_sort(all.begin(), all.end(), [](const Actor& a, const Actor& b) { return a.large && ! b.large; });
        float big = 62, small = 27; more = 0;
        const auto height = [&] { float h = 0; for (const auto& a : all) h += a.large ? big : small; return h + (more > 0 ? 20.f : 0.f); };
        while (height() > kTall) {
            if (big > 50) { big -= 2; continue; }
            if (small > 22) { small -= 1; continue; }
            const bool anySmall = std::any_of(all.begin(), all.end(), [](const Actor& a) { return ! a.large; });
            auto least = all.end(); for (auto i = all.begin(); i != all.end(); ++i) if (i->large != anySmall && (least == all.end() || i->potential < least->potential)) least = i;
            all.erase(least); ++more;
        }
        float y = 0.5f * (kTall - height()); anyLfo = false;
        for (auto& a : all) {
            const float h = a.large ? big : small;
            a.row = { 0, y, kGlyphX - 28, h }; a.at = { kGlyphX, y + h * 0.5f }; y += h;
            anyLfo = anyLfo || isLfo(a.source);
            for (const auto& old : cast) if (old.source == a.source) { a.size = old.size; a.weight = old.weight; a.pull = old.pull; }
            const auto n = influence.source(a.source); a.name = shortName(a.source, n);
            a.targets = targetsOf(a);
            a.note = isLfo(a.source) ? influence.rate(a.source - SrcLfo1) : isEnv(a.source) ? stageName(a.source) : String();
        }
        moreY = y;
        const bool same = all.size() == cast.size() && std::equal(all.begin(), all.end(), cast.begin(), [](const Actor& a, const Actor& b) { return a.source == b.source && a.row == b.row && a.targets == b.targets && a.note == b.note && a.name == b.name; });
        cast = std::move(all);
        if (! same) { stale = true; repaint(stage()); }
    }
    static float sourceNow(const Probe::Frame& f, int s) { return f.end > 0 ? f.src[(size_t) s] : (s == SrcConstant ? 1.f : 0.f); }
    static String shortName(int s, const String& full) {
        switch (s) {
            case SrcVelocity: return "Velocity"; case SrcNote: return "Key"; case SrcModWheel: return "Mod wheel"; case SrcPitchBend: return "Pitch bend"; case SrcAftertouch: return "Aftertouch";
            case SrcRandom: return "Chance"; case SrcAlternate: return "Every other"; case SrcConstant: return "Constant";
            default: return full.upToFirstOccurrenceOf(" (M", false, false);
        }
    }
    String targetsOf(const Actor& a) const {
        auto grips = a.grips;
        std::stable_sort(grips.begin(), grips.end(), [&](const Grip& x, const Grip& y) { return depthOf(x) > depthOf(y); });
        juce::StringArray names;
        for (const auto& g : grips) names.addIfNotAlreadyThere(targetName(g));
        String s = names[0]; int shown = 1;
        if (names.size() > 1 && s.length() + names[1].length() < 27) { s << ", " << names[1]; ++shown; }
        if (names.size() > shown) s << " +" << names.size() - shown;
        return s;
    }
    float depthOf(const Grip& g) const { return g.slot < 0 ? 2.f : std::abs(ctx.proc.param(P::amt(g.slot)).plain()) * (g.part < 0 ? 0.4f : 1.f); }
    String targetName(const Grip& g) const {
        if (g.param == kLoudness) return "loudness";
        if (g.other >= 0 && (g.param < P::EnvBase || g.param >= P::AmtBase)) return "reach of " + shortName(g.other, influence.source(g.other));
        const String n = Influence::name(g.param); return n.startsWith("the ") ? n.substring(4) : n;
    }

    // ================================================================ what is heard
    void measure() {
        const auto& f = watch.latest();
        const bool was = audible;
        if (watch.running()) stopped = 0; else if (audible && ++stopped < 10) return;       // between two large buffers of the host nothing is new, but nothing is over either
        // A delay is silent between two repeats and still has something to say.
        if (f.numVoices > 0 || watch.level(TapOut) > -84.f) heardAt = watch.now();
        const double pause = present(PartFx + P::FxDelay) ? jmin(8.0, 1.1 * jmax(delayTime(0), delayTime(1)) + 0.1) : present(PartFx + P::FxReverb) ? 0.5 : 0.0;
        audible = watch.running() && heardAt > 0 && watch.now() - heardAt <= pause && watch.now() >= heardAt;
        float gain = 0; for (int i = 0; i < jmin((int) Probe::kVoices, (int) f.numVoices); ++i) gain = jmax(gain, f.voices[(size_t) i].gain);
        amp = jlimit(0.f, 1.f, gain);
        const float size = kRest + (1 - kRest) * amp;
        skin = fullSkin * size; wall = (fullSkin - 22) * size;
        settling = was != audible;

        const auto& v = f.voices[0];
        semis = (f.note != 0 ? v.pitch : 60.f) + common(f);
        auto tracked = [&](float hz, float follow) { return jlimit(20.f, 20000.f, hz * std::exp2(follow * (semis - 60) / 12)); };
        if (wallOn) settling |= mainFilter.update({ asInt(plain(P::filt(P::FltType))), tracked(plain(P::filt(P::FltCutoff)), plain(P::filt(P::FltKey))), plain(P::filt(P::FltRes)), plain(P::filt(P::FltDrive)), plain(P::filt(P::FltVar)), plain(P::filt(P::FltMix)) }, watch.sampleRate());
        for (auto& s : seeds) if (s.own) {
            const auto p = [&](int k) { return plain(P::osc(s.kind, k)); };
            settling |= s.filter.update({ asInt(p(P::OscFiltType)), tracked(p(P::OscCutoff), p(P::OscFiltKey)), p(P::OscRes), p(P::OscDrive), p(P::OscVar), p(P::OscFiltMix) }, watch.sampleRate());
        }
        listEchoes();
        if (! audible) { if (was) hush(); rest(); return; }
        awake = 1;

        const double end = watch.now(); const auto dt = (float) watch.elapsed();
        ear.listen(watch, TapOut, end, out); ear.listen(watch, TapFxIn, end, fxIn); ear.listen(watch, TapDirect, end, direct);
        if (wallOn) { ear.listen(watch, TapMainIn, end, mainIn); ear.listen(watch, TapMainOut, end, mainOut); }
        for (auto& s : seeds) {
            ear.listen(watch, s.kind < kNumOsc ? TapOscOut + s.kind : (int) TapSub + s.kind - kSub, end, s.out);
            if (s.own) ear.listen(watch, TapOsc + s.kind, end, s.raw);
            s.level = 0; for (int i = 0; i < kSteps; i += 4) s.level = jmax(s.level, loud(s.out.near((float) i), hzOf((float) i)));
            s.flow += dt * (float) (s.level > 0.02f ? 5 + 21 * s.level : 0);
            findStreams(s, f);
        }
        const Spectrum* before = &fxIn;
        for (auto& c : coats) { ear.listen(watch, tapAfter(c.unit), end, c.out); compare(c, *before, dt); before = &c.out; }
        remember(end);
        findOrigins();
    }
    void hush() {
        for (auto* s : { &out, &fxIn, &direct, &mainIn, &mainOut }) s->clear();
        for (auto& s : seeds) { s.out.clear(); s.raw.clear(); s.streams.clear(); s.level = 0; }
        for (auto& c : coats) { c.out.clear(); c.born = 0; c.mean = c.most = c.swing = 0; }
        for (auto& o : origin) o.fill(-1);
        wetReverb = { kSilence, kSilence }; settling = true;
    }
    // The picture falls asleep over a quarter of a second instead of at once.
    void rest() {
        if (awake <= 0) return;
        const float was = std::exchange(awake, jmax(0.f, awake - 4.f * (float) watch.elapsed()));
        for (auto& c : coats) for (auto* a : { &c.now, &c.low, &c.high }) for (auto& side : *a) for (auto& x : side) x *= awake / was;
        settling = true;
    }
    // What moves the pitch of every note alike.
    float common(const Probe::Frame& f) const {
        const float b = f.src[SrcPitchBend];
        return b * plain(P::glo(b >= 0 ? P::GloBendUp : P::GloBendDown)) + plain(P::glo(P::GloTune)) * 0.01f + plain(P::glo(P::GloTranspose)) + plain(P::glo(P::GloPitch));
    }

    // The partials of a source: first where the pitch says they are, then any strong peak that is somewhere else (FM, ring modulation, older notes).
    void findStreams(Seed& s, const Probe::Frame& f) {
        s.streams.clear();
        if (s.kind == kNoise || s.out.silent || f.numVoices == 0) return;            // a spectrum remembers a note a little longer than it lasts
        float transpose = 0; bool track = true;
        if (s.kind == kSub) transpose = 12 * plain(P::sub(P::SubOctave)) + plain(P::sub(P::SubSemi));
        else if (s.kind != kStrike) { const auto p = [&](int k) { return plain(P::osc(s.kind, k)); }; transpose = 12 * p(P::OscOctave) + p(P::OscSemi) + p(P::OscPitch) + 0.01f * p(P::OscFine); track = asBool(p(P::OscKeytrack)); }
        std::array<bool, kSteps + 1> taken {};
        const float shared = common(f), floor = jmax(-84.f, s.out.peak - 66);
        auto add = [&](float hz, float step, int voice, int number) {
            Stream x; x.hz = hz; x.step = step; x.angle = angleOfStep(step); x.voice = voice; x.number = number;
            x.stagger = std::fmod((float) voice * 0.37f + (float) s.kind * 0.21f, 1.f);
            for (int side = 0; side < 2; ++side) {
                x.out[(size_t) side] = s.out.near(side, step); x.raw[(size_t) side] = s.own ? s.raw.near(side, step) : x.out[(size_t) side];
                x.pass[(size_t) side] = s.route == RouteFilter && wallOn ? through(side, step) : 1.f;
            }
            if (jmax(jmax(x.out[0], x.out[1]), jmax(x.raw[0], x.raw[1])) > floor) s.streams.push_back(x);
        };
        for (int v = 0; v < jmin((int) Probe::kVoices, (int) f.numVoices); ++v) {
            const float base = noteToHz((track ? f.voices[(size_t) v].pitch + shared : 60.f) + transpose);
            float last = -9;
            for (int k = 1; k < 700; ++k) {
                const float hz = base * (float) k; if (hz > kHighHz) break;
                const float step = stepOf(hz); if (step < 0) continue;
                const int i = juce::roundToInt(step);
                if (step - last < 1.7f || taken[(size_t) i]) continue;                 // closer than the dots are wide: one stream stands for them
                last = step; taken[(size_t) i] = true; if (i > 0) taken[(size_t) i - 1] = true; if (i + 1 < kSteps) taken[(size_t) i + 1] = true;
                add(hz, step, v, k);
            }
        }
        for (int i = 2; i < kSteps - 2; ++i) {
            const auto at = [&](int k) { return jmax(s.out.db[0][(size_t) k], s.out.db[1][(size_t) k]); };
            const float v = at(i);
            if (v < jmax(-72.f, s.out.peak - 42) || v < at(i - 1) || v <= at(i + 1) || v < jmax(at(i - 2), at(i + 2)) + 1 || taken[(size_t) i] || taken[(size_t) i - 1] || taken[(size_t) i + 1]) continue;
            add(hzOf((float) i), (float) i, 0, 1000 + i);
        }
    }
    // How much of a partial the main filter lets through: measured in front of it and behind it, or from its curve where there is nothing to measure.
    float through(int side, float step) const {
        const float a = mainIn.near(side, step), b = mainOut.near(side, step), curve = mainFilter.at(step);
        const float db = a > jmax(-90.f, mainIn.peak - 60) ? jmin(b - a, curve + 8) : curve;      // a spectrum is some 50 ms behind a fast filter: nothing passes a wall that has already closed
        return jlimit(0.f, 1.6f, 1 + db / 27);
    }

    void compare(Coat& c, const Spectrum& in, float dt) const {
        const float keep = std::exp(-dt / 0.45f), floor = jmax(-88.f, jmax(in.peak, c.out.peak) - 62);
        float sum = 0, weight = 0, best = 0; c.most = c.swing = 0;
        for (int side = 0; side < 2; ++side) for (int b = 0; b < Coat::kBands; ++b) {
            float a = 1e-12f, z = 1e-12f;
            for (int k = b * 4; k < b * 4 + 4; ++k) { a += dbPower(in.db[(size_t) side][(size_t) k]); z += dbPower(c.out.db[(size_t) side][(size_t) k]); }
            const float da = 10 * std::log10(a), dz = 10 * std::log10(z), there = ease((jmax(da, dz) - floor) / 16);
            const float d = jlimit(-24.f, 24.f, dz - da) * there;
            auto &n = c.now[(size_t) side][(size_t) b], &lo = c.low[(size_t) side][(size_t) b], &hi = c.high[(size_t) side][(size_t) b];
            n = d; lo = jmin(d, d + (lo - d) * keep); hi = jmax(d, d + (hi - d) * keep);
            sum += dbPower(dz) * d; weight += dbPower(dz);
            const float hz = hzOf((float) b * 4 + 1.5f), heard = loud(jmax(da, dz), hz);
            if (std::abs(d) * heard > best) { best = std::abs(d) * heard; c.most = d; c.mostHz = hz; }
            if (heard > 0.25f) c.swing = jmax(c.swing, hi - lo);
        }
        c.mean = weight > 0 ? sum / weight : 0.f;
    }
    static float dbPower(float db) { return db <= kSilence ? 0.f : std::exp(db * 0.23025851f); }

    // Whose spike is it? A source's, in proportion to what it still has at that frequency, or the first effect's behind which something new appears.
    void findOrigins() {
        for (auto& c : coats) c.born = 0;
        for (int side = 0; side < 2; ++side) {
            int lastBorn = -9;
            for (int i = 0; i < kSteps; ++i) {
                const float hz = hzOf((float) i), step = (float) i;
                auto& o = origin[(size_t) side][(size_t) i]; o = -1;
                if (loud(out.db[(size_t) side][(size_t) i], hz) < 0.02f) continue;
                const Spectrum* before = &fxIn;
                if (direct.near(side, step) < fxIn.near(side, step) + 20) for (size_t k = 0; k < coats.size(); ++k) {
                    if (glow(before->near(side, step), hzBand(hz)) < 0.3f && glow(coats[k].out.near(side, step), hzBand(hz)) > 0.36f && coats[k].out.near(side, step) > before->near(side, step) + 12) {
                        o = PartFx + coats[k].unit;
                        if (i - lastBorn > 2) ++coats[k].born;
                        lastBorn = i; break;
                    }
                    before = &coats[k].out;
                }
                if (o >= 0) continue;
                float share[kSeeds] {}, total = 0;
                for (size_t k = 0; k < seeds.size(); ++k) { const auto& s = seeds[k]; float p = dbPower(s.out.near(side, step)); if (s.route == RouteFilter && wallOn) p *= dbPower(jlimit(-60.f, 24.f, mainOut.near(side, step) - mainIn.near(side, step))); share[k] = p; total += p; }
                if (total <= 0) { o = seeds.empty() ? (int) PartOut : seeds.front().kind; continue; }
                float pick = std::fmod((float) i * 0.618034f, 1.f) * total;            // neighbouring spikes share themselves out between the sources
                for (size_t k = 0; k < seeds.size(); ++k) { pick -= share[k]; if (pick <= 0) { o = seeds[k].kind; break; } }
                if (o < 0) o = seeds.back().kind;
            }
        }
        for (auto& c : coats) c.born = (c.born + 1) / 2;                               // both sides counted
    }

    // ---- echoes and reverb: beyond the outline a radius is an age ----
    static float wetGain(float mix) { return mix <= 0 ? 0.f : std::sin(juce::MathConstants<float>::halfPi * mix); }
    static float dryGain(float mix) { return mix <= 0.5f ? 1.f : (mix >= 1 ? 0.f : std::cos(juce::MathConstants<float>::pi * (mix - 0.5f))); }
    double delayTime(int side) const {
        if (! asBool(plain(P::fx(P::FxDelay, P::DelSync)))) return (double) plain(P::fx(P::FxDelay, side == 0 ? P::DelTimeL : P::DelTimeR));
        double s = (double) divisionBeats(asInt(plain(P::fx(P::FxDelay, side == 0 ? P::DelDivL : P::DelDivR)))) * 60.0 / jmax(1.0, (double) watch.latest().bpm);
        while (s > 8) s *= 0.5;
        return s;
    }
    void listEchoes() {
        echoes.clear(); pace = 80;
        if (! isOn(P::fx(P::FxDelay, P::FxOn))) return;
        const double l = delayTime(0), r = delayTime(1); const int mode = asInt(plain(P::fx(P::FxDelay, P::DelMode)));
        const float feed = plain(P::fx(P::FxDelay, P::DelFeedback)), room = kFar - outline;
        const double first = mode == 1 ? jmin(l, l + r) : jmin(l, r);
        while (first * pace > room * 0.85 && pace > 5) pace *= 0.5f;                   // very long delays: a slower scale, or nothing would show
        for (int side = 0; side < 2; ++side) {
            const double own = side == 0 ? l : r, other = side == 0 ? r : l;
            double t = mode == 1 && side == 1 ? l + r : own; float g = mode == 1 && side == 1 ? feed : 1.f;
            for (int k = 0; k < 40 && g > 0.02f; ++k) {
                const float at = outline + (float) (t * pace); if (at > kFar) break;
                if (echoes.empty() || echoes.back().side != side || at - echoes.back().radius >= 2.2f) echoes.push_back({ side, t, at, g });
                if (mode == 1) { t += l + r; g *= feed * feed; }
                else if (mode == 2) { t += k % 2 == 0 ? other : own; g *= feed; }
                else { t += own; g *= feed; }
            }
        }
    }
    void remember(double end) {
        for (const auto& c : coats) {
            if (c.unit != P::FxDelay && c.unit != P::FxReverb) continue;
            const int n = jlimit(64, (int) scratch[0].size(), juce::roundToInt(watch.sampleRate() * jlimit(0.01, 0.05, watch.elapsed())));
            const float dry = dryGain(plain(P::fx(c.unit, P::FxMix)));
            watch.audio(c.before, end, n, scratch[0].data(), scratch[1].data()); watch.audio(tapAfter(c.unit), end, n, scratch[2].data(), scratch[3].data());
            auto& past = c.unit == P::FxDelay ? delayPast : reverbPast; auto& m = past.push(); m.at = end - (double) n / watch.sampleRate();
            auto& wet = c.unit == P::FxDelay ? wetDelay : wetReverb;
            const Spectrum* in = &fxIn; for (const auto& y : coats) { if (y.unit == c.unit) break; in = &y.out; }
            for (size_t side = 0; side < 2; ++side) {
                const float *a = scratch[side].data(), *z = scratch[side + 2].data(); float pa = 0, pw = 0;
                for (int i = 0; i < n; ++i) { pa += a[i] * a[i]; const float d = z[i] - dry * a[i]; pw += d * d; }          // the dry signal passes untouched, so the rest is the effect's own
                m.level[side] = 10 * std::log10(pa / (float) n + 1e-12f); wet[side] = 10 * std::log10(pw / (float) n + 1e-12f);
                for (size_t b = 0; b < 32; ++b) { float v = kSilence; for (size_t k = b * 12; k < b * 12 + 12; ++k) v = jmax(v, in->db[side][k]); m.bands[side][b] = v; }
            }
        }
    }

    // ================================================================ drawing the cell
    std::pair<float, Pt> fit() const { const auto r = stage().toFloat(); const float k = jmin(r.getWidth() / kWide, r.getHeight() / kTall); return { k, { r.getX(), r.getY() + 0.5f * (r.getHeight() - kTall * k) } }; }
    juce::Rectangle<int> area(Rect r) const { const auto [k, o] = fit(); return (r * k + o).getSmallestIntegerContainer().getIntersection(stage()); }
    void refresh() { stale = true; repaint(); }
    float lit(int id) const { return focus < 0 || std::find(glowing.begin(), glowing.end(), id) != glowing.end() ? 1.f : 0.24f; }
    Colour colourOf(int part) const { const auto& t = ctx.theme; return part < kNumOsc ? t.osc[(size_t) part] : part == kSub ? t.sub : part == kNoise ? t.noise : part == kStrike ? t.accent : part == PartWall ? t.filter : part == PartSkin || part == PartOut ? t.text : t.fx; }

    template <class Radius> void ring(int side, Radius&& radius, float width, const Tone& tone, int points = 192, bool seams = true) {
        Pt last;
        const int from = seams ? -8 : 0, to = seams ? points + 8 : points;
        for (int i = from; i <= to; ++i) {
            const float s = ((float) i / (float) points) * kSteps - 0.5f;
            const float a = i < 0 ? kFrom * (1 + (float) i / 8) : i > points ? kTo + (juce::MathConstants<float>::pi - kTo) * (float) (i - points) / 8 : angleOfStep(s);
            const Pt p = kCentre + ray(side, a) * radius(jlimit(0.f, (float) kSteps - 1, s));
            if (i > from) ink.line(last, p, width, tone);
            last = p;
        }
    }
    void circle(float r, float width, const Tone& tone) { for (int side = 0; side < 2; ++side) ring(side, [r](float) { return r; }, width, tone, 96); }

    void drawCell(float pixels, Pt corner) {
        const auto& t = ctx.theme;
        ink.begin({ corner.x, corner.y, kCell.getWidth(), kCell.getHeight() }, pixels, t.bg);
        drawHaze(); drawEchoes(); drawSpikes(); drawCoats();
        circle(skin, 1.7f, ink.tone(t.text, lerp(0.55f, 0.95f, awake) * lit(PartSkin)));
        for (const auto& s : seeds) s.kind == kNoise ? drawDust(s) : drawStreams(s);
        if (wallOn) drawWall(mainFilter, kCentre, wall, 15, ink.tone(t.filter, 0.95f * lit(PartWall)), ink.tone(t.filter, 0.26f * lit(PartWall)), 4.4f);
        drawLeaders();
        const auto reaching = arms(); drawArms(reaching);
        for (const auto& s : seeds) drawSeed(s);                                       // arms pass behind the sources
        drawHands(reaching);
        for (const auto& a : cast) drawGlyph(a, lit(kActor + a.source) * lerp(0.5f, 0.45f + 0.55f * jmin(1.f, a.size * 1.6f), awake));
        ink.end();
    }

    // A partial is a line, not a hill: the slopes the analysis window gives it are made steeper.
    float needle(int side, int i) const {
        const auto& db = out.db[(size_t) side]; float top = db[(size_t) i];
        for (int k = jmax(0, i - 6); k <= jmin(kSteps - 1, i + 6); ++k) top = jmax(top, db[(size_t) k]);
        return loud(top - 3.4f * (top - db[(size_t) i]), hzOf((float) i));
    }
    void drawSpikes() {
        const auto& t = ctx.theme;
        const float len = spikes();
        circle(outline, 1.f, ink.tone(t.text, 0.42f * lit(PartOut)));
        if (out.silent) return;
        for (int side = 0; side < 2; ++side) for (int i = 0; i < kSteps; ++i) {
            const int o = origin[(size_t) side][(size_t) i]; if (o < 0) continue;
            const float v = needle(side, i);
            float foot = outline; if (o >= PartFx) for (const auto& c : coats) if (PartFx + c.unit == o) foot = c.r;
            const Pt d = ray(side, angleOfStep((float) i));
            if (v > 0.012f) ink.line(kCentre + d * foot, kCentre + d * (outline + v * len), 1.15f, ink.tone(colourOf(o), (0.5f + 0.5f * v) * jmax(lit(PartOut), lit(o))));
        }
    }

    void drawCoats() {
        const auto& t = ctx.theme;
        const float most = coatPitch * 0.74f, per = most / 10;
        for (const auto& c : coats) {
            const float on = lit(PartFx + c.unit);
            const Tone edge = ink.tone(t.fx, 0.75f * on), body = ink.tone(t.fx, 0.26f * on);
            for (int side = 0; side < 2; ++side) {
                const auto read = [&](const std::array<std::array<float, Coat::kBands>, 2>& v, float s) {
                    const float x = jlimit(0.f, (float) Coat::kBands - 1.001f, (s + 0.5f) / 4 - 0.5f); const auto i = (size_t) x; const float a = v[(size_t) side][i], b = v[(size_t) side][i + 1];
                    return c.r + jlimit(-most, most, (a + (b - a) * (x - (float) i)) * per);
                };
                for (int i = 0; i < kSteps; ++i) {
                    const float lo = read(c.low, (float) i), hi = read(c.high, (float) i); if (hi - lo < 0.8f) continue;
                    const Pt d = ray(side, angleOfStep((float) i)); ink.line(kCentre + d * lo, kCentre + d * hi, 1.5f, body);
                }
                ring(side, [&](float s) { return read(c.now, s); }, 1.f, edge);
            }
        }
    }

    void drawEchoes() {
        if (echoes.empty()) return;
        const auto& t = ctx.theme;
        const float wet = wetGain(plain(P::fx(P::FxDelay, P::FxMix))), on = lit(PartFx + P::FxDelay); const double end = watch.now();
        for (const auto& e : echoes) {
            float heard = 0;
            if (audible) if (const auto* m = delayPast.find(end - e.seconds)) heard = jlimit(0.f, 1.f, (m->level[(size_t) e.side] + 20 * std::log10(jmax(1e-4f, wet * e.strength)) + 60) / 45);
            const float a = (0.12f + 0.2f * std::sqrt(wet)) * e.strength + heard * 0.8f;
            for (int i = 0; i < 80; ++i) {                  // an arc to each side, like the sign for sound
                auto point = [&](int k) { return kCentre + ray(e.side, juce::MathConstants<float>::pi * (0.17f + 0.66f * (float) k / 80)) * e.radius; };
                const Pt p = point(i), q = point(i + 1);
                ink.line(p, q, 1.f + 1.6f * heard, ink.tone(t.text, a * fade(p) * ease((float) jmin(i, 79 - i) / 24) * on));
            }
        }
    }
    // Arcs and haze end softly at the picture's edges.
    static float fade(Pt p) { const float r = p.getDistanceFrom(kCentre); return ease(jmin(p.y, kTall - p.y) / 44) * ease((kFar + 14 - r) / 50); }

    void scatter() {
        constexpr int n = 80000;
        for (int i = 0; i < n; ++i) {
            const float u = std::fmod(0.5f + (float) i * 0.7548776662f, 1.f), v = std::fmod(0.5f + (float) i * 0.5698402910f, 1.f);
            const Pt p(kCentre.x + (u - 0.5f) * 2 * kFar, v * kTall), d = p - kCentre; const float r = d.getDistanceFromOrigin();
            if (r < 130 || r > kFar) continue;
            Grain g; g.at = p; g.r = r; g.side = d.x < 0 ? 0 : 1; g.rank = std::pow((float) i / (float) n, 1.5f);
            g.band = jlimit(0.f, 30.99f, (std::atan2(std::abs(d.x), d.y) - kFrom) / (kTo - kFrom) * 32 - 0.5f); g.edge = fade(p); g.pole = std::abs(d.x) < 20;
            grains.push_back(g);
        }
        juce::Random rnd(5);
        for (auto& m : dust) { m.side = rnd.nextInt(2); m.step = rnd.nextFloat() * kSteps; m.stagger = rnd.nextFloat(); m.size = 0.45f + 0.5f * rnd.nextFloat(); }
    }
    // What the reverb still holds, by age: everything that went in, minus 60 dB per DECAY. Shown at the level measured behind it.
    void drawHaze() {
        if (! isOn(P::fx(P::FxReverb, P::FxOn))) return;
        const float t60 = plain(P::fx(P::FxReverb, P::RevDecay)), wet = wetGain(plain(P::fx(P::FxReverb, P::FxMix))), on = lit(PartFx + P::FxReverb);
        constexpr int kAges = 48; std::array<std::array<std::array<float, 32>, 2>, kAges> hold {};
        const float width = (kFar - outline) / kAges; const double end = watch.now();
        if (audible) {
            std::array<float, 2> sum { 1e-12f, 1e-12f };
            std::array<const Moment*, kAges> past {};
            for (int k = 0; k < kAges; ++k) { const float age = ((float) k + 0.5f) * width / pace; past[(size_t) k] = reverbPast.find(end - (double) age); if (past[(size_t) k]) for (size_t s = 0; s < 2; ++s) sum[s] += dbPower(past[(size_t) k]->level[s] - 60 * age / t60); }
            for (int k = 0; k < kAges; ++k) if (past[(size_t) k]) for (size_t s = 0; s < 2; ++s) {
                const float age = ((float) k + 0.5f) * width / pace, gain = jmin(0.f, wetReverb[s] - 10 * std::log10(sum[s]) + 8);
                for (size_t b = 0; b < 32; ++b) hold[(size_t) k][s][b] = 1.25f * std::pow(jmax(0.f, glow(past[(size_t) k]->bands[s][b] - 60 * age / t60 + gain, hzBand(hzOf((float) b * 12 + 6))) - 0.08f), 1.4f);
            }
        }
        const Tone tone = ink.tone(ctx.theme.fx, 0.62f * on), rest = ink.tone(ctx.theme.fx, 0.3f * on);
        for (const auto& g : grains) {
            if (g.r < outline + 2 || (g.pole && g.r < outline + 18)) continue;
            const float x = (g.r - outline) / width - 0.5f; const int k = jlimit(0, kAges - 2, (int) x); const float fx = jlimit(0.f, 1.f, x - (float) k), fb = g.band - std::floor(g.band); const auto b = (size_t) g.band, s = (size_t) g.side;
            const auto &p = hold[(size_t) k][s], &q = hold[(size_t) k + 1][s];
            float v = (p[b] + (p[b + 1] - p[b]) * fb) * (1 - fx) + (q[b] + (q[b + 1] - q[b]) * fb) * fx;
            const float still = 0.03f * wet * jmax(0.f, 1 - (g.r - outline) / pace / t60);          // at rest: how far it would reach
            if (jmax(v, still) * g.edge > g.rank) ink.dot(g.at, 0.5f, v > still ? tone : rest);
        }
    }

    float bodyEnd(const Seed& s) const { return s.route == RouteFilter && wallOn ? wall : skin; }
    void drawStreams(const Seed& s) {
        const Colour c = colourOf(s.kind); const float on = jmax(lit(s.kind), focus == PartWall ? 0.7f : 0.f);
        const Tone strong = ink.tone(c, on), soft = ink.tone(c, 0.62f * on);
        constexpr float gap = 10.5f;
        for (const auto& x : s.streams) for (int side = 0; side < 2; ++side) {
            const float v = loud(x.out[(size_t) side], x.hz); if (v < 0.025f) continue;
            const float size = 0.5f + 2.7f * v, pass = x.pass[(size_t) side];
            const bool held = s.route == RouteFilter && wallOn;
            const Pt d = ray(side, x.angle), from = s.at + d * (s.r + 2.5f);
            const float thick = held ? wallAt(x.step) * 0.5f + 1.5f : 0.f;
            const Pt to = kCentre + d * ((held ? wall - thick : skin - 1.5f));
            const float len = from.getDistanceFrom(to);
            const float start = std::fmod((float) (s.flow / (double) gap) + x.stagger, 1.f) * gap;
            for (float q = start; q < len; q += gap) {
                float r = size * jmin(1.f, 0.35f + q / 9);
                if (held) r *= 1 - (1 - jmin(1.f, pass)) * ease((q - len + 13) / 13);           // what is held back dies at the wall
                ink.dot(from + (to - from) * (q / jmax(1.f, len)), r, v > 0.3f ? strong : soft);
            }
            if (held && pass > 0.03f) {
                const float a = wall + thick, b = skin - 1.5f; const float r = size * jmin(1.25f, pass);
                for (float q = std::fmod(start, 8.f); a + q < b; q += 8) ink.dot(kCentre + d * (a + q), r, ink.tone(c, on * (0.35f + 0.65f * jmin(1.f, pass))));
            }
        }
    }
    // Noise has no partials: dust, anywhere its measured spectrum reaches.
    void drawDust(const Seed& s) {
        if (s.out.silent) return;
        const Colour c = colourOf(kNoise); const float on = lit(kNoise);
        for (const auto& m : dust) {
            const float hz = hzOf(m.step), v = loud(s.out.near(m.side, m.step) + 6, hz); if (v < 0.03f) continue;
            const Pt d = ray(m.side, angleOfStep(m.step)), from = s.at + d * (s.r + 2), to = kCentre + d * (skin - 1.5f);
            const float u = std::fmod((float) (s.flow / 60) + m.stagger, 1.f), r = kCentre.getDistanceFrom(from + (to - from) * u);
            float pass = 1; if (s.route == RouteFilter && wallOn) { if (std::abs(r - wall) < wallAt(m.step) * 0.5f + 1) continue; if (r > wall) pass = through(m.side, m.step); }
            ink.dot(from + (to - from) * u, m.size * (0.6f + 1.1f * v) * jmin(1.2f, pass), ink.tone(c, on * (0.3f + 0.6f * v)));
        }
    }
    float wallAt(float step) const { return thickness(mainFilter.at(step), 15); }
    static float thickness(float db, float most) { return 1.1f + most * ease((-db - 1) / 29); }
    void drawWall(const Response& f, Pt c, float r, float most, const Tone& edge, const Tone& fill, float hatch) {
        for (int side = 0; side < 2; ++side) {
            Pt li, lo; float since = 0;
            for (int i = -1; i <= Response::kPoints; ++i) {
                const float step = jlimit(0.f, (float) kSteps - 1, ((float) i + 0.5f) * kSteps / Response::kPoints - 0.5f), db = f.at(step), w = thickness(db, most);
                const float a = i < 0 ? 0.f : i == Response::kPoints ? juce::MathConstants<float>::pi : angleOfStep(step);
                const Pt d = ray(side, a); const float mid = r + jlimit(0.f, 7.f, db * 0.45f);          // resonance bulges out
                const Pt pi = c + d * (mid - w * 0.5f), po = c + d * (mid + w * 0.5f);
                if (i >= 0) {
                    ink.line(li, pi, 1.f, edge); if (w > 1.6f) ink.line(lo, po, 1.f, edge);
                    since += li.getDistanceFrom(pi); if (w > 2.2f) for (int k = 0, n = i == 0 || i == Response::kPoints ? 14 : 1; k < n; ++k) { const float t = (float) k / (float) n; ink.line(pi + (li - pi) * t, po + (lo - po) * t, 1.9f, fill); if (n > 1 && k % 4 == 2) ink.line(pi + (li - pi) * t, po + (lo - po) * t, 1.f, edge); }
                    if (since >= hatch && w > 2.2f && i < Response::kPoints) { since = 0; ink.line(pi, po, 1.f, edge); }
                }
                li = pi; lo = po;
            }
        }
    }
    void drawSeed(const Seed& s) {
        const Colour c = colourOf(s.kind); const float on = lit(s.kind);
        ink.clear(s.at, s.r + 1.5f);
        if (s.own) {
            if (! s.raw.silent) for (const auto& x : s.streams) for (int side = 0; side < 2; ++side) {
                const float v = loud(x.raw[(size_t) side], x.hz); if (v < 0.05f) continue;
                const Pt d = ray(side, x.angle); ink.line(s.at + d * (s.r * 0.94f - s.r * 0.42f * v), s.at + d * (s.r * 0.94f - 2), 0.9f, ink.tone(c, on * 0.7f));
            }
            drawWall(s.filter, s.at, s.r, 5, ink.tone(c, on), ink.tone(c, 0.3f * on), 3.f);
        }
        else { Pt last; for (int i = 0; i <= 72; ++i) { const float a = juce::MathConstants<float>::twoPi * (float) i / 72; const Pt p = s.at + Pt(std::sin(a), std::cos(a)) * s.r; if (i > 0) ink.line(last, p, 1.4f, ink.tone(c, on)); last = p; } }
    }

    // ================================================================ drawing the rest
    void picture(Graphics& g) override {
        const auto [k, o] = fit();
        const disp::PixelGrid grid(g, *this);
        const Pt at = grid.snap(o + kCell.getPosition() * k);
        const float pixels = grid.scale * k;
        if (g.clipRegionIntersects(area(kCell))) {
            if (stale || std::abs(pixels - drawnPixels) > 1e-4f || at != drawnAt) { drawCell(pixels, (at - o) / k); stale = false; drawnPixels = pixels; drawnAt = at; }
            g.setOpacity(1.f); g.setImageResamplingQuality(Graphics::lowResamplingQuality);
            g.drawImageTransformed(ink.image(), grid.place(at));
        }
        const Graphics::ScopedSaveState save(g);
        g.addTransform(juce::AffineTransform::scale(k).translated(o.x, o.y));
        paintSeedNames(g); paintLinks(g); paintCast(g); paintParts(g);
    }

    void paintSeedNames(Graphics& g) {
        g.setColour(ctx.theme.textDim.withMultipliedAlpha(focus < 0 ? 0.9f : 0.5f));
        const auto pole = ctx.theme.font(10.5f, Weight::Medium); const float gap = jmin(9.f, (kTall * 0.5f - outline) * 0.5f);
        drawFit(g, "treble", Rect(60, 14).withCentre({ kCentre.x, kCentre.y - outline - gap }), pole, Justification::centred);
        drawFit(g, "bass", Rect(60, 14).withCentre({ kCentre.x, kCentre.y + outline + gap }), pole, Justification::centred);
        static constexpr const char* names[] { "A", "B", "C", "S", "N", "St" }; static_assert(std::size(names) == kSeeds);
        for (const auto& s : seeds) {
            g.setColour(colourOf(s.kind).withMultipliedAlpha(lit(s.kind)));
            drawFit(g, names[s.kind], Rect(s.r * 2, s.r * 2).withCentre(s.at), ctx.theme.font(jlimit(11.f, 26.f, s.r * (s.own ? 0.72f : 0.86f)), Weight::Bold), Justification::centred);
        }
    }

    // Where an actor's arm ends. Rings are met on the way to the middle; a cutoff is held at the lip of the wall, which it drags along.
    Pt target(int part, Pt from) const {
        const auto in = (from - kCentre) / jmax(1.f, from.getDistanceFrom(kCentre));
        if (part < kSeeds) { for (const auto& s : seeds) if (s.kind == part) { const auto d = (from - s.at) / jmax(1.f, from.getDistanceFrom(s.at)); return s.at + d * s.r; } return kCentre + in * nucleus; }
        if (part == PartWall) { const float step = jlimit(6.f, (float) kSteps - 6, stepOf(mainFilter.set.cutoff)); return kCentre + ray(0, angleOfStep(step)) * (wall + wallAt(step) * 0.5f + 1); }
        if (part == PartSkin) return kCentre + in * skin;
        if (part == PartOut) return kCentre + in * outline;
        for (const auto& c : coats) if (PartFx + c.unit == part) return kCentre + in * c.r;
        return from;
    }
    bool present(int part) const {
        if (part < 0) return false;
        if (part < kSeeds) return std::any_of(seeds.begin(), seeds.end(), [part](const Seed& s) { return s.kind == part; });
        if (part == PartWall) return wallOn;
        if (part >= PartFx && part < PartOut) return std::any_of(coats.begin(), coats.end(), [part](const Coat& c) { return PartFx + c.unit == part; });
        return true;
    }
    struct Arm { int source = 0, part = 0; Pt from, elbow, to; float pull = 0, there = 1; bool still = false; };
    std::vector<Arm> arms() const {
        std::vector<Arm> all;
        for (const auto& a : cast) {
            std::vector<Arm> own; const bool shownWhole = focus == kActor + a.source;
            for (const auto& h : a.grips) {
                if (! present(h.part)) continue;
                // only who is pulling now or was a moment ago; at rest, whoever is connected
                const float there = h.slot < 0 || shownWhole ? 1.f : lerp(depthOf(h) < 0.02f ? 0.f : 1.f, pulls[(size_t) h.slot].weight < 0.015f ? 0.f : 1.f, awake);
                if (there < 0.01f) continue;
                const float p = strength(a, h); const bool still = h.slot >= 0 ? ! pulls[(size_t) h.slot].moving : a.source != SrcEnv1 || stir[0] < 0.4f;
                auto e = std::find_if(own.begin(), own.end(), [&](const Arm& x) { return x.part == h.part; });
                if (e == own.end()) { Arm x; x.source = a.source; x.part = h.part; x.pull = p; x.still = still; x.there = there; own.push_back(x); }
                else { if (std::abs(p) > std::abs(e->pull)) e->pull = p; e->still = e->still && still; e->there = jmax(e->there, there); }
            }
            std::stable_sort(own.begin(), own.end(), [](const Arm& x, const Arm& y) { return std::abs(x.pull) * (x.still ? 0.6f : 1.f) > std::abs(y.pull) * (y.still ? 0.6f : 1.f); });
            if (! shownWhole && focus < 0) own.resize(jmin(own.size(), (size_t) (a.large ? 4 : 2)));
            for (auto& x : own) {
                x.to = target(x.part, a.at); Pt dir = (x.to - a.at) / jmax(1.f, x.to.getDistanceFrom(a.at)), bend;
                // an arm that would vanish behind one source on its way to another goes round it
                if (x.part < kSeeds) for (const auto& s : seeds) {
                    const float ahead = (s.at - a.at).getDotProduct(dir), aside = (s.at - a.at).getDotProduct({ -dir.y, dir.x });
                    if (s.kind == x.part || ahead > x.to.getDistanceFrom(a.at) || std::abs(aside) > s.r + 3) continue;
                    bend = s.at + Pt(-dir.y, dir.x) * ((aside > 0 ? -1.f : 1.f) * (s.r + 6)); break;
                }
                if (! bend.isOrigin()) { x.to = target(x.part, bend); dir = (bend - a.at) / jmax(1.f, bend.getDistanceFrom(a.at)); }
                x.from = a.at + dir * (a.radius() + 4); x.elbow = bend.isOrigin() ? x.to : bend;
                all.push_back(x);
            }
        }
        return all;
    }
    // How hard an arm pulls: 0..1, and how strongly to draw it. A constant hold is quieter than a movement of the same size.
    std::pair<float, float> effort(const Arm& a) const {
        const float p = jlimit(0.f, 1.f, std::abs(a.pull) * (a.source == SrcEnv1 ? 1.f : 2.f)) * (a.still ? 0.55f : 1.f);
        return { p, jmin(lit(kActor + a.source), lit(a.part)) * a.there * lerp(0.42f, (0.34f + 0.66f * std::sqrt(p)) * (a.still && focus < 0 ? 0.62f : 1.f), awake) };
    }
    void drawArms(const std::vector<Arm>& all) {
        for (const auto& a : all) {
            const auto [p, alpha] = effort(a); const float w = 0.8f + 3.6f * p;
            const Tone tone = ink.tone(ctx.theme.sourceColour(a.source), alpha); const bool bent = a.elbow != a.to;
            ink.line(a.from, a.elbow, w + 2.6f); if (bent) ink.line(a.elbow, a.to, w + 2.6f);
            ink.line(a.from, a.elbow, w, tone); if (bent) { ink.dot(a.elbow, w * 0.5f, tone); ink.line(a.elbow, a.to, w, tone); }
        }
    }
    void drawHands(const std::vector<Arm>& all) {
        for (const auto& a : all) {
            const auto [p, alpha] = effort(a); const float r = 2.2f + 3.8f * std::sqrt(p);
            ink.clear(a.to, r + 1.6f); ink.dot(a.to, r, ink.tone(ctx.theme.sourceColour(a.source), jmin(1.f, alpha + 0.2f * lit(a.part))));
            if (a.pull < 0) ink.clear(a.to, r - 1.4f);                                // hollow: it pulls downwards
        }
    }
    // For the actor pointed at: whom it holds and who holds it.
    void paintLinks(Graphics& g) {
        const auto& t = ctx.theme;
        if (focus < kActor) return;
        for (const auto& a : cast) for (const auto& h : a.grips) if (h.other >= 0 && (focus == kActor + a.source || focus == kActor + h.other)) for (const auto& b : cast) if (b.source == h.other && b.source != a.source) {
            const float side = 24 + std::abs(a.at.y - b.at.y) * 0.1f, dy = b.at.y > a.at.y ? 1.f : -1.f; Path p;
            p.startNewSubPath(a.at + Pt(3, dy * (a.radius() + 3))); p.cubicTo(a.at.x + side, a.at.y + dy * 18, b.at.x + side, b.at.y - dy * 22, b.at.x + b.radius() * 0.8f, b.at.y - dy * (b.radius() * 0.7f + 4));
            g.setColour(t.sourceColour(a.source)); g.strokePath(p, disp::pen(1.4f)); disp::dot(g, p.getCurrentPosition(), 2.6f);
        }
    }

    void paintCast(Graphics& g) {
        const auto& t = ctx.theme;
        for (const auto& a : cast) {
            const float on = lit(kActor + a.source);
            if (! g.clipRegionIntersects(a.row.toNearestInt())) continue;
            if (a.large) {
                const float y = a.at.y - 23;
                g.setColour(t.text.withMultipliedAlpha(on)); drawFit(g, a.name, { 0, y, a.row.getWidth(), 20 }, t.font(17, Weight::Bold), Justification::centredLeft);
                g.setColour(t.text.withMultipliedAlpha(0.78f * on)); drawFit(g, a.targets, { 0, y + 19, a.row.getWidth(), 15 }, t.font(12, Weight::Medium), Justification::centredLeft);
                g.setColour(t.textDim.withMultipliedAlpha(on)); drawFit(g, a.note, { 0, y + 33, a.row.getWidth(), 14 }, t.font(11.5f, Weight::Medium), Justification::centredLeft);
            }
            else {
                const auto f = t.font(12, Weight::Medium); const float w = detail::textWidth(f, a.name);
                g.setColour(t.text.withMultipliedAlpha(0.86f * on)); drawFit(g, a.name, { 0, a.at.y - 8, w + 1, 16 }, f, Justification::centredLeft);
                g.setColour(t.textDim.withMultipliedAlpha(on)); drawFit(g, a.targets, { w + 8, a.at.y - 8, a.row.getWidth() - w + 4, 16 }, f, Justification::centredLeft);
            }
        }
        if (more > 0) { g.setColour(t.textDim); drawFit(g, "and " + String(more) + " more that pull less", { 0, moreY + 3, 170, 15 }, t.font(11.5f, Weight::Medium), Justification::centredLeft); }
    }
    String stageName(int s) const {
        if (watch.latest().note == 0) return "at rest";
        static constexpr const char* names[] { "done", "waiting", "attack", "hold", "decay", "sustain", "release" };
        return names[stageOf(s)];
    }
    int stageOf(int s) const { const auto& f = watch.latest(); return f.note == 0 ? 0 : jlimit(0, 6, (int) f.envStage[(size_t) (s - SrcEnv1)]); }

    void drawGlyph(const Actor& a, float on) {
        const Colour c = ctx.theme.sourceColour(a.source); const float r = a.radius(); const auto& f = watch.latest();
        constexpr float turn = juce::MathConstants<float>::twoPi;
        auto at = [&](float phase, float level) { return a.at + Pt(std::sin(phase * turn), -std::cos(phase * turn)) * (r * level); };
        auto head = [&](Pt p, float size) { ink.clear(p, size + 1.4f); ink.dot(p, size, ink.tone(ctx.theme.text, jmin(1.f, on + 0.15f * (on > 0.3f ? 1.f : 0.f)))); };
        auto arc = [&](float from, float to, float radius, float width, const Tone& tone) {
            const int n = jmax(1, juce::roundToInt((to - from) * 40)); Pt last = at(from, radius);
            for (int k = 1; k <= n; ++k) { const Pt p = at(from + (to - from) * (float) k / (float) n, radius); ink.line(last, p, width, tone); last = p; }
        };
        if (isLfo(a.source)) {
            const auto i = (size_t) (a.source - SrcLfo1); const auto& shape = shapes[i]; const Tone path = ink.tone(c, 0.6f * on);
            auto level = [](float v) { return 0.5f + 0.5f * v; };
            Pt last = at(0, level(shape.at(1)));
            for (int k = 0; k <= 72; ++k) { const float p = (float) k / 72; const Pt q = at(p, level(shape.at(p))); ink.line(last, q, 1.1f, path); last = q; }
            ink.dot(a.at, a.large ? 1.5f : 1.f, ink.tone(c, 0.8f * on));
            head(at(f.lfoPhase[i], level(jlimit(0.f, 1.f, f.end > 0 ? f.src[(size_t) a.source] : 0.f))), a.large ? 3.1f : 2.f);
            return;
        }
        if (isEnv(a.source)) {
            // four arcs, one per stage, and in the middle the level itself
            const int stage = stageOf(a.source); const float q = f.envProgress[(size_t) (a.source - SrcEnv1)], v = jlimit(0.f, 1.f, f.src[(size_t) a.source]);
            const float where = stage == Envelope::Attack ? 0.25f * q : stage == Envelope::Hold ? 0.25f : stage == Envelope::Decay ? 0.25f + 0.25f * q : stage == Envelope::Sustain ? 0.625f : stage == Envelope::Release ? 0.75f + 0.25f * q : 0.f;
            if (v > 0) ink.dot(a.at, jmax(0.8f, (r - 4.2f) * v), ink.tone(c, (0.42f + 0.43f * stir[(size_t) (a.source - SrcEnv1)]) * on));
            const float gap = 1.6f / (r * turn);
            for (int k = 0; k < 4; ++k) {
                const float from = (float) k * 0.25f + gap, to = (float) (k + 1) * 0.25f - gap, here = jlimit(from, to, where);
                if (to - here > 0.005f) arc(here, to, 1, 1.1f, ink.tone(c, 0.5f * on));
                if (stage != 0 && here - from > 0.005f) arc(from, here, 1, 2.2f, ink.tone(c, on));
            }
            if (stage != 0) head(at(where, 1), 3.1f);
            return;
        }
        const float v = jlimit(-1.f, 1.f, sourceNow(f, a.source));                    // held still by hand or by the key: a disc as large as its value
        arc(0, 1, 1, 1.f, ink.tone(c, 0.5f * on));
        if (v < 0) arc(0, 1, jmax(0.15f, -v), 1.6f, ink.tone(c, on)); else if (v > 0) ink.dot(a.at, r * v, ink.tone(c, on));
    }

    // ================================================================ the list of parts
    void listParts() {
        std::vector<Line> v;
        for (const auto& s : seeds) v.push_back({ s.kind, {}, {}, {} });
        if (wallOn) v.push_back({ PartWall, {}, {}, {} });
        v.push_back({ PartSkin, {}, {}, {} });
        for (const auto& c : coats) v.push_back({ PartFx + c.unit, {}, {}, {} });
        v.push_back({ PartOut, {}, {}, {} });
        const float h = jmin(25.f, kTall / (float) v.size()); float y = 0.5f * (kTall - h * (float) v.size());
        for (auto& l : v) { l.row = { kPartsX, y, kWide - kPartsX, h }; y += h; }
        parts = std::move(v);
        describeParts();
    }
    void describeParts() {
        for (auto& l : parts) {
            String name, value; describe(l.part, name, value);
            if (name != l.name || value != l.value) { l.name = name; l.value = value; repaint(area(l.row)); }
        }
    }
    static String hertz(float hz) { return String::fromUTF8(formatValue(P::filt(P::FltCutoff), hz).c_str()); }
    static String seconds(double s) { return s < 0.9995 ? String(juce::roundToInt(s * 1000)) + " ms" : number((float) s) + " s"; }
    void describe(int part, String& name, String& value) const {
        const auto choice = [&](int p) { return String::fromUTF8(formatValue(p, plain(p)).c_str()); };
        if (part < kNumOsc) { name = String("Osc ") + String::charToString((juce::juce_wchar) ('A' + part)); value = detail::tableName(ctx, part); return; }
        if (part == kSub) { name = "Sub"; value = choice(P::sub(P::SubShape)); return; }
        if (part == kNoise) { name = "Noise"; value = choice(P::noise(P::NoiType)); return; }
        if (part == kStrike) { name = "Strike"; value = choice(P::strike(P::StrType)); return; }
        if (part == PartWall) { name = "Main filter"; value = hertz(mainFilter.set.cutoff); return; }
        if (part == PartSkin) { name = "Amp"; value = audible && watch.sounding() ? percent(amp) : String("closed"); return; }
        if (part == PartOut) { name = "Output"; value = audible ? String::fromUTF8("\xe2\x88\x92") + String(juce::roundToInt(jmax(0.f, -watch.level(TapOut)))) + " dB" : String("silent"); return; }
        const int u = part - PartFx; name = String(fxName(u)).upToFirstOccurrenceOf(" /", false, false);
        const Coat* c = nullptr; for (const auto& x : coats) if (x.unit == u) c = &x;
        switch (P::fxKind(u)) {
            case P::FxDelay: value = seconds(delayTime(0)); return;
            case P::FxReverb: value = seconds((double) plain(P::fx(u, P::RevDecay))); return;
            case P::FxFilter: value = hertz(plain(P::fx(u, P::FfCutoff))); return;
            case P::FxShift: value = choice(P::fx(u, P::ShiFreq)); return;
            case P::FxDist: case P::FxCrush: if (c != nullptr && c->born > 0) { value = "+" + String(c->born) + " new"; return; } break;
            default: break;
        }
        value = c == nullptr || ! audible ? String() : u == P::FxEq ? signedDb(c->most) : signedDb(c->mean);
    }
    void drawLeaders() {
        const auto& t = ctx.theme;
        for (const auto& l : parts) {
            const bool hot = focus >= 0 && lit(l.part) > 0.9f; if (l.part < kSeeds && ! hot) continue;                // the letters already name the sources
            const Pt from(kPartsX - 8, l.row.getCentreY()); Pt to = target(l.part, from);
            if (l.part == PartWall) to = kCentre + (from - kCentre) / from.getDistanceFrom(kCentre) * (wall + 1);
            const Tone tone = hot ? ink.tone(t.text, 0.8f) : ink.tone(t.line, focus >= 0 ? 0.5f : 1.f); ink.line(from, to, 0.8f, tone); ink.dot(to, 1.6f, tone);
        }
    }
    void paintParts(Graphics& g) {
        const auto& t = ctx.theme;
        for (const auto& l : parts) {
            if (! g.clipRegionIntersects(l.row.toNearestInt())) continue;
            const float on = lit(l.part), size = jlimit(10.5f, 13.f, l.row.getHeight() * 0.56f); const auto f = t.font(size, Weight::Medium); const float w = detail::textWidth(f, l.name);
            g.setColour((l.part < kNumOsc ? colourOf(l.part) : t.text).withMultipliedAlpha(on)); drawFit(g, l.name, l.row.withWidth(w + 2), f, Justification::centredLeft);
            g.setColour(t.textDim.withMultipliedAlpha(on)); drawFit(g, l.value, l.row.withTrimmedLeft(w + 10), f, Justification::centredRight);
        }
    }

    // ================================================================ pointing
    struct Hit { int id = -1, side = 0; float step = -1; };                            // step: at which frequency, when it is about one
    Hit hit(Pt p) const {
        if (p.y < 0 || p.y > kTall) return {};
        if (p.x < kGlyphX + 22) { for (const auto& a : cast) if (p.y >= a.row.getY() && p.y < a.row.getBottom()) return { kActor + a.source }; }
        if (p.x > kPartsX - 6) { for (const auto& l : parts) if (p.y >= l.row.getY() && p.y < l.row.getBottom()) return { l.part }; return {}; }
        const Pt d = p - kCentre; const float r = d.getDistanceFromOrigin(), angle = std::atan2(std::abs(d.x), d.y), step = (angle - kFrom) / (kTo - kFrom) * kSteps - 0.5f; const int side = d.x < 0 ? 0 : 1;
        const bool tuned = step > 0 && step < kSteps - 1;
        for (const auto& s : seeds) if (p.getDistanceFrom(s.at) < s.r + 2) return { s.kind };
        if (wallOn && std::abs(r - wall) < (tuned ? wallAt(step) * 0.5f : 7.f) + 3) return { PartWall };
        for (const auto& a : arms()) if (jmin(juce::Line<float>(a.from, a.elbow).findNearestPointTo(p).getDistanceFrom(p), juce::Line<float>(a.elbow, a.to).findNearestPointTo(p).getDistanceFrom(p)) < 3.5f) return { kActor + a.source };
        if (r < skin - 4) {
            int best = -1; float most = 0.02f, at = -1;
            if (tuned) for (const auto& s : seeds) for (const auto& x : s.streams) if (std::abs(x.angle - angle) * r < 5) { const float v = loud(x.out[(size_t) side], x.hz); if (v > most) { most = v; best = s.kind; at = x.step; } }
            if (best >= 0) return { best, side, at };
            for (const auto& s : seeds) if (s.kind == kNoise && tuned && loud(s.out.near(side, step), hzOf(step)) > 0.03f) return { kNoise };
            return { PartSkin };
        }
        if (r < fullSkin + 5) return { PartSkin };
        for (const auto& c : coats) if (std::abs(r - c.r) <= coatPitch * 0.5f + 0.5f) return { PartFx + c.unit };
        if (tuned && r < outline + spikes()) {
            int at = -1; float most = 0.05f;
            for (int i = jmax(0, (int) step - 5); i <= jmin(kSteps - 1, (int) step + 6); ++i) if (origin[(size_t) side][(size_t) i] >= 0 && needle(side, i) > most) { most = needle(side, i); at = i; }
            if (at >= 0 && r < outline + most * spikes() + 8) return { PartOut, side, (float) at };
        }
        for (const auto& e : echoes) if (e.side == side && std::abs(r - e.radius) < 5 && r < kFar) return { PartFx + P::FxDelay };
        if (r < kFar) for (const int u : { (int) P::FxReverb, (int) P::FxDelay }) if (present(PartFx + u)) return { PartFx + u };
        return r < outline + 12 ? Hit { PartOut } : Hit {};
    }
    void mouseMove(const juce::MouseEvent& e) override { sync(); const auto [k, o] = fit(); point(hit((e.position - o) / k)); }
    void mouseDrag(const juce::MouseEvent& e) override { mouseMove(e); }
    void mouseExit(const juce::MouseEvent&) override { sync(); point({}); }
    void mouseUp(const juce::MouseEvent& e) override {
        sync();
        if (e.mouseWasDraggedSinceMouseDown() || focus < 0 || ! onEdit) return;
        onEdit(editing(focus));
    }
    void point(const Hit& h) {
        if (h.id == focus && std::abs(h.step - pointed.step) < 0.1f && h.side == pointed.side) return;
        pointed = h; focus = h.id; glowing.clear();
        setMouseCursor(focus >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        if (focus >= 0) {
            glowing.push_back(focus);
            auto add = [this](int id) { if (std::find(glowing.begin(), glowing.end(), id) == glowing.end()) glowing.push_back(id); };
            for (int s = 0; s < kNumModSlots; ++s) {
                const auto r = ctx.proc.route(s); if (! r.active()) continue;
                int other = -1; const int part = partOf(r.dest, other);
                if (focus >= kActor) {
                    const int me = focus - kActor;
                    if (r.source == me || r.aux == me) { if (part >= 0) add(part); if (other >= 0) add(kActor + other); }
                    if (r.source == me && r.aux != SrcNone) add(kActor + r.aux);
                    if (r.aux == me || other == me) add(kActor + r.source);
                }
                else if (part == focus) for (const int q : influence.sourcesOf(r.dest)) add(kActor + q);
            }
            if (focus == kActor + SrcEnv1 || focus == kActor + SrcVelocity) add(PartSkin);
            if (focus == PartSkin) for (const int q : influence.sourcesOf(kLoudness)) add(kActor + q);
            if (focus == PartOut && pointed.step >= 0) { const int o = origin[(size_t) pointed.side][(size_t) juce::roundToInt(pointed.step)]; if (o >= 0) add(o); }
        }
        speak(); refresh();
    }
    int editing(int id) const {
        if (id >= kActor) {
            const int s = id - kActor;
            if (isEnv(s)) return P::env(s - SrcEnv1, P::EnvAttack);
            if (isLfo(s)) return P::lfo(s - SrcLfo1, P::LfoRate);
            if (s >= SrcMacro1 && s <= SrcMacro8) return P::macro(s - SrcMacro1);
            const auto r = ctx.proc.routesFrom(s); return r.empty() ? P::glo(P::GloVelSens) : P::amt(r.front());
        }
        if (id < kNumOsc) return P::osc(id, P::OscPos);
        if (id == kSub) return P::sub(P::SubLevel);
        if (id == kNoise) return P::noise(P::NoiLevel);
        if (id == kStrike) return P::strike(P::StrLevel);
        if (id == PartWall) return P::filt(P::FltCutoff);
        if (id == PartSkin) return kLoudness;
        if (id == PartOut) return P::glo(P::GloVolume);
        return P::fx(id - PartFx, P::FxMix);
    }

    // ================================================================ words
    static String level(float db) { return signedDb(jmin(0.f, db)).replace("+0.0", "0"); }
    static String join(const juce::StringArray& a) { return a.size() < 2 ? a[0] : a.joinIntoString(", ", 0, a.size() - 1) + " and " + a[a.size() - 1]; }
    String partName(int id) const {
        if (id < kNumOsc) return "Osc " + String::charToString((juce::juce_wchar) ('A' + id));
        if (id == kSub) return "the sub"; if (id == kNoise) return "the noise"; if (id == kStrike) return "the struck " + String(strikeNames()[(size_t) asInt(plain(P::strike(P::StrType)))]).toLowerCase(); if (id == PartWall) return "the main filter"; if (id == PartSkin) return "the amp"; if (id == PartOut) return "the output";
        const String n = String(fxName(id - PartFx)).upToFirstOccurrenceOf(" /", false, false);
        return "the " + (n.startsWith("FX") ? "FX" + n.substring(2).toLowerCase() : n.toLowerCase().replace("freq ", "frequency "));
    }
    static String capital(const String& s) { return s.substring(0, 1).toUpperCase() + s.substring(1); }
    // The strongest thing one source does, and the rest of what it is connected to.
    void tellActor(int s, String& line, String& rest) const {
        float most = -1; int best = -2;
        for (const auto& a : cast) if (a.source == s) for (const auto& g : a.grips) if (g.slot >= 0 && ctx.proc.route(g.slot).source == s) if (const float w = pulls[(size_t) g.slot].weight + 0.001f * depthOf(g); w > most) { most = w; best = g.param; }
        if (s == SrcEnv1 && (best < 0 || most < 0.02f)) best = kLoudness;
        if (best != -2 || s == SrcEnv1) for (const auto& c : influence.causes(best, true)) if (c.source == s) { line = c.text; break; }
        juce::StringArray others;
        for (const int d : influence.movedBy(s)) if (d != best || line.isEmpty()) others.addIfNotAlreadyThere(Influence::name(d));
        if (line.isEmpty()) {
            const String who = capital(influence.source(s));
            if (s == SrcVelocity && others.isEmpty()) line = influence.causes(kLoudness).size() > 1 ? influence.causes(kLoudness)[1].text : String("How hard the key is hit sets the loudness.");
            else { line = who + (watch.sounding() ? " decides how far " : " will decide how far "); juce::StringArray who2; for (const int k : ctx.proc.routesFrom(s)) if (ctx.proc.route(k).aux == s) who2.addIfNotAlreadyThere(influence.source(ctx.proc.route(k).source)); line << join(who2) << (who2.size() == 1 ? " reaches: now " : " reach: now ") << percent(std::abs(sourceNow(watch.latest(), s))) << "."; }
        }
        if (! others.isEmpty()) { const int extra = others.size() - 4; if (extra > 0) others.removeRange(4, extra); rest = "Also acts on " + (extra > 0 ? others.joinIntoString(", ") + " and " + String(extra) + " more" : join(others)) + "."; }
    }
    // The strongest cause at work on a part.
    String moverOf(int part) const {
        float most = 0.004f; int best = -1;
        for (int s = 0; s < kNumModSlots; ++s) { const auto r = ctx.proc.route(s); int other; if (r.active() && partOf(r.dest, other) == part && pulls[(size_t) s].weight > most) { most = pulls[(size_t) s].weight; best = r.dest; } }
        return best >= 0 ? influence.sentence(best) : String();
    }
    void tellPart(int id, String& line, String& rest) const {
        rest = moverOf(id);
        const String who = capital(partName(id));
        if (id < kSeeds) {
            const Seed* s = nullptr; for (const auto& x : seeds) if (x.kind == id) s = &x;
            if (s == nullptr) return;
            const bool held = s->route == RouteFilter && wallOn;
            const String way = s->route == RouteDirect ? "It goes straight to the output, past every effect." : s->route == RouteFx && wallOn ? "It goes past the main filter, straight to the amp." : String();
            if (id == kNoise) line = audible && s->level > 0 ? "The noise has no partials, only dust: energy at every pitch at once, " + (held ? String("until the main filter thins it out.") : String("strongest near ") + hertz(hzOf((float) loudest(*s))) + ".") : String("The noise has no partials: it will fill the cell with dust.");
            else if (pointed.step >= 0 && focus == id) {
                const Stream* x = nullptr; for (const auto& y : s->streams) if (x == nullptr || std::abs(y.step - pointed.step) < std::abs(x->step - pointed.step)) x = &y;
                if (x != nullptr) {
                    const auto side = (size_t) pointed.side; const float a = x->out[side], lost = jmax(0.f, s->own ? x->raw[side] - a : 0.f), gone = held ? mainOut.near(pointed.side, x->step) - mainIn.near(pointed.side, x->step) : 0.f;
                    line = (x->number == 1 ? "The fundamental of " : x->number < 1000 ? "Partial " + String(x->number) + " of " : "A partial of ") + partName(id) + ", " + hertz(x->hz) + " at " + level(a);
                    if (held) line << (gone < -24 ? ": the main filter stops it." : gone < -1 ? ": the main filter lets " + percent(std::pow(10.f, gone / 20)) + " of it through." : ": it passes the main filter untouched.");
                    else if (lost > 1) line << ", " << number(lost) << " dB down after its own filter."; else line << ".";
                }
            }
            if (line.isEmpty()) {
                int made = 0, free = 0; for (const auto& x : s->streams) { const float v = jmax(loud(x.out[0], x.hz), loud(x.out[1], x.hz)); made += v > 0.03f; free += v > 0.03f && jmax(x.pass[0], x.pass[1]) > 0.25f; }
                line = made == 0 ? who + " is silent." : who + " makes " + String(made) + (made == 1 ? " partial" : " partials") + (held ? free >= made ? ", and the main filter lets them all through." : ", and the main filter lets " + String(free) + " of them out." : ".");
                if (s->own) line = line.dropLastCharacters(1) + "; its own filter is set to " + hertz(s->filter.set.cutoff) + ".";
            }
            if (rest.isEmpty()) rest = way; else if (way.isNotEmpty()) rest << " " << way;
            return;
        }
        if (id == PartWall) {
            const int type = mainFilter.set.type; const float dial = plain(P::filt(P::FltCutoff));
            const String at = hertz(mainFilter.set.cutoff) + (std::abs(std::log2(mainFilter.set.cutoff / jmax(20.f, dial))) > 0.06f ? " (the knob's " + hertz(dial) + ", shifted by the key)" : String());
            const bool low = type <= FtLP24 || type == FtLadder12 || type == FtLadder24 || type == FtDiode || type == FtGritLP, high = type == FtHP12 || type == FtHP24 || type == FtGritHP;
            line = "The main filter " + (low ? "holds back what lies above " + at : high ? "holds back what lies below " + at : type == FtBP12 || type == FtBP24 ? "lets through only what lies around " + at : "is thick where it holds back, around " + at);
            const float in = watch.level(TapMainIn), past = watch.level(TapMainOut);
            if (audible && in > -80) line << "; right now it takes away " << number(jmax(0.f, in - past)) << " dB";
            line << ".";
            if (rest.isEmpty()) rest = influence.sentence(P::filt(P::FltCutoff));
            return;
        }
        if (id == PartSkin) { line = watch.sounding() ? influence.sentence(kLoudness) : "The amp is closed. The body grows when a key goes down: its size is how far the amp is open."; rest = "The closer the skin gets to the first ring, the more sound gets out."; return; }
        if (id == PartOut) {
            if (! audible) { line = "This is where the sound comes out. The spikes will be what you hear, in the colour of whoever made them."; return; }
            if (pointed.step >= 0) {
                const int i = juce::roundToInt(pointed.step), o = origin[(size_t) pointed.side][(size_t) i];
                line = "You hear " + hertz(hzOf((float) i)) + " at " + level(out.db[(size_t) pointed.side][(size_t) i]) + (o < 0 ? String(".") : o >= PartFx && o < PartOut ? ", added by " + partName(o) + "." : ", made by " + partName(o) + ".");
                rest = o >= 0 ? moverOf(o) : String(); return;
            }
            line = "What comes out: " + level(watch.level(TapOut)) + ", in the colour of whoever made it."; 
            float most = 0; int from = -1; float hz = 0;
            for (int side = 0; side < 2; ++side) for (int i = 0; i < kSteps; ++i) if (const float v = out.db[(size_t) side][(size_t) i]; origin[(size_t) side][(size_t) i] >= 0 && dbPower(v) > most) { most = dbPower(v); from = origin[(size_t) side][(size_t) i]; hz = hzOf((float) i); }
            if (from >= 0) rest = "The strongest pitch is " + hertz(hz) + ", from " + partName(from) + ".";
            for (const auto& x : influence.causes(kLoudness)) if (x.source == SrcNone) rest << (rest.isEmpty() ? "" : " ") << x.text;
            return;
        }
        const int u = id - PartFx; const Coat* c = nullptr; for (const auto& x : coats) if (x.unit == u) c = &x;
        if (c == nullptr) return;
        const float mix = plain(P::fx(u, P::FxMix));
        const String most = std::abs(c->most) < 0.4f ? who + " changes next to nothing right now." : who + (c->most > 0 ? " adds " : " takes ") + (std::abs(c->most) > 23.5f ? String("more than 24") : number(std::abs(c->most))) + " dB at " + hertz(c->mostHz) + " right now.";
        switch (P::fxKind(u)) {
            case P::FxDelay: line = "The delay repeats the sound every " + seconds(delayTime(0)) + (std::abs(delayTime(0) - delayTime(1)) > 0.002 ? " on the left and every " + seconds(delayTime(1)) + " on the right" : String()) + "; each repeat keeps " + percent(plain(P::fx(u, P::DelFeedback))) + " of the last."; break;
            case P::FxReverb: line = "The reverb is the haze: a room that needs " + seconds((double) plain(P::fx(u, P::RevDecay))) + " to fall silent" + (audible ? ", now at " + level(jmax(wetReverb[0], wetReverb[1])) + "." : String(".")); break;
            case P::FxDist: case P::FxCrush: line = ! audible ? who + " will add partials that no oscillator made." : c->born > 0 ? who + " adds " + String(c->born) + (c->born == 1 ? " partial" : " partials") + " that no oscillator made." : most; break;
            case P::FxComp: line = ! audible ? who + " will press loud moments down." : std::abs(c->mean) < 0.3f ? who + " leaves the level alone right now." : who + (c->mean < 0 ? " presses the sound down by " : " lifts the sound by ") + String(std::abs(c->mean), 1) + " dB right now."; break;
            case P::FxHyper: case P::FxChorus: case P::FxFlanger: case P::FxPhaser: line = ! audible ? who + " will stir the sound with moving copies of itself." : who + " stirs the sound: single pitches rise and fall by up to " + number(c->swing) + " dB."; break;
            case P::FxTrem: line = ! audible ? who + " will make the level rise and fall." : who + " is at " + signedDb(c->mean) + " and swings by " + number(c->swing) + " dB."; break;
            default: line = ! audible ? who + " changes the balance of the pitches." : most; break;
        }
        if (rest.isEmpty()) rest = "Its ring goes out where it adds and in where it takes away. Mix " + percent(mix) + ".";
    }
    static int loudest(const Seed& s) { int at = 0; float most = -1; for (int i = 0; i < kSteps; ++i) if (const float v = loud(s.out.near((float) i), hzOf((float) i)); v > most) { most = v; at = i; } return at; }

    void speak() {
        String line, rest;
        if (focus >= kActor) tellActor(focus - kActor, line, rest);
        else if (focus >= 0) tellPart(focus, line, rest);
        else if (! audible) {
            juce::StringArray who, then; for (const auto& s : seeds) who.add(partName(s.kind));
            line = who.isEmpty() ? String("No sound source is on.") : capital(join(who)) + (who.size() == 1 ? " is waiting" : " are waiting") + " for a key";
            if (! who.isEmpty()) { if (wallOn) line << ", behind a filter at " << hertz(mainFilter.set.cutoff); for (const auto& c : coats) if (then.size() < 4) then.add(partName(PartFx + c.unit)); if (! then.isEmpty()) line << "; then " << join(then) << ((int) coats.size() > then.size() ? " and more" : ""); line << "."; }
            rest = "Around the cell lies the pitch: bass below, treble above, the left speaker on the left. Point at anything.";
        }
        else if (! watch.sounding()) {
            teller = -1;
            if (present(PartFx + P::FxReverb)) line = "The note is over; the reverb lets it ring for " + seconds((double) plain(P::fx(P::FxReverb, P::RevDecay))) + ".";
            else if (present(PartFx + P::FxDelay)) line = "The note is over; the delay repeats it, every time at " + percent(plain(P::fx(P::FxDelay, P::DelFeedback))) + " of the last.";
            else line = coats.empty() ? "The note is over." : "The note is over; this is what the effects still hold.";
            if (! coats.empty()) rest = "The body has closed. What you still hear lives outside it.";
        }
        else {
            // whoever moves the sound most, but not a different one every moment
            int best = -1; float most = 0.03f; const int stage = stageOf(SrcEnv1);
            for (const auto& a : cast) if (const float w = a.source == SrcEnv1 ? (stir[0] < 0.4f ? 0.f : stage == Envelope::Decay ? 0.12f : 3.f) : a.large && movesNow(a) ? a.weight : 0.f; w > most) { most = w; best = a.source; }
            if (best != teller && (watch.now() - tellerSince > 1.6 || teller < 0 || best == SrcEnv1 || teller == SrcEnv1)) { teller = best; tellerSince = watch.now(); }
            if (teller >= 0) { tellActor(teller, line, rest); if (teller != SrcEnv1) rest = influence.sentence(kLoudness); }
            else { line = influence.sentence(kLoudness); rest = "Nothing else moves the sound."; }
        }
        say(line, rest);
    }
    bool movesNow(const Actor& a) const { return std::any_of(a.grips.begin(), a.grips.end(), [this](const Grip& g) { return g.slot >= 0 && g.part >= 0 && pulls[(size_t) g.slot].moving; }); }
    Hit pointed; int teller = -1; double tellerSince = 0;

    // ---- structure ----
    uint64_t key = 0; int frame = 0;
    std::vector<Seed> seeds; std::vector<Coat> coats; std::vector<Actor> cast; std::vector<Line> parts; std::vector<OrganismMap::Echo> echoes;
    float nucleus = 30, fullSkin = 140, outline = 147, coatPitch = 0, moreY = 0; int more = 0; bool wallOn = false, anyLfo = false;
    std::array<LfoTable, kNumLfo> shapes;
    // ---- pulls ----
    static constexpr size_t kWindow = 30;
    std::array<float, kNumEnv> envWas {}, stir {};             // stir: 1 while an envelope is really moving
    struct Pull { float now = 0, weight = 0; bool moving = false; }; std::array<Pull, kNumModSlots> pulls {};
    std::array<std::array<std::pair<float, float>, kWindow>, kNumModSlots> seen {};
    // ---- sound ----
    Ear ear; bool audible = false, settling = false; float awake = 0; int stopped = 0; double heardAt = -1;
    float amp = 0, skin = kRest * 140, wall = 0, drawnSkin = 0, semis = 60, pace = 80;
    Spectrum out, fxIn, direct, mainIn, mainOut; Response mainFilter;
    std::array<std::array<int, kSteps>, 2> origin {};
    Past delayPast, reverbPast; std::array<float, 2> wetDelay { kSilence, kSilence }, wetReverb { kSilence, kSilence };
    std::array<std::vector<float>, 4> scratch { std::vector<float>(9700), std::vector<float>(9700), std::vector<float>(9700), std::vector<float>(9700) };
    // ---- drawing ----
    Ink ink; bool stale = true; float drawnPixels = 0; Pt drawnAt;
    struct Grain { Pt at; float r = 0, band = 0, rank = 0, edge = 0; int side = 0; bool pole = false; }; std::vector<Grain> grains;
    struct Mote { int side = 0; float step = 0, stagger = 0, size = 1; }; std::array<Mote, 420> dust;
    int focus = -1; std::vector<int> glowing;
};

} // namespace

std::unique_ptr<Visual> makeOrganism(Ctx& c, Watch& w) { return std::make_unique<Organism>(c, w); }

} // namespace ui::viz
