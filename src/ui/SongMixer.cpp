#include "SongMixer.h"

namespace ek
{

class SongMixer::InputStrip final : public juce::Component
{
public:
    InputStrip (SongMixer& m, AudioInput& in)
        : input (in), colour (in.info.accent), fader (in.param ("level"), colour), pan (in.param ("pan"), "Pan", colour),
          mute (in.param ("mute"), "Mute", theme::danger), watcher ({ &in.chain.input().param ("source") }, [this] { repaint(); })
    {
        for (auto* c : std::initializer_list<juce::Component*> { &fader, &pan, &mute, &effects, &remove })
        {
            c->setWantsKeyboardFocus (false);
            addAndMakeVisible (c);
        }
        effects.onClick = [&m, &in] { juce::MessageManager::callAsync ([self = juce::Component::SafePointer<SongMixer> (&m), &in] { if (self != nullptr && self->onEdit) self->onEdit (in); }); };
        remove.onClick = [&m, &in] { if (m.onRemove) m.onRemove (in); };
        remove.setTitle ("Remove " + in.name);
    }

    AudioInput& input;
    void showLevel() { fader.showLevel (input.takePeak()); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (theme::panel);
        g.fillRoundedRectangle (r, theme::corner);
        g.setColour (colour);
        g.fillRoundedRectangle (r.withHeight (4.0f), 2.0f);
        g.setColour (theme::text);
        g.setFont (theme::body (15.0f, true));
        g.drawText (input.name, 10, 8, getWidth() - 42, 26, juce::Justification::centredLeft);
        g.setColour (theme::dim);
        g.setFont (theme::label (14.0f));
        g.drawText (input.chain.input().param ("source").text(), 10, 32, getWidth() - 16, 18, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        remove.setBounds (r.removeFromTop (26).removeFromRight (26));
        r.removeFromTop (20);
        effects.setBounds (r.removeFromBottom (30));
        r.removeFromBottom (8);
        fader.setBounds (r.removeFromLeft (r.getWidth() / 2));
        r = r.withSizeKeepingCentre (r.getWidth(), Knob::height + 38);
        pan.setBounds (r.removeFromTop (Knob::height));
        r.removeFromTop (8);
        mute.setBounds (r.removeFromTop (30));
    }

private:
    juce::Colour colour;
    Fader fader;
    Knob pan;
    Switch mute;
    juce::TextButton effects { "Gain & effects" }, remove { "x" };
    ParamWatcher watcher;
};

/** Only a fader. */
class SongMixer::LevelStrip final : public juce::Component
{
public:
    LevelStrip (Param& p, juce::Colour c, std::function<float()> peak) : param (p), colour (c), fader (p, c), takePeak (std::move (peak))
    {
        addAndMakeVisible (fader);
    }

    Param& param;

    void show (juce::String newNumber, juce::String newName, bool isCurrent)
    {
        if (newNumber == number && newName == name && isCurrent == current) return;
        number = std::move (newNumber); name = std::move (newName); current = isCurrent;
        fader.setTitle (name + " level");
        repaint();
    }
    void showLevel() { fader.showLevel (takePeak()); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (current ? theme::raised : theme::panel);
        g.fillRoundedRectangle (r, theme::corner);
        g.setColour (colour.withAlpha (current ? 1.0f : 0.45f));
        g.fillRoundedRectangle (r.withHeight (4.0f), 2.0f);
        g.setColour (current ? theme::text : theme::dim);
        g.setFont (theme::body (15.0f, true));
        auto top = getLocalBounds().reduced (5, 8);
        if (number.isNotEmpty())
        {
            g.drawText (number, top.removeFromTop (26), juce::Justification::centred);
            g.setFont (theme::label (14.0f));
            if (getWidth() >= 44) g.drawText (name, top.removeFromTop (16), juce::Justification::centred);
        }
        else g.drawText (name, top.removeFromTop (26), juce::Justification::centred);
    }

    void resized() override { fader.setBounds (getLocalBounds().withTrimmedTop (54).withTrimmedBottom (hasButton ? 46 : 8)); }
    void leaveRoomForButton() { hasButton = true; }

private:
    juce::Colour colour;
    Fader fader;
    std::function<float()> takePeak;
    juce::String number, name;
    bool current = false, hasButton = false;
};

//==============================================================================
SongMixer::SongMixer (Song& s) : song (s)
{
    keys = std::make_unique<LevelStrip> (s.keysLevel, theme::amber, [&s] { return s.takeKeysPeak(); });
    keys->show ({}, "All layouts", true);
    addAndMakeVisible (*keys);
    track = std::make_unique<LevelStrip> (s.track.level, juce::Colour (0xffb79cff), [&s] { return s.track.takePeak(); });
    track->show ({}, "Level", true);
    addChildComponent (*track);
    whole = std::make_unique<LevelStrip> (s.level, theme::text, [&s] { return s.takePeak(); });
    whole->show ({}, "Volume", true);
    whole->leaveRoomForButton();
    addAndMakeVisible (*whole);
    effects.setTooltip ("Effects on the whole song: every layout, the inputs and the backing track");
    effects.setColour (juce::TextButton::buttonColourId, theme::panel); // the strip is as light as a button
    effects.setWantsKeyboardFocus (false);
    effects.onClick = [this] { if (onEffects) onEffects(); };
    addAndMakeVisible (effects);
    addTrack.setTitle ("Add a backing track");
    addTrack.setWantsKeyboardFocus (false);
    addTrack.onClick = [this] { if (onAddTrack) onAddTrack(); };
    addAndMakeVisible (addTrack);
    add.setWantsKeyboardFocus (false);
    add.onClick = [this]
    {
        juce::PopupMenu m;
        m.addItem (1, "Voice");
        m.addItem (2, "Guitar, with pedals and an amplifier");
        m.addItem (4, "Bass, with pedals and an amplifier");
        m.addItem (3, "Something else, without effects");
        juce::Component::SafePointer<SongMixer> self (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (add), [self] (int r)
        {
            if (self != nullptr && r > 0 && self->onAdd) self->onAdd ((AudioInput::Kind) (r - 1));
        });
    };
    addAndMakeVisible (add);
    startTimerHz (30);
}

SongMixer::~SongMixer() = default;

void SongMixer::update()
{
    const auto& ins = song.inputs();
    const auto& lays = song.layouts();

    if (! std::equal (inputs.begin(), inputs.end(), ins.begin(), ins.end(), [] (auto& strip, auto* in) { return &strip->input == in; }))
    {
        inputs.clear();
        for (auto* in : ins)
        {
            inputs.push_back (std::make_unique<InputStrip> (*this, *in));
            addAndMakeVisible (*inputs.back());
        }
    }
    if (! std::equal (layouts.begin(), layouts.end(), lays.begin(), lays.end(), [] (auto& strip, auto* l) { return &strip->param == &l->level; }))
    {
        layouts.clear();
        for (auto* l : lays)
        {
            layouts.push_back (std::make_unique<LevelStrip> (l->level, theme::amber, [l] { return l->takePeak(); }));
            addAndMakeVisible (*layouts.back());
        }
    }
    for (size_t i = 0; i < lays.size(); ++i) layouts[i]->show (juce::String (i + 1), lays[i]->name, lays[i] == &song.current());
    add.setVisible ((int) ins.size() < Song::maxInputs);
    track->setVisible (song.track.exists());
    addTrack.setVisible (! song.track.exists());
    resized();
    repaint();
    for (auto& i : inputs) i->repaint();
}

void SongMixer::timerCallback()
{
    if (! isVisible()) return;
    for (auto& i : inputs) i->showLevel();
    keys->showLevel();
    whole->showLevel();
    if (track->isVisible()) track->showLevel();
    for (auto& l : layouts) l->showLevel();
    if (const auto n = song.mix.numEffects(); n != numEffects)
    {
        numEffects = n;
        effects.setButtonText (n > 0 ? "Effects: " + juce::String (n) : juce::String ("Effects"));
    }
}

void SongMixer::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (26);
    whole->setBounds (r.removeFromRight (90));
    wholeX = whole->getX();
    effects.setBounds (whole->getBounds().reduced (6, 8).removeFromBottom (30));
    r.removeFromRight (10);
    for (auto& i : inputs) { i->setBounds (r.removeFromLeft (inputs.size() > 2 ? 130 : 150)); r.removeFromLeft (6); }
    if (add.isVisible())
    {
        add.setBounds (r.removeFromLeft (104).withHeight (44));
        r.removeFromLeft (6);
    }
    r.removeFromLeft (8);
    keysX = r.getX();
    keys->setBounds (r.removeFromLeft (90));
    r.removeFromLeft (10);
    trackX = r.getX();
    const auto t = r.removeFromLeft (90);
    track->setBounds (t);
    addTrack.setBounds (t.withHeight (44));
    r.removeFromLeft (12);
    layoutsX = r.getX();
    if (layouts.empty()) return;
    const auto w = juce::jmin (96, r.getWidth() / (int) layouts.size());
    for (auto& l : layouts) l->setBounds (r.removeFromLeft (w).withTrimmedRight (w > 60 ? 6 : 2));
}

void SongMixer::paint (juce::Graphics& g)
{
    g.setColour (theme::dim);
    g.setFont (theme::label (15.5f, true));
    g.drawText ("Audio inputs", 2, 0, 200, 22, juce::Justification::centredLeft);
    g.drawText ("Keys", keysX + 2, 0, 90, 22, juce::Justification::centredLeft);
    g.drawText ("Backing track", trackX + 2, 0, 96, 22, juce::Justification::centredLeft);
    g.drawText ("Whole song", wholeX + 2, 0, 90, 22, juce::Justification::centredLeft);
    g.drawText ("Each layout", layoutsX + 2, 0, 200, 22, juce::Justification::centredLeft);
}

} // namespace ek
