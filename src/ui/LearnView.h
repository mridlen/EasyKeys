#pragma once

#include "Controls.h"

namespace ek
{

/** Lies over the window while controls are being connected to the sliders, knobs and buttons of the
    keyboard. Everything that can be connected is outlined; the rest of the window goes on working,
    so that other pages can be reached. */
class LearnView final : public juce::Component, private juce::Timer
{
public:
    /** The second gives the names of what else a controller moves. */
    LearnView (juce::Component& surface, std::function<juce::StringArray (int code, const Param& except)> others);

    void open (juce::Component* toConnect = nullptr);
    void close();
    bool isOpen() const { return isVisible(); }
    void choose (juce::Component*); // one with a ParamControl

    /** Something was moved on the keyboard. True if that was used to connect a control. */
    bool take (int code, float value);

    void setBanner (juce::Rectangle<int> r) { banner = r; resized(); }
    juce::String message() const;
    std::function<void()> onClosed;

    bool hitTest (int x, int y) override;
    void mouseDown (const juce::MouseEvent&) override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Spot
    {
        juce::Component::SafePointer<juce::Component> component;
        juce::Rectangle<int> area;
        int code;
        bool operator== (const Spot& o) const { return component == o.component && area == o.area && code == o.code; }
    };
    void timerCallback() override { refresh(); }
    void refresh();
    void collect (juce::Component&, juce::Rectangle<int> visible, std::vector<Spot>&) const;
    Param* chosenParam() const;

    juce::Component& surface;
    std::function<juce::StringArray (int, const Param&)> others;
    std::vector<Spot> spots;
    juce::Component::SafePointer<juce::Component> chosen;
    bool isListening = false;
    std::map<int, float> before; // where each was when it first moved
    int lastMoved = -1;
    juce::Rectangle<int> banner;
    juce::TextButton forget { "Disconnect" }, latching, done { "Done" };
};

} // namespace ek
