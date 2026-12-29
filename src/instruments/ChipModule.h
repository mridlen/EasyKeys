#pragma once

#include "../core/Module.h"
#include "HalfBand.h"

namespace ek
{

/** What the synths after old sound chips have in common: how keys become voices, ornaments, vibrato, a drop in
    pitch at the start of a note, and the way out at twice the sound card's rate.

    An ornament is a short run of notes that every key starts with, as the music programs of the time had them:
    once and then the note itself, or round and round for as long as it is held, which makes a chord of one voice. */
class ChipModule : public Module
{
public:
    static constexpr int mostVoices = 8, ownSteps = 16;
    enum Mode { chords, oneNote, joined, shared };

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

    /** The ready-made ornaments, in semitones from the key. The player's own comes after them. */
    struct Ornament { const char* name; std::vector<int> steps; };
    static const std::vector<Ornament>& ornaments();

protected:
    struct Key
    {
        int key = -1;
        juce::uint32 age = 0;
        bool gate = false, sounding = false;
        float note = 60.0f, goal = 60.0f, velocity = 0.8f;
        float since = 0.0f;  // seconds since it was struck
        float turn = 0.0f;   // of the ornament, in steps
        float lfo = 0.0f;    // of the vibrato
    };

    /** `sharing`: what the last way of playing is called, where a chip has channels to hand out; else empty. */
    ChipModule (ModuleInfo, int voices, const juce::String& sharing, int startMode = chords);

    /** Settings common to all of them; called where they should come in the list. */
    void addPlaying (float vibratoHz = 6.0f);
    Page ornamentPage();
    Page playingPage();
    Section playingSection();

    // What a chip does with them. Audio thread.
    virtual void quieten (int voice) = 0;                 // at once: its phases, filters and envelopes
    virtual void strike (int voice, bool afresh) = 0;     // a key goes down; not afresh if it takes over from another without a gap
    virtual void newBlock() = 0;                          // reads the settings
    struct Sides { float left = 0.0f, right = 0.0f; };
    /** One sample at twice the rate. Says when there is nothing more to come of a voice that was let go. */
    virtual Sides render (int voice, float pitch, bool& finished) = 0;

    /** How many keys it takes when they share the chip. */
    virtual int channels() const noexcept { return 3; }

    int playMode() const noexcept { return mode; }
    const Key& keyOf (int voice) const noexcept { return keys[(size_t) voice]; }
    float stepOf (float ms) const noexcept { return 1.0f - std::exp (-1.0f / (juce::jmax (0.05f, ms) * 0.001f * rate)); }
    float rate = 96000.0f; // twice the sound card's

    /** White noise from -1 to 1. */
    float random() noexcept
    {
        seed = seed * 1664525u + 1013904223u;
        return (float) (juce::int32) seed * 4.6566129e-10f;
    }

    static float hzOf (float note) noexcept { return 440.0f * std::exp2 ((note - 69.0f) / 12.0f); }

    /** An attack in a straight line, and falls that slow down: what most of these chips do. */
    struct Contour
    {
        float level = 0.0f;
        bool rising = false;
        float attack = 0.1f, decay = 0.1f, sustain = 1.0f, release = 0.1f; // as steps
        float next (bool gate) noexcept
        {
            if (! gate) { rising = false; level -= level * release; }
            else if (rising) { level += attack; if (level >= 1.0f) { level = 1.0f; rising = false; } }
            else level += (sustain - level) * decay;
            return level;
        }
    };
    void setContour (Contour&, Param* const (&adsr)[4]) const;

    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;

private:
    struct Held { int key = 0, velocity = 0; bool down = false; };
    void handle (const juce::MidiMessage&);
    void playKey (int key, int velocity);
    void start (int voice, int key, int velocity);
    void pickNote (bool pressed, int velocity);
    void releaseUnheld();
    int ornamentSteps (std::array<int, ownSteps>&) const;
    double ornamentHz() const;

    const int voices;
    const bool canShare;
    Param *modeParam, *glide = nullptr, *bendRange = nullptr, *touch = nullptr, *volume = nullptr;
    Param *vibrato = nullptr, *vibratoRate = nullptr, *vibratoDelay = nullptr, *wheelVibrato = nullptr, *drop = nullptr, *dropTime = nullptr;
    Param *ornament = nullptr, *ornamentLoops = nullptr, *ornamentSpeed = nullptr, *ornamentFollow = nullptr, *ornamentLength = nullptr, *own[ownSteps] {};

    std::array<Key, mostVoices> keys;
    int mode = chords;
    juce::uint32 strikes = 0, seed = 1;
    std::array<Held, 32> held; // oldest first
    int numHeld = 0;
    bool pedal = false;
    float bend = 0.0f, wheel = 0.0f, gain = 1.0f;
    bool fresh = true;
    static constexpr int taps = HalfBand::taps; // halves the rate again
    std::array<HalfBand::History, 2> history {};
    int at = 0;
    Silence quiet;
    std::array<float, 2> dc {}, last {};
};

} // namespace ek
