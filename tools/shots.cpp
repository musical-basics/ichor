// ichor_shots: renders the real editor to PNG without a host.
//   ichor_shots OUTDIR [--layout 0..4|all] [--page n|all] [--preset file.ichor] [--scale 1.5] [--seconds 1.2] [--notes 48,60,63,67]
#include "plugin/PluginEditor.h"

int main(int argc, char** argv) {
    const juce::ScopedJuceInitialiser_GUI gui;
    juce::StringArray a(argv + 1, argc - 1);
    if (a.isEmpty()) { std::puts("usage: ichor_shots OUTDIR [--layout n|all] [--page n|all] [--preset f] [--scale s] [--seconds s] [--notes a,b]"); return 2; }
    auto opt = [&](const char* k, const juce::String& d) { const int i = a.indexOf(k); return i >= 0 && i + 1 < a.size() ? a[i + 1] : d; };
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
