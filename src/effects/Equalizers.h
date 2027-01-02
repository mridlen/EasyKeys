#pragma once

#include "Sections.h"

namespace ek
{

std::unique_ptr<Module> createSliderEq();
std::unique_ptr<Module> createParametricEq();

/** 31 fixed bands, a third of an octave apart. */
namespace thirds
{
    inline constexpr int count = 31;
    inline constexpr double places[count] { 20, 25, 31.5, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150,
                                            4000, 5000, 6300, 8000, 10000, 12500, 16000, 20000 };
    juce::String idOf (int band);    // such as hz1250
    juce::String labelOf (int band); // such as 1.25k

    /** What the filters have to be set to for the sliders to come true. Neighbours overlap, so that several pushed up together
        would come out much louder than they show, and one between two others that are down much softer. */
    class Solver
    {
    public:
        void prepare (double sampleRate);
        int bands() const noexcept { return used; } // those that the sample rate has room for
        /** Both in decibels. It takes some microseconds and allocates nothing. */
        void solve (const std::array<double, count>& wanted, std::array<double, count>& set) const;
        tools::Shape shapeOf (int band, double db) const;
        double response (const std::array<double, count>& set, double hz) const;

    private:
        double rate = 48000.0;
        int used = count;
        std::array<double, count> damping {};
        std::array<std::array<double, count>, count> away {}, inverse {}; // how far each place is from each filter; what each filter does to the others, turned round
    };
}

/** As many bands as are wanted, each of any kind. They come and go: only those that are there are saved, shown to controllers, and cost anything. */
class ParametricEq final : public Module
{
public:
    static constexpr int most = 64;
    using Kind = tools::Shape::Kind;

    /** Once made it stays for as long as the EQ does, whether it is in use or not, so that neither the sound nor a knob on the screen is left without. */
    struct Band
    {
        int number = 0; // from 0; it keeps it when others go
        std::unique_ptr<Param> on, kind, hz, gain, width;
        std::array<Param*, 5> all() const { return { on.get(), kind.get(), hz.get(), gain.get(), width.get() }; }
        Kind kindNow() const { return (Kind) kind->choiceIndex(); }
    };

    ParametricEq();

    // Message thread
    std::vector<Band*> bands() const;
    Band* band (int number) const; // null if it isn't in use
    Band* addBand (Kind, double hz, double db = 0.0, double octaves = 1.0); // null if there are 64 already
    void removeBand (int number);
    /** What it does at a frequency: all of it, or one band, which then counts whether it is on or not. */
    std::complex<double> response (double hz, const Band* only = nullptr) const;
    static juce::String noteAt (double hz); // the nearest, such as A4

    std::vector<Page> panel() override;
    std::vector<FactoryPreset> factoryPresets() const override;
    void applyPreset (const FactoryPreset&) override;
    std::vector<Param*> extraParams() const override;
    void prepareToPlay (double, int) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

protected:
    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;
    void replacing() override { isLoaded = false; }
    void replaced() override  { if (! isLoaded) usual(); }

private:
    Band& made (int number);
    void use (int number, Kind, double hz, double db, double octaves);
    void usual(); // what a new one starts with
    static tools::Shape shapeOf (const Band&, double sampleRate);

    std::array<std::unique_ptr<Band>, most> pool;
    std::array<std::atomic<Band*>, most> playing {}; // null for those that aren't in use
    std::array<tools::Section, most> sections;
    Param *level, *phase;
    tools::Smooth loud;
    juce::uint32 seen = 0; // audio thread
    bool isLoaded = false;
};

} // namespace ek
