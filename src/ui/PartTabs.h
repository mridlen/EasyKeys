#pragma once

#include "Theme.h"
#include "../core/Keysplit.h"

namespace ek
{

/** The parts of the keysplit: pick the one to work on, add another, or open the keysplit
    itself. */
class PartTabs final : public juce::Component
{
public:
    enum class NewPart { layer, left, right };

    explicit PartTabs (Keysplit&);

    std::function<void (Part&)> onSelect;
    std::function<void (NewPart)> onAdd;
    std::function<void()> onToggleSplit;

    void update (Part* selected, bool splitShown); // after anything here has changed
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<int> tab (int i) const;

    Keysplit& keysplit;
    Part* selected = nullptr;
    juce::TextButton add { "+ Add sound" }, split { "Keysplit" };
};

} // namespace ek
