#include "MixPanel.h"

namespace ek
{

MixPanel::MixPanel (Song& s) : song (s), fader (s.level, theme::text)
{
    fader.setTitle ("Song volume");
    back.onClick = [this] { if (onMixer) onMixer(); };
    back.setWantsKeyboardFocus (false);
    addAndMakeVisible (fader);
    addAndMakeVisible (back);
    startTimerHz (30);
}

void MixPanel::resized()
{
    auto r = getLocalBounds().reduced (10);
    r.removeFromTop (34);
    back.setBounds (r.removeFromBottom (34));
    r.removeFromBottom (8);
    about = r.removeFromBottom (108);
    r.removeFromBottom (8);
    fader.setBounds (r.withSizeKeepingCentre (juce::jmin (r.getWidth(), 90), r.getHeight()));
}

void MixPanel::paint (juce::Graphics& g)
{
    g.setColour (theme::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), theme::corner);
    g.setColour (theme::text);
    g.setFont (theme::body (17.0f, true));
    g.drawText ("Song volume", getLocalBounds().reduced (10).removeFromTop (30), juce::Justification::centredLeft);
    g.setColour (theme::dim);
    g.setFont (theme::label (14.5f));
    g.drawFittedText ("It comes after the effects, so it doesn't change how hard they work. The click doesn't go through them.", about, juce::Justification::bottomLeft, 6, 1.0f);
}

void MixIntro::paint (juce::Graphics& g)
{
    g.setColour (theme::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), theme::corner);
    auto r = getLocalBounds().withSizeKeepingCentre (juce::jmin (getWidth() - 40, 560), 130);
    g.setColour (theme::text);
    g.setFont (theme::body (20.0f, true));
    g.drawText ("Effects on the whole song", r.removeFromTop (34), juce::Justification::centred);
    g.setColour (theme::dim);
    g.setFont (theme::body (16.0f));
    g.drawFittedText ("Every layout, the audio inputs and the backing track go through what is here. Press + to add an effect, such as a compressor to hold it all together.\n"
                      "They are saved with the song, and are in its recordings.", r, juce::Justification::centredTop, 5, 1.0f);
}

} // namespace ek
