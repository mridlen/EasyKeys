#include "Keyboards.h"

namespace ek::keyboards
{

// F0 7D 'E' 'K', then 'M' and the keyboard for a marker, or 'W', the keyboard and the message for a
// wrapped one, its status byte in two halves so that every byte inside stays below 0x80. Then F7.
static constexpr juce::uint8 head[] { 0xf0, 0x7d, 'E', 'K' };
static constexpr int headSize = (int) sizeof (head);

static bool hasHead (const juce::uint8* d, int size) noexcept
{
    return size > headSize && std::memcmp (d, head, (size_t) headSize) == 0;
}

static bool isFromKeyboard (const juce::MidiMessage& m, int keyboard) noexcept
{
    const auto* d = m.getRawData();
    return keyboard >= 1 && keyboard <= count && m.getRawDataSize() >= 1 && d[0] >= 0x80 && d[0] < 0xf0
           && m.getRawDataSize() == juce::MidiMessage::getMessageLengthFromFirstByte (d[0]);
}

juce::MidiMessage wrap (const juce::MidiMessage& m, int keyboard)
{
    if (! isFromKeyboard (m, keyboard)) return m;
    const auto* d = m.getRawData();
    const auto size = m.getRawDataSize();
    juce::uint8 bytes[headSize + 7] {};
    std::memcpy (bytes, head, (size_t) headSize);
    auto n = headSize;
    bytes[n++] = 'W';
    bytes[n++] = (juce::uint8) keyboard;
    bytes[n++] = (juce::uint8) (d[0] >> 4);
    bytes[n++] = (juce::uint8) (d[0] & 0x0f);
    for (int i = 1; i < size; ++i) bytes[n++] = d[i];
    bytes[n++] = 0xf7;
    return juce::MidiMessage (bytes, n, m.getTimeStamp());
}

static juce::MidiMessage marker (int keyboard)
{
    const juce::uint8 bytes[] { head[0], head[1], head[2], head[3], 'M', (juce::uint8) keyboard, 0xf7 };
    return juce::MidiMessage (bytes, (int) sizeof (bytes));
}

void add (juce::MidiBuffer& b, const juce::MidiMessage& m, int keyboard, int at)
{
    if (isFromKeyboard (m, keyboard)) b.addEvent (marker (keyboard), at);
    b.addEvent (m, at);
}

int markerOf (const juce::MidiMessage& m) noexcept
{
    const auto* d = m.getRawData();
    const auto size = m.getRawDataSize();
    return size == headSize + 3 && hasHead (d, size) && d[headSize] == 'M' ? (int) d[headSize + 1] : 0;
}

static bool isWrapped (const juce::uint8* d, int size) noexcept
{
    return size >= headSize + 6 && hasHead (d, size) && d[headSize] == 'W';
}

bool hasWrapped (const juce::MidiBuffer& b) noexcept
{
    for (const auto e : b) if (isWrapped (e.data, e.numBytes)) return true;
    return false;
}

void unwrap (const juce::MidiBuffer& in, juce::MidiBuffer& out)
{
    out.clear();
    for (const auto e : in)
    {
        if (! isWrapped (e.data, e.numBytes))
        {
            out.addEvent (e.data, e.numBytes, e.samplePosition);
            continue;
        }
        const auto* d = e.data + headSize + 1;
        const auto keyboard = (int) d[0];
        juce::uint8 bytes[3] { (juce::uint8) ((d[1] << 4) | d[2]), 0, 0 };
        const auto size = juce::jmin (3, juce::MidiMessage::getMessageLengthFromFirstByte (bytes[0]));
        for (int i = 1; i < size; ++i) bytes[i] = d[2 + i];
        out.addEvent (marker (keyboard), e.samplePosition);
        out.addEvent (bytes, size, e.samplePosition);
    }
}

} // namespace ek::keyboards
