#pragma once

#include "../plugins/PluginList.h"
#include "PresetImport.h"
#include "../instruments/SoundFont.h"

namespace ek
{
class Chain;
class Keysplit;
class Module;

/** Factory sounds (built into the program) and the player's own sounds and keysplits (one
    file each). */
class PatchLibrary
{
public:
    struct Entry
    {
        juce::String name, category;
        int zipIndex = -1;   // factory
        juce::File file;     // user
        bool isKeysplit = false;
        int sampled = -1;    // factory, played by the sampler
        juce::String instrument; // what plays it, as the player knows it. Empty for keysplits.
        int fm = -1;         // factory, played by the FM synth
        int cartridge = -1;  // which voice of a DX7 file, as earlier versions kept them
        int imported = -1;   // which sound of an imported bank, which is the file
        int soundFont = -1;  // an instrument in a SoundFont, which is the file: its bank times 128, and its program
        juce::String called; // and its name there, which others can have too
        int organ = -1;      // factory, played by the organ
        int ladder = -1;     // factory, played by the 3-osc analog
        int clav = -1;       // factory, played by the clav
        int wave = -1;       // factory, played by the wavetable synth
        int supersaw = -1;   // factory, played by the supersaw
        int bassLine = -1;   // factory, played by the bass line
        int mono = -1;       // factory, played by the mono synth
        int poly = -1;       // factory, played by the vintage poly
        int fmMatrix = -1;   // factory, played by the FM matrix
        int grand = -1;      // factory, played by the grand poly
        int morph = -1;    // factory, played by the Morph Lead
        int hyper = -1;    // factory, played by the Hyper Synth
        int patch = -1;    // factory, played by the Patch Synth
        int pipe = -1;     // factory, played by the Pipe Organ
        int pin = -1;      // factory, played by the Pin Synth
        int atomic = -1;      // factory, played by the Atomic Galaxy
        int duo = -1;      // factory, played by the Duophonic Synth
        int binaural = -1; // factory, played by the Binaural Poly
        int computerChip = -1; // factory, played by the 8-Bit Computer
        int console8 = -1; // factory, played by the 8-Bit Console
        int console16 = -1; // factory, played by the 16-Bit Console
        int modelled = -1; // factory, played by the piano, the guitar, the bass or the Talking Synth
        int player = -1;     // factory, for the player's own recordings
        juce::String plugin; // which one, for an external instrument
        int vocoder = -1;    // factory, played by the vocoder
        bool isPreset = false; // the player's own, of one instrument only: file holds it
        bool isUser() const { return zipIndex < 0 && sampled < 0 && fm < 0 && cartridge < 0 && imported < 0 && soundFont < 0 && vocoder < 0 && organ < 0 && ladder < 0 && clav < 0 && wave < 0 && supersaw < 0 && bassLine < 0 && mono < 0 && poly < 0 && fmMatrix < 0 && grand < 0 && morph < 0 && hyper < 0 && patch < 0 && pipe < 0 && pin < 0 && atomic < 0 && duo < 0 && binaural < 0 && computerChip < 0 && console8 < 0 && console16 < 0 && modelled < 0 && player < 0 && plugin.isEmpty(); }
    };

    static constexpr const char* userCategory = "My sounds";
    static constexpr const char* keysplitCategory = "My keysplits";

    explicit PatchLibrary (juce::File userFolder);

    const std::vector<Entry>& entries() const noexcept { return list; }
    juce::StringArray categories() const;
    int indexOf (const juce::String& name, const juce::String& category) const;

    /** Everything that can be played, in the order to offer it: group by group, by name within each. */
    const juce::StringArray& instruments() const noexcept { return instrumentNames; }
    /** Which of these the menu puts it under: one of groups(). */
    juce::String groupOf (const juce::String& instrument) const;
    static juce::StringArray groups()
    {
        // By name. The synths are by how they make their sound: by mono and poly it would be few against many, as several play both ways
        return { "Brass, winds and strings", "Drum machines", "Guitars and basses", "Mallets and bells", "Organs and keys", pluginCategory, "Samplers",
                 "Synths: analog monos", "Synths: analog polys", "Synths: chiptune", "Synths: digital", "Synths: virtual analog", "Synths: voices" };
    }
    bool isPlugin (const juce::String& instrument) const { return pluginNames.contains (instrument); }
    int indexOfPlugin (const juce::PluginDescription&) const; // its entry, -1 if it isn't there
    int defaultSound (const juce::String& instrument) const; // an index, or -1

    /** Factory sounds replace the instrument only. The player's own sounds were saved with
        their effects, so they bring those back too. */
    bool load (int index, Chain&) const;
    bool load (int index, Keysplit&) const;

    /** Adds sounds made for other instruments to the library, under the name of their file or folder.
        Returns the index of the first, or -1 if there is nothing in them. */
    int importPresets (preset::Kind, const juce::Array<juce::File>&);
    /** The file an imported bank (or DX7 cartridge) came from, if the sounds under this heading are one; else none. */
    juce::File bankFile (const juce::String& category) const;
    /** The sixteen families of General MIDI, by eights, and the drum kits. */
    static juce::String familyOf (int bank, int program);
    /** Puts a SoundFont's instruments in the list of sounds. Gives the index of the first, or -1 if it isn't one: why says so. */
    int addSoundFont (const juce::File&, juce::String& why);
    /** Takes an imported bank out of the list, its file going to the Trash. A SoundFont that was added from elsewhere stays where it is. */
    bool removeBank (const juce::String& category);
    static constexpr const char* synthName = "OB Analog";
    static constexpr const char* fmName = "FM Digital";
    static constexpr const char* organName = "Tonewheel Organ";
    static constexpr const char* ladderName = "3-Osc Analog";
    static constexpr const char* clavName = "Electric Clav";
    static constexpr const char* waveName = "Wavetable Synth";
    static constexpr const char* supersawName = "Supersaw";
    static constexpr const char* bassLineName = "Bass Line";
    static constexpr const char* monoName = "Mono Synth";
    static constexpr const char* polyName = "Vintage Poly";
    static constexpr const char* fmMatrixName = "FM Matrix";
    static constexpr const char* grandName = "Grand Poly";
    static constexpr const char* morphName = "Morph Lead";
    static constexpr const char* hyperName = "Hyper Synth";
    static constexpr const char* patchName = "Patch Synth";
    static constexpr const char* pinName = "Pin Synth";
    static constexpr const char* atomicName = "Atomic Galaxy";
    static constexpr const char* duoName = "Duophonic Synth";
    static constexpr const char* binauralName = "Binaural Poly";
    static constexpr const char* computerChipName = "8-Bit Computer";
    static constexpr const char* console8Name = "8-Bit Console";
    static constexpr const char* console16Name = "16-Bit Console";
    static constexpr const char* pipeName = "Pipe Organ";
    static constexpr const char* pianoName = "Modelled Piano";
    static constexpr const char* guitarName = "Modelled Guitar";
    static constexpr const char* bassName = "Modelled Bass";
    static constexpr const char* voiceName = "Talking Synth";
    static constexpr const char* playerName = "Sample Player";
    static constexpr const char* pluginCategory = "Plugins";
    static constexpr const char* vocoderName = "Vocoder";

    /** Presets: the settings of one instrument or effect, saved under a name from its panel. Loading one
        changes only that, and keeps what the player's keyboard controls. Those of instruments are also
        sounds in the list, under a heading of their own for each instrument. */
    /** What presets are kept under: what a module is, and for a plugin which plugin. */
    static juce::String presetKey (const Module&);
    juce::StringArray presetsOf (const juce::String& key) const;
    juce::Result savePreset (const juce::String& name, const Module&);
    bool loadPreset (const juce::String& name, Module&) const;
    static bool loadPreset (const juce::File&, Module&);
    bool presetExists (const juce::String& name, const juce::String& key) const { return presetFile (name, key).existsAsFile(); }
    bool removePreset (const juce::String& name, const juce::String& key); // to the Trash
    static juce::String presetCategory (const juce::String& instrument) { return "My " + instrument + " presets"; }
    /** What the player knows an instrument by, from its saved settings; empty for an effect. */
    static juce::String instrumentOf (const juce::XmlElement& module);

    /** Saves under a name, replacing one of the same kind with the same name. */
    juce::Result save (const juce::String& name, const Chain&);
    juce::Result save (const juce::String& name, const Keysplit&);
    bool exists (const juce::String& name, bool keysplit) const { return fileFor (name, keysplit).existsAsFile(); }
    void rescan();

private:
    bool open (int index, Chain&) const; // load() without the levelling
    juce::File fileFor (const juce::String& name, bool keysplit) const;
    juce::File presetFile (const juce::String& name, const juce::String& key) const;
    juce::Result write (const juce::String& name, bool keysplit, std::unique_ptr<juce::XmlElement>);

    juce::File folder;
    std::unique_ptr<juce::ZipFile> factory;
    std::vector<Entry> list;
    struct KnownFont { juce::Time changed; juce::int64 size = 0; std::vector<SoundFont::Listed> list; };
    std::map<juce::String, KnownFont> knownFonts; // so that they are only read again when they have changed
    juce::StringArray instrumentNames, pluginNames;
    juce::SharedResourcePointer<PluginList> plugins; // stays for as long as this does
};

} // namespace ek
