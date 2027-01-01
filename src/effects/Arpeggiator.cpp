#include "Arpeggiator.h"

namespace ek
{

namespace
{
enum Mode { up, down, upAndDown, asPlayed, randomly, chord };
constexpr double stepBeats[] { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };

/** Puts the notes in the order of the pattern, with their copies an octave and more up, and
    returns how many there are then. Both arrays need room for four times as many. */
int arrange (int* notes, juce::uint8* velocities, int count, int mode, int octaves)
{
    if (mode != asPlayed) // lowest first; the arrays are tiny
        for (int i = 1; i < count; ++i)
            for (int j = i; j > 0 && notes[j - 1] > notes[j]; --j)
            {
                std::swap (notes[j - 1], notes[j]);
                std::swap (velocities[j - 1], velocities[j]);
            }
    auto total = count;
    for (int o = 1; o < octaves; ++o)
        for (int i = 0; i < count; ++i)
            if (const auto n = notes[i] + 12 * o; n <= 127)
            {
                notes[total] = n;
                velocities[total++] = velocities[i];
            }
    return total;
}

/** Which of them a step plays, or -1 for all at once. */
int pick (int count, int mode, juce::int64 step, juce::Random& random, int last)
{
    const auto i = (int) (step % count);
    switch (mode)
    {
        case down:      return count - 1 - i;
        case upAndDown: { const auto period = juce::jmax (1, 2 * count - 2); const auto p = (int) (step % period); return p < count ? p : period - p; }
        case randomly:  { auto r = random.nextInt (count); if (r == last && count > 1) r = (r + 1 + random.nextInt (count - 1)) % count; return r; }
        case chord:     return -1;
        default:        return i;
    }
}
} // namespace

Arpeggiator::Arpeggiator() : Module ({ "arpeggiator", "Arpeggiator", "Plays the keys you hold one after another, in time", 0xffb8e986, false, "Arp" })
{
    mode = &add (Param::choice ("mode", "Order", { "Up", "Down", "Up and down", "As played", "Random", "Chord", "My pattern" }, 0));
    rate = &add (Param::choice ("rate", "Each note", { "1/4", "1/8", "1/8 triplet", "1/16", "1/16 triplet", "1/32" }, 3));
    octaves = &add (Param::choice ("octaves", "Octaves", { "1", "2", "3", "4" }, 0));
    length = &add (Param::percent ("length", "Length", 0.5f));
    swing = &add (Param::percent ("swing", "Swing", 0.0f));
    hold = &add (Param::toggle ("hold", "Hold", false));
    juce::StringArray counts;
    for (int i = 1; i <= maxSteps; ++i) counts.add (juce::String (i));
    steps = &add (Param::choice ("steps", "Steps", counts, readyMade()[0].length - 1));
    // The other orders can go to the pattern's rhythm: a step with any note in it plays the next of them
    rhythm = &add (Param::toggle ("rhythm", "The order plays to my rhythm", false));
    for (size_t i = 0; i < cells.size(); ++i)
        cells[i] = pack (i < readyMade()[0].steps.size() ? readyMade()[0].steps[i] : Step { 0 });
    enabled = false; // until it is asked for
}

//==============================================================================
juce::uint32 Arpeggiator::pack (const Step& s) noexcept
{
    return (juce::uint32) (s.notes & 0xff)
         | (juce::uint32) juce::jlimit (10, 150, s.loudness) << 8
         | (s.tie ? 1u : 0u) << 16
         | (juce::uint32) (juce::jlimit (-2, 2, s.octave) + 2) << 17
         | (juce::uint32) juce::jlimit (0, 100, s.chance) << 20
         | (s.slide ? 1u : 0u) << 27
         | (s.accent ? 1u : 0u) << 28;
}

Arpeggiator::Step Arpeggiator::unpack (juce::uint32 w) noexcept
{
    return { (int) (w & 0xff), (int) ((w >> 8) & 0xff), ((w >> 16) & 1) != 0, (int) ((w >> 17) & 7) - 2, (int) ((w >> 20) & 0x7f), ((w >> 27) & 1) != 0, ((w >> 28) & 1) != 0 };
}

Arpeggiator::Step Arpeggiator::getStep (int i) const
{
    return unpack (cells[(size_t) juce::jlimit (0, maxSteps - 1, i)].load (std::memory_order_relaxed));
}

void Arpeggiator::setStep (int i, Step s)
{
    auto& c = cells[(size_t) juce::jlimit (0, maxSteps - 1, i)];
    if (const auto w = pack (s); c.load() != w) { c.store (w, std::memory_order_relaxed); touched(); }
}

void Arpeggiator::setPatternLength (int n) { steps->set ((float) (juce::jlimit (1, maxSteps, n) - 1) / (float) (maxSteps - 1)); }

void Arpeggiator::usePattern (const ReadyMade& r)
{
    for (int i = 0; i < maxSteps; ++i) setStep (i, i < (int) r.steps.size() ? r.steps[(size_t) i] : Step { 0 });
    setPatternLength (r.length);
    if (! usesPattern()) mode->set (1.0f);
}

bool Arpeggiator::isFirstPattern() const
{
    const auto& first = readyMade()[0];
    for (int i = 0; i < maxSteps; ++i)
        if (getStep (i) != (i < (int) first.steps.size() ? first.steps[(size_t) i] : Step { 0 })) return false;
    return true;
}

const std::vector<Arpeggiator::ReadyMade>& Arpeggiator::readyMade()
{
    static const auto made = []
    {
        // Rows count from 0 here: the lowest held note
        const auto bits = [] (std::initializer_list<int> rs) { int b = 0; for (auto r : rs) b |= 1 << r; return b; };
        const auto line = [&] (std::initializer_list<int> rs) { std::vector<Step> v; for (auto r : rs) v.push_back ({ r < 0 ? 0 : 1 << r }); return v; };
        std::vector<ReadyMade> m;
        m.push_back ({ "Up", 4, line ({ 0, 1, 2, 3 }) });
        m.push_back ({ "Down", 4, line ({ 3, 2, 1, 0 }) });
        m.push_back ({ "Up and down", 6, line ({ 0, 1, 2, 3, 2, 1 }) });
        m.push_back ({ "Broken chord", 8, line ({ 0, 2, 1, 2, 0, 2, 1, 2 }) });
        {
            ReadyMade r { "Bass and chord", 8, std::vector<Step> (8) };
            r.steps[0] = { 1, 120, false, -1 };
            r.steps[4] = { 1, 110, false, -1 };
            r.steps[2] = r.steps[6] = { bits ({ 1, 2, 3 }), 80 };
            m.push_back (r);
        }
        {
            ReadyMade r { "Off-beat chords", 8, std::vector<Step> (8) };
            for (int i = 1; i < 8; i += 2) r.steps[(size_t) i] = { bits ({ 0, 1, 2 }), i == 3 || i == 7 ? 110 : 85 };
            m.push_back (r);
        }
        {
            ReadyMade r { "Accents of three", 16, std::vector<Step> (16) };
            for (int i = 0; i < 16; ++i)
                r.steps[(size_t) i] = { bits ({ (i % 3) == 0 ? 0 : (i % 3) == 1 ? 1 : 2 }), (i == 0 || i == 3 || i == 6 || i == 10 || i == 13) ? 135 : 70 };
            m.push_back (r);
        }
        {
            ReadyMade r { "Long and short", 8, line ({ 0, -1, 2, 1, -1, 3, 2, 1 }) };
            r.steps[0].tie = r.steps[3].tie = true;
            m.push_back (r);
        }
        {
            ReadyMade r { "Rising octaves", 12, line ({ 0, 1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 2 }) };
            for (int i = 0; i < 12; ++i) r.steps[(size_t) i].octave = i < 3 ? -1 : i < 6 ? 0 : i < 9 ? 1 : 2;
            m.push_back (r);
        }
        {
            ReadyMade r { "Now and then", 16, line ({ 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3 }) };
            for (int i = 1; i < 16; i += 2) r.steps[(size_t) i].chance = 60;
            m.push_back (r);
        }
        {
            // In the manner of the old bass line machines: a line for one note at a time
            ReadyMade r { "Acid line", 16, line ({ 0, 0, 1, 0, 2, 0, -1, 0, 0, 1, 0, 3, -1, 0, 2, 1 }) };
            for (int i : { 0, 4, 9, 14 }) r.steps[(size_t) i].accent = true;
            for (int i : { 2, 4, 10, 14 }) r.steps[(size_t) i].slide = true;
            for (int i : { 5, 13 }) r.steps[(size_t) i].octave = 1;
            m.push_back (r);
        }
        m.push_back ({ "Empty", 16, {} });
        return m;
    }();
    return made;
}

void Arpeggiator::saveExtra (juce::XmlElement& xml) const
{
    // Written even when empty: an arpeggiator saved without it is from before "My pattern" was an order
    auto* p = xml.createNewChildElement ("Pattern");
    for (int i = 0; i < maxSteps; ++i)
        if (const auto s = getStep (i); s != Step { 0 })
        {
            auto* e = p->createNewChildElement ("Step");
            e->setAttribute ("at", i);
            juce::StringArray on;
            for (int r = 0; r < rows; ++r) if ((s.notes >> r & 1) != 0) on.add (juce::String (r + 1));
            e->setAttribute ("notes", on.joinIntoString (" "));
            if (s.loudness != 100) e->setAttribute ("loudness", s.loudness);
            if (s.tie) e->setAttribute ("tie", true);
            if (s.octave != 0) e->setAttribute ("octave", s.octave);
            if (s.chance != 100) e->setAttribute ("chance", s.chance);
            if (s.slide) e->setAttribute ("slide", true);
            if (s.accent) e->setAttribute ("accent", true);
        }
}

void Arpeggiator::loadExtra (const juce::XmlElement& xml)
{
    auto* p = xml.getChildByName ("Pattern");
    if (p == nullptr)
    {
        // Saved before there were seven orders, or not saved at all
        mode->set ((float) juce::roundToInt (mode->get() * 5.0f) / 6.0f);
        for (int i = 0; i < maxSteps; ++i) setStep (i, i < (int) readyMade()[0].steps.size() ? readyMade()[0].steps[(size_t) i] : Step { 0 });
        return;
    }
    std::array<Step, maxSteps> loaded {};
    for (auto& s : loaded) s = Step { 0 };
    for (auto* e : p->getChildWithTagNameIterator ("Step"))
    {
        const auto at = e->getIntAttribute ("at", -1);
        if (at < 0 || at >= maxSteps) continue;
        Step s { 0 };
        for (auto& t : juce::StringArray::fromTokens (e->getStringAttribute ("notes"), false))
            if (const auto r = t.getIntValue(); r >= 1 && r <= rows) s.notes |= 1 << (r - 1);
        s.loudness = juce::jlimit (10, 150, e->getIntAttribute ("loudness", 100));
        s.tie = e->getBoolAttribute ("tie");
        s.octave = juce::jlimit (-2, 2, e->getIntAttribute ("octave"));
        s.chance = juce::jlimit (0, 100, e->getIntAttribute ("chance", 100));
        s.slide = e->getBoolAttribute ("slide");
        s.accent = e->getBoolAttribute ("accent");
        loaded[(size_t) at] = s;
    }
    for (int i = 0; i < maxSteps; ++i) setStep (i, loaded[(size_t) i]);
}

std::vector<Page> Arpeggiator::panel()
{
    Graph g;
    g.type = Graph::Type::arpeggio; // the picture, or the grid for the player's own
    return { { "Arpeggiator", { { { "Pattern", 2.4f, { { { "mode", "" }, { "octaves", "Octaves" }, { "rhythm", "My rhythm" } } }, g },
                                  { "Timing", 1.0f, { { { "rate", "" } }, { { "length", "Length" }, { "swing", "Swing" } }, { { "hold", "Hold" } } } } } } } };
}

void Arpeggiator::prepareToPlay (double, int)
{
    out.ensureSize (2048);
    numKeys = numSounding = 0;
    sounding.fill (false);
    offIn = -1;
    pedalDown = false;
    wasOn = enabled;
    step = lastStep = orderStep = 0;
}

bool Arpeggiator::isUntouched() const
{
    return ! enabled && isFirstPattern() && std::all_of (params().begin(), params().end(), [] (Param* p) { return p->get() == p->spec.defaultValue && p->learned.code < 0; });
}

double Arpeggiator::stepLength() const { return stepBeats[(size_t) juce::jlimit (0, 5, rate->choiceIndex())]; }

double Arpeggiator::stepTime (juce::int64 k) const
{
    const auto len = stepLength();
    return (double) k * len + ((k & 1) != 0 ? swing->get() * 0.5 * len : 0.0); // every second one later, for a lilt
}

std::vector<std::vector<int>> Arpeggiator::pattern (std::vector<int> keys, int mode, int octaves, int steps)
{
    std::array<int, maxKeys * 4> notes {};
    std::array<juce::uint8, maxKeys * 4> velocities {};
    const auto count = (int) juce::jmin (keys.size(), (size_t) maxKeys);
    for (int i = 0; i < count; ++i) notes[(size_t) i] = keys[(size_t) i];
    const auto total = arrange (notes.data(), velocities.data(), count, mode, octaves);
    std::vector<std::vector<int>> result;
    juce::Random random (7);
    int last = -1;
    for (int s = 0; s < steps && total > 0; ++s)
    {
        const auto i = pick (total, mode, s, random, last);
        last = i;
        if (i >= 0) result.push_back ({ notes[(size_t) i] });
        else        result.emplace_back (notes.begin(), notes.begin() + total);
    }
    return result;
}

//==============================================================================
void Arpeggiator::removeKey (int index)
{
    for (int i = index; i < numKeys - 1; ++i) keys[(size_t) i] = keys[(size_t) i + 1];
    --numKeys;
}

void Arpeggiator::releaseUp()
{
    for (int i = numKeys; --i >= 0;)
        if (const auto& k = keys[(size_t) i]; ! k.isDown && ! (k.isPedalled && pedalDown) && ! holding)
            removeKey (i);
}

void Arpeggiator::endNotes (int at, juce::MidiBuffer& to)
{
    if (numSounding > 0)
        for (int n = 0; n < 128; ++n)
            if (sounding[(size_t) n]) { to.addEvent (juce::MidiMessage::noteOff (1, n), at); sounding[(size_t) n] = false; }
    numSounding = 0;
    offIn = -1;
    tiedOn = slidOn = false;
}

void Arpeggiator::sound (const std::array<bool, 128>& next, const std::array<juce::uint8, 128>& loudness, int at, juce::MidiBuffer& to, bool keep, bool overlap)
{
    // For a slide the old notes end once the new ones are there, as when a finger is late to leave its key
    const auto old = sounding;
    const auto strike = [&]
    {
        for (int n = 0; n < 128; ++n)
            if (next[(size_t) n] && ! sounding[(size_t) n])
            {
                to.addEvent (juce::MidiMessage::noteOn (1, n, loudness[(size_t) n]), at);
                sounding[(size_t) n] = true;
                ++numSounding;
            }
    };
    if (overlap) strike();
    // Notes that carry on are not struck again
    for (int n = 0; n < 128; ++n)
        if (old[(size_t) n] && ! (keep && next[(size_t) n]))
        {
            to.addEvent (juce::MidiMessage::noteOff (1, n), at);
            sounding[(size_t) n] = false;
            --numSounding;
        }
    if (! overlap) strike();
}

void Arpeggiator::playStep (int at, juce::MidiBuffer& to, bool joining)
{
    if (joining) --step;
    if (usesPattern()) return playPatternStep (at, to, joining);

    std::array<int, maxKeys * 4> notes {};
    std::array<juce::uint8, maxKeys * 4> velocities {};
    for (int i = 0; i < numKeys; ++i) { notes[(size_t) i] = keys[(size_t) i].note; velocities[(size_t) i] = keys[(size_t) i].velocity; }
    const auto total = arrange (notes.data(), velocities.data(), numKeys, mode->choiceIndex(), octaves->choiceIndex() + 1);
    if (total == 0) return;

    if (joining && mode->choiceIndex() == randomly) { ++step; return; } // it has chosen already
    const auto chosen = pick (total, mode->choiceIndex(), step++, random, lastPick);
    lastPick = chosen;
    std::array<bool, 128> next {};
    std::array<juce::uint8, 128> loudness {};
    for (int i = 0; i < total; ++i)
        if (chosen < 0 || i == chosen) { next[(size_t) notes[(size_t) i]] = true; loudness[(size_t) notes[(size_t) i]] = velocities[(size_t) i]; }
    if (! joining) endNotes (at, to);
    sound (next, loudness, at, to, joining);
    if (joining) return;
    const auto samples = stepLength() * 60.0 / juce::jmax (1.0, tempoNow) * getSampleRate();
    offIn = at + juce::jmax (1, (int) (samples * juce::jlimit (0.05f, 1.0f, length->get())));
}

void Arpeggiator::playPatternStep (int at, juce::MidiBuffer& to, bool joining)
{
    if (numKeys == 0) return;
    std::array<int, maxKeys> held {};
    std::array<juce::uint8, maxKeys> velocities {};
    for (int i = 0; i < numKeys; ++i) { held[(size_t) i] = keys[(size_t) i].note; velocities[(size_t) i] = keys[(size_t) i].velocity; }
    arrange (held.data(), velocities.data(), numKeys, 0, 1);

    const auto len = (juce::int64) patternLength();
    const auto index = (int) (step % len);
    const auto pass = (int) ((step / len) % (octaves->choiceIndex() + 1)); // each time round an octave higher, up to Octaves
    ++step;
    shown.store (index, std::memory_order_relaxed);
    auto s = getStep (index);
    if (joining && s.chance < 100) return; // it has been decided
    if (s.chance < 100 && random.nextInt (100) >= s.chance) s.notes = 0;

    std::array<bool, 128> next {};
    std::array<juce::uint8, 128> loudness {};
    auto any = false;
    const auto loudnessOf = [&s] (int velocity) { return (juce::uint8) juce::jlimit (1, 127, s.accent ? 127 : juce::roundToInt (velocity * s.loudness / 100.0)); };
    if (const auto order = mode->choiceIndex(); order != patternMode && s.notes != 0)
    {
        // The rhythm is the pattern's, and the notes are the order's
        if (joining && order == randomly) return; // it has chosen already
        std::array<int, maxKeys * 4> notes {};
        std::array<juce::uint8, maxKeys * 4> struck {};
        for (int i = 0; i < numKeys; ++i) { notes[(size_t) i] = keys[(size_t) i].note; struck[(size_t) i] = keys[(size_t) i].velocity; }
        const auto total = arrange (notes.data(), struck.data(), numKeys, order, octaves->choiceIndex() + 1);
        if (joining && orderStep > 0) --orderStep;
        const auto chosen = pick (total, order, orderStep++, random, lastPick);
        lastPick = chosen;
        for (int i = 0; i < total; ++i)
            if (const auto n = notes[(size_t) i] + 12 * s.octave; (chosen < 0 || i == chosen) && n >= 0 && n < 128)
            {
                next[(size_t) n] = any = true;
                loudness[(size_t) n] = loudnessOf (struck[(size_t) i]);
            }
        s.notes = 0;
    }
    for (int r = 0; r < rows; ++r)
        if ((s.notes >> r & 1) != 0)
        {
            const auto k = r % numKeys;
            if (const auto n = held[(size_t) k] + 12 * (r / numKeys + s.octave + pass); n >= 0 && n < 128)
            {
                next[(size_t) n] = any = true;
                loudness[(size_t) n] = loudnessOf (velocities[(size_t) k]);
            }
        }

    const auto gate = juce::jmax (1, (int) (stepLength() * 60.0 / juce::jmax (1.0, tempoNow) * getSampleRate() * juce::jlimit (0.05f, 1.0f, length->get())));
    if (joining)
    {
        if (any) sound (next, loudness, at, to, true);
        return;
    }
    if (! any)
    {
        // A rest. Notes tied into it carry on through it, as far as a note of its own would.
        if (! tiedOn) endNotes (at, to);
        else if (! s.tie) { tiedOn = false; offIn = at + gate; }
        return;
    }
    sound (next, loudness, at, to, tiedOn || slidOn, slidOn);
    tiedOn = s.tie;
    slidOn = s.slide;
    offIn = s.tie || s.slide ? -1 : at + gate;
}

void Arpeggiator::start (int at, juce::MidiBuffer& to)
{
    // It starts at once, and the next step that is too near for a note of its own is left out
    startAt = -1;
    if (numKeys == 0) return;
    step = orderStep = 0;
    firstAt = clock + at;
    playStep (at, to);
    const auto len = stepLength(), target = beatNow + at * beatsPerSample + 0.5 * len;
    auto k0 = (juce::int64) std::floor (target / len);
    while (stepTime (k0) >= target) --k0;
    while (stepTime (k0 + 1) < target) ++k0;
    lastStep = k0;
}

void Arpeggiator::take (const juce::MidiMessage& m, int at, juce::MidiBuffer& to)
{
    if (m.isNoteOn())
    {
        const auto anyDown = std::any_of (keys.begin(), keys.begin() + numKeys, [] (const Key& k) { return k.isDown; });
        if (holding && ! anyDown) numKeys = 0; // a new chord replaces the one that was held
        const auto wasIdle = numKeys == 0;
        auto k = std::find_if (keys.begin(), keys.begin() + numKeys, [&] (const Key& x) { return x.note == m.getNoteNumber(); });
        if (k == keys.begin() + numKeys)
        {
            if (numKeys == maxKeys) return;
            ++numKeys;
        }
        *k = { m.getNoteNumber(), m.getVelocity(), true, false };
        // Keys of a chord seldom go down together. One that comes soon after the first is let into its step.
        if (! wasIdle && startAt < 0 && step == 1 && clock + at - firstAt < (juce::int64) (0.025 * getSampleRate()))
            playStep (at, to, true);
        if (wasIdle) startAt = at;
        return;
    }
    if (m.isNoteOff())
    {
        for (int i = 0; i < numKeys; ++i)
            if (auto& k = keys[(size_t) i]; k.note == m.getNoteNumber())
            {
                k.isDown = false;
                k.isPedalled = pedalDown;
                releaseUp();
                if (numKeys == 0) endNotes (at, to);
                break;
            }
        return;
    }
    if (m.isControllerOfType (64))
    {
        // Not passed on, as it would hold the notes of the pattern into each other. It holds the keys instead.
        pedalDown = m.getControllerValue() >= 64;
        pedalChannel = m.getChannel();
        releaseUp();
        if (numKeys == 0) endNotes (at, to);
        return;
    }
    if (m.isAllNotesOff() || m.isAllSoundOff())
    {
        numKeys = 0;
        endNotes (at, to);
    }
    to.addEvent (m, at);
}

void Arpeggiator::run (juce::MidiBuffer& midi, int n, const VoiceFeed& feed)
{
    const auto on = enabled.load();
    if (! on && ! wasOn && midi.isEmpty()) return;

    out.clear();
    const auto sr = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    tempoNow = feed.tempo > 0.0 ? feed.tempo : 120.0;
    beatsPerSample = tempoNow / 60.0 / sr;
    beatNow = feed.hasBeat() ? feed.beat : ownBeat;
    holding = hold->isOn() && feed.isPlayed; // what it holds ends with a switch to another layout
    ownBeat = beatNow + n * beatsPerSample;
    const auto from = due.after (beatNow, beatsPerSample);
    due.played (beatNow, n, beatsPerSample);

    if (on != wasOn)
    {
        wasOn = on;
        if (on)
        {
            // The keys that are down were sounding by themselves, and go into the pattern instead
            for (int i = 0; i < numKeys; ++i) out.addEvent (juce::MidiMessage::noteOff (1, keys[(size_t) i].note), 0);
            // The pedal holds the keys from here on, so the instrument must not go on holding every note
            if (pedalDown) out.addEvent (juce::MidiMessage::controllerEvent (pedalChannel, 64, 0), 0);
            if (numKeys > 0)
            {
                const auto firstKeys = keys;
                const auto count = numKeys;
                numKeys = 0;
                for (int i = 0; i < count; ++i) take (juce::MidiMessage::noteOn (1, firstKeys[(size_t) i].note, firstKeys[(size_t) i].velocity), 0, out);
            }
        }
        else
        {
            endNotes (0, out);
            for (int i = numKeys; --i >= 0;)
                if (keys[(size_t) i].isDown) out.addEvent (juce::MidiMessage::noteOn (1, keys[(size_t) i].note, keys[(size_t) i].velocity), 0);
                else                         removeKey (i);
            if (pedalDown) out.addEvent (juce::MidiMessage::controllerEvent (pedalChannel, 64, 127), 0); // and back again
        }
    }

    if (! on)
    {
        // Passed on as they are, but the keys are followed for when it is switched on
        for (const auto e : midi)
        {
            const auto m = e.getMessage();
            if (m.isNoteOn() && numKeys < maxKeys)
            {
                auto k = std::find_if (keys.begin(), keys.begin() + numKeys, [&] (const Key& x) { return x.note == m.getNoteNumber(); });
                if (k == keys.begin() + numKeys) ++numKeys;
                *k = { m.getNoteNumber(), m.getVelocity(), true, false };
            }
            else if (m.isNoteOff())
            {
                for (int i = 0; i < numKeys; ++i) if (keys[(size_t) i].note == m.getNoteNumber()) { removeKey (i); break; }
            }
            else if (m.isControllerOfType (64)) { pedalDown = m.getControllerValue() >= 64; pedalChannel = m.getChannel(); }
            else if (m.isAllNotesOff() || m.isAllSoundOff()) numKeys = 0;
            out.addEvent (m, e.samplePosition);
        }
        shown.store (-1, std::memory_order_relaxed);
        clock += n;
        midi.swapWith (out);
        return;
    }

    releaseUp(); // Hold may have been switched off
    if (numKeys == 0 && numSounding > 0 && offIn < 0) endNotes (0, out);

    // Steps are counted from the song's first beat. If its clock went back, or the notes got
    // shorter or longer, they are counted afresh from here.
    const auto len = stepLength();
    auto kMin = (juce::int64) std::floor (beatNow / len);
    while (stepTime (kMin) > from) --kMin;
    while (stepTime (kMin) <= from) ++kMin; // the first that is due
    if (lastStep > kMin + 2) lastStep = kMin - 1;
    lastStep = juce::jmax (lastStep, kMin - 1);
    const auto nextStep = [&]
    {
        const auto s = (int) std::ceil ((stepTime (lastStep + 1) - beatNow) / beatsPerSample - 1.0e-6);
        return s < n ? juce::jmax (0, s) : std::numeric_limits<int>::max();
    };

    constexpr auto never = std::numeric_limits<int>::max();
    auto it = midi.begin();
    for (;;)
    {
        const auto atKey = it != midi.end() ? (*it).samplePosition : never;
        const auto atStep = numKeys > 0 ? nextStep() : never;
        const auto atEnd = numSounding > 0 && offIn >= 0 && offIn < n ? offIn : never;
        const auto t = juce::jmin (atKey, atStep, atEnd);
        if (startAt >= 0 && atKey != startAt) { start (startAt, out); continue; } // every key of that moment is in
        if (t == never) break;
        if (atEnd == t)      endNotes (t, out);
        else if (atKey == t) { take ((*it).getMessage(), t, out); ++it; }
        else                 { ++lastStep; playStep (t, out); }
    }
    if (offIn >= 0) offIn -= n;
    clock += n;
    if (numKeys == 0) shown.store (-1, std::memory_order_relaxed);
    midi.swapWith (out);
}

//==============================================================================
void Arpeggiator::draw (juce::Graphics& g, juce::Rectangle<float> r)
{
    // What C, E and G would play, over two bars of the chosen notes at most
    constexpr int steps = 16;
    const auto notes = pattern ({ 60, 64, 67 }, mode->choiceIndex(), octaves->choiceIndex() + 1, steps);
    const auto accent = juce::Colour (info.accent);
    g.setColour (juce::Colour (0xff0d171c));
    g.fillRoundedRectangle (r, 4.0f);
    if (notes.empty()) return;
    auto lowest = 127, highest = 0;
    for (auto& s : notes) for (auto n : s) { lowest = juce::jmin (lowest, n); highest = juce::jmax (highest, n); }
    const auto inner = r.reduced (10.0f, 12.0f);
    const auto w = inner.getWidth() / (float) steps;
    const auto rowHeight = juce::jmin (10.0f, inner.getHeight() / (float) juce::jmax (1, highest - lowest + 1));
    const auto yOf = [&] (int n) { return inner.getBottom() - (float) (n - lowest + 1) * inner.getHeight() / (float) juce::jmax (1, highest - lowest + 1); };
    g.setColour (accent.withAlpha (0.12f));
    for (int i = 0; i < steps; i += 4) g.fillRect (inner.getX() + (float) i * w, inner.getY(), 1.0f, inner.getHeight());
    g.setColour (accent);
    for (int i = 0; i < steps; ++i)
    {
        const auto x = inner.getX() + ((float) i + ((i & 1) != 0 ? swing->get() * 0.5f : 0.0f)) * w;
        for (auto n : notes[(size_t) i])
            g.fillRoundedRectangle (x, yOf (n) + (inner.getHeight() / (float) juce::jmax (1, highest - lowest + 1) - rowHeight) * 0.5f,
                                    juce::jmax (3.0f, w * juce::jlimit (0.05f, 1.0f, length->get()) - 2.0f), rowHeight, 2.0f);
    }
}

} // namespace ek
