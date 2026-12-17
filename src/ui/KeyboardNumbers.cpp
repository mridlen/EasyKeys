#include "KeyboardNumbers.h"

namespace ek
{

KeyboardNumbers::KeyboardNumbers (AudioHost& h) : host (h)
{
    heading.setText ("Keyboards", juce::dontSendNotification);
    heading.setFont (theme::body (16.0f, true));
    addAndMakeVisible (heading);
    prompt.setFont (theme::body (15.0f));
    prompt.setColour (juce::Label::textColourId, theme::dim);
    prompt.setMinimumHorizontalScale (1.0f);
    addAndMakeVisible (prompt);
    byPlaying.setWantsKeyboardFocus (false);
    byPlaying.setTooltip ("Play a key on each keyboard in turn: the first you play is Keyboard 1, the next Keyboard 2");
    byPlaying.onClick = [this] { ask (asking > 0 ? 0 : 1); };
    addAndMakeVisible (byPlaying);
    for (int i = 0; i < maxRows; ++i)
    {
        auto& r = rows[(size_t) i];
        r.name.setFont (theme::body (15.0f));
        r.number.setWantsKeyboardFocus (false);
        for (int n = 1; n <= keyboards::count; ++n) r.number.addItem ("Keyboard " + juce::String (n), n);
        r.number.onChange = [this, i]
        {
            host.setKeyboardNumber (rows[(size_t) i].keyboard, rows[(size_t) i].number.getSelectedId());
            refresh();
            if (onChanged) onChanged();
        };
        addChildComponent (r.name);
        addChildComponent (r.number);
    }
    ask (0);
    refresh();
    startTimerHz (20); // for keys played, and keyboards plugged in or out
}

void KeyboardNumbers::open (AudioHost& host, juce::Component* around, std::function<void()> changed)
{
    auto* k = new KeyboardNumbers (host);
    k->onChanged = std::move (changed);
    k->setSize (440, heightFor (k->count()) + 8);
    juce::Component::SafePointer<KeyboardNumbers> self (k);
    k->onCountChanged = [self] { if (self != nullptr) self->setSize (440, heightFor (self->count()) + 8); };
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (k);
    o.dialogTitle = "Keyboards";
    o.dialogBackgroundColour = theme::panel;
    o.componentToCentreAround = around;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

void KeyboardNumbers::ask (int number)
{
    const auto connected = host.connectedKeyboards().size();
    const auto known = juce::jmax (connected, (int) shown.size());
    if (number > juce::jmax (1, known) || number > keyboards::count) number = 0; // each has one
    if (number == 1) setThisTime.clear();
    asking = number;
    keysSeen = host.lastPlayed().second;
    byPlaying.setButtonText (asking > 0 ? "Done" : "Set by playing");
    if (asking > 0)
        prompt.setText ("Play a key on the keyboard that is to be Keyboard " + juce::String (asking), juce::dontSendNotification);
    else if (known == 0)
        prompt.setText ("No MIDI keyboard is plugged in.", juce::dontSendNotification);
    else
        prompt.setText ("Parts choose one on the keysplit page.", juce::dontSendNotification);
    prompt.setColour (juce::Label::textColourId, asking > 0 ? theme::amber : theme::dim);
}

void KeyboardNumbers::timerCallback()
{
    if (asking > 0)
    {
        const auto [name, count] = host.lastPlayed();
        if (count != keysSeen)
        {
            keysSeen = count;
            if (name.isNotEmpty() && ! setThisTime.contains (name)) // a second key on one already set is ignored
            {
                setThisTime.add (name);
                host.setKeyboardNumber (name, asking);
                refresh();
                if (onChanged) onChanged();
                ask (asking + 1);
            }
        }
    }
    if (++ticks % 20 == 0) refresh();
}

void KeyboardNumbers::refresh()
{
    const auto connected = host.connectedKeyboards();
    std::vector<juce::String> now;
    for (const auto& k : host.keyboardNumbers()) if (k.isNotEmpty()) now.push_back (k);
    for (const auto& k : connected) if (std::find (now.begin(), now.end(), k) == now.end()) now.push_back (k);
    std::stable_sort (now.begin(), now.end(), [this] (auto& a, auto& b)
    {
        const auto x = host.numberOf (a), y = host.numberOf (b);
        return (x == 0 ? 99 : x) < (y == 0 ? 99 : y);
    });
    if (now.size() > (size_t) maxRows) now.resize ((size_t) maxRows);
    const auto changed = now.size() != shown.size();
    shown = now;
    for (int i = 0; i < maxRows; ++i)
    {
        auto& row = rows[(size_t) i];
        const auto has = i < (int) shown.size();
        row.name.setVisible (has);
        row.number.setVisible (has);
        if (! has) continue;
        row.keyboard = shown[(size_t) i];
        const auto plugged = connected.contains (row.keyboard);
        row.name.setText (row.keyboard + (plugged ? "" : "  (not plugged in)"), juce::dontSendNotification);
        row.name.setColour (juce::Label::textColourId, plugged ? theme::text : theme::dim);
        row.number.setSelectedId (host.numberOf (row.keyboard), juce::dontSendNotification);
    }
    if (changed)
    {
        resized();
        if (onCountChanged) onCountChanged();
    }
}

void KeyboardNumbers::paint (juce::Graphics& g)
{
    if (! shown.empty()) return;
    g.setColour (theme::dim);
    g.setFont (theme::body (15.0f));
    g.drawText ("Keyboards appear here when plugged in", getLocalBounds().reduced (12, 0).withTop (64).withHeight (rowHeight),
                juce::Justification::centredLeft);
}

void KeyboardNumbers::resized()
{
    auto r = getLocalBounds().reduced (12, 0);
    auto top = r.removeFromTop (30);
    byPlaying.setBounds (top.removeFromRight (130).reduced (0, 2));
    heading.setBounds (top);
    prompt.setBounds (r.removeFromTop (34).reduced (0, 4));
    for (auto& row : rows)
    {
        auto line = r.removeFromTop (rowHeight).reduced (0, 3);
        row.number.setBounds (line.removeFromRight (150));
        row.name.setBounds (line);
    }
}

} // namespace ek
