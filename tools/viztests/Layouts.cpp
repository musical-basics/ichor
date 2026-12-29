// The whole interface at the moments a tidy test never tries: every page of every layout is painted and gets every mouse event before
// the first frame, before prepareToPlay, between a change to the sound and the message about it, at both ends of the zoom, and while
// the sound, the layout or the editor itself goes away in the middle of a drag or with a menu open.
//   ichor_shots --viztest Layouts       all layouts, offscreen;  Layouts3: only layout 3;  Layouts3:1/4: every fourth page of it from page 1
//   ichor_shots --viztest LayoutWindow  the same kind of thing in a real window too faint to see, three for each layout;  LayoutWindow3: only layout 3
// Menus open inside the editor instead of on the screen: a real one is a window, and thousands of them block the whole Mac. If any
// other window is about to open, the program ends (allowWindows). Nothing here opens the Finder, a file dialog or the clipboard.
#include "VizTest.h"
#include "plugin/PluginEditor.h"
#include "ui/kit/ControlsDetail.h"
#include "ui/kit/Displays.h"
#include <map>
#include <thread>

using namespace ichor;
using juce::Component;
using juce::ModifierKeys;
using juce::String;
using Alive = Component::SafePointer<Component>;
using Pt = juce::Point<float>;

namespace {

void pump(int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }
void paintNow(Component& c, float scale = 1.f) { if (! c.getLocalBounds().isEmpty()) c.createComponentSnapshot(c.getLocalBounds(), true, scale); }

// Popup menus become children of the layout, or of nothing visible, so that none appears on the screen.
struct Indoors final : juce::LookAndFeel_V4 {
    Alive host; Component nowhere;
    Component* getParentComponentForMenuOptions(const juce::PopupMenu::Options&) override { return host != nullptr ? host.getComponent() : &nowhere; }
};

// Every beginChangeGesture must get its end, or the host records automation for ever.
struct Gestures final : juce::AudioProcessorListener {
    explicit Gestures(IchorProcessor& p) : proc(p) { proc.addListener(this); }
    ~Gestures() override { proc.removeListener(this); }
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int i) override { ++open[i]; }
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int i) override { --open[i]; }
    int hanging() const { int n = 0; for (const auto& [i, k] : open) n += k != 0; return n; }
    IchorProcessor& proc; std::map<int, int> open;
};

class Hand {
public:
    Hand(juce::Random& r) : random(r) {}
    int events = 0, menus = 0, poked = 0, gone = 0;                  // gone: had disappeared when its turn came, like the rows of a list that changed
    std::function<void()> ready;             // before every event: a menu may have put another layout in place
    void begin() { ++events; ready(); }

    // What the mouse can reach, with up to three places on each.
    std::vector<std::pair<Alive, std::vector<Pt>>> targets(Component& root, int step = 13) const {
        std::vector<std::pair<Alive, std::vector<Pt>>> out; std::map<Component*, size_t> index;
        for (int y = 3; y < root.getHeight(); y += step) for (int x = 3; x < root.getWidth(); x += step)
            if (auto* c = root.getComponentAt(x, y)) {
                const auto [it, fresh] = index.try_emplace(c, out.size());
                if (fresh) out.push_back({ c, {} });
                out[it->second].second.push_back(c->getLocalPoint(&root, Pt((float) x, (float) y)));
            }
        for (auto& [c, at] : out) if (at.size() > 3) at = { at.front(), at[at.size() / 2], at.back() };
        return out;
    }

    juce::MouseEvent event(Component& c, Pt at, Pt down, ModifierKeys mods, int clicks, bool dragged) const {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), at, mods, 0, 0, 0, 0, 0, &c, &c, now, down, now, clicks, dragged };
    }
    void enter(const Alive& c, Pt p) { if (c) { begin(); c->mouseEnter(event(*c, p, p, {}, 0, false)); } }
    void move(const Alive& c, Pt p, ModifierKeys m = {}) { if (c) { begin(); c->mouseMove(event(*c, p, p, m, 0, false)); } }
    void exit(const Alive& c, Pt p) { if (c) { begin(); c->mouseExit(event(*c, p, p, {}, 0, false)); } }
    void down(const Alive& c, Pt p, ModifierKeys m = ModifierKeys::leftButtonModifier, int clicks = 1) { if (c) { begin(); c->mouseDown(event(*c, p, p, m, clicks, false)); } }
    void drag(const Alive& c, Pt p, Pt from, ModifierKeys m = ModifierKeys::leftButtonModifier) { if (c) { begin(); c->mouseDrag(event(*c, p, from, m, 1, true)); } }
    // JUCE sends the double-click after the second mouseUp.
    void up(const Alive& c, Pt p, Pt from, ModifierKeys m = ModifierKeys::leftButtonModifier, int clicks = 1) {
        if (c) { begin(); c->mouseUp(event(*c, p, from, m, clicks, p != from)); }
        if (c && clicks > 1) { begin(); c->mouseDoubleClick(event(*c, p, from, m, clicks, false)); }
    }
    void wheel(const Alive& c, Pt p) {
        for (const float d : { 0.4f, -1.5f, 0.02f }) if (c) { begin(); juce::MouseWheelDetails w; w.deltaX = 0; w.deltaY = d; w.isReversed = false; w.isSmooth = d < 0.1f; w.isInertial = false; c->mouseWheelMove(event(*c, p, p, {}, 0, false), w); }
    }
    Pt away(Pt p) { return p + Pt((float) random.nextInt({ -400, 400 }), (float) random.nextInt({ -300, 300 })); }

    static bool offLimits(Component& c) {        // would move a file to the Trash
        if (auto* t = dynamic_cast<juce::TooltipClient*>(&c)) return t->getTooltip().contains("Trash");
        return false;
    }
    // The clipboard and the Finder are the user's.
    static bool noRightClick(Component& c) { return dynamic_cast<ui::LfoView*>(&c) != nullptr || dynamic_cast<ui::PresetBar*>(&c) != nullptr; }

    // Chooses something from a menu that has just opened, or closes it.
    void menu(bool choose) {
        for (int guard = 0; guard < 4; ++guard) {
            auto* m = juce::ModalComponentManager::getInstance()->getModalComponent(0);
            if (m == nullptr) return;
            ++menus;
            const Alive safe(m); paintNow(*m);
            if (choose) {
                for (int k = 1 + random.nextInt(9); --k >= 0 && safe;) safe->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
                if (safe) safe->keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
                if (safe) safe->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
            }
            juce::PopupMenu::dismissAllActiveMenus(); pump(1);
        }
    }

    void everything(const Alive& c, const std::vector<Pt>& at) {
        const int had = menus;
        for (const Pt p : at) {
            if (! c || offLimits(*c) || menus - had > 6) return;          // enough of the same menu
            enter(c, p); move(c, p); move(c, p, ModifierKeys::altModifier);
            down(c, p); drag(c, p + Pt(2, 3), p); drag(c, away(p), p); drag(c, away(p), p, ModifierKeys(ModifierKeys::leftButtonModifier | ModifierKeys::shiftModifier));
            if (c && random.nextInt(3) == 0) paintNow(*c);
            up(c, away(p), p); menu(random.nextBool());
            for (int i = 1; i <= 2; ++i) { down(c, p, ModifierKeys::leftButtonModifier, i); up(c, p, p, ModifierKeys::leftButtonModifier, i); }
            menu(random.nextBool());
            const ModifierKeys alt(ModifierKeys::leftButtonModifier | ModifierKeys::altModifier);
            down(c, p, alt); drag(c, p + Pt(8, -9), p, alt); drag(c, away(p), p, alt); up(c, away(p), p, alt); menu(false);
            if (c && ! noRightClick(*c)) { down(c, p, ModifierKeys::rightButtonModifier); up(c, p, p, ModifierKeys::rightButtonModifier); menu(random.nextBool()); }
            wheel(c, p);
            if (auto* d = dynamic_cast<juce::DragAndDropTarget*>(c.getComponent())) {
                const juce::DragAndDropTarget::SourceDetails s(String(ui::ModChip::kDragPrefix) + String(1 + random.nextInt(kNumSources - 1)), c, p.toInt());
                if (d->isInterestedInDragSource(s)) { d->itemDragEnter(s); d->itemDragMove(s); paintNow(*c); if (random.nextBool()) d->itemDropped(s); else d->itemDragExit(s); }
            }
            if (c && c->getWantsKeyboardFocus())
                for (const int k : { juce::KeyPress::downKey, juce::KeyPress::upKey, juce::KeyPress::pageDownKey, juce::KeyPress::pageUpKey }) if (c) c->keyPressed(juce::KeyPress(k));
            if (c) paintNow(*c);
            exit(c, p);
        }
    }
    // The layout menu comes last: choosing from it takes everything else away.
    void pokeAll(Component& root) {
        auto all = targets(root);
        std::stable_partition(all.begin(), all.end(), [](const auto& t) { return dynamic_cast<ui::LayoutSwitcher*>(t.first.getComponent()) == nullptr; });
        for (const auto& [c, at] : all) { ++poked; if (c == nullptr) ++gone; everything(c, at); }
    }
    // Fewer places and no clicks, for the moments that are repeated often.
    void hoverAll(Component& root) { for (const auto& [c, at] : targets(root, 29)) { enter(c, at.front()); move(c, at.back()); wheel(c, at.front()); exit(c, at.front()); } }
private:
    juce::Random& random;
};

struct Bench {
    explicit Bench(int seed) : random(seed), hand(random) { juce::LookAndFeel::setDefaultLookAndFeel(&indoors); hand.ready = [this] { keepIndoors(); }; }
    ~Bench() { close(); juce::LookAndFeel::setDefaultLookAndFeel(nullptr); }
    void open(int layout) { close(); ed = std::make_unique<IchorEditor>(p); show(layout); }
    void show(int layout) { ed->setLayout(layout); keepIndoors(); }
    void keepIndoors() { if (ed != nullptr && indoors.host != ed->layout()) { ed->layout()->setLookAndFeel(&indoors); indoors.host = ed->layout(); } }
    void close() { juce::PopupMenu::dismissAllActiveMenus(); ed.reset(); }
    void play(int blocks) { juce::AudioBuffer<float> b(2, 256); while (--blocks >= 0) { p.processBlock(b, midi); midi.clear(); } }
    void note() { midi.addEvent(juce::MidiMessage::allNotesOff(1), 0); midi.addEvent(juce::MidiMessage::noteOn(1, 36 + random.nextInt(40), 0.8f), 1); }
    void anySound() { p.presets().load(random.nextInt((int) p.presets().all().size())); }
    void anyStructure() {
        for (int s = 0; s < kNumModSlots; s += 1 + random.nextInt(3)) p.clearRoute(s);
        p.moveFx(random.nextInt(P::kNumFx), random.nextInt(P::kNumFx));
        p.setLfoShape(random.nextInt(kNumLfo), LfoShape::named(LfoShape::names()[(size_t) random.nextInt((int) LfoShape::names().size())]));
    }
    IchorProcessor p; juce::Random random; Hand hand; Indoors indoors; juce::MidiBuffer midi; std::unique_ptr<IchorEditor> ed;
};

// Settings and user presets must be the ones of a temporary home folder: this test saves both.
bool atHome(Checks& check) {
    const bool ok = PresetManager::userFolder().isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ichor_tests"));
    check(ok, "refusing to run on the user's own settings, home is " + PresetManager::userFolder().getFullPathName());
    return ok;
}

void oneLayout(int layout, int firstPage, int pageStep, Checks& check) {
    const String name(ui::layouts()[(size_t) layout].name);
    const auto began = juce::Time::getMillisecondCounter();
    const auto step = [&](const char* s) { std::printf("  %s %3d s: %s\n", name.toRawUTF8(), (int) (juce::Time::getMillisecondCounter() - began) / 1000, s); std::fflush(stdout); };
    {
        step("before prepareToPlay and the first frame");
        Bench b(100 + layout); b.open(layout); const Gestures g(b.p);
        const int pages = b.ed->layout()->pages().size();
        for (int i = firstPage; i < pages; i += pageStep) { if (b.ed->layoutIndex() != layout) b.open(layout); b.ed->layout()->showPage(i); paintNow(*b.ed->layout()); b.hand.pokeAll(*b.ed->layout()); paintNow(*b.ed->layout()); }
        b.close(); pump(5);
        check(g.hanging() == 0, name + ": " + String(g.hanging()) + " gestures never ended (before the first frame)");
        for (int i = 0; i < 128; ++i) check(! b.p.keyboard().isNoteOnForChannels(0xffff, i), name + ": a key stayed down");
    }
    Bench b(layout); b.p.setRateAndBufferSizeDetails(48000, 256); b.p.prepareToPlay(48000, 256);
    const Gestures g(b.p);
    b.open(layout);
    const int pages = b.ed->layout()->pages().size();
    const auto size = [&](float zoom) { const auto& l = ui::layouts()[(size_t) layout]; b.ed->setSize(juce::roundToInt((float) l.width * zoom), juce::roundToInt((float) l.height * zoom)); };

    step("between a change to the sound and its message");
    for (int i = firstPage; i < pages; i += pageStep) {
        b.note(); b.play(4); pump(2); b.ed->tick();
        b.ed->layout()->showPage(i); b.hand.pokeAll(*b.ed->layout()); b.anySound(); b.hand.pokeAll(*b.ed->layout()); paintNow(*b.ed->layout());
        b.anyStructure(); b.hand.hoverAll(*b.ed->layout()); paintNow(*b.ed->layout());
        for (int s = 0; s < 4; ++s) { b.ed->selected().setSource(SrcEnv1 + b.random.nextInt(12)); b.ed->selected().setFxUnit(b.random.nextInt(P::kNumFx)); b.hand.hoverAll(*b.ed->layout()); paintNow(*b.ed->layout()); }
        b.play(3); pump(2); b.ed->tick(); b.hand.hoverAll(*b.ed->layout());
        if (b.ed->layoutIndex() != layout) b.show(layout);
    }

    step("smallest and largest");
    for (const float zoom : { 0.6f, 2.f }) for (int i = firstPage; i < pages; i += pageStep) {
        size(zoom); b.ed->layout()->showPage(i); b.ed->createComponentSnapshot(b.ed->getLocalBounds(), true, zoom < 1 ? 1.f : 0.5f); b.hand.hoverAll(*b.ed->layout());
        b.play(2); b.ed->tick(); b.ed->createComponentSnapshot(b.ed->getLocalBounds(), true, 1.f);
    }
    size(1.f);

    step("the sound, the layout or the editor goes away during a drag");
    for (int i = firstPage; i < pages; i += pageStep) {
        if (b.ed == nullptr || b.ed->layoutIndex() != layout) b.open(layout);
        b.ed->layout()->showPage(i); const int count = (int) b.hand.targets(*b.ed->layout(), 17).size();
        for (int k = b.random.nextInt(3); k < count; k += 1 + b.random.nextInt(4)) for (const int what : { 0, 1 + b.random.nextInt(3) }) {
            if (b.ed == nullptr || b.ed->layoutIndex() != layout) b.open(layout);
            b.ed->layout()->showPage(i);
            const auto all = b.hand.targets(*b.ed->layout(), 17); if (k >= (int) all.size()) break;
            const auto& [c, at] = all[(size_t) k]; const Pt p = at[at.size() / 2];
            if (Hand::offLimits(*c)) break;
            const ModifierKeys mods(ModifierKeys::leftButtonModifier | (b.random.nextInt(4) == 0 ? ModifierKeys::altModifier : 0));
            b.hand.enter(c, p); b.hand.down(c, p, mods); b.hand.drag(c, p + Pt(6, -7), p, mods);
            if (what == 0) { b.anySound(); b.hand.drag(c, b.hand.away(p), p, mods); if (c) paintNow(*c); pump(1); b.ed->tick(); b.hand.drag(c, b.hand.away(p), p, mods); b.anyStructure(); }
            else if (what == 1) b.show((layout + 1 + b.random.nextInt(ui::kNumLayouts - 1)) % ui::kNumLayouts);
            else if (what == 2) b.close();
            else { b.ed->layout()->showPage((i + 1) % pages); pump(1); b.ed->tick(); }
            b.hand.drag(c, b.hand.away(p), p, mods); b.hand.up(c, p, p, mods); b.hand.exit(c, p);
            pump(1); b.hand.menu(false);
            if (b.ed != nullptr) for (int f = 0; f < 10; ++f) b.ed->tick();               // a wheel or key that is still settling
            check(g.hanging() == 0, name + "/" + String(i) + ": a drag left a gesture open"); if (g.hanging() != 0) return;
        }
    }

    step("a list of presets that gets shorter");
    if (b.ed == nullptr || b.ed->layoutIndex() != layout) b.open(layout);
    for (int k = 0; k < 6; ++k) check(b.p.presets().saveUser("Test " + String(k), "User").wasOk(), "could not save into the temporary home");
    for (int i = firstPage, n = 0; i < pages; i += pageStep, ++n) {
        b.ed->layout()->showPage(i); pump(2); b.ed->tick(); b.p.presets().load((int) b.p.presets().all().size() - 1); pump(2); paintNow(*b.ed->layout());
        if (n < 6) PresetManager::userFolder().getChildFile("Test " + String(5 - n) + ".ichor").deleteFile();
        b.p.presets().rescan(); paintNow(*b.ed->layout()); b.hand.hoverAll(*b.ed->layout()); b.hand.pokeAll(*b.ed->layout());
        if (b.ed->layoutIndex() != layout) b.show(layout);
        pump(2); paintNow(*b.ed->layout());
    }
    PresetManager::userFolder().deleteRecursively();

    step("closed with a menu open");
    for (int i = firstPage; i < pages; i += pageStep) {
        b.open(layout); b.ed->layout()->showPage(i); int opened = 0;
        const int count = (int) b.hand.targets(*b.ed->layout(), 17).size();
        for (int k = 0; k < count && opened < 4; ++k) {
            const auto all = b.hand.targets(*b.ed->layout(), 17); if (k >= (int) all.size()) break;
            const auto& [c, at] = all[(size_t) k]; if (Hand::noRightClick(*c) || Hand::offLimits(*c)) continue;
            b.hand.down(c, at.front(), ModifierKeys::rightButtonModifier); b.hand.up(c, at.front(), at.front(), ModifierKeys::rightButtonModifier);
            auto* m = juce::ModalComponentManager::getInstance()->getModalComponent(0); if (m == nullptr) continue;
            ++opened; k += count / 5; const Alive safe(m);
            for (int d = 0; d < 3 && safe; ++d) safe->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
            if (safe) safe->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));                                 // its action is now on its way
            if (opened % 2 == 0) b.close(); else b.show((layout + 1) % ui::kNumLayouts);
            pump(2); b.open(layout); b.ed->layout()->showPage(i);
        }
    }
    b.close(); pump(5);
    check(g.hanging() == 0, name + ": " + String(g.hanging()) + " gestures never ended");
    std::printf("  %s: %d mouse events, %d menus, %d of %d controls gone before their turn\n", name.toRawUTF8(), b.hand.events, b.hand.menus, b.hand.gone, b.hand.poked);
}

template <class T> T* findIn(Component& c) {
    if (! c.isVisible() && c.getParentComponent() != nullptr) return nullptr;
    if (auto* t = dynamic_cast<T*>(&c); t != nullptr && ! t->getLocalBounds().isEmpty()) return t;
    for (auto* k : c.getChildren()) if (k->isVisible()) if (auto* t = findIn<T>(*k)) return t;
    return nullptr;
}

// An edit in a graph must never bring back a sound that has been replaced.
void graphsFollow(Checks& check) {
    for (int layout = 0; layout < ui::kNumLayouts; ++layout) {
        const String name(ui::layouts()[(size_t) layout].name);
        Bench b(7); b.p.setRateAndBufferSizeDetails(48000, 256); b.p.prepareToPlay(48000, 256); b.open(layout);
        Patch stairs, saw; for (auto& s : stairs.lfoShapes) s = LfoShape::named("stairs4"); for (auto& s : saw.lfoShapes) s = LfoShape::named("sawup");
        for (auto& s : stairs.arpSteps) s.vel = 0.2f;
        for (auto& s : saw.arpSteps) s.vel = 0.9f;
        ui::LfoView* lfo = nullptr; ui::ArpView* arp = nullptr;
        const auto pages = b.ed->layout()->pages();
        const auto find = [&] { lfo = nullptr; for (int i = 0; i < pages.size() && lfo == nullptr; ++i) { b.ed->layout()->showPage(i); lfo = findIn<ui::LfoView>(*b.ed->layout()); } };
        for (const char* how : { "double-click", "drag", "between change and message" }) {
            b.p.apply(stairs); pump(3); b.ed->selected().setSource(SrcLfo1); find(); b.ed->tick();
            if (lfo == nullptr) { check(false, name + ": no LFO graph"); break; }
            const auto r = lfo->getLocalBounds().toFloat(); const Pt p(r.getX() + r.getWidth() * 0.375f, r.getY() + r.getHeight() * 0.2f);
            if (*how == 'd' && how[1] == 'o') { for (int i = 1; i <= 2; ++i) { b.hand.down(lfo, p, ModifierKeys::leftButtonModifier, i); b.hand.up(lfo, p, p, ModifierKeys::leftButtonModifier, i); } b.ed->tick(); pump(2); b.p.apply(saw); pump(3); }
            else if (*how == 'd') { const ModifierKeys alt(ModifierKeys::leftButtonModifier | ModifierKeys::altModifier); b.hand.down(lfo, p, alt); b.hand.drag(lfo, p + Pt(20, 5), p, alt); b.p.apply(saw); pump(3); b.ed->tick(); b.hand.up(lfo, p, p, alt); }
            else { b.hand.down(lfo, p, ModifierKeys(ModifierKeys::leftButtonModifier | ModifierKeys::altModifier)); b.p.apply(saw); b.ed->tick(); pump(3); b.hand.up(lfo, p, p); }
            b.ed->tick(); pump(2);
            // now bend the line of the new sound, which has two points
            const Pt mid = r.getCentre(); b.hand.down(lfo, mid); b.hand.drag(lfo, mid + Pt(0, 12), mid); b.hand.up(lfo, mid + Pt(0, 12), mid); b.ed->tick(); pump(2);
            const auto got = b.p.lfoShape(0).pts.size();
            check(got == 2, name + ", LFO, " + how + ": the graph wrote the old sound's shape into the new one (" + String((int) got) + " points instead of 2)");
        }
        for (int i = 0; i < pages.size() && arp == nullptr; ++i) { b.ed->layout()->showPage(i); arp = findIn<ui::ArpView>(*b.ed->layout()); }
        if (arp == nullptr) { check(false, name + ": no arp graph"); continue; }
        b.p.apply(stairs); pump(3); b.ed->tick();
        const Pt from(20, (float) arp->getHeight() * 0.3f);
        b.hand.down(arp, from); b.hand.drag(arp, from + Pt(0, 9), from); b.p.apply(saw); pump(3); b.ed->tick(); b.hand.up(arp, from + Pt(0, 9), from); b.ed->tick(); pump(3);
        const Pt tie(b.random.nextFloat() * 5 + 60, (float) arp->getHeight() * 0.3f); b.hand.down(arp, tie); b.hand.up(arp, tie, tie); b.ed->tick(); pump(2);      // switches one step off
        int old = 0; for (int i = 1; i < kArpSteps; ++i) old += std::abs(b.p.arpStep(i).vel - 0.2f) < 0.01f;
        check(old == 0, name + ", arp: " + String(old) + " steps of the old sound came back");
    }
}

// What must stay as it was: a drag follows the mouse whatever else changes, edits are kept, and undo in the host brings the old shape back.
void graphsEdit(Checks& check) {
    Bench b(9); b.p.setRateAndBufferSizeDetails(48000, 256); b.p.prepareToPlay(48000, 256); b.open(3);
    b.ed->layout()->showPage(b.ed->layout()->pages().indexOf("Mod Shapes")); b.ed->selected().setSource(SrcLfo1);
    auto* lfo = findIn<ui::LfoView>(*b.ed->layout()); if (lfo == nullptr) { check(false, "no LFO graph"); return; }
    const float w = (float) lfo->getWidth(), h = (float) lfo->getHeight();
    const auto at = [&](float x, float y) { return Pt(8 + x * (w - 16), h - 9 - y * (h - 18)); };                      // LfoView::Impl::plot
    const auto frame = [&] { b.play(1); b.ed->tick(); pump(2); };
    const auto picture = [](ui::LfoView& v) { return v.createComponentSnapshot(v.getLocalBounds(), true, 1.f); };
    const auto differ = [](const juce::Image& a, const juce::Image& c) { int n = 0; for (int y = 0; y < a.getHeight(); ++y) for (int x = 0; x < a.getWidth(); ++x) n += a.getPixelAt(x, y) != c.getPixelAt(x, y); return n; };
    const auto stale = [&] {                 // pixels that differ from the same graph in an editor opened this moment
        IchorEditor fresh(b.p); fresh.setLayout(3); fresh.layout()->showPage(fresh.layout()->pages().indexOf("Mod Shapes")); fresh.selected().setSource(SrcLfo1);
        fresh.tick(); b.ed->tick(); return differ(picture(*lfo), picture(*findIn<ui::LfoView>(*fresh.layout())));
    };
    const auto near = [](ShapePoint q, float x, float y) { return std::abs(q.x - x) < 0.01f && std::abs(q.y - y) < 0.01f; };
    const ModifierKeys shift(ModifierKeys::leftButtonModifier | ModifierKeys::shiftModifier), alt(ModifierKeys::leftButtonModifier | ModifierKeys::altModifier);
    const auto start = [&] { LfoShape s; s.pts = { { 0, 0, 0 }, { 0.5f, 0.8f, 0 }, { 1, 0, 0 } }; Patch q; q.lfoShapes[0] = s; b.p.apply(q); pump(3); frame(); b.hand.exit(lfo, {}); };

    start(); juce::MemoryBlock before; b.p.getStateInformation(before); const auto was = picture(*lfo);
    b.hand.down(lfo, at(0.5f, 0.8f), shift);                                                                    // a drag over many frames
    for (int i = 1; i <= 20; ++i) {
        const float t = (float) i / 20.f; b.hand.drag(lfo, at(0.5f + 0.2f * t, 0.8f - 0.5f * t), at(0.5f, 0.8f), shift); frame();
        check(near(b.p.lfoShape(0).pts[1], 0.5f + 0.2f * t, 0.8f - 0.5f * t), "drag, frame " + String(i) + ": the sound does not follow the mouse");
        if (i == 4) b.p.param(P::lfo(0, P::LfoRate)).setValueNotifyingHost(0.7f);                                // host automation of the same LFO
        if (i == 6) b.p.setLfoShape(5, LfoShape::named("square"));                                               // and edits elsewhere, each with its own message
        if (i == 8) b.p.addRoute(SrcLfo1, P::osc(0, P::OscPos), 0.4f);
        if (i == 10) { b.p.moveFx(P::FxDelay, 0); b.p.setMacroName(2, "Bite"); }
        if (i >= 12) { b.p.param(P::macro(0)).setValueNotifyingHost(t); b.p.param(P::lfo(0, P::LfoPhase)).setValueNotifyingHost(t); }
    }
    b.hand.up(lfo, at(0.7f, 0.3f), at(0.5f, 0.8f), shift); frame(); b.hand.exit(lfo, {});
    check(b.p.lfoShape(0).pts.size() == 3 && near(b.p.lfoShape(0).pts[1], 0.7f, 0.3f), "the drag did not end where the mouse went up");
    check(std::abs(b.p.param(P::lfo(0, P::LfoRate)).getValue() - 0.7f) < 1e-6f && b.p.macroName(2) == "Bite" && ! b.p.routesTo(P::osc(0, P::OscPos)).empty(), "a drag undid a change from elsewhere");
    check(differ(was, picture(*lfo)) > 100 && stale() == 0, "the graph does not show the edit");

    b.p.setStateInformation(before.getData(), (int) before.getSize()); pump(3); frame();                        // undo in the host
    check(near(b.p.lfoShape(0).pts[1], 0.5f, 0.8f), "undo in the host did not bring the shape back");
    check(stale() == 0, "after undo the graph shows something else than the sound has, " + String(stale()) + " pixels");
    b.hand.down(lfo, at(0.5f, 0.8f), shift); b.hand.drag(lfo, at(0.4f, 0.6f), at(0.5f, 0.8f), shift); frame(); b.hand.up(lfo, at(0.4f, 0.6f), at(0.5f, 0.8f), shift); frame();
    check(near(b.p.lfoShape(0).pts[1], 0.4f, 0.6f), "no drag after undo");

    start(); for (int i = 1; i <= 2; ++i) { b.hand.down(lfo, at(0.25f, 0.8f), shift, i); b.hand.up(lfo, at(0.25f, 0.8f), at(0.25f, 0.8f), shift, i); }      // double-click adds a point ...
    frame(); check(b.p.lfoShape(0).pts.size() == 4 && near(b.p.lfoShape(0).pts[1], 0.25f, 0.8f), "double-click did not add a point under the mouse");
    b.hand.move(lfo, at(0.3f, 0.2f)); frame(); check(near(b.p.lfoShape(0).pts[1], 0.25f, 0.8f), "the new point moves without a button held");
    b.hand.down(lfo, at(0.25f, 0.8f), shift); b.hand.drag(lfo, at(0.2f, 0.5f), at(0.25f, 0.8f), shift); frame(); b.hand.up(lfo, at(0.2f, 0.5f), at(0.25f, 0.8f), shift); frame();
    check(near(b.p.lfoShape(0).pts[1], 0.2f, 0.5f), "the new point cannot be dragged");
    for (int i = 1; i <= 2; ++i) { b.hand.down(lfo, at(0.2f, 0.5f), shift, i); b.hand.up(lfo, at(0.2f, 0.5f), at(0.2f, 0.5f), shift, i); }                  // ... and removes it
    frame(); check(b.p.lfoShape(0).pts.size() == 3, "double-click did not remove the point");
    for (int i = 1; i <= 2; ++i) { b.hand.down(lfo, at(0.25f, 0.8f), shift, i); b.hand.up(lfo, at(0.25f, 0.8f), at(0.25f, 0.8f), shift, i); }
    b.hand.exit(lfo, {}); frame(); b.p.setStateInformation(before.getData(), (int) before.getSize()); pump(3); frame();                                   // add a point, then undo or another preset
    check(stale() == 0, "after a double-click the graph no longer follows the sound, " + String(stale()) + " pixels");

    start(); b.hand.down(lfo, at(0.3f, 0.9f), alt); b.hand.drag(lfo, at(0.6f, 0.9f), at(0.3f, 0.9f), alt); b.ed->selected().setSource(SrcLfo2);            // another LFO before the next frame
    check(b.p.lfoShape(0).pts.size() > 4 && b.p.lfoShape(1) == Patch().lfoShapes[1], "switching the LFO lost the edit or put it in the wrong one");
    b.ed->selected().setSource(SrcLfo1); start(); b.hand.down(lfo, at(0.3f, 0.9f), alt); b.hand.drag(lfo, at(0.6f, 0.9f), at(0.3f, 0.9f), alt); b.close();       // closed before the next frame
    check(b.p.lfoShape(0).pts.size() > 4, "closing the editor lost the edit");
}

// A host may restore a session on a thread of its own while the editor is open and painting. Sanitizers see a clash best: before
// the getters copied under the lock, the LFO graph read a shape that was being replaced.
void restores(Checks& check) {
    Bench b(5); juce::MemoryBlock states[2];
    for (const int i : { 0, 1 }) {
        Patch q; q.name = i ? "Second" : "The first of two sounds, with a long name";
        for (auto& s : q.lfoShapes) s = LfoShape::named(i ? "sawup" : "random16");
        for (auto& n : q.macroNames) n = i ? "B" : "A macro with a rather long name";
        b.p.apply(q); b.p.getStateInformation(states[i]);
    }
    const auto restore = [&](int i) { b.p.setStateInformation(states[i].getData(), (int) states[i].getSize()); };
    std::atomic<bool> stop { false }; int count = 0;
    std::thread host([&] { while (! stop) { restore(count++ & 1); std::this_thread::sleep_for(std::chrono::milliseconds(2)); } });
    for (int l = 0; l < ui::kNumLayouts; ++l) {
        b.open(l);
        for (int page = 0, pages = juce::jmax(1, b.ed->layout()->pages().size()); page < pages; ++page) {
            b.ed->layout()->showPage(page);
            for (const auto until = juce::Time::getMillisecondCounter() + 600; juce::Time::getMillisecondCounter() < until;) { b.ed->tick(); paintNow(*b.ed->layout()); pump(2); }
        }
    }
    stop = true; host.join(); pump(20);
    std::printf("Restores: %d from another thread\n", count);
    check(b.p.presets().currentName() == (((count - 1) & 1) ? "Second" : "The first of two sounds, with a long name") && ! b.p.presets().isEdited(), "after restores the wrong name shows: " + b.p.presets().currentName());
    std::thread([&] { restore(0); }).join();
    b.p.presets().load(3); pump(20);
    check(b.p.presets().current() == 3 && b.p.presets().currentName() == b.p.presets().all()[3].name, "a preset loaded after a restore lost its name to it");
}

} // namespace

int testLayouts(const String& which) {
    const int only = which.isEmpty() ? -1 : which.getIntValue(), first = which.fromFirstOccurrenceOf(":", false, false).getIntValue(), step = juce::jmax(1, which.fromFirstOccurrenceOf("/", false, false).getIntValue());
    Checks check { "Layouts" };
    if (! atHome(check)) return check.fails;
    if (only < 0) { graphsEdit(check); graphsFollow(check); }
    for (int l = 0; l < ui::kNumLayouts; ++l) if (only < 0 || only == l) oneLayout(l, first, step, check);
    return check.fails;
}

int testGraphs() { Checks check { "Graphs" }; if (atHome(check)) { graphsEdit(check); graphsFollow(check); } return check.fails; }

int testRestores() { Checks check { "Restores" }; if (atHome(check)) restores(check); return check.fails; }

int testLayoutWindow(int only) {
    Checks check { "LayoutWindow" };
    if (! atHome(check)) return check.fails;
    Bench b(3); b.p.setRateAndBufferSizeDetails(48000, 256); b.p.prepareToPlay(48000, 256);
    const Gestures g(b.p); allowWindows(kMostWindows);
    struct Count : Component { int n = 0; void paint(juce::Graphics&) override { ++n; } } count;
    count.setInterceptsMouseClicks(false, false);
    int opened = 0, painted = 0;
    const auto window = [&](int layout) {
        b.close(); pump(600);                                   // macOS keeps a closed window for about half a second: never more than two at once
        b.open(layout); auto& ed = *b.ed; count.setBounds(ed.getLocalBounds()); ed.addAndMakeVisible(count);
        ed.setAlpha(0.02f); ed.setTopLeftPosition(40, 60);
        ed.addToDesktop(juce::ComponentPeer::windowIgnoresMouseClicks | juce::ComponentPeer::windowIgnoresKeyPresses | juce::ComponentPeer::windowIsTemporary); ed.setVisible(true);
    };
    for (int layout = 0; layout < ui::kNumLayouts; ++layout) {
        if (only >= 0 && layout != only) continue;
        int pages = 0;
        {
            const juce::ScopedAutoReleasePool pool;                                             // or every closed window stays around until the end
            window(layout);
            pages = b.ed->layout()->pages().size();
            for (int i = 0; i < pages; ++i) {
                pump(5 + b.random.nextInt(30));
                b.anySound(); b.note(); b.play(4);
                const int before = count.n; b.ed->layout()->showPage(i); b.ed->repaint(); pump(b.random.nextInt(40));
                const auto all = b.hand.targets(*b.ed->layout(), 19);
                for (int k = 0; k < 10 && ! all.empty(); ++k) {                                 // the system paints whenever it likes in between
                    const auto& [c, at] = all[(size_t) b.random.nextInt((int) all.size())]; if (! c || Hand::offLimits(*c)) continue;
                    const Pt p = at.front();
                    b.hand.enter(c, p); b.hand.down(c, p); b.hand.drag(c, p + Pt(5, 6), p); if (k % 4 == 0) b.anySound(); pump(1 + b.random.nextInt(6)); b.hand.drag(c, b.hand.away(p), p); b.hand.up(c, p, p); b.hand.menu(k % 2 == 0); b.hand.exit(c, p);
                    b.play(1); if (k % 5 == 0) b.anyStructure();
                    if (b.ed->layoutIndex() != layout) break;
                }
                pump(20); ++opened; painted += count.n > before;
                if (b.ed->layoutIndex() != layout) b.show(layout);
            }
            b.close(); pump(3);
        }
        // closed in the middle of a drag, painting and all
        for (int k = 0; k < 2; ++k) {
            const juce::ScopedAutoReleasePool pool;
            window(layout); b.ed->layout()->showPage(b.random.nextInt(pages)); pump(20 + b.random.nextInt(20));
            const auto all = b.hand.targets(*b.ed->layout(), 19); const auto& [c, at] = all[(size_t) b.random.nextInt((int) all.size())];
            b.hand.enter(c, at.front()); b.hand.down(c, at.front()); b.hand.drag(c, at.front() + Pt(9, 9), at.front()); pump(b.random.nextInt(20)); b.close(); pump(3);
        }
    }
    b.close(); pump(5);
    check(g.hanging() == 0, String(g.hanging()) + " gestures never ended");
    std::printf("          %d pages in %d real windows, painted by the system on %d of them, %d mouse events, %d menus\n", opened, windowsOpened(), painted, b.hand.events, b.hand.menus);
    check(painted > opened / 2, "the system hardly painted, so this proves nothing");
    return check.fails;
}
