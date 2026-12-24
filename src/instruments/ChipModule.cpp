#include "ChipModule.h"
#include <numeric>

namespace ek
{

const std::vector<ChipModule::Ornament>& ChipModule::ornaments()
{
    static const std::vector<Ornament> all {
        { "None", {} },
        { "Half step up into it", { -1 } },
        { "From above", { 2 } },
        { "Slide up", { -5, -3, -1 } },
        { "Octave flick", { 12 } },
        { "Octave below first", { -12 } },
        { "Fifth, octave", { 7, 12 } },
        { "Mordent", { 0, 2 } },
        { "Turn", { 2, 0, -1 } },
        { "Trill", { 2, 0, 2, 0, 2 } },
        { "Major chord", { 0, 4, 7 } },
        { "Minor chord", { 0, 3, 7 } },
        { "Major, falling", { 12, 7, 4 } },
        { "Minor, falling", { 12, 7, 3 } },
        { "Seventh chord", { 0, 4, 7, 10 } },
        { "Suspended", { 0, 5, 7 } },
        { "Octaves", { 0, 12 } },
        { "Falling octaves", { 24, 12 } },
    };
    return all;
}

ChipModule::ChipModule (ModuleInfo i, int howMany, const juce::String& sharing, int startMode)
    : Module (std::move (i)), voices (howMany), canShare (sharing.isNotEmpty())
{
    jassert (voices <= mostVoices);
    juce::StringArray modes { "Chords", "One note", "Joined" };
    if (canShare) modes.add (sharing);
    modeParam = &add (Param::choice ("mode", "Keys play", modes, startMode));

    // Keeps the lower half of what there is at double rate
    for (int k = 0; k < taps; ++k)
    {
        const auto x = (float) (k - taps / 2), pi = juce::MathConstants<float>::pi;
        const auto sinc = x == 0.0f ? 0.5f : std::sin (0.5f * pi * x) / (pi * x);
        const auto w = 2.0f * pi * (float) (k + 1) / (float) (taps + 1);
        kernel[(size_t) k] = sinc * (0.42f - 0.5f * std::cos (w) + 0.08f * std::cos (2.0f * w));
    }
    const auto sum = std::accumulate (kernel.begin(), kernel.end(), 0.0f);
    for (auto& k : kernel) k /= sum;
}

void ChipModule::addPlaying (float vibratoHz)
{
    juce::StringArray names;
    for (const auto& o : ornaments()) names.add (o.name);
    names.add ("My own");
    ornament = &add (Param::choice ("ornament", "Ornament", names, 0));
    ornamentLoops = &add (Param::toggle ("ornamentLoops", "Ornament goes round while held", false));
    ornamentSpeed = &add (Param::logarithmic ("ornamentSpeed", "Ornament speed", 4.0f, 120.0f, 25.0f, "Hz"));
    ornamentFollow = &add (Param::choice ("ornamentFollow", "Ornament follows tempo", { "Off", "1/8", "1/8 triplet", "1/16", "1/16 triplet", "1/32", "1/32 triplet", "1/64" }, 0));
    ornamentLength = &add (Param::linear ("ornamentLength", "My ornament's length", 1.0f, (float) ownSteps, 3.0f, "steps"));
    static constexpr float first[ownSteps] { 0, 4, 7, 12, 7, 4, 0, 0 }; // and the rest on the note itself
    for (int i = 0; i < ownSteps; ++i)
        own[i] = &add (Param::linear ("ornament" + juce::String (i + 1), "My ornament, step " + juce::String (i + 1), -24.0f, 24.0f, first[i], "st"));

    vibrato = &add (Param::percent ("vibrato", "Vibrato", 0.0f));
    vibratoRate = &add (Param::logarithmic ("vibratoRate", "Vibrato speed", 1.0f, 20.0f, vibratoHz, "Hz"));
    vibratoDelay = &add (Param::linear ("vibratoDelay", "Vibrato comes in after", 0.0f, 2000.0f, 250.0f, "ms"));
    wheelVibrato = &add (Param::percent ("wheelVibrato", "Wheel to vibrato", 0.35f));
    drop = &add (Param::linear ("pitchDrop", "Pitch at the start", -48.0f, 48.0f, 0.0f, "st"));
    dropTime = &add (Param::logarithmic ("pitchDropTime", "Pitch settles in", 5.0f, 2000.0f, 60.0f, "ms"));
    auto s = Param::logarithmic ("glide", "Glide", 2.0f, 2000.0f, 2.0f, "ms");
    s.toText = [f = s.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : f (n); };
    glide = &add (std::move (s));
    bendRange = &add (Param::linear ("bendRange", "Bend range", 0.0f, 24.0f, 2.0f, "st"));
    touch = &add (Param::percent ("touch", "Touch", 0.4f));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
}

Page ChipModule::ornamentPage()
{
    Graph g;
    g.type = Graph::Type::picture;
    g.watched = { "ornament", "ornamentLoops", "ornamentLength" };
    for (int i = 0; i < ownSteps; ++i) g.watched.add (own[i]->spec.id);
    g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
    {
        // The steps as blocks at their height, and then the note
        std::array<int, ownSteps> steps {};
        const auto count = ornamentSteps (steps);
        const auto accent = juce::Colour (info.accent);
        const auto loops = ornamentLoops->isOn() && count > 0;
        int most = 12;
        for (int i = 0; i < count; ++i) most = juce::jmax (most, std::abs (steps[(size_t) i]));
        const auto y = [&] (int st) { return r.getCentreY() - (float) st / (float) (most + 2) * 0.5f * r.getHeight(); };
        to.setColour (accent.withAlpha (0.25f));
        to.drawHorizontalLine ((int) y (0), r.getX(), r.getRight());
        const auto columns = loops ? juce::jmax (12, count) : ownSteps + 4;
        const auto w = r.getWidth() / (float) columns;
        for (int i = 0; i < columns; ++i)
        {
            const auto isNote = ! loops && i >= count;
            const auto st = count == 0 || isNote ? 0 : steps[(size_t) (i % count)];
            to.setColour (accent.withAlpha (isNote || (loops && i >= count) ? 0.4f : 1.0f));
            to.fillRoundedRectangle (r.getX() + w * (float) i + 1.0f, y (st) - 3.0f, w - 2.0f, 6.0f, 2.0f);
        }
    };
    std::vector<Control> steps, more;
    for (int i = 0; i < ownSteps; ++i) (i < 8 ? steps : more).push_back ({ own[i]->spec.id, juce::String (i + 1) });
    return { "Ornament", {
        { { "Ornament: the notes each key starts with, before its own", 1.0f,
            { { { "ornament", "" }, { "ornamentLoops", "Goes round while held" }, { "ornamentFollow", "Tempo" }, { "ornamentSpeed", "Speed" }, { "ornamentLength", "Length" } }, steps, more }, g } } } };
}

Page ChipModule::playingPage()
{
    return { "Playing", {
        { { "Pitch", 1.0f, { { { "vibrato", "Vibrato" }, { "vibratoRate", "Speed" }, { "vibratoDelay", "Comes in" }, { "wheelVibrato", "Wheel" }, { "pitchDrop", "Starts at" }, { "pitchDropTime", "Settles in" } } } },
          },
        { playingSection() } } };
}

Section ChipModule::playingSection()
{
    return { "Playing", 1.0f, { { { "mode", "" }, { "glide", "Glide" }, { "bendRange", "Bend" }, { "touch", "Touch" }, { "volume", "Volume" } } } };
}

void ChipModule::saveExtra (juce::XmlElement& xml) const
{
    xml.setAttribute ("ornamentSteps", ownSteps);
}

void ChipModule::loadExtra (const juce::XmlElement& xml)
{
    // Saved when there were eight steps at most: the same length is at another place on the longer knob
    const auto most = juce::jlimit (2, ownSteps, xml.getIntAttribute ("ornamentSteps", 8));
    if (most == ownSteps) return;
    if (auto* e = xml.getChildByAttribute ("id", "ornamentLength"))
        if (const auto value = (float) e->getDoubleAttribute ("value"); std::isfinite (value))
            ornamentLength->set (juce::jlimit (0.0f, 1.0f, value) * (float) (most - 1) / (float) (ownSteps - 1));
}

int ChipModule::ornamentSteps (std::array<int, ownSteps>& to) const
{
    const auto which = ornament->choiceIndex();
    if (which < (int) ornaments().size())
    {
        const auto& steps = ornaments()[(size_t) which].steps;
        std::copy (steps.begin(), steps.end(), to.begin());
        return (int) steps.size();
    }
    const auto count = juce::jlimit (1, ownSteps, juce::roundToInt (ornamentLength->natural()));
    for (int i = 0; i < count; ++i) to[(size_t) i] = juce::roundToInt (own[i]->natural());
    return count;
}

double ChipModule::ornamentHz() const
{
    static constexpr double beats[] { 0.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125, 1.0 / 12.0, 0.0625 };
    const auto b = beats[juce::jlimit (0, 7, ornamentFollow->choiceIndex())];
    return b > 0.0 ? juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed)) / 60.0 / b : (double) ornamentSpeed->natural();
}

void ChipModule::setContour (Contour& c, Param* const (&adsr)[4]) const
{
    c.attack = 1.0f / juce::jmax (1.0f, adsr[0]->natural() * 0.001f * rate);
    c.decay = stepOf (adsr[1]->natural() / 3.0f);
    c.sustain = adsr[2]->get();
    c.release = stepOf (adsr[3]->natural() / 4.6f);
}

//==============================================================================
void ChipModule::prepareToPlay (double sr, int)
{
    rate = 2.0f * (float) sr;
    bend = wheel = 0.0f;
    pedal = false;
    fresh = true;
    seed = 1;
    keys = {};
    reset();
}

void ChipModule::reset()
{
    numHeld = 0;
    for (int v = 0; v < voices; ++v) { keys[(size_t) v].gate = keys[(size_t) v].sounding = false; quieten (v); }
    for (auto& h : history) h.fill (0.0f);
    dc.fill (0.0f);
    last.fill (0.0f);
    quiet = 1 << 20;
}

void ChipModule::start (int voice, int key, int strength)
{
    auto& v = keys[(size_t) voice];
    const auto wasJoined = v.gate && mode == joined;
    v.key = key;
    v.goal = (float) key;
    if (glide->get() <= 0.0f || v.age == 0) v.note = v.goal; // otherwise each voice glides from where it was
    v.turn = 0.0f; // every key has its ornament, joined or not
    if (! wasJoined)
    {
        v.velocity = (float) strength / 127.0f;
        v.since = v.lfo = 0.0f;
    }
    if (! v.sounding) quieten (voice);
    strike (voice, ! wasJoined);
    v.gate = v.sounding = true;
    v.age = ++strikes;
}

void ChipModule::playKey (int key, int strength)
{
    // The same key again, else a resting voice, else the one that was let go or struck first. Where channels are
    // handed out, the first that is free, so that the first key held always has the first channel.
    const auto count = mode == shared ? 3 : voices;
    int best = 0;
    const auto rank = [key] (const Key& v) { return v.sounding && v.key == key ? 0 : ! v.sounding ? 1 : ! v.gate ? 2 : 3; };
    const auto sharedRank = [key] (const Key& v) { return v.gate && v.key == key ? 0 : ! v.gate ? 1 : 2; };
    for (int i = 1; i < count; ++i)
    {
        const auto &v = keys[(size_t) i], &b = keys[(size_t) best];
        const auto a = mode == shared ? sharedRank (v) : rank (v), c = mode == shared ? sharedRank (b) : rank (b);
        if (a < c || (a == c && (mode != shared || a == 2) && v.age < b.age)) best = i;
    }
    start (best, key, strength);
}

void ChipModule::pickNote (bool pressed, int strength)
{
    auto& v = keys[0];
    if (numHeld == 0) { v.gate = false; return; }
    const auto& newest = held[(size_t) numHeld - 1];
    if (pressed) return start (0, newest.key, strength);
    if (v.gate && v.key == newest.key) return; // one underneath was let go
    if (mode == joined || ! v.gate) return start (0, newest.key, newest.velocity);
    // Back to a key that is still down: its pitch, without striking it again
    v.key = newest.key;
    v.goal = (float) newest.key;
    if (glide->get() <= 0.0f) v.note = v.goal;
}

void ChipModule::releaseUnheld()
{
    if (mode == oneNote || mode == joined) return pickNote (false, 0);
    for (auto& v : keys)
        if (v.gate && std::none_of (held.begin(), held.begin() + numHeld, [&] (const Held& h) { return h.key == v.key; })) v.gate = false;
}

void ChipModule::handle (const juce::MidiMessage& m)
{
    const auto drop1 = [this] (auto gone)
    {
        const auto end = std::remove_if (held.begin(), held.begin() + numHeld, gone);
        numHeld = (int) (end - held.begin());
    };
    if (m.isNoteOn())
    {
        drop1 ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        if (numHeld == (int) held.size()) drop1 ([first = held[0].key] (const Held& h) { return h.key == first; });
        held[(size_t) numHeld++] = { m.getNoteNumber(), m.getVelocity(), true };
        if (mode == oneNote || mode == joined) return pickNote (true, m.getVelocity());
        playKey (m.getNoteNumber(), m.getVelocity());
        releaseUnheld();
    }
    else if (m.isNoteOff())
    {
        if (pedal) { for (auto& h : held) if (h.key == m.getNoteNumber()) h.down = false; return; }
        drop1 ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        releaseUnheld();
    }
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        drop1 ([] (const Held& h) { return ! h.down; });
        releaseUnheld();
    }
    else if (m.isPitchWheel())         bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
    else if (m.isControllerOfType (1)) wheel = (float) m.getControllerValue() / 127.0f;
    else if (m.isAllNotesOff())        { numHeld = 0; for (auto& v : keys) v.gate = false; }
    else if (m.isAllSoundOff())        { pedal = false; reset(); }
}

void ChipModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };

    if (const auto wanted = modeParam->choiceIndex(); wanted != mode)
    {
        mode = wanted;
        numHeld = 0;
        for (auto& v : keys) v.gate = false;
    }
    const auto loudness = juce::Decibels::decibelsToGain (volume->natural());
    if (std::exchange (fresh, false)) gain = loudness;

    std::array<int, ownSteps> steps {};
    const auto count = ornamentSteps (steps);
    const auto loops = ornamentLoops->isOn();
    const auto ornamentStep = (float) (ornamentHz() / rate);
    const auto slide = glide->get() <= 0.0f ? 1.0f : stepOf (glide->natural() / 3.0f);
    const auto knob = stepOf (12.0f), blockDc = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 8.0f / rate * 2.0f);
    const auto range = bendRange->natural(), depth = 2.0f * vibrato->get() * vibrato->get(), byWheel = 2.0f * wheelVibrato->get() * wheelVibrato->get();
    const auto lfoStep = vibratoRate->natural() / rate, delay = vibratoDelay->natural() * 0.001f;
    const auto dropBy = drop->natural(), dropFor = dropTime->natural() * 0.001f / 3.0f, second = 1.0f / rate;
    const auto touchNow = touch->get();
    newBlock();

    auto event = midi.begin();
    for (int i = 0; i < total; ++i)
    {
        for (; event != midi.end() && (*event).samplePosition <= i; ++event) handle ((*event).getMessage());

        auto any = false;
        for (int v = 0; v < voices; ++v) any = any || keys[(size_t) v].sounding;
        quiet = any ? 0 : quiet + 1;
        if (quiet > taps && std::abs (last[0]) + std::abs (last[1]) < 1.0e-6f)
        {
            dc.fill (0.0f);
            last.fill (0.0f);
            gain = loudness;
            out[0][i] = out[1][i] = 0.0f;
            continue;
        }
        gain += (loudness - gain) * knob;

        float sums[2][2] {};
        for (int twice = 0; twice < 2; ++twice)
            for (int n = 0; n < voices; ++n)
            {
                auto& v = keys[(size_t) n];
                if (! v.sounding) continue;
                v.note += (v.goal - v.note) * slide;
                v.since += second;
                v.lfo += lfoStep;
                v.lfo -= std::floor (v.lfo);
                auto pitch = v.note + bend * range;
                if (const auto deep = (delay <= 0.001f || v.since > delay ? depth : 0.0f) + wheel * byWheel; deep > 0.0f)
                    pitch += deep * (1.0f - 4.0f * std::abs (v.lfo < 0.75f ? v.lfo - 0.25f : v.lfo - 1.25f)); // a triangle from the middle, as they had
                if (dropBy != 0.0f) pitch += dropBy * std::exp (-v.since / dropFor);
                if (count > 0)
                {
                    const auto k = (int) v.turn;
                    if (loops || k < count) { pitch += (float) steps[(size_t) (k % count)]; v.turn += ornamentStep; }
                    if (loops && v.turn >= (float) count) v.turn -= (float) count;
                    if (v.turn < 0.0f || v.turn > 1.0e6f) v.turn = 0.0f;
                }
                auto finished = false;
                const auto x = render (n, pitch, finished);
                const auto hard = 1.0f - touchNow * (1.0f - v.velocity);
                sums[0][twice] += x.left * hard;
                sums[1][twice] += x.right * hard;
                if (finished && ! v.gate) { v.sounding = false; quieten (n); }
            }

        at = (at + 2) & 63;
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto& h = history[ch];
            h[(size_t) ((at - 1) & 63)] = sums[ch][0];
            h[(size_t) at] = sums[ch][1];
            float sum = 0.0f;
            for (int tap = 0; tap < taps; ++tap) sum += kernel[(size_t) tap] * h[(size_t) ((at - tap) & 63)];
            dc[ch] += (sum - dc[ch]) * blockDc;
            last[ch] = sum - dc[ch];
            out[ch][i] = last[ch] * gain;
        }
    }
    for (; event != midi.end(); ++event) handle ((*event).getMessage());
}

} // namespace ek
