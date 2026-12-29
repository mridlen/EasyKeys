#include "Randomizer.h"
#include "../instruments/Later.h"
#include "Chain.h"
#include <mutex>
#include <regex>

namespace ek::randomizer
{

namespace
{
const juce::StringArray synths { "obxf", "fm", "ladder", "wave", "supersaw", "bassline", "mono", "poly", "fmmatrix", "grand", "morph", "hyper", "patch", "pin", "atomic", "duo", "binaural", "computer8", "console8", "console16" };

std::mutex patternsLock; // the randomizer may work on another thread than the screen's

bool matches (const juce::String& id, const char* pattern)
{
    static std::map<juce::String, std::regex> made;
    auto it = made.find (pattern);
    if (it == made.end()) it = made.emplace (pattern, std::regex (pattern, std::regex::icase | std::regex::ECMAScript)).first;
    return std::regex_search (id.toStdString(), it->second);
}

/** Left alone everywhere: how loud and in what key, how it is played, what the player's hands move, the synths'
    own effects, and what can make it silent or out of tune. */
bool leftAlone (const juce::String& synth, const juce::String& id)
{
    static const char* everywhere[] {
        "^volume$", "^tune\\d*$", "tune$", "transpose", "octave", "semi", "pitch", "vibrato", "glide", "portamento",
        "bend", "wheel", "press", "ribbon", "^voices$", "polyphony", "unison", "^saws$", "^mode$", "priority", "retrigger",
        "^trigger$", "reassign", "hqmode", "legato", "follow", "tempo", "keys\\d*$", "^osc\\dkeytrack$", "drone", "stick",
        "^out\\d", "toout", "route", "routing", "chorus", "delay", "reverb", "^eq", "pingpong", "^vca", "fixed", "hz$",
        "^bLow$", "^vco\\dlow$", "slow$", "voicing", "^accentfrom$", "^slide$", "^p[lr]\\d", "^op\\don$", "^modto$", "^lfoto$",
        "^freerun$", "^level$" };
    for (auto* p : everywhere) if (matches (id, p)) return true;
    // Frequency modulation: what each operator is tuned to makes the note; only the depths and shapes change
    if ((synth == "fm" || synth == "fmmatrix") && matches (id, "coarse|fine|detune")) return true;
    // The sound chips' ornaments are notes, and so are their operators' and oscillators' tunings
    if (juce::StringArray { "computer8", "console8", "console16", "pocket", "early", "computer16", "smallwaves", "soundcard" }.contains (synth)
        && matches (id, "^ornament|^ratio|fine\\d?$|detune|^place$|^startTime$|^sweep|^step\\d|bend|^twice$|^timer$|^cut$")) return true;
    // The board from the two-eared synth's sources to its places can take any of it anywhere
    if (synth == "binaural" && matches (id, "^m\\d\\d$|^range|^binaural$|^lforange$|^cross$|^wait|^top|^lfomode$|^lfolevel$")) return true;
    // The pin board: nothing that turns the level or the envelope's start down from the board
    if (synth == "pin" && matches (id, "tolevel$|totrigger$|toenvelope$")) return true;
    return false;
}

/** Normalised limits for settings that sound bad at one end. */
void limits (const juce::String& id, float& lowest, float& highest)
{
    lowest = 0.0f; highest = 1.0f;
    if (matches (id, "res(onance)?\\d*$|^filter\\dpolepush$|peak$|feedback")) highest = 0.65f;
    if (matches (id, "^(filter)?cutoff\\d*$|^(one|two)low$|brightness$")) lowest = 0.35f;
    if (matches (id, "^(one|two)high$|^highpass$")) highest = 0.4f; // high-passes: not so high that little is left
    if (matches (id, "attack")) highest = 0.45f;
    if (matches (id, "release")) highest = 0.65f;
    if (matches (id, "drive|saturation|bite|crossmod|^fm$")) highest = 0.6f;
    if (matches (id, "^noise$|noisemix|^(one|two)noise$")) highest = 0.35f;
    if (matches (id, "detune|spread|slop|drift")) highest = 0.5f;
    // The mixer: an oscillator, a layer or an operator turned right down can leave little to hear
    if (matches (id, "^level\\d$|^(one|two)level$|^[ab]level$|^osc\\dlevel$|^osc\\dmix$")) lowest = 0.3f;
    // The DX7's levels go by about 0.75 dB a step, so the lower half is nearly silent, and its slowest rates take
    // seconds to start
    if (matches (id, "^op\\dlevel$")) lowest = 0.7f;
    if (matches (id, "^op\\dl[1-3]$")) lowest = 0.5f;
    if (matches (id, "^op\\dr[1-3]$")) lowest = 0.35f;
}

float uniformBetween (juce::Random& r, float a, float b) { return a + (b - a) * r.nextFloat(); }

/** One of the Pin Synth's crossings of a source and a destination. */
bool isPin (const Module& m, const Param& p) { return m.info.id == "pin" && p.spec.id.containsIgnoreCase ("To"); }
} // namespace

bool canChange (const Module& m)
{
    const auto* later = laterInstrument (m.info.id);
    return later != nullptr ? later->randomizes : synths.contains (m.info.id);
}

bool isSafe (const Module& m, const Param& p, float& lowest, float& highest)
{
    if (! canChange (m)) return false;
    const std::lock_guard<std::mutex> held (patternsLock);
    // Worked out once a setting, as the patterns are many
    struct Verdict { bool safe; float lowest, highest; };
    static std::map<juce::String, Verdict> known;
    const auto key = m.info.id + "/" + p.spec.id;
    auto it = known.find (key);
    if (it == known.end())
    {
        Verdict v { ! leftAlone (m.info.id, p.spec.id), 0.0f, 1.0f };
        limits (p.spec.id, v.lowest, v.highest);
        // Not the player's own waves, which are last on the list and may not be there
        if (m.info.id == "binaural" && (p.spec.id == "waveA" || p.spec.id == "waveB")) v.highest = (float) (p.spec.steps - 3) / (float) (p.spec.steps - 1);
        it = known.emplace (key, v).first;
    }
    lowest = it->second.lowest;
    highest = it->second.highest;
    return it->second.safe;
}

Heard listen (Module& m, double sr)
{
    Heard h;
    constexpr int block = 256;
    m.enabled = true;
    m.prepare (sr, block);
    m.chosen();
    juce::AudioBuffer<float> b (2, block);
    juce::MidiBuffer midi;
    const auto held = (int) (0.8 * sr / block), all = (int) (1.2 * sr / block);
    double sum = 0.0;
    long count = 0;
    for (int k = 0; k < all; ++k)
    {
        b.clear();
        midi.clear();
        for (const auto note : { 48, 52, 55, 60 })
        {
            if (k == 0) midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
            if (k == held) midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);
        }
        m.process (b, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < block; ++i)
            {
                const auto x = b.getSample (ch, i);
                if (! std::isfinite (x)) { h.finite = false; continue; }
                h.peak = juce::jmax (h.peak, std::abs (x));
                sum += (double) x * x;
                ++count;
            }
    }
    h.rms = count > 0 ? (float) std::sqrt (sum / (double) count) : 0.0f;
    return h;
}

Result make (const Module& original, How how, juce::Random& random, int mostTries)
{
    Result result;
    if (! canChange (original)) return result;
    const auto before = original.saveState();
    // What it is measured against: the sound it starts from, as some synths are quieter than others
    float startRms = 0.0f;
    if (auto first = Chain::makeSynth (original.info.id); first != nullptr && before != nullptr)
    {
        first->loadState (*before);
        startRms = listen (*first).rms;
    }
    const auto quietest = juce::jmax (0.004f, 0.3f * startRms);
    for (result.tries = 1; result.tries <= mostTries; ++result.tries)
    {
        auto copy = Chain::makeSynth (original.info.id);
        if (copy == nullptr || before == nullptr) return result;
        copy->loadState (*before);

        // The same choices for the copy and for the module itself, setting by setting
        std::vector<std::pair<juce::String, float>> chosen;
        const auto spread = how == How::little ? 0.08f : 0.25f, switching = how == How::little ? 0.1f : 0.35f;
        for (auto* p : copy->params())
        {
            float lowest = 0.0f, highest = 1.0f;
            if (! isSafe (*copy, *p, lowest, highest)) continue;
            const auto now = p->get();
            const auto steps = p->spec.kind == Param::Kind::continuous ? 0 : juce::jmax (2, p->spec.steps);
            float next = now;
            if (steps > 0)
            {
                if (how == How::fresh || random.nextFloat() < switching)
                    next = (float) random.nextInt (steps) / (float) (steps - 1);
            }
            else if (how == How::fresh && isPin (*copy, *p))
            {
                // A board of pins set at random is noise: a few new ones, and those in use kept
                if (random.nextFloat() < 0.06f) next = uniformBetween (random, lowest, lowest + 0.6f * (highest - lowest));
            }
            else if (how == How::fresh)
                next = uniformBetween (random, lowest, highest);
            else
                next = juce::jlimit (juce::jmin (lowest, now), juce::jmax (highest, now), now + (random.nextFloat() * 2.0f - 1.0f) * spread);
            if (next != now) { p->set (next); chosen.emplace_back (p->spec.id, p->get()); }
        }

        const auto heard = listen (*copy);
        if (heard.finite && heard.rms > quietest && heard.peak < 1.6f)
        {
            for (const auto& [id, value] : chosen)
                for (auto* p : original.params())
                    if (p->spec.id == id) result.values.emplace_back (p, value);
            result.found = true;
            return result;
        }
    }
    result.tries = mostTries;
    return result;
}

} // namespace ek::randomizer
