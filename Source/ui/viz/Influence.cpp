#include "Influence.h"
#include "ui/kit/ControlsDetail.h"

namespace ui::viz {

using namespace ichor;
using juce::String;
using juce::jlimit;
using juce::jmax;
using juce::jmin;

namespace {

bool isEnv(int s) { return s >= SrcEnv1 && s <= SrcEnv4; }
bool isLfo(int s) { return s >= SrcLfo1 && s <= SrcLfo8; }
bool isMacro(int s) { return s >= SrcMacro1 && s <= SrcMacro8; }
bool isCutoff(int p) {
    if (p == P::filt(P::FltCutoff) || p == P::fx(P::FxFilter, P::FfCutoff) || p == P::fx(P::FxFilter2, P::FfCutoff)) return true;
    for (int i = 0; i < kNumOsc; ++i) if (p == P::osc(i, P::OscCutoff)) return true;
    return false;
}
const std::array<float, kNumModSlots>& shares(const Probe::Frame& f, int param) { return perVoice(param) ? f.routed : f.fxRouted; }
const std::array<float, kNumSources>& sources(const Probe::Frame& f, int param) { return perVoice(param) ? f.src : f.fxSrc; }
String capital(const String& s) { return s.substring(0, 1).toUpperCase() + s.substring(1); }
String percent(float v) { return String(juce::roundToInt(v * 100)) + " %"; }

} // namespace

// ---- names ----
String Influence::name(int p) {
    if (p == kLoudness) return "the loudness";
    if (p == P::filt(P::FltCutoff)) return "the main filter";
    if (p == P::fx(P::FxFilter, P::FfCutoff)) return "the FX filter";
    if (p == P::fx(P::FxFilter2, P::FfCutoff)) return "the second FX filter";
    for (int i = 0; i < kNumOsc; ++i) if (p == P::osc(i, P::OscCutoff)) return "Osc " + String::charToString((juce::juce_wchar) ('A' + i)) + "'s filter";
    if (p >= P::AmtBase && p < P::ArpBase) return "matrix slot " + String(p - P::AmtBase + 1) + "'s depth";
    if (p >= P::MacroBase && p < P::MacroBase + kNumMacro) return "macro " + String(p - P::MacroBase + 1);
    const auto& d = paramDef(p);
    String s = String(d.name).replace("WT Position", "position").replace("Hyper / Dimension", "Hyper");
    // keep "Osc A", "LFO 1", "Env 2" and proper names; the rest reads as ordinary words
    for (const char* keep : { "Osc A", "Osc B", "Osc C", "LFO ", "Env ", "Mod ", "EQ", "FX" })
        if (s.startsWith(keep)) { const int n = String(keep).endsWithChar(' ') ? String(keep).length() + 1 : String(keep).length(); return s.substring(0, n) + s.substring(n).toLowerCase(); }
    return "the " + s.toLowerCase();
}
String Influence::source(int s) const {
    switch (s) {
        case SrcVelocity: return "how hard the key was hit";
        case SrcNote: return "the note's pitch";
        case SrcModWheel: return "the mod wheel";
        case SrcPitchBend: return "the pitch bend";
        case SrcAftertouch: return "aftertouch";
        case SrcRandom: return "a random value per note";
        case SrcAlternate: return "every other note";
        case SrcConstant: return "a constant";
        case SrcStep1: return "step pattern 1"; case SrcStep2: return "step pattern 2"; case SrcStep3: return "step pattern 3"; case SrcStep4: return "step pattern 4";
        default: return detail::sourceName(ctx, s);
    }
}
String Influence::value(int p, float norm) const { return String::fromUTF8(formatValue(p, toPlain(p, norm)).c_str()); }

String Influence::rate(int i) const {
    auto live = [&](int p) { return toPlain(P::lfo(i, p), liveNorm(P::lfo(i, p))); };
    if (live(P::LfoModeP) >= (float) LfoOneShot) return "once per note";
    if (live(P::LfoSync) >= 0.5f) {
        const String d(divisionNames()[(size_t) juce::roundToInt(live(P::LfoDiv))]);
        if (d == "1/1") return "every bar";
        if (d.endsWith("/1")) return "every " + d.upToFirstOccurrenceOf("/", false, false) + " bars";
        if (d.endsWithChar('.')) return "every dotted " + d.dropLastCharacters(1) + " note";
        if (d.endsWithChar('T')) return "every " + d.dropLastCharacters(1) + " triplet";
        return "every " + d + " note";
    }
    const float hz = live(P::LfoRate);
    if (hz >= 1.05f) return String(hz, hz < 9.95f ? 1 : 0) + " times a second";
    if (hz >= 0.95f) return "once a second";
    const float s = 1.f / jmax(0.001f, hz);
    return "every " + (s < 9.95f ? String(s, 1).replace(".0", "") : String(juce::roundToInt(s))) + " seconds";
}

float Influence::cycle(int i) const {
    auto live = [&](int p) { return toPlain(P::lfo(i, p), liveNorm(P::lfo(i, p))); };
    if (live(P::LfoSync) >= 0.5f) return divisionBeats(juce::roundToInt(live(P::LfoDiv))) * 60.f / jmax(1.f, watch.latest().bpm);
    return 1.f / jmax(0.001f, live(P::LfoRate));
}

// ---- reading the frames ----
Influence::Frames Influence::lastSecond() const {
    const auto all = watch.recent();
    size_t n = 0;
    if (! all.empty()) { const auto from = (double) all.back().end - watch.sampleRate(); while (n < all.size() && (double) all[all.size() - 1 - n].end > from) ++n; }
    return all.last(n);
}

float Influence::liveNorm(int p, Frames f) const {
    const float knob = ctx.proc.param(p).getValue();
    if (f.empty()) return knob;
    const auto& last = f.back();
    for (int k = 0; k < last.numDest; ++k) if (last.dest[(size_t) k] == p) return jlimit(0.f, 1.f, last.base[(size_t) k] + last.offset[(size_t) k]);
    return knob;
}

// As Voice::render does it.
float Influence::pitch(Frames f) const {
    if (f.empty() || f.back().note == 0) return 60;
    const auto v = [&](int p) { return toPlain(p, liveNorm(p, f)); };
    const float bend = f.back().src[SrcPitchBend];
    return f.back().voices[0].pitch + bend * v(P::glo(bend >= 0 ? P::GloBendUp : P::GloBendDown)) + v(P::glo(P::GloTune)) * 0.01f + v(P::glo(P::GloTranspose)) + v(P::glo(P::GloPitch));
}

float Influence::keyShift(int p, Frames f) const {
    int follow = -1;
    if (p == P::filt(P::FltCutoff)) follow = P::filt(P::FltKey);
    for (int i = 0; i < kNumOsc; ++i) if (p == P::osc(i, P::OscCutoff)) follow = P::osc(i, P::OscFiltKey);
    if (follow < 0) return 1;
    const float amount = toPlain(follow, liveNorm(follow, f));
    return amount < 0.001f ? 1.f : std::exp2(amount * (pitch(f) - 60.f) / 12.f);
}

String Influence::heard(int p, float norm, Frames f) const {
    const float shift = keyShift(p, f);
    return juce::approximatelyEqual(shift, 1.f) ? value(p, norm) : String::fromUTF8(formatValue(p, jlimit(20.f, 20000.f, toPlain(p, norm) * shift)).c_str());
}

std::vector<Cause> Influence::causes(int param, Frames f, bool idleToo) const {
    std::vector<Cause> out;
    if (f.empty()) return out;
    const auto& end = f.back();
    if (param == kLoudness || perVoice(param)) { size_t n = 0; while (n < f.size() && f[f.size() - 1 - n].note == end.note) ++n; f = f.last(n); }      // this note only

    if (param == kLoudness) {
        const auto& v = end.voices[0];
        if (end.note == 0) return out;
        Cause e; e.source = SrcEnv1; e.now = gainToDb(end.src[SrcEnv1]);
        float lo = 1, hi = 0; for (const auto& x : f) { lo = jmin(lo, x.src[SrcEnv1]); hi = jmax(hi, x.src[SrcEnv1]); }
        e.low = gainToDb(lo); e.high = gainToDb(hi); e.moving = hi - lo > 0.01f; e.weight = 1;
        const float level = end.src[SrcEnv1], sustain = toPlain(P::env(0, P::EnvSustain), liveNorm(P::env(0, P::EnvSustain), f));
        auto time = [&](int p) { return value(P::env(0, p), liveNorm(P::env(0, p), f)); };
        switch ((Envelope::Stage) v.stage) {
            case Envelope::Delay: e.text = "Env 1 is still waiting: the note starts after " + time(P::EnvDelay) + "."; break;
            case Envelope::Attack: e.text = "Env 1 is fading the note in: attack " + time(P::EnvAttack) + ", now at " + percent(level) + "."; break;
            case Envelope::Hold: e.text = "Env 1 holds the note at full level for " + time(P::EnvHold) + "."; break;
            case Envelope::Decay: e.text = sustain > 0.98f ? String("Env 1 keeps the note at full level.") : "Env 1 is letting the note fall to " + percent(sustain) + " over " + time(P::EnvDecay) + ", now at " + percent(level) + "."; break;
            case Envelope::Sustain: e.text = sustain < 0.01f ? String("Env 1 has faded the note out, even though the key is down.") : "Env 1 holds the note at " + percent(level) + " while the key is down."; break;
            case Envelope::Release: e.text = "The key is up and Env 1 fades the note out over " + time(P::EnvRelease) + ", now at " + percent(level) + "."; break;
            case Envelope::Idle: default: e.text = "Env 1 has ended the note."; break;
        }
        out.push_back(e);
        const float sens = toPlain(P::glo(P::GloVelSens), liveNorm(P::glo(P::GloVelSens), f)), g = lerp(1.f, end.velocity, sens);
        if (sens > 0.01f && g < 0.99f) { Cause c; c.source = SrcVelocity; c.now = c.low = c.high = gainToDb(g); c.weight = (1 - g) * 0.8f; c.text = "The key was hit at " + percent(end.velocity) + ", which makes the note " + String(-c.now, 1) + " dB quieter than a full hit."; out.push_back(c); }
        float least = 1; for (const auto& x : f) least = jmin(least, x.limiter);
        if (end.limiter < 0.98f) { Cause c; c.now = gainToDb(end.limiter); c.low = gainToDb(least); c.weight = 1 - end.limiter; c.moving = true; c.text = "The limiter is holding the peaks down by " + String(-c.now, 1) + " dB."; out.push_back(c); }
        std::stable_sort(out.begin(), out.end(), [](const Cause& a, const Cause& b) { return a.weight > b.weight; });
        return out;
    }

    float base = ctx.proc.param(param).getValue(), offset = 0;
    for (int k = 0; k < end.numDest; ++k) if (end.dest[(size_t) k] == param) { base = end.base[(size_t) k]; offset = end.offset[(size_t) k]; }
    for (const int s : ctx.proc.routesTo(param)) {
        const auto r = ctx.proc.route(s);
        Cause c; c.slot = s; c.source = r.source; c.scaledBy = r.aux;
        c.now = shares(end, param)[(size_t) s]; c.low = c.high = c.now;
        for (const auto& x : f) { const float v = shares(x, param)[(size_t) s]; c.low = jmin(c.low, v); c.high = jmax(c.high, v); }
        c.moving = c.high - c.low > 0.008f;
        c.weight = jmax(c.high - c.low, 0.7f * std::abs(c.now));
        if (c.weight < 0.002f && ! idleToo) continue;
        c.text = explain(param, c, base, offset - c.now, f);
        out.push_back(c);
    }
    std::stable_sort(out.begin(), out.end(), [](const Cause& a, const Cause& b) { return a.weight > b.weight; });
    return out;
}

// `others`: what everything but this cause adds right now, so the values quoted are the ones really heard.
String Influence::explain(int param, const Cause& c, float base, float others, Frames f) const {
    const auto& end = f.back();
    const auto& def = paramDef(param);
    const auto at = [&](float share) { return heard(param, jlimit(0.f, 1.f, base + others + share), f); };
    const auto plain = [&](float share) { return toPlain(param, jlimit(0.f, 1.f, base + others + share)); };
    const String who = capital(source(c.source)), what = name(param);
    const bool cutoff = isCutoff(param), stepped = def.stepped();

    String tail;                                             // what decides how deep it goes
    if (c.scaledBy != SrcNone) {
        const float v = sources(end, param)[(size_t) c.scaledBy];
        if (std::abs(v) < 0.005f) return who + (isLfo(c.source) || isEnv(c.source) ? " would move " : " would change ") + what + ", but " + source(c.scaledBy) + " is at 0.";
        tail = c.scaledBy == SrcConstant ? String() : ", scaled by " + source(c.scaledBy) + " (" + percent(v) + ")";
    }
    std::vector<int> depth;
    for (const int s : ctx.proc.routesTo(P::amt(c.slot))) if (std::abs(shares(end, param)[(size_t) s]) > 0.002f) depth.push_back(ctx.proc.route(s).source);
    if (! depth.empty()) tail << ", depth set by " << source(depth.front());
    if (c.weight < 0.002f) return who + (toPlain(P::amt(c.slot), liveNorm(P::amt(c.slot), f)) == 0.f ? " is connected to " + what + " with no depth" : " leaves " + what + " alone right now") + tail + ".";

    const String a = at(c.low), b = at(c.high);
    const auto step = [&](float from, float to) {            // the size of a change, in the unit on display
        const float d = std::abs(plain(to) - plain(from));
        if (def.unit == Unit::Percent) return percent(d);
        if (def.unit == Unit::Db) return String(d, 1) + " dB";
        if (def.unit == Unit::Semi) return (d < 9.95f && std::abs(d - std::round(d)) > 0.04f ? String(d, 1) : String(juce::roundToInt(d))) + (std::abs(d - 1) < 0.05f ? " semitone" : " semitones");
        if (def.unit == Unit::Cents) return String(juce::roundToInt(d)) + " cents";
        return String();
    };
    if (isLfo(c.source)) {
        const String every = ", " + rate(c.source - SrcLfo1) + tail + ".";
        const String size = stepped ? String() : step(c.low, c.high);
        if (a == b) return who + " barely moves " + what + " (" + a + ")" + every;
        const bool once = rate(c.source - SrcLfo1) == "once per note";
        if (once || cycle(c.source - SrcLfo1) > 1.3f) {     // too slow to have shown its whole range: say where it is heading
            const float d = c.now - shares(f[f.size() - juce::jmin(f.size(), (size_t) 60)], param)[(size_t) c.slot];
            if (std::abs(d) < 0.0004f) return who + " has " + what + " at " + at(c.now) + every;
            return who + " is slowly " + (stepped || def.unit == Unit::Pan ? "moving " : (cutoff ? (d > 0 ? "opening " : "closing ") : (d > 0 ? "raising " : "lowering "))) + what + ", now " + at(c.now) + every;
        }
        if (size.isNotEmpty() && size != "0 %") return who + " moves " + what + " by " + size + every;
        return who + " sweeps " + what + " between " + a + " and " + b + every;
    }
    if (isEnv(c.source)) {
        const int stage = end.envStage[(size_t) (c.source - SrcEnv1)];
        // which way it has been going for the last 40 ms
        float before = c.now; const double since = (double) end.end - 0.04 * watch.sampleRate();
        for (size_t i = f.size(); i-- > 0 && (double) f[i].end > since;) before = shares(f[i], param)[(size_t) c.slot];
        const float d = c.now - before;
        if (a == b) return who + " barely moves " + what + " (" + a + ")" + tail + ".";
        if (std::abs(d) < 0.0015f) {
            if (std::abs(c.now) < 0.002f) return who + " has done its part: " + what + " is back at " + at(c.now) + tail + ".";
            return who + (stage == Envelope::Sustain ? " holds " : " keeps ") + what + " at " + at(c.now) + " instead of " + at(0) + tail + ".";
        }
        const bool up = d > 0;
        const String verb = stepped || def.unit == Unit::Pan ? " is moving " : cutoff ? (up ? " is opening " : " is closing ") : (up ? " is raising " : " is lowering ");
        return who + verb + what + ": " + (up ? at(c.low) + " to " + at(c.now) : at(c.high) + " to " + at(c.now)) + tail + ".";
    }
    const bool up = c.now > 0;
    if (c.moving && (isMacro(c.source) || c.source == SrcModWheel || c.source == SrcPitchBend || c.source == SrcAftertouch))
        return who + " is moving " + what + ": now " + at(c.now) + " instead of " + at(0) + tail + ".";
    if (at(0) == at(c.now)) return who + " barely changes " + what + " (" + at(c.now) + ")" + tail + ".";
    const String verb = stepped || def.unit == Unit::Pan ? " moves " : cutoff ? (up ? " opens " : " closes ") : (up ? " raises " : " lowers ");
    return who + verb + what + " from " + at(0) + " to " + at(c.now) + tail + ".";
}

String Influence::sentence(int param, Frames f) const {
    const auto c = causes(param, f);
    if (! c.empty()) return c.front().text;
    if (param == kLoudness) return "Nothing is playing.";
    const float knob = ctx.proc.param(param).getValue();
    const String set = capital(name(param)) + " is set to " + value(param, knob) + " by hand; ";
    return std::abs(std::log2(keyShift(param, f))) < 0.08f ? set + "nothing moves it." : set + "this key moves it to " + heard(param, knob, f) + ".";
}

// ---- who is connected to what ----
std::vector<int> Influence::movedBy(int src) const {
    std::vector<std::pair<float, int>> v;
    const auto f = lastSecond();
    if (src == SrcEnv1) v.push_back({ 10.f, kLoudness });
    for (const int s : ctx.proc.routesFrom(src)) {
        const int d = ctx.proc.route(s).dest;
        if (std::any_of(v.begin(), v.end(), [d](const auto& x) { return x.second == d; })) continue;
        float w = 0; for (const auto& c : causes(d, f)) if (c.slot == s) w = c.weight;
        v.push_back({ w, d });
    }
    std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<int> out; for (const auto& [w, d] : v) out.push_back(d);
    return out;
}
std::vector<int> Influence::sourcesOf(int param) const {
    std::vector<int> out, look { param };
    if (param == kLoudness) { out.push_back(SrcEnv1); if (ctx.proc.param(P::glo(P::GloVelSens)).getValue() > 0.01f) out.push_back(SrcVelocity); return out; }
    std::vector<int> seen;
    while (! look.empty()) {
        const int p = look.back(); look.pop_back();
        if (std::find(seen.begin(), seen.end(), p) != seen.end()) continue;
        seen.push_back(p);
        for (const int s : ctx.proc.routesTo(p)) {
            const auto r = ctx.proc.route(s);
            for (const int q : { r.source, r.aux }) {
                if (q == SrcNone || std::find(out.begin(), out.end(), q) != out.end()) continue;
                out.push_back(q);
                if (isMacro(q)) look.push_back(P::macro(q - SrcMacro1));
            }
            look.push_back(P::amt(s));
        }
    }
    return out;
}
float Influence::pull(int src, int param) const {
    if (param == kLoudness) return src == SrcEnv1 && watch.latest().note != 0 ? watch.latest().src[SrcEnv1] : 0.f;
    float w = 0;
    for (const int s : ctx.proc.routesTo(param)) if (ctx.proc.route(s).source == src) w += std::abs(shares(watch.latest(), param)[(size_t) s]);
    return jlimit(0.f, 1.f, w * 2.f);
}

} // namespace ui::viz
