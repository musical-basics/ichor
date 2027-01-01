// Our plugins together in one program, as they stand in one song:   plugin_family A.vst3 B.vst3 C.component ...   or   plugin_family --order A.component LIST
// Loads all of them, in the order given and backwards, for playing and for an export; lets them sound in turns, saves and restores their states, unloads them in both orders and starts
// again. What each plays must be finite and loud enough. Then a song is exported twice, with somebody playing in between: Ichor must give the same file, to the bit.
// Their editors are opened in a view that belongs to no window: there Ichor 1.1.2 crashed, because this host shows its own JUCE symbols (it must: do not link it with
// -no_exported_symbols). No window, no sound device, nothing is installed.
#include <juce_audio_utils/juce_audio_utils.h>
#import <AudioToolbox/AudioToolbox.h>
#import <Cocoa/Cocoa.h>
#include <cstdio>
#include <objc/runtime.h>

namespace {
int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("  FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
constexpr double kRate = 48000; constexpr int kBlock = 512, kBlocks = 80;
void pump(int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }

struct Loaded { juce::String name; std::unique_ptr<juce::AudioPluginInstance> p; float peak = 0; std::vector<float> out; std::unique_ptr<juce::AudioProcessorEditor> editor; NSView* view = nil; };

// A window would lie on top of somebody's work: rather no test at all.
id noWindow(id, SEL, CGRect, unsigned long, unsigned long, BOOL) { std::printf("FAIL: a window was about to open\n"); std::fflush(stdout); std::_Exit(3); }
void forbidWindows() { method_setImplementation(class_getInstanceMethod(objc_getClass("NSWindow"), sel_registerName("initWithContentRect:styleMask:backing:defer:")), reinterpret_cast<IMP>(noWindow)); }
void open(Loaded& x) {
    static NSView* const all = [[NSView alloc] initWithFrame: NSMakeRect(0, 0, 2400, 1600)];
    x.editor.reset(x.p->createEditorAndMakeActive()); CHECK(x.editor != nullptr, "%s has no editor", x.name.toRawUTF8()); if (x.editor == nullptr) return;
    x.view = [[NSView alloc] initWithFrame: NSMakeRect(0, 0, 1200, 800)]; [all addSubview: x.view]; x.editor->setVisible(true); x.editor->addToDesktop(0, (void*) x.view); pump(30);
}
int colours(Loaded& x) {                                         // in the picture of the editor; one or two mean that nothing was drawn
    if (x.view == nil) return 0;
    NSBitmapImageRep* r = [x.view bitmapImageRepForCachingDisplayInRect: x.view.bounds]; if (r == nil || r.bitmapData == nullptr) return 0; [x.view cacheDisplayInRect: x.view.bounds toBitmapImageRep: r];
    std::set<juce::uint32> c; for (NSInteger y = 0; y < r.pixelsHigh; y += 7) for (NSInteger i = 0; i + 4 < r.bytesPerRow; i += 28) c.insert(*(const juce::uint32*) (r.bitmapData + y * r.bytesPerRow + i) & 0xf0f0f0f0u);
    return (int) c.size();
}
void shut(Loaded& x) { if (x.editor == nullptr) return; x.editor->removeFromDesktop(); x.editor = nullptr; [x.view removeFromSuperview]; [x.view release]; x.view = nil; }

std::unique_ptr<juce::AudioPluginInstance> make(juce::AudioPluginFormat& format, const juce::String& id) {
    juce::OwnedArray<juce::PluginDescription> found; juce::String error; format.findAllTypesForFile(found, id);
    if (found.isEmpty()) { CHECK(false, "no plugin in %s", id.toRawUTF8()); return nullptr; }
    auto p = format.createInstanceFromDescription(*found[0], kRate, kBlock, error); CHECK(p != nullptr, "%s", error.toRawUTF8()); return p;
}
// The system only makes Audio Units it knows. This tells it about one for as long as this program runs, under a code of its own, so that an installed one is never taken by mistake.
juce::String registered(const juce::File& f) {
    static std::map<juce::String, juce::String> known; auto& id = known[f.getFullPathName()]; if (id.isNotEmpty()) return id;
    auto path = f.getFullPathName().toCFString(); auto url = CFURLCreateWithFileSystemPath(nullptr, path, kCFURLPOSIXPathStyle, true); CFRelease(path); auto bundle = CFBundleCreate(nullptr, url); CFRelease(url);
    if (bundle == nullptr || ! CFBundleLoadExecutable(bundle)) { CHECK(false, "cannot load %s", f.getFullPathName().toRawUTF8()); return {}; }
    auto entry = (CFDictionaryRef) CFArrayGetValueAtIndex((CFArrayRef) CFBundleGetValueForInfoDictionaryKey(bundle, CFSTR("AudioComponents")), 0);
    const auto text = [&](CFStringRef key) { return juce::String::fromCFString((CFStringRef) CFDictionaryGetValue(entry, key)); };
    const auto code = [](const juce::String& s) { OSType t = 0; for (int i = 0; i < 4; ++i) t = t << 8 | (OSType) (juce::uint8) s[i]; return t; };
    const auto type = text(CFSTR("type")), mine = "T" + juce::String((int) known.size()).paddedLeft('0', 3);
    auto factory = (AudioComponentFactoryFunction) CFBundleGetFunctionPointerForName(bundle, (CFStringRef) CFDictionaryGetValue(entry, CFSTR("factoryFunction")));
    const AudioComponentDescription d { code(type), code(mine), code("Mbsc"), 0, 0 }; auto name = ("Test: " + f.getFileName()).toCFString();
    CHECK(factory != nullptr && AudioComponentRegister(&d, name, 1, factory) != nullptr, "%s cannot be registered", f.getFileName().toRawUTF8()); CFRelease(name);
    return id = "AudioUnit:" + juce::String(type == "aumu" ? "Synths/" : "Effects/") + type + "," + mine + ",Mbsc";
}
std::unique_ptr<juce::AudioPluginInstance> load(const juce::File& f) {
    static juce::VST3PluginFormat vst3; static juce::AudioUnitPluginFormat au;
    return f.hasFileExtension("component") ? make(au, registered(f)) : make(vst3, f.getFullPathName());
}

void start(Loaded& x, bool offline) { x.p->releaseResources(); x.p->setNonRealtime(offline); x.p->setRateAndBufferSizeDetails(kRate, kBlock); x.p->prepareToPlay(kRate, kBlock); x.peak = 0; x.out.clear(); }
void block(Loaded& x, int k) {
    const int channels = juce::jmax(2, x.p->getTotalNumInputChannels(), x.p->getTotalNumOutputChannels()); juce::AudioBuffer<float> b(channels, kBlock); juce::MidiBuffer m; b.clear();
    if (x.p->acceptsMidi()) { const int step = k % 16; for (int n = 0; n < 4; ++n) { if (step == 0) m.addEvent(juce::MidiMessage::noteOn(1, 36 + 5 * n, 0.9f), n); if (step == 12) m.addEvent(juce::MidiMessage::noteOff(1, 36 + 5 * n), n); } }
    if (x.p->getTotalNumInputChannels() > 0) for (int c = 0; c < channels; ++c) { juce::Random r(k * 7 + c); for (int i = 0; i < kBlock; ++i) b.setSample(c, i, 0.2f * (r.nextFloat() - 0.5f)); }
    x.p->processBlock(b, m); const float peak = b.getMagnitude(0, 0, kBlock); if (! std::isfinite(peak)) x.peak = NAN; else if (std::isfinite(x.peak)) x.peak = juce::jmax(x.peak, peak);
    x.out.insert(x.out.end(), b.getReadPointer(0), b.getReadPointer(0) + kBlock);
}
void sound(Loaded& x, const char* when) { CHECK(std::isfinite(x.peak) && x.peak > 0.01f && x.peak < 8, "%s %s: peak %g", x.name.toRawUTF8(), when, x.peak); }
// What a host's own JUCE does with a plugin's: names, texts, states.
void talk(Loaded& x) {
    juce::String all; for (auto* q : x.p->getParameters()) all << q->getName(64) << q->getText(q->getValue(), 32) << q->getLabel();
    CHECK(all.isNotEmpty(), "%s has no parameter texts", x.name.toRawUTF8());
    juce::MemoryBlock s; x.p->getStateInformation(s); CHECK(s.getSize() > 20, "%s has no state", x.name.toRawUTF8()); x.p->setStateInformation(s.getData(), (int) s.getSize()); pump(10);
}

// Exports, as Vessel makes them: prepared for rendering offline, a few silent blocks with the song standing still, then the song.
struct Song final : juce::AudioPlayHead {
    bool playing = false; double beat = 0;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm(120.0); p.setIsPlaying(playing); p.setPpqPosition(beat); p.setTimeInSamples((juce::int64) std::llround(beat * kRate / 2)); p.setTimeInSeconds(beat / 2); p.setTimeSignature(TimeSignature {}); return p; }
};
void run(Loaded& x, Song& s, double from, int blocks) { x.out.clear(); s.playing = true; for (int k = 0; k < blocks; ++k) { s.beat = from + k * kBlock * 2 / kRate; block(x, k); } s.playing = false; }
double difference(const std::vector<float>& a, const std::vector<float>& b) { double d = 0, e = 0; for (size_t i = 0; i < a.size(); ++i) { const double q = a[i] - (double) b[i]; d += q * q; e += a[i] * (double) a[i]; } return d == 0 ? -300 : 10 * std::log10(d / (e + 1e-20)); }
void exports(const juce::File& f) {
    Song song; Loaded x { f.getFileName(), load(f), 0, {}, {}, nil }; if (x.p == nullptr) return;
    x.p->setPlayHead(&song); start(x, false); run(x, song, 0, kBlocks); const auto heard = x.out; std::vector<float> files[3]; bool told = true;             // the last one without a word about it: some hosts do not say that they render offline
    for (auto& out : files) {
        told = &out != &files[2];
        start(x, false); run(x, song, 3.3, 41); for (int k = 0; k < 7; ++k) block(x, k);                       // somebody plays, and leaves with the keys down
        start(x, told); juce::MidiBuffer none; juce::AudioBuffer<float> b(juce::jmax(2, x.p->getTotalNumInputChannels(), x.p->getTotalNumOutputChannels()), kBlock); for (int k = 0; k < 5; ++k) { b.clear(); x.p->processBlock(b, none); }
        run(x, song, 0, kBlocks); out = x.out; sound(x, "in an export");
    }
    const double same = difference(files[0], files[1]); std::printf("%s: two exports differ by %.1f dB, an export and what was heard by %.1f dB (-300: not at all)\n", x.name.toRawUTF8(), same, difference(heard, files[0]));
    if (x.name.startsWith("Ichor")) CHECK(same == -300 && difference(files[0], files[2]) == -300 && difference(heard, files[0]) < -60, "%s: exports are not repeatable", x.name.toRawUTF8());
    x.p->setPlayHead(nullptr);
}
// The raw list of an Audio Unit begins with the parameters of the stored one, in that order: hosts may go by the place.
int order(const juce::File& unit, const juce::File& list) {
    const auto id = registered(unit); const auto last = id.fromLastOccurrenceOf("/", false, false); const auto four = [&](int from) { OSType t = 0; for (int i = 0; i < 4; ++i) t = t << 8 | (OSType) (juce::uint8) last[from + i]; return t; };
    const AudioComponentDescription d { four(0), four(5), four(10), 0, 0 }; AudioUnit au = nullptr; auto component = AudioComponentFindNext(nullptr, &d); UInt32 size = 0;
    if (component == nullptr || AudioComponentInstanceNew(component, &au) != noErr || AudioUnitGetPropertyInfo(au, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, &size, nullptr) != noErr) { std::printf("FAIL: no Audio Unit\n"); return 1; }
    std::vector<AudioUnitParameterID> ids(size / sizeof(AudioUnitParameterID)); AudioUnitGetProperty(au, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, ids.data(), &size);
    if (list == juce::File()) {             // write the list down instead, from a release
        for (const auto id : ids) { AudioUnitParameterInfo info {}; UInt32 n = sizeof info; AudioUnitGetProperty(au, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global, id, &info, &n); std::printf("%u %s\n", (unsigned) id, juce::String::fromCFString(info.cfNameString).toRawUTF8()); }
        AudioComponentInstanceDispose(au); return 0;
    }
    juce::StringArray want; want.addLines(list.loadFileAsString()); want.removeEmptyStrings(); int moved = 0;
    for (int i = 0; i < want.size(); ++i) {
        AudioUnitParameterInfo info {}; UInt32 n = sizeof info; juce::String have = "nothing";
        if (i < (int) ids.size() && AudioUnitGetProperty(au, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global, ids[(size_t) i], &info, &n) == noErr) have = juce::String((juce::uint32) ids[(size_t) i]) + " " + juce::String::fromCFString(info.cfNameString);
        if (have != want[i] && ++moved <= 5) std::printf("FAIL: place %d is %s, not %s\n", i, have.toRawUTF8(), want[i].toRawUTF8());
    }
    std::printf("%d stored parameters, %d at another place, %d newer ones behind them\n", want.size(), moved, (int) ids.size() - want.size()); AudioComponentInstanceDispose(au); return moved != 0 || want.isEmpty();
}
} // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);                    // so that a crash does not take the last lines with it
    const juce::ScopedJuceInitialiser_GUI juceIsHere; forbidWindows(); juce::Array<juce::File> files;
    if (argc == 3 && juce::String(argv[1]) == "--order") return order(juce::File(juce::String::fromUTF8(argv[2])), {});
    if (argc == 4 && juce::String(argv[1]) == "--order") return order(juce::File(juce::String::fromUTF8(argv[2])), juce::File(juce::String::fromUTF8(argv[3])));
    for (int i = 1; i < argc; ++i) files.add(juce::File(juce::String::fromUTF8(argv[i])));
    if (files.isEmpty()) { std::printf("plugin_family PLUGIN...\n"); return 2; }
    for (const bool backwards : { false, true }) for (const bool offline : { false, true }) for (int round = 0; round < 2; ++round) {
        std::printf("%s, %s, round %d:", backwards ? "backwards" : "as given", offline ? "offline" : "live", round + 1);
        std::vector<Loaded> all;
        for (int i = 0; i < files.size(); ++i) { const auto& f = files[backwards ? files.size() - 1 - i : i]; Loaded x { f.getFileName(), load(f), 0, {}, {}, nil }; if (x.p == nullptr) return 1; std::printf(" %s", x.name.toRawUTF8()); all.push_back(std::move(x)); }
        std::printf("\n"); pump(50);
        for (auto& x : all) { talk(x); start(x, offline); }
        for (auto& x : all) open(x);
        for (int k = 0; k < kBlocks; ++k) for (auto& x : all) block(x, k);
        for (auto& x : all) sound(x, "together");
        pump(40); for (auto& x : all) CHECK(colours(x) > 8, "%s draws nothing", x.name.toRawUTF8());
        for (auto& x : all) talk(x);
        if (round == 0) std::reverse(all.begin(), all.end());    // unload in both orders
        while (! all.empty()) { shut(all.back()); all.pop_back(); pump(10); for (auto& x : all) { x.peak = 0; for (int k = 0; k < 16; ++k) block(x, k); sound(x, "after another one was removed"); } }
    }
    for (const auto& f : files) exports(f);
    pump(100); std::printf("%d faults\n", fails); return fails != 0;
}
