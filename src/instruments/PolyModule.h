#pragma once

#include "../core/Module.h"

namespace ek
{

/** What the later instruments have in common: which keys are down, the pedal, the wheels, and the sound worked out in
    short pieces between the messages. Each of them only says what a key starts, what letting go does, and how it sounds. */
class PolyModule : public Module
{
public:
    explicit PolyModule (ModuleInfo i) : Module (std::move (i)) {}

    void prepareToPlay (double sampleRate, int) override
    {
        rate = (float) sampleRate;
        ready();
        reset();
    }
    void reset() override
    {
        bend = wheel = press = 0.0f;
        pedal = false;
        down.fill (false); kept.fill (false);
        gain = -1.0f;
        silence();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        buffer.clear();
        const auto total = buffer.getNumSamples();
        auto event = midi.begin();
        for (int done = 0; done < total;)
        {
            for (; event != midi.end() && (*event).samplePosition <= done; ++event) handle ((*event).getMessage());
            auto n = juce::jmin (chunk, total - done);
            if (event != midi.end()) n = juce::jlimit (1, n, (*event).samplePosition - done);
            float l[chunk] {}, r[chunk] {};
            render (l, r, n);
            const auto to = volume != nullptr ? juce::Decibels::decibelsToGain (volume->natural()) : 1.0f;
            if (gain < 0.0f) gain = to;
            for (int i = 0; i < n; ++i)
            {
                gain += (to - gain) * 0.002f;
                buffer.setSample (0, done + i, l[i] * gain);
                buffer.setSample (1, done + i, r[i] * gain);
            }
            done += n;
        }
        for (; event != midi.end(); ++event) handle ((*event).getMessage());
    }
    using AudioProcessor::processBlock;

protected:
    static constexpr int chunk = 32;

    virtual void ready() {}                                  // the sample rate is known
    virtual void silence() = 0;                              // everything stops at once
    virtual void press_ (int key, float velocity) = 0;       // a key goes down
    virtual void letGo (int key) = 0;                        // it is up, and the pedal too
    virtual void render (float* l, float* r, int n) = 0;     // adds n samples, at most `chunk`
    virtual void controller (int /*number*/, float /*value*/) {}

    void handle (const juce::MidiMessage& m)
    {
        const auto key = (size_t) juce::jlimit (0, 127, m.getNoteNumber());
        if (m.isNoteOn()) { down[key] = true; kept[key] = false; press_ ((int) key, m.getFloatVelocity()); }
        else if (m.isNoteOff())
        {
            if (! down[key]) return;
            down[key] = false;
            if (pedal) kept[key] = true; else letGo ((int) key);
        }
        else if (m.isControllerOfType (64))
        {
            pedal = m.getControllerValue() >= 64;
            if (! pedal) for (size_t k = 0; k < 128; ++k) if (kept[k]) { kept[k] = false; letGo ((int) k); }
        }
        else if (m.isControllerOfType (1)) wheel = (float) m.getControllerValue() / 127.0f;
        else if (m.isPitchWheel()) bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
        else if (m.isChannelPressure()) press = (float) m.getChannelPressureValue() / 127.0f;
        else if (m.isAllNotesOff()) { pedal = false; for (size_t k = 0; k < 128; ++k) if (down[k] || kept[k]) { down[k] = kept[k] = false; letGo ((int) k); } }
        else if (m.isAllSoundOff()) { down.fill (false); kept.fill (false); silence(); }
        else if (m.isController()) controller (m.getControllerNumber(), (float) m.getControllerValue() / 127.0f);
    }
    bool isHeld (int key) const { return down[(size_t) key] || kept[(size_t) key]; }

    /** From -1 to 1, and the same every time after `silence`. */
    float random() { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 8388608.0f - 1.0f; }
    /** Always the same for the same number: how one key differs a little from the next. */
    static float luck (int n)
    {
        auto h = (juce::uint32) n * 2654435761u;
        h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
        return (float) (h >> 8) / 8388608.0f - 1.0f;
    }
    static float hertz (float note) { return 440.0f * std::exp2 ((note - 69.0f) / 12.0f); }

    Param* volume = nullptr;
    float rate = 48000.0f, bend = 0.0f, wheel = 0.0f, press = 0.0f, gain = -1.0f;
    bool pedal = false;
    std::array<bool, 128> down {}, kept {};
    juce::uint32 seed = 5;
};

} // namespace ek
