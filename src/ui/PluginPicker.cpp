#include "PluginPicker.h"

namespace ek
{

PluginPicker::PluginPicker (bool instruments, std::function<void (const juce::PluginDescription&)> c, std::function<void()> f)
    : isForInstruments (instruments), onChosen (std::move (c)), onFolders (std::move (f))
{
    search.setTextToShowWhenEmpty ("Search by name, maker, kind or format", theme::dim);
    search.setFont (theme::body (16.0f));
    search.setIndents (10, 7);
    search.setText (lastSearch[instruments ? 1 : 0], false);
    search.onTextChange = [this] { lastSearch[isForInstruments ? 1 : 0] = search.getText(); update(); };
    search.onReturnKey = [this] { use (juce::jmax (0, list.getSelectedRow())); };
    search.onEscapeKey = [this] { close(); };
    addAndMakeVisible (search);
    list.setRowHeight (32);
    list.setColour (juce::ListBox::backgroundColourId, theme::background);
    list.setTitle (instruments ? "Plugin instruments" : "Plugin effects");
    addAndMakeVisible (list);
    for (auto* b : { &folders, &cancel, &choose }) addAndMakeVisible (b);
    folders.onClick = [this] { if (onFolders) onFolders(); };
    cancel.onClick = [this] { close(); };
    choose.onClick = [this] { use (list.getSelectedRow()); };
    news.setFont (theme::body (14.5f));
    news.setColour (juce::Label::textColourId, theme::dim);
    addAndMakeVisible (news);
    plugins->addChangeListener (this);
    setSize (720, 600);
    update();
}

PluginPicker::~PluginPicker() { plugins->removeChangeListener (this); }

void PluginPicker::update()
{
    const auto words = juce::StringArray::fromTokens (search.getText(), true);
    std::vector<juce::PluginDescription> all;
    for (const auto& f : plugins->files())
        for (const auto& d : f.plugins)
            if (d.isInstrument == isForInstruments && plugins->find (d) == &d) all.push_back (d); // the first of the same in the folders
    const auto total = all.size();
    all.erase (std::remove_if (all.begin(), all.end(), [&] (auto& d)
    {
        const auto text = d.name + " " + d.manufacturerName + " " + d.category.replaceCharacter ('|', ' ') + " " + d.pluginFormatName;
        return ! std::all_of (words.begin(), words.end(), [&] (auto& w) { return text.containsIgnoreCase (w); });
    }), all.end());
    std::sort (all.begin(), all.end(), [] (auto& a, auto& b) { return a.name.compareNatural (b.name) < 0; });

    juce::String selected;
    if (juce::isPositiveAndBelow (list.getSelectedRow(), (int) shown.size())) selected = PluginList::identify (shown[(size_t) list.getSelectedRow()]);
    shown = std::move (all);
    list.updateContent();
    auto row = shown.empty() ? -1 : 0;
    for (size_t i = 0; i < shown.size(); ++i) if (PluginList::identify (shown[i]) == selected) row = (int) i;
    list.selectRow (row);
    list.repaint();
    choose.setEnabled (! shown.empty());

    const auto kind = juce::String (isForInstruments ? "instrument" : "effect");
    const auto count = [&] (size_t n) { return juce::String ((int) n) + " " + kind + (n == 1 ? "" : "s"); };
    if (plugins->isScanning()) news.setText (plugins->scanned().isEmpty() ? juce::String ("Looking in your plugin folders...") : "Looking at " + plugins->scanned() + "...", juce::dontSendNotification);
    else if (total == 0)       news.setText ("No " + kind + "s were found. \"Plugin folders\" says where to look.", juce::dontSendNotification);
    else                       news.setText (words.isEmpty() ? count (total) : count (shown.size()) + " of " + juce::String ((int) total), juce::dontSendNotification);
    repaint();
}

void PluginPicker::use (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) shown.size())) return;
    const auto d = shown[(size_t) row];
    auto chosen = onChosen;
    close(); // this goes now
    if (chosen) chosen (d);
}

void PluginPicker::close()
{
    if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->exitModalState (0);
}

juce::String PluginPicker::getNameForRow (int i)
{
    if (! juce::isPositiveAndBelow (i, (int) shown.size())) return {};
    const auto& d = shown[(size_t) i];
    return d.name + ", " + d.manufacturerName + ", " + d.pluginFormatName;
}

void PluginPicker::paintListBoxItem (int i, juce::Graphics& g, int w, int h, bool selected)
{
    if (! juce::isPositiveAndBelow (i, (int) shown.size())) return;
    const auto& d = shown[(size_t) i];
    if (selected) { g.setColour (theme::raised); g.fillRect (0, 0, w, h); }
    g.setColour (theme::text);
    g.setFont (theme::body (15.5f, selected));
    g.drawText (d.name, 12, 0, w * 45 / 100 - 12, h, juce::Justification::centredLeft);
    g.setColour (theme::dim);
    g.setFont (theme::body (14.5f));
    g.drawText (d.manufacturerName, w * 45 / 100, 0, w * 3 / 10 - 8, h, juce::Justification::centredLeft);
    const auto kind = d.category.fromLastOccurrenceOf ("|", false, false);
    const auto tagWidth = 52;
    g.drawText (kind == "Fx" || kind == "Instrument" ? juce::String() : kind, w * 75 / 100, 0, w * 25 / 100 - tagWidth - 20, h, juce::Justification::centredRight);

    // Which kind of plugin, as one can be installed as several
    const juce::Rectangle<float> tag ((float) (w - tagWidth - 10), h * 0.5f - 10.0f, (float) tagWidth, 20.0f);
    g.drawRoundedRectangle (tag.reduced (0.5f), 5.0f, 1.0f);
    g.setFont (theme::body (12.0f, true));
    g.drawText (d.pluginFormatName, tag, juce::Justification::centred);
}

void PluginPicker::paint (juce::Graphics& g)
{
    g.fillAll (theme::panel);
}

void PluginPicker::resized()
{
    auto r = getLocalBounds().reduced (16, 14);
    search.setBounds (r.removeFromTop (36));
    r.removeFromTop (10);
    auto bottom = r.removeFromBottom (40);
    r.removeFromBottom (10);
    choose.setBounds (bottom.removeFromRight (110).withSizeKeepingCentre (110, 34));
    bottom.removeFromRight (8);
    cancel.setBounds (bottom.removeFromRight (100).withSizeKeepingCentre (100, 34));
    bottom.removeFromRight (8);
    folders.setBounds (bottom.removeFromLeft (150).withSizeKeepingCentre (150, 34));
    bottom.removeFromLeft (10);
    news.setBounds (bottom);
    list.setBounds (r);
}

} // namespace ek
