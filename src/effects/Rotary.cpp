#include "Rotary.h"

namespace ek
{

static constexpr float twoPi = juce::MathConstants<float>::twoPi;

void RotarySpeaker::Filter::run (float in, float g, float& low, float& high)
{
    constexpr float k = juce::MathConstants<float>::sqrt2;
    const auto v3 = in - s2, v1 = (s1 + g * v3) / (1.0f + g * (g + k)), v2 = s2 + g * v1;
    s1 = 2.0f * v1 - s1;
    s2 = 2.0f * v2 - s2;
    low = v2;
    high = in - k * v1 - v2;
}

static float hornTarget (RotarySpeaker::Speed s) { return s == RotarySpeaker::Speed::fast ? 6.7f : s == RotarySpeaker::Speed::slow ? 0.83f : 0.0f; }
static float drumTarget (RotarySpeaker::Speed s) { return s == RotarySpeaker::Speed::fast ? 5.7f : s == RotarySpeaker::Speed::slow ? 0.67f : 0.0f; }

void RotarySpeaker::prepare (double sampleRate, Speed s)
{
    rate = (float) sampleRate;
    cross = std::tan (juce::MathConstants<float>::pi * 800.0f / rate);
    hornHz = hornTarget (s);
    drumHz = drumTarget (s);
    reset();
}

void RotarySpeaker::reset()
{
    split = lows = highs = {};
    hornLine.fill (0.0f);
    drumLine.fill (0.0f);
    horn = {};
    drum = {};
    top = 0.0f;
    fresh = true;
}

/** Between samples, by a curve through the four nearest. A straight line would dull the sound
    in time with the rotor. */
static float read (const std::array<float, 2048>& line, int at, float delay, int mask)
{
    const auto i = (int) delay;
    const auto f = delay - (float) i;
    const auto x = [&] (int d) { return line[(size_t) ((at - i - d) & mask)]; };
    const auto a = x (-1), b = x (0), c = x (1), d = x (2);
    return b + 0.5f * f * (c - a + f * (2.0f * a - 5.0f * b + 4.0f * c - d + f * (3.0f * (b - c) + d - a)));
}

void RotarySpeaker::process (float* left, float* right, int total, const Settings& s)
{
    const auto topPole = 1.0f - std::exp (-twoPi * 7500.0f / rate), dullPole = 1.0f - std::exp (-twoPi * 2200.0f / rate);
    const auto hornGoal = hornTarget (s.speed), drumGoal = drumTarget (s.speed);

    for (int done = 0; done < total; done += chunk)
    {
        const auto n = juce::jmin (chunk, total - done);
        const auto seconds = (float) n / rate;
        const auto approach = [&] (float& now, float goal, float up, float down)
        {
            now += (goal - now) * (1.0f - std::exp (-seconds / ((goal > now ? up : down) * s.inertia)));
        };
        approach (hornHz, hornGoal, 0.35f, 0.55f);
        approach (drumHz, drumGoal, 1.6f, 1.4f);
        hornTurns += hornHz * seconds; hornTurns -= std::floor (hornTurns);
        drumTurns -= drumHz * seconds; drumTurns -= std::floor (drumTurns); // the other way round

        // How far each way to a microphone is now, and how directly the rotor faces it
        const auto aim = [this] (float turns, float radius, float extra, float levelBehind, float gain)
        {
            constexpr float away = 0.5f, sound = 343.0f; // metres, and metres in a second
            const auto c = std::cos (twoPi * turns), facing = 0.5f + 0.5f * c;
            Path p;
            p.delay = 2.0f + rate * ((std::sqrt (away * away + radius * radius - 2.0f * away * radius * c) - (away - radius)) / sound + extra);
            p.level = gain * (levelBehind + (1.0f - levelBehind) * facing);
            p.shine = facing * std::sqrt (facing);
            return p;
        };
        std::array<std::array<Path, 2>, 2> hornTo;
        std::array<Path, 2> drumTo;
        for (size_t m = 0; m < 2; ++m)
        {
            const auto side = (m == 0 ? -0.19f : 0.19f) * s.width;
            hornTo[m][0] = aim (hornTurns + side, 0.19f, 0.0f, 0.3f, 1.25f);
            hornTo[m][1] = aim (0.57f - hornTurns + side, 0.19f, 0.0021f, 0.3f, 0.35f);
            drumTo[m] = aim (drumTurns + side, 0.1f, 0.0f, 0.55f, 1.3f);
        }
        const auto hornLevelTo = juce::jmin (1.0f, 2.0f * s.balance), drumLevelTo = juce::jmin (1.0f, 2.0f - 2.0f * s.balance);
        if (std::exchange (fresh, false)) { horn = hornTo; drum = drumTo; hornLevel = hornLevelTo; drumLevel = drumLevelTo; }

        for (int i = 0; i < n; ++i)
        {
            const auto left1 = (float) (n - i);
            const auto glide = [left1] (float& now, float to) { now += (to - now) / left1; }; // arrives with the last sample
            glide (hornLevel, hornLevelTo);
            glide (drumLevel, drumLevelTo);

            float low, high, unused;
            split.run (0.5f * (left[done + i] + right[done + i]), cross, low, high);
            lows.run (low, cross, low, unused);
            highs.run (high, cross, unused, high);
            top += (high - top) * topPole; // a horn gives out above this
            at = (at + 1) & mask;
            hornLine[(size_t) at] = top * hornLevel;
            drumLine[(size_t) at] = low * drumLevel;

            float out[2];
            for (size_t m = 0; m < 2; ++m)
            {
                auto& d = drum[m];
                glide (d.delay, drumTo[m].delay);
                glide (d.level, drumTo[m].level);
                out[m] = read (drumLine, at, d.delay, mask) * d.level;
                for (size_t k = 0; k < 2; ++k)
                {
                    auto& h = horn[m][k];
                    glide (h.delay, hornTo[m][k].delay);
                    glide (h.level, hornTo[m][k].level);
                    glide (h.shine, hornTo[m][k].shine);
                    const auto x = read (hornLine, at, h.delay, mask);
                    h.dull += (x - h.dull) * dullPole; // turned away, its brightness goes first
                    out[m] += (h.dull + (x - h.dull) * h.shine) * h.level;
                }
            }
            left[done + i] = out[0];
            right[done + i] = out[1];
        }
    }
    shownHorn = hornTurns;
    shownDrum = drumTurns;
    shownSpeed = hornHz;
}

void RotarySpeaker::draw (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour) const
{
    const auto size = juce::jmin (r.getHeight(), r.getWidth() * 0.4f);
    const auto gap = size * 0.35f;
    auto row = r.withSizeKeepingCentre (2.0f * size + gap, size);
    const auto rotor = [&] (juce::Rectangle<float> box, float turns, bool isHorn)
    {
        const auto c = box.getCentre();
        const auto radius = size * 0.46f, angle = twoPi * turns;
        g.setColour (colour.withAlpha (0.25f));
        g.drawEllipse (box.reduced (size * 0.04f), 1.5f);
        juce::Path p;
        if (isHorn)
        {
            p.addTriangle (c.x, c.y, c.x + radius * 0.9f, c.y - radius * 0.34f, c.x + radius * 0.9f, c.y + radius * 0.34f);
            p.addRoundedRectangle (c.x - radius * 0.8f, c.y - radius * 0.09f, radius * 0.8f, radius * 0.18f, 2.0f); // the other bell is only a counterweight
        }
        else
        {
            p.addPieSegment (c.x - radius * 0.85f, c.y - radius * 0.85f, radius * 1.7f, radius * 1.7f, twoPi * 0.25f - 1.1f, twoPi * 0.25f + 1.1f, 0.35f);
        }
        g.setColour (colour.withAlpha (0.9f));
        g.fillPath (p, juce::AffineTransform::rotation (angle, c.x, c.y));
        g.fillEllipse (juce::Rectangle<float> (radius * 0.28f, radius * 0.28f).withCentre (c));
    };
    rotor (row.removeFromLeft (size), shownHorn, true);
    rotor (row.removeFromRight (size), shownDrum, false);
}

//==============================================================================
namespace
{
class Rotary final : public Module
{
public:
    Rotary() : Module ({ "rotary", "Rotary", "Spinning speaker. The mod wheel switches its speed.", 0xffe0a070 })
    {
        Param::Spec s;
        s.id = "speed"; s.name = "Speed";
        s.kind = Param::Kind::choice; s.steps = 3; s.defaultValue = 0.5f;
        s.toNatural = [] (float n) { return std::round (n * 2.0f); };
        s.toText = [f = s.toNatural] (float n) -> juce::String { const auto i = (int) f (n); return i == 0 ? "Stopped" : i == 1 ? "Slow" : "Fast"; };
        speed = &add (std::move (s));
        balance = &add (Param::percent ("balance", "Horn", 0.5f));
        width = &add (Param::percent ("width", "Width", 0.7f));
        inertia = &add (Param::logarithmic ("inertia", "Spin-up", 0.3f, 3.0f, 1.0f, "x"));
    }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::picture;
        g.live = true;
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r) { speaker.draw (to, r, juce::Colour (info.accent)); };
        return { { "Rotary", { { { "Horn and drum", 1.0f, { { { "speed", "" } },
                                                            { { "balance", "Horn" }, { "width", "Width" }, { "inertia", "Spin-up" } } }, g } } } } };
    }

    void prepareToPlay (double sr, int) override { speaker.prepare (sr, wanted()); }
    void reset() override { speaker.reset(); }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& midi) override
    {
        for (const auto e : midi)
            if (const auto m = e.getMessage(); m.isControllerOfType (1)) wheelUp = m.getControllerValue() >= 64;
        speaker.process (b.getWritePointer (0), b.getWritePointer (1), b.getNumSamples(),
                         { wanted(), balance->get(), width->get(), inertia->natural() });
    }

private:
    RotarySpeaker::Speed wanted() const
    {
        const auto s = (RotarySpeaker::Speed) speed->choiceIndex();
        return wheelUp ? RotarySpeaker::other (s) : s;
    }

    Param *speed, *balance, *width, *inertia;
    RotarySpeaker speaker;
    bool wheelUp = false;
};
}

std::unique_ptr<Module> createRotary() { return std::make_unique<Rotary>(); }

} // namespace ek
