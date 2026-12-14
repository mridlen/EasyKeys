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
    const auto draggable = graph.type == Graph::Type::envelope || graph.type == Graph::Type::drawbars || graph.dragX.isNotEmpty() || graph.dragY.isNotEmpty();
    if (graph.live) startTimerHz (30);
    setInterceptsMouseClicks (draggable, false);
    if (draggable && graph.type != Graph::Type::envelope && graph.type != Graph::Type::drawbars)
        setMouseCursor (juce::MouseCursor::UpDownLeftRightResizeCursor);
}

void GraphView::paint (juce::Graphics& g)
{
    g.setColour (theme::background);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), theme::corner - 2.0f);
    if (graph.type == Graph::Type::curve)         paintCurve (g);
    else if (graph.type == Graph::Type::picture)  graph.picture (g, plot());
    else if (graph.type == Graph::Type::drawbars) paintDrawbars (g);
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

void GraphView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (graph.type != Graph::Type::drawbars || wheel.deltaY == 0.0f) return;
    auto& p = module.param (graph.bars[barAt (e.position.x)]);
    p.set ((std::round (p.get() * 8.0f) + (wheel.deltaY > 0.0f ? -1.0f : 1.0f)) / 8.0f); // rolling down pulls it out
}

void GraphView::mouseMove (const juce::MouseEvent& e)
{
    if (graph.type == Graph::Type::drawbars)
    {
        if (const auto b = barAt (e.position.x); b != handle) { handle = b; repaint(); }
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
    if (graph.type == Graph::Type::drawbars) return lookUp (module, { graph.bars[handle] });
    if (graph.type != Graph::Type::envelope) return lookUp (module, { graph.dragX, graph.dragY });
    if (handle == 1) return { adsr (1), adsr (2) };
    return { adsr (handle == 2 ? 3 : 0) };
}

void GraphView::mouseDown (const juce::MouseEvent& e)
{
    mouseMove (e); // a touch arrives without hovering first
    for (auto* p : dragged()) p->beginChangeGesture();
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
    const auto r = plot();
    const auto dx = (float) e.getDistanceFromDragStartX(), dy = (float) -e.getDistanceFromDragStartY() / r.getHeight();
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

void GraphView::mouseUp (const juce::MouseEvent&)
{
    for (auto* p : dragged()) p->endChangeGesture();
}

} // namespace ek
