#pragma once

#include "Keysplit.h"

namespace ek
{

/** One setup within a song, such as its verse or its solo. */
class Layout final
{
public:
    juce::String name; // message thread only
    Keysplit keysplit;

private:
    friend class Song;

    std::atomic<bool> retiring { false };

    // Audio thread
    bool awake = false;
    int quietFor = 0;
    juce::MidiBuffer midi;
};

/** Layouts to step through while performing.

    Every layout is loaded and ready, so switching is immediate. Keys that are down when it
    happens keep the sound they were played with until they are let go, and echoes ring out.
    A layout that has gone silent costs nothing until it is needed again. */
class Song final
{
public:
    static constexpr int maxLayouts = 16;

    Song();

    juce::String name; // empty until it has been saved. Message thread only.

    const std::vector<Layout*>& layouts() const noexcept { return order; }

    /** The layout on show. A keyboard can switch layouts by itself, on the audio thread; that
        is only seen here after sync(), so this never changes in the middle of something. */
    Layout& current() const noexcept { return *shown; }
    int indexOf (const Layout&) const;
    bool sync(); // true if the keyboard has switched. Call often; also frees what has faded out.

    void select (Layout&);

    /** Goes after the current layout, but doesn't select it. Null when the song is full. */
    Layout* addLayout (const Layout* toCopy = nullptr);
    void removeLayout (Layout&); // the last one stays
    void moveLayout (Layout&, int newIndex);

    /** Clears the buffer and fills it with the mix. MIDI program changes pick a layout by its
        position. Audio thread. */
    void render (juce::AudioBuffer<float>&, const juce::MidiBuffer&);
    void prepare (double sampleRate, int maxBlock);
    void stopped();

    std::unique_ptr<juce::XmlElement> saveState() const;
    /** Also reads a lone keysplit or chain, as earlier versions saved. Returns false, having
        changed nothing, if any of it can't be read. */
    bool loadState (const juce::XmlElement&, int layoutToSelect = 0);
    void clear(); // back to one layout with the default sound

private:
    std::unique_ptr<Layout> make (const juce::XmlElement* keysplitState) const;
    Layout& publish (std::unique_ptr<Layout>);
    void replaceAll (std::vector<std::unique_ptr<Layout>>, int toSelect);
    void freeRetired();
    juce::String unusedName() const;
    void activate (Layout&, int samplePosition);

    // The audio thread clears the visible pointer of a retiring layout once it has rung out.
    // After that it never looks at it again, and the message thread deletes it.
    static constexpr int numSlots = maxLayouts * 4;
    std::array<std::unique_ptr<Layout>, numSlots> owned;
    std::array<std::atomic<Layout*>, numSlots> visible {};

    // Held for a few instructions at a time. The audio thread only ever tries it, when a
    // program change arrives, and tries again in the next block if that fails.
    juce::SpinLock orderLock;
    std::vector<Layout*> order;
    std::atomic<Layout*> active { nullptr };
    Layout* shown = nullptr;

    // Audio thread
    Layout* playing = nullptr;
    int pendingProgram = -1;
    std::array<int, 128> controllers; // as last sent, on any channel; -1 if never
    int bend = 8192;

    double rate = 0.0;
    int block = 0;
    std::atomic<bool> running { false };
};

} // namespace ek
