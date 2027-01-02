#include "EffectViews.h"

namespace ek
{

//==============================================================================
/** One slider. The mouse goes to the whole row, as one stroke may set many. */
class FadersView::Bar final : public juce::Component, public ParamControl
{
public:
    Bar (FadersView& v, Param& p, juce::String n) : param (p), name (std::move (n)), view (v), watcher ({ &p }, [this] { repaint(); if (view.touched == this) view.repaint(); })
    {
        setTitle (p.spec.name);
    }
    Param& controlled() override { return param; }

    juce::Rectangle<float> track() const { return getLocalBounds().toFloat().withTrimmedTop (10.0f).withTrimmedBottom (28.0f); }
    float y() const { return track().getBottom() - param.get() * track().getHeight(); }

    void paint (juce::Graphics& g) override
    {
        const auto t = track();
        const auto middle = t.getCentreY(), at = y(), w = juce::jmin (26.0f, (float) getWidth() - 4.0f);
        const auto isLit = view.touched == this;
        g.setColour (theme::panel);
        g.fillRoundedRectangle (t.withSizeKeepingCentre (5.0f, t.getHeight()), 2.5f);
        g.setColour (view.accent);
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (t.getCentreX() - 2.5f, juce::jmin (at, middle), t.getCentreX() + 2.5f, juce::jmax (at, middle)));
        if (const auto stray = strayController (param); stray >= 0.0f)
        {
            g.setColour (theme::amber);
            g.fillRect (t.getCentreX() - w * 0.5f, t.getBottom() - stray * t.getHeight() - 1.0f, w, 2.0f);
        }
        const auto grip = juce::Rectangle<float> (w, 13.0f).withCentre ({ t.getCentreX(), at });
        g.setColour (theme::line.brighter (isLit ? 0.5f : 0.2f));
        g.fillRoundedRectangle (grip, 3.0f);
        g.setColour (param.learned.code >= 0 ? theme::amber : theme::text);
        g.fillRect (grip.withSizeKeepingCentre (w - 8.0f, 2.0f));
        g.setColour (isLit ? theme::text : theme::dim);
        g.setFont (theme::label (getWidth() < 30 ? 11.5f : 13.0f));
        g.drawText (name, getLocalBounds().removeFromBottom (18).expanded (3, 0), juce::Justification::centred, false);
    }
    void mouseEnter (const juce::MouseEvent&) override { view.touch (this); }
    void mouseDown (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) view.begin (e.getEventRelativeTo (&view)); }
    void mouseDrag (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) view.drag (e.getEventRelativeTo (&view)); }
    void mouseUp (const juce::MouseEvent& e) override   { if (! e.mods.isPopupMenu()) view.end(); }
    void mouseDoubleClick (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) param.reset(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (wheel.deltaY != 0.0f) param.set (param.get() + (wheel.deltaY > 0.0f ? 1.0f : -1.0f) / 48.0f); // half a decibel, or a quarter
    }

    Param& param;
    const juce::String name;

private:
    FadersView& view;
    ParamWatcher watcher;
};

static std::vector<Param*> named (Module& m, const juce::StringArray& ids)
{
    std::vector<Param*> v;
    for (const auto& id : ids) if (auto* p = m.findParam (id)) v.push_back (p);
    return v;
}

FadersView::FadersView (Module& m, const Graph& g, juce::Colour c) : module (m), accent (c), watcher (named (m, g.watched), [this] { repaint(); })
{
    for (int i = 0; i < g.bars.size(); ++i)
    {
        bars.push_back (std::make_unique<Bar> (*this, module.param (g.bars[i]), g.columnNames[i]));
        addAndMakeVisible (*bars.back());
    }
    flat.setWantsKeyboardFocus (false);
    flat.setTooltip ("Every slider back to the middle");
    flat.onClick = [this] { for (auto& b : bars) b->param.reset(); };
    addAndMakeVisible (flat);
}

FadersView::~FadersView() = default;

void FadersView::touch (Bar* b)
{
    if (b == touched) return;
    if (touched != nullptr) touched->repaint();
    touched = b;
    if (b != nullptr) b->repaint();
    repaint();
}

void FadersView::resized()
{
    auto r = getLocalBounds().reduced (6, 4);
    auto top = r.removeFromTop (28);
    flat.setBounds (top.removeFromRight (70));
    r.removeFromLeft (34); // the decibels
    area = r;
    for (size_t i = 0; i < bars.size(); ++i)
    {
        const auto x = [&] (size_t k) { return r.getX() + (int) ((size_t) r.getWidth() * k / bars.size()); };
        bars[i]->setBounds (x (i), r.getY(), x (i + 1) - x (i), r.getHeight());
    }
}

void FadersView::paint (juce::Graphics& g)
{
    g.setColour (theme::background);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), theme::corner - 2.0f);
    if (bars.empty()) return;
    auto& first = *bars.front();
    const auto t = first.track().translated (0.0f, (float) first.getY());
    g.setFont (theme::label (13.0f));
    for (int i = 0; i <= 4; ++i)
    {
        const auto n = (float) i / 4.0f, y = t.getBottom() - n * t.getHeight();
        g.setColour (theme::line.withAlpha (i == 2 ? 0.9f : 0.4f));
        g.fillRect ((float) area.getX(), y - 0.5f, (float) area.getWidth(), 1.0f);
        g.setColour (theme::dim);
        const auto v = first.param.spec.toNatural (n);
        g.drawText ((v > 0.0f ? "+" : "") + juce::String (juce::roundToInt (v)), juce::Rectangle<float> (4.0f, y - 8.0f, 30.0f, 16.0f), juce::Justification::centredRight);
    }
    if (touched == nullptr) return;
    g.setColour (theme::text);
    g.setFont (theme::body (16.0f, true));
    g.drawText (touched->param.spec.name + ": " + touched->param.text(), 12, 5, 300, 24, juce::Justification::centredLeft);
}

int FadersView::barAt (float x) const
{
    for (size_t i = 0; i < bars.size(); ++i) if (x < (float) bars[i]->getRight()) return (int) i;
    return (int) bars.size() - 1;
}

void FadersView::begin (const juce::MouseEvent& e)
{
    auto& b = *bars[(size_t) barAt (e.position.x)];
    grip = b.y() + (float) b.getY() - e.position.y;
    if (std::abs (grip) > 9.0f) grip = 0.0f; // beside the grip: it comes here
    from = e.position;
    for (auto& x : bars) x->param.beginChangeGesture();
    drag (e);
}

/** Every slider between here and where it was before is set, so that a quick stroke leaves no gaps. */
void FadersView::drag (const juce::MouseEvent& e)
{
    const auto a = barAt (from.x), b = barAt (e.position.x);
    for (int i = juce::jmin (a, b); i <= juce::jmax (a, b); ++i)
    {
        if (a != b && i == a) continue; // done already
        const auto along = a == b ? 1.0f : (float) (i - a) / (float) (b - a);
        auto& bar = *bars[(size_t) i];
        const auto t = bar.track();
        const auto y = from.y + (e.position.y - from.y) * along + grip - (float) bar.getY();
        auto to = juce::jlimit (0.0f, 1.0f, (t.getBottom() - y) / t.getHeight());
        if (std::abs (to - 0.5f) < 0.012f) to = 0.5f; // nothing is easy to find
        bar.param.set (to);
    }
    from = e.position;
    touch (bars[(size_t) b].get());
}

void FadersView::end() { for (auto& x : bars) x->param.endChangeGesture(); }

//==============================================================================
BandsView::BandsView (ParametricEq& e, juce::Colour c) : eq (e), accent (c)
{
    for (auto* b : { &before, &after, &add, &remove, &full }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }
    before.setTitle ("The band before"); after.setTitle ("The next band");
    before.onClick = [this] { step (-1); };
    after.onClick = [this] { step (1); };
    add.onClick = [this]
    {
        // In the widest gap, as somewhere to start from
        std::vector<double> at { 20.0, 20000.0 };
        for (auto* b : eq.bands()) at.push_back (b->hz->natural());
        std::sort (at.begin(), at.end());
        size_t widest = 1;
        for (size_t i = 1; i < at.size(); ++i) if (at[i] / at[i - 1] > at[widest] / at[widest - 1]) widest = i;
        if (auto* b = eq.addBand (tools::Shape::band, std::sqrt (at[widest] * at[widest - 1]))) choose (b->number);
    };
    remove.onClick = [this] { const auto gone = number; step (1); if (number == gone) number = -1; eq.removeBand (gone); if (number < 0 && ! eq.bands().empty()) number = eq.bands().front()->number; arrange(); };
    full.setClickingTogglesState (true);
    full.setTooltip ("The graph as large as it can be");
    full.onClick = [this] { showFull (full.getToggleState()); };
    if (const auto all = eq.bands(); ! all.empty()) number = all.front()->number;
    arrange();
    startTimerHz (20);
}

void BandsView::timerCallback()
{
    const auto phase = eq.param ("phase").isOn();
    if (eq.changeCount() == seen && phase == phaseShown) return;
    seen = eq.changeCount();
    phaseShown = phase;
    if (number >= 0 && eq.band (number) == nullptr) number = -1; // another preset, or another program took it out
    if (number < 0 && ! eq.bands().empty()) number = eq.bands().front()->number;
    arrange();
}

/** The chosen band's controls: made again only when it is another band. */
void BandsView::arrange()
{
    const auto* b = eq.band (number);
    const auto wanted = b != nullptr ? b->on.get() : nullptr;
    const auto* now = controls.empty() ? nullptr : &dynamic_cast<ParamControl&> (*controls.front()).controlled();
    if (wanted != now)
    {
        controls.clear();
        if (b != nullptr)
        {
            controls.push_back (makeControl (*b->on, "On", accent));
            controls.push_back (makeControl (*b->kind, "", accent));
            controls.push_back (makeControl (*b->hz, "Frequency", accent));
            controls.push_back (makeControl (*b->gain, "Gain", accent));
            controls.push_back (makeControl (*b->width, "Bandwidth", accent));
            for (auto& k : controls) addAndMakeVisible (*k);
        }
    }
    if (b != nullptr) controls[3]->setAlpha (tools::Shape::hasGain (b->kindNow()) ? 1.0f : 0.4f);
    const auto count = (int) eq.bands().size();
    add.setEnabled (count < ParametricEq::most);
    remove.setEnabled (b != nullptr);
    before.setEnabled (count > 1);
    after.setEnabled (count > 1);
    resized();
    repaint();
}

void BandsView::choose (int n) { number = eq.band (n) != nullptr ? n : -1; arrange(); }

/** From one to the next as they are from left to right. */
void BandsView::step (int by)
{
    auto all = eq.bands();
    if (all.empty()) return;
    std::stable_sort (all.begin(), all.end(), [] (auto* a, auto* b) { return a->hz->get() < b->hz->get(); });
    auto at = 0;
    for (size_t i = 0; i < all.size(); ++i) if (all[i]->number == number) at = (int) i;
    choose (all[(size_t) ((at + by + (int) all.size()) % (int) all.size())]->number);
}

void BandsView::showFull (bool b)
{
    isFull = b;
    full.setToggleState (b, juce::dontSendNotification);
    resized();
    repaint();
}

void BandsView::resized()
{
    auto r = getLocalBounds();
    const auto hidden = isFull;
    for (auto* b : { &before, &after, &add, &remove }) b->setVisible (! hidden);
    for (auto& k : controls) k->setVisible (! hidden);
    if (hidden)
    {
        graph = r;
        full.setBounds (r.reduced (12).removeFromTop (26).removeFromRight (84));
        return;
    }
    auto knobs = r.removeFromBottom (Knob::height);
    auto line = r.removeFromBottom (38).reduced (0, 4);
    graph = r;
    full.setBounds (line.removeFromRight (84));
    line.removeFromRight (6);
    remove.setBounds (line.removeFromRight (78));
    line.removeFromRight (6);
    add.setBounds (line.removeFromRight (78));
    before.setBounds (line.removeFromLeft (34));
    after.setBounds (line.withTrimmedLeft (150).removeFromLeft (34));

    const int widths[] { 62, 130, 100, 92, 92 };
    auto total = 4 * 8;
    for (auto w : widths) total += w;
    knobs = knobs.withSizeKeepingCentre (juce::jmin (total, knobs.getWidth()), knobs.getHeight());
    for (size_t i = 0; i < controls.size(); ++i)
    {
        auto slot = knobs.removeFromLeft (widths[i]);
        knobs.removeFromLeft (8);
        controls[i]->setBounds (i < 2 ? slot.withSizeKeepingCentre (slot.getWidth(), 30) : slot);
    }
}

static constexpr double lowest = 20.0, highest = 20000.0, mostDb = 24.0;
float BandsView::xOf (double hz) const  { return plot().getX() + plot().getWidth() * (float) (std::log (hz / lowest) / std::log (highest / lowest)); }
double BandsView::hzAt (float x) const  { return lowest * std::pow (highest / lowest, juce::jlimit (0.0, 1.0, (double) ((x - plot().getX()) / plot().getWidth()))); }
float BandsView::yOf (double db) const  { return plot().getCentreY() - plot().getHeight() * 0.5f * (float) juce::jlimit (-1.2, 1.2, db / mostDb); }

juce::Point<float> BandsView::placeOf (const ParametricEq::Band& b) const
{
    return { xOf (b.hz->natural()), yOf (tools::Shape::hasGain (b.kindNow()) ? (double) b.gain->natural() : 0.0) };
}

int BandsView::bandNear (juce::Point<float> p) const
{
    auto best = 22.0f; // as wide as a finger
    auto found = -1;
    for (auto* b : eq.bands())
        if (const auto d = placeOf (*b).getDistanceFrom (p) - (b->number == number ? 2.0f : 0.0f); d < best) { best = d; found = b->number; } // of two in one place, the chosen one
    return found;
}

void BandsView::paint (juce::Graphics& g)
{
    g.setColour (theme::background);
    g.fillRoundedRectangle (graph.toFloat(), theme::corner - 2.0f);
    phaseShown = eq.param ("phase").isOn();
    const auto r = plot();
    g.saveState();
    g.reduceClipRegion (graph.reduced (2));
    g.setFont (theme::label (12.5f));
    for (int k = 1; k <= 10; ++k)
        for (double tens : { 10.0, 100.0, 1000.0, 10000.0 })
        {
            const auto hz = tens * k;
            if (k == 10 || hz < lowest || hz > highest) continue;
            const auto isNamed = k == 1 || k == 2 || k == 5;
            g.setColour (theme::line.withAlpha (isNamed ? 0.55f : 0.25f));
            g.fillRect (xOf (hz), r.getY(), 1.0f, r.getHeight());
            if (! isNamed || hz >= highest) continue;
            g.setColour (theme::dim);
            g.drawText (hz < 1000.0 ? juce::String ((int) hz) : juce::String ((int) hz / 1000) + "k", juce::Rectangle<float> (xOf (hz) + 3.0f, r.getBottom() - 14.0f, 40.0f, 14.0f), juce::Justification::centredLeft);
        }
    for (int db = -18; db <= 18; db += 6)
    {
        g.setColour (theme::line.withAlpha (db == 0 ? 0.9f : 0.35f));
        g.fillRect (r.getX(), yOf (db), r.getWidth(), 1.0f);
        g.setColour (theme::dim);
        g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> (r.getRight() - 30.0f, yOf (db) - 14.0f, 28.0f, 14.0f), juce::Justification::centredRight);
    }

    const auto n = juce::jmax (2, (int) r.getWidth());
    const auto curve = [&] (const ParametricEq::Band* only, juce::Path* phase)
    {
        juce::Path p;
        auto before = 0.0f;
        for (int i = 0; i <= n; ++i)
        {
            const auto x = r.getX() + (float) i;
            const auto h = eq.response (hzAt (x), only);
            const auto y = yOf (20.0 * std::log10 (juce::jmax (1.0e-6, std::abs (h))));
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            if (phase == nullptr) continue;
            const auto turned = r.getCentreY() - r.getHeight() * 0.5f * (float) (std::arg (h) / juce::MathConstants<double>::pi);
            if (i == 0 || std::abs (turned - before) > r.getHeight() * 0.5f) phase->startNewSubPath (x, turned); // round to the other side
            else phase->lineTo (x, turned);
            before = turned;
        }
        return p;
    };
    if (const auto* b = eq.band (number))
    {
        auto p = curve (b, nullptr);
        p.lineTo (r.getRight(), yOf (0.0)); p.lineTo (r.getX(), yOf (0.0)); p.closeSubPath();
        g.setColour (accent.withAlpha (b->on->isOn() ? 0.2f : 0.08f));
        g.fillPath (p);
    }
    juce::Path phase;
    const auto all = curve (nullptr, phaseShown ? &phase : nullptr);
    if (phaseShown)
    {
        g.setColour (accent.withRotatedHue (0.45f).withAlpha (0.7f));
        g.strokePath (phase, juce::PathStrokeType (1.3f));
        g.setFont (theme::label (13.0f));
        g.drawText (juce::String (juce::CharPointer_UTF8 ("Phase, from -180\xc2\xb0 to 180\xc2\xb0")), r.withTrimmedBottom (16.0f), juce::Justification::bottomLeft);
    }
    g.setColour (accent);
    g.strokePath (all, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved));

    for (auto* b : eq.bands())
    {
        const auto isIt = b->number == number, on = b->on->isOn();
        const auto dot = juce::Rectangle<float> (isIt ? 22.0f : 18.0f, isIt ? 22.0f : 18.0f).withCentre (placeOf (*b));
        g.setColour (isIt ? accent : theme::raised);
        g.fillEllipse (dot);
        g.setColour (on ? (isIt ? theme::text : accent) : theme::dim);
        g.drawEllipse (dot, 1.6f);
        g.setColour (isIt ? theme::background : on ? theme::text : theme::dim);
        g.setFont (theme::label (12.5f, true));
        g.drawText (juce::String (b->number + 1), dot.expanded (4.0f, 0.0f), juce::Justification::centred, false);
    }
    g.restoreState();

    const auto* b = eq.band (number);
    if (b != nullptr)
    {
        const auto what = "Band " + juce::String (number + 1) + ", " + b->kind->text().toLowerCase() + ": " + b->hz->text() + (tools::Shape::hasGain (b->kindNow()) ? ", " + b->gain->text() : juce::String())
                          + ", " + b->width->text() + (b->on->isOn() ? "" : ", off");
        g.setColour (theme::text);
        g.setFont (theme::body (15.5f, true));
        g.drawText (what, graph.reduced (14, 8).removeFromTop (20).withTrimmedRight (100), juce::Justification::centredLeft);
    }
    if (! isFull)
    {
        g.setColour (theme::text);
        g.setFont (theme::body (16.0f, true));
        g.drawText (b != nullptr ? "Band " + juce::String (number + 1) + " of " + juce::String ((int) eq.bands().size()) : "No bands", before.getBounds().withX (before.getRight()).withWidth (after.getX() - before.getRight()), juce::Justification::centred);
    }
}

void BandsView::widen (ParametricEq::Band& b, float by) { b.width->set (b.width->get() + by); }

void BandsView::mouseDown (const juce::MouseEvent& e)
{
    dragging = false;
    if (! graph.contains (e.getPosition())) return;
    const auto closest = bandNear (e.position);
    if (closest >= 0) choose (closest);
    if (e.mods.isPopupMenu()) { if (closest >= 0) showMenu (e.getPosition()); return; }
    if (closest < 0) return;
    dragging = true;
    last = e.position;
    auto& b = *eq.band (closest);
    for (auto* p : { b.hz.get(), b.gain.get(), b.width.get() }) p->beginChangeGesture();
}

void BandsView::mouseDrag (const juce::MouseEvent& e)
{
    auto* b = eq.band (number);
    if (! dragging || b == nullptr) return;
    const auto fine = e.mods.isShiftDown() ? 0.2f : 1.0f;
    const auto dx = (e.position.x - last.x) * fine / plot().getWidth(), dy = (last.y - e.position.y) * fine / plot().getHeight();
    last = e.position;
    // With Ctrl, Cmd or Alt it is the width, and so it is for kinds that have no gain
    const auto forWidth = e.mods.isCommandDown() || e.mods.isCtrlDown() || e.mods.isAltDown();
    if (forWidth) return widen (*b, dy);
    b->hz->set (b->hz->get() + dx);
    if (tools::Shape::hasGain (b->kindNow())) b->gain->set (b->gain->get() + dy);
    else                                      widen (*b, -dy); // up for narrower, as that is where its peak goes
}

void BandsView::mouseUp (const juce::MouseEvent&)
{
    if (auto* b = eq.band (number); dragging && b != nullptr) for (auto* p : { b->hz.get(), b->gain.get(), b->width.get() }) p->endChangeGesture();
    dragging = false;
}

void BandsView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! graph.contains (e.getPosition()) || e.mods.isPopupMenu()) return;
    if (const auto closest = bandNear (e.position); closest >= 0) { eq.band (closest)->gain->reset(); return; }
    const auto db = juce::jlimit (-mostDb, mostDb, (double) ((plot().getCentreY() - e.position.y) / (plot().getHeight() * 0.5f)) * mostDb);
    if (auto* b = eq.addBand (tools::Shape::band, hzAt (e.position.x), db)) choose (b->number);
}

void BandsView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (! graph.contains (e.getPosition()) || wheel.deltaY == 0.0f) return;
    const auto closest = bandNear (e.position);
    if (auto* b = eq.band (closest >= 0 ? closest : number)) { if (closest >= 0 && closest != number) choose (closest); widen (*b, (wheel.deltaY > 0.0f ? 0.02f : -0.02f)); }
}

void BandsView::showMenu (juce::Point<int> where)
{
    auto* b = eq.band (number);
    if (b == nullptr) return;
    juce::PopupMenu m;
    m.addSectionHeader ("Band " + juce::String (number + 1));
    for (int k = 0; k < tools::Shape::numKinds; ++k) m.addItem (10 + k, tools::Shape::names[k], true, b->kindNow() == k);
    m.addSeparator();
    m.addItem (1, "On", true, b->on->isOn());
    m.addItem (2, "Remove");
    juce::Component::SafePointer<BandsView> self (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (juce::Rectangle<int> (1, 1).withPosition (localPointToGlobal (where))), [self, n = number] (int r)
    {
        if (self == nullptr || r == 0) return;
        auto* band = self->eq.band (n);
        if (band == nullptr) return;
        if (r >= 10)     band->kind->set (Module::positionOf (*band->kind, (float) (r - 10)));
        else if (r == 1) band->on->set (band->on->isOn() ? 0.0f : 1.0f);
        else             { self->choose (n); self->remove.triggerClick(); }
    });
}

//==============================================================================
/** A place for an effect. Its lamp switches it, and can follow a button; the rest shows its knobs, or offers what could go there. */
class InsideView::Slot final : public juce::Component, public ParamControl
{
public:
    Slot (InsideView& v, int p) : view (v), place (p) { setTitle ("Place " + juce::String (p + 1)); setRepaintsOnMouseActivity (true); }
    Param& controlled() override { return module()->onOff; }
    bool canLearn() override { return module() != nullptr; }
    bool takesPresses() override { return true; }
    bool hasMenuOfItsOwn() override { return true; }
    Module* module() const { return view.delay.inside (place).get(); }

    void paint (juce::Graphics& g) override
    {
        const auto* m = module();
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (isMouseOver() || view.place == place ? theme::raised : theme::background);
        g.fillRoundedRectangle (r, theme::corner);
        if (view.place == place) { g.setColour (view.accent); g.drawRoundedRectangle (r, theme::corner, 2.0f); }
        if (m == nullptr)
        {
            g.setColour (theme::dim);
            g.setFont (theme::body (16.0f));
            g.drawText ("+ Effect", getLocalBounds(), juce::Justification::centred);
            return;
        }
        const auto on = m->enabled.load();
        const auto colour = juce::Colour (m->info.accent);
        const auto lamp = juce::Rectangle<float> (13.0f, 13.0f).withCentre ({ 22.0f, (float) getHeight() * 0.5f });
        g.setColour (on ? colour : theme::panel);
        g.fillEllipse (lamp);
        g.setColour (on ? colour.withAlpha (0.3f) : theme::line);
        g.drawEllipse (lamp.expanded (on ? 3.0f : 0.0f), on ? 3.0f : 1.5f);
        g.setColour (on ? theme::text : theme::dim);
        g.setFont (theme::body (16.0f, true));
        g.drawText (m->info.name, getLocalBounds().withTrimmedLeft (42).withTrimmedRight (34), juce::Justification::centredLeft);
        g.setColour (theme::dim);
        juce::Path arrow;
        const auto x = (float) getWidth() - 20.0f, y = (float) getHeight() * 0.5f;
        arrow.addTriangle (x - 5.0f, y - 3.0f, x + 5.0f, y - 3.0f, x, y + 4.0f);
        g.fillPath (arrow);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! getLocalBounds().contains (e.getPosition())) return;
        auto* m = module();
        if (m == nullptr || e.mods.isPopupMenu() || e.x > getWidth() - 40) return view.pick (place);
        if (e.x < 42) { m->enabled = ! m->enabled; repaint(); return; }
        view.choose (place);
    }
    bool wasOn = false;

private:
    InsideView& view;
    const int place;
};

InsideView::InsideView (DelayAdvanced& d, juce::Colour c) : delay (d), accent (c)
{
    for (int i = 0; i < DelayAdvanced::numInside; ++i)
    {
        slots.push_back (std::make_unique<Slot> (*this, i));
        addAndMakeVisible (*slots.back());
    }
    refresh();
    startTimerHz (10);
}

InsideView::~InsideView() = default;

void InsideView::choose (int p) { place = p; refresh(); }

void InsideView::refresh()
{
    if (auto now = delay.inside (place); now != shown || panel == nullptr)
    {
        panel = nullptr;
        shown = std::move (now);
        if (shown != nullptr)
        {
            panel = std::make_unique<ModulePanel> (*shown);
            addAndMakeVisible (*panel);
        }
    }
    resized();
    repaint();
}

void InsideView::timerCallback()
{
    if (delay.inside (place) != shown) refresh();
    for (auto& s : slots)
        if (const auto* m = s->module(); m != nullptr && m->enabled.load() != s->wasOn) { s->wasOn = m->enabled; s->repaint(); }
}

void InsideView::pick (int p)
{
    juce::PopupMenu m;
    auto all = DelayAdvanced::canBeInside();
    std::sort (all.begin(), all.end(), [] (const auto& a, const auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    const auto now = delay.inside (p);
    if (now != nullptr)
    {
        m.addItem (1001, "Take it out");
        m.addSeparator();
    }
    for (size_t i = 0; i < all.size(); ++i) m.addItem ((int) i + 1, all[i].name, true, now != nullptr && now->info.id == all[i].id);
    juce::Component::SafePointer<InsideView> self (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*slots[(size_t) p]), [self, p, all] (int r)
    {
        if (self == nullptr || r == 0) return;
        self->delay.putInside (p, r == 1001 ? juce::String() : all[(size_t) r - 1].id);
        self->choose (p);
    });
}

void InsideView::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (40);
    const auto w = (top.getWidth() - 16) / (int) slots.size();
    for (auto& s : slots) { s->setBounds (top.removeFromLeft (w)); top.removeFromLeft (8); }
    r.removeFromTop (8);
    if (panel != nullptr) panel->setBounds (r);
}

void InsideView::paint (juce::Graphics& g)
{
    if (panel != nullptr) return;
    g.setColour (theme::dim);
    g.setFont (theme::body (16.0f));
    g.drawText ("Such as a harmonizer, for echoes that climb, or a reverb, for echoes that melt away", getLocalBounds().withTrimmedTop (48), juce::Justification::centred);
}

} // namespace ek
