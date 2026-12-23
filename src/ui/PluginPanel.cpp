#include "PluginPanel.h"

namespace ek
{

PluginPanel::PluginPanel (PluginModule& m) : module (m)
{
    search.setTextToShowWhenEmpty ("Find a control", theme::dim);
    search.setFont (theme::body (15.0f));
    search.setIndents (9, 6);
    search.setSelectAllWhenFocused (true);
    search.onTextChange = [this] { rebuild(); };
    search.onEscapeKey = [this] { search.clear(); rebuild(); if (onDone) onDone(); };
    search.onReturnKey = [this] { if (onDone) onDone(); };
    addAndMakeVisible (search);
    for (auto* b : { &fix, &open }) b->setWantsKeyboardFocus (false);
    fix.onClick = [this] { if (module.remedy() == Module::Remedy::restartPlugin) module.restart(); else if (onRemedy) onRemedy (module.remedy()); };
    addChildComponent (fix);
    open.onClick = [this] { module.openWindow(); };
    addChildComponent (open);
    every.setClickingTogglesState (true);
    every.setToggleState (showsAll, juce::dontSendNotification);
    every.setWantsKeyboardFocus (false);
    every.onClick = [this] { showsAll = every.getToggleState(); rebuild(); };
    addAndMakeVisible (every);
    view.setViewedComponent (&grid, false);
    view.setScrollBarsShown (true, false);
    addAndMakeVisible (view);
    timerCallback();
    startTimerHz (8);
}

PluginPanel::~PluginPanel() = default;

static int countLearned (PluginModule& m)
{
    int n = 0;
    for (auto* p : m.extraParams()) n = n * 31 + (p->learned.code >= 0 ? p->learned.code + 1 : 0);
    return n;
}

void PluginPanel::setOnPresets (std::function<void (juce::Component&)> f)
{
    onPresets = std::move (f);
    presets.setWantsKeyboardFocus (false);
    presets.onClick = [this] { if (onPresets) onPresets (presets); };
    addAndMakeVisible (presets);
    resized();
}

void PluginPanel::timerCallback()
{
    const auto learned = countLearned (module);
    if (seen != module.version() || seenRecent != module.recentVersion() || seenLearned != learned)
    {
        seen = module.version(); seenRecent = module.recentVersion(); seenLearned = learned;
        rebuild();
    }
    auto s = module.status();
    const auto hasWindow = module.hasWindow() && module.isRunning();
    if (s == status && name == module.pluginName() && hasWindow == hadWindow) return;
    status = std::move (s);
    name = module.pluginName();
    hadWindow = hasWindow;
    const auto r = module.remedy();
    fix.setVisible (r != Module::Remedy::none);
    fix.setButtonText (r == Module::Remedy::findPlugin ? "Plugin folders..." : "Restart it");
    open.setVisible (hasWindow);
    resized();
    repaint();
}

void PluginPanel::rebuild()
{
    controls.clear();
    headings.clear();
    headingRows.clear();
    const auto colour = juce::Colour (module.info.accent);
    std::vector<Param*> shown;
    const auto section = [&] (const juce::String& heading, const std::vector<Param*>& all)
    {
        std::vector<Param*> these;
        for (auto* p : all) if (std::find (shown.begin(), shown.end(), p) == shown.end()) these.push_back (p);
        if (these.empty()) return;
        auto l = std::make_unique<juce::Label> (juce::String(), heading);
        l->setFont (theme::body (14.5f, true));
        l->setColour (juce::Label::textColourId, theme::dim);
        l->setBorderSize ({ 0, 4, 0, 0 });
        grid.addAndMakeVisible (*l);
        headings.push_back (std::move (l));
        headingRows.push_back ((int) controls.size()); // the first in it
        for (auto* p : these)
        {
            shown.push_back (p);
            controls.push_back (makeControl (*p, p->spec.name, colour));
            grid.addAndMakeVisible (*controls.back());
            if (controls.size() >= 600) return; // the search finds the others
        }
    };
    if (const auto words = juce::StringArray::fromTokens (search.getText(), true); ! words.isEmpty())
    {
        std::vector<Param*> found;
        for (auto* p : module.extraParams())
            if (std::all_of (words.begin(), words.end(), [p] (auto& w) { return p->spec.name.containsIgnoreCase (w); })) found.push_back (p);
        section ({}, found);
    }
    else
    {
        std::vector<Param*> connected;
        for (auto* p : module.extraParams()) if (p->learned.code >= 0) connected.push_back (p);
        section ("Connected to your keyboard", connected);
        section ("Moved in its window", module.recentlyMoved());
        if (showsAll) section (headings.empty() ? juce::String() : juce::String ("All controls"), module.extraParams());
    }
    resized();
    repaint();
}

void PluginPanel::paint (juce::Graphics& g)
{
    auto header = getLocalBounds().removeFromTop (34);
    const auto font = theme::body (21.0f, true);
    const auto title = name.isEmpty() ? juce::String ("Plugin") : name;
    g.setFont (font);
    g.setColour (juce::Colour (module.info.accent));
    g.drawText (title, header, juce::Justification::centredLeft);
    header.removeFromLeft ((int) juce::GlyphArrangement::getStringWidth (font, title) + 12);
    header.setRight ((fix.isVisible() ? fix.getX() : open.isVisible() ? open.getX() : every.getX()) - 8);
    g.setFont (theme::body (14.5f));
    g.setColour (status.isEmpty() ? theme::dim : theme::text);
    g.drawText (status.isEmpty() ? (module.maker().isEmpty() ? juce::String() : "By " + module.maker()) : status, header.translated (0, 2), juce::Justification::centredLeft);

    const auto body = getLocalBounds().withTrimmedTop (38);
    g.setColour (theme::panel);
    g.fillRoundedRectangle (body.toFloat(), theme::corner);
    if (controls.empty())
    {
        g.setColour (theme::dim);
        g.setFont (theme::body (15.5f));
        const auto words = search.getText().isNotEmpty()           ? juce::String ("Nothing is called that")
                         : ! status.isEmpty()                       ? juce::String()
                         : module.extraParams().empty()             ? juce::String ("It has no controls to show")
                         : module.hasWindow()                        ? juce::String ("Its sound is set in its own window. What you move there shows up here,\nto connect it to a slider or knob on your keyboard with MIDI learn.\n\"All controls\" shows every one of them, or the search finds one.")
                                                                     : juce::String ("\"All controls\" shows its controls, or the search finds one.");
        g.drawFittedText (words, body.reduced (30), juce::Justification::centred, 4);
    }
}

void PluginPanel::resized()
{
    auto header = getLocalBounds().removeFromTop (34);
    search.setBounds (header.removeFromRight (190).withSizeKeepingCentre (190, 30));
    header.removeFromRight (8);
    every.setBounds (header.removeFromRight (120).withSizeKeepingCentre (120, 30));
    header.removeFromRight (8);
    if (presets.isVisible() && presets.getParentComponent() != nullptr) { presets.setBounds (header.removeFromRight (86).withSizeKeepingCentre (86, 30)); header.removeFromRight (8); }
    for (auto* b : { &open, &fix })
        if (b->isVisible()) { b->setBounds (header.removeFromRight (140).withSizeKeepingCentre (140, 30)); header.removeFromRight (8); }

    const auto area = getLocalBounds().withTrimmedTop (38).reduced (10);
    view.setBounds (area);
    constexpr int cell = 98, rowHeight = Knob::height + 10, headingHeight = 30;
    columns = juce::jmax (1, (area.getWidth() - view.getScrollBarThickness()) / cell);
    int y = 0, column = 0;
    size_t next = 0;
    for (int i = 0; i < (int) controls.size(); ++i)
    {
        if (next < headingRows.size() && headingRows[next] == i)
        {
            if (column > 0) { y += rowHeight; column = 0; }
            if (headings[next]->getText().isNotEmpty()) { headings[next]->setBounds (0, y + 4, 400, headingHeight - 6); y += headingHeight; }
            ++next;
        }
        const juce::Rectangle<int> r (column * cell, y, cell, rowHeight);
        const auto isKnob = dynamic_cast<Knob*> (controls[(size_t) i].get()) != nullptr;
        controls[(size_t) i]->setBounds (isKnob ? r.reduced (2, 5) : r.reduced (3, 0).withSizeKeepingCentre (cell - 6, 30));
        if (++column == columns) { column = 0; y += rowHeight; }
    }
    grid.setSize (columns * cell, y + (column > 0 ? rowHeight : 0));
    view.setViewPositionProportionately (0.0, 0.0);
    repaint();
}

} // namespace ek
