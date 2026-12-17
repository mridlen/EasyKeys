#include "OrganModule.h"

namespace ek
{

static constexpr int chunk = 16; // samples between updates of contacts and levels

OrganModule::OrganModule() : Module ({ "organ", "Tonewheel Organ", "Drawbars, percussion, vibrato and a rotary speaker", 0xffe0a070, true })
{
    static constexpr const char* feet[] { "16'", "5 1/3'", "8'", "4'", "2 2/3'", "2'", "1 3/5'", "1 1/3'", "1'" };
    for (size_t i = 0; i < numBars; ++i)
    {
        Param::Spec s;
        s.id = "bar" + juce::String (i + 1); s.name = feet[i];
        s.steps = 9;
        s.defaultValue = i < 3 ? 1.0f : 0.0f;
        s.toNatural = [] (float n) { return std::round (n * 8.0f); };
        s.toText = [] (float n) { return juce::String (juce::roundToInt (n * 8.0f)); };
        bars[i] = &add (std::move (s));
    }
    percussion = &add (Param::toggle ("perc", "Percussion", false));
    percHarmonic = &add (Param::choice ("percHarmonic", "Percussion pitch", { "Octave", "Fifth" }, 1));
    percLevel = &add (Param::choice ("percLevel", "Percussion level", { "Soft", "Loud" }, 1));
    percDecay = &add (Param::choice ("percDecay", "Percussion length", { "Short", "Long" }, 0));
    vibrato = &add (Param::choice ("vibrato", "Vibrato and chorus", { "Off", "Vibrato 1", "Vibrato 2", "Vibrato 3", "Chorus 1", "Chorus 2", "Chorus 3" }, 0));
    click = &add (Param::percent ("click", "Key click", 0.45f));
    leakage = &add (Param::percent ("leakage", "Age", 0.25f));
    drive = &add (Param::percent ("drive", "Drive", 0.15f));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
    speaker = &add (Param::choice ("speaker", "Rotary speaker", { "Off", "Stopped", "Slow", "Fast" }, 2));
    pedalUse = &add (Param::choice ("pedalUse", "Sustain pedal", { "Pedal holds notes", "Pedal switches speed" }, 0));
    balance = &add (Param::percent ("balance", "Horn", 0.5f));
    width = &add (Param::percent ("width", "Width", 0.7f));
    inertia = &add (Param::logarithmic ("inertia", "Spin-up", 0.3f, 3.0f, 1.0f, "x"));

    for (int w = 0; w < numWheels; ++w) wheels[(size_t) w].ratio = wheelHz (w);
}

/** From the teeth of the gears, which can't quite make the notes of the piano. The small
    differences are part of the sound. */
double OrganModule::wheelHz (int w)
{
    static constexpr double gears[12][2] { { 85, 104 }, { 71, 82 }, { 67, 73 }, { 105, 108 }, { 103, 100 }, { 84, 77 },
                                           { 74, 64 }, { 98, 80 }, { 96, 74 }, { 88, 64 }, { 67, 46 }, { 108, 70 } };
    const auto high = w >= 84; // the last seven have 192 teeth, and the gears of the notes a fourth up
    const auto* g = gears[high ? w - 84 + 5 : w % 12];
    const auto teeth = high ? 192.0 : (double) (2 << (w / 12));
    return 20.0 * g[0] / g[1] * teeth;
}

int OrganModule::wheelFor (int key, int bar)
{
    static constexpr int up[] { -12, 7, 0, 12, 19, 24, 28, 31, 36 };
    auto w = key - 24 + up[bar]; // the lowest wheel is the C of MIDI note 24
    while (w < 0) w += 12;
    while (w >= numWheels) w -= 12;
    return w;
}

void OrganModule::setDrawbars (const juce::String& d)
{
    for (int i = 0; i < numBars; ++i) bars[(size_t) i]->set ((float) juce::jlimit (0, 8, (int) d[i] - '0') / 8.0f);
}

juce::String OrganModule::drawbars() const
{
    juce::String s;
    for (auto* b : bars) s << (int) b->natural();
    return s;
}

std::vector<Page> OrganModule::panel()
{
    Graph pulls, rotors;
    pulls.type = Graph::Type::drawbars;
    for (auto* b : bars) { pulls.bars.add (b->spec.id); pulls.watched.add (b->spec.id); }
    pulls.barColours = { 0xff7a4a32, 0xff7a4a32, 0xffe9e2d2, 0xffe9e2d2, 0xff3a3f44, 0xffe9e2d2, 0xff3a3f44, 0xff3a3f44, 0xffe9e2d2 };
    rotors.type = Graph::Type::picture;
    rotors.live = true;
    rotors.picture = [this] (juce::Graphics& g, juce::Rectangle<float> r)
    {
        if (speaker->choiceIndex() > 0) return rotary.draw (g, r, juce::Colour (info.accent));
        g.setColour (juce::Colour (info.accent).withAlpha (0.6f));
        g.drawText ("Straight from the organ", r, juce::Justification::centred);
    };
    return { { "Organ", {
        { { "Drawbars: pull down for more", 1.25f, {}, pulls },
          { "Rotary speaker: the mod wheel switches its speed", 1.0f, { { { "speaker", "" } }, { { "balance", "Horn" }, { "width", "Width" }, { "inertia", "Spin-up" } } }, rotors } },
        { { "Percussion, vibrato and pedal", 1.25f, { { { "perc", "Percussion" }, { "percHarmonic", "" }, { "percLevel", "" }, { "percDecay", "" } },
                                                               { { "vibrato", "Vibrato and chorus" } }, { { "pedalUse", "" } } } },
          { "Character", 1.0f, { { { "click", "Key click" }, { "leakage", "Age" }, { "drive", "Drive" }, { "volume", "Volume" } } } } } } } };
}

//==============================================================================
static RotarySpeaker::Speed speedFor (int speaker, bool flipped)
{
    const auto s = (RotarySpeaker::Speed) juce::jmax (0, speaker - 1);
    return flipped ? RotarySpeaker::other (s) : s;
}

void OrganModule::prepareToPlay (double sr, int maxBlock)
{
    rate = (float) sr;
    loud.reset (sr, 0.03);
    loud.setCurrentAndTargetValue (1.3f * juce::Decibels::decibelsToGain (volume->natural()));
    cabinet.reset (sr, 0.05);
    cabinet.setCurrentAndTargetValue (speaker->choiceIndex() > 0 ? 1.0f : 0.0f);
    spun.setSize (2, maxBlock);
    rotary.prepare (sr, speedFor (speaker->choiceIndex(), false));
    bend = 1.0f;
    swell = swellGoal = 1.0f;
    pedal = pedalFlip = wheelUp = false;
    reset();
}

void OrganModule::reset()
{
    keys = {};
    for (auto& w : wheels) { w.gain = w.goal = 0.0f; w.heard = false; }
    struck = 0.0f;
    line.fill (0.0f);
    dc = dcIn = 0.0f;
    rotary.reset();
}

void OrganModule::noteOff (Key& k)
{
    k.pedalled = false;
    for (auto& w : k.wait)
    {
        seed = seed * 1664525u + 1013904223u;
        w = (juce::int16) ((float) (seed >> 16) / 65536.0f * 0.003f * rate);
    }
}

void OrganModule::handle (const juce::MidiMessage& m)
{
    if (m.isNoteOn())
    {
        if (std::none_of (keys.begin(), keys.end(), [] (const Key& k) { return k.down; })) struck = 1.0f;
        auto& k = keys[(size_t) m.getNoteNumber()];
        k.down = k.ringing = true;
        k.pedalled = false;
        // Nine contacts under every key, which never meet all at once. Harder is closer together.
        const auto spread = (0.012f - 0.0105f * m.getFloatVelocity()) * rate;
        for (auto& w : k.wait)
        {
            seed = seed * 1664525u + 1013904223u;
            w = (juce::int16) ((float) (seed >> 16) / 65536.0f * spread);
        }
    }
    else if (m.isNoteOff())
    {
        auto& k = keys[(size_t) m.getNoteNumber()];
        if (! k.down) return;
        k.down = false;
        if (pedal && pedalUse->choiceIndex() == 0) k.pedalled = true;
        else                                       noteOff (k);
    }
    else if (m.isControllerOfType (64))
    {
        const auto now = m.getControllerValue() >= 64;
        if (now && ! pedal && pedalUse->choiceIndex() == 1) pedalFlip = ! pedalFlip;
        pedal = now;
        if (! now) for (auto& k : keys) if (k.pedalled) noteOff (k);
    }
    else if (m.isControllerOfType (1))  wheelUp = m.getControllerValue() >= 64;
    else if (m.isControllerOfType (11)) { const auto v = (float) m.getControllerValue() / 127.0f; swellGoal = 0.04f + 0.96f * v * v; }
    else if (m.isPitchWheel())          bend = std::pow (2.0f, (float) (m.getPitchWheelValue() - 8192) / 8192.0f / 6.0f);
    else if (m.isAllNotesOff())         { for (auto& k : keys) if (k.down || k.pedalled) { k.down = false; noteOff (k); } }
    else if (m.isAllSoundOff())         { pedal = false; reset(); }
}

void OrganModule::moveContacts (int samples)
{
    std::array<float, numBars> level;
    for (size_t b = 0; b < numBars; ++b)
    {
        const auto pulled = bars[b]->get() * 8.0f;
        level[b] = 0.045f * (pulled >= 1.0f ? juce::Decibels::decibelsToGain (3.0f * (pulled - 8.0f)) : pulled * 0.0891f); // three decibels a step
    }
    const auto strike = percussion->isOn() ? struck * (percLevel->choiceIndex() == 0 ? 0.035f : 0.075f) : 0.0f;
    struck *= std::exp (-(float) samples / ((percDecay->choiceIndex() == 0 ? 0.09f : 0.3f) * rate));
    const auto strikeBar = percHarmonic->choiceIndex() == 0 ? 3 : 4; // the same wheels as these drawbars
    const auto leak = leakage->get() * 0.06f;

    for (auto& w : wheels) w.goal = 0.0f;
    for (size_t i = 0; i < keys.size(); ++i)
    {
        auto& k = keys[i];
        if (! k.ringing) continue;
        const auto held = k.down || k.pedalled;
        for (int b = 0; b < numBars; ++b)
        {
            const auto bit = 1 << b;
            if (auto& wait = k.wait[(size_t) b]; wait > 0) wait = (juce::int16) juce::jmax (0, wait - samples);
            else if (held)                                 k.closed |= bit;
            else                                           k.closed &= ~bit;
            if ((k.closed & bit) == 0) continue;

            const auto w = wheelFor ((int) i, b);
            auto amount = level[(size_t) b];
            if (b == strikeBar) amount += strike;
            wheels[(size_t) w].goal += amount;
            if (w > 0)             wheels[(size_t) w - 1].goal += amount * leak;
            if (w < numWheels - 1) wheels[(size_t) w + 1].goal += amount * leak;
        }
        if (! held && k.closed == 0) k.ringing = false;
    }
}

void OrganModule::turnWheels (float* to, int n)
{
    std::fill_n (to, n, 0.0f);
    const auto meet = 1.0f - std::exp (-1.0f / (0.005f * std::pow (0.012f, click->get()) * rate)); // a faster contact is a louder click
    for (auto& w : wheels)
    {
        if (w.goal == 0.0f && w.gain < 1.0e-6f) { w.gain = 0.0f; w.heard = false; continue; }
        if (! w.heard)
        {
            // It has been turning all the time, only nobody was listening
            const auto turns = w.ratio * seconds;
            const auto angle = juce::MathConstants<double>::twoPi * (turns - std::floor (turns));
            w.c = (float) std::cos (angle);
            w.s = (float) std::sin (angle);
            w.heard = true;
        }
        const auto step = juce::MathConstants<float>::twoPi * juce::jmin (0.45f * rate, (float) w.ratio * bend) / rate;
        const auto dc2 = std::cos (step), ds = std::sin (step);
        auto c = w.c, s = w.s, gain = w.gain;
        for (int i = 0; i < n; ++i)
        {
            gain += (w.goal - gain) * meet;
            to[i] += s * gain;
            const auto next = c * dc2 - s * ds;
            s = s * dc2 + c * ds;
            c = next;
        }
        const auto trim = 1.5f - 0.5f * (c * c + s * s); // rounding would slowly change its size
        w.c = c * trim;
        w.s = s * trim;
        w.gain = gain;
    }
    seconds += (double) n / rate * bend;
}

void OrganModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const auto total = buffer.getNumSamples();
    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);

    const auto v = vibrato->choiceIndex(), kind = (v + 2) % 3; // 0 to 2, weak to strong
    const auto isChorus = v > 3;
    const auto depthGoal = v == 0 ? depth : (kind == 0 ? 0.00035f : kind == 1 ? 0.0006f : 0.00095f) * rate;
    const auto straightGoal = v == 0 ? 1.0f : isChorus ? 0.62f : 0.0f, swayedGoal = v == 0 ? 0.0f : isChorus ? 0.62f : 1.0f;
    const auto pushGoal = std::pow (14.0f, drive->get());
    const auto glide = 1.0f - std::exp (-1.0f / (0.015f * rate));
    const auto block = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 12.0f / rate);
    const auto lean = 0.25f * drive->get(); // tubes don't treat both halves of a wave alike
    const auto leanOut = std::tanh (lean);
    loud.setTargetValue (1.3f * juce::Decibels::decibelsToGain (volume->natural()));
    cabinet.setTargetValue (speaker->choiceIndex() > 0 ? 1.0f : 0.0f);

    auto event = midi.begin();
    for (int done = 0; done < total;)
    {
        for (; event != midi.end() && (*event).samplePosition <= done; ++event) handle ((*event).getMessage());
        auto n = juce::jmin (chunk, total - done);
        if (event != midi.end()) n = juce::jlimit (1, n, (*event).samplePosition - done);

        float x[chunk];
        moveContacts (n);
        turnWheels (x, n);

        sway += 6.87f * (float) n / rate;
        sway -= std::floor (sway);
        const auto where = 0.5f + 0.5f * std::sin (juce::MathConstants<float>::twoPi * sway);
        const auto before = 0.5f + 0.5f * std::sin (juce::MathConstants<float>::twoPi * (sway - 6.87f * (float) n / rate));
        for (int i = 0; i < n; ++i)
        {
            depth += (depthGoal - depth) * glide;
            straight += (straightGoal - straight) * glide;
            swayed += (swayedGoal - swayed) * glide;
            push += (pushGoal - push) * glide;
            swell += (swellGoal - swell) * glide;

            at = (at + 1) & 1023;
            line[(size_t) at] = x[i];
            const auto delay = 1.0f + depth * (before + (where - before) * (float) (i + 1) / (float) n);
            const auto whole = (int) delay;
            const auto part = delay - (float) whole;
            const auto a = line[(size_t) ((at - whole) & 1023)], b = line[(size_t) ((at - whole - 1) & 1023)];
            const auto mixed = (straight * x[i] + swayed * (a + part * (b - a))) * swell;

            // Quiet playing keeps its level whatever the drive
            const auto hot = (std::tanh (push * mixed + lean) - leanOut) / (push * (1.0f - leanOut * leanOut)) * std::pow (push, 0.45f);
            dc += (hot - dc) * block;
            l[done + i] = (hot - dc) * loud.getNextValue();
        }
        done += n;
    }
    for (; event != midi.end(); ++event) handle ((*event).getMessage());

    juce::FloatVectorOperations::copy (r, l, total);
    if (cabinet.getTargetValue() == 0.0f && ! cabinet.isSmoothing()) return;
    for (int ch = 0; ch < 2; ++ch) spun.copyFrom (ch, 0, buffer, ch, 0, total);
    rotary.process (spun.getWritePointer (0), spun.getWritePointer (1), total,
                    { speedFor (speaker->choiceIndex(), wheelUp != pedalFlip), balance->get(), width->get(), inertia->natural() });
    for (int i = 0; i < total; ++i)
    {
        const auto mix = cabinet.getNextValue();
        l[i] += (spun.getSample (0, i) - l[i]) * mix;
        r[i] += (spun.getSample (1, i) - r[i]) * mix;
    }
}

//==============================================================================
const std::vector<OrganSound>& organSounds()
{
    constexpr float on = 1.0f, chorus3 = 1.0f, chorus2 = 5.0f / 6.0f, chorus1 = 4.0f / 6.0f, vibrato2 = 2.0f / 6.0f, fast = 1.0f, stopped = 1.0f / 3.0f;
    static const std::vector<OrganSound> sounds {
        { "Drawbar Classic", "888000000", {} },
        { "Jazz Trio", "888000000", { { "perc", on }, { "percLevel", 0.0f }, { "vibrato", chorus3 }, { "click", 0.6f } } },
        { "Full Gospel", "888888888", { { "vibrato", chorus3 }, { "speaker", fast }, { "drive", 0.25f }, { "volume", 0.6f } } },
        { "Gospel Verse", "800000888", { { "vibrato", chorus2 }, { "volume", 0.66f } } },
        { "Rock Drive", "888600000", { { "drive", 0.75f }, { "click", 0.6f }, { "leakage", 0.45f } } },
        { "Rock Scream", "888800008", { { "drive", 0.9f }, { "speaker", fast }, { "leakage", 0.4f } } },
        { "Soul Stab", "868000000", { { "perc", on }, { "percHarmonic", 0.0f }, { "click", 0.75f }, { "drive", 0.35f } } },
        { "Soft Ballad", "808000000", { { "vibrato", chorus1 }, { "click", 0.1f }, { "drive", 0.0f }, { "volume", 0.76f } } },
        { "Whistle", "800000008", { { "vibrato", chorus2 }, { "click", 0.2f }, { "volume", 0.72f } } },
        { "Squabble", "888000008", { { "perc", on }, { "percDecay", on }, { "speaker", stopped }, { "drive", 0.4f }, { "volume", 0.65f } } },
        { "Theatre", "868654324", { { "vibrato", vibrato2 }, { "click", 0.0f }, { "speaker", fast }, { "drive", 0.05f } } },
        { "Clean, No Speaker", "888000000", { { "speaker", 0.0f }, { "drive", 0.0f }, { "leakage", 0.05f }, { "perc", on } } },

        // More of each
        { "Memphis Groove", "888800000", { { "perc", on }, { "percLevel", 0.0f }, { "drive", 0.4f }, { "click", 0.65f } } },
        { "Late Night Trio", "838000000", { { "perc", on }, { "percLevel", 0.0f }, { "vibrato", chorus3 }, { "click", 0.35f }, { "drive", 0.1f }, { "volume", 0.7f } } },
        { "Octave Percussion", "808000000", { { "perc", on }, { "percHarmonic", 0.0f }, { "percDecay", on }, { "vibrato", chorus1 }, { "volume", 0.74f } } },
        { "Church Quartet", "888765430", { { "vibrato", chorus2 }, { "click", 0.2f }, { "drive", 0.1f }, { "volume", 0.62f } } },
        { "Shout Chorus", "888868888", { { "vibrato", chorus3 }, { "speaker", fast }, { "drive", 0.5f }, { "click", 0.6f }, { "volume", 0.6f } } },
        { "Reggae Bubble", "808008000", { { "click", 0.7f }, { "speaker", 2.0f / 3.0f }, { "drive", 0.2f }, { "volume", 0.7f } } },
        { "Prog Solo", "888888000", { { "perc", on }, { "drive", 0.65f }, { "click", 0.5f }, { "speaker", fast } } },
        { "Hollow Clarinet", "008080800", { { "vibrato", vibrato2 }, { "click", 0.1f }, { "volume", 0.74f } } },
        { "Flute And Bells", "008000088", { { "vibrato", chorus1 }, { "click", 0.15f }, { "volume", 0.74f } } },
        { "Breaking Up", "886500000", { { "drive", 1.0f }, { "leakage", 0.6f }, { "click", 0.7f }, { "speaker", stopped } } },
    };
    return sounds;
}

} // namespace ek
