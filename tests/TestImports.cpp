// Presets made for other synths: banks made up here, as real ones belong to their makers.

#include "Tests.h"

namespace madeUp
{
    using Data = std::vector<juce::uint8>;
    static juce::MemoryBlock block (const Data& d) { return { d.data(), d.size() }; }
    static void write (Data& to, size_t at, const char* name, size_t length)
    {
        const auto text = juce::String (name).paddedRight (' ', (int) length);
        for (size_t i = 0; i < length; ++i) to[at + i] = (juce::uint8) text[(int) i];
    }
    static Data prophet (const Data& v, int program) // eight bytes for every seven
    {
        Data d { 0xf0, 0x01, 0x32, 0x02, 0x00, (juce::uint8) program };
        for (size_t i = 0; i < 19; ++i)
        {
            juce::uint8 top = 0;
            for (size_t k = 0; k < 7; ++k) if (i * 7 + k < v.size()) top |= (juce::uint8) ((v[i * 7 + k] >> 7) << k);
            d.push_back (top);
            for (size_t k = 0; k < 7; ++k) d.push_back (i * 7 + k < v.size() ? v[i * 7 + k] & 0x7f : 0);
        }
        d.push_back (0xf7);
        return d;
    }
    static Data nord (const Data& v, int bank, int program) // each in two halves
    {
        Data d { 0xf0, 0x33, 0x00, 0x04, (juce::uint8) bank, (juce::uint8) program };
        for (auto x : v) { d.push_back (x & 15); d.push_back (x >> 4); }
        d.push_back (0xf7);
        return d;
    }
    /** A Nord Lead 3 program: the settings, as wide as real programs have them, packed into a stream of
        bits; then that stream in 7-bit groups, or in eights with their top bits first. */
    static Data nord3 (const std::vector<std::pair<int, int>>& settings, const std::vector<std::array<int, 3>>& morphs, const char* name, bool grouped)
    {
        static constexpr int widths[] { 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,   7, 7, 7, 7, 7, 7, 7, 7, 7,   7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
                                        7, 7, 7, 7, 7, 7, 7, 7, 8, 8,   7, 7, 7, 7, 7, 7, 7, 7, 8, 8,
                                        3, 1, 3, 1, 1, 1, 3,   3, 4, 2, 1, 1, 1, 1,   3, 4, 2, 1, 1, 1, 1,   1, 1, 4, 1, 1, 3, 2, 1, 1, 1,
                                        1, 1, 1, 1, 1, 3, 1, 1, 1, 1, 1,   2, 2, 1, 1, 1, 1, 3, 1, 3, 3, 1,   2, 16, 1, 2 };
        constexpr int count = (int) std::size (widths);
        std::vector<int> values (count, 0);
        for (auto [which, value] : settings) values[(size_t) which] = value;
        std::vector<int> bits;
        const auto put = [&] (int value, int width) { for (int k = width - 1; k >= 0; --k) bits.push_back ((value >> k) & 1); };
        put (130, 16); // the version, 1.30
        for (int i = 0; i < count; ++i) put (values[(size_t) i], widths[i]);
        std::vector<int> morph (4 * 26, 0);
        for (auto [group, param, steps] : morphs) morph[(size_t) (group * 26 + param)] = steps;
        for (auto m : morph) put (m & 255, 8);
        while (bits.size() < 1540) bits.push_back (0);

        Data d { 0xf0, 0x33, 0x00, 0x09, 0x21, 0x01, 0x05 };
        const auto text = juce::String (name); // padded with zeros, which a juce::String can't hold
        for (int i = 0; i < 16; ++i) d.push_back ((juce::uint8) (i < text.length() ? text[i] : 0));
        for (int i = 0; i < 16; ++i) d.push_back (0);
        d.push_back (130 >> 7); d.push_back (130 & 127);
        if (! grouped)
            for (size_t i = 0; i < bits.size(); i += 7) { int b = 0; for (size_t k = 0; k < 7; ++k) b = b * 2 + (i + k < bits.size() ? bits[i + k] : 0); d.push_back ((juce::uint8) b); }
        else
        {
            Data bytes;
            for (size_t i = 0; i < bits.size(); i += 8) { int b = 0; for (size_t k = 0; k < 8; ++k) b = b * 2 + (i + k < bits.size() ? bits[i + k] : 0); bytes.push_back ((juce::uint8) b); }
            for (size_t g = 0; g < bytes.size(); g += 7)
            {
                juce::uint8 top = 0;
                for (size_t k = 0; k < 7 && g + k < bytes.size(); ++k) top |= (juce::uint8) ((bytes[g + k] >> 7) << (6 - k));
                d.push_back (top);
                for (size_t k = 0; k < 7; ++k) d.push_back (g + k < bytes.size() ? bytes[g + k] & 0x7f : 0);
            }
        }
        d.push_back (0xf7);
        return d;
    }
    /** Minimoog Voyager presets: 128 bytes each, packed from the lowest bit up into 7-bit bytes, as one preset
        after its number, or as a bank of 128 after a 24-bit header. */
    /** An FM8 preset as FM8 saves it, in the layout nfm8-format describes: B changes A, which goes through Z, the
        filter operator, to be heard; everything an octave down. Packed as FastLZ literals only. */
    static Data fm8 (bool noisy = false)
    {
        std::vector<juce::uint8> inner (64, 0);
        const auto pay = inner.size();
        for (int k : std::initializer_list<int> { 'E', '8', 'M', 'F', 0xcf, 0, 0, 0, 0xbc, 0x23, 0, 0 }) inner.push_back ((juce::uint8) k);
        inner.resize (pay + 12 + 16, 0);                    // four empty names
        const auto he = inner.size();
        inner.resize (he + 1505, 0);
        const auto putFloat = [&inner] (size_t at, float f) { if (inner.size() < at + 4) inner.resize (at + 4, 0); std::memcpy (inner.data() + at, &f, 4); };
        const auto record = [&] (std::initializer_list<float> values)
        {
            inner.push_back ((juce::uint8) (values.size() - 1));
            for (auto f : values) putFloat (inner.size(), f);
        };
        for (int e = 0; e < 9; ++e) if (e == 0) record ({ 10, 200, 300 }); else if (e == 8) record ({ 1, 80, 300 }); else record ({ 1, 500, 1 });
        for (int e = 0; e < 9; ++e) if (e == 0) record ({ 1, 0.5f, 0 }); else if (e == 8) record ({ 1, 0, -1 }); else record ({ 1, 1, 0 });
        for (int e = 0; e < 9; ++e) if (e == 1) record ({ 0.5f, 0.5f }); else record ({ 0.5f, 0.9f, 0.9f }); // B's envelope is straight
        for (int e = 0; e < 9; ++e) record ({ 0, 60, 127 });
        for (int e = 0; e < 9; ++e) if (e == 0) record ({ 0, 0, -33.5f }); else record ({ 0, 0, 0 }); // A is quieter above middle C
        for (int e = 0; e < 6; ++e) record ({ 0.5f, 0.5f, 0.5f });
        const auto envelopeEnd = (long) (inner.size() - (he + 1505));
        const auto place = [&] (long offset) { return (size_t) ((long) pay + offset - 28 + (offset >= 1561 ? envelopeEnd - 651 : 0)); };
        inner.resize (place (2600), 0);
        inner[place (1201)] = 1; inner[place (1202)] = 1; inner[place (1208)] = 1; // A, B and Z on
        inner[place (1183)] = 1;                              // A is held while its key is, B isn't
        inner[place (2248)] = (juce::uint8) (256 - 50);       // A is to the left
        putFloat (place (672), 100.0f);                       // the effects are all the way up
        putFloat (place (432), 1.0f); putFloat (place (436), 0.5f); putFloat (place (440), 0.5f); putFloat (place (444), 0.8f); putFloat (place (448), 0.5f); // reverb
        putFloat (place (520), 1.0f); putFloat (place (492), 50.0f); putFloat (place (504), 40.0f); putFloat (place (508), 100.0f); putFloat (place (524), 40.0f); // delay
        putFloat (place (1219), 1.0f); putFloat (place (1223), 2.0f); putFloat (place (1227), 1.0f);
        inner[place (2212 + 44 * 1 + 4 * 0)] = 50;          // B changes A
        inner[place (2212 + 44 * 0 + 4 * 7)] = 100;         // A into Z
        inner[place (2244 + 44 * 7)] = 100;                 // Z heard
        putFloat (place (620), 50.0f); putFloat (place (612), 0.0f); putFloat (place (632), 50.0f);
        putFloat (place (92), -12.0f);
        inner.at (place (949)) = 50;                          // A: half touch
        inner.at (place (1211)) = 5;                          // B: a wave other than the sine
        putFloat (place (1259), 3.0f);                      // B: 3 Hz up
        inner.at (place (1048)) = (juce::uint8) -40;          // LFO 1 turns A down
        inner.at (place (1110)) = 20;                         // LFO 2 moves the pitch
        putFloat (place (136), 50.0f); putFloat (place (180), 1.0f);
        putFloat (place (116), 50.0f);                      // the pitch envelope, a blip down from above
        if (noisy)                                            // X, whose noise is heard and changes A
        {
            inner[place (1207)] = 1;
            putFloat (place (640), 50.0f); putFloat (place (644), 20.0f); putFloat (place (648), 80.0f);
            inner[place (2244 + 44 * 6)] = 100;
            inner[place (2212 + 44 * 6)] = 50;
        }
        Data file { 'h', 's', 'i', 'n', 0, 0, 0, 0 };
        const auto u32 = [&file] (size_t v) { for (int k = 0; k < 4; ++k) file.push_back ((juce::uint8) (v >> (8 * k))); };
        Data packed;
        for (size_t i = 0; i < inner.size(); i += 32)
        {
            const auto n = std::min ((size_t) 32, inner.size() - i);
            packed.push_back ((juce::uint8) (n - 1));
            packed.insert (packed.end(), inner.begin() + (long) i, inner.begin() + (long) (i + n));
        }
        u32 (inner.size()); u32 (packed.size());
        file.insert (file.end(), packed.begin(), packed.end());
        file.insert (file.end(), 13, 0);
        return file;
    }
    static Data voyager (const std::vector<std::array<juce::uint8, 128>>& presets, bool bank)
    {
        std::vector<int> bits;
        if (bank) bits.resize (24, 0);
        for (auto& p : presets) for (auto b : p) for (int k = 0; k < 8; ++k) bits.push_back ((b >> k) & 1);
        Data d { 0xf0, 0x04, 0x01, 0x00, (juce::uint8) (bank ? 0x01 : 0x03) };
        if (! bank) d.push_back (7);
        for (size_t i = 0; i < bits.size(); i += 7)
        {
            int b = 0;
            for (size_t k = 0; k < 7 && i + k < bits.size(); ++k) b |= bits[i + k] << k;
            d.push_back ((juce::uint8) b);
        }
        d.push_back (0xf7);
        return d;
    }
    static Data virus (const Data& v, int program)
    {
        Data d { 0xf0, 0x00, 0x20, 0x33, 0x01, 0x10, 0x10, 0x01, (juce::uint8) program };
        d.insert (d.end(), v.begin(), v.end());
        int sum = 0;
        for (size_t i = 5; i < d.size(); ++i) sum += d[i];
        d.push_back ((juce::uint8) (sum & 127));
        d.push_back (0xf7);
        return d;
    }
    /** The same messages in a MIDI file, where each says how long it is. */
    static Data midiFile (const std::vector<Data>& messages)
    {
        juce::MidiMessageSequence track;
        for (size_t i = 0; i < messages.size(); ++i) track.addEvent (juce::MidiMessage (messages[i].data(), (int) messages[i].size(), (double) i * 100.0));
        juce::MidiFile file;
        file.setTicksPerQuarterNote (96);
        file.addTrack (track);
        juce::MemoryOutputStream out;
        file.writeTo (out);
        const auto* b = static_cast<const juce::uint8*> (out.getData());
        return { b, b + out.getDataSize() };
    }
    /** A Nord Lead 4 program as Sound Manager saves it: 343 bytes after "CBIN", settings packed from the highest bit
        down, at the places nlconvert's notes give less 20 bytes. Each setting is its first bit, its length and a value. */
    static Data nl4 (const std::vector<std::array<int, 3>>& settings, const Data& rest = {})
    {
        Data d (343, 0);
        if (! rest.empty()) std::copy (rest.begin(), rest.begin() + (long) std::min (rest.size(), d.size()), d.begin());
        const char* head = "CBIN\x02\0\0\0nl4s";
        std::copy (head, head + 12, d.begin());
        for (const auto& [bit, bits, value] : settings)
            for (int i = 0; i < bits; ++i)
            {
                const auto at = bit + i;
                const auto on = (value >> (bits - 1 - i)) & 1;
                d[(size_t) (at / 8)] = (juce::uint8) ((d[(size_t) (at / 8)] & ~(0x80 >> (at % 8))) | (on << (7 - at % 8)));
            }
        return d;
    }
    static juce::MemoryBlock zip (const std::vector<std::pair<juce::String, juce::MemoryBlock>>& files)
    {
        juce::ZipFile::Builder builder;
        for (const auto& [name, data] : files) builder.addEntry (std::make_unique<juce::MemoryInputStream> (data, true), 5, name, {});
        juce::MemoryOutputStream out;
        builder.writeToStream (out, nullptr);
        return out.getMemoryBlock();
    }
}

/** An Ion or Micron program as it is sent: eight bytes for every seven, the first with the others' top bits. */
static std::vector<juce::uint8> micron (std::vector<juce::uint8> program, const char* tag = "Q01SYNTH")
{
    std::vector<juce::uint8> m { 0xf0, 0x00, 0x00, 0x0e, 0x22, 0x01, 0x04, 0x00, 0x00 }, header (56, 0);
    std::copy (tag, tag + 8, header.begin());
    for (const auto* part : { &header, &program })
        for (size_t i = 0; i < part->size(); i += 7)
        {
            const auto at = m.size();
            m.push_back (0);
            for (size_t k = 0; k < 7 && i + k < part->size(); ++k)
            {
                m[at] = (juce::uint8) (m[at] | ((*part)[i + k] >> 7) << (6 - k));
                m.push_back ((*part)[i + k] & 127);
            }
        }
    m.push_back (0xf7);
    return m;
}

static Module* playerOf (Chain& c, preset::Kind kind)
{
    using K = preset::Kind;
    return kind == K::nordLead || kind == K::nordLead3 || kind == K::nordLead4 || kind == K::synth1 ? (Module*) &c.morphLead() : kind == K::virus ? (Module*) &c.hyperSynth() : kind == K::prophet5 ? (Module*) &c.vintagePoly()
         : kind == K::micron ? (Module*) &c.atomic() : kind == K::voyager ? (Module*) &c.ladder() : kind == K::fm8 ? (Module*) &c.fmMatrix() : nullptr;
}

EK_TEST ("presets for other synths")
{
    const auto where = temp.getChildFile ("imports");
    using namespace madeUp;
    using K = preset::Kind;
    PatchLibrary lib (where);
    const auto files = where.getChildFile ("downloads");
    files.createDirectory();
    const auto save = [&] (const juce::String& name, const juce::MemoryBlock& data) { const auto f = files.getChildFile (name); f.replaceWithData (data.getData(), data.getSize()); return f; };
    const auto text = [] (const juce::String& s) { return juce::MemoryBlock (s.toRawUTF8(), s.getNumBytesAsUTF8()); };
    Chain c;
    effectsOff (c);

    // Prophet-5: A a fifth over B, which is an octave down
    Data p5 (152, 0);
    p5[0] = 63; p5[1] = 24; p5[3] = 1; p5[7] = 1; p5[9] = 63; p5[14] = 127; p5[15] = 100; p5[17] = 70; p5[18] = 30; p5[19] = 2; p5[40] = 60; p5[45] = 64; p5[47] = 40; p5[48] = 127; p5[50] = 60; p5[51] = 1;
    write (p5, 65, "Fifth Brass", 20);
    const auto both = [&] { auto d = prophet (p5, 0); write (p5, 65, "Fifth Brass", 20); const auto e = prophet (p5, 1); d.insert (d.end(), e.begin(), e.end()); return d; }();
    {
        const auto first = lib.importPresets (K::prophet5, { save ("Test Brass.syx", block (both)) });
        check (first >= 0 && lib.entries()[(size_t) first].name == "Fifth Brass" && lib.entries()[(size_t) first].category == "Test Brass" && lib.entries()[(size_t) first].instrument == PatchLibrary::polyName, "imports Prophet-5 programs");
        check (lib.indexOf ("Fifth Brass (2)", "Test Brass") == first + 1, "two of one name are told apart");
        auto& m = c.vintagePoly();
        check (lib.load (first, c) && &c.instrument() == &m && std::round (m.param ("aTune").natural()) == -5.0f + (m.param ("aOctave").choiceIndex() == 3 ? 0.0f : 12.0f)
               && m.param ("bOctave").choiceIndex() == 1 && m.param ("bPulse").isOn() && ! m.param ("bSaw").isOn() && m.param ("keyTrack").choiceIndex() == 2, "its oscillators are where they were");
        const auto r = render (c, 0.5, 1.0);
        check (r.finite && r.rms > 0.02f && r.peak < 1.3f, "and it plays");
        check (lib.importPresets (K::prophet5, { save ("Test Brass.mid", block (midiFile ({ prophet (p5, 0), prophet (p5, 1) }))) }) == first, "the same from a MIDI file is the same bank");

        // A bank can be deleted from the list, and nothing else goes with it
        const auto doomed = lib.importPresets (K::prophet5, { save ("To Delete.syx", block (both)) });
        check (doomed >= 0 && lib.entries()[(size_t) doomed].category == "To Delete", "another bank, of the same sounds");
        const auto file = lib.bankFile ("To Delete");
        check (file.existsAsFile() && lib.bankFile (PatchLibrary::userCategory) == juce::File(), "an imported bank knows its file");
        check (lib.removeBank ("To Delete") && ! file.exists() && lib.indexOf ("Fifth Brass", "To Delete") < 0 && lib.indexOf ("Fifth Brass", "Test Brass") >= 0,
               "an imported bank can be deleted, and only it goes");
        check (! lib.removeBank ("Patch Synth leads") && lib.indexOf ("Vibrato Lead", "Patch Synth leads") >= 0, "factory sounds can't be");
    }

    // Nord Lead: oscillator 2 synced and swept by the mod envelope, the cutoff moved by how hard a key is struck
    Data n2 (66, 0);
    n2[0] = 67; n2[1] = 64; n2[2] = 127; n2[3] = 60; n2[4] = 40; n2[14] = 127; n2[17] = 90; n2[19] = 70; n2[20] = 90; n2[50] = 1; n2[51] = 1; n2[52] = 1; n2[53] = 1; n2[54] = 1; n2[58] = 2; n2[64] = 1; n2[65] = 8;
    n2[25 + 3] = 40; n2[25 + 4] = (juce::uint8) -20;
    {
        Data perf;
        for (int slot = 0; slot < 4; ++slot) perf.insert (perf.end(), n2.begin(), n2.end());
        perf.resize (354, 0);
        perf[324] = 1; perf[326] = 1;
        auto all = nord (n2, 1, 0);
        for (const auto& d : { nord (n2, 2, 41), nord (Data (8 * 66, 1), 0x10, 0), nord (perf, 0x1f, 12) }) all.insert (all.end(), d.begin(), d.end());
        const auto first = lib.importPresets (K::nordLead, { save ("Test Leads.syx", block (all)) });
        juce::StringArray names;
        for (const auto& e : lib.entries()) if (e.category == "Test Leads") names.add (e.name);
        check (first >= 0 && names.joinIntoString ("|") == "Performance B2 a|Performance B2 c|Program 01|Program 2-42", "imports Nord Lead programs and the used slots of performances, not drums: " + names.joinIntoString ("|"));
        auto& m = c.morphLead();
        check (lib.load (lib.indexOf ("Program 01", "Test Leads"), c) && &c.instrument() == &m && m.param ("sync").isOn() && std::round (m.param ("semi2").natural()) == 7.0f && std::round (m.param ("transpose").natural()) == -12.0f && m.param ("modAmount").natural() > 50.0f, "sync, tuning and octave come across");
        check (m.param ("morphFrom").choiceIndex() == 1 && m.param ("morphCutoff").natural() > 50.0f && m.param ("morphResonance").natural() < -10.0f, "and what velocity does");
        const auto r = render (c, 0.5, 1.0);
        check (r.finite && r.rms > 0.02f && r.peak < 1.3f, "and it plays");
    }

    // Nord Lead 3: a synced pulse an octave up, a 24 dB low-pass with its envelope turned down, the wheel opening it
    {
        enum { osc2Coarse = 1, oscMix = 4, oscMod = 5, ampSustain = 12, level = 14, filtAmount = 22, freq1 = 23, resonance = 24,
               osc1Wave = 50, osc2Wave = 52, osc2Sync = 53, oscModType = 56, filt1Type = 76, filt1Slope = 77, filtInvert = 80, mono = 94, unison = 97, octave = 98, transpose = 47 };
        const std::vector<std::pair<int, int>> sound { { osc2Coarse, 76 }, { oscMix, 64 }, { oscMod, 90 }, { ampSustain, 127 }, { level, 100 }, { filtAmount, 80 },
                                                       { freq1, 70 }, { resonance, 50 }, { osc1Wave, 1 }, { osc2Wave, 0 }, { osc2Sync, 1 }, { oscModType, 3 },
                                                       { filt1Type, 0 }, { filt1Slope, 0 }, { filtInvert, 1 }, { mono, 1 }, { unison, 1 }, { octave, 3 }, { transpose, 48 } };
        const std::vector<std::array<int, 3>> wheel { { 0, 22, 40 }, { 0, 24, -20 } }; // the wheel: cutoff up, resonance down
        auto all = nord3 (sound, wheel, "Sync Lead 3", false);
        const auto other = nord3 (sound, wheel, "Grouped Lead", true);
        all.insert (all.end(), other.begin(), other.end());
        const auto first = lib.importPresets (K::nordLead3, { save ("NL3 Leads.syx", block (all)) });
        check (first >= 0 && lib.entries()[(size_t) first].name == "Sync Lead 3" && lib.indexOf ("Grouped Lead", "NL3 Leads") >= 0
                   && lib.entries()[(size_t) first].instrument == PatchLibrary::morphName, "imports Nord Lead 3 programs, packed either way");
        auto& m = c.morphLead();
        for (const auto* name : { "Sync Lead 3", "Grouped Lead" })
        {
            check (lib.load (lib.indexOf (name, "NL3 Leads"), c) && &c.instrument() == &m, juce::String ("loads ") + name);
            check (m.param ("wave1").choiceIndex() == 1 && m.param ("wave2").choiceIndex() == 0 && m.param ("sync").isOn() && std::round (m.param ("semi2").natural()) == 12.0f,
                   "its oscillators come across");
            check (m.param ("fm").get() > 0.6f && m.param ("filterType").choiceIndex() == 1 && m.param ("filterEnv").natural() < -50.0f && m.param ("mode").choiceIndex() == 1
                       && m.param ("unison").isOn() && m.param ("transpose").natural() == 12.0f, "and its FM, filter (turned down), voices and octave"); 
            check (m.param ("morphFrom").choiceIndex() == 0 && m.param ("morphCutoff").natural() > 5.0f && m.param ("morphResonance").natural() < -5.0f, "and what the wheel does");
            const auto r = render (c, 0.5, 1.0);
            check (r.finite && r.rms > 0.01f && r.peak < 1.5f, "and it plays: " + juce::String (r.rms));
        }
    }

    // Nord Lead 4: a saw and a narrow pulse an octave up, FM, a high-pass turned down, the LFO on oscillator 2, in a
    // bundle in a bank's zip, and a program alone
    {
        const std::vector<std::array<int, 3>> sound { { 304, 3, 1 }, { 318, 3, 4 }, { 321, 7, 72 }, { 335, 3, 2 }, { 338, 7, 100 }, { 409, 3, 4 }, { 423, 7, 80 },
                                                      { 430, 7, 40 }, { 437, 7, 30 }, { 412, 2, 3 }, { 211, 1, 1 }, { 451, 2, 2 }, { 208, 3, 3 }, { 526, 4, 8 },
                                                      { 366, 7, 127 }, { 444, 7, 100 }, { 225, 3, 3 }, { 237, 7, 90 }, { 222, 3, 5 }, { 299, 3, 4 }, { 292, 7, 84 },
                                                      { 328, 7, 60 }, { 237 - 7, 7, 50 } };
        const auto program = block (nl4 (sound));
        const auto bundle = zip ({ { "Program/Bank 1/Sync    Lead   NL.nl4s", program }, { "Program/Bank 1/readme.xml", text ("<x/>") } });
        const auto first = lib.importPresets (K::nordLead4, { save ("NL4 Banks.zip", zip ({ { "Leads/Leads.nl4sbundle", bundle } })) });
        check (first >= 0 && lib.entries()[(size_t) first].name == "Sync Lead NL" && lib.entries()[(size_t) first].instrument == PatchLibrary::morphName
                   && lib.indexOf ("Sync Lead NL", "Leads Bank 1") >= 0, "imports Nord Lead 4 programs from a bundle in a zip, named for it and its bank");
        check (lib.importPresets (K::nordLead4, { save ("Alone.nl4s", program) }) >= 0 && lib.indexOf ("Alone", "Alone") >= 0, "and a program alone");
        auto& m = c.morphLead();
        check (lib.load (lib.indexOf ("Sync Lead NL", "Leads Bank 1"), c) && &c.instrument() == &m, "loads it");
        check (m.param ("wave1").choiceIndex() == 0 && m.param ("wave2").choiceIndex() == 1 && m.param ("pulseWidth").get() > 0.8f && std::round (m.param ("semi2").natural()) == 12.0f
                   && m.param ("fm").get() > 0.5f && ! m.param ("sync").isOn(), "its oscillators and FM come across");
        check (m.param ("filterType").choiceIndex() == 2 && std::abs (m.param ("filterEnv").natural() + 75.0f) < 1.0f && m.param ("keyTrack").choiceIndex() == 3
                   && m.param ("mode").choiceIndex() == 1 && m.param ("unison").isOn() && m.param ("transpose").natural() == 12.0f && m.param ("bendRange").natural() == 12.0f,
               "and its filter, voices, octave and bend");
        check (m.param ("lfoTo").choiceIndex() == 1 && m.param ("lfoShape").choiceIndex() == 0 && m.param ("lfoAmount").get() > 0.1f
                   && m.param ("modTo").choiceIndex() == 0 && m.param ("modAmount").natural() > 50.0f, "and its LFO and mod envelope");
        const auto r = render (c, 0.5, 1.0);
        check (r.finite && r.rms > 0.01f && r.peak < 1.5f, "and it plays: " + juce::String (r.rms));
        check (lib.importPresets (K::nordLead4, { save ("Other.nl4s", block ([&] { auto d = nl4 (sound); d[9] = 'x'; return d; }())) }) < 0
                   && lib.importPresets (K::nordLead4, { save ("Short.nl4s", block ([&] { auto d = nl4 (sound); d.resize (300); return d; }())) }) < 0,
               "a file of another kind or size is turned away");

        // Its morphs: 19 bits each, after how many there are. The wheel opens the filter and brings the LFO in; touch shortens the attack
        auto morphing = sound;
        auto morph = [&morphing, count = 0] (int knob, int from, int by) mutable
        {
            const auto first = 603 + 19 * count++;
            morphing.insert (morphing.end(), { { 596, 7, count }, { first, 7, knob }, { first + 7, 4, from }, { first + 11, 8, by & 255 } });
        };
        morphing.insert (morphing.end(), { { 409, 3, 1 }, { 423, 7, 10 }, { 437, 7, 60 }, { 237, 7, 60 }, { 352, 7, 50 } });
        morph (9, 0, 40); morph (36, 1, -40); morph (50, 0, 60); morph (50, 3, 90);
        check (lib.importPresets (K::nordLead4, { save ("Morphing.nl4s", block (nl4 (morphing))) }) >= 0 && lib.load (lib.indexOf ("Morphing", "Morphing"), c), "a program with morphs");
        check (m.param ("morphFrom").choiceIndex() == 0 && std::abs (m.param ("morphCutoff").natural() - 94.5f) < 2.0f && m.param ("morphLfoAmount").natural() > 30.0f
                   && m.param ("lfoAmount").get() < 0.01f && m.param ("lfoTo").choiceIndex() == 1, "brings what the wheel does, also from nothing");
        check (m.param ("morphAttack").natural() == 0.0f && m.param ("loudAttack").natural() < 5.0f, "with touch as it is for a key struck well");
        const auto shut = render (c, 0.5, 1.0).rms;
        check (m.param ("cutoff").natural() < 40.0f && shut < 0.05f, "a filter nearly shut, as it is until then: " + juce::String (shut));

        {
            // Its impulse buttons: the first opens the filter to 100, the first two together do that to the resonance as well
            auto pressed = sound;
            pressed.insert (pressed.end(), { { 409, 3, 1 }, { 437, 7, 60 }, { 423, 7, 10 }, { 596, 7, 2 }, { 603, 7, 50 }, { 610, 4, 2 }, { 614, 8, 100 }, { 622, 7, 50 }, { 629, 4, 5 }, { 633, 8, 127 } });
            // Its arpeggiator, down over two octaves, and its effects: crush, a delay and a hall
            pressed.insert (pressed.end(), { { 502, 1, 1 }, { 504, 2, 1 }, { 506, 3, 1 }, { 511, 7, 80 }, { 2290, 1, 1 }, { 2292, 3, 2 }, { 2295, 7, 64 },
                                             { 2256, 1, 1 }, { 2271, 7, 50 }, { 2278, 2, 1 }, { 2317, 7, 60 }, { 2302, 1, 1 }, { 2281, 2, 3 }, { 2283, 7, 90 }, { 2303, 7, 64 } });
            check (lib.importPresets (K::nordLead4, { save ("Pressed.nl4s", block (nl4 (pressed))) }) >= 0 && lib.load (lib.indexOf ("Pressed", "Pressed"), c), "a program with impulses, an arpeggiator and effects");
            const auto shut = m.param ("cutoff").natural();
            check (shut < 40.0f && m.param ("impulse").choiceIndex() == 0, "starts with none of the impulse buttons down");
            const auto quiet = render (c, 0.4, 0.5).rms;
            m.param ("impulse").set (1.0f / 7.0f);
            const auto open = render (c, 0.4, 0.5).rms;
            check (m.param ("impulse").choiceIndex() == 1 && m.impulseValue (0, m.param ("cutoff")) > m.param ("cutoff").get() - 0.01f && open > 2.0f * quiet, "the first opens its filter: " + juce::String (quiet) + ", " + juce::String (open));
            check (m.impulseValue (3, m.param ("cutoff")) > m.impulseValue (0, m.param ("cutoff")) && m.impulseValue (1, m.param ("cutoff")) < 0.0f, "and two at once have a place of their own: " + juce::String (m.impulseValue (0, m.param ("cutoff"))) + ", " + juce::String (m.impulseValue (1, m.param ("cutoff"))) + ", " + juce::String (m.impulseValue (3, m.param ("cutoff"))));
            m.param ("impulse").set (0.0f);
            render (c, 0.1, 0.1);
            check (std::abs (m.param ("cutoff").natural() - shut) < 1.0f, "and let go it is as it was: " + juce::String (m.param ("cutoff").natural()));
            auto* arp = c.arpeggiator();
            check (arp->enabled && arp->param ("mode").choiceIndex() == 1 && arp->param ("octaves").choiceIndex() == 1, "its arpeggiator is switched on, as it was");
            std::vector<juce::String> ids;
            for (int i = 0; i < c.numEffects(); ++i) ids.push_back (c.effectAt (i).info.id);
            check (ids == std::vector<juce::String> { "drive", "delay", "reverb", "limiter" }, "and its effects are there, before the limiter");
            check (lib.load (lib.indexOf ("Alone", "Alone"), c) && ! c.arpeggiator()->enabled, "a program that was made without the arpeggiator switches it off again");
        }

        auto byTouch = sound;
        byTouch.insert (byTouch.end(), { { 423, 7, 10 }, { 596, 7, 1 }, { 603, 7, 50 }, { 610, 4, 1 }, { 614, 8, 60 } });
        check (lib.importPresets (K::nordLead4, { save ("Touchy.nl4s", block (nl4 (byTouch))) }) >= 0 && lib.load (lib.indexOf ("Touchy", "Touchy"), c)
                   && m.param ("morphFrom").choiceIndex() == 1 && m.param ("morphCutoff").natural() > 90.0f && m.param ("cutoff").natural() < 40.0f, "touch moves it where the wheel doesn't");

        // A performance: four programs in one file, here with the first, third and fourth on, split at middle C
        auto four = Data (1295, 0);
        const char* head = "CBIN\x02\0\0\0nl4p";
        std::copy (head, head + 12, four.begin());
        for (int i = 0; i < 4; ++i)
        {
            auto one = sound;
            one.push_back ({ 321, 7, 60 + i });
            const auto p = nl4 (one);
            std::copy (p.begin() + 20, p.begin() + 335, four.begin() + 27 + 315 * i);
        }
        const auto setBits = [&four] (int bit, int bits, int value)
        {
            for (int i = 0; i < bits; ++i)
            {
                auto& b = four[(size_t) ((bit + i) / 8)];
                const auto mask = 0x80 >> ((bit + i) % 8);
                b = (juce::uint8) (((value >> (bits - 1 - i)) & 1) != 0 ? b | mask : b & ~mask);
            }
        };
        setBits (210, 4, 0b1101); setBits (223, 1, 1); setBits (224, 7, 60);
        const auto at = lib.importPresets (K::nordLead4Set, { save ("Sets.zip", zip ({ { "Sets.nl4pbundle", zip ({ { "Performance/Bank A/Two   Hands.nl4p", block (four) } }) } })) });
        check (at >= 0 && lib.entries()[(size_t) at].isKeysplit && lib.entries()[(size_t) at].name == "Two Hands" && ! lib.load (at, c), "imports a Nord Lead 4 performance, as a keysplit");
        Keysplit k;
        k.prepare (48000, 256);
        k.parts().front()->chain.addEffect ("wah", 0);
        k.addPart(); k.addPart(); k.addPart(); k.addPart();
        check (lib.load (at, k) && k.parts().size() == 3, "it has a part for each program that sounds");
        if (k.parts().size() == 3)
        {
            const auto& p = k.parts();
            check (p[0]->lowKey() == 0 && p[0]->highKey() == 59 && p[1]->lowKey() == 60 && p[1]->highKey() == 127 && p[2]->lowKey() == 60, "the first two to the left of the split");
            check (std::round (p[0]->chain.morphLead().param ("semi2").natural()) == 0.0f && std::round (p[1]->chain.morphLead().param ("semi2").natural()) == 2.0f
                       && std::round (p[2]->chain.morphLead().param ("semi2").natural()) == 3.0f && &p[2]->chain.instrument() == &p[2]->chain.morphLead(), "each with its own program");
            check (p[0]->chain.numEffects() == 0 || p[0]->chain.effectAt (0).info.id != "wah", "and nothing of what was there");
            check (! p[0]->isEdited() && p[0]->soundName == "Two Hands A", "named for it");
        }
        setBits (210, 4, 0);
        check (preset::read (K::nordLead4Set, "x.nl4p", block (four)).empty() && preset::read (K::nordLead4, "x.nl4p", block (four)).empty(), "one with nothing on is turned away");
        for (int t = 0; t < 60; ++t)
        {
            juce::Random any (t);
            for (size_t i = 20; i < four.size(); ++i) four[i] = (juce::uint8) any.nextInt (256);
            four[26] |= 0x04;
            for (const auto& b : preset::read (K::nordLead4Set, "x.nl4p", block (four)))
                for (const auto& s : b.sounds)
                    for (const auto& place : preset::partsOf (K::nordLead4Set, s.data))
                        check (fits (m, place.settings) && place.low >= 0 && place.low <= place.high && place.high <= 127, "whatever a performance holds, it can be played");
        }
        check (preset::partsOf (K::nordLead4Set, block (Data (100, 1))).empty(), "and a short one is not read");
    }

    // Minimoog Voyager: two oscillators an octave apart, synced, two low-pass filters, vibrato on the wheel
    {
        std::array<juce::uint8, 128> u {};
        const auto word = [&u] (int at, int value) { u[(size_t) at] = (juce::uint8) (value & 255); u[(size_t) at + 1] = (juce::uint8) (value >> 8); };
        for (int at = 18; at < 76; at += 2) word (at, 32768);
        word (30, 65520); word (40, 65520); word (42, 32768); word (48, 32768); word (50, 16384); word (22, 16384); word (24, 65520);
        word (70, 65520); word (66, 0);
        u[76] = 0xff;                   // the wheel: triangle to pitch
        u[77] = (2 << 2) | (4 << 5);    // the pedal: noise to the filter
        u[78] = (5 << 2) | (6 << 5);    // oscillator 1 at 8', 2 at 16'
        u[79] = 5 | 0x10 | 0x20 | 0x40 | 0x80; // 3 at 8', sync on, FM off, following the keys, not slow
        u[80] = 1 | 8 | 16 | 32 | 64;   // oscillators 1 and 2 on, 3 and noise off, two low-pass filters
        u[81] = 2;                      // glide on, release off
        u[83] = 0x30;                   // 24 dB
        u[108] = 2;                     // the last key played wins
        const juce::String name ("Test  Lead");
        for (int i = 0; i < 24; ++i) u[(size_t) (84 + i)] = (juce::uint8) (i < name.length() ? name[i] : ' ');
        auto other = u;
        other[84] = 'B';
        std::vector<std::array<juce::uint8, 128>> bank (128, u);
        bank[5] = other;
        const auto first = lib.importPresets (K::voyager, { save ("Voyager.syx", block (voyager ({ u }, false))) });
        check (first >= 0 && lib.entries()[(size_t) first].name == "Test Lead" && lib.entries()[(size_t) first].instrument == PatchLibrary::ladderName,
               "imports a Minimoog Voyager preset into the 3-Osc Analog");
        const auto banked = lib.importPresets (K::voyager, { save ("Voyager Bank.syx", block (voyager (bank, true))) });
        check (banked >= 0 && lib.indexOf ("Best Lead", "Voyager Bank") >= 0, "and a bank of 128, each in its place");
        auto& m = c.ladder();
        check (lib.load (first, c) && &c.instrument() == &m, "loads it");
        check (m.param ("range1").choiceIndex() == 3 && m.param ("range2").choiceIndex() == 2 && m.param ("range3").choiceIndex() == 3
                   && m.param ("wave1").choiceIndex() == 6 && m.param ("sweep1").get() > 0.99f && m.param ("level3").get() == 0.0f, "its oscillators come across");
        check (m.param ("sync").isOn() && m.param ("fm").get() == 0.0f && m.param ("filterMode").choiceIndex() == 1 && m.param ("slope").choiceIndex() == 0
                   && std::abs (m.param ("cutoff").natural() - 632.0f) < 20.0f, "with sync and two filters");
        check (m.param ("glide").natural() > 2.0f && m.param ("loudRelease").natural() < 10.5f && m.param ("priority").choiceIndex() == 0, "glide on, release off, the last key wins");
        check (m.param ("modSource").choiceIndex() == 0 && std::abs (m.param ("modPitch").get() - 0.25f) < 0.01f && m.param ("bus2Source").choiceIndex() == 3
                   && m.param ("bus2To").choiceIndex() == 3, "and both buses");
        const auto r = render (c, 0.5, 1.0);
        check (r.finite && r.rms > 0.01f && r.peak < 1.5f, "and it plays: " + juce::String (r.rms));
    }

    {
        // One whose filter sings by itself, with no oscillator on
        std::array<juce::uint8, 128> u {};
        const auto word = [&u] (int at, int value) { u[(size_t) at] = (juce::uint8) (value & 255); u[(size_t) at + 1] = (juce::uint8) (value >> 8); };
        for (int at = 18; at < 76; at += 2) word (at, 32768);
        word (48, 40000); word (50, 65520); word (52, 65520); word (24, 65520);
        word (40, 0); word (42, 0); word (44, 0); word (46, 0);
        u[79] = 0x40 | 0x80; u[80] = 32 | 64; u[83] = 0x30;
        const auto at = lib.importPresets (K::voyager, { save ("Singing.syx", block (voyager ({ u }, false))) });
        auto& m = c.ladder();
        check (at >= 0 && lib.load (at, c), "a Voyager preset without oscillators");
        check (m.param ("resonance").get() > 0.9f && m.param ("rings").isOn(), "has the filter ring as loud as a Voyager's: " + juce::String (m.param ("resonance").get()) + ", " + juce::String (m.param ("level1").get()) + ", " + juce::String (m.param ("level2").get()) + ", " + juce::String (m.param ("level3").get()));
        const auto sung = render (c, 0.5, 0.5).rms;
        m.param ("rings").set (0.0f);
        const auto before = render (c, 0.5, 0.5).rms;
        check (sung > 1.5f * before && sung > 0.02f, "which is heard: " + juce::String (before) + ", " + juce::String (sung));
        check (lib.load (lib.indexOf ("Test Lead", "Voyager"), c) && ! m.param ("rings").isOn(), "and one with them hasn't");
    }

    // FM8: B changes A, which is heard; a filter on Z; everything an octave down
    {
        const auto file = fm8();
        const auto at = lib.importPresets (K::fm8, { save ("Test Bell.nfm8", block (file)) });
        check (at >= 0 && lib.entries()[(size_t) at].name == "Test Bell" && lib.entries()[(size_t) at].instrument == PatchLibrary::fmMatrixName,
               "imports an FM8 sound into the FM Matrix");
        auto& m = c.fmMatrix();
        check (lib.load (at, c) && &c.instrument() == &m, "loads it");
        check (m.param ("op1coarse").choiceIndex() == 1 && m.param ("op2coarse").choiceIndex() == 2 && std::abs (m.param ("mod12").get() - 0.5f) < 0.01f
                   && m.param ("out1").get() > 0.99f && m.param ("out2").get() == 0.0f, "its operators, an octave down, through the filter operator to be heard");
        check (std::abs (m.param ("op1attack").natural() - 10.0f) < 1.0f && std::abs (m.param ("op1decay").natural() - 200.0f) < 5.0f
                   && std::abs (m.param ("op1sustain").get() - 0.5f) < 0.01f && std::abs (m.param ("op1release").natural() - 300.0f) < 5.0f, "its envelope");
        check (m.param ("filterType").choiceIndex() == 1, "and its filter");
        check (std::abs (m.param ("op1touch").get() - 0.5f) < 0.01f && m.param ("op2wave").choiceIndex() == 6 && m.param ("op1wave").choiceIndex() == 0
                   && m.param ("op2detune").natural() > 5.0f && m.param ("op1detune").natural() == 0.0f, "each operator's touch, wave and offset");
        const auto routeOf = [&m] (int from, int to)
        {
            for (int k = 1; k <= 6; ++k)
                if (m.param ("route" + juce::String (k) + "from").choiceIndex() == from && m.param ("route" + juce::String (k) + "to").choiceIndex() == to)
                    return m.param ("route" + juce::String (k) + "amount").natural();
            return 0.0f;
        };
        check (m.param ("op1pan").get() < 0.4f && std::abs (m.param ("op2pan").get() - 0.5f) < 0.01f, "each operator's place");
        check (std::abs (m.param ("op1keyScale").natural() - 60.0f) < 12.0f && m.param ("op2keyScale").natural() == 0.0f, "its key scaling: " + juce::String (m.param ("op1keyScale").natural()));
        check (m.param ("op2sustain").get() == 0.0f && m.param ("op2release").natural() > 1.5f, "an operator that isn't held, and a straighter envelope");
        {
            std::vector<juce::String> ids;
            for (int i = 0; i < c.numEffects(); ++i) ids.push_back (c.effectAt (i).info.id);
            check (ids == std::vector<juce::String> { "delay", "reverb", "limiter" }, "its effects take the place of those there were, before the limiter");
            check (ids.size() == 3 && std::abs (c.effectAt (0).param ("time").natural() - 375.0f) < 5.0f && std::abs (c.effectAt (1).param ("mix").get() - 0.3f) < 0.02f
                       && c.effectAt (1).param ("size").get() > 0.75f && c.effectAt (0).enabled && c.effectAt (1).enabled, "set as they were");
            check (lib.load (at, c) && c.numEffects() == 3, "and loading it again adds no more");
        }
        check (std::abs (routeOf (3, 0) - 50.0f) < 0.5f && std::abs (m.param ("modDecay").natural() - 80.0f) < 2.0f && m.param ("modSustain").get() < 0.01f,
               "the pitch envelope, through the mod envelope");
        check (std::abs (routeOf (1, 1) + 40.0f) < 0.5f && std::abs (routeOf (2, 0) - 5.0f) < 0.5f, "what the LFOs change");
        check (std::abs (m.param ("lfo1rate").natural() - 0.05f * std::sqrt (600.0f)) < 0.05f && m.param ("lfo2follow").choiceIndex() == 3, "and the LFOs");
        {
            // A sound kept before these were read: a shorter record, which still loads, without them
            const auto banks = preset::read (K::fm8, "x", block (file));
            auto older = banks.at (0).sounds.at (0).data;
            older.setSize (older.getSize() - 3 * sizeof (float));
            check (preset::effectsOf (K::fm8, older) && preset::settingsOf (K::fm8, older).size() == preset::settingsOf (K::fm8, banks.at (0).sounds.at (0).data).size(), "a sound kept before its noise was read still loads, with its effects");
            older.setSize (older.getSize() - (6 * 7 + 1 + 87) * sizeof (float));
            check (! preset::settingsOf (K::fm8, older).empty() && ! preset::effectsOf (K::fm8, older), "a sound kept before its effects were read still loads");
            older.setSize (older.getSize() - (6 * 5 + 11) * sizeof (float));
            const auto was = preset::settingsOf (K::fm8, older);
            check (! was.empty() && std::none_of (was.begin(), was.end(), [] (const auto& v) { const juce::String id (v.first); return id.startsWith ("route") || id.endsWith ("touch"); }),
                   "a sound kept before still loads");
        }
        const auto r = render (c, 0.5, 1.0);
        check (r.finite && r.rms > 0.005f && r.peak < 1.5f, "and it plays: " + juce::String (r.rms));
        check (m.param ("noise").get() == 0.0f, "a sound without noise has none");
        const auto noisy = lib.importPresets (K::fm8, { save ("Windy.nfm8", block (fm8 (true))) });
        check (noisy >= 0 && lib.load (noisy, c) && m.param ("noise").get() > 0.2f && m.param ("noiseTo1").get() > 0.3f && m.param ("noiseTo2").get() == 0.0f
                   && std::abs (m.param ("noiseCutoff").natural() - 775.0f) < 60.0f && m.param ("noiseResonance").get() > 0.1f, "operator X's noise comes across: " + juce::String (m.param ("noise").get()));
        check (lib.importPresets (K::fm8, { save ("Not FM8.nfm8", block (Data (3000, 7))) }) < 0, "a file that is not one is turned away");
    }

    // Virus
    Data v (256, 0);
    for (auto i : { 20, 25, 33, 36, 46, 48, 74, 75, 76, 77, 86, 87, 88, 89, 90, 93, 29, 30 }) v[(size_t) i] = 64;
    v[17] = v[22] = 64; v[26] = 20; v[40] = 90; v[44] = 30; v[55] = 60; v[56] = 60; v[61] = 127; v[63] = 50; v[91] = 100; v[67] = 60; v[68] = 1; v[88] = 90; v[89] = 90; v[112] = 2; v[113] = 60;
    for (size_t i : { 26, 47, 48, 49, 50, 54, 60, 66, 69, 71, 74, 76, 78, 105, 108, 111 }) v[128 + i] = 64;
    v[128 + 32] = 1; v[128 + 30] = 1; v[128 + 26] = 76; v[128 + 64] = 3; v[128 + 65] = 24; v[128 + 66] = 100;
    write (v, 240, "Big Pad", 10);
    {
        const auto first = lib.importPresets (K::virus, { save ("Trance.mid", block (midiFile ({ virus (v, 0), virus (v, 1) }))) });
        auto& m = c.hyperSynth();
        check (first >= 0 && lib.entries()[(size_t) first].name == "Big Pad" && lib.load (first, c) && &c.instrument() == &m, "imports Virus sounds from a MIDI file");
        check (m.param ("bendRange").natural() == 12.0f && m.param ("osc1Model").choiceIndex() == 0 && m.param ("reverbMix").get() > 0.2f, "its settings come across");
        std::set<juce::String> routes;
        for (int i = 1; i <= 6; ++i)
            if (const auto id = "route" + juce::String (i); std::abs (m.param (id + "Amount").natural()) > 1.0f) routes.insert (m.param (id + "From").spec.toText (m.param (id + "From").get()) + " to " + m.param (id + "To").spec.toText (m.param (id + "To").get()));
        check (routes.size() == 2 && routes.count ("LFO 2 to Both cutoffs") == 1 && routes.count ("Mod wheel to Both cutoffs") == 1, "and what moves what");
        const auto r = render (c, 0.5, 1.0);
        check (r.finite && r.rms > 0.02f && r.peak < 1.3f, "and it plays");
    }
    {
        // What only the TI has stays as it was in the earlier models' sounds
        auto& m = c.hyperSynth();
        check (lib.load (lib.indexOf ("Big Pad", "Trance"), c) && ! m.param ("sync").isOn() && m.param ("osc3Wave").choiceIndex() == 0 && m.param ("drive").get() == 0.0f
               && m.param ("eqLow").natural() == 0.0f && m.param ("route7From").choiceIndex() == 0, "an earlier model's sound leaves the TI's settings alone");

        // A Virus C's: a third oscillator, and sustains that fall or rise
        {
            Data cee = v;
            cee[128 + 41] = 3; cee[128 + 42] = 100; cee[128 + 43] = 76; // a pulse, an octave up
            cee[62] = 20; cee[57] = 110;                                // the level falls, the filter's rises
            write (cee, 240, "Virus C Pad", 10);
            const auto at = lib.importPresets (K::virus, { save ("VirusC.mid", block (midiFile ({ virus (cee, 0) }))) });
            check (at >= 0 && lib.load (at, c) && m.param ("osc3Wave").choiceIndex() == 2 && std::round (m.param ("osc3Semi").natural()) == 12.0f
                       && m.param ("osc3Level").get() > 0.3f, "a Virus C's third oscillator comes across");
            check (m.param ("loudSlope").natural() < -20.0f && m.param ("filterSlope").natural() > 20.0f, "and its sustain slopes");
            check (lib.load (lib.indexOf ("Big Pad", "Trance"), c) && m.param ("loudSlope").natural() == 0.0f && m.param ("filterSlope").natural() == 0.0f,
                   "a sound from before them stays level");
        }

        // A Virus TI's: its pages 6E and 6F follow A and B, after a checksum of their own
        Data t = v;
        t.resize (512, 0);
        auto* x = t.data() + 256; // page 6E
        x[30] = 1; t[17] = 127; t[18] = 80;                 // oscillator 1 a HyperSaw of nine
        x[35] = 2; t[24] = 62; t[22] = 100;                           // oscillator 2 a wavetable, "Fourmant"
        t[28] = 1;                                                    // in sync
        t[128 + 41] = 4; t[128 + 42] = 100; t[128 + 43] = 52;         // a third oscillator: a sine, an octave down
        t[256 + 128 + 120] = 7;                                       // eight voices to a key
        t[51] = 5; t[49] = 6;                                         // a ladder of two poles, and a wave shaper
        t[62] = 20;                                                   // the sustain falls
        t[128 + 100] = 3; t[128 + 101] = 100;                         // distortion
        t[128 + 95] = 96;                                             // the EQ's low lifted 8 dB
        x[1] = 1; x[2] = 80; x[4] = 90;                               // reverb
        x[90] = 25; x[91] = 127;                                      // the wheel's slot also moves cutoff 2
        write (t, 240, "TI Lead", 10);
        const auto dumpOf = [] (const Data& sound)
        {
            Data d { 0xf0, 0x00, 0x20, 0x33, 0x01, 0x10, 0x10, 0x01, 0x05 };
            d.insert (d.end(), sound.begin(), sound.begin() + 256);
            d.push_back (0x11);
            d.insert (d.end(), sound.begin() + 256, sound.end());
            d.push_back (0x22);
            d.push_back (0xf7);
            return d;
        };
        const auto dump = dumpOf (t);
        const auto first = lib.importPresets (K::virus, { save ("TI.syx", block (dump)) });
        check (first >= 0 && lib.entries()[(size_t) first].name == "TI Lead" && lib.load (first, c) && &c.instrument() == &m, "imports Virus TI sounds");
        check (m.param ("osc1Model").choiceIndex() == 1 && m.param ("osc1Saws").choiceIndex() == 3 && m.param ("osc2Model").choiceIndex() == 2 && m.param ("osc2Table").choiceIndex() == 1
               && m.param ("sync").isOn() && m.param ("osc3Wave").choiceIndex() == 3 && std::round (m.param ("osc3Semi").natural()) == -12.0f, "its oscillators come across");
        check (m.param ("unison").choiceIndex() == 7 && m.param ("type1").choiceIndex() == 6 && m.param ("satType").choiceIndex() == 2 && m.param ("loudSlope").natural() < -20.0f
               && m.param ("drive").get() > 0.5f && std::abs (m.param ("eqLow").natural() - 8.0f) < 0.3f && m.param ("reverbMix").get() > 0.3f, "and the rest of what only it has");
        auto cutoff2 = false;
        for (int i = 1; i <= 12; ++i)
            if (const auto id = "route" + juce::String (i); m.param (id + "From").choiceIndex() == 6 && m.param (id + "To").choiceIndex() == 8 && m.param (id + "Amount").natural() > 50.0f) cutoff2 = true;
        check (cutoff2, "and its matrix's further targets");
        const auto r = render (c, 0.5, 1.0);
        check (r.finite && r.rms > 0.02f && r.peak < 1.3f, "and it plays");

        // What moves how much something else moves, an LFO that only goes up, an arpeggiator with the player's own rhythm, and fewer bits
        Data u = t;
        u[128 + 79] = 73; u[128 + 80] = 100;                          // LFO 1 to the place in oscillator 1's wavetable
        u[128 + 64] = 3; u[128 + 65] = 100; u[128 + 66] = 90;         // the wheel brings LFO 1's target in
        x = u.data() + 256;
        x[90] = 0; x[91] = 64;
        u[128 + 67] = 30; u[128 + 68] = 33; u[128 + 69] = 100;        // LFO 2, upwards, to the filter envelope's attack
        u[128 + 100] = 8; u[128 + 101] = 127;
        u[128 + 15] = 2; u[128 + 2] = 0; u[128 + 3] = 1; u[128 + 17] = 4; u[128 + 5] = 64; u[128 + 6] = 0;
        x[127] = 2;                                                   // three steps: one held on, a rest, a soft one
        auto* steps = x + 128;
        steps[0] = 127; steps[1] = 100; steps[2] = 1; steps[3] = 60; steps[4] = 100; steps[5] = 0; steps[6] = 60; steps[7] = 40; steps[8] = 1;
        write (u, 240, "TI Runs", 10);
        const auto next = lib.importPresets (K::virus, { save ("TI2.syx", block (dumpOf (u))) });
        check (next >= 0 && lib.load (next, c), "imports another");
        const auto hasRoute = [&] (int from, int via, int to)
        {
            for (int i = 1; i <= 18; ++i)
                if (const auto id = "route" + juce::String (i); m.param (id + "From").choiceIndex() == from && m.param (id + "Via").choiceIndex() == via && m.param (id + "To").choiceIndex() == to
                                                                 && std::abs (m.param (id + "Amount").natural()) > 20.0f) return true;
            return false;
        };
        check (hasRoute (1, 0, 3) && hasRoute (1, 6, 3) && hasRoute (15, 0, 26), "LFO 1's own target, the wheel bringing it in, and an LFO that only goes up");
        check (m.param ("driveType").choiceIndex() == 4 && m.param ("drive").get() == 1.0f, "fewer bits stay fewer bits");
        auto& arp = *c.arpeggiator();
        check (arp.enabled && arp.param ("mode").text() == "Down" && arp.param ("octaves").choiceIndex() == 1 && arp.param ("rhythm").isOn() && arp.patternLength() == 3, "its arpeggiator comes with it");
        check (arp.getStep (0).notes != 0 && arp.getStep (0).tie && arp.getStep (1).notes == 0 && arp.getStep (2).notes != 0 && ! arp.getStep (2).tie && arp.getStep (2).loudness == 40, "and the rhythm made for it");
        u[128 + 2] = 5;                                               // one of its ready-made patterns, which isn't in the sound
        write (u, 240, "TI Even", 10);
        const auto even = lib.importPresets (K::virus, { save ("TI3.syx", block (dumpOf (u))) });
        check (even >= 0 && lib.load (even, c) && arp.enabled && ! arp.param ("rhythm").isOn(), "one of its own patterns is played evenly");
        check (lib.load (first, c) && ! arp.enabled && arp.isUntouched(), "and a sound without one leaves nothing of it");
    }

    // Synth1: a folder of small text files, in a zip
    const juce::String sy1 = "Fat Saw\r\ncolor=red\r\nver=112\r\n0,1\r\n1,2\r\n2,76\r\n3,64\r\n5,64\r\n9,-12\r\n14,1\r\n19,80\r\n20,30\r\n27,127\r\n45,0\r\n57,1\r\n41,2\r\n42,1\r\n43,72\r\n44,5\r\n58,0\r\n";
    {
        const auto bank = save ("bank.zip", zip ({ { "My Bank/001.sy1", text (sy1) }, { "My Bank/002.sy1", text (sy1.replace ("Fat Saw", "Thin Saw")) }, { "readme.txt", text ("hello") },
                                                  { "More/inner.zip", zip ({ { "001.sy1", text (sy1) } }) }, { "__MACOSX/My Bank/001.sy1", text (sy1) } }));
        const auto first = lib.importPresets (K::synth1, { bank });
        check (first >= 0 && lib.indexOf ("Thin Saw", "My Bank") >= 0 && lib.indexOf ("Fat Saw", "My Bank") >= 0 && lib.indexOf ("Fat Saw", "inner") >= 0, "imports zips of Synth1 presets, a bank to a folder");
        auto& m = c.morphLead();
        check (lib.load (lib.indexOf ("Fat Saw", "My Bank"), c) && std::round (m.param ("transpose").natural()) == -12.0f && m.param ("wave2").choiceIndex() == 1 && std::round (m.param ("semi2").natural()) == 11.0f && m.param ("vibrato").natural() > 0.0f && m.param ("lfoAmount").natural() == 0.0f, "its settings come across");
        const auto r = render (c, 0.5, 1.0);
        check (r.finite && r.rms > 0.02f && r.peak < 1.3f, "and it plays");

        // Versions before 109 meant other times by the same numbers
        const auto now = preset::read (K::synth1, "a.sy1", text (sy1 + "26,64\r\n")), then = preset::read (K::synth1, "a.sy1", text (sy1.replace ("ver=112", "ver=105") + "26,64\r\n"));
        check (now.size() == 1 && then.size() == 1 && now[0].sounds[0].data != then[0].sounds[0].data, "older versions are read as they were meant");
        check (preset::read (K::synth1, "a.sy1", text ("just\r\nsome, words\r\nhere")).empty(), "other text is not a preset");
    }

    {
        {
            // A Micron program: a hard synced pulse, a filter that its envelope closes, and the wheel on the pitch
            Data p (315, 0);
            const char title[] = "Sync Test";
            std::copy (title, title + 9, p.begin());
            const auto put = [&p] (int at, int count, int value) { for (int b = 0; b < count; ++b) { auto& x = p[(size_t) (at / 8)]; const auto bit = (at % 8) + b; x = (juce::uint8) ((x & ~(1 << bit)) | ((value >> b) & 1) << bit); } };
            const auto putWord = [&p] (int at, int value) { p[(size_t) (at / 8)] = (juce::uint8) value; p[(size_t) (at / 8 - 1)] = (juce::uint8) (value >> 8); };
            put (284, 2, 2); put (248, 8, -40); put (296, 3, 4); put (300, 4, 14); putWord (216, -125); put (280, 1, 1); put (368, 8, 100); put (408, 8, 50);
            put (608, 5, 3); putWord (512, 1023); putWord (528, 512); put (552, 8, -30); putWord (576, 150); put (664, 8, 100); put (784, 8, 50); put (456, 7, 100); put (463, 1, 1); put (128, 7, 40); // the noise colour and the glide switch share bytes with these
            put (888, 8, 100); putWord (920, 256); put (896, 8, -100); put (840, 8, 255); put (1032, 2, 3); put (1040, 2, 1);
            put (120, 1, 1); put (121, 1, 1); put (135, 1, 1); put (1200, 1, 1); put (1210, 1, 0); put (1224, 5, 9);
            put (1336, 8, 4); put (1432, 8, 3); putWord (1536, 200); putWord (1728, -100); put (1344, 8, 12); put (1440, 8, 79); putWord (1552, 1000);
            put (1352, 8, 10); put (1448, 8, 49); putWord (1568, 200);
            put (1168, 8, 27); put (1912, 8, 27); put (1920, 1, 1); for (int k = -16; k <= 16; ++k) put (2056 + 8 * k, 8, k * 6);
            auto message = micron (p);
            const auto rhythm = micron (p, "Q01RHYTH");
            message.insert (message.end(), rhythm.begin(), rhythm.end());
            const auto at = lib.importPresets (K::micron, { save ("Micron.syx", block (message)) });
            check (at >= 0 && lib.entries()[(size_t) at].name == "Sync Test" && lib.entries()[(size_t) at].instrument == PatchLibrary::atomicName && lib.load (at, c) && &c.instrument() == &c.atomic(), "a Micron program, and not the rhythm beside it");
            const std::pair<const char*, float> wanted[] { { "wave2", 2 }, { "shape2", -40 }, { "octave2", 4 }, { "semi2", 7 }, { "fine2", -12.5f }, { "sync", 2 }, { "level2", 1 }, { "balance2", 1 }, { "filter1", 3 }, { "cutoff1", 20000 },
                { "cutoff2", 634.6f }, { "envelope1", -30 }, { "keys1", 150 }, { "volume", -9.12f }, { "noise", 1 }, { "noiseColour", 1 }, { "unisonDetune", 0.4f }, { "sustain1", 100 }, { "fade1", 31000 }, { "sustain2", -100 }, { "attack1", 30000 }, { "loop1", 3 }, { "loop2", 1 }, { "mode", 0 }, { "unison", 0 },
                { "glideWhen", 0 }, { "follow1", 0 }, { "follow2", 11 }, { "from1", AtomicModule::sWheel }, { "to1", AtomicModule::dPitch2 }, { "amount1", 20 }, { "offset1", -10 }, { "from2", AtomicModule::sLfo1 }, { "to2", AtomicModule::dPitchFine },
                { "amount2", 100 }, { "from3", AtomicModule::sEnv2 }, { "to3", AtomicModule::dVolume }, { "amount3", 40 }, { "holdFrom", AtomicModule::sRandom }, { "curveFrom", AtomicModule::sHold }, { "curve0", -96 }, { "curve4", 0 }, { "curve6", 48 } };
            {
                put (2232, 3, 1); put (2240, 8, 0); put (2312, 8, 0); put (2248, 8, 40); put (2264, 8, 60); put (2272, 8, 70); // half wet, both the same: a phaser
                put (2320, 3, 4); putWord (752, 50); putWord (1088, 60);                                                         // and a hall
                const auto fx = preset::effectsOf (K::micron, preset::read (K::micron, "x.syx", block (micron (p))).at (0).sounds.at (0).data);
                check (fx && fx->size() == 2 && juce::String ((*fx)[0].id) == "phaser" && juce::String ((*fx)[1].id) == "reverb", "a Micron's two effects, by the nearest of ours: " + juce::String (fx ? (int) fx->size() : -1));
            }
            for (const auto& [id, value] : wanted) check (std::abs (c.atomic().param (id).natural() - value) < 0.01f * std::abs (value) + 0.02f, juce::String ("Micron ") + id + ": " + juce::String (c.atomic().param (id).natural()));
            {
                // A six-pole band that rings is brought up, and the ladder beside it brought down to stay as it was
                auto q = p; const auto natural = [&] (const char* id) { return c.atomic().param (id).natural(); };
                const auto loud = natural ("volume"), out1 = natural ("out1");
                const auto putQ = [&q] (int at, int count, int value) { for (int b = 0; b < count; ++b) { auto& x = q[(size_t) (at / 8)]; const auto bit = (at % 8) + b; x = (juce::uint8) ((x & ~(1 << bit)) | (((value >> b) & 1) << bit)); } };
                putQ (616, 5, AtomicModule::band6); putQ (544, 8, 100); putQ (672, 8, 80);
                const auto set = preset::settingsOf (K::micron, preset::read (K::micron, "x.syx", block (micron (q))).at (0).sounds.at (0).data);
                const auto value = [&set] (const char* id) { for (const auto& [name, v] : set) if (std::strcmp (name, id) == 0) return v; return -1000.0f; };
                check (std::abs (value ("volume") - loud - 12.0f) < 0.1f && std::abs (value ("out2") - 0.8f) < 0.01f && std::abs (value ("out1") - out1 * 0.2512f) < 0.01f, "a filter that rings is as loud as theirs, and the other as before");
            }
        }
        const auto other = save ("Test Brass.syx", block ([&] { auto q = p5; q[17] = 20; return prophet (q, 0); }()));
        const auto i = lib.importPresets (K::prophet5, { other });
        check (i >= 0 && lib.entries()[(size_t) i].category == "Test Brass 2", "another file of the same name is kept apart");
        for (const auto kind : { K::dx7, K::prophet5, K::nordLead, K::nordLead3, K::nordLead4, K::synth1, K::virus, K::obxf, K::voyager, K::fm8, K::micron })
            check (lib.importPresets (kind, { save ("nothing.bin", text ("nothing at all")) }) == -1, juce::String ("says when there is nothing for ") + preset::formatOf (kind).madeFor);
        check (lib.importPresets (K::virus, { other }) == -1 && lib.importPresets (K::nordLead, { other }) == -1, "one synth's file is not taken for another's");
        PatchLibrary again (where);
        check (again.indexOf ("Big Pad", "Trance") >= 0 && again.indexOf ("Fat Saw", "My Bank") >= 0, "they are still there next time");
    }

    // Whatever a file holds, what comes out of it is a sound that ours can play, and nothing is read that isn't there
    juce::Random rnd (5);
    for (int t = 0; t < 400; ++t)
    {
        const auto noise = [&] (size_t size, int most) { Data d (size); for (auto& x : d) x = (juce::uint8) rnd.nextInt (most); return d; };
        juce::String lines = "Random\nver=" + juce::String (std::array { 100, 105, 107, 112 }[(size_t) (t % 4)]) + "\n";
        for (int i = 0; i < 99; ++i) lines << i << "," << (i >= 86 && i <= 89 ? std::array { 45057, 44, 19, 43, 45 }[(size_t) rnd.nextInt (5)] : rnd.nextInt (160) - 24) << "\n";
        const std::pair<K, juce::MemoryBlock> made[] { { K::prophet5, block (prophet (noise (152, t % 2 == 0 ? 128 : 256), 0)) }, { K::nordLead, block (nord (noise (66, t % 2 == 0 ? 128 : 256), 1, 0)) },
                                                       { K::virus, block (virus (noise (256, 128), 0)) }, { K::synth1, text (lines) },
                                                       { K::voyager, block (voyager ({ [&] { std::array<juce::uint8, 128> v {}; const auto r = noise (128, 256); std::copy (r.begin(), r.end(), v.begin()); return v; }() }, false)) },
                                                       { K::fm8, [&] { auto f = fm8(); for (int i = 0; i < 2; ++i) f[(size_t) (16 + 33 * (4 + rnd.nextInt (30)) + 1 + rnd.nextInt (32))] = (juce::uint8) rnd.nextInt (256); return block (f); }() },
                                                       { K::nordLead3, block ([&] { Data d { 0xf0, 0x33, 0x00, 0x09, 0x20, 0x00, 0x00 }; const auto r = noise (252, 128); d.insert (d.end(), r.begin(), r.end()); d.push_back (0xf7); return d; }()) },
                                                       { K::nordLead4, block (nl4 ({}, noise (343, 256))) },
                                                       { K::micron, block (micron (noise (315, 256))) } };
        for (const auto& [kind, data] : made)
        {
            const auto banks = preset::read (kind, "x", data);
            check (banks.size() == 1 && banks[0].sounds.size() == 1 && fits (*playerOf (c, kind), preset::settingsOf (kind, banks[0].sounds[0].data)), juce::String ("any settings fit: ") + preset::formatOf (kind).madeFor);
            if (t < 8)
            {
                auto* m = playerOf (c, kind);
                m->enabled = true; c.use (*m);
                check (render (c, 0.1, 0.2).finite, "and play");
            }
            auto bad = data;
            for (int i = 0; i < 6; ++i) bad[(size_t) rnd.nextInt ((int) bad.getSize())] = (char) rnd.nextInt (256);
            if (t % 3 == 0) bad.setSize ((size_t) rnd.nextInt ((int) bad.getSize()));
            for (const auto& b : preset::read (kind, "x", bad))
                for (const auto& s : b.sounds) check (! preset::settingsOf (kind, s.data).empty(), "a damaged file gives a sound or none");
        }
    }
    const auto packed = zip ({ { "a/1.sy1", text (sy1) }, { "a/2.sy1", text (sy1) }, { "b.syx", block (both) } });
    for (int t = 0; t < 400; ++t)
    {
        auto bad = packed;
        for (int i = 0; i < 1 + t % 5; ++i) bad[(size_t) rnd.nextInt ((int) bad.getSize())] = (char) rnd.nextInt (256);
        if (t % 4 == 0) bad.setSize ((size_t) rnd.nextInt ((int) bad.getSize()));
        const auto kind = t % 2 == 0 ? K::synth1 : K::prophet5;
        for (const auto& b : preset::read (kind, "bad.zip", bad))
            for (const auto& s : b.sounds) check (! preset::settingsOf (kind, s.data).empty(), "a damaged zip gives sounds that can be played, or none");
        auto bank = preset::pack (preset::read (K::prophet5, "x", block (both))[0].sounds);
        for (int i = 0; i < 4; ++i) bank[(size_t) rnd.nextInt ((int) bank.getSize())] = (char) rnd.nextInt (256);
        if (t % 3 == 0) bank.setSize ((size_t) rnd.nextInt ((int) bank.getSize()));
        preset::Sound s;
        for (int i = 0; i < preset::namesIn (bank).size(); ++i) if (preset::unpack (bank, i, s))
        {
            const auto settings = preset::settingsOf (K::prophet5, s.data);
            check (std::all_of (settings.begin(), settings.end(), [] (const auto& x) { return std::isfinite (x.second); }), "nor does a damaged bank set anything to nonsense");
        }
        if (t < 20) check (preset::read (K::prophet5, "cut.zip", juce::MemoryBlock (packed.getData(), 10 + (size_t) t)).empty(), "of a zip that was cut off at the start nothing is read");
    }
    std::cout << "imports tested" << std::endl;
}

EK_TEST ("DX7 cartridges")
{
    // A cartridge made from our own sounds, packed the way a DX7 sends it
    juce::MemoryBlock cart;
    const juce::uint8 head[] { 0xf0, 0x43, 0x00, 0x09, 0x20, 0x00 };
    cart.append (head, sizeof (head));
    for (size_t k = 0; k < 32; ++k)
    {
        auto v = fmSounds()[k % fmSounds().size()].voice.data;
        const auto name = k < 2 ? juce::String ("TWIN      ") : ("VOICE " + juce::String (k)).paddedRight (' ', 10);
        for (int i = 0; i < 10; ++i) v[(size_t) (145 + i)] = (juce::uint8) name[i];
        juce::uint8 p[128] {};
        for (int op = 0; op < 6; ++op)
        {
            const auto* d = v.data() + op * 21; auto* b = p + op * 17;
            std::copy (d, d + 11, b);
            b[11] = (juce::uint8) (d[11] | d[12] << 2); b[12] = (juce::uint8) (d[13] | d[20] << 3); b[13] = (juce::uint8) (d[14] | d[15] << 2);
            b[14] = d[16]; b[15] = (juce::uint8) (d[17] | d[18] << 1); b[16] = d[19];
        }
        const auto* d = v.data() + 126; auto* b = p + 102;
        std::copy (d, d + 9, b);
        b[9] = (juce::uint8) (d[9] | d[10] << 3);
        std::copy (d + 11, d + 15, b + 10);
        b[14] = (juce::uint8) (d[15] | d[16] << 1 | d[17] << 4); b[15] = d[18];
        std::copy (d + 19, d + 29, b + 16);
        cart.append (p, 128);
    }
    cart.append ("\x00\xf7", 2);
    check (cart.getSize() == 4104, "a cartridge is 4104 bytes");
    const auto voices = DxVoice::readSysex (cart);
    check (voices.size() == 32, "reads 32 voices");
    for (size_t k = 0; k < voices.size(); ++k)
        check (std::equal (voices[k].data.begin(), voices[k].data.begin() + 145, fmSounds()[k % fmSounds().size()].voice.data.begin()), "voice " + juce::String ((int) k) + " is read exactly");

    juce::MemoryBlock single;
    const juce::uint8 one[] { 0xf0, 0x43, 0x00, 0x00, 0x01, 0x1b };
    single.append (one, sizeof (one)); single.append (voices[5].data.data(), 155); single.append ("\x00\xf7", 2);
    check (DxVoice::readSysex (single).size() == 1 && DxVoice::readSysex (single)[0].data == voices[5].data, "reads a single voice");

    juce::Random rnd (1);
    for (int t = 0; t < 300; ++t) // damaged files
    {
        auto bad = cart;
        for (int i = 0; i < 400; ++i) bad[6 + (size_t) rnd.nextInt (4096)] = (char) rnd.nextInt (256);
        if (t % 3 == 0) bad.setSize ((size_t) rnd.nextInt (4104));
        for (const auto& v : DxVoice::readSysex (bad))
        {
            int wrong = -1; for (int i = 145; --i >= 0;) if (v.data[(size_t) i] > DxVoice::limitOf (i)) wrong = i;
            check (wrong < 0, "damaged values are brought into range" + (wrong < 0 ? juce::String() : ": value " + juce::String (wrong) + " is " + juce::String ((int) v.data[(size_t) wrong])));
        }
        if (t < 12) for (const auto& v : DxVoice::readSysex (bad))
        {
            Chain c; effectsOff (c); c.fm().load (v); c.use (c.fm());
            check (render (c, 0.1, 0.2).finite, "a damaged voice is still finite");
        }
    }

    const auto file = temp.getChildFile ("download/Pads.syx"), junk = temp.getChildFile ("download/junk.syx");
    file.getParentDirectory().createDirectory();
    file.replaceWithData (cart.getData(), cart.getSize());
    junk.replaceWithText ("nothing here");
    check (library.importPresets (preset::Kind::dx7, { junk }) == -1, "refuses a file with no sounds");
    const auto first = library.importPresets (preset::Kind::dx7, { junk, file });
    check (first >= 0, "imports a cartridge");
    if (first >= 0)
    {
        const auto& e = library.entries()[(size_t) first];
        check (e.category == "Pads 2" && e.instrument == PatchLibrary::fmName && ! e.isUser(), "it has its own heading: " + e.category);
        check (library.indexOf ("TWIN (2)", e.category) == first + 1, "equal names are told apart");
        Chain c; effectsOff (c);
        check (library.load (first + 3, c) && c.fm().voice().data[134] == voices[3].data[134] && render (c, 0.3, 0.5).peak > 0.05f, "and plays");
        check (library.importPresets (preset::Kind::dx7, { file }) == first && temp.getChildFile ("Imports/dx7").getNumberOfChildFiles (juce::File::findFiles) == 1, "importing again changes nothing");

        // As earlier versions kept them
        const auto old = temp.getChildFile ("DX7/Old Cartridge.syx");
        old.getParentDirectory().createDirectory();
        old.replaceWithData (cart.getData(), cart.getSize());
        library.rescan();
        const auto i = library.indexOf ("VOICE 3", "Old Cartridge");
        check (i >= 0 && library.load (i, c) && c.fm().voice().data[134] == voices[3].data[134], "cartridges from before are still there");
        old.deleteFile();
        library.rescan();
    }
}


/** For trying real preset packs: --import=virus followed by files or folders. Plays every sound in them. */
int importFrom (const juce::ArgumentList& args)
{
    const auto id = args.getValueForOption ("--import");
    if (id == "soundfont") // every instrument in a SoundFont, as the list of sounds has it
    {
        Chain c;
        effectsOff (c);
        auto& m = *c.instrumentWithId ("soundfont");
        for (int i = 1; i < args.size(); ++i)
        {
            std::shared_ptr<SoundFont> font;
            if (args[i].isOption()) continue;
            const auto f = args[i].resolveAsFile();
            if (const auto r = SoundFont::open (f, font); r.failed()) { std::cout << r.getErrorMessage() << std::endl; continue; }
            int silent = 0;
            for (const auto& p : font->list)
            {
                if (dynamic_cast<TakesSoundFont&> (m).play (f, p).failed()) { std::cout << "can't find " << p.name << std::endl; continue; }
                c.use (m);
                auto q = render (c, 0.25, 0.3, 48000, 256, { 36, 48, 60, 72 });
                if (! q.finite || q.rms < 0.001f) { ++silent; std::cout << p.bank << "/" << p.program << " " << p.name << ": rms " << q.rms << (q.finite ? "" : " NOT FINITE") << std::endl; }
                else if (args.containsOption ("--all")) std::cout << PatchLibrary::familyOf (p.bank, p.program) << ": " << p.name << ": rms " << q.rms << " peak " << q.peak << std::endl;
            }
            std::cout << f.getFileName() << ": " << font->list.size() << " instruments, " << silent << " silent" << std::endl;
        }
        return 0;
    }
    const auto format = std::find_if (preset::formats().begin(), preset::formats().end(), [&] (const auto& f) { return id == f.id; });
    if (format == preset::formats().end()) { std::cout << "soundfont, nordlead, nordlead3, nordlead4, nordlead4set, synth1, virus, micron, voyager, prophet5, fm8, dx7, cz or obxf?" << std::endl; return 1; }
    juce::Array<juce::File> files;
    for (int i = 1; i < args.size(); ++i)
        if (! args[i].isOption())
        {
            const auto f = args[i].resolveAsFile();
            if (f.isDirectory()) for (const auto& inside : f.findChildFiles (juce::File::findFiles, true)) files.add (inside);
            else files.add (f);
        }
    const auto quick = args.containsOption ("--quick"); // without playing them
    const auto only = juce::StringArray::fromTokens (args.getValueForOption ("--of"), ",", ""); // these, with what they set
    const auto held = args.containsOption ("--held") ? args.getValueForOption ("--held").getDoubleValue() : 1.0;
    const auto morphed = args.containsOption ("--morphed"); // the Morph Lead's with the wheel up
    Chain c;
    effectsOff (c);
    Keysplit k; // for those that are several sounds at once
    k.prepare (48000, 256);
    int sounds = 0, silent = 0, loud = 0, wrong = 0;
    std::vector<float> levels;
    for (const auto& f : files)
    {
        juce::MemoryBlock data;
        if (f.getSize() > preset::largestFile || ! f.loadFileAsData (data)) continue;
        for (const auto& bank : preset::read (format->kind, f.getFileName(), data))
            for (const auto& s : bank.sounds)
            {
                if (! only.isEmpty() && ! only.contains (s.name)) continue;
                ++sounds;
                if (preset::isKeysplit (format->kind))
                {
                    const auto places = preset::partsOf (format->kind, s.data);
                    auto isWrong = places.empty();
                    for (const auto& p : places) isWrong = ! fits (c.morphLead(), p.settings) || isWrong;
                    wrong += isWrong;
                    if (quick || isWrong) continue;
                    while (k.parts().size() > places.size()) k.removePart (*k.parts().back());
                    while (k.parts().size() < places.size()) k.addPart();
                    for (size_t i = 0; i < places.size(); ++i)
                    {
                        auto& part = *k.parts()[i];
                        part.setRange (places[i].low, places[i].high);
                        part.chain.morphLead().apply (places[i].settings);
                        part.chain.use (part.chain.morphLead());
                        while (part.chain.numEffects() > 0) part.chain.removeEffect (0);
                    }
                    juce::AudioBuffer<float> block (2, 256);
                    float sum = 0.0f, peak = 0.0f;
                    const auto blocks = 48000 * 5 / 2 / 256;
                    for (int n = 0; n < blocks; ++n)
                    {
                        juce::MidiBuffer midi;
                        if (n == 0) for (int key : { 36, 60, 64, 67 }) midi.addEvent (juce::MidiMessage::noteOn (1, key, 0.8f), 0);
                        if (n == blocks * 2 / 5) for (int key : { 36, 60, 64, 67 }) midi.addEvent (juce::MidiMessage::noteOff (1, key), 0);
                        k.render (block, midi);
                        peak = juce::jmax (peak, block.getMagnitude (0, 256));
                        sum += juce::square (block.getRMSLevel (0, 0, 256));
                    }
                    const auto rms = std::sqrt (sum / (float) blocks);
                    levels.push_back (rms);
                    silent += rms < 0.01f; loud += peak > 1.3f;
                    std::cout << bank.name << ": " << s.name << ": " << places.size() << " parts, rms " << rms << " peak " << peak << std::endl;
                    continue;
                }
                auto* m = playerOf (c, format->kind);
                if (m == nullptr) continue;
                if (! fits (*m, preset::settingsOf (format->kind, s.data))) { ++wrong; std::cout << "does not fit: " << bank.name << ": " << s.name << std::endl; }
                if (quick) continue;
                if (morphed) if (auto* p = m->findParam ("morphFrom")) p->set (1.0f / 3.0f); // touch, which is as good as the wheel up
                m->enabled = true;
                c.use (*m);
                // One key for those that play one note; the 3-Osc Analog and FM Matrix call it Voices
                const auto* mode = m->findParam ("mode");
                const auto* voices = m->findParam ("voices");
                const auto isMono = format->kind != preset::Kind::prophet5
                                 && (mode != nullptr ? mode->choiceIndex() != 0
                                     : voices != nullptr && (format->kind == preset::Kind::voyager ? voices->choiceIndex() != 2 : voices->choiceIndex() != 0));
                if (! only.isEmpty())
                {
                    m->apply (preset::settingsOf (format->kind, s.data));
                    for (const auto& set : preset::settingsOf (format->kind, s.data))
                        if (auto* p = m->findParam (set.first)) { const auto now = p->get(); p->setValue (p->getDefaultValue()); if (std::abs (now - p->get()) > 1.0e-4f) std::cout << set.first << " " << set.second << ", "; p->set (now); }
                    std::cout << std::endl;
                }
                const auto r = render (c, held, held + 0.5, 48000, 256, isMono ? std::vector<int> { 45 } : std::vector<int> { 48, 60, 64, 67 });
                levels.push_back (r.rms);
                silent += r.rms < 0.01f; loud += r.peak > 1.3f;
                std::cout << bank.name << ": " << s.name << ": rms " << r.rms << " peak " << r.peak << (r.finite ? "" : " NOT FINITE") << std::endl;
            }
    }
    std::sort (levels.begin(), levels.end());
    std::cout << sounds << " sounds, " << wrong << " that do not fit, " << silent << " nearly silent, " << loud << " too loud";
    if (! levels.empty()) std::cout << "; the middle one's rms " << levels[levels.size() / 2];
    std::cout << std::endl;
    return wrong > 0 ? 1 : 0;
}
