#include "SplitView.h"
#include "../core/Keyboards.h"
#include "../effects/Sequencer.h"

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

    std::function<void (int)> onStep; // instead of simply changing it

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.getNumberOfClicks() == 2 && std::abs (e.x - getWidth() / 2) < getWidth() / 6) return param.reset();
        const auto direction = e.x < getWidth() / 3 ? -1 : e.x > getWidth() * 2 / 3 ? 1 : 0;
        if (direction == 0) return;
        if (onStep) onStep (direction);
        else        param.set (param.get() + (float) direction / (float) (param.spec.steps - 1));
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
} // namespace

//==============================================================================
/** The settings of one part. */
class SplitView::Details final : public juce::Component
{
public:
    static constexpr int height = 66;

    Details (SplitView& v, Part& p, juce::Colour c)
        : part (p), colour (c), low (p.param ("low"), "Lowest key"), high (p.param ("high"), "Highest key"),
          octave (p.param ("octave"), "Octave"), semitones (p.param ("semitones"), "Semitones"),
          sequence (p.sound().sequencer()->param ("transpose"), "Transpose sequence"), pedal (p.param ("pedal"), "Pedal", c)
    {
        for (auto* x : std::initializer_list<juce::Component*> { &low, &high, &keys, &from, &octave, &semitones, &sequence, &pedal, &edit, &remove }) addAndMakeVisible (x);
        for (auto* b : { &keys, &from, &edit, &remove }) b->setWantsKeyboardFocus (false);
        from.setTooltip ("Which keyboard and MIDI channel this part plays from");
        from.onClick = [this] { chooseSource(); };
        showSource();
        low.onStep = [&p] (int by) { p.setRange (juce::jmin (p.lowKey() + by, p.highKey()), p.highKey()); };
        high.onStep = [&p] (int by) { p.setRange (p.lowKey(), juce::jmax (p.highKey() + by, p.lowKey())); };
        sequence.onStep = [&p] (int by) { p.sound().sequencer()->transposeBy (by); };
        keys.onClick = [&v] { v.learn (! v.isLearning); };
        edit.onClick = [&v, &p] { if (v.onEdit) v.onEdit (p); };
        remove.onClick = [&v, &p] { if (v.onRemove) v.onRemove (p); };
    }

    Part& part;

    void showLearning (int step) // 0 idle, 1 wants the lowest key, 2 the highest
    {
        keys.setButtonText (step == 0 ? "Set by playing" : step == 1 ? "Play lowest" : "Play highest");
        keys.setColour (juce::TextButton::textColourOffId, step == 0 ? theme::text : colour);
    }
    void allowRemoving (bool b) { remove.setEnabled (b); }

    /** "No keyboard", "Any keyboard", "Keyboard 2", "Channel 10" or "Keyboard 2, ch 10": what it plays from. */
    static juce::String sourceText (const Part& p)
    {
        if (p.isDeaf()) return "No keyboard";
        if (p.keyboard() == 0 && p.channel() == 0) return "Any keyboard";
        if (p.channel() == 0) return "Keyboard " + juce::String (p.keyboard());
        if (p.keyboard() == 0) return "Channel " + juce::String (p.channel());
        return "Keyboard " + juce::String (p.keyboard()) + ", ch " + juce::String (p.channel());
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (theme::panel);
        g.fillRoundedRectangle (r, theme::corner);
        g.setColour (colour);
        g.fillRoundedRectangle (r.removeFromLeft (5.0f), 2.0f);
        g.setColour (theme::text);
        g.setFont (theme::body (18.0f, true));
        g.drawText (part.soundName, 18, 0, (part.isDeaf() ? (sequence.isVisible() ? sequence : static_cast<const juce::Component&> (from)) : low).getX() - 28, getHeight(), juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        const auto button = [&] (juce::Component& c, int w) { c.setBounds (r.removeFromRight (w).removeFromBottom (30)); r.removeFromRight (8); };
        const auto stepper = [&] (juce::Component& c, int w) { c.setBounds (r.removeFromRight (w)); r.removeFromRight (8); };
        button (remove, 82);
        button (edit, 82);
        r.removeFromRight (10);
        if (part.isDeaf()) // it has no keys to set
        {
            button (from, 130);
            stepper (sequence, 140);
            return;
        }
        button (pedal, 84);
        stepper (semitones, 100);
        stepper (octave, 100);
        r.removeFromRight (10);
        button (from, 130);
        button (keys, 124);
        stepper (high, 124);
        stepper (low, 124);
    }

private:
    void showSource()
    {
        from.setButtonText (sourceText (part));
        for (auto* x : std::initializer_list<juce::Component*> { &low, &high, &keys, &octave, &semitones, &pedal }) x->setVisible (! part.isDeaf());
        sequence.setVisible (part.isDeaf() && ! part.sound().sequencer()->forDrums);
        resized();
        repaint();
    }

    void chooseSource()
    {
        auto& keyboard = part.param ("keyboard");
        auto& channel = part.param ("channel");
        juce::PopupMenu keyboardMenu, channelMenu;
        auto& none = part.param ("noKeyboard");
        for (int i = 0; i <= keyboards::count; ++i)
            keyboardMenu.addItem (i == 0 ? "Any keyboard" : "Keyboard " + juce::String (i), true, ! part.isDeaf() && part.keyboard() == i,
                               [&keyboard, &none, i] { none.set (0.0f); keyboard.set ((float) i / (float) keyboards::count); });
        keyboardMenu.addSeparator();
        keyboardMenu.addItem ("No keyboard, only its sequencer", true, part.isDeaf(), [&keyboard, &none] { keyboard.set (0.0f); none.set (1.0f); });
        for (int i = 0; i <= 16; ++i)
            channelMenu.addItem (i == 0 ? "Any channel" : "Channel " + juce::String (i), true, part.channel() == i,
                              [&channel, i] { channel.set ((float) i / 16.0f); });
        juce::PopupMenu m;
        m.addSectionHeader ("Plays from");
        m.addSubMenu ("Keyboard: " + (part.isDeaf() ? juce::String ("None") : keyboard.text()), keyboardMenu);
        m.addSubMenu ("MIDI channel: " + channel.text(), channelMenu, ! part.isDeaf());
        m.addSeparator();
        m.addItem ("Keyboard numbers are set in Audio settings", false, false, [] {});
        juce::Component::SafePointer<Details> self (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (from), [self] (int) { if (self != nullptr) self->showSource(); });
    }

    juce::Colour colour;
    Stepper low, high, octave, semitones, sequence;
    Switch pedal;
    juce::TextButton keys { "Set by playing" }, from, edit { "Sound" }, remove { "Remove" };
    ParamWatcher sourceWatcher { { &part.param ("keyboard"), &part.param ("channel"), &part.param ("noKeyboard") }, [this] { showSource(); } };
};

//==============================================================================
/** A bar for every part. The first row is the one next to the keys. */
class SplitView::Map final : public juce::Component
{
public:
    explicit Map (SplitView& v) : view (v)
    {
        setComponentID ("key map");
        setTitle ("Key ranges");
    }

    bool shows (const std::vector<Part*>& p) const { return p == parts; }

    void show (const std::vector<Part*>& p)
    {
        parts = p;
        const auto& all = view.song.current().keysplit.parts();
        colours.clear();
        for (auto* x : parts) colours.push_back (Keysplit::colourOf (all, *x));
        held = nullptr;
        std::vector<Param*> watched;
        for (auto* x : parts) for (auto* id : { "low", "high", "mute", "noKeyboard" }) watched.push_back (&x->param (id));
        watcher = std::make_unique<ParamWatcher> (std::move (watched), [this] { if (held == nullptr) arrange(); repaint(); });
        arrange();
    }

    void arrange()
    {
        std::vector<juce::Range<int>> keys;
        for (auto* p : parts) keys.push_back (p->isDeaf() ? juce::Range<int>() : juce::Range<int> (p->lowKey(), p->highKey() + 1));
        rows = Keysplit::rowsFor (keys);
        numRows = rows.empty() ? 1 : 1 + *std::max_element (rows.begin(), rows.end());
        const auto space = view.view.getHeight();
        if (space <= 0) return;
        rowHeight = juce::jlimit (26, 44, space / numRows);
        const auto wasAtKeys = view.view.getViewPositionY() >= getHeight() - space;
        setSize (view.getWidth(), juce::jmax (space, numRows * rowHeight));
        if (wasAtKeys) view.view.setViewPosition (0, getHeight() - space);
        repaint();
    }

    void bringIntoView (const Part* p)
    {
        for (size_t i = 0; i < parts.size(); ++i)
        {
            if (parts[i] != p || p->isDeaf()) continue;
            const auto r = bar (i).getSmallestIntegerContainer();
            const auto from = view.view.getViewPositionY(), space = view.view.getViewHeight();
            if (r.getY() < from)                    view.view.setViewPosition (0, r.getY());
            else if (r.getBottom() > from + space)  view.view.setViewPosition (0, r.getBottom() - space);
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::panel);
        const auto all = view.keys.span (21, 108);
        g.fillRoundedRectangle ({ all.getStart(), 0.0f, all.getLength(), (float) getHeight() }, theme::corner);
        g.setColour (theme::line.withAlpha (0.6f));
        for (int c = 24; c <= 108; c += 12) g.drawVerticalLine ((int) view.keys.span (c, c).getStart(), 0.0f, (float) getHeight());

        if (const auto deep = view.song.current().keysplit.deepestLayer(); deep > 16)
        {
            g.setColour (theme::danger);
            g.setFont (theme::label (15.0f, true));
            g.drawText ("One key plays " + juce::String (deep) + " sounds at once, which may be too much for this computer",
                        (int) all.getStart() + 12, view.view.getViewPositionY() + 6, (int) all.getLength() - 24, 20, juce::Justification::topRight);
        }

        if (parts.empty())
        {
            const auto& everyPart = view.song.current().keysplit.parts();
            const auto any = std::count_if (everyPart.begin(), everyPart.end(), [] (auto* p) { return p->keyboard() == 0 && ! p->isDeaf(); });
            g.setColour (theme::dim);
            g.setFont (theme::body (16.0f));
            auto text = "No sound plays from Keyboard " + juce::String (view.keyboard) + " alone. + Add sound adds one for it, or a sound's From button moves it here.";
            if (any > 0) text << "\n" << (any == 1 ? "One sound plays" : juce::String (any) + " sounds play") << " from every keyboard: see All keyboards.";
            g.drawFittedText (text, juce::Rectangle<int> ((int) all.getStart(), 0, (int) all.getLength(), getHeight()).reduced (24, 8),
                              juce::Justification::centred, 3);
            return;
        }

        if (std::all_of (parts.begin(), parts.end(), [] (auto* p) { return p->isDeaf(); }))
        {
            g.setColour (theme::dim);
            g.setFont (theme::body (16.0f));
            g.drawFittedText ("Nothing here plays from a keyboard, only from its sequencer. The button above that says No keyboard changes that.",
                              juce::Rectangle<int> ((int) all.getStart(), 0, (int) all.getLength(), getHeight()).reduced (24, 8), juce::Justification::centred, 3);
            return;
        }

        std::vector<int> inRow ((size_t) numRows);
        for (size_t i = 0; i < parts.size(); ++i) if (! parts[i]->isDeaf()) ++inRow[(size_t) rows[i]];
        for (size_t i = 0; i < parts.size(); ++i)
        {
            const auto& p = *parts[i];
            if (p.isDeaf()) continue;
            const auto r = bar (i);
            if (! g.getClipBounds().toFloat().intersects (r.withX (0.0f).withWidth ((float) getWidth()))) continue;
            const auto chosen = view.selected == &p, over = hovered == (int) i;
            const auto isAlone = inRow[(size_t) rows[i]] == 1;
            if (isAlone)
            {
                g.setColour (chosen ? theme::text : theme::dim);
                g.setFont (theme::body (14.5f, chosen));
                g.drawText (p.soundName, 10, (int) r.getY(), (int) all.getStart() - 18, (int) r.getHeight(), juce::Justification::centredLeft);
            }

            g.setColour (theme::part (colours[i]).withAlpha (p.param ("mute").isOn() ? 0.25f : chosen || over ? 0.95f : 0.75f));
            g.fillRoundedRectangle (r, 5.0f);
            if (chosen)
            {
                g.setColour (theme::text);
                g.drawRoundedRectangle (r.reduced (1.0f), 4.5f, 2.0f);
            }
            if (r.getWidth() < 30.0f) continue;
            g.setColour (theme::background.withAlpha (0.45f));
            for (auto x : { r.getX() + 5.0f, r.getRight() - 7.0f })
                g.fillRoundedRectangle (x, r.getCentreY() - r.getHeight() * 0.28f, 2.0f, r.getHeight() * 0.56f, 1.0f);

            g.setColour (theme::background);
            g.setFont (theme::label (14.5f, true));
            auto text = r.reduced (12.0f, 0.0f);
            if (text.getWidth() > 60.0f)
            {
                g.drawText (p.param ("low").text(), text.removeFromLeft (46.0f), juce::Justification::centredLeft);
                if (text.getWidth() > 40.0f) g.drawText (p.param ("high").text(), text.removeFromRight (46.0f), juce::Justification::centredRight);
            }
            if (! isAlone && text.getWidth() > 50.0f) g.drawText (p.soundName, text, juce::Justification::centred);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto [i, grip] = find (e.position);
        if (hovered != i) { hovered = i; repaint(); }
        setMouseCursor (i < 0 ? juce::MouseCursor::NormalCursor : grip == Grip::middle ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::LeftRightResizeCursor);
    }
    void mouseExit (const juce::MouseEvent&) override { hovered = -1; repaint(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto [i, g] = find (e.position);
        setViewportIgnoreDragFlag (i >= 0); // a finger beside the bars scrolls
        if (i < 0) return;
        auto* p = parts[(size_t) i];
        if (view.onSelect) view.onSelect (*p);
        held = p;
        grip = g;
        startLow = p->lowKey();
        startHigh = p->highKey();
        startKey = view.keys.keyAt (e.position.x);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (held == nullptr) return;
        const auto key = view.keys.keyAt (e.position.x);
        // The outermost keys stand for everything beyond them, as some controllers go further
        const auto open = [] (int k) { return k <= 21 ? 0 : k >= 108 ? 127 : k; };
        if (grip == Grip::low)       held->setRange (juce::jmin (open (key), startHigh), startHigh);
        else if (grip == Grip::high) held->setRange (startLow, juce::jmax (open (key), startLow));
        else
        {
            const auto by = juce::jlimit (-startLow, 127 - startHigh, key - startKey);
            held->setRange (startLow + by, startHigh + by);
        }
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (held == nullptr) return;
        const auto* p = held;
        held = nullptr; // only now may it move to another row
        arrange();
        bringIntoView (p);
    }

private:
    enum class Grip { low, high, middle };

    juce::Rectangle<float> bar (size_t i) const
    {
        const auto s = view.keys.span (parts[i]->lowKey(), parts[i]->highKey());
        return { s.getStart() + 0.5f, (float) (getHeight() - (rows[i] + 1) * rowHeight) + 2.0f, juce::jmax (6.0f, s.getLength() - 1.0f), (float) rowHeight - 4.0f };
    }

    /** The bar there, or the nearest within a finger's reach, and what part of it. */
    std::pair<int, Grip> find (juce::Point<float> at) const
    {
        int best = -1;
        auto nearest = 16.0f;
        for (size_t i = 0; i < parts.size(); ++i)
        {
            if (parts[i]->isDeaf()) continue;
            const auto r = bar (i);
            if (at.y < r.getY() - 2.0f || at.y >= r.getBottom() + 2.0f) continue;
            const auto away = juce::jmax (r.getX() - at.x, at.x - r.getRight(), 0.0f);
            if (away < nearest || (away == nearest && parts[i] == view.selected)) { best = (int) i; nearest = away; }
        }
        if (best < 0) return { -1, Grip::middle };
        const auto r = bar ((size_t) best);
        const auto reach = juce::jmin (22.0f, r.getWidth() * 0.3f); // wide enough for a finger
        return { best, at.x < r.getX() + reach ? Grip::low : at.x > r.getRight() - reach ? Grip::high : Grip::middle };
    }

    SplitView& view;
    std::vector<Part*> parts;
    std::vector<int> rows, colours;
    int numRows = 1, rowHeight = 40, hovered = -1;
    std::unique_ptr<ParamWatcher> watcher;
    Part* held = nullptr;
    Grip grip = Grip::middle;
    int startLow = 0, startHigh = 127, startKey = 60;
};

//==============================================================================
SplitView::SplitView (Song& k, AudioHost& h, KeyMap m) : song (k), host (h), keys (std::move (m)), map (std::make_unique<Map> (*this))
{
    view.setViewedComponent (map.get(), false);
    view.setScrollBarsShown (true, false);
    view.setScrollBarThickness (8);
    view.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::nonHover);
    view.setWantsKeyboardFocus (false);
    addAndMakeVisible (view);
    numberKeyboards.setWantsKeyboardFocus (false);
    numberKeyboards.setTooltip ("Which keyboard is Keyboard 1, 2 and so on");
    numberKeyboards.onClick = [this] { KeyboardNumbers::open (host, getTopLevelComponent(), [this] { updateStrip(); }); };
    addChildComponent (numberKeyboards);
    updateStrip();
    startTimerHz (30);
}

std::vector<Part*> SplitView::partsShown() const
{
    std::vector<Part*> shown;
    for (auto* p : song.current().keysplit.parts()) if (keyboard == 0 || p->keyboard() == keyboard) shown.push_back (p);
    return shown;
}

void SplitView::showKeyboard (int k)
{
    if (k == keyboard) return;
    keyboard = k;
    if (onShowKeyboard) onShowKeyboard (k); // which may choose one of its parts
    auto* s = selected;
    selected = nullptr; // shown again, in its place or not at all
    update (s);
}

void SplitView::updateStrip()
{
    // Every keyboard that has a number, and any number a part plays from
    juce::StringArray names;
    const auto numbered = host.keyboardNumbers();
    auto last = host.isPlugin() ? 0 : numbered.size();
    for (auto* p : song.current().keysplit.parts()) last = juce::jmax (last, p->keyboard());
    last = juce::jmax (last, keyboard);
    if (last >= 2 || (last == 1 && keyboard != 0))
    {
        names.add ("All keyboards");
        for (int i = 1; i <= last; ++i)
        {
            auto name = numbered[i - 1].upToFirstOccurrenceOf (" MIDI", false, false).trim();
            names.add (juce::String (i) + (name.isEmpty() ? "  Keyboard " + juce::String (i) : "  " + name));
        }
    }
    if (names != stripNames)
    {
        const auto hadStrip = hasStrip();
        stripNames = names;
        strip.clear();
        for (int i = 0; i < names.size(); ++i)
        {
            auto* b = strip.add (new juce::TextButton (names[i]));
            b->setWantsKeyboardFocus (false);
            b->setClickingTogglesState (false);
            b->setColour (juce::TextButton::buttonOnColourId, theme::amber.withAlpha (0.7f));
            b->setTooltip (i == 0 ? "Every sound" : "The sounds that play from this keyboard alone");
            b->onClick = [this, i] { showKeyboard (i); };
            addAndMakeVisible (b);
        }
        numberKeyboards.setVisible (hasStrip() && ! host.isPlugin());
        if (hadStrip != hasStrip() || hasStrip()) resized();
    }
    for (int i = 0; i < strip.size(); ++i) strip[i]->setToggleState (i == keyboard, juce::dontSendNotification);
}
SplitView::~SplitView() = default;

void SplitView::update (Part* s)
{
    updateStrip();
    const auto& parts = song.current().keysplit.parts();
    const auto shown = partsShown();
    const auto isOther = selected != s || ! map->shows (shown);
    selected = s;
    if (! map->shows (shown)) map->show (shown);
    if (isOther)
    {
        details.reset();
        const auto inView = std::find (shown.begin(), shown.end(), s) != shown.end();
        for (size_t i = 0; i < parts.size(); ++i)
            if (parts[i] == s && inView) details = std::make_unique<Details> (*this, *s, theme::part (Keysplit::colourOf (parts, *s)));
        if (details != nullptr) addAndMakeVisible (*details);
        learn (false);
        resized();
        map->bringIntoView (s);
    }
    if (details != nullptr) { details->allowRemoving (parts.size() > 1); details->repaint(); }
    map->repaint();
}

void SplitView::learn (bool b)
{
    isLearning = b;
    learnedFirst = -1;
    if (b) host.lastNote = -1;
    if (details != nullptr) details->showLearning (b ? 1 : 0);
}

void SplitView::timerCallback()
{
    if (++stripTicks % 30 == 0) updateStrip(); // keyboards plugged in, or parts moved to one
    if (stripTicks % 30 == 0 && ! map->shows (partsShown())) update (selected);
    if (isLearning && ! isVisible()) learn (false);
    if (! isLearning || details == nullptr) return;
    const auto note = host.lastNote.exchange (-1);
    if (note < 0) return;
    if (learnedFirst < 0)
    {
        learnedFirst = note;
        details->showLearning (2);
        return;
    }
    details->part.setRange (learnedFirst, note);
    learn (false);
}

void SplitView::resized()
{
    auto r = getLocalBounds();
    if (hasStrip())
    {
        auto row = r.removeFromTop (32).reduced (0, 2);
        numberKeyboards.setBounds (row.removeFromRight (160));
        row.removeFromRight (8);
        for (auto* b : strip)
        {
            const auto w = juce::jmin (220, juce::jmax (120, b->getBestWidthForHeight (row.getHeight())));
            b->setBounds (row.removeFromLeft (w));
            row.removeFromLeft (4);
        }
        r.removeFromTop (6);
    }
    const auto top = r.removeFromTop (Details::height);
    if (details != nullptr) details->setBounds (top);
    r.removeFromTop (8);
    view.setBounds (r);
    map->arrange();
}

} // namespace ek
