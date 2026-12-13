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
    void markClean()      { cleanState = chain.saveState()->toString(); }
    bool isEdited() const { return chain.saveState()->toString() != cleanState; }

    int lowKey() const      { return (int) low->natural(); }
    int highKey() const     { return (int) high->natural(); }
    bool covers (int key) const { return key >= lowKey() && key <= highKey(); }
    /** Accepts the two ends in either order. */
    void setRange (int a, int b);

    float takePeak() { return peak.exchange (0.0f); }

    std::vector<Page> panel() override { return {}; }
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    using AudioProcessor::processBlock;

protected:
    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;

private:
    friend class Keysplit;

    // free -> live on the message thread, live -> retiring on the message thread, and
    // retiring -> free on the audio thread once the part has faded out.
    enum class State { free, live, retiring };
    std::atomic<State> state { State::free };
    std::atomic<bool> silenceFirst { false };

    float renderAdding (juce::AudioBuffer<float>& out, const juce::MidiBuffer&, const VoiceFeed&, bool soloElsewhere); // returns the peak
    bool isKeyHeld() const;
    void route (const juce::MidiBuffer&);

    Param *low, *high, *octave, *semitones, *level, *pan, *mute, *solo, *pedal;

    // For each key that is down, the note it started, so that the same note is ended even
    // if the range or the transposition has been changed in between. -1 when up.
    std::array<std::array<juce::int8, 128>, 16> sounding;
    bool pedalWasOn = true;

    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer routed;
    juce::SmoothedValue<float> left, right;
    std::atomic<float> peak { 0.0f };
};

/** One or more parts, split across the keyboard, layered on the same keys, or both. */
class Keysplit
{
public:
    static constexpr int maxParts = 8;

    Keysplit();

    juce::String name; // empty until it has been saved. Message thread only.

    const std::vector<Part*>& parts() const noexcept { return playing; }

    /** Returns null when there are already as many parts as fit. */
    Part* addPart();
    void removePart (Part&); // the last one stays

    /** Divides a part's range in two. The new part gets the named side. */
    Part* split (Part&, bool newPartOnLeft);

    /** Clears the buffer and fills it with the mix. Audio thread. */
    void render (juce::AudioBuffer<float>&, const juce::MidiBuffer&);

    /** Adds the mix to what is in the buffer. Returns the peak of the loudest part. */
    float renderAdding (juce::AudioBuffer<float>&, const juce::MidiBuffer&, const VoiceFeed& = {});
    bool isKeyHeld() const; // audio thread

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
    static constexpr int poolSize = maxParts * 2;
    std::array<std::unique_ptr<Part>, poolSize> pool;
    std::array<std::atomic<Part*>, poolSize> visible {}; // what the audio thread looks at
    std::vector<Part*> playing;

    double rate = 0.0;
    int block = 0;
    std::atomic<bool> running { false };
};

} // namespace ek
