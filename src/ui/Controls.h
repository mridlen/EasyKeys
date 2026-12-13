#pragma once

#include "Theme.h"
#include "../core/Module.h"

namespace ek
{

/** Calls back on the message thread after any of the watched parameters changes. */
class ParamWatcher final : private juce::AudioProcessorParameter::Listener,
                           private juce::AsyncUpdater
{
public:
    ParamWatcher (std::vector<Param*>, std::function<void()>);
    ~ParamWatcher() override;

private:
    void parameterValueChanged (int, float) override   { triggerAsyncUpdate(); }
    void parameterGestureChanged (int, bool) override  {}
    void handleAsyncUpdate() override                  { changed(); }

    std::vector<Param*> params;
    std::function<void()> changed;
};

/** Drag up and down or use the wheel; double-click resets. The name gives way to the value
    while the control is being touched. */
class Knob final : public juce::Slider
{
public:
    Knob (Param&, juce::String name, juce::Colour accent);
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { repaint(); }
    static constexpr int height = 76;

private:
    void startedDragging() override { param.beginChangeGesture(); }
    void stoppedDragging() override { param.endChangeGesture(); repaint(); }

    Param& param;
    juce::String name;
    juce::Colour accent;
    ParamWatcher watcher;
};

/** Lit switch. With three positions it steps through off, on and inverted. */
class Switch final : public juce::Button
{
public:
    Switch (Param&, juce::String name, juce::Colour accent);
    int idealWidth() const;

private:
    void paintButton (juce::Graphics&, bool over, bool down) override;
    void clicked() override;

    Param& param;
    juce::Colour accent;
    ParamWatcher watcher;
};

/** One of several named options: side by side when there are few, otherwise a menu. */
class Selector final : public juce::Component
{
public:
    Selector (Param&, juce::String name, juce::Colour accent);
    int idealWidth() const;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<int> optionArea() const;
    float valueAt (int i) const { return (float) i / (float) (param.spec.steps - 1); }
    int labelWidth() const;

    Param& param;
    juce::String name;
    juce::Colour accent;
    std::unique_ptr<juce::ComboBox> menu;
    ParamWatcher watcher;
};

std::unique_ptr<juce::Component> makeControl (Param&, const juce::String& label, juce::Colour accent);

} // namespace ek
