#include "VoiceModule.h"
#include "../effects/EffectTools.h"

namespace ek
{

using tools::twoPi;
using namespace speech;

namespace { enum Mode { bySyllable, byWord, byPhrase, everything }; constexpr const char* firstWords = "Hello, I am your keyboard. Play me and I will sing."; }

VoiceModule::VoiceModule() : Module ({ "voice", "Talking Synth", "Type words, and the keys sing or say them", 0xffa6d8ff, true })
{
    mode = &add (Param::choice ("mode", "A key sings", { "A syllable", "A word", "A phrase", "Everything" }, bySyllable));
    play = &add (Param::choice ("play", "Keys", { "Chords", "One voice" }, 0));
    size = &add (Param::linear ("size", "Size", -100.0f, 100.0f, 0.0f, "%"));
    speed = &add (Param::logarithmic ("speed", "Speed", 0.3f, 3.0f, 1.0f, "x"));
    crisp = &add (Param::percent ("crisp", "Consonants", 0.5f));
    natural = &add (Param::percent ("natural", "Natural", 0.4f));
    finish = &add (Param::toggle ("finish", "Say to the end", true));
    breath = &add (Param::percent ("breath", "Breath", 0.12f));
    tension = &add (Param::percent ("tension", "Tension", 0.5f));
    glide = &add (Param::logarithmic ("glide", "Glide", 1.0f, 1000.0f, 40.0f, "ms"));
    vibrato = &add (Param::percent ("vibrato", "Vibrato", 0.25f));
    vibratoRate = &add (Param::logarithmic ("vibratoRate", "Vibrato rate", 2.0f, 10.0f, 5.3f, "Hz"));
    vibratoDelay = &add (Param::logarithmic ("vibratoDelay", "Vibrato delay", 1.0f, 3000.0f, 450.0f, "ms"));
    choir = &add (Param::choice ("choir", "Singers", { "1", "2", "3", "4", "5" }, 0));
    spread = &add (Param::percent ("spread", "Spread", 0.4f));
    attack = &add (Param::logarithmic ("attack", "Attack", 1.0f, 2000.0f, 5.0f, "ms"));
    release = &add (Param::logarithmic ("release", "Release", 5.0f, 3000.0f, 60.0f, "ms"));
    bendRange = &add (Param::linear ("bendRange", "Bend", 0.0f, 12.0f, 2.0f, "st"));
    wheelTo = &add (Param::choice ("wheelTo", "Mod wheel", { "Vibrato", "Breath", "Size" }, 0));
    juce::StringArray keys { "Off" };
    for (int k = 0; k < numResetKeys; ++k) keys.add (juce::MidiMessage::getMidiNoteName (firstResetKey + k, true, true, 4));
    resetKey = &add (Param::choice ("resetKey", "Key to start over", keys, 0));
    startAgain = &add (Param::toggle ("startAgain", "Start over", false));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
    script = std::make_unique<Script>();
    waiting = std::make_unique<Script>();
    setWords (firstWords);
}

void VoiceModule::setWords (const juce::String& t)
{
    const auto shorter = t.substring (0, mostLetters);
    if (shorter == text && ! forPanel.empty()) return;
    text = shorter;
    forPanel = syllablesOf (text);
    if ((int) forPanel.size() > mostSyllables) forPanel.resize ((size_t) mostSyllables);
    auto fresh = std::make_unique<Script>();
    fresh->syllables = forPanel;
    {
        const juce::SpinLock::ScopedLockType lock (scriptLock);
        std::swap (waiting, fresh); // the old one goes here, not on the audio thread
        isNew = true;
    }
    touched();
}

void VoiceModule::saveExtra (juce::XmlElement& xml) const { xml.createNewChildElement ("Words")->setAttribute ("text", text); }
void VoiceModule::loadExtra (const juce::XmlElement& xml)
{
    const auto* e = xml.getChildByName ("Words");
    setWords (e != nullptr ? e->getStringAttribute ("text") : juce::String (firstWords));
}

std::vector<Page> VoiceModule::panel()
{
    Graph words;
    words.type = Graph::Type::words;
    words.words = [this] { return text; };
    words.setWords = [this] (const juce::String& t) { setWords (t); };

    Graph g;
    g.type = Graph::Type::picture;
    g.live = true;
    g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
    {
        // The syllables, as they will be sung, with the next one lit
        r = r.reduced (10.0f, 4.0f);
        to.setFont (juce::FontOptions (juce::jmin (17.0f, r.getHeight() * 0.3f)));
        const auto line = to.getCurrentFont().getHeight() * 1.25f;
        const auto rows = juce::jmax (1, (int) (r.getHeight() / line));
        struct Word { juce::String text; int row; float x, w; };
        std::vector<Word> all;
        float x = 0; int row = 0;
        for (const auto& s : forPanel)
        {
            juce::String t;
            if (s.carriesOn) t = "~";
            else
            {
                for (int i = 0; i < s.numBefore; ++i) t << nameOf (s.before[i]) << " ";
                t << nameOf (s.vowel);
                for (int i = 0; i < s.numAfter; ++i) t << " " << nameOf (s.after[i]);
            }
            const auto w = juce::GlyphArrangement::getStringWidth (to.getCurrentFont(), t);
            if (x > 0 && x + w > r.getWidth()) { x = 0; ++row; }
            all.push_back ({ t, row, x, w });
            x += w + (s.endsPhrase ? 34.0f : s.endsWord ? 20.0f : 11.0f);
        }
        if (all.empty()) return;
        const auto at = (size_t) juce::jlimit (0, (int) all.size() - 1, nextSyllable());
        const auto from = juce::jlimit (0, juce::jmax (0, row - rows + 1), all[at].row - rows / 2);
        for (size_t i = 0; i < all.size(); ++i)
        {
            if (all[i].row < from || all[i].row >= from + rows) continue;
            to.setColour (i == at ? juce::Colour (info.accent) : juce::Colours::white.withAlpha (0.45f));
            to.drawText (all[i].text, juce::Rectangle<float> (r.getX() + all[i].x, r.getY() + (float) (all[i].row - from) * line, all[i].w + 4.0f, line), juce::Justification::centredLeft, false);
        }
    };
    return { { "Words", {
                 { { "Words: \"~\" holds a syllable for another note, and [HH AH L OW] gives the sounds themselves", 1.0f, { { { "mode", "A key sings" }, { "play", "" } } }, words } },
                 { { "As they will sound: the next is lit", 1.0f, { { { "resetKey", "Key to start over" }, { "startAgain", "Start over" }, { "finish", "Say to the end" } } }, g } } } },
             { "Voice", {
                 { { "Voice", 1.2f, { { { "size", "Size" }, { "tension", "Tension" }, { "breath", "Breath" }, { "natural", "Natural" } } } },
                   { "Words", 0.7f, { { { "speed", "Speed" }, { "crisp", "Consonants" } } } } },
                 { { "Notes", 0.9f, { { { "attack", "Attack" }, { "release", "Release" }, { "glide", "Glide" } } } },
                   { "Vibrato", 0.9f, { { { "vibrato", "Depth" }, { "vibratoRate", "Rate" }, { "vibratoDelay", "Delay" } } } } },
                 { { "Choir", 0.8f, { { { "choir", "Singers" }, { "spread", "Spread" } } } },
                   { "Hands", 0.8f, { { { "bendRange", "Bend" }, { "wheelTo", "Wheel" } } } },
                   { "Output", 0.3f, { { { "volume", "Volume" } } } } } } } };
}

//==============================================================================
float VoiceModule::random() { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 8388608.0f - 1.0f; }

void VoiceModule::Resonance::set (float hz, float width, float sampleRate)
{
    const auto r = std::exp (-juce::MathConstants<float>::pi * width / sampleRate);
    b = 2.0f * r * std::cos (twoPi * juce::jmin (hz, 0.46f * sampleRate) / sampleRate);
    c = -r * r;
    a = 1.0f - b - c; // the lows go through as they are
}

void VoiceModule::prepareToPlay (double sr, int)
{
    rate = (float) sr;
    loud.reset (sr, 0.03);
    loud.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (volume->natural()));
    bend = wheel = 0.0f;
    pedal = false;
    wasStartAgain = startAgain->isOn();
    reset();
}

void VoiceModule::reset()
{
    seed = 3;
    for (auto& v : voices) v = Voice();
    for (auto& v : voices)
        for (int i = 0; i < singers; ++i)
        {
            v.singer[(size_t) i].phase = 0.5f + 0.5f * random();
            v.singer[(size_t) i].drift = random();
        }
    startOver();
    sounding = 0;
}

void VoiceModule::startOver() { next = 0; lastStart = -1000000; shownNext = 0; }

bool VoiceModule::isBusy() const noexcept { return sounding.load (std::memory_order_relaxed) > 0; }

VoiceModule::Mouth VoiceModule::mouthFor (Sound s, bool end) const
{
    const auto& p = shapeOf (s);
    Mouth m;
    m.f1 = end ? p.to1 : p.f1; m.f2 = end ? p.to2 : p.f2; m.f3 = end ? p.to3 : p.f3;
    m.voice = p.voice;
    m.nose = p.nose ? 1.0f : 0.0f;
    m.hissHz = p.hissHz > 0 ? p.hissHz : 5000.0f;
    m.hissWidth = p.hissWidth > 0 ? p.hissWidth : 3000.0f;
    m.hiss = p.hiss * 2.0f * crisp->get();
    return m;
}

void VoiceModule::addStep (Voice& v, const Step& s) { if (v.numSteps < mostSteps) v.steps[(size_t) v.numSteps++] = s; }

/** A consonant, as the steps that the mouth goes through. */
void VoiceModule::addSound (Voice& v, Sound s, const Syllable& y, float quickness)
{
    const auto& p = shapeOf (s);
    auto m = mouthFor (s, false);
    const auto ms = p.ms / quickness;
    if (s == HH) // a breath through the vowel that comes
    {
        m = mouthFor (y.vowel, false);
        m.voice = 0.0f; m.breath = 0.7f * (0.5f + crisp->get());
        addStep (v, { m, ms, 14.0f });
        return;
    }
    if (! p.stops) { addStep (v, { m, ms, 13.0f }); return; }

    auto shut = m;
    shut.hiss = 0.0f;
    addStep (v, { shut, ms * 0.6f, 7.0f });
    auto burst = m;
    burst.voice = 0.0f;
    const auto lasts = s == CH || s == JH ? ms * 0.7f : 11.0f;
    addStep (v, { burst, lasts, 1.0f });
    if (p.voice == 0.0f && s != CH) // a puff of breath follows
    {
        auto puff = mouthFor (y.vowel, false);
        puff.voice = 0.0f; puff.breath = 0.55f * (0.4f + 1.2f * crisp->get());
        puff.f2 = 0.5f * (puff.f2 + p.f2);
        addStep (v, { puff, 30.0f / quickness, 10.0f });
    }
}

void VoiceModule::begin (Voice& v, const Syllable& y, bool joined)
{
    v.numSteps = v.at = 0;
    const auto fast = speed->natural();
    if (joined && ! y.carriesOn)
        for (int i = 0; i < v.syllable.numAfter; ++i) addSound (v, v.syllable.after[i], v.syllable, fast * 1.7f);
    v.syllable = y;
    if (! y.carriesOn) for (int i = 0; i < y.numBefore; ++i) addSound (v, y.before[i], y, fast * (joined ? 1.3f : 1.0f));
    addStep (v, { mouthFor (y.vowel, false), 1.0f, joined ? 22.0f : 14.0f, true });
    v.left = v.steps[0].ms * 0.001f * rate;
    if (! joined && v.numSteps > 1) { const auto g = v.steps[0].goal; v.now.f1 = g.f1; v.now.f2 = g.f2; v.now.f3 = g.f3; }
    if (! joined && v.numSteps == 1) { const auto g = v.steps[0].goal; v.now = g; v.now.voice = 0.0f; v.now.breath = v.now.hiss = 0.0f; }
    v.held = true;
}

/** The next syllable of what is being said, in the time that speaking takes. */
void VoiceModule::speakOn (Voice& v)
{
    const auto& all = script->syllables;
    v.numSteps = v.at = 0;
    if (v.nextToSay >= (int) all.size() || (! v.down && ! v.held && ! finish->isOn()))
    {
        v.speaking = false;
        addStep (v, { {}, release->natural() * 3.0f, release->natural() });
        v.steps[0].goal.f1 = v.now.f1; v.steps[0].goal.f2 = v.now.f2; v.steps[0].goal.f3 = v.now.f3;
        v.left = v.steps[0].ms * 0.001f * rate;
        return;
    }
    const auto y = all[(size_t) v.nextToSay++];
    v.syllable = y;
    const auto fast = speed->natural();
    const auto m = (Mode) mode->choiceIndex();
    const auto isLast = v.nextToSay >= (int) all.size() || (m == byWord && y.endsWord) || (m == byPhrase && y.endsPhrase);

    // The melody of speech: it sinks through the phrase, rises on what is stressed, and at the end falls, or asks
    v.said += 1.0f;
    const auto lift = natural->get() * 2.0f * ((y.stressed ? 1.8f : 0.0f) - juce::jmin (4.0f, 0.35f * v.said) + (y.endsPhrase ? (y.asks ? 6.0f : -2.0f) : 0.0f));
    const auto firstStep = v.numSteps;
    if (! y.carriesOn) for (int i = 0; i < y.numBefore; ++i) addSound (v, y.before[i], y, fast);
    const auto& shape = shapeOf (y.vowel);
    const auto ms = shape.ms / fast * (y.stressed ? 1.0f : 0.72f) * (y.endsPhrase ? 1.4f : 1.0f);
    const auto moves = shape.f1 != shape.to1 || shape.f2 != shape.to2;
    const auto holds = isLast && m == byWord && v.down;
    addStep (v, { mouthFor (y.vowel, false), moves ? ms * 0.5f : ms, 16.0f, holds });
    if (moves) addStep (v, { mouthFor (y.vowel, true), ms * 0.5f, 34.0f / fast });
    for (int i = 0; i < y.numAfter; ++i) addSound (v, y.after[i], y, fast);
    if (y.endsPhrase && ! isLast)
    {
        auto rest = v.steps[(size_t) v.numSteps - 1].goal;
        rest.voice = rest.hiss = rest.breath = 0.0f;
        addStep (v, { rest, 260.0f / fast, 18.0f });
        v.said = 0.0f;
    }
    for (int i = firstStep; i < v.numSteps; ++i) v.steps[(size_t) i].lift = lift;
    if (isLast) v.nextToSay = 1 << 20;
    v.left = v.steps[0].ms * 0.001f * rate;
}

void VoiceModule::noteOn (int key, float velocity)
{
    const auto& all = script->syllables;
    if (all.empty()) return;
    if (next >= (int) all.size()) next = 0;
    const auto m = (Mode) mode->choiceIndex();

    // Keys struck together sing the same syllable
    const auto together = clockNow - lastStart < (juce::int64) (0.045f * rate) && play->choiceIndex() == 0;
    auto at = juce::jmin (lastSyllable, (int) all.size() - 1);
    if (! together)
    {
        lastStart = clockNow;
        at = m == everything ? 0 : next;
        lastSyllable = at;
        auto after = at + 1;
        if (m == byWord) while (after < (int) all.size() && ! all[(size_t) after - 1].endsWord) ++after;
        if (m == byPhrase) while (after < (int) all.size() && ! all[(size_t) after - 1].endsPhrase) ++after;
        next = m == everything || after >= (int) all.size() ? 0 : after;
        shownNext.store (next, std::memory_order_relaxed);
    }

    Voice* v = nullptr;
    auto joined = false;
    if (play->choiceIndex() == 1)
    {
        v = &voices[0];
        joined = v->sounding && v->down;
    }
    else
    {
        for (auto& x : voices) if (x.sounding && x.key == key) v = &x;
        if (v == nullptr) for (auto& x : voices) if (! x.sounding) { v = &x; break; }
        if (v == nullptr) { v = &voices[0]; for (auto& x : voices) if ((x.down ? 1 : 0) < (v->down ? 1 : 0) || (x.down == v->down && x.since < v->since)) v = &x; }
    }
    const auto wasSounding = v->sounding;
    v->to = (float) key;
    if (! joined) { v->pitch = v->to; v->vibratoAge = 0.0f; }
    if (! wasSounding) { v->now = Mouth(); v->loud = 0.0f; v->lift = v->liftNow = 0.0f; for (auto& s : v->singer) { for (auto& t : s.throat) t.y1 = t.y2 = 0.0f; s.last = s.low = 0.0f; } v->hiss.y1 = v->hiss.y2 = v->hiss2.y1 = v->hiss2.y2 = 0.0f; }
    v->key = key;
    v->down = v->sounding = true;
    v->velocity = velocity;
    v->since = clockNow;
    v->speaking = m != bySyllable;
    if (v->speaking)
    {
        v->held = true;
        v->nextToSay = at;
        v->said = 0.0f;
        speakOn (*v);
    }
    else begin (*v, all[(size_t) at], joined || wasSounding);
}

void VoiceModule::letGo (Voice& v)
{
    v.held = false;
    if (v.speaking) return;
    // The rest of the syllable, and then silence
    const auto fast = speed->natural();
    const auto& shape = shapeOf (v.syllable.vowel);
    if (shape.f1 != shape.to1 || shape.f2 != shape.to2) addStep (v, { mouthFor (v.syllable.vowel, true), 110.0f / fast, 40.0f / fast });
    for (int i = 0; i < v.syllable.numAfter; ++i) addSound (v, v.syllable.after[i], v.syllable, fast);
    Step rest;
    rest.goal = v.steps[(size_t) juce::jmax (0, v.numSteps - 1)].goal;
    rest.goal.voice = rest.goal.hiss = rest.goal.breath = 0.0f;
    rest.ms = release->natural() * 3.0f;
    rest.quick = release->natural();
    addStep (v, rest);
}

void VoiceModule::handle (const juce::MidiMessage& m)
{
    const auto isReset = [this] (int key) { return resetKey->choiceIndex() > 0 && key == firstResetKey + resetKey->choiceIndex() - 1; };
    if (m.isNoteOn())
    {
        if (isReset (m.getNoteNumber())) startOver();
        else noteOn (m.getNoteNumber(), m.getFloatVelocity());
    }
    else if (m.isNoteOff())
    {
        for (auto& v : voices)
            if (v.sounding && v.down && v.key == m.getNoteNumber()) { v.down = false; if (! pedal) letGo (v); }
    }
    else if (m.isControllerOfType (64))
    {
        const auto was = pedal;
        pedal = m.getControllerValue() >= 64;
        if (was && ! pedal) for (auto& v : voices) if (v.sounding && ! v.down && v.held) letGo (v);
    }
    else if (m.isPitchWheel()) bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
    else if (m.isControllerOfType (1)) wheel = (float) m.getControllerValue() / 127.0f;
    else if (m.isAllNotesOff()) { for (auto& v : voices) if (v.sounding && v.held) { v.down = false; letGo (v); } }
    else if (m.isAllSoundOff()) { pedal = false; const auto n = next; reset(); next = n; shownNext = n; }
}

void VoiceModule::render (Voice& v, float* l, float* r, int n)
{
    // On to the next step, or stay on the vowel for as long as the key is held
    v.left -= (float) n;
    while (v.left <= 0.0f)
    {
        if (v.at < v.numSteps && v.steps[(size_t) v.at].holds && v.held) { v.left = 0.0f; break; }
        if (++v.at >= v.numSteps)
        {
            if (v.speaking) { speakOn (v); continue; }
            v.sounding = v.down = v.held = false;
            v.key = -1;
            return;
        }
        v.left += v.steps[(size_t) v.at].ms * 0.001f * rate;
    }
    const auto& step = v.steps[(size_t) v.at];
    const auto pace = [&] (float ms) { return 1.0f - std::exp (-(float) n / (juce::jmax (0.2f, ms) * 0.001f * rate)); };
    const auto was = v.now;
    const auto slow = pace (step.quick), quick = pace (step.quick * 0.45f);
    auto& m = v.now;
    m.f1 += (step.goal.f1 - m.f1) * slow; m.f2 += (step.goal.f2 - m.f2) * slow; m.f3 += (step.goal.f3 - m.f3) * slow;
    m.voice += (step.goal.voice - m.voice) * quick; m.breath += (step.goal.breath - m.breath) * quick;
    m.hiss += (step.goal.hiss - m.hiss) * quick; m.nose += (step.goal.nose - m.nose) * slow;
    m.hissHz = step.goal.hiss > 0.0f ? step.goal.hissHz : m.hissHz; m.hissWidth = step.goal.hiss > 0.0f ? step.goal.hissWidth : m.hissWidth;

    v.pitch += (v.to - v.pitch) * pace (glide->natural() * 0.35f);
    v.liftNow += (step.lift - v.liftNow) * pace (60.0f);
    v.vibratoAge += (float) n / rate;
    const auto wheelAt = [&] (int what) { return wheelTo->choiceIndex() == what ? wheel : 0.0f; };
    const auto grown = juce::jlimit (0.0f, 1.0f, (v.vibratoAge - vibratoDelay->natural() * 0.001f) / 0.35f);
    const auto shake = std::sin (twoPi * lfo) * (vibrato->get() * vibrato->get() * grown * 1.2f + wheelAt (0) * 0.9f);
    const auto semitones = v.pitch + v.liftNow + shake + bend * bendRange->natural();
    const auto scale = std::pow (2.0f, -(size->natural() / 100.0f + wheelAt (2) * 0.8f) * 0.62f);
    const auto many = choir->choiceIndex() + 1;
    const auto wide = spread->get(), human = natural->get();
    const auto airy = juce::jlimit (0.0f, 1.0f, breath->get() + wheelAt (1));
    const auto tense = tension->get();
    const auto open = 0.72f - 0.34f * tense;
    const auto dull = 1.0f - std::exp (-twoPi * juce::jmin (900.0f * std::pow (9.0f, tense), 0.4f * rate) / rate);
    const auto level = (0.35f + 0.65f * v.velocity) * 0.42f / std::sqrt ((float) many);
    const auto rise = 1.0f - std::exp (-1.0f / (attack->natural() * 0.001f * rate * 0.4f + 1.0f));

    v.hiss.set (m.hissHz * std::sqrt (scale), m.hissWidth, rate);
    v.hiss2.set (m.hissHz * std::sqrt (scale) * 1.12f, m.hissWidth * 1.3f, rate);
    // These are wanted for what they let through, not for the lows
    for (auto* h : { &v.hiss, &v.hiss2 }) h->a = (1.0f + h->c) * 0.8f;

    const auto start = v.loud;
    for (int k = 0; k < many; ++k)
    {
        auto& s = v.singer[(size_t) k];
        const auto side = many == 1 ? 0.0f : 2.0f * (float) k / (float) (many - 1) - 1.0f;
        s.drift += (random() - s.drift) * (float) n / (0.18f * rate) + 0.0f;
        const auto cents = side * wide * 22.0f + s.drift * human * 26.0f + s.drift * (many > 1 ? 10.0f * wide : 0.0f);
        const auto hz = juce::jmin (0.2f * rate, 440.0f * std::pow (2.0f, (semitones - 69.0f + cents / 100.0f) / 12.0f));
        const auto turn = hz / rate;
        // No throat of the same size twice. High up, a singer opens the mouth so that the first resonance stays above the note
        const auto own = scale * (1.0f + 0.05f * wide * side);
        s.throat[0].set (juce::jmax (m.f1 * own, hz * 1.03f), 70.0f + 0.05f * hz + 60.0f * airy + 80.0f * m.nose, rate);
        s.throat[1].set (juce::jmax (m.f2 * own, hz * 1.2f), 95.0f + 60.0f * m.nose, rate);
        s.throat[2].set (juce::jmax (m.f3 * own, hz * 1.4f), 140.0f, rate);
        s.throat[3].set (3450.0f * own, 220.0f, rate);
        s.throat[4].set (4500.0f * own, 320.0f, rate);
        const auto angle = juce::MathConstants<float>::pi * 0.25f * (1.0f + side * wide);
        const auto left = std::cos (angle), right = std::sin (angle);
        auto env = start;
        const auto step1 = 1.0f / (float) n;
        for (int i = 0; i < n; ++i)
        {
            const auto t = (float) (i + 1) * step1;
            const auto voiced = was.voice + (m.voice - was.voice) * t, air = was.breath + (m.breath - was.breath) * t, noisy = was.hiss + (m.hiss - was.hiss) * t;
            env += (1.0f - env) * rise;
            s.phase += turn;
            if (s.phase >= 1.0f) s.phase -= 1.0f;
            // The flow between the vocal cords, or rather how it changes: they open slowly and shut at once
            const auto p = s.phase / open;
            auto buzz = p < 1.0f ? 2.0f * p - 3.0f * p * p : 0.0f;
            const auto away = s.phase - open; // the corner at shutting is rounded, so that it doesn't whistle
            if (away < 0.0f && away > -turn) { const auto q = 1.0f + away / turn; buzz += 0.5f * q * q; }
            else if (away >= 0.0f && away < turn) { const auto q = 1.0f - away / turn; buzz -= 0.5f * q * q; }
            const auto white = random();
            const auto puffing = p < 1.0f ? 1.0f : 0.35f;
            auto x = buzz * voiced * (1.0f - 0.85f * airy * airy) + white * (air * 0.55f + voiced * airy * 0.5f * puffing);
            s.last += (x - s.last) * dull;
            x = s.last;
            for (int f = 0; f < 5; ++f) x = s.throat[f].next (x);
            s.low += (x - s.low) * juce::jmin (1.0f, twoPi * 480.0f / rate);
            x += (s.low * 1.1f - x) * m.nose;
            if (k == 0 && noisy > 1.0e-4f) { const auto y = v.hiss2.next (v.hiss.next (random())); const auto h = y * noisy * std::sqrt ((float) many) * 0.5f; l[i] += h * level * env; r[i] += h * level * env; }
            x *= level * env * 0.62f;
            l[i] += x * left; r[i] += x * right;
        }
        v.loud = env;
    }
}

void VoiceModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    {
        const juce::SpinLock::ScopedTryLockType lock (scriptLock);
        if (lock.isLocked() && isNew)
        {
            std::swap (script, waiting);
            isNew = false;
            startOver();
            for (auto& v : voices) v.speaking = false; // what it was saying is gone
        }
    }
    if (startAgain->isOn() != wasStartAgain) { wasStartAgain = startAgain->isOn(); startOver(); } // each press, whichever way it goes
    loud.setTargetValue (juce::Decibels::decibelsToGain (volume->natural()));

    const auto total = buffer.getNumSamples();
    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);
    auto event = midi.begin();
    for (int done = 0; done < total;)
    {
        for (; event != midi.end() && (*event).samplePosition <= done; ++event) handle ((*event).getMessage());
        auto n = juce::jmin (chunk, total - done);
        if (event != midi.end()) n = juce::jlimit (1, n, (*event).samplePosition - done);
        lfo += vibratoRate->natural() * (float) n / rate; lfo -= std::floor (lfo);
        for (auto& v : voices) if (v.sounding) render (v, l + done, r + done, n);
        done += n;
        clockNow += n;
    }
    for (; event != midi.end(); ++event) handle ((*event).getMessage());
    // A mouth can only open so far: many voices, or a note that falls on a resonance, bend rather than burst out
    for (auto* x : { l, r })
        for (int i = 0; i < total; ++i)
            if (const auto over = std::abs (x[i]) - 0.6f; over > 0.0f) x[i] = std::copysign (0.6f + 0.6f * over / (0.6f + over), x[i]);
    loud.applyGain (buffer, total);
    int still = 0;
    for (auto& v : voices) still += v.sounding ? 1 : 0;
    sounding.store (still, std::memory_order_relaxed);
}

//==============================================================================
const std::vector<VoiceSound>& voiceSounds()
{
    static constexpr const char* daisy = "Daisy, daisy, give me your answer, do. I'm half crazy, all for the love of you.";
    static constexpr const char* aah = "[AA]", *ooh = "[UW]";
    enum { syllable, word, phrase, all };
    static const std::vector<VoiceSound> sounds {
        { "Talking Synth", "Computer voices", firstWords, {} },
        { "Bicycle Song", "Computer voices", daisy, { { "natural", 0.1f }, { "vibrato", 0 }, { "tension", 0.6f }, { "play", 1 }, { "glide", 15 } } },
        { "Flat Robot", "Computer voices", "I am a robot. I do what you play.", { { "natural", 0 }, { "vibrato", 0 }, { "breath", 0 }, { "tension", 0.85f }, { "glide", 1 }, { "crisp", 0.6f } } },
        { "Announcement", "Computer voices", "Welcome. Please listen. The music will now begin.", { { "mode", phrase }, { "natural", 0.6f }, { "vibrato", 0 }, { "crisp", 0.65f } } },
        { "Reads It All", "Computer voices", "This is a computer. It reads what you type. Is it any good?", { { "mode", all }, { "natural", 0.65f }, { "vibrato", 0 } } },
        { "Countdown", "Computer voices", "ten nine eight seven six five four three two one zero", { { "mode", word }, { "natural", 0.2f }, { "vibrato", 0 }, { "tension", 0.7f }, { "size", 25 } } },
        { "Tiny Alien", "Computer voices", "Take me to your leader. We like your music.", { { "size", -85 }, { "natural", 0.3f }, { "tension", 0.65f }, { "vibratoRate", 8.5f }, { "vibrato", 0.45f }, { "vibratoDelay", 50 } } },
        { "Giant", "Computer voices", "Who is walking on my bridge?", { { "size", 90 }, { "tension", 0.55f }, { "breath", 0.2f }, { "speed", 0.7f }, { "glide", 120 }, { "volume", 2 } } },
        { "Whisper", "Computer voices", "Listen. Come closer. I have a secret.", { { "breath", 1 }, { "natural", 0.5f }, { "vibrato", 0 }, { "volume", 8 } } },
        { "Dance Floor", "Computer voices", "work it, move it, do it, feel the music", { { "mode", word }, { "natural", 0 }, { "vibrato", 0 }, { "tension", 0.9f }, { "crisp", 0.8f }, { "speed", 1.3f } } },

        { "Choir Aah", "Computer choirs", aah, { { "choir", 4 }, { "spread", 0.7f }, { "attack", 180 }, { "release", 500 }, { "breath", 0.25f }, { "vibrato", 0.3f } } },
        { "Choir Ooh", "Computer choirs", ooh, { { "choir", 4 }, { "spread", 0.7f }, { "attack", 220 }, { "release", 600 }, { "breath", 0.3f }, { "tension", 0.35f }, { "volume", 3 } } },
        { "Hallelujah", "Computer choirs", "Hallelujah, hallelujah, amen.", { { "choir", 4 }, { "spread", 0.65f }, { "natural", 0.5f }, { "release", 160 }, { "breath", 0.2f } } },
        { "Boys' Choir", "Computer choirs", "Gloria, gloria", { { "choir", 3 }, { "size", -55 }, { "spread", 0.5f }, { "breath", 0.3f }, { "tension", 0.4f }, { "attack", 40 }, { "release", 250 }, { "vibrato", 0.15f } } },
        { "Low Monks", "Computer choirs", "[OW] [M AA] [UW] [M IY]", { { "choir", 4 }, { "size", 45 }, { "spread", 0.6f }, { "attack", 150 }, { "release", 700 }, { "tension", 0.45f }, { "vibrato", 0.1f } } },
        { "Doo Wop", "Computer choirs", "[SH UW B] [D UW] [W AA P], [B AA] [D UW]", { { "choir", 3 }, { "spread", 0.5f }, { "natural", 0.5f }, { "crisp", 0.55f }, { "release", 40 } } },

        { "Lead Singer", "Computer singers", "la la la, na na na, oh yeah", { { "play", 1 }, { "natural", 0.6f }, { "vibrato", 0.45f }, { "glide", 70 }, { "breath", 0.15f } } },
        { "Soprano", "Computer singers", "[AA] ~ ~ ~ [OW] ~ ~ ~", { { "play", 1 }, { "size", -35 }, { "vibrato", 0.6f }, { "vibratoDelay", 250 }, { "natural", 0.5f }, { "glide", 90 }, { "tension", 0.4f }, { "release", 180 }, { "volume", -3 } } },
        { "Scat", "Computer singers", "[SH UW] [B IY] [D UW] [B AA P], [D IH] [B AA] [D IY] [D UW] [D AE T]", { { "play", 1 }, { "natural", 0.5f }, { "speed", 1.5f }, { "glide", 25 }, { "vibratoDelay", 700 } } },
        { "Vowel Bass", "Computer singers", "[AA] [IY] [OW] [EH] [UW] [AE]", { { "play", 1 }, { "natural", 0 }, { "vibrato", 0 }, { "tension", 1 }, { "size", 30 }, { "glide", 30 }, { "breath", 0 }, { "volume", -4 } } },
        { "Human Beatbox", "Computer singers", "[P UH F] [T S] [K AH] [T S]", { { "natural", 0 }, { "vibrato", 0 }, { "crisp", 1 }, { "release", 20 }, { "breath", 0.5f }, { "speed", 1.6f }, { "volume", -5 } } },

        { "Lift Announcement", "Computer voices", "Third floor. Doors opening. Mind the gap.", { { "mode", phrase }, { "natural", 0.45f }, { "vibrato", 0 }, { "size", -20 }, { "breath", 0.15f }, { "crisp", 0.55f }, { "speed", 0.9f } } },
        { "Old Wizard", "Computer voices", "Beware. The night is long, and the road is dark.", { { "size", 55 }, { "natural", 0.85f }, { "breath", 0.5f }, { "tension", 0.7f }, { "speed", 0.75f }, { "vibrato", 0.2f }, { "vibratoRate", 7 }, { "glide", 90 } } },
        { "Radio Alphabet", "Computer voices", "alpha bravo charlie delta echo foxtrot golf hotel", { { "mode", word }, { "natural", 0.35f }, { "vibrato", 0 }, { "crisp", 0.7f }, { "speed", 1.1f } } },
        { "Weather Report", "Computer voices", "Rain in the morning. Sun in the afternoon. Wind from the west.", { { "mode", phrase }, { "natural", 0.75f }, { "vibrato", 0 }, { "size", 15 }, { "speed", 1.15f } } },
        { "Malfunction", "Computer voices", "error, error, does not compute", { { "mode", word }, { "natural", 0 }, { "vibrato", 0.8f }, { "vibratoRate", 14 }, { "vibratoDelay", 0 }, { "tension", 1 }, { "crisp", 0.9f }, { "glide", 1 } } },

        { "Mixed Choir", "Computer choirs", "[AA] [EH] [IY] [OW] [UW]", { { "choir", 4 }, { "spread", 0.9f }, { "attack", 90 }, { "release", 350 }, { "breath", 0.15f }, { "natural", 0.4f }, { "vibrato", 0.25f }, { "tension", 0.6f } } },
        { "Humming Room", "Computer choirs", "[M]", { { "choir", 4 }, { "spread", 0.8f }, { "attack", 160 }, { "release", 550 }, { "size", 20 }, { "vibrato", 0.2f }, { "tension", 0.5f }, { "volume", 5 } } },
        { "Air Choir", "Computer choirs", "[HH AA] [HH OW]", { { "choir", 4 }, { "spread", 1 }, { "attack", 350 }, { "release", 1200 }, { "breath", 0.75f }, { "tension", 0.25f }, { "size", -20 }, { "volume", 6 } } },
        { "Round Of Three", "Computer choirs", "Day is done, gone the sun, sing it again", { { "choir", 3 }, { "spread", 0.6f }, { "natural", 0.6f }, { "attack", 30 }, { "release", 140 }, { "breath", 0.2f } } },

        { "Crooner", "Computer singers", "oh my love, my own, my only one", { { "play", 1 }, { "size", 25 }, { "natural", 0.7f }, { "vibrato", 0.5f }, { "vibratoDelay", 350 }, { "vibratoRate", 5 }, { "glide", 110 }, { "breath", 0.3f }, { "tension", 0.4f } } },
        { "Yodeler", "Computer singers", "[Y OW] [D AH L] [L EY] [IY] [UW]", { { "play", 1 }, { "natural", 0.4f }, { "glide", 12 }, { "vibrato", 0.3f }, { "vibratoDelay", 400 }, { "tension", 0.7f }, { "size", -10 }, { "speed", 1.2f } } },
        { "Baby Robot", "Computer singers", "ba ba boo, da da doo", { { "play", 1 }, { "size", -75 }, { "natural", 0.2f }, { "vibrato", 0.2f }, { "glide", 40 }, { "tension", 0.8f }, { "crisp", 0.4f } } },
        { "Overtone Singer", "Computer singers", "[UW] ~ [IY] ~ [UW] ~ [AA] ~", { { "play", 1 }, { "size", 60 }, { "natural", 0.1f }, { "vibrato", 0.05f }, { "tension", 1 }, { "breath", 0.05f }, { "glide", 200 }, { "attack", 60 }, { "release", 300 }, { "speed", 0.5f } } },
    };
    return sounds;
}

} // namespace ek
