#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace ek
{

/** The player's plugins: which folders to look in, and what has been found there. One for the whole
    program, through juce::SharedResourcePointer. Message thread, apart from its own.

    Each file is looked at by a program of its own, as plugins may crash even then. It is only done
    again when the file has changed. */
class PluginList final : public juce::ChangeBroadcaster, private juce::Thread, private juce::AsyncUpdater
{
public:
    PluginList();
    ~PluginList() override;

    static juce::File settings; // where all this is kept. Nowhere if it isn't set before the first is made.

    const juce::StringArray& folders() const noexcept { return places; }
    void setFolders (juce::StringArray); // the first has priority where a plugin is in two. Looks there at once.
    static juce::StringArray usualFolders (const juce::StringArray& formats = {}); // of those formats, or all
    static juce::StringArray formatNames();

    struct File
    {
        juce::String format, path;
        juce::int64 changed = 0;
        std::vector<juce::PluginDescription> plugins; // none if it doesn't work
    };
    const std::vector<File>& files() const noexcept { return found; }
    std::vector<juce::PluginDescription> instruments() const;
    std::vector<juce::PluginDescription> effects() const;

    /** Looks for new and changed ones in the background. Tells its listeners about progress and at the end. */
    void scan (bool alsoFaulty = false);
    bool isScanning() const noexcept { return busy; }
    juce::String scanned() const; // which is being looked at

    /** The same plugin here, wherever it is. Null if it isn't in any of the folders: a song must not be
        able to start just any program. */
    const juce::PluginDescription* find (const juce::PluginDescription&) const;
    const juce::PluginDescription* find (const juce::String& identifier) const;
    static juce::String identify (const juce::PluginDescription& d) { return d.createIdentifierString(); }

    static int patience; // seconds for each file
    static inline std::atomic<int> looks { 0 }; // files opened to see what is in them, so far: for tests

private:
    void run() override;
    void handleAsyncUpdate() override;
    File look (const juce::String& format, const juce::String& path, juce::int64 changed);
    void load();
    void save() const;

    juce::StringArray places;
    std::vector<File> found;
    bool busy = false, isWantedAgain = false, wantsFaulty = false;

    juce::CriticalSection lock;
    juce::String looking;
    juce::StringArray placesToScan; // before it starts
    std::vector<File> known, result;
    bool isDone = false;
};

} // namespace ek
