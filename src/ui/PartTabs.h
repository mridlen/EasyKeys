#pragma once

#include "Theme.h"
#include "../core/Song.h"

namespace ek
{

/** The parts of the keysplit: pick the one to work on, add another, or open the keysplit or
    its mixer. They scroll when there are too many to fit. A tab can be dragged to another place
    (held still first while they scroll), and right-clicked or long-pressed to delete its sound. */
class PartTabs final : public juce::Component
{
public:
    enum class NewPart { layer, left, right };

    explicit PartTabs (Song&);
    ~PartTabs() override;

    std::function<void (Part&)> onSelect;
    std::function<void (NewPart)> onAdd;
    std::function<void (int pieces)> onDivide;
    std::function<void()> onLink, onUnlink; // the selected part
    std::function<void (Part&, int place)> onMove; // see Keysplit::movePart
    std::function<void (Part&)> onRemove;
    std::function<void()> onToggleSplit, onToggleMixer;

    enum class Open { neither, keysplit, mixer };
    void update (Part* selected, Open); // after anything here has changed
    void resized() override;
    bool isCarrying() const; // a tab is being dragged to another place
    juce::Component& tabRow(); // where the tabs are, to be clicked in tests

private:
    class Row;

    Song& song;
    Part* selected = nullptr;
    std::unique_ptr<Row> row;
    juce::Viewport view;
    juce::TextButton add { "+ Add sound" }, split { "Keysplit" }, mixer { "Mixer" };
};

} // namespace ek
