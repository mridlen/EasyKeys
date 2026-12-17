#pragma once

#include "../core/Module.h"

namespace ek
{

/** A pipe organ: Aeolus, by Fons Adriaensen, as made into a plugin by Arthur Benilov, behind EasyKeys' own
    panel. Three manuals and a pedal, each with its own stops. The keys play one of them, and couplers bring in
    others; a keysplit or another keyboard plays another part of the organ on another. Swell boxes follow an
    expression pedal. */
class PipeOrganModule final : public Module
{
public:
    PipeOrganModule();
    ~PipeOrganModule() override;

    std::vector<Page> panel() override;
    juce::String madeBy() const override { return "Aeolus by Fons Adriaensen, as a plugin by Arthur Benilov"; }
    bool isBusy() const noexcept override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

    /** The parameter id of a stop, by division (0 = Manual III, 1 = Manual II, 2 = Manual I, 3 = Pedal) and place. */
    static juce::String stopId (int division, int stop) { return "stop" + juce::String (division) + "_" + juce::String (stop); }
    /** Makes the engine, if it isn't made yet. Message thread. */
    void chosen() override;

    int numDivisions() const noexcept;
    int numStops (int division) const noexcept;
    /** How many pipes speak now. Audio thread, or for tests. */
    int voicesSounding() const noexcept;

private:
    struct Organ;
    std::unique_ptr<Organ> organ;
};

/** A registration, in the units on the panel. Every stop not named is off. */
struct PipeOrganSound
{
    const char *name, *category;
    Module::Settings settings;
};
const std::vector<PipeOrganSound>& pipeOrganSounds();

} // namespace ek
