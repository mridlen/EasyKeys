#include "VocoderEffect.h"
#include "Effects.h"
#include "EffectTools.h"

namespace ek
{
using namespace tools;

std::unique_ptr<Module> createVocoder() { return std::make_unique<VocoderEffect>(); }

VocoderEffect::VocoderEffect() : Module ({ "vocoder-effect", "Vocoder", "Sing or talk, and this sound gets your words", 0xffff7fa8 })
{
    input = &add (Param::choice ("voice", "Listens to", { "1st input", "2nd input", "3rd input", "4th input" }, 0));
    bands = &add (Param::choice ("bands", "Bands", { "10", "16", "24", "40" }, 2));
    smooth = &add (Param::logarithmic ("smooth", "Smoothness", 5.0f, 500.0f, 20.0f, "ms"));
    formant = &add (Param::linear ("formant", "Voice shift", -12.0f, 12.0f, 0.0f, "st", 1));
    consonants = &add (Param::percent ("consonants", "Consonants", 0.5f));
    even = &add (Param::percent ("even", "Even out", 0.6f));
    bright = &add (Param::percent ("bright", "Brightness", 0.5f));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 24.0f, 0.0f, "dB", 1));
    mix = &add (Param::percent ("mix", "Mix", 1.0f));
    setBands (bandsFor (2));
}

juce::String VocoderEffect::status() const
{
    if (! afterKeys) return "This one goes on a sound you play, which then gets the words of an input";
    return vocoderStatus (heard, voice(), input->text());
}

Module::Remedy VocoderEffect::remedy() const { return afterKeys ? vocoderRemedy (heard, voice()) : Remedy::none; }

std::vector<Page> VocoderEffect::panel()
{
    Graph g;
    g.type = Graph::Type::picture;
    g.live = true;
    g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r) { drawVocoderBands (to, r, shown.data(), numShown, juce::Colour (info.accent)); };
    return { { "Vocoder", { {
        { "Your voice: deep to bright", 1.2f, { { { "voice", "" }, { "bands", "Bands" } },
                                                { { "smooth", "Smoothness" }, { "formant", "Voice shift" }, { "consonants", "Consonants" } } }, g },
        { "The sound that sings", 1.0f, { {}, { { "even", "Even out" }, { "bright", "Brightness" }, { "volume", "Volume" }, { "mix", "Mix" } } } } } } } };
}

std::vector<Module::FactoryPreset> VocoderEffect::factoryPresets() const
{
    return { { "Clear Words", { { "bands", 3 }, { "smooth", 12 }, { "consonants", 0.7f }, { "even", 0.8f }, { "bright", 0.55f } } },
             { "Classic", { { "bands", 1 }, { "smooth", 20 }, { "consonants", 0.5f }, { "even", 0.6f } } },
             { "Robot", { { "bands", 0 }, { "smooth", 8 }, { "consonants", 0.35f }, { "even", 0.5f } } },
             { "Smeared Choir", { { "bands", 2 }, { "smooth", 160 }, { "consonants", 0.2f }, { "even", 0.6f }, { "bright", 0.45f } } },
             { "Giant", { { "bands", 2 }, { "formant", -6 }, { "smooth", 30 }, { "consonants", 0.4f } } },
             { "Tiny", { { "bands", 2 }, { "formant", 6 }, { "smooth", 15 }, { "consonants", 0.5f } } },
             { "Behind the Sound", { { "bands", 2 }, { "smooth", 25 }, { "consonants", 0.6f }, { "mix", 0.45f } } } };
}

void VocoderEffect::setBands (int n)
{
    bank.set (n, rate);
    numShown = n;
    loudness.fill (0.0f);
    balance.fill (1.0f);
    float sum = 0.0f;
    for (size_t b = 0; b < (size_t) n; ++b) sum += wanted[b] = std::pow (bank.hz[b] / 700.0f, -0.5f); // about that of a saw
    for (size_t b = 0; b < (size_t) n; ++b) wanted[b] *= (float) n / sum;
}

void VocoderEffect::prepareToPlay (double sr, int)
{
    rate = (float) sr;
    duck.reset (sr, 0.008);
    for (auto* s : { &loud, &blend, &there }) s->reset (sr, 0.03);
    duck.setCurrentAndTargetValue (1.0f);
    loud.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (volume->natural()));
    blend.setCurrentAndTargetValue (mix->get());
    there.setCurrentAndTargetValue (0.0f);
    bank.shift = formant->natural();
    bank.tilt = bright->get();
    hissNow = consonants->get();
    setBands (bandsFor (bands->choiceIndex()));
    reset();
}

void VocoderEffect::reset()
{
    bank.clear();
    loudness.fill (0.0f);
    balance.fill (1.0f);
    hiss1 = hiss2 = presence = 0.0f;
}

/** A piano or an organ has little up where words are told apart. This brings each band nearer to what a
    saw would have there, for the same loudness in all. */
void VocoderEffect::evenOut (float amount)
{
    float mean = 0.0f;
    for (size_t b = 0; b < (size_t) bank.count; ++b) mean += loudness[b];
    mean /= (float) bank.count;
    for (size_t b = 0; b < (size_t) bank.count; ++b)
    {
        const auto want = mean * wanted[b];
        balance[b] = amount <= 0.0f ? 1.0f : std::pow ((want + 1.0e-5f) / (loudness[b] + 0.05f * want + 1.0e-5f), amount);
    }
}

void VocoderEffect::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const auto total = buffer.getNumSamples();
    heard = feed.count * 2 + (feed.live ? 1 : 0);
    const auto* voiceIn = feed.signal[(size_t) voice()];

    // With nobody to listen to, the sound goes through as it is rather than vanish. A layout that only
    // rings out has no voice any more, and stays as it was.
    if (feed.isPlayed) there.setTargetValue (voiceIn != nullptr ? 1.0f : 0.0f);

    const auto wantedBands = bandsFor (bands->choiceIndex());
    if (wantedBands != bank.count)
    {
        if (duck.getTargetValue() > 0.0f) duck.setTargetValue (0.0f);
        else if (! duck.isSmoothing())    setBands (wantedBands);
    }
    if (wantedBands == bank.count && duck.getTargetValue() == 0.0f) duck.setTargetValue (1.0f);
    loud.setTargetValue (juce::Decibels::decibelsToGain (volume->natural()));
    const auto fewer = 1.5f * std::pow ((float) bank.count / 10.0f, 0.9f); // the more bands, the less each of them has of either sound
    blend.setTargetValue (mix->get());

    const auto fall = bank.falling (smooth->natural(), rate), settle = bank.settling (smooth->natural(), rate);
    const auto glide = 1.0f - std::exp (-(float) chunk / (0.02f * rate));
    const auto hissHz = 1.0f - std::exp (-twoPi * 3500.0f / rate);
    const auto feel = 1.0f - std::exp (-1.0f / (0.03f * rate));

    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);
    for (int done = 0; done < total;)
    {
        const auto n = juce::jmin (chunk, total - done);
        hissNow += (consonants->get() - hissNow) * glide;
        if (const auto f = formant->natural(), t = bright->get(); std::abs (f - bank.shift) > 1.0e-3f || std::abs (t - bank.tilt) > 1.0e-4f)
        {
            bank.shift += (f - bank.shift) * glide;
            bank.tilt += (t - bank.tilt) * glide;
            bank.tune();
        }
        evenOut (even->get());

        for (int i = done; i < done + n; ++i)
        {
            const auto in = voiceIn != nullptr && std::isfinite (voiceIn[i]) ? voiceIn[i] : 0.0f;
            bank.listen (in, fall, settle);

            // Few sounds have anything to make an S or a T from, so the top bands get some hiss, as loud as the sound is
            seed = seed * 1664525u + 1013904223u;
            const auto white = (float) (juce::int32) seed * 4.6566129e-10f;
            hiss1 += (white - hiss1) * hissHz;
            const auto high = white - hiss1;
            hiss2 += (high - hiss2) * hissHz;
            presence += (0.5f * (std::abs (l[i]) + std::abs (r[i])) - presence) * feel;
            const auto hiss = juce::jmin (1.0f, 6.0f * presence) * (high - hiss2) * 0.5f * hissNow;

            Bank::Bands outL, outR;
            bank.mouthL.run (bank.speaking, l[i] + hiss, outL, bank.count);
            bank.mouthR.run (bank.speaking, r[i] + hiss, outR, bank.count);
            float sumL = 0.0f, sumR = 0.0f;
            for (size_t b = 0; b < (size_t) bank.count; ++b)
            {
                loudness[b] += (0.5f * (std::abs (outL[b]) + std::abs (outR[b])) - loudness[b]) * feel;
                const auto g = bank.level[b] * bank.gain[b] * balance[b];
                sumL += outL[b] * g;
                sumR += outR[b] * g;
            }
            const auto g = duck.getNextValue() * loud.getNextValue() * fewer;
            const auto isThere = there.getNextValue();
            const MixGains m (blend.getNextValue() * isThere);
            l[i] = l[i] * m.dry + sumL * g * m.wet;
            r[i] = r[i] * m.dry + sumR * g * m.wet;
        }
        done += n;
    }
    for (size_t b = 0; b < (size_t) bank.count; ++b) shown[b].store (bank.shown (b), std::memory_order_relaxed);
}

} // namespace ek
