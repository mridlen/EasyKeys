#pragma once

#include "Theme.h"

namespace ek
{

/** Everyone whose work is in EasyKeys, from CREDITS.md. */
class CreditsView final : public juce::Component
{
public:
    CreditsView();
    void resized() override { text.setBounds (getLocalBounds().reduced (12)); }
    juce::String contents() const { return text.getText(); }

private:
    juce::TextEditor text;
};

} // namespace ek
