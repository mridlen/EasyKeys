#include "DxVoice.h"

namespace ek
{

// Offsets within an operator: 0-3 rates, 4-7 levels, 8 break point, 9/10 depths, 11/12 curves,
// 13 rate scaling, 14 amp mod, 15 velocity, 16 level, 17 fixed, 18 coarse, 19 fine, 20 detune.
// After the six: 126-129 pitch rates, 130-133 pitch levels, 134 algorithm, 135 feedback,
// 136 key sync, 137 LFO speed, 138 delay, 139 pitch depth, 140 amp depth, 141 LFO sync,
// 142 wave, 143 pitch sensitivity, 144 transpose, 145-154 name.
int DxVoice::limitOf (int i)
{
    static constexpr int op[] { 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 3, 3, 7, 3, 7, 99, 1, 31, 99, 14 };
    static constexpr int rest[] { 99, 99, 99, 99, 99, 99, 99, 99, 31, 7, 1, 99, 99, 99, 99, 1, 5, 7, 48 };
    if (i < 126) return op[i % operatorSize];
    return i < 145 ? rest[i - 126] : 127;
}

DxVoice::DxVoice()
{
    for (int n = 1; n <= 6; ++n)
    {
        auto* o = data.data() + operatorAt (n);
        for (int i = 0; i < 7; ++i) o[i] = 99;
        o[8] = 39;
        o[16] = n == 1 ? 99 : 0;
        o[18] = 1;
        o[20] = 7;
    }
    for (size_t i = 126; i < 130; ++i) data[i] = 99;
    for (size_t i = 130; i < 134; ++i) data[i] = 50;
    data[136] = 1;
    data[137] = 35;
    data[143] = 3;
    data[144] = 24;
}

static DxVoice finish (DxVoice v)
{
    for (int i = 0; i < 145; ++i) v.data[(size_t) i] = (juce::uint8) juce::jmin ((int) v.data[(size_t) i], DxVoice::limitOf (i));
    juce::String name;
    for (size_t i = 145; i < 155; ++i)
    {
        const auto c = (int) (v.data[i] & 0x7f);
        name << juce::String::charToString ((juce::juce_wchar) (c < 32 || c == 127 ? ' ' : c == '\\' ? 0xa5 : c));
    }
    v.name = name.trim().isEmpty() ? juce::String ("Untitled") : name.trim();
    return v;
}

static DxVoice unpack (const juce::uint8* b)
{
    DxVoice v;
    auto* d = v.data.data();
    for (int op = 0; op < 6; ++op, b += 17, d += 21)
    {
        for (int i = 0; i < 11; ++i) d[i] = b[i] & 0x7f;
        d[11] = b[11] & 3;         d[12] = (b[11] >> 2) & 3;
        d[13] = b[12] & 7;         d[20] = (b[12] >> 3) & 15;
        d[14] = b[13] & 3;         d[15] = (b[13] >> 2) & 7;
        d[16] = b[14] & 0x7f;
        d[17] = b[15] & 1;         d[18] = (b[15] >> 1) & 31;
        d[19] = b[16] & 0x7f;
    }
    for (int i = 0; i < 8; ++i) d[i] = b[i] & 0x7f;                // pitch envelope
    d[8] = b[8] & 31;                                              // algorithm
    d[9] = b[9] & 7;               d[10] = (b[9] >> 3) & 1;        // feedback, key sync
    for (int i = 0; i < 4; ++i) d[11 + i] = b[10 + i] & 0x7f;      // LFO
    d[15] = b[14] & 1;             d[16] = (b[14] >> 1) & 7;       // LFO sync, wave
    d[17] = (b[14] >> 4) & 7;
    d[18] = b[15] & 0x7f;                                          // transpose
    for (int i = 0; i < 10; ++i) d[19 + i] = b[16 + i] & 0x7f;     // name
    return finish (v);
}

std::vector<DxVoice> DxVoice::readSysex (const juce::MemoryBlock& file)
{
    std::vector<DxVoice> voices;
    const auto* b = static_cast<const juce::uint8*> (file.getData());
    const auto size32 = (size_t) 4096, total = file.getSize();

    for (size_t i = 0; i + 6 < total;)
    {
        // F0 43 0n ff: from Yamaha, ff being 0 for one voice and 9 for 32
        const auto dump = b[i] == 0xf0 && b[i + 1] == 0x43 && (b[i + 2] & 0xf0) == 0;
        if (dump && b[i + 3] == 9 && i + 6 + size32 <= total)
        {
            for (size_t k = 0; k < 32; ++k) voices.push_back (unpack (b + i + 6 + k * 128));
            i += 6 + size32;
        }
        else if (dump && b[i + 3] == 0 && i + 6 + (size_t) size <= total)
        {
            DxVoice v;
            for (size_t k = 0; k < (size_t) size; ++k) v.data[k] = b[i + 6 + k] & 0x7f;
            voices.push_back (finish (v));
            i += 6 + (size_t) size;
        }
        else ++i;
    }
    if (voices.empty() && total == size32) // the same 32, without the wrapping
        for (size_t k = 0; k < 32; ++k) voices.push_back (unpack (b + k * 128));
    return voices;
}

} // namespace ek
