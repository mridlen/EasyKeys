#include "PluginModule.h"

namespace ek
{

/** One of the plugin's own parameters. The plugin has the last word about its value and its text. */
struct PluginModule::Control final : private juce::AudioProcessorParameter::Listener
{
    Control (PluginModule& m, int i, const PluginLink::Control& c) : owner (m), index (i), sent (c.value), textFor (c.value), text (c.text), param (spec (c)), isShown (c.steps >= 0)
    {
        param.set (c.value);
        param.addListener (this);
    }
    ~Control() override { param.removeListener (this); }

    void told (float value, const juce::String& t)
    {
        sent = textFor = value; // so that it isn't sent back
        text = t;
        param.set (value);
    }

    PluginModule& owner;
    const int index;
    float sent, textFor;
    juce::String text;
    Param param;
    const bool isShown;

private:
    Param::Spec spec (const PluginLink::Control& c)
    {
        Param::Spec s;
        s.id = c.id;
        s.name = c.name;
        s.defaultValue = juce::jlimit (0.0f, 1.0f, c.defaultValue);
        s.kind = c.steps == 2 ? Param::Kind::toggle : Param::Kind::continuous;
        s.steps = juce::jmax (0, c.steps);
        s.toNatural = [] (float v) { return v; };
        s.toText = [this] (float v) { return std::abs (v - textFor) < 1.0e-4f && text.isNotEmpty() ? text : juce::String (juce::roundToInt (v * 100.0f)) + "%"; };
        return s;
    }

    void parameterValueChanged (int, float v) override
    {
        if (v == sent || owner.link == nullptr) return;
        sent = v;
        owner.link->setControl (index, v);
    }
    void parameterGestureChanged (int, bool) override {}
};

//==============================================================================
static ModuleInfo infoFor (bool isEffect)
{
    if (isEffect) return { "plugin-effect", "Plugin", "An effect from your plugin folders", 0xffc9a0ff, false };
    return { "plugin", "Plugin", "An instrument from your plugin folders", 0xffc9a0ff, true };
}

PluginModule::PluginModule (bool isEffect) : Module (infoFor (isEffect)) {}
PluginModule::~PluginModule() { replaceLink (nullptr); }

void PluginModule::replaceLink (std::unique_ptr<PluginLink> other)
{
    if (link != nullptr) { link->onLoaded = nullptr; link->onControl = nullptr; link->onState = nullptr; link->onEnded = nullptr; }
    {
        const juce::ScopedLock l (using_);
        link.swap (other);
    }
    touched();
    other = nullptr; // takes a moment, so not while the audio thread would have to do without
}

void PluginModule::choose (const juce::PluginDescription& d, const juce::MemoryBlock& s)
{
    const auto isSame = d.name == description.name && d.uniqueId == description.uniqueId && d.pluginFormatName == description.pluginFormatName;
    if (isSame && isRunning() && ! s.isEmpty())
    {
        stopTimer();
        state = s;
        link->setState (s); // much quicker than another start
        return;
    }
    if (! isSame)
    {
        wantsWindow = false;
        recent.clear();
        ++recentMade;
        for (auto& c : controls) { c->param.forget(); former.push_back (std::move (c)); }
        controls.clear();
        learned.clear();
        ++made;
    }
    replaceLink (nullptr);
    description = d;
    state = s;
    if (isWanted) start();
}

void PluginModule::unload()
{
    choose ({});
    isWanted = isMissing = false;
}

void PluginModule::wake()
{
    stopTimer();
    isWanted = true;
    if (link == nullptr) start();
}

void PluginModule::suspend()
{
    isWanted = false;
    wantsWindow = false; // it wouldn't do to have it come up by itself in the middle of a song
    if (link != nullptr && ! isTimerRunning()) startTimer (300); // it is being faded out
}

void PluginModule::restart()
{
    replaceLink (nullptr);
    isWanted = true;
    start();
}

void PluginModule::openWindow()
{
    wantsWindow = true;
    if (isRunning()) link->showWindow();
    else             wake();
}

void PluginModule::start()
{
    if (description.name.isEmpty()) return;
    const auto* here = plugins->find (description);
    isMissing = here == nullptr;
    if (isMissing) return;
    auto made_ = std::make_unique<PluginLink> (*here, rate > 0.0 ? rate : 48000.0, block > 0 ? block : 512, state);
    made_->onLoaded = [this] (const std::vector<PluginLink::Control>& all) { loaded (all); };
    made_->onControl = [this] (int i, float v, const juce::String& t, bool inWindow)
    {
        if (! juce::isPositiveAndBelow (i, (int) controls.size())) return;
        auto& c = *controls[(size_t) i];
        const auto isMove = inWindow && c.isShown && std::abs (v - c.sent) > 1.0e-4f;
        c.told (v, t);
        if (! isMove || std::find (recent.begin(), recent.end(), &c.param) != recent.end()) return; // keeps its place, so that nothing shifts under a finger
        recent.insert (recent.begin(), &c.param);
        if (recent.size() > 12) recent.pop_back();
        ++recentMade;
    };
    made_->onWindowClosed = [this] { wantsWindow = false; touched(); };
    made_->onState = [this] (const juce::MemoryBlock& s) { state = s; touched(); };
    made_->onEnded = [this] { touched(); };
    replaceLink (std::move (made_));
}

void PluginModule::loaded (const std::vector<PluginLink::Control>& all)
{
    const auto isSame = controls.size() == all.size() && std::equal (all.begin(), all.end(), controls.begin(), [] (auto& a, auto& b) { return a.id == b->param.spec.id; });
    if (isSame)
    {
        for (size_t i = 0; i < all.size(); ++i) controls[i]->told (all[i].value, all[i].text);
    }
    else
    {
        for (auto& c : controls) former.push_back (std::move (c));
        controls.clear();
        for (size_t i = 0; i < all.size(); ++i)
        {
            controls.push_back (std::make_unique<Control> (*this, (int) i, all[i]));
            follow (controls.back()->param);
        }
        ++made;
    }
    for (auto& c : controls)
        if (const auto it = learned.find (c->param.spec.id); it != learned.end()) c->param.loadLearned (*it->second, "cc");
    learned.clear();
    if (! isSame) { recent.clear(); ++recentMade; }
    if (wantsWindow) link->showWindow();
    touched();
}

std::vector<Param*> PluginModule::extraParams() const
{
    std::vector<Param*> v;
    for (auto& c : controls) if (c->isShown) v.push_back (&c->param);
    return v;
}

juce::String PluginModule::status() const
{
    if (description.name.isEmpty()) return {};
    if (isMissing) return description.name + " isn't in any of your plugin folders";
    if (link == nullptr) return {};
    switch (link->state())
    {
        case PluginLink::State::starting: return link->isSlowToStart() ? description.name + " takes very long to start" : "Starting " + description.name + "...";
        case PluginLink::State::failed:   return description.name + " couldn't be started" + (link->problem.isNotEmpty() ? ": " + link->problem : juce::String());
        case PluginLink::State::stopped:  return description.name + " has stopped working";
        case PluginLink::State::running:  break;
    }
    return {};
}

Module::Remedy PluginModule::remedy() const
{
    if (isMissing) return Remedy::findPlugin;
    const auto hasEnded = link != nullptr && (link->state() == PluginLink::State::failed || link->state() == PluginLink::State::stopped || link->isSlowToStart());
    return hasEnded ? Remedy::restartPlugin : Remedy::none;
}

void PluginModule::saveExtra (juce::XmlElement& xml) const
{
    if (description.name.isEmpty()) return;
    xml.setAttribute ("plugin", description.name);
    xml.addChildElement (description.createXml().release());
    if (! state.isEmpty()) xml.createNewChildElement ("State")->addTextElement (state.toBase64Encoding());
    for (auto& c : controls)
        if (c->param.learned.code >= 0)
        {
            auto* e = xml.createNewChildElement ("Learned");
            e->setAttribute ("id", c->param.spec.id);
            c->param.saveLearned (*e, "cc");
        }
    for (auto& [id, e] : learned) xml.addChildElement (new juce::XmlElement (*e)); // it hasn't loaded yet
}

void PluginModule::loadExtra (const juce::XmlElement& xml)
{
    juce::PluginDescription d;
    for (auto* e : xml.getChildIterator()) if (d.loadFromXml (*e)) break;
    juce::MemoryBlock s;
    if (auto* e = xml.getChildByName ("State")) s.fromBase64Encoding (e->getAllSubText());
    choose (d, s);

    if (xml.getChildByName ("Learned") == nullptr) return;
    for (auto* p : extraParams()) p->forget();
    learned.clear();
    for (auto* e : xml.getChildWithTagNameIterator ("Learned")) learned[e->getStringAttribute ("id")] = std::make_unique<juce::XmlElement> (*e);
    if (! isRunning()) return;
    for (auto* p : extraParams())
        if (const auto it = learned.find (p->spec.id); it != learned.end()) p->loadLearned (*it->second, "cc");
    learned.clear();
}

//==============================================================================
void PluginModule::prepareToPlay (double sampleRate, int maxBlock)
{
    if (sampleRate == rate && maxBlock == block) return;
    rate = sampleRate;
    block = maxBlock;
    if (link != nullptr) link->prepare (rate, block);
}

void PluginModule::reset()
{
    const juce::ScopedTryLock l (using_);
    if (l.isLocked() && link != nullptr) link->reset();
}

void PluginModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedTryLock l (using_);
    const auto isEffect = ! info.isInstrument; // which lets the sound through while the plugin can't have it
    if (l.isLocked() && link != nullptr) link->render (buffer, midi, isEffect, { clock.tempo.load (std::memory_order_relaxed), clock.beat.load (std::memory_order_relaxed), clock.beatsInBar.load (std::memory_order_relaxed) });
    else if (! isEffect) buffer.clear();
}

} // namespace ek
