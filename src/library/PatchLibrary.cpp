#include "PatchLibrary.h"
#include "../core/SavedFormat.h"
#include "Levels.h"
#include <set>
#include "Resources.h"
#include "../core/Keysplit.h"
#include "SongLibrary.h"
#include "../instruments/ClavModule.h"
#include "../instruments/FmModule.h"
#include "../instruments/LadderModule.h"
#include "../instruments/ObxfModule.h"
#include "../instruments/OrganModule.h"
#include "../instruments/PlayerModule.h"
#include "../instruments/PluginModule.h"
#include "../instruments/SamplerModule.h"
#include "../instruments/Samples.h"
#include "../instruments/VocoderModule.h"
#include "../instruments/WaveModule.h"
#include "../instruments/SupersawModule.h"
#include "../instruments/BassLineModule.h"
#include "../instruments/MonoSynthModule.h"
#include "../instruments/VintagePolyModule.h"
#include "../instruments/FmMatrixModule.h"
#include "../instruments/GrandPolyModule.h"
#include "../instruments/MorphLeadModule.h"
#include "../instruments/HyperSynthModule.h"
#include "../instruments/PatchSynthModule.h"
#include "../instruments/PinSynthModule.h"
#include "../instruments/AtomicModule.h"
#include "../instruments/DuoSynthModule.h"
#include "../instruments/BinauralModule.h"
#include "../instruments/ComputerChipModule.h"
#include "../instruments/Console8Module.h"
#include "../instruments/Console16Module.h"
#include "../instruments/PipeOrganModule.h"
#include "../effects/Arpeggiator.h"
#include "../effects/Sequencer.h"
#include "../instruments/PianoModule.h"
#include "../instruments/Later.h"
#include "../instruments/PluckedModule.h"
#include "../instruments/VoiceModule.h"

namespace ek
{

namespace
{
/** Settings are normalised. Those that aren't mentioned keep their defaults. */
struct SampledSound
{
    const char *name, *category, *bank;
    std::vector<std::pair<const char*, float>> settings;
};

const std::vector<SampledSound>& sampledSounds()
{
    static const std::vector<SampledSound> sounds {
        { "Grand Piano", "Pianos", "piano", {} },
        { "Bright Grand", "Pianos", "piano", { { "tone", 0.68f }, { "dynamics", 0.42f } } },
        { "Mellow Grand", "Pianos", "piano", { { "tone", 0.3f }, { "dynamics", 0.55f } } },
        { "Even Grand", "Pianos", "piano", { { "dynamics", 0.25f }, { "tone", 0.56f } } },
        { "Slow Grand", "Pianos", "piano", { { "attack", 0.75f }, { "release", 0.75f }, { "keyNoise", 0.0f }, { "tone", 0.35f } } },
        { "Electric Piano", "Electric pianos", "epiano", {} },
        { "Suitcase Tremolo", "Electric pianos", "epiano", { { "tremDepth", 0.55f }, { "tremSpeed", 0.72f } } },
        { "Mellow Electric", "Electric pianos", "epiano", { { "tone", 0.28f } } },
        { "Bell Electric", "Electric pianos", "epiano", { { "tone", 0.72f }, { "dynamics", 0.42f }, { "release", 0.6f } } },
        { "Strings", "Strings", "strings/long", { { "release", 0.4f } } },
        { "Slow Strings", "Strings", "strings/long", { { "attack", 0.8f }, { "release", 0.63f } } },
        { "Dark Strings", "Strings", "strings/long", { { "attack", 0.6f }, { "release", 0.5f }, { "tone", 0.25f } } },
        { "String Pad", "Strings", "strings/long", { { "attack", 0.87f }, { "release", 0.78f }, { "tone", 0.38f }, { "dynamics", 0.3f }, { "width", 0.85f } } },
        { "Tremolo Strings", "Strings", "strings/tremolo", { { "release", 0.4f } } },
        { "Short Strings", "Strings", "strings/short", { { "release", 0.3f } } },
        { "Pizzicato", "Strings", "strings/plucked", { { "release", 0.45f } } },
        { "Glockenspiel", "Bells", "bells/glockenspiel", {} },
        { "Music Box", "Bells", "bells/glockenspiel", { { "tone", 0.35f }, { "dynamics", 0.3f }, { "release", 0.5f } } },
        { "Hand Chimes", "Bells", "bells/chimes", { { "release", 0.65f } } },
        { "Tubular Bells", "Bells", "bells/tubular", {} },
        { "Vibraphone", "Bells", "bells/vibes-soft", { { "release", 0.42f } } },
        { "Jazz Vibes", "Bells", "bells/vibes-soft", { { "release", 0.42f }, { "tremDepth", 0.4f }, { "tremSpeed", 0.72f } } },
        { "Bright Vibraphone", "Bells", "bells/vibes-hard", { { "release", 0.42f } } },
    };
    return sounds;
}

constexpr const char* synthName = PatchLibrary::synthName;

juce::String nameOfBank (const juce::String& bank)
{
    if (bank.startsWith ("strings/")) return "Strings";
    if (bank.startsWith ("bells/"))   return "Bells";
    for (const auto& s : sampledSounds()) if (bank == s.bank) return s.name; // each begins with its plain version
    return "Sampler";
}

juce::String instrumentIn (const juce::XmlElement& chain)
{
    for (auto* m : chain.getChildWithTagNameIterator ("Module"))
        if (const auto name = PatchLibrary::instrumentOf (*m); name.isNotEmpty()) return name;
    return {};
}
}

/** Switches the arpeggiator on for a sound that was made for one, unless the player has it going already. It goes off again
    with the next sound. */
static void arpeggiate (Chain& chain, const std::optional<Module::Settings>& settings, const std::vector<preset::Beat>& beats = {})
{
    auto* a = chain.arpeggiator();
    if (a == nullptr || ! settings || ! a->isUntouched()) return;
    a->apply (*settings);
    if (! beats.empty())
    {
        Arpeggiator::ReadyMade own { {}, (int) beats.size(), {} };
        for (const auto& b : beats) own.steps.push_back ({ b.plays ? 1 : 0, b.loudness, b.holdsOn });
        a->param ("rhythm").set (1.0f);
        a->usePattern (own);
    }
    a->enabled = true;
    a->cameWithSound = true;
}

/** A drum machine comes with a beat, so that Play is all it takes. It stays for the next kit, and goes with the next sound of
    another kind, unless it has been changed. */
static void bringBeat (Chain& chain, const juce::String& sound, bool hasDrums)
{
    auto* s = chain.sequencer();
    if (s == nullptr) return;
    if (! hasDrums) { if (s->isAsBrought()) s->empty(); return; }
    if (! s->isUntouched()) return;
    for (const auto& r : Sequencer::readyMade()) if (beatFor (sound) == r.name) return s->bring (r);
}

juce::String PatchLibrary::instrumentOf (const juce::XmlElement& module)
{
    const auto* m = &module;
    {
        if (m->getStringAttribute ("id") == "obxf")    return synthName;
        if (m->getStringAttribute ("id") == "fm")      return PatchLibrary::fmName;
        if (m->getStringAttribute ("id") == "ladder")    return PatchLibrary::ladderName;
        if (m->getStringAttribute ("id") == "organ")   return PatchLibrary::organName;
        if (m->getStringAttribute ("id") == "clav")    return PatchLibrary::clavName;
        if (m->getStringAttribute ("id") == "wave")    return PatchLibrary::waveName;
        if (m->getStringAttribute ("id") == "supersaw") return PatchLibrary::supersawName;
        if (m->getStringAttribute ("id") == "bassline") return PatchLibrary::bassLineName;
        if (m->getStringAttribute ("id") == "mono")     return PatchLibrary::monoName;
        if (m->getStringAttribute ("id") == "poly")     return PatchLibrary::polyName;
        if (m->getStringAttribute ("id") == "fmmatrix") return PatchLibrary::fmMatrixName;
        if (m->getStringAttribute ("id") == "grand")    return PatchLibrary::grandName;
        if (m->getStringAttribute ("id") == "morph") return PatchLibrary::morphName;
        if (m->getStringAttribute ("id") == "hyper") return PatchLibrary::hyperName;
        if (m->getStringAttribute ("id") == "patch") return PatchLibrary::patchName;
        if (m->getStringAttribute ("id") == "pin") return PatchLibrary::pinName;
        if (m->getStringAttribute ("id") == "atomic") return PatchLibrary::atomicName;
        if (m->getStringAttribute ("id") == "duo") return PatchLibrary::duoName;
        if (m->getStringAttribute ("id") == "binaural") return PatchLibrary::binauralName;
        if (m->getStringAttribute ("id") == "computer8") return PatchLibrary::computerChipName;
        if (m->getStringAttribute ("id") == "console8") return PatchLibrary::console8Name;
        if (m->getStringAttribute ("id") == "console16") return PatchLibrary::console16Name;
        if (m->getStringAttribute ("id") == "pipe") return PatchLibrary::pipeName;
        if (m->getStringAttribute ("id") == "piano") return PatchLibrary::pianoName;
        if (m->getStringAttribute ("id") == "guitar") return PatchLibrary::guitarName;
        if (m->getStringAttribute ("id") == "bass") return PatchLibrary::bassName;
        if (m->getStringAttribute ("id") == "voice") return PatchLibrary::voiceName;
        if (const auto* later = laterInstrument (m->getStringAttribute ("id"))) return later->name;
        if (m->getStringAttribute ("id") == "plugin")  return m->getStringAttribute ("plugin");
        if (m->getStringAttribute ("id") == "player")  return PatchLibrary::playerName;
        if (m->getStringAttribute ("id") == "vocoder") return PatchLibrary::vocoderName;
        if (m->getStringAttribute ("id") == "sampler") return nameOfBank (m->getStringAttribute ("bank"));
    }
    return {};
}

PatchLibrary::PatchLibrary (juce::File userFolder) : folder (std::move (userFolder))
{
    factory = std::make_unique<juce::ZipFile> (
        new juce::MemoryInputStream (Resources::obxf_patches_zip, (size_t) Resources::obxf_patches_zipSize, false), true);
    rescan();
}

void PatchLibrary::rescan()
{
    list.clear();

    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.easykeys"))
        if (const auto xml = juce::parseXMLIfTagMatches (f, "Chain"))
            list.push_back ({ xml->getStringAttribute ("name", f.getFileNameWithoutExtension()), userCategory, -1, f, false, -1, instrumentIn (*xml) });
    for (const auto& kind : folder.getChildFile ("Presets").findChildFiles (juce::File::findDirectories, false))
        for (const auto& f : kind.findChildFiles (juce::File::findFiles, false, "*.preset"))
            if (const auto xml = juce::parseXMLIfTagMatches (f, "Module"))
                if (const auto instrument = instrumentOf (*xml); instrument.isNotEmpty())
                {
                    Entry e { xml->getStringAttribute ("name", f.getFileNameWithoutExtension()), presetCategory (instrument), -1, f };
                    e.instrument = instrument;
                    e.isPreset = true;
                    list.push_back (std::move (e));
                }
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.keysplit"))
        if (const auto xml = juce::parseXMLIfTagMatches (f, "Keysplit"))
            list.push_back ({ xml->getStringAttribute ("name", f.getFileNameWithoutExtension()), keysplitCategory, -1, f, true });

    for (int i = 0; i < factory->getNumEntries(); ++i)
    {
        const auto path = factory->getEntry (i)->filename.replaceCharacter ('\\', '/');
        if (! path.endsWithIgnoreCase (".fxp")) continue;
        const auto name = path.fromLastOccurrenceOf ("/", false, false).dropLastCharacters (4);
        const auto category = path.upToLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("/", false, false);
        list.push_back ({ name, category, i, {}, false, -1, synthName });
    }

    for (size_t i = 0; i < sampledSounds().size(); ++i)
        if (const auto& s = sampledSounds()[i]; SampleStore::isInstalled (s.bank))
            list.push_back ({ s.name, s.category, -1, {}, false, (int) i, nameOfBank (s.bank) });

    for (size_t i = 0; i < fmSounds().size(); ++i)
    {
        Entry e { fmSounds()[i].name, fmSounds()[i].category };
        e.instrument = fmName;
        e.fm = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < ladderSounds().size(); ++i)
    {
        Entry e { ladderSounds()[i].name, ladderSounds()[i].category };
        e.instrument = ladderName;
        e.ladder = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < organSounds().size(); ++i)
    {
        Entry e { organSounds()[i].name, "Drawbar organs" };
        e.instrument = organName;
        e.organ = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < clavSounds().size(); ++i)
    {
        Entry e { clavSounds()[i].name, "Clavs" };
        e.instrument = clavName;
        e.clav = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < waveSounds().size(); ++i)
    {
        Entry e { waveSounds()[i].name, waveSounds()[i].category };
        e.instrument = waveName;
        e.wave = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < supersawSounds().size(); ++i)
    {
        Entry e { supersawSounds()[i].name, supersawSounds()[i].category };
        e.instrument = supersawName;
        e.supersaw = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < bassLineSounds().size(); ++i)
    {
        Entry e { bassLineSounds()[i].name, bassLineSounds()[i].category };
        e.instrument = bassLineName;
        e.bassLine = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < monoSynthSounds().size(); ++i)
    {
        Entry e { monoSynthSounds()[i].name, monoSynthSounds()[i].category };
        e.instrument = monoName;
        e.mono = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < vintagePolySounds().size(); ++i)
    {
        Entry e { vintagePolySounds()[i].name, vintagePolySounds()[i].category };
        e.instrument = polyName;
        e.poly = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < fmMatrixSounds().size(); ++i)
    {
        Entry e { fmMatrixSounds()[i].name, fmMatrixSounds()[i].category };
        e.instrument = fmMatrixName;
        e.fmMatrix = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < grandPolySounds().size(); ++i)
    {
        Entry e { grandPolySounds()[i].name, grandPolySounds()[i].category };
        e.instrument = grandName;
        e.grand = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < morphLeadSounds().size(); ++i)
    {
        Entry e { morphLeadSounds()[i].name, morphLeadSounds()[i].category };
        e.instrument = morphName;
        e.morph = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < hyperSynthSounds().size(); ++i)
    {
        Entry e { hyperSynthSounds()[i].name, hyperSynthSounds()[i].category };
        e.instrument = hyperName;
        e.hyper = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < patchSynthSounds().size(); ++i)
    {
        Entry e { patchSynthSounds()[i].name, patchSynthSounds()[i].category };
        e.instrument = patchName;
        e.patch = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < pinSynthSounds().size(); ++i)
    {
        Entry e { pinSynthSounds()[i].name, pinSynthSounds()[i].category };
        e.instrument = pinName;
        e.pin = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < duoSynthSounds().size(); ++i)
    {
        Entry e { duoSynthSounds()[i].name, duoSynthSounds()[i].category };
        e.instrument = duoName;
        e.duo = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < binauralSounds().size(); ++i)
    {
        Entry e { binauralSounds()[i].name, binauralSounds()[i].category };
        e.instrument = binauralName;
        e.binaural = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < computerChipSounds().size(); ++i)
    {
        Entry e { computerChipSounds()[i].name, computerChipSounds()[i].category };
        e.instrument = computerChipName;
        e.computerChip = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < console8Sounds().size(); ++i)
    {
        Entry e { console8Sounds()[i].name, console8Sounds()[i].category };
        e.instrument = console8Name;
        e.console8 = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < console16Sounds().size(); ++i)
    {
        Entry e { console16Sounds()[i].name, console16Sounds()[i].category };
        e.instrument = console16Name;
        e.console16 = (int) i;
        list.push_back (std::move (e));
    }
    const auto addModelled = [this] (const auto& sounds, const char* instrument)
    {
        for (size_t i = 0; i < sounds.size(); ++i)
        {
            Entry e { sounds[i].name, sounds[i].category };
            e.instrument = instrument;
            e.modelled = (int) i;
            list.push_back (std::move (e));
        }
    };
    addModelled (pianoSounds(), pianoName);
    addModelled (guitarSounds(), guitarName);
    addModelled (bassSounds(), bassName);
    addModelled (voiceSounds(), voiceName);
    for (const auto& later : laterInstruments()) addModelled (later.sounds(), later.name);
    for (size_t i = 0; i < atomicSounds().size(); ++i)
    {
        Entry e { atomicSounds()[i].name, atomicSounds()[i].category };
        e.instrument = atomicName;
        e.atomic = (int) i;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < pipeOrganSounds().size(); ++i)
    {
        Entry e { pipeOrganSounds()[i].name, pipeOrganSounds()[i].category };
        e.instrument = pipeName;
        e.pipe = (int) i;
        list.push_back (std::move (e));
    }
    {
        Entry e { playerName, playerName };
        e.instrument = playerName;
        e.player = 0;
        list.push_back (std::move (e));
    }
    for (size_t i = 0; i < vocoderSounds().size(); ++i)
    {
        Entry e { vocoderSounds()[i].name, vocoderName };
        e.instrument = vocoderName;
        e.vocoder = (int) i;
        list.push_back (std::move (e));
    }
    for (const auto& f : folder.getChildFile ("DX7").findChildFiles (juce::File::findFiles, false, "*.syx"))
    {
        juce::MemoryBlock data;
        if (! f.loadFileAsData (data)) continue;
        const auto voices = DxVoice::readSysex (data);
        juce::StringArray taken;
        for (size_t i = 0; i < voices.size(); ++i)
        {
            Entry e { voices[i].name, f.getFileNameWithoutExtension() };
            for (int n = 2; taken.contains (e.name); ++n) e.name = voices[i].name + " (" + juce::String (n) + ")"; // names identify sounds
            taken.add (e.name);
            e.file = f;
            e.instrument = fmName;
            e.cartridge = (int) i;
            list.push_back (std::move (e));
        }
    }

    for (const auto& format : preset::formats())
        for (const auto& f : folder.getChildFile ("Imports").getChildFile (format.id).findChildFiles (juce::File::findFiles, false, "*.bank"))
        {
            juce::MemoryBlock data;
            if (f.getSize() > 2 * preset::largestFile || ! f.loadFileAsData (data)) continue;
            const auto names = preset::namesIn (data);
            std::set<juce::String> taken;
            for (int i = 0; i < names.size(); ++i)
            {
                Entry e { names[i], f.getFileNameWithoutExtension() };
                for (int n = 2; ! taken.insert (e.name).second; ++n) e.name = names[i] + " (" + juce::String (n) + ")";
                e.file = f;
                e.isKeysplit = preset::isKeysplit (format.kind);
                if (! e.isKeysplit) e.instrument = format.instrument;
                e.imported = i;
                list.push_back (std::move (e));
            }
        }

    // Every instrument in the player's SoundFonts is a sound like any other
    std::map<juce::String, KnownFont> fonts;
    std::set<juce::String> headings;
    for (const auto& e : list) headings.insert (e.category.toLowerCase()); // a file can have any name
    for (const auto& f : TakesSoundFont::listed())
    {
        const auto path = f.getFullPathName();
        auto& known = fonts[path];
        if (const auto before = knownFonts.find (path); before != knownFonts.end()) known = before->second;
        if (known.changed != f.getLastModificationTime() || known.size != f.getSize())
        {
            std::shared_ptr<SoundFont> font;
            known = { f.getLastModificationTime(), f.getSize(), {} };
            if (SoundFont::open (f, font).wasOk()) known.list = font->list;
        }
        auto heading = f.getFileNameWithoutExtension();
        for (int n = 2; ! headings.insert (heading.toLowerCase()).second; ++n) heading = f.getFileNameWithoutExtension() + " " + juce::String (n);
        const auto isShort = known.list.size() <= 16; // it needs no families
        std::set<juce::String> taken;
        for (const auto& p : known.list)
        {
            Entry e { p.name, isShort ? heading : heading + ": " + familyOf (p.bank, p.program) };
            for (int n = 2; ! taken.insert (e.category + "\n" + e.name).second; ++n) e.name = p.name + " (" + juce::String (n) + ")";
            e.file = f;
            e.instrument = laterInstrument ("soundfont")->name;
            e.soundFont = p.bank * 128 + p.program;
            e.called = p.name;
            list.push_back (std::move (e));
        }
    }
    knownFonts = std::move (fonts);

    instrumentNames.clear();
    pluginNames.clear();
    instrumentNames.add (synthName);
    instrumentNames.add (ladderName);
    instrumentNames.add (polyName);
    instrumentNames.add (grandName);
    instrumentNames.add (morphName);
    instrumentNames.add (atomicName);
    instrumentNames.add (waveName);
    instrumentNames.add (supersawName);
    instrumentNames.add (hyperName);
    instrumentNames.add (patchName);
    instrumentNames.add (pinName);
    instrumentNames.add (bassLineName);
    instrumentNames.add (monoName);
    instrumentNames.add (duoName);
    instrumentNames.add (binauralName);
    instrumentNames.add (computerChipName);
    instrumentNames.add (console8Name);
    instrumentNames.add (console16Name);
    instrumentNames.add (fmName);
    instrumentNames.add (fmMatrixName);
    instrumentNames.add (vocoderName);
    for (const auto& s : sampledSounds())
        if (SampleStore::isInstalled (s.bank)) instrumentNames.addIfNotAlreadyThere (nameOfBank (s.bank));
    instrumentNames.add (playerName);
    instrumentNames.add (organName);
    instrumentNames.add (pipeName);
    instrumentNames.add (clavName);
    for (auto* name : { pianoName, guitarName, bassName, voiceName }) instrumentNames.add (name);
    for (const auto& later : laterInstruments()) instrumentNames.add (later.name);
    for (const auto& d : juce::SharedResourcePointer<PluginList>()->instruments())
    {
        Entry e { d.name, pluginCategory };
        if (instrumentNames.contains (e.name)) e.name << " (" << (d.manufacturerName.isEmpty() ? juce::String ("plugin") : d.manufacturerName) << ")";
        for (int n = 2; instrumentNames.contains (e.name); ++n) e.name = d.name + " (" + juce::String (n) + ")";
        e.instrument = e.name;
        e.plugin = PluginList::identify (d);
        instrumentNames.add (e.name);
        pluginNames.add (e.name);
        list.push_back (std::move (e));
    }

    // As the menu has them: group by group, and by name within each, so that they are easy to find
    {
        std::vector<std::pair<int, juce::String>> sorted;
        for (const auto& name : instrumentNames) sorted.emplace_back (groups().indexOf (groupOf (name)), name);
        std::stable_sort (sorted.begin(), sorted.end(), [] (const auto& a, const auto& b)
        {
            return a.first != b.first ? a.first < b.first : a.second.compareNatural (b.second) < 0;
        });
        instrumentNames.clear();
        for (const auto& s : sorted) instrumentNames.add (s.second);
    }

    std::stable_sort (list.begin(), list.end(), [] (const Entry& a, const Entry& b)
    {
        if (a.isUser() != b.isUser()) return a.isUser();
        if (const auto c = a.category.compareNatural (b.category); c != 0) return c < 0;
        return a.name.compareNatural (b.name) < 0;
    });
}

juce::StringArray PatchLibrary::categories() const
{
    juce::StringArray result;
    for (const auto& e : list) result.addIfNotAlreadyThere (e.category);
    return result;
}

int PatchLibrary::indexOf (const juce::String& name, const juce::String& category) const
{
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].name == name && list[i].category == category) return (int) i;
    return -1;
}

int PatchLibrary::defaultSound (const juce::String& instrument) const
{
    const auto first = [&] (auto matches)
    {
        const auto it = std::find_if (list.begin(), list.end(), [&] (const Entry& e) { return e.instrument == instrument && matches (e); });
        return it == list.end() ? -1 : (int) (it - list.begin());
    };
    if (const auto i = first ([&] (const Entry& e) { return ! e.isUser() && e.name == instrument; }); i >= 0) return i;
    if (const auto i = first ([] (const Entry& e) { return e.category == "Pads" || e.fm == 0 || e.vocoder == 0 || e.organ == 0 || e.ladder == 0 || e.wave == 0 || e.supersaw == 0 || e.bassLine == 0 || e.mono == 0 || e.poly == 0 || e.fmMatrix == 0 || e.grand == 0 || e.morph == 0 || e.hyper == 0 || e.patch == 0 || e.pin == 0 || e.atomic == 0 || e.duo == 0 || e.binaural == 0 || e.computerChip == 0 || e.console8 == 0 || e.console16 == 0 || e.pipe == 0; }); i >= 0) return i;
    return first ([] (const Entry&) { return true; });
}

juce::String PatchLibrary::groupOf (const juce::String& instrument) const
{
    if (pluginNames.contains (instrument)) return pluginCategory;
    const auto isIn = [&] (std::initializer_list<const char*> names) { return std::any_of (names.begin(), names.end(), [&] (const char* n) { return instrument == n; }); };
    if (const auto* later = laterInstrument (instrument)) return later->group;
    if (isIn ({ organName, pipeName, clavName, pianoName })) return "Organs and keys";
    if (isIn ({ guitarName, bassName })) return "Guitars and basses";
    if (isIn ({ computerChipName, console8Name, console16Name })) return "Synths: chiptune";
    if (isIn ({ ladderName, bassLineName, duoName, monoName, patchName, pinName })) return "Synths: analog monos";
    if (isIn ({ synthName, binauralName, grandName, polyName })) return "Synths: analog polys";
    if (isIn ({ fmName, fmMatrixName, waveName })) return "Synths: digital";
    if (isIn ({ atomicName, hyperName, morphName, supersawName })) return "Synths: virtual analog";
    if (isIn ({ voiceName, vocoderName })) return "Synths: voices";
    return "Samplers"; // the player's own recordings, and the sets of recordings, which have names of their own
}

int PatchLibrary::indexOfPlugin (const juce::PluginDescription& d) const
{
    const auto id = PluginList::identify (d);
    for (size_t i = 0; i < list.size(); ++i) if (list[i].plugin == id && ! list[i].isUser()) return (int) i;
    return -1;
}

bool PatchLibrary::load (int index, Chain& chain) const
{
    if (! open (index, chain)) return false;
    if (const auto& e = list[(size_t) index]; ! e.isUser() && ! e.isPreset && e.imported < 0 && e.soundFont < 0)
        if (const auto dB = levelOf (chain.instrument().info.id, e.name); dB != 0.0f)
            if (auto* v = chain.instrument().findParam ("volume")) v->set (Module::positionOf (*v, v->natural() + dB));
    return true;
}

bool PatchLibrary::open (int index, Chain& chain) const
{
    if (! juce::isPositiveAndBelow (index, (int) list.size())) return false;
    const auto& e = list[(size_t) index];
    if (e.isKeysplit) return false;

    if (e.isPreset)
    {
        const auto xml = juce::parseXMLIfTagMatches (e.file, "Module");
        auto* m = xml != nullptr ? chain.instrumentWithId (xml->getStringAttribute ("id")) : nullptr;
        if (m == nullptr || ! loadPreset (e.file, *m)) return false; // by its file: a plugin may be another than the one that is there
        m->enabled = true;
        chain.use (*m);
        return true;
    }

    if (e.isUser())
    {
        const auto xml = juce::parseXMLIfTagMatches (e.file, "Chain");
        if (xml == nullptr || saved::isNewer (*xml)) return false;
        chain.loadState (*xml, true);
        return true;
    }

    // What a ready-made sound brought with it goes with that sound
    for (int i = chain.numEffects(); --i >= 0;) if (chain.effectAt (i).cameWithSound) chain.removeEffect (i);
    if (auto* a = chain.arpeggiator(); a != nullptr && a->cameWithSound) { a->usePattern (Arpeggiator::readyMade()[0]); a->apply ({}); a->enabled = false; a->cameWithSound = false; }
    bringBeat (chain, e.name, laterInstrument (e.instrument) != nullptr && beatFor (e.name).isNotEmpty());

    if (e.soundFont >= 0)
    {
        auto* m = chain.instrumentWithId ("soundfont");
        auto* takes = dynamic_cast<TakesSoundFont*> (m);
        if (takes == nullptr || takes->play (e.file, { e.called, e.soundFont / 128, e.soundFont % 128 }).failed()) return false;
        m->apply ({});
        m->enabled = true;
        chain.use (*m);
        return true;
    }

    if (e.modelled >= 0)
    {
        const auto i = (size_t) e.modelled;
        Module* m = nullptr;
        if (const auto* later = laterInstrument (e.instrument))
        {
            m = chain.instrumentWithId (later->id);
            if (auto* takes = dynamic_cast<TakesSoundFont*> (m)) takes->closeFont(); // these are its own
            m->apply (later->sounds()[i].settings);
        }
        else if (e.instrument == pianoName) { m = &chain.piano(); m->apply (pianoSounds()[i].settings); }
        else if (e.instrument == voiceName) { m = &chain.voice(); m->apply (voiceSounds()[i].settings); chain.voice().setWords (voiceSounds()[i].words); }
        else
        {
            const auto isBass = e.instrument == bassName;
            const auto& s = (isBass ? bassSounds() : guitarSounds())[i];
            m = isBass ? &chain.bass() : &chain.guitar();
            m->apply (s.settings);
            if (! s.amplifier.empty())
                if (auto* amp = chain.addEffect ("amp", 0)) { amp->apply (s.amplifier); amp->cameWithSound = true; }
        }
        m->enabled = true;
        chain.use (*m);
        return true;
    }

    if (e.imported >= 0)
    {
        juce::MemoryBlock data;
        preset::Sound sound;
        const auto id = e.file.getParentDirectory().getFileName();
        const auto format = std::find_if (preset::formats().begin(), preset::formats().end(), [&] (const auto& f) { return id == f.id; });
        if (format == preset::formats().end() || ! e.file.loadFileAsData (data) || ! preset::unpack (data, e.imported, sound)) return false;
        Module* m = nullptr;
        switch (format->kind)
        {
            case preset::Kind::nordLead:
            case preset::Kind::nordLead3:
            case preset::Kind::nordLead4:
            case preset::Kind::nordLead4Set:
            case preset::Kind::synth1:   m = &chain.morphLead(); break;
            case preset::Kind::virus:    m = &chain.hyperSynth(); break;
            case preset::Kind::voyager:  m = &chain.ladder(); break;
            case preset::Kind::fm8:      m = &chain.fmMatrix(); break;
            case preset::Kind::micron:   m = &chain.atomic(); break;
            case preset::Kind::prophet5: m = &chain.vintagePoly(); break;
            case preset::Kind::cz:       m = chain.instrumentWithId ("phase"); break;
            case preset::Kind::obxf:
                if (! chain.synth().loadFxp (sound.data.getData(), sound.data.getSize())) return false;
                m = &chain.synth();
                break;
            case preset::Kind::dx7:
            {
                DxVoice v;
                if (sound.data.getSize() != v.data.size()) return false;
                for (int i = 0; i < DxVoice::size; ++i) v.data[(size_t) i] = (juce::uint8) juce::jlimit (0, DxVoice::limitOf (i), (int) (juce::uint8) sound.data[(size_t) i]);
                v.name = sound.name;
                chain.fm().load (v);
                m = &chain.fm();
                break;
            }
        }
        if (m != &chain.synth() && m != &chain.fm())
        {
            const auto settings = preset::settingsOf (format->kind, sound.data);
            if (settings.empty()) return false;
            m->apply (settings);
            if (m == &chain.morphLead()) chain.morphLead().setImpulses (preset::impulsesOf (format->kind, sound.data));
        }
        m->enabled = true;
        chain.use (*m);
        arpeggiate (chain, preset::arpeggioOf (format->kind, sound.data), preset::rhythmOf (format->kind, sound.data));
        if (const auto own = preset::effectsOf (format->kind, sound.data))
        {
            // They take the place of those there were, as with a sound of the player's own; a limiter at the end stays
            for (int i = chain.numEffects(); --i >= 0;)
                if (i < chain.numEffects() - 1 || chain.effectAt (i).info.id != "limiter") chain.removeEffect (i);
            for (const auto& effect : *own)
                if (auto* fx = chain.addEffect (effect.id, chain.numEffects())) fx->apply (effect.settings);
        }
        return true;
    }

    if (e.fm >= 0 || e.cartridge >= 0)
    {
        auto& m = chain.fm();
        if (e.fm >= 0) m.load (fmSounds()[(size_t) e.fm].voice, fmSounds()[(size_t) e.fm].volume);
        else
        {
            juce::MemoryBlock data;
            if (! e.file.loadFileAsData (data)) return false;
            const auto voices = DxVoice::readSysex (data);
            if (e.cartridge >= (int) voices.size()) return false;
            m.load (voices[(size_t) e.cartridge]);
        }
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.ladder >= 0)
    {
        auto& m = chain.ladder();
        m.apply (ladderSounds()[(size_t) e.ladder].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.organ >= 0)
    {
        const auto& s = organSounds()[(size_t) e.organ];
        auto& m = chain.organ();
        for (auto* p : m.params())
            if (p->spec.id != "pedalUse") p->reset(); // that is how somebody plays, not how it sounds
        m.setDrawbars (s.drawbars);
        for (const auto& [id, value] : s.settings) m.param (id).set (value);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.clav >= 0)
    {
        auto& m = chain.clav();
        for (auto* p : m.params()) p->reset();
        for (const auto& [id, value] : clavSounds()[(size_t) e.clav].settings) m.param (id).set (value);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.wave >= 0)
    {
        auto& m = chain.wave();
        m.apply (waveSounds()[(size_t) e.wave].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.supersaw >= 0)
    {
        auto& m = chain.supersaw();
        m.apply (supersawSounds()[(size_t) e.supersaw].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.morph >= 0)
    {
        auto& m = chain.morphLead();
        m.apply (morphLeadSounds()[(size_t) e.morph].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.hyper >= 0)
    {
        auto& m = chain.hyperSynth();
        m.apply (hyperSynthSounds()[(size_t) e.hyper].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.patch >= 0)
    {
        auto& m = chain.patchSynth();
        m.apply (patchSynthSounds()[(size_t) e.patch].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.pin >= 0)
    {
        auto& m = chain.pinSynth();
        m.apply (pinSynthSounds()[(size_t) e.pin].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.duo >= 0)
    {
        auto& m = chain.duoSynth();
        m.apply (duoSynthSounds()[(size_t) e.duo].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.binaural >= 0)
    {
        auto& m = chain.binaural();
        m.apply (binauralSounds()[(size_t) e.binaural].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.computerChip >= 0)
    {
        auto& m = chain.computerChip();
        m.apply (computerChipSounds()[(size_t) e.computerChip].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.console8 >= 0)
    {
        auto& m = chain.console8();
        m.apply (console8Sounds()[(size_t) e.console8].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.console16 >= 0)
    {
        auto& m = chain.console16();
        m.apply (console16Sounds()[(size_t) e.console16].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.atomic >= 0)
    {
        auto& m = chain.atomic();
        m.apply (atomicSounds()[(size_t) e.atomic].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.pipe >= 0)
    {
        auto& m = chain.pipeOrgan();
        m.apply (pipeOrganSounds()[(size_t) e.pipe].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.grand >= 0)
    {
        auto& m = chain.grandPoly();
        m.apply (grandPolySounds()[(size_t) e.grand].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.fmMatrix >= 0)
    {
        auto& m = chain.fmMatrix();
        m.apply (fmMatrixSounds()[(size_t) e.fmMatrix].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.poly >= 0)
    {
        auto& m = chain.vintagePoly();
        m.apply (vintagePolySounds()[(size_t) e.poly].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.mono >= 0)
    {
        auto& m = chain.monoSynth();
        m.apply (monoSynthSounds()[(size_t) e.mono].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.bassLine >= 0)
    {
        auto& m = chain.bassLine();
        m.apply (bassLineSounds()[(size_t) e.bassLine].settings);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.plugin.isNotEmpty())
    {
        const auto* d = juce::SharedResourcePointer<PluginList>()->find (e.plugin);
        if (d == nullptr) return false;
        auto& m = chain.plugin();
        const auto plugin = *d; // the list may change
        if (m.pluginName() != plugin.name || ! m.isRunning()) m.choose (plugin);
        m.enabled = true;
        chain.use (m);
        m.openWindow(); // where it is played with, in the way its makers meant
        return true;
    }

    if (e.player >= 0)
    {
        // Leaves alone what is on the keys, which may have been a lot of work. Its panel can clear them.
        auto& m = chain.player();
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.vocoder >= 0)
    {
        auto& m = chain.vocoder();
        const auto voice = m.voice(); // who is singing isn't part of the sound
        for (auto* p : m.params()) p->reset();
        for (const auto& [id, value] : vocoderSounds()[(size_t) e.vocoder].settings) m.param (id).set (value);
        m.setVoice (voice);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    if (e.sampled >= 0)
    {
        const auto& s = sampledSounds()[(size_t) e.sampled];
        auto& m = chain.sampler();
        for (auto* p : m.params()) p->reset();
        for (const auto& [id, value] : s.settings) m.param (id).set (value);
        m.setBank (s.bank);
        m.enabled = true;
        chain.use (m);
        return true;
    }

    juce::MemoryBlock data;
    const std::unique_ptr<juce::InputStream> in (factory->createStreamForEntry (e.zipIndex));
    if (in == nullptr) return false;
    in->readIntoMemoryBlock (data);
    if (! chain.synth().loadFxp (data.getData(), data.getSize())) return false;
    chain.use (chain.synth());
    return true;
}

int PatchLibrary::importPresets (preset::Kind kind, const juce::Array<juce::File>& files)
{
    const auto target = folder.getChildFile ("Imports").getChildFile (preset::formatOf (kind).id);
    juce::File first;
    for (const auto& f : files)
    {
        juce::MemoryBlock data;
        if (f.getSize() > preset::largestFile || ! f.loadFileAsData (data)) continue;
        for (const auto& bank : preset::read (kind, f.getFileName(), data))
        {
            // The same again is where it was. Others of that name are numbered, or they would mix with the sounds under it.
            const auto packed = preset::pack (bank.sounds);
            auto name = juce::File::createLegalFileName (bank.name).trim().trimCharactersAtEnd (". ");
            if (name.isEmpty()) name = preset::formatOf (kind).madeFor;
            auto copy = target.getChildFile (name + ".bank");
            const auto isSame = [&] { juce::MemoryBlock other; return copy.existsAsFile() && copy.loadFileAsData (other) && other == packed; };
            const auto isTaken = [&]
            {
                const auto category = copy.getFileNameWithoutExtension();
                return copy.exists() || std::any_of (list.begin(), list.end(), [&] (const Entry& e) { return category.equalsIgnoreCase (e.category); });
            };
            for (int n = 2; ! isSame() && isTaken(); ++n) copy = target.getChildFile (name + " " + juce::String (n) + ".bank");
            if (target.createDirectory().failed() || (! isSame() && ! copy.replaceWithData (packed.getData(), packed.getSize()))) continue;
            if (first == juce::File()) first = copy;
        }
    }
    rescan();
    for (size_t i = 0; i < list.size(); ++i)
        if (first != juce::File() && list[i].imported == 0 && list[i].file == first) return (int) i;
    return -1;
}

juce::String PatchLibrary::familyOf (int bank, int program)
{
    static constexpr const char* families[] { "Pianos", "Mallets and bells", "Organs", "Guitars", "Basses", "Strings", "Ensembles", "Brass",
                                              "Reeds", "Pipes", "Synth leads", "Synth pads", "Synth effects", "From around the world", "Percussion", "Sound effects" };
    return bank == 128 ? "Drum kits" : families[juce::jlimit (0, 127, program) / 8];
}

int PatchLibrary::addSoundFont (const juce::File& f, juce::String& why)
{
    std::shared_ptr<SoundFont> font;
    if (const auto r = SoundFont::open (f, font); r.failed()) { why = r.getErrorMessage(); return -1; }
    TakesSoundFont::addToList (f);
    rescan();
    for (const auto& first : font->list) // by bank and program
        for (size_t i = 0; i < list.size(); ++i)
            if (const auto& e = list[i]; e.soundFont == first.bank * 128 + first.program && e.called == first.name && e.file == f) return (int) i;
    why = "\"" + f.getFileName() + "\" couldn't be put in the list of sounds";
    return -1;
}

juce::File PatchLibrary::bankFile (const juce::String& category) const
{
    for (const auto& e : list)
        if (e.category == category && (e.imported >= 0 || e.cartridge >= 0 || e.soundFont >= 0)) return e.file;
    return {};
}

bool PatchLibrary::removeBank (const juce::String& category)
{
    const auto file = bankFile (category);
    if (file == juce::File()) return false;
    const auto isFont = std::any_of (list.begin(), list.end(), [&] (const Entry& e) { return e.soundFont >= 0 && e.file == file; });
    const auto gone = isFont ? TakesSoundFont::takeOffList (file) : removeFile (file);
    rescan();
    return gone;
}

bool PatchLibrary::load (int index, Keysplit& k) const
{
    if (! juce::isPositiveAndBelow (index, (int) list.size()) || ! list[(size_t) index].isKeysplit) return false;
    if (const auto& e = list[(size_t) index]; e.imported >= 0)
    {
        juce::MemoryBlock data;
        preset::Sound sound;
        const auto id = e.file.getParentDirectory().getFileName();
        const auto format = std::find_if (preset::formats().begin(), preset::formats().end(), [&] (const auto& f) { return id == f.id; });
        if (format == preset::formats().end() || ! e.file.loadFileAsData (data) || ! preset::unpack (data, e.imported, sound)) return false;
        const auto places = preset::partsOf (format->kind, sound.data);
        if (places.empty()) return false;

        // As a keysplit saved like this would be, so that nothing of what was there stays behind
        juce::XmlElement whole ("Keysplit");
        for (const auto& place : places)
        {
            auto* part = whole.createNewChildElement ("Module");
            part->setAttribute ("id", "part");
            part->setAttribute ("soundName", e.name + " " + place.name);
            part->setAttribute ("soundCategory", e.category);
            part->createNewChildElement ("Chain"); // empty: no effects
        }
        if (! k.loadState (whole)) return false;
        for (size_t i = 0; i < places.size() && i < k.parts().size(); ++i)
        {
            auto& part = *k.parts()[i];
            auto& m = part.chain.morphLead();
            part.setRange (places[i].low, places[i].high);
            m.apply (places[i].settings);
            m.setImpulses (places[i].impulses);
            arpeggiate (part.chain, places[i].arpeggio);
            m.enabled = true;
            part.chain.use (m);
            part.markClean();
        }
        return true;
    }
    const auto xml = juce::parseXML (list[(size_t) index].file);
    return xml != nullptr && k.loadState (*xml);
}

juce::File PatchLibrary::fileFor (const juce::String& name, bool keysplit) const
{
    return folder.getChildFile (juce::File::createLegalFileName (name) + (keysplit ? ".keysplit" : ".easykeys"));
}

juce::Result PatchLibrary::save (const juce::String& name, const Chain& c)    { return write (name, false, c.saveState()); }
juce::Result PatchLibrary::save (const juce::String& name, const Keysplit& k) { return write (name, true, k.saveState()); }

static juce::String keyOf (const juce::String& id, const juce::String& plugin) { return plugin.isEmpty() ? id : id + " " + plugin; }

juce::String PatchLibrary::presetKey (const Module& m)
{
    const auto* plugin = dynamic_cast<const PluginModule*> (&m);
    return keyOf (m.info.id, plugin != nullptr ? plugin->pluginName() : juce::String());
}

juce::File PatchLibrary::presetFile (const juce::String& name, const juce::String& key) const
{
    return folder.getChildFile ("Presets").getChildFile (juce::File::createLegalFileName (key))
                 .getChildFile (juce::File::createLegalFileName (name).trim() + ".preset");
}

juce::StringArray PatchLibrary::presetsOf (const juce::String& key) const
{
    juce::StringArray names;
    for (const auto& f : presetFile ("x", key).getParentDirectory().findChildFiles (juce::File::findFiles, false, "*.preset"))
        if (const auto xml = juce::parseXMLIfTagMatches (f, "Module"); xml != nullptr && keyOf (xml->getStringAttribute ("id"), xml->getStringAttribute ("plugin")) == key)
            names.add (xml->getStringAttribute ("name", f.getFileNameWithoutExtension()));
    names.sortNatural();
    return names;
}

juce::Result PatchLibrary::savePreset (const juce::String& name, const Module& m)
{
    if (juce::File::createLegalFileName (name).trim().isEmpty())
        return juce::Result::fail ("Give it a name that contains letters or numbers.");
    const auto file = presetFile (name, presetKey (m));
    if (const auto r = file.getParentDirectory().createDirectory(); r.failed())
        return r;

    // Only the sound: whether it is on, and what the keyboard controls, stay with wherever it is loaded
    auto xml = m.saveState();
    xml->setAttribute ("format", saved::neededFor (*xml));
    xml->setAttribute ("name", name);
    xml->removeAttribute ("enabled");
    xml->removeAttribute ("onCc");
    for (auto* p : xml->getChildWithTagNameIterator ("Param")) p->removeAttribute ("cc");
    xml->deleteAllChildElementsWithTagName ("Learned");
    xml->removeAttribute ("withSound");
    if (! xml->writeTo (file))
        return juce::Result::fail ("Could not write to " + file.getParentDirectory().getFullPathName());
    rescan();
    return juce::Result::ok();
}

bool PatchLibrary::loadPreset (const juce::String& name, Module& m) const
{
    return loadPreset (presetFile (name, presetKey (m)), m);
}

bool PatchLibrary::loadPreset (const juce::File& file, Module& m)
{
    const auto xml = juce::parseXMLIfTagMatches (file, "Module");
    if (xml == nullptr || xml->getStringAttribute ("id") != m.info.id || saved::isNewer (*xml)) return false;
    m.loadState (*xml, true);
    return true;
}

bool PatchLibrary::removePreset (const juce::String& name, const juce::String& key)
{
    const auto gone = removeFile (presetFile (name, key));
    rescan();
    return gone;
}

juce::Result PatchLibrary::write (const juce::String& name, bool keysplit, std::unique_ptr<juce::XmlElement> xml)
{
    if (juce::File::createLegalFileName (name).trim().isEmpty())
        return juce::Result::fail ("Give it a name that contains letters or numbers.");
    if (const auto r = folder.createDirectory(); r.failed())
        return r;

    xml->setAttribute ("name", name);
    if (! xml->writeTo (fileFor (name, keysplit))) // written to a temporary file first, then swapped in
        return juce::Result::fail ("Could not write to " + folder.getFullPathName());
    rescan();
    return juce::Result::ok();
}

} // namespace ek
