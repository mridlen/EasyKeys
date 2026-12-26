#include "PedalDemo.h"
#include "Effects.h"
#include "../instruments/PluckedModule.h"

namespace ek
{
namespace
{
struct Note { float at, length; int key; float velocity; }; // in beats

// Made for this: a chord, a few single notes and one that is held, to hear what a pedal does to each
const std::vector<Note> guitarRiff { { 0.0f, 1.4f, 45, 0.85f }, { 0.0f, 1.4f, 52, 0.8f }, { 0.02f, 1.4f, 57, 0.8f }, { 0.04f, 1.4f, 61, 0.75f }, { 0.06f, 1.4f, 64, 0.75f },
                                     { 1.5f, 0.45f, 57, 0.8f }, { 2.0f, 0.45f, 60, 0.7f }, { 2.5f, 0.45f, 62, 0.95f }, { 3.0f, 0.45f, 64, 0.75f }, { 3.5f, 0.45f, 67, 0.85f }, { 4.0f, 1.9f, 69, 0.95f } };
const std::vector<Note> bassRiff { { 0.0f, 0.7f, 33, 0.95f }, { 0.75f, 0.2f, 33, 0.6f }, { 1.0f, 0.45f, 45, 0.9f }, { 1.5f, 0.45f, 43, 0.75f }, { 2.0f, 0.7f, 40, 0.9f }, { 2.75f, 0.2f, 40, 0.6f },
                                   { 3.0f, 0.45f, 43, 0.8f }, { 3.5f, 0.45f, 45, 0.85f }, { 4.0f, 1.9f, 33, 0.95f } };
constexpr double beatsLong = 6.5, beatSeconds = 0.5;
} // namespace

juce::AudioBuffer<float> renderPedalDemo (const PedalType& type, double sr, const std::function<bool()>& stop)
{
    constexpr int block = 256;
    const auto length = (int) (beatsLong * beatSeconds * sr) / block * block;
    juce::AudioBuffer<float> whole (2, 2 * length);
    whole.clear();
    const auto stopped = [&] { return stop != nullptr && stop(); };

    std::unique_ptr<Module> guitar;
    if (type.isForBass) guitar = std::make_unique<BassModule>();
    else                guitar = std::make_unique<GuitarModule>();
    guitar->apply (type.isForBass ? Module::Settings {} : Module::Settings { { "instrument", 2 }, { "pickup", 4 }, { "hands", 1 } }); // an electric one
    guitar->prepare (sr, block);
    juce::MidiBuffer midi;
    const auto& riff = type.isForBass ? bassRiff : guitarRiff;
    for (int at = 0; at < length; at += block)
    {
        if (stopped()) return {};
        midi.clear();
        for (const auto& n : riff)
        {
            const auto on = (int) (n.at * beatSeconds * sr) - at, off = (int) ((n.at + n.length) * beatSeconds * sr) - at;
            if (on >= 0 && on < block) midi.addEvent (juce::MidiMessage::noteOn (1, n.key, n.velocity), on);
            if (off >= 0 && off < block) midi.addEvent (juce::MidiMessage::noteOff (1, n.key), off);
        }
        juce::AudioBuffer<float> part (whole.getArrayOfWritePointers(), 2, at, block);
        guitar->process (part, midi);
    }
    // As loud as a guitar comes in, whatever the model gives
    const auto loud = whole.getRMSLevel (0, 0, length);
    if (loud > 0.0f) whole.applyGain (0, length, 0.09f / loud);
    if (type.id == "gate") // which needs something to take away
    {
        juce::Random r (3);
        for (int i = 0; i < length; ++i) { const auto h = 0.004f * (r.nextFloat() - 0.5f) + 0.002f * (float) std::sin (juce::MathConstants<double>::twoPi * 60.0 * i / sr); for (int ch = 0; ch < 2; ++ch) whole.addSample (ch, i, h); }
    }
    for (int ch = 0; ch < 2; ++ch) whole.copyFrom (ch, length, whole, ch, 0, length);

    const auto pedal = type.make();
    pedal->apply (type.settings);
    pedal->prepare (sr, block);
    const auto amp = createAmplifier();
    amp->apply (type.isForBass ? Module::Settings { { "model", 8 }, { "gain", 0.25f }, { "cabinet", 9 } } : Module::Settings { { "gain", 0.2f }, { "cabinet", 3 } });
    amp->prepare (sr, block);
    for (int at = 0; at < 2 * length; at += block)
    {
        if (stopped()) return {};
        juce::AudioBuffer<float> part (whole.getArrayOfWritePointers(), 2, at, block);
        midi.clear();
        // A foot that rocks, for those that need one
        const auto foot = juce::roundToInt (63.5 - 63.5 * std::cos (juce::MathConstants<double>::twoPi * (double) (at % length) / sr / (4.0 * beatSeconds)));
        for (auto c : { 7, 11 }) midi.addEvent (juce::MidiMessage::controllerEvent (1, c, foot), 0);
        if (at >= length) pedal->process (part, midi);
        midi.clear();
        if (type.id != "amplifier" || at < length) amp->process (part, midi);
    }
    const auto peak = whole.getMagnitude (0, 2 * length);
    if (! std::isfinite (peak)) return {};
    if (peak > 0.6f) whole.applyGain (0.6f / peak);
    const auto fade = (int) (0.05 * sr);
    for (auto end : { length, 2 * length }) whole.applyGainRamp (end - fade, fade, 1.0f, 0.0f);
    return whole;
}

} // namespace ek
