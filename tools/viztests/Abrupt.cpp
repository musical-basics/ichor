// The system repaints and sends mouse events whenever it likes: before the first frame, and between a change to the sound and
// the next frame. No picture may assume it has been stepped first. (1.1.0 crashed its host this way.)
#include "VizTest.h"
#include "plugin/PluginEditor.h"

using namespace ichor;

namespace {
void paintNow(juce::Component& c) { c.createComponentSnapshot(c.getLocalBounds(), true, 1.f); }

void pokeNow(juce::Component& c) {
    const auto now = juce::Time::getCurrentTime();
    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    for (int y = 15; y < c.getHeight(); y += 90) for (int x = 15; x < c.getWidth(); x += 110) {
        const juce::Point<float> at((float) x, (float) y);
        const juce::MouseEvent e(mouse, at, {}, 0, 0, 0, 0, 0, &c, &c, now, at, now, 1, false);
        if (x == 15) c.mouseEnter(e); else c.mouseMove(e);
    }
}
juce::Component* pictureIn(juce::Component& c) {
    if (auto* v = dynamic_cast<ui::viz::Visual*>(&c); v != nullptr && v->isShowing() == false && v->isVisible()) return v;
    for (auto* k : c.getChildren()) if (k->isVisible()) if (auto* v = pictureIn(*k)) return v;
    return nullptr;
}
}

int testAbrupt() {
    Checks check { "Abrupt" };
    for (const auto& info : ui::viz::visuals()) {                 // alone, before anything else has happened
        VizRig r; const auto v = info.make(r.ctx, r.watch);
        v->setSize(984, 520); paintNow(*v); pokeNow(*v);
        r.open(*v); paintNow(*v); v->setSize(700, 400); paintNow(*v); v->close(); paintNow(*v);
    }
    { IchorProcessor p; IchorEditor ed(p); ed.setLayout(3); for (int i = 0; i < ed.layout()->pages().size(); ++i) { ed.layout()->showPage(i); paintNow(*ed.layout()); } }      // before prepareToPlay

    IchorProcessor p; p.setRateAndBufferSizeDetails(48000, 256); p.prepareToPlay(48000, 256);
    juce::AudioBuffer<float> b(2, 256); juce::MidiBuffer midi; juce::Random random(11);
    auto play = [&](int blocks) { while (--blocks >= 0) { p.processBlock(b, midi); midi.clear(); } };
    const auto& list = p.presets().all(); int painted = 0;
    IchorEditor ed(p); ed.setLayout(3);
    const auto pages = ed.layout()->pages();
    std::vector<int> see; for (const char* n : { "River", "Lifeline", "Organism" }) see.push_back(pages.indexOf(n));
    check(! see.empty() && ! juce::Array<int>(see.data(), (int) see.size()).contains(-1), "the three pictures are pages of Stage");
    for (int i = 0; i < (int) list.size(); ++i) {
        ed.layout()->showPage(0);                                 // Play
        p.presets().load(i); midi.addEvent(juce::MidiMessage::noteOn(1, 48, 0.8f), 0); play(6);
        for (const int page : see) {
            ed.layout()->showPage(page); paintNow(*ed.layout()); ++painted;                             // clicked See: painted before any frame
            if (auto* v = pictureIn(*ed.layout())) pokeNow(*v); else check(false, "no picture on its page");
            play(4); ed.tick(); play(4); ed.tick(); paintNow(*ed.layout());
            // the sound changes under it, and the repaint comes first
            p.presets().load(random.nextInt((int) list.size())); if (auto* v = pictureIn(*ed.layout())) pokeNow(*v); paintNow(*ed.layout()); ++painted;
            for (int s = 0; s < kNumModSlots; s += 1 + random.nextInt(3)) p.clearRoute(s);
            p.moveFx(random.nextInt(P::kNumFx), random.nextInt(P::kNumFx)); if (auto* v = pictureIn(*ed.layout())) pokeNow(*v); paintNow(*ed.layout()); ++painted;
            play(2); ed.tick();
        }
        midi.addEvent(juce::MidiMessage::allNotesOff(1), 0); play(1);
        if (i % 10 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(2);
    }
    std::printf("          %d repaints at bad moments\n", painted);
    return check.fails;
}

// The same in a real window, painted by the system in its own time. Run by name only: it needs a screen, where it puts one window
// at a time, too faint to see, that takes neither the mouse nor the focus. It opens 12 in all, each for five visits to See.
int testWindow() {
    Checks check { "Window" };
    IchorProcessor p; p.setRateAndBufferSizeDetails(48000, 256); p.prepareToPlay(48000, 256);
    juce::AudioBuffer<float> b(2, 256); juce::MidiBuffer midi; juce::Random random(5);
    auto* mm = juce::MessageManager::getInstance();
    struct Count : juce::Component { int n = 0; void paint(juce::Graphics&) override { ++n; } };
    int opened = 0, painted = 0;
    allowWindows(kMostWindows);
    for (int i = 0; i < 12; ++i) {
        const juce::ScopedAutoReleasePool pool;                   // or every closed window stays around until the end
        IchorEditor ed(p); ed.setLayout(3); Count count; count.setInterceptsMouseClicks(false, false); count.setBounds(ed.getLocalBounds()); ed.addAndMakeVisible(count);
        ed.setAlpha(0.02f); ed.setTopLeftPosition(40, 60);
        ed.addToDesktop(juce::ComponentPeer::windowIgnoresMouseClicks | juce::ComponentPeer::windowIgnoresKeyPresses | juce::ComponentPeer::windowIsTemporary); ed.setVisible(true);
        for (int visit = 0; visit < 5; ++visit) {
            ed.layout()->showPage(0);
            mm->runDispatchLoopUntil(10 + random.nextInt(35));    // anywhere between two frames
            p.presets().load(random.nextInt((int) p.presets().all().size())); midi.addEvent(juce::MidiMessage::noteOn(1, 48, 0.8f), 0);
            for (int k = 0; k < 4; ++k) { p.processBlock(b, midi); midi.clear(); }
            const char* names[] { "River", "Lifeline", "Organism" };
            const int before = count.n; ed.layout()->showPage(ed.layout()->pages().indexOf(names[(i + visit) % 3])); ed.repaint();
            mm->runDispatchLoopUntil(25 + random.nextInt(30));
            ++opened; painted += count.n > before;
        }
        ed.removeFromDesktop();
    }
    std::printf("          See opened %d times in %d real windows, painted by the system %d times\n", opened, windowsOpened(), painted);
    check(painted > opened / 2, "the system hardly painted, so this proves nothing");
    return check.fails;
}
