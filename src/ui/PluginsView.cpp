#include "PluginsView.h"

namespace ek
{

PluginsView::PluginsView()
{
    for (auto* l : { &folders, &files })
    {
        l->setRowHeight (30);
        l->setColour (juce::ListBox::backgroundColourId, theme::background);
        addAndMakeVisible (l);
    }
    folders.setTitle ("Plugin folders");
    files.setTitle ("Plugins found");
    for (auto* b : { &add, &remove, &up, &scan }) addAndMakeVisible (b);
    add.onClick = [this] { addFolder(); };
    remove.onClick = [this] { removeFolder(); };
    up.onClick = [this] { moveUp(); };
    scan.onClick = [this] { plugins->scan (true); };
    news.setFont (theme::body (14.5f));
    news.setColour (juce::Label::textColourId, theme::dim);
    addAndMakeVisible (news);
    plugins->addChangeListener (this);
    setSize (680, 560);
    update();
}

PluginsView::~PluginsView() { plugins->removeChangeListener (this); }

void PluginsView::update()
{
    lines.clear();
    int good = 0, faulty = 0;
    for (const auto& f : plugins->files())
    {
        for (const auto& d : f.plugins) { lines.push_back ({ d.name, (d.manufacturerName.isEmpty() ? juce::String() : d.manufacturerName + ", ") + (d.isInstrument ? "instrument" : "effect"), false }); ++good; }
        if (f.plugins.empty()) { lines.push_back ({ juce::File (f.path).getFileNameWithoutExtension(), "doesn't work here", true }); ++faulty; }
    }
    std::sort (lines.begin(), lines.end(), [] (auto& a, auto& b) { return a.name.compareNatural (b.name) < 0; });
    folders.updateContent();
    files.updateContent();
    folders.repaint();
    files.repaint();

    const auto chosen = folders.getSelectedRow();
    remove.setEnabled (chosen >= 0);
    up.setEnabled (chosen > 0);
    scan.setEnabled (! plugins->isScanning());
    const auto now = plugins->scanned();
    news.setText (plugins->isScanning() ? (now.isEmpty() ? juce::String ("Looking...") : "Looking at " + now + "...")
                                        : juce::String (good) + (good == 1 ? " plugin" : " plugins") + (faulty > 0 ? ", and " + juce::String (faulty) + " that can't be used. \"Scan again\" gives them another chance." : "."),
                  juce::dontSendNotification);
}

void PluginsView::addFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a folder with plugins", juce::File::getSpecialLocation (juce::File::userHomeDirectory));
    juce::Component::SafePointer<PluginsView> self (this);
    using B = juce::FileBrowserComponent;
    chooser->launchAsync (B::openMode | B::canSelectDirectories, [self] (const juce::FileChooser& c)
    {
        if (self == nullptr || c.getResult() == juce::File()) return;
        auto all = self->plugins->folders();
        all.add (c.getResult().getFullPathName());
        self->plugins->setFolders (all);
    });
}

void PluginsView::removeFolder()
{
    auto all = plugins->folders();
    if (! juce::isPositiveAndBelow (folders.getSelectedRow(), all.size())) return;
    all.remove (folders.getSelectedRow());
    folders.deselectAllRows();
    plugins->setFolders (all);
}

void PluginsView::moveUp()
{
    auto all = plugins->folders();
    const auto i = folders.getSelectedRow();
    if (i < 1) return;
    all.move (i, i - 1);
    plugins->setFolders (all);
    folders.selectRow (i - 1);
}

void PluginsView::Folders::paintListBoxItem (int i, juce::Graphics& g, int w, int h, bool selected)
{
    if (selected) { g.setColour (theme::raised); g.fillRect (0, 0, w, h); }
    const auto path = view.plugins->folders()[i];
    const auto isThere = juce::File::isAbsolutePath (path) && juce::File (path).isDirectory();
    g.setColour (isThere ? theme::text : theme::dim);
    g.setFont (theme::body (15.0f));
    g.drawText (path + (isThere ? "" : "  (not there)"), 10, 0, w - 20, h, juce::Justification::centredLeft);
}

void PluginsView::Files::paintListBoxItem (int i, juce::Graphics& g, int w, int h, bool)
{
    if (! juce::isPositiveAndBelow (i, (int) view.lines.size())) return;
    const auto& l = view.lines[(size_t) i];
    g.setColour (l.isFaulty ? theme::danger : theme::text);
    g.setFont (theme::body (15.0f));
    g.drawText (l.name, 10, 0, w / 2 - 10, h, juce::Justification::centredLeft);
    g.setColour (theme::dim);
    g.setFont (theme::body (14.5f));
    g.drawText (l.about, w / 2, 0, w / 2 - 10, h, juce::Justification::centredRight);
}

void PluginsView::paint (juce::Graphics& g)
{
    g.fillAll (theme::panel);
    g.setColour (theme::text);
    g.setFont (theme::body (17.0f, true));
    g.drawText ("Folders to look in", 16, 10, 300, 30, juce::Justification::centredLeft);
    g.drawText ("Plugins", 16, files.getY() - 34, 300, 30, juce::Justification::centredLeft);
}

void PluginsView::resized()
{
    auto r = getLocalBounds().reduced (16, 10);
    r.removeFromTop (34);
    auto top = r.removeFromTop (170);
    auto buttons = top.removeFromRight (120);
    folders.setBounds (top.withTrimmedRight (10));
    for (auto* b : { &add, &remove, &up }) { b->setBounds (buttons.removeFromTop (34)); buttons.removeFromTop (8); }
    r.removeFromTop (40);
    auto bottom = r.removeFromBottom (44);
    scan.setBounds (bottom.removeFromRight (120).withSizeKeepingCentre (120, 34));
    news.setBounds (bottom);
    files.setBounds (r);
}

} // namespace ek
