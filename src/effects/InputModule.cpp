#include "InputModule.h"

namespace ek
{

static constexpr float gateOff = -80.0f, cutOff = 20.0f;

InputModule::InputModule() : Module ({ "input", "Input", "Microphone, guitar or line", 0xff6fdcb4, true })
{
    Param::Spec s;
    s.id = "source"; s.name = "Input";
    s.kind = Param::Kind::choice;
    s.steps = numMono + numPairs;
    s.toNatural = [] (float n) { return std::round (n * (float) (numMono + numPairs - 1)); };
    s.toText = [f = s.toNatural] (float n)
    {
        const auto i = (int) f (n);
        if (i < numMono) return "Input " + juce::String (i + 1);
        const auto first = (i - numMono) * 2 + 1;
        return "Stereo " + juce::String (first) + "+" + juce::String (first + 1);
    };
    input = &add (std::move (s));
    gain = &add (Param::linear ("gain", "Gain", -12.0f, 48.0f, 0.0f, "dB", 1));

    s = Param::logarithmic ("lowCut", "Low cut", cutOff, 400.0f, cutOff, "Hz");
    s.toText = [f = s.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : f (n); };
    lowCut = &add (std::move (s));
    s = Param::linear ("gate", "Gate", gateOff, -20.0f, gateOff, "dB");
    s.toText = [f = s.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : f (n); };
    gate = &add (std::move (s));
    comp = &add (Param::percent ("comp", "Compressor", 0.0f));
}

int InputModule::source() const { return (int) input->natural(); }
void InputModule::setSource (int i) { input->set ((float) i / (float) (numMono + numPairs - 1)); }

juce::String InputModule::status() const
{
    const auto have = connected.load(), i = source();
    const auto needed = i < numMono ? i + 1 : (i - numMono) * 2 + 2;
    if (have < 0 || needed <= have) return {};
    if (have == 0) return "No audio input is open. Choose one under Settings.";
    return "The sound card has only " + juce::String (have) + (have == 1 ? " input" : " inputs");
}

/** One knob: more of it lowers the threshold, steepens the slope and makes up the level. */
float InputModule::compressed (float db) const
{
    const auto a = comp->get();
    const auto threshold = -32.0f * a, slope = 1.0f - 1.0f / (1.0f + 3.0f * a);
    constexpr float knee = 8.0f;
    const auto over = db - threshold;
    const auto bent = over <= -knee ? 0.0f : over >= knee ? over : (over + knee) * (over + knee) / (4.0f * knee);
    return db - bent * slope + 10.0f * a;
}

std::vector<Page> InputModule::panel()
{
    Graph g;
    g.type = Graph::Type::curve;
    g.watched = { "gate", "comp" };
    g.dragX = "gate";
    g.dragY = "comp";
    g.curve = [this] (float x)
    {
        const auto db = -80.0f + 80.0f * x;
        if (gate->get() > 0.0f && db < gate->natural()) return 0.0f;
        return juce::jlimit (0.0f, 1.0f, (compressed (db) + 80.0f) / 90.0f);
    };
    return { { "Input", {
        { { "Where it comes from", 1.0f, { { { "source", "" } }, { { "gain", "Gain" }, { "lowCut", "Low cut" } } } },
          { "Gate and compressor: quiet to loud", 1.4f, { { { "gate", "Gate" }, { "comp", "Compressor" } } }, g } } } } };
}

void InputModule::prepareToPlay (double sr, int)
{
    level.reset (sr, 0.03);
    level.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (gain->natural()));
    amount.reset (sr, 0.03);
    amount.setCurrentAndTargetValue (comp->get());
    duck.reset (sr, 0.008);
    duck.setCurrentAndTargetValue (1.0f);
    playing = source();
    cut = lowCut->natural();
    reset();
}

void InputModule::reset()
{
    for (auto* s : { s1, s2 }) s[0] = s[1] = 0.0f;
    heard = loudness = 0.0f;
    open = gate->get() <= 0.0f;
    opening = open ? 1.0f : 0.0f;
    hold = 0;
}

void InputModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const auto n = buffer.getNumSamples();
    const auto sr = (float) getSampleRate();
    connected = feed.count;

    // Changing sockets jumps from one signal to another, so dip to silence in between
    if (const auto wanted = source(); wanted != playing)
    {
        if (duck.getTargetValue() > 0.0f)  duck.setTargetValue (0.0f);
        else if (! duck.isSmoothing())     playing = wanted;
    }
    if (playing == source() && duck.getTargetValue() == 0.0f) duck.setTargetValue (1.0f);

    const auto pair = playing >= numMono;
    const auto* left = feed.channel (pair ? (playing - numMono) * 2 : playing);
    const auto* right = pair ? feed.channel ((playing - numMono) * 2 + 1) : left;
    for (int ch = 0; ch < 2; ++ch)
        if (const auto* from = ch == 0 ? left : right) buffer.copyFrom (ch, 0, from, n);
        else                                           buffer.clear (ch, 0, n);

    level.setTargetValue (juce::Decibels::decibelsToGain (gain->natural()));
    amount.setTargetValue (comp->get());
    const auto gateDb = gate->natural();
    const auto gated = gate->get() > 0.0f;
    const auto openAt = juce::Decibels::decibelsToGain (gateDb), closeAt = openAt * 0.5f;
    const auto rate = [sr] (float seconds) { return 1.0f - std::exp (-1.0f / (seconds * sr)); };
    const auto forget = 1.0f - rate (0.02f), opens = rate (0.001f), closes = rate (0.06f), rises = rate (0.003f), falls = rate (0.1f);

    // Even when switched off this removes a constant offset, which some inputs have
    const auto from = cut;
    cut = lowCut->get() <= 0.0f ? 8.0f : lowCut->natural();

    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);
    float loudest = 0.0f, g = 0.0f, a1 = 0.0f;
    constexpr float k = juce::MathConstants<float>::sqrt2;
    for (int i = 0; i < n; ++i)
    {
        if (i % 16 == 0)
        {
            const auto hz = from + (cut - from) * (float) i / (float) n;
            g = std::tan (juce::MathConstants<float>::pi * hz / sr);
            a1 = 1.0f / (1.0f + g * (g + k));
        }
        const auto gn = level.getNextValue() * duck.getNextValue();
        float* const x[] { l + i, r + i };
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto in = std::isfinite (*x[ch]) ? *x[ch] * gn : 0.0f; // one bad sample would stay in the filters for good
            const auto v3 = in - s2[ch];
            const auto v1 = a1 * (s1[ch] + g * v3), v2 = s2[ch] + g * v1;
            s1[ch] = 2.0f * v1 - s1[ch];
            s2[ch] = 2.0f * v2 - s2[ch];
            *x[ch] = in - k * v1 - v2;
        }

        const auto now = juce::jmax (std::abs (l[i]), std::abs (r[i]));
        loudest = juce::jmax (loudest, now);

        heard = juce::jmax (now, heard * forget);
        if (! gated || heard > openAt)  { open = true; hold = (int) (0.08f * sr); }
        else if (heard < closeAt && --hold <= 0) open = false;
        opening += ((open ? 1.0f : 0.0f) - opening) * (open ? opens : closes);

        loudness += (now - loudness) * (now > loudness ? rises : falls);
        auto out = opening;
        if (const auto a = amount.getNextValue(); a > 0.0f)
        {
            const auto db = juce::Decibels::gainToDecibels (loudness, -100.0f);
            out *= juce::Decibels::decibelsToGain (compressed (db) - db);
        }
        l[i] *= out;
        r[i] *= out;
    }
    if (loudest > peak.load (std::memory_order_relaxed)) peak = loudest;
}

} // namespace ek
