#include "VizTest.h"
#include "ui/viz/Organism.h"

using namespace ichor;
using namespace ui::viz;
using juce::String;
using Pt = juce::Point<float>;

namespace {

constexpr float kTurn = juce::MathConstants<float>::twoPi, kScale = 2;

// One drawn frame, read in component coordinates.
struct Shot {
    juce::Image image; juce::Image::BitmapData px; OrganismMap map; juce::Colour bg;
    Shot(const VizRig& r, const OrganismVisual& v) : image(r.picture(kScale)), px(image, juce::Image::BitmapData::readOnly), map(v.map()), bg(r.theme.bg) {}
    juce::Colour at(Pt p) const { const int x = juce::roundToInt(p.x * kScale - 0.5f), y = juce::roundToInt(p.y * kScale - 0.5f); return x >= 0 && y >= 0 && x < px.width && y < px.height ? px.getPixelColour(x, y) : bg; }
    // 0: blank paper. Grows with the distance from it.
    float ink(Pt p) const { const auto c = at(p); return (float) (std::abs(c.getRed() - bg.getRed()) + std::abs(c.getGreen() - bg.getGreen()) + std::abs(c.getBlue() - bg.getBlue())) / 765.f; }
    // The most ink across a ray at one radius, and all of it between two radii.
    float ink(int side, float hz, float radius, float across = 1) const { const Pt p = map.at(side, hz, radius), d = (p - map.centre) / radius, n(-d.y, d.x); float m = 0; for (float s = -across; s <= across; s += 0.5f) m = juce::jmax(m, ink(p + n * s)); return m; }
    float along(int side, float hz, float from, float to, float across = 1) const { float sum = 0; for (float r = from; r < to; r += 0.5f) { const Pt p = map.at(side, hz, r), d = (p - map.centre) / r, n(-d.y, d.x); for (float s = -across; s <= across; s += 0.5f) sum += ink(p + n * s); } return sum * 0.25f; }
    // How far the spike at a frequency reaches beyond the outline.
    float spike(int side, float hz) const { float r = map.outline + 2; while (r < map.outline + map.reach + 2 && ink(side, hz, r, 2) > 0.08f) r += 0.5f; return r - map.outline - 2; }
};

struct Stand {                                                  // the picture on a rig
    explicit Stand(const Patch& p, double rate = 48000) : visual(makeOrganism(rig.ctx, rig.watch)), view(dynamic_cast<OrganismVisual&>(*visual)) {
        if (rate < 47999 || rate > 48001) { rig.proc.setRateAndBufferSizeDetails(rate, 160); rig.proc.prepareToPlay(rate, 160); }
        rig.load(p); rig.open(*visual); rig.run(0.1); visual->structureChanged();
    }
    Shot shot() const { return { rig, view }; }
    void point(Pt p) { const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), p, {}, 0, 0, 0, 0, 0, visual.get(), visual.get(), juce::Time(), p, juce::Time(), 0, false); visual->mouseMove(e); }
    void click(Pt p) { const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), p, {}, 0, 0, 0, 0, 0, visual.get(), visual.get(), juce::Time(), p, juce::Time(), 1, false); visual->mouseMove(e); visual->mouseUp(e); }
    VizRig rig; std::unique_ptr<Visual> visual; OrganismVisual& view;
};

void route(Patch& p, int slot, int source, int dest, float amount) { p.routes[(size_t) slot] = { source, dest, SrcNone, false }; p.values[(size_t) P::amt(slot)] = amount; }
float wrapped(float d) { return d - std::round(d); }

// Where the moon stands: the off-white pixels inside the glyph, whose orbit has no red to speak of in the plain theme.
float drawnPhase(const Shot& s, int source) {
    for (const auto& a : s.map.actors) if (a.source == source) {
        Pt sum; float n = 0;
        for (float y = -a.radius - 5; y <= a.radius + 5; y += 0.5f) for (float x = -a.radius - 5; x <= a.radius + 5; x += 0.5f) { const auto c = s.at(a.centre + Pt(x, y)); if (c.getRed() > 125 && x * x + y * y < (a.radius + 5) * (a.radius + 5)) { sum += Pt(x, y); ++n; } }
        if (n < 8) return -1;
        const float t = std::atan2(sum.x, -sum.y) / kTurn; return t < 0 ? t + 1 : t;
    }
    return -1;
}
// The body's edge, looked for straight down from the nucleus, where no partial ever is.
float drawnSkin(const Shot& s) { float best = 0, at = 0; for (float r = 34; r < s.map.outline - 2; r += 0.25f) if (const float v = s.ink(s.map.centre + Pt(0, r)); v > best + 0.02f) { best = v; at = r; } return at; }

Patch plain() { Patch p; set(p, "env1.attack", 0.001f); set(p, "global.limiter", 0); return p; }

} // namespace

int testOrganism() {
    Checks check { "Organism" };

    // ---- an LFO's moon stands where the engine's phase is, and goes round in the engine's time ----
    struct Case { const char* what; int sync; float value; int mode; float hz; };
    for (const Case& c : { Case { "free 0.7 Hz", 0, 0.7f, LfoFree, 0.7f }, Case { "free 3 Hz", 0, 3, LfoFree, 3 }, Case { "triggered 1.3 Hz", 0, 1.3f, LfoTrigger, 1.3f }, Case { "synced 1/4", 1, 9, LfoTrigger, 2 }, Case { "synced 1/8", 1, 12, LfoFree, 4 } }) {
        Patch p = plain(); set(p, "filter.on", 1); set(p, "filter.cutoff", 800); set(p, "lfo2.sync", (float) c.sync); set(p, c.sync ? "lfo2.div" : "lfo2.rate", c.value); set(p, "lfo2.mode", (float) c.mode); p.lfoShapes[1] = LfoShape::named("sine");
        route(p, 0, SrcLfo2, P::filt(P::FltCutoff), 0.4f);
        Stand s(p); s.rig.run(0.23); s.rig.down(48); s.rig.run(0.3);
        float worst = 0, turns = 0, last = -1; int lost = 0;
        s.rig.run(1, [&] {
            const float drawn = drawnPhase(s.shot(), SrcLfo2); if (drawn < 0) { ++lost; return; }
            worst = juce::jmax(worst, std::abs(wrapped(drawn - s.rig.watch.latest().lfoPhase[1])));
            if (last >= 0) turns += wrapped(drawn - last); last = drawn;
        });
        check(lost == 0, String(c.what) + ": the moon is missing in " + String(lost) + " frames");
        check(worst < 0.025f, String(c.what) + ": the moon is off by " + String(worst * 360, 1) + " degrees");
        check(std::abs(turns - c.hz * 29 / 30) < 0.05f, String(c.what) + ": " + String(turns, 2) + " turns a second");
    }

    // ---- echoes: spacing is the delay time, fading is the feedback ----
    for (const bool synced : { false, true }) for (const float feed : { 0.7f, 0.45f }) {
        Patch p = plain(); set(p, "fx.delay.on", 1); set(p, "fx.delay.mix", 0.5f); set(p, "fx.delay.feedback", feed); set(p, "fx.delay.sync", synced ? 1.f : 0.f);
        const float left = synced ? 0.25f : 0.31f, right = synced ? 0.375f : 0.22f;
        if (synced) { set(p, "fx.delay.divl", 12); set(p, "fx.delay.divr", 10); } else { set(p, "fx.delay.timel", left); set(p, "fx.delay.timer", right); }
        Stand s(p); const auto shot = s.shot(); const auto& m = shot.map;
        for (const int side : { 0, 1 }) {
            const float hz = 1700, time = side == 0 ? left : right;                      // a direction no arm or leader takes
            std::vector<std::pair<float, float>> rings;                                 // radius, ink
            for (float r = m.outline + 3; r < m.outline + 85; r += 0.25f) { const float v = shot.ink(side, hz, r, 0); if (v > 0.006f && v >= shot.ink(side, hz, r - 0.5f, 0) && v > shot.ink(side, hz, r + 0.5f, 0) && (rings.empty() || r - rings.back().first > 3)) rings.push_back({ r, v }); }
            const String what = String(synced ? "synced" : "free") + (side == 0 ? ", left" : ", right");
            check(rings.size() >= 2, what + ": " + String((int) rings.size()) + " echoes drawn");
            for (size_t k = 0; k < rings.size(); ++k) check(std::abs((rings[k].first - m.outline) / m.pace - time * (float) (k + 1)) < 0.02f, what + ": echo " + String((int) k + 1) + " stands at " + String((rings[k].first - m.outline) / m.pace, 3) + " s, not " + String(time * (float) (k + 1), 3));
            if (rings.size() >= 2) check(std::abs(rings[1].second / rings[0].second - feed) < 0.17f, what + ": the second echo has " + String(rings[1].second / rings[0].second, 2) + " of the first, feedback is " + String(feed, 2));
        }
    }
    {   // a short note lights the rings one after the other, each when it is heard
        Patch p = plain(); set(p, "fx.delay.on", 1); set(p, "fx.delay.mix", 0.5f); set(p, "fx.delay.feedback", 0.7f); set(p, "fx.delay.sync", 0); set(p, "fx.delay.timel", 0.4f); set(p, "fx.delay.timer", 0.4f); set(p, "env1.release", 0.01f); set(p, "osc1.table", 0); set(p, "osc1.pos", 0);      // a sine, so that no spike stands in the way
        Stand s(p); s.rig.down(60); s.rig.run(0.0667); s.rig.up(60);
        std::array<float, 2> best {}, when {}; float t = 0.0667f;
        s.rig.run(1.1, [&] { t += 1.f / 30; const auto shot = s.shot(); for (size_t k = 0; k < 2; ++k) if (const float v = shot.ink(1, 1700, shot.map.outline + 0.4f * (float) (k + 1) * shot.map.pace, 0); v > best[k] + 0.01f) { best[k] = v; when[k] = t; } });
        for (size_t k = 0; k < 2; ++k) check(std::abs(when[k] - 0.4f * (float) (k + 1) - 0.03f) < 0.08f, "echo " + String((int) k + 1) + " lights up after " + String(when[k], 2) + " s");
    }

    // ---- the wall stops what the filter stops ----
    const float note = noteToHz(48);
    auto beyond = [&](const Shot& s, float k) { return s.along(1, note * k, s.map.wall + 11, s.map.skin - 3, 2); };
    auto inside = [&](const Shot& s, float k) { return s.along(1, note * k, 45, s.map.wall - 22, 2); };
    {
        Patch p = plain(); set(p, "filter.on", 1); set(p, "filter.type", FtLP24); set(p, "filter.cutoff", 350); set(p, "filter.res", 0);
        Stand s(p); s.rig.down(48, 1); s.rig.run(0.6); const auto closed = s.shot();
        check(inside(closed, 1) > 4 && inside(closed, 8) > 3 && inside(closed, 11) > 2, "partials are missing inside the wall: " + String(inside(closed, 1), 1) + ", " + String(inside(closed, 8), 1) + ", " + String(inside(closed, 11), 1));
        check(beyond(closed, 1) > 1.5f, "the fundamental does not get out: " + String(beyond(closed, 1), 2));
        for (const float k : { 8.f, 11.f, 16.f }) check(beyond(closed, k) < 0.05f, "partial " + String(k, 0) + " gets through a closed wall: " + String(beyond(closed, k), 2));
        check(closed.spike(1, note * 12) < 2 && closed.spike(1, note) > 15, "output spikes behind a closed filter: " + String(closed.spike(1, note * 12), 1) + " and " + String(closed.spike(1, note), 1));
        s.rig.proc.setParamPlain(P::filt(P::FltCutoff), 20000); s.rig.run(0.6); const auto open = s.shot();
        for (const float k : { 1.f, 8.f, 11.f }) check(beyond(open, k) > 0.8f, "partial " + String(k, 0) + " stays inside an open wall: " + String(beyond(open, k), 2));
        check(open.spike(1, note * 12) > 8, "no output spike behind an open filter: " + String(open.spike(1, note * 12), 1));
        // the wall itself: thick over what it holds back, thin where it is open
        auto thick = [](const Shot& x, float hz) { float n = 0; for (float r = x.map.wall - 14; r < x.map.wall + 14; r += 0.25f) n += x.ink(0, hz, r, 0) > 0.12f ? 0.25f : 0.f; return n; };
        Patch q = p; set(q, "osc1.on", 0); Stand t(q); const auto wall = t.shot();
        check(thick(wall, 5000) > 8 && thick(wall, 60) < 4, "the wall is " + String(thick(wall, 5000), 1) + " thick over 5 kHz and " + String(thick(wall, 60), 1) + " over 60 Hz");
    }
    {   // at about half strength: dimmed, not gone
        Patch p = plain(); set(p, "filter.on", 1); set(p, "filter.type", FtLP6); set(p, "filter.cutoff", note * 3); set(p, "filter.res", 0);
        Stand s(p); s.rig.down(48, 1); s.rig.run(0.6); const auto half = s.shot(); s.rig.proc.setParamPlain(P::filt(P::FltCutoff), 20000); s.rig.run(0.6); const auto open = s.shot();
        const float a = beyond(half, 5), b = beyond(open, 5); check(a > 0.1f * b && a < 0.85f * b, "a partial at half strength shows " + String(a, 2) + " of " + String(b, 2));
    }
    {   // a source routed past the filter ignores the wall
        Patch p = plain(); set(p, "filter.on", 1); set(p, "filter.type", FtLP24); set(p, "filter.cutoff", 200); set(p, "osc1.route", RouteFx);
        Stand s(p); s.rig.down(48, 1); s.rig.run(0.6); check(beyond(s.shot(), 8) > 0.8f, "a source routed past the filter is held back");
    }

    // ---- the size of a partial is its measured level ----
    {
        Patch p = plain(); std::vector<std::pair<float, float>> seen;
        for (const float level : { 1.f, 0.4f, 0.12f }) {
            set(p, "osc1.level", level); Stand s(p); s.rig.down(48, 1); s.rig.run(0.6); const auto shot = s.shot(); float per; const auto fine = s.rig.watch.partials(TapOscOut, per);
            for (const int k : { 1, 2, 3, 4, 6 }) { float amp = 0; const int b = juce::roundToInt(note * (float) k / per); for (int i = b - 2; i <= b + 2; ++i) amp = juce::jmax(amp, fine[(size_t) i]); seen.push_back({ glow(gainToDb(amp), hzBand(note * (float) k)), shot.along(1, note * (float) k, 45, shot.map.skin - 4, 3.5f) }); }
        }
        std::sort(seen.begin(), seen.end()); int wrong = 0;
        for (size_t i = 0; i < seen.size(); ++i) for (size_t j = i + 1; j < seen.size(); ++j) wrong += seen[j].first > seen[i].first + 0.06f && seen[j].second < seen[i].second * 1.02f;
        check(wrong <= 2 && seen.back().second > seen.front().second * 2.5f, String(wrong) + " partials are drawn larger than louder ones; quietest " + String(seen.front().second, 1) + ", loudest " + String(seen.back().second, 1));
        set(p, "osc1.level", 0); Stand s(p); s.rig.down(48, 1); s.rig.run(0.4); check(s.shot().along(1, note, 45, 130, 3) < 0.5f, "a silent oscillator sends out partials");
    }
    {   // left is left
        Patch p = plain(); set(p, "osc1.pan", -1); Stand s(p); s.rig.down(48, 1); s.rig.run(0.5); const auto shot = s.shot();
        check(shot.along(0, note * 3, 45, 130, 2) > 3 && shot.along(1, note * 3, 45, 130, 2) < 0.5f && shot.spike(0, note) > 15 && shot.spike(1, note) < 2, "a source panned left is not on the left");
    }

    // ---- the body breathes with the amp ----
    {
        Patch p = plain(); set(p, "env1.attack", 0.4f); set(p, "env1.decay", 0.4f); set(p, "env1.sustain", 0.4f); set(p, "env1.release", 0.5f); set(p, "global.velsens", 0);
        Stand s(p); const float rest = drawnSkin(s.shot()); float worst = 0, least = 1, most = 0; std::array<float, 3> size {};
        const auto follow = [&] { const auto shot = s.shot(); const float full = rest / 0.62f, gain = s.rig.watch.latest().numVoices > 0 ? s.rig.watch.latest().voices[0].gain : 0.f, drawn = (drawnSkin(shot) / full - 0.62f) / 0.38f; worst = juce::jmax(worst, std::abs(drawn - gain)); least = juce::jmin(least, drawn); most = juce::jmax(most, drawn); };
        s.rig.down(48, 1); s.rig.run(0.2, follow); size[0] = most; s.rig.run(0.3, follow); size[1] = most; s.rig.run(0.7, follow); least = 1; s.rig.run(0.1, follow); size[2] = least; s.rig.up(48); s.rig.run(0.8, follow);
        check(s.shot().along(1, noteToHz(48), 34, rest - 4, 2) < 0.2f, "partials in a body without a note");
        check(worst < 0.03f, "the body's size is off the amp's gain by " + String(worst, 3));
        check(size[0] < 0.7f && size[1] > 0.95f && std::abs(size[2] - 0.4f) < 0.04f && least < 0.02f, "attack " + String(size[0], 2) + ", peak " + String(size[1], 2) + ", sustain " + String(size[2], 2) + ", end " + String(least, 2));
    }

    // ---- every effect leaves a trace, and none when it is off ----
    {
        const auto play = [&](const Patch& p) { Stand s(p); s.rig.down(48, 1); s.rig.run(0.7); return s.shot(); };
        const auto differ = [](const Shot& a, const Shot& b) { int n = 0; for (int y = 0; y < a.px.height; ++y) for (int x = 0; x < a.px.width; ++x) n += a.px.getPixelColour(x, y) != b.px.getPixelColour(x, y); return n; };
        const auto bare = play(plain());
        for (int u = 0; u < P::kNumFx; ++u) {
            Patch p = plain();
            const auto put = [&](int k, float v) { p.values[(size_t) P::fx(u, k)] = v; };
            put(P::FxMix, u == P::FxDist || u == P::FxEq || u == P::FxComp || u == P::FxFilter || u == P::FxTrem || u == P::FxUtil ? 1.f : 0.5f);
            if (u == P::FxDist) put(P::DistDrive, 0.6f); if (u == P::FxComp) { put(P::CompThresh, -40); put(P::CompRatio, 10); } if (u == P::FxEq) put(P::EqMidGain, 12); if (u == P::FxFilter) put(P::FfCutoff, 600);
            if (u == P::FxCrush) { put(P::CruBits, 5); put(P::CruRate, 5000); } if (u == P::FxTrem) put(P::TreDepth, 1); if (u == P::FxShift) put(P::ShiFreq, 200); if (u == P::FxUtil) put(P::UtiGain, 12);
            const auto off = play(p); put(P::FxOn, 1); const auto on = play(p); const String who = fxName(u);
            check(differ(off, bare) == 0, who + " shows while it is off: " + String(differ(off, bare)) + " pixels");
            check(on.map.coats.size() == 1 && on.map.coats[0].unit == u, who + " has no ring");
            if (on.map.coats.size() != 1) continue;
            const float r = on.map.coats[0].radius; float bent = 0; int drawn = 0;       // how far the ring strays from a circle
            for (const int side : { 0, 1 }) for (float hz = 60; hz < 14000; hz *= 1.06f) { float best = 0, at = r; for (float x = r - 10; x < on.map.outline - 1.f; x += 0.25f) if (const float v = on.ink(side, hz, x, 0); x > on.map.skin + 2 && v > best) { best = v; at = x; } drawn += best > 0.15f; bent = juce::jmax(bent, std::abs(at - r)); }
            check(drawn > 150, who + ": its ring is drawn at " + String(drawn) + " places only");
            check(bent > 1, who + ": its ring stays a circle although it changes the sound (" + String(bent, 1) + ")");
        }
        // reverb: haze in the open space beside the cell, reaching further with a longer decay, and still there when the note is gone
        const auto dust = [](const Shot& s) { float n = 0; for (float r = s.map.outline + 62; r < 262; r += 0.5f) for (const float hz : { 131.f, 262.f }) n += s.ink(1, hz, r, 6); return n; };
        Patch p = plain(); set(p, "fx.reverb.on", 1); set(p, "fx.reverb.mix", 0.6f); set(p, "fx.reverb.decay", 6); set(p, "env1.release", 0.02f);
        Stand s(p); s.rig.down(48, 1); s.rig.run(1.2); const float wet = dust(s.shot()); s.rig.up(48); s.rig.run(0.4); const float tail = dust(s.shot()); s.rig.run(6.5); const float after = dust(s.shot());
        check(dust(bare) < 1 && wet > 20 && tail > 0.35f * wet && after < 0.5f * tail, "haze: dry " + String(dust(bare), 1) + ", playing " + String(wet, 1) + ", tail " + String(tail, 1) + ", end " + String(after, 1));
        set(p, "fx.reverb.decay", 0.5f); const float brief = dust(play(p)); check(brief < 0.7f * wet, "a short reverb reaches as far as a long one: " + String(brief, 1) + " and " + String(wet, 1));
    }

    // ---- distortion adds spikes where it adds partials and nowhere else ----
    {
        Patch p = plain(); set(p, "osc1.table", 0); set(p, "osc1.pos", 0); set(p, "osc1.level", 1); set(p, "fx.dist.mode", 2); set(p, "fx.dist.drive", 0.7f); set(p, "fx.dist.mix", 1);      // a sine into a symmetrical clipper: odd partials only
        Stand off(p); off.rig.down(69, 1); off.rig.run(0.6); const auto clean = off.shot(); set(p, "fx.dist.on", 1); Stand on(p); on.rig.down(69, 1); on.rig.run(0.6); const auto dirty = on.shot(); const float f = noteToHz(69);      // a pitch whose partials miss the leader lines
        for (const float k : { 1.f, 2.f, 3.f, 4.f, 5.f, 6.f, 7.f }) {
            const float a = clean.spike(1, f * k), b = dirty.spike(1, f * k); const bool odd = juce::roundToInt(k) % 2 == 1;
            check(k > 1.5f ? a < 2 : a > 15, "clean sine, partial " + String(k, 0) + ": spike of " + String(a, 1));
            check(odd ? b > 6 : b < 2, "clipped sine, partial " + String(k, 0) + ": spike of " + String(b, 1));
        }
        // the new ones grow out of the distortion's ring, not out of the nucleus
        check(dirty.along(1, f * 3, 45, dirty.map.skin - 4, 1) < 0.4f, "a partial the oscillator never made leaves the nucleus");
        check(dirty.map.coats.size() == 1 && dirty.along(1, f * 3, dirty.map.coats[0].radius + 3, dirty.map.outline - 2, 1) > 0.3f, "the new partial does not start at the distortion's ring");
    }

    // ---- silence still shows how the sound is built ----
    {
        Patch p = plain(); for (const char* id : { "osc2.on", "osc3.on", "sub.on", "noise.on", "filter.on", "fx.dist.on", "fx.eq.on", "fx.delay.on", "fx.reverb.on" }) set(p, id, 1); set(p, "filter.cutoff", 300); set(p, "osc2.filter", 1); route(p, 0, SrcLfo1, P::filt(P::FltCutoff), 0.3f);
        Stand s(p); s.rig.run(4); const auto a = s.shot();                              // switching effects on is not quite silent itself
        check(a.map.seeds.size() == 5, "idle: " + String((int) a.map.seeds.size()) + " sources");
        for (const auto& x : a.map.seeds) { int n = 0; for (int k = 0; k < 36; ++k) { float m = 0; for (float r = x.radius - 3; r < x.radius + 4; r += 0.5f) m = juce::jmax(m, a.ink(x.centre + Pt(std::sin((float) k * kTurn / 36), std::cos((float) k * kTurn / 36)) * r)); n += m > 0.15f; } check(n > 27, "idle: source " + String(x.kind) + " is drawn at " + String(n) + " of 36 places"); }
        for (const auto& c : a.map.coats) check(a.ink(0, 40, c.radius, 0) + a.ink(0, 40, c.radius + 0.4f, 0) + a.ink(0, 40, c.radius - 0.4f, 0) > 0.2f, "idle: no ring for " + String(fxName(c.unit)));
        check(a.map.coats.size() == 4 && ! a.map.echoes.empty() && a.map.wall > 0, "idle: parts are missing");
        s.rig.run(0.5); const auto b = s.shot(); int moved = 0;                          // calm: only the moon may move
        for (int y = 0; y < a.px.height; ++y) for (int x = 480; x < a.px.width; ++x) moved += a.px.getPixelColour(x, y) != b.px.getPixelColour(x, y);
        check(moved == 0, "idle: " + String(moved) + " pixels of the cell move in silence");
    }

    // ---- pointing lights what belongs together, clicking opens it ----
    {
        Patch p = plain(); set(p, "filter.on", 1); set(p, "filter.cutoff", 500); route(p, 0, SrcLfo1, P::filt(P::FltCutoff), 0.3f); route(p, 1, SrcLfo2, P::osc(0, P::OscPos), 0.3f);
        Stand s(p); s.rig.down(48); s.rig.run(0.6); int asked = -9; s.visual->onEdit = [&](int q) { asked = q; };
        const auto lightest = [](const Shot& x, int source) { float m = 0; for (const auto& a : x.map.actors) if (a.source == source) for (float dx = 0; dx < 60; dx += 0.5f) for (float dy = -24; dy < 0; dy += 0.5f) m = juce::jmax(m, x.ink(Pt(dx, a.centre.y + dy))); return m; };
        auto m = s.view.map(); s.point(m.centre + Pt(0, -m.wall)); const auto shot = s.shot();
        check(lightest(shot, SrcLfo1) > 0.7f && lightest(shot, SrcLfo2) < 0.35f, "pointing at the filter: LFO 1 at " + String(lightest(shot, SrcLfo1), 2) + ", LFO 2 at " + String(lightest(shot, SrcLfo2), 2));
        s.click(m.centre + Pt(0, -m.wall)); check(asked == P::filt(P::FltCutoff), "a click on the wall opens " + String(asked));
        s.click(m.centre); check(asked == P::osc(0, P::OscPos), "a click on the source opens " + String(asked));
        for (const auto& a : m.actors) if (a.source == SrcLfo2) { s.click(a.centre); check(asked == P::lfo(1, P::LfoRate), "a click on LFO 2 opens " + String(asked)); }
    }

    // ---- nothing breaks it ----
    {   // a light layout: marks get darker than the paper, not lighter
        Patch p = plain(); set(p, "filter.on", 1); set(p, "filter.cutoff", 900); Stand s(p); s.rig.theme.bg = juce::Colours::white; s.rig.theme.text = juce::Colours::black;
        s.rig.down(48, 1); s.rig.run(0.6); const auto shot = s.shot();
        check(inside(shot, 1) > 4 && shot.spike(1, note) > 10 && shot.ink(shot.map.centre + Pt(0, shot.map.skin)) > 0.5f, "nothing to see on white paper");
    }
    for (const double rate : { 44100.0, 96000.0 }) {
        Patch p = plain(); set(p, "filter.on", 1); set(p, "filter.cutoff", 400); set(p, "filter.type", FtLP24);
        Stand s(p, rate); s.rig.down(48, 1); s.rig.run(1.0); const auto shot = s.shot();
        check(shot.spike(1, note) > 15 && shot.spike(1, note * 12) < 2, String(rate) + " Hz: spikes of " + String(shot.spike(1, note), 1) + " and " + String(shot.spike(1, note * 12), 1));
    }
    {
        Patch all; for (const char* id : { "osc2.on", "osc3.on", "sub.on", "noise.on", "filter.on", "osc1.filter", "osc2.filter", "osc3.filter", "arp.on" }) set(all, id, 1);
        for (int u = 0; u < P::kNumFx; ++u) all.values[(size_t) P::fx(u, P::FxOn)] = 1;
        for (int k = 0; k < kNumModSlots; ++k) route(all, k, 1 + k % (kNumSources - 1), (k * 37) % P::ArpBase, 0.5f);
        Stand s(all); juce::Random rnd(3); const auto& list = s.rig.proc.presets().all(); int blank = 0, shown = 0;
        const auto look = [&] { const auto x = s.shot(); float n = 0; for (int k = 0; k < 72; ++k) n += x.ink(x.map.centre + Pt(std::sin((float) k * kTurn / 72), std::cos((float) k * kTurn / 72)) * (x.map.outline)); blank += n < 5; ++shown; };
        for (const int n : { 36, 48, 55, 64, 71 }) s.rig.down(n); s.rig.run(0.5); look();
        for (int i = 0; i < (int) list.size(); ++i) { s.rig.proc.presets().load(i); if (i % 3 == 0) for (int k = 0; k < 4; ++k) s.rig.down(36 + rnd.nextInt(48)); juce::MessageManager::getInstance()->runDispatchLoopUntil(i % 5 == 0 ? 4 : 0); if (i % 4 == 0) s.visual->structureChanged(); s.rig.run(i % 7 == 0 ? 0.3 : 0.07); if (i % 5 == 0) { s.point({ (float) rnd.nextInt(984), (float) rnd.nextInt(474) }); s.rig.run(0.04); look(); } }
        check(blank == 0 && shown > 5, String(blank) + " of " + String(shown) + " pictures are empty");
    }
    return check.fails;
}
