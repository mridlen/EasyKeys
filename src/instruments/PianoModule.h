#pragma once

#include "../core/Module.h"

namespace ek
{

/** A piano made by physical modelling, without recordings. Each key has the resonances of its own stiff strings; a
    felt hammer with a mass and a speed meets them and leaves when they throw it back, so a harder blow is brighter
    by itself. Strings that are not damped ring along with what the bridge carries, and a soundboard with
    resonances of its own is what is heard. */
class PianoModule final : public Module
{
public:
    static constexpr int lowest = 21, numKeys = 88, firstUndamped = 90; // the highest strings have no dampers

    PianoModule();
    ~PianoModule() override;

    std::vector<Page> panel() override;
    juce::String madeBy() const override
    {
        return "Made for EasyKeys. How loud each partial is and how fast it dies was measured on the Salamander Grand Piano by Alexander Holm, a Yamaha C5 "
               "(CC BY 3.0, https://creativecommons.org/licenses/by/3.0/, https://github.com/sfzinstruments/SalamanderGrandPiano). It holds no recording.";
    }

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence
    void chosen() override; // makes the strings, if they aren't made yet

    /** Where a key is tuned to, in cents from equal temperament, for the tests. */
    float centsOf (int key) const;

private:
    struct Strings; // large, so only a part that plays the piano has them
    struct Key;

    void handle (Strings&, const juce::MidiMessage&);
    void strike (Strings&, int key, float velocity);
    void tune (Strings&, int key);
    float inharmonicity (int key) const;
    float random();

    Param *hardness, *felt, *place, *dynamics, *length, *unison, *stretch, *ring, *condition, *growl,
          *sympathy, *board, *lid, *hammerNoise, *keyNoise, *view, *width, *volume;

    juce::CriticalSection making; // the message thread makes them, as the device thread may prepare them
    std::unique_ptr<Strings> strings;
    std::atomic<Strings*> live { nullptr };
    double rate = 0.0;
    std::array<std::atomic<float>, numKeys> shown {}; // how much each key's strings move, for the panel
    juce::uint32 seed = 1;
};

struct PianoSound { const char *name, *category; Module::Settings settings; };
const std::vector<PianoSound>& pianoSounds();

} // namespace ek
