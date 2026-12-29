#include "TopBar.h"
#include "../core/Version.h"

namespace ek
{

TopBar::TopBar (AudioHost& h, Param& song, Param& recordParam) : host (h), record (recordParam, "Record"), volume (h.mainVolume, "Main", theme::dim), songVolume (song, "Song", theme::dim)
{
    previous.onClick = [this] { if (onStep) onStep (-1); };
    next.onClick = [this] { if (onStep) onStep (1); };
    save.onClick = [this] { if (onSave) onSave(); };
    settings.onClick = [this] { if (onAudioSettings) onAudioSettings(); };
    credits.onClick = [this] { if (onCredits) onCredits(); };
    inputs.onClick = [this] { if (onInputs) onInputs(); };
    panic.onClick = [this] { host.panic(); };
    previous.setTitle ("Previous sound");
    next.setTitle ("Next sound");
    panic.setTooltip ("Silence every note");
    panic.setColour (juce::TextButton::textColourOffId, theme::danger);

    record.onClick = [this] { if (onRecord) onRecord(); };
    record.setColour (juce::TextButton::buttonOnColourId, theme::danger);
    record.setColour (juce::TextButton::textColourOnId, theme::text);
    record.setTooltip ("Record what is heard, without the click, to the Recordings folder");
    recordMenu.onClick = [this] { if (onRecordMenu) onRecordMenu(); };
    recordMenu.setTooltip ("Recording options, and saving the last minutes");
    lastFinished = host.recorder.finishedCount();

    learn.onClick = [this] { if (onLearn) onLearn(); };
    learn.setColour (juce::TextButton::buttonOnColourId, theme::amber);
    learn.setColour (juce::TextButton::textColourOnId, theme::background);
    learn.setTooltip ("Connect what is on screen to the sliders, knobs and buttons of your keyboard");

    for (auto* c : std::initializer_list<juce::Component*> { &previous, &next, &record, &recordMenu, &learn, &inputs, &save, &settings, &panic, &credits, &volume, &songVolume })
    {
        c->setWantsKeyboardFocus (false);
        addAndMakeVisible (c);
    }
    inputs.setVisible (false);
    if (host.isPlugin()) // sound and keyboards are set up in the DAW, but some have no way to make its window larger
    {
        settings.setButtonText ("Size");
        settings.setTooltip ("How large this window is");
    }
    inputs.setColour (juce::TextButton::buttonOnColourId, theme::danger);
    inputs.setColour (juce::TextButton::textColourOnId, theme::background);
    inputs.setTooltip ("Whether microphones and other audio inputs are heard");
    startTimerHz (30);
}

void TopBar::showInputs (bool any, bool live)
{
    if (any == inputs.isVisible() && live == inputsLive && inputs.getButtonText().isNotEmpty()) return;
    inputsLive = live;
    inputs.setButtonText (live ? "Inputs live" : "Inputs off");
    inputs.setToggleState (live, juce::dontSendNotification);
    inputs.setVisible (any);
    resized();
    repaint();
}

void TopBar::setSound (juce::String n, juce::String c, bool e)
{
    if (n == name && c == category && e == edited) return;
    name = std::move (n); category = std::move (c); edited = e;
    repaint (nameArea);
}

void TopBar::setProblem (juce::String p) { problem = std::move (p); repaint (statusArea); }

void TopBar::timerCallback()
{
    for (int i = 0; i < 2; ++i)
    {
        const auto db = juce::Decibels::gainToDecibels (host.takePeak (i), -60.0f);
        const auto level = juce::jmax (0.0f, (db + 60.0f) / 60.0f, levels[i] - 0.025f);
        if (level != levels[i]) { levels[i] = level; repaint (meterArea); }
    }

    // The recording's time, or that it has been saved
    const auto& rec = host.recorder;
    if (const auto f = rec.finishedCount(); f != lastFinished) { lastFinished = f; savedShown = 90; }
    juce::String text = "Record";
    if (rec.isRecording())
    {
        const auto s = (int) rec.seconds();
        text = juce::String::fromUTF8 ("\xe2\x97\x8f ") + juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
    }
    else if (savedShown > 0 && --savedShown > 0) text = "Saved";
    if (text != record.getButtonText()) record.setButtonText (text);
    record.setToggleState (rec.isRecording(), juce::dontSendNotification);

    const auto midi = host.midiCount.load();
    const auto active = midi != lastMidi;
    lastMidi = midi;
    if (active != activity) { activity = active; repaint (statusArea); }

    if (++ticks % 15 == 0)
    {
        if (host.isPlugin())
        {
            keyboards = "In " + (host.dawName.isNotEmpty() ? host.dawName : juce::String ("a DAW"));
        }
        else
        {
            cpu = host.devices.getCpuUsage();
            juce::StringArray names; // by number, the way parts know them
            for (const auto& k : host.connectedKeyboards())
            {
                const auto n = host.numberOf (k);
                names.add ((n > 0 ? juce::String (n) + " " : juce::String()) + k.upToFirstOccurrenceOf (" MIDI", false, false).trim());
            }
            names.sort (true);
            keyboards = names.joinIntoString (", ");
        }
        repaint (statusArea);
    }
}

juce::Rectangle<int> TopBar::keyboardsButton() const
{
    if (host.isPlugin() || problem.isNotEmpty() || ! onKeyboards) return {};
    return statusArea.withTrimmedRight (86); // not the latency
}

juce::Rectangle<int> TopBar::loadButton() const
{
    if (host.isPlugin() || problem.isNotEmpty() || ! onLoad) return {};
    return statusArea.withLeft (statusArea.getRight() - 84);
}

void TopBar::mouseMove (const juce::MouseEvent& e)
{
    const auto over = keyboardsButton().contains (e.getPosition()), load = loadButton().contains (e.getPosition());
    if (over == overKeyboards && load == overLoad) return;
    overKeyboards = over;
    overLoad = load;
    setMouseCursor (over || load ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    repaint (statusArea);
}

void TopBar::mouseExit (const juce::MouseEvent&)
{
    if (overKeyboards || overLoad) { overKeyboards = overLoad = false; setMouseCursor (juce::MouseCursor::NormalCursor); repaint (statusArea); }
}

void TopBar::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mouseWasClicked()) return;
    if (keyboardsButton().contains (e.getPosition())) onKeyboards();
    else if (loadButton().contains (e.getPosition())) onLoad();
}

void TopBar::resized()
{
    auto r = getLocalBounds();
    r.removeFromLeft (248); // wordmark and status, above the browser
    auto right = r.removeFromRight (388);
    previous.setBounds (r.removeFromLeft (44).withSizeKeepingCentre (44, 44));
    r.removeFromLeft (6);
    next.setBounds (r.removeFromLeft (44).withSizeKeepingCentre (44, 44));
    r.removeFromLeft (16);
    save.setBounds (r.removeFromRight (64).withSizeKeepingCentre (64, 36));
    r.removeFromRight (6);
    learn.setBounds (r.removeFromRight (88).withSizeKeepingCentre (88, 36));
    r.removeFromRight (6);
    recordMenu.setBounds (r.removeFromRight (28).withSizeKeepingCentre (28, 36));
    r.removeFromRight (2);
    record.setBounds (r.removeFromRight (78).withSizeKeepingCentre (78, 36));
    if (inputs.isVisible())
    {
        r.removeFromRight (6);
        inputs.setBounds (r.removeFromRight (100).withSizeKeepingCentre (100, 36));
    }
    nameArea = r.withTrimmedRight (12);
    statusArea = { 2, 32, 236, 24 };
    credits.setBounds (168, 4, 70, 28);

    right.removeFromLeft (18);
    panic.setBounds (right.removeFromRight (66).withSizeKeepingCentre (66, 36));
    right.removeFromRight (6);
    settings.setBounds (right.removeFromRight (78).withSizeKeepingCentre (78, 36));
    right.removeFromRight (12);
    auto master = right.withSizeKeepingCentre (right.getWidth(), 58);
    volume.setBounds (master.removeFromTop (22));
    songVolume.setBounds (master.removeFromTop (22));
    master.removeFromLeft (LevelSlider::labelWidth);
    meterArea = master.reduced (8, 2);
}

void TopBar::paint (juce::Graphics& g)
{
    g.setColour (theme::text);
    g.setFont (theme::body (23.0f, true));
    g.drawText ("EasyKeys", 2, 5, 120, 28, juce::Justification::centredLeft);
    // Which one it is, so that a picture of the screen tells
    const auto after = 2 + juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), "EasyKeys") + 6;
    g.setColour (theme::dim);
    g.setFont (theme::label (13.5f));
    g.drawFittedText (juce::String (version()).upToFirstOccurrenceOf (",", false, false), { after, 9, credits.getX() - after - 4, 22 }, juce::Justification::centredLeft, 1, 0.7f);

    auto s = statusArea;
    g.setFont (theme::label (14.5f));
    if (problem.isNotEmpty())
    {
        g.setColour (theme::danger);
        g.drawFittedText (problem, s, juce::Justification::centredLeft, 2, 0.8f);
    }
    else
    {
        if (const auto b = keyboardsButton(); ! b.isEmpty() && overKeyboards)
        {
            g.setColour (theme::raised);
            g.fillRoundedRectangle (b.toFloat(), theme::corner);
        }
        if (const auto b = loadButton(); ! b.isEmpty() && overLoad)
        {
            g.setColour (theme::raised);
            g.fillRoundedRectangle (b.toFloat(), theme::corner);
        }
        const auto lamp = s.removeFromLeft (14).toFloat().withSizeKeepingCentre (8.0f, 8.0f);
        g.setColour (activity ? theme::amber : keyboards.isEmpty() ? theme::line : theme::dim);
        g.fillEllipse (lamp);
        g.setColour (theme::dim);
        if (! host.isPlugin()) // a DAW shows its own
            g.drawText (juce::String (host.latencyMs(), 1) + " ms  " + juce::String (juce::roundToInt (cpu * 100.0)) + "%",
                        s.removeFromRight (82), juce::Justification::centredRight);
        auto text = keyboards.isEmpty() ? juce::String ("No keyboard found") : keyboards;
        if (! keyboardsButton().isEmpty())
        {
            g.drawText (juce::String::fromUTF8 ("\xe2\x96\xbe"), s.removeFromRight (16), juce::Justification::centred);
            s.removeFromRight (2);
        }
        g.drawFittedText (text, s, juce::Justification::centredLeft, 1, 0.8f);
    }

    auto n = nameArea.withSizeKeepingCentre (nameArea.getWidth(), 52);
    g.setColour (theme::text);
    g.setFont (theme::body (30.0f, true));
    g.drawFittedText (name, n.removeFromTop (34), juce::Justification::centredLeft, 1, 0.7f);
    g.setColour (theme::dim);
    g.setFont (theme::body (14.5f));
    g.drawText (category + (edited ? (category.isEmpty() ? "Edited" : ", edited") : ""), n, juce::Justification::centredLeft);

    for (int i = 0; i < 2; ++i)
    {
        auto bar = meterArea.toFloat().withHeight (4.0f).translated (0.0f, (float) i * 6.0f);
        g.setColour (theme::raised);
        g.fillRoundedRectangle (bar, 2.0f);
        g.setColour (levels[i] > 0.97f ? theme::danger : theme::amber);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, levels[i])), 2.0f);
    }
}

} // namespace ek
