#pragma once

#include "../core/Module.h"

namespace ek
{

/** Guitars and basses made by physical modelling, without recordings: a wave going up and down each string, a
    finger, plectrum or thumb that sets it going, frets, pickups or a wooden body to hear it by, and a player
    with one hand on the neck who chooses the strings. One engine, and an instrument of each kind. */
class PluckedModule : public Module
{
public:
    enum class Kind { guitar, bass };
    explicit PluckedModule (Kind);

    const Kind kind;
    static constexpr int numStrings = 6;

    std::vector<Page> panel() override;
    juce::String madeBy() const override { return "measured on recordings by Karoryfer Samples and FreePats (CC0)"; }

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence
    bool isBusy() const noexcept override; // a strum may be on its way

    /** What the key switches do, from the lowest up. */
    enum Way { normal, palmMute, dead, harmonic, pinch, slide, downStroke, upStroke, mutedStroke, numWays };
    static juce::StringArray wayNames();

    // For the tests: which fret a string is held at, -1 if it is not played
    int fretOf (int string) const noexcept { return shownFret[(size_t) string].load (std::memory_order_relaxed); }
    int stringsUsed() const;

private:
    static constexpr int chunk = 16, courses = 2, bodyModes = 40;

    static constexpr int bends = 4;        // filters that make high partials come back sooner
    /** One length of wire: a wave that goes to the bridge and back. */
    struct Wire
    {
        std::vector<float> wave;
        int mask = 0, at = 0;
        float delay = 100, goal = 100;         // samples for a round trip, less what the filters take
        float dull = 0.1f, loses = 0.1f, keep = 0.99f, stiff = 0.0f; // what a round trip loses, above a corner and everywhere, and how stiff it is
        float low = 0, ap[2 * bends] {};
        int comb = 10;                         // from the finger to the bridge and back
        void clear();
    };
    struct String
    {
        Wire wire[courses];
        int open = 40;                         // the note without a finger on it
        int fret = -1, key = -1, before = -1;  // what is played on it now, and the key that it was joined to
        bool down = false, held = false, sounding = false;
        float note = 40, to = 40, pace = 1;    // where the pitch is, where it is going, and how fast
        float damp = 0, dampGoal = 0;          // the palm, or fingers that stop it: 0 rings, 1 is dead
        int way = normal;
        // The pluck, as it goes into the wire
        float pluck = 0, pluckStep = 0, pluckSize = 0, pluckSoft = 0, pluckLow = 0, noise = 0;
        int pulses = 0, pulseGap = 0, pulseIn = 0; // several, evenly spaced in a turn, give a harmonic
        bool choking = false;                  // touched, just before it is plucked again
        std::vector<float> plucked;            // what went in lately, for where on the string it was plucked
        int pluckedAt = 0;
        float bite = 0;                        // how hard it hits the frets
        float dampWas = -1, noteWas = -1, tight = 0; // plucked hard, a string is a little sharp at first
        float peak = 0;
        juce::int64 since = 0;
        float left = 0.7f, right = 0.7f, level = 1.0f;
        int quiet = 0;
        float squeak = 0, squeakTone = 0, squeakLow = 0;
    };
    struct Waiting { int string = 0, fret = 0, key = 0; float velocity = 0; int way = 0; juce::int64 at = 0; };
    static constexpr int chordKey = -2; // a string that all the keys of a chord hold together

    void handle (const juce::MidiMessage&);
    void noteOn (int key, float velocity);
    void noteOff (int key);
    void strumNow (bool up, bool muted, float velocity);
    void later (int string, int fret, int key, float velocity, int way, double ms);
    void play (int string, int fret, int key, float velocity, int way);
    void letGo (String&);
    void join (String&, int fret, int key, float velocity, bool slides);
    int stringFor (int key) const;
    void retune (String&);
    void tuneWire (String&, int course, bool jump);
    float stiffFor (float hz) const;
    void run (String&, float* out, int n);
    void setUp();
    int capoFret() const { return capo != nullptr ? juce::roundToInt (capo->natural()) : 0; }
    int switchFor (int key) const; // which key switch it is, or -1
    float random();
    juce::String nameOf (int note) const;

    Param *instrument, *tuning, *twelve, *capo, *plucker, *place, *hardness, *ring, *bright, *stiffness, *buzz, *noises,
          *pickup, *humbucker, *pickupTone, *wood, *mute,
          *hands, *strum, *strumMs, *joins, *slideMs, *softly, *strongly, *switches, *latches, *wheelTo, *vibratoRate, *bendRange, *release, *volume;

    float rate = 48000;
    std::array<String, numStrings> strings;
    std::array<Waiting, 64> queue {};
    int numWaiting = 0, used = 6, tuned = -1, clamped = 0;
    int wayNow = normal, latched = normal;
    int hand = 0;                              // the fret where the first finger is
    float bend = 0, wheel = 0, press = 0, lfo = 0;
    bool pedal = false, strokeUp = false;
    juce::int64 clockNow = 0, chordAt = -1;    // when the keys of a strummed chord began to come
    std::array<float, 128> heldKeys {};        // how hard each key that is down was struck, 0 for up
    int numHeld = 0;
    float lastVelocity = 0.7f;
    juce::uint32 seed = 5;

    // The body, and the pickups' own resonance
    struct Mode { float c = 0, s = 0, left = 0, right = 0, x = 0, y = 0; };
    std::array<Mode, bodyModes> body;
    float bodyFor = -1, airLow = 0, chest = 0, coil[4] {}, coilG = 0, coilK = 1, toneWas = -1, lowCut[2] {};
    juce::SmoothedValue<float> loud, woody;
    std::array<std::atomic<int>, numStrings> shownFret;
    std::array<std::atomic<float>, numStrings> shownLoud;
    std::atomic<int> busy { 0 };
};

class GuitarModule final : public PluckedModule { public: GuitarModule() : PluckedModule (Kind::guitar) {} };
class BassModule final : public PluckedModule { public: BassModule() : PluckedModule (Kind::bass) {} };

struct PluckedSound
{
    const char *name, *category;
    Module::Settings settings;
    Module::Settings amplifier {}; // comes with one that is set like this, if not empty
};
const std::vector<PluckedSound>& guitarSounds();
const std::vector<PluckedSound>& bassSounds();

} // namespace ek
