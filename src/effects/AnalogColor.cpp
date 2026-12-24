#include "Effects.h"
#include "Tint.h"

// A little warmth, weight or shine, for finishing a sound. The Distortion is for hearing the distortion

namespace ek
{
namespace
{
using namespace tools;

class AnalogColor final : public Module
{
public:
    AnalogColor() : Module ({ "color", "Analog Color", "A little warmth, weight or shine, as from good studio equipment", 0xffffb38a, false, "Color" })
    {
        kind = &add (Param::choice ("kind", "Kind", { "Tube", "Transformer", "Console", "Exciter" }, Tint::tube));
        amount = &add (Param::percent ("amount", "Amount", 0.4f));
        auto shelf = [] (const char* id, const char* name)
        {
            auto s = Param::linear (id, name, -6.0f, 6.0f, 0.0f, "dB", 1);
            s.bipolar = true;
            return s;
        };
        body = &add (shelf ("body", "Body"));
        air = &add (shelf ("air", "Air"));
        level = &add (Param::linear ("level", "Level", -12.0f, 12.0f, 0.0f, "dB", 1));
        mix = &add (Param::percent ("mix", "Mix", 1.0f));
    }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::picture;
        g.dragX = "amount";
        g.watched = { "kind", "amount" };
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r) { draw (to, r); };
        return { { "Analog Color", { { { "The overtones it adds to a note", 1.0f,
            { { { "kind", "Kind" }, { "amount", "Amount" }, { "body", "Body" }, { "air", "Air" }, { "level", "Level" }, { "mix", "Mix" } } }, g } } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override
    {
        const auto tube = (float) Tint::tube, transformer = (float) Tint::transformer, console = (float) Tint::console, exciter = (float) Tint::exciter;
        return { { "Finishing Touch", { { "kind", console }, { "amount", 0.35f }, { "body", 0.5f }, { "air", 1 } } },
                 { "Warm Tubes", { { "kind", tube }, { "amount", 0.5f }, { "body", 1 }, { "air", -0.5f } } },
                 { "Glowing Tubes", { { "kind", tube }, { "amount", 0.85f }, { "body", 1.5f }, { "air", -1 }, { "level", 1 } } },
                 { "Iron Weight", { { "kind", transformer }, { "amount", 0.55f }, { "body", 1.5f } } },
                 { "Bass on Small Speakers", { { "kind", transformer }, { "amount", 0.9f }, { "body", -1 } } },
                 { "Big Console", { { "kind", console }, { "amount", 0.6f }, { "body", 1 }, { "air", 1.5f } } },
                 { "Hot Console", { { "kind", console }, { "amount", 1 }, { "body", 0.5f }, { "air", 0.5f }, { "level", 2 } } },
                 { "Silk on Top", { { "kind", exciter }, { "amount", 0.45f }, { "air", 1 } } },
                 { "Dull Sound Awake", { { "kind", exciter }, { "amount", 0.85f }, { "air", 3 } } },
                 { "Soft and Dark", { { "kind", tube }, { "amount", 0.45f }, { "body", 1.5f }, { "air", -4 } } } };
    }

    void prepareToPlay (double sr, int maxBlock) override
    {
        tint.prepare (sr, maxBlock);
        push.assign ((size_t) maxBlock, 0.0f);
        a.prepare (sr, wantedPush());
        out.prepare (sr, juce::Decibels::decibelsToGain (level->natural()));
        m.prepare (sr, mix->get());
        tune (1.0f);
        reset();
    }

    void reset() override { tint.reset(); low.clear(); high.clear(); }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto n = buffer.getNumSamples();
        a.setTargetValue (wantedPush());
        out.setTargetValue (juce::Decibels::decibelsToGain (level->natural()));
        m.setTargetValue (mix->get());
        tune (1.0f - std::exp (-(float) n / (0.03f * (float) getSampleRate())));
        for (int i = 0; i < n; ++i) push[(size_t) i] = a.getNextValue();

        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        const auto* extra = tint.process (l, r, push.data(), n, (Tint::Kind) kind->choiceIndex());
        for (int i = 0; i < n; ++i)
        {
            const auto g = out.getNextValue(), w = m.getNextValue();
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& x = (ch == 0 ? l : r)[i];
                const auto y = extra != nullptr ? x + extra->getSample (ch, i) : x;
                x += w * (high.tick (ch, low.tick (ch, y)) * g - x);
            }
        }
    }

private:
    float wantedPush() const { return 4.0f * std::pow (amount->get(), 1.5f); } // finer at the subtle end

    void tune (float far)
    {
        bodyNow += (body->natural() - bodyNow) * far;
        airNow += (air->natural() - airNow) * far;
        low.set (Biquad::lowShelf, 120.0f, 0.6f, bodyNow, getSampleRate());
        high.set (Biquad::highShelf, 9000.0f, 0.6f, airNow, getSampleRate());
    }

    /** How loud each overtone comes out for one tone, in the part of the sound that the kind works on. */
    void draw (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto accent = juce::Colour (info.accent);
        const auto k = (Tint::Kind) kind->choiceIndex();
        const auto loud = k == Tint::exciter ? 0.1f : 0.35f, more = Tint::emphasis (k); // there is less of the highs in a sound
        constexpr int turn = 64, last = 8;
        float wave[turn];
        for (int i = 0; i < turn; ++i)
            wave[i] = Tint::added (k, loud * more * std::sin (twoPi * (float) i / (float) turn), wantedPush() * Tint::strength (k)) / more;

        r = r.reduced (12.0f, 4.0f);
        const auto names = r.removeFromBottom (18.0f);
        const auto wide = r.getWidth() / (float) last;
        g.setFont (juce::FontOptions (12.0f));
        for (int h = 1; h <= last; ++h)
        {
            std::complex<float> sum;
            for (int i = 0; i < turn; ++i) sum += wave[i] * std::polar (1.0f, -twoPi * (float) (h * i) / (float) turn);
            const auto size = h == 1 ? 1.0f : 2.0f * std::abs (sum) / (float) turn / loud; // the note itself is always there
            const auto tall = juce::jlimit (0.0f, 1.0f, juce::jmap (juce::Decibels::gainToDecibels (size, -120.0f), -80.0f, 0.0f, 0.0f, 1.0f));
            const auto x = r.getX() + wide * (float) (h - 1);
            const auto column = juce::Rectangle<float> (x, r.getY(), wide, r.getHeight()).withSizeKeepingCentre (juce::jmin (36.0f, wide * 0.6f), r.getHeight());
            g.setColour (accent.withAlpha (0.08f));
            g.fillRoundedRectangle (column, 3.0f);
            g.setColour (accent.withAlpha (h == 1 ? 0.35f : 1.0f));
            g.fillRoundedRectangle (column.withTop (column.getBottom() - column.getHeight() * tall), 3.0f);
            g.setColour (accent.withAlpha (0.7f));
            g.drawText (h == 1 ? juce::String ("Note") : juce::String (h), juce::Rectangle<float> (x, names.getY(), wide, names.getHeight()), juce::Justification::centred);
        }
    }

    Param *kind, *amount, *body, *air, *level, *mix;
    Tint tint;
    std::vector<float> push;
    Smooth a, out, m;
    Biquad low, high;
    float bodyNow = 0.0f, airNow = 0.0f;
};
} // namespace

std::unique_ptr<Module> createAnalogColor() { return std::make_unique<AnalogColor>(); }

} // namespace ek
