#pragma once

#include "Sections.h"
#include "../core/Handover.h"
#include "../core/Silence.h"
#include <mutex>

namespace ek
{

std::unique_ptr<Module> createDelayAdvanced();

/** Three lines that feed themselves and each other, each with a filter and a limit, heard and fed back forwards, backwards or both in turn,
    with effects inside the repeats. In the style of Fuzzpilz's UnwieldyDelay 3 and 4 for Jeskola Buzz, going by what is written about them. */
class DelayAdvanced final : public Module, private juce::AudioProcessorParameter::Listener, private juce::Timer
{
public:
    enum { left, middle, right, numLines };
    static constexpr int numInside = 3;

    DelayAdvanced();
    ~DelayAdvanced() override;

    // Message thread: the effects that left and right go through each time round
    static std::vector<ModuleInfo> canBeInside(); // all but those that need a file, a voice or a panel of their own
    std::shared_ptr<Module> inside (int place) const { return places[(size_t) place]; } // null if there is none
    /** Null if there is no such effect. An empty type takes out what is there. */
    Module* putInside (int place, const juce::String& type);

    /** How long a line is at the tempo there is now, in seconds. */
    double secondsOf (int line) const;
    /** The echoes of a short sound, as the picture shows them: when, on which line and how loud. */
    struct Echo { double at; int line; double level; };
    std::vector<Echo> echoes (double upTo) const;

    std::vector<Page> panel() override;
    juce::String madeBy() const override { return "after UnwieldyDelay by Fuzzpilz"; }
    std::vector<FactoryPreset> factoryPresets() const override;
    void applyPreset (const FactoryPreset&) override;
    std::vector<Module*> inner() const override;
    bool isBusy() const noexcept override;
    void prepareToPlay (double, int) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

protected:
    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;
    void replacing() override;

private:
    static constexpr int chunk = 32, nearest = chunk + 4; // samples worked on at a time, and the shortest delay that leaves room for

    /** What was fed in. Nothing from before it was made or reset is read, so neither has to clear it. */
    struct Tape
    {
        explicit Tape (int samples);
        float at (size_t line, double when) const noexcept;
        std::array<juce::HeapBlock<float>, numLines> x;
        juce::int64 mask = 0, from = 0;
        int seconds = 0;
        double rate = 0.0;
    };
    struct Row { std::array<std::shared_ptr<Module>, numInside> places; };

    /** Where a line is read. Anything but standing still is joined by a short crossfade. */
    struct Head
    {
        struct Voice { double delay = 0.0; bool backwards = false; } now {}, old {};
        int fade = 0, length = 1;
        double place = -1.0, speed = 0.0;
        void start (Voice, double span, double rate);
        float next (const Tape&, size_t line, juce::int64 when, double delay, double span, double phase, int direction, double shift, double glide, double rate);
    };

    /** Opens and closes in 5 ms, without a corner. */
    struct Door
    {
        float now = 1.0f, step = 0.0f;
        float next() noexcept { now = juce::jlimit (0.0f, 1.0f, now + step); return now * now * (3.0f - 2.0f * now); }
    };

    /** A setting that gets there in some 20 ms. */
    struct Glide
    {
        float now = 0.0f, step = 0.0f;
        void jump (float v) { now = v; step = 0.0f; }
        void aim (float to, float share, int n) { const auto d = to - now; if (std::abs (d) < 1.0e-6f) jump (to); else step = d * share / (float) n; }
        float next() noexcept { return now += step; }
    };

    struct LineParams { Param *unit, *length, *phase, *feedback, *level, *pan, *input, *balance, *filter, *cutoff, *resonance, *stages, *limit; };
    static constexpr int mostStages = 8;

    double samplesOf (int line, double rate) const;
    void matrix (std::array<std::array<float, numLines>, numLines>&) const; // what goes from each line to each
    void run (float* l, float* r, int n);
    void filter (float* const* x, int n);
    void goInside (float* const* x, int n, const float* open);
    void across (float* const* x, int n, const float* pressed);
    void aimFilters (bool jump);
    void makeTape();
    void publish();
    void parameterValueChanged (int, float) override;
    void parameterGestureChanged (int, bool) override {}
    void timerCallback() override; // for a length that a controller changed, as that comes on the audio thread, which can't make lines

    std::array<LineParams, numLines> lines {};
    Param *pre, *joins, *leftToRight, *rightToLeft, *turnLR, *turnLM, *turnMR, *heard, *back, *order, *dry, *wet, *inertia, *wobble, *wobbleRate, *duck, *freeze, *longest;

    std::array<std::shared_ptr<Module>, numInside> places;
    mutable Handover<Row> rows;
    Handover<Tape> tapes;
    std::mutex making; // the sound card may start on another thread while an effect is made
    double preparedRate = 0.0;

    // Audio thread
    juce::int64 when = 0;
    std::array<Head, numLines> hears {}, feeds {};
    std::array<double, numLines> samples {};
    std::array<std::array<tools::Section, mostStages>, numLines> sections;
    std::array<std::array<Glide, numLines>, numLines> mixes;
    std::array<Glide, numLines> ins, balances, outL, outR, limits;
    Glide preNow, dryNow, wetNow, duckNow, joinNow, hold, press;
    Door round, heardDoor; // closed while the effects inside change, and both while the lines do
    juce::AudioBuffer<float> work;
    juce::MidiBuffer none;
    double swing = 0.0, swayed[numLines] {};
    float loud = 0.0f;
    juce::uint32 seen = 0;
    Silence quiet { Silence::most };
};

} // namespace ek
