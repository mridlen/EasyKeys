#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <map>
#include <optional>
#include "../core/Handover.h"
#include "../core/Song.h"
#include "../core/Urgency.h"
#include "../core/Recorder.h"
#include "../core/MidiClock.h"
#include "../core/Keyboards.h"

namespace ek
{

/** Connects the song to the sound card and to MIDI keyboards; or, in a plugin, to what the
    DAW gives it. */
class AudioHost final : private juce::AudioIODeviceCallback,
                        private juce::MidiInputCallback
{
public:
    /** In a DAW the sound card and keyboards are the DAW's: then none are opened, the DAW's
        thread is left as it is, and the song is played on that thread alone. */
    enum class Kind { soundCard, plugin };
    explicit AudioHost (Song&, Kind = Kind::soundCard);
    ~AudioHost() override;

    bool isPlugin() const noexcept { return kind == Kind::plugin; }

    /** Where the DAW is, before each block it asks for. Audio thread. */
    struct DawPosition
    {
        bool known = false;       // whether it said its tempo
        double bpm = 0.0, quarterNotes = 0.0;
        bool plays = false;       // and where it is, as it plays
        int beatsInBar = 0;       // 0 if not in quarter notes
    };
    void setDawPosition (const DawPosition& p) noexcept { daw = p; }
    std::atomic<bool> followsDaw { true }; // its tempo and transport, in a plugin
    // As followed, for the screen: 0 when it isn't
    std::atomic<double> dawTempo { 0.0 };
    std::atomic<int> dawBeatsInBar { 0 };
    juce::String dawName; // in a plugin, for the screen

    /** Opens the saved device, or the system default at a low-latency buffer size.
        Returns an error message, or an empty string. */
    juce::String start (const juce::XmlElement* savedDevice);

    /** Opens the sound card's inputs if they aren't open yet, which interrupts the sound for
        a moment. Until this is called no microphone is touched. Returns an error message, or
        an empty string. */
    juce::String useInputs();
    static constexpr int maxChannelsIn = 8;

    /** What the sound card does, for a DAW to do instead (or for the sound card, through these).
        fromDaw: MIDI at its positions in the block, as a DAW gives it. The input channels may be
        the output channels, as they are in a plugin. Audio thread, but prepare and release. */
    void prepare (double sampleRate, int maxBlock, double outputLatencyMs = 0.0);
    void release();
    void process (const float* const* in, int numIn, float* const* out, int numOut, int numSamples,
                  const juce::MidiBuffer* fromDaw = nullptr);

    juce::AudioDeviceManager devices;
    juce::MidiKeyboardState keyboard; // on-screen keys, also lit by MIDI

    Param mainVolume; // for every song
    Recorder recorder; // what is heard, after the main volume and without the click
    MidiClock clock;
    /** How far what is heard is behind what the song says of itself, such as the place in the backing track, in milliseconds:
        on average, as that is told once for each block. */
    double behindMs() const noexcept { return outputMs.load (std::memory_order_relaxed) + halfBlockMs.load (std::memory_order_relaxed); }
    static float positionOf (float gain) { return std::pow (gain, 0.6f); } // on its slider

    /** Something short to listen to, such as what a pedal sounds like: beside the song, and not recorded. None to stop. Message thread. */
    void playDemo (std::shared_ptr<const juce::AudioBuffer<float>>);
    double demoRate() const noexcept { return rateForDemos; } // what it should be made for
    bool isDemoPlaying() const noexcept { return demoPlays; }

    /** Sliders, knobs and buttons moved on the keyboard since this was last called, in order. Message thread. */
    struct Moved { int code; float value; double when; }; // when: as juce::Time::getMillisecondCounterHiRes()
    std::vector<Moved> takeMoved();
    void noteMoved (const juce::MidiMessage&); // any thread but the audio thread
    void receive (const juce::MidiMessage&, int keyboard = 0); // from the player's keyboard, as it arrives; not the audio thread

    /** The numbers of the keyboards, by name: the first is Keyboard 1, and a part that plays from
        Keyboard 1 hears that one alone. A song names numbers rather than keyboards, so it plays the
        same on another stage with others. Names stay when unplugged, until their place is wanted.
        A keyboard that is plugged in takes the first free number. Message thread. */
    juce::StringArray keyboardNumbers() const;  // the empty for numbers that are free
    void setKeyboardNumbers (const juce::StringArray&);
    void setKeyboardNumber (const juce::String& name, int number); // swaps with whoever had it
    int numberOf (const juce::String& name) const; // 0 for none. Any thread.

    /** A message from the keyboard of that name, as a MIDI input gives it. */
    void heardFrom (const juce::String& keyboard, const juce::MidiMessage&);
    /** Lets go of the keys, pedal and wheels that this keyboard left down, as it was unplugged and can't any more. */
    void letGo (const juce::String& keyboard);
    /** The keyboard a key was last pressed on, and how many keys have been, to tell a new one. */
    std::pair<juce::String, int> lastPlayed() const;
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
    int helperThreads() const noexcept { return crew.size(); } // the audio thread's helpers, one core each
    int dropouts() const; // blocks the sound card says came late since it started; -1 where it doesn't say

private:
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void openAllKeyboards();
    void track (const juce::MidiMessage&);
    void send (juce::MidiMessage);
    void receiveFromDaw (const juce::MidiBuffer&, int numSamples);

    Song& song;
    const Kind kind;
    Crew crew;
    std::optional<Urgency> urgency; // not in a plugin: the DAW's threads are its own business
    std::atomic<int> audioThread { -1 }; // -1 until it has signed up for urgency
    juce::MidiMessageCollector collector;
    void numberNewKeyboards();
    mutable juce::SpinLock numbersLock; // held for a few instructions, by a MIDI thread too
    std::array<juce::String, keyboards::count> numbers;
    juce::String playedOn;
    int keysPlayed = 0;
    juce::Array<juce::MidiDeviceInfo> opened; // message thread
    /** What is down on a keyboard, for when it is unplugged. The keys have the keyboard's number and one. */
    struct Held { std::array<std::array<juce::int8, 128>, 16> keys {}; std::array<bool, 16> pedal {}, wheel {}, bent {}; };
    juce::CriticalSection heldLock;
    std::map<juce::String, Held> held;
    juce::MidiBuffer spread; // with markers for the keyboards
    DawPosition daw;
    Handover<const juce::AudioBuffer<float>> demos;
    int demoAt = 0;       // audio thread, as is the next
    float demoGain = 1.0f;
    std::atomic<bool> demoPlays { false };
    std::atomic<double> rateForDemos { 48000.0 };
    void addDemo (juce::AudioBuffer<float>&) noexcept;

    juce::CriticalSection movedLock;
    std::vector<Moved> moved;
    // From the DAW, on the audio thread, which takes no lock
    juce::AbstractFifo movedFromDaw { 1024 };
    std::array<Moved, 1024> movedRing {};
    std::atomic<bool> isPrepared { false };
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    juce::SmoothedValue<float> gain;
    juce::AudioBuffer<float> clicks, recorded;
    float limiterGain = 1.0f, recordLimiterGain = 1.0f, limiterRelease = 0.0f;
    std::atomic<bool> panicRequested { false };
    std::atomic<float> peaks[2] {};
    std::atomic<double> outputMs { 0.0 }, halfBlockMs { 0.0 }; // from a block to the speakers
    double rateHz = 48000.0;
    juce::MidiDeviceListConnection hotplug;
};

} // namespace ek
