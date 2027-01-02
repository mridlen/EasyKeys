#pragma once

#include "Controls.h"
#include "ModulePanel.h"
#include "../effects/DelayAdvanced.h"
#include "../effects/Equalizers.h"

// What the larger effects show in place of a graph

namespace ek
{

/** Sliders side by side, each of which can also follow a controller. Drawing across sets them all in one stroke. */
class FadersView final : public juce::Component
{
public:
    FadersView (Module&, const Graph&, juce::Colour accent);
    ~FadersView() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Bar;
    void begin (const juce::MouseEvent&);
    void drag (const juce::MouseEvent&);
    void end();
    void touch (Bar*); // what is shown about
    int barAt (float x) const;

    Module& module;
    const juce::Colour accent;
    std::vector<std::unique_ptr<Bar>> bars;
    juce::TextButton flat { "Flat" };
    Bar* touched = nullptr;
    juce::Point<float> from; // in here
    float grip = 0.0f;       // how far from the slider's middle it was taken hold of
    juce::Rectangle<int> area;
    ParamWatcher watcher;
};

/** What a parametric EQ does over all frequencies, its bands as points to drag, and the knobs of the one that is chosen. */
class BandsView final : public juce::Component, private juce::Timer
{
public:
    BandsView (ParametricEq&, juce::Colour accent);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    void choose (int number); // a band by its number, or -1
    int chosen() const noexcept { return number; }
    void showFull (bool);     // the graph and nothing else
    juce::Point<float> placeOf (const ParametricEq::Band&) const;
    static constexpr int leastHeight = 190;

private:
    void timerCallback() override;
    void step (int by);
    void showMenu (juce::Point<int> where);
    void arrange();
    int bandNear (juce::Point<float>) const;
    float xOf (double hz) const;
    double hzAt (float x) const;
    float yOf (double db) const;
    juce::Rectangle<float> plot() const { return graph.toFloat().reduced (8.0f, 8.0f); }
    void widen (ParametricEq::Band&, float by);

    ParametricEq& eq;
    const juce::Colour accent;
    int number = -1;
    bool isFull = false;
    juce::uint32 seen = 0;
    bool phaseShown = false;
    juce::Rectangle<int> graph;
    juce::Point<float> last;
    bool dragging = false;
    juce::TextButton before { "<" }, after { ">" }, add { "+ Band" }, remove { "Remove" }, full { "Full view" };
    std::vector<std::unique_ptr<juce::Component>> controls; // on, kind, frequency, gain, bandwidth
};

/** The effects inside an advanced delay's repeats, and the panel of the one that is chosen. */
class InsideView final : public juce::Component, private juce::Timer
{
public:
    InsideView (DelayAdvanced&, juce::Colour accent);
    ~InsideView() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void choose (int place);
    ModulePanel* shownPanel() const { return panel.get(); }
    static constexpr int leastHeight = 120;

private:
    class Slot;
    void timerCallback() override;
    void pick (int place); // a menu with every effect that can go there
    void refresh();

    DelayAdvanced& delay;
    const juce::Colour accent;
    int place = 0;
    std::vector<std::unique_ptr<Slot>> slots;
    std::shared_ptr<Module> shown; // kept while it is on the screen
    std::unique_ptr<ModulePanel> panel;
};

} // namespace ek
