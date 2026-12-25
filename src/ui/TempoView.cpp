#include "TempoView.h"

namespace ek
{

TempoView::TempoView (Song& s, MidiClock& c, std::function<void()> onTap, std::function<void()> chosen, AudioHost* inDaw)
    : song (s), clock (c), daw (inDaw), onClockChosen (std::move (chosen)),
      tempo (s.tempo, "Tempo", theme::amber), volume (s.clickLevel, "Click volume", theme::amber),
      beats (s.beatsInBar, "Beats in a bar", theme::amber), click (s.click, "Click", theme::amber),
      decimal (s.decimalTempo, "Decimal BPM", theme::amber), decimalWatcher ({ &s.decimalTempo }, [this] { setSteps(); })
{
    setSteps();
    firstBeat.setTooltip ("Where the song's first beat is in the backing track. Tapping along with it finds that too: begin on the first of a bar");
    firstBeat.onClick = [this] { showFirstBeatMenu(); };
    tap.setTooltip ("Tap along: more taps, closer tempo");
    tap.setTriggeredOnMouseDown (true);
    tap.onClick = std::move (onTap);
    start.setTooltip ("Starts and stops the sequencers and what follows the MIDI clock, from the first beat, as Play does. The backing track does too");
    start.onClick = [this]
    {
        if (song.clockRuns) song.stopClock(); else song.startClock();
        timerCallback();
    };
    clockMenu.setTooltip ("Send the tempo to drum machines and other gear, or follow theirs");
    clockMenu.onClick = [this] { showClockMenu(); };
    for (juce::Component* x : { (juce::Component*) &tempo, (juce::Component*) &volume, (juce::Component*) &beats,
                                (juce::Component*) &click, (juce::Component*) &tap, (juce::Component*) &start, (juce::Component*) &clockMenu,
                                (juce::Component*) &decimal, (juce::Component*) &firstBeat })
    {
        x->setWantsKeyboardFocus (false);
        addAndMakeVisible (x);
    }
    followDaw.setClickingTogglesState (true);
    followDaw.setColour (juce::TextButton::buttonOnColourId, theme::amber.withAlpha (0.6f));
    followDaw.setTooltip ("Play at the DAW's tempo, on its beat, and start and stop with it");
    followDaw.onClick = [this]
    {
        daw->followsDaw = followDaw.getToggleState();
        if (onClockChosen) onClockChosen(); // saved with the project
        timerCallback();
    };
    if (daw != nullptr)
    {
        followDaw.setWantsKeyboardFocus (false);
        addAndMakeVisible (followDaw);
        clockMenu.setVisible (false); // the DAW keeps time, and sends any clock
    }
    setSize (420, 260);
    timerCallback();
    startTimerHz (10);
}

void TempoView::timerCallback()
{
    start.setButtonText (song.clockRuns ? "Stop" : "Start");
    const auto soFar = tapsNow ? tapsNow() : 0;
    tap.setButtonText (soFar > 0 ? juce::String (soFar) : "Tap");
    firstBeat.setVisible (song.track.exists());
    const auto first = song.track.firstBeat.load();
    firstBeat.setButtonText ("First beat: " + (first >= 0.0 ? juce::String (first, 2) + " s" : juce::String ("at the start")));
    juce::String text;
    const auto inDaw = daw != nullptr && daw->followsDaw;
    if (daw != nullptr) followDaw.setToggleState (daw->followsDaw, juce::dontSendNotification);
    tempo.setEnabled (! inDaw || daw->dawTempo <= 0.0);
    tap.setEnabled (tempo.isEnabled());
    start.setEnabled (! inDaw || daw->dawTempo <= 0.0);
    if (inDaw && daw->dawTempo > 0.0)
        text = "Following the DAW at " + juce::String (daw->dawTempo.load(), 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " BPM.";
    else if (inDaw)
        text = "Following the DAW's tempo once it says it.";
    else if (daw != nullptr)
        text = "Keeping its own tempo, not the DAW's.";
    else if (const auto followed = clock.followedTempo(); followed > 0.0)
        text = "Following a MIDI clock at " + juce::String (juce::roundToInt (followed)) + " BPM.";
    else if (clock.follows)
        text = "Following a MIDI clock when one comes in.";
    else if (! clock.sendsTo().isEmpty())
        text = "Sending MIDI clock to " + clock.sendsTo().joinIntoString (", ") + ".";
    if (text != clockText) { clockText = text; repaint(); }
}

void TempoView::showClockMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Send the clock to");
    const auto names = MidiClock::outputNames();
    const auto chosen = clock.sendsTo();
    for (int i = 0; i < names.size(); ++i) m.addItem (i + 1, names[i], true, chosen.contains (names[i]));
    if (names.isEmpty()) m.addItem (-1, "No MIDI outputs are connected", false);
    m.addSeparator();
    m.addItem (1000, "Follow a clock that comes in", true, clock.follows);
    juce::Component::SafePointer<TempoView> self (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (clockMenu), [self, names] (int r)
    {
        if (self == nullptr || r <= 0) return;
        if (r == 1000) self->clock.follows = ! self->clock.follows;
        else if (r <= names.size())
        {
            auto now = self->clock.sendsTo();
            if (now.contains (names[r - 1])) now.removeString (names[r - 1]);
            else                             now.add (names[r - 1]);
            self->clock.sendTo (now);
        }
        if (self->onClockChosen) self->onClockChosen();
        self->timerCallback();
    });
}

void TempoView::setSteps()
{
    tempo.setRange (0.0, 1.0, song.decimalTempo.isOn() ? 1.0 / 2000.0 : 1.0 / 200.0);
    tempo.setValue (song.tempo.get(), juce::dontSendNotification);
    tempo.repaint();
}

void TempoView::showFirstBeatMenu()
{
    const auto here = song.track.position();
    juce::PopupMenu m;
    m.addSectionHeader ("The song's first beat");
    m.addItem (1, "At the start of the backing track", true, song.track.firstBeat < 0.0);
    m.addItem (2, "Where the backing track is now, at " + juce::String (here, 2) + " s");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (firstBeat), [self = juce::Component::SafePointer<TempoView> (this), here] (int r)
    {
        if (self == nullptr || r <= 0) return;
        self->song.track.firstBeat = r == 1 ? -1.0 : here;
        self->timerCallback();
    });
}

void TempoView::paint (juce::Graphics& g)
{
    g.setColour (theme::dim);
    g.setFont (theme::label (14.0f));
    auto r = getLocalBounds().reduced (14, 8);
    auto bottom = r.removeFromBottom (56);
    if (clockText.isNotEmpty()) g.drawFittedText (clockText, bottom.removeFromTop (20), juce::Justification::centredLeft, 1);
    g.drawFittedText ("Saved with the song. Arpeggiators and sequencers follow it, and it starts again with the backing track.",
                      bottom, juce::Justification::centredLeft, 2);
}

void TempoView::resized()
{
    auto r = getLocalBounds().reduced (14, 10);
    r.removeFromBottom (58);
    auto top = r.removeFromTop (Knob::height);
    tempo.setBounds (top.removeFromLeft (90));
    top.removeFromLeft (8);
    tap.setBounds (top.removeFromLeft (70).withSizeKeepingCentre (70, 40));
    top.removeFromLeft (16);
    volume.setBounds (top.removeFromRight (90));
    click.setBounds (top.withSizeKeepingCentre (juce::jmin (top.getWidth(), click.idealWidth()), 34));
    r.removeFromTop (8);
    auto row = r.removeFromTop (34);
    clockMenu.setBounds (row.removeFromRight (110));
    if (daw != nullptr) followDaw.setBounds (clockMenu.getBounds().withLeft (clockMenu.getX() - 20));
    row.removeFromRight (8);
    start.setBounds (row.removeFromRight (70));
    row.removeFromRight (8);
    beats.setBounds (row.withSizeKeepingCentre (juce::jmin (row.getWidth(), beats.idealWidth()), 34));
    r.removeFromTop (8);
    row = r.removeFromTop (34);
    decimal.setBounds (row.removeFromLeft (decimal.idealWidth()));
    firstBeat.setBounds (row.removeFromRight (190));
}

} // namespace ek
