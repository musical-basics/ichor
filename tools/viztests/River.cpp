// The River: what is drawn between two stations is the sound there, and it gets there when the picture says so.
#include "VizTest.h"
#include "ui/viz/River.h"

using namespace ichor;
using namespace ui::viz;
using juce::String;
using Rect = juce::Rectangle<float>;

namespace {

struct Scene {
    VizRig rig; std::unique_ptr<Visual> river; const RiverMap& map; int edited = -1;
    Scene() : river(makeRiver(rig.ctx, rig.watch)), map(dynamic_cast<const RiverMap&>(*river)) { river->onEdit = [this](int p) { edited = p; }; rig.open(*river); }
    void load(const Patch& p) { rig.load(p); river->structureChanged(); rig.run(0.1); }
    void turn(int param, float plain) { rig.proc.param(param).setValueNotifyingHost(toNorm(param, plain)); }
    const RiverMap::Place* place(const String& name) { all = map.places(); for (const auto& p : all) if (p.name == name) return &p; return nullptr; }
    void point(juce::Point<float> at, bool click = false) {
        const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), at, {}, 0, 0, 0, 0, 0, river.get(), river.get(), juce::Time(), at, juce::Time(), 1, false);
        river->mouseMove(e); if (click) river->mouseDown(e);
    }
    std::vector<RiverMap::Place> all;
};

// Mean brightness 0..1 above the empty background of the pixels between two frequencies.
float lit(const juce::Image& i, Rect r, float lowHz, float highHz) {
    const auto y = [&](float hz) { return r.getBottom() - (hzBand(hz) + 0.5f) / (float) kBands * r.getHeight(); };
    const auto a = r.withTop(y(highHz)).withBottom(y(lowHz)).reduced(juce::jmin(3.f, r.getWidth() * 0.2f), 0).getSmallestIntegerContainer().getIntersection(i.getBounds());
    const float floor = ui::Theme().display.getBrightness();
    double sum = 0; int n = 0;
    for (int py = a.getY(); py < a.getBottom(); ++py) for (int x = a.getX(); x < a.getRight(); ++x) { sum += juce::jmax(0.f, i.getPixelAt(x, py).getBrightness() - floor); ++n; }
    return n > 0 ? (float) (sum / n) : -1.f;
}
int differing(const juce::Image& a, const juce::Image& b, juce::Rectangle<int> r) {
    int n = 0;
    for (int y = r.getY(); y < r.getBottom(); ++y) for (int x = r.getX(); x < r.getRight(); ++x) { const auto p = a.getPixelAt(x, y), q = b.getPixelAt(x, y); n += std::abs(p.getRed() - q.getRed()) + std::abs(p.getGreen() - q.getGreen()) + std::abs(p.getBlue() - q.getBlue()) > 24; }
    return n;
}
String num(float v) { return String(v, 3); }

} // namespace

int testRiver() {
    Checks check { "River" };
    const juce::Rectangle<int> stage(0, 0, 984, 520 - Visual::kCaption);

    // What is struck has a spring of its own; its high partials are gone long before the low ones, and a click on it asks for its level.
    {
        Scene s; Patch p; set(p, "osc1.on", 0); set(p, "strike.on", 1); set(p, "strike.type", SkString); set(p, "strike.route", RouteFx); set(p, "strike.hard", 0.7f); set(p, "global.limiter", 0);
        s.load(p); s.rig.down(48); s.rig.run(0.5); const auto water = s.map.water(TapStrike); const auto early = s.rig.picture(); s.rig.run(2); const auto late = s.rig.picture();
        const float high = lit(early, water, 1500, 3000), low = lit(early, water, 110, 160); check(water.getWidth() > 8 && high > 0.05f && low > 0.05f, "strike: no water at the spring: " + num(high) + " " + num(low));
        check(lit(late, water, 1500, 3000) / high < 0.4f * lit(late, water, 110, 160) / low, "strike: the high partials do not die first: " + num(lit(late, water, 1500, 3000)) + " after " + num(high) + ", " + num(lit(late, water, 110, 160)) + " after " + num(low));
        s.point({ water.getX() - 12, water.getCentreY() }, true); check(s.edited == P::strike(P::StrLevel), "strike: a click opens parameter " + String(s.edited));
    }

    // A low-pass takes the highs out of the stream behind its gate, not in front of it; opening it brings them back.
    for (const bool main : { true, false }) {
        Scene s; Patch p; const int cutoff = main ? P::filt(P::FltCutoff) : P::osc(0, P::OscCutoff);
        set(p, main ? "filter.on" : "osc1.filter", 1); p.values[(size_t) (main ? P::filt(P::FltType) : P::osc(0, P::OscFiltType))] = FtLP24; p.values[(size_t) cutoff] = 400;
        s.load(p); s.rig.down(48); s.rig.run(1.5);
        const int in = main ? TapMainIn : TapOsc, out = main ? TapMainOut : TapOscOut; const String who = main ? "main filter: " : "own filter: ";
        const auto front = s.map.water(in), behind = s.map.water(out);
        check(front.getWidth() > 8 && behind.getWidth() > 8 && front.getRight() < behind.getX(), who + "no water in front of or behind the gate");
        auto shut = s.rig.picture();
        check(lit(shut, front, 2500, 9000) > 0.1f, who + "the highs are missing in front of the gate: " + num(lit(shut, front, 2500, 9000)));
        check(lit(shut, behind, 2500, 9000) < 0.02f, who + "the highs are still there behind it: " + num(lit(shut, behind, 2500, 9000)));
        check(lit(shut, behind, 110, 160) > 0.7f * lit(shut, front, 110, 160), who + "the fundamental suffered");
        s.turn(cutoff, 20000); s.rig.run(1.2);
        auto open = s.rig.picture();
        check(lit(open, behind, 2500, 9000) > 0.8f * lit(open, front, 2500, 9000), who + "opening it does not bring the highs back: " + num(lit(open, behind, 2500, 9000)));
        // the gate itself is drawn and leans away from the blocked side
        const auto* g = s.place(main ? "Main filter" : "LP 24"); check(g != nullptr, who + "no gate");
        if (g != nullptr) check(differing(shut, open, Rect::leftTopRightBottom(g->left, g->top, g->right, g->bottom).getSmallestIntegerContainer()) > 200, who + "the gate looks the same open and shut");
    }

    // An effect that is off has no station and leaves no trace; switched on it shows what it really does.
    {
        Scene s; Patch p; set(p, "filter.on", 1); set(p, "filter.type", FtLP24); set(p, "filter.cutoff", 500); set(p, "fx.dist.drive", 0.7f); set(p, "global.limiter", 0);
        s.load(p); s.rig.down(48); s.rig.run(1.5);
        check(s.place("Distort") == nullptr && s.map.water(tapAfter(P::FxDist)).isEmpty(), "an effect that is off has a station");
        const auto before = s.rig.picture();
        s.turn(P::fx(P::FxDist, P::DistOn), 1); s.rig.run(1.3);
        check(s.place("Distort") != nullptr, "switching an effect on does not add its station");
        const auto on = s.rig.picture(); const auto front = s.map.water(TapFxIn), behind = s.map.water(tapAfter(P::FxDist));
        check(lit(on, behind, 2000, 6000) > lit(on, front, 2000, 6000) + 0.08f, "the tones distortion makes are not in the picture: " + num(lit(on, front, 2000, 6000)) + " to " + num(lit(on, behind, 2000, 6000)));
        const auto& m = s.rig.watch.bands(TapFxIn); const auto& n = s.rig.watch.bands(tapAfter(P::FxDist)); float gained = 0; for (int i = 82; i < 98; ++i) gained += (n[(size_t) i] - m[(size_t) i]) / 16.f;
        check(gained > 10, "the test itself is wrong: distortion adds " + num(gained) + " dB");
        s.turn(P::fx(P::FxDist, P::DistOn), 0); s.rig.run(1.3);
        check(s.place("Distort") == nullptr, "switching an effect off leaves its station");
        const auto after = s.rig.picture(); check(differing(before, after, stage) < 1200, "switching an effect off leaves a trace: " + String(differing(before, after, stage)) + " pixels");
    }

    // An onset travels downstream at the speed the picture claims, and the note's end does too.
    for (const double rate : { 48000.0, 44100.0, 96000.0 }) {
        Scene s; Patch p; set(p, "env1.attack", 0.001f); set(p, "env1.release", 0.02f); s.load(p);
        s.rig.proc.setRateAndBufferSizeDetails(rate, 160); s.rig.proc.prepareToPlay(rate, 160); s.rig.run(0.4);
        const auto near = s.map.water(TapOscOut), far = s.map.water(TapOut); const float x[2] { near.getX() + 24, far.getRight() - 24 }; const Rect at[2] { near.withX(x[0]).withWidth(8), far.withX(x[1]).withWidth(8) };
        double on[2] { -1, -1 }, off[2] { -1, -1 }, t = 0; int frame = 0;
        s.rig.down(60);
        s.rig.run(3 * rate / 48000, [&] {
            t += s.rig.watch.elapsed(); if (++frame == 30) s.rig.up(60);
            const auto i = s.rig.picture();
            for (int k = 0; k < 2; ++k) { const bool bright = lit(i, at[k], 2000, 8000) > 0.05f; if (bright && on[k] < 0) on[k] = t; if (! bright && on[k] >= 0 && off[k] < 0) off[k] = t; }
        });
        const double wanted = (double) (x[1] - x[0]) / (double) RiverMap::kSpeed; const String who = String(rate / 1000, 1) + " kHz: ";
        check(on[0] >= 0 && on[0] < 0.12, who + "the note is late at the spring: " + String(on[0], 3) + " s");
        check(std::abs(on[1] - on[0] - wanted) < 0.045, who + "the onset takes " + String(on[1] - on[0], 3) + " s, not " + String(wanted, 3));
        check(std::abs(off[1] - off[0] - wanted) < 0.06, who + "the end takes " + String(off[1] - off[0], 3) + " s, not " + String(wanted, 3));
    }

    // A source routed to Direct Out does not pass through the effects, but is there at the end.
    {
        Scene s; Patch p; set(p, "osc1.route", RouteDirect); for (const char* id : { "fx.dist.on", "fx.reverb.on", "fx.eq.on" }) set(p, id, 1);
        s.load(p); s.rig.down(48); s.rig.run(1.6);
        const auto i = s.rig.picture();
        check(lit(i, s.map.water(TapDirect), 100, 6000) > 0.1f, "the direct stream is dark"); check(lit(i, s.map.water(TapOut), 100, 6000) > 0.1f, "the direct stream does not reach the output");
        for (const int tap : { (int) TapFxIn, tapAfter(P::FxDist), tapAfter(P::FxReverb), tapAfter(P::FxEq) }) { const auto w = s.map.water(tap); check(! w.isEmpty() && lit(i, w, 150, 850) < 0.02f, "a direct source shows up at tap " + String(tap)); }
        check(! s.map.water(TapDirect).intersects(s.map.water(tapAfter(P::FxDist))), "the direct stream runs through the effects");
        s.turn(P::osc(0, P::OscRoute), RouteFx); s.rig.run(1.6);
        const auto j = s.rig.picture(); check(s.map.water(TapDirect).isEmpty() && lit(j, s.map.water(tapAfter(P::FxDist)), 100, 6000) > 0.1f, "changing the route does not move the stream");
    }

    // Colour says who made it: down at the sub's own pitch the output has the sub's colour, above it the oscillator's.
    {
        Scene s; Patch p; set(p, "sub.on", 1); set(p, "sub.shape", 0); set(p, "sub.octave", -1); set(p, "sub.level", 0.8f); s.load(p); s.rig.down(60); s.rig.run(1.6);
        const auto i = s.rig.picture(); const auto w = s.map.water(TapOut);
        const auto at = [&](float hz) { return i.getPixelAt((int) w.getCentreX(), (int) (w.getBottom() - (hzBand(hz) + 0.5f) / (float) kBands * w.getHeight())); };
        const auto hue = [](juce::Colour a, juce::Colour b) { const float d = std::abs(a.getHue() - b.getHue()); return juce::jmin(d, 1 - d); };
        const auto low = at(noteToHz(48)), high = at(noteToHz(60)); const auto& t = s.rig.theme;
        check(hue(low, t.sub) < hue(low, t.osc[0]), "the sub's tone has the colour " + low.toString()); check(hue(high, t.osc[0]) < hue(high, t.sub), "the oscillator's tone has the colour " + high.toString());
    }

    // Silence shows the whole structure and holds still.
    {
        Scene s; Patch p; set(p, "filter.on", 1); set(p, "filter.cutoff", 700); set(p, "osc2.on", 1); set(p, "fx.reverb.on", 1); s.load(p); s.rig.run(2);
        const auto a = s.rig.picture(); int bright = 0; for (int x = 0; x < stage.getWidth(); ++x) for (int y = 0; y < stage.getHeight(); ++y) bright += a.getPixelAt(x, y).getBrightness() > 0.5f;
        check(bright > 1500, "silence is an empty picture: " + String(bright) + " bright pixels");
        for (const char* name : { "Main filter", "Amp", "Reverb", "Volume" }) {
            const auto* g = s.place(name); check(g != nullptr, String("silence hides ") + name); if (g == nullptr) continue;
            int line = 0; for (int y = (int) g->top + 2; y < (int) g->bottom - 2; ++y) for (int x = (int) g->left; x <= (int) g->right; ++x) if (a.getPixelAt(x, y).getBrightness() > 0.25f) { ++line; break; }
            check(line > (int) (0.9f * (g->bottom - g->top)), String(name) + " is not drawn from top to bottom: " + String(line));
        }
        s.rig.run(1); check(differing(a, s.rig.picture(), stage) == 0, "silence is not still");
        s.turn(P::filt(P::FltCutoff), 5000); s.rig.run(0.2); check(differing(a, s.rig.picture(), stage) > 100, "turning the filter in silence does not move its gate");
    }

    // Pointing dims the rest; a click opens the place where the part is edited.
    {
        Scene s; Patch p; set(p, "filter.on", 1); set(p, "filter.cutoff", 700); set(p, "fx.reverb.on", 1); p.routes[0] = { SrcLfo1, P::filt(P::FltCutoff), SrcNone, false }; p.values[(size_t) P::amt(0)] = 0.3f;
        s.load(p); s.rig.down(48); s.rig.run(1.6);
        const auto plain = s.rig.picture(); const auto* g = s.place("Main filter"); const juce::Point<float> gate(g->x, g->bottom - 20);
        s.point(gate, true); const auto lit1 = s.rig.picture();
        check(s.edited == P::filt(P::FltCutoff), "clicking the main filter opens parameter " + String(s.edited));
        const auto far = s.map.water(TapOut), here = s.map.water(TapMainOut);
        check(lit(lit1, far, 100, 500) < 0.5f * lit(plain, far, 100, 500), "pointing at the filter does not dim the output"); check(lit(lit1, here, 100, 500) > 0.9f * lit(plain, here, 100, 500), "pointing at the filter dims what it does");
        for (const auto& [name, param] : { std::pair("Reverb", P::fx(P::FxReverb, P::FxMix)), std::pair("Amp", kLoudness), std::pair("Volume", P::glo(P::GloVolume)) }) { const auto* q = s.place(name); s.point({ q->x, q->bottom - 20 }, true); check(s.edited == param, String("clicking ") + name + " opens parameter " + String(s.edited)); }
        s.point({ 20, s.map.water(TapOscOut).getCentreY() }, true); check(s.edited == P::osc(0, P::OscPos), "clicking the oscillator opens parameter " + String(s.edited));
        s.point({ 20, 34 }, true); check(s.edited == P::lfo(0, P::LfoRate) || s.edited == P::env(0, P::EnvAttack), "clicking a thread opens parameter " + String(s.edited));
        s.point({ -1, -1 }); check(differing(plain, s.rig.picture(), stage) == 0, "the picture does not recover from pointing");
    }

    // Turning a macro shows its thread for a moment, though it moves nothing by itself.
    {
        Scene s; Patch p; set(p, "filter.on", 1); set(p, "filter.cutoff", 700); p.routes[0] = { SrcMacro1, P::filt(P::FltCutoff), SrcNone, false }; p.values[(size_t) P::amt(0)] = 0.4f;
        s.load(p); s.rig.down(48); s.rig.run(1.5);
        const juce::Rectangle<int> threads(0, 0, 330, 34); const auto before = s.rig.picture();
        s.turn(P::macro(0), 0.5f); s.rig.run(0.2); check(differing(before, s.rig.picture(), threads) > 150, "turning a macro does not show its thread");
        s.rig.run(2); check(differing(before, s.rig.picture(), threads) == 0, "the thread of a macro stays after it was turned");
    }

    // Hosts with large buffers bring no news in some frames and a lot in others; the stream has no holes. A host that stops lets it run dry.
    {
        Scene s; Patch p; s.load(p); s.rig.down(60); s.rig.run(0.1);
        juce::AudioBuffer<float> b(2, 2048); juce::MidiBuffer none; double due = 0; int holes = 0;
        for (int f = 0; f < 90; ++f) {
            for (due += 1600; due >= 2048; due -= 2048) s.rig.proc.processBlock(b, none);
            s.rig.watch.update(); s.river->advance();
            if (f < 45) continue;
            const auto i = s.rig.picture(); const auto w = s.map.water(TapFxIn);
            for (float x = w.getX() + 2; x < w.getRight() - 6; x += 4) holes += lit(i, w.withX(x).withWidth(4), 300, 6000) < 0.1f;
        }
        check(holes == 0, "large buffers leave " + String(holes) + " holes in the stream");
        for (int f = 0; f < 60; ++f) { s.rig.watch.update(); s.river->advance(); }
        check(lit(s.rig.picture(), s.map.water(TapFxIn), 300, 6000) < 0.02f, "the stream goes on after the host has stopped");
    }

    // Nothing breaks it: everything on, everything off, sounds and rates changing in mid-flight; names stay inside and apart.
    {
        Scene s; juce::Random rnd(5);
        for (int round = 0; round < 40; ++round) {
            Patch p; const bool full = round % 4 == 0;
            for (int o = 0; o < kNumOsc; ++o) { p.values[(size_t) P::osc(o, P::OscOn)] = full || rnd.nextBool(); p.values[(size_t) P::osc(o, P::OscFiltOn)] = full || rnd.nextBool(); p.values[(size_t) P::osc(o, P::OscRoute)] = (float) rnd.nextInt(3); p.values[(size_t) P::osc(o, P::OscFiltType)] = (float) rnd.nextInt(kNumFilterTypes); }
            for (const char* id : { "sub.on", "noise.on", "filter.on" }) set(p, id, full || rnd.nextBool());
            set(p, "sub.route", (float) rnd.nextInt(3)); set(p, "noise.route", (float) rnd.nextInt(3));
            for (int u = 0; u < P::kNumFx; ++u) p.values[(size_t) P::fx(u, P::FxOn)] = full || rnd.nextInt(3) == 0;
            for (int i = 0; i < kNumModSlots; ++i) { p.routes[(size_t) i] = { 1 + rnd.nextInt(kNumSources - 1), rnd.nextInt(kNumParams), rnd.nextInt(4) == 0 ? 1 + rnd.nextInt(kNumSources - 1) : (int) SrcNone, rnd.nextBool() }; if (! paramDef(p.routes[(size_t) i].dest).modulatable) p.routes[(size_t) i] = {}; p.values[(size_t) P::amt(i)] = rnd.nextFloat() - 0.5f; }
            const double rate = round % 3 == 0 ? 96000 : (round % 3 == 1 ? 44100 : 48000); s.rig.proc.setRateAndBufferSizeDetails(rate, 160); s.rig.proc.prepareToPlay(rate, 160);
            s.rig.load(p); s.river->structureChanged(); s.rig.down(36 + rnd.nextInt(40)); s.rig.run(0.13);
            s.point({ rnd.nextFloat() * 984, rnd.nextFloat() * 470 }, true); s.rig.run(0.07, [&] { s.rig.picture(); });
            if (full) s.rig.run(0.6);
            const auto i = s.rig.picture(); const auto places = s.map.places(); float x = 0;
            check(places.size() >= 1 && places.back().x < 984, "round " + String(round) + ": stations out of the picture");
            for (const auto& q : places) if (q.in >= TapFxIn && q.in != TapDirect) { check(q.x > x, "round " + String(round) + ": effects out of order"); x = q.x; }
            for (int y = 0; y < stage.getHeight(); ++y) if (i.getPixelAt(983, y).getBrightness() > 0.6f) { check(false, "round " + String(round) + ": something touches the right edge"); break; }
        }
        for (int m = 0; m < 128; ++m) s.rig.up(m);
        for (int u = 0; u < P::kNumFx; ++u) s.turn(P::fx(u, P::FxOn), 1);
        s.rig.run(0.2); int fx = 0; for (const auto& q : s.map.places()) fx += q.out >= TapFx && q.out < TapOut; check(fx == P::kNumFx, "with all effects on there are " + String(fx) + " stations");
    }
    return check.fails;
}
