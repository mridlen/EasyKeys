#include "PresetImport.h"
#include "PatchLibrary.h"
#include "Synth1Legacy.h"
#include "../instruments/DxVoice.h"

namespace ek::preset
{

namespace
{
constexpr size_t prophetSize = 128, nordSize = 66, virusSize = 256, synth1Values = 99, synth1Size = 2 * synth1Values;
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
        sounds.push_back ({ name, juce::MemoryBlock (p, virusSize) });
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

/** Keeps the routes that matter most, as there are more in the Virus than in ours. */
struct Routes
{
    // The numbers of our sources and targets, in the order of their menus
    enum From { lfo1 = 1, lfo2, lfo3, filterEnv, loudEnv, modWheel, touch, pressure, key };
    enum To { toPitch, toPitch1, toPitch2, toShape1, toShape2, toLevel2, toCutoffs, toCutoff1, toCutoff2, toResonance, toSaturation, toFormant, toPan, toVolume };
    struct Route { int from, to; float amount; };
    std::vector<Route> all;

    void add (int from, int to, float amount)
    {
        if (std::abs (amount) < 0.004f) return;
        for (auto& r : all) if (r.from == from && r.to == to) { r.amount = juce::jlimit (-1.0f, 1.0f, r.amount + amount); return; }
        all.push_back ({ from, to, juce::jlimit (-1.0f, 1.0f, amount) });
    }
    void write (Module::Settings& s)
    {
        static constexpr const char* names[6][3] {
            { "route1From", "route1To", "route1Amount" }, { "route2From", "route2To", "route2Amount" }, { "route3From", "route3To", "route3Amount" },
            { "route4From", "route4To", "route4Amount" }, { "route5From", "route5To", "route5Amount" }, { "route6From", "route6To", "route6Amount" } };
        const auto weight = [] (const Route& r) { return std::abs (r.amount) * (r.to <= toPitch2 ? 4.0f : r.to == toPan ? 0.5f : 1.0f); }; // a little is a lot at a pitch
        std::stable_sort (all.begin(), all.end(), [&] (const Route& a, const Route& b) { return weight (a) > weight (b); });
        for (size_t i = 0; i < 6; ++i)
        {
            const auto r = i < all.size() ? all[i] : Route { 0, 0, 0.0f };
            s.insert (s.end(), { { names[i][0], (float) r.from }, { names[i][1], (float) r.to }, { names[i][2], percent (r.amount) } });
        }
    }
};

Module::Settings virusSettings (Bytes a)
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
    if (a[28] >= 64)
    {
        // Follows the first round: it is heard at that one's note, and its own is the colour
        const auto ratio = std::exp2 (juce::jmax (0.0f, semi2 - semi1) / 12.0f);
        osc2 = { wavetable, syncSweep, within ((ratio - 1.0f) / 7.0f, 0.0f, 1.0f) };
        play2 = semi1;
    }
    else if (a[27] > 8) osc2 = { wavetable, fmGrowl, within (0.15f + 0.85f * part (a[27]), 0.0f, 1.0f) };

    // Filters. Balance leaves one of them out at either end.
    const auto hz = [] (float knob) { return within (20.0f * std::exp2 (knob / 12.7f), 20.0f, 18000.0f); };
    static constexpr float types1[] { 1, 2, 3, 4, 1, 1, 0, 0 }, types2[] { 0, 1, 2, 3 };
    const auto mode1 = juce::jlimit (0, 7, (int) a[51]);
    auto type1 = types1[mode1], type2 = types2[juce::jlimit (0, 3, (int) a[52])];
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
    const auto isTable2 = osc2.model == wavetable;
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

    static constexpr juce::uint8 matrix[][3] { { 64, 65, 66 }, { 67, 68, 69 }, { 67, 70, 71 }, { 72, 73, 74 }, { 72, 75, 76 }, { 72, 77, 78 }, { 103, 104, 105 }, { 106, 107, 108 }, { 109, 110, 111 } };
    for (const auto& m : matrix)
    {
        static constexpr int from[] { 0, 0, R::pressure, R::modWheel, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, R::loudEnv, R::filterEnv, R::lfo1, R::lfo2, R::lfo3, R::touch, 0, R::key, 0 };
        const auto source = b[m[0]] < juce::numElementsInArray (from) ? from[b[m[0]]] : 0;
        const auto amount = about64 (b[m[2]]);
        if (source == 0) continue;
        switch (b[m[1]])
        {
            case 1:  routes.add (source, R::toVolume, amount); break;
            case 3:  routes.add (source, R::toPan, amount); break;
            case 4:  routes.add (source, R::toPitch, atPitch (amount)); break;
            case 6:  routes.add (source, R::toShape1, amount); break;
            case 9:  routes.add (source, R::toPitch1, atPitch (amount)); break;
            case 11: routes.add (source, R::toShape2, amount); break;
            case 14: routes.add (source, a[28] >= 64 ? R::toShape2 : R::toPitch2, a[28] >= 64 ? amount : atPitch (amount)); break;
            case 16: routes.add (source, R::toShape2, amount); break;
            case 20: routes.add (source, R::toLevel2, amount); break;
            case 24: routes.add (source, b[32] != 0 ? R::toCutoffs : R::toCutoff1, 0.8f * amount); break; // the second follows the first
            case 25: routes.add (source, R::toCutoff2, 0.8f * amount); break;
            case 26: case 27: routes.add (source, R::toResonance, amount); break;
            default: break;
        }
    }
    routes.write (s);

    // Effects
    const auto chorus = part (a[105]), phaser = part (b[85]);
    if (chorus > 0.0f || phaser > 0.0f)
    {
        const auto isPhaser = phaser > chorus;
        s.insert (s.end(), { { "chorusMode", isPhaser ? 2.0f : 1.0f }, { "chorusMix", 0.8f * juce::jmax (chorus, phaser) }, { "chorusDepth", part (isPhaser ? b[87] : a[107]) },
                             { "chorusRate", within (msOf (isPhaser ? b[86] : a[106], 0.05f, 17.3f), 0.05f, 8.0f) } });
    }
    const auto space = juce::jmin (32, (int) a[112]);
    const auto hasReverb = space >= 2 && space <= 4, hasDelay = space == 1 || space >= 5;
    const auto send = part (a[113]);
    if (hasReverb) s.insert (s.end(), { { "reverbMix", 0.6f * send }, { "reverbSize", 0.25f + 0.7f * part (a[116]) } });
    if (hasDelay)
    {
        static constexpr double times[] { 0.25, 1.0 / 3, 0.5, 0.75, 2.0 / 3, 1.0, 1.5, 2.0 };
        const auto beats = b[20] > 0 ? clockOf (b[20]) : juce::jmax (0.1, 1.386 * (double) part (a[114])); // up to 693 ms, as beats at 120
        int best = 0;
        for (int i = 1; i < 8; ++i) if (std::abs (std::log2 (times[i] / beats)) < std::abs (std::log2 (times[best] / beats))) best = i;
        s.insert (s.end(), { { "delayMix", 0.6f * send }, { "delayFeedback", 0.85f * part (a[115]) }, { "delayTime", (float) best } });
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
        const auto isZip = name.endsWithIgnoreCase (".zip") && depth < 2;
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
            const auto isOne = kind == Kind::synth1 || kind == Kind::obxf; // a file to a sound: the folder is the bank
            if (! isOne) { banks.push_back (std::move (b)); continue; }
            auto folder = path.containsChar ('/') ? path.upToLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("/", false, false) : juce::String();
            if (folder.isEmpty()) folder = fileName.upToLastOccurrenceOf (".", false, false);
            auto it = std::find_if (banks.begin(), banks.end(), [&] (const Bank& other) { return other.name == folder; });
            if (it == banks.end()) it = banks.insert (banks.end(), Bank { folder, {} });
            for (auto& sound : b.sounds) it->sounds.push_back (std::move (sound));
        }
    }
    return banks;
}
} // namespace

//==============================================================================
const std::vector<Format>& formats()
{
    static const std::vector<Format> all {
        { Kind::nordLead, "nordlead", PatchLibrary::morphName,   "Nord Lead 2, 2X",            "*.syx;*.mid" },
        { Kind::synth1,   "synth1",   PatchLibrary::morphName,   "Synth1",                     "*.sy1" },
        { Kind::virus,    "virus",    PatchLibrary::hyperName,   "Access Virus A, B, C",       "*.syx;*.mid" },
        { Kind::prophet5, "prophet5", PatchLibrary::polyName,    "Prophet-5 and 10, Rev4",     "*.syx;*.mid" },
        { Kind::dx7,      "dx7",      PatchLibrary::fmName,      "DX7",                        "*.syx;*.mid" },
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
        case Kind::nordLead: sounds = readNord (data); break;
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
        case Kind::prophet5: return data.getSize() == prophetSize ? prophetSettings (b) : Module::Settings();
        case Kind::nordLead: return data.getSize() == nordSize ? nordSettings (b) : Module::Settings();
        case Kind::virus:    return data.getSize() == virusSize ? virusSettings (b) : Module::Settings();
        case Kind::synth1:   return data.getSize() == synth1Size ? synth1Settings (b) : Module::Settings();
        case Kind::dx7: case Kind::obxf: break;
    }
    return {};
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
