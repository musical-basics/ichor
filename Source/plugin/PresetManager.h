#pragma once
#include "core/Patch.h"
#include <functional>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

class IchorProcessor;

// User-wide settings shared by every instance (chosen layout, favourites, zoom).
struct Settings {
    Settings();
    juce::PropertiesFile& file() { return *props; }
private:
    std::unique_ptr<juce::PropertiesFile> props;
};

struct PresetInfo {
    juce::String name, category, author, description;
    bool factory = true;
    juce::File file;                 // user presets only
    std::string text;                // factory presets only
    juce::String key() const { return (factory ? "f:" : "u:") + category + "/" + name; }
};

// Fires when the list, current preset or favourites change. For the message thread, except stateRestored.
class PresetManager : public juce::ChangeBroadcaster, private juce::AsyncUpdater {
public:
    explicit PresetManager(IchorProcessor&);

    const std::vector<PresetInfo>& all() const { return list; }      // factory first, by category then name; then user
    int current() const { return currentIndex; }                     // -1 when the state came from the host or Init
    juce::String currentName() const { return shownName; }
    bool isEdited() const;                                           // differs from the loaded preset
    void load(int index);
    void step(int delta);                                            // previous/next, wraps
    void loadInit();
    juce::Result saveUser(const juce::String& name, const juce::String& category, bool overwrite = false);   // fails with a message if the name exists
    juce::Result deleteUser(int index);                              // moves the file to the Trash
    void rescan();
    bool isFavourite(int index) const;
    void setFavourite(int index, bool);
    static juce::File userFolder();                                  // ~/Library/Audio/Presets/Musicalbasics/Ichor

    void stateRestored(const juce::String& name);                    // called by the processor after a host restore, on any thread

private:
    void handleAsyncUpdate() override;                               // takes over what stateRestored left
    IchorProcessor& proc;
    std::vector<PresetInfo> list;
    int currentIndex = -1;
    juce::String shownName { "Init" };
    std::string loadedText;
    juce::CriticalSection restoredLock;                              // guards the next two
    juce::String restoredName;
    std::string restoredText;
    juce::SharedResourcePointer<Settings> settings;
};
