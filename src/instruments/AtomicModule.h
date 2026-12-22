#pragma once

#include "../core/Module.h"

namespace ek
{

/** A big virtual analog in the style of the ones of the early 2000s: three oscillators whose waves bend from one
    shape into another, two filters out of twenty, side by side or one into the other, three envelopes, two LFOs,
    sample and hold, a curve of one's own, and twelve routes from anything to nearly anything. Made at twice the
    sound card's rate; what moves the sound is worked out every eighth sample, and glides in between. */
class AtomicModule final : public Module
{
public:
    static constexpr int numVoices = 16, numRoutes = 12, numPoints = 9;
    enum FilterType { bypass, ladder4, clean2, band2, high2, clipped4, silver3, creamy4, low8, twoBands, band6, phaseWarp,
                      comb1, comb2, vowel1, vowel2, vowel3, bandLimit, high4, comb3, comb4, numFilterTypes };
    enum Source { sNone, sTouch, sLetGo, sKey, sWheel, sPressure, sBend, sSustain, sExpression, sEnv1, sEnv2, sEnv3, sLfo1, // eight shapes of it: sine, triangle, saw, square, each then a quarter ahead
                  sLfo2 = sLfo1 + 8, sHold = sLfo2 + 8, sRandom, sRandomAll, sGlide, sCurve, numSources };
    enum Destination { dNone, dPitch, dPitch1, dPitch2, dPitch3, dPitchFine, dPitchFine1, dPitchFine2, dPitchFine3, dShape1, dShape2, dShape3, dFm,
                       dLevel1, dLevel2, dLevel3, dRing, dNoise, dBalance1, dBalance2, dBalance3, dRingBalance, dNoiseBalance, dSeries,
                       dGlide, dDetune, dCutoff1, dResonance1, dEnvelope1, dKeys1, dCutoff2, dResonance2, dEnvelope2, dKeys2,
                       dRate1, dAmount1, dRate2, dAmount2, dHoldRate, dHoldLag, dHoldAmount, dOut1, dOut2, dOutPre, dPan1, dPan2, dPanPre,
                       dDrive, dVolume, dPan, dEnv, dNumEnv = 7, numDestinations = dEnv + 3 * dNumEnv }; // of each envelope: amount, speed, attack, decay, sustain time, sustain, release

    AtomicModule();

    std::vector<Page> panel() override;

    void chosen() override;
    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

private:
    static constexpr int every = 8, combSize = 4096; // a control step in the sound card's samples; a comb's memory

    struct Contour
    {
        enum Stage { idle, attack, decay, sustain, release };
        int stage = idle;
        float level = 0.0f, from = 0.0f, at = 0.0f;
        void go (int next) noexcept { stage = next; from = level; at = 0.0f; }
    };
    struct Filter
    {
        std::array<float, 16> s {};
        float* comb = nullptr;
        int write = 0;
        float lost = 0.0f;
    };
    /** What glides from one control step to the next, sample by sample. */
    enum Glides { step1, step2, step3, shape1, shape2, shape3, push, toOne, toTwo = toOne + 5, series = toTwo + 5,
                  g1, r1, g2, r2, left1, right1, left2, right2, leftPre, rightPre, numGlides };
    struct Voice
    {
        std::array<float, 3> phase {}, direction { 1, 1, 1 }, last {};
        std::array<Contour, 3> env;
        std::array<Filter, 2> filters;
        std::array<float, numGlides> now {}, by {};
        std::array<float, 2> lfoPhase {};
        std::array<float, numDestinations> moved {}; // what the routes add to each destination
        std::array<float, 3> pink {};
        float holdPhase = 0.0f, held = 0.0f, lagged = 0.0f;
        int key = 60;
        juce::uint32 age = 0;
        bool gate = false, down = false, sounding = false, isNew = false;
        float note = 60.0f, from = 60.0f, glideAt = 1.0f, velocity = 0.8f, letGo = 0.5f, pressure = 0.0f, chance = 0.0f, chanceAll = 0.0f;
        float detune = 0.0f, place = 0.0f, drift = 0.0f, driftTo = 0.0f;
    };
    struct Held { int key = 0, velocity = 0; bool down = false; };
    struct Osc { Param *wave, *shape, *octave, *semi, *fine, *bend, *level, *balance; };
    struct FilterKnobs { Param *type, *cutoff, *resonance, *keys, *envelope, *out, *pan; };
    struct Env { Param *attack, *decay, *sustainTime, *sustain, *release, *touch, *attackShape, *decayShape, *releaseShape, *loop, *legato, *runs, *pedal; };
    struct Lfo { Param *rate, *follow, *start, *wheel; };
    struct Route { Param *source, *to, *amount, *offset; };

    void handle (const juce::MidiMessage&);
    void playKey (int key, int velocity);
    void toNewest (bool pressed);
    void start (Voice&, int key, int velocity, bool again, bool overlapping);
    void releaseUnheld();
    void rest (Voice&);
    int stack() const noexcept { return 1 << unison->choiceIndex(); }
    void control();
    void control (Voice&, int index);
    float sourceOf (const Voice&, int source) const;
    void render (Voice&, int from, int samples);
    void driveBus (int samples);
    static float filterOnce (Filter&, int type, float x, float g, float resonance);
    float random();

    Osc osc[3];
    Param *sync, *fm, *fmWay, *fmKind, *ring, *ringBalance, *noise, *noiseBalance, *noiseColour, *seriesLevel;
    FilterKnobs filter[2];
    Param *follows, *offset2, *inverted, *preFrom, *preOut, *prePan, *drive, *driveAmount, *volume;
    Env env[3];
    Lfo lfo[2];
    Param *holdRate, *holdFollow, *holdFrom, *holdLag, *curveFrom, *curve[numPoints];
    Route route[numRoutes];
    Param *mode, *unison, *unisonDetune, *glide, *glideWhen, *glideBy, *glideSteps, *drift, *width;

    // Audio thread
    float rate = 96000.0f, dt = 1.0f / 6000.0f;
    std::array<Voice, numVoices> voices;
    std::vector<float> combs; // made when it is chosen, on the message thread
    std::atomic<float*> liveCombs { nullptr };
    bool combsTaken = false;
    juce::uint32 strikes = 0, seed = 11;
    std::array<Held, 32> held; // oldest first
    int numHeld = 0, playing = 0, until = 0;
    bool pedal = false;
    float lastNote = 60.0f, bend = 0.0f, wheel = 0.0f, channelPressure = 0.0f, expression = 1.0f, chanceAll = 0.0f;
    std::array<double, 2> lfoShared {};
    std::array<float, 2> lfoHurry {}; // what the newest voice's routes do to the shared LFOs' speed, in octaves
    float holdShared = 0.0f;
    std::array<int, 2> types {}; // the filters in use
    std::array<int, 3> waves {};
    float driveNow = 0.0f, gainNow = 0.0f;
    std::array<std::array<float, 2 * every>, 2> bus {};
    std::array<float, 2> squash {}, tone {};
    static constexpr int taps = 31;
    std::array<float, taps> kernel {}; // halves the rate again
    std::array<std::array<float, 64>, 2> history {};
    int at = 0, quiet = 0;
    std::array<float, 2> dc {};
};

/** A sound for it, in the units on the panel. Percentages go from 0 to 1 and choices count from 0. The rest keep
    their defaults. */
struct AtomicSound
{
    const char *name, *category;
    Module::Settings settings;
};
const std::vector<AtomicSound>& atomicSounds();

} // namespace ek
