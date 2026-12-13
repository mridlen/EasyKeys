#include "Graphs.h"

namespace ek
{

static std::vector<Param*> lookUp (Module& m, const juce::StringArray& ids)
{
    std::vector<Param*> v;
    for (auto& id : ids) if (auto* p = m.findParam (id)) v.push_back (p);
    return v;
}

GraphView::GraphView (Module& m, Graph g, juce::Colour c)
    : module (m), graph (std::move (g)), accent (c), watcher (lookUp (m, graph.watched), [this] { repaint(); })
{
    const auto draggable = graph.type == Graph::Type::envelope || graph.dragX.isNotEmpty() || graph.dragY.isNotEmpty();
    if (graph.live) startTimerHz (30);
    setInterceptsMouseClicks (draggable, false);
    if (draggable && graph.type != Graph::Type::envelope)
        setMouseCursor (juce::MouseCursor::UpDownLeftRightResizeCursor);
}

void GraphView::paint (juce::Graphics& g)
{
    g.setColour (theme::background);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), theme::corner - 2.0f);
    if (graph.type == Graph::Type::curve)         paintCurve (g);
    else if (graph.type == Graph::Type::picture)  graph.picture (g, plot());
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

void GraphView::mouseMove (const juce::MouseEvent& e)
{
    if (graph.type != Graph::Type::envelope) return;
    const auto pts = envelopePoints();
    int nearest = 0;
    for (int i = 1; i < 3; ++i)
        if (pts[(size_t) i].getDistanceFrom (e.position) < pts[(size_t) nearest].getDistanceFrom (e.position)) nearest = i;
    if (nearest != handle) { handle = nearest; repaint(); }
}

std::vector<Param*> GraphView::dragged() const
{
    if (graph.type != Graph::Type::envelope) return lookUp (module, { graph.dragX, graph.dragY });
    if (handle == 1) return { adsr (1), adsr (2) };
    return { adsr (handle == 2 ? 3 : 0) };
}

void GraphView::mouseDown (const juce::MouseEvent& e)
{
    mouseMove (e); // a touch arrives without hovering first
    for (auto* p : dragged()) p->beginChangeGesture();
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
    const auto r = plot();
    const auto dx = (float) e.getDistanceFromDragStartX(), dy = (float) -e.getDistanceFromDragStartY() / r.getHeight();
    if (graph.type != Graph::Type::envelope)
    {
        if (graph.dragX.isNotEmpty()) module.param (graph.dragX).set (startX + dx / r.getWidth());
        if (graph.dragY.isNotEmpty()) module.param (graph.dragY).set (startY + dy);
        return;
    }
    adsr (handle == 2 ? 3 : handle)->set (startX + dx / (r.getWidth() / 3.4f));
    if (handle == 1) adsr (2)->set (startY + dy);
}

void GraphView::mouseUp (const juce::MouseEvent&)
{
    for (auto* p : dragged()) p->endChangeGesture();
}

} // namespace ek
