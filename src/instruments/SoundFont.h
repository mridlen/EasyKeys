#pragma once

#include <map>
#include <set>
#include <juce_audio_formats/juce_audio_formats.h>

namespace ek
{

/** A SoundFont (.sf2, or .sf3 with its recordings as Ogg Vorbis): a list of instruments, of which only the one that is wanted is read.
    Written from the SoundFont 2.04 specification. The file may be broken or worse: nothing in it is believed without looking. */
class SoundFont
{
public:
    /** The settings of a stretch of keys and velocities, as numbered in the specification, 7.1. */
    enum Setting { modLfoToPitch = 5, vibLfoToPitch, modEnvToPitch, filterHz, filterQ, modLfoToFilter, modEnvToFilter, modLfoToVolume = 13, panned = 17,
                   modLfoDelay = 21, modLfoSpeed, vibLfoDelay, vibLfoSpeed, modDelay, modAttack, modHold, modDecay, modSustain, modRelease, keyToModHold, keyToModDecay,
                   volDelay, volAttack, volHold, volDecay, volSustain, volRelease, keyToVolHold, keyToVolDecay, instrumentAt, keyRange = 43, velocityRange,
                   fixedKey = 46, fixedVelocity, attenuation, coarseTune = 51, fineTune, sampleAt, sampleModes, scaleTuning = 56, exclusiveClass, rootKey, numSettings = 61 };

    struct Sample
    {
        std::vector<juce::int16> data; // with a few of silence around it, so that reading between them needs no thought
        double rate = 44100.0;
        static constexpr int before = 4, after = 8;
        int size() const noexcept { return (int) data.size() - before - after; }
    };
    struct Zone
    {
        std::array<juce::int16, numSettings> set {};
        int lowKey = 0, highKey = 127, lowVelocity = 0, highVelocity = 127;
        int root = 60, correction = 0;                                // cents
        int start = 0, end = 0, loopStart = 0, loopEnd = 0;           // in the sample
        float velocityToLoudness = 960.0f, velocityToFilter = 0.0f;   // in centibels and cents, for the softest
        std::shared_ptr<const Sample> sample;
    };
    struct Instrument { juce::String name; std::vector<Zone> zones; size_t bytes() const; };
    struct Listed { juce::String name; int bank = 0, program = 0; };

    /** Reads what is in it, but no recordings. Says what is wrong with it, if anything. */
    static juce::Result open (const juce::File&, std::shared_ptr<SoundFont>&);

    juce::File file;
    juce::Time changed; // when the file last was, as it was opened
    std::vector<Listed> list; // by bank and program
    /** Reads one of them, or gives null if there isn't enough of it. Message thread. */
    std::shared_ptr<const Instrument> load (int index) const;

private:
    struct Header { juce::String name; juce::uint32 start = 0, end = 0, loopStart = 0, loopEnd = 0, rate = 44100; int root = 60, correction = 0, type = 1; };
    struct Bag { int gen = 0, mod = 0; };
    struct Gen { int what = 0; juce::int16 amount = 0; };
    struct Mod { int source = 0, to = 0, amount = 0, by = 0; };
    struct Named { juce::String name; int bank = 0, program = 0, bag = 0; };
    std::shared_ptr<const Sample> read (juce::InputStream&, const Header&) const;

    juce::int64 samplesAt = 0, samplesSize = 0;
    std::vector<Named> presets, instruments; // each with one more, that ends the last
    std::vector<Bag> presetBags, instrumentBags;
    std::vector<Gen> presetGens, instrumentGens;
    std::vector<Mod> instrumentMods;
    std::vector<Header> headers;
    std::vector<int> order;
};

/** An instrument that plays one. */
struct TakesSoundFont
{
    virtual ~TakesSoundFont() = default;
    virtual juce::Result setFont (const juce::File&) = 0; // message thread
    virtual juce::File font() const = 0;
    /** Plays one of a file's instruments, by its numbers and its name. Message thread. */
    virtual juce::Result play (const juce::File&, const SoundFont::Listed&) = 0;
    /** Back to the few that it has without a file. */
    virtual void closeFont() = 0;

    /** Where EasyKeys looks for those that aren't where a song says they are. */
    static juce::File folder();

    /** The SoundFonts whose instruments are in the list of sounds: those in the folder, and those elsewhere that the player added. */
    static juce::Array<juce::File> listed();
    static void addToList (const juce::File&);
    /** One elsewhere stays where it is; one in the folder goes to the Trash. */
    static bool takeOffList (const juce::File&);
};

} // namespace ek
