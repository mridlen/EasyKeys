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

/** Anything on screen that sets one parameter, so that it can be connected to a controller. */
struct ParamControl
{
    virtual ~ParamControl() = default;
    virtual Param& controlled() = 0;
    virtual bool canLearn() { return true; }
    virtual bool takesPresses() { return false; } // notes and program changes too, as foot controllers send
    virtual bool hasMenuOfItsOwn() { return false; } // which then offers to learn
};

/** Leaves the right mouse button for the menu. */
class ParamSlider : public juce::Slider
{
public:
    using Slider::Slider;
    void mouseDown (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) Slider::mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) Slider::mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override   { if (! e.mods.isPopupMenu()) Slider::mouseUp (e); }
};

/** Where the controller is while that isn't where the parameter is. Negative if there is nothing to show. */
inline float strayController (const Param& p) { return p.learned.code >= 0 && ! p.learned.isCaught ? p.learned.at : -1.0f; }

/** Drag up and down or use the wheel; double-click resets. The name gives way to the value
    while the control is being touched. */
class Knob final : public ParamSlider, public ParamControl
{
public:
    Param& controlled() override { return param; }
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
class Switch final : public juce::Button, public ParamControl
{
public:
    Param& controlled() override { return param; }
    void mouseDown (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) Button::mouseDown (e); }
    void mouseUp (const juce::MouseEvent& e) override   { if (! e.mods.isPopupMenu()) Button::mouseUp (e); }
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
class Selector final : public juce::Component, public ParamControl
{
public:
    Param& controlled() override { return param; }
    /** With brief names it is always a menu, which shows the whole ones when it opens. */
    Selector (Param&, juce::String name, juce::Colour accent, const juce::StringArray& brief = {});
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

/** Level fader with its meter inside its track. */
class Fader final : public ParamSlider, public ParamControl
{
public:
    Param& controlled() override { return param; }
    Fader (Param& p, juce::Colour c)
        : ParamSlider (LinearVertical, NoTextBox), param (p), accent (c),
          watcher ({ &p }, [this] { setValue (param.get(), juce::dontSendNotification); repaint(); })
    {
        setRange (0.0, 1.0);
        setValue (p.get(), juce::dontSendNotification);
        setDoubleClickReturnValue (true, p.spec.defaultValue);
        setWantsKeyboardFocus (false);
        setTitle (p.spec.name);
        textFromValueFunction = [this] (double v) { return param.spec.toText ((float) v); };
        onValueChange = [this] { param.set ((float) getValue()); };
    }

    void showLevel (float peak)
    {
        const auto now = juce::jmax ((juce::Decibels::gainToDecibels (peak, -60.0f) + 60.0f) / 60.0f, level - 0.03f, 0.0f);
        if (now != level) { level = now; repaint(); }
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setFont (theme::label (13.5f));
        g.setColour (theme::dim);
        g.drawText (getWidth() < 40 ? param.text().upToFirstOccurrenceOf (" ", false, false) : param.text(), r.removeFromBottom (17.0f), juce::Justification::centred);

        const auto track = r.withSizeKeepingCentre (8.0f, r.getHeight() - 14.0f);
        g.setColour (theme::background);
        g.fillRoundedRectangle (track, 4.0f);
        g.setColour (accent);
        g.fillRoundedRectangle (track.withTop (track.getBottom() - track.getHeight() * juce::jmin (1.0f, level)), 4.0f);

        if (const auto at = strayController (param); at >= 0.0f)
        {
            g.setColour (theme::amber);
            g.fillRect (track.getCentreX() - 14.0f, juce::jlimit (track.getY(), track.getBottom(), (float) getPositionOfValue (at)) - 1.0f, 28.0f, 2.0f);
        }
        const auto y = (float) getPositionOfValue (getValue());
        const auto grip = juce::Rectangle<float> (juce::jmin (34.0f, r.getWidth() - 6.0f), 16.0f).withCentre ({ track.getCentreX(), juce::jlimit (track.getY(), track.getBottom(), y) });
        g.setColour (theme::line.brighter (isMouseOverOrDragging() ? 0.3f : 0.15f));
        g.fillRoundedRectangle (grip, 3.5f);
        g.setColour (theme::text);
        g.fillRect (grip.withSizeKeepingCentre (grip.getWidth() - 10.0f, 2.0f));
    }

private:
    Param& param;
    juce::Colour accent;
    ParamWatcher watcher;
    float level = 0.0f;
};

/** A level on one line, for bars. Its name gives way to the value while it is being moved. */
class LevelSlider final : public juce::Component, public ParamControl
{
public:
    Param& controlled() override { return param; }
    void paintOverChildren (juce::Graphics& g) override
    {
        const auto at = strayController (param);
        if (at < 0.0f) return;
        g.setColour (theme::amber);
        g.fillRect ((float) slider.getX() + slider.getPositionOfValue (at) - 1.0f, (float) getHeight() * 0.5f - 8.0f, 2.0f, 16.0f);
    }
    LevelSlider (Param& p, juce::String n, juce::Colour accent)
        : param (p), name (std::move (n)),
          watcher ({ &p }, [this] { slider.setValue (param.get(), juce::dontSendNotification); repaint(); })
    {
        slider.setRange (0.0, 1.0);
        slider.setValue (p.get(), juce::dontSendNotification);
        slider.setDoubleClickReturnValue (true, p.spec.defaultValue);
        slider.setWantsKeyboardFocus (false);
        slider.setTitle (p.spec.name);
        slider.textFromValueFunction = [this] (double v) { return param.spec.toText ((float) v); };
        slider.setColour (juce::Slider::trackColourId, accent);
        slider.setColour (juce::Slider::backgroundColourId, theme::raised);
        slider.setColour (juce::Slider::thumbColourId, theme::text);
        slider.onValueChange = [this] { param.set ((float) slider.getValue()); };
        slider.onDragStart = slider.onDragEnd = [this] { repaint(); };
        addAndMakeVisible (slider);
    }

    static constexpr int labelWidth = 50;
    void resized() override { slider.setBounds (getLocalBounds().withTrimmedLeft (labelWidth)); }
    void paint (juce::Graphics& g) override
    {
        g.setFont (theme::label (14.5f));
        g.setColour (theme::dim);
        g.drawText (slider.isMouseButtonDown() ? param.text() : name, 0, 0, labelWidth, getHeight(), juce::Justification::centredLeft);
    }

private:
    Param& param;
    juce::String name;
    ParamSlider slider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    ParamWatcher watcher;
};

std::unique_ptr<juce::Component> makeControl (Param&, const juce::String& label, juce::Colour accent, const juce::StringArray& brief = {});

/** What stands on a button in place of a word. Drawn, not from a font, so that it is the same everywhere. */
enum class Symbol { none, play, pause, toStart, loop };
juce::Path pathOf (Symbol, juce::Rectangle<float> square);

/** A button with a symbol on it. What it does is said by its tooltip, and to screen readers. */
class SymbolButton : public juce::TextButton
{
public:
    SymbolButton (Symbol s, const juce::String& does) : TextButton (does) { setButtonText ({}); show (s, does); }
    void show (Symbol, const juce::String& does, const juce::String& key = {}); // key: of the computer, for the tooltip
    Symbol shown() const { return symbol; }
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    Symbol symbol = Symbol::none;
};

/** Opens a menu: a down arrow, after a name if it has one. All of it can be pressed. */
class MenuButton final : public juce::Button
{
public:
    explicit MenuButton (const juce::String& whatFor) : Button (whatFor) { setTitle (whatFor); setTooltip (whatFor); setWantsKeyboardFocus (false); }
    void show (juce::String name, juce::Colour);
    int idealWidth() const; // with all of the name
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    juce::String text;
    juce::Colour colour { theme::text };
};

/** A line to search in. Down goes on to the list, and Escape empties it before it closes anything. */
class SearchBox final : public juce::TextEditor
{
public:
    explicit SearchBox (const juce::String& whenEmpty);
    std::function<void()> onDown;
    juce::StringArray words() const { return juce::StringArray::fromTokens (getText().trim(), true); }
    static bool finds (const juce::String& text, const juce::StringArray& words); // all of them, in any order and in capitals or not
    bool keyPressed (const juce::KeyPress&) override;
};

/** A button that does something once for each press, and can be connected to a pedal or pad. */
class StepButton final : public SymbolButton, public ParamControl
{
public:
    StepButton (Param& p, juce::String text) : SymbolButton (Symbol::none, text), param (p) { setButtonText (text); setTitle ({}); setTooltip ({}); }
    Param& controlled() override { return param; }
    void mouseDown (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) TextButton::mouseDown (e); }
    void mouseUp (const juce::MouseEvent& e) override   { if (! e.mods.isPopupMenu()) TextButton::mouseUp (e); }

private:
    Param& param;
};

} // namespace ek
