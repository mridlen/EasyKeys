#pragma once

#include "Theme.h"
#include "../core/Chain.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace ek
{

/** The signal path from left to right. Click a tile to open it, use its lamp to switch it on
    or off, and drag effects to change their order. A right click, or holding a finger on one,
    brings up a menu to add, swap, copy and remove them. */
class ChainStrip final : public juce::Component, private juce::Timer
{
public:
    explicit ChainStrip (Chain&);
    ~ChainStrip() override;

    std::function<void (Module&)> onSelect;
    std::function<void (juce::Component&)> onLearn; // asked for a tile, from its menu
    using PluginChosen = std::function<void (const juce::PluginDescription&)>;
    std::function<void (PluginChosen)> onPickPlugin; // lets the player find a plugin effect, and says which
    void select (Module&);
    bool isCurrent() const; // false once the chain has changed to another instrument
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    class Tile;
    void timerCallback() override;
    void update();                                        // after effects have come or gone
    juce::Rectangle<int> slotBounds (int position) const; // 0 is the instrument, and one past the last effect is for adding
    void layout (bool animate, Tile* except = nullptr);
    void dragTile (Tile&, int x);
    void showMenu (Tile&);
    void showAddMenu();
    void pickPlugin (int position, bool replaces);
    void open (Module*);

    Chain& chain;
    std::vector<std::unique_ptr<Tile>> tiles; // the instrument first, then in any order
    std::unique_ptr<Tile> arpTile, seqTile; // before the instrument, and never moved
    static constexpr int arpWidth = 57, gap = 13;
    juce::TextButton add { "+" };
    Module* selected = nullptr;
};

} // namespace ek
