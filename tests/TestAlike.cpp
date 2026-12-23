#include "Tests.h"
#include <juce_dsp/juce_dsp.h>

namespace
{
/** What a sound is like, in dB: 23 bands of a third of an octave, at six moments of a note. As loud as any other. */
using Likeness = std::array<float, 23 * 6>;
constexpr float unheard = -45.0f;

Likeness likenessOf (Chain& c)
{
    static const juce::dsp::FFT fft (12);
    static const std::vector<float> window = [] { std::vector<float> w (4096); juce::dsp::WindowingFunction<float>::fillWindowingTables (w.data(), w.size(), juce::dsp::WindowingFunction<float>::hann, false); return w; }();
    constexpr double sr = 48000.0;
    constexpr int block = 256, blocks = (int) (1.4 * sr / block);
    c.prepare (sr, block);
    juce::AudioBuffer<float> both (2, block * blocks), b (2, block);
    for (int i = 0; i < blocks; ++i)
    {
        juce::MidiBuffer midi;
        if (i == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 57, 0.8f), 0);
        if (i == (int) (0.9 * sr / block)) midi.addEvent (juce::MidiMessage::noteOff (1, 57), 0);
        c.render (b, midi);
        for (int ch = 0; ch < 2; ++ch) both.copyFrom (ch, i * block, b, ch, 0, block);
    }
    Likeness result {};
    size_t at = 0;
    std::vector<float> x (8192);
    for (const auto moment : { 0.0, 0.1, 0.25, 0.5, 0.8, 1.0 })
    {
        std::array<double, 23> sums; sums.fill (1.0e-9);
        for (int ch = 0; ch < 2; ++ch)
        {
            std::fill (x.begin(), x.end(), 0.0f);
            for (int i = 0; i < 4096; ++i) x[(size_t) i] = both.getSample (ch, (int) (moment * sr) + i) * window[(size_t) i];
            fft.performFrequencyOnlyForwardTransform (x.data());
            for (size_t band = 0; band < sums.size(); ++band)
            {
                const auto from = 90.0 * std::exp2 ((double) band / 3.0), to = from * std::exp2 (1.0 / 3.0);
                for (auto k = (size_t) (from * 4096 / sr); k <= (size_t) (to * 4096 / sr) && k < 2048; ++k) sums[band] += x[k] * x[k];
            }
        }
        for (const auto sum : sums) result[at++] = (float) (10.0 * std::log10 (sum));
    }
    const auto top = *std::max_element (result.begin(), result.end());
    for (auto& v : result) v = juce::jmax (unheard, v - top);
    return result;
}

/** By how much two sounds differ, in dB, over the bands and moments that either is heard in. */
float apart (const Likeness& a, const Likeness& b)
{
    float sum = 0, heard = 0;
    for (size_t i = 0; i < a.size(); ++i) if (a[i] > unheard || b[i] > unheard) { sum += std::abs (a[i] - b[i]); ++heard; }
    return sum / juce::jmax (1.0f, heard);
}

/** Every synth of a group has enough sounds, none silent or far louder than the others, and no two the same under two names. */
void soundsOf (PatchLibrary& library, const juce::String& group)
{
    struct Made { juce::String name; Likeness like; };
    std::map<juce::String, std::vector<Made>> synths;
    Chain c; effectsOff (c);
    for (int i = 0; i < (int) library.entries().size(); ++i)
    {
        const auto& e = library.entries()[(size_t) i];
        if (e.isUser() || e.isPreset || e.isKeysplit || e.zipIndex >= 0 || e.imported >= 0 || library.groupOf (e.instrument) != group) continue;
        check (library.load (i, c), "loads " + e.name);
        const auto name = e.instrument + "/" + e.name;
        const auto loud = loudnessOf (c, { 48, 55, 60, 64 }, 1.2, 1.6);
        check (std::isfinite (loud.loud) && loud.loud > -32.0f && loud.loud < -3.0f, name + " is about as loud as the others: " + juce::String (loud.loud, 1));
        synths[e.instrument].push_back ({ e.name, likenessOf (c) });
    }
    check (! synths.empty(), "there are synths among the " + group);
    for (const auto& [synth, sounds] : synths)
    {
        const auto simple = juce::StringArray { "Bass Line", "Mono Synth", "8-Bit Computer", "8-Bit Console", "16-Bit Console" }.contains (synth);
        const auto wanted = synth == "String Machine" ? 30 : simple ? 50 : 100;
        check ((int) sounds.size() >= wanted, synth + " has " + juce::String ((int) sounds.size()) + " sounds of " + juce::String (wanted));
        std::vector<std::tuple<float, juce::String, juce::String>> pairs;
        for (size_t a = 0; a < sounds.size(); ++a)
            for (size_t b = a + 1; b < sounds.size(); ++b)
                pairs.push_back ({ apart (sounds[a].like, sounds[b].like), sounds[a].name, sounds[b].name });
        std::sort (pairs.begin(), pairs.end());
        for (size_t i = 0; i < pairs.size() && (i < 3 || std::get<0> (pairs[i]) < 2.5f); ++i)
        {
            const auto& [d, a, b] = pairs[i];
            std::cout << synth << ": " << a << " and " << b << " are " << juce::String (d, 2) << " dB apart" << std::endl;
        }
        // The chiptunes' major and minor arpeggios, one note apart, are the closest that are meant: 0.7
        if (! pairs.empty()) check (std::get<0> (pairs[0]) > 0.6f, synth + ": " + std::get<1> (pairs[0]) + " and " + std::get<2> (pairs[0]) + " aren't the same sound");
    }
}
}

EK_TEST ("ready-made sounds: analog monos")   { soundsOf (library, "Synths: analog monos"); }
EK_TEST ("ready-made sounds: analog polys")   { soundsOf (library, "Synths: analog polys"); }
EK_TEST ("ready-made sounds: chiptune")       { soundsOf (library, "Synths: chiptune"); }
EK_TEST ("ready-made sounds: digital")        { soundsOf (library, "Synths: digital"); }
EK_TEST ("ready-made sounds: virtual analog") { soundsOf (library, "Synths: virtual analog"); }
