#include "ModulePanel.h"
#include "PatternGrid.h"

namespace ek
{

class ModulePanel::SectionView final : public juce::Component
{
public:
    SectionView (Module& m, const Section& s) : title (s.title), weight (s.width), isMatrix (s.graph.type == Graph::Type::matrix), accent (m.info.accent)
    {
        if (s.graph.type != Graph::Type::none)
        {
            if (auto* arp = dynamic_cast<Arpeggiator*> (&m); arp != nullptr && s.graph.type == Graph::Type::arpeggio)
                graph = std::make_unique<PatternGrid> (*arp, accent);
            else
                graph = std::make_unique<GraphView> (m, s.graph, accent);
            addAndMakeVisible (*graph);
        }
        for (const auto& line : s.lines)
        {
            auto& row = lines.emplace_back();
            for (const auto& c : line)
                if (auto* p = m.findParam (c.param))
                {
                    row.push_back (makeControl (*p, c.label, accent));
                    addAndMakeVisible (*row.back());
                }
        }
    }

    /** Height without the graph, which takes whatever is left. */
    int fixedHeight() const
    {
        int h = padding * 2 + titleHeight;
        for (const auto& l : lines) h += lineHeight (l) + lineGap;
        return h;
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), theme::corner);
        g.setColour (theme::text);
        g.setFont (theme::label (16.0f, true));
        g.drawText (title, getLocalBounds().reduced (padding + 2, padding).removeFromTop (titleHeight - 4), juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (padding);
        r.removeFromTop (titleHeight);
        if (graph)
        {
            graph->setBounds (r.removeFromTop (juce::jmax (40, getHeight() - fixedHeight() - lineGap)));
            r.removeFromTop (lineGap);
        }
        for (auto& l : lines)
        {
            auto row = r.removeFromTop (lineHeight (l));
            r.removeFromTop (lineGap);
            if (l.empty()) continue;

            // Knobs keep their width, switches and selectors the width of their text; all squeezed alike if need be.
            // A line with a knob in it is a knob's height, whatever comes first in it.
            const auto tall = hasKnob (l);
            int wanted = ((int) l.size() - 1) * 5;
            for (auto& c : l) wanted += ideal (*c);
            const auto scale = juce::jmin (1.0f, (float) row.getWidth() / (float) wanted);
            row = row.withSizeKeepingCentre (juce::jmin (wanted, row.getWidth()), row.getHeight());
            for (auto& c : l)
            {
                auto slot = row.removeFromLeft ((int) ((float) ideal (*c) * scale));
                row.removeFromLeft (5);
                c->setBounds (tall && dynamic_cast<Knob*> (c.get()) == nullptr ? slot.withSizeKeepingCentre (slot.getWidth(), 30) : slot);
            }
        }
    }

    const juce::String title;
    const float weight;
    std::unique_ptr<juce::Component> graph;
    const bool isMatrix; // may take the whole page, when it has it to itself

private:
    using Line = std::vector<std::unique_ptr<juce::Component>>;
    static bool hasKnob (const Line& l) { return std::any_of (l.begin(), l.end(), [] (auto& c) { return dynamic_cast<Knob*> (c.get()) != nullptr; }); }
    static int lineHeight (const Line& l) { return hasKnob (l) ? Knob::height : 30; }
    static int ideal (juce::Component& c)
    {
        if (auto* s = dynamic_cast<Switch*> (&c)) return s->idealWidth();
        if (auto* s = dynamic_cast<Selector*> (&c)) return s->idealWidth();
        return dynamic_cast<Knob*> (&c) != nullptr ? 92 : 60;
    }

    static constexpr int padding = 9, titleHeight = 24, lineGap = 6;
    juce::Colour accent;
    std::vector<Line> lines;
};

ModulePanel::ModulePanel (Module& m) : module (m), pages (m.panel()) 
{
    status = module.status();
    madeBy = module.madeBy();
    fix.setWantsKeyboardFocus (false);
    fix.onClick = [this] { if (onRemedy) onRemedy (remedy); };
    addChildComponent (fix);
    presets.setWantsKeyboardFocus (false);
    presets.setTitle ("Presets of " + module.info.name);
    presets.onClick = [this] { if (onPresets) onPresets (presets); };
    addChildComponent (presets);
    surprise.setWantsKeyboardFocus (false);
    surprise.setTitle ("A new sound for " + module.info.name);
    surprise.setTooltip ("A new sound, changing only what can't spoil it");
    surprise.onClick = [this] { if (onSurprise) onSurprise (surprise); };
    addChildComponent (surprise);
    showRemedy();
    showPage (0);
    startTimerHz (4);
}

void ModulePanel::showRemedy()
{
    remedy = module.remedy();
    fix.setVisible (remedy != Module::Remedy::none);
    fix.setButtonText (remedy == Module::Remedy::addVoice ? "Add a microphone" : remedy == Module::Remedy::getSamples ? "Download..."
                      : remedy == Module::Remedy::chooseImpulse ? "Choose a file..." : "Switch inputs live");
    resized(); // the Presets button goes beside it
}

void ModulePanel::timerCallback()
{
    if (module.remedy() != remedy) showRemedy();
    auto s = module.status(), m = module.madeBy();
    if (s == status && m == madeBy) return;
    status = std::move (s);
    madeBy = std::move (m);
    repaint();
}

ModulePanel::~ModulePanel() = default;

void ModulePanel::setOnPresets (std::function<void (juce::Component&)> f)
{
    onPresets = std::move (f);
    presets.setVisible (onPresets != nullptr);
    resized();
    repaint();
}

void ModulePanel::setOnSurprise (std::function<void (juce::Component&)> f)
{
    onSurprise = std::move (f);
    surprise.setVisible (onSurprise != nullptr);
    resized();
    repaint();
}

int ModulePanel::headerRight() const
{
    if (surprise.isVisible()) return surprise.getX() - 8;
    if (presets.isVisible()) return presets.getX() - 8;
    if (pages.size() > 1)    return tabArea (0).getX() - 8;
    if (fix.isVisible())     return fix.getX() - 8;
    return getWidth();
}

void ModulePanel::showPage (int i)
{
    page = juce::jlimit (0, (int) pages.size() - 1, i);
    rows.clear();
    for (const auto& row : pages[(size_t) page].rows)
    {
        auto& views = rows.emplace_back();
        for (const auto& s : row)
        {
            views.push_back (std::make_unique<SectionView> (module, s));
            addAndMakeVisible (*views.back());
        }
    }
    resized();
    repaint();
}

juce::Rectangle<int> ModulePanel::tabArea (int i) const
{
    const auto w = juce::jlimit (54, 96, (getWidth() - 480) / (int) pages.size());
    return { getWidth() - w * ((int) pages.size() - i), 2, w, headerHeight - 8 };
}

void ModulePanel::mouseDown (const juce::MouseEvent& e)
{
    if (pages.size() > 1)
        for (int i = 0; i < (int) pages.size(); ++i)
            if (tabArea (i).contains (e.getPosition()) && i != page) return showPage (i);
}

void ModulePanel::paint (juce::Graphics& g)
{
    const auto accent = juce::Colour (module.info.accent);
    auto header = getLocalBounds().removeFromTop (headerHeight - 4);
    const auto font = theme::body (21.0f, true);
    g.setFont (font);
    g.setColour (accent);
    g.drawText (module.info.name, header, juce::Justification::centredLeft);
    header.removeFromLeft ((int) juce::GlyphArrangement::getStringWidth (font, module.info.name) + 12);
    g.setFont (theme::body (14.5f));
    g.setColour (status.isEmpty() ? theme::dim : theme::text);
    const auto about = madeBy.isEmpty() ? module.info.tagline : module.info.tagline + ": " + madeBy;
    header.setRight (headerRight());
    g.drawText (status.isEmpty() ? about : status, header.translated (0, 2), juce::Justification::centredLeft);

    if (pages.size() < 2) return;
    for (int i = 0; i < (int) pages.size(); ++i)
    {
        const auto r = tabArea (i);
        g.setFont (theme::label (17.0f, true));
        g.setColour (i == page ? theme::text : theme::dim);
        g.drawText (pages[(size_t) i].title, r, juce::Justification::centred);
        if (i == page) { g.setColour (accent); g.fillRect (r.withTop (r.getBottom() - 3).reduced (14, 0)); }
    }
}

void ModulePanel::resized()
{
    fix.setBounds (getWidth() - 170, 2, 170, headerHeight - 8);
    const auto beforeTabs = pages.size() > 1 ? tabArea (0).getX() : fix.isVisible() ? fix.getX() : getWidth();
    presets.setBounds (beforeTabs - 8 - 86, 3, 86, headerHeight - 10);
    surprise.setBounds ((presets.isVisible() ? presets.getX() : beforeTabs) - 8 - 96, 3, 96, headerHeight - 10);
    if (rows.empty() || getWidth() <= 0) return;
    auto area = getLocalBounds().withTrimmedTop (headerHeight);

    // Rows get the height they need; what remains is shared by rows that contain a graph
    std::vector<int> heights;
    int graphRows = 0, used = gap * ((int) rows.size() - 1);
    for (auto& row : rows)
    {
        int h = 0;
        bool hasGraph = false;
        for (auto& s : row) { h = juce::jmax (h, s->fixedHeight()); hasGraph |= s->graph != nullptr; }
        heights.push_back (hasGraph ? -h : h);
        graphRows += hasGraph;
        used += h;
    }
    // A matrix alone on its page has all of it, so that its cells are big enough to touch
    const auto alone = rows.size() == 1 && std::any_of (rows[0].begin(), rows[0].end(), [] (auto& s) { return s->isMatrix; });
    const auto spare = graphRows > 0 ? juce::jlimit (50, alone ? juce::jmax (260, area.getHeight()) : 260, (area.getHeight() - used) / graphRows) : 0;

    for (size_t i = 0; i < rows.size(); ++i)
    {
        auto r = area.removeFromTop (heights[i] < 0 ? -heights[i] + spare : heights[i]);
        area.removeFromTop (gap);
        float total = 0.0f;
        for (auto& s : rows[i]) total += s->weight;
        const auto width = (float) (r.getWidth() - gap * ((int) rows[i].size() - 1));
        for (auto& s : rows[i])
        {
            s->setBounds (s == rows[i].back() ? r : r.removeFromLeft (juce::roundToInt (width * s->weight / total)));
            r.removeFromLeft (gap);
        }
    }
}

} // namespace ek
