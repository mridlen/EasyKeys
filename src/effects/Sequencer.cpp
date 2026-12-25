#include "Sequencer.h"
#include "../core/StepsDue.h"

namespace ek
{

double Sequencer::stepBeats (int r)
{
    static constexpr double beats[] { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 }; // as the arpeggiator's
    return beats[(size_t) juce::jlimit (0, 5, r)];
}

Sequencer::Sequencer() : Module ({ "sequencer", "Sequencer", "Plays a pattern by itself while the song runs", 0xffff9e6b, false, "Seq" })
{
    choice = &add (Param::choice ("pattern", "Pattern", { "A", "B", "C", "D" }, 0));
    rate = &add (Param::choice ("rate", "Each step", { "1/4", "1/8", "1/8 triplet", "1/16", "1/16 triplet", "1/32" }, 3));
    gate = &add (Param::percent ("gate", "Length", 0.8f));
    swing = &add (Param::percent ("swing", "Swing", 0.0f));
    change = &add (Param::choice ("change", "Another pattern comes in", { "At the next bar", "When this one ends", "At once" }, 0));
    transpose = &add (Param::linear ("transpose", "Transpose", -24.0f, 24.0f, 0.0f, "st"));
    for (auto& l : lengths) l = 16;
    skip.fill (-1);
    enabled = false; // until it is asked for
}

//==============================================================================
juce::uint32 Sequencer::pack (const Note& n) noexcept
{
    return 0x80000000u | (juce::uint32) juce::jlimit (0, 127, n.note) | (juce::uint32) juce::jlimit (1, 127, n.velocity) << 7
         | (juce::uint32) (juce::jlimit (1, maxSteps, n.length) - 1) << 14 | (juce::uint32) juce::jlimit (0, 100, n.chance) << 20;
}

Sequencer::Note Sequencer::unpack (juce::uint32 w) noexcept
{
    return { (int) (w & 0x7f), (int) (w >> 7 & 0x7f), (int) (w >> 14 & 0x3f) + 1, (int) (w >> 20 & 0x7f) };
}

std::vector<Sequencer::Note> Sequencer::notesAt (int p, int step) const
{
    std::vector<Note> result;
    if (isPlace (p, step))
        for (int i = 0; i < notesAtOnce; ++i) if (const auto w = cell (p, step, i).load (std::memory_order_relaxed); w != 0) result.push_back (unpack (w));
    return result;
}

std::optional<Sequencer::Note> Sequencer::noteAt (int p, int step, int note) const
{
    if (isPlace (p, step))
        for (int i = 0; i < notesAtOnce; ++i)
            if (const auto w = cell (p, step, i).load (std::memory_order_relaxed); w != 0 && (int) (w & 0x7f) == note) return unpack (w);
    return {};
}

bool Sequencer::setNote (int p, int step, Note n) noexcept
{
    if (! isPlace (p, step) || ! juce::isPositiveAndBelow (n.note, 128)) return false;
    auto place = -1;
    for (int i = notesAtOnce; --i >= 0;)
    {
        const auto w = cell (p, step, i).load (std::memory_order_relaxed);
        if (w != 0 && (int) (w & 0x7f) == n.note) { place = i; break; }
        if (w == 0) place = i;
    }
    if (place < 0) return false;
    const auto w = pack (n);
    if (cell (p, step, place).exchange (w, std::memory_order_relaxed) != w) touched();
    return true;
}

void Sequencer::removeNote (int p, int step, int note) noexcept
{
    if (! isPlace (p, step)) return;
    for (int i = 0; i < notesAtOnce; ++i)
        if (const auto w = cell (p, step, i).load (std::memory_order_relaxed); w != 0 && (int) (w & 0x7f) == note)
        {
            cell (p, step, i).store (0, std::memory_order_relaxed);
            touched();
        }
}

void Sequencer::setFlag (int p, int step, juce::uint8 which, bool isOn) noexcept
{
    if (! isPlace (p, step)) return;
    auto& m = marks[(size_t) (p * maxSteps + step)];
    const auto was = m.load (std::memory_order_relaxed);
    const auto now = (juce::uint8) (isOn ? was | which : was & ~which);
    if (now != was) { m.store (now, std::memory_order_relaxed); touched(); }
}

void Sequencer::setPatternLength (int p, int steps) noexcept
{
    if (! juce::isPositiveAndBelow (p, numPatterns)) return;
    steps = juce::jlimit (1, maxSteps, steps);
    if (lengths[(size_t) p].exchange (steps, std::memory_order_relaxed) != steps) touched();
}

bool Sequencer::isEmpty (int p) const noexcept
{
    if (! juce::isPositiveAndBelow (p, numPatterns)) return true;
    const auto n = patternLength (p); // what is past the end isn't heard
    for (int s = 0; s < n; ++s)
        for (int i = 0; i < notesAtOnce; ++i) if (cell (p, s, i).load (std::memory_order_relaxed) != 0) return false;
    return true;
}

void Sequencer::clear (int p) noexcept
{
    if (! juce::isPositiveAndBelow (p, numPatterns)) return;
    auto any = false;
    for (int s = 0; s < maxSteps; ++s)
    {
        for (int i = 0; i < notesAtOnce; ++i) any = cell (p, s, i).exchange (0, std::memory_order_relaxed) != 0 || any;
        any = marks[(size_t) (p * maxSteps + s)].exchange (0, std::memory_order_relaxed) != 0 || any;
    }
    if (any) touched();
}

void Sequencer::copy (int from, int to) noexcept
{
    if (from == to || ! isPlace (from, 0) || ! isPlace (to, 0)) return;
    for (int s = 0; s < maxSteps; ++s)
    {
        for (int i = 0; i < notesAtOnce; ++i) cell (to, s, i).store (cell (from, s, i).load (std::memory_order_relaxed), std::memory_order_relaxed);
        marks[(size_t) (to * maxSteps + s)].store (flags (from, s), std::memory_order_relaxed);
    }
    lengths[(size_t) to] = patternLength (from);
    touched();
}

void Sequencer::use (const ReadyMade& r, int part, int p)
{
    clear (p);
    setPatternLength (p, r.length);
    const auto* text = r.parts[(size_t) juce::jlimit (0, numPatterns - 1, part)];
    if (text != nullptr && r.isBeat)
    {
        for (const auto& row : juce::StringArray::fromTokens (text, "|", ""))
        {
            const auto note = row.getIntValue();
            const auto hits = row.fromFirstOccurrenceOf (" ", false, false);
            for (int i = 0; i < hits.length() && i < maxSteps; ++i)
                switch (hits[i])
                {
                    case 'x': setNote (p, i, { note, 100 }); break;
                    case 'X': setNote (p, i, { note, 124 }); break;
                    case 'o': setNote (p, i, { note, 62 }); break;
                    case '?': setNote (p, i, { note, 74, 1, 45 }); break;
                    default: break;
                }
        }
    }
    else if (text != nullptr)
    {
        int step = 0;
        std::vector<Note> last;
        int lastAt = 0;
        for (const auto& word : juce::StringArray::fromTokens (text, " ", ""))
        {
            if (word.isEmpty()) continue;
            if (word == "-") // carries on
                for (auto& n : last) { ++n.length; setNote (p, lastAt, n); }
            else if (word == ".") last.clear();
            else
            {
                last.clear();
                lastAt = step;
                const auto isHard = word.containsChar ('!');
                for (const auto& one : juce::StringArray::fromTokens (word.removeCharacters ("!~"), "+", "")) { last.push_back ({ one.getIntValue(), 100 }); setNote (p, step, last.back()); }
                setAccent (p, step, isHard);
                setSlide (p, step, word.containsChar ('~'));
            }
            ++step;
        }
    }
    rate->set (positionOf (*rate, (float) r.rate));
    swing->set (r.swing);
}

void Sequencer::useAll (const ReadyMade& r)
{
    for (int p = 0; p < numPatterns; ++p)
        if (r.parts[(size_t) p] != nullptr) use (r, p, p);
        else                                { clear (p); setPatternLength (p, r.length); }
    choosePattern (0);
}

void Sequencer::empty()
{
    for (auto* p : params()) p->reset();
    for (int p = 0; p < numPatterns; ++p) { clear (p); setPatternLength (p, 16); }
    enabled = recording = false;
    cameWithSound = false;
}

void Sequencer::bring (const ReadyMade& r)
{
    empty();
    useAll (r);
    enabled = true;
    cameWithSound = true;
    changesBrought = changeCount();
}

bool Sequencer::isUntouched() const
{
    if (enabled) return false;
    for (int p = 0; p < numPatterns; ++p)
    {
        if (patternLength (p) != 16) return false;
        for (int s = 0; s < maxSteps; ++s)
        {
            if (flags (p, s) != 0) return false;
            for (int i = 0; i < notesAtOnce; ++i) if (cell (p, s, i).load (std::memory_order_relaxed) != 0) return false;
        }
    }
    return onOff.learned.code < 0 && std::all_of (params().begin(), params().end(), [] (Param* p) { return p->get() == p->spec.defaultValue && p->learned.code < 0; });
}

//==============================================================================
void Sequencer::saveExtra (juce::XmlElement& xml) const
{
    for (int p = 0; p < numPatterns; ++p)
    {
        auto* e = xml.createNewChildElement ("Pattern");
        e->setAttribute ("name", choice->spec.toText ((float) p / (float) (numPatterns - 1)));
        e->setAttribute ("length", patternLength (p));
        for (int s = 0; s < maxSteps; ++s)
        {
            const auto notes = notesAt (p, s);
            if (notes.empty() && flags (p, s) == 0) continue;
            auto* step = e->createNewChildElement ("Step");
            step->setAttribute ("at", s);
            juce::StringArray words; // note/loudness/steps/chance
            for (const auto& n : notes) words.add (juce::String (n.note) + "/" + juce::String (n.velocity) + "/" + juce::String (n.length) + "/" + juce::String (n.chance));
            step->setAttribute ("notes", words.joinIntoString (" "));
            if (isAccent (p, s)) step->setAttribute ("accent", true);
            if (isSlide (p, s)) step->setAttribute ("slide", true);
        }
    }
}

void Sequencer::loadExtra (const juce::XmlElement& xml)
{
    std::array<bool, numPatterns> found {};
    int p = 0;
    for (auto* e : xml.getChildWithTagNameIterator ("Pattern"))
    {
        if (p >= numPatterns) break;
        clear (p);
        setPatternLength (p, e->getIntAttribute ("length", 16));
        for (auto* step : e->getChildWithTagNameIterator ("Step"))
        {
            const auto at = step->getIntAttribute ("at", -1);
            if (! isPlace (p, at)) continue;
            for (const auto& word : juce::StringArray::fromTokens (step->getStringAttribute ("notes"), false))
            {
                const auto parts = juce::StringArray::fromTokens (word, "/", "");
                const auto part = [&] (int i, int otherwise) { return i < parts.size() ? parts[i].getIntValue() : otherwise; };
                setNote (p, at, { part (0, -1), part (1, 100), part (2, 1), part (3, 100) }); // which leaves out what makes no sense
            }
            setAccent (p, at, step->getBoolAttribute ("accent"));
            setSlide (p, at, step->getBoolAttribute ("slide"));
        }
        found[(size_t) p++] = true;
    }
    for (int i = 0; i < numPatterns; ++i) if (! found[(size_t) i]) { clear (i); setPatternLength (i, 16); }
    cameWithSound = false;
    recording = false;
}

std::vector<Page> Sequencer::panel()
{
    Graph g;
    g.type = Graph::Type::sequence;
    return { { "Pattern", { { { {}, 1.0f, {}, g } } } },
             { "Timing", { { { "Steps", 1.2f, { { { "rate", "" } }, { { "gate", "Length" }, { "swing", "Swing" } } } },
                             { "Patterns", 1.2f, { { { "pattern", "" } }, { { "transpose", "Transpose" } } } } },
                           { { "Another pattern comes in", 1.0f, { { { "change", "" } } } } } } } };
}

void Sequencer::prepareToPlay (double, int)
{
    out.ensureSize (4096);
    numOn = 0;
    held.fill (0); kept.fill (0); takes.fill ({}); skip.fill (-1);
    pedalDown = pedalIsOurs = wasPlaying = false;
    lastStep = origin = 0;
    shownStep = -1;
}

//==============================================================================
double Sequencer::stepTime (juce::int64 k) const noexcept { return (double) k * len + ((k & 1) != 0 ? late : 0.0); } // every second one later, for a lilt

bool Sequencer::startsBar (juce::int64 k) const noexcept
{
    const auto barOf = [this] (juce::int64 s) { return std::floor ((double) s * len / barBeats + 1.0e-6); };
    return barOf (k) != barOf (k - 1);
}

bool Sequencer::isBusy() const noexcept { return numOn > 0 || (wasPlaying && ! (isEmpty (playing) && isEmpty (pattern()))); }

bool Sequencer::listen (const VoiceFeed& feed) noexcept
{
    songRuns.store (feed.runs, std::memory_order_relaxed);
    if (! feed.hasBeat()) return false;
    if (auditioning.load (std::memory_order_relaxed) != 0) return true;
    return feed.runs && feed.isPlayed && enabled.load (std::memory_order_relaxed) && (! isEmpty (playing) || ! isEmpty (pattern()));
}

void Sequencer::endAt (int i, int at)
{
    const auto note = on[(size_t) i].note;
    on[(size_t) i] = on[(size_t) --numOn];
    if (held[(size_t) note] == 0 && kept[(size_t) note] == 0) out.addEvent (juce::MidiMessage::noteOff (1, note), at); // or the player goes on holding it
}

void Sequencer::endAll (int at) { while (numOn > 0) endAt (numOn - 1, at); }

void Sequencer::strike (int note, int velocity, double end, bool slides, int at)
{
    for (int i = 0; i < numOn; ++i)
        if (on[(size_t) i].note == note)
        {
            if (on[(size_t) i].slides && end > on[(size_t) i].end) { on[(size_t) i].end = end; on[(size_t) i].slides = slides; return; } // slid into itself, it goes on
            on[(size_t) i] = on[(size_t) --numOn];
            out.addEvent (juce::MidiMessage::noteOff (1, note), at);
            break;
        }
    if (const auto ch = juce::jmax (held[(size_t) note], kept[(size_t) note]); ch > 0) out.addEvent (juce::MidiMessage::noteOff (ch, note), at);
    if (numOn == (int) on.size()) endAt (0, at);
    out.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) velocity), at);
    on[(size_t) numOn++] = { note, end, slides };
}

void Sequencer::record (int note, int velocity, double beat)
{
    // To the nearest step
    auto k = (juce::int64) std::floor (beat / len);
    while (stepTime (k) > beat) --k;
    while (stepTime (k + 1) <= beat) ++k;
    if (stepTime (k + 1) - beat < beat - stepTime (k)) ++k;
    const auto length = (juce::int64) patternLength (playing);
    const auto index = (int) (((k - origin) % length + length) % length);
    const auto written = note - transposed(); // so that it comes back as it was played
    if (setNote (playing, index, { written, velocity })) takes[(size_t) note] = { juce::jmax ((juce::int64) 0, k), index, playing, written };
    if (k > lastStep) skip[(size_t) note] = k; // it has just been heard, a little early
}

void Sequencer::take (const juce::MidiMessage& m, int at)
{
    const auto isOurs = [this] (int note) { for (int i = 0; i < numOn; ++i) if (on[(size_t) i].note == note) return i; return -1; };
    if (m.isNoteOn())
    {
        const auto note = (size_t) m.getNoteNumber();
        if (const auto i = isOurs ((int) note); i >= 0) // the player's takes its place
        {
            on[(size_t) i] = on[(size_t) --numOn];
            out.addEvent (juce::MidiMessage::noteOff (1, (int) note), at);
        }
        else if (kept[note] > 0) out.addEvent (juce::MidiMessage::noteOff (kept[note], (int) note), at);
        kept[note] = 0;
        held[note] = (juce::uint8) m.getChannel();
        out.addEvent (m, at);
        if (recording.load (std::memory_order_relaxed) && wasPlaying) record ((int) note, m.getVelocity(), beatNow + at * beatsPerSample);
        return;
    }
    if (m.isNoteOff())
    {
        const auto note = (size_t) m.getNoteNumber();
        held[note] = 0;
        if (auto& t = takes[note]; t.step >= 0)
        {
            // As long as the key was down, to the nearest step
            if (recording.load (std::memory_order_relaxed) && wasPlaying && t.pattern == playing)
                if (auto n = noteAt (t.pattern, t.index, t.note))
                {
                    n->length = juce::jlimit (1, patternLength (t.pattern), juce::roundToInt ((beatNow + at * beatsPerSample - stepTime (t.step)) / len));
                    setNote (t.pattern, t.index, *n);
                }
            t.step = -1;
        }
        if (pedalDown && pedalIsOurs) { kept[note] = (juce::uint8) m.getChannel(); return; }
        if (isOurs ((int) note) >= 0) return; // ends when it does
        out.addEvent (m, at);
        return;
    }
    if (m.isControllerOfType (64))
    {
        // While a pattern plays the pedal isn't passed on, as it would hold the pattern's notes into each other: it holds the player's
        const auto down = m.getControllerValue() >= 64;
        if (down && ! pedalDown) pedalIsOurs = wasPlaying;
        pedalDown = down;
        if (! pedalIsOurs) { out.addEvent (m, at); return; }
        if (! down)
        {
            pedalIsOurs = false;
            for (size_t note = 0; note < 128; ++note)
                if (const auto ch = std::exchange (kept[note], (juce::uint8) 0); ch > 0 && held[note] == 0 && isOurs ((int) note) < 0)
                    out.addEvent (juce::MidiMessage::noteOff (ch, (int) note), at);
        }
        return;
    }
    if (m.isAllNotesOff() || m.isAllSoundOff())
    {
        endAll (at);
        held.fill (0); kept.fill (0); takes.fill ({});
        pedalDown = pedalIsOurs = false;
    }
    out.addEvent (m, at);
}

void Sequencer::playStep (juce::int64 k, int at)
{
    if (const auto wanted = pattern(); wanted != playing)
    {
        const auto length = (juce::int64) patternLength (playing);
        const auto when = change->choiceIndex();
        if (when == 2) playing = wanted; // goes on where the other was
        else if (when == 0 ? startsBar (k) : (k - origin) % length == 0) { playing = wanted; origin = k; }
        if (playing == wanted) takes.fill ({});
    }
    const auto length = (juce::int64) patternLength (playing);
    const auto index = (int) (((k - origin) % length + length) % length);
    shownStep.store (index, std::memory_order_relaxed);
    shownPattern.store (playing, std::memory_order_relaxed);

    const auto up = transposed();
    const auto marked = flags (playing, index);
    for (int i = 0; i < notesAtOnce; ++i)
    {
        const auto w = cell (playing, index, i).load (std::memory_order_relaxed);
        if (w == 0) continue;
        const auto n = unpack (w);
        if (n.chance < 100 && random.nextInt (100) >= n.chance) continue;
        const auto note = n.note + up;
        if (! juce::isPositiveAndBelow (note, 128)) continue;
        if (std::exchange (skip[(size_t) note], (juce::int64) -1) == k || takes[(size_t) note].step >= 0) continue; // the player's own finger has it
        const auto slides = (marked & slideFlag) != 0;
        const auto start = stepTime (k), next = stepTime (k + n.length);
        const auto end = slides ? next + 0.15 * len : juce::jmax (start + 0.05 * len, next - (1.0 - juce::jlimit (0.05, 1.0, (double) gate->get())) * len);
        strike (note, (marked & accentFlag) != 0 ? 127 : n.velocity, end, slides, at);
    }
}

void Sequencer::run (juce::MidiBuffer& midi, int n, const VoiceFeed& feed)
{
    listen (feed);
    const auto hasClock = feed.hasBeat(); // a sound that catches up after a sleep has none for a moment
    const auto isOn = hasClock ? feed.runs && feed.isPlayed && enabled.load (std::memory_order_relaxed) : wasPlaying;
    const auto heard = hasClock ? auditioning.exchange (0, std::memory_order_relaxed) : 0;
    if (! isOn && ! wasPlaying && numOn == 0 && heard == 0 && midi.isEmpty()) return;

    out.clear();
    const auto sr = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    beatsPerSample = (feed.tempo > 0.0 ? feed.tempo : 120.0) / 60.0 / sr;
    beatNow = hasClock ? feed.beat : expected;
    barBeats = juce::jmax (1, feed.beatsInBar);
    const auto stepLen = stepBeats (rate->choiceIndex());
    late = swing->get() * 0.5 * stepLen;
    const auto wentBack = beatNow < expected - StepsDue::near, isNewLength = stepLen != len, jumped = wentBack || isNewLength || beatNow > expected + StepsDue::near;
    len = stepLen;
    if (hasClock) expected = beatNow + n * beatsPerSample;

    if (! isOn && wasPlaying)
    {
        endAll (0);
        shownStep.store (-1, std::memory_order_relaxed);
        takes.fill ({});
    }
    else if (jumped) endAll (0);
    if (isOn && (! wasPlaying || jumped))
    {
        // Steps are counted from the song's first beat, so that every sound's sequencer is at the same one
        if (! wasPlaying || wentBack || isNewLength) origin = 0;
        if (! wasPlaying || wentBack) playing = pattern(); // or it slept through a pattern without notes, and the next waits for its bar
        // The first that is due, and none before the song's first beat. From there on they follow one another, so that none
        // is lost between two blocks or to a clock that is a little uneven.
        const auto from = beatNow - beatsPerSample * (1.0 - 1.0e-6);
        auto first = (juce::int64) std::floor (beatNow / len);
        while (stepTime (first) > from) --first;
        while (stepTime (first) <= from) ++first;
        lastStep = juce::jmax ((juce::int64) 0, first) - 1;
        skip.fill (-1); takes.fill ({});
    }
    wasPlaying = isOn;

    if (heard != 0)
        strike (juce::jlimit (0, 127, (heard >> 8 & 0x7f) + transposed()), heard & 0x7f, beatNow + 0.3 * sr * beatsPerSample, false, 0); // for 0.3 s

    const auto sampleOf = [&] (double beat) { return juce::jmax (0, (int) std::ceil (juce::jmin (1.0e9, (beat - beatNow) / beatsPerSample) - 1.0e-6)); };

    constexpr auto never = std::numeric_limits<int>::max();
    auto it = midi.begin();
    for (;;)
    {
        auto atEnd = never, ending = -1;
        for (int i = 0; i < numOn; ++i)
            if (const auto s = sampleOf (on[(size_t) i].end); s < n && s < atEnd) { atEnd = s; ending = i; }
        const auto atKey = it != midi.end() ? (*it).samplePosition : never;
        auto atStep = isOn && hasClock ? sampleOf (stepTime (lastStep + 1)) : never;
        if (atStep >= n) atStep = never;
        const auto t = juce::jmin (atEnd, atKey, atStep);
        if (t == never) break;
        if (atEnd == t)      endAt (ending, t);
        else if (atKey == t) { take ((*it).getMessage(), t); ++it; }
        else                 playStep (++lastStep, t);
    }
    midi.swapWith (out);
}

} // namespace ek
