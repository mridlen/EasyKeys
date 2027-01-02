#include "ModulePanel.h"
#include "PatternGrid.h"
#include "SequencerGrid.h"
#include "EffectViews.h"
#include "../instruments/VoiceModule.h"
#include <numeric>

namespace ek
{

/** A box to type in, for an instrument that has words. */
class WordsBox final : public juce::Component, private juce::Timer
{
public:
    explicit WordsBox (const Graph& g) : words (g.words), setWords (g.setWords)
    {
        editor.setMultiLine (true, true);
        editor.setReturnKeyStartsNewLine (false);
        editor.setTabKeyUsedAsCharacter (false);
        editor.setInputRestrictions (VoiceModule::mostLetters);
        editor.setFont (theme::body (18.0f));
        editor.setTitle ("Words");
        editor.setTextToShowWhenEmpty ("Type something to sing", theme::dim);
        editor.setText (words(), false);
        editor.onTextChange = [this] { setWords (editor.getText()); };
        // The computer's keys play notes again after this
        editor.onReturnKey = editor.onEscapeKey = [this] { editor.giveAwayKeyboardFocus(); };
        addAndMakeVisible (editor);
        startTimerHz (4);
    }
    void resized() override { editor.setBounds (getLocalBounds()); }

private:
    void timerCallback() override { if (words() != editor.getText()) editor.setText (words(), false); } // another sound was chosen
    std::function<juce::String()> words;
    std::function<void (const juce::String&)> setWords;
    juce::TextEditor editor;
};

/** One of many to choose, such as the instruments in a SoundFont. */
class ChoiceList final : public juce::Component, private juce::ListBoxModel, private juce::Timer
{
public:
    ChoiceList (const Graph& g, juce::Colour c) : items (g.items), chosen (g.chosen), choose (g.choose), accent (c), names (items())
    {
        list.setModel (this);
        list.setRowHeight (30);
        list.setTitle ("Instruments");
        list.setWantsKeyboardFocus (false); // the computer's keys play notes
        list.setColour (juce::ListBox::backgroundColourId, theme::background);
        addAndMakeVisible (list);
        refresh();
        startTimerHz (4);
    }
    ~ChoiceList() override { list.setModel (nullptr); }
    void resized() override { list.setBounds (getLocalBounds()); refresh(); }

private:
    int getNumRows() override { return names.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override
    {
        const auto isIt = row == now;
        if (isIt) { g.setColour (accent.withAlpha (0.25f)); g.fillRoundedRectangle (2.0f, 1.0f, (float) w - 4.0f, (float) h - 2.0f, 4.0f); }
        g.setColour (isIt ? theme::text : theme::dim);
        g.setFont (theme::body (17.0f, isIt));
        g.drawText (names[row], 10, 0, w - 16, h, juce::Justification::centredLeft);
    }
    void listBoxItemClicked (int row, const juce::MouseEvent&) override { choose (row); timerCallback(); }
    void timerCallback() override
    {
        if (auto is = items(); is != names) { names = std::move (is); now = -1; list.updateContent(); }
        if (chosen() != now) refresh();
    }
    void refresh() { now = chosen(); if (now >= 0 && getHeight() > 0) list.scrollToEnsureRowIsOnscreen (now); list.repaint(); }

    std::function<juce::StringArray()> items;
    std::function<int()> chosen;
    std::function<void (int)> choose;
    const juce::Colour accent;
    juce::StringArray names;
    int now = -1;
    juce::ListBox list;
};

class ModulePanel::SectionView final : public juce::Component
{
public:
    SectionView (Module& m, const Section& s, juce::Colour colour) : title (s.title), weight (s.width), isDrawing (s.graph.type == Graph::Type::drawing), isMatrix (s.graph.type == Graph::Type::matrix || s.graph.type == Graph::Type::sequence || isView (s.graph.type)), accent (colour),
                                                  columns (s.columns), ruled (s.ruled)
    {
        for (const auto& line : s.grid)
        {
            auto& row = grid.emplace_back();
            for (const auto& c : line)
            {
                auto& cell = row.emplace_back();
                cell.text = c.text;
                cell.span = c.span;
                if (c.graph.type != Graph::Type::none)
                {
                    cell.graph = std::make_unique<GraphView> (m, c.graph, accent);
                    addAndMakeVisible (*cell.graph);
                }
                for (const auto& k : c.controls)
                    if (auto control = make (m, k)) cell.controls.push_back (std::move (control));
            }
        }
        if (s.corner.param.isNotEmpty()) corner = make (m, s.corner);

        if (s.graph.type != Graph::Type::none)
        {
            if (auto* arp = dynamic_cast<Arpeggiator*> (&m); arp != nullptr && s.graph.type == Graph::Type::arpeggio)
                graph = std::make_unique<PatternGrid> (*arp, accent);
            else if (auto* seq = dynamic_cast<Sequencer*> (&m); seq != nullptr && s.graph.type == Graph::Type::sequence)
                graph = std::make_unique<SequencerGrid> (*seq, accent);
            else if (s.graph.type == Graph::Type::faders)
                graph = std::make_unique<FadersView> (m, s.graph, accent);
            else if (auto* eq = dynamic_cast<ParametricEq*> (&m); eq != nullptr && s.graph.type == Graph::Type::bands)
                graph = std::make_unique<BandsView> (*eq, accent);
            else if (auto* delay = dynamic_cast<DelayAdvanced*> (&m); delay != nullptr && s.graph.type == Graph::Type::inside)
                graph = std::make_unique<InsideView> (*delay, accent);
            else if (s.graph.type == Graph::Type::words)
                graph = std::make_unique<WordsBox> (s.graph);
            else if (s.graph.type == Graph::Type::list)
                graph = std::make_unique<ChoiceList> (s.graph, accent);
            else
                graph = std::make_unique<GraphView> (m, s.graph, accent);
            addAndMakeVisible (*graph);
        }
        for (const auto& line : s.lines)
        {
            auto& row = lines.emplace_back();
            for (const auto& c : line)
                if (auto control = make (m, c)) row.push_back (std::move (control));
        }
    }

    /** Height without the graph, which takes whatever is left. */
    int fixedHeight() const
    {
        if (! grid.empty()) return gridTop + (int) grid.size() * cellHeight() + 6;
        int h = padding * 2 + titleHeight;
        for (const auto& l : lines) h += lineHeight (l) + lineGap;
        return h;
    }

    /** The least it can do with: a picture of the sound may go when there is no room for it, but not what is written or played in. */
    int leastHeight() const { return fixedHeight() + (graph != nullptr && ! isPicture() ? leastOfGraph() + lineGap : 0); }

    int linesOfKnobs() const { return grid.empty() ? (int) std::count_if (lines.begin(), lines.end(), hasKnob) : (int) grid.size(); }

    int knobHeight = Knob::height;  // less where a page is too full for the window
    bool lastLineLow = false;       // level with the knobs of its neighbours, which have a graph above them

    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), theme::corner);
        g.setColour (theme::text);
        g.setFont (theme::label (16.0f, true));
        g.drawText (title, getLocalBounds().reduced (padding + 2, padding).removeFromTop (titleHeight - 4), juce::Justification::centredLeft);
        for (size_t y = 0; y < grid.size(); ++y)
        {
            if (ruled && y > 0)
            {
                g.setColour (theme::line.withAlpha (0.6f));
                g.fillRect (padding + 1, rowTop (y) - 3, getWidth() - 2 * padding - 2, 1);
            }
            size_t column = 0;
            for (auto& c : grid[y])
            {
                const auto r = place (y, column, c.span);
                column += (size_t) c.span;
                if (c.text.isEmpty()) continue;
                const auto isNumber = c.graph == nullptr && c.text.containsOnly ("0123456789");
                g.setColour (isNumber ? accent : theme::dim);
                g.setFont (isNumber ? theme::label (22.0f, true) : theme::label (14.5f));
                if (c.graph != nullptr) g.drawText (c.text, r.reduced (2, 0).withHeight (graphNameHeight), juce::Justification::centredLeft);
                else                    g.drawText (c.text, r.withHeight (2 * dialCentre()), isNumber ? juce::Justification::centredLeft : juce::Justification::centred);
            }
        }
    }

    void resized() override
    {
        if (! grid.empty()) return layGrid();
        auto r = getLocalBounds().reduced (padding);
        r.removeFromTop (titleHeight);
        if (graph)
        {
            // The knobs first: the picture has what they leave, and goes if that is nothing to look at
            const auto left = getHeight() - fixedHeight() - lineGap;
            graph->setVisible (! isPicture() || left >= leastPicture);
            if (graph->isVisible())
            {
                graph->setBounds (r.removeFromTop (juce::jmax (isPicture() ? leastPicture : leastGraph, left)));
                r.removeFromTop (lineGap);
            }
        }
        for (auto& l : lines)
        {
            if (lastLineLow && graph == nullptr && lines.size() > 1 && &l == &lines.back())
                r.removeFromTop (juce::jmax (0, r.getHeight() - lineHeight (l) - lineGap));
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
    const bool isDrawing; // done by the player, so that it stays
    const bool isMatrix; // or the sequencer's grid, or an effect's own view: may take the whole page, when it has it to itself
    static bool isView (Graph::Type t) { return t == Graph::Type::faders || t == Graph::Type::bands || t == Graph::Type::inside; }

private:
    using Line = std::vector<std::unique_ptr<juce::Component>>;
    static bool hasKnob (const Line& l) { return std::any_of (l.begin(), l.end(), [] (auto& c) { return dynamic_cast<Knob*> (c.get()) != nullptr; }); }
    int lineHeight (const Line& l) const { return hasKnob (l) ? knobHeight : 30; }
    int leastOfGraph() const
    {
        if (dynamic_cast<BandsView*> (graph.get()) != nullptr)  return BandsView::leastHeight;
        if (dynamic_cast<InsideView*> (graph.get()) != nullptr) return InsideView::leastHeight;
        return leastGraph;
    }
    bool isPicture() const { return ! isDrawing && dynamic_cast<GraphView*> (graph.get()) != nullptr; }
    static int ideal (juce::Component& c)
    {
        if (auto* s = dynamic_cast<Switch*> (&c)) return s->idealWidth();
        if (auto* s = dynamic_cast<Selector*> (&c)) return s->idealWidth();
        return dynamic_cast<Knob*> (&c) != nullptr ? 92 : 60;
    }

    //==============================================================================
    struct Place
    {
        std::vector<std::unique_ptr<juce::Component>> controls;
        std::unique_ptr<GraphView> graph;
        juce::String text;
        int span = 1;
    };

    std::unique_ptr<juce::Component> make (Module& m, const Control& k)
    {
        auto* p = m.findParam (k.param);
        if (p == nullptr) return {};
        auto control = makeControl (*p, k.label, accent, k.brief);
        addAndMakeVisible (*control);
        if (auto* other = m.findParam (k.onlyWhen))
        {
            const auto dim = [other, is = k.is, isNot = k.isNot, c = control.get()] { c->setAlpha ((other->choiceIndex() == is) != isNot ? 1.0f : 0.4f); };
            dim();
            watchers.push_back (std::make_unique<ParamWatcher> (std::vector<Param*> { other }, dim));
        }
        return control;
    }

    int rowHeight() const { return (getHeight() - gridTop - 6) / (int) grid.size(); }
    int rowTop (size_t row) const { return gridTop + (int) row * rowHeight(); }

    /** Where a cell is. The columns are at the same places in every row. */
    juce::Rectangle<int> place (size_t row, size_t column, int span) const
    {
        const auto upTo = [this] (size_t n) { return std::accumulate (columns.begin(), columns.begin() + (std::ptrdiff_t) juce::jmin (n, columns.size()), 0.0f); };
        const auto scale = (float) (getWidth() - 2 * gridPadding) / upTo (columns.size());
        const auto left = gridPadding + juce::roundToInt (scale * upTo (column)), right = gridPadding + juce::roundToInt (scale * upTo (column + (size_t) span));
        const auto spare = (rowHeight() - cellHeight()) / 2; // what is in a row stays together in the middle of it
        return { left, rowTop (row) + spare, right - left, cellHeight() - 3 };
    }

    void layGrid()
    {
        for (size_t y = 0; y < grid.size(); ++y)
        {
            size_t column = 0;
            for (auto& c : grid[y])
            {
                const auto r = place (y, column, c.span);
                column += (size_t) c.span;
                if (c.graph != nullptr) c.graph->setBounds (r.reduced (2, 0).withTrimmedTop (graphNameHeight).withTrimmedBottom (3));
                const auto stacked = c.controls.size() > 1;
                auto top = r.getY() + (stacked ? 2 : dialCentre() - controlHeight / 2);
                for (auto& k : c.controls)
                {
                    if (dynamic_cast<Knob*> (k.get()) != nullptr) { k->setBounds (r); continue; }
                    k->setBounds (r.reduced (2, 0).withY (top).withHeight (controlHeight));
                    top += controlHeight + 5;
                }
            }
        }
        if (auto* s = dynamic_cast<Switch*> (corner.get()))
            s->setBounds (getLocalBounds().removeFromTop (gridTop - 1).withTrimmedTop (3).withTrimmedRight (gridPadding).removeFromRight (s->idealWidth()));
    }

    static constexpr int padding = 9, titleHeight = 24, lineGap = 6;
    static constexpr int gridTop = 28, gridPadding = 8, controlHeight = 30, graphNameHeight = 17,
                         leastPicture = 24, leastGraph = 40;
    int cellHeight() const { return knobHeight + 3; }
    int dialCentre() const { return (knobHeight - 20) / 2; } // where a knob's dial has its middle, for what is beside it
    juce::Colour accent;
    std::vector<Line> lines;
    const std::vector<float> columns;
    const bool ruled;
    std::vector<std::vector<Place>> grid;
    std::unique_ptr<juce::Component> corner;
    std::vector<std::unique_ptr<ParamWatcher>> watchers; // after the controls they dim

public:
    int gridRows() const { return (int) grid.size(); }
};

ModulePanel::ModulePanel (Module& m) : ModulePanel (m, m.panel(), { m.info.name, m.info.tagline, juce::Colour (m.info.accent) }) {}

ModulePanel::ModulePanel (Module& m, std::vector<Page> p, Look l) : module (m), pages (std::move (p)), look (std::move (l))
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
                      : remedy == Module::Remedy::chooseImpulse || remedy == Module::Remedy::chooseRecording || remedy == Module::Remedy::chooseCapture || remedy == Module::Remedy::chooseCaptureOrImpulse || remedy == Module::Remedy::chooseSoundFont ? "Choose a file..." : "Switch inputs live");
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
            views.push_back (std::make_unique<SectionView> (module, s, look.accent));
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
    const auto accent = look.accent;
    auto header = getLocalBounds().removeFromTop (headerHeight - 4);
    const auto font = theme::body (21.0f, true);
    g.setFont (font);
    g.setColour (accent);
    g.drawText (look.name, header, juce::Justification::centredLeft);
    header.removeFromLeft ((int) juce::GlyphArrangement::getStringWidth (font, look.name) + 12);
    g.setFont (theme::body (14.5f));
    g.setColour (status.isEmpty() ? theme::dim : theme::text);
    const auto about = madeBy.isEmpty() ? look.about : look.about + ": " + madeBy;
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

    // A page too full for the window, as when a backing track's bar is there too, has smaller knobs: all of them alike
    int least = gap * ((int) rows.size() - 1), knobLines = 0;
    for (auto& row : rows)
    {
        int h = 0, lines = 0;
        for (auto& s : row) { s->knobHeight = Knob::height; h = juce::jmax (h, s->leastHeight()); lines = juce::jmax (lines, s->linesOfKnobs()); }
        least += h;
        knobLines += lines;
    }
    if (const auto over = least - area.getHeight(); over > 0 && knobLines > 0)
        for (auto& row : rows)
            for (auto& s : row) s->knobHeight = juce::jmax (Knob::height - 20, Knob::height - (over + knobLines - 1) / knobLines);

    // Rows get the height they need; what remains is shared by rows that contain a graph
    std::vector<int> heights, gridLines;
    int graphRows = 0, gridRows = 0, used = gap * ((int) rows.size() - 1);
    for (auto& row : rows)
    {
        int h = 0;
        bool hasGraph = false;
        for (auto& s : row) { h = juce::jmax (h, s->fixedHeight()); hasGraph |= s->graph != nullptr; }
        for (auto& s : row) s->lastLineLow = hasGraph;
        int lines = 0; // of a grid, which grow with the window, but not so far that they fall apart
        for (auto& s : row) lines = juce::jmax (lines, s->gridRows());
        gridLines.push_back (lines);
        gridRows += lines;
        heights.push_back (hasGraph ? -h : h);
        graphRows += hasGraph;
        used += h;
    }
    // A matrix alone on its page has all of it, so that its cells are big enough to touch
    const auto alone = rows.size() == 1 && std::any_of (rows[0].begin(), rows[0].end(), [] (auto& s) { return s->isMatrix; });
    const auto spare = graphRows > 0 ? juce::jlimit (0, alone ? juce::jmax (260, area.getHeight()) : 260, (area.getHeight() - used) / graphRows) : 0;

    if (graphRows == 0 && gridRows > 0)
        for (size_t i = 0; i < rows.size(); ++i)
            heights[i] += gridLines[i] * juce::jlimit (0, 40, (area.getHeight() - used) / gridRows);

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
