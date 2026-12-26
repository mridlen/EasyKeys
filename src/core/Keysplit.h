#pragma once

#include "Chain.h"
#include "../instruments/VocoderModule.h"

namespace ek
{

/** A chain with a place on the keyboard and a channel in the mixer.

    It is a Module so that its settings are ordinary parameters, which gives it the same
    controls, saving and thread safety as everything else. */
class Part final : public Module
{
public:
    Part();

    Chain chain;

    // Which library sound is in here. Message thread only.
    juce::String soundName, soundCategory, cleanState;

    /** Parts with the same link are one sound in several places on the keyboard. The first of them
        (see Keysplit::relink) holds the instrument and plays it; each of the others is another range
        of keys for it, with its own keys, octave and semitones, whose notes go to that one
        instrument, so glide, legato and the arpeggiator carry on across ranges. Level, pan, mute and
        solo are the first one's. Empty for none. Message thread only. */
    juce::String link;
    bool isLinked() const { return link.isNotEmpty(); }

    /** The colour it is drawn in, for good once parts have been moved (see Keysplit::colourOf), so that
        a sound keeps its colour wherever it goes. -1 until then. Message thread only. */
    int colour = -1;
    /** For another range of a linked sound, the part that plays it. Null for any other. */
    Part* host() const noexcept { return into.load(); }
    bool isRange() const noexcept { return host() != nullptr; }
    /** The part whose chain makes this one's sound: itself, or its host. */
    Part& soundPart() noexcept { return isRange() ? *host() : *this; }
    const Part& soundPart() const noexcept { return isRange() ? *host() : *this; }
    /** The chain that makes this part's sound, to be shown and edited. */
    Chain& sound() noexcept { return soundPart().chain; }
    void markClean()      { cleanState = chain.saveState()->toString(); }
    bool isEdited() const { return isRange() ? host()->isEdited() : chain.saveState()->toString() != cleanState; }

    int lowKey() const      { return (int) low->natural(); }
    int highKey() const     { return (int) high->natural(); }
    bool covers (int key) const { return key >= lowKey() && key <= highKey(); }

    /** What it plays from: any keyboard, or one of those numbered (see keyboards::count); any MIDI
        channel, or one. The screen and the DAW play every part that listens to their channel. */
    int keyboard() const noexcept { return fromKeyboard->choiceIndex(); } // 0 for any
    int channel() const noexcept  { return fromChannel->choiceIndex(); }  // 0 for any
    /** Nothing that is played reaches it: it is left to its sequencer, except while that records. */
    bool isDeaf() const noexcept { return noKeyboard->isOn(); }
    bool hears (int fromKeyboard, const juce::MidiMessage&) const noexcept;
    /** Whether a controller says where something is, so that it can be told again later: not a command (120 and up), nor one that
        only means something in the order it came in, data entry (6, 38, 96, 97) for a number that was chosen (98 to 101). */
    static constexpr bool isPosition (int controller) noexcept
    {
        return controller >= 0 && controller < 96 ? controller != 6 && controller != 38 : controller > 101 && controller < 120;
    }
    /** Accepts the two ends in either order. */
    void setRange (int a, int b);

    float takePeak() { return peak.exchange (0.0f); }
    bool isAsleep() const { return asleep; } // audio thread, or while there is none
    bool isCatchingUp() const { return behind > 0; } // the same: asleep, but the wheels have just moved

    std::vector<Page> panel() override { return {}; }
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    using AudioProcessor::processBlock;

protected:
    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;

private:
    friend class Keysplit;
    friend struct PartJob;

    // free -> live on the message thread, live -> retiring on the message thread, and
    // retiring -> free on the audio thread once the part has faded out.
    enum class State { free, live, retiring };
    std::atomic<State> state { State::free };
    std::atomic<bool> silenceFirst { false };
    std::atomic<Part*> into { nullptr }; // see host()
    juce::MidiBuffer fromRanges; // what its other ranges sent it in this block, for a host. Audio thread.
    int heldInRanges = 0;        // keys held down in its other ranges, for a host. Audio thread.

    /** Makes the sound, but doesn't mix it. Different parts may do so on different threads at
        the same time. Returns false if the part has gone, and may not be touched any more. */
    bool make (int samples, const juce::MidiBuffer&, const VoiceFeed&, bool soloElsewhere);
    float mixInto (juce::AudioBuffer<float>& out) const; // what it made. Returns the peak.
    bool isKeyHeld() const { return numHeld + heldInRanges > 0 || (! asleep && chain.isBusy()); } // or as good as
    void route (const juce::MidiBuffer&);
    void forgetKeys();
    bool staysAsleep (juce::uint64 stamp, const VoiceFeed&, int samples);
    void catchUp (int samples); // plays on unheard, as the wheels have moved
    void rest(); // falls asleep at once

    // Most sounds of a large keysplit are silent most of the time. They sleep then, which costs
    // next to nothing, until one of their keys is struck or a setting is changed.
    struct Moved { juce::int8 channel = 0; int value = 0; }; // channel 0 if it hasn't
    std::array<Moved, 120> given; // what the sound was last told, so that it isn't told the same again
    Moved givenBend;
    juce::uint64 givenStamp = 0;
    void forgetGiven() noexcept;
    bool isNews (const juce::MidiMessage&) noexcept; // and notes it down
    juce::MidiBuffer caughtUp;
    int behind = 0; // samples to play on unheard, asleep, until the wheels have glided to where they are
    bool asleep = false, wasHeard = false, pedalDown = false;
    juce::uint64 seen = 0;
    int quietFor = 0;

    Param *low, *high, *octave, *semitones, *level, *pan, *mute, *solo, *pedal, *fromKeyboard, *fromChannel, *noKeyboard;

    // For each key that is down, the note it started, so that the same note is ended even
    // if the range or the transposition has been changed in between. -1 when up.
    std::array<std::array<juce::int8, 128>, 16> sounding;
    std::array<std::array<juce::int8, 128>, 16> soundingFrom; // the keyboard it was struck on, 0 for none in particular
    int numHeld = 0;
    bool pedalWasOn = true, wasDeaf = false;

    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer routed;
    juce::SmoothedValue<float> left, right;
    float made = 0.0f; // its peak in this block
    std::atomic<float> peak { 0.0f };
};

/** A part that is to make its sound for this block. */
struct PartJob
{
    Part* part = nullptr; // null when it has gone
    const juce::MidiBuffer* midi = nullptr;
    const VoiceFeed* voices = nullptr;
    int samples = 0;
    bool soloElsewhere = false;
    void run();
};

/** One or more parts, split across the keyboard, layered on the same keys, or both. */
class Keysplit
{
public:
    static constexpr int maxParts = 64, maxJobs = maxParts * 2;

    Keysplit();

    juce::String name; // empty until it has been saved. Message thread only.

    const std::vector<Part*>& parts() const noexcept { return playing; }

    /** To draw them by: parts that don't overlap share a row. Gives the row of each, from 0. */
    std::vector<int> rows() const;
    static std::vector<int> rowsFor (const std::vector<juce::Range<int>>& keys); // the end is the first key beyond

    /** Returns null when there are already as many parts as fit. */
    Part* addPart();
    void removePart (Part&); // the last one stays

    /** Divides a part's range in two. The new part gets the named side. */
    Part* split (Part&, bool newPartOnLeft);

    /** Shares out a part's keys among this many copies of it, itself included. False if it has
        too few keys or there is no room. */
    bool divide (Part&, int pieces);

    /** Another range of keys for the part's sound, on the keys to the right of it (see Part::link).
        Null if there is no room or it has only one key. */
    Part* addLinked (Part&);
    /** Makes it an ordinary part again, with a sound of its own: a copy of the one it played. */
    void unlink (Part&);
    /** Whether a sound is played from the keyboard, in any of its ranges, or left to its sequencer; and to change that for all
        of them, which leaves it the keyboard and channel it had. Message thread. */
    bool playsFromKeyboard (const Part&) const;
    void playFromKeyboard (const Part&, bool);
    std::vector<Part*> linkedTo (const Part&) const; // the others, not itself

    /** Moves a part to another place among the parts, which changes nothing but their order. A linked
        sound's ranges go together, in their order. `place` counts among the parts that don't move,
        from 0, so it is also the place where the first of those that move ends up. Every part keeps
        the colour it had. Returns false if nothing moved. */
    bool movePart (Part&, int place);
    /** The parts that move with it: itself, and the other ranges of its sound, in their order. */
    std::vector<Part*> movesWith (const Part&) const;

    /** Gives the other ranges of each linked sound its name. Message thread, often. Returns true if
        a name changed. */
    bool syncLinks();

    /** The colour a part is drawn in (see theme::part): its own once parts have been moved, or else
        its place among the parts. Its host's for another range of a linked sound, so that they look alike. */
    static int colourOf (const std::vector<Part*>& parts, const Part&);

    /** The most sounds that any one key plays. */
    int deepestLayer() const;

    /** Clears the buffer and fills it with the mix. Audio thread. */
    void render (juce::AudioBuffer<float>&, const juce::MidiBuffer&);

    /** Adds the mix to what is in the buffer. Returns the peak of the loudest part. */
    float renderAdding (juce::AudioBuffer<float>&, const juce::MidiBuffer&, const VoiceFeed& = {});

    /** The same in steps: list what is to be done, run those jobs in any order and on any
        thread, then mix. */
    int gather (PartJob* to, int samples, const juce::MidiBuffer&, const VoiceFeed&); // at most maxJobs; returns how many
    static float mix (const PartJob*, int count, juce::AudioBuffer<float>&);
    bool isKeyHeld() const; // or a sound goes on by itself. Audio thread.
    void endLoops(); // because they can no longer be stopped by hand

    /** Runs silently for a moment, so that every fade and glide has arrived by the first
        note. Only while the audio thread can't see this. */
    void settle();

    void prepare (double sampleRate, int maxBlock);
    void stopped();

    std::unique_ptr<juce::XmlElement> saveState() const;
    bool loadState (const juce::XmlElement&); // also reads a lone chain, as saved by 0.1

private:
    // Parts are created when first needed and then kept for reuse, never deleted, so the
    // audio thread and open panels can't be left holding one that is gone. The spares let
    // a part be added while others are still fading out.
    static constexpr int poolSize = maxJobs;
    std::array<std::unique_ptr<Part>, poolSize> pool;
    std::array<std::atomic<Part*>, poolSize> visible {}; // what the audio thread looks at
    std::vector<Part*> playing;
    void relink(); // sets each part's host from the links, after they or the order of parts change
    void detach (Part&, bool keepsSound); // takes it out of its link, if it is in one
    void pinColours(); // gives every part the colour it is drawn in now, to keep

    double rate = 0.0;
    int block = 0;
    std::atomic<bool> running { false };
};

} // namespace ek
