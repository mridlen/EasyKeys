#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <memory>

namespace ek
{

/** A real amplifier or pedal, captured by a neural network and shared as a .nam file (Neural Amp Modeler). It plays
    one side; what it was captured at and what the sound card runs at may differ. */
class Capture
{
public:
    ~Capture();

    /** Reads one of the player's captures, ready to play. Null with a reason if that can't be. Message thread. */
    static std::shared_ptr<Capture> open (const juce::String& file, double sampleRate, int maxBlock, juce::String& problem);

    /** Copies a file among the player's captures, once it has been seen to work, and gives the name of the copy. */
    static juce::Result import (const juce::File&, juce::String& name);
    static juce::File folder();
    static juce::String nameOf (const juce::String& file); // as it was called

    /** Whether the loudspeaker is in it as well, as far as its maker says. */
    bool hasCabinet = false;

    /** Whether it was opened for this sample rate. */
    bool isFor (double sampleRate) const noexcept { return sampleRate == openedAt; }

    /** In place, and nothing is allocated. Audio thread. */
    void process (float* x, int n) noexcept;

private:
    struct Engine;
    explicit Capture (std::unique_ptr<Engine>);
    void play (float* x, int n);
    static std::unique_ptr<Engine> read (const juce::File&, bool& hasCabinet, juce::String& problem);
    std::unique_ptr<Engine> engine;
    double openedAt = 0.0;
};

} // namespace ek
