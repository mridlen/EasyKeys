#pragma once

#include "Theme.h"
#include "../core/Song.h"

namespace ek
{

/** The parts of the keysplit: pick the one to work on, add another, or open the keysplit or
    its mixer. They scroll when there are too many to fit. */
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
    std::function<void()> onToggleSplit, onToggleMixer;

    enum class Open { neither, keysplit, mixer };
    void update (Part* selected, Open); // after anything here has changed
    void resized() override;

private:
    class Row;

    Song& song;
    Part* selected = nullptr;
    std::unique_ptr<Row> row;
    juce::Viewport view;
    juce::TextButton add { "+ Add sound" }, split { "Keysplit" }, mixer { "Mixer" };
};

} // namespace ek
