#include "Keysplit.h"
#include "SavedFormat.h"
#include "Keyboards.h"
#include "../instruments/PlayerModule.h"
#include "../instruments/PluginModule.h"
#include "../effects/Arpeggiator.h"
#include "../effects/Sequencer.h"

namespace ek
{

static Param::Spec keySpec (juce::String id, juce::String name, int def)
{
    auto toNatural = [] (float n) { return std::round (juce::jlimit (0.0f, 1.0f, n) * 127.0f); };
    return { id, name, (float) def / 127.0f, Param::Kind::continuous, 128, false, toNatural,
             [toNatural] (float n) -> juce::String
             {
                 const auto key = (int) toNatural (n);
                 if (key == 0)   return "Lowest";
                 if (key == 127) return "Highest";
                 return juce::MidiMessage::getMidiNoteName (key, true, true, 4);
             } };
}

static Param::Spec stepSpec (juce::String id, juce::String name, int range)
{
    auto toNatural = [range] (float n) { return std::round ((n * 2.0f - 1.0f) * (float) range); };
    return { id, name, 0.5f, Param::Kind::continuous, range * 2 + 1, true, toNatural,
             [toNatural] (float n) { const auto v = (int) toNatural (n); return (v > 0 ? "+" : "") + juce::String (v); } };
}

Part::Part() : Module ({ "part", "Part", {}, 0xffffffff, true })
{
    low = &add (keySpec ("low", "Lowest key", 0));
    high = &add (keySpec ("high", "Highest key", 127));
    octave = &add (stepSpec ("octave", "Octave", 4));
    semitones = &add (stepSpec ("semitones", "Semitones", 12));

    level = &add (Param::fader ("level", "Level"));
    pan = &add (Param::balance ("pan", "Pan"));
    mute = &add (Param::toggle ("mute", "Mute", false));
    solo = &add (Param::toggle ("solo", "Solo", false));
    pedal = &add (Param::toggle ("pedal", "Sustain pedal", true));
    {
        juce::StringArray keyboards { "Any keyboard" }, channels { "Any channel" };
        for (int i = 1; i <= keyboards::count; ++i) keyboards.add ("Keyboard " + juce::String (i));
        for (int i = 1; i <= 16; ++i) channels.add ("Channel " + juce::String (i));
        fromKeyboard = &add (Param::choice ("keyboard", "Keyboard", keyboards, 0));
        fromChannel = &add (Param::choice ("channel", "MIDI channel", channels, 0));
        // Not one more choice of "keyboard": those are saved as fractions, which would then name others in older songs
        noKeyboard = &add (Param::toggle ("noKeyboard", "No keyboard", false));
    }

    forgetKeys();
}

bool Part::hears (int from, const juce::MidiMessage& m) const noexcept
{
    if (isDeaf())
    {
        const auto* h = into.load();
        if (! (h != nullptr ? h->chain : chain).sequencer()->recording.load (std::memory_order_relaxed))
            return from == 0 && (m.isAllNotesOff() || m.isAllSoundOff()); // a DAW may still silence it
    }
    const auto k = keyboard(), c = channel();
    return (k == 0 || from == 0 || from == k) && (c == 0 || m.getChannel() == 0 || m.getChannel() == c);
}

void Part::forgetKeys()
{
    for (auto& ch : soundingFrom) ch.fill (0);
    for (auto& ch : sounding) ch.fill (-1);
    numHeld = 0;
}

void Part::setRange (int a, int b)
{
    low->set ((float) juce::jlimit (0, 127, juce::jmin (a, b)) / 127.0f);
    high->set ((float) juce::jlimit (0, 127, juce::jmax (a, b)) / 127.0f);
}

void Part::prepareToPlay (double sampleRate, int maxBlock)
{
    chain.prepare (sampleRate, maxBlock);
    buffer.setSize (2, maxBlock);
    routed.ensureSize (4096);
    fromRanges.ensureSize (4096);
    caughtUp.ensureSize (4096);
    asleep = wasHeard = pedalDown = false;
    quietFor = 0;
    forgetGiven();
    behind = 0;
    for (auto* s : { &left, &right })
    {
        s->reset (sampleRate, 0.02);
        s->setCurrentAndTargetValue (0.0f);
    }
}

void Part::route (const juce::MidiBuffer& in)
{
    routed.clear();

    if (silenceFirst.exchange (false))
    {
        forgetKeys();
        asleep = pedalDown = false;
        forgetGiven();
        behind = 0;
        routed.addEvent (juce::MidiMessage::allSoundOff (1), 0);
        routed.addEvent (juce::MidiMessage::pitchWheel (1, 8192), 0);
        routed.addEvent (juce::MidiMessage::controllerEvent (1, 1, 0), 0);
    }

    const auto usesPedal = pedal->isOn();
    if (pedalWasOn && ! usesPedal)
    {
        routed.addEvent (juce::MidiMessage::controllerEvent (1, 64, 0), 0);
        pedalDown = false;
    }
    pedalWasOn = usesPedal;

    // Once it hears no keyboard, it won't hear the pedal or the wheel let go either
    if (const auto deaf = isDeaf() && ! hears (1, juce::MidiMessage::noteOn (1, 60, 1.0f)); deaf != wasDeaf)
    {
        wasDeaf = deaf;
        if (deaf)
        {
            routed.addEvent (juce::MidiMessage::controllerEvent (1, 64, 0), 0);
            routed.addEvent (juce::MidiMessage::pitchWheel (1, 8192), 0);
            pedalDown = false;
        }
    }

    const auto shift = (int) octave->natural() * 12 + (int) semitones->natural();

    int from = 0; // the keyboard of the next message, as its marker says
    for (const auto e : in)
    {
        auto m = e.getMessage();
        if (const auto k = keyboards::markerOf (m); k > 0) { from = k; continue; } // for this part alone
        const auto source = std::exchange (from, 0);
        const auto heard = hears (source, m);

        if (m.isNoteOnOrOff())
        {
            const auto ch = (size_t) (m.getChannel() - 1), key = (size_t) m.getNoteNumber();
            auto& note = sounding[ch][key];
            // A key comes up on the keyboard it went down on; one struck here ends what it played before
            if (note >= 0 && (m.isNoteOn() ? heard : soundingFrom[ch][key] == source))
            {
                routed.addEvent (juce::MidiMessage::noteOff (m.getChannel(), note, m.isNoteOff() ? m.getVelocity() : (juce::uint8) 0),
                                 e.samplePosition);
                note = -1;
                --numHeld;
            }
            if (m.isNoteOn() && heard && covers (m.getNoteNumber()))
            {
                const auto target = m.getNoteNumber() + shift;
                if (juce::isPositiveAndBelow (target, 128))
                {
                    note = (juce::int8) target;
                    soundingFrom[ch][key] = (juce::int8) source;
                    ++numHeld;
                    m.setNoteNumber (target);
                    routed.addEvent (m, e.samplePosition);
                }
            }
            continue;
        }
        if (! heard) continue; // another keyboard's wheels and pedals are its own

        if (m.isControllerOfType (64) && ! usesPedal)
            continue;
        if (m.isControllerOfType (64)) pedalDown = m.getControllerValue() >= 64;
        if (m.isAllNotesOff() || m.isAllSoundOff())
            for (auto& note : sounding[(size_t) (m.getChannel() - 1)]) if (note >= 0) { note = -1; --numHeld; }
        routed.addEvent (m, e.samplePosition);
    }
}

void Part::forgetGiven() noexcept
{
    given.fill ({});
    givenBend = {};
}

bool Part::isNews (const juce::MidiMessage& m) noexcept
{
    const auto isIt = [&m] (Moved& last, int value)
    {
        const auto channel = (juce::int8) m.getChannel();
        if (last.channel == channel && last.value == value) return false;
        last = { channel, value };
        return true;
    };
    if (m.isPitchWheel()) return isIt (givenBend, m.getPitchWheelValue());
    if (! m.isController()) return false;
    const auto c = m.getControllerNumber();
    if (c >= 120) forgetGiven(); // it may put everything back
    return isPosition (c) && isIt (given[(size_t) c], m.getControllerValue());
}

/** Looks for a reason to wake up among what has been routed here. If there is none, the sound is told where the wheels and
    pedals are, and plays on unheard until it has glided there: a little in each block, so that there is nothing left to do
    in the one with the first note. */
bool Part::staysAsleep (juce::uint64 stamp, const VoiceFeed& voices, int n)
{
    auto wakes = chain.wantsToPlay (voices) || stamp != seen || ! chain.isSettled();
    for (const auto e : routed)
    {
        const auto m = e.getMessage();
        wakes = wakes || m.isNoteOn() || (m.isController() && m.getControllerNumber() < 120 && ! isPosition (m.getControllerNumber()));
    }
    caughtUp.clear();
    if (! wakes)
    {
        for (const auto e : routed)
            if (const auto m = e.getMessage(); isNews (m)) caughtUp.addEvent (m, 0);
        if (! caughtUp.isEmpty()) behind = (int) (getSampleRate() * 0.05); // longer than any of them glides
        catchUp (juce::jmin (n, behind));
        return true;
    }
    catchUp (behind); // only if the wheels have moved in the last moment
    asleep = false;
    quietFor = 0;
    return false;
}

void Part::catchUp (int samples)
{
    chain.isUnheard = true;
    while (samples > 0)
    {
        const auto n = juce::jmin (samples, buffer.getNumSamples());
        juce::AudioBuffer<float> unheard (buffer.getArrayOfWritePointers(), 2, n);
        chain.render (unheard, caughtUp);
        caughtUp.clear();
        samples -= n;
        behind -= n;
    }
    chain.isUnheard = false;
}

void Part::rest()
{
    if (! chain.isSettled()) return;
    asleep = true;
    wasHeard = false;
    seen = chain.stamp();
}

bool Part::make (int n, const juce::MidiBuffer& midi, const VoiceFeed& voices, bool soloElsewhere)
{
    const auto now = state.load();
    if (now == State::free) return false;
    if (into.load() != nullptr) // another range of a linked sound: gather() has sent its notes to the part that plays it
    {
        if (now == State::retiring) { state = State::free; return false; }
        made = 0.0f;
        return true;
    }

    const auto audible = now == State::live && ! mute->isOn() && ! soloElsewhere;
    const auto gain = audible ? level->natural() : 0.0f;
    const auto p = pan->natural();
    left.setTargetValue (gain * juce::jmin (1.0f, 1.0f - p));
    right.setTargetValue (gain * juce::jmin (1.0f, 1.0f + p));

    if (now == State::retiring && ! left.isSmoothing() && ! right.isSmoothing())
    {
        state = State::free; // nothing may touch this part after here
        return false;
    }

    route (midi);
    if (! fromRanges.isEmpty()) // its other ranges' notes, after this range's own, into the one instrument
    {
        routed.addEvents (fromRanges, 0, -1, 0);
        fromRanges.clear();
    }
    const auto stamp = chain.stamp(); // before making any sound, so that a change during that isn't missed
    if (std::exchange (givenStamp, stamp) != stamp) forgetGiven(); // there may be another instrument, which was told nothing
    if (asleep && staysAsleep (stamp, voices, n))
    {
        for (auto* s : { &left, &right }) s->setCurrentAndTargetValue (s->getTargetValue());
        made = 0.0f;
        return true;
    }

    for (const auto e : routed) isNews (e.getMessage()); // told now, as it is awake

    juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), 2, n);
    chain.render (view, routed, voices); // a muted part keeps playing, so unmuting joins in mid-note

    const auto isHeard = isKeyHeld() || pedalDown || view.getMagnitude (0, n) > 1.0e-5f;
    wasHeard = wasHeard || isHeard;
    for (const auto e : routed) wasHeard = wasHeard || e.getMessage().isNoteOn(); // it may be let go again before it can be heard
    if (isHeard || stamp != seen) quietFor = 0;
    else if ((quietFor += n) > (int) (getSampleRate() * (wasHeard ? 3.5 : 0.5))) rest(); // longer than any gap between echoes, or than any glide
    if (! asleep) seen = stamp;

    left.applyGain (view.getWritePointer (0), n);
    right.applyGain (view.getWritePointer (1), n);

    made = view.getMagnitude (0, n);
    if (made > peak.load (std::memory_order_relaxed)) peak = made;
    return true;
}

float Part::mixInto (juce::AudioBuffer<float>& out) const
{
    if (made > 0.0f) for (int ch = 0; ch < 2; ++ch) out.addFrom (ch, 0, buffer, ch, 0, out.getNumSamples());
    return made;
}

void PartJob::run()
{
    if (! part->make (samples, *midi, *voices, soloElsewhere)) part = nullptr;
}

void Part::saveExtra (juce::XmlElement& xml) const
{
    xml.setAttribute ("soundName", soundName);
    xml.setAttribute ("soundCategory", soundCategory);
    if (isLinked()) xml.setAttribute ("link", link); // only then, so that files from before compare the same
    if (colour >= 0) xml.setAttribute ("colour", colour); // the same
    if (! isRange()) xml.addChildElement (chain.saveState().release()); // its host's is the sound
}

void Part::loadExtra (const juce::XmlElement& xml)
{
    soundName = xml.getStringAttribute ("soundName");
    soundCategory = xml.getStringAttribute ("soundCategory");
    if (auto* c = xml.getChildByName ("Chain"))
    {
        chain.forgetLearned(); // also by instruments that aren't in use
        if (c->getChildByAttribute ("id", "plugin") == nullptr)
            if (auto* p = chain.pluginIfMade()) p->unload();
        if (auto* p = chain.playerIfMade()) p->clear(); // or a kit from before would still be there when the sample player is chosen
        chain.loadState (*c);
    }
    link = xml.getStringAttribute ("link");
    colour = xml.getIntAttribute ("colour", -1);
    if (lowKey() > highKey())
        setRange (lowKey(), highKey());
    markClean();
}

//==============================================================================
Keysplit::Keysplit() { addPart(); }

Part* Keysplit::addPart()
{
    if ((int) playing.size() >= maxParts) return nullptr;

    for (size_t i = 0; i < pool.size(); ++i)
    {
        if (pool[i] != nullptr && pool[i]->state != Part::State::free) continue;

        if (pool[i] == nullptr)
        {
            pool[i] = std::make_unique<Part>();
        }
        else
        {
            const Part fresh; // back to factory settings
            pool[i]->loadState (*fresh.saveState());
        }

        auto& p = *pool[i];
        p.into = nullptr;
        p.silenceFirst = true;
        if (rate > 0.0) p.prepare (rate, block);
        p.markClean();
        // Once colours are kept, a new part takes one that no other has, if there is one
        if (std::any_of (playing.begin(), playing.end(), [] (const Part* q) { return q->colour >= 0; }))
            for (p.colour = 0; std::any_of (playing.begin(), playing.end(), [&p] (const Part* q) { return q->colour == p.colour; }); ++p.colour) {}
        visible[i] = &p;
        p.state = Part::State::live;
        playing.push_back (&p);
        return &p;
    }
    return nullptr; // only if many parts were removed within the last few milliseconds
}

void Keysplit::removePart (Part& p)
{
    const auto it = std::find (playing.begin(), playing.end(), &p);
    if (it == playing.end() || playing.size() == 1) return;
    detach (p, false); // a sound it played for others goes on in the next of them
    playing.erase (it);
    p.into = nullptr;
    relink();
    p.chain.suspendPlugins(); // their memory is wanted for others
    p.state = Part::State::retiring;
    if (! running) p.state = Part::State::free;
}

Part* Keysplit::split (Part& old, bool newPartOnLeft)
{
    const auto lo = old.lowKey(), hi = old.highKey();
    if (lo == hi) return nullptr;
    auto* p = addPart();
    if (p == nullptr) return nullptr;

    // Middle C if possible. Otherwise halfway, counting only the keys of a 61-key controller
    // where the range has any, as a split out beyond them could not be reached.
    auto at = 60; // first key of the right side
    if (lo >= 60 || hi < 60)
    {
        const auto from = juce::jmax (lo, 36), to = juce::jmin (hi, 96);
        at = from < to ? (from + to + 1) / 2 : (lo + hi + 1) / 2;
    }
    (newPartOnLeft ? p : &old)->setRange (lo, at - 1);
    (newPartOnLeft ? &old : p)->setRange (at, hi);
    return p;
}

Part* Keysplit::addLinked (Part& old)
{
    if (old.lowKey() == old.highKey()) return nullptr;
    // Its keys, octave and keyboard to start from, but not a sound: the host's is the one heard
    const auto state = old.saveState();
    if (auto* c = state->getChildByName ("Chain")) state->removeChildElement (c, true);
    auto* p = split (old, false);
    if (p == nullptr) return nullptr;
    const auto lo = p->lowKey(), hi = p->highKey(), colour = p->colour;
    p->loadState (*state);
    p->setRange (lo, hi);
    p->colour = colour; // its own, not a copy of the other's
    if (! old.isLinked()) old.link = juce::Uuid().toString();
    p->link = old.link;
    // Next to the one it came from, which keeps the host first
    const auto from = std::find (playing.begin(), playing.end(), &old);
    std::rotate (from + 1, playing.end() - 1, playing.end());
    relink();
    return p;
}

std::vector<Part*> Keysplit::linkedTo (const Part& part) const
{
    std::vector<Part*> others;
    if (part.isLinked())
        for (auto* p : playing)
            if (p != &part && p->link == part.link) others.push_back (p);
    return others;
}

void Keysplit::unlink (Part& part)
{
    detach (part, true);
    relink();
}

bool Keysplit::playsFromKeyboard (const Part& part) const
{
    return std::any_of (parts().begin(), parts().end(), [&] (const Part* p) { return &p->soundPart() == &part.soundPart() && ! p->isDeaf(); });
}

void Keysplit::playFromKeyboard (const Part& part, bool on)
{
    for (auto* p : parts()) if (&p->soundPart() == &part.soundPart()) p->noKeyboard->set (on ? 0.0f : 1.0f);
}

/** Makes `to` play what `from` plays, with the settings that the parts of a linked sound share. */
static void takeSound (Part& to, const Part& from)
{
    to.chain.loadState (*from.chain.saveState());
    to.soundName = from.soundName;
    to.soundCategory = from.soundCategory;
    to.cleanState = from.cleanState;
    for (auto* id : { "level", "pan", "mute", "solo" }) to.param (id).set (from.param (id).get());
}

void Keysplit::detach (Part& part, bool keepsSound)
{
    if (! part.isLinked()) return;
    const auto others = linkedTo (part);
    if (part.isRange())
    {
        if (keepsSound) takeSound (part, *part.host());
        part.host()->silenceFirst = true; // or a key held in this range would never be let go there
    }
    else if (! others.empty())
    {
        takeSound (*others.front(), part); // the next of them plays it now
    }
    part.link = {};
    if (others.size() == 1) others.front()->link = {}; // a link of one is none
}

void Keysplit::relink()
{
    for (auto* p : playing)
    {
        Part* first = nullptr;
        if (p->isLinked())
            for (auto* q : playing)
                if (q->link == p->link) { first = q; break; }
        auto* const host = first == p ? nullptr : first;
        if (host == p->into.load()) continue;
        if (host != nullptr) p->chain.suspendPlugins(); // its own chain isn't heard while it is a range
        p->silenceFirst = true;                       // with nothing left from before
        p->into = host;
    }
    syncLinks();
}

bool Keysplit::syncLinks()
{
    auto changed = false;
    for (auto* p : playing)
        if (auto* h = p->host(); h != nullptr && (p->soundName != h->soundName || p->soundCategory != h->soundCategory))
        {
            p->soundName = h->soundName;
            p->soundCategory = h->soundCategory;
            changed = true;
        }
    return changed;
}

int Keysplit::colourOf (const std::vector<Part*>& parts, const Part& part)
{
    if (part.soundPart().colour >= 0) return part.soundPart().colour;
    for (const auto* p : { &part.soundPart(), &part })
        if (const auto it = std::find (parts.begin(), parts.end(), p); it != parts.end()) return (int) (it - parts.begin());
    return 0;
}

void Keysplit::pinColours()
{
    std::vector<int> now;
    for (auto* p : playing) now.push_back (colourOf (playing, *p));
    for (size_t i = 0; i < playing.size(); ++i) playing[i]->colour = now[i];
}

std::vector<Part*> Keysplit::movesWith (const Part& part) const
{
    std::vector<Part*> group;
    for (auto* p : playing)
        if (p == &part || (part.isLinked() && p->link == part.link)) group.push_back (p);
    return group;
}

bool Keysplit::movePart (Part& part, int place)
{
    if (std::find (playing.begin(), playing.end(), &part) == playing.end()) return false;
    const auto group = movesWith (part);
    std::vector<Part*> others;
    for (auto* p : playing) if (std::find (group.begin(), group.end(), p) == group.end()) others.push_back (p);
    place = juce::jlimit (0, (int) others.size(), place);
    auto order = others;
    order.insert (order.begin() + place, group.begin(), group.end());
    if (order == playing) return false;
    pinColours();
    playing = std::move (order); // the audio thread goes by `visible`, which this leaves alone
    relink(); // the first of a linked sound is still the first, so nothing changes there
    return true;
}

std::vector<int> Keysplit::rowsFor (const std::vector<juce::Range<int>>& keys)
{
    std::vector<int> rows;
    for (size_t i = 0; i < keys.size(); ++i)
    {
        int row = 0;
        for (bool isFree = false; ! isFree; row += isFree ? 0 : 1)
        {
            isFree = true;
            for (size_t k = 0; k < i; ++k) isFree = isFree && ! (rows[k] == row && keys[k].intersects (keys[i]));
        }
        rows.push_back (row);
    }
    return rows;
}

std::vector<int> Keysplit::rows() const
{
    std::vector<juce::Range<int>> keys;
    for (auto* p : playing) keys.push_back (p->isDeaf() ? juce::Range<int>() : juce::Range<int> (p->lowKey(), p->highKey() + 1));
    return rowsFor (keys);
}

bool Keysplit::divide (Part& old, int pieces)
{
    const auto lo = old.lowKey(), hi = old.highKey();
    if (pieces < 2 || pieces > hi - lo + 1 || (int) playing.size() + pieces - 1 > maxParts) return false;

    // As for a split: the keys that a 61-key controller has, where the range has enough of them
    auto from = juce::jmax (lo, 36), to = juce::jmin (hi, 96);
    if (to - from + 1 < pieces) { from = lo; to = hi; }
    const auto firstOf = [&] (int i) { return i == 0 ? lo : i == pieces ? hi + 1 : from + i * (to - from + 1) / pieces; };

    std::vector<Part*> made; // all of them first, as there may not be room for each
    for (int i = 1; i < pieces; ++i)
    {
        if (auto* p = addPart()) { p->setRange (firstOf (i), firstOf (i + 1) - 1); made.push_back (p); continue; }
        for (auto* p : made) removePart (*p);
        return false;
    }

    const auto state = old.saveState();
    auto place = std::find (playing.begin(), playing.end(), &old) - playing.begin();
    for (int i = 1; i < pieces; ++i)
    {
        auto* p = made[(size_t) i - 1];
        const auto colour = p->colour; // its own, not a copy of the other's
        p->loadState (*state);
        p->chain.sequencer()->empty(); // or each piece would play the pattern
        p->colour = colour;
        p->setRange (firstOf (i), firstOf (i + 1) - 1);
    }
    std::rotate (playing.begin() + place + 1, playing.end() - (pieces - 1), playing.end()); // next to the one it came from, in order
    old.setRange (lo, firstOf (1) - 1);
    relink();
    return true;
}

int Keysplit::deepestLayer() const
{
    std::array<int, 128> count {};
    for (auto* p : playing) for (int k = p->lowKey(); k <= p->highKey() && ! p->isDeaf(); ++k) ++count[(size_t) k];
    return *std::max_element (count.begin(), count.end());
}

void Keysplit::prepare (double sampleRate, int maxBlock)
{
    rate = sampleRate;
    block = maxBlock;
    for (auto& p : pool)
        if (p != nullptr) p->prepare (rate, block);
    running = true;
}

void Keysplit::stopped()
{
    running = false;
    for (auto& p : pool)
        if (p != nullptr && p->state == Part::State::retiring) p->state = Part::State::free;
}

void Keysplit::render (juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi)
{
    out.clear();
    renderAdding (out, midi);
}

float Keysplit::renderAdding (juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi, const VoiceFeed& voices)
{
    std::array<PartJob, maxJobs> jobs;
    const auto count = gather (jobs.data(), out.getNumSamples(), midi, voices);
    for (int i = 0; i < count; ++i) jobs[(size_t) i].run();
    return mix (jobs.data(), count, out);
}

int Keysplit::gather (PartJob* to, int samples, const juce::MidiBuffer& midi, const VoiceFeed& voices)
{
    int count = 0;
    bool anySolo = false;
    for (auto& v : visible)
        if (auto* p = v.load(); p != nullptr)
        {
            p->fromRanges.clear();
            p->heldInRanges = 0;
            if (p->state == Part::State::live && p->into.load() == nullptr) anySolo |= p->solo->isOn();
        }

    // The other ranges of a linked sound send their notes to the part that plays it, before it does
    for (auto& v : visible)
        if (auto* p = v.load(); p != nullptr && p->state == Part::State::live)
            if (auto* h = p->into.load(); h != nullptr && h->state == Part::State::live)
            {
                if (p->silenceFirst.exchange (false)) p->forgetKeys(); // its own sound isn't the one to silence
                p->route (midi);
                h->fromRanges.addEvents (p->routed, 0, -1, 0);
                h->heldInRanges += p->numHeld;
            }

    for (auto& v : visible)
        if (auto* p = v.load(); p != nullptr && p->state != Part::State::free)
            to[count++] = { p, &midi, &voices, samples, anySolo && ! p->solo->isOn() };
    return count;
}

float Keysplit::mix (const PartJob* jobs, int count, juce::AudioBuffer<float>& out)
{
    auto loudest = 0.0f;
    for (int i = 0; i < count; ++i)
        if (jobs[i].part != nullptr) loudest = juce::jmax (loudest, jobs[i].part->mixInto (out));
    return loudest;
}

bool Keysplit::isKeyHeld() const
{
    for (auto& v : visible)
        if (auto* p = v.load(); p != nullptr && p->state != Part::State::free && p->isKeyHeld()) return true;
    return false;
}

void Keysplit::endLoops() { for (auto* p : playing) if (auto* player = p->chain.playerIfMade()) player->endLoops(); }

void Keysplit::settle()
{
    juce::AudioBuffer<float> scratch (2, block);
    const juce::MidiBuffer none;
    for (int done = 0; done < (int) (rate * 0.1); done += block) render (scratch, none);
    for (auto* p : playing) p->rest();
}

std::unique_ptr<juce::XmlElement> Keysplit::saveState() const
{
    auto xml = std::make_unique<juce::XmlElement> ("Keysplit");
    xml->setAttribute ("format", 1);
    xml->setAttribute ("name", name);
    for (auto* p : playing) xml->addChildElement (p->saveState().release());
    return xml;
}

bool Keysplit::loadState (const juce::XmlElement& xml)
{
    if (saved::isNewer (xml)) return false;
    if (xml.hasTagName ("Chain"))
    {
        while (playing.size() > 1) removePart (*playing.back());
        playing.front()->link = {};
        playing.front()->colour = -1;
        relink();
        playing.front()->setRange (0, 127);
        playing.front()->chain.loadState (xml);
        playing.front()->markClean();
        name = {};
        return true;
    }

    std::vector<const juce::XmlElement*> saved;
    for (auto* e : xml.getChildWithTagNameIterator ("Module"))
        if (e->getStringAttribute ("id") == "part" && (int) saved.size() < maxParts) saved.push_back (e);
    if (! xml.hasTagName ("Keysplit") || saved.empty()) return false;

    while (playing.size() > saved.size()) removePart (*playing.back());
    juce::StringArray links;
    for (size_t i = 0; i < saved.size(); ++i)
        if (auto* p = i < playing.size() ? playing[i] : addPart())
        {
            // Only the first of a linked sound plays it. Songs saved with the first linked parts gave
            // each a copy of it, which isn't read, so that it doesn't use memory for nothing.
            const auto link = saved[i]->getStringAttribute ("link");
            if (link.isNotEmpty() && links.contains (link) && saved[i]->getChildByName ("Chain") != nullptr)
            {
                juce::XmlElement withoutSound (*saved[i]);
                withoutSound.removeChildElement (withoutSound.getChildByName ("Chain"), true);
                p->loadState (withoutSound);
            }
            else p->loadState (*saved[i]);
            if (link.isNotEmpty()) links.add (link);
        }
    relink();
    name = xml.getStringAttribute ("name");
    return true;
}

} // namespace ek
