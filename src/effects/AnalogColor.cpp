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
                 { "Glowing Tubes", { { "kind", tube }, { "amount", 0.85f }, { "body", 1.5f }, { "air", -1 } } },
                 { "Iron Weight", { { "kind", transformer }, { "amount", 0.55f }, { "body", 1.5f } } },
                 { "Bass on Small Speakers", { { "kind", transformer }, { "amount", 0.9f }, { "body", -1 } } },
                 { "Big Console", { { "kind", console }, { "amount", 0.6f }, { "body", 1 }, { "air", 1.5f } } },
                 { "Hot Console", { { "kind", console }, { "amount", 1 }, { "body", 0.5f }, { "air", 0.5f } } },
                 { "Silk on Top", { { "kind", exciter }, { "amount", 0.45f }, { "air", 1 } } },
                 { "Dull Sound Awake", { { "kind", exciter }, { "amount", 0.85f }, { "air", 3 } } },
                 { "Soft and Dark", { { "kind", tube }, { "amount", 0.45f }, { "body", 1.5f }, { "air", -4 } } } };
    }

    void prepareToPlay (double sr, int maxBlock) override
    {
        tint.tubeLean = lean;
        tint.prepare (sr, maxBlock);
        push.assign ((size_t) maxBlock, 0.0f);
        lifts.assign ((size_t) maxBlock, 1.0f);
        middle.set (Biquad::highPass, Tint::exciterFrom, 0.7f, 0.0f, sr);
        a.prepare (sr, wantedPush());
        out.prepare (sr, juce::Decibels::decibelsToGain (level->natural()));
        m.prepare (sr, mix->get());
        tune (1.0f);
        reset();
    }

    void reset() override
    {
        tint.reset(); low.clear(); high.clear(); middle.clear();
        whole = band = went = came = 0.0f;
        keen = lift = 1.0f;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto n = buffer.getNumSamples();
        a.setTargetValue (wantedPush());
        out.setTargetValue (juce::Decibels::decibelsToGain (level->natural()));
        m.setTargetValue (mix->get());
        tune (1.0f - std::exp (-(float) n / (0.03f * (float) getSampleRate())));
        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        const auto k = (Tint::Kind) kind->choiceIndex();
        const auto sr = (float) getSampleRate();
        const auto pace = [sr] (float seconds) { return 1.0f - std::exp (-1.0f / (seconds * sr)); };
        const auto rise = pace (0.005f), fall = pace (0.8f), settle = pace (0.005f), slow = pace (0.3f);

        // The curve is set for how loud the sound is, or a soft one would never reach the bend in it. Not all the
        // way, so that playing harder still colours more
        for (int i = 0; i < n; ++i)
        {
            const auto follow = [rise, fall] (float& level, float x, float y)
            {
                const auto now = 0.5f * (x * x + y * y);
                level += (now - level) * (now > level ? rise : fall);
            };
            follow (whole, l[i], r[i]);
            follow (band, middle.tick (0, l[i]), middle.tick (1, r[i]));
            const auto heard = std::sqrt (k == Tint::exciter ? band : whole);
            keen += (std::pow (usual / juce::jmax (0.02f, heard), 0.8f) - keen) * settle;
            push[(size_t) i] = a.getNextValue() * keen;
            lifts[(size_t) i] = lift += ((k == Tint::exciter ? juce::jlimit (2.0f, 20.0f, 1.9f * std::sqrt (whole / (band + 1.0e-9f))) : 1.0f) - lift) * settle;
        }

        const auto* extra = tint.process (l, r, push.data(), n, k);
        for (int i = 0; i < n; ++i)
        {
            const auto w = m.getNextValue(), add = lifts[(size_t) i];
            const auto wetL = extra != nullptr ? l[i] + add * extra->getSample (0, i) : l[i], wetR = extra != nullptr ? r[i] + add * extra->getSample (1, i) : r[i];
            // As loud after it as before, so that switching it on and off compares the tone alone
            went += (l[i] * l[i] + r[i] * r[i] - went) * slow;
            came += (wetL * wetL + wetR * wetR - came) * slow;
            const auto g = out.getNextValue() * juce::jlimit (0.5f, 2.0f, std::sqrt ((went + 1.0e-7f) / (came + 1.0e-7f)));
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& x = (ch == 0 ? l : r)[i];
                x += w * (high.tick (ch, low.tick (ch, ch == 0 ? wetL : wetR)) * g - x);
            }
        }
    }

private:
    static constexpr float lean = 4.0f;    // a tube stays with the octaves, however far it is pushed
    static constexpr float usual = 0.35f; // how loud a sound the curve is made for

    float wantedPush() const
    {
        const auto more = kind->choiceIndex() == Tint::transformer ? 1.8f : 1.0f;
        return 6.0f * more * std::pow (amount->get(), 1.25f); // finer at the subtle end
    }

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
        const auto loud = usual, more = Tint::emphasis (k);
        constexpr int turn = 64, last = 8;
        float wave[turn];
        for (int i = 0; i < turn; ++i)
            wave[i] = Tint::added (k, loud * more * std::sin (twoPi * (float) i / (float) turn), wantedPush() * Tint::strength (k), lean) / more;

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
    std::vector<float> push, lifts;
    Smooth a, out, m;
    Biquad low, high, middle;
    float whole = 0.0f, band = 0.0f, went = 0.0f, came = 0.0f, keen = 1.0f, lift = 1.0f; // powers, and what follows from them
    float bodyNow = 0.0f, airNow = 0.0f;
};
} // namespace

std::unique_ptr<Module> createAnalogColor() { return std::make_unique<AnalogColor>(); }

} // namespace ek
