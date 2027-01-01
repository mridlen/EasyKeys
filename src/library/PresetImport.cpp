#include "PresetImport.h"
#include "../instruments/AtomicModule.h"
#include "PatchLibrary.h"
#include "Synth1Legacy.h"
#include "../instruments/DxVoice.h"
#include "../instruments/Later.h"

#include <optional>

namespace ek::preset
{

namespace
{
constexpr size_t prophetSize = 128, czSize = 128, nordSize = 66, nord3Size = 200, virusSize = 256, virusTiSize = 512, synth1Values = 99, synth1Size = 2 * synth1Values;
constexpr int mostSounds = 20000;          // in one file
constexpr juce::int64 mostInZip = 64 << 20; // once unpacked
constexpr const char* packedAs = "EasyKeys bank 1";

using Bytes = const juce::uint8*;

/** The system exclusive messages in a dump or in a MIDI file, without the F0 and F7 around them. */
std::vector<std::pair<Bytes, size_t>> messagesIn (const juce::MemoryBlock& file)
{
    std::vector<std::pair<Bytes, size_t>> all;
    const auto* b = static_cast<Bytes> (file.getData());
    const auto size = file.getSize();
    const auto isMidiFile = size > 4 && std::memcmp (b, "MThd", 4) == 0;
    for (size_t i = 0; i < size; ++i)
    {
        if (b[i] != 0xf0) continue;
        auto from = i + 1;
        if (isMidiFile) // how long it is comes first
        {
            for (int k = 0; k < 3 && from < size && b[from] >= 0x80; ++k) ++from;
            ++from;
        }
        auto to = from;
        while (to < size && b[to] < 0x80) ++to;
        if (to < size && b[to] == 0xf7 && to > from) all.push_back ({ b + from, to - from });
        if (to > i + 1) i = to - 1; // the next may begin right there
    }
    return all;
}

juce::String textOf (Bytes b, size_t size)
{
    juce::String s;
    for (size_t i = 0; i < size; ++i) s << juce::String::charToString (b[i] >= 32 && b[i] < 127 ? (juce::juce_wchar) b[i] : (juce::juce_wchar) ' ');
    return s.trim();
}

juce::String twoDigits (int n) { return juce::String (n).paddedLeft ('0', 2); }

//==============================================================================
std::vector<Sound> readProphet (const juce::MemoryBlock& file)
{
    // 01, the model (31 to 33), 02, bank, program; then eight bytes for every seven, the first of which holds their top bits
    std::vector<Sound> sounds;
    for (const auto& [m, size] : messagesIn (file))
    {
        if (size < 3 || m[0] != 0x01 || m[1] < 0x31 || m[1] > 0x33) continue;
        const auto isProgram = m[2] == 2, isEdited = m[2] == 3;
        const auto header = isProgram ? (size_t) 5 : (size_t) 3;
        if (! (isProgram || isEdited) || size < header + 147) continue; // enough for all that is used
        const auto* p = m + header;
        std::array<juce::uint8, prophetSize> v {};
        for (size_t i = 0; i < v.size(); ++i)
            v[i] = (juce::uint8) (p[i / 7 * 8 + 1 + i % 7] | ((p[i / 7 * 8] >> (i % 7)) & 1) << 7);
        auto name = textOf (v.data() + 65, 20);
        if (name.isEmpty()) name = isProgram ? "Program " + juce::String (m[3] + 1) + "-" + twoDigits (m[4] + 1) : "Program";
        sounds.push_back ({ name, juce::MemoryBlock (v.data(), v.size()) });
    }
    return sounds;
}

std::vector<Sound> readCz (const juce::String& fileName, const juce::MemoryBlock& file)
{
    // Casio, 0, 0, 7 and the channel, what is said (10, 20 and their like, or 30 for an answer), which one; then each value
    // as two halves, the lower first. Only a CZ-1 says what its sounds are called.
    std::vector<Sound> sounds;
    for (const auto& [m, size] : messagesIn (file))
    {
        if (size < 5 + 2 * czSize || m[0] != 0x44 || (m[3] & 0x70) != 0x70) continue;
        const auto header = m[4] == 0x30 ? (size_t) 5 : (size_t) 6;
        if (size < header + 2 * czSize) continue;
        const auto at = [&, p = m + header] (size_t i) { return (juce::uint8) ((p[2 * i] & 15) | (p[2 * i + 1] & 15) << 4); };
        std::array<juce::uint8, czSize> v {};
        for (size_t i = 0; i < v.size(); ++i) v[i] = at (i);
        juce::String name;
        if (size >= header + 2 * (czSize + 16)) for (size_t i = 0; i < 16; ++i) if (const auto c = at (czSize + i); c >= 32 && c < 127) name << juce::String::charToString ((juce::juce_wchar) c);
        name = name.trim();
        if (name.isEmpty()) name = header == 6 && m[5] < 0x60 ? "Sound " + twoDigits ((m[5] & 15) + 1) : juce::String();
        sounds.push_back ({ name, juce::MemoryBlock (v.data(), v.size()) });
    }
    // One to a file is how most are kept: then the file has its name
    if (sounds.size() == 1 && (sounds[0].name.isEmpty() || sounds[0].name.startsWith ("Sound "))) sounds[0].name = fileName;
    for (size_t i = 0; i < sounds.size(); ++i) if (sounds[i].name.isEmpty()) sounds[i].name = "Sound " + twoDigits ((int) i + 1);
    return sounds;
}

std::vector<Sound> readNord (const juce::MemoryBlock& file)
{
    // Clavia, channel, 04 for this model, what it is, which one; then each value as two halves, the lower first
    std::vector<Sound> sounds;
    const auto sound = [] (Bytes p, const juce::String& name)
    {
        std::array<juce::uint8, nordSize> v {};
        for (size_t i = 0; i < v.size(); ++i) v[i] = (juce::uint8) ((p[2 * i] & 15) | (p[2 * i + 1] & 15) << 4);
        return Sound { name, juce::MemoryBlock (v.data(), v.size()) };
    };
    for (const auto& [m, size] : messagesIn (file))
    {
        if (size < 5 || m[0] != 0x33 || m[2] != 0x04) continue;
        const auto* p = m + 5;
        const auto left = size - 5;
        if (m[3] <= 0x0d && left >= 2 * nordSize && left < 4 * nordSize)
        {
            auto name = left > 2 * nordSize ? textOf (p + 2 * nordSize, left - 2 * nordSize) : juce::String();
            if (name.isEmpty()) name = "Program " + (m[3] > 1 ? juce::String (m[3]) + "-" : juce::String()) + twoDigits (m[4] + 1);
            sounds.push_back (sound (p, name));
        }
        else if ((m[3] == 0x1e || m[3] == 0x1f) && left >= 2 * 328)
        {
            // A performance: four programs, and later whether each is used
            for (size_t slot = 0; slot < 4; ++slot)
                if ((p[2 * (324 + slot)] & 1) != 0)
                    sounds.push_back (sound (p + slot * 2 * nordSize, "Performance " + juce::String::charToString ((juce::juce_wchar) ('A' + m[4] / 10))
                                                                      + juce::String (m[4] % 10) + " " + juce::String::charToString ((juce::juce_wchar) ('a' + (int) slot))));
        }
    }
    return sounds;
}

/** A Nord Lead 3 program, as the manual's "Patch (Program) dump format" gives it: a stream of bits,
    most significant first, each setting only as wide as it needs. These are the widths, in order. */
enum Nord3 : int
{
    n3Osc1Shape, n3Osc2Coarse, n3Osc2Fine, n3Osc2Shape, n3OscMix, n3OscMod, n3Lfo1Rate, n3Lfo1Amount, n3Lfo2Rate, n3Lfo2Amount,
    n3AmpAttack, n3AmpDecay, n3AmpSustain, n3AmpRelease, n3Level, n3FiltAttack, n3FiltDecay, n3FiltSustain, n3FiltRelease,
    n3ModAttack, n3ModDecay, n3ModAmount, n3FiltAmount, n3Freq1, n3Resonance, n3Freq2, n3UnisonAmount, n3Dist, n3Sync1Tune, n3Sync2Tune,
    n3Seed1, n3Seed2, n3Osc1ModAmount, n3Osc2ModAmount, n3Osc2Carrier, n3Osc2NoiseType, n3Osc2ModPitch, n3Osc2NoiseFreq, n3Spare1, n3Spare2,
    n3GlideRate, n3ArpRate, n3VibratoRate, n3VibratoAmount, n3ArpDivisor, n3Lfo1Divisor, n3Lfo2Divisor, n3Transpose, n3Spare3, n3Spare4,
    n3Osc1Wave, n3Osc1Sync, n3Osc2Wave, n3Osc2Sync, n3Osc2Keys, n3Osc2Partial, n3OscModType,
    n3Lfo1Wave, n3Lfo1To, n3Lfo1EnvKbs, n3Lfo1Spare, n3Lfo1Mono, n3Lfo1Spare2, n3Lfo1Invert,
    n3Lfo2Wave, n3Lfo2To, n3Lfo2EnvKbs, n3Lfo2Spare, n3Lfo2Mono, n3Lfo2Spare2, n3Lfo2Invert,
    n3ModSpare, n3ModInvert, n3ModTo, n3ModRelease, n3ModRepeat, n3Filt1Type, n3Filt1Slope, n3FiltVelocity, n3Filt1Keys, n3FiltInvert,
    n3AmpExp, n3ModExp, n3FiltExp, n3FiltDual, n3Filt2Env, n3Filt2Type, n3FiltBypass, n3Lfo1Clock, n3Lfo2Clock, n3ArpClock, n3MixNoise,
    n3GlideMode, n3VibratoSource, n3Mono, n3ArpRun, n3Spare5, n3Unison, n3OctaveShift, n3ChordMem, n3ArpMode, n3ArpRange, n3ArpKeys,
    n3Spare6, n3ArpMask, n3Legato, n3MonoAlloc, n3Morphs // then four groups of 26 signed bytes: wheel, aftertouch, velocity, keyboard
};
constexpr int nord3Widths[n3Morphs] {
    7, 7, 7, 7, 7, 7, 7, 7, 7, 7,   7, 7, 7, 7, 7, 7, 7, 7, 7,   7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
    7, 7, 7, 7, 7, 7, 7, 7, 8, 8,   7, 7, 7, 7, 7, 7, 7, 7, 8, 8,
    3, 1, 3, 1, 1, 1, 3,   3, 4, 2, 1, 1, 1, 1,   3, 4, 2, 1, 1, 1, 1,   1, 1, 4, 1, 1, 3, 2, 1, 1, 1,
    1, 1, 1, 1, 1, 3, 1, 1, 1, 1, 1,   2, 2, 1, 1, 1, 1, 3, 1, 3, 3, 1,   2, 16, 1, 2 };
constexpr int nord3MorphParams = 26;

struct Nord3Bits
{
    Bytes data;
    size_t size;
    int bit (size_t i) const { return i / 8 < size ? (data[i / 8] >> (7 - i % 8)) & 1 : 0; }
    int read (size_t from, int width) const { int v = 0; for (int k = 0; k < width; ++k) v = v * 2 + bit (from + (size_t) k); return v; }
    int operator[] (int which) const
    {
        // The manual's table of the switches leaves out some spare bits and has the arpeggiator's pattern too
        // short. These widths put every switch of 1280 real programs in range, with every spare bit clear.
        size_t at = 0;
        for (int i = 0; i < which; ++i) at += (size_t) nord3Widths[i];
        return read (at, nord3Widths[which]);
    }
    /** How far a morph group moves one of the 26: in knob steps, either way. */
    int morph (int group, int param) const
    {
        size_t at = 0;
        for (int i = 0; i < n3Morphs; ++i) at += (size_t) nord3Widths[i];
        return (juce::int8) read (at + (size_t) (group * nord3MorphParams + param) * 8, 8);
    }
};

std::vector<Sound> readNord3 (const juce::MemoryBlock& file)
{
    // Clavia, device, 09 for this model, 20 or 21 for a program, where it was, its name, sixteen spares, its
    // version as two 7-bit bytes, then the program's bits. The manual says they are "8 to 7 bit converted"
    // without saying how, so both ways that is usually done are tried: the version number, which the
    // program's bits begin with too, tells which is right.
    std::vector<Sound> sounds;
    for (const auto& [m, size] : messagesIn (file))
    {
        if (size < 40 + 190 || m[0] != 0x33 || m[2] != 0x09 || (m[3] != 0x20 && m[3] != 0x21)) continue;
        const auto version = m[38] << 7 | m[39];
        const auto* p = m + 40;
        const auto count = size - 40;

        // As one stream of 7-bit groups
        std::vector<juce::uint8> stream ((count * 7 + 7) / 8, 0);
        for (size_t i = 0; i < count * 7; ++i)
            if ((p[i / 7] >> (6 - i % 7)) & 1) stream[i / 8] |= (juce::uint8) (0x80 >> (i % 8));
        // Or as groups of eight: a byte of the top bits, then the seven bytes they belong to
        std::vector<juce::uint8> grouped;
        for (size_t g = 0; g + 1 < count; g += 8)
            for (size_t k = 1; k < 8 && g + k < count; ++k)
                grouped.push_back ((juce::uint8) (p[g + k] | ((p[g] >> (7 - k)) & 1) << 7));

        const auto startsWithVersion = [version] (const std::vector<juce::uint8>& v) { return v.size() > 2 && (v[0] << 8 | v[1]) == version && version > 0; };
        const auto& bits = startsWithVersion (grouped) && ! startsWithVersion (stream) ? grouped : stream;
        const auto skip = startsWithVersion (bits) ? (size_t) 2 : (size_t) 0;
        std::array<juce::uint8, nord3Size> v {};
        for (size_t i = 0; i < v.size() && i + skip < bits.size(); ++i) v[i] = bits[i + skip];

        auto name = textOf (m + 6, 16);
        if (name.isEmpty()) name = m[3] == 0x21 ? "Program " + juce::String (m[4] + 1) + "-" + juce::String (m[5] + 1).paddedLeft ('0', 3)
                                                : "Slot " + juce::String::charToString ((juce::juce_wchar) ('A' + juce::jlimit (0, 3, (int) m[4])));
        sounds.push_back ({ name, juce::MemoryBlock (v.data(), v.size()) });
    }
    return sounds;
}

std::vector<Sound> readVirus (const juce::MemoryBlock& file)
{
    std::vector<Sound> sounds;
    for (const auto& [m, size] : messagesIn (file))
    {
        static constexpr juce::uint8 start[] { 0x00, 0x20, 0x33, 0x01 };
        if (size < 8 + virusSize || std::memcmp (m, start, 4) != 0 || m[5] != 0x10) continue; // 10 is a single sound
        const auto* p = m + 8;
        auto name = textOf (p + 240, 10);
        if (name.isEmpty()) name = "Single " + juce::String::charToString ((juce::juce_wchar) ('A' + juce::jlimit (0, 25, m[6] - 1))) + juce::String (m[7]);
        if (size >= 8 + 2 * virusSize + 1)
        {
            // A Virus TI's: its pages A and B, a checksum, then its pages 6E and 6F
            juce::MemoryBlock both (p, virusSize);
            both.append (p + virusSize + 1, virusSize);
            sounds.push_back ({ name, std::move (both) });
        }
        else sounds.push_back ({ name, juce::MemoryBlock (p, virusSize) });
    }
    return sounds;
}

//==============================================================================
enum Synth1Value
{
    sOsc1Shape, sOsc2Shape, sOsc2Pitch, sOsc2Fine, sOsc2Keys, sMix, sSync, sRing, sWidth, sKeyShift, sModOn, sModAmount, sModAttack, sModDecay,
    sFilterType, sFilterAttack, sFilterDecay, sFilterSustain, sFilterRelease, sCutoff, sResonance, sFilterAmount, sFilterKeys, sSaturation, sFilterTouch,
    sAttack, sDecay, sSustain, sRelease, sGain, sTouch, sMode = 38, sGlide, sBend, sLfo1To, sLfo1Type, sLfo1Speed, sLfo1Depth, sFm,
    sLfo2To, sLfo2Type, sLfo2Speed, sLfo2Depth, sSens1, sSens2, sLfo1On = 57, sLfo2On, sLfo1Sync = 67, sLfo2Sync = 69, sModTo = 71,
    sUnison = 73, sUnisonDetune = 75, sDetune1 = 76, sSource1 = 86, sAssign1, sSource2, sAssign2, sUnisonVoices = 93, sSubGain = 95, sSubShape, sSubOctave
};

/** What Synth1 starts from, for what a preset doesn't say. */
constexpr std::array<int, synth1Values> synth1Defaults {
    2, 1, 51, 81, 1, 69, 0, 0, 64, 0, 0, 64, 0, 0, 1, 0, 40, 21, 69, 32, 22, 83, 64, 0, 0, 0, 64, 107, 78, 68, 0, 1, 0, 11, 64, 8, 51, 20, 0, 0, 12, 3, 5, 48, 19, 0,
    5, 1, 64, 64, 74, 74, 64, 64, 50, 64, 40, 1, 1, 0, 64, 64, 64, 64, 2, 0, 0, 0, 0, 0, 0, 0, 64, 0, 0, 22, 0, 0, 0, 64, 64, 64, 0, 66, 64, 24,
    45057, 44, 45057, 43, 64, 0, 0, 2, 16, 0, 1, 1, 64 };

std::vector<Sound> readSynth1 (const juce::MemoryBlock& file)
{
    // Text: a name, then "ver=number" and others like it, then "which,value" lines
    if (file.getSize() > 64 << 10) return {};
    const auto* chars = static_cast<const char*> (file.getData());
    const auto size = (int) file.getSize();
    juce::String text;
    if (juce::CharPointer_UTF8::isValidString (chars, size)) text = juce::String::fromUTF8 (chars, size);
    else for (int i = 0; i < size; ++i) text << juce::String::charToString ((juce::juce_wchar) (juce::uint8) chars[i]); // an older one, of single bytes
    const auto lines = juce::StringArray::fromLines (text);
    auto v = synth1Defaults;
    int version = 0, found = 0;
    for (int i = 1; i < lines.size(); ++i)
    {
        const auto& line = lines[i];
        if (line.startsWith ("ver=")) version = line.substring (4).getIntValue();
        const auto comma = line.indexOfChar (',');
        if (comma < 1 || ! line.substring (0, comma).trim().containsOnly ("0123456789")) continue;
        const auto which = line.substring (0, comma).getIntValue();
        if (which >= (int) synth1Values || comma > 4) continue;
        const auto isBig = which >= sSource1 && which <= sAssign2, isShift = which == sKeyShift;
        v[(size_t) which] = juce::jlimit (isBig ? -1 : isShift ? -24 : 0, isBig ? 65535 : isShift ? 24 : 127, line.substring (comma + 1).getIntValue());
        ++found;
    }
    if (found < 2) return {};

    // Older versions meant other things by the same numbers
    const auto group = version == 0 || version == 100 ? legacy::kVer100 : version == 105 || version == 106 ? legacy::kVer105
                     : version == 107 || version == 108 ? legacy::kVer107 : 0;
    if (group != 0)
    {
        const auto old = v;
        for (const auto& r : legacy::kRules)
            if ((r.groups & group) != 0)
                v[(size_t) r.param] = r.table < 0 ? r.value : legacy::kTables[r.table][juce::jlimit (0, 127, old[(size_t) r.param])];
        v[sSens1] = 64 + old[sSens1] * (127 - old[sLfo1Depth]) * 63 / (127 * 127);
        v[sSens2] = 64 + old[sSens2] * (127 - old[sLfo1Speed]) * 63 / (127 * 127);
        const auto mono = old[sMode] != 0;
        v[sUnisonVoices] = mono ? 4 : 2;
        v[sUnisonDetune] = group == legacy::kVer107 ? legacy::kTables[mono ? legacy::kUnisonDetuneMono : legacy::kUnisonDetunePoly][juce::jlimit (0, 127, old[sUnisonDetune])]
                         : mono ? 70 : 48;
    }

    juce::MemoryBlock data (synth1Size);
    for (size_t i = 0; i < v.size(); ++i)
    {
        data[2 * i] = (char) (v[i] & 255);
        data[2 * i + 1] = (char) ((v[i] >> 8) & 255);
    }
    auto name = lines[0].trim().substring (0, 60);
    return { { name.isEmpty() ? juce::String ("No name") : name, data } };
}

std::vector<Sound> readObxf (const juce::String& name, const juce::MemoryBlock& file)
{
    const auto* b = static_cast<const char*> (file.getData());
    const auto size = file.getSize();
    constexpr std::string_view tag = "<OB-Xf";
    if (size < 64 || size > 256 << 10 || std::memcmp (b, "CcnK", 4) != 0 || std::memcmp (b + 8, "FPCh", 4) != 0
        || std::search (b, b + size, tag.begin(), tag.end()) == b + size) return {};
    return { { name, file } };
}

//==============================================================================
/** Turns a knob that goes from 0 to 127 into time, in steps that are equal to the ear. */
float msOf (int knob, float least, float doubling) { return least * std::exp2 ((float) juce::jlimit (0, 127, knob) / doubling); }
float part (int knob) { return juce::jlimit (0.0f, 1.0f, (float) knob / 127.0f); }
float about64 (int knob) { return juce::jlimit (-1.0f, 1.0f, (float) (knob - 64) / 63.0f); }
float percent (float x) { return juce::jlimit (-100.0f, 100.0f, 100.0f * x); }
float within (float x, float lo, float hi) { return juce::jlimit (lo, hi, x); }
float decibels (float gain) { return juce::jlimit (-24.0f, 12.0f, juce::Decibels::gainToDecibels (gain, -24.0f)); }

/** The same note in an octave that can be reached. */
float inReach (float semitones, float lo, float hi)
{
    while (semitones < lo) semitones += 12.0f;
    while (semitones > hi) semitones -= 12.0f;
    return semitones;
}

/** Which of the tempo's lengths, as our LFOs offer them, is nearest to this many beats. */
float followFor (double beats)
{
    static constexpr double all[] { 4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0 };
    int best = 0;
    for (int i = 1; i < 8; ++i)
        if (std::abs (std::log2 (all[i] / beats)) < std::abs (std::log2 (all[best] / beats))) best = i;
    return (float) (best + 1);
}

Module::Settings prophetSettings (Bytes v)
{
    const auto isOn = [v] (size_t i) { return v[i] != 0 ? 1.0f : 0.0f; };
    const auto tune = [v] (size_t i) { return std::round (((float) v[i] - 48.6f) / 2.036f); }; // semitones from where ours plays
    const auto split = [] (float semitones)
    {
        const auto octave = juce::jlimit (-2.0f, 2.0f, std::round (semitones / 12.0f));
        return std::pair (octave + 2.0f, juce::jlimit (-12.0f, 12.0f, semitones - 12.0f * octave));
    };
    const auto [octaveA, restA] = split (tune (0));
    const auto [octaveB, restB] = split (tune (1));
    const auto moves = [&] (size_t i) { return isOn (i); };
    const auto onlyFilter = v[31] != 0 && v[27] == 0 && v[28] == 0;
    const auto start = part (v[22]);
    const auto follow = juce::jmin (2, (int) v[19]);              // off, half, full: from the lowest of its five octaves of keys, where ours goes from middle C
    const auto onlyRings = v[14] + v[15] + v[16] < 4 && v[18] > 100; // the filter singing by itself; ours needs something to start it
    Module::Settings s {
        { "aOctave", octaveA }, { "aTune", restA }, { "aSaw", isOn (3) }, { "aPulse", isOn (4) }, { "aWidth", part (v[8]) }, { "aSync", isOn (10) },
        { "bOctave", octaveB }, { "bTune", within (restB + part (v[2]), -12.0f, 12.0f) }, { "bSaw", isOn (5) }, { "bTriangle", isOn (6) }, { "bPulse", isOn (7) },
        { "bWidth", part (v[9]) }, { "bLow", isOn (11) }, { "bKeys", isOn (12) },
        { "aLevel", part (v[14]) }, { "bLevel", part (v[15]) }, { "noise", onlyRings ? 0.03f : part (v[16]) },
        { "cutoff", within (msOf (v[17], 16.0f, 12.2f) * std::exp2 ((float) follow), 20.0f, 18000.0f) }, { "resonance", part (v[18]) }, { "envAmount", part (v[40]) }, { "keyTrack", (float) follow },
        { "filterAttack", msOf (v[43], 1.0f, 9.6f) }, { "filterDecay", msOf (v[45], 5.0f, 11.3f) }, { "filterSustain", part (v[47]) }, { "filterRelease", v[51] != 0 ? msOf (v[49], 5.0f, 11.3f) : 20.0f },
        { "loudAttack", msOf (v[44], 1.0f, 9.6f) }, { "loudDecay", msOf (v[46], 5.0f, 11.3f) }, { "loudSustain", part (v[48]) }, { "loudRelease", v[51] != 0 ? msOf (v[50], 5.0f, 11.3f) : 20.0f },
        { "pmEnv", 0.9f * part (v[32]) }, { "pmB", 0.9f * part (v[33]) }, { "pmFreqA", moves (34) }, { "pmWidthA", moves (35) }, { "pmFilter", moves (36) },
        { "lfoShape", v[24] != 0 ? 0.0f : v[23] != 0 ? 1.0f : v[25] != 0 ? 2.0f : 0.0f }, { "lfoRate", within (msOf (v[21], 0.022f, 8.77f), 0.05f, 30.0f) }, { "lfoNoise", part (v[26]) },
        { "lfoAmount", onlyFilter ? 0.9f : 0.6f }, { "modBase", start * start },
        { "wmFreqA", moves (27) }, { "wmFreqB", moves (28) }, { "wmWidthA", moves (29) }, { "wmWidthB", moves (30) }, { "wmFilter", moves (31) },
        { "voicing", v[52] != 0 ? 2.0f : 0.0f }, { "glide", v[13] > 0 ? msOf (v[13], 4.8f, 14.1f) : 2.0f },
        { "touch", v[41] != 0 || v[42] != 0 ? 0.4f : 0.1f } };
    return s;
}

/** Where the Morph Lead's morph gets to. */
struct MorphTo
{
    Module::Settings& s;
    void operator() (const char* id, float amount) const { if (std::abs (amount) > 0.005f) s.push_back ({ id, percent (amount) }); }
};

Module::Settings nordSettings (Bytes v)
{
    const auto sens = [v] (size_t i) { return (float) (juce::int8) v[25 + i]; }; // how far velocity or the morph moves each of the first 25
    const auto flags = v[52];
    const auto isSync = (flags & 1) != 0, isRing = (flags & 2) != 0, isDriven = (flags & 16) != 0;
    static constexpr float wave1[] { 1, 0, 2, 3 }, wave2[] { 1, 0, 2, 4 }, shapes[] { 3, 1, 0, 2, 4 }, modTo[] { 0, 1, 2, 0 }, modes[] { 1, 2, 0 }, lfoTo[] { 3, 2, 1, 0, 4 };
    const auto pick = [] (const float* from, int n, int i) { return from[juce::jlimit (0, n - 1, i)]; };
    const auto hz = [] (int knob) { return within (msOf (knob, 0.1f, 11.3f), 0.05f, 40.0f); };
    const auto squared = [] (int knob) { return part (knob) * part (knob); };
    const auto wheel = v[59] == 4; // the mod wheel morphs, not velocity
    auto anySens = false;
    for (size_t i = 0; i < 25; ++i) anySens = anySens || v[25 + i] != 0;

    // The volume: what is heard when played hard, unless the wheel is what changes it
    const auto loudest = juce::jlimit (1.0f, 127.0f, (float) v[17] + (wheel ? 0.0f : juce::jmax (0.0f, sens (17))));
    const auto loudTouch = wheel ? 0.0f : juce::jlimit (0.0f, 1.0f, sens (17) / loudest);

    // Of the two LFOs, the first does most. The second is a vibrato, or stands in when the first does nothing.
    const auto secondMoves = v[24] > 0 && (v[65] == 3 || v[65] == 7);
    const auto useSecond = v[22] == 0 && v[47] == 0 && v[59] != 3 && secondMoves;
    const auto lfoTarget = useSecond ? (v[65] == 3 ? 5.0f : 2.0f) : pick (lfoTo, 5, v[57]);
    const auto lfoKnob = useSecond ? v[24] : v[22];

    const auto mod = about64 (v[20]);
    const auto semis = (float) juce::jlimit (0, 120, (int) v[0]) - 60.0f;
    const auto cutoff = within (msOf (v[3], 20.0f, 12.7f), 20.0f, 18000.0f);
    Module::Settings s {
        { "wave1", pick (wave1, 4, v[50]) }, { "wave2", pick (wave2, 4, v[51]) }, { "semi2", inReach (semis, -24.0f, 48.0f) }, { "fine2", within (0.78f * (float) (v[1] - 64), -50.0f, 50.0f) },
        { "sync", isSync ? 1.0f : 0.0f }, { "ring", isRing ? 1.0f : 0.0f }, { "fmBack", 1 }, { "keys2", v[54] != 0 ? 1.0f : 0.0f },
        { "fm", isRing ? 0.0f : part (v[7]) }, { "mix", part (v[2]) }, { "pulseWidth", 0.5f + 0.45f * part (v[6]) }, { "transpose", 12.0f * (float) (juce::jlimit (0, 4, (int) v[64]) - 2) },
        { "modAttack", within (msOf (v[18], 0.5f, 8.9f), 0.5f, 5000.0f) }, { "modDecay", within (msOf (v[19], 5.0f, 11.3f), 5.0f, 8000.0f) }, { "modTo", pick (modTo, 4, v[61]) },
        { "modAmount", v[61] == 3 ? 0.0f : percent (v[61] == 0 ? mod * 2.5f : mod) },
        { "filterType", (float) juce::jlimit (0, 4, (int) v[53]) }, { "cutoff", cutoff }, { "resonance", 0.95f * part (v[4]) }, { "filterEnv", percent (part (v[5])) },
        { "keyTrack", (float) juce::jlimit (0, 3, (int) v[55]) }, { "filterTouch", v[63] != 0 ? 0.75f : 0.0f }, { "drive", isDriven ? 0.5f : 0.0f },
        { "filterAttack", msOf (v[8], 0.5f, 8.9f) }, { "filterDecay", msOf (v[9], 5.0f, 11.3f) }, { "filterSustain", part (v[10]) }, { "filterRelease", msOf (v[11], 5.0f, 11.3f) },
        { "loudAttack", msOf (v[12], 0.5f, 8.9f) }, { "loudDecay", msOf (v[13], 5.0f, 11.3f) }, { "loudSustain", part (v[14]) }, { "loudRelease", msOf (v[15], 5.0f, 11.3f) },
        { "loudTouch", loudTouch }, { "volume", decibels (loudest / 90.0f) },
        { "lfoShape", useSecond ? 0.0f : pick (shapes, 5, v[56]) }, { "lfoRate", hz (useSecond ? v[23] : v[21]) }, { "lfoTo", lfoTarget },
        { "lfoAmount", lfoTarget <= 1.0f ? squared (lfoKnob) : part (lfoKnob) },
        { "vibrato", v[65] == 4 ? within (3.5f * part (v[24]), 0.0f, 1.0f) : 0.0f }, { "vibratoRate", within (hz (v[23]), 1.0f, 12.0f) }, { "vibratoDelay", 0 },
        { "mode", pick (modes, 3, v[58]) }, { "unison", v[60] != 0 ? 1.0f : 0.0f }, { "glide", v[16] > 0 ? msOf (v[16], 3.0f, 13.1f) : 2.0f } };

    const MorphTo morph { s };
    if (anySens)
    {
        s.push_back ({ "morphFrom", wheel ? 0.0f : 1.0f });
        morph ("morphCutoff", sens (3) / 12.7f / 5.0f);
        morph ("morphResonance", sens (4) / 127.0f);
        morph ("morphEnv", sens (5) / 127.0f);
        morph ("morphWidth", sens (6) / 127.0f);
        if (! isRing) morph ("morphFm", sens (7) / 127.0f);
        morph ("morphPitch2", sens (0) / 24.0f);
        morph ("morphMix", sens (2) / 127.0f);
        morph ("morphAttack", sens (12) / 8.9f / 4.0f);
        morph ("morphDecay", sens (13) / 11.3f / 4.0f);
        if (! useSecond) morph ("morphLfoRate", sens (21) / 11.3f / 3.0f);
        if (! useSecond) morph ("morphLfoAmount", lfoTarget <= 1.0f ? sens (22) * std::abs (sens (22)) / 16129.0f : sens (22) / 127.0f);
    }
    else // the wheel is free to do what it was set to
    {
        if (v[59] == 0)      morph ("morphCutoff", (127.0f - (float) v[3]) / 12.7f / 5.0f);
        else if (v[59] == 1) morph ("morphFm", 1.0f - part (v[7]));
        else if (v[59] == 2) morph ("morphPitch2", 1.0f);
        else if (v[59] == 3) morph ("morphLfoAmount", lfoTarget <= 1.0f ? 0.06f : 0.5f);
    }
    return s;
}

Module::Settings synth1Settings (Bytes data)
{
    std::array<int, synth1Values> v {};
    for (size_t i = 0; i < v.size(); ++i) v[i] = data[2 * i] | data[2 * i + 1] << 8;
    v[sKeyShift] = (juce::int16) v[sKeyShift];

    const auto seconds = [] (int knob) { return 0.0011f * std::exp2 ((float) knob / 10.14f); }; // how fast it decays
    const auto attack = [] (int knob) { return within (msOf (knob, 0.5f, 8.05f), 0.5f, 10000.0f); };
    const auto decay = [&] (int knob) { return within (3000.0f * seconds (knob), 5.0f, 12000.0f); };
    const auto release = [&] (int knob) { return within (4600.0f * seconds (knob), 5.0f, 12000.0f); };
    const auto cents = [] (int knob) { return 666.0f * (std::exp2 ((float) knob / 38.3f) - 1.0f); }; // of an LFO at a pitch
    static constexpr float wave1[] { 3, 0, 1, 2 }, wave2[] { 0, 0, 1, 2, 4 }, shapes[] { 1, 0, 2, 3, 4, 0 }, types[] { 0, 1, 2, 3, 1 }, subs[] { 3, 2, 0, 1 };

    const auto d = v[sOsc2Pitch] - 64;
    auto semis = (float) (d - (int) std::floor ((float) (d + 9) / 18.0f)); // of 18 steps, two are the same
    auto fine = (float) v[sOsc2Fine] - 64.0f;
    fine = std::abs (fine) <= 2.0f ? 0.0f : fine - (fine > 0.0f ? 2.0f : -2.0f);
    if (std::abs (fine) > 50.0f) { semis += fine > 0.0f ? 1.0f : -1.0f; fine -= fine > 0.0f ? 100.0f : -100.0f; fine = juce::jlimit (-50.0f, 50.0f, fine); }

    auto second = wave2[juce::jlimit (0, 4, v[sOsc2Shape])], mix = part (v[sMix]);
    if (v[sSubGain] > 0 && v[sMix] < 10 && v[sSync] == 0 && v[sRing] == 0 && v[sFm] == 0 && ! (v[sModOn] != 0 && v[sModTo] == 0))
    {
        // The second oscillator isn't heard: it can be the sub oscillator, which ours hasn't
        second = subs[juce::jlimit (0, 3, v[sSubShape])];
        semis = v[sSubOctave] != 0 ? -12.0f : 0.0f;
        fine = 0.0f;
        mix = (float) v[sSubGain] / ((float) v[sSubGain] + 32.0f);
    }

    // Two LFOs go into one and a vibrato
    struct Lfo { int to, type, speed, depth; bool synced; bool isVibrato; float follow, hz; };
    std::array<Lfo, 2> lfos {{ { v[sLfo1To], v[sLfo1Type], v[sLfo1Speed], v[sLfo1On] != 0 ? v[sLfo1Depth] : 0, v[sLfo1Sync] != 0, false, 0.0f, 1.0f },
                               { v[sLfo2To], v[sLfo2Type], v[sLfo2Speed], v[sLfo2On] != 0 ? v[sLfo2Depth] : 0, v[sLfo2Sync] != 0, false, 0.0f, 1.0f } }};
    for (auto& l : lfos)
    {
        static constexpr double beats[] { 64, 48, 36, 32, 24, 18, 16, 12, 9, 8, 6, 4, 3.5, 3, 2, 1.75, 1.5, 4.0 / 3, 1, 0.875, 0.75, 2.0 / 3, 0.5, 0.375, 1.0 / 3, 0.25, 1.0 / 6, 0.125, 1.0 / 12, 1.0 / 24 };
        const auto length = beats[juce::jlimit (0, 127, l.speed) * 30 / 128];
        l.hz = within (std::exp2 ((float) l.speed / 12.04f) / 12.0f, 0.05f, 40.0f);
        if (l.synced && length >= 0.15 && length <= 5.0) l.follow = followFor (length);
        else if (l.synced) l.hz = within ((float) (2.0 / length), 0.05f, 40.0f); // as fast as it would be at 120
        l.isVibrato = l.to == 2 && (l.type == 1 || l.type == 5) && cents (l.depth) < 100.0f && l.hz >= 1.0f && l.follow == 0.0f;
        if (l.to < 1 || l.to > 6) l.depth = 0; // there is no moving it from side to side
    }
    const auto use = lfos[0].depth > 0 && ! lfos[0].isVibrato ? 0 : lfos[1].depth > 0 && ! lfos[1].isVibrato ? 1 : -1;
    const auto shake = lfos[0].depth > 0 && lfos[0].isVibrato ? 0 : lfos[1].depth > 0 && lfos[1].isVibrato ? 1 : -1;

    auto cutoff = (float) v[sCutoff];
    // How loud: theirs has up to eight copies that add up, and ours three. Its gain is steeper, to the power of 1.9, which would leave many too soft here.
    const auto copies = v[sUnison] != 0 ? std::sqrt ((float) juce::jlimit (2, 8, v[sUnisonVoices]) / 3.0f) : 1.0f;
    Module::Settings s {
        { "wave1", wave1[juce::jlimit (0, 3, v[sOsc1Shape])] }, { "wave2", second }, { "semi2", inReach (semis, -24.0f, 48.0f) }, { "fine2", fine }, { "transpose", (float) juce::jlimit (-24, 24, v[sKeyShift]) },
        { "sync", v[sSync] != 0 ? 1.0f : 0.0f }, { "ring", v[sRing] != 0 ? 1.0f : 0.0f }, { "fmBack", 1 }, { "keys2", v[sOsc2Keys] != 0 ? 1.0f : 0.0f },
        { "mix", mix }, { "pulseWidth", within (part (v[sWidth]), 0.05f, 0.95f) },
        // How far it pushes, in turns, depends on both notes; ours takes the root of it
        { "fm", v[sFm] > 0 ? within (std::sqrt (0.0935f * (std::exp2 ((float) v[sFm] / 12.95f) - 1.0f) / std::exp2 (semis / 12.0f) / juce::MathConstants<float>::twoPi / 1.5f), 0.0f, 1.0f) : 0.0f },
        { "filterType", types[juce::jlimit (0, 4, v[sFilterType])] }, { "resonance", 0.92f * part (v[sResonance]) }, { "filterEnv", percent ((float) (v[sFilterAmount] - 64) * 0.02245f) },
        { "keyTrack", std::round (3.0f * std::pow (part (v[sFilterKeys]), 0.8f)) }, { "filterTouch", v[sFilterTouch] != 0 ? 0.9f : 0.0f },
        { "drive", v[sSaturation] > 0 ? within (0.00875f * (std::exp2 ((float) v[sSaturation] / 11.9f) - 1.0f), 0.0f, 1.0f) : 0.0f },
        { "filterAttack", attack (v[sFilterAttack]) }, { "filterDecay", decay (v[sFilterDecay]) }, { "filterSustain", part (v[sFilterSustain]) }, { "filterRelease", release (v[sFilterRelease]) },
        { "loudAttack", attack (v[sAttack]) }, { "loudDecay", decay (v[sDecay]) }, { "loudSustain", part (v[sSustain]) }, { "loudRelease", release (v[sRelease]) },
        { "loudTouch", 1.0f - juce::Decibels::decibelsToGain (-15.0f * (float) v[sTouch] / 64.0f) }, { "volume", decibels (copies * std::pow ((float) juce::jmax (1, v[sGain]) / 64.0f, 1.2f)) },
        { "mode", (float) juce::jlimit (0, 2, v[sMode]) }, { "glide", v[sGlide] > 0 ? within (25.5f * (std::exp2 ((float) v[sGlide] / 21.5f) - 1.0f), 2.0f, 2500.0f) : 2.0f },
        { "bendRange", within ((float) v[sBend], 1.0f, 12.0f) } };

    if (v[sUnison] != 0)        { s.push_back ({ "unison", 1 }); s.push_back ({ "unisonDetune", std::pow (part (v[sUnisonDetune]), 0.95f) }); }
    else if (v[sDetune1] > 0)   { s.push_back ({ "unison", 1 }); s.push_back ({ "unisonDetune", std::sqrt (0.4f * part (v[sDetune1])) }); } // eight copies of one
    if (v[sModOn] != 0)
    {
        const auto amount = about64 (v[sModAmount]);
        const auto to = juce::jlimit (0, 2, v[sModTo]);
        s.insert (s.end(), { { "modAttack", juce::jmin (5000.0f, attack (v[sModAttack])) }, { "modDecay", juce::jmin (8000.0f, decay (v[sModDecay])) }, { "modTo", (float) to }, { "modAmount", percent (to == 0 ? 2.5f * amount : amount) } });
    }
    const auto amountOf = [&] (const Lfo& l, int depth) // and where the filter starts from, as theirs only opens it
    {
        if (l.to <= 2) return within (cents (depth) / 1200.0f, 0.0f, 1.0f);
        if (l.to == 3) return within (0.5f * (125.0f - juce::jmin (125.0f, (float) v[sCutoff])) * part (depth) / 12.624f / 4.0f, 0.0f, 1.0f);
        return part (depth);
    };
    if (use >= 0)
    {
        const auto& l = lfos[(size_t) use];
        static constexpr float targets[] { 0, 1, 0, 2, 5, 3, 4 };
        const auto amount = amountOf (l, l.depth);
        if (l.to == 3) cutoff += amount * 4.0f * 12.624f;
        s.insert (s.end(), { { "lfoTo", targets[(size_t) l.to] }, { "lfoShape", shapes[juce::jlimit (0, 5, l.type)] }, { "lfoRate", l.hz }, { "lfoFollow", l.follow }, { "lfoAmount", amount } });
    }
    if (shake >= 0)
    {
        const auto& l = lfos[(size_t) shake];
        s.insert (s.end(), { { "vibrato", std::sqrt (cents (l.depth) * 0.01f) }, { "vibratoRate", within (l.hz, 1.0f, 12.0f) }, { "vibratoDelay", 0 } });
    }
    s.push_back ({ "cutoff", within (16.7f * std::exp2 (cutoff / 12.624f), 20.0f, 18000.0f) });

    // What the mod wheel does
    const MorphTo morph { s };
    for (const auto [source, assign, sens] : { std::array { sSource1, sAssign1, sSens1 }, std::array { sSource2, sAssign2, sSens2 } })
    {
        if (v[(size_t) source] != 45057) continue;
        const auto steps = 127.0f * about64 (v[(size_t) sens]);
        const auto target = v[(size_t) assign];
        const auto sameLfo = [&] (int depthOf1, int depthOf2) { return target == (use == 1 ? depthOf2 : depthOf1); };
        if (target == sCutoff)            morph ("morphCutoff", steps / 12.624f / 5.0f);
        else if (target == sResonance)    morph ("morphResonance", steps / 127.0f);
        else if (target == sFilterAmount) morph ("morphEnv", steps * 0.02245f);
        else if (target == sFm)           morph ("morphFm", steps / 127.0f);
        else if (target == sMix)          morph ("morphMix", steps / 127.0f);
        else if (target == sWidth)        morph ("morphWidth", steps / 64.0f);
        else if (target == sOsc2Pitch)    morph ("morphPitch2", steps / 24.0f);
        else if (target == sAttack)       morph ("morphAttack", steps / 8.05f / 4.0f);
        else if (target == sDecay)        morph ("morphDecay", steps / 10.14f / 4.0f);
        else if (use >= 0 && sameLfo (sLfo1Depth, sLfo2Depth))
        {
            const auto& l = lfos[(size_t) use];
            morph ("morphLfoAmount", amountOf (l, juce::jlimit (0, 127, l.depth + juce::roundToInt (steps))) - amountOf (l, l.depth));
        }
        else if (use >= 0 && sameLfo (sLfo1Speed, sLfo2Speed)) morph ("morphLfoRate", steps / 12.04f / 3.0f);
    }
    return s;
}

/** A Nord Lead 3 program on the Morph Lead: two oscillators with sync and FM, one filter, the mod envelope,
    the first LFO that does something, and the morph group that moves most. */
Module::Settings nord3Settings (Bytes data)
{
    const Nord3Bits v { data, nord3Size };
    // 0.5 ms to 45 s on the Nord, within what Morph Lead's envelopes reach
    const auto attackMs = [] (int knob) { return within (msOf (knob, 0.5f, 7.72f), 0.5f, 10000.0f); };
    const auto envMs = [] (int knob) { return within (msOf (knob, 0.5f, 7.72f), 5.0f, 12000.0f); };
    const auto lfoHz = [] (int knob) { return within (0.0296f * std::pow (523.0f / 0.0296f, part (knob)), 0.05f, 40.0f); }; // 33.8 s to 523 Hz
    const auto squared = [] (int knob) { return part (knob) * part (knob); };

    // Oscillators: saw, pulse, triangle, sine, noise and dual sine
    const auto w1 = juce::jlimit (0, 5, v[n3Osc1Wave]), w2 = juce::jlimit (0, 5, v[n3Osc2Wave]);
    static constexpr float wave1[] { 0, 1, 2, 3, 0, 3 }, wave2[] { 0, 1, 2, 3, 4, 3 };
    const auto mixNoise = v[n3MixNoise] != 0;
    const auto semis = (float) juce::jlimit (-60, 60, v[n3Osc2Coarse] - 64);
    const auto pulseShape = w1 == 1 ? v[n3Osc1Shape] : v[n3Osc2Shape];

    // Oscillator modulation: DM, distortion, filter FM, FM, DFM, ring
    const auto modType = juce::jlimit (0, 5, v[n3OscModType]);
    const auto modAmount = part (v[n3OscMod]);
    const auto isFm = modType == 3 || modType == 4, isRing = modType == 5 && v[n3OscMod] >= 64;
    auto drive = modType == 1 ? modAmount : modType == 0 ? 0.4f : 0.0f;

    // Filter: LP, HP, BP, BR, Classic and Dist LP; the low-pass at 24, 12 or 6 dB
    const auto type = juce::jlimit (0, 5, v[n3Filt1Type]);
    float filterType = 1.0f;
    switch (type)
    {
        case 0: filterType = v[n3Filt1Slope] == 0 ? 1.0f : 0.0f; break;
        case 1: filterType = 2.0f; break;
        case 2: filterType = 3.0f; break;
        case 3: filterType = 4.0f; break;
        case 4: filterType = 1.0f; break;
        default: filterType = 0.0f; drive = juce::jmax (drive, part (v[n3Dist])); break;
    }
    const auto filterSign = v[n3FiltInvert] != 0 ? -1.0f : 1.0f;

    // Of the morph groups, the one that moves most becomes ours; velocity on the level is touch
    int group = -1, most = 0;
    for (int g = 0; g < 3; ++g)
    {
        int total = 0;
        for (int i = 0; i < nord3MorphParams; ++i) total += std::abs (v.morph (g, i));
        if (g == 2) total -= std::abs (v.morph (2, 25)); // the velocity on the level
        if (total > most) { most = total; group = g; }
    }
    const auto touchOnLevel = juce::jmax (0, v.morph (2, 25));
    const auto level = juce::jlimit (1, 127, v[n3Level]);

    Module::Settings s {
        { "wave1", wave1[w1] }, { "wave2", mixNoise ? 4.0f : wave2[w2] }, { "semi2", inReach (semis, -24.0f, 48.0f) },
        { "fine2", within ((float) (v[n3Osc2Fine] - 64) * 50.0f / 64.0f, -50.0f, 50.0f) },
        { "sync", v[n3Osc1Sync] != 0 || v[n3Osc2Sync] != 0 ? 1.0f : 0.0f }, { "keys2", v[n3Osc2Keys] != 0 ? 1.0f : 0.0f },
        { "pulseWidth", 0.5f + 0.45f * part (pulseShape) }, { "mix", part (v[n3OscMix]) },
        { "noise", w1 == 4 ? 0.7f * (1.0f - part (v[n3OscMix])) : 0.0f },
        { "fm", isFm ? modAmount : 0.0f }, { "fmBack", 1 }, { "ring", isRing ? 1.0f : 0.0f }, { "drive", within (drive, 0.0f, 1.0f) },
        { "filterType", filterType }, { "cutoff", within (msOf (v[n3Freq1], 20.0f, 12.7f), 20.0f, 18000.0f) }, { "resonance", 0.95f * part (v[n3Resonance]) },
        { "filterEnv", percent (filterSign * part (v[n3FiltAmount])) }, { "keyTrack", v[n3Filt1Keys] != 0 ? 3.0f : 0.0f },
        { "filterTouch", v[n3FiltVelocity] != 0 ? 0.75f : 0.0f },
        { "filterAttack", attackMs (v[n3FiltAttack]) }, { "filterDecay", envMs (v[n3FiltDecay]) }, { "filterSustain", part (v[n3FiltSustain]) }, { "filterRelease", envMs (v[n3FiltRelease]) },
        { "loudAttack", attackMs (v[n3AmpAttack]) }, { "loudDecay", envMs (v[n3AmpDecay]) }, { "loudSustain", part (v[n3AmpSustain]) }, { "loudRelease", envMs (v[n3AmpRelease]) },
        { "loudTouch", within ((float) touchOnLevel / (float) level, 0.0f, 1.0f) }, { "volume", decibels ((float) level / 100.0f) },
        { "mode", v[n3Mono] == 0 ? 0.0f : v[n3Legato] != 0 ? 2.0f : 1.0f }, { "unison", v[n3Unison] != 0 ? 1.0f : 0.0f },
        { "unisonDetune", part (v[n3UnisonAmount]) },
        { "glide", v[n3GlideMode] != 0 && v[n3GlideRate] > 0 ? msOf (v[n3GlideRate], 3.0f, 13.1f) : 2.0f },
        // Transpose is 48 in every program of real banks, so that is its middle; the octave switch's is 2
        { "transpose", (float) juce::jlimit (-12, 12, v[n3Transpose] - 48 + 12 * (juce::jlimit (0, 4, v[n3OctaveShift]) - 2)) } };

    // The mod envelope: to oscillator 2's pitch, the FM or the pulse width, as ours can
    {
        const auto to = juce::jlimit (0, 11, v[n3ModTo]);
        const auto sign = v[n3ModInvert] != 0 ? -1.0f : 1.0f;
        const auto amount = part (v[n3ModAmount]) * sign;
        const float target = to <= 2 ? 0.0f : to >= 6 && to <= 8 ? 2.0f : to == 9 ? 1.0f : -1.0f;
        if (target >= 0.0f)
            s.insert (s.end(), { { "modAttack", within (attackMs (v[n3ModAttack]), 0.5f, 5000.0f) }, { "modDecay", within (envMs (v[n3ModDecay]), 5.0f, 8000.0f) },
                                 { "modTo", target }, { "modAmount", percent (target == 0.0f ? 2.5f * amount : amount) } });
        else s.push_back ({ "modAmount", 0 });
    }

    // One LFO: the first, or the second if only it does anything
    const auto useSecond = v[n3Lfo1Amount] == 0 && v[n3Lfo2Amount] > 0 && v[n3Lfo2To] <= 9;
    const auto lfoTo = juce::jlimit (0, 11, useSecond ? v[n3Lfo2To] : v[n3Lfo1To]);
    static constexpr float targets[] { 0, 1, 0, 2, 2, 2, 3, 3, 3, 4, -1, 5 };
    const auto target = useSecond && lfoTo >= 10 ? -1.0f : targets[lfoTo];
    if (target >= 0.0f)
    {
        static constexpr float shapes[] { 0, 1, 2, 3, 4, 0 };
        static constexpr double periods[] { 128, 64, 32, 16, 8, 4, 2, 4.0 / 3.0, 1, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 }; // 32/1 to 1/32, in beats
        const auto amountKnob = useSecond ? v[n3Lfo2Amount] : v[n3Lfo1Amount];
        const auto clocked = (useSecond ? v[n3Lfo2Clock] : v[n3Lfo1Clock]) != 0;
        const auto beats = periods[juce::jlimit (0, 14, (useSecond ? v[n3Lfo2Divisor] : v[n3Lfo1Divisor]) * 15 / 128)];
        s.insert (s.end(), { { "lfoTo", target }, { "lfoShape", shapes[juce::jlimit (0, 5, useSecond ? v[n3Lfo2Wave] : v[n3Lfo1Wave])] },
                             { "lfoRate", lfoHz (useSecond ? v[n3Lfo2Rate] : v[n3Lfo1Rate]) },
                             { "lfoFollow", clocked && beats >= 0.15 && beats <= 5.0 ? followFor (beats) : 0.0f },
                             { "lfoAmount", target <= 1.0f ? squared (amountKnob) : part (amountKnob) } });
    }
    else s.push_back ({ "lfoAmount", 0 });

    // The morph group that moves most: the wheel, aftertouch or velocity
    if (group >= 0)
    {
        static constexpr float from[] { 0, 2, 1 }; // our wheel, pressure and touch
        s.push_back ({ "morphFrom", from[group] });
        const auto steps = [&] (int param) { return (float) v.morph (group, param); };
        const MorphTo morph { s };
        morph ("morphCutoff", steps (22) / 12.7f / 5.0f);
        morph ("morphResonance", steps (24) / 127.0f);
        morph ("morphEnv", filterSign * steps (21) / 127.0f);
        if (w1 == 1 || w2 == 1) morph ("morphWidth", steps (w1 == 1 ? 11 : 12) / 127.0f);
        if (isFm) morph ("morphFm", steps (9) / 127.0f);
        morph ("morphPitch2", steps (8) / 24.0f);
        morph ("morphMix", steps (10) / 127.0f);
        morph ("morphAttack", steps (13) / 7.72f / 4.0f);
        morph ("morphDecay", steps (14) / 7.72f / 4.0f);
        if (! useSecond) morph ("morphLfoRate", steps (0) / 11.3f / 3.0f);
        if (! useSecond) morph ("morphLfoAmount", steps (1) / 127.0f);
    }
    return s;
}

//==============================================================================
// Nord Lead 4 programs (.nl4s): a "CBIN" file of 343 bytes, its settings packed bit after bit, the highest bit of
// each byte first. The places are from daneos's nlconvert notes (doc/nl4s.md), which count from 20 bytes later than
// the files Nord Sound Manager saves; with that, every field of 976 programs from real banks is within its range.
// Bipolar amounts have their middle at 60. A bundle (.nl4sbundle) is a zip of programs.
constexpr size_t nord4Size = 343;
struct Nord4Field { int bit, bits; };
constexpr Nord4Field n4OctShift { 208, 3 };
constexpr Nord4Field n4Mono { 211, 1 };
constexpr Nord4Field n4Legato { 212, 1 };
constexpr Nord4Field n4Glide { 213, 7 };
constexpr Nord4Field n4Lfo1Shape { 222, 3 };
constexpr Nord4Field n4Lfo1Destination { 225, 3 };
constexpr Nord4Field n4Lfo1Rate { 230, 7 };
constexpr Nord4Field n4Lfo1Amount { 237, 7 };
constexpr Nord4Field n4Lfo2Shape { 250, 3 };
constexpr Nord4Field n4Lfo2Destination { 253, 3 };
constexpr Nord4Field n4Lfo2Rate { 258, 7 };
constexpr Nord4Field n4Lfo2Amount { 265, 7 };
constexpr Nord4Field n4Lfo2MasterClock { 272, 1 };
constexpr Nord4Field n4ModEnvAttack { 278, 7 };
constexpr Nord4Field n4ModEnvDecayRelease { 285, 7 };
constexpr Nord4Field n4ModEnvAmount { 292, 7 };
constexpr Nord4Field n4ModEnvDestination { 299, 3 };
constexpr Nord4Field n4Osc1Type { 304, 3 };
constexpr Nord4Field n4Osc2KbtOff { 317, 1 };
constexpr Nord4Field n4Osc2Type { 318, 3 };
constexpr Nord4Field n4Osc2Semitones { 321, 7 };
constexpr Nord4Field n4Osc2FineTune { 328, 7 };
constexpr Nord4Field n4Osc1ModType { 335, 3 };
constexpr Nord4Field n4Osc1ModAmount { 338, 7 };
constexpr Nord4Field n4OscMix { 345, 7 };
constexpr Nord4Field n4AmpEnvAttack { 352, 7 };
constexpr Nord4Field n4AmpEnvDecay { 359, 7 };
constexpr Nord4Field n4AmpEnvSustain { 366, 7 };
constexpr Nord4Field n4AmpEnvRelease { 373, 7 };
constexpr Nord4Field n4AmpVelocity { 380, 1 };
constexpr Nord4Field n4FilterAttack { 381, 7 };
constexpr Nord4Field n4FilterDecay { 388, 7 };
constexpr Nord4Field n4FilterSustain { 395, 7 };
constexpr Nord4Field n4FilterRelease { 402, 7 };
constexpr Nord4Field n4FilterType { 409, 3 };
constexpr Nord4Field n4FilterKbTrack { 412, 2 };
constexpr Nord4Field n4FilterVelocity { 414, 1 };
constexpr Nord4Field n4FilterDrive { 416, 7 };
constexpr Nord4Field n4FilterFreq { 423, 7 };
constexpr Nord4Field n4FilterResonance { 430, 7 };
constexpr Nord4Field n4FilterEnvAmount { 437, 7 };
constexpr Nord4Field n4Output { 444, 7 };
constexpr Nord4Field n4Unison { 451, 2 };
constexpr Nord4Field n4BendRange { 526, 4 };

int nord4 (Bytes d, Nord4Field f)
{
    int v = 0;
    for (int i = 0; i < f.bits; ++i)
    {
        const auto at = f.bit + i;
        v = (v << 1) | ((d[at / 8] >> (7 - at % 8)) & 1);
    }
    return v;
}

// The morphs: a count, then that many entries of 19 bits, in order: which knob, what moves it (0 the mod wheel, 1 touch,
// 2 to 8 the impulse morph buttons) and by how much. The wheel's and touch's are how far to go from the knob, signed.
// Worked out from 1044 real programs: the count fits all of them, and the knobs numbered here end within their range.
constexpr Nord4Field n4MorphCount { 596, 7 };
constexpr int n4MorphFirst = 603, n4MorphBits = 19, n4MostMorphs = 85;
constexpr std::pair<int, Nord4Field> n4Morphed[] {
    { 8, n4Lfo1Rate }, { 9, n4Lfo1Amount }, { 16, n4Lfo2Rate }, { 17, n4Lfo2Amount }, { 21, n4ModEnvDecayRelease }, { 22, n4ModEnvAmount },
    { 31, n4Osc2Semitones }, { 32, n4Osc2FineTune }, { 34, n4Osc1ModAmount }, { 35, n4OscMix },
    { 36, n4AmpEnvAttack }, { 37, n4AmpEnvDecay }, { 38, n4AmpEnvSustain }, { 39, n4AmpEnvRelease }, { 42, n4FilterDecay },
    { 49, n4FilterDrive }, { 50, n4FilterFreq }, { 51, n4FilterResonance }, { 52, n4FilterEnvAmount }, { 53, n4Output } };

Module::Settings nord4Settings (Bytes);

// What the impulse buttons set is the knob's own number instead: all of 32588 in those programs are within 0 to 127.
// 2 to 4 are one button each, 5 to 8 more than one at once.
std::vector<Module::Settings> nord4Impulses (Bytes data)
{
    const auto count = juce::jmin (n4MostMorphs, nord4 (data, n4MorphCount));
    std::vector<Module::Settings> all;
    const auto plain = nord4Settings (data);
    for (int source = 2; source <= 8; ++source)
    {
        // As the program would be with the knobs there
        std::array<juce::uint8, nord4Size> with;
        std::copy (data, data + nord4Size - 28, with.begin()); // as much as there is of one inside a performance
        std::fill (with.begin() + (nord4Size - 28), with.end(), (juce::uint8) 0);
        auto any = false;
        for (int i = 0; i < count; ++i)
        {
            const auto at = n4MorphFirst + n4MorphBits * i;
            if (nord4 (data, { at + 7, 4 }) != source) continue;
            const auto knob = nord4 (data, { at, 7 }), to = nord4 (data, { at + 11, 8 });
            for (const auto& [number, field] : n4Morphed)
                if (number == knob && to < (1 << field.bits))
                {
                    any = true;
                    for (int b = 0; b < field.bits; ++b)
                    {
                        const auto place = field.bit + b;
                        const auto mask = (juce::uint8) (1 << (7 - place % 8));
                        auto& byte = with[(size_t) place / 8];
                        byte = (juce::uint8) ((to >> (field.bits - 1 - b)) & 1 ? byte | mask : byte & ~mask);
                    }
                }
        }
        Module::Settings changed;
        if (any)
            for (const auto& s : nord4Settings (with.data()))
                if (std::none_of (plain.begin(), plain.end(), [&] (const auto& p) { return p == s; })) changed.push_back (s);
        all.push_back (std::move (changed));
    }
    if (std::all_of (all.begin(), all.end(), [] (const auto& s) { return s.empty(); })) all.clear();
    return all;
}

// The effects and the arpeggiator, from the same notes. The reverb's amount is not in them: it is where a knob of seven
// bits stands at the middle in programs without reverb, and all over in those with one.
constexpr Nord4Field n4ArpOn { 502, 1 }, n4ArpRange { 504, 2 }, n4ArpType { 506, 3 }, n4ArpRate { 511, 7 }, n4Hold { 524, 1 };
constexpr Nord4Field n4DelayOn { 2256, 1 }, n4DelayClock { 2258, 1 }, n4DelayMix { 2271, 7 }, n4DelayAgain { 2278, 2 }, n4DelayTempo { 2317, 7 };
constexpr Nord4Field n4ReverbType { 2281, 2 }, n4ReverbMix { 2283, 7 }, n4ReverbOn { 2302, 1 }, n4ReverbBright { 2303, 7 };
constexpr Nord4Field n4FxOn { 2290, 1 }, n4FxType { 2292, 3 }, n4FxAmount { 2295, 7 };

/** The nearest of the Delay's note values, after Off, to so many milliseconds at 120 beats a minute. */
float delayFollow (float ms)
{
    static constexpr float beats[] { 1.0f, 1.5f, 0.5f, 0.75f, 1.0f / 3.0f, 0.25f };
    int nearest = 0;
    for (int i = 1; i < 6; ++i)
        if (std::abs (std::log (ms / 500.0f / beats[i])) < std::abs (std::log (ms / 500.0f / beats[nearest]))) nearest = i;
    return (float) (1 + nearest);
}

std::vector<Effect> nord4Effects (Bytes d)
{
    const auto part = [d] (Nord4Field f) { return (float) nord4 (d, f) / 127.0f; };
    const auto between = [] (float lo, float hi, float x) { return lo * std::pow (hi / lo, x); };
    std::vector<Effect> all;
    const auto amount = part (n4FxAmount);
    if (nord4 (d, n4FxOn) != 0 && amount > 0.0f)
        switch (nord4 (d, n4FxType))
        {
            case 0: all.push_back ({ "drive", { { "model", 5 }, { "amount", 24.0f * amount }, { "level", -6.0f * amount }, { "mix", 0.3f + 0.5f * amount } } }); break;      // crush: ours folds
            case 1: all.push_back ({ "compressor", { { "threshold", -10.0f - 25.0f * amount }, { "ratio", 2.0f + 6.0f * amount }, { "makeup", 12.0f * amount } } }); break;
            case 2: all.push_back ({ "drive", { { "model", 1 }, { "amount", 4.0f + 26.0f * amount }, { "level", -6.0f * amount }, { "tone", 9000 } } }); break;
            case 3: case 4: all.push_back ({ "wah", { { "position", amount }, { "amount", 0 }, { "peak", 0.7f }, { "mix", 0.8f } } }); break;                             // talk: one vowel-like peak
            case 5: all.push_back ({ "phaser", { { "rate", 0.08f }, { "depth", 0.4f }, { "feedback", 0.75f * amount }, { "mix", 0.5f } } }); break;                       // comb
            default: break;
        }
    const auto mix = part (n4DelayMix), tempo = part (n4DelayTempo);
    const auto isUntouched = nord4 (d, n4DelayMix) == 64 && tempo == 0.0f && nord4 (d, n4DelayAgain) == 0 && nord4 (d, n4DelayClock) == 0;
    if (nord4 (d, n4DelayOn) != 0 && mix > 0.0f && ! isUntouched)
    {
        const auto ms = between (1400.0f, 30.0f, tempo); // taken as faster the higher it is
        all.push_back ({ "delay", { { "time", ms }, { "follow", nord4 (d, n4DelayClock) != 0 ? delayFollow (ms) : 0.0f }, { "feedback", 0.15f + 0.2f * (float) nord4 (d, n4DelayAgain) },
                                    { "pingpong", 0 }, { "mix", 0.6f * mix } } });
    }
    if (nord4 (d, n4ReverbOn) != 0 && part (n4ReverbMix) > 0.0f)
    {
        const auto type = nord4 (d, n4ReverbType); // room, stage, hall
        all.push_back ({ "reverb", { { "type", type <= 1 ? 1.0f : 0.0f }, { "size", type <= 1 ? 0.35f : type == 2 ? 0.55f : 0.8f }, { "decay", type <= 1 ? 900.0f : type == 2 ? 1900.0f : 3800.0f },
                                     { "damp", between (1500.0f, 16000.0f, part (n4ReverbBright)) }, { "mix", 0.6f * part (n4ReverbMix) } } });
    }
    return all;
}

std::optional<Module::Settings> nord4Arpeggio (Bytes d)
{
    if (nord4 (d, n4ArpOn) == 0) return std::nullopt;
    static constexpr float orders[] { 0, 1, 2, 4, 5, 0, 0, 0 }; // up, down, both, random, all at once
    const auto speed = nord4 (d, n4ArpRate); // no unit is known: slow, middling or fast, always on the beat
    return Module::Settings { { "mode", orders[nord4 (d, n4ArpType)] }, { "octaves", (float) nord4 (d, n4ArpRange) }, { "rate", speed < 40 ? 1.0f : speed < 110 || speed == 127 ? 3.0f : 5.0f },
                              { "hold", (float) nord4 (d, n4Hold) } };
}

// Performances (.nl4p): a "CBIN" file of 1295 bytes with four whole programs in it, 315 bytes apart, each laid out as
// from the 20th byte of a file of its own. Before them: which of the four sound, whether the keyboard is split, and where;
// the first two are then to the left. Found by looking for the programs of the same banks in their performances.
constexpr size_t nord4PerformanceSize = 1295;
constexpr int n4Slots = 4, n4SlotFirst = 7, n4SlotApart = 315;
constexpr Nord4Field n4SlotsOn { 210, 4 }; // the last of them is the first slot
constexpr Nord4Field n4SplitOn { 223, 1 };
constexpr Nord4Field n4SplitKey { 224, 7 };

std::vector<Sound> readNord4 (const juce::String& name, const juce::MemoryBlock& file, bool isPerformance)
{
    const auto* d = static_cast<Bytes> (file.getData());
    if (file.getSize() != (isPerformance ? nord4PerformanceSize : nord4Size) || std::memcmp (d, "CBIN", 4) != 0
        || std::memcmp (d + 8, isPerformance ? "nl4p" : "nl4s", 4) != 0) return {};
    if (isPerformance && nord4 (d, n4SlotsOn) == 0) return {}; // nothing in it sounds
    // Names are padded with spaces to a width, and the sound designer's initials come after
    auto clean = name.trim();
    while (clean.contains ("  ")) clean = clean.replace ("  ", " ");
    return { { clean.isEmpty() ? juce::String ("Program") : clean, file } };
}

Module::Settings nord4Settings (Bytes data)
{
    // How far the wheel and touch move a knob. Ours moves by one of them: the wheel if the sound uses it, or else touch.
    // With the wheel, touch is kept as it is for a key struck fairly hard, and so are touch's moves that ours has no place for.
    std::array<std::array<int, std::size (n4Morphed)>, 2> moves {};
    for (int i = 0; i < juce::jmin (n4MostMorphs, nord4 (data, n4MorphCount)); ++i)
    {
        const auto at = n4MorphFirst + n4MorphBits * i;
        const auto knob = nord4 (data, { at, 7 }), from = nord4 (data, { at + 7, 4 }), by = nord4 (data, { at + 11, 8 });
        if (from > 1) continue;
        for (size_t k = 0; k < std::size (n4Morphed); ++k)
            if (n4Morphed[k].first == knob) moves[(size_t) from][k] = by > 127 ? by - 256 : by;
    }
    const auto usesWheel = std::any_of (moves[0].begin(), moves[0].end(), [] (int m) { return m != 0; });
    const auto placeOf = [] (Nord4Field f)
    {
        size_t k = 0;
        while (k < std::size (n4Morphed) && n4Morphed[k].second.bit != f.bit) ++k;
        return k;
    };
    const auto isOurs = [] (Nord4Field f)
    {
        for (const auto o : { n4FilterFreq, n4FilterResonance, n4FilterEnvAmount, n4FilterDrive, n4Osc1ModAmount, n4Osc2Semitones, n4Osc2FineTune, n4OscMix,
                              n4AmpEnvAttack, n4AmpEnvDecay, n4Lfo1Amount, n4Lfo2Amount })
            if (o.bit == f.bit) return true;
        return false;
    };
    const auto v = [&] (Nord4Field f)
    {
        const auto plain = nord4 (data, f);
        const auto k = placeOf (f);
        if (k == std::size (n4Morphed) || moves[1][k] == 0 || (! usesWheel && isOurs (f))) return plain;
        return juce::jlimit (0, 127, plain + juce::roundToInt (0.8f * (float) moves[1][k]));
    };
    const auto bipolar = [&] (Nord4Field f) { return juce::jlimit (-1.0f, 1.0f, (float) (v (f) - 60) / 60.0f); };
    /** Where a knob is with the morph all the way on. */
    const auto moved = [&] (Nord4Field f) { return juce::jlimit (0, 127, v (f) + (placeOf (f) < std::size (n4Morphed) ? moves[usesWheel ? 0 : 1][placeOf (f)] : 0)); };
    const auto change = [&] (Nord4Field f) { return (float) (moved (f) - v (f)); };
    // The same reach as the Nord Lead 3's knobs
    const auto attackMs = [] (int knob) { return within (msOf (knob, 0.5f, 7.72f), 0.5f, 10000.0f); };
    const auto envMs = [] (int knob) { return within (msOf (knob, 0.5f, 7.72f), 5.0f, 12000.0f); };
    const auto cutoffHz = [] (int knob) { return within (msOf (knob, 20.0f, 12.7f), 20.0f, 18000.0f); };
    const auto lfoHz = [] (int knob) { return within (0.0296f * std::pow (523.0f / 0.0296f, part (knob)), 0.05f, 40.0f); };

    // Oscillators: triangle, saw, pulse at 50, 33 and 10 percent, a wave of the table (1) or noise (2), sine
    const auto t1 = juce::jlimit (0, 6, v (n4Osc1Type)), t2 = juce::jlimit (0, 6, v (n4Osc2Type));
    static constexpr float wave1[] { 2, 0, 1, 1, 1, 0, 3 }, wave2[] { 2, 0, 1, 1, 1, 4, 3 }, width[] { 0.5f, 0.5f, 0.5f, 0.67f, 0.9f, 0.5f, 0.5f };
    const auto pulseWidth = t1 >= 2 && t1 <= 4 ? width[t1] : width[t2];

    // Oscillator 1's modulation: off, FM 1 to 3, soft and hard sync
    const auto modType = juce::jlimit (0, 5, v (n4Osc1ModType));
    const auto isFm = modType >= 1 && modType <= 3;

    // Filter: low 12, 24 and 48 dB, band, high, and the two ladders
    static constexpr float filters[] { 0, 1, 1, 3, 2, 1, 1 };
    const auto level = juce::jlimit (1, 127, v (n4Output));
    static constexpr float bends[] { 2, 1, 2, 3, 4, 5, 7, 10, 12, 12, 12, 12, 12, 2, 2, 2 };
    const auto unison = juce::jlimit (0, 3, v (n4Unison));

    Module::Settings s {
        { "wave1", wave1[t1] }, { "wave2", wave2[t2] }, { "pulseWidth", pulseWidth },
        { "semi2", inReach ((float) (v (n4Osc2Semitones) - 60), -24.0f, 48.0f) },
        { "fine2", within ((float) (v (n4Osc2FineTune) - 60) * 50.0f / 60.0f, -50.0f, 50.0f) },
        { "keys2", v (n4Osc2KbtOff) != 0 ? 0.0f : 1.0f }, { "mix", part (v (n4OscMix)) },
        { "fm", isFm ? within (part (v (n4Osc1ModAmount)) * (0.6f + 0.2f * (float) modType), 0.0f, 1.0f) : 0.0f }, { "fmBack", 1 },
        { "sync", modType >= 4 ? 1.0f : 0.0f }, { "ring", 0 }, { "noise", 0 },
        { "drive", part (v (n4FilterDrive)) },
        { "filterType", filters[juce::jlimit (0, 6, v (n4FilterType))] },
        { "cutoff", cutoffHz (v (n4FilterFreq)) }, { "resonance", 0.95f * part (v (n4FilterResonance)) },
        { "filterEnv", percent (1.5f * bipolar (n4FilterEnvAmount)) } /* the Nord's sweeps further than ours */, { "keyTrack", (float) juce::jlimit (0, 3, v (n4FilterKbTrack)) },
        { "filterTouch", v (n4FilterVelocity) != 0 ? 0.75f : 0.0f },
        { "filterAttack", attackMs (v (n4FilterAttack)) }, { "filterDecay", envMs (v (n4FilterDecay)) },
        { "filterSustain", part (v (n4FilterSustain)) }, { "filterRelease", envMs (v (n4FilterRelease)) },
        { "loudAttack", attackMs (v (n4AmpEnvAttack)) }, { "loudDecay", envMs (v (n4AmpEnvDecay)) },
        { "loudSustain", part (v (n4AmpEnvSustain)) }, { "loudRelease", envMs (v (n4AmpEnvRelease)) },
        { "loudTouch", v (n4AmpVelocity) != 0 ? 0.6f : 0.0f }, { "volume", decibels ((float) level / 100.0f) },
        { "mode", v (n4Mono) == 0 ? 0.0f : v (n4Legato) != 0 ? 2.0f : 1.0f },
        { "unison", unison > 0 ? 1.0f : 0.0f }, { "unisonDetune", (float) unison / 3.0f },
        { "glide", v (n4Glide) > 0 ? msOf (v (n4Glide), 3.0f, 13.1f) : 2.0f },
        { "bendRange", bends[juce::jlimit (0, 15, v (n4BendRange))] },
        { "transpose", (float) (12 * (juce::jlimit (0, 4, v (n4OctShift)) - 2)) } };

    // The mod envelope: to oscillator 2's pitch, or the FM when there is FM
    {
        const auto to = v (n4ModEnvDestination); // mix, oscillator mod, 1, 1 and 2, 2, effect, LFO 2
        const auto amount = bipolar (n4ModEnvAmount);
        const float target = to == 4 ? 0.0f : to == 1 && isFm ? 1.0f : -1.0f;
        if (target >= 0.0f && std::abs (amount) > 0.01f)
            s.insert (s.end(), { { "modAttack", within (attackMs (v (n4ModEnvAttack)), 0.5f, 5000.0f) },
                                 { "modDecay", within (envMs (juce::jmin (126, v (n4ModEnvDecayRelease))), 5.0f, 8000.0f) },
                                 { "modTo", target }, { "modAmount", percent (target == 0.0f ? 2.5f * amount : amount) } });
        else s.push_back ({ "modAmount", 0 });
    }

    // One LFO: the first, or the second if only it does anything. Ours: pitch, oscillator 2, filter, width, FM, volume
    {
        // How deep, and how deep with the morph all the way on: many do nothing until the wheel is turned
        const auto deep = [&] (Nord4Field f) { return std::array<float, 2> { bipolar (f), juce::jlimit (-1.0f, 1.0f, (float) (moved (f) - 60) / 60.0f) }; };
        const auto most = [] (std::array<float, 2> d) { return juce::jmax (std::abs (d[0]), std::abs (d[1])); };
        const auto depth1 = deep (n4Lfo1Amount), depth2 = deep (n4Lfo2Amount);
        const auto first = most (depth1), second = most (depth2);
        static constexpr float to1[] { 2, 4, -1, 1, 5, 3, -1, -1 };     // filter, oscillator mod, mix, 2, amplitude, width
        static constexpr float to2[] { 2, 4, 0, 0, 1, -1, -1, -1 };     // filter, oscillator mod, 1, 1 and 2, 2, pan, effect
        static constexpr float shape1[] { 2, 1, 1, 1, 1, 0, 0, 0 };     // square, four ramps, triangle
        static constexpr float shape2[] { 2, 1, 1, 4, 3, 0, 0, 0 };     // square, two ramps, smooth and stepped random, triangle
        auto target = to1[juce::jlimit (0, 7, v (n4Lfo1Destination))];
        const auto useSecond = (first < 0.01f || target < 0.0f) && second >= 0.01f && to2[juce::jlimit (0, 7, v (n4Lfo2Destination))] >= 0.0f;
        if (useSecond) target = to2[juce::jlimit (0, 7, v (n4Lfo2Destination))];
        const auto amounts = useSecond ? depth2 : depth1;
        if (target == 4.0f && ! isFm) target = -1.0f;
        if (target >= 0.0f && most (amounts) >= 0.01f)
        {
            const auto rate = useSecond ? v (n4Lfo2Rate) : v (n4Lfo1Rate);
            const auto clocked = rate >= 127 || (useSecond && v (n4Lfo2MasterClock) != 0);
            const auto ours = [target] (float amount) { return target <= 1.0f ? amount * amount : std::abs (amount); };
            const auto rateField = useSecond ? n4Lfo2Rate : n4Lfo1Rate;
            s.insert (s.end(), { { "lfoTo", target },
                                 { "lfoShape", useSecond ? shape2[juce::jlimit (0, 7, v (n4Lfo2Shape))] : shape1[juce::jlimit (0, 7, v (n4Lfo1Shape))] },
                                 { "lfoRate", lfoHz (juce::jmin (126, rate)) }, { "lfoFollow", clocked ? followFor (1.0) : 0.0f },
                                 { "lfoAmount", ours (amounts[0]) },
                                 { "morphLfoAmount", percent (ours (amounts[1]) - ours (amounts[0])) },
                                 { "morphLfoRate", usesWheel ? percent (std::log2 (lfoHz (moved (rateField)) / lfoHz (v (rateField))) / 3.0f) : 0.0f } });
        }
        else s.push_back ({ "lfoAmount", 0 });
    }

    // The morph's reach is ours at 100: 5 octaves of cutoff, 2 octaves of pitch, 4 doublings of a time
    s.insert (s.end(), { { "morphFrom", usesWheel ? 0.0f : 1.0f },
                         { "morphCutoff", percent (std::log2 (cutoffHz (moved (n4FilterFreq)) / cutoffHz (v (n4FilterFreq))) / 5.0f) },
                         { "morphResonance", percent (0.95f * change (n4FilterResonance) / 127.0f) },
                         { "morphEnv", percent (1.5f * change (n4FilterEnvAmount) / 60.0f) },
                         { "morphDrive", percent (change (n4FilterDrive) / 127.0f) },
                         { "morphFm", isFm ? percent (change (n4Osc1ModAmount) / 127.0f * (0.6f + 0.2f * (float) modType)) : 0.0f },
                         { "morphPitch2", percent ((change (n4Osc2Semitones) + change (n4Osc2FineTune) / 120.0f) / 24.0f) },
                         { "morphMix", percent (change (n4OscMix) / 127.0f) },
                         { "morphAttack", percent (std::log2 (attackMs (moved (n4AmpEnvAttack)) / attackMs (v (n4AmpEnvAttack))) / 4.0f) },
                         { "morphDecay", percent (std::log2 (envMs (moved (n4AmpEnvDecay)) / envMs (v (n4AmpEnvDecay))) / 4.0f) } });
    return s;
}

/** Keeps the routes that matter most, as there are more in the Virus than in ours. */
struct Routes
{
    // The numbers of our sources and targets, in the order of their menus
    enum From { lfo1 = 1, lfo2, lfo3, filterEnv, loudEnv, modWheel, touch, pressure, key, env3, env4, chance, bend, lfo1Up, lfo2Up, lfo3Up };
    enum To { toPitch, toPitch1, toPitch2, toShape1, toShape2, toLevel2, toCutoffs, toCutoff1, toCutoff2, toResonance, toSaturation, toFormant, toPan, toVolume,
              toLevel1, toLevel3, toNoise, toFm, toWidth1, toWidth2, toPitch3, toSub, toRing, toOscillators, toFilterEnv, toFilterEnv2,
              toFilterAttack, toFilterDecay, toFilterRelease, toLoudAttack, toLoudDecay, toLoudRelease, toLfo1Speed, toLfo2Speed, toLfo3Speed, toDetune,
              toDrive, toChorus, toEcho, toReverb };
    struct Route { int from, to; float amount; int via = 0; };
    std::vector<Route> all;

    /** via: another source that brings it in. */
    void add (int from, int to, float amount, int via = 0)
    {
        if (std::abs (amount) < 0.004f) return;
        for (auto& r : all) if (r.from == from && r.to == to && r.via == via) { r.amount = juce::jlimit (-1.0f, 1.0f, r.amount + amount); return; }
        all.push_back ({ from, to, juce::jlimit (-1.0f, 1.0f, amount), via });
    }
    bool reaches (int to) const { return std::any_of (all.begin(), all.end(), [to] (const Route& r) { return r.to == to; }); }
    void write (Module::Settings& s, size_t room = 6)
    {
        static const auto names = []
        {
            std::array<std::array<std::string, 4>, 18> n; // settings keep pointers to them
            for (size_t i = 0; i < n.size(); ++i)
            {
                size_t k = 0;
                for (auto* end : { "From", "To", "Amount", "Via" }) n[i][k++] = "route" + std::to_string (i + 1) + end;
            }
            return n;
        }();
        const auto weight = [] (const Route& r) { return std::abs (r.amount) * (r.to <= toPitch2 ? 4.0f : r.to == toPan ? 0.5f : 1.0f); }; // a little is a lot at a pitch
        std::stable_sort (all.begin(), all.end(), [&] (const Route& a, const Route& b) { return weight (a) > weight (b); });
        for (size_t i = 0; i < juce::jmin (room, names.size()); ++i)
        {
            const auto r = i < all.size() ? all[i] : Route { 0, 0, 0.0f };
            s.insert (s.end(), { { names[i][0].c_str(), (float) r.from }, { names[i][1].c_str(), (float) r.to }, { names[i][2].c_str(), percent (r.amount) } });
            if (r.via != 0) s.push_back ({ names[i][3].c_str(), (float) r.via });
        }
    }
};

/** The nearest of our tables to each of a Virus TI's hundred, by what its name says it is. */
float tableForTi (int wave)
{
    enum { basicShapes, talker, yoi, fmGrowl, fmTalk, throat, machine, syncSweep, choir, glass, combOrgan, swarm };
    static constexpr juce::uint8 nearest[100] {
        basicShapes, combOrgan, glass, combOrgan, swarm, basicShapes, syncSweep, glass, machine, combOrgan,         //  0
        combOrgan, machine, basicShapes, basicShapes, basicShapes, fmTalk, glass, glass, glass, glass,              // 10
        glass, machine, machine, fmGrowl, combOrgan, choir, syncSweep, combOrgan, swarm, fmTalk,                    // 20
        syncSweep, syncSweep, glass, glass, machine, machine, throat, fmGrowl, fmGrowl, fmGrowl,                    // 30
        glass, combOrgan, basicShapes, swarm, syncSweep, throat, throat, fmGrowl, swarm, fmGrowl,                   // 40
        glass, combOrgan, basicShapes, basicShapes, basicShapes, syncSweep, fmGrowl, choir, syncSweep, glass,       // 50
        syncSweep, basicShapes, talker, talker, combOrgan, combOrgan, combOrgan, syncSweep, syncSweep, yoi,         // 60
        machine, glass, fmGrowl, machine, swarm, fmTalk, machine, yoi, machine, talker,                             // 70
        talker, throat, yoi, combOrgan, machine, glass, glass, fmGrowl, fmTalk, syncSweep,                          // 80
        glass, machine, combOrgan, combOrgan, combOrgan, fmGrowl, syncSweep, machine, fmGrowl, swarm };             // 90
    return (float) nearest[juce::jlimit (0, 99, wave)];
}

void put (Module::Settings& s, const char* id, float value)
{
    for (auto& [name, v] : s) if (std::strcmp (name, id) == 0) { v = value; return; }
    s.push_back ({ id, value });
}

/** The third oscillator of a Virus C or TI, on page B. Off in a sound that has none. */
void thirdOscillator (Module::Settings& s, Bytes a, float transpose)
{
    const auto* b = a + 128;
    const auto main = within ((float) a[36] / 64.0f, 0.0f, 1.0f);
    const auto semi2 = (float) (a[25] - 64);
    const auto third = juce::jlimit (0, 67, (int) b[41]);
    if (third == 0) return;
    static constexpr float waves[] { 0, 1, 1, 2, 3, 4 }; // off, following 2 (a saw), saw, pulse, sine, triangle; the spectral waves become triangles
    put (s, "osc3Wave", third < 6 ? waves[third] : 4.0f);
    put (s, "osc3Semi", inReach ((third == 1 ? semi2 : (float) (b[43] - 64)) + transpose, -24.0f, 24.0f));
    put (s, "osc3Fine", -0.39f * (float) b[44]);
    put (s, "osc3Level", 0.8f * part (b[42]) * main);
}

/** What a Virus TI has: its kinds of oscillator, a third one, unison, ladders, saturation, slopes, more envelopes, distortion, EQ and reverb. */
void tiSettings (Module::Settings& s, Bytes a, Bytes ti, float transpose)
{
    const auto* b = a + 128;
    const auto* more = ti + 128; // page 6F
    enum { classic, hyperSaw, wavetable, grain, wavePulse, grains, vowels };

    // Oscillators 1 and 2: their kind, on page 6E, says what their shape, width and wave knobs mean
    for (int n = 0; n < 2; ++n)
    {
        const auto at = n == 0 ? 17 : 22;
        const auto shape = a[at], width = a[at + 1], wave = a[at + 2];
        const auto mode = juce::jlimit (0, 7, (int) ti[n == 0 ? 30 : 35]);
        static constexpr const char* ids[2][6] { { "osc1Model", "osc1Shape", "osc1Width", "osc1Table", "osc1Saws", "osc1Formant" },
                                                 { "osc2Model", "osc2Shape", "osc2Width", "osc2Table", "osc2Saws", "osc2Formant" } };
        const auto& id = ids[n];
        const auto formant = 12.0f + 24.0f * about64 (ti[n == 0 ? 42 : 62]);
        switch (mode)
        {
            case 0: break; // classic, as the earlier models
            case 1:
            {
                // Its density is how many saws, from one to nine; its spread their detune
                const auto count = shape < 64 ? 1.0f + 2.0f * (float) shape / 63.0f : 3.0f + 6.0f * (float) (shape - 63) / 64.0f;
                put (s, id[0], hyperSaw);
                put (s, id[4], (float) juce::jlimit (0, 3, juce::roundToInt ((count - 3.0f) / 2.0f)));
                put (s, id[1], part (width));
                put (s, id[2], 0.5f + 0.4f * within ((count - 1.0f) / 8.0f, 0.0f, 1.0f));
                break;
            }
            default:
            {
                static constexpr float models[] { classic, hyperSaw, wavetable, wavePulse, grain, grains, vowels, vowels };
                put (s, id[0], models[mode]);
                put (s, id[1], part (shape));
                put (s, id[3], tableForTi (wave));
                if (mode == 3) put (s, id[2], 0.5f + 0.45f * part (width));
                if (mode >= 4) put (s, id[5], formant);
                break;
            }
        }
    }

    // Sync and FM, which ours can do as well
    const auto semi2 = (float) (a[25] - 64);
    put (s, "osc2Semi", inReach (semi2 + transpose, -24.0f, 24.0f));
    if (a[28] != 0) put (s, "sync", 1.0f);
    if (a[27] > 0 && b[34] != 3 && b[34] < 4 && ti[35] != 1) put (s, "fm", 0.75f * part (a[27]));

    thirdOscillator (s, a, transpose);

    // Unison, which moved to page 6F
    const auto unison = juce::jlimit (0, 15, (int) more[120]);
    put (s, "unison", (float) juce::jmin (7, unison));
    put (s, "unisonDetune", 0.8f * part (more[121]));
    put (s, "unisonWidth", part (more[122]));

    // Saturation, by its curve
    const auto curve = juce::jlimit (0, 14, (int) a[49]);
    if (curve > 0)
    {
        enum { soft, hard, fold, rectify, bits, lowRate };
        static constexpr float kinds[] { soft, soft, soft, soft, soft, hard, fold, rectify, bits, lowRate, lowRate, soft, soft, soft, soft };
        static constexpr float strengths[] { 0, 0.15f, 0.25f, 0.35f, 0.5f, 0.4f, 0.4f, 0.5f, 0.5f, 0.4f, 0.4f, 0.15f, 0.15f, 0.15f, 0.15f };
        put (s, "satType", kinds[curve]);
        put (s, "saturation", within (strengths[curve] + 0.4f * about64 (a[36]), 0.05f, 1.0f));
    }

    // The sustain's slope, and envelopes 3 and 4
    put (s, "filterSlope", 60.0f * about64 (a[57]));
    put (s, "loudSlope", 60.0f * about64 (a[62]));
    const auto envelope = [&] (const char* (&ids)[4], int at)
    {
        put (s, ids[0], msOf (ti[at], 0.5f, 8.9f));
        put (s, ids[1], msOf (ti[at + 1], 5.0f, 11.3f));
        put (s, ids[2], part (ti[at + 2]));
        put (s, ids[3], msOf (ti[at + 4], 5.0f, 11.3f));
    };
    const char* env3[4] { "env3Attack", "env3Decay", "env3Sustain", "env3Release" };
    const char* env4[4] { "env4Attack", "env4Decay", "env4Sustain", "env4Release" };
    envelope (env3, 80);
    envelope (env4, 85);

    // Distortion, EQ and reverb
    if (const auto kind = juce::jlimit (0, 25, (int) b[100]); kind > 0)
    {
        enum { warm, hard, fold, rectify, bits, lowRate, lowPass, highPass };
        static constexpr int kinds[] { warm, warm, warm, warm, warm, hard, fold, rectify, bits, lowRate, lowPass, highPass, warm, hard, hard, fold, fold, fold, lowRate, bits,
                                       warm, warm, warm, warm, warm, hard }; // the last six are pedals
        const auto ours = kinds[kind];
        const auto much = part (b[101]);
        // Those that bend the wave do so from the start, and the others not at all. "Wide" (12) isn't known: only a little
        put (s, "drive", ours >= rectify ? much : (kind == 12 ? 0.3f : 1.0f) * (0.15f + 0.6f * much));
        put (s, "driveType", (float) ours);
    }
    const auto gain = [] (int knob) { return within (0.25f * (float) (knob - 64), -12.0f, 12.0f); };
    put (s, "eqLow", gain (b[95]));
    put (s, "eqMid", gain (b[92]));
    put (s, "eqMidHz", within (20.0f * std::exp2 ((float) b[93] / 12.7f), 200.0f, 8000.0f));
    put (s, "eqHigh", gain (b[96]));
    if (ti[1] > 0 && ti[2] > 0) { put (s, "reverbMix", 0.6f * part (ti[2])); put (s, "reverbSize", 0.25f + 0.7f * part (ti[4])); }
}

/** A Virus TI's arpeggiator. One of its 63 ready-made patterns is only a number in a sound, and is played evenly; the player's own is
    in it: see rhythmOf(). Hold is left off: it is on in every second sound, also where the arpeggiator is off. */
std::optional<Module::Settings> tiArpeggio (Bytes a)
{
    const auto* b = a + 128;
    const auto order = (int) b[15]; // up, down, both, as played, random, all at once, as ours; the seventh only feeds the matrix
    if (order < 1 || order > 6) return std::nullopt;
    static constexpr double clocks[] { 0.25, 1.0 / 32, 1.0 / 16, 0.125, 0.25, 0.5, 1, 3.0 / 32, 3.0 / 16, 0.375, 0.75, 1.0 / 12, 1.0 / 6, 1.0 / 3, 2.0 / 3, 4.0 / 3, 1.5, 2 };
    static constexpr double ours[] { 1.0, 0.5, 1.0 / 3, 0.25, 1.0 / 6, 0.125 };
    const auto beats = clocks[juce::jlimit (0, 17, (int) b[17])];
    int best = 0;
    for (int i = 1; i < 6; ++i) if (std::abs (std::log2 (ours[i] / beats)) < std::abs (std::log2 (ours[best] / beats))) best = i;
    return Module::Settings { { "mode", (float) (order - 1) }, { "octaves", (float) juce::jlimit (0, 3, (int) b[3]) }, { "rate", (float) best },
                              { "length", juce::jmax (0.05f, part (b[5])) }, { "swing", part (b[6]) } };
}

/** A Virus A, B or C sound; with ti, a Virus TI's pages 6E and 6F that follow its A and B, one of the TI's. */
Module::Settings virusSettings (Bytes a, Bytes ti = nullptr)
{
    const auto* b = a + 128;
    const auto transpose = (float) (a[93] - 64);
    const auto atPitch = [] (float x) { return (x < 0.0f ? -1.0f : 1.0f) * std::pow (std::abs (x), 2.5f); }; // an octave at two thirds of the way

    // The lengths its LFOs and echoes follow the tempo by, in beats
    static constexpr double clocks[] { 0, 1.0 / 16, 0.125, 0.25, 0.5, 1, 2, 3.0 / 16, 0.375, 0.75, 1.5, 1.0 / 6, 1.0 / 3, 2.0 / 3, 4.0 / 3, 8.0 / 3, 3, 4, 8, 12, 16 };
    const auto clockOf = [] (int i) { return clocks[juce::jlimit (0, 20, i)]; };

    // Oscillators. Its spectral waves become the nearest of our tables; sync and FM, which ours cannot do, become the tables that sound most like them.
    enum { basicShapes = 0, fmGrowl = 3, syncSweep = 7, glass = 9, combOrgan = 10 };
    enum { classic = 0, wavetable = 2 };
    const auto level1 = a[33] <= 64 ? 1.0f : (float) (127 - a[33]) / 63.0f, level2 = a[33] >= 64 ? 1.0f : (float) a[33] / 64.0f;
    const auto main = within ((float) a[36] / 64.0f, 0.0f, 1.0f);
    struct Osc { float model, table, shape; };
    const auto oscOf = [&] (int shape, int wave) -> Osc
    {
        if (shape >= 64) return { classic, basicShapes, (float) (shape - 64) / 63.0f };
        const auto x = (float) shape / 64.0f;
        wave = juce::jmin (wave, 63);
        if (wave <= 1) return { wavetable, basicShapes, wave == 0 ? 0.5f * x : 0.25f + 0.25f * x };
        if (shape > 40) return { classic, basicShapes, 0.0f };
        return { wavetable, wave < 32 ? (float) combOrgan : (float) glass, (float) wave / 63.0f };
    };
    const auto osc1 = oscOf (a[17], a[19]);
    auto osc2 = oscOf (a[22], a[24]);
    const auto semi1 = (float) (a[20] - 64), semi2 = (float) (a[25] - 64);
    auto play2 = semi2;
    if (ti != nullptr) {} // ours can do its sync and FM
    else if (a[28] >= 64)
    {
        // Follows the first round: it is heard at that one's note, and its own is the colour
        const auto ratio = std::exp2 (juce::jmax (0.0f, semi2 - semi1) / 12.0f);
        osc2 = { wavetable, syncSweep, within ((ratio - 1.0f) / 7.0f, 0.0f, 1.0f) };
        play2 = semi1;
    }
    else if (a[27] > 8) osc2 = { wavetable, fmGrowl, within (0.15f + 0.85f * part (a[27]), 0.0f, 1.0f) };

    // Filters. Balance leaves one of them out at either end.
    const auto hz = [] (float knob) { return within (20.0f * std::exp2 (knob / 12.7f), 20.0f, 18000.0f); };
    static constexpr float types1[] { 1, 2, 3, 4, 1, 1, 0, 0 }, types2[] { 0, 1, 2, 3 }, tiLadders[] { 5, 6, 7, 0 };
    const auto mode1 = juce::jlimit (0, 7, (int) a[51]);
    auto type1 = ti != nullptr && mode1 >= 4 ? tiLadders[mode1 - 4] : types1[mode1], type2 = types2[juce::jlimit (0, 3, (int) a[52])];
    if (mode1 == 0 && a[53] != 0) type1 = 0.0f; // steeper, unless the two are four poles in all
    auto cutoff1 = hz (a[40]), cutoff2 = hz (within (b[32] != 0 ? (float) a[40] + (float) a[41] - 64.0f : (float) a[41], 0.0f, 127.0f));
    auto res1 = part (a[42]), res2 = part (a[43]);
    const auto routing = a[53] == 2 ? 1.0f : a[53] == 3 ? 2.0f : 0.0f;
    auto env2 = part (a[45]);
    if (routing == 0.0f)
    {
        if (a[48] < 24)       { type2 = 0.0f; cutoff2 = 18000.0f; res2 = 0.0f; env2 = 0.0f; }
        else if (a[48] > 104) { type1 = 1.0f; cutoff1 = 18000.0f; res1 = 0.0f; }
    }
    const auto env1 = part (a[44]) * (b[30] != 0 ? 1.0f : -1.0f);

    Module::Settings s {
        { "osc1Model", osc1.model }, { "osc1Table", osc1.table }, { "osc1Shape", osc1.shape }, { "osc1Width", 0.5f + 0.45f * part (a[18]) }, { "osc1Semi", inReach (semi1 + transpose, -24.0f, 24.0f) },
        { "osc1Level", 0.8f * level1 * main },
        { "osc2Model", osc2.model }, { "osc2Table", osc2.table }, { "osc2Shape", osc2.shape }, { "osc2Width", 0.5f + 0.45f * part (a[23]) }, { "osc2Semi", inReach (play2 + transpose, -24.0f, 24.0f) },
        { "osc2Fine", 0.39f * (float) a[26] }, { "osc2Level", 0.8f * level2 * main },
        { "subLevel", 0.8f * part (a[34]) * main }, { "subWave", a[35] == 0 ? 0.0f : 1.0f }, { "noise", 0.7f * part (a[37]) }, { "ring", 0.8f * part (a[38]) },
        { "type1", type1 }, { "cutoff1", cutoff1 }, { "res1", 0.9f * res1 }, { "type2", type2 }, { "cutoff2", cutoff2 }, { "res2", 0.9f * res2 }, { "routing", routing },
        { "filterEnv", percent (env1) }, { "env2", env2 }, { "keyTrack", within (about64 (a[46]), 0.0f, 1.0f) }, { "filterTouch", within (about64 (b[54]), 0.0f, 1.0f) },
        { "saturation", a[49] > 0 ? 0.2f + 0.5f * within (about64 (a[36]), 0.0f, 1.0f) : 0.0f },
        { "filterAttack", msOf (a[54], 0.5f, 8.9f) }, { "filterDecay", msOf (a[55], 5.0f, 11.3f) }, { "filterSustain", part (a[56]) }, { "filterRelease", msOf (a[58], 5.0f, 11.3f) },
        { "loudAttack", msOf (a[59], 0.5f, 8.9f) }, { "loudDecay", msOf (a[60], 5.0f, 11.3f) }, { "loudSustain", part (a[61]) }, { "loudRelease", msOf (a[63], 5.0f, 11.3f) },
        { "loudTouch", within (about64 (b[60]), 0.0f, 1.0f) }, { "volume", decibels (0.8f * (float) juce::jmax (1, (int) a[91]) / 100.0f) },
        { "mode", a[94] == 0 || a[94] > 4 ? 0.0f : a[94] % 2 == 1 ? 1.0f : 2.0f }, { "unison", (float) juce::jlimit (0, 3, (int) a[97]) }, { "unisonDetune", 0.8f * part (a[98]) }, { "unisonWidth", part (a[99]) },
        { "glide", a[5] > 0 ? msOf (a[5], 3.0f, 13.1f) : 2.0f }, { "bendRange", within ((float) std::abs (b[26] - 64), 1.0f, 12.0f) } };

    // LFOs
    const auto lfo = [&] (const char* shape, const char* rate, const char* follow, int wave, int speed, int clock)
    {
        const auto beats = clockOf (clock);
        const auto fits = beats >= 0.15 && beats <= 5.0;
        s.insert (s.end(), { { shape, wave <= 5 ? (float) wave : 0.0f }, { follow, fits ? followFor (beats) : 0.0f },
                             { rate, beats > 0.0 && ! fits ? within ((float) (2.0 / beats), 0.02f, 40.0f) : within (msOf (speed, 0.05f, 12.5f), 0.02f, 40.0f) } });
    };
    lfo ("lfo1Shape", "lfo1Rate", "lfo1Follow", a[68], a[67], b[18]);
    lfo ("lfo2Shape", "lfo2Rate", "lfo2Follow", a[80], a[79], b[19]);
    lfo ("lfo3Shape", "lfo3Rate", "lfo3Follow", b[8], b[7], b[21]);

    Routes routes;
    using R = Routes;
    const auto bend1 = atPitch (about64 (a[74])), bend2 = atPitch (about64 (a[75]));
    if (a[74] == a[75]) routes.add (R::lfo1, R::toPitch, bend1);
    else { routes.add (R::lfo1, R::toPitch1, bend1); routes.add (R::lfo1, R::toPitch2, bend2); }
    const auto isTable2 = osc2.model == (float) wavetable;
    routes.add (R::lfo1, R::toShape1, 0.5f * about64 (a[76]));
    routes.add (R::lfo1, R::toShape2, 0.5f * about64 (a[76]));
    routes.add (R::lfo1, R::toResonance, about64 (a[77]));
    routes.add (R::lfo2, R::toShape1, about64 (a[86]));
    routes.add (R::lfo2, R::toShape2, isTable2 ? about64 (a[87]) : about64 (a[86]));
    if (a[88] == a[89]) routes.add (R::lfo2, R::toCutoffs, 0.8f * about64 (a[88]));
    else { routes.add (R::lfo2, R::toCutoff1, 0.8f * about64 (a[88])); routes.add (R::lfo2, R::toCutoff2, 0.8f * about64 (a[89])); }
    routes.add (R::lfo2, R::toPan, about64 (a[90]));
    if (b[12] > 0)
    {
        static constexpr int to[] { R::toPitch1, R::toPitch, R::toPitch2, R::toShape1, R::toShape1, R::toShape2 };
        routes.add (R::lfo3, to[juce::jlimit (0, 5, (int) b[11])], b[11] <= 2 ? atPitch (part (b[12])) : part (b[12]));
    }
    if (a[29] != 64) routes.add (R::filterEnv, a[28] >= 64 ? R::toShape2 : R::toPitch2, a[28] >= 64 ? about64 (a[29]) : atPitch (about64 (a[29])));
    if (a[30] != 64 && osc2.table == (float) fmGrowl) routes.add (R::filterEnv, R::toShape2, about64 (a[30]));
    const auto fmOn = ti != nullptr && a[27] > 0 && b[34] != 3 && b[34] < 4 && juce::jlimit (0, 7, (int) ti[35]) != 1; // not by noise or the inputs, nor of a HyperSaw
    if (fmOn && a[30] != 64) routes.add (R::filterEnv, R::toFm, about64 (a[30]));
    if (fmOn) routes.add (R::lfo2, R::toFm, about64 (a[87]));

    // Where each of the matrix's sources goes
    const auto sourceOf = [ti] (int n)
    {
        static constexpr int from[] { 0, 0, R::pressure, R::modWheel, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, R::loudEnv, R::filterEnv, R::lfo1, R::lfo2, R::lfo3, R::touch, 0, R::key, 0 };
        if (n < juce::numElementsInArray (from) && from[n] != 0) return from[n];
        if (ti == nullptr) return 0;
        switch (n)
        {
            case 1:  return (int) R::bend;
            case 27: return (int) R::chance;
            case 29: return (int) R::lfo1Up;
            case 30: return (int) R::lfo2Up;
            case 31: return (int) R::lfo3Up;
            case 38: return (int) R::env3;
            case 39: return (int) R::env4;
            default: return 0;
        }
    };
    // via: what brings it in, for a source that moves how much another does
    const auto simple = [&] (int source, int to, float amount, int via)
    {
        if (ti != nullptr)
            switch (to)
            {
                case 7:  routes.add (source, R::toWidth1, amount, via); return;
                case 12: routes.add (source, R::toWidth2, amount, via); return;
                case 16: routes.add (source, fmOn ? R::toFm : R::toShape2, amount, via); return;
                case 23: routes.add (source, R::toNoise, amount, via); return;
                case 97: routes.add (source, R::toLevel3, amount, via); return;
                case 98: routes.add (source, R::toPitch3, atPitch (amount), via); return;
                // The place in a wavetable is our shape, and a formant is both oscillators'
                case 73: routes.add (source, R::toShape1, amount, via); return;
                case 74: routes.add (source, R::toShape2, amount, via); return;
                case 123: case 124: routes.add (source, R::toFormant, amount, via); return;
                case 15: routes.add (source, R::toPitch2, amount * 0.5f / 24.0f, via); return;
                case 20: routes.add (source, R::toLevel1, -0.8f * amount, via); routes.add (source, R::toLevel2, 0.8f * amount, via); return;
                case 21: routes.add (source, R::toSub, 0.8f * amount, via); return;
                case 22: routes.add (source, R::toOscillators, amount, via); return;
                case 90: routes.add (source, R::toRing, 0.8f * amount, via); return;
                case 28: routes.add (source, R::toFilterEnv, amount * (b[30] != 0 ? 1.0f : -1.0f), via); return;
                case 29: routes.add (source, R::toFilterEnv2, amount * (b[30] != 0 ? 1.0f : -1.0f), via); return;
                case 33: routes.add (source, R::toFilterAttack, amount, via); return;
                case 34: routes.add (source, R::toFilterDecay, amount, via); return;
                case 37: routes.add (source, R::toFilterRelease, amount, via); return;
                case 38: routes.add (source, R::toLoudAttack, amount, via); return;
                case 39: routes.add (source, R::toLoudDecay, amount, via); return;
                case 42: routes.add (source, R::toLoudRelease, amount, via); return;
                case 43: routes.add (source, R::toLfo1Speed, amount, via); return;
                case 50: routes.add (source, R::toLfo2Speed, amount, via); return;
                case 57: routes.add (source, R::toLfo3Speed, amount, via); return;
                case 59: routes.add (source, R::toDetune, 0.8f * amount, via); return;
                case 62: case 102: routes.add (source, R::toChorus, 0.8f * amount, via); return;
                case 67: routes.add (source, R::toEcho, 0.6f * amount, via); return;
                case 72: routes.add (source, R::toReverb, 0.6f * amount, via); return;
                case 95: routes.add (source, R::toDrive, 0.6f * amount, via); return;
                default: break;
            }
        switch (to)
        {
            case 1:  routes.add (source, R::toVolume, amount, via); break;
            case 3:  routes.add (source, R::toPan, amount, via); break;
            case 4:  routes.add (source, R::toPitch, atPitch (amount), via); break;
            case 6:  routes.add (source, R::toShape1, amount, via); break;
            case 9:  routes.add (source, R::toPitch1, atPitch (amount), via); break;
            case 11: routes.add (source, R::toShape2, amount, via); break;
            case 14: routes.add (source, a[28] >= 64 ? R::toShape2 : R::toPitch2, a[28] >= 64 ? amount : atPitch (amount), via); break;
            case 16: routes.add (source, R::toShape2, amount, via); break;
            case 20: routes.add (source, R::toLevel2, amount, via); break;
            case 24: routes.add (source, b[32] != 0 ? R::toCutoffs : R::toCutoff1, 0.8f * amount, via); break; // the second follows the first
            case 25: routes.add (source, R::toCutoff2, 0.8f * amount, via); break;
            case 26: case 27: routes.add (source, R::toResonance, amount, via); break;
            default: break;
        }
    };
    // How much an LFO or another slot of the matrix does can be a target too: then that goes where it goes, brought in by this
    static constexpr juce::uint8 slots[][4] { { 82, 64, 0, 65 }, { 93, 64, 1, 90 }, { 94, 64, 1, 92 }, { 83, 67, 0, 68 }, { 84, 67, 0, 70 }, { 80, 67, 1, 94 },
                                              { 85, 72, 0, 73 }, { 86, 72, 0, 75 }, { 87, 72, 0, 77 }, { 120, 103, 0, 104 }, { 76, 103, 1, 96 }, { 77, 103, 1, 98 },
                                              { 121, 106, 0, 107 }, { 30, 106, 1, 100 }, { 31, 106, 1, 102 }, { 122, 109, 0, 110 }, { 75, 109, 1, 104 }, { 10, 109, 1, 106 } };
    const auto route = [&] (int source, int to, float amount)
    {
        if (ti != nullptr)
            switch (to)
            {
                case 45:  simple (R::lfo1, 9, amount, source); return;
                case 46:  simple (R::lfo1, 14, amount, source); return;
                case 47:  simple (R::lfo1, 6, 0.5f * amount, source); simple (R::lfo1, 11, 0.5f * amount, source); return;
                case 48:  simple (R::lfo1, 26, amount, source); return;
                case 52:  simple (R::lfo2, 6, amount, source); simple (R::lfo2, 11, amount, source); return;
                case 53:  simple (R::lfo2, 16, amount, source); return;
                case 54:  routes.add (R::lfo2, R::toCutoff1, 0.8f * amount, source); return;
                case 55:  routes.add (R::lfo2, R::toCutoff2, 0.8f * amount, source); return;
                case 56:  simple (R::lfo2, 3, amount, source); return;
                case 58:
                {
                    static constexpr int towards[] { 9, 4, 14, 6, 6, 11 }; // as its own target is, above
                    simple (R::lfo3, towards[juce::jlimit (0, 5, (int) b[11])], amount, source);
                    return;
                }
                case 100: simple (R::lfo1, b[79], amount, source); return;
                case 101: simple (R::lfo2, b[81], amount, source); return;
                default:
                    for (const auto& slot : slots)
                        if (slot[0] == to)
                        {
                            if (const auto other = sourceOf (b[slot[1]]); other != 0) simple (other, slot[2] == 0 ? b[slot[3]] : ti[slot[3]], amount, source);
                            return;
                        }
            }
        simple (source, to, amount, 0);
    };
    if (ti != nullptr)
    {
        // Each of the first two LFOs has a target of the player's choice
        if (b[79] != 0) route (R::lfo1, b[79], about64 (b[80]));
        if (b[81] != 0) route (R::lfo2, b[81], about64 (b[82]));
    }
    static constexpr juce::uint8 matrix[][3] { { 64, 65, 66 }, { 67, 68, 69 }, { 67, 70, 71 }, { 72, 73, 74 }, { 72, 75, 76 }, { 72, 77, 78 }, { 103, 104, 105 }, { 106, 107, 108 }, { 109, 110, 111 } };
    for (const auto& m : matrix)
        if (const auto source = sourceOf (b[m[0]]); source != 0) route (source, b[m[1]], about64 (b[m[2]]));
    if (ti != nullptr)
    {
        // The TI's second and third targets of each slot, on its page 6E: the source in page B, then where to and how much
        static constexpr juce::uint8 more[][3] { { 64, 90, 91 }, { 64, 92, 93 }, { 67, 94, 95 }, { 103, 96, 97 }, { 103, 98, 99 }, { 106, 100, 101 }, { 106, 102, 103 },
                                                 { 109, 104, 105 }, { 109, 106, 107 } };
        for (const auto& m : more)
            if (const auto source = sourceOf (b[m[0]]); source != 0) route (source, ti[m[1]], about64 (ti[m[2]]));
    }
    routes.write (s, ti != nullptr ? 18 : 6);

    // Effects
    const auto chorus = ti != nullptr && a[103] == 0 ? 0.0f : part (a[105]), phaser = part (b[85]);
    if (chorus > 0.0f || phaser > 0.0f || routes.reaches (R::toChorus)) // or something brings it in
    {
        const auto isPhaser = phaser > chorus;
        s.insert (s.end(), { { "chorusMode", isPhaser ? 2.0f : 1.0f }, { "chorusMix", 0.8f * juce::jmax (chorus, phaser) }, { "chorusDepth", part (isPhaser ? b[87] : a[107]) },
                             { "chorusRate", within (msOf (isPhaser ? b[86] : a[106], 0.05f, 17.3f), 0.05f, 8.0f) } });
    }
    const auto space = juce::jmin (32, (int) a[112]);
    const auto hasReverb = ti == nullptr && space >= 2 && space <= 4, hasDelay = ti != nullptr ? space > 0 : space == 1 || space >= 5;
    const auto send = part (a[113]);
    if (hasReverb) s.insert (s.end(), { { "reverbMix", 0.6f * send }, { "reverbSize", 0.25f + 0.7f * part (a[116]) } });
    if (hasDelay)
    {
        static constexpr double times[] { 0.25, 1.0 / 3, 0.5, 0.75, 2.0 / 3, 1.0, 1.5, 2.0 };
        const auto beats = b[20] > 0 ? clockOf (b[20]) : juce::jmax (0.1, 1.386 * (double) part (a[114])); // up to 693 ms, as beats at 120
        int best = 0;
        for (int i = 1; i < 8; ++i) if (std::abs (std::log2 (times[i] / beats)) < std::abs (std::log2 (times[best] / beats))) best = i;
        s.insert (s.end(), { { "delayMix", 0.6f * send }, { "delayFeedback", 0.85f * part (a[115]) }, { "delayTime", (float) best } });
        if (ti != nullptr) s.push_back ({ "pingPong", space >= 2 && space <= 5 ? 1.0f : 0.0f });
    }
    if (ti != nullptr) tiSettings (s, a, ti, transpose);
    else
    {
        // A Virus C's third oscillator, and the slope of its sustains. A sound from before them has
        // none: no third oscillator, and nothing (0) where the slopes are, which is taken as level.
        thirdOscillator (s, a, transpose);
        if (a[57] != 0) put (s, "filterSlope", 60.0f * about64 (a[57]));
        if (a[62] != 0) put (s, "loudSlope", 60.0f * about64 (a[62]));
    }
    return s;
}

/** The files in a zip that could hold sounds of one kind. Those in a folder of their own stay together. */
std::vector<Bank> readZip (Kind kind, const juce::String& fileName, const juce::MemoryBlock& data, int depth, juce::int64& left, int& room)
{
    std::vector<Bank> banks;
    juce::MemoryInputStream in (data, false);
    juce::ZipFile zip (in);
    zip.sortEntriesByFilename();
    for (int i = 0; i < zip.getNumEntries() && left > 0 && room > 0; ++i)
    {
        const auto* entry = zip.getEntry (i);
        if (entry == nullptr) continue;
        const auto path = entry->filename.replaceCharacter ('\\', '/');
        const auto name = path.fromLastOccurrenceOf ("/", false, false);
        // A bank's zip in a zip of banks, or a Nord Lead 4 bundle (a zip) in one of those
        const auto isZip = (name.endsWithIgnoreCase (".zip") || name.endsWithIgnoreCase (".nl4sbundle") || name.endsWithIgnoreCase (".nl4pbundle")) && depth < 3;
        if (name.isEmpty() || name.startsWithChar ('.') || path.startsWith ("__MACOSX")) continue;
        if (! isZip && ! juce::WildcardFileFilter (formatOf (kind).files, {}, {}).isFileSuitable (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (juce::File::createLegalFileName (name)))) continue;

        juce::MemoryBlock inside;
        const std::unique_ptr<juce::InputStream> stream (zip.createStreamForEntry (i));
        if (stream == nullptr) continue;
        stream->readIntoMemoryBlock (inside, (juce::pointer_sized_int) juce::jmin (left, (juce::int64) 16 << 20)); // whatever the zip says its size is
        left -= (juce::int64) inside.getSize() + 64;
        if (isZip)
        {
            for (auto& b : readZip (kind, name, inside, depth + 1, left, room)) banks.push_back (std::move (b));
            continue;
        }
        auto found = read (kind, name, inside);
        for (auto& b : found)
        {
            room -= (int) b.sounds.size();
            const auto isOne = kind == Kind::synth1 || kind == Kind::obxf || kind == Kind::nordLead4 || kind == Kind::nordLead4Set; // a file to a sound: the folder is the bank
            if (! isOne) { banks.push_back (std::move (b)); continue; }
            auto folder = path.containsChar ('/') ? path.upToLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("/", false, false) : juce::String();
            if (folder.isEmpty()) folder = fileName.upToLastOccurrenceOf (".", false, false);
            else if (kind == Kind::nordLead4 || kind == Kind::nordLead4Set) folder = fileName.upToLastOccurrenceOf (".", false, false) + " " + folder; // "Bank 1" alone says little
            auto it = std::find_if (banks.begin(), banks.end(), [&] (const Bank& other) { return other.name == folder; });
            if (it == banks.end()) it = banks.insert (banks.end(), Bank { folder, {} });
            for (auto& sound : b.sounds) it->sounds.push_back (std::move (sound));
        }
    }
    return banks;
}

//==============================================================================
// Minimoog Voyager. Its settings are 8-bit bytes and 16-bit words (low byte first), packed into the 7-bit
// bytes of the message from the lowest bit up, as Moog's "Voyager System Exclusive" tables show. A bank is a
// 24-bit header and then 128 presets of 128 bytes; a single preset is the same 128 bytes after its number.
constexpr size_t voyagerSize = 128;

std::vector<juce::uint8> voyagerBytes (Bytes p, size_t count, size_t skipBits, size_t bytes)
{
    std::vector<juce::uint8> out (bytes, 0);
    for (size_t i = 0; i < bytes * 8; ++i)
    {
        const auto at = skipBits + i;
        if (at / 7 >= count) break;
        if ((p[at / 7] >> (at % 7)) & 1) out[i / 8] |= (juce::uint8) (1 << (i % 8));
    }
    return out;
}

juce::String voyagerName (const juce::uint8* v, int number)
{
    juce::String name;
    for (size_t i = 84; i < 108; ++i) name << juce::String::charToString (v[i] >= 33 && v[i] < 127 ? (juce::juce_wchar) v[i] : (juce::juce_wchar) ' ');
    while (name.contains ("  ")) name = name.replace ("  ", " ");
    name = name.trim();
    return name.isEmpty() ? "Voyager " + twoDigits (number + 1) : name;
}

std::vector<Sound> readVoyager (const juce::MemoryBlock& file)
{
    std::vector<Sound> sounds;
    for (const auto& [m, size] : messagesIn (file))
    {
        // Moog, the Voyager, its device number, then 1 for all presets or 3 for one
        if (size < 5 || m[0] != 0x04 || m[1] != 0x01) continue;
        if (m[3] == 0x01 && size >= 4 + (24 + 128 * voyagerSize * 8 + 6) / 7)
            for (size_t p = 0; p < 128; ++p)
            {
                const auto v = voyagerBytes (m + 4, size - 4, 24 + p * voyagerSize * 8, voyagerSize);
                sounds.push_back ({ voyagerName (v.data(), (int) p), juce::MemoryBlock (v.data(), v.size()) });
            }
        else if (m[3] == 0x03 && size >= 5 + 125)
        {
            const auto v = voyagerBytes (m + 5, size - 5, 0, voyagerSize);
            sounds.push_back ({ voyagerName (v.data(), m[4]), juce::MemoryBlock (v.data(), v.size()) });
        }
    }
    return sounds;
}

Module::Settings voyagerSettings (Bytes v)
{
    const auto word = [v] (int at) { return (int) v[at] | (int) v[at + 1] << 8; };
    const auto unit = [&] (int at) { return juce::jlimit (0.0f, 1.0f, (float) word (at) / 65520.0f); };
    const auto centred = [&] (int at) { return juce::jlimit (-1.0f, 1.0f, (float) (word (at) - 32768) / 32768.0f); };
    const auto bits = [v] (int at, int low, int count) { return (v[at] >> low) & ((1 << count) - 1); };
    // Switches read 0 when they are on, apart from the keyboard control of oscillator 3, glide and release
    const auto on = [&] (int at, int bit) { return bits (at, bit, 1) == 0; };
    const auto ms = [&] (int at, float lo, float hi) { return juce::jlimit (lo, hi, std::pow (10000.0f, unit (at))); };

    Module::Settings s;
    // Octaves count down from 7 for 32 feet; ours go from Slow, 32', ... to 2'
    const int octaves[] { 7 - bits (78, 2, 3), 7 - bits (78, 5, 3), 7 - bits (79, 0, 3) };
    const bool sounding[] { on (80, 1), on (80, 2), on (80, 3) };
    for (int i = 0; i < 3; ++i)
    {
        static const char* const range[] { "range1", "range2", "range3" }, *const wave[] { "wave1", "wave2", "wave3" },
                                 *const sweep[] { "sweep1", "sweep2", "sweep3" }, *const level[] { "level1", "level2", "level3" };
        s.push_back ({ range[i], (float) juce::jlimit (1, 5, octaves[i] + 1) });
        s.push_back ({ wave[i], 6.0f }); // the variable wave, as the Voyager's knob
        s.push_back ({ sweep[i], unit (30 + 2 * i) });
        s.push_back ({ level[i], sounding[i] ? unit (40 + 2 * i) : 0.0f });
    }
    const auto low3 = on (79, 6), follows3 = bits (79, 5, 1) != 0;
    if (low3) s.push_back ({ "range3", 0.0f });
    s.insert (s.end(), {
        { "tune2", 7.0f * centred (26) }, { "tune3", 7.0f * centred (28) }, { "follow3", follows3 ? 1.0f : 0.0f },
        { "noise", on (80, 4) ? unit (46) : 0.0f }, { "noiseColour", 0.0f }, { "feedback", 0.0f },
        { "sync", on (79, 3) ? 1.0f : 0.0f }, { "fm", on (79, 4) ? 0.45f : 0.0f },
        { "cutoff", within (20.0f * std::pow (1000.0f, unit (48)), 20.0f, 18000.0f) }, { "resonance", unit (50) },
        { "contour", juce::jmax (0.0f, centred (52)) }, { "track", unit (54) },
        { "filterMode", bits (80, 5, 1) != 0 ? 1.0f : 2.0f }, { "spacing", 3.0f * centred (36) }, { "slope", (float) (3 - bits (83, 4, 2)) },
        { "filterAttack", ms (58, 1.0f, 8000.0f) }, { "filterDecay", ms (60, 5.0f, 12000.0f) }, { "filterSustain", unit (62) },
        { "loudAttack", ms (66, 1.0f, 8000.0f) }, { "loudDecay", ms (68, 5.0f, 12000.0f) }, { "loudSustain", unit (70) },
        { "voices", 0.0f }, { "lfoRate", juce::jlimit (0.1f, 30.0f, 0.2f * std::pow (250.0f, unit (18))) } });
    // Release: when it is off, keys stop at once
    const auto releases = bits (81, 0, 1) != 0;
    s.push_back ({ "filterRelease", releases ? ms (64, 5.0f, 12000.0f) : 10.0f });
    s.push_back ({ "loudRelease", releases ? ms (72, 5.0f, 12000.0f) : 10.0f });
    s.push_back ({ "glide", bits (81, 1, 1) != 0 ? juce::jlimit (2.0f, 2500.0f, 2.0f * std::pow (1250.0f, unit (20))) : 2.0f });
    // Low note first, as Moogs have it, high note, or the last one played
    static constexpr float priorities[] { 1, 2, 0, 0 };
    s.push_back ({ "priority", priorities[bits (108, 0, 2)] });

    // The mod wheel's bus: triangle, square, oscillator 3, sample and hold, on, noise; to pitch, oscillator 2 or 3,
    // the filter, the wave or the LFO's speed. Ours moves the pitch and the filter.
    const auto wheelFrom = 7 - bits (76, 2, 3), wheelTo = 7 - bits (76, 5, 3);
    const auto wheelAmount = unit (22);
    static constexpr float sources[] { 0, 0, 1, 3, 0, 2 };
    s.insert (s.end(), { { "modSource", sources[juce::jlimit (0, 5, wheelFrom)] }, { "lfoShape", wheelFrom == 1 ? 1.0f : 0.0f }, { "modBase", 0.0f },
                         { "modPitch", wheelTo <= 2 ? wheelAmount : 0.0f }, { "modFilter", wheelTo == 3 ? wheelAmount : 0.0f } });

    // The pedal's bus, as the second one: its amount where the pedal would be all the way down
    const auto pedalFrom = 7 - bits (77, 2, 3), pedalTo = 7 - bits (77, 5, 3);
    static constexpr float busSources[] { 1, 1, 2, 4, 0, 3 }; // "on" has nothing to move
    s.insert (s.end(), { { "bus2Source", busSources[juce::jlimit (0, 5, pedalFrom)] }, { "bus2To", (float) juce::jlimit (0, 5, pedalTo) },
                         { "bus2Amount", unit (24) } });
    // With the oscillators down and full resonance the filter is the one that sings, which it does louder on the Voyager
    if (unit (50) > 0.9f && std::none_of (s.begin(), s.end(), [] (const auto& x) { return juce::String (x.first).startsWith ("level") && x.second > 0.1f; })) s.push_back ({ "rings", 1.0f });
    return s;
}
//==============================================================================
// Ion and Micron: one program to a message, the same in both. After the header come 64 bytes that say what it is,
// then the program, both with eight bytes for every seven, the first of which holds the others' top bits.

constexpr size_t micronSize = 315;

std::vector<juce::uint8> micronBytes (Bytes p, size_t size)
{
    std::vector<juce::uint8> out;
    for (size_t i = 0; i < size; i += 8)
        for (size_t k = 1; k < 8 && i + k < size; ++k) out.push_back ((juce::uint8) (p[i + k] | ((p[i] >> (7 - k)) & 1) << 7));
    return out;
}

std::vector<Sound> readMicron (const juce::MemoryBlock& file)
{
    std::vector<Sound> sounds;
    for (const auto& [m, size] : messagesIn (file))
    {
        if (size < 72 || m[0] != 0x00 || m[1] != 0x00 || m[2] != 0x0e || m[3] != 0x22) continue;
        const auto header = micronBytes (m + 8, 64), v = micronBytes (m + 72, size - 72);
        if (std::memcmp (header.data(), "Q01SYNTH", 8) != 0 || v.size() < 288) continue; // patterns, rhythms and setups are kept the same way
        juce::MemoryBlock data (micronSize, true);
        data.copyFrom (v.data(), 0, juce::jmin (v.size(), micronSize));
        size_t length = 0;
        while (length < 14 && v[length] != 0) ++length;
        const auto name = textOf (v.data(), length);
        sounds.push_back ({ name.isEmpty() ? "Program " + juce::String ((int) sounds.size() + 1) : name, data });
    }
    return sounds;
}

Module::Settings micronSettings (Bytes v)
{
    // Where things are is counted in bits, from the lowest of each byte. What takes more than one byte ends there
    const auto bits = [v] (int at, int count) { const auto b = v[at / 8]; return count == 8 ? (int) b : (b >> (at % 8)) & ((1 << count) - 1); };
    const auto whole = [v] (int at) { return (int) (juce::int8) v[at / 8]; };
    const auto word = [v] (int at) { return (int) (juce::int16) ((v[at / 8 - 1] << 8) | v[at / 8]); };
    const auto percent = [&] (int at) { return within ((float) whole (at) / 100.0f, 0.0f, 1.0f); };
    const auto isOn = [&] (int at) { return bits (at, 1) == 0 ? 1.0f : 0.0f; }; // on comes first
    const auto hz = [&] (int at) { return 0.01f * std::pow (100000.0f, within ((float) word (at) / 1023.0f, 0.0f, 1.0f)); };
    const auto envelopeMs = [] (int n, float least) { return least * std::pow (30000.0f / least, within ((float) n / 255.0f, 0.0f, 1.0f)); };
    // Of a beat, as times that it goes round in one, to the nearest of ours
    const auto tempo = [&] (int at)
    {
        static constexpr float times[] { 16, 12, 10.667f, 8, 6, 5.333f, 4, 3, 2.667f, 2, 1.5f, 1.3333f, 1, 0.75f, 0.6667f, 0.5f, 0.375f, 0.3333f, 0.25f, 0.1875f, 0.1667f, 0.125f, 0.09375f, 0.08333f, 0.0625f };
        static constexpr float beats[] { 16, 8, 4, 3, 2, 1.3333f, 1.5f, 1, 0.6667f, 0.75f, 0.5f, 0.3333f, 0.375f, 0.25f, 0.1667f, 0.125f, 0.0625f };
        const auto want = 1.0f / times[juce::jlimit (0, 24, bits (at, 5))];
        int best = 0;
        for (int i = 1; i < 17; ++i) if (std::abs (std::log (beats[i] / want)) < std::abs (std::log (beats[best] / want))) best = i;
        return (float) (best + 1);
    };
    using A = AtomicModule;
    // Routes, sample and hold and the curve each number their sources a little differently
    const auto sourceOf = [] (int n)
    {
        if (n <= 28) return n; // up to sample and hold they are in our order, the second slider being our pressure
        switch (n)
        {
            case 29: return (int) A::sRandom;    case 30: return (int) A::sRandomAll;
            case 31: case 32: return (int) A::sGlide;
            case 33: case 34: return (int) A::sCurve;
            case 35: case 36: return (int) A::sPressure;
            case 37: return (int) A::sWheel;     case 40: case 45: return (int) A::sExpression; // controllers 1, 4 and 11
            default: return (int) A::sNone;
        }
    };

    Module::Settings s;
    static const char* const ids[][11] {
        { "wave1", "shape1", "octave1", "semi1", "fine1", "bend1", "level1", "balance1" }, { "wave2", "shape2", "octave2", "semi2", "fine2", "bend2", "level2", "balance2" },
        { "wave3", "shape3", "octave3", "semi3", "fine3", "bend3", "level3", "balance3" } };
    static constexpr int places[][8] { { 272, 240, 264, 268, 200, 274, 360, 400 }, { 284, 248, 296, 300, 216, 312, 368, 408 }, { 286, 256, 304, 308, 232, 316, 376, 416 } };
    const auto balance = [&] (int at) { return within ((float) (whole (at) + 50) / 100.0f, 0.0f, 1.0f); };
    for (int o = 0; o < 3; ++o)
    {
        const auto* at = places[o];
        const auto* id = ids[o];
        s.insert (s.end(), { { id[0], (float) juce::jmin (2, bits (at[0], 2)) }, { id[1], within ((float) whole (at[1]), -100.0f, 100.0f) }, { id[2], (float) juce::jmin (6, bits (at[2], 3)) },
                             { id[3], (float) (juce::jmin (14, bits (at[3], 4)) - 7) }, { id[4], within ((float) word (at[4]) / 10.0f, -100.0f, 100.0f) },
                             { id[5], (float) juce::jmin (12, bits (at[5], 4)) }, { id[6], percent (at[6]) }, { id[7], balance (at[7]) } });
    }
    const auto fmWay = juce::jmin (2, bits (282, 2));
    s.insert (s.end(), {
        { "sync", isOn (278) > 0.0f ? (float) (1 + bits (280, 1) + 2 * bits (279, 1)) : 0.0f },
        { "fm", within ((float) word (328) / 1000.0f, 0.0f, 1.0f) }, { "fmWay", (float) fmWay }, { "fmKind", (float) bits (295, 1) },
        { "ring", percent (384) }, { "ringBalance", balance (424) }, { "noise", within ((float) bits (456, 7) / 100.0f, 0.0f, 1.0f) }, { "noiseBalance", balance (440) }, { "noiseColour", (float) bits (463, 1) }, { "series", percent (448) },
        { "follows", (float) bits (600, 1) }, { "apart", within ((float) word (632) / 100.0f, -4.0f, 4.0f) }, { "inverted", (float) bits (696, 1) },
        { "preFrom", (float) juce::jmin (6, bits (688, 3)) }, { "preOut", percent (680) }, { "prePan", within ((float) whole (720), -100.0f, 100.0f) },
        { "drive", (float) juce::jmin (6, bits (776, 3)) }, { "driveAmount", percent (768) },
        { "volume", within (juce::Decibels::gainToDecibels (0.7f * percent (784), -24.0f), -24.0f, 0.0f) }, // together they come out louder than ours
        { "mode", bits (120, 1) == 1 ? 0.0f : 1.0f }, { "unison", isOn (121) > 0.0f ? (float) (1 + juce::jmin (2, bits (122, 2))) : 0.0f }, { "unisonDetune", within ((float) bits (128, 7) / 100.0f, 0.0f, 1.0f) },
        { "glideWhen", isOn (135) > 0.0f ? (float) (1 + bits (152, 1)) : 0.0f }, { "glideBy", (float) (bits (126, 2) % 2) }, { "glideSteps", (float) (bits (126, 2) / 2) },
        { "glide", 10.0f * std::pow (1000.0f, (float) bits (136, 7) / 127.0f) }, { "drift", percent (160) }, { "width", 0.0f } });

    for (int f = 0; f < 2; ++f)
    {
        static const char* const id[][7] { { "filter1", "cutoff1", "resonance1", "keys1", "envelope1", "out1", "pan1" }, { "filter2", "cutoff2", "resonance2", "keys2", "envelope2", "out2", "pan2" } };
        s.insert (s.end(), { { id[f][0], (float) juce::jmin (20, bits (608 + 8 * f, 5)) }, { id[f][1], 20.0f * std::pow (1000.0f, within ((float) word (512 + 16 * f) / 1023.0f, 0.0f, 1.0f)) },
                             { id[f][2], percent (536 + 8 * f) }, { id[f][3], within ((float) word (576 + 16 * f), -100.0f, 200.0f) }, { id[f][4], within ((float) whole (552 + 8 * f), -100.0f, 100.0f) },
                             { id[f][5], percent (664 + 8 * f) }, { id[f][6], within ((float) whole (704 + 8 * f), -100.0f, 100.0f) } });
    }

    // Our six-pole band and hollow comb get quieter as they resonate, by 15 dB, and theirs don't: 578 programs say so.
    // What goes through one is brought up by the volume, and what goes another way brought down by as much
    float quieter[] { 0.0f, 0.0f };
    for (int f = 0; f < 2; ++f)
        if (const auto type = bits (608 + 8 * f, 5); whole (664 + 8 * f) > 0 && (type == A::band6 || type == A::comb2))
            quieter[f] = 12.0f * juce::jmax (0.0f, 2.0f * percent (536 + 8 * f) - 1.0f);
    if (const auto most = juce::jmax (quieter[0], quieter[1]); most > 0.0f)
        for (auto& [id, value] : s)
        {
            if (std::strcmp (id, "volume") == 0) value = juce::jmin (12.0f, value + most);
            if (std::strcmp (id, "out1") == 0)   value *= juce::Decibels::decibelsToGain (quieter[0] - most);
            if (std::strcmp (id, "out2") == 0)   value *= juce::Decibels::decibelsToGain (quieter[1] - most);
            if (std::strcmp (id, "preOut") == 0) value *= juce::Decibels::decibelsToGain (-most);
        }

    static const char* const envIds[][13] {
        { "attack1", "decay1", "fade1", "sustain1", "release1", "touch1", "attackShape1", "decayShape1", "releaseShape1", "loop1", "legato1", "runs1", "pedal1" },
        { "attack2", "decay2", "fade2", "sustain2", "release2", "touch2", "attackShape2", "decayShape2", "releaseShape2", "loop2", "legato2", "runs2", "pedal2" },
        { "attack3", "decay3", "fade3", "sustain3", "release3", "touch3", "attackShape3", "decayShape3", "releaseShape3", "loop3", "legato3", "runs3", "pedal3" } };
    for (int e = 0; e < 3; ++e)
    {
        const auto* id = envIds[e];
        const auto fade = word (920 + 16 * e), release = word (968 + 16 * e), slopes = 1056 + 8 * e, how = 1032 + 8 * e;
        s.insert (s.end(), { { id[0], envelopeMs (bits (840 + 8 * e, 8), 0.5f) }, { id[1], envelopeMs (bits (864 + 8 * e, 8), 0.5f) }, { id[2], fade > 255 ? 31000.0f : envelopeMs (fade, 0.5f) },
                             { id[3], within ((float) whole (888 + 8 * e), e == 0 ? 0.0f : -100.0f, 100.0f) }, { id[4], envelopeMs (release, 2.0f) }, { id[5], percent (1008 + 8 * e) },
                             { id[6], (float) juce::jmin (2, bits (slopes, 2)) }, { id[7], (float) juce::jmin (2, bits (slopes + 4, 2)) }, { id[8], (float) juce::jmin (2, bits (slopes + 6, 2)) },
                             { id[9], (float) bits (how, 2) }, { id[10], (float) bits (how + 4, 1) }, { id[11], (float) bits (how + 6, 1) }, { id[12], isOn (how + 3) } });
    }

    // Starting: shared, each voice, shared by the key, each by its key, or by the arpeggiator, whose keys ours are
    static constexpr float starts[] { 0, 1, 2, 3, 2, 2, 2, 2 };
    s.insert (s.end(), {
        { "rate1", within (hz (1128), 0.01f, 1000.0f) }, { "follow1", isOn (1200) > 0.0f ? tempo (1216) : 0.0f }, { "start1", starts[bits (1240, 3)] }, { "wheel1", percent (1152) },
        { "rate2", within (hz (1144), 0.01f, 1000.0f) }, { "follow2", isOn (1210) > 0.0f ? tempo (1224) : 0.0f }, { "start2", starts[bits (1244, 3)] }, { "wheel2", percent (1160) },
        { "holdRate", within (hz (1184), 0.01f, 1000.0f) }, { "holdFollow", isOn (1214) > 0.0f ? tempo (1232) : 0.0f }, { "holdLag", 0.5f * within ((float) bits (1201, 7) / 100.0f, 0.0f, 1.0f) } });
    const auto heldFrom = bits (1168, 8) + 1, bentFrom = bits (1912, 8) + 1;
    s.push_back ({ "holdFrom", (float) (heldFrom <= 27 ? heldFrom : sourceOf (heldFrom + 1)) });
    s.push_back ({ "curveFrom", (float) (bentFrom <= 32 ? sourceOf (bentFrom) : sourceOf (bentFrom + 2)) });

    // The curve: 12 or 16 points each way, of which we keep nine
    static const char* const points[] { "curve0", "curve1", "curve2", "curve3", "curve4", "curve5", "curve6", "curve7", "curve8" };
    const auto each = bits (1920, 1) == 0 ? 12 : 16;
    for (int p = 0; p < 9; ++p) s.push_back ({ points[p], within ((float) whole (2056 + 8 * ((p - 4) * each / 4)), -100.0f, 100.0f) });

    static const char* const routeIds[][4] {
        { "from1", "to1", "amount1", "offset1" }, { "from2", "to2", "amount2", "offset2" }, { "from3", "to3", "amount3", "offset3" }, { "from4", "to4", "amount4", "offset4" },
        { "from5", "to5", "amount5", "offset5" }, { "from6", "to6", "amount6", "offset6" }, { "from7", "to7", "amount7", "offset7" }, { "from8", "to8", "amount8", "offset8" },
        { "from9", "to9", "amount9", "offset9" }, { "from10", "to10", "amount10", "offset10" }, { "from11", "to11", "amount11", "offset11" }, { "from12", "to12", "amount12", "offset12" } };
    const auto level = juce::jmax (0.1f, percent (784));
    for (int r = 0; r < 12; ++r)
    {
        const auto from = sourceOf (bits (1336 + 8 * r, 8)), n = bits (1432 + 8 * r, 8);
        // They are in our order too, but for the fine tuning of all three oscillators, which is their last
        const auto ours = n <= 4 ? n : n <= 16 ? n + 1 : n >= 18 && n <= 22 ? n : n >= 24 && n <= 49 ? n - 1 : n == 51 ? (int) A::dPan : n >= 52 && n <= 72 ? n - 52 + (int) A::dEnv
                        : n == 79 ? (int) A::dPitchFine : (int) A::dNone;
        const auto scale = ours == A::dVolume ? 0.1f / level : 0.1f;
        const auto works = from != A::sNone && ours != A::dNone;
        s.insert (s.end(), { { routeIds[r][0], works ? (float) from : 0.0f }, { routeIds[r][1], works ? (float) ours : 0.0f },
                             { routeIds[r][2], works ? within ((float) word (1536 + 16 * r) * scale, -100.0f, 100.0f) : 0.0f }, { routeIds[r][3], works ? within ((float) word (1728 + 16 * r) * scale, -100.0f, 100.0f) : 0.0f } });
    }
    return s;
}

/** The two effects of an Ion or Micron, by the nearest of ours. Their knobs, a to g, are as its manual has them, and what 578
    programs have there fits: 0 to 100 for most, 0 to 127 for a speed, milliseconds for a delay. */
std::vector<Effect> micronEffects (Bytes v)
{
    const auto whole = [v] (int at) { return (float) (juce::int8) v[at / 8]; };
    const auto word = [v] (int at) { return (float) (juce::int16) ((v[at / 8 - 1] << 8) | v[at / 8]); };
    const auto between = [] (float lo, float hi, float x) { return lo * std::pow (hi / lo, juce::jlimit (0.0f, 1.0f, x)); };
    const auto wet = juce::jlimit (0.0f, 1.0f, 0.5f + 0.005f * whole (2240)); // -100 is dry
    const auto share = juce::jlimit (0.0f, 1.0f, 0.5f + 0.01f * whole (2312)); // from all of the first to all of the second
    const auto first = wet * juce::jmin (1.0f, 2.0f - 2.0f * share), second = wet * juce::jmin (1.0f, 2.0f * share);
    std::vector<Effect> all;
    const auto a = whole (2248) / 100.0f, c = whole (2264) / 127.0f, deep = juce::jlimit (0.0f, 1.0f, whole (2272) / 100.0f);
    const auto kind = v[2232 / 8] & 7;
    if (first > 0.01f)
    {
        if (kind == 1 || kind == 2)
            all.push_back ({ "phaser", { { "rate", between (0.04f, 8.0f, c) }, { "depth", deep }, { "feedback", juce::jlimit (0.0f, 0.9f, std::abs (a)) }, { "mix", juce::jmin (0.5f, first) } } });
        if (kind >= 3 && kind <= 5)
            all.push_back ({ "chorus", { { "rate", between (0.05f, 8.0f, c) }, { "depth", kind == 5 ? deep : 0.35f * deep }, { "mix", juce::jmin (0.6f, first) } } });
    }
    const auto kind2 = v[2320 / 8] & 7;
    if (second > 0.01f && kind2 >= 1 && kind2 <= 3)
    {
        const auto synced = kind2 != 3 && (v[1104 / 8] & 1) == 0; // on comes first
        const auto ms = synced ? 250.0f : juce::jlimit (30.0f, 1500.0f, word (736));
        all.push_back ({ "delay", { { "time", ms }, { "follow", synced ? 3.0f : 0.0f }, { "feedback", juce::jlimit (0.0f, 0.85f, word (752) / 100.0f) },
                                    { "tone", between (600.0f, 16000.0f, word (1088) / 100.0f) }, { "wobble", 0 }, { "pingpong", kind2 == 1 ? 0.0f : 1.0f }, { "mix", 0.6f * second } } });
    }
    if (second > 0.01f && kind2 >= 4 && kind2 <= 6)
        all.push_back ({ "reverb", { { "type", kind2 == 4 ? 0.0f : kind2 == 5 ? 2.0f : 1.0f }, { "size", kind2 == 4 ? 0.7f : 0.45f }, { "decay", between (kind2 == 6 ? 300.0f : 500.0f, kind2 == 6 ? 4000.0f : 12000.0f, word (752) / 100.0f) },
                                     { "damp", between (1200.0f, 16000.0f, word (1088) / 100.0f) }, { "mix", 0.6f * second } } });
    return all;
}

//==============================================================================
// FM8 (.nfm8). The file is the plugin's own saved state: a tree of tagged chunks, and in it one block packed
// with FastLZ (level 1) that holds the sound. Its fields sit at fixed places, measured by Hans Baier's
// nfm8-format (MIT): before the envelopes they move only with the length of the four names at its start,
// after them also with the length of the envelopes. We keep only what the FM matrix can play, as a record
// of floats, so that loading a sound later reads no FM8 file at all.

constexpr int fm8Ops = 8, fm8OpFloats = 4 + fm8Ops + 4, fm8Globals = 7; // A to F, then X (noise) and Z (filter)
constexpr size_t fm8Size = (size_t) (fm8Ops * fm8OpFloats + fm8Globals) * sizeof (float);
// Read since: each of A to F's wave, touch, offset in Hz and how much the two LFOs change it, then the LFOs' speeds
// and tempo switches, how much they move the pitch, and the pitch envelope. Sounds kept before have none of it.
constexpr int fm8MoreOp = 5, fm8MoreGlobals = 11;
constexpr size_t fm8SizeMore = fm8Size + (size_t) (6 * fm8MoreOp + fm8MoreGlobals) * sizeof (float);
// And from the one after: for each of A to F its place, how much louder or quieter it is at three keys, how bent its
// envelope is and whether it is held; then the effects, as they are in the file, from the overdrive's switch on
constexpr int fm8LastOp = 7, fm8FxFirst = 192, fm8FxCount = 87;
constexpr size_t fm8SizeWhole = fm8SizeMore + (size_t) (6 * fm8LastOp + 1 + fm8FxCount) * sizeof (float);
// And last, the noise that X makes: its cutoff, resonance and amount, 0 to 100
constexpr size_t fm8SizeNoise = fm8SizeWhole + 3 * sizeof (float);
constexpr std::array<int, 3> fm8ScaleKeys { 36, 60, 96 };

/** FastLZ level 1: a run of literals, or a copy from what came before. Nothing past either end. */
static bool unFastLz (Bytes in, size_t size, std::vector<juce::uint8>& out, size_t want)
{
    out.clear();
    out.reserve (want);
    for (size_t i = 0; i < size && out.size() < want;)
    {
        const auto c = in[i++];
        if (c < 32)
        {
            const size_t n = c + 1u;
            if (i + n > size) return false;
            out.insert (out.end(), in + i, in + i + n);
            i += n;
            continue;
        }
        size_t n = c >> 5;
        if (n == 7) { if (i >= size) return false; n += in[i++]; }
        if (i >= size) return false;
        const size_t back = ((size_t) (c & 31) << 8) + in[i++] + 1;
        if (back > out.size()) return false;
        for (size_t k = 0, from = out.size() - back; k < n + 2; ++k) out.push_back (out[from + k]);
    }
    return out.size() == want;
}

static std::optional<std::vector<float>> fm8Record (Bytes d, size_t size)
{
    // The packed block: its unpacked length, its packed length, then the bytes; the first one that unpacks to a sound
    std::vector<juce::uint8> b;
    size_t pay = 0;
    bool found = false;
    for (size_t i = 0; i + 8 < size; ++i)
    {
        const auto plain = (size_t) juce::ByteOrder::littleEndianInt (d + i), packed = (size_t) juce::ByteOrder::littleEndianInt (d + i + 4);
        if (plain < 2000 || plain > (1u << 20) || packed < 16 || packed > size - i - 8 || (d[i + 8] >> 5) != 0) continue;
        if (! unFastLz (d + i + 8, packed, b, plain)) continue;
        static constexpr juce::uint8 tag[] { 'E', '8', 'M', 'F' }; // one array: two equal literals need not be one
        const auto at = std::search (b.begin(), b.end(), std::begin (tag), std::end (tag));
        if (at == b.end()) continue;
        pay = (size_t) (at - b.begin());
        found = true;
        break;
    }
    if (! found) return std::nullopt;

    // The four names, each a length and its letters
    size_t he = pay + 12;
    for (int k = 0; k < 4; ++k)
    {
        if (he + 4 > b.size()) return std::nullopt;
        const auto n = (size_t) juce::ByteOrder::littleEndianInt (b.data() + he);
        if (n > 4096) return std::nullopt;
        he += 4 + n;
    }
    // The envelopes: 27 records of a count and that many floats and one more (times, levels and slopes of A to F,
    // X, Z and pitch), then key scaling of 9, 9 and 6 more
    const auto floatAt = [&b] (size_t at) { float f; std::memcpy (&f, b.data() + at, 4); return std::isfinite (f) ? f : 0.0f; };
    std::vector<std::vector<float>> envelopes;
    size_t at = he + 1505;
    const auto start = at;
    for (int r = 0; r < 27 + 9 + 9 + 6; ++r)
    {
        if (at >= b.size() || b[at] > 96 || at + 1 + 4 * (b[at] + 1u) > b.size()) return std::nullopt;
        std::vector<float> values;
        for (size_t k = 0; k <= b[at]; ++k) values.push_back (floatAt (at + 1 + 4 * k));
        at += 1 + 4 * (b[at] + 1u);
        envelopes.push_back (std::move (values));
    }
    const auto headerShift = (long) (he - pay) - 56, envelopeShift = (long) (at - start) - 651;
    const auto place = [&] (long offset) { return (size_t) ((long) pay + offset + headerShift + (offset >= 1561 ? envelopeShift : 0)); };
    const auto f32 = [&] (long offset) { const auto p = place (offset); return p + 4 <= b.size() ? floatAt (p) : 0.0f; };
    const auto u8 = [&] (long offset) { const auto p = place (offset); return p < b.size() ? (float) b[p] : 0.0f; };
    // A signed byte, -99 to 100 percent
    const auto s8 = [&] (long offset) { const auto v = u8 (offset); return v >= 128.0f ? v - 256.0f : v; };

    std::vector<float> r;
    for (int o = 0; o < fm8Ops; ++o)
    {
        r.push_back (u8 (1201 + o) != 0.0f ? 1.0f : 0.0f);
        r.push_back (juce::jlimit (0.0f, 100.0f, u8 (2244 + 44 * o)) / 100.0f);
        r.push_back (juce::jlimit (0.0f, 64.0f, f32 (1219 + 4 * o)));
        r.push_back (0.0f);
        for (int t = 0; t < fm8Ops; ++t) r.push_back (juce::jlimit (0.0f, 100.0f, u8 (2212 + 44 * o + 4 * t)) / 100.0f);
        // Breakpoints to attack, decay, sustain and release: the first is reached at once, the one before the
        // last is held, and the last ends it
        const auto& times = envelopes[(size_t) o];
        const auto& levels = envelopes[(size_t) (9 + o)];
        const auto n = std::min (times.size(), levels.size());
        float decay = 0.0f;
        for (size_t k = 1; k + 1 < n; ++k) decay += times[k];
        r.push_back (times[0]);
        r.push_back (decay);
        r.push_back (n >= 2 ? levels[n - 2] : levels[0]);
        r.push_back (n >= 2 ? times[n - 1] : 5.0f);
    }
    r.push_back (f32 (620));  // cutoff, 0 to 100
    r.push_back (f32 (612));  // filter 1 from low to high pass, 0 to 100
    r.push_back (f32 (632));  // resonance, 0 to 100
    r.push_back (f32 (84));   // one note
    r.push_back (f32 (108));  // glide on
    r.push_back (f32 (100));  // glide time, 0 to 100
    r.push_back (f32 (92));   // transpose, semitones
    for (int o = 0; o < 6; ++o)
    {
        r.push_back (u8 (1210 + o));        // wave, 0 to 31
        r.push_back (s8 (949 + o));         // touch, percent
        r.push_back (f32 (1255 + 4 * o));   // offset, Hz
        r.push_back (s8 (1048 + o));        // LFO 1, percent
        r.push_back (s8 (1102 + o));        // LFO 2, percent
    }
    r.push_back (f32 (136));  // LFO 1 speed, 0 to 100
    r.push_back (f32 (148));  // LFO 1 follows tempo
    r.push_back (f32 (168));  // LFO 2 speed
    r.push_back (f32 (180));  // LFO 2 follows tempo
    r.push_back (s8 (1056));  // LFO 1 to the pitch, percent
    r.push_back (s8 (1110));  // LFO 2 to the pitch
    r.push_back (f32 (116));  // pitch envelope amount, 0 to 100
    {
        // The pitch envelope: where it starts, where it is held, how soon it is there; its levels are -1 to 1
        const auto& times = envelopes[8];
        const auto& levels = envelopes[17];
        const auto n = std::min (times.size(), levels.size());
        float toHeld = 0.0f;
        for (size_t k = 1; k + 1 < n; ++k) toHeld += times[k];
        r.push_back (n > 0 ? levels[0] : 0.0f);
        r.push_back (n >= 2 ? levels[n - 2] : (n > 0 ? levels[0] : 0.0f));
        r.push_back (n > 0 ? times[0] : 0.0f);
        r.push_back (toHeld);
    }
    for (int o = 0; o < 6; ++o)
    {
        r.push_back (s8 (2248 + 44 * o)); // place, -99 to 100
        // Key scaling: keys and decibels, with straight lines between
        const auto& keys = envelopes[(size_t) (27 + o)];
        const auto& levels = envelopes[(size_t) (36 + o)];
        const auto n = std::min (keys.size(), levels.size());
        for (const auto key : fm8ScaleKeys)
        {
            auto level = levels[0];
            for (size_t k = 1; k < n; ++k)
                if ((float) key >= keys[k]) level = levels[k];
                else if ((float) key > keys[k - 1]) { level += (levels[k] - levels[k - 1]) * ((float) key - keys[k - 1]) / (keys[k] - keys[k - 1]); break; }
            r.push_back (juce::jlimit (-80.0f, 24.0f, level));
        }
        const auto& slopes = envelopes[(size_t) (18 + o)];
        r.push_back (slopes.size() > 1 ? slopes[1] : 0.9f); // of the decay
        r.push_back (slopes.back());                        // of the release
        r.push_back (u8 (1183 + o));                        // held while the key is
    }
    r.push_back (f32 (672)); // how much of the effects, 0 to 100
    for (int i = 0; i < fm8FxCount; ++i) r.push_back (f32 (fm8FxFirst + 4 * i));
    for (int i = 0; i < 3; ++i) r.push_back (f32 (640 + 4 * i));
    for (auto& v : r) if (! std::isfinite (v)) v = 0.0f;
    return r;
}

std::vector<Sound> readFm8 (const juce::String& name, const juce::MemoryBlock& file)
{
    if (file.getSize() < 64 || file.getSize() > (1u << 20)) return {};
    const auto r = fm8Record (static_cast<Bytes> (file.getData()), file.getSize());
    if (! r) return {};
    return { { name, juce::MemoryBlock (r->data(), r->size() * sizeof (float)) } };
}

Module::Settings fm8Settings (const float* r, bool more, bool whole, bool noisy)
{
    Module::Settings s;
    const auto op = [r] (int o, int k) { return r[o * fm8OpFloats + k]; };
    const float* const extra = r + fm8Ops * fm8OpFloats + fm8Globals;
    const auto opMore = [extra] (int o, int k) { return extra[o * fm8MoreOp + k]; };
    const float* const late = extra + 6 * fm8MoreOp;
    const auto opLast = [late] (int o, int k) { return late[fm8MoreGlobals + o * fm8LastOp + k]; };
    // Key scaling at middle C is a matter of level; ours only leans from there
    const auto scaled = [&] (int o) { return whole ? juce::jlimit (0.0f, 4.0f, juce::Decibels::decibelsToGain (opLast (o, 2), -79.0f)) : 1.0f; };
    // F's switch is not among the fields measured; it sits after A to E's (a byte each), and is on in every sound seen
    const auto on = [&] (int o) { return op (o, 0) != 0.0f; };
    // X and Z have no place of their own: what they pass on goes where they send it
    const auto through = [&] (int o, int to) // o changing `to`, directly or through X
    {
        auto v = op (o, 4 + to);
        if (on (6)) v += op (o, 4 + 6) * op (6, 4 + to);
        return on (o) ? std::min (1.0f, v * scaled (o)) : 0.0f;
    };
    const auto heard = [&] (int o)
    {
        const auto viaZ = on (7) ? op (7, 1) : 0.0f, viaX = on (6) ? op (6, 1) + op (6, 4 + 7) * viaZ : 0.0f;
        return on (o) ? std::min (1.0f, op (o, 1) + op (o, 4 + 7) * viaZ + op (o, 4 + 6) * viaX) * scaled (o) : 0.0f;
    };
    // FM8 sends many operators out at full level, and turns them down at the end; ours are kept to one in all
    float allHeard = 0.0f;
    for (int o = 0; o < 6; ++o) allHeard += heard (o);
    // X makes noise of its own beside passing on what comes to it
    const float* const noise = r + fm8SizeWhole / sizeof (float);
    const auto hiss = noisy && on (6) ? juce::jlimit (0.0f, 1.0f, noise[2] / 100.0f) : 0.0f;
    const auto hissHeard = hiss * std::min (1.0f, op (6, 1) + (on (7) ? op (6, 4 + 7) * op (7, 1) : 0.0f));
    allHeard += hissHeard;
    const auto quieter = allHeard > 1.0f ? 1.0f / allHeard : 1.0f;
    const auto shift = std::exp2 (juce::jlimit (-48.0f, 48.0f, r[fm8Ops * fm8OpFloats + 6]) / 12.0f);
    static constexpr float coarse[] { 0.25f, 0.5f, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 24, 32 };
    static const char* const ids[][18] {
        { "op1coarse", "op1fine", "op1attack", "op1decay", "op1sustain", "op1release", "out1", "mod11", "mod12", "mod13", "mod14", "mod15", "mod16", "op1detune", "op1wave", "op1touch", "op1fixed", "op1hz" },
        { "op2coarse", "op2fine", "op2attack", "op2decay", "op2sustain", "op2release", "out2", "mod21", "mod22", "mod23", "mod24", "mod25", "mod26", "op2detune", "op2wave", "op2touch", "op2fixed", "op2hz" },
        { "op3coarse", "op3fine", "op3attack", "op3decay", "op3sustain", "op3release", "out3", "mod31", "mod32", "mod33", "mod34", "mod35", "mod36", "op3detune", "op3wave", "op3touch", "op3fixed", "op3hz" },
        { "op4coarse", "op4fine", "op4attack", "op4decay", "op4sustain", "op4release", "out4", "mod41", "mod42", "mod43", "mod44", "mod45", "mod46", "op4detune", "op4wave", "op4touch", "op4fixed", "op4hz" },
        { "op5coarse", "op5fine", "op5attack", "op5decay", "op5sustain", "op5release", "out5", "mod51", "mod52", "mod53", "mod54", "mod55", "mod56", "op5detune", "op5wave", "op5touch", "op5fixed", "op5hz" },
        { "op6coarse", "op6fine", "op6attack", "op6decay", "op6sustain", "op6release", "out6", "mod61", "mod62", "mod63", "mod64", "mod65", "mod66", "op6detune", "op6wave", "op6touch", "op6fixed", "op6hz" } };
    for (int o = 0; o < 6; ++o)
    {
        const auto* id = ids[o];
        const auto ratio = std::max (0.01f, op (o, 2) * shift);
        int c = 0;
        while (c + 1 < (int) std::size (coarse) && coarse[c + 1] <= ratio * 1.0001f) ++c;
        const auto rest = ratio / coarse[c];
        s.push_back ({ id[0], (float) c });
        s.push_back ({ id[1], juce::jlimit (0.0f, 1.0f, rest - 1.0f) });
        auto cents = rest < 1.0f ? 1200.0f * std::log2 (rest) : 0.0f;
        if (more)
        {
            const auto offset = opMore (o, 2);
            if (op (o, 2) < 0.01f)
            {
                // No ratio: the offset alone is its pitch
                s.push_back ({ id[16], 1.0f });
                s.push_back ({ id[17], juce::jlimit (1.0f, 8000.0f, offset) });
            }
            else if (std::abs (offset) > 0.01f)
                cents += 1200.0f * std::log2 (std::max (0.5f, 1.0f + offset / (ratio * 261.6f))); // heard as at middle C
            // FM8's 32 waves are named nowhere we could read: its first is the sine, the rest are richer
            s.push_back ({ id[14], opMore (o, 0) < 0.5f ? 0.0f : 6.0f });
            s.push_back ({ id[15], juce::jlimit (0.0f, 1.0f, opMore (o, 1) / 100.0f) });
        }
        if (cents != 0.0f) s.push_back ({ id[13], juce::jlimit (-50.0f, 50.0f, cents) });
        s.push_back ({ id[2], juce::jlimit (1.0f, 10000.0f, op (o, 12)) });
        // FM8's segments bend from straight, at 0.5, to about as bent as ours at its usual 0.9; a straighter one stays
        // up for longer, which is what a longer one of ours does
        const auto longer = [] (float slope) { return juce::jlimit (0.6f, 3.0f, 1.0f + 3.0f * (0.9f - slope)); };
        const auto isHeld = ! whole || opLast (o, 6) != 0.0f;
        s.push_back ({ id[3], juce::jlimit (5.0f, 20000.0f, op (o, 13) * (whole ? longer (opLast (o, 4)) : 1.0f)) });
        s.push_back ({ id[4], isHeld ? juce::jlimit (0.0f, 1.0f, op (o, 14)) : 0.0f });
        s.push_back ({ id[5], juce::jlimit (5.0f, 12000.0f, op (o, 15) * (whole ? longer (opLast (o, 5)) : 1.0f)) });
        if (whole)
        {
            static const char* const more2[][2] { { "op1pan", "op1keyScale" }, { "op2pan", "op2keyScale" }, { "op3pan", "op3keyScale" },
                                                  { "op4pan", "op4keyScale" }, { "op5pan", "op5keyScale" }, { "op6pan", "op6keyScale" } };
            if (opLast (o, 0) != 0.0f) s.push_back ({ more2[o][0], juce::jlimit (-1.0f, 1.0f, opLast (o, 0) / 100.0f) });
            // Ours, all the way up, halves it with every octave
            const auto perOctave = (opLast (o, 3) - opLast (o, 1)) * 12.0f / (float) (fm8ScaleKeys[2] - fm8ScaleKeys[0]);
            if (std::abs (perOctave) > 0.05f) s.push_back ({ more2[o][1], juce::jlimit (-100.0f, 100.0f, -100.0f * perOctave / 6.02f) });
        }
        s.push_back ({ id[6], heard (o) * quieter });
        // Ours are kept as the one changed by the one changing: modTF
        for (int from = 0; from < 6; ++from) s.push_back ({ ids[o][7 + from] , through (from, o) });
    }
    if (hiss > 0.0f)
    {
        static const char* const to[] { "noiseTo1", "noiseTo2", "noiseTo3", "noiseTo4", "noiseTo5", "noiseTo6" };
        s.insert (s.end(), { { "noise", hissHeard * quieter }, { "noiseCutoff", 30.0f * std::pow (20000.0f / 30.0f, juce::jlimit (0.0f, 1.0f, noise[0] / 100.0f)) },
                             { "noiseResonance", 0.9f * juce::jlimit (0.0f, 1.0f, noise[1] / 100.0f) },
                             { "noiseAttack", juce::jlimit (1.0f, 10000.0f, op (6, 12)) }, { "noiseDecay", juce::jlimit (5.0f, 20000.0f, op (6, 13)) },
                             { "noiseSustain", juce::jlimit (0.0f, 1.0f, op (6, 14)) }, { "noiseRelease", juce::jlimit (5.0f, 12000.0f, op (6, 15)) } });
        for (int o = 0; o < 6; ++o) s.push_back ({ to[o], hiss * op (6, 4 + o) });
    }
    const auto* g = r + fm8Ops * fm8OpFloats;
    // Ours filters everything heard, so only when most of it goes through Z
    float direct = 0.0f, throughZ = 0.0f;
    for (int o = 0; o < 6; ++o)
        if (on (o)) { direct += op (o, 1) + (on (6) ? op (o, 4 + 6) * op (6, 1) : 0.0f); throughZ += on (7) ? (op (o, 4 + 7) + (on (6) ? op (o, 4 + 6) * op (6, 4 + 7) : 0.0f)) * op (7, 1) : 0.0f; }
    const bool filtered = throughZ > direct;
    s.push_back ({ "filterType", filtered ? (g[1] < 34.0f ? 1.0f : g[1] < 67.0f ? 2.0f : 3.0f) : 0.0f });
    s.push_back ({ "cutoff", 30.0f * std::pow (20000.0f / 30.0f, juce::jlimit (0.0f, 100.0f, g[0]) / 100.0f) });
    s.push_back ({ "resonance", 0.9f * juce::jlimit (0.0f, 100.0f, g[2]) / 100.0f });
    s.push_back ({ "voices", g[3] >= 0.5f ? (g[4] >= 0.5f ? 2.0f : 1.0f) : 0.0f });
    s.push_back ({ "glide", g[4] >= 0.5f ? 2.0f * std::pow (1250.0f, juce::jlimit (0.0f, 100.0f, g[5]) / 100.0f) : 2.0f });
    if (! more) return s;

    // The LFOs: FM8's speed is 0 to 100, taken here as 0.05 to 30 Hz the same way up; when following the tempo, quarters
    static const char* const lfoIds[][2] { { "lfo1rate", "lfo1follow" }, { "lfo2rate", "lfo2follow" } };
    for (int k = 0; k < 2; ++k)
    {
        s.push_back ({ lfoIds[k][0], 0.05f * std::pow (600.0f, juce::jlimit (0.0f, 100.0f, late[2 * k]) / 100.0f) });
        s.push_back ({ lfoIds[k][1], late[2 * k + 1] >= 0.5f ? 3.0f : 0.0f });
    }
    // Routes, the strongest first, as many as there are: from (1, 2 the LFOs, 3 the mod envelope), to (0 the pitch,
    // 1 to 6 an operator's level), amount in percent; on ours a full route moves the pitch an octave
    struct Route { int from, to; float amount; };
    std::vector<Route> routes;
    for (int k = 0; k < 2; ++k)
    {
        if (std::abs (late[4 + k]) >= 1.0f) routes.push_back ({ 1 + k, 0, 0.25f * late[4 + k] });
        for (int o = 0; o < 6; ++o)
            if (on (o) && std::abs (opMore (o, 3 + k)) >= 1.0f) routes.push_back ({ 1 + k, 1 + o, opMore (o, 3 + k) });
    }
    {
        // The pitch envelope, its amount taken as up to an octave: a blip that falls back to where it is held, or a
        // move from where it starts to there
        const auto amount = juce::jlimit (0.0f, 100.0f, late[6]);
        const auto start = juce::jlimit (-1.0f, 1.0f, late[7]), held = juce::jlimit (-1.0f, 1.0f, late[8]);
        const auto first = juce::jlimit (1.0f, 10000.0f, late[9]), toHeld = juce::jlimit (5.0f, 20000.0f, late[10]);
        if (amount >= 1.0f && std::abs (start - held) > 0.05f)
        {
            if (std::abs (start) >= std::abs (held))
            {
                s.push_back ({ "modAttack", first });
                s.push_back ({ "modDecay", toHeld });
                s.push_back ({ "modSustain", start * held > 0.0f ? held / start : 0.0f });
                routes.push_back ({ 3, 0, amount * start });
            }
            else
            {
                s.push_back ({ "modAttack", juce::jlimit (1.0f, 10000.0f, first + toHeld) });
                s.push_back ({ "modSustain", 1.0f });
                routes.push_back ({ 3, 0, amount * held });
            }
        }
    }
    std::stable_sort (routes.begin(), routes.end(), [] (const Route& a, const Route& b) { return std::abs (a.amount) > std::abs (b.amount); });
    static const char* const routeIds[][3] { { "route1from", "route1to", "route1amount" }, { "route2from", "route2to", "route2amount" },
                                             { "route3from", "route3to", "route3amount" }, { "route4from", "route4to", "route4amount" },
                                             { "route5from", "route5to", "route5amount" }, { "route6from", "route6to", "route6amount" } };
    for (size_t k = 0; k < routes.size() && k < std::size (routeIds); ++k)
    {
        s.push_back ({ routeIds[k][0], (float) routes[k].from });
        s.push_back ({ routeIds[k][1], (float) routes[k].to });
        s.push_back ({ routeIds[k][2], juce::jlimit (-100.0f, 100.0f, routes[k].amount) });
    }
    return s;
}

/** FM8's effects, by the nearest of ours, in FM8's order. Its knobs are 0 to 1 and say little of what they stand for,
    so the times and frequencies are guesses, tried on 85 real presets. */
std::vector<Effect> fm8Effects (const float* r)
{
    const float* const last = r + fm8Ops * fm8OpFloats + fm8Globals + 6 * fm8MoreOp + fm8MoreGlobals + 6 * fm8LastOp;
    const auto amount = juce::jlimit (0.0f, 1.0f, last[0] / 100.0f);
    const auto fx = [last] (int place, float top = 1.0f) { return juce::jlimit (0.0f, 1.0f, last[1 + (place - fm8FxFirst) / 4] / top); };
    const auto isOn = [&] (int place) { return fx (place) >= 0.5f; };
    const auto between = [] (float lo, float hi, float x) { return lo * std::pow (hi / lo, x); };
    std::vector<Effect> all;
    if (amount < 0.01f) return all;

    const auto wetOf = [amount] (float x) { return juce::jlimit (0.0f, 1.0f, x * amount); };
    if (isOn (192)) all.push_back ({ "drive", { { "model", 1 }, { "amount", 6.0f + 24.0f * fx (196) }, { "tone", between (800.0f, 18000.0f, fx (200)) },
                                                { "level", juce::jlimit (-18.0f, 12.0f, 24.0f * (fx (208) - 0.5f)) }, { "mix", wetOf (1.0f) } } });
    if (isOn (212)) all.push_back ({ "drive", { { "model", 0 }, { "amount", 6.0f + 24.0f * fx (216) }, { "level", juce::jlimit (-18.0f, 12.0f, 24.0f * (fx (220) - 0.5f)) },
                                                { "mix", wetOf (1.0f) } } });
    if (const auto shelves = isOn (248), peaks = isOn (272); shelves || peaks)
    {
        const auto gain = [amount] (float x) { return 30.0f * (x - 0.5f) * amount; };
        const auto second = std::abs (fx (292) - 0.5f) > std::abs (fx (280) - 0.5f); // ours has one bell: the one that does most
        all.push_back ({ "eq", { { "low", shelves ? gain (fx (256)) : 0.0f }, { "high", shelves ? gain (fx (264)) : 0.0f },
                                 { "mid", peaks ? gain (fx (second ? 292 : 280)) : 0.0f },
                                 { "midFreq", juce::jlimit (150.0f, 6000.0f, between (20.0f, 20000.0f, fx (second ? 288 : 276))) } } });
    }
    if (isOn (324)) all.push_back ({ "phaser", { { "rate", between (0.04f, 8.0f, fx (328)) }, { "mix", wetOf (fx (352)) } } });
    if (isOn (364)) all.push_back ({ "chorus", { { "rate", between (0.05f, 8.0f, fx (368)) }, { "depth", 0.5f * fx (376) }, { "mix", wetOf (fx (396)) } } });
    if (isOn (400)) all.push_back ({ "tremolo", { { "kind", isOn (416) ? 1.0f : 0.0f }, { "rate", between (0.3f, 14.0f, fx (404)) }, { "depth", wetOf (fx (408)) },
                                                  { "shape", 1.0f - juce::jmax (fx (424), fx (428)) }, { "follow", isOn (412) ? 4.0f : 0.0f } } });
    // Two delays: one that also shifts the pitch, of which ours keeps the echo, and a plain one, short enough to be a chorus at times
    if (isOn (452) && ! isOn (520)) all.push_back ({ "delay", { { "time", between (30.0f, 1500.0f, fx (460)) }, { "feedback", 0.8f * fx (472) }, { "mix", wetOf (0.7f * fx (456)) } } });
    if (isOn (520))
    {
        const auto time = fx (492, 100.0f), again = fx (504, 100.0f), wet = wetOf (0.7f * fx (524, 100.0f));
        if (time < 0.2f && again < 0.35f)
            all.push_back ({ "chorus", { { "rate", between (0.05f, 8.0f, fx (528, 100.0f)) }, { "depth", juce::jlimit (0.0f, 1.0f, 2.0f * fx (500, 100.0f)) }, { "mix", wet } } });
        else
        {
            const auto ms = juce::jlimit (30.0f, 1500.0f, 1500.0f * time * time);
            static constexpr float beats[] { 1.0f, 1.5f, 0.5f, 0.75f, 1.0f / 3.0f, 0.25f }; // as our menu has them, after Off
            int nearest = 0;
            for (int i = 1; i < 6; ++i)
                if (std::abs (std::log (ms / 500.0f / beats[i])) < std::abs (std::log (ms / 500.0f / beats[nearest]))) nearest = i;
            all.push_back ({ "delay", { { "time", ms }, { "follow", isOn (536) ? (float) (1 + nearest) : 0.0f }, { "feedback", 0.85f * again },
                                        { "tone", between (600.0f, 16000.0f, fx (508, 100.0f)) }, { "wobble", 0.5f * fx (500, 100.0f) }, { "pingpong", 0 }, { "mix", wet } } });
        }
    }
    if (isOn (432)) all.push_back ({ "reverb", { { "size", fx (444) }, { "decay", between (400.0f, 9000.0f, fx (444)) },
                                                 { "damp", between (1000.0f, 16000.0f, 0.5f * (fx (440) + fx (448))) }, { "mix", wetOf (0.6f * fx (436)) } } });
    return all;
}

} // namespace

//==============================================================================
const std::vector<Format>& formats()
{
    static const std::vector<Format> all {
        { Kind::nordLead, "nordlead", PatchLibrary::morphName,   "Nord Lead 2, 2X",            "*.syx;*.mid" },
        { Kind::nordLead3, "nordlead3", PatchLibrary::morphName,  "Nord Lead 3",                "*.syx;*.mid" },
        { Kind::nordLead4, "nordlead4", PatchLibrary::morphName,  "Nord Lead 4",                "*.nl4s;*.nl4sbundle" },
        { Kind::nordLead4Set, "nordlead4set", PatchLibrary::morphName, "Nord Lead 4 performances", "*.nl4p;*.nl4pbundle" },
        { Kind::voyager,  "voyager",  PatchLibrary::ladderName,  "Minimoog Voyager",           "*.syx;*.mid" },
        { Kind::synth1,   "synth1",   PatchLibrary::morphName,   "Synth1",                     "*.sy1" },
        { Kind::fm8,      "fm8",      PatchLibrary::fmMatrixName, "FM8",                     "*.nfm8" },
        { Kind::virus,    "virus",    PatchLibrary::hyperName,   "Access Virus A, B, C, TI",   "*.syx;*.mid" },
        { Kind::micron,   "micron",   PatchLibrary::atomicName,  "Alesis Ion, Micron",         "*.syx;*.mid" },
        { Kind::prophet5, "prophet5", PatchLibrary::polyName,    "Prophet-5 and 10, Rev4",     "*.syx;*.mid" },
        { Kind::dx7,      "dx7",      PatchLibrary::fmName,      "DX7",                        "*.syx;*.mid" },
        { Kind::cz,       "cz",       "Phase Distortion",        "Casio CZ",                   "*.syx;*.mid" },
        { Kind::obxf,     "obxf",     "OB Analog",               "OB-Xf",                      "*.fxp" },
    };
    return all;
}

const Format& formatOf (Kind kind)
{
    return *std::find_if (formats().begin(), formats().end(), [kind] (const Format& f) { return f.kind == kind; });
}

std::vector<Bank> read (Kind kind, const juce::String& fileName, const juce::MemoryBlock& data)
{
    if (data.getSize() > 4 && std::memcmp (data.getData(), "PK\3\4", 4) == 0)
    {
        auto left = mostInZip;
        auto room = mostSounds;
        return readZip (kind, fileName, data, 1, left, room);
    }
    const auto name = fileName.containsChar ('.') ? fileName.upToLastOccurrenceOf (".", false, false) : fileName;
    std::vector<Sound> sounds;
    switch (kind)
    {
        case Kind::prophet5: sounds = readProphet (data); break;
        case Kind::cz:       sounds = readCz (name, data); break;
        case Kind::nordLead: sounds = readNord (data); break;
        case Kind::nordLead3: sounds = readNord3 (data); break;
        case Kind::voyager:  sounds = readVoyager (data); break;
        case Kind::micron:   sounds = readMicron (data); break;
        case Kind::fm8:      sounds = readFm8 (name, data); break;
        case Kind::nordLead4: sounds = readNord4 (name, data, false); break;
        case Kind::nordLead4Set: sounds = readNord4 (name, data, true); break;
        case Kind::virus:    sounds = readVirus (data); break;
        case Kind::synth1:   sounds = readSynth1 (data); break;
        case Kind::obxf:     sounds = readObxf (name, data); break;
        case Kind::dx7:
        {
            auto voices = DxVoice::readSysex (data);
            if (voices.empty()) // in a MIDI file, the lengths are in the way
            {
                juce::MemoryBlock plain;
                for (const auto& [m, size] : messagesIn (data)) { plain.append ("\xf0", 1); plain.append (m, size); plain.append ("\xf7", 1); }
                voices = DxVoice::readSysex (plain);
            }
            for (const auto& v : voices) sounds.push_back ({ v.name, juce::MemoryBlock (v.data.data(), v.data.size()) });
            break;
        }
    }
    if (sounds.empty()) return {};
    if ((int) sounds.size() > mostSounds) sounds.resize ((size_t) mostSounds);
    std::vector<Bank> banks;
    banks.push_back ({ name, std::move (sounds) });
    return banks;
}

Module::Settings settingsOf (Kind kind, const juce::MemoryBlock& data)
{
    const auto* b = static_cast<Bytes> (data.getData());
    switch (kind)
    {
        case Kind::cz:       return data.getSize() == czSize ? phaseSettingsFromCz (b) : Module::Settings();
        case Kind::prophet5: return data.getSize() == prophetSize ? prophetSettings (b) : Module::Settings();
        case Kind::nordLead: return data.getSize() == nordSize ? nordSettings (b) : Module::Settings();
        case Kind::nordLead3: return data.getSize() == nord3Size ? nord3Settings (b) : Module::Settings();
        case Kind::nordLead4: return data.getSize() == nord4Size ? nord4Settings (b) : Module::Settings();
        case Kind::micron:   return data.getSize() == micronSize ? micronSettings (b) : Module::Settings();
        case Kind::voyager:  return data.getSize() == voyagerSize ? voyagerSettings (b) : Module::Settings();
        case Kind::fm8:
        {
            if (data.getSize() != fm8Size && data.getSize() != fm8SizeMore && data.getSize() != fm8SizeWhole && data.getSize() != fm8SizeNoise) break;
            std::vector<float> r (data.getSize() / sizeof (float));
            std::memcpy (r.data(), b, data.getSize());
            for (auto& v : r) if (! std::isfinite (v)) v = 0.0f; // the bank's file could be anything
            return fm8Settings (r.data(), data.getSize() != fm8Size, data.getSize() >= fm8SizeWhole, data.getSize() == fm8SizeNoise);
        }
        case Kind::virus:    return data.getSize() == virusSize ? virusSettings (b) : data.getSize() == virusTiSize ? virusSettings (b, b + virusSize) : Module::Settings();
        case Kind::synth1:   return data.getSize() == synth1Size ? synth1Settings (b) : Module::Settings();
        case Kind::nordLead4Set: case Kind::dx7: case Kind::obxf: break;
    }
    return {};
}

std::optional<std::vector<Effect>> effectsOf (Kind kind, const juce::MemoryBlock& data)
{
    const auto* b = static_cast<Bytes> (data.getData());
    if (kind == Kind::nordLead4 && data.getSize() == nord4Size) return nord4Effects (b);
    if (kind == Kind::micron && data.getSize() == micronSize) return micronEffects (b);
    if (kind != Kind::fm8 || (data.getSize() != fm8SizeWhole && data.getSize() != fm8SizeNoise)) return std::nullopt;
    std::vector<float> r (data.getSize() / sizeof (float));
    std::memcpy (r.data(), data.getData(), data.getSize());
    for (auto& v : r) if (! std::isfinite (v)) v = 0.0f; // the bank's file could be anything
    return fm8Effects (r.data());
}

std::vector<Module::Settings> impulsesOf (Kind kind, const juce::MemoryBlock& data)
{
    if (kind != Kind::nordLead4 || data.getSize() != nord4Size) return {};
    return nord4Impulses (static_cast<Bytes> (data.getData()));
}

std::optional<Module::Settings> arpeggioOf (Kind kind, const juce::MemoryBlock& data)
{
    if (kind == Kind::virus && data.getSize() == virusTiSize) return tiArpeggio (static_cast<Bytes> (data.getData()));
    if (kind != Kind::nordLead4 || data.getSize() != nord4Size) return std::nullopt;
    return nord4Arpeggio (static_cast<Bytes> (data.getData()));
}

std::vector<Beat> rhythmOf (Kind kind, const juce::MemoryBlock& data)
{
    std::vector<Beat> beats;
    const auto* a = static_cast<Bytes> (data.getData());
    if (kind != Kind::virus || data.getSize() != virusTiSize || a[128 + 15] == 0 || a[128 + 2] != 0) return beats; // the player's own pattern is number 0
    // On page 6F, three bytes for each step: how long, how loud, and whether it plays. The length is at the end of page 6E
    const auto* steps = a + 256 + 128;
    const auto count = juce::jlimit (1, 32, a[256 + 127] + 1);
    for (int i = 0; i < count; ++i)
    {
        const auto* s = steps + 3 * i;
        beats.push_back ({ (s[2] & 1) != 0, juce::jlimit (10, 127, (int) s[1]), s[0] >= 120 });
    }
    if (std::none_of (beats.begin(), beats.end(), [] (const Beat& b) { return b.plays; })) beats.clear();
    return beats;
}

bool isKeysplit (Kind kind) { return kind == Kind::nordLead4Set; }

std::vector<Place> partsOf (Kind kind, const juce::MemoryBlock& data)
{
    std::vector<Place> parts;
    if (kind != Kind::nordLead4Set || data.getSize() != nord4PerformanceSize) return parts;
    const auto* b = static_cast<Bytes> (data.getData());
    const auto on = nord4 (b, n4SlotsOn), key = nord4 (b, n4SplitKey);
    const auto isSplit = nord4 (b, n4SplitOn) != 0 && key > 0;
    for (int i = 0; i < n4Slots; ++i)
        if ((on >> i) & 1)
            parts.push_back ({ juce::String::charToString ((juce::juce_wchar) ('A' + i)), nord4Settings (b + n4SlotFirst + n4SlotApart * i),
                               isSplit && i >= 2 ? key : 0, isSplit && i < 2 ? key - 1 : 127,
                               nord4Impulses (b + n4SlotFirst + n4SlotApart * i), nord4Arpeggio (b + n4SlotFirst + n4SlotApart * i) });
    return parts;
}

juce::MemoryBlock pack (const std::vector<Sound>& sounds)
{
    juce::MemoryBlock data;
    {
        juce::MemoryOutputStream out (data, false);
        out.writeString (packedAs);
        out.writeInt ((int) sounds.size());
        for (const auto& s : sounds)
        {
            out.writeString (s.name);
            out.writeInt ((int) s.data.getSize());
            out.write (s.data.getData(), s.data.getSize());
        }
    }
    return data;
}

/** Goes through what is packed. The function gets the name of each sound and a stream to read it from, and says whether to go on. */
static void eachIn (const juce::MemoryBlock& packed, const std::function<bool (int, const juce::String&, juce::MemoryInputStream&, int)>& use)
{
    juce::MemoryInputStream in (packed, false);
    if (in.readString() != packedAs) return;
    const auto count = in.readInt();
    for (int i = 0; i < count && ! in.isExhausted(); ++i)
    {
        const auto name = in.readString();
        const auto size = in.readInt();
        const auto at = in.getPosition();
        if (size < 0 || size > in.getNumBytesRemaining() || ! use (i, name, in, size)) return;
        in.setPosition (at + size);
    }
}

juce::StringArray namesIn (const juce::MemoryBlock& packed)
{
    juce::StringArray names;
    eachIn (packed, [&] (int, const juce::String& name, juce::MemoryInputStream&, int) { names.add (name); return true; });
    return names;
}

bool unpack (const juce::MemoryBlock& packed, int index, Sound& sound)
{
    auto found = false;
    eachIn (packed, [&] (int i, const juce::String& name, juce::MemoryInputStream& in, int size)
    {
        if (i != index) return true;
        sound.name = name;
        sound.data.setSize ((size_t) size);
        found = in.read (sound.data.getData(), size) == size;
        return false;
    });
    return found;
}

} // namespace ek::preset
