#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace ek::keyboards
{

/** Which keyboard a message came from, for parts that play from one keyboard only.

    A MidiBuffer keeps nothing but the bytes of each message, so the keyboard goes in a message of
    its own: a marker, just before the message it names, at the same place in the block. Parts read
    markers and leave them behind, so no sound ever sees one. A message without one comes from no
    keyboard in particular: the screen, the DAW, or a keyboard that has no number.

    Between threads a marker and its message travel as one wrapped message, so that nothing another
    thread adds can come between them. The audio thread spreads them out with unwrap().

    Both are system exclusive messages with the ID for non-commercial use, which no keyboard sends. */
constexpr int count = 8; // keyboards that can be told apart; parts play from any, or from one of these

/** A message from keyboard 1 to `count`, as one; anything else is given back as it is. */
juce::MidiMessage wrap (const juce::MidiMessage&, int keyboard);

/** Adds the message, after a marker if it is from a keyboard. */
void add (juce::MidiBuffer&, const juce::MidiMessage&, int keyboard, int samplePosition);

/** The keyboard that a marker names, or 0 if this isn't a marker. */
int markerOf (const juce::MidiMessage&) noexcept;

bool hasWrapped (const juce::MidiBuffer&) noexcept;

/** Every wrapped message in `in` becomes a marker and the message. `out` is cleared first. */
void unwrap (const juce::MidiBuffer& in, juce::MidiBuffer& out);

} // namespace ek::keyboards
