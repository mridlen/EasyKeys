#pragma once

#include "Theme.h"
#include "../core/Chain.h"

namespace ek
{

/** The signal path from left to right. Click a tile to open it, use its lamp to switch it
    on or off, and drag effects to change their order. */
class ChainStrip final : public juce::Component, private juce::Timer
{
public:
    explicit ChainStrip (Chain&);
    ~ChainStrip() override;

    std::function<void (Module&)> onSelect;
    void select (Module&);
    bool isCurrent() const; // false once the chain has changed to another instrument
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Tile;
    void timerCallback() override;
    juce::Rectangle<int> slotBounds (int position) const; // 0 is the instrument
    void layout (bool animate, Tile* except = nullptr);
    void dragTile (Tile&, int x);

    Chain& chain;
    std::vector<std::unique_ptr<Tile>> tiles; // in order of creation, not position
    Module* selected = nullptr;
};

} // namespace ek
