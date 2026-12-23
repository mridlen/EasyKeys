#include "VocoderModule.h"

namespace ek
{

static constexpr int chunk = 16; // samples between updates of slow things

VocoderModule::VocoderModule() : Module ({ "vocoder", "Vocoder", "Sing or talk while you play: the keys get your words", 0xffff7fa8, true })
{
    const auto choice = [] (juce::String id, juce::String name, juce::StringArray texts, int def)
    {
        Param::Spec s;
        s.id = id; s.name = name;
        s.kind = Param::Kind::choice;
        s.steps = texts.size();
        s.defaultValue = (float) def / (float) (texts.size() - 1);
        s.toNatural = [last = (float) (texts.size() - 1)] (float n) { return std::round (n * last); };
        s.toText = [texts, f = s.toNatural] (float n) { return texts[(int) f (n)]; };
        return s;
    };
    input = &add (choice ("voice", "Listens to", { "1st input", "2nd input", "3rd input", "4th input" }, 0));
    bands = &add (choice ("bands", "Bands", { "10 bands", "16 bands", "24 bands" }, 1));
    smooth = &add (Param::logarithmic ("smooth", "Smoothness", 5.0f, 500.0f, 20.0f, "ms"));
    formant = &add (Param::linear ("formant", "Voice shift", -12.0f, 12.0f, 0.0f, "st", 1));
    consonants = &add (Param::percent ("consonants", "Consonants", 0.5f));

    shape = &add (Param::percent ("shape", "Hollow", 0.0f));
    thick = &add (Param::percent ("thick", "Thickness", 0.35f));
    low = &add (Param::percent ("low", "Low octave", 0.0f));
    breath = &add (Param::percent ("breath", "Whisper", 0.0f));
    bright = &add (Param::percent ("bright", "Brightness", 0.5f));
    attack = &add (Param::logarithmic ("attack", "Attack", 2.0f, 2000.0f, 5.0f, "ms"));
    release = &add (Param::logarithmic ("release", "Release", 10.0f, 4000.0f, 120.0f, "ms"));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
    voiceBands.set (voiceBands.count, rate);
}

juce::String vocoderStatus (int h, int voice, const juce::String& voiceName)
{
    if (h < 0) return {};
    if (h / 2 == 0)     return "It needs a voice to listen to";
    if (voice >= h / 2) return "This song has no " + voiceName;
    return h % 2 == 0 ? "Inputs are off. Keep the speakers low if a microphone is near them." : juce::String();
}

Module::Remedy vocoderRemedy (int h, int voice)
{
    if (h < 0) return Module::Remedy::none;
    if (h / 2 == 0) return Module::Remedy::addVoice;
    return voice < h / 2 && h % 2 == 0 ? Module::Remedy::inputsLive : Module::Remedy::none;
}

juce::String VocoderModule::status() const { return vocoderStatus (heard, voice(), input->text()); }
Module::Remedy VocoderModule::remedy() const { return vocoderRemedy (heard, voice()); }

std::vector<Page> VocoderModule::panel()
{
    Graph g;
    g.type = Graph::Type::picture;
    g.live = true;
    g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r) { drawVocoderBands (to, r, shown.data(), numShown, juce::Colour (info.accent)); };
    return { { "Vocoder", {
        { { "Your voice: deep to bright", 1.0f, { { { "voice", "" }, { "bands", "" } },
                                                  { { "smooth", "Smoothness" }, { "formant", "Voice shift" }, { "consonants", "Consonants" } } }, g } },
        { { "The sound that sings", 1.35f, { { { "shape", "Hollow" }, { "thick", "Thickness" }, { "low", "Low octave" }, { "breath", "Whisper" } } } },
          { "Shape and level", 1.35f, { { { "attack", "Attack" }, { "release", "Release" }, { "bright", "Brightness" }, { "volume", "Volume" } } } } } } } };
}

void drawVocoderBands (juce::Graphics& g, juce::Rectangle<float> r, const std::atomic<float>* shown, int n, juce::Colour colour)
{
    const auto w = r.getWidth() / (float) n;
    for (int b = 0; b < n; ++b)
    {
        const auto db = juce::Decibels::gainToDecibels (shown[b].load (std::memory_order_relaxed), -60.0f);
        const auto h = juce::jmax (2.0f, r.getHeight() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 54.0f));
        g.setColour (colour.withAlpha (h > 2.0f ? 0.9f : 0.3f));
        g.fillRoundedRectangle (r.getX() + w * (float) b + 2.0f, r.getBottom() - h, w - 4.0f, h, 2.0f);
    }
}

//==============================================================================
void VocoderModule::setBands (int n)
{
    voiceBands.set (n, rate);
    numShown = n;
}

void VocoderModule::prepareToPlay (double sr, int)
{
    rate = (float) sr;
    for (auto* s : { &duck, &loud }) s->reset (sr, s == &duck ? 0.008 : 0.03);
    duck.setCurrentAndTargetValue (1.0f);
    loud.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (volume->natural()));
    voiceBands.shift = formant->natural();
    voiceBands.tilt = bright->get();
    shapeNow = shape->get(); thickNow = thick->get(); lowNow = low->get(); breathNow = breath->get(); hissNow = consonants->get();
    pedal = false;
    bend = wheel = 0.0f;
    setBands (bandsFor (bands->choiceIndex()));
    reset();
}

void VocoderModule::reset()
{
    for (auto& n : notes) n = {};
    voiceBands.clear();
    hiss1 = hiss2 = presence = 0.0f;
}

//==============================================================================
void VocoderModule::handle (const juce::MidiMessage& m)
{
    if (m.isNoteOn())
    {
        // The same key again, else a free one, else the oldest, those let go first. A note that
        // is taken over keeps its level and its place in the wave, so nothing jumps.
        auto* best = &notes[0];
        const auto rank = [&] (const Note& n)
        {
            if (n.key == m.getNoteNumber() && n.channel == m.getChannel()) return 3;
            return n.key < 0 ? 2 : n.down || n.pedalled ? 0 : 1;
        };
        for (auto& n : notes)
            if (rank (n) > rank (*best) || (rank (n) == rank (*best) && n.age < best->age)) best = &n;
        if (best->key < 0)
            for (auto& p : best->phase) p = (float) (seed = seed * 1664525u + 1013904223u) * 2.3283064e-10f * 0.999f;
        best->key = m.getNoteNumber();
        best->channel = m.getChannel();
        best->down = true;
        best->pedalled = false;
        best->age = ++clock;
        best->loudness = 0.55f + 0.45f * m.getFloatVelocity();
    }
    else if (m.isNoteOff())
    {
        for (auto& n : notes)
            if (n.down && n.key == m.getNoteNumber() && n.channel == m.getChannel()) { n.down = false; n.pedalled = pedal; }
    }
    else if (m.isSustainPedalOn())  pedal = true;
    else if (m.isSustainPedalOff()) { pedal = false; for (auto& n : notes) n.pedalled = false; }
    else if (m.isPitchWheel())      bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f;
    else if (m.isControllerOfType (1)) wheel = (float) m.getControllerValue() / 127.0f;
    else if (m.isAllNotesOff())     for (auto& n : notes) n.down = n.pedalled = false;
    else if (m.isAllSoundOff())
    {
        reset();
        pedal = false;
    }
}

/** A falling ramp without its sharp corner, which would fold back as a harsh whistle. */
static float saw (float phase, float step)
{
    auto x = 1.0f - 2.0f * phase;
    if (phase < step)             { const auto t = phase / step;              x -= 1.0f - t * (2.0f - t); }
    else if (phase > 1.0f - step) { const auto t = (phase - 1.0f) / step;     x += 1.0f + t * (2.0f + t); }
    return x;
}
static float half (float phase) { return phase < 0.5f ? phase + 0.5f : phase - 0.5f; }

void VocoderModule::playNotes (float* left, float* right, int n)
{
    std::fill_n (left, n, 0.0f);
    std::fill_n (right, n, 0.0f);

    vibrato += 5.6f * (float) n / rate;
    if (vibrato >= 1.0f) vibrato -= 1.0f;
    const auto sway = bend + wheel * 0.5f * std::sin (juce::MathConstants<float>::twoPi * vibrato);
    const auto up = 1.0f / (juce::jmax (1.0f, attack->natural()) * 0.001f * rate);
    const auto down = std::exp (-4.6f / (release->natural() * 0.001f * rate)); // to a hundredth in the time shown
    const auto spread = thickNow * 0.22f, sides = 0.75f * std::sqrt (thickNow), centre = 1.0f - 0.35f * thickNow;

    for (auto& note : notes)
    {
        if (note.key < 0) continue;
        const auto pitch = [&] (float offset) { return juce::jmin (0.4f, 440.0f * std::pow (2.0f, ((float) note.key - 69.0f + sway + offset) / 12.0f) / rate); };
        const float steps[] { pitch (0.0f), pitch (-spread), pitch (spread), pitch (-12.0f) };
        const auto held = note.down || note.pedalled;
        for (int i = 0; i < n; ++i)
        {
            note.level = held ? juce::jmin (1.0f, note.level + up) : note.level * down;
            float w[4];
            for (size_t o = 0; o < 4; ++o)
            {
                auto& p = note.phase[o];
                p += steps[o];
                if (p >= 1.0f) p -= 1.0f;
                w[o] = saw (p, steps[o]) - (o == 3 ? 1.0f : shapeNow) * saw (half (p), steps[o]); // all of it makes a square wave
            }
            const auto g = 0.3f * note.level * note.loudness;
            const auto middle = w[0] * centre + w[3] * 0.7f * lowNow;
            left[i] += g * (middle + sides * w[1]);
            right[i] += g * (middle + sides * w[2]);
        }
        if (! held && note.level < 1.0e-4f) note = {};
    }
}

void VocoderModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const auto total = buffer.getNumSamples();
    heard = feed.count * 2 + (feed.live ? 1 : 0);
    const auto* voiceIn = feed.signal[(size_t) voice()];

    // Another number of bands means other filters, so dip to silence in between
    const auto wanted = bandsFor (bands->choiceIndex());
    auto& v = voiceBands;
    if (wanted != v.count)
    {
        if (duck.getTargetValue() > 0.0f) duck.setTargetValue (0.0f);
        else if (! duck.isSmoothing())    setBands (wanted);
    }
    if (wanted == v.count && duck.getTargetValue() == 0.0f) duck.setTargetValue (1.0f);
    loud.setTargetValue (juce::Decibels::decibelsToGain (volume->natural()));

    const auto fall = v.falling (smooth->natural(), rate);
    const auto settle = v.settling (smooth->natural(), rate);
    const auto glide = 1.0f - std::exp (-(float) chunk / (0.02f * rate));
    const auto hissHz = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 3500.0f / rate);

    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);
    auto event = midi.begin();
    for (int done = 0; done < total;)
    {
        for (; event != midi.end() && (*event).samplePosition <= done; ++event) handle ((*event).getMessage());
        auto n = juce::jmin (chunk, total - done);
        if (event != midi.end()) n = juce::jlimit (1, n, (*event).samplePosition - done);

        for (auto [now, to] : std::initializer_list<std::pair<float*, Param*>> { { &shapeNow, shape }, { &thickNow, thick }, { &lowNow, low },
                                                                                { &breathNow, breath }, { &hissNow, consonants } })
            *now += (to->get() - *now) * glide;
        if (const auto f = formant->natural(), t = bright->get(); std::abs (f - v.shift) > 1.0e-3f || std::abs (t - v.tilt) > 1.0e-4f)
        {
            v.shift += (f - v.shift) * glide;
            v.tilt += (t - v.tilt) * glide;
            v.tune();
        }

        float left[chunk], right[chunk];
        playNotes (left, right, n);
        float playing = 0.0f;
        for (auto& note : notes) playing += note.level * note.loudness;
        playing = juce::jmin (1.0f, playing);

        for (int i = 0; i < n; ++i)
        {
            VocoderBands<maxBands>::Bands outL, outR;
            const auto in = voiceIn != nullptr && std::isfinite (voiceIn[done + i]) ? voiceIn[done + i] : 0.0f;
            v.listen (in, fall, settle);

            // Notes have nothing to make an S or a T from, so the top bands get some hiss. It is
            // only heard while the voice has something up there.
            seed = seed * 1664525u + 1013904223u;
            const auto white = (float) (juce::int32) seed * 4.6566129e-10f;
            hiss1 += (white - hiss1) * hissHz;
            const auto high = white - hiss1;
            hiss2 += (high - hiss2) * hissHz;
            presence += (playing - presence) * 0.005f;
            const auto tone = 1.0f - 0.9f * breathNow;
            const auto hiss = presence * ((high - hiss2) * 0.5f * hissNow + white * 0.5f * breathNow);
            v.mouthL.run (v.speaking, left[i] * tone + hiss, outL, v.count);
            v.mouthR.run (v.speaking, right[i] * tone + hiss, outR, v.count);

            float sumL = 0.0f, sumR = 0.0f;
            for (size_t b = 0; b < (size_t) v.count; ++b)
            {
                const auto g = v.level[b] * v.gain[b];
                sumL += outL[b] * g;
                sumR += outR[b] * g;
            }
            const auto g = duck.getNextValue() * loud.getNextValue();
            l[done + i] = sumL * g;
            r[done + i] = sumR * g;
        }
        done += n;
    }
    for (; event != midi.end(); ++event) handle ((*event).getMessage());
    for (size_t b = 0; b < (size_t) v.count; ++b) shown[b].store (v.shown (b), std::memory_order_relaxed);
}

//==============================================================================
const std::vector<VocoderSound>& vocoderSounds()
{
    static const std::vector<VocoderSound> sounds {
        { "Classic Vocoder", {} },
        { "Robot", { { "bands", 0.0f }, { "shape", 1.0f }, { "thick", 0.0f }, { "smooth", 0.1f }, { "consonants", 0.35f } } },
        { "Clear Words", { { "bands", 1.0f }, { "smooth", 0.2f }, { "consonants", 0.75f }, { "bright", 0.6f }, { "thick", 0.2f } } },
        { "Wide Choir", { { "bands", 1.0f }, { "thick", 0.9f }, { "smooth", 0.5f }, { "attack", 0.45f }, { "release", 0.65f }, { "breath", 0.12f } } },
        { "Talking Pad", { { "bands", 0.5f }, { "thick", 0.8f }, { "low", 0.4f }, { "smooth", 0.8f }, { "attack", 0.65f }, { "release", 0.8f }, { "bright", 0.4f } } },
        { "Giant", { { "bands", 1.0f }, { "formant", 0.27f }, { "low", 0.8f }, { "thick", 0.4f } } },
        { "Tiny", { { "bands", 1.0f }, { "formant", 0.77f }, { "thick", 0.2f }, { "shape", 0.4f } } },
        { "Whisper", { { "bands", 1.0f }, { "breath", 1.0f }, { "consonants", 0.6f }, { "thick", 0.5f } } },
        { "Radio Announcer", { { "bands", 0.5f }, { "shape", 0.6f }, { "thick", 0.0f }, { "smooth", 0.15f }, { "consonants", 0.6f }, { "bright", 0.85f } } },
        { "Disco Voice", { { "bands", 0.0f }, { "thick", 0.6f }, { "smooth", 0.25f }, { "consonants", 0.5f }, { "bright", 0.65f }, { "release", 0.5f } } },
        { "Deep Space", { { "bands", 0.5f }, { "formant", 0.38f }, { "low", 0.6f }, { "thick", 0.7f }, { "smooth", 0.7f }, { "release", 0.85f }, { "breath", 0.15f } } },
        { "Breathy Choir", { { "bands", 1.0f }, { "breath", 0.45f }, { "thick", 0.8f }, { "smooth", 0.4f }, { "attack", 0.5f }, { "release", 0.7f } } },
        { "Organ Talk", { { "bands", 1.0f }, { "shape", 1.0f }, { "thick", 0.5f }, { "low", 0.3f }, { "smooth", 0.25f }, { "bright", 0.35f } } },
        { "Insect", { { "bands", 0.0f }, { "formant", 0.9f }, { "shape", 0.2f }, { "thick", 0.1f }, { "smooth", 0.05f }, { "bright", 0.9f } } },
        { "Low Machine", { { "bands", 0.0f }, { "formant", 0.35f }, { "low", 1.0f }, { "shape", 0.8f }, { "thick", 0.2f }, { "smooth", 0.2f }, { "volume", 0.6f } } },
        { "Velvet Robot", { { "bands", 0.5f }, { "thick", 0.45f }, { "smooth", 0.4f }, { "low", 0.35f }, { "bright", 0.3f }, { "consonants", 0.4f }, { "release", 0.35f } } },
        { "Sharp Tongue", { { "bands", 1.0f }, { "smooth", 0.0f }, { "consonants", 1.0f }, { "bright", 0.8f }, { "thick", 0.0f }, { "attack", 0.0f }, { "release", 0.1f } } },
        { "Slow Ghost", { { "bands", 0.5f }, { "smooth", 1.0f }, { "attack", 0.8f }, { "release", 1.0f }, { "breath", 0.35f }, { "thick", 0.6f }, { "consonants", 0.1f } } },
        { "Hollow Tube", { { "bands", 0.0f }, { "shape", 1.0f }, { "formant", 0.42f }, { "smooth", 0.3f }, { "thick", 0.0f }, { "consonants", 0.2f }, { "bright", 0.25f }, { "volume", 0.58f } } },
        { "Cartoon Friend", { { "bands", 1.0f }, { "formant", 0.68f }, { "smooth", 0.1f }, { "thick", 0.35f }, { "consonants", 0.55f }, { "bright", 0.55f } } },
        { "Stadium Speech", { { "bands", 1.0f }, { "thick", 1.0f }, { "low", 0.5f }, { "bright", 0.75f }, { "smooth", 0.3f }, { "release", 0.6f }, { "consonants", 0.6f } } },
        { "Cassette Announcer", { { "bands", 0.0f }, { "low", 0.0f }, { "bright", 0.2f }, { "smooth", 0.2f }, { "shape", 0.5f }, { "breath", 0.1f }, { "consonants", 0.45f } } },
        { "Half Whispered", { { "bands", 0.5f }, { "breath", 0.7f }, { "thick", 0.2f }, { "smooth", 0.25f }, { "consonants", 0.7f }, { "bright", 0.5f } } },
        { "Bass Voice Box", { { "bands", 1.0f }, { "formant", 0.32f }, { "low", 0.7f }, { "thick", 0.15f }, { "smooth", 0.15f }, { "shape", 0.3f }, { "consonants", 0.4f } } },
        { "String Speech", { { "bands", 1.0f }, { "thick", 0.7f }, { "smooth", 0.6f }, { "attack", 0.3f }, { "release", 0.5f }, { "bright", 0.6f }, { "consonants", 0.15f }, { "low", 0.2f } } },
        { "Staccato Talker", { { "bands", 0.5f }, { "smooth", 0.0f }, { "attack", 0.0f }, { "release", 0.0f }, { "thick", 0.3f }, { "consonants", 0.8f }, { "shape", 0.6f } } },
        { "Choir Of Machines", { { "bands", 0.0f }, { "thick", 1.0f }, { "shape", 0.7f }, { "formant", 0.46f }, { "attack", 0.35f }, { "release", 0.55f }, { "breath", 0.05f } } },
        { "Submerged", { { "bands", 0.5f }, { "formant", 0.4f }, { "bright", 0.0f }, { "low", 0.9f }, { "smooth", 0.65f }, { "thick", 0.5f }, { "consonants", 0.0f } } },
        { "Crystal Diction", { { "bands", 1.0f }, { "formant", 0.56f }, { "bright", 1.0f }, { "low", 0.0f }, { "smooth", 0.1f }, { "consonants", 0.9f }, { "breath", 0.08f } } },
        { "Old Science Film", { { "bands", 0.0f }, { "shape", 0.4f }, { "smooth", 0.35f }, { "low", 0.3f }, { "bright", 0.4f }, { "thick", 0.15f }, { "breath", 0.25f }, { "consonants", 0.3f } } },
        { "Duet With Myself", { { "bands", 1.0f }, { "thick", 0.55f }, { "smooth", 0.15f }, { "formant", 0.44f }, { "attack", 0.1f }, { "release", 0.3f }, { "consonants", 0.55f } } },
    };
    return sounds;
}

} // namespace ek
