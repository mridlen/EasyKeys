#pragma once

#include "Controls.h"

namespace ek
{

/** Picture of a section's sound, which can also be dragged. */
class GraphView final : public juce::Component, private juce::Timer
{
public:
    GraphView (Module&, Graph, juce::Colour accent);
    ~GraphView() override;

    /** What dragging moves, each as a strip along an edge that can be connected to a controller
        (its bottom for left and right, its right for up and down). Empty if dragging moves nothing. */
    std::vector<juce::Component*> learnable() const;
    void resized() override;
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { if (! isMouseButtonDown()) { handle = -1; repaint(); } }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void timerCallback() override { repaint(); }
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (6.0f, 8.0f); }
    std::array<juce::Point<float>, 3> envelopePoints() const;
    Param* adsr (int i) const { return module.findParam (graph.adsr[i]); }
    void paintCurve (juce::Graphics&);
    void paintEnvelope (juce::Graphics&);
    void paintDrawbars (juce::Graphics&);
    void paintMatrix (juce::Graphics&);
    void paintDrawing (juce::Graphics&);
    void draw (juce::Point<float> to);
    int barAt (float x) const;
    juce::Rectangle<float> cellArea (int cell) const;
    int cellAt (juce::Point<float>) const; // -1 for none
    std::vector<Param*> dragged() const;

    class Axis;
    std::vector<std::unique_ptr<Axis>> axes;

    Module& module;
    Graph graph;
    juce::Colour accent;
    ParamWatcher watcher;
    int handle = -1;
    float startX = 0, startY = 0;
    juce::Point<float> drawnFrom;
};

} // namespace ek
