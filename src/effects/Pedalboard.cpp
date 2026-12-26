#include "Pedalboard.h"
#include "Effects.h"
#include "../core/Chain.h"

namespace ek
{

const PedalType* pedalType (const juce::String& id)
{
    for (const auto& t : pedalTypes()) if (t.id == id) return &t;
    return nullptr;
}

std::unique_ptr<Module> createPedalboard() { return std::make_unique<Pedalboard>(); }

Pedalboard::Pedalboard() : Module ({ "pedalboard", "Pedalboard", "A row of guitar and bass pedals, with scenes to switch between", 0xffffb547, false, "Pedals" })
{
    level = &add (Param::linear ("level", "Level", -24.0f, 12.0f, 0.0f, "dB", 1));
    trails = &add (Param::toggle ("trails", "Echoes ring on", true));
    programs = &add (Param::toggle ("programs", "Program changes choose scenes", false));
    const auto press = [this] (const juce::String& id, const juce::String& name)
    {
        auto p = std::make_unique<Param> (Param::toggle (id, name, false));
        follow (*p);
        p->addListener (this);
        return p;
    };
    for (int i = 0; i < numScenes; ++i) sceneSwitches.push_back (press ("scene" + juce::String (i + 1), "Scene " + juce::String (i + 1)));
    sceneBack = press ("sceneBack", "Scene before");
    sceneOn = press ("sceneOn", "Next scene");
    rememberPresses();
    scenes[0].used = true;
    publish();
    rows.take();
}

Pedalboard::~Pedalboard()
{
    for (auto* p : extraParams()) p->removeListener (this);
}

//==============================================================================
int Pedalboard::indexOf (const Module& m) const
{
    for (size_t i = 0; i < row.size(); ++i) if (row[i]->module.get() == &m) return (int) i;
    return -1;
}

Pedalboard::PedalPtr Pedalboard::make (const PedalType& type)
{
    PedalPtr p (new Pedal (type));
    for (auto* x : p->module->params()) follow (*x); // a change to one is a change to the board
    follow (p->module->onOff);
    p->module->apply (type.settings);
    return p;
}

/** Shows the audio thread the row as it is now. */
void Pedalboard::publish()
{
    auto next = std::make_shared<Row>();
    next->pedals = row;
    rows.give (std::move (next));
}

void Pedalboard::changed()
{
    ++versionNow;
    touched();
}

Pedalboard::PedalPtr Pedalboard::addPedal (const juce::String& id, int position)
{
    const auto* type = pedalType (id);
    if (type == nullptr || (int) row.size() >= maxPedals) return {};
    auto p = make (*type);
    {
        const std::scoped_lock l (making);
        if (rate > 0.0) p->module->prepare (rate, block);
        p->feed.reset (juce::jmax (1.0, rate), 0.02);
        row.insert (row.begin() + juce::jlimit (0, (int) row.size(), position), p);
        publish();
    }
    changed();
    return p;
}

Pedalboard::PedalPtr Pedalboard::swapPedal (int position, const juce::String& id)
{
    if (! juce::isPositiveAndBelow (position, (int) row.size()) || pedalType (id) == nullptr) return {};
    const auto learned = row[(size_t) position]->module->onOff.learned;
    removePedal (position);
    auto p = addPedal (id, position);
    p->module->onOff.learned = learned; // the same switch under the foot
    return p;
}

Pedalboard::PedalPtr Pedalboard::copyPedal (int position)
{
    if (! juce::isPositiveAndBelow (position, (int) row.size())) return {};
    const auto from = row[(size_t) position];
    auto p = addPedal (from->type.id, position + 1);
    if (p == nullptr) return {};
    const std::scoped_lock l (making);
    p->module->loadState (*from->module->saveState());
    p->module->forgetLearned(); // or one press would switch both
    return p;
}

void Pedalboard::removePedal (int position)
{
    if (! juce::isPositiveAndBelow (position, (int) row.size())) return;
    for (auto& s : scenes) s.settings.erase (row[(size_t) position].get());
    {
        const std::scoped_lock l (making);
        row.erase (row.begin() + position);
        publish();
    }
    changed();
}

void Pedalboard::movePedal (int from, int to)
{
    if (from == to || ! juce::isPositiveAndBelow (from, (int) row.size()) || ! juce::isPositiveAndBelow (to, (int) row.size())) return;
    {
        const std::scoped_lock l (making);
        auto moved = row[(size_t) from];
        row.erase (row.begin() + from);
        row.insert (row.begin() + to, std::move (moved));
        publish();
    }
    changed();
}

void Pedalboard::switchPedal (int position, bool on)
{
    if (! juce::isPositiveAndBelow (position, (int) row.size())) return;
    row[(size_t) position]->module->enabled = on;
    touched();
}

void Pedalboard::clear()
{
    {
        const std::scoped_lock l (making);
        row.clear();
        publish();
    }
    for (auto& s : scenes) s = {};
    scenes[0].used = true;
    sceneNow = 0;
    changed();
}

//==============================================================================
/** Not what the player's foot is on, which stays where the foot is, and not a looper's switches, which are presses. */
bool Pedalboard::belongsToScenes (const Pedal& p, const Param& x)
{
    if (x.learned.code >= 0 && x.spec.kind == Param::Kind::continuous) return false;
    return ! (p.module->info.id == "looper" && (x.spec.id == "press" || x.spec.id == "stop"));
}

Pedalboard::Setting Pedalboard::settingOf (const Pedal& p)
{
    Setting s;
    s.on = p.module->enabled.load();
    for (auto* x : p.module->params()) if (belongsToScenes (p, *x)) s.values.emplace_back (x, x->get());
    return s;
}

void Pedalboard::keepScene()
{
    auto& s = scenes[(size_t) sceneNow];
    s.used = true;
    s.settings.clear();
    for (const auto& p : row) s.settings[p.get()] = settingOf (*p);
}

void Pedalboard::chooseScene (int i)
{
    if (! juce::isPositiveAndBelow (i, numScenes) || i == sceneNow) return;
    keepScene();
    sceneNow = i;
    if (! scenes[(size_t) i].used) keepScene();
    for (const auto& p : row)
    {
        // A pedal that came after the scene was made is off in it
        const auto it = scenes[(size_t) i].settings.find (p.get());
        if (it == scenes[(size_t) i].settings.end()) { p->module->enabled = false; continue; }
        for (const auto& [x, v] : it->second.values) if (belongsToScenes (*p, *x) && x->get() != v) x->set (v);
        p->module->enabled = it->second.on;
    }
    changed();
}

void Pedalboard::stepScene (int by)
{
    for (int i = 1; i < numScenes; ++i)
        if (const auto s = (sceneNow + (by < 0 ? numScenes - i : i)) % numScenes; scenes[(size_t) s].used) return chooseScene (s);
}

bool Pedalboard::isSceneUsed (int i) const { return i == sceneNow || scenes[(size_t) i].used; }
juce::String Pedalboard::sceneName (int i) const { const auto& n = scenes[(size_t) i].name; return n.isNotEmpty() ? n : "Scene " + juce::String (i + 1); }
void Pedalboard::nameScene (int i, const juce::String& n) { scenes[(size_t) i].name = n.trim().substring (0, 24); changed(); }

void Pedalboard::clearScene (int i)
{
    if (i == sceneNow) return;
    scenes[(size_t) i] = {};
    changed();
}

void Pedalboard::rememberPresses()
{
    size_t i = 0;
    for (auto* p : extraParams()) pressedAt[i++] = p->get();
}

void Pedalboard::parameterValueChanged (int, float)
{
    // One of the switches, and any change is a press
    size_t i = 0;
    auto pressed = -1;
    for (auto* p : extraParams()) { if (p->get() != pressedAt[i]) { pressedAt[i] = p->get(); pressed = (int) i; } ++i; }
    if (pressed < 0) return;
    if (pressed < numScenes) chooseScene (pressed);
    else                     stepScene (pressed == numScenes ? -1 : 1);
}

//==============================================================================
std::vector<Param*> Pedalboard::extraParams() const
{
    std::vector<Param*> v;
    for (const auto& p : sceneSwitches) v.push_back (p.get());
    if (sceneBack != nullptr) v.push_back (sceneBack.get());
    if (sceneOn != nullptr) v.push_back (sceneOn.get());
    return v;
}

std::vector<Module*> Pedalboard::inner() const
{
    rows.tidy(); // asked for all the time, so that what was taken off the board doesn't stay in memory
    std::vector<Module*> v;
    for (const auto& p : row) v.push_back (p->module.get());
    return v;
}

bool Pedalboard::isBusy() const noexcept
{
    if (const auto* r = rows.current())
        for (const auto& p : r->pedals) if (p->module->enabled.load (std::memory_order_relaxed) && p->module->isBusy()) return true;
    return false;
}

std::vector<Page> Pedalboard::panel()
{
    return { { "Pedalboard", { { { "The whole board", 1.0f, { { { "level", "Level" }, { "trails", "Echoes ring on" }, { "programs", "Programs choose scenes" } } } } } } } };
}

void Pedalboard::prepareToPlay (double sr, int maxBlock)
{
    const std::scoped_lock l (making);
    rate = sr;
    block = maxBlock;
    tail.setSize (2, maxBlock);
    rows.take();
    for (const auto& p : row)
    {
        p->module->prepare (sr, maxBlock);
        p->feed.reset (sr, 0.02);
        p->feed.setCurrentAndTargetValue (p->module->enabled ? 1.0f : 0.0f);
        p->wasRinging = p->sleeps = false;
    }
    duck.reset (sr, 0.008);
    duck.setCurrentAndTargetValue (1.0f);
    loud.reset (sr, 0.03);
    loud.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (level->natural()));
}

void Pedalboard::reset()
{
    if (const auto* r = rows.current())
        for (const auto& p : r->pedals) { p->module->reset(); p->wasRinging = false; }
}

/** One that rings on hears nothing when it is switched off, and what it still has to say is added to what passes it by. */
void Pedalboard::run (Pedal& p, juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    auto& m = *p.module;
    const auto on = m.enabled.load (std::memory_order_relaxed);
    const auto n = buffer.getNumSamples();
    if (! p.type.rings || ! trails->isOn() || (! on && m.isBusy())) // what is frozen would never end
    {
        p.wasRinging = false;
        m.process (buffer, midi);
        return;
    }
    if (! p.wasRinging)
    {
        p.wasRinging = true;
        p.sleeps = ! on;
        p.feed.setCurrentAndTargetValue (on ? 1.0f : 0.0f);
    }
    p.feed.setTargetValue (on ? 1.0f : 0.0f);
    if (p.sleeps)
    {
        if (! on) return;
        m.reset();
        p.sleeps = false;
    }
    if (on) p.quietFor = 0;
    if (on && ! p.feed.isSmoothing()) return m.processBlock (buffer, midi);

    juce::AudioBuffer<float> in (tail.getArrayOfWritePointers(), 2, n);
    for (int i = 0; i < n; ++i)
    {
        const auto f = p.feed.getNextValue();
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto x = buffer.getSample (ch, i);
            in.setSample (ch, i, x * f);
            buffer.setSample (ch, i, x * (1.0f - f));
        }
    }
    m.processBlock (in, midi);
    if (! isFinite (in)) { in.clear(); m.reset(); }
    for (int ch = 0; ch < 2; ++ch) buffer.addFrom (ch, 0, in, ch, 0, n);
    if (on) return;
    p.quietFor = in.getMagnitude (0, n) < 1.0e-5f ? p.quietFor + n : 0;
    if (p.quietFor > (int) (2.5 * getSampleRate())) p.sleeps = true; // longer than there is between two echoes
}

void Pedalboard::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const auto n = buffer.getNumSamples();
    // Moving a pedal changes what each hears from one sample to the next, so it is quiet for a moment, as in a chain
    if (rows.hasNew() && duck.getTargetValue() == 1.0f) duck.setTargetValue (0.0f);
    else if (rows.hasNew() && ! duck.isSmoothing())     rows.take();
    if (! rows.hasNew() && duck.getTargetValue() == 0.0f) duck.setTargetValue (1.0f);

    const auto isDucking = duck.isSmoothing() || duck.getCurrentValue() < 1.0f;
    if (const auto* r = rows.current())
        for (const auto& p : r->pedals)
        {
            if (isDucking) { auto ramp = duck; ramp.applyGain (buffer, n); }
            p->module->clock.set (clock);
            run (*p, buffer, midi);
            if (! isFinite (buffer)) { buffer.clear(); p->module->reset(); }
        }
    duck.applyGain (buffer, n);
    loud.setTargetValue (juce::Decibels::decibelsToGain (level->natural()));
    loud.applyGain (buffer, n);
}

//==============================================================================
void Pedalboard::saveExtra (juce::XmlElement& xml) const
{
    for (const auto& p : row)
    {
        auto* e = xml.createNewChildElement ("Pedal");
        e->setAttribute ("type", p->type.id);
        e->addChildElement (p->module->saveState().release());
    }
    for (auto* p : extraParams())
        if (p->learned.code >= 0)
        {
            auto* e = xml.createNewChildElement ("Press");
            e->setAttribute ("id", p->spec.id);
            p->saveLearned (*e, "cc");
        }
    xml.setAttribute ("scene", sceneNow);
    for (int i = 0; i < numScenes; ++i)
    {
        const auto& s = scenes[(size_t) i];
        if (i == sceneNow ? s.name.isEmpty() : ! s.used) continue;
        auto* e = xml.createNewChildElement ("Scene");
        e->setAttribute ("place", i);
        if (s.name.isNotEmpty()) e->setAttribute ("name", s.name);
        if (i == sceneNow) continue; // it is how the pedals themselves are
        for (size_t k = 0; k < row.size(); ++k)
        {
            const auto it = s.settings.find (row[k].get());
            if (it == s.settings.end()) continue;
            auto* in = e->createNewChildElement ("In");
            in->setAttribute ("pedal", (int) k);
            in->setAttribute ("on", it->second.on);
            // Only what is different from how it is now
            for (const auto& [x, v] : it->second.values)
                if (v != x->get() && belongsToScenes (*row[k], *x)) { auto* q = in->createNewChildElement ("Set"); q->setAttribute ("id", x->spec.id); q->setAttribute ("value", v); }
        }
    }
}

void Pedalboard::loadExtra (const juce::XmlElement& xml)
{
    std::map<int, PedalPtr> at; // by its place in the file, where there may be some from a later version
    int place = 0;
    std::vector<PedalPtr> next;
    for (auto* e : xml.getChildWithTagNameIterator ("Pedal"))
    {
        const auto i = place++;
        const auto* type = pedalType (e->getStringAttribute ("type"));
        if (type == nullptr || (int) next.size() >= maxPedals) continue;
        auto p = make (*type);
        if (const auto* m = e->getChildByName ("Module"); m != nullptr && m->getStringAttribute ("id") == p->module->info.id) p->module->loadState (*m);
        at[i] = p;
        next.push_back (std::move (p));
    }
    {
        const std::scoped_lock l (making);
        for (const auto& p : next)
        {
            if (rate > 0.0) p->module->prepare (rate, block);
            p->feed.reset (juce::jmax (1.0, rate), 0.02);
        }
        row = std::move (next);
        publish();
    }
    for (auto* e : xml.getChildWithTagNameIterator ("Press"))
        for (auto* p : extraParams()) if (p->spec.id == e->getStringAttribute ("id")) p->loadLearned (*e, "cc");

    sceneNow = juce::jlimit (0, numScenes - 1, xml.getIntAttribute ("scene", 0));
    for (auto* e : xml.getChildWithTagNameIterator ("Scene"))
    {
        const auto i = e->getIntAttribute ("place", -1);
        if (! juce::isPositiveAndBelow (i, numScenes)) continue;
        auto& s = scenes[(size_t) i];
        s.used = true;
        s.name = e->getStringAttribute ("name").substring (0, 24);
        for (auto* in : e->getChildWithTagNameIterator ("In"))
        {
            const auto it = at.find (in->getIntAttribute ("pedal", -1));
            if (it == at.end()) continue;
            auto setting = settingOf (*it->second);
            setting.on = in->getBoolAttribute ("on", true);
            for (auto* q : in->getChildWithTagNameIterator ("Set"))
                for (auto& [x, v] : setting.values)
                    if (const auto to = q->getDoubleAttribute ("value"); x->spec.id == q->getStringAttribute ("id") && std::isfinite (to)) v = juce::jlimit (0.0f, 1.0f, (float) to);
            s.settings[it->second.get()] = std::move (setting);
        }
    }
    keepScene();
    changed();
}

void Pedalboard::replacing() { clear(); }

//==============================================================================
namespace
{
struct OnBoard { const char* type; bool on; Module::Settings settings {}; };
struct ReadyScene { const char* name; const char* on; }; // which pedals are on, one character for each
struct ReadyBoard { const char* name; std::vector<OnBoard> pedals; std::vector<ReadyScene> scenes; };

const std::vector<ReadyBoard>& readyBoards()
{
    static const std::vector<ReadyBoard> all {
        { "First Board", { { "tuner", false }, { "squeezer", true }, { "green", false }, { "orange", false }, { "bucket-chorus", false }, { "tape-echo", false }, { "spring", true } },
            { { "Clean", "0100001" }, { "Crunch", "0110001" }, { "Lead", "0101011" }, { "Shimmering", "0100111" } } },
        { "Blues", { { "tuner", false }, { "squeezer", false }, { "clear", true, { { "drive", 0.35f } } }, { "green", false, { { "drive", 0.45f }, { "level", 3 } } }, { "opto-tremolo", false }, { "tape-echo", false, { { "mix", 0.18f } } }, { "spring", true } },
            { { "Rhythm", "0010001" }, { "Solo", "0011011" }, { "Slow and Sad", "0100101" } } },
        { "Classic Rock", { { "tuner", false }, { "foot-wah", false }, { "round-fuzz", false }, { "orange", true, { { "drive", 0.45f } } }, { "slow-phaser", false }, { "tape-echo", false }, { "plate", true, { { "mix", 0.14f } } } },
            { { "Rhythm", "0001001" }, { "Solo", "0001011" }, { "Fuzz and Wah", "0110001" }, { "Swirl", "0001101" } } },
        { "Funk", { { "tuner", false }, { "squeezer", true, { { "threshold", -30 } } }, { "touch-wah", false }, { "slow-phaser", false }, { "bucket-chorus", false }, { "spring", true, { { "mix", 0.1f } } } },
            { { "Chops", "010001" }, { "Quack", "011001" }, { "Slinky", "010101" } } },
        { "Metal", { { "tuner", false }, { "gate", true }, { "green", true, { { "drive", 0.1f }, { "level", 6 }, { "tone", 0.6f } } }, { "metal", true, { { "drive", 0.55f } } }, { "seven-bands", true, { { "band3", -3 }, { "band6", 3 } } }, { "tape-echo", false }, { "plate", false, { { "mix", 0.12f } } } },
            { { "Riff", "0111100" }, { "Solo", "0111111" }, { "Clean", "0100001" } } },
        { "Ambient", { { "tuner", false }, { "squeezer", true }, { "swell", false }, { "clear", false }, { "bucket-chorus", true, { { "mix", 0.35f } } }, { "tape-echo", true, { { "time", 480 }, { "feedback", 0.5f }, { "mix", 0.35f } } }, { "climbing-reverb", true } },
            { { "Clouds", "0100111" }, { "Strings", "0110111" }, { "Push", "0101011" } } },
        { "Shoegaze", { { "tuner", false }, { "sustain-fuzz", true, { { "drive", 0.65f } } }, { "vibe", false }, { "bucket-chorus", true }, { "tape-echo", true, { { "time", 330 }, { "feedback", 0.45f }, { "mix", 0.3f } } }, { "hall", true, { { "mix", 0.45f }, { "decay", 5000 } } } },
            { { "Wall", "010111" }, { "Wall That Moves", "011111" }, { "Quiet Part", "000111" } } },
        { "Surf", { { "tuner", false }, { "boost", false, { { "amount", 6 } } }, { "opto-tremolo", false }, { "slapback", true }, { "spring", true, { { "mix", 0.4f }, { "decay", 3200 } } } },
            { { "Drip", "00011" }, { "Pulse", "00111" }, { "Up Front", "01011" } } },
        { "Octaves and Dives", { { "tuner", false }, { "bender", false }, { "octaver", true }, { "octave-fuzz", false }, { "orange", true }, { "tape-echo", false } },
            { { "Fat Riff", "001010" }, { "Dive", "010011" }, { "Octave Up", "000101" } } },
        { "Bass, Everyday", { { "tuner", false }, { "bass-squeezer", true }, { "bass-drive", false }, { "bass-preamp", true }, { "bucket-chorus", false, { { "mix", 0.3f } } } },
            { { "Clean", "01010" }, { "Grit", "01110" }, { "Fretless Mood", "01011" } } },
        { "Bass, Slap", { { "tuner", false }, { "bass-squeezer", true, { { "threshold", -30 }, { "ratio", 6 } } }, { "bass-bands", true, { { "band2", 4 }, { "band4", -5 }, { "band6", 4 }, { "band7", 5 } } }, { "bass-filter", false } },
            { { "Slap", "0110" }, { "Slap and Quack", "0111" } } },
        { "Bass, Synth", { { "tuner", false }, { "octaver", true, { { "one", 0.9f }, { "plain", 0.3f } } }, { "bass-fuzz", true }, { "bass-filter", true }, { "bucket-chorus", false } },
            { { "Growl", "01110" }, { "Deep", "01010" }, { "Wide Growl", "01111" } } } };
    return all;
}
} // namespace

std::vector<Module::FactoryPreset> Pedalboard::factoryPresets() const
{
    std::vector<FactoryPreset> v;
    for (const auto& b : readyBoards()) v.push_back ({ b.name, {} });
    return v;
}

void Pedalboard::applyPreset (const FactoryPreset& preset)
{
    for (const auto& b : readyBoards())
    {
        if (preset.name != b.name) continue;
        // The third switch under the foot goes on working the third pedal
        std::vector<Param::Learned> learned;
        for (const auto& p : row) learned.push_back (p->module->onOff.learned);
        clear();
        level->reset();
        for (const auto& [type, on, settings] : b.pedals)
        {
            const auto p = addPedal (type);
            jassert (p != nullptr);
            for (const auto& [id, value] : settings) { auto& x = p->module->param (id); x.set (positionOf (x, value)); }
            p->module->enabled = on;
            if (const auto i = row.size() - 1; i < learned.size()) p->module->onOff.learned = learned[i];
        }
        for (size_t s = 0; s < b.scenes.size(); ++s)
        {
            chooseScene ((int) s);
            scenes[s].name = b.scenes[s].name;
            for (size_t i = 0; i < row.size(); ++i) row[i]->module->enabled = b.scenes[s].on[i] == '1';
        }
        chooseScene (0);
        changed();
        return;
    }
}

} // namespace ek
