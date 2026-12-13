#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "../core/Keysplit.h"

namespace ek
{

/** Connects the keysplit to the sound card and to MIDI keyboards. */
class AudioHost final : private juce::AudioIODeviceCallback,
                        private juce::MidiInputCallback
{
public:
    explicit AudioHost (Keysplit&);
    ~AudioHost() override;

    /** Opens the saved device, or the system default at a low-latency buffer size.
        Returns an error message, or an empty string. */
    juce::String start (const juce::XmlElement* savedDevice);

    juce::AudioDeviceManager devices;
    juce::MidiKeyboardState keyboard; // on-screen keys, also lit by MIDI

    std::atomic<float> masterGain { 0.8f };

    void sendPitchBend (float minusOneToOne);
    void sendModWheel (float zeroToOne);
    void panic();

    // Read by the UI
    std::atomic<float> pitchBend { 0.0f }, modWheel { 0.0f };
    std::atomic<bool> sustain { false };
    std::atomic<int> midiCount { 0 };
    std::atomic<int> lastNote { -1 }; // most recent key pressed; the reader sets it back to -1
    float takePeak (int channel) { return peaks[channel].exchange (0.0f); }
    juce::StringArray connectedKeyboards() const;
    double latencyMs() const;

private:
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void openAllKeyboards();
    void track (const juce::MidiMessage&);
    void send (juce::MidiMessage);

    Keysplit& keysplit;
    juce::MidiMessageCollector collector;
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    juce::SmoothedValue<float> gain;
    float limiterGain = 1.0f, limiterRelease = 0.0f;
    std::atomic<bool> panicRequested { false };
    std::atomic<float> peaks[2] {};
    juce::MidiDeviceListConnection hotplug;
};

} // namespace ek
