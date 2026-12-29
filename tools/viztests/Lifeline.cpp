// Lifeline draws when things happen. These checks read the drawn picture: marks, outline, ribbons and colours, pixel by pixel.
#include "VizTest.h"
#include <malloc/malloc.h>

using namespace ichor;
using namespace ui::viz;
using juce::String;

namespace {

constexpr float kLeft = 128, kWide = 984 - kLeft, kBottom = 454, kRow = 37.5f, kScale = 2;       // where the picture puts things, in layout pixels; kRow: with up to three ribbons

struct Shot {
    const float paper = ui::Theme().bg.getPerceivedBrightness();
    juce::Image image; juce::Image::BitmapData px;
    explicit Shot(const juce::Image& i) : image(i), px(image, juce::Image::BitmapData::readOnly) {}
    juce::Colour at(float x, float y) const { return px.getPixelColour(juce::jlimit(0, px.width - 1, (int) (x * kScale)), juce::jlimit(0, px.height - 1, (int) (y * kScale))); }
    float light(float x, float y) const { return at(x, y).getPerceivedBrightness(); }
    // Vertical ticks between the labels and the body: the centre of each, in layout pixels.
    std::vector<float> marks() const {
        std::vector<float> v; float sum = 0, moment = 0;
        for (int x = (int) ((kLeft - 2) * kScale); x < px.width; ++x) {
            const float a = px.getPixelColour(x, (int) (26 * kScale)).getPerceivedBrightness();
            if (a > 0.15f) { sum += a; moment += a * ((float) x + 0.5f); } else if (sum > 0) { v.push_back(moment / sum / kScale); sum = moment = 0; }
        }
        return v;
    }
    // Distance from the core to the skin, above and below, `middle` being the core.
    float skin(float x, float middle, bool above) const { for (float d = 160; d > 0; d -= 0.5f) if (light(x, middle + (above ? -d : d)) > 0.25f) return d; return 0; }
    // Thickness of a ribbon.
    float ribbon(float x, float centre) const { float n = 0; for (float y = centre - 20; y < centre + 20; y += 1 / kScale) n += juce::jmin(1.f, juce::jmax(0.f, light(x, y) - paper) * 1.6f); return n / kScale; }
};

// Keeps what the picture is allowed to know from somewhere else: the loudness of the output, straight from the audio.
struct Ear {
    VizRig& r; double from = 0, lastHeard = 0; std::vector<std::pair<double, float>> level;                    // seconds since `from`, RMS over 30 ms around it
    explicit Ear(VizRig& rig) : r(rig) {}
    void start() { from = r.watch.now(); level.clear(); lastHeard = 0; }
    void listen() {
        const double sr = r.watch.sampleRate(); const int n = juce::roundToInt(sr * 0.05), part = juce::roundToInt(sr * 0.016), hop = part / 16;
        std::vector<float> a((size_t) n), b((size_t) n); r.watch.audio(TapOut, r.watch.now(), n, a.data(), b.data());
        for (int i = 0; i + part <= n; i += hop) { double e = 0; for (int k = i; k < i + part; ++k) e += (double) (a[(size_t) k] * a[(size_t) k] + b[(size_t) k] * b[(size_t) k]) * 0.5; if (std::sqrt(e / part) > 0.00025) lastHeard = juce::jmax(lastHeard, r.watch.now() - from - (double) (n - i - part / 2) / sr); }
        const int w = juce::roundToInt(sr * 0.03); double e = 0; for (int k = n - w; k < n; ++k) e += (double) (a[(size_t) k] * a[(size_t) k]); level.push_back({ r.watch.now() - from - 0.015, (float) std::sqrt(e / w) });
    }
    float at(double t) const { for (size_t i = 1; i < level.size(); ++i) if (level[i].first >= t) { const auto& [a, u] = level[i - 1]; const auto& [b, v] = level[i]; return u + (v - u) * (float) ((t - a) / (b - a)); } return 0; }
};

struct Rig : VizRig {
    std::unique_ptr<Visual> life; Ear ear { *this };
    explicit Rig(const Patch& p, double rate = 48000) {
        proc.setRateAndBufferSizeDetails(rate, 160); proc.prepareToPlay(rate, 160);
        load(p); life = makeLifeline(ctx, watch); open(*life); play(0.2);
    }
    // In seconds of the engine's clock, whatever the sample rate.
    void play(double seconds) { const double until = watch.now() + seconds - 1e-9; do run(1.0 / 30, [this] { ear.listen(); }); while (watch.now() < until); }
    void press(int note, float velocity = 0.8f) { ear.start(); down(note, velocity); }
    void pedal(bool on) { juce::MidiBuffer m; m.addEvent(juce::MidiMessage::controllerEvent(1, 64, on ? 127 : 0), 0); juce::AudioBuffer<float> b(2, 160); proc.processBlock(b, m); }
    Shot shot() const { return Shot(picture(kScale)); }
    double now() const { return watch.now() - ear.from; }
};

// One at a time and not on the stack: a whole synth is large.
std::unique_ptr<Rig> current;
Rig& rig(const Patch& p, double rate = 48000) { current.reset(); current = std::make_unique<Rig>(p, rate); return *current; }

Patch quiet() { Patch p; set(p, "global.limiter", 0); return p; }
Patch shaped(float a, float d, float s, float r) { auto p = quiet(); set(p, "env1.attack", a); set(p, "env1.decay", d); set(p, "env1.sustain", s); set(p, "env1.release", r); return p; }
void route(Patch& p, int slot, int source, int dest, float amount, bool bipolar = false, int aux = SrcNone) { p.routes[(size_t) slot] = { source, dest, aux, bipolar }; p.values[(size_t) P::amt(slot)] = amount; }

// The time axis doubles; this finds the one on which something known sits where it was drawn.
double spanFor(double at, float x) { double best = 0, off = 1e9; for (double s = 0.5; s < 1000; s *= 2) { const double d = std::abs(at / s * kWide - (x - kLeft)); if (d < off) { off = d; best = s; } } return best; }
bool has(const std::vector<float>& marks, double at, double span, double tolerance) { for (const float m : marks) if (std::abs((m - kLeft) / kWide * span - at) <= tolerance) return true; return false; }
String text(const std::vector<float>& marks, double span) { String s; for (const float m : marks) s << String((m - kLeft) / kWide * span, 4) << " "; return s; }
double column(double span) { return juce::jmax(0.005, span / kWide); }

void envelopes(Checks& check, double rate) {
    struct Case { float a, d, s, r; };
    for (const auto& c : { Case { 0.002f, 0.05f, 0.5f, 0.1f }, Case { 0.02f, 0.3f, 0.7f, 0.4f }, Case { 0.25f, 0.5f, 0.3f, 0.2f }, Case { 1.f, 0.8f, 0.5f, 1.f }, Case { 3.f, 1.f, 0.6f, 3.f }, Case { 0.002f, 3.f, 0.4f, 0.05f } }) {
        auto& r = rig(shaped(c.a, c.d, c.s, c.r), rate);
        r.press(48); r.play((double) (c.a + c.d) + 0.4); const double up = r.now(); r.up(48); r.play((double) c.r + 0.6);
        const auto marks = r.shot().marks(); const String name = "A " + String(c.a) + " D " + String(c.d) + " R " + String(c.r) + " at " + String(rate) + ": ";
        if (marks.size() < 4) { check(false, name + String((int) marks.size()) + " marks"); continue; }
        double span = 0; for (const float m : marks) if (const double s = spanFor(up, m); std::abs(up / s * kWide - (m - kLeft)) < 3 && s >= up) span = s;
        if (span <= 0) { check(false, name + "no mark for the key going up"); continue; }
        const double near = column(span); const auto seen = " (" + text(marks, span) + "on " + String(span) + " s)";
        check(std::abs(marks.front() - kLeft) < 1.f, name + "the note does not start at the left edge" + seen);
        check(has(marks, (double) c.a, span, near), name + "attack ends elsewhere" + seen);
        check(has(marks, (double) (c.a + c.d), span, near), name + "decay ends elsewhere" + seen);
        check(has(marks, up, span, near), name + "key up is elsewhere" + seen);
        // nothing rings on, so the last mark is where the output really fell silent
        check(std::abs((marks.back() - kLeft) / kWide * span - r.ear.lastHeard) < near + 0.02, name + "silence is drawn at " + String((marks.back() - kLeft) / kWide * span) + ", but came at " + String(r.ear.lastHeard) + seen);
        check(r.ear.lastHeard <= up + (double) c.r + 0.02, name + "the test itself hears a tail");
    }
}

// The core of the body: half way between the two skins of a mono sound.
float core(const Shot& s, float x) { float top = 0, low = 0; for (float y = 29; y < 400; y += 0.5f) if (s.light(x, y) > 0.25f) { top = y; break; } for (float y = kBottom - 3 * kRow; y > 29; y -= 0.5f) if (s.light(x, y) > 0.25f) { low = y; break; } return (top + low) * 0.5f; }

} // namespace

int testLifeline() {
    Checks check { "Lifeline" };
    for (const double rate : { 48000.0, 44100.0, 96000.0 }) envelopes(check, rate);

    // Twice as thick is 10 dB louder: the outline follows the level measured in the audio.
    {
        auto p = shaped(0.5f, 1.2f, 0.1f, 0.6f); set(p, "osc1.on", 0); set(p, "sub.on", 1); set(p, "sub.shape", 0); set(p, "sub.level", 1);
        auto& r = rig(p); r.press(60); r.play(1.95); const auto s = r.shot(); const float x0 = kLeft + 0.55f / 2 * kWide, middle = core(s, x0);
        const float whole = s.skin(x0, middle, true), level = r.ear.at(0.55);
        check(whole > 60, "the loudest moment is only " + String(whole) + " px thick");
        for (const double t : { 0.1, 0.2, 0.35, 0.8, 1.1, 1.4, 1.8 }) {
            const float want = whole * std::pow(r.ear.at(t) / level, 0.602f), got = s.skin(kLeft + (float) (t / 2) * kWide, middle, true), below = s.skin(kLeft + (float) (t / 2) * kWide, middle, false);
            check(std::abs(got - want) < juce::jmax(2.f, want * 0.05f) && std::abs(below - got) < 1.6f, "at " + String(t) + " s the outline is " + String(got) + " / " + String(below) + " px, the level says " + String(want));
        }
    }
    // Left above, right below.
    {
        auto p = quiet(); set(p, "osc1.pan", -1); auto& r = rig(p); r.press(48); r.play(0.5); const auto s = r.shot(); const float x = kLeft + 0.3f / 2 * kWide;
        float up = 0, down = 0; for (float y = 30; y < 420; y += 0.5f) if (s.at(x, y).getSaturation() > 0.4f && s.light(x, y) > 0.1f) (y < 28 + (424 - 10 - 28) * 0.5f ? up : down) += 0.5f;
        check(up > 20 && down < 4, "a sound on the left is drawn " + String(up) + " px above and " + String(down) + " px below the core");
    }
    // The ribbon of an LFO swings as often as the LFO.
    for (const float hz : { 2.f, 5.f, 11.f }) for (const bool synced : { false, true }) {
        if (synced && hz > 2) continue;
        auto p = quiet(); set(p, "filter.on", 1); set(p, "filter.cutoff", 600); set(p, "lfo1.sync", synced ? 1.f : 0.f); set(p, "lfo1.rate", hz); set(p, "lfo1.div", 12); set(p, "lfo1.mode", 1); route(p, 0, SrcLfo1, P::filt(P::FltCutoff), 0.4f);
        auto& r = rig(p); r.press(48); r.play(1.9); const auto s = r.shot(); const float y = kBottom - kRow * 0.5f; std::vector<float> rises; float before = 20;
        for (float x = kLeft + 4; x < kLeft + 1.85f / 2 * kWide; x += 0.5f) { const float w = s.ribbon(x, y); if (before < 10 && w >= 10) rises.push_back(x - 0.5f * (w - 10) / juce::jmax(0.01f, w - before)); before = w; }
        const float want = kWide / 2 / (synced ? 4.f : hz), got = rises.size() > 1 ? (rises.back() - rises.front()) / (float) (rises.size() - 1) : 0;
        check(std::abs(got - want) < juce::jmax(0.6f, want * 0.01f), String(synced ? 4.f : hz) + " Hz: the ribbon repeats every " + String(got) + " px, not " + String(want));
    }
    // A filter sweep shows in the body where the ribbon says, and the line sits where the highs end.
    {
        auto p = quiet(); set(p, "osc1.on", 0); set(p, "noise.on", 1); set(p, "noise.level", 1); set(p, "filter.on", 1); set(p, "filter.type", 2); set(p, "filter.cutoff", 200); set(p, "lfo1.sync", 0); set(p, "lfo1.rate", 1.5f); set(p, "lfo1.mode", 1); route(p, 0, SrcLfo1, P::filt(P::FltCutoff), 0.55f);
        auto& r = rig(p); r.press(48); r.play(1.95); const auto s = r.shot(); const float middle = 28 + (kBottom - 2 * kRow - 10 - 28) * 0.5f, y = kBottom - kRow * 0.5f;
        std::vector<float> reach, pull;
        for (float t = 0.1f; t < 1.9f; t += 0.02f) {
            const float x = kLeft + t / 2 * kWide, h = s.skin(x, middle, true); float sum = 0, n = 0;
            for (float d = 2; d < h - 3; d += 0.5f) { const float a = s.light(x, middle - d); sum += a * d / h; n += a; }
            reach.push_back(sum / juce::jmax(0.001f, n)); pull.push_back(s.ribbon(x, y));
        }
        const auto mean = [](const std::vector<float>& v) { float m = 0; for (const float a : v) m += a; return m / (float) v.size(); };
        const float a = mean(reach), b = mean(pull); float ab = 0, aa = 0, bb = 0; for (size_t i = 0; i < reach.size(); ++i) { ab += (reach[i] - a) * (pull[i] - b); aa += (reach[i] - a) * (reach[i] - a); bb += (pull[i] - b) * (pull[i] - b); }
        check(ab / std::sqrt(aa * bb) > 0.9f, "body and ribbon move together only by " + String(ab / std::sqrt(aa * bb)));
        check(*std::max_element(reach.begin(), reach.end()) - *std::min_element(reach.begin(), reach.end()) > 0.12f, "the sweep is hardly visible");
    }
    // After the voices only the effects ring on: without colour, until they are really silent.
    {
        auto p = shaped(0.01f, 0.1f, 1, 0.1f); set(p, "fx.delay.on", 1); set(p, "fx.delay.mix", 0.4f); set(p, "fx.reverb.on", 1); set(p, "fx.reverb.mix", 0.3f); set(p, "fx.reverb.decay", 1.5f);
        auto& r = rig(p); r.press(48); r.play(0.6); const double up = r.now(); r.up(48); r.play(7.5); const auto s = r.shot(); const auto marks = s.marks();
        double span = 0; for (double q = 2; q < 64; q *= 2) if (r.ear.lastHeard <= q && span <= 0) span = q;
        const double near = column(span); const String seen = " (" + text(marks, span) + "on " + String(span) + " s)";
        check(has(marks, up, span, near), "with effects: key up is elsewhere" + seen); check(has(marks, up + 0.1, span, near + 0.002), "with effects: the end of the voices is elsewhere" + seen);
        check(! marks.empty() && std::abs((marks.back() - kLeft) / kWide * span - r.ear.lastHeard) < near + 0.05, "with effects: silence is drawn at " + String((marks.back() - kLeft) / kWide * span) + ", but came at " + String(r.ear.lastHeard));
        const auto colour = [&](double t) { float most = 0; for (float y = 30; y < 420; y += 0.5f) { const auto c = s.at(kLeft + (float) (t / span) * kWide, y); most = juce::jmax(most, c.getSaturation() * c.getBrightness()); } return most; };
        check(colour(up - 0.1) > 0.4f, "the note has no colour: " + String(colour(up - 0.1))); check(colour(up + 0.3) < 0.2f && colour(up + 1) < 0.2f, "the echo is coloured like the note: " + String(colour(up + 0.3)));
    }
    // Keys pressed together are one life; a second key while the first is down joins it; a key long after the last starts afresh and leaves a ghost.
    {
        auto& r = rig(shaped(0.05f, 0.2f, 0.6f, 0.2f)); r.press(48); r.down(55); r.play(1.0 / 30); r.play(0.8);
        check(r.shot().marks().size() == 3, "a chord has " + String((int) r.shot().marks().size()) + " marks, not start, decay and sustain");
        const double second = r.now(); r.down(64); r.play(0.6); auto marks = r.shot().marks(); check(has(marks, second, 2, column(2)), "a key that joins is not marked: " + text(marks, 2));
        r.up(48); r.up(55); r.up(64); r.play(2); const auto old = r.shot(); check(old.marks().size() >= 6, "the finished life has only " + String((int) old.marks().size()) + " marks");
        r.press(48); r.play(0.3); const auto fresh = r.shot(); marks = fresh.marks(); check(marks.size() <= 3 && marks.front() < kLeft + 2, "a new note does not start a new life: " + text(marks, 2));
        float grey = 0, red = 0; for (float y = 60; y < 400; y += 0.5f) { const auto c = fresh.at(kLeft + 0.5f * kWide * 0.6f, y); grey = juce::jmax(grey, c.getBrightness() * (1 - c.getSaturation())); red = juce::jmax(red, c.getSaturation() * c.getBrightness()); }
        check(grey > 0.08f && red < 0.25f, "the note before is not there as a ghost (" + String(grey) + ", " + String(red) + ")");
    }
    // Arp: one page holds many short lives at their real times; when it is full the next page starts and the last stays visible.
    {
        auto p = shaped(0.002f, 0.08f, 0, 0.02f); set(p, "arp.on", 1); set(p, "arp.div", 12); auto& r = rig(p); r.press(48); r.down(55); r.down(60); r.play(1.9);
        auto marks = r.shot().marks(); int hit = 0; for (int i = 0; i < 7; ++i) hit += has(marks, i * 0.25, 2, column(2));
        check(hit == 7, "arp notes are not where they were played: " + text(marks, 2));
        r.play(0.75); const auto s = r.shot(); marks = s.marks(); float last = 0; for (const float m : marks) last = juce::jmax(last, m);
        check(marks.size() >= 2 && marks.size() <= 4 && last < kLeft + kWide * 0.45f, "the page did not turn: " + text(marks, 2));
        float ghost = 0; for (float x = kLeft + kWide * 0.5f; x < 980; x += 1) for (float y = 150; y < 300; y += 1) ghost = juce::jmax(ghost, s.light(x, y));
        check(ghost > 0.1f && ghost < 0.6f, "the page before is not visible: " + String(ghost));
    }
    // Legato, retrigger, pedal, stolen voices.
    {
        auto p = shaped(0.1f, 0.3f, 0.5f, 0.2f); set(p, "global.mode", 2); auto& r = rig(p); r.press(48); r.play(0.7); const double at = r.now(); r.down(52); r.play(0.5);
        const auto marks = r.shot().marks(); check(marks.size() == 4 && has(marks, at, 2, column(2)), "legato: " + text(marks, 2));                              // start, decay, sustain, the second key: the envelope goes on
        set(p, "global.mode", 1); auto& m = rig(p); m.press(48); m.play(0.7); const double then = m.now(); m.down(52); m.play(0.5);
        const auto again = m.shot().marks(); check(has(again, then, 2, column(2)) && has(again, then + 0.1, 2, column(2)) && has(again, then + 0.4, 2, column(2)) && again.size() == 4, "mono retrigger: " + text(again, 2));
    }
    {
        auto& r = rig(shaped(0.01f, 0.1f, 0.7f, 0.1f)); r.pedal(true); r.press(48); r.play(0.4); r.up(48); r.play(0.6); check(r.shot().marks().size() == 3, "with the pedal down the key going up already counts");
        const double lifted = r.now(); r.pedal(false); r.play(0.5); check(has(r.shot().marks(), lifted, 2, column(2)), "pedal up is not where the release starts: " + text(r.shot().marks(), 2));
    }
    {
        auto p = shaped(0.01f, 0.1f, 0.7f, 0.3f); set(p, "global.polyphony", 2); auto& r = rig(p); r.press(48); std::vector<double> at; for (const int k : { 52, 55, 59, 62 }) { r.play(0.2); at.push_back(r.now()); r.down(k); } r.play(0.3);
        const auto marks = r.shot().marks(); for (const double t : at) check(has(marks, t, 2, column(2)), "stolen voices: a key at " + String(t) + " is missing: " + text(marks, 2));
    }
    // Pointing: the element and what belongs to it stay lit, the rest dims; a click opens the place where it is edited; the moment pointed at stands still.
    {
        auto p = shaped(0.05f, 0.3f, 0.6f, 0.2f); set(p, "filter.on", 1); set(p, "filter.cutoff", 500); set(p, "lfo1.sync", 0); set(p, "lfo1.rate", 2); set(p, "lfo1.mode", 1); route(p, 0, SrcLfo1, P::filt(P::FltCutoff), 0.4f); route(p, 1, SrcLfo2, P::osc(0, P::OscPos), 0.1f);
        auto& r = rig(p); int opened = -1; r.life->onEdit = [&](int param) { opened = param; }; r.press(48); r.play(1.5);
        const auto at = [&](float x, float y) { const juce::Point<float> q(x, y); return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), q, {}, 0, 0, 0, 0, 0, r.life.get(), r.life.get(), juce::Time(), q, juce::Time(), 0, false); };
        const auto click = [&](float x, float y) { opened = -1; r.life->mouseMove(at(x, y)); r.life->mouseUp(at(x, y)); return opened; };
        const float env = kBottom - 2.5f * kRow, one = kBottom - 1.5f * kRow, x = kLeft + 0.25f / 2 * kWide, middle = 28 + (kBottom - 3 * kRow - 10 - 28) * 0.5f;
        const auto free = r.shot(); check(click(x, one) == P::lfo(0, P::LfoRate), "a click on the ribbon of LFO 1 opens " + String(opened)); const auto lit = r.shot();
        check(lit.light(x + 30, env) < free.light(x + 30, env) * 0.5f, "Env 1 does not dim while LFO 1 is pointed at"); check(lit.light(x + 6, one) > free.light(x + 6, one) * 0.95f, "the ribbon pointed at dims");
        check(click(kLeft + 6, 8) == P::env(0, P::EnvAttack), "a click on Attack opens " + String(opened)); check(click(20, one) == P::lfo(0, P::LfoRate), "a click on the name LFO 1 opens " + String(opened)); check(click(x, env) == P::env(0, P::EnvAttack), "a click on Env 1 opens " + String(opened));
        // the line of the filter: brightest of the source's colour between core and skin
        float line = 0, best = 1e9; for (float d = 20; d < 140; d += 0.5f) { const auto c = free.at(x, middle - d), want = r.theme.sourceColour(SrcLfo1); const float off = (float) (std::abs(c.getRed() - want.getRed()) + std::abs(c.getGreen() - want.getGreen()) + std::abs(c.getBlue() - want.getBlue())); if (off < best) { best = off; line = d; } }
        check(best < 60 && click(x, middle - line) == P::filt(P::FltCutoff), "a click on the filter's line opens " + String(opened) + " (" + String(best) + ")");
        r.life->mouseMove(at(x, middle - 8)); const auto before = r.shot().marks(); r.play(1); r.up(48); r.play(0.8); r.down(50); r.play(0.3); r.life->mouseMove(at(x, middle - 9)); r.play(0.2); const auto held = r.shot().marks();
        check(! before.empty() && held.size() >= before.size() && std::abs(before[1] - held[1]) < 0.6f && std::abs(before[2] - held[2]) < 0.6f, "the picture moves under the mouse: " + text(before, 2) + "/ " + text(held, 2));
        r.life->mouseExit(at(x, middle)); r.play(0.4); check(r.shot().marks().size() <= 4, "after the mouse has gone the newest note is not shown: " + text(r.shot().marks(), 2));
    }
    // Drawn bit by bit or all at once, the picture is the same.
    {
        auto p = quiet(); set(p, "filter.on", 1); set(p, "filter.cutoff", 500); route(p, 0, SrcLfo1, P::filt(P::FltCutoff), 0.4f); set(p, "fx.reverb.on", 1); auto& r = rig(p); r.press(48);
        for (int i = 0; i < 40; ++i) { r.play(1.0 / 30); r.picture(kScale); }
        const auto a = r.shot(); r.life->setSize(980, 520); r.picture(kScale); r.life->setSize(984, 520); r.life->structureChanged(); r.watch.update(); r.life->advance(); const auto b = r.shot();
        int off = 0; for (int y = 0; y < (int) (kBottom * kScale); ++y) for (int x = (int) (kLeft * kScale); x < a.px.width; ++x) { const auto c = a.px.getPixelColour(x, y), d = b.px.getPixelColour(x, y); off += std::abs(c.getRed() - d.getRed()) + std::abs(c.getGreen() - d.getGreen()) + std::abs(c.getBlue() - d.getBlue()) > 40; }
        check(off < 200, "drawn bit by bit the picture differs in " + String(off) + " pixels");
    }
    // Three minutes: the start stays visible, memory and time stay bounded.
    {
        auto p = shaped(0.01f, 0.1f, 0.7f, 0.3f); set(p, "filter.on", 1); set(p, "filter.cutoff", 500); route(p, 0, SrcLfo1, P::filt(P::FltCutoff), 0.4f); auto& r = rig(p);
        const auto used = [] { malloc_statistics_t m; malloc_zone_statistics(nullptr, &m); return (double) m.size_in_use / 1e6; };
        const auto cost = [&](double secs) { double t = 0; int n = 0; r.run(secs, [] {}); r.run(1, [&] { const double from = juce::Time::getMillisecondCounterHiRes(); r.life->advance(); t += juce::Time::getMillisecondCounterHiRes() - from; ++n; }); return t / n; };
        r.press(48); r.play(3); r.picture(kScale); const double early = cost(0), before = used(); r.run(176); const double late = cost(0), after = used(); const auto s = r.shot();
        const double span = 256; float end = 0; for (float x = kLeft; x < 984; x += 0.5f) if (s.ribbon(x, kBottom - kRow * 1.5f) > 3) end = x;
        check(std::abs((end - kLeft) / kWide * span - r.now()) < 2, "after three minutes the body ends at " + String((end - kLeft) / kWide * span) + " s, not " + String(r.now()));
        check(after - before < 6, "a held note grew by " + String(after - before, 1) + " MB"); check(late < early * 2 + 0.3, "advance() takes " + String(late, 2) + " ms after three minutes, " + String(early, 2) + " at first");
        std::printf("three minutes held: %.1f MB more, %.2f ms a frame (%.2f at first)\n", after - before, late, early);
    }
    // Another sound in the middle of a note: back to the forecast, then on with the new one. And nothing falls over, whatever happens.
    {
        auto& r = rig(quiet()); r.press(48); r.play(0.5); auto p = shaped(0.5f, 0.3f, 0.6f, 0.3f); p.name = "Another"; r.load(p); r.play(0.1); auto marks = r.shot().marks();
        check(marks.size() == 4 && has(marks, 0.5, 2, 0.01) && has(marks, 0.8, 2, 0.01), "after loading a sound the forecast shows " + text(marks, 2));
        r.up(48); r.play(0.3); r.press(50); r.play(1); marks = r.shot().marks(); check(has(marks, 0.5, 2, column(2)) && has(marks, 0.8, 2, column(2)), "a note of the new sound: " + text(marks, 2));

        // The host changes the sample rate while the picture is open.
        r.up(50); r.play(1.5); r.proc.setRateAndBufferSizeDetails(96000, 160); r.proc.prepareToPlay(96000, 160); r.play(0.5); r.press(50); r.play(1.1); marks = r.shot().marks();
        check(has(marks, 0.5, 2, column(2)) && has(marks, 0.8, 2, column(2)), "after a change of the sample rate: " + text(marks, 2));

        juce::Random random(3); const auto& list = r.proc.presets().all(); std::vector<int> held;
        for (int i = 0; i < 240; ++i) {
            if (i % 8 == 0 && ! list.empty()) { r.proc.presets().load(random.nextInt((int) list.size())); juce::MessageManager::getInstance()->runDispatchLoopUntil(5); r.life->structureChanged(); }
            if (random.nextInt(3) > 0) { const int k = 36 + random.nextInt(48); r.down(k); held.push_back(k); }
            if (! held.empty() && random.nextInt(3) > 0) { r.up(held.back()); held.pop_back(); }
            if (random.nextInt(6) == 0) r.proc.param(random.nextInt(kNumParams)).setValueNotifyingHost(random.nextFloat());
            if (random.nextInt(4) == 0) { const int slot = random.nextInt(kNumModSlots); if (random.nextBool()) r.proc.clearRoute(slot); else r.proc.setRoute(slot, { SrcEnv1 + random.nextInt(kNumSources - 1), random.nextInt(kNumParams), random.nextInt(3) == 0 ? random.nextInt(kNumSources) : (int) SrcNone, random.nextBool() }); r.life->structureChanged(); }
            if (random.nextInt(20) == 0) { r.life->shown(false); r.watch.setActive(false); r.run(0.1); r.watch.setActive(true); r.life->structureChanged(); r.life->shown(true); }
            r.run(random.nextFloat() * 0.6f);
            const juce::Point<float> at(random.nextFloat() * 984, random.nextFloat() * 520);
            const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), at, {}, 0, 0, 0, 0, 0, r.life.get(), r.life.get(), juce::Time(), at, juce::Time(), 0, false);
            if (random.nextInt(4) > 0) r.life->mouseMove(e); else r.life->mouseExit(e);
            if (i % 5 == 0) r.life->mouseUp(e);
            r.picture(1);
        }
    }
    current.reset();
    return check.fails;
}
