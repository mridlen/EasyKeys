#include "TrackBar.h"

namespace ek
{

TrackBar::TrackBar (BackingTrack& t, Param& playing) : track (t), picture (1024, t.formats, cache), play (playing, "Play"), volume (t.level, "Volume", theme::amber)
{
    picture.addChangeListener (this);
    play.onClick = [this] { if (track.isPlaying()) track.pause(); else track.play(); timerCallback(); };
    back.onClick = [this] { track.seek (0.0); };
    loop.onClick = [this] { track.loop = ! track.loop; timerCallback(); };
    options.onClick = [this]
    {
        juce::PopupMenu m;
        m.addItem (1, "Choose another file...");
        m.addItem (2, "Remove from the song");
        juce::Component::SafePointer<TrackBar> self (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (options), [self] (int r)
        {
            if (self != nullptr && r == 1 && self->onChoose) self->onChoose();
            if (self != nullptr && r == 2 && self->onRemove) self->onRemove();
        });
    };
    play.setTooltip ("Space bar");
    options.setTitle ("Backing track options");
    for (juce::TextButton* b : { static_cast<juce::TextButton*> (&play), &loop })
    {
        b->setColour (juce::TextButton::buttonOnColourId, theme::amber);
        b->setColour (juce::TextButton::textColourOnId, theme::background);
    }
    for (juce::TextButton* b : { static_cast<juce::TextButton*> (&play), &back, &loop, &options }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }
    addAndMakeVisible (volume);
    update();
    startTimerHz (30);
}

TrackBar::~TrackBar() { picture.removeChangeListener (this); }

juce::String TrackBar::clock (double s)
{
    const auto whole = (int) juce::jmax (0.0, s);
    return juce::String (whole / 60) + ":" + juce::String (whole % 60).paddedLeft ('0', 2);
}

void TrackBar::update()
{
    const auto works = track.exists() && track.problem().isEmpty();
    for (juce::TextButton* b : { static_cast<juce::TextButton*> (&play), &back, &loop }) b->setEnabled (works);
    if (const auto now = works ? track.file() : juce::File(); now != shown)
    {
        shown = now;
        if (works) picture.setSource (new juce::FileInputSource (now));
        else       picture.clear();
    }
    dragging = -1.0;
    timerCallback();
    repaint();
}

void TrackBar::timerCallback()
{
    const auto playing = track.isPlaying(), loops = track.loop.load();
    if (play.getToggleState() != playing)
    {
        play.setToggleState (playing, juce::dontSendNotification);
        play.setButtonText (playing ? "Pause" : "Play");
    }
    if (loop.getToggleState() != loops) loop.setToggleState (loops, juce::dontSendNotification);
    if (const auto now = track.position(); now != place)
    {
        place = now;
        repaint (wave);
        repaint (time);
    }
}

void TrackBar::resized()
{
    auto r = getLocalBounds();
    play.setBounds (r.removeFromLeft (78));
    r.removeFromLeft (6);
    back.setBounds (r.removeFromLeft (86));
    options.setBounds (r.removeFromRight (70));
    r.removeFromRight (6);
    loop.setBounds (r.removeFromRight (58));
    r.removeFromRight (8);
    volume.setBounds (r.removeFromRight (176));
    r.removeFromRight (6);
    time = r.removeFromRight (92);
    r.removeFromLeft (12);
    text = r.removeFromLeft (180);
    r.removeFromLeft (8);
    wave = r;
}

void TrackBar::paint (juce::Graphics& g)
{
    const auto trouble = track.problem();
    g.setFont (theme::body (15.0f, true));
    g.setColour (trouble.isEmpty() ? theme::text : theme::danger);
    g.drawText (track.file().getFileNameWithoutExtension(), text, juce::Justification::centredLeft);

    g.setColour (theme::panel);
    g.fillRoundedRectangle (wave.toFloat(), theme::corner);
    if (trouble.isNotEmpty())
    {
        g.setFont (theme::body (14.5f));
        g.setColour (theme::text);
        g.drawText (trouble + ". Find it under Options. " + track.file().getFullPathName(), wave.reduced (10, 0), juce::Justification::centredLeft);
        return;
    }
    if (track.length() <= 0.0) return;

    const auto area = wave.reduced (4, 3);
    const auto x = area.getX() + juce::roundToInt ((dragging >= 0.0 ? dragging : track.position()) / track.length() * area.getWidth());
    for (const auto past : { true, false }) // what has been played is lit
    {
        const juce::Graphics::ScopedSaveState state (g);
        if (! g.reduceClipRegion (past ? area.withRight (x) : area.withLeft (x))) continue;
        g.setColour (past ? theme::amber : theme::dim.withAlpha (0.6f));
        picture.drawChannels (g, area, 0.0, track.length(), 1.0f);
    }
    g.setColour (theme::text);
    g.fillRect (x - 1, wave.getY(), 2, wave.getHeight());

    g.setFont (theme::label (15.5f));
    g.drawText (clock (dragging >= 0.0 ? dragging : track.position()) + " / " + clock (track.length()), time, juce::Justification::centred);
}

void TrackBar::mouseDown (const juce::MouseEvent& e)
{
    if (wave.contains (e.getPosition()) && track.length() > 0.0) mouseDrag (e);
}

void TrackBar::mouseDrag (const juce::MouseEvent& e)
{
    if (! wave.contains (e.getMouseDownPosition()) || track.length() <= 0.0) return;
    const auto area = wave.reduced (4, 3);
    dragging = track.length() * juce::jlimit (0.0, 1.0, (double) (e.x - area.getX()) / juce::jmax (1, area.getWidth()));
    repaint();
}

void TrackBar::mouseUp (const juce::MouseEvent&)
{
    if (dragging >= 0.0) track.seek (dragging); // once let go, rather than skipping about on the way
    dragging = -1.0;
    repaint();
}

} // namespace ek
