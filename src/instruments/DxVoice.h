#pragma once

#include <juce_core/juce_core.h>

namespace ek
{

/** A sound in the DX7's own format: 155 values, in the order of its single-voice dump, which
    starts with operator 6. */
struct DxVoice
{
    static constexpr int size = 155, operatorSize = 21;
    std::array<juce::uint8, size> data {};
    juce::String name;

    DxVoice(); // one plain sine

    /** First value of operator 1 to 6. */
    static constexpr int operatorAt (int number) { return (6 - number) * operatorSize; }
    static int limitOf (int index); // highest allowed value

    /** Every voice in a system exclusive file: dumps of one voice, of 32, or several in a row.
        Values are brought into range, as many files in circulation are damaged. */
    static std::vector<DxVoice> readSysex (const juce::MemoryBlock&);
};

/** The sounds that come with EasyKeys. */
struct FmSound
{
    const char *name, *category;
    float volume; // dB, so that all are about as loud as the other instruments
    DxVoice voice;
};
const std::vector<FmSound>& fmSounds();

} // namespace ek
