#include "Keysplit.h"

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

    // The fader is linear in decibels near the top and reaches silence at the bottom
    auto gain = [] (float n) { return n <= 0.0f ? 0.0f : 2.0f * n * n * n; };
    level = &add ({ "level", "Level", std::cbrt (0.5f), Param::Kind::continuous, 0, false, gain,
                    [gain] (float n)
                    {
                        const auto db = juce::Decibels::gainToDecibels (gain (n), -80.0f);
                        return db <= -80.0f ? juce::String ("Silent") : (db > 0.05f ? "+" : "") + juce::String (db, 1) + " dB";
                    } });
    pan = &add ({ "pan", "Pan", 0.5f, Param::Kind::continuous, 0, true, [] (float n) { return n * 2.0f - 1.0f; },
                  [] (float n)
                  {
                      const auto v = juce::roundToInt ((n * 2.0f - 1.0f) * 100.0f);
                      return v == 0 ? juce::String ("Centre") : juce::String (std::abs (v)) + (v < 0 ? " L" : " R");
                  } });
    mute = &add (Param::toggle ("mute", "Mute", false));
    solo = &add (Param::toggle ("solo", "Solo", false));
    pedal = &add (Param::toggle ("pedal", "Sustain pedal", true));

    for (auto& ch : sounding) ch.fill (-1);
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
        for (auto& ch : sounding) ch.fill (-1);
        routed.addEvent (juce::MidiMessage::allSoundOff (1), 0);
        routed.addEvent (juce::MidiMessage::pitchWheel (1, 8192), 0);
        routed.addEvent (juce::MidiMessage::controllerEvent (1, 1, 0), 0);
    }

    const auto usesPedal = pedal->isOn();
    if (pedalWasOn && ! usesPedal)
        routed.addEvent (juce::MidiMessage::controllerEvent (1, 64, 0), 0);
    pedalWasOn = usesPedal;

    const auto shift = (int) octave->natural() * 12 + (int) semitones->natural();

    for (const auto e : in)
    {
        auto m = e.getMessage();
        if (m.isNoteOnOrOff())
        {
            auto& note = sounding[(size_t) (m.getChannel() - 1)][(size_t) m.getNoteNumber()];
            if (note >= 0)
            {
                routed.addEvent (juce::MidiMessage::noteOff (m.getChannel(), note, m.isNoteOff() ? m.getVelocity() : (juce::uint8) 0),
                                 e.samplePosition);
                note = -1;
            }
            if (m.isNoteOn() && covers (m.getNoteNumber()))
            {
                const auto target = m.getNoteNumber() + shift;
                if (juce::isPositiveAndBelow (target, 128))
                {
                    note = (juce::int8) target;
                    m.setNoteNumber (target);
                    routed.addEvent (m, e.samplePosition);
                }
            }
            continue;
        }

        if (m.isControllerOfType (64) && ! usesPedal)
            continue;
        if (m.isAllNotesOff() || m.isAllSoundOff())
            sounding[(size_t) (m.getChannel() - 1)].fill (-1);
        routed.addEvent (m, e.samplePosition);
    }
}

float Part::renderAdding (juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi, bool soloElsewhere)
{
    const auto now = state.load();
    if (now == State::free) return 0.0f;

    const auto audible = now == State::live && ! mute->isOn() && ! soloElsewhere;
    const auto gain = audible ? level->natural() : 0.0f;
    const auto p = pan->natural();
    left.setTargetValue (gain * juce::jmin (1.0f, 1.0f - p));
    right.setTargetValue (gain * juce::jmin (1.0f, 1.0f + p));

    if (now == State::retiring && ! left.isSmoothing() && ! right.isSmoothing())
    {
        state = State::free; // nothing may touch this part after here
        return 0.0f;
    }

    const auto n = out.getNumSamples();
    juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), 2, n);
    route (midi);
    chain.render (view, routed); // a muted part keeps playing, so unmuting joins in mid-note
    left.applyGain (view.getWritePointer (0), n);
    right.applyGain (view.getWritePointer (1), n);

    const auto loudest = view.getMagnitude (0, n);
    if (loudest > peak.load (std::memory_order_relaxed)) peak = loudest;
    for (int ch = 0; ch < 2; ++ch) out.addFrom (ch, 0, view, ch, 0, n);
    return loudest;
}

bool Part::isKeyHeld() const
{
    for (auto& ch : sounding)
        for (auto note : ch)
            if (note >= 0) return true;
    return false;
}

void Part::saveExtra (juce::XmlElement& xml) const
{
    xml.setAttribute ("soundName", soundName);
    xml.setAttribute ("soundCategory", soundCategory);
    xml.addChildElement (chain.saveState().release());
}

void Part::loadExtra (const juce::XmlElement& xml)
{
    soundName = xml.getStringAttribute ("soundName");
    soundCategory = xml.getStringAttribute ("soundCategory");
    if (auto* c = xml.getChildByName ("Chain"))
        chain.loadState (*c);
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
        p.silenceFirst = true;
        if (rate > 0.0) p.prepare (rate, block);
        p.markClean();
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
    playing.erase (it);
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

float Keysplit::renderAdding (juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi)
{
    auto loudest = 0.0f;
    bool anySolo = false;
    for (auto& v : visible)
        if (auto* p = v.load(); p != nullptr && p->state == Part::State::live) anySolo |= p->solo->isOn();

    for (auto& v : visible)
        if (auto* p = v.load()) loudest = juce::jmax (loudest, p->renderAdding (out, midi, anySolo && ! p->solo->isOn()));
    return loudest;
}

bool Keysplit::isKeyHeld() const
{
    for (auto& v : visible)
        if (auto* p = v.load(); p != nullptr && p->state != Part::State::free && p->isKeyHeld()) return true;
    return false;
}

void Keysplit::settle()
{
    juce::AudioBuffer<float> scratch (2, block);
    const juce::MidiBuffer none;
    for (int done = 0; done < (int) (rate * 0.1); done += block) render (scratch, none);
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
    if (xml.hasTagName ("Chain"))
    {
        while (playing.size() > 1) removePart (*playing.back());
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
    for (size_t i = 0; i < saved.size(); ++i)
        if (auto* p = i < playing.size() ? playing[i] : addPart())
            p->loadState (*saved[i]);
    name = xml.getStringAttribute ("name");
    return true;
}

} // namespace ek
