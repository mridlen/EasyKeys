#pragma once

#include "Module.h"
#include <mutex>

namespace ek
{
class ObxfModule;
class SamplerModule;
class FmModule;
class InputModule;
class VocoderModule;
class OrganModule;
class LadderModule;
class ClavModule;
class WaveModule;
class SupersawModule;
class BassLineModule;
class MonoSynthModule;
class VintagePolyModule;
class FmMatrixModule;
class GrandPolyModule;
class MorphLeadModule;
class HyperSynthModule;
class PatchSynthModule;
class PinSynthModule;
class AtomicModule;
class DuoSynthModule;
class BinauralModule;
class ComputerChipModule;
class Console8Module;
class Console16Module;
class PipeOrganModule;
class PianoModule;
class PluckedModule;
class VoiceModule;
class PlayerModule;
class PluginModule;
class Arpeggiator;
class Sequencer;
struct VoiceFeed;

/** An instrument or audio input followed by effects, in an order the player can change while playing. Or, for the whole
    song's mix, only the effects: what is in the buffer already goes through them. */
class Chain
{
public:
    enum class Source { instrument, audioInput, mix };
    explicit Chain (Source = Source::instrument);
    ~Chain(); // where the arpeggiator is known

    /** The instrument that is in use. Each other one is made when it is first asked for, below or by its id, and then stays
        ready with its own settings. Message thread, but this one. */
    /** Of the mix it only stands for what comes in, and does nothing. */
    Module& instrument() const noexcept                 { return *instruments[(size_t) current.load()]; }
    ObxfModule& synth() const noexcept;
    SamplerModule& sampler() const noexcept;
    FmModule& fm() const noexcept;
    VocoderModule& vocoder() const noexcept;
    OrganModule& organ() const noexcept;
    LadderModule& ladder() const noexcept;
    ClavModule& clav() const noexcept;
    WaveModule& wave() const noexcept;
    SupersawModule& supersaw() const noexcept;
    BassLineModule& bassLine() const noexcept;
    MonoSynthModule& monoSynth() const noexcept;
    VintagePolyModule& vintagePoly() const noexcept;
    FmMatrixModule& fmMatrix() const noexcept;
    GrandPolyModule& grandPoly() const noexcept;
    MorphLeadModule& morphLead() const noexcept;
    HyperSynthModule& hyperSynth() const noexcept;
    PatchSynthModule& patchSynth() const noexcept;
    PinSynthModule& pinSynth() const noexcept;
    AtomicModule& atomic() const noexcept;
    DuoSynthModule& duoSynth() const noexcept;
    BinauralModule& binaural() const noexcept;
    ComputerChipModule& computerChip() const noexcept;
    Console8Module& console8() const noexcept;
    Console16Module& console16() const noexcept;
    PipeOrganModule& pipeOrgan() const noexcept;
    PianoModule& piano() const noexcept;
    PluckedModule& guitar() const noexcept;
    PluckedModule& bass() const noexcept;
    VoiceModule& voice() const noexcept;
    PlayerModule& player() const noexcept;
    PluginModule& plugin() const noexcept;
    InputModule& input() const noexcept; // the only one there is in a chain for an audio input
    Arpeggiator* arpeggiator() const noexcept { return arp.get(); } // before the instrument; null for an audio input
    Sequencer* sequencer() const noexcept { return seq.get(); }    // between the two; null for an audio input
    void use (Module& instrument); // a plugin only runs while it is the one
    Module* instrumentWithId (const juce::String& id) const; // null if there is none
    // These don't make one that nobody has wanted yet, and say null instead
    VocoderModule* vocoderIfMade() const;
    PlayerModule* playerIfMade() const;
    PluginModule* pluginIfMade() const;
    void suspendPlugins(); // until they are chosen again, as the chain isn't used for now

    /** Any effects in any number up to this, the same one twice if need be. */
    static constexpr int maxEffects = 10;
    static const std::vector<ModuleInfo>& effectTypes(); // all there are, in the order they are usually used
    /** A new one of the built-in synths, by its id, on its own (for trying a sound out of sight); null for any other. */
    static std::unique_ptr<Module> makeSynth (const juce::String& id);
    static std::unique_ptr<Module> makeEffect (const juce::String& id); // the same for an effect
    int numEffects() const noexcept                     { return count (order); }
    Module& effectAt (int position) const;
    int positionOf (const Module& effect) const;        // -1 if it isn't in use

    // Adding and swapping give a new effect, switched on. Null if there is no room or no such
    // effect. What is taken out fades away, and its module is kept for the next time.
    Module* addEffect (const juce::String& type, int position); // "plugin-effect" gives an empty PluginModule
    Module* swapEffect (int position, const juce::String& type);
    Module* copyEffect (int position); // goes right after it, with the same settings
    void removeEffect (int position);
    void moveEffect (int from, int to);

    /** Clears the buffer and fills it with the chain's output. The vocoder hears `voices`. What
        there is before the effects goes to `dry`, in mono, if that is given. That of the mix changes what
        is in the buffer instead. Audio thread. */
    void render (juce::AudioBuffer<float>&, juce::MidiBuffer&, const VoiceFeed& voices, float* dry = nullptr);
    void render (juce::AudioBuffer<float>&, juce::MidiBuffer&); // with nobody singing
    bool isIdle() const noexcept { return count (playingOrder) == 0 && isSettled(); } // of the mix: no effects, so there is nothing to render. Audio thread.
    void prepare (double sampleRate, int maxBlock);

    /** Set while it plays on to catch up with the wheels, and nobody hears it. Audio thread. */
    bool isUnheard = false;

    /** For telling whether it may stop rendering for a while. Audio thread. */
    bool isBusy() const noexcept;
    bool wantsToPlay (const VoiceFeed&) const noexcept; // its sequencer has something to play, so that it must not sleep
    bool isSettled() const noexcept; // nothing is being swapped, and it makes sound only for keys
    juce::uint64 stamp() const noexcept; // another number after any setting has changed
    /** The same for the message thread: another number after anything has been changed there. */
    juce::uint64 edits() const noexcept;

    std::unique_ptr<juce::XmlElement> saveState() const;
    void loadState (const juce::XmlElement&, bool keepsLearned = false); // as for a module
    void forgetLearned();

private:
    const Source kind;
    // The order is packed into one word, so that the audio thread always sees a complete one:
    // six bits for the place in the pool of each effect, and above them how many there are.
    static int count (juce::uint64 order)              { return (int) (order >> 60); }
    static int slot (juce::uint64 order, int position) { return (int) ((order >> (6 * position)) & 0x3f); }
    static std::vector<int> unpack (juce::uint64 order);
    void setOrder (const std::vector<int>&);
    int provide (const juce::String& type, const std::vector<int>& alsoInUse); // a place in the pool, or -1

    static int placeOf (const juce::String& id); // -1 if there is none
    Module& made (int place) const;
    Module* madeAlready (int place) const;
    mutable std::vector<std::unique_ptr<Module>> instruments; // null until wanted
    mutable std::mutex making; // for what is made on the message thread while the sound card starts on another
    std::unique_ptr<Arpeggiator> arp;
    std::unique_ptr<Sequencer> seq;

    // Effects are made when first needed and then kept for reuse, so the audio thread and open
    // panels aren't left holding one that is gone. There is room for far more than are in use.
    static constexpr int poolSize = 64;
    std::array<std::unique_ptr<Module>, poolSize> effects;
    std::array<juce::uint32, poolSize> lastUsed {};
    juce::uint32 uses = 0;
    double rate = 0.0;
    int block = 0;
    std::atomic<int> current { 0 };
    std::atomic<juce::uint64> order { 0 };

    // Reordering swaps what each effect hears from one sample to the next, and so does
    // changing the instrument, so the output dips to silence around the change.
    juce::uint64 playingOrder = 0;

    // What the audio thread is using, and what it is about to. It announces an order, and only
    // takes it if it is still wanted after that; the message thread changes the order first and
    // then looks here. So whatever is in neither of these is safe to prepare for something else.
    std::atomic<juce::uint64> heard { 0 }, announced { 0 };
    int playingInstrument = 0;
    static constexpr int maxWaiting = 4096;
    juce::MidiBuffer waiting, nothing; // what was played while the instrument was being changed
    juce::SmoothedValue<float> duck { 1.0f };
};

/** Whether there is no NaN or infinity in it. */
bool isFinite (const juce::AudioBuffer<float>&);

} // namespace ek
