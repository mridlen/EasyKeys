#include "KeyboardBar.h"

namespace ek
{

class KeyboardBar::Keys final : public juce::MidiKeyboardComponent
{
public:
    Keys (juce::MidiKeyboardState& s, Song& k) : MidiKeyboardComponent (s, horizontalKeyboard), song (k)
    {
        setAvailableRange (21, 108);
        setOctaveForMiddleC (4);
        setScrollButtonsVisible (false);
        setBlackNoteLengthProportion (0.63f);
        setColour (shadowColourId, juce::Colours::transparentBlack);
        setColour (keySeparatorLineColourId, juce::Colours::transparentBlack);
        setTitle ("Piano keys");
    }

    void resized() override
    {
        setKeyWidth ((float) getWidth() / 52.0f); // 88 keys have 52 white ones
        MidiKeyboardComponent::resized();
    }

    /** Colour of the part that plays this key, or nothing when no part does. */
    std::optional<juce::Colour> colourOf (int note) const
    {
        const auto& parts = song.current().keysplit.parts();
        for (size_t i = 0; i < parts.size(); ++i)
            if (parts[i]->covers (note)) return theme::part (Keysplit::colourOf (parts, *parts[i]));
        return {};
    }

    void drawWhiteNote (int note, juce::Graphics& g, juce::Rectangle<float> r, bool down, bool over,
                        juce::Colour, juce::Colour) override
    {
        const auto key = r.reduced (0.8f, 0.0f);
        const auto colour = colourOf (note);
        const auto idle = colour ? theme::text.darker (0.06f) : theme::dim.darker (0.5f);
        g.setColour (down && colour ? *colour : over ? idle.brighter (0.4f) : idle);
        g.fillRoundedRectangle (key.withTrimmedTop (-4.0f), 3.0f);
        if (note % 12 == 0)
        {
            g.setColour (theme::background.withAlpha (0.65f));
            g.setFont (theme::label (12.5f, true));
            g.drawText (getWhiteNoteText (note), key.withTrimmedBottom (4.0f).removeFromBottom (14.0f), juce::Justification::centred);
        }
    }

    void drawBlackNote (int note, juce::Graphics& g, juce::Rectangle<float> r, bool down, bool over, juce::Colour) override
    {
        g.setColour (theme::background);
        g.fillRoundedRectangle (r.withTrimmedTop (-4.0f), 2.5f);
        const auto colour = colourOf (note);
        g.setColour (down && colour ? *colour : over ? theme::line.brighter (0.2f) : theme::raised);
        g.fillRoundedRectangle (r.reduced (2.0f, 0.0f).withTrimmedTop (-4.0f).withTrimmedBottom (5.0f), 2.0f);
    }

private:
    Song& song;
};

class KeyboardBar::Wheel final : public juce::Component
{
public:
    Wheel (juce::String n, bool springs, std::function<void (float)> f) : name (std::move (n)), centred (springs), moved (std::move (f))
    {
        setTitle (name + " wheel");
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    }

    void show (float v) { if (v != value && ! isMouseButtonDown()) { value = v; repaint(); } }

    void mouseDown (const juce::MouseEvent& e) override { mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto t = track();
        const auto n = juce::jlimit (0.0f, 1.0f, (t.getBottom() - e.position.y) / t.getHeight());
        set (centred ? n * 2.0f - 1.0f : n);
    }
    void mouseUp (const juce::MouseEvent&) override { if (centred) set (0.0f); }

    void paint (juce::Graphics& g) override
    {
        const auto t = track();
        g.setColour (theme::background);
        g.fillRoundedRectangle (t, 5.0f);
        const auto n = centred ? 0.5f + value * 0.5f : value;
        const auto y = t.getBottom() - 8.0f - n * (t.getHeight() - 16.0f);
        const auto zero = centred ? t.getCentreY() : t.getBottom() - 4.0f;
        g.setColour (theme::amber.withAlpha (0.35f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (t.getX() + 4, juce::jmin (y, zero), t.getRight() - 4, juce::jmax (y, zero)));
        const auto grip = juce::Rectangle<float> (t.getWidth() - 4.0f, 13.0f).withCentre ({ t.getCentreX(), y });
        g.setColour (theme::line.brighter (0.15f));
        g.fillRoundedRectangle (grip, 3.0f);
        g.setColour (theme::text);
        g.fillRect (grip.withSizeKeepingCentre (grip.getWidth() - 10.0f, 2.0f));
        g.setColour (theme::dim);
        g.setFont (theme::label (13.5f));
        g.drawText (name, getLocalBounds().removeFromBottom (17), juce::Justification::centred);
    }

private:
    juce::Rectangle<float> track() const { return getLocalBounds().withTrimmedBottom (19).toFloat().withSizeKeepingCentre (30.0f, (float) getHeight() - 19.0f); }
    void set (float v) { value = v; moved (v); repaint(); }

    juce::String name;
    bool centred;
    std::function<void (float)> moved;
    float value = 0.0f;
};

KeyboardBar::KeyboardBar (AudioHost& h, Song& k)
    : host (h), song (k),
      pitch (std::make_unique<Wheel> ("Pitch", true, [&h] (float v) { h.sendPitchBend (v); })),
      mod (std::make_unique<Wheel> ("Mod", false, [&h] (float v) { h.sendModWheel (v); })),
      keys (std::make_unique<Keys> (h.keyboard, k))
{
    addAndMakeVisible (*pitch);
    addAndMakeVisible (*mod);
    addAndMakeVisible (*keys);
    updateParts();
    startTimerHz (30);
}

void KeyboardBar::updateParts()
{
    std::vector<Param*> ranges;
    for (auto* p : song.current().keysplit.parts()) { ranges.push_back (&p->param ("low")); ranges.push_back (&p->param ("high")); ranges.push_back (&p->param ("noKeyboard")); }
    watcher = std::make_unique<ParamWatcher> (std::move (ranges), [this] { resized(); repaint(); });
    resized();
    repaint();
}

juce::Range<float> KeyboardBar::keySpan (int lowKey, int highKey) const
{
    // As at the height of the black keys, where every key has a place of its own
    const auto x = (float) keys->getX();
    lowKey = juce::jlimit (21, 108, lowKey);
    highKey = juce::jlimit (21, 108, highKey);
    const auto isBlack = [] (int k) { return k >= 21 && k <= 108 && juce::MidiMessage::isMidiNoteBlack (k); };
    return { x + (! isBlack (lowKey) && isBlack (lowKey - 1) ? keys->getRectangleForKey (lowKey - 1).getRight() : keys->getRectangleForKey (lowKey).getX()),
             x + (! isBlack (highKey) && isBlack (highKey + 1) ? keys->getRectangleForKey (highKey + 1).getX() : keys->getRectangleForKey (highKey).getRight()) };
}

int KeyboardBar::keyAt (float x) const
{
    // As at the height of the black keys, so that those can be reached too
    const auto inside = juce::jlimit (0.5f, (float) keys->getWidth() - 0.5f, x - (float) keys->getX());
    auto found = 60;
    for (int note = 21; note <= 108; ++note)
    {
        const auto r = keys->getRectangleForKey (note);
        if (inside < r.getX() || inside >= r.getRight()) continue;
        found = note;
        if (juce::MidiMessage::isMidiNoteBlack (note)) break;
    }
    return found;
}

KeyboardBar::~KeyboardBar() = default;

void KeyboardBar::takeFocus() { if (keys->isShowing()) keys->grabKeyboardFocus(); }

void KeyboardBar::timerCallback()
{
    pitch->show (host.pitchBend);
    mod->show (host.modWheel);
    if (shownSustain != host.sustain) { shownSustain = host.sustain; repaint (pedal); }
}

void KeyboardBar::resized()
{
    auto r = getLocalBounds().reduced (8);
    pitch->setBounds (r.removeFromLeft (40));
    mod->setBounds (r.removeFromLeft (40));
    pedal = r.removeFromLeft (52);
    r.removeFromLeft (6);

    // With several parts, a stripe for each one shows its keys. Of a great many layers only the
    // first few, or there would be no room for the keys themselves.
    rows = song.current().keysplit.rows();
    numRows = rows.size() < 2 ? 0 : juce::jmin (8, 1 + *std::max_element (rows.begin(), rows.end()));
    zones = r.removeFromTop (numRows == 0 ? 0 : numRows * (numRows > 4 ? 4 : 6) + 2);
    keys->setBounds (r);
}

void KeyboardBar::paint (juce::Graphics& g)
{
    g.setColour (theme::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), theme::corner);

    const auto& parts = song.current().keysplit.parts();
    for (size_t i = 0; numRows > 0 && i < juce::jmin (rows.size(), parts.size()); ++i)
    {
        if (rows[i] >= numRows || parts[i]->isDeaf()) continue;
        const auto h = (float) (zones.getHeight() - 2) / (float) numRows;
        const auto s = keySpan (parts[i]->lowKey(), parts[i]->highKey());
        g.setColour (theme::part (Keysplit::colourOf (parts, *parts[i])));
        g.fillRoundedRectangle (s.getStart() + 1.0f, (float) zones.getY() + h * (float) (numRows - 1 - rows[i]), s.getLength() - 2.0f, h - 1.5f, 1.5f);
    }

    auto p = pedal;
    g.setColour (shownSustain ? theme::text : theme::dim);
    g.setFont (theme::label (13.5f));
    g.drawText ("Sustain", p.removeFromBottom (17), juce::Justification::centred);
    const auto lamp = p.toFloat().withSizeKeepingCentre (13.0f, 13.0f);
    g.setColour (shownSustain ? theme::amber : theme::background);
    g.fillEllipse (lamp);
}

} // namespace ek
