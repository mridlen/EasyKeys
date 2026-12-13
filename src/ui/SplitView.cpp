#include "SplitView.h"

namespace ek
{
namespace
{
/** Minus, value, plus. */
class Stepper final : public juce::Component
{
public:
    Stepper (Param& p, juce::String n) : param (p), name (std::move (n)), watcher ({ &p }, [this] { repaint(); })
    {
        setTitle (p.spec.name);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.getNumberOfClicks() == 2 && std::abs (e.x - getWidth() / 2) < getWidth() / 6) return param.reset();
        const auto direction = e.x < getWidth() / 3 ? -1 : e.x > getWidth() * 2 / 3 ? 1 : 0;
        param.set (param.get() + (float) direction / (float) (param.spec.steps - 1));
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        g.setFont (theme::label (13.5f));
        g.setColour (theme::dim);
        g.drawText (name, r.removeFromTop (15), juce::Justification::centred);
        g.setColour (theme::raised);
        g.fillRoundedRectangle (r.toFloat(), theme::corner);
        g.setColour (theme::text);
        g.setFont (theme::label (16.0f, true));
        const auto third = r.getWidth() / 3;
        g.drawText ("-", r.removeFromLeft (third), juce::Justification::centred);
        g.drawText ("+", r.removeFromRight (third), juce::Justification::centred);
        g.drawText (param.text(), r, juce::Justification::centred);
    }

private:
    Param& param;
    juce::String name;
    ParamWatcher watcher;
};

/** Level fader with the part's meter inside its track. */
class Fader final : public juce::Slider
{
public:
    Fader (Param& p, juce::Colour c)
        : Slider (LinearVertical, NoTextBox), param (p), accent (c),
          watcher ({ &p }, [this] { setValue (param.get(), juce::dontSendNotification); repaint(); })
    {
        setRange (0.0, 1.0);
        setValue (p.get(), juce::dontSendNotification);
        setDoubleClickReturnValue (true, p.spec.defaultValue);
        setWantsKeyboardFocus (false);
        setTitle (p.spec.name);
        textFromValueFunction = [this] (double v) { return param.spec.toText ((float) v); };
        onValueChange = [this] { param.set ((float) getValue()); };
    }

    void showLevel (float peak)
    {
        const auto now = juce::jmax ((juce::Decibels::gainToDecibels (peak, -60.0f) + 60.0f) / 60.0f, level - 0.03f, 0.0f);
        if (now != level) { level = now; repaint(); }
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setFont (theme::label (13.5f));
        g.setColour (theme::dim);
        g.drawText (param.text(), r.removeFromBottom (17.0f), juce::Justification::centred);

        const auto track = r.withSizeKeepingCentre (8.0f, r.getHeight() - 14.0f);
        g.setColour (theme::background);
        g.fillRoundedRectangle (track, 4.0f);
        g.setColour (accent);
        g.fillRoundedRectangle (track.withTop (track.getBottom() - track.getHeight() * juce::jmin (1.0f, level)), 4.0f);

        const auto y = (float) getPositionOfValue (getValue());
        const auto grip = juce::Rectangle<float> (34.0f, 16.0f).withCentre ({ track.getCentreX(), juce::jlimit (track.getY(), track.getBottom(), y) });
        g.setColour (theme::line.brighter (isMouseOverOrDragging() ? 0.3f : 0.15f));
        g.fillRoundedRectangle (grip, 3.5f);
        g.setColour (theme::text);
        g.fillRect (grip.withSizeKeepingCentre (24.0f, 2.0f));
    }

private:
    Param& param;
    juce::Colour accent;
    ParamWatcher watcher;
    float level = 0.0f;
};
} // namespace

//==============================================================================
class SplitView::Lane final : public juce::Component
{
public:
    Lane (SplitView& v, Part& p, juce::Colour c)
        : part (p), view (v), colour (c),
          watcher ({ &p.param ("low"), &p.param ("high"), &p.param ("mute") }, [this] { repaint(); })
    {
        setRepaintsOnMouseActivity (true);
        setTitle (p.soundName + " key range");
    }

    Part& part;

    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::dim);
        g.setFont (theme::body (14.5f, view.selected == &part));
        g.drawText (part.soundName, 10, 0, (int) view.keys.span (21, 21).getStart() - 18, getHeight(), juce::Justification::centredLeft);

        const auto r = bar();
        g.setColour (colour.withAlpha (part.param ("mute").isOn() ? 0.25f : isMouseOver() ? 0.95f : 0.8f));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (theme::background.withAlpha (0.45f));
        for (auto x : { r.getX() + 5.0f, r.getRight() - 7.0f })
            g.fillRoundedRectangle (x, r.getCentreY() - r.getHeight() * 0.28f, 2.0f, r.getHeight() * 0.56f, 1.0f);

        g.setColour (theme::background);
        g.setFont (theme::label (14.5f, true));
        const auto text = r.reduced (12.0f, 0.0f);
        if (r.getWidth() > 70.0f)
        {
            g.drawText (part.param ("low").text(), text, juce::Justification::centredLeft);
            g.drawText (part.param ("high").text(), text, juce::Justification::centredRight);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (gripAt (e.position.x) == Grip::middle ? juce::MouseCursor::DraggingHandCursor
                                                             : juce::MouseCursor::LeftRightResizeCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (view.onSelect) view.onSelect (part);
        grip = gripAt (e.position.x);
        startLow = part.lowKey();
        startHigh = part.highKey();
        startKey = view.keys.keyAt (e.position.x);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto key = view.keys.keyAt (e.position.x);
        // The outermost keys stand for everything beyond them, as some controllers go further
        const auto open = [] (int k) { return k <= 21 ? 0 : k >= 108 ? 127 : k; };
        if (grip == Grip::low)       part.setRange (juce::jmin (open (key), startHigh), startHigh);
        else if (grip == Grip::high) part.setRange (startLow, juce::jmax (open (key), startLow));
        else if (grip == Grip::middle)
        {
            const auto by = juce::jlimit (-startLow, 127 - startHigh, key - startKey);
            part.setRange (startLow + by, startHigh + by);
        }
    }

private:
    enum class Grip { none, low, high, middle };

    juce::Rectangle<float> bar() const
    {
        const auto s = view.keys.span (part.lowKey(), part.highKey());
        return { s.getStart(), 2.0f, juce::jmax (6.0f, s.getLength()), (float) getHeight() - 4.0f };
    }

    Grip gripAt (float x) const
    {
        const auto r = bar();
        if (x < r.getX() - 16.0f || x > r.getRight() + 16.0f) return Grip::none;
        const auto reach = juce::jmin (22.0f, r.getWidth() * 0.3f); // wide enough for a finger
        return x < r.getX() + reach ? Grip::low : x > r.getRight() - reach ? Grip::high : Grip::middle;
    }

    SplitView& view;
    juce::Colour colour;
    ParamWatcher watcher;
    Grip grip = Grip::none;
    int startLow = 0, startHigh = 127, startKey = 60;
};

//==============================================================================
class SplitView::Strip final : public juce::Component
{
public:
    Strip (SplitView& v, Part& p, juce::Colour c)
        : part (p), view (v), colour (c), fader (p.param ("level"), c), pan (p.param ("pan"), "Pan", c),
          octave (p.param ("octave"), "Octave"), semitones (p.param ("semitones"), "Semitones"),
          mute (p.param ("mute"), "Mute", theme::danger), solo (p.param ("solo"), "Solo", c),
          pedal (p.param ("pedal"), "Pedal", c)
    {
        for (auto* x : std::initializer_list<juce::Component*> { &fader, &pan, &octave, &semitones, &mute, &solo, &pedal, &keys, &edit, &remove })
            addAndMakeVisible (x);
        for (auto* b : { &keys, &edit, &remove }) b->setWantsKeyboardFocus (false);
        keys.onClick = [this] { view.learn (view.learning == &part ? nullptr : &part); };
        edit.onClick = [this] { if (view.onEdit) view.onEdit (part); };
        remove.onClick = [this] { if (view.onRemove) view.onRemove (part); };
        remove.setTitle ("Remove " + p.soundName);
        remove.setVisible (v.song.current().keysplit.parts().size() > 1);
    }

    Part& part;
    Fader& levelFader() { return fader; }

    void showLearning (int step) // 0 idle, 1 wants the lowest key, 2 the highest
    {
        keys.setButtonText (step == 0 ? "Set keys" : step == 1 ? "Play lowest" : "Play highest");
        keys.setColour (juce::TextButton::textColourOffId, step == 0 ? theme::text : colour);
    }

    void mouseDown (const juce::MouseEvent&) override { if (view.onSelect) view.onSelect (part); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (theme::panel);
        g.fillRoundedRectangle (r, theme::corner);
        g.setColour (colour);
        g.fillRoundedRectangle (r.withHeight (4.0f), 2.0f);
        if (view.selected == &part) g.drawRoundedRectangle (r.reduced (1.0f), theme::corner, 1.6f);
        g.setColour (theme::text);
        g.setFont (theme::body (15.0f, true));
        g.drawText (part.soundName, 10, 8, getWidth() - (remove.isVisible() ? 42 : 18), 26, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (26);
        remove.setBounds (top.removeFromRight (26));
        r.removeFromTop (4);
        auto row = r.removeFromBottom (30);
        edit.setBounds (row.removeFromLeft (row.getWidth() / 2 - 2));
        keys.setBounds (row.withTrimmedLeft (4));
        r.removeFromBottom (5);
        row = r.removeFromBottom (30);
        const auto w = row.getWidth() / 3;
        mute.setBounds (row.removeFromLeft (w).withTrimmedRight (3));
        solo.setBounds (row.removeFromLeft (w).withTrimmedRight (3));
        pedal.setBounds (row);
        r.removeFromBottom (6);
        fader.setBounds (r.removeFromLeft (juce::jmin (64, r.getWidth() * 2 / 5)));
        r.removeFromLeft (4);
        r = r.withSizeKeepingCentre (r.getWidth(), juce::jmin (r.getHeight(), 176));
        pan.setBounds (r.removeFromTop (Knob::height));
        r.removeFromTop (4);
        octave.setBounds (r.removeFromTop (44));
        r.removeFromTop (6);
        semitones.setBounds (r.removeFromTop (44));
    }

private:
    SplitView& view;
    juce::Colour colour;
    Fader fader;
    Knob pan;
    Stepper octave, semitones;
    Switch mute, solo, pedal;
    juce::TextButton keys { "Set keys" }, edit { "Sound" }, remove { "x" };
};

//==============================================================================
SplitView::SplitView (Song& k, AudioHost& h, KeyMap m) : song (k), host (h), keys (std::move (m)) { startTimerHz (30); }
SplitView::~SplitView() = default;

void SplitView::update (Part* s)
{
    const auto& parts = song.current().keysplit.parts();
    auto same = strips.size() == parts.size();
    for (size_t i = 0; same && i < parts.size(); ++i) same = &strips[i]->part == parts[i];

    selected = s;
    if (! same)
    {
        learn (nullptr);
        lanes.clear();
        strips.clear();
        for (size_t i = 0; i < parts.size(); ++i)
        {
            lanes.push_back (std::make_unique<Lane> (*this, *parts[i], theme::part ((int) i)));
            strips.push_back (std::make_unique<Strip> (*this, *parts[i], theme::part ((int) i)));
            addAndMakeVisible (*lanes.back());
            addAndMakeVisible (*strips.back());
        }
        resized();
    }
    for (auto& l : lanes) l->repaint();
    for (auto& x : strips) x->repaint();
}

void SplitView::learn (Part* p)
{
    learning = p;
    learnedFirst = -1;
    host.lastNote = -1;
    for (auto& s : strips) s->showLearning (&s->part == p ? 1 : 0);
}

void SplitView::timerCallback()
{
    for (auto& s : strips) s->levelFader().showLevel (s->part.takePeak());

    if (learning == nullptr) return;
    const auto note = host.lastNote.exchange (-1);
    if (note < 0) return;
    if (learnedFirst < 0)
    {
        learnedFirst = note;
        for (auto& s : strips) if (&s->part == learning) s->showLearning (2);
        return;
    }
    learning->setRange (learnedFirst, note);
    learn (nullptr);
}

void SplitView::resized()
{
    if (lanes.empty()) return;
    auto r = getLocalBounds();
    const auto n = (int) lanes.size();
    const auto laneHeight = juce::jlimit (22, 40, 200 / n);
    auto area = r.removeFromBottom (laneHeight * n);
    for (auto& l : lanes) l->setBounds (area.removeFromTop (laneHeight));
    r.removeFromBottom (10);

    r = r.withTop (juce::jmax (r.getY(), r.getBottom() - 400));
    const auto w = juce::jmin (190, r.getWidth() / n);
    for (auto& s : strips) s->setBounds (r.removeFromLeft (w).withTrimmedRight (8));
}

void SplitView::paint (juce::Graphics& g)
{
    if (lanes.empty()) return;
    const auto top = (float) lanes.front()->getY(), bottom = (float) getHeight();
    g.setColour (theme::panel);
    const auto all = keys.span (21, 108);
    g.fillRoundedRectangle ({ all.getStart(), top, all.getLength(), bottom - top }, theme::corner);
    g.setColour (theme::line.withAlpha (0.6f));
    for (int c = 24; c <= 108; c += 12)
        g.drawVerticalLine ((int) keys.span (c, c).getStart(), top, bottom);
}

} // namespace ek
