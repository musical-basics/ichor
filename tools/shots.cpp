// ichor_shots: renders the real editor to PNG without a host.
//   ichor_shots OUTDIR [--layout 0..4|all] [--page n|all] [--preset file.ichor] [--scale 1.5] [--seconds 1.2] [--notes 48,60,63,67]
//   ichor_shots --selftest           plugin-level checks: presets, session state, odd buffers, layout switching
#include "plugin/PluginEditor.h"
#include <IchorPresets.h>

static int selfTest() {
    int fails = 0;
    auto check = [&](bool ok, const juce::String& what) { if (! ok) { ++fails; std::printf("FAIL %s\n", what.toRawUTF8()); } };
    auto pump = [](int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); };

    IchorProcessor a, b;
    for (auto* p : { &a, &b }) { p->setRateAndBufferSizeDetails(48000, 128); p->prepareToPlay(48000, 128); }
    const auto& list = a.presets().all();
    int factory = 0;
    for (int i = 0; i < (int) list.size(); ++i) {
        if (! list[(size_t) i].factory) continue;
        ++factory;
        ichor::Patch p; std::string err;
        check(p.fromText(list[(size_t) i].text, &err), list[(size_t) i].name + ": " + juce::String(err));
        a.presets().load(i);
        check(! a.presets().isEdited(), list[(size_t) i].name + " shows as edited right after loading");
        juce::MemoryBlock state; a.getStateInformation(state);
        b.setStateInformation(state.getData(), (int) state.getSize());
        check(a.capture().toText() == b.capture().toText(), list[(size_t) i].name + ": session state does not round-trip");
        check(b.presets().currentName() == list[(size_t) i].name, list[(size_t) i].name + ": name lost in session state");
    }
    std::printf("%d factory presets\n", factory);

    const auto before = b.capture().toText();
    const char junk[] = "VC2!\x10\x00garbage"; b.setStateInformation(junk, (int) sizeof junk); b.setStateInformation(nullptr, 0);
    check(b.capture().toText() == before, "foreign state data must be ignored");

    for (const int channels : { 1, 2 }) for (const int size : { 1, 17, 128, 1000, 4096 }) {       // larger than prepared on purpose
        juce::AudioBuffer<float> buf(channels, size); juce::MidiBuffer m;
        m.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 0); m.addEvent(juce::MidiMessage::noteOff(1, 60), size - 1);
        a.processBlock(buf, m); a.processBlock(buf, m);
        check(std::isfinite(buf.getMagnitude(0, size)), "non-finite output");
    }
    a.param(ichor::P::osc(0, ichor::P::OscTable)).setValueNotifyingHost(1.f);       // automate to a table that isn't built yet
    juce::AudioBuffer<float> buf(2, 128); juce::MidiBuffer none; a.processBlock(buf, none); pump(200); a.processBlock(buf, none);
    check(ichor::WavetableBank::instance().get(ichor::WavetableBank::count() - 1) != nullptr, "automated wavetable was never built");

    {
        IchorEditor ed(a);
        for (int i = 0; i < 25; ++i) { ed.setLayout(i % ui::kNumLayouts); for (int p = 0; p < ed.layout()->pages().size(); ++p) ed.layout()->showPage(p); a.processBlock(buf, none); ed.tick(); pump(5); }
        for (int k = 0; k < 20 && factory > 0; ++k) { a.presets().step(1); ed.tick(); pump(5); }
    }
    std::printf("plugin self-test: %d failures\n", fails);
    return fails != 0;
}

int main(int argc, char** argv) {
    const juce::ScopedJuceInitialiser_GUI gui;
    juce::StringArray a(argv + 1, argc - 1);
    if (a.isEmpty()) { std::puts("usage: ichor_shots OUTDIR [--layout n|all] [--page n|all] [--preset f] [--scale s] [--seconds s] [--notes a,b]"); return 2; }
    auto opt = [&](const char* k, const juce::String& d) { const int i = a.indexOf(k); return i >= 0 && i + 1 < a.size() ? a[i + 1] : d; };
    if (a[0] == "--selftest") return selfTest();
    const auto out = juce::File::getCurrentWorkingDirectory().getChildFile(a[0]); out.createDirectory();

    IchorProcessor proc;
    proc.setRateAndBufferSizeDetails(48000, 256);
    proc.prepareToPlay(48000, 256);
    if (const auto preset = opt("--preset", {}); preset.isNotEmpty()) {
        ichor::Patch p; std::string err;
        if (! p.fromText(juce::File::getCurrentWorkingDirectory().getChildFile(preset).loadFileAsString().toStdString(), &err)) std::fprintf(stderr, "%s", err.c_str());
        proc.apply(p);
        proc.presets().stateRestored(juce::String::fromUTF8(p.name.c_str()));
    }
    IchorEditor ed(proc);
    juce::AudioBuffer<float> buf(2, 256); juce::MidiBuffer midi;
    for (auto& n : juce::StringArray::fromTokens(opt("--notes", "48,60,63,67"), ",", "")) midi.addEvent(juce::MidiMessage::noteOn(1, n.getIntValue(), 0.8f), 0);
    auto play = [&](double seconds) { for (int i = 0; i < (int) (seconds * 48000 / 256); ++i) { proc.processBlock(buf, midi); midi.clear(); if (i % 6 == 0) ed.tick(); } };
    play(opt("--seconds", "1.2").getDoubleValue());

    const auto wantLayout = opt("--layout", "all"), wantPage = opt("--page", "all");
    const float scale = opt("--scale", "1.5").getFloatValue();
    for (int l = 0; l < ui::kNumLayouts; ++l) {
        if (wantLayout != "all" && wantLayout.getIntValue() != l) continue;
        ed.setLayout(l);
        const auto pages = ed.layout()->pages();
        for (int p = 0; p < pages.size(); ++p) {
            if (wantPage != "all" && wantPage.getIntValue() != p) continue;
            ed.layout()->showPage(p);
            play(0.1);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
            ed.tick();
            const auto img = ed.layout()->createComponentSnapshot(ed.layout()->getLocalBounds(), true, scale);
            const auto f = out.getChildFile(juce::String(l + 1) + "-" + juce::String(ui::layouts()[(size_t) l].name).toLowerCase() + "-" + pages[p].toLowerCase().replaceCharacter(' ', '-') + ".png");
            f.deleteFile(); juce::FileOutputStream s(f); juce::PNGImageFormat().writeImageToStream(img, s);
            std::puts(f.getFullPathName().toRawUTF8());
        }
    }
    return 0;
}
