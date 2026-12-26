#pragma once

#include "Controls.h"
#include "ModulePanel.h"
#include "../effects/Pedalboard.h"

namespace ek
{

/** One pedal, drawn as the box that it is. Its switch turns it on and off, and the rest chooses it. */
class PedalTile final : public juce::Component, public ParamControl, private juce::Timer
{
public:
    PedalTile (Pedalboard&, Pedalboard::PedalPtr, bool isBig);

    Param& controlled() override { return pedal->module->onOff; }
    bool takesPresses() override { return true; }
    bool hasMenuOfItsOwn() override { return onMenu != nullptr; }

    std::function<void()> onSelect, onMenu;
    std::function<void (int position)> onDrag;
    std::function<void()> onDrop;
    void setChosen (bool b) { if (chosen != b) { chosen = b; repaint(); } }

    const Pedalboard::PedalPtr pedal;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    juce::Rectangle<int> foot() const { return getLocalBounds().removeFromBottom (big ? getHeight() / 2 : juce::jmin (54, getHeight() / 2)); }

    Pedalboard& board;
    const bool big;
    bool chosen = false, shownOn = false, dragging = false, forMenu = false;
    int held = 0;
};

/** One press for a whole scene. */
class SceneButton final : public juce::Button, public ParamControl
{
public:
    SceneButton (Pedalboard&, int scene, bool isBig);
    Param& controlled() override { return board.sceneSwitch (scene); }
    bool takesPresses() override { return true; }
    bool hasMenuOfItsOwn() override { return onMenu != nullptr; }
    std::function<void()> onMenu;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) Button::mouseUp (e); }
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    Pedalboard& board;
    const int scene;
    const bool big;
};

/** Every pedal there is, with what it does in plain words, and a button to hear it. */
class PedalPicker final : public juce::Component
{
public:
    /** The second argument of `chosen` is the pedal's type. */
    PedalPicker (juce::String title, std::function<void (const PedalType&)> chosen, std::function<void (const PedalType*)> tryIt, std::function<void()> close);
    ~PedalPicker() override;
    void showGroup (const juce::String& group); // empty for all of them
    int numShown() const { return shown; }
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class Card;
    juce::String title;
    std::function<void (const PedalType&)> onChosen;
    std::function<void (const PedalType*)> onTry; // null to stop
    std::function<void()> onClose;
    std::vector<std::unique_ptr<juce::TextButton>> groups;
    std::vector<std::unique_ptr<Card>> cards;
    juce::Viewport view;
    juce::Component list;
    juce::TextButton cancel { "Close" };
    juce::String group;
    int shown = 0;
};

/** The pedalboard's own panel: its scenes, its row of pedals, and the knobs of the one that is chosen. */
class PedalboardPanel final : public juce::Component, private juce::Timer
{
public:
    explicit PedalboardPanel (Pedalboard&);
    ~PedalboardPanel() override;

    std::function<void (juce::Component&)> onLearn;
    std::function<void()> onStage;
    std::function<void (const PedalType*)> onTry; // null to stop
    std::function<void (Module&, Module::Remedy)> onRemedy;
    void setOnPresets (std::function<void (juce::Component&)>);

    void choose (Pedalboard::PedalPtr); // null for the board itself
    Pedalboard::PedalPtr chosen() const { return pedal; }
    bool shows (const Module&) const;
    const Pedalboard& shownBoard() const { return board; }
    void openPicker (int swapFor = -1);
    PedalPicker* picking() const { return picker.get(); }
    ModulePanel* knobsPanel() const { return knobs.get(); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    /** A pedal's knobs, and on more pages all else that the effect in it can do. */
    static std::vector<Page> pagesOf (const Pedalboard::Pedal&);

private:
    void timerCallback() override;
    void update();
    void showMenu (PedalTile&);
    void showSceneMenu (int scene);

    Pedalboard& board;
    Pedalboard::PedalPtr pedal;
    int seen = -1;
    std::vector<std::unique_ptr<PedalTile>> tiles;
    std::vector<std::unique_ptr<SceneButton>> scenes;
    juce::TextButton add { "+ Pedal" }, stage { "Stage view" }, presets { "Boards" };
    std::unique_ptr<ModulePanel> knobs;
    std::unique_ptr<PedalPicker> picker;
    std::unique_ptr<juce::AlertWindow> dialog;
    std::function<void (juce::Component&)> onPresets;
    juce::Rectangle<int> rowArea;
};

/** The board over the whole window, large enough to read from standing height, with the tuner. */
class StageView final : public juce::Component, private juce::Timer
{
public:
    StageView (Pedalboard&, std::function<void()> close);
    void paint (juce::Graphics&) override;
    void resized() override;
    bool shows (const Module& m) const { return &board == &m; }

private:
    void timerCallback() override;
    void update();
    Module* tuner() const;

    Pedalboard& board;
    std::function<void()> onClose;
    int seen = -1;
    std::vector<std::unique_ptr<PedalTile>> tiles;
    std::vector<std::unique_ptr<SceneButton>> scenes;
    juce::TextButton done { "Done" };
    juce::Rectangle<int> tunerArea;
};

} // namespace ek
