#include "Controls.h"

namespace ek
{

ParamWatcher::ParamWatcher (std::vector<Param*> p, std::function<void()> f) : params (std::move (p)), changed (std::move (f))
{
    for (auto* x : params) x->addListener (this);
}

ParamWatcher::~ParamWatcher()
{
    for (auto* x : params) x->removeListener (this);
    cancelPendingUpdate();
}

static int textWidth (const juce::Font& f, const juce::String& s)
{
    return (int) std::ceil (juce::GlyphArrangement::getStringWidth (f, s));
}

static std::vector<Param*> withCallers (Param& p)
{
    auto all = p.spec.callers;
    all.push_back (&p);
    return all;
}

//==============================================================================
Knob::Knob (Param& p, juce::String n, juce::Colour c)
    : ParamSlider (RotaryVerticalDrag, NoTextBox), param (p), name (std::move (n)), accent (c),
      watcher (withCallers (p), [this] { setValue (param.get(), juce::dontSendNotification); repaint(); })
{
    const auto steps = p.spec.steps;
    setRange (0.0, 1.0, steps > 1 ? 1.0 / (steps - 1) : 0.0);
    setValue (p.get(), juce::dontSendNotification);
    setDoubleClickReturnValue (true, p.spec.defaultValue);
    setMouseDragSensitivity (190);
    setWantsKeyboardFocus (false);
    setTitle (p.spec.name);
    textFromValueFunction = [this] (double v) { return param.spec.toText ((float) v); };
    onValueChange = [this] { param.set ((float) getValue()); };
}

void Knob::paint (juce::Graphics& g)
{
    const auto v = (float) getValue();
    const auto touched = isMouseOverOrDragging();
    auto area = getLocalBounds().toFloat();
    const auto textArea = area.removeFromBottom (20.0f);
    const auto size = juce::jmin (area.getWidth(), area.getHeight()) - 6.0f;
    const auto dial = area.withSizeKeepingCentre (size, size);
    const auto centre = dial.getCentre();
    const auto radius = size * 0.5f;

    constexpr auto from = -0.76f * juce::MathConstants<float>::pi, to = -from;
    const auto angle = from + v * (to - from);
    const auto origin = param.spec.bipolar ? 0.0f : from;

    const auto arc = [&] (float a, float b, juce::Colour c)
    {
        juce::Path p;
        p.addCentredArc (centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f, juce::jmin (a, b), juce::jmax (a, b), true);
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (3.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    arc (from, to, theme::background);
    if (std::abs (angle - origin) > 0.02f)
        arc (origin, angle, accent);

    if (const auto at = strayController (param); at >= 0.0f)
    {
        g.setColour (theme::amber);
        g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (centre.getPointOnCircumference (radius - 2.0f, from + at * (to - from))));
    }

    const auto cap = dial.reduced (7.5f);
    g.setGradientFill ({ theme::line.brighter (touched ? 0.22f : 0.08f), cap.getCentreX(), cap.getY(),
                         theme::raised.darker (0.1f), cap.getCentreX(), cap.getBottom(), false });
    g.fillEllipse (cap);

    const auto capRadius = cap.getWidth() * 0.5f;
    g.setColour (theme::text);
    g.drawLine ({ centre.getPointOnCircumference (capRadius * 0.4f, angle),
                  centre.getPointOnCircumference (capRadius - 2.5f, angle) }, 2.6f);

    g.setFont (theme::label (14.5f, touched));
    g.setColour (touched ? accent : theme::dim);
    g.drawFittedText (touched ? param.text() : param.spec.calledNow ? param.spec.calledNow() : name, textArea.toNearestInt(), juce::Justification::centred, 1, 0.8f);
}

//==============================================================================
Switch::Switch (Param& p, juce::String n, juce::Colour c)
    : Button (n), param (p), accent (c), watcher ({ &p }, [this] { repaint(); })
{
    setButtonText (n);
    setTitle (p.spec.name);
    setWantsKeyboardFocus (false);
}

int Switch::idealWidth() const { return textWidth (theme::label (14.5f), getButtonText()) + 32; }

void Switch::clicked()
{
    const auto last = juce::jmax (1, param.spec.steps - 1);
    const auto current = juce::roundToInt (param.get() * (float) last);
    param.beginChangeGesture();
    param.set ((float) ((current + 1) % (last + 1)) / (float) last);
    param.endChangeGesture();
}

void Switch::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto threeWay = param.spec.steps == 3;
    const auto on = threeWay ? param.get() >= 0.25f : param.isOn();
    const auto inverted = threeWay && param.get() >= 0.75f;

    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (down ? theme::line : over ? theme::raised.brighter (0.12f) : theme::raised);
    g.fillRoundedRectangle (r, theme::corner);

    const auto lamp = r.removeFromLeft (22.0f).withSizeKeepingCentre (9.0f, 9.0f).translated (2.0f, 0.0f);
    if (inverted) // a hollow lamp with a minus, so the state doesn't depend on colour
    {
        g.setColour (accent);
        g.drawEllipse (lamp, 1.6f);
        g.fillRect (lamp.withSizeKeepingCentre (4.0f, 1.6f));
    }
    else
    {
        g.setColour (on ? accent : theme::background);
        g.fillEllipse (lamp);
        if (on) { g.setColour (accent.withAlpha (0.25f)); g.fillEllipse (lamp.expanded (3.0f)); }
    }

    g.setFont (theme::label (14.5f));
    g.setColour (on ? theme::text : theme::dim);
    g.drawFittedText (getButtonText(), r.withTrimmedRight (3.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
}

//==============================================================================
/** Shows the brief name of what is chosen, and the whole names to choose from. */
class BriefMenu final : public juce::ComboBox
{
public:
    explicit BriefMenu (juce::StringArray w) : whole (std::move (w)) {}

    void showPopup() override
    {
        juce::PopupMenu m;
        m.setLookAndFeel (&getLookAndFeel());
        for (int i = 0; i < whole.size(); ++i) m.addItem (i + 1, whole[i], true, i + 1 == getSelectedId());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withItemThatMustBeVisible (getSelectedId()).withMinimumWidth (getWidth()),
                         [box = juce::Component::SafePointer<BriefMenu> (this)] (int chosen)
        {
            if (box == nullptr) return;
            box->hidePopup(); // it isn't open any more, as far as the box knows
            if (chosen > 0) box->setSelectedId (chosen);
        });
    }

private:
    const juce::StringArray whole;
};

/** For a choice of very many: a part of the menu for each group, with a few words about each. */
class GroupedMenu final : public juce::ComboBox
{
public:
    explicit GroupedMenu (const Param& p) : param (p) {}

    void showPopup() override
    {
        const auto& s = param.spec;
        juce::PopupMenu m;
        m.setLookAndFeel (&getLookAndFeel());
        for (size_t g = 0; g < s.groups.size(); ++g)
        {
            juce::PopupMenu part;
            const auto end = g + 1 < s.groups.size() ? s.groups[g + 1].first : s.steps;
            for (int i = s.groups[g].first; i < end; ++i)
            {
                juce::PopupMenu::Item item (getItemText (i));
                item.itemID = i + 1;
                item.isTicked = i + 1 == getSelectedId();
                item.shortcutKeyDescription = s.about[i];
                part.addItem (item);
            }
            const auto isHere = getSelectedId() > s.groups[g].first && getSelectedId() <= end;
            m.addSubMenu (s.groups[g].name, part, true, nullptr, isHere);
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (getWidth()),
                         [box = juce::Component::SafePointer<GroupedMenu> (this)] (int chosen)
        {
            if (box == nullptr) return;
            box->hidePopup();
            if (chosen > 0) box->setSelectedId (chosen);
        });
    }

private:
    const Param& param;
};

Selector::Selector (Param& p, juce::String n, juce::Colour c, const juce::StringArray& brief)
    : param (p), name (std::move (n)), accent (c),
      watcher ({ &p }, [this]
      {
          if (menu) menu->setSelectedId (param.choiceIndex() + 1, juce::dontSendNotification);
          repaint();
      })
{
    setTitle (p.spec.name);
    if (p.spec.steps > 4 || ! brief.isEmpty())
    {
        juce::StringArray whole;
        for (int i = 0; i < p.spec.steps; ++i) whole.add (p.spec.toText (valueAt (i)));
        jassert (brief.isEmpty() || brief.size() == whole.size());
        if (! p.spec.groups.empty()) menu = std::make_unique<GroupedMenu> (p);
        else if (brief.isEmpty())    menu = std::make_unique<juce::ComboBox>();
        else                         menu = std::make_unique<BriefMenu> (whole);
        menu->addItemList (brief.isEmpty() ? whole : brief, 1);
        menu->setSelectedId (p.choiceIndex() + 1, juce::dontSendNotification);
        menu->setWantsKeyboardFocus (false);
        menu->setTitle (p.spec.name);
        menu->onChange = [this] { param.set (valueAt (menu->getSelectedId() - 1)); };
        addAndMakeVisible (*menu);
    }
}

int Selector::labelWidth() const { return name.isEmpty() ? 0 : textWidth (theme::label (14.5f), name) + 10; }

int Selector::idealWidth() const
{
    if (menu) return labelWidth() + (param.spec.groups.empty() ? 92 : 220);
    int widest = 0;
    for (int i = 0; i < param.spec.steps; ++i)
        widest = juce::jmax (widest, textWidth (theme::label (14.5f), param.spec.toText (valueAt (i))));
    return labelWidth() + (widest + 16) * param.spec.steps;
}

juce::Rectangle<int> Selector::optionArea() const { return getLocalBounds().withTrimmedLeft (labelWidth()); }

void Selector::resized() { if (menu) menu->setBounds (optionArea()); }

void Selector::mouseDown (const juce::MouseEvent& e)
{
    const auto area = optionArea();
    if (! menu && ! e.mods.isPopupMenu() && area.contains (e.getPosition()))
        param.set (valueAt (juce::jlimit (0, param.spec.steps - 1, (e.x - area.getX()) * param.spec.steps / area.getWidth())));
}

void Selector::paint (juce::Graphics& g)
{
    g.setFont (theme::label (14.5f));
    g.setColour (theme::dim);
    g.drawText (name, getLocalBounds(), juce::Justification::centredLeft);
    if (menu) return;

    const auto area = optionArea().toFloat();
    g.setColour (theme::raised);
    g.fillRoundedRectangle (area, theme::corner);
    const auto w = area.getWidth() / (float) param.spec.steps;
    for (int i = 0; i < param.spec.steps; ++i)
    {
        const auto cell = area.withX (area.getX() + w * (float) i).withWidth (w);
        const auto chosen = i == param.choiceIndex();
        if (chosen) { g.setColour (accent); g.fillRoundedRectangle (cell.reduced (2.0f), theme::corner - 2.0f); }
        g.setColour (chosen ? theme::background : theme::dim);
        g.drawText (param.spec.toText (valueAt (i)), cell, juce::Justification::centred);
    }
}

//==============================================================================
std::unique_ptr<juce::Component> makeControl (Param& p, const juce::String& label, juce::Colour accent, const juce::StringArray& brief)
{
    switch (p.spec.kind)
    {
        case Param::Kind::toggle:     return std::make_unique<Switch> (p, label, accent);
        case Param::Kind::choice:     return std::make_unique<Selector> (p, label, accent, brief);
        case Param::Kind::continuous: break;
    }
    return std::make_unique<Knob> (p, label, accent);
}

//==============================================================================
juce::Path pathOf (Symbol s, juce::Rectangle<float> r)
{
    juce::Path p;
    const auto x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
    if (s == Symbol::play) p.addTriangle (x + w * 0.12f, y, x + w * 0.12f, y + h, x + w, y + h * 0.5f);
    if (s == Symbol::pause)
    {
        p.addRectangle (x + w * 0.08f, y, w * 0.3f, h);
        p.addRectangle (x + w * 0.62f, y, w * 0.3f, h);
    }
    if (s == Symbol::toStart)
    {
        p.addRectangle (x + w * 0.04f, y, w * 0.18f, h);
        p.addTriangle (x + w, y, x + w, y + h, x + w * 0.26f, y + h * 0.5f);
    }
    if (s == Symbol::loop)
    {
        // Two arrows that follow each other round
        const auto radius = w * 0.43f, half = w * 0.24f;
        const auto c = r.getCentre();
        for (const auto turn : { 0.0f, juce::MathConstants<float>::pi })
        {
            juce::Path arc;
            const auto from = turn + 0.55f, to = turn + 2.55f;
            arc.addCentredArc (c.x, c.y, radius, radius, 0.0f, from, to, true);
            juce::PathStrokeType (w * 0.15f).createStrokedPath (arc, arc);
            p.addPath (arc);
            const juce::Point<float> out { std::sin (to), -std::cos (to) }, on { std::cos (to), std::sin (to) }, end = c + out * radius;
            p.addTriangle (end + out * half, end - out * half, end + on * half * 1.5f);
        }
    }
    return p;
}

void SymbolButton::show (Symbol s, const juce::String& does, const juce::String& key)
{
    symbol = s;
    if (s != Symbol::none) setButtonText ({});
    setTitle (does);
    setTooltip (key.isEmpty() ? does : does + " (" + key + ")");
    repaint();
}

void SymbolButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    if (symbol == Symbol::none) return TextButton::paintButton (g, over, down);
    const auto on = getToggleState();
    getLookAndFeel().drawButtonBackground (g, *this, findColour (on ? buttonOnColourId : buttonColourId), over, down);
    g.setColour (findColour (on ? textColourOnId : textColourOffId).withMultipliedAlpha (isEnabled() ? 1.0f : 0.4f));
    const auto size = juce::jmin (15.0f, (float) juce::jmin (getWidth(), getHeight()) * 0.5f);
    g.fillPath (pathOf (symbol, getLocalBounds().toFloat().withSizeKeepingCentre (size, size)));
}

static constexpr int menuArrow = 26;

void MenuButton::show (juce::String t, juce::Colour c)
{
    if (t == text && c == colour) return;
    text = std::move (t);
    colour = c;
    repaint();
}

int MenuButton::idealWidth() const { return menuArrow + (text.isEmpty() ? 0 : 6 + textWidth (theme::body (15.0f, true), text)); }

void MenuButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds();
    if (over || down)
    {
        g.setColour (colour.withAlpha (down ? 0.22f : 0.12f));
        g.fillRoundedRectangle (r.toFloat(), theme::corner);
    }
    g.setColour (colour);
    const auto at = r.removeFromRight (juce::jmin (menuArrow, r.getWidth())).toFloat().getCentre();
    juce::Path p;
    p.addTriangle (at.x - 5.0f, at.y - 2.5f, at.x + 5.0f, at.y - 2.5f, at.x, at.y + 3.5f);
    g.fillPath (p);
    g.setFont (theme::body (15.0f, true));
    if (text.isNotEmpty()) g.drawText (text, r.withTrimmedLeft (5), juce::Justification::centredLeft); // with "..." where it doesn't fit
}

SearchBox::SearchBox (const juce::String& whenEmpty)
{
    setTextToShowWhenEmpty (whenEmpty, theme::dim);
    setTitle (whenEmpty);
    setFont (theme::body (15.5f));
    setIndents (9, 7);
    setSelectAllWhenFocused (true);
    setExplicitFocusOrder (1);
}

bool SearchBox::finds (const juce::String& text, const juce::StringArray& words)
{
    return std::all_of (words.begin(), words.end(), [&] (const juce::String& w) { return text.containsIgnoreCase (w); });
}

bool SearchBox::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::downKey && onDown) { onDown(); return true; }
    if (k == juce::KeyPress::escapeKey)
    {
        if (isEmpty()) return false; // for whatever it is in, which closes
        clear();
        if (onTextChange) onTextChange();
        return true;
    }
    return TextEditor::keyPressed (k);
}

} // namespace ek
