#include "InputPanel.h"

namespace ek
{

InputPanel::InputPanel (Song& s, AudioInput& in, AudioHost& h)
    : song (s), input (in), host (h), fader (in.param ("level"), juce::Colour (in.info.accent)),
      pan (in.param ("pan"), "Pan", juce::Colour (in.info.accent)), mute (in.param ("mute"), "Mute", theme::danger)
{
    name.setText (in.name, false);
    name.setTitle ("Name of this input");
    name.setFont (theme::body (17.0f, true));
    name.setSelectAllWhenFocused (true);
    name.setIndents (8, 8);
    name.onTextChange = [this]
    {
        if (name.getText().trim().isEmpty()) return;
        input.name = name.getText().trim();
        if (onRename) onRename();
    };
    name.onReturnKey = name.onEscapeKey = [this] { if (onDone) onDone(); };
    back.onClick = [this] { if (onMixer) onMixer(); };
    back.setWantsKeyboardFocus (false);
    for (auto* c : std::initializer_list<juce::Component*> { &name, &fader, &pan, &mute, &back }) addAndMakeVisible (c);
    wasLive = song.inputsLive;
    startTimerHz (30);
}

void InputPanel::timerCallback()
{
    fader.showLevel (input.takePeak());

    const auto now = (juce::Decibels::gainToDecibels (input.chain.input().takePeak(), -60.0f) + 60.0f) / 60.0f;
    const auto before = level;
    level = juce::jmax (now, level - 0.03f, 0.0f);
    if (now >= highest || ++sinceHighest > 60) { highest = now; sinceHighest = 0; repaint (meter.getUnion (advice)); }
    if (level != before) repaint (meter);

    const auto live = song.inputsLive.load();
    const auto ms = host.throughLatencyMs();
    if (live != wasLive || ms != delay) { wasLive = live; delay = ms; repaint(); }
}

void InputPanel::resized()
{
    auto r = getLocalBounds().reduced (10);
    name.setBounds (r.removeFromTop (34));
    r.removeFromTop (28);
    meter = r.removeFromTop (14);
    r.removeFromTop (4);
    advice = r.removeFromTop (20);
    back.setBounds (r.removeFromBottom (34));
    r.removeFromBottom (8);
    about = r.removeFromBottom (62);
    r.removeFromBottom (8);
    r.removeFromTop (10);
    fader.setBounds (r.removeFromLeft (r.getWidth() / 2).reduced (12, 0));
    auto right = r.withSizeKeepingCentre (r.getWidth(), Knob::height + 40);
    pan.setBounds (right.removeFromTop (Knob::height));
    right.removeFromTop (10);
    mute.setBounds (right.removeFromTop (30).withSizeKeepingCentre (84, 30));
}

void InputPanel::paint (juce::Graphics& g)
{
    g.setColour (theme::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), theme::corner);

    g.setFont (theme::label (15.0f, true));
    g.setColour (theme::text);
    g.drawText ("Coming in", meter.translated (0, -22).withHeight (20), juce::Justification::centredLeft);

    const auto m = meter.toFloat();
    g.setColour (theme::background);
    g.fillRoundedRectangle (m, 4.0f);
    g.setColour (level > 0.98f ? theme::danger : juce::Colour (input.info.accent));
    g.fillRoundedRectangle (m.withWidth (m.getWidth() * juce::jmin (1.0f, level)), 4.0f);
    g.setColour (theme::text.withAlpha (0.35f)); // where loud passages should reach
    for (auto x : { 0.7f, 0.9f }) g.fillRect (m.getX() + m.getWidth() * x, m.getY(), 1.5f, m.getHeight());

    g.setFont (theme::label (14.5f));
    g.setColour (highest > 0.98f ? theme::danger : theme::dim);
    g.drawText (highest > 0.98f ? "Too loud: turn the gain down" : highest < 0.02f ? "Nothing is coming in"
                : highest < 0.5f ? "Quiet: turn the gain up" : "Good when loud parts reach the marks",
                advice, juce::Justification::centredLeft);

    g.setColour (wasLive ? theme::dim : theme::text);
    g.drawFittedText (wasLive && delay <= 0.0 ? juce::String() : wasLive ? "Heard " + juce::String (delay, 1) + " ms after you make it. A smaller buffer, under Settings, makes it shorter."
                              : juce::String ("Inputs are off. Switch them on at the top, with the speakers low if a microphone is near them."),
                      about, juce::Justification::bottomLeft, 3, 1.0f);
}

} // namespace ek
