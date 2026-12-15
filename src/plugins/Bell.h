#pragma once

#include <juce_core/juce_core.h>

namespace ek
{

/** Wakes up another program that waits for it. Ringing is safe while there is sound. */
class Bell final
{
public:
    /** Everybody who uses the same name gets the same bell. One of them makes it. */
    Bell (const juce::String& name, bool make);
    ~Bell();

    bool isValid() const noexcept { return handle != nullptr; }
    void ring() noexcept;
    bool wait (double seconds) noexcept; // false if it hasn't rung by then
    void forgetName(); // once everybody has it, so that nothing is left behind

private:
    const juce::String name;
    void* handle = nullptr;
    JUCE_DECLARE_NON_COPYABLE (Bell)
};

} // namespace ek
