// ichor_shots: renders the real editor to PNG without a host.
//   ichor_shots OUTDIR [--layout 0..4|all] [--page n|all] [--preset file.ichor] [--scale 1.5] [--seconds 1.2] [--notes 48,60,63,67] [--hover id=value]
//   ichor_shots OUTDIR --times idle,0.05,0.4,1.6 [--hold 1.5] [--wheel v] [--macro n=v] [--point x,y] [--layout n] [--page n] ...   frames of one played note or chord,
//               seconds after it starts; the key goes up after --hold; --point puts the mouse there, in layout pixels
//   ichor_shots --explain f.ichor [--at 0.5]     what moves what in a sound, as the pictures would say it
//   ichor_shots --viztest [name]     the live pictures show what the engine does; by name also Graphs, Restores, Layouts, Window, LayoutWindow (tools/viztests)
//   ichor_shots --selftest           plugin-level checks: presets, session state, odd buffers, layout switching
//   ichor_shots --layouttest [--zoom 1.35] [--save dir]    every layout reaches every parameter; nothing overlaps or sticks out of its parent; partial redraws are complete
//   ichor_shots --framecost [--preset f] [--layout n] [--page n] [--frames 60]   milliseconds per frame while playing, per layout, drawn the way macOS asks for it
#include "plugin/PluginEditor.h"
#include "ui/kit/Controls.h"
#include "ui/kit/Displays.h"
#include "ui/BackingImage.h"
#include "viztests/VizTest.h"
#include <IchorPresets.h>
#include <CoreGraphics/CGGeometry.h>
#include <cxxabi.h>
#include <atomic>
#include <map>
#include <objc/runtime.h>
#include <set>
#include <thread>

// Nothing here may open a window on the user's screen: a test once opened thousands of menus and blocked the window manager of the
// whole Mac. macOS makes every window, menus and tooltips included, through this one method, and the program ends before one too many exists.
static int windowsAllowed = 0, windowsMade = 0;
static IMP makeWindow = nullptr;
static id countedWindow(id self, SEL cmd, CGRect r, unsigned long style, unsigned long backing, BOOL defer) {
    if (++windowsMade > windowsAllowed) { std::printf("FAIL: window %d, where %d are allowed\n", windowsMade, windowsAllowed); std::fflush(stdout); std::_Exit(3); }
    return reinterpret_cast<id (*)(id, SEL, CGRect, unsigned long, unsigned long, BOOL)>(makeWindow)(self, cmd, r, style, backing, defer);
}
void allowWindows(int most) {
    windowsAllowed = most;
    if (makeWindow != nullptr) return;
    const Method method = class_getInstanceMethod(objc_getClass("NSWindow"), sel_registerName("initWithContentRect:styleMask:backing:defer:"));
    if (method == nullptr) { std::puts("FAIL: cannot watch over windows"); std::_Exit(3); }
    makeWindow = method_setImplementation(method, reinterpret_cast<IMP>(countedWindow));
}
int windowsOpened() { return windowsMade; }

// Tests change settings and save presets: not the user's.
struct TemporaryHome {
    explicit TemporaryHome(bool wanted) {
        if (! wanted) return;
        folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ichor_tests").getChildFile(juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()));
        folder.createDirectory(); setenv("CFFIXED_USER_HOME", folder.getFullPathName().toRawUTF8(), 1);
    }
    ~TemporaryHome() { if (folder != juce::File()) folder.deleteRecursively(); }
    juce::File folder;
};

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
        using namespace ichor::P;
        const auto place = [&](int unit) { return std::find(p.fxOrder.begin(), p.fxOrder.end(), unit) - p.fxOrder.begin(); };
        for (const int shaper : { (int) FxMouth, (int) FxGrind }) for (const int time : { (int) FxChorus, (int) FxDelay, (int) FxReverb }) check(place(shaper) < place(time), list[(size_t) i].name + ": " + ichor::fxName(shaper) + " stands behind " + ichor::fxName(time));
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
    {   // sounds with their own tables: kept by a session, and swapped by the host's thread while another one plays them
        auto withTable = [](const char* name, int harmonics) {
            auto t = std::make_shared<ichor::TableData>(); t->name = name; t->frames = 3; t->harmonics = harmonics;
            t->amp.assign((size_t) (3 * harmonics), 200); t->phase.assign(t->amp.size(), 64); t->amp[0] = 255;
            ichor::Patch p; p.name = name; p.tables[1] = t; p.values[(size_t) ichor::P::osc(1, ichor::P::OscOn)] = 1; p.values[(size_t) ichor::P::oscMore(1, ichor::P::OmOwn)] = 1; return p;
        };
        const ichor::Patch one = withTable("One", 9), two = withTable("Two", 300), plain;
        juce::MemoryBlock state[3]; const ichor::Patch* sounds[] { &one, &two, &plain };
        for (int i = 0; i < 3; ++i) { a.apply(*sounds[i]); a.getStateInformation(state[i]); b.setStateInformation(state[i].getData(), (int) state[i].getSize()); check(b.capture().toText() == a.capture().toText(), "own table lost in session state"); }
        b.setStateInformation(state[0].getData(), (int) state[0].getSize());
        check(b.ownTable(1) != nullptr && b.ownTable(1)->name == "One" && b.ownTable(0) == nullptr, "own table is not where it was");
        std::atomic<bool> stop { false }; std::atomic<int> bad { 0 }, blocks { 0 };
        std::thread audio([&] {
            juce::AudioBuffer<float> buf(2, 128); juce::MidiBuffer m;
            while (! stop) { m.clear(); if (blocks % 40 == 0) m.addEvent(juce::MidiMessage::noteOn(1, 40 + blocks / 40 % 12, 0.8f), 0); b.processBlock(buf, m); bad += ! std::isfinite(buf.getMagnitude(0, 128)); ++blocks; }
        });
        std::thread host([&] { for (int i = 0; i < 400; ++i) { const auto& s = state[(size_t) i % 3]; b.setStateInformation(s.getData(), (int) s.getSize()); } });
        {   IchorEditor ed(b); for (int i = 0; i < 60; ++i) { ed.setLayout(i / 6 % ui::kNumLayouts); ed.tick(); pump(5); } }
        host.join(); stop = true; audio.join();
        check(bad == 0 && blocks > 100, "swapping own tables while playing: " + juce::String(bad.load()) + " bad blocks of " + juce::String(blocks.load()));
    }
    a.param(ichor::P::osc(0, ichor::P::OscTable)).setValueNotifyingHost(1.f);       // automate to a table that isn't built yet
    juce::AudioBuffer<float> buf(2, 128); juce::MidiBuffer none; a.processBlock(buf, none); pump(200); a.processBlock(buf, none);
    check(ichor::WavetableBank::instance().get(ichor::WavetableBank::count() - 1) != nullptr, "automated wavetable was never built");

    {
        IchorEditor ed(a);
        for (int i = 0; i < 25; ++i) { ed.setLayout(i % ui::kNumLayouts); for (int p = 0; p < ed.layout()->pages().size(); ++p) ed.layout()->showPage(p); a.processBlock(buf, none); ed.tick(); pump(5); }
        for (int k = 0; k < 20 && factory > 0; ++k) { a.presets().step(1); ed.tick(); pump(5); }
    }
    {   // a first start opens Stage, an earlier choice is kept
        juce::SharedResourcePointer<Settings> settings;
        const auto had = settings->file().getValue("layout");
        const auto opens = [&] { IchorEditor ed(a); return juce::String(ui::layouts()[(size_t) ed.layoutIndex()].name); };
        settings->file().removeValue("layout");
        check(opens() == "Stage", "first start opens " + opens());
        const char* saved[] { "Classic", "Flow", "Console", "Stage", "Grid" };      // what each stored number has meant since the first release
        for (int i = 0; i < ui::kNumLayouts; ++i) { settings->file().setValue("layout", i); check(opens() == saved[i], juce::String("saved layout ") + saved[i] + " opens " + opens()); }
        if (had.isEmpty()) settings->file().removeValue("layout"); else settings->file().setValue("layout", had);
        check(std::set<int>(ui::kLayoutMenu.begin(), ui::kLayoutMenu.end()).size() == ui::kNumLayouts, "a layout is missing from the menu");
    }
    std::printf("plugin self-test: %d failures\n", fails);
    return fails != 0;
}

// ---- layouts ----
static juce::String describe(juce::Component& c) {
    int status; char* d = abi::__cxa_demangle(typeid(c).name(), nullptr, nullptr, &status);
    const juce::String s = juce::String(d != nullptr ? d : typeid(c).name()).fromLastOccurrenceOf("::", false, false); std::free(d);
    return s + (c.getTitle().isNotEmpty() ? " [" + c.getTitle() + "] " : " ") + c.getBounds().toString();
}
struct LayoutWalk {
    std::set<int> reached; std::set<juce::String> problems; juce::String where;
    void reach(int p) { reached.insert(p); for (int o = 0; o < ichor::kNumOsc; ++o) if (p == ichor::P::osc(o, ichor::P::OscTable)) reached.insert(ichor::P::oscMore(o, ichor::P::OmOwn)); }      // the table choice lists the sound's own table too
    void operator()(juce::Component& parent) {
        std::vector<juce::Component*> kids;
        for (auto* c : parent.getChildren()) if (c->isVisible() && ! dynamic_cast<ui::ParamWidget*>(&parent)) kids.push_back(c);
        for (auto* c : kids) {
            if (auto* w = dynamic_cast<ui::ParamWidget*>(c)) reach(w->paramIndex());
            const bool ownLayout = dynamic_cast<ui::MacroKnob*>(c) || dynamic_cast<ui::MatrixView*>(c) || dynamic_cast<ui::PresetBar*>(c) || dynamic_cast<ui::KeyboardStrip*>(c)
                || dynamic_cast<ui::PresetBrowser*>(c) || dynamic_cast<juce::Viewport*>(c);
            if (c->getLocalBounds().isEmpty()) problems.insert("EMPTY    " + where + describe(*c) + " in " + describe(parent));
            if (! parent.getLocalBounds().contains(c->getBounds())) problems.insert("OUTSIDE  " + where + describe(*c) + " in " + describe(parent));
            const auto covers = [&](juce::Component* x) { return x->getBounds() == parent.getLocalBounds(); };      // a sheet over everything, like the browser
            for (auto* d : kids) if (c < d && ! covers(c) && ! covers(d) && c->getBounds().intersects(d->getBounds())) problems.insert("OVERLAP  " + where + describe(*c) + " x " + describe(*d) + " in " + describe(parent));
            if (ownLayout) collect(*c); else (*this)(*c);
        }
    }
    void collect(juce::Component& c) { if (auto* w = dynamic_cast<ui::ParamWidget*>(&c)) reach(w->paramIndex()); for (auto* k : c.getChildren()) collect(*k); }
};

// JUCE only repaints around a component that moves or goes away while it is showing, and nothing is showing without a real window. This does it instead.
class MoveWatcher final : private juce::ComponentListener {
public:
    explicit MoveWatcher(juce::Component& root) { attach(root); }
    ~MoveWatcher() override { for (auto& [c, r] : last) c->removeComponentListener(this); }
private:
    void attach(juce::Component& c) { if (last.emplace(&c, c.getBounds()).second) c.addComponentListener(this); for (auto* k : c.getChildren()) attach(*k); }
    void componentMovedOrResized(juce::Component& c, bool, bool) override {
        auto& old = last[&c];
        if (auto* p = c.getParentComponent(); p != nullptr && c.isVisible()) { p->repaint(old); c.repaint(); }
        old = c.getBounds();
    }
    void componentChildrenChanged(juce::Component& c) override { for (auto* k : c.getChildren()) attach(*k); }
    void componentBeingDeleted(juce::Component& c) override { if (auto* p = c.getParentComponent(); p != nullptr && c.isVisible()) p->repaint(c.getBounds()); last.erase(&c); }
    std::map<juce::Component*, juce::Rectangle<int>> last;
};

// Stands in for the window: macOS paints one box around everything that was repainted since the last frame.
class FakeWindow final : public juce::CachedComponentImage {
public:
    FakeWindow(IchorEditor& e, float s) : ed(e), scale(s) { ed.setVisible(true); ed.setCachedComponentImage(this); ed.repaint(); }
    void paint(juce::Graphics&) override {}
    bool invalidateAll() override { box = ed.getLocalBounds(); return true; }
    bool invalidate(const juce::Rectangle<int>& r) override { box = box.isEmpty() ? r : box.getUnion(r); return true; }
    void releaseResources() override {}
    // Returns the share of the window that had to be painted.
    float draw() {
        const auto area = std::exchange(box, {}).getIntersection(ed.getLocalBounds());
        const int w = juce::roundToInt((float) ed.getWidth() * scale), h = juce::roundToInt((float) ed.getHeight() * scale);
        if (screen.getWidth() != w || screen.getHeight() != h) screen = juce::Image(juce::Image::RGB, w, h, true);
        if (area.isEmpty()) return 0;
        { juce::Graphics g(screen); g.addTransform(juce::AffineTransform::scale(scale)); g.reduceClipRegion(area); ed.paintEntireComponent(g, true); }
        const juce::Image::BitmapData finish(screen, juce::Image::BitmapData::readOnly);
        return (float) (area.getWidth() * area.getHeight()) / (float) (ed.getWidth() * ed.getHeight());
    }
    juce::Image screen;
private:
    IchorEditor& ed; float scale; juce::Rectangle<int> box;
};

static int frameCost(const juce::String& preset, int onlyLayout, int onlyPage, int kFrames) {
    IchorProcessor proc; proc.setRateAndBufferSizeDetails(48000, 256); proc.prepareToPlay(48000, 256);
    if (preset.isNotEmpty()) { ichor::Patch p; std::string err; if (! p.fromText(juce::File::getCurrentWorkingDirectory().getChildFile(preset).loadFileAsString().toStdString(), &err)) std::fputs(err.c_str(), stderr); proc.apply(p); }
    IchorEditor ed(proc);
    juce::AudioBuffer<float> buf(2, 256); juce::MidiBuffer midi;
    const auto now = [] { return juce::Time::getMillisecondCounterHiRes(); };
    std::printf("%-9s %-14s %8s %8s %8s %8s   %8s %8s %8s\n", "layout", "page", "tick", "paint", "worst", "area %", "direct", "worst", "full");
    for (int l = 0; l < ui::kNumLayouts; ++l) {
        if (onlyLayout >= 0 && l != onlyLayout) continue;
        ed.setLayout(l);
        const auto pages = ed.layout()->pages();
        for (int page = 0; page < (l == 4 ? 1 : pages.size()); ++page) {
            if (onlyPage >= 0 && page != onlyPage) continue;
            double tick = 0, sum[2] {}, worst[2] {}, area = 0, full = 0; constexpr int kWarm = 10;
            for (const bool direct : { false, true }) {              // with the backing image, then without
                ed.layout()->setCachedComponentImage(direct ? nullptr : new ui::BackingImage(*ed.layout()));
                ed.layout()->showPage(page);
                auto* window = new FakeWindow(ed, 2.f);              // owned by the editor
                midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
                for (int n : { 48, 60, 63, 67 }) midi.addEvent(juce::MidiMessage::noteOn(1, n, 0.8f), 1);
                for (int f = 0; f < kFrames + kWarm; ++f) {
                    for (int i = 0; i < 6; ++i) { proc.processBlock(buf, midi); midi.clear(); }
                    juce::MessageManager::getInstance()->runDispatchLoopUntil(1);
                    const double t0 = now(); ed.tick(); const double t1 = now(); const float a = window->draw(); const double t2 = now();
                    if (f < kWarm) continue;
                    sum[direct] += t2 - t1; worst[direct] = juce::jmax(worst[direct], t2 - t1);
                    if (! direct) { tick += t1 - t0; area += a; }
                }
                if (! direct) { for (int i = 0; i < 4; ++i) { ed.repaint(); ed.layout()->repaint(); const double t = now(); window->draw(); if (i > 0) full += (now() - t) / 3; } }
                ed.setCachedComponentImage(nullptr);
            }
            std::printf("%-9s %-14s %8.2f %8.2f %8.2f %8.0f   %8.2f %8.2f %8.2f\n", ui::layouts()[(size_t) l].name, pages[page].toRawUTF8(), tick / kFrames, sum[0] / kFrames, worst[0], 100 * area / kFrames, sum[1] / kFrames, worst[1], full);
        }
    }
    return 0;
}

// Plays and edits through the window path, then compares the picture with one drawn from scratch.
static int staleParts(IchorProcessor& proc, IchorEditor& ed, const juce::String& name, const juce::File& saveTo) {
    auto* window = new FakeWindow(ed, 2.f);                    // macOS always asks for whole points, so whole pixels at 1x and 2x
    const MoveWatcher watcher(*ed.layout());
    juce::AudioBuffer<float> buf(2, 256); juce::MidiBuffer midi;
    juce::Random rnd(7); int bad = 0;
    for (int page = 0; page < ed.layout()->pages().size(); ++page) {
        ed.layout()->showPage(page);
        for (int f = 0; f < 12; ++f) {
            midi.addEvent(juce::MidiMessage::noteOn(1, 40 + rnd.nextInt(40), 0.8f), 0);
            proc.processBlock(buf, midi); midi.clear();
            if (f % 3 == 0) proc.param(rnd.nextInt(ichor::kNumParams)).setValueNotifyingHost(rnd.nextFloat());
            if (f % 5 == 0) ed.selected().setSource(ichor::SrcEnv1 + rnd.nextInt(12));
            juce::MessageManager::getInstance()->runDispatchLoopUntil(3);
            ed.tick(); window->draw();
        }
        const auto shown = window->screen.createCopy();
        ed.layout()->repaint(); ed.repaint(); window->draw();
        const juce::Image::BitmapData a(shown, juce::Image::BitmapData::readOnly), b(window->screen, juce::Image::BitmapData::readOnly);
        int off = 0; juce::Rectangle<int> where;
        for (int y = 0; y < a.height; ++y) for (int x = 0; x < a.width; ++x) {
            const auto p = a.getPixelColour(x, y), q = b.getPixelColour(x, y);
            if (std::abs(p.getRed() - q.getRed()) + std::abs(p.getGreen() - q.getGreen()) + std::abs(p.getBlue() - q.getBlue()) > 40) { ++off; where = where.isEmpty() ? juce::Rectangle<int>(x, y, 1, 1) : where.getUnion({ x, y, 1, 1 }); }
        }
        if (off > 0 && saveTo != juce::File()) {
            juce::Image both(juce::Image::RGB, where.getWidth(), where.getHeight() * 2, true); juce::Graphics g(both);
            g.drawImageAt(shown, -where.getX(), -where.getY()); g.setOrigin(0, where.getHeight()); g.reduceClipRegion(0, 0, where.getWidth(), where.getHeight()); g.drawImageAt(window->screen, -where.getX(), -where.getY());
            saveTo.createDirectory(); const auto f = saveTo.getChildFile(name + "-" + juce::String(page) + ".png"); f.deleteFile(); juce::FileOutputStream s(f); juce::PNGImageFormat().writeImageToStream(both, s);
        }
        if (off > 0) { ++bad; std::printf("STALE    %s/%s: %d pixels in %s\n", name.toRawUTF8(), ed.layout()->pages()[page].toRawUTF8(), off, (where.toFloat() / 2.f).getSmallestIntegerContainer().toString().toRawUTF8()); }
    }
    ed.setCachedComponentImage(nullptr);
    return bad;
}

static int layoutTest(float zoom, const juce::File& saveTo) {
    using namespace ichor;
    int fails = 0;
    IchorProcessor proc; proc.setRateAndBufferSizeDetails(48000, 256); proc.prepareToPlay(48000, 256);
    IchorEditor ed(proc);
    juce::AudioBuffer<float> buf(2, 256); juce::MidiBuffer none;
    auto settle = [&] { for (int i = 0; i < 2; ++i) { proc.processBlock(buf, none); juce::MessageManager::getInstance()->runDispatchLoopUntil(4); ed.tick(); } };
    for (int l = 0; l < ui::kNumLayouts; ++l) {
        ed.setLayout(l);
        ed.setSize(juce::roundToInt((float) ui::layouts()[(size_t) l].width * zoom), juce::roundToInt((float) ui::layouts()[(size_t) l].height * zoom));
        LayoutWalk walk;
        for (const char* sound : { "init", "all on, free", "all on, synced" }) {
            const bool everythingOn = *sound == 'a', synced = juce::String(sound).endsWith("synced");
            Patch p;
            if (everythingOn) for (int i = 0; i < kNumParams; ++i) { const auto& d = paramDef(i); if (d.curve == Curve::Bool || i == P::fx(P::FxDist, P::DistFilt) || i == P::fx(P::FxDist2, P::DistFilt)) p.values[(size_t) i] = juce::String(d.id).endsWith(".sync") && ! synced ? 0.f : 1.f; }
            if (everythingOn) for (int o = 0; o < kNumOsc; ++o) { p.values[(size_t) P::osc(o, P::OscWarp1)] = WarpSineRemap; p.values[(size_t) P::osc(o, P::OscWarp2)] = WarpFmNoise; p.values[(size_t) P::osc(o, P::OscUnison)] = 7; }
            proc.apply(p); settle();
            const auto pages = ed.layout()->pages();
            for (int page = 0; page < pages.size(); ++page) {
                ed.layout()->showPage(page); settle();
                walk.where = juce::String(ui::layouts()[(size_t) l].name) + "/" + pages[page] + "/" + sound + ": ";
                walk(*ed.layout());
                for (int s = SrcEnv1; s < kNumSources; ++s) if (s <= SrcLfo8 || s >= SrcStep1) { ed.selected().setSource(s); settle(); ed.layout()->showPage(page); walk(*ed.layout()); }
                for (int u = 0; u < P::kNumFx; ++u) { ed.selected().setFxUnit(u); settle(); ed.layout()->showPage(page); walk(*ed.layout()); }
            }
        }
        for (const auto& s : walk.problems) std::puts(s.toRawUTF8());
        const int stale = staleParts(proc, ed, ui::layouts()[(size_t) l].name, saveTo);
        int missing = 0;
        for (int i = 0; i < kNumParams; ++i) {
            if (walk.reached.count(i)) continue;
            const bool graphOnly = i >= P::EnvBase && i < P::LfoBase && (i - P::EnvBase) % P::kEnvCount >= P::EnvACurve;       // drawn in the envelope graph
            if (graphOnly) continue;
            ++missing; std::printf("MISSING  %s: %s\n", ui::layouts()[(size_t) l].name, paramDef(i).id.c_str());
        }
        std::printf("%-8s %d parameters missing, %d placement problems, %d pages with stale parts\n", ui::layouts()[(size_t) l].name, missing, (int) walk.problems.size(), stale);
        fails += missing + (int) walk.problems.size() + stale;
    }
    return fails != 0;
}

int main(int argc, char** argv) {
    allowWindows(0);
    const TemporaryHome home(argc > 1 && juce::String(argv[1]).startsWith("--"));
    const juce::ScopedJuceInitialiser_GUI gui;
    juce::StringArray a(argv + 1, argc - 1);
    if (a.isEmpty()) { std::puts("usage: ichor_shots OUTDIR [--layout n|all] [--page n|all] [--preset f] [--scale s] [--seconds s] [--notes a,b]"); return 2; }
    auto opt = [&](const char* k, const juce::String& d) { const int i = a.indexOf(k); return i >= 0 && i + 1 < a.size() ? a[i + 1] : d; };
    if (a[0] == "--selftest") return selfTest();
    if (a[0] == "--layouttest") return layoutTest(opt("--zoom", "1").getFloatValue(), a.contains("--save") ? juce::File::getCurrentWorkingDirectory().getChildFile(opt("--save", {})) : juce::File());
    if (a[0] == "--viztest") return vizTests(a[1]);
    if (a[0] == "--explain" && a.size() > 1) {
        VizRig r; ichor::Patch p; p.fromText(juce::File::getCurrentWorkingDirectory().getChildFile(a[1]).loadFileAsString().toStdString());
        r.load(p); r.run(0.2); r.down(48); r.run(opt("--at", "0.5").getDoubleValue());
        std::set<int> done; std::puts(r.influence.sentence(ui::viz::kLoudness).toRawUTF8());
        for (int s = 0; s < ichor::kNumModSlots; ++s) if (const auto q = r.proc.route(s); q.active() && done.insert(q.dest).second) for (const auto& c : r.influence.causes(q.dest, true)) std::printf("%5.2f  %s\n", c.weight, c.text.toRawUTF8());
        return 0;
    }
    if (a[0] == "--framecost") return frameCost(opt("--preset", {}), opt("--layout", "-1").getIntValue(), opt("--page", "-1").getIntValue(), opt("--frames", "60").getIntValue());
    if (a[0].startsWith("--")) { std::fprintf(stderr, "unknown option %s\n", a[0].toRawUTF8()); return 2; }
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
    if (const auto times = opt("--times", {}); times.isNotEmpty()) {
        ed.setLayout(wantLayout == "all" ? ui::kDefaultLayout : wantLayout.getIntValue());
        const auto pages = ed.layout()->pages();
        const int page = juce::jlimit(0, pages.size() - 1, wantPage.getIntValue());
        juce::MidiBuffer first;
        if (const auto w = opt("--wheel", {}); w.isNotEmpty()) first.addEvent(juce::MidiMessage::controllerEvent(1, 1, juce::roundToInt(w.getFloatValue() * 127)), 0);
        if (const auto m = opt("--macro", {}); m.isNotEmpty()) proc.setParamPlain(ichor::P::macro(juce::jlimit(1, 8, m.getIntValue()) - 1), m.fromFirstOccurrenceOf("=", false, false).getFloatValue());
        const auto notes = juce::StringArray::fromTokens(opt("--notes", "48"), ",", "");
        // exactly 30 pictures a second: 10 blocks of 160 samples each
        const auto step = [&](juce::MidiBuffer& m) { for (int i = 0; i < 10; ++i) { juce::AudioBuffer<float> part(2, 160); proc.processBlock(part, m); m.clear(); } juce::MessageManager::getInstance()->runDispatchLoopUntil(1); ed.tick(); };
        proc.reset(); step(first);
        ed.layout()->showPage(page);
        for (int i = 0; i < 30; ++i) step(first);
        const auto mouse = [&](const juce::String& at, bool click) {
            const juce::Point<int> p(at.getIntValue(), at.fromFirstOccurrenceOf(",", false, false).getIntValue());
            auto* c = at.isEmpty() ? nullptr : ed.layout()->getComponentAt(p);
            if (c == nullptr) return;
            const auto local = c->getLocalPoint(ed.layout(), p).toFloat();
            const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), local, {}, 0, 0, 0, 0, 0, c, c, juce::Time(), local, juce::Time(), 1, false);
            c->mouseEnter(e); c->mouseMove(e); ed.tick();
            if (click) { c->mouseDown(e); c->mouseUp(e); ed.tick(); }
        };
        const auto shoot = [&](const juce::String& tag) {
            mouse(opt("--point", {}), false);
            const auto f = out.getChildFile(pages[page].toLowerCase().replaceCharacter(' ', '-') + "-" + tag + ".png");
            f.deleteFile(); juce::FileOutputStream s(f); juce::PNGImageFormat().writeImageToStream(ed.layout()->createComponentSnapshot(ed.layout()->getLocalBounds(), true, scale), s);
            std::puts(f.getFullPathName().toRawUTF8());
        };
        const double hold = opt("--hold", "1.5").getDoubleValue();
        int frame = 0; bool down = false, up = false;
        for (const auto& t : juce::StringArray::fromTokens(times, ",", "")) {
            if (t == "idle") { shoot("idle"); continue; }
            for (const int until = juce::jmax(1, juce::roundToInt(t.getDoubleValue() * 30)); frame < until; ++frame) {
                juce::MidiBuffer m;
                if (! std::exchange(down, true)) for (const auto& n : notes) m.addEvent(juce::MidiMessage::noteOn(1, n.getIntValue(), 0.8f), 0);
                if (! up && frame >= juce::roundToInt(hold * 30)) { up = true; for (const auto& n : notes) m.addEvent(juce::MidiMessage::noteOff(1, n.getIntValue()), 0); }
                step(m);
            }
            shoot(juce::String(t.getDoubleValue(), 2) + "s");
        }
        if (const auto at = opt("--click", {}); at.isNotEmpty()) { mouse(at, true); shoot("clicked"); }
        return 0;
    }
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
            if (const auto hover = opt("--hover", {}); hover.isNotEmpty()) {          // point at every control of one parameter
                const int index = ichor::paramIndex(hover.upToFirstOccurrenceOf("=", false, false).toStdString());
                if (index < 0) { std::fprintf(stderr, "no parameter %s\n", hover.toRawUTF8()); return 2; }
                proc.setParamPlain(index, hover.fromFirstOccurrenceOf("=", false, false).getFloatValue());
                std::function<void(juce::Component&)> point = [&](juce::Component& c) {
                    if (! c.isVisible()) return;
                    if (auto* w = dynamic_cast<ui::ParamWidget*>(&c); w != nullptr && w->paramIndex() == index) {
                        const auto at = c.getLocalBounds().getCentre().toFloat();
                        w->mouseEnter({ juce::Desktop::getInstance().getMainMouseSource(), at, {}, 0, 0, 0, 0, 0, &c, &c, juce::Time(), at, juce::Time(), 1, false });
                    }
                    for (int k = 0; k < c.getNumChildComponents(); ++k) if (auto* child = c.getChildComponent(k)) point(*child);
                };
                point(*ed.layout());
                for (int k = 0; k < 30; ++k) ed.tick();
            }
            const auto img = ed.layout()->createComponentSnapshot(ed.layout()->getLocalBounds(), true, scale);
            const auto f = out.getChildFile(juce::String(l + 1) + "-" + juce::String(ui::layouts()[(size_t) l].name).toLowerCase() + "-" + pages[p].toLowerCase().replaceCharacter(' ', '-') + ".png");
            f.deleteFile(); juce::FileOutputStream s(f); juce::PNGImageFormat().writeImageToStream(img, s);
            std::puts(f.getFullPathName().toRawUTF8());
        }
    }
    return 0;
}
