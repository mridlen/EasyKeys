#include "Graphs.h"

namespace ek
{

static std::vector<Param*> lookUp (Module& m, const juce::StringArray& ids)
{
    std::vector<Param*> v;
    for (auto& id : ids) if (auto* p = m.findParam (id)) v.push_back (p);
    return v;
}

/** One direction of dragging, as something MIDI learn can see. Draws nothing and lets the mouse
    through to the graph, so the graph is dragged as before. */
class GraphView::Axis final : public juce::Component, public ParamControl
{
public:
    explicit Axis (Param& p) : param (p) { setInterceptsMouseClicks (false, false); }
    Param& controlled() override { return param; }

private:
    Param& param;
};

GraphView::~GraphView() = default;

std::vector<juce::Component*> GraphView::learnable() const
{
    std::vector<juce::Component*> all;
    for (auto& a : axes) all.push_back (a.get());
    return all;
}

void GraphView::resized()
{
    constexpr int edge = 20;
    auto r = getLocalBounds();
    for (auto& a : axes)
    {
        const auto isX = &a->controlled() == module.findParam (graph.dragX);
        if (axes.size() == 1) a->setBounds (r);
        else if (isX)         a->setBounds (r.withTrimmedRight (edge).removeFromBottom (edge));
        else                  a->setBounds (r.removeFromRight (edge));
    }
}

GraphView::GraphView (Module& m, Graph g, juce::Colour c)
    : module (m), graph (std::move (g)), accent (c), watcher (lookUp (m, graph.watched), [this] { repaint(); })
{
    if (graph.type == Graph::Type::curve || graph.type == Graph::Type::picture)
        for (const auto& id : { graph.dragX, graph.dragY })
            if (auto* p = id.isNotEmpty() ? m.findParam (id) : nullptr)
            {
                axes.push_back (std::make_unique<Axis> (*p));
                addAndMakeVisible (*axes.back());
            }
    const auto draggable = graph.type == Graph::Type::envelope || graph.type == Graph::Type::drawbars || graph.type == Graph::Type::matrix || graph.type == Graph::Type::drawing
                        || ! graph.markers.isEmpty() || graph.dragX.isNotEmpty() || graph.dragY.isNotEmpty();
    if (graph.live) startTimerHz (30);
    setInterceptsMouseClicks (draggable, false);
    if (draggable && graph.type != Graph::Type::envelope && graph.type != Graph::Type::drawbars && graph.type != Graph::Type::matrix && graph.type != Graph::Type::drawing)
        setMouseCursor (juce::MouseCursor::UpDownLeftRightResizeCursor);
}

void GraphView::paint (juce::Graphics& g)
{
    g.setColour (theme::background);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), theme::corner - 2.0f);
    if (graph.type == Graph::Type::curve)         paintCurve (g);
    else if (graph.type == Graph::Type::picture)  graph.picture (g, plot());
    else if (graph.type == Graph::Type::drawbars) paintDrawbars (g);
    else if (graph.type == Graph::Type::matrix)   paintMatrix (g);
    else if (graph.type == Graph::Type::drawing)  paintDrawing (g);
    else                                          paintEnvelope (g);
}

void GraphView::paintCurve (juce::Graphics& g)
{
    const auto r = plot();
    const auto base = graph.bipolar ? r.getCentreY() : r.getBottom();
    g.setColour (theme::line.withAlpha (0.7f));
    g.drawHorizontalLine ((int) base, r.getX(), r.getRight());

    juce::Path p;
    const auto n = juce::jmax (2, (int) r.getWidth());
    for (int i = 0; i <= n; ++i)
    {
        const auto x = (float) i / (float) n;
        const auto y = r.getBottom() - juce::jlimit (0.0f, 1.0f, graph.curve (x)) * r.getHeight();
        if (i == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) i, y);
    }

    auto fill = p;
    fill.lineTo (r.getRight(), base);
    fill.lineTo (r.getX(), base);
    fill.closeSubPath();
    g.setColour (accent.withAlpha (0.16f));
    g.fillPath (fill);
    g.setColour (accent);
    g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));
}

std::array<juce::Point<float>, 3> GraphView::envelopePoints() const
{
    const auto r = plot();
    const auto unit = r.getWidth() / 3.4f;
    const auto a = adsr (0)->get(), d = adsr (1)->get(), s = adsr (2)->get(), rel = adsr (3)->get();
    const auto sustainY = r.getBottom() - s * r.getHeight();
    const juce::Point<float> attack { r.getX() + a * unit, r.getY() };
    const juce::Point<float> decay { attack.x + d * unit, sustainY };
    // Sustain is held for a fixed stretch, since it lasts for as long as the key does
    return { attack, decay, { decay.x + unit * 0.4f + rel * unit, r.getBottom() } };
}

void GraphView::paintEnvelope (juce::Graphics& g)
{
    const auto r = plot();
    const auto pts = envelopePoints();
    const auto holdEnd = juce::Point<float> { pts[1].x + r.getWidth() / 3.4f * 0.4f, pts[1].y };

    juce::Path p;
    p.startNewSubPath (r.getBottomLeft());
    p.lineTo (pts[0]);
    p.quadraticTo ({ pts[0].x + (pts[1].x - pts[0].x) * 0.3f, pts[1].y + (pts[0].y - pts[1].y) * 0.25f }, pts[1]);
    p.lineTo (holdEnd);
    p.quadraticTo ({ holdEnd.x + (pts[2].x - holdEnd.x) * 0.3f, holdEnd.y + (pts[2].y - holdEnd.y) * 0.75f }, pts[2]);

    auto fill = p;
    fill.closeSubPath();
    g.setColour (accent.withAlpha (0.16f));
    g.fillPath (fill);
    g.setColour (accent);
    g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));

    for (int i = 0; i < 3; ++i)
    {
        const auto dot = juce::Rectangle<float> (9.0f, 9.0f).withCentre (pts[(size_t) i]);
        g.setColour (i == handle ? accent : theme::background);
        g.fillEllipse (dot);
        g.setColour (i == handle ? theme::text : accent);
        g.drawEllipse (dot, 1.8f);
    }
}

int GraphView::barAt (float x) const
{
    const auto r = plot();
    return juce::jlimit (0, graph.bars.size() - 1, (int) ((x - r.getX()) / r.getWidth() * (float) graph.bars.size()));
}

void GraphView::paintDrawbars (juce::Graphics& g)
{
    auto r = plot();
    const auto w = r.getWidth() / (float) graph.bars.size();
    const auto names = r.removeFromBottom (18.0f);
    const auto cap = juce::jmin (30.0f, r.getHeight() * 0.28f), travel = r.getHeight() - cap;
    for (int i = 0; i < graph.bars.size(); ++i)
    {
        const auto& p = module.param (graph.bars[i]);
        const auto box = juce::Rectangle<float> (r.getX() + w * (float) i, r.getY(), w, r.getHeight()).withSizeKeepingCentre (juce::jmin (40.0f, w - 6.0f), r.getHeight());
        const auto out = travel * p.get();
        g.setColour (theme::line.withAlpha (0.5f));
        for (int step = 0; step <= 8; ++step) g.fillRect (box.getX(), box.getY() + cap * 0.5f + travel * (float) step / 8.0f, box.getWidth(), 1.0f);

        const auto colour = juce::Colour (graph.barColours[(size_t) i]);
        g.setColour (theme::text.withAlpha (0.35f));
        g.fillRect (box.withHeight (out).reduced (box.getWidth() * 0.32f, 0.0f));
        const auto knob = box.withHeight (cap).translated (0.0f, out);
        g.setColour (i == handle ? colour.brighter (0.15f) : colour);
        g.fillRoundedRectangle (knob, 4.0f);
        g.setColour (colour.getPerceivedBrightness() > 0.5f ? theme::background : theme::text);
        g.setFont (theme::body (16.0f, true));
        g.drawText (p.text(), knob, juce::Justification::centred);

        g.setColour (theme::dim);
        g.setFont (theme::label (14.0f));
        g.drawText (p.spec.name, names.withX (r.getX() + w * (float) i).withWidth (w), juce::Justification::centredBottom);
    }
}

void GraphView::paintDrawing (juce::Graphics& g)
{
    const auto r = plot();
    const auto w = r.getWidth() / (float) graph.bars.size(), middle = r.getCentreY();
    g.setColour (theme::line);
    g.drawHorizontalLine ((int) middle, r.getX(), r.getRight());
    for (int i = 0; i < graph.bars.size(); ++i)
    {
        const auto y = r.getBottom() - module.param (graph.bars[i]).get() * r.getHeight();
        g.setColour (accent.withAlpha (i == handle ? 0.55f : 0.3f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (r.getX() + w * (float) i, juce::jmin (y, middle), r.getX() + w * (float) (i + 1) - 1.0f, juce::jmax (y, middle)));
        g.setColour (accent);
        g.fillRect (r.getX() + w * (float) i, y - 1.5f, w - 1.0f, 3.0f);
    }
}

/** Every bar between here and where it was before is set, so that a quick stroke leaves no gaps. */
void GraphView::draw (juce::Point<float> to)
{
    const auto r = plot();
    const auto heightOf = [&r] (float y) { return juce::jlimit (0.0f, 1.0f, (r.getBottom() - y) / r.getHeight()); };
    const auto a = barAt (drawnFrom.x), b = barAt (to.x);
    for (int i = juce::jmin (a, b); i <= juce::jmax (a, b); ++i)
    {
        const auto along = a == b ? 1.0f : (float) (i - a) / (float) (b - a);
        module.param (graph.bars[i]).set (heightOf (drawnFrom.y + (to.y - drawnFrom.y) * along));
    }
    drawnFrom = to;
    handle = b;
    repaint();
}

juce::Rectangle<float> GraphView::cellArea (int cell) const
{
    auto r = plot();
    r.removeFromTop (20.0f); // the names of the columns
    r.removeFromLeft (graph.rowNameWidth); // and of the rows
    const auto columns = juce::jmax (1, graph.columnNames.size()), rows = juce::jmax (1, graph.rowNames.size());
    const auto apart = graph.heardColumn ? 10.0f : 0.0f; // before the last column
    const auto w = (r.getWidth() - apart) / (float) columns, h = r.getHeight() / (float) rows;
    const auto column = cell % columns, row = cell / columns;
    const auto x = r.getX() + w * (float) column + (column == columns - 1 ? apart : 0.0f);
    return juce::Rectangle<float> (x, r.getY() + h * (float) row, w, h).reduced (2.0f);
}

int GraphView::cellAt (juce::Point<float> p) const
{
    for (int i = 0; i < graph.cells.size(); ++i) if (cellArea (i).expanded (2.0f).contains (p)) return i;
    return -1;
}

void GraphView::paintMatrix (juce::Graphics& g)
{
    const auto columns = juce::jmax (1, graph.columnNames.size());
    g.setFont (theme::label (14.0f, true));
    for (int c = 0; c < graph.columnNames.size(); ++c)
    {
        const auto r = cellArea (c);
        g.setColour (theme::dim);
        g.drawText (graph.columnNames[c], r.withY (plot().getY()).withHeight (18.0f), juce::Justification::centred);
    }
    for (int row = 0; row < graph.rowNames.size(); ++row)
    {
        const auto r = cellArea (row * columns);
        g.setColour (theme::dim);
        g.drawText (graph.rowNames[row], r.withX (plot().getX()).withWidth (graph.rowNameWidth - 2.0f),
                    graph.heardColumn ? juce::Justification::centred : juce::Justification::centredLeft);
    }
    g.setFont (theme::body (14.0f, true));
    for (int i = 0; i < graph.cells.size(); ++i)
    {
        const auto* p = module.findParam (graph.cells[i]);
        if (p == nullptr) continue;
        const auto r = cellArea (i);
        const auto heard = graph.heardColumn && i % columns == columns - 1, itself = graph.heardColumn && ! heard && i % columns == i / columns;
        const auto colour = heard ? theme::text : accent;
        const auto bothWays = p->spec.bipolar; // from -100% to 100%, with nothing in the middle
        const auto signedValue = bothWays ? 2.0f * p->get() - 1.0f : p->get(), v = std::abs (signedValue);
        g.setColour (theme::raised);
        g.fillRoundedRectangle (r, 4.0f);
        if (bothWays ? v >= 0.005f : v > 0.0f)
        {
            g.setColour ((signedValue < 0.0f ? colour.withRotatedHue (0.5f) : colour).withAlpha (0.18f + 0.7f * v));
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (v > 0.55f ? theme::background : theme::text);
            g.drawText (juce::String (juce::roundToInt (signedValue * 100.0f)), r, juce::Justification::centred);
        }
        if (i == handle || itself)
        {
            g.setColour (i == handle ? colour : theme::line);
            g.drawRoundedRectangle (r, 4.0f, i == handle ? 2.0f : 1.0f);
        }
    }
}

void GraphView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (graph.type == Graph::Type::matrix && wheel.deltaY != 0.0f)
    {
        if (const auto c = cellAt (e.position); c >= 0) module.param (graph.cells[c]).set (module.param (graph.cells[c]).get() + (wheel.deltaY > 0.0f ? 0.05f : -0.05f));
        return;
    }
    if (graph.type != Graph::Type::drawbars || wheel.deltaY == 0.0f) return;
    auto& p = module.param (graph.bars[barAt (e.position.x)]);
    p.set ((std::round (p.get() * 8.0f) + (wheel.deltaY > 0.0f ? -1.0f : 1.0f)) / 8.0f); // rolling down pulls it out
}

void GraphView::mouseMove (const juce::MouseEvent& e)
{
    if (graph.type == Graph::Type::matrix)
    {
        if (const auto c = cellAt (e.position); c != handle) { handle = c; repaint(); }
        return;
    }
    if (graph.type == Graph::Type::drawbars || graph.type == Graph::Type::drawing)
    {
        if (const auto b = barAt (e.position.x); b != handle) { handle = b; repaint(); }
        return;
    }
    if (! graph.markers.isEmpty())
    {
        const auto r = plot();
        const auto away = [&] (int i) { return std::abs (r.getX() + module.param (graph.markers[i]).get() * r.getWidth() - e.position.x); };
        int nearest = 0;
        // Of two that are in the same place, the one that can go to where the mouse is
        for (int i = 1; i < graph.markers.size(); ++i)
            if (away (i) < away (nearest) || (juce::approximatelyEqual (away (i), away (nearest)) && e.position.x > r.getX() + module.param (graph.markers[i]).get() * r.getWidth())) nearest = i;
        if (nearest != handle) { handle = nearest; repaint(); }
        return;
    }
    if (graph.type != Graph::Type::envelope) return;
    const auto pts = envelopePoints();
    int nearest = 0;
    for (int i = 1; i < 3; ++i)
        if (pts[(size_t) i].getDistanceFrom (e.position) < pts[(size_t) nearest].getDistanceFrom (e.position)) nearest = i;
    if (nearest != handle) { handle = nearest; repaint(); }
}

std::vector<Param*> GraphView::dragged() const
{
    if (graph.type == Graph::Type::matrix) return handle >= 0 ? lookUp (module, { graph.cells[handle] }) : std::vector<Param*> {};
    if (graph.type == Graph::Type::drawing) return lookUp (module, graph.bars);
    if (graph.type == Graph::Type::drawbars) return lookUp (module, { graph.bars[handle] });
    if (! graph.markers.isEmpty()) return lookUp (module, { graph.markers[juce::jmax (0, handle)] });
    if (graph.type != Graph::Type::envelope) return lookUp (module, { graph.dragX, graph.dragY });
    if (handle == 1) return { adsr (1), adsr (2) };
    return { adsr (handle == 2 ? 3 : 0) };
}

void GraphView::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && ! axes.empty()) return; // the menu for MIDI learn
    mouseMove (e); // a touch arrives without hovering first
    for (auto* p : dragged()) p->beginChangeGesture();
    if (! graph.markers.isEmpty()) { startX = module.param (graph.markers[juce::jmax (0, handle)]).get(); return; }
    if (graph.type == Graph::Type::drawing) { drawnFrom = e.position; draw (e.position); return; }
    if (graph.type == Graph::Type::matrix)
    {
        startY = handle >= 0 ? module.param (graph.cells[handle]).get() : 0.0f;
        return;
    }
    if (graph.type == Graph::Type::drawbars)
    {
        startY = module.param (graph.bars[handle]).get();
        return;
    }
    if (graph.type != Graph::Type::envelope)
    {
        startX = graph.dragX.isNotEmpty() ? module.param (graph.dragX).get() : 0.0f;
        startY = graph.dragY.isNotEmpty() ? module.param (graph.dragY).get() : 0.0f;
    }
    else
    {
        startX = adsr (handle == 2 ? 3 : handle)->get();
        startY = adsr (2)->get();
    }
}

void GraphView::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && ! axes.empty()) return; // the menu for MIDI learn
    if (graph.type == Graph::Type::drawing) return draw (e.position);
    const auto r = plot();
    const auto dx = (float) e.getDistanceFromDragStartX(), dy = (float) -e.getDistanceFromDragStartY() / r.getHeight();
    if (! graph.markers.isEmpty()) return module.param (graph.markers[juce::jmax (0, handle)]).set (startX + dx / r.getWidth());
    if (graph.type == Graph::Type::matrix)
    {
        // Up for more; slowly enough to set it finely
        if (handle >= 0 && e.getDistanceFromDragStart() > 4) module.param (graph.cells[handle]).set (startY - (float) e.getDistanceFromDragStartY() / 160.0f);
        return;
    }
    if (graph.type == Graph::Type::drawbars)
    {
        const auto travel = (r.getHeight() - 18.0f) - juce::jmin (30.0f, (r.getHeight() - 18.0f) * 0.28f);
        module.param (graph.bars[handle]).set (std::round (8.0f * (startY - dy * r.getHeight() / travel)) / 8.0f);
        return;
    }
    if (graph.type != Graph::Type::envelope)
    {
        if (graph.dragX.isNotEmpty()) module.param (graph.dragX).set (startX + dx / r.getWidth());
        if (graph.dragY.isNotEmpty()) module.param (graph.dragY).set (startY + dy);
        return;
    }
    adsr (handle == 2 ? 3 : handle)->set (startX + dx / (r.getWidth() / 3.4f));
    if (handle == 1) adsr (2)->set (startY + dy);
}

void GraphView::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && ! axes.empty()) return; // the menu for MIDI learn
    // A tap switches a cell on, to a little, or off again
    if (graph.type == Graph::Type::matrix && handle >= 0 && e.getDistanceFromDragStart() <= 4)
    {
        auto& p = module.param (graph.cells[handle]);
        const auto heard = graph.heardColumn && handle % juce::jmax (1, graph.columnNames.size()) == graph.columnNames.size() - 1;
        if (p.spec.bipolar) p.set (std::abs (p.get() - 0.5f) >= 0.0025f ? 0.5f : 0.65f);
        else                p.set (p.get() > 0.0f ? 0.0f : heard ? 1.0f : 0.3f);
    }
    if (graph.springsBack) for (auto* p : dragged()) p->reset();
    for (auto* p : dragged()) p->endChangeGesture();
}

} // namespace ek
