#include "../library/SongLibrary.h"
#include "SoundFont.h"
#include "Samples.h"

namespace ek
{

juce::File TakesSoundFont::folder() { return SampleStore::ownFolder().getSiblingFile ("SoundFonts"); }

static juce::File elsewhere() { return TakesSoundFont::folder().getChildFile ("elsewhere.txt"); } // a path on each line
static juce::StringArray pathsElsewhere()
{
    juce::StringArray paths;
    elsewhere().readLines (paths);
    paths.trim();
    paths.removeEmptyStrings();
    paths.removeDuplicates (false);
    return paths;
}

juce::Array<juce::File> TakesSoundFont::listed()
{
    auto files = folder().findChildFiles (juce::File::findFiles, false, "*.sf2;*.sf3;*.SF2;*.SF3");
    for (const auto& path : pathsElsewhere())
        if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile()) files.addIfNotAlreadyThere (juce::File (path)); // it may be on a disk that isn't there now
    files.sort();
    return files;
}

void TakesSoundFont::addToList (const juce::File& f)
{
    if (f.getParentDirectory() == folder()) return;
    auto paths = pathsElsewhere();
    if (! paths.addIfNotAlreadyThere (f.getFullPathName())) return;
    if (folder().createDirectory().wasOk()) elsewhere().replaceWithText (paths.joinIntoString ("\n") + "\n");
}

bool TakesSoundFont::takeOffList (const juce::File& f)
{
    if (f.getParentDirectory() == folder()) return removeFile (f);
    auto paths = pathsElsewhere();
    const auto at = paths.indexOf (f.getFullPathName());
    if (at < 0) return false;
    paths.remove (at);
    return elsewhere().replaceWithText (paths.isEmpty() ? juce::String() : paths.joinIntoString ("\n") + "\n");
}

size_t SoundFont::Instrument::bytes() const
{
    std::set<const Sample*> seen;
    size_t sum = 0;
    for (const auto& z : zones) if (z.sample != nullptr && seen.insert (z.sample.get()).second) sum += z.sample->data.size() * sizeof (juce::int16);
    return sum;
}

juce::Result SoundFont::open (const juce::File& f, std::shared_ptr<SoundFont>& result)
{
    using R = juce::Result;
    const auto name = "\"" + f.getFileName() + "\"";
    juce::FileInputStream in (f);
    if (! in.openedOk()) return R::fail (name + " can't be read");
    const auto id = [&in] { char c[4] {}; in.read (c, 4); return juce::String (c, 4); };
    if (id() != "RIFF") return R::fail (name + " isn't a SoundFont");
    in.readInt();
    if (id() != "sfbk") return R::fail (name + " isn't a SoundFont");

    auto s = std::make_shared<SoundFont>();
    s->file = f;
    s->changed = f.getLastModificationTime();
    std::map<juce::String, juce::MemoryBlock> tables;
    const auto total = in.getTotalLength();
    while (in.getPosition() + 8 <= total)
    {
        const auto what = id();
        const auto size = (juce::int64) (juce::uint32) in.readInt();
        const auto next = in.getPosition() + size + (size & 1);
        if (what == "LIST")
        {
            const auto kind = id();
            const auto end = juce::jmin (next, total);
            while (in.getPosition() + 8 <= end)
            {
                const auto part = id();
                const auto wide = (juce::int64) (juce::uint32) in.readInt();
                const auto from = in.getPosition();
                if (kind == "sdta" && part == "smpl") { s->samplesAt = from; s->samplesSize = juce::jmin (wide, total - from); }
                if (kind == "pdta")
                {
                    if (wide > 64 * 1024 * 1024 || from + wide > total) return R::fail (name + " is damaged");
                    in.readIntoMemoryBlock (tables[part], (juce::pointer_sized_int) wide);
                }
                in.setPosition (from + wide + (wide & 1));
            }
        }
        in.setPosition (next);
    }

    const auto rows = [&tables] (const char* table, size_t wide, auto each)
    {
        const auto& m = tables[table];
        for (size_t i = 0; i + wide <= m.getSize(); i += wide) each (static_cast<const juce::uint8*> (m.getData()) + i);
    };
    const auto word = [] (const juce::uint8* p) { return (int) juce::ByteOrder::littleEndianShort (p); };
    const auto text = [] (const juce::uint8* p)
    {
        juce::String t;
        for (int i = 0; i < 20 && p[i] != 0; ++i) t << juce::String::charToString (p[i] < 32 ? (juce::juce_wchar) ' ' : (juce::juce_wchar) p[i]);
        return t.trim();
    };
    rows ("phdr", 38, [&] (const juce::uint8* p) { s->presets.push_back ({ text (p), word (p + 22), word (p + 20), word (p + 24) }); });
    rows ("inst", 22, [&] (const juce::uint8* p) { s->instruments.push_back ({ text (p), 0, 0, word (p + 20) }); });
    rows ("pbag", 4, [&] (const juce::uint8* p) { s->presetBags.push_back ({ word (p), word (p + 2) }); });
    rows ("ibag", 4, [&] (const juce::uint8* p) { s->instrumentBags.push_back ({ word (p), word (p + 2) }); });
    rows ("pgen", 4, [&] (const juce::uint8* p) { s->presetGens.push_back ({ word (p), (juce::int16) word (p + 2) }); });
    rows ("igen", 4, [&] (const juce::uint8* p) { s->instrumentGens.push_back ({ word (p), (juce::int16) word (p + 2) }); });
    rows ("imod", 10, [&] (const juce::uint8* p) { s->instrumentMods.push_back ({ word (p), word (p + 2), (juce::int16) word (p + 4), word (p + 6) }); });
    rows ("shdr", 46, [&] (const juce::uint8* p)
    {
        const auto u = [p] (int at) { return juce::ByteOrder::littleEndianInt (p + at); };
        s->headers.push_back ({ text (p), u (20), u (24), u (28), u (32), u (36), (int) p[40], (int) (juce::int8) p[41], word (p + 44) });
    });
    if (s->presets.size() < 2 || s->instruments.size() < 2 || s->headers.empty() || s->samplesSize < 16) return R::fail (name + " has no instruments in it");

    for (int i = 0; i + 1 < (int) s->presets.size(); ++i) s->order.push_back (i);
    std::stable_sort (s->order.begin(), s->order.end(), [&] (int a, int b)
    {
        const auto& x = s->presets[(size_t) a]; const auto& y = s->presets[(size_t) b];
        return x.bank != y.bank ? x.bank < y.bank : x.program < y.program;
    });
    for (const auto i : s->order) { const auto& p = s->presets[(size_t) i]; s->list.push_back ({ p.name.isEmpty() ? "Instrument " + juce::String (p.program + 1) : p.name, p.bank, p.program }); }
    result = std::move (s);
    return R::ok();
}

std::shared_ptr<const SoundFont::Sample> SoundFont::read (juce::InputStream& in, const Header& h) const
{
    constexpr juce::int64 most = 200 * 1000 * 1000; // samples: more than any that is meant
    auto s = std::make_shared<Sample>();
    s->rate = (double) juce::jlimit ((juce::uint32) 400, (juce::uint32) 192000, h.rate == 0 ? (juce::uint32) 44100 : h.rate);
    if (h.end <= h.start) return nullptr;
    if ((h.type & 0x10) != 0)
    {
        // Compressed: the places are in bytes
        const auto wide = (juce::int64) h.end - h.start;
        if ((juce::int64) h.end > samplesSize || wide > 256 * 1024 * 1024 || ! in.setPosition (samplesAt + h.start)) return nullptr;
        juce::MemoryBlock packed;
        in.readIntoMemoryBlock (packed, (juce::pointer_sized_int) wide);
       #if JUCE_USE_OGGVORBIS
        juce::OggVorbisAudioFormat ogg;
        const std::unique_ptr<juce::AudioFormatReader> reader (ogg.createReaderFor (new juce::MemoryInputStream (packed, false), true));
        if (reader == nullptr || reader->lengthInSamples < 8 || reader->lengthInSamples > most) return nullptr;
        juce::AudioBuffer<float> b (1, (int) reader->lengthInSamples);
        reader->read (&b, 0, b.getNumSamples(), 0, true, false);
        s->data.assign ((size_t) b.getNumSamples() + Sample::before + Sample::after, 0);
        for (int i = 0; i < b.getNumSamples(); ++i) s->data[(size_t) (i + Sample::before)] = (juce::int16) juce::roundToInt (32767.0f * juce::jlimit (-1.0f, 1.0f, b.getSample (0, i)));
        return s;
       #else
        return nullptr;
       #endif
    }
    const auto n = (juce::int64) h.end - h.start;
    if (2 * (juce::int64) h.end > samplesSize || n < 8 || n > most || ! in.setPosition (samplesAt + 2 * (juce::int64) h.start)) return nullptr;
    s->data.assign ((size_t) n + Sample::before + Sample::after, 0);
    auto* to = s->data.data() + Sample::before;
    if (in.read (to, (int) (2 * n)) != (int) (2 * n)) return nullptr;
    for (juce::int64 i = 0; i < n; ++i) to[i] = (juce::int16) juce::ByteOrder::swapIfBigEndian ((juce::uint16) to[i]);
    return s;
}

std::shared_ptr<const SoundFont::Instrument> SoundFont::load (int index) const
{
    if (! juce::isPositiveAndBelow (index, (int) order.size())) return nullptr;
    juce::FileInputStream in (file);
    if (! in.openedOk()) return nullptr;
    const auto& preset = presets[(size_t) order[(size_t) index]];
    const auto lastBag = presets[(size_t) order[(size_t) index] + 1].bag;

    using Set = std::array<juce::int16, numSettings>;
    Set plain {};
    plain[filterHz] = 13500;
    for (const auto i : { modLfoDelay, vibLfoDelay, modDelay, modAttack, modHold, modDecay, modRelease, volDelay, volAttack, volHold, volDecay, volRelease }) plain[(size_t) i] = -12000;
    plain[keyRange] = plain[velocityRange] = (juce::int16) 0x7f00;
    plain[scaleTuning] = 100;
    plain[fixedKey] = plain[fixedVelocity] = plain[rootKey] = -1;
    plain[instrumentAt] = plain[sampleAt] = -1;

    // The settings of one bag, over those that are there
    const auto fill = [] (Set& s, const std::vector<Bag>& bags, const std::vector<Gen>& gens, int bag)
    {
        const auto to = juce::jmin ((int) gens.size(), bags[(size_t) bag + 1].gen);
        for (int g = bags[(size_t) bag].gen; g < to; ++g)
            if (juce::isPositiveAndBelow (gens[(size_t) g].what, (int) numSettings)) s[(size_t) gens[(size_t) g].what] = gens[(size_t) g].amount;
    };
    const auto low = [] (juce::int16 r) { return (int) (juce::uint16) r & 0xff; };
    const auto high = [] (juce::int16 r) { return ((int) (juce::uint16) r >> 8) & 0xff; };
    struct Loudness { float loud = 960.0f, bright = 0.0f; };
    const auto modulate = [this] (Loudness& l, int bag)
    {
        // How hard a key is struck to loudness and brightness is all that is taken from here
        const auto to = juce::jmin ((int) instrumentMods.size(), instrumentBags[(size_t) bag + 1].mod);
        for (int m = instrumentBags[(size_t) bag].mod; m < to; ++m)
        {
            const auto& x = instrumentMods[(size_t) m];
            if ((x.source & 0xff) != 2 || (x.by & 0xff) != 0) continue;
            if (x.to == attenuation && (x.source & 0x100) != 0) l.loud = (float) juce::jlimit (0, 1440, x.amount);
            if (x.to == filterHz) l.bright = (float) ((x.source & 0x100) != 0 ? x.amount : -x.amount);
        }
    };

    auto result = std::make_shared<Instrument>();
    result->name = preset.name;
    std::map<int, std::shared_ptr<const Sample>> read_;
    size_t bytes = 0;
    Set common {}; // what the preset adds to everything
    for (int pb = preset.bag; pb < lastBag && pb + 1 < (int) presetBags.size(); ++pb)
    {
        auto adds = common;
        adds[keyRange] = common[keyRange] != 0 ? common[keyRange] : (juce::int16) 0x7f00;
        adds[velocityRange] = common[velocityRange] != 0 ? common[velocityRange] : (juce::int16) 0x7f00;
        adds[instrumentAt] = -1;
        fill (adds, presetBags, presetGens, pb);
        const auto which = (int) adds[instrumentAt];
        if (which < 0) { if (pb == preset.bag) common = adds; continue; }
        if (which + 1 >= (int) instruments.size()) continue;

        auto base = plain;
        Loudness baseLoudness;
        const auto firstBag = instruments[(size_t) which].bag, endBag = instruments[(size_t) which + 1].bag;
        for (int ib = firstBag; ib < endBag && ib + 1 < (int) instrumentBags.size(); ++ib)
        {
            auto s = base;
            auto l = baseLoudness;
            fill (s, instrumentBags, instrumentGens, ib);
            modulate (l, ib);
            const auto sampleNumber = (int) s[sampleAt];
            if (sampleNumber < 0) { if (ib == firstBag) { base = s; baseLoudness = l; } continue; }
            if (sampleNumber >= (int) headers.size()) continue;
            const auto& h = headers[(size_t) sampleNumber];
            if ((h.type & 0x8000) != 0) continue; // in the ROM of a sound card

            Zone z;
            z.lowKey = juce::jmax (low (s[keyRange]), low (adds[keyRange]));
            z.highKey = juce::jmin (high (s[keyRange]), high (adds[keyRange]));
            z.lowVelocity = juce::jmax (low (s[velocityRange]), low (adds[velocityRange]));
            z.highVelocity = juce::jmin (high (s[velocityRange]), high (adds[velocityRange]));
            if (z.lowKey > z.highKey || z.lowVelocity > z.highVelocity) continue;
            if (const auto it = read_.find (sampleNumber); it != read_.end()) z.sample = it->second;
            else
            {
                z.sample = read_[sampleNumber] = read (in, h);
                if (z.sample != nullptr) bytes += z.sample->data.size() * sizeof (juce::int16);
                if (bytes > (size_t) 1024 * 1024 * 1024) return nullptr; // it would leave no room for anything else
            }
            if (z.sample == nullptr) continue;

            z.set = s;
            for (int g = modLfoToPitch; g <= fineTune; ++g)
                if (g != instrumentAt && g != keyRange && g != velocityRange && g != fixedKey && g != fixedVelocity && g != 12 && g != 45 && g != 50)
                    z.set[(size_t) g] = (juce::int16) juce::jlimit (-32768, 32767, (int) s[(size_t) g] + (int) adds[(size_t) g]);
            z.set[scaleTuning] = (juce::int16) juce::jlimit (0, 1200, (int) s[scaleTuning] + (int) adds[scaleTuning]);
            z.root = s[rootKey] >= 0 && s[rootKey] < 128 ? (int) s[rootKey] : h.root < 128 ? h.root : 60;
            z.correction = h.correction;
            z.velocityToLoudness = l.loud;
            z.velocityToFilter = l.bright;
            const auto size = z.sample->size();
            const auto shift = [&] (int fineAt, int coarseAt) { return (juce::int64) s[(size_t) fineAt] + 32768 * (juce::int64) s[(size_t) coarseAt]; };
            const auto inside = [size] (juce::int64 p) { return (int) juce::jlimit ((juce::int64) 0, (juce::int64) size, p); };
            const auto from = (h.type & 0x10) != 0 ? 0 : (juce::int64) h.start; // those of a compressed one are counted from its start
            z.start = inside (shift (0, 4));
            z.end = inside (size + shift (1, 12));
            z.loopStart = inside ((juce::int64) h.loopStart - from + shift (2, 45));
            z.loopEnd = inside ((juce::int64) h.loopEnd - from + shift (3, 50));
            if (z.end - z.start < 8) continue;
            if (z.loopEnd - z.loopStart < 2 || z.loopEnd > z.end) z.set[sampleModes] = 0;
            result->zones.push_back (std::move (z));
        }
    }
    if (result->zones.empty()) return nullptr;
    return result;
}

} // namespace ek
