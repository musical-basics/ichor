#include "VizTest.h"

using namespace ichor;
using namespace ui::viz;
using juce::String;

int vizTests(const String& only) {
    int fails = 0;
    for (const auto& [name, run] : { std::pair("Watch", testWatch), std::pair("River", testRiver), std::pair("Lifeline", testLifeline), std::pair("Organism", testOrganism), std::pair("Abrupt", testAbrupt) }) {
        if (only.isNotEmpty() && ! only.equalsIgnoreCase(name)) continue;
        const int f = run(); fails += f; std::printf("%-9s %d failures\n", name, f);
    }
    if (only.equalsIgnoreCase("Window")) { const int f = testWindow(); fails += f; std::printf("Window    %d failures\n", f); }
    if (only.startsWithIgnoreCase("Layouts")) { const int f = testLayouts(only.substring(7)); fails += f; std::printf("%s  %d failures\n", only.toRawUTF8(), f); }
    if (only.equalsIgnoreCase("Graphs")) { const int f = testGraphs(); fails += f; std::printf("Graphs    %d failures\n", f); }
    if (only.equalsIgnoreCase("Restores")) { const int f = testRestores(); fails += f; std::printf("Restores  %d failures\n", f); }
    if (only.startsWithIgnoreCase("LayoutWindow")) { const int f = testLayoutWindow(only.length() > 12 ? only.getTrailingIntValue() : -1); fails += f; std::printf("%s  %d failures\n", only.toRawUTF8(), f); }
    return fails != 0;
}

int testWatch() {
    Checks check { "Watch" };
    // Spectra: a tone reads its level, in the right band, at every pitch and window length.
    for (const int note : { 28, 40, 52, 64, 76, 88, 100 }) {
        VizRig r; Patch p; set(p, "osc1.on", 0); set(p, "sub.on", 1); set(p, "sub.shape", 0); set(p, "sub.level", 1); set(p, "sub.octave", 0); set(p, "global.limiter", 0); r.load(p);
        r.down(note); r.run(0.7);
        const auto& b = r.watch.bands(TapSub);
        const int top = (int) (std::max_element(b.begin(), b.end()) - b.begin());
        const float hz = noteToHz((float) note), rms = r.watch.level(TapSub);
        check(std::abs((float) top - hzBand(hz)) <= 1.01f, "note " + String(note) + " peaks at " + String(bandHz((float) top), 1) + " Hz, not " + String(hz, 1));
        check(std::abs(b[(size_t) top] - (rms + 3.01f)) < 1.5f, "note " + String(note) + " reads " + String(b[(size_t) top], 1) + " dB, its level is " + String(rms + 3.01f, 1));
        float perBin = 0; const auto& fine = r.watch.partials(TapSub, perBin);
        check(std::abs((float) (std::max_element(fine.begin(), fine.end()) - fine.begin()) * perBin - hz) < perBin, "partials peak in the wrong bin");
    }
    // Sentences say what the engine does.
    const int cut = P::filt(P::FltCutoff), pos = P::osc(0, P::OscPos), level = P::osc(0, P::OscLevel), mix = P::fx(P::FxReverb, P::FxMix);
    auto route = [](Patch& p, int slot, int source, int dest, float amount, bool bipolar = false, int aux = SrcNone) { p.routes[(size_t) slot] = { source, dest, aux, bipolar }; p.values[(size_t) P::amt(slot)] = amount; };
    {
        VizRig r; Patch p; set(p, "filter.on", 1); set(p, "filter.cutoff", 400); set(p, "osc1.pos", 0.3f);
        set(p, "lfo2.sync", 1); set(p, "lfo2.div", 12); route(p, 0, SrcLfo2, pos, 0.3f);                                    // 1/8
        set(p, "env2.attack", 0.8f); set(p, "env2.sustain", 1); route(p, 1, SrcEnv2, cut, 0.25f); route(p, 2, SrcVelocity, level, -0.2f); route(p, 3, SrcLfo3, mix, 0.5f, false, SrcModWheel);
        r.load(p); r.down(48); r.run(0.6);
        const auto a = r.influence.causes(pos), b = r.influence.causes(cut), c = r.influence.causes(level), d = r.influence.causes(mix, true);
        check(a.size() == 1 && a[0].text == "LFO 2 moves Osc A position by 30 %, every 1/8 note.", "LFO: " + (a.empty() ? String("nothing") : a[0].text));
        check(b.size() == 1 && b[0].text.startsWith("Env 2 is opening the main filter: 40"), "envelope: " + (b.empty() ? String("nothing") : b[0].text));
        check(c.size() == 1 && c[0].text.startsWith("How hard the key was hit lowers Osc A level from "), "velocity: " + (c.empty() ? String("nothing") : c[0].text));
        check(d.size() == 1 && d[0].text == "LFO 3 would move the reverb mix, but the mod wheel is at 0.", "scale by: " + (d.empty() ? String("nothing") : d[0].text));
        check(r.influence.causes(mix).empty(), "a source that adds nothing is listed");
        check(r.influence.sentence(P::filt(P::FltRes)).endsWith("by hand; nothing moves it."), "unmoved: " + r.influence.sentence(P::filt(P::FltRes)));
        r.wheel(1); r.run(1);
        check(r.influence.sentence(mix).contains("scaled by the mod wheel (100 %)"), "scale by: " + r.influence.sentence(mix));
        check(r.influence.sentence(cut).startsWith("Env 2 holds the main filter at "), "sustain: " + r.influence.sentence(cut));
        const auto reach = r.influence.sourcesOf(mix); check(reach.size() == 2, "sources of the reverb mix: " + String((int) reach.size()));
    }
    // Cutoffs are quoted as they are heard, with key tracking. A new sample rate is taken over while watching.
    {
        VizRig r; Patch p; set(p, "filter.on", 1); set(p, "filter.cutoff", 800); set(p, "filter.key", 1); r.load(p); r.down(48); r.run(0.3);
        check(r.influence.sentence(cut) == "The main filter is set to 800 Hz by hand; this key moves it to 400 Hz.", "key tracking: " + r.influence.sentence(cut));
        r.up(48); p.routes[0] = { SrcVelocity, cut, SrcNone, false }; p.values[(size_t) P::amt(0)] = 0.1f; r.load(p); r.down(72); r.run(0.3);
        check(r.influence.sentence(cut).contains("from 1.60 kHz to "), "key tracking, moved: " + r.influence.sentence(cut));
        r.proc.prepareToPlay(96000, 160); r.run(0.1);
        check(std::abs(r.watch.sampleRate() - 96000) < 0.5, "still at the old sample rate: " + String(r.watch.sampleRate()));
    }
    // Ranking: the stronger mover comes first; the loudness names the envelope's stage.
    {
        VizRig r; Patch p; set(p, "filter.on", 1); set(p, "filter.cutoff", 1000); set(p, "env1.attack", 0.5f); set(p, "env1.decay", 0.3f); set(p, "env1.sustain", 0.5f); set(p, "env1.release", 1);
        route(p, 0, SrcLfo1, cut, 0.05f, true); route(p, 1, SrcLfo2, cut, 0.3f, true); route(p, 2, SrcMacro1, P::amt(1), 0.2f); p.values[(size_t) P::macro(0)] = 0.5f; p.macroNames[0] = "WOBBLE";
        r.load(p); r.down(48); r.run(0.3); check(r.influence.sentence(kLoudness).startsWith("Env 1 is fading the note in: attack 500 ms"), "attack: " + r.influence.sentence(kLoudness));
        r.run(0.4); check(r.influence.sentence(kLoudness).startsWith("Env 1 is letting the note fall to 50 %"), "decay: " + r.influence.sentence(kLoudness));
        r.run(0.8); check(r.influence.sentence(kLoudness).startsWith("Env 1 holds the note at 50 %"), "sustain: " + r.influence.sentence(kLoudness));
        const auto c = r.influence.causes(cut); check(c.size() == 2 && c[0].source == SrcLfo2, "the strongest cause is not first"); if (! c.empty()) check(c[0].text.contains("depth set by WOBBLE (M1)"), "depth: " + c[0].text);
        r.up(48); r.run(0.2); check(r.influence.sentence(kLoudness).startsWith("The key is up"), "release: " + r.influence.sentence(kLoudness));
        r.run(2); check(r.influence.sentence(kLoudness) == "Nothing is playing.", "silence: " + r.influence.sentence(kLoudness));
        for (int i = 0; i < kNumParams; ++i) check(Influence::name(i).isNotEmpty() && ! Influence::name(i).contains("  "), "name of " + String(paramDef(i).id));
    }
    // Cost of listening to everything at once.
    {
        VizRig r; Patch p; for (const char* id : { "osc2.on", "osc3.on", "sub.on", "noise.on", "filter.on" }) set(p, id, 1);
        for (int u = 0; u < P::kNumFx; ++u) p.values[(size_t) P::fx(u, P::FxOn)] = 1;
        r.load(p); r.down(48); r.run(0.5);
        double t = 0; int n = 0;
        r.run(1, [&] { const double from = juce::Time::getMillisecondCounterHiRes(); for (int tap = 0; tap < kNumTaps; ++tap) r.watch.bands(tap); t += juce::Time::getMillisecondCounterHiRes() - from; ++n; });
        std::printf("spectra of all %d taps: %.2f ms a frame\n", (int) kNumTaps, t / n);
    }
    return check.fails;
}
