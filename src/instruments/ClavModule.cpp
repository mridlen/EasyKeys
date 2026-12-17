#include "ClavModule.h"
#include "../effects/EffectTools.h"
#include <complex>

namespace ek
{

using tools::twoPi;
static constexpr int chunk = 16; // samples between updates
static constexpr float stiffness = -0.3f;

// Soft, medium, treble and brilliant: where each switch's filter is, and how much it gives
static constexpr float toneHz[] { 420.0f, 1000.0f, 1500.0f, 3200.0f }, toneLevel[] { 1.0f, 0.9f, 1.0f, 1.5f };

ClavModule::ClavModule() : Module ({ "clav", "Electric Clav", "Struck strings, two pickups and tone switches", 0xffd8c04a, true })
{
    const juce::StringArray places { "Neck", "Bridge", "Both", "Opposed" };
    Param::Spec s;
    s.id = "pickups"; s.name = "Pickups";
    s.kind = Param::Kind::choice;
    s.steps = places.size();
    s.defaultValue = 2.0f / 3.0f;
    s.toNatural = [] (float n) { return std::round (n * 3.0f); };
    s.toText = [places] (float n) { return places[(int) std::round (n * 3.0f)]; };
    pickups = &add (std::move (s));
    tones[0] = &add (Param::toggle ("soft", "Soft", false));
    tones[1] = &add (Param::toggle ("medium", "Medium", true));
    tones[2] = &add (Param::toggle ("treble", "Treble", true));
    tones[3] = &add (Param::toggle ("brilliant", "Brilliant", true));
    mute = &add (Param::percent ("mute", "Mute", 0.0f));
    decay = &add (Param::logarithmic ("decay", "Ring", 0.25f, 4.0f, 1.0f, "x"));
    hammer = &add (Param::percent ("hammer", "Hammer", 0.5f));
    touch = &add (Param::percent ("touch", "Touch", 0.6f));
    keyNoise = &add (Param::percent ("keyNoise", "Release", 0.4f));
    growl = &add (Param::percent ("growl", "Growl", 0.25f));
    age = &add (Param::percent ("age", "Age", 0.25f));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
}

static std::pair<float, float> pickupGains (int choice)
{
    static constexpr std::pair<float, float> gains[] { { 1.0f, 0.0f }, { 0.0f, 1.5f }, { 0.7f, 1.0f }, { 1.1f, -1.6f } };
    return gains[choice];
}

float ClavModule::response (float hz) const
{
    const auto f = [hz] (int i)
    {
        const std::complex<float> s (0.0f, hz / toneHz[i]);
        const auto all = s * s + 1.414f * s + 1.0f;
        return toneLevel[i] * (i == 0 ? 1.0f / all : i == 1 ? 1.414f * s / all : s * s / all);
    };
    std::complex<float> sum;
    auto any = false;
    for (int i = 0; i < numTones; ++i) if (tones[i]->isOn()) { sum += f (i); any = true; }
    if (! any) sum = 1.0f;
    const auto [n, b] = pickupGains (pickups->choiceIndex());
    const auto turn = juce::MathConstants<float>::pi * hz / 261.6f; // as for middle C
    return std::abs (sum) * std::abs (n * std::sin (turn * 0.32f) + b * std::sin (turn * 0.14f));
}

std::vector<Page> ClavModule::panel()
{
    juce::StringArray watched { "pickups" };
    for (auto* t : tones) watched.add (t->spec.id);
    auto graph = tools::curveGraph ([this] (float x)
    {
        const auto level = juce::Decibels::gainToDecibels (response (60.0f * std::pow (200.0f, x)), -60.0f);
        return juce::jlimit (0.0f, 1.0f, (level + 36.0f) / 48.0f);
    }, watched);
    return { { "Clav", {
        { { "What the pickups hear, from low to high", 1.0f, { { { "pickups", "" } }, { { "soft", "Soft" }, { "medium", "Medium" }, { "treble", "Treble" }, { "brilliant", "Brilliant" } } }, graph } },
        { { "Strings", 1.0f, { { { "mute", "Mute" }, { "decay", "Ring" }, { "age", "Age" } } } },
          { "Keys", 1.0f, { { { "hammer", "Hammer" }, { "touch", "Touch" }, { "keyNoise", "Release" } } } },
          { "Output", 0.7f, { { { "growl", "Growl" }, { "volume", "Volume" } } } } } } } };
}

//==============================================================================
ClavModule::Filter::Out ClavModule::Filter::next (float x)
{
    const auto high = (x - (k + g) * a - b) / (1.0f + g * (g + k));
    const auto band = g * high + a, low = g * band + b;
    a = g * high + band;
    b = g * band + low;
    return { low, k * band, high };
}

float ClavModule::noise()
{
    seed = seed * 1664525u + 1013904223u;
    return (float) (seed >> 8) / 8388608.0f - 1.0f;
}

void ClavModule::prepareToPlay (double sr, int)
{
    rate = (float) sr;
    for (int i = 0; i < numStrings; ++i)
    {
        auto& s = strings[(size_t) i];
        const auto up = (float) i / (float) (numStrings - 1);
        s.period = rate / (440.0f * std::pow (2.0f, (float) (lowest + i - 69) / 12.0f));
        s.wave.assign ((size_t) juce::nextPowerOfTwo ((int) (s.period * 1.15f) + 8), 0.0f); // room for the pitch wheel
        s.mask = (int) s.wave.size() - 1;
        s.neck = 0.22f + 0.2f * up;     // the pickups are straight and the strings get shorter
        s.bridge = 0.08f + 0.12f * up;
    }
    for (int i = 0; i < numTones; ++i)
    {
        filters[(size_t) i].g = std::tan (juce::MathConstants<float>::pi * toneHz[i] / rate);
        filters[(size_t) i].k = 1.414f;
    }
    auto any = false;
    for (int i = 0; i < numTones; ++i) { toneGain[(size_t) i] = tones[i]->isOn() ? toneLevel[i] : 0.0f; any = any || tones[i]->isOn(); }
    toneGain[numTones] = any ? 0.0f : 1.0f;
    std::tie (neckGain, bridgeGain) = pickupGains (pickups->choiceIndex());
    muting = mute->get();
    length = decay->natural();
    worn = age->get();
    push = std::pow (12.0f, growl->get());
    loud.reset (sr, 0.03);
    loud.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (volume->natural()));
    bend = 1.0f;
    pedal = false;
    reset();
}

void ClavModule::reset()
{
    for (auto& s : strings)
    {
        if (s.sounding) std::fill (s.wave.begin(), s.wave.end(), 0.0f);
        s.sounding = s.down = s.pedalled = false;
        s.damped = 1.0f;
        s.smooth = s.hit = 0.0f;
        std::fill (std::begin (s.stiff), std::end (s.stiff), 0.0f);
    }
    for (auto& f : filters) f.a = f.b = 0.0f;
    dc = 0.0f;
}

void ClavModule::strike (String& s, float velocity)
{
    const auto sense = touch->get();
    const auto force = 1.0f - sense + sense * velocity;
    const auto i = (int) (&s - strings.data());
    const auto up = (float) i / (float) (numStrings - 1);

    // A harder blow is over sooner, which makes it brighter as well as louder
    const auto seconds = 0.0008f * std::pow (0.2f, hammer->get()) * std::pow (2.2f, 1.0f - 2.0f * velocity * sense) * (1.3f - 0.6f * up);
    s.hit = 1.0f;
    s.hitStep = 1.0f / juce::jmax (4.0f, seconds * rate);
    s.struck = std::pow (force, 1.5f);
    s.hitSize = s.struck * 0.00036f / juce::jmax (seconds, 4.0f / rate);
    if (! s.sounding)
    {
        s.sounding = true;
        s.damped = 0.0f;
        tune (s, true);
    }
    s.quiet = 0;
}

void ClavModule::letGo (String& s)
{
    s.pedalled = false;
    if (! s.sounding) return;
    // The string comes off the anvil, which is a small blow of its own
    s.hit = 1.0f;
    s.hitStep = 1.0f / (0.0008f * rate);
    s.hitSize = -0.2f * keyNoise->get() * (0.3f + 0.7f * s.struck);
    s.quiet = 0;
}

void ClavModule::handle (const juce::MidiMessage& m)
{
    const auto string = [&]() -> String&
    {
        auto k = m.getNoteNumber() - lowest;
        while (k < 0) k += 12; // notes beyond the keyboard come back an octave nearer
        while (k >= numStrings) k -= 12;
        return strings[(size_t) k];
    };
    if (m.isNoteOn())
    {
        auto& s = string();
        s.down = true;
        s.pedalled = false;
        strike (s, m.getFloatVelocity());
    }
    else if (m.isNoteOff())
    {
        auto& s = string();
        if (! s.down) return;
        s.down = false;
        if (pedal) s.pedalled = true;
        else       letGo (s);
    }
    else if (m.isControllerOfType (64))
    {
        pedal = m.getControllerValue() >= 64;
        if (! pedal) for (auto& s : strings) if (s.pedalled) letGo (s);
    }
    else if (m.isPitchWheel())
    {
        bend = std::pow (2.0f, (float) (m.getPitchWheelValue() - 8192) / 8192.0f / 6.0f);
        bent = true;
    }
    else if (m.isAllNotesOff()) { for (auto& s : strings) if (s.down || s.pedalled) { s.down = false; letGo (s); } }
    else if (m.isAllSoundOff()) { pedal = false; reset(); }
}

/** Works out the loop for a string: how much is lost on each round trip, of everything and of
    the high frequencies, and how long the delay has to be for it to be in tune after that. */
void ClavModule::tune (String& s, bool jump)
{
    const auto i = (int) (&s - strings.data());
    const auto shift = std::sin ((float) i * 12.9898f) * 43758.547f, luck = 2.0f * (shift - std::floor (shift)) - 1.0f; // always the same for a key
    const auto old = worn;
    const auto period = s.period / bend * std::pow (2.0f, luck * old * 10.0f / 1200.0f);
    s.level = (1.15f - 0.5f * (float) i / (float) numStrings) * (1.0f - 0.25f * old * (0.5f + 0.5f * std::sin ((float) i * 7.7f)));

    // Seconds to die away by 60 dB, for the whole and for what is around 3 kHz
    const auto blend = [] (float from, float to, float amount) { return from * std::pow (to / from, amount); };
    auto whole = 7.0f * std::pow (2.0f, -(float) (i + lowest - 29) / 24.0f) * length;
    auto high = 2.6f * std::pow (2.0f, -(float) (i + lowest - 29) / 48.0f) * length * (1.0f - 0.7f * old);
    whole = blend (whole, 0.11f, std::sqrt (muting));
    high = blend (high, 0.03f, std::sqrt (muting));
    whole = blend (whole, juce::jmin (whole, 0.07f), s.damped);
    high = blend (high, juce::jmin (high, 0.02f), s.damped);

    const auto w = twoPi / period;
    const auto q = juce::jmax (1.0e-4f, 6.9f / high * period / rate / (1.0f - std::cos (twoPi * 3000.0f / rate)));
    s.dull = juce::jmin (1.0f + 0.5f / q - std::sqrt (1.0f / q + 0.25f / (q * q)), 0.12f * period / (1.0f + 0.12f * period));

    using C = std::complex<float>;
    const auto z = std::polar (1.0f, -w);
    const auto filter = (1.0f - s.dull) / (C (1.0f) - s.dull * z);
    const auto pass = (stiffness + z) / (C (1.0f) + stiffness * z);
    s.keep = juce::jmin (0.99995f, std::exp (-6.9f * period / rate / whole) / std::abs (filter));
    const auto goal = juce::jmax (2.0f, period + (std::arg (filter) + 2.0f * std::arg (pass)) / w);
    if (jump) s.delay = goal;
    s.delayGoal = goal;
}

void ClavModule::play (String& s, float* neck, float* bridge, int n)
{
    const auto goal = s.down || s.pedalled ? 0.0f : 1.0f;
    if (s.damped != goal)
    {
        s.damped += (goal - s.damped) * (1.0f - std::exp (-(float) n / (0.004f * rate)));
        if (std::abs (goal - s.damped) < 0.001f) s.damped = goal;
        tune (s, false);
    }

    auto* wave = s.wave.data();
    const auto read = [&] (float d)
    {
        const auto whole = (int) d;
        const auto part = d - (float) whole;
        const auto a = wave[(s.at - whole) & s.mask], b = wave[(s.at - whole - 1) & s.mask];
        return a + part * (b - a);
    };
    const auto step = (s.delayGoal - s.delay) / (float) n;
    float loudest = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        s.delay += step;

        // Four points, so that the high frequencies survive many round trips
        const auto d = s.delay - 1.0f; // as the newest is a sample old by now
        const auto whole = (int) d;
        const auto f = d - (float) whole;
        const auto y0 = wave[(s.at - whole + 1) & s.mask], y1 = wave[(s.at - whole) & s.mask],
                   y2 = wave[(s.at - whole - 1) & s.mask], y3 = wave[(s.at - whole - 2) & s.mask];
        auto x = -f * (f - 1.0f) * (f - 2.0f) / 6.0f * y0 + (f + 1.0f) * (f - 1.0f) * (f - 2.0f) * 0.5f * y1
                 - (f + 1.0f) * f * (f - 2.0f) * 0.5f * y2 + (f + 1.0f) * f * (f - 1.0f) / 6.0f * y3;

        s.smooth = x + s.dull * (s.smooth - x);
        x = s.smooth * s.keep;
        for (int k = 0; k < 4; k += 2) // a stiff string carries high frequencies faster
        {
            const auto y = stiffness * (x - s.stiff[k + 1]) + s.stiff[k];
            s.stiff[k] = x;
            s.stiff[k + 1] = y;
            x = y;
        }
        if (s.hit > 0.0f)
        {
            x += s.hitSize * (0.5f - 0.5f * std::cos (twoPi * s.hit)) * (1.0f + 0.15f * noise());
            s.hit -= s.hitStep;
        }
        s.at = (s.at + 1) & s.mask;
        wave[s.at] = x;

        const auto half = 0.5f * s.delay;
        const auto a = (read (half * (1.0f - s.neck)) - read (half * (1.0f + s.neck))) * s.level;
        const auto b = (read (half * (1.0f - s.bridge)) - read (half * (1.0f + s.bridge))) * s.level;
        neck[i] += a;
        bridge[i] += b;
        loudest = juce::jmax (loudest, std::abs (a), std::abs (b));
    }

    s.quiet = loudest < 3.0e-6f && s.hit <= 0.0f ? s.quiet + n : 0;
    if ((float) s.quiet > 2.0f * s.period + (float) chunk)
    {
        std::fill (s.wave.begin(), s.wave.end(), 0.0f);
        std::fill (std::begin (s.stiff), std::end (s.stiff), 0.0f);
        s.smooth = 0.0f;
        s.sounding = false;
    }
}

void ClavModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const auto total = buffer.getNumSamples();
    auto* l = buffer.getWritePointer (0);
    const auto glide = 1.0f - std::exp (-1.0f / (0.01f * rate)), slowGlide = 1.0f - std::exp (-(float) chunk / (0.02f * rate));
    const auto block = 1.0f - std::exp (-twoPi * 20.0f / rate);
    std::array<float, numTones + 1> toneGoal {};
    auto any = false;
    for (int i = 0; i < numTones; ++i) if (tones[i]->isOn()) { toneGoal[(size_t) i] = toneLevel[i]; any = true; }
    if (! any) toneGoal[numTones] = 1.0f; // the original would be silent, which helps nobody
    const auto [neckGoal, bridgeGoal] = pickupGains (pickups->choiceIndex());
    const auto pushGoal = std::pow (12.0f, growl->get());
    const auto lean = 0.3f * growl->get(), leanOut = std::tanh (lean);
    loud.setTargetValue (juce::Decibels::decibelsToGain (volume->natural()));

    auto event = midi.begin();
    for (int done = 0; done < total;)
    {
        for (; event != midi.end() && (*event).samplePosition <= done; ++event) handle ((*event).getMessage());
        auto n = juce::jmin (chunk, total - done);
        if (event != midi.end()) n = juce::jlimit (1, n, (*event).samplePosition - done);

        const auto muteGoal = mute->get(), lengthGoal = decay->natural(), wornGoal = age->get();
        const auto isMoving = std::abs (muteGoal - muting) > 1.0e-4f || std::abs (lengthGoal - length) > 1.0e-3f || std::abs (wornGoal - worn) > 1.0e-4f;
        if (isMoving)
        {
            muting += (muteGoal - muting) * slowGlide;
            length += (lengthGoal - length) * slowGlide;
            worn += (wornGoal - worn) * slowGlide;
        }

        float neck[chunk] {}, bridge[chunk] {};
        for (auto& s : strings)
            if (s.sounding)
            {
                if (isMoving || bent) tune (s, false);
                play (s, neck, bridge, n);
            }
        bent = false;

        for (int i = 0; i < n; ++i)
        {
            neckGain += (neckGoal - neckGain) * glide;
            bridgeGain += (bridgeGoal - bridgeGain) * glide;
            for (size_t t = 0; t < toneGain.size(); ++t) toneGain[t] += (toneGoal[t] - toneGain[t]) * glide;
            push += (pushGoal - push) * glide;

            const auto x = neckGain * neck[i] + bridgeGain * bridge[i];
            const auto y = toneGain[0] * filters[0].next (x).low + toneGain[1] * filters[1].next (x).band
                         + toneGain[2] * filters[2].next (x).high + toneGain[3] * filters[3].next (x).high + toneGain[4] * x;
            // Quiet playing keeps its level whatever the growl
            const auto hot = (std::tanh (push * y + lean) - leanOut) / (push * (1.0f - leanOut * leanOut)) * std::pow (push, 0.35f) * 1.35f;
            dc += (hot - dc) * block;
            l[done + i] = (hot - dc) * loud.getNextValue();
        }
        done += n;
    }
    for (; event != midi.end(); ++event) handle ((*event).getMessage());
    juce::FloatVectorOperations::copy (buffer.getWritePointer (1), l, total);
}

//==============================================================================
const std::vector<ClavSound>& clavSounds()
{
    constexpr float on = 1.0f, off = 0.0f, neck = 0.0f, bridge = 1.0f / 3.0f, opposed = 1.0f;
    static const std::vector<ClavSound> sounds {
        { "Electric Clav", {} },
        { "Bright Bridge", { { "pickups", bridge }, { "hammer", 0.6f }, { "volume", 0.63f } } },
        { "Round Neck", { { "pickups", neck }, { "soft", on }, { "brilliant", off } } },
        { "Hollow Funk", { { "pickups", opposed }, { "hammer", 0.6f }, { "growl", 0.35f } } },
        { "Half Muted", { { "mute", 0.3f }, { "hammer", 0.6f }, { "keyNoise", 0.55f } } },
        { "Tight Mute", { { "mute", 0.75f }, { "pickups", bridge }, { "hammer", 0.55f }, { "touch", 0.5f }, { "growl", 0.5f } } },
        { "Off-Beat Chop", { { "mute", 0.5f }, { "pickups", neck }, { "treble", off }, { "keyNoise", 0.6f }, { "volume", 0.76f } } },
        { "Rock Growl", { { "growl", 0.8f }, { "soft", on }, { "hammer", 0.6f } } },
        { "Soft Strings", { { "pickups", neck }, { "soft", on }, { "treble", off }, { "brilliant", off }, { "hammer", 0.2f }, { "growl", 0.05f }, { "keyNoise", 0.15f } } },
        { "Harpsi Clav", { { "pickups", bridge }, { "medium", off }, { "hammer", 0.85f }, { "touch", 0.15f }, { "growl", 0.0f }, { "decay", 0.65f }, { "volume", 0.56f } } },
        { "Old and Worn", { { "age", 1.0f }, { "growl", 0.45f }, { "hammer", 0.35f }, { "keyNoise", 0.8f } } },
        { "Clav Bass", { { "pickups", neck }, { "soft", on }, { "medium", on }, { "treble", off }, { "brilliant", off }, { "growl", 0.6f }, { "hammer", 0.55f } } },

        // More of each
        { "Sunday Funk", { { "pickups", opposed }, { "mute", 0.2f }, { "hammer", 0.7f }, { "touch", 0.8f }, { "growl", 0.45f } } },
        { "Glassy Bridge", { { "pickups", bridge }, { "medium", off }, { "treble", off }, { "hammer", 0.45f }, { "growl", 0.05f }, { "decay", 0.6f }, { "volume", 0.72f } } },
        { "Long Ring", { { "decay", 0.9f }, { "soft", on }, { "hammer", 0.35f }, { "growl", 0.1f } } },
        { "Muted Guitar", { { "pickups", neck }, { "mute", 0.6f }, { "soft", on }, { "brilliant", off }, { "hammer", 0.65f }, { "growl", 0.4f }, { "keyNoise", 0.3f } } },
        { "Dirty Comp", { { "pickups", bridge }, { "soft", on }, { "growl", 1.0f }, { "mute", 0.15f }, { "hammer", 0.7f }, { "age", 0.5f }, { "volume", 0.6f } } },
        { "Lute", { { "pickups", neck }, { "brilliant", off }, { "hammer", 0.3f }, { "growl", 0.0f }, { "decay", 0.4f }, { "touch", 0.7f }, { "keyNoise", 0.1f } } },
    };
    return sounds;
}

} // namespace ek
