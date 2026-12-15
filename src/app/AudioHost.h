#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "../core/Song.h"
#include "../core/Urgency.h"
#include "../core/Recorder.h"
#include "../core/MidiClock.h"

namespace ek
{

/** Connects the song to the sound card and to MIDI keyboards. */
class AudioHost final : private juce::AudioIODeviceCallback,
                        private juce::MidiInputCallback
{
public:
    explicit AudioHost (Song&);
    ~AudioHost() override;

    /** Opens the saved device, or the system default at a low-latency buffer size.
        Returns an error message, or an empty string. */
    juce::String start (const juce::XmlElement* savedDevice);

    /** Opens the sound card's inputs if they aren't open yet, which interrupts the sound for
        a moment. Until this is called no microphone is touched. Returns an error message, or
        an empty string. */
    juce::String useInputs();
    static constexpr int maxChannelsIn = 8;

    juce::AudioDeviceManager devices;
    juce::MidiKeyboardState keyboard; // on-screen keys, also lit by MIDI

    Param mainVolume; // for every song
    Recorder recorder; // what is heard, after the main volume and without the click
    MidiClock clock;
    static float positionOf (float gain) { return std::pow (gain, 0.6f); } // on its slider

    /** Sliders, knobs and buttons moved on the keyboard since this was last called, in order. Message thread. */
    struct Moved { int code; float value; };
    std::vector<Moved> takeMoved();
    void noteMoved (const juce::MidiMessage&); // any thread but the audio thread
    void receive (const juce::MidiMessage&);   // from the player's keyboard, as it arrives; not the audio thread
    bool hasQueued(); // MIDI that the next block will hear: for the tests

    void sendPitchBend (float minusOneToOne);
    void sendModWheel (float zeroToOne);
    void panic();

    // Read by the UI
    std::atomic<float> pitchBend { 0.0f }, modWheel { 0.0f };
    std::atomic<bool> sustain { false };

    /** Set while a button or switch follows the sustain pedal: then it doesn't sustain. Only what comes
        from the player's keyboard is held back, so the sustain button on screen still works. */
    std::atomic<bool> pedalIsSwitch { false };
    void usePedalAsSwitch (bool); // and lets go of what it held, as it won't be told when the pedal comes up
    std::atomic<int> midiCount { 0 };
    std::atomic<int> lastNote { -1 }; // most recent key pressed; the reader sets it back to -1
    float takePeak (int channel) { return peaks[channel].exchange (0.0f); }
    juce::StringArray connectedKeyboards() const;
    double latencyMs() const;
    double throughLatencyMs() const; // from an input to the speakers

private:
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void openAllKeyboards();
    void track (const juce::MidiMessage&);
    void send (juce::MidiMessage);

    Song& song;
    Crew crew;
    Urgency urgency;
    std::atomic<int> audioThread { -1 }; // -1 until it has signed up for urgency
    juce::MidiMessageCollector collector;
    juce::CriticalSection movedLock;
    std::vector<Moved> moved;
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    juce::SmoothedValue<float> gain;
    juce::AudioBuffer<float> clicks, recorded;
    float limiterGain = 1.0f, recordLimiterGain = 1.0f, limiterRelease = 0.0f;
    std::atomic<bool> panicRequested { false };
    std::atomic<float> peaks[2] {};
    double outputMs = 0.0, rateHz = 48000.0; // from a block to the speakers
    juce::MidiDeviceListConnection hotplug;
};

} // namespace ek
