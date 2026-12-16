#pragma once

#include "Controls.h"

namespace ek
{

/** Picture of a section's sound, which can also be dragged. */
class GraphView final : public juce::Component, private juce::Timer
{
public:
    GraphView (Module&, Graph, juce::Colour accent);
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
    int barAt (float x) const;
    juce::Rectangle<float> cellArea (int cell) const;
    int cellAt (juce::Point<float>) const; // -1 for none
    std::vector<Param*> dragged() const;

    Module& module;
    Graph graph;
    juce::Colour accent;
    ParamWatcher watcher;
    int handle = -1;
    float startX = 0, startY = 0;
};

} // namespace ek
