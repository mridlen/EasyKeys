#pragma once

#include "../core/Module.h"

namespace ek
{
struct OwnSample;

/** Plays the player's own recordings, one for each key. */
class PlayerModule final : public Module, private juce::AsyncUpdater
{
public:
    PlayerModule();
    ~PlayerModule() override;

    enum Mode { toTheEnd, whileHeld, loopWhileHeld, loopOnOff };

    /** What one key plays and how. Made when first needed and then kept, as the audio thread may be looking. */
    struct Key
    {
        Key();
        Param level, pan, tune, fade, mode, group;
        std::vector<Param*> params() { return { &level, &pan, &tune, &fade, &mode, &group }; }
        juce::String file; // in the folder of copies. Empty for none. Message thread.
        std::atomic<const OwnSample*> sample { nullptr }; // also null when its file is missing
    };

    /** Null for a key that never had anything. Message thread, as everything up to the next gap. */
    Key* key (int note) const { return juce::isPositiveAndBelow (note, 128) ? keys[(size_t) note].load() : nullptr; }
    bool isUsed (int note) const { const auto* k = key (note); return k != nullptr && k->file.isNotEmpty(); }
    juce::String nameOf (int note) const;
    std::vector<Param*> extraParams() const override; // of the keys in use
    void remove (int note);
    void move (int from, int to); // with its settings. What was there goes the other way.
    void copy (int from, int to);
    void clear();

    /** Copies files into EasyKeys' own folder, in the background. The first goes on this key, the others on
        the free keys above it. */
    void import (const juce::Array<juce::File>&, int note);
    bool isImporting() const;
    static bool canRead (const juce::File&); // by its name; also true for folders
    void strike (int note) { struck = note; touched(); } // plays it once, to hear what it is
    void hush (int note) { struck = note + 128; touched(); }
    bool isUnheard = false; // while a sound that wakes up catches up, which is no time to strike a key. Audio thread.

    std::vector<Page> panel() override { return { { "Sound", {} } }; } // has a panel of its own
    juce::String status() const override;
    bool isBusy() const noexcept override { return playing.load (std::memory_order_relaxed) > 0; }

    void endLoops() { loopsEnd = true; } // and whatever else goes on by itself, because nobody will be able to
    bool isLit (int note) const { return lit[(size_t) note].load (std::memory_order_relaxed); }
    int takeLastPlayed() { return lastPlayed.exchange (-1); }

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

protected:
    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;

private:
    Key& provide (int note);
    void put (int note, const juce::String& file);
    void handleAsyncUpdate() override;

    struct Engine;
    struct Importer;
    std::unique_ptr<Engine> engine;
    std::array<std::unique_ptr<Key>, 128> owned;
    std::array<std::atomic<Key*>, 128> keys {};
    std::unique_ptr<Importer> importer;
    juce::String problem; // with the last import
    std::atomic<int> playing { 0 }, struck { -1 }, lastPlayed { -1 };
    std::atomic<bool> loopsEnd { false };
    std::array<std::atomic<bool>, 128> lit {};
    Param *touch, *volume;
};

} // namespace ek
