#include "PluginProcessor.h"
#include <IchorPresets.h>

using namespace ichor;

Settings::Settings() {
    juce::PropertiesFile::Options o;
    o.applicationName = "Ichor"; o.filenameSuffix = "settings"; o.folderName = "Ichor";
    o.osxLibrarySubFolder = "Application Support"; o.millisecondsBeforeSaving = 300;
    props = std::make_unique<juce::PropertiesFile>(o);
}

static int categoryRank(const juce::String& c) {
    const auto& n = categoryNames();
    return (int) (std::find(n.begin(), n.end(), c.toStdString()) - n.begin());
}
static bool byCategoryThenName(const PresetInfo& a, const PresetInfo& b) {
    const int x = categoryRank(a.category), y = categoryRank(b.category);
    return x != y ? x < y : a.name.compareNatural(b.name) < 0;
}

// Only the metadata lines; a full parse of every preset at startup would be wasteful.
static PresetInfo readInfo(const char* text, size_t size) {
    PresetInfo i;
    for (auto& line : juce::StringArray::fromLines(juce::String::fromUTF8(text, (int) size))) {
        const auto k = line.upToFirstOccurrenceOf("=", false, false).trim(), v = line.fromFirstOccurrenceOf("=", false, false).trim();
        if (k == "name") i.name = v; else if (k == "category") i.category = v; else if (k == "author") i.author = v; else if (k == "desc") i.description = v;
    }
    return i;
}

PresetManager::PresetManager(IchorProcessor& p) : proc(p) { rescan(); }

juce::File PresetManager::userFolder() {
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Audio/Presets/Musicalbasics/Ichor");
}

void PresetManager::rescan() {
    const auto currentKey = juce::isPositiveAndBelow(currentIndex, (int) list.size()) ? list[(size_t) currentIndex].key() : juce::String();
    std::vector<PresetInfo> factory, user;
    for (int i = 0; i < IchorPresets::namedResourceListSize; ++i) {
        if (! juce::String(IchorPresets::originalFilenames[i]).endsWith(".ichor")) continue;
        int size = 0;
        const char* d = IchorPresets::getNamedResource(IchorPresets::namedResourceList[i], size);
        auto info = readInfo(d, (size_t) size); info.text.assign(d, (size_t) size); info.factory = true;
        factory.push_back(std::move(info));
    }
    for (const auto& f : userFolder().findChildFiles(juce::File::findFiles, true, "*.ichor")) {
        const auto t = f.loadFileAsString().toStdString();
        auto info = readInfo(t.data(), t.size()); info.factory = false; info.file = f;
        if (info.name.isEmpty()) info.name = f.getFileNameWithoutExtension();
        user.push_back(std::move(info));
    }
    std::sort(factory.begin(), factory.end(), byCategoryThenName);
    std::sort(user.begin(), user.end(), byCategoryThenName);
    list = std::move(factory);
    list.insert(list.end(), user.begin(), user.end());
    currentIndex = -1;
    for (int i = 0; i < (int) list.size(); ++i) if (currentKey.isNotEmpty() && list[(size_t) i].key() == currentKey) currentIndex = i;
    sendChangeMessage();
}

void PresetManager::load(int index) {
    if (! juce::isPositiveAndBelow(index, (int) list.size())) return;
    const auto& i = list[(size_t) index];
    cancelPendingUpdate();                                // this sound replaces one the host restored a moment ago
    Patch p;
    p.fromText(i.factory ? i.text : i.file.loadFileAsString().toStdString());
    proc.apply(p);
    currentIndex = index; shownName = i.name;
    loadedText = proc.capture().toText();
    sendChangeMessage();
}
void PresetManager::step(int delta) {
    const int n = (int) list.size();
    if (n > 0) load(currentIndex < 0 ? (delta > 0 ? 0 : n - 1) : ((currentIndex + delta) % n + n) % n);
}
void PresetManager::loadInit() {
    cancelPendingUpdate();
    proc.apply(Patch());
    currentIndex = -1; shownName = "Init"; loadedText = proc.capture().toText();
    sendChangeMessage();
}
bool PresetManager::isEdited() const { return ! loadedText.empty() && proc.capture().toText() != loadedText; }

juce::Result PresetManager::saveUser(const juce::String& rawName, const juce::String& category, bool overwrite) {
    const auto name = rawName.trim(), fileName = juce::File::createLegalFileName(name);
    if (fileName.isEmpty()) return juce::Result::fail("Give the preset a name first.");
    const auto file = userFolder().getChildFile(fileName + ".ichor");
    if (file.existsAsFile() && ! overwrite) return juce::Result::fail("\"" + name + "\" already exists.");
    if (const auto r = userFolder().createDirectory(); r.failed()) return r;
    auto p = proc.capture();
    p.name = name.toStdString(); p.category = category.toStdString();
    if (p.author.empty() || p.author == "Ichor Factory") p.author = juce::SystemStats::getFullUserName().toStdString();
    if (! file.replaceWithText(juce::String::fromUTF8(p.toText().c_str()), false, false, "\n")) return juce::Result::fail("Could not write " + file.getFullPathName());
    rescan();
    for (int i = 0; i < (int) list.size(); ++i) if (! list[(size_t) i].factory && list[(size_t) i].file == file) load(i);
    return juce::Result::ok();
}
juce::Result PresetManager::deleteUser(int index) {
    if (! juce::isPositiveAndBelow(index, (int) list.size()) || list[(size_t) index].factory) return juce::Result::fail("Factory presets can't be deleted.");
    if (! list[(size_t) index].file.moveToTrash()) return juce::Result::fail("Could not move the preset to the Trash.");
    rescan();
    return juce::Result::ok();
}

bool PresetManager::isFavourite(int index) const {
    return juce::StringArray::fromLines(settings->file().getValue("favourites")).contains(list[(size_t) index].key());
}
void PresetManager::setFavourite(int index, bool f) {
    auto s = juce::StringArray::fromLines(settings->file().getValue("favourites"));
    s.removeEmptyStrings();
    if (f) s.addIfNotAlreadyThere(list[(size_t) index].key()); else s.removeString(list[(size_t) index].key());
    settings->file().setValue("favourites", s.joinIntoString("\n"));
    sendChangeMessage();
}

void PresetManager::stateRestored(const juce::String& name) {
    auto text = proc.capture().toText();
    { const juce::ScopedLock l(restoredLock); restoredName = name; restoredText = std::move(text); }
    triggerAsyncUpdate();
    if (juce::MessageManager::existsAndIsCurrentThread()) handleUpdateNowIfNeeded();
}
void PresetManager::handleAsyncUpdate() {
    { const juce::ScopedLock l(restoredLock); shownName = restoredName; loadedText = restoredText; }
    currentIndex = -1;
    for (int i = 0; i < (int) list.size(); ++i) if (list[(size_t) i].name == shownName) { currentIndex = i; break; }
    sendChangeMessage();
}
