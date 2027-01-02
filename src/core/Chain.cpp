#include "Chain.h"
#include "SavedFormat.h"
#include "../effects/Effects.h"
#include "../effects/Convolution.h"
#include "../effects/DelayAdvanced.h"
#include "../effects/Equalizers.h"
#include "../effects/InputModule.h"
#include "../effects/Rotary.h"
#include "../instruments/ClavModule.h"
#include "../instruments/FmModule.h"
#include "../instruments/LadderModule.h"
#include "../instruments/ObxfModule.h"
#include "../instruments/OrganModule.h"
#include "../instruments/PlayerModule.h"
#include "../instruments/PluginModule.h"
#include "../instruments/SamplerModule.h"
#include "../instruments/VocoderModule.h"
#include "../effects/VocoderEffect.h"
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
#include "../instruments/PianoModule.h"
#include "../instruments/Later.h"
#include "../instruments/PluckedModule.h"
#include "../instruments/VoiceModule.h"
#include "../effects/Arpeggiator.h"
#include "../effects/Sequencer.h"

namespace ek
{

namespace
{
struct Kind
{
    juce::String id;
    std::unique_ptr<Module> (*make)();
};

template <typename T> std::unique_ptr<Module> make() { return std::make_unique<T>(); }

/** Every instrument there is, in the order that the names below count on. */
const std::vector<Kind>& kinds()
{
    static const auto all = []
    {
        std::vector<Kind> v {
            { "obxf", make<ObxfModule> },
            { "sampler", make<SamplerModule> },
            { "fm", make<FmModule> },
            { "vocoder", make<VocoderModule> },
            { "organ", make<OrganModule> },
            { "ladder", make<LadderModule> },
            { "clav", make<ClavModule> },
            { "wave", make<WaveModule> },
            { "player", make<PlayerModule> },
            { "plugin", make<PluginModule> },
            { "supersaw", make<SupersawModule> },
            { "bassline", make<BassLineModule> },
            { "mono", make<MonoSynthModule> },
            { "poly", make<VintagePolyModule> },
            { "fmmatrix", make<FmMatrixModule> },
            { "grand", make<GrandPolyModule> },
            { "morph", make<MorphLeadModule> },
            { "hyper", make<HyperSynthModule> },
            { "patch", make<PatchSynthModule> },
            { "pipe", make<PipeOrganModule> },
            { "pin", make<PinSynthModule> },
            { "duo", make<DuoSynthModule> },
            { "atomic", make<AtomicModule> },
            { "binaural", make<BinauralModule> },
            { "computer8", make<ComputerChipModule> },
            { "console8", make<Console8Module> },
            { "console16", make<Console16Module> },
            { "piano", make<PianoModule> },
            { "guitar", make<GuitarModule> },
            { "bass", make<BassModule> },
            { "voice", make<VoiceModule> }
        };
        for (const auto& later : laterInstruments()) v.push_back ({ later.id, later.make });
        return v;
    }();
    return all;
}

constexpr int vocoderAt = 3, playerAt = 8, pluginAt = 9;

/** Stands where the instrument would, in the chain of the whole mix. */
struct MixModule final : Module
{
    MixModule() : Module ({ "mix", "Whole song", "Every layout, the audio inputs and the backing track", 0xffe8e4da, true }) {}
    std::vector<Page> panel() override { return {}; }
    void prepareToPlay (double, int) override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    using AudioProcessor::processBlock;
};
} // namespace

int Chain::placeOf (const juce::String& id)
{
    const auto& all = kinds();
    for (size_t i = 0; i < all.size(); ++i) if (all[i].id == id) return (int) i;
    return -1;
}

/** Made when it is first wanted, as a song may have hundreds of sounds and each plays only one. It then stays, with its settings.
    Message thread; the audio thread only looks at the one that has been chosen. */
Module& Chain::made (int i) const
{
    auto& m = instruments[(size_t) i];
    if (m == nullptr)
    {
        const std::scoped_lock l (making); // the sound card may start meanwhile, and prepares what there is
        auto fresh = kinds()[(size_t) i].make();
        if (rate > 0.0) fresh->prepare (rate, block);
        m = std::move (fresh);
    }
    return *m;
}

Chain::Chain (Source source) : kind (source)
{
    if (source == Source::mix)
    {
        instruments.push_back (std::make_unique<MixModule>());
        return; // no effects until the player adds some
    }
    if (source == Source::audioInput)
    {
        instruments.push_back (std::make_unique<InputModule>());
    }
    else
    {
        instruments.resize (kinds().size());
        made (0);
        arp = std::make_unique<Arpeggiator>();
        seq = std::make_unique<Sequencer>();
        seq->nameOfKey = [this] (int key) { return instrument().keyName (key); };
        seq->drumKeys = [this] { return instrument().drumKeys(); };
    }

    std::vector<int> usual;
    for (auto* type : { "drive", "eq", "chorus", "delay", "reverb", "limiter" })
    {
        usual.push_back (provide (type, usual));
        const juce::String t (type);
        effects[(size_t) usual.back()]->enabled = t == "limiter" || (source == Source::instrument && t == "reverb");
    }
    setOrder (usual);
    heard = announced = playingOrder = order;
}

static constexpr std::unique_ptr<Module> (*makers[])() { createCompressor, createWah, createDrive, createAmplifier, createEq, createVocoder, createPhaser,
                                                         createChorus, createRotary, createTremolo, createDelay, createReverb,
                                                         createConvolution, createTape, createLimiter,
                                                         createFlanger, createCrusher, createShifter, createHarmonizer, createShimmer, createGrainDelay, createLooper, createAnalogColor, createPedalboard, createFilter,
                                                         createSliderEq, createParametricEq, createDelayAdvanced };

Chain::~Chain() = default;

std::unique_ptr<Module> Chain::makeSynth (const juce::String& id)
{
    if (const auto* later = laterInstrument (id)) return later->make();
    if (id == "obxf")     return std::make_unique<ObxfModule>();
    if (id == "fm")       return std::make_unique<FmModule>();
    if (id == "ladder")   return std::make_unique<LadderModule>();
    if (id == "wave")     return std::make_unique<WaveModule>();
    if (id == "supersaw") return std::make_unique<SupersawModule>();
    if (id == "bassline") return std::make_unique<BassLineModule>();
    if (id == "mono")     return std::make_unique<MonoSynthModule>();
    if (id == "poly")     return std::make_unique<VintagePolyModule>();
    if (id == "fmmatrix") return std::make_unique<FmMatrixModule>();
    if (id == "grand")    return std::make_unique<GrandPolyModule>();
    if (id == "morph")    return std::make_unique<MorphLeadModule>();
    if (id == "hyper")    return std::make_unique<HyperSynthModule>();
    if (id == "patch")    return std::make_unique<PatchSynthModule>();
    if (id == "pin")      return std::make_unique<PinSynthModule>();
    if (id == "atomic")    return std::make_unique<AtomicModule>();
    if (id == "duo")       return std::make_unique<DuoSynthModule>();
    if (id == "binaural") return std::make_unique<BinauralModule>();
    if (id == "computer8") return std::make_unique<ComputerChipModule>();
    if (id == "console8") return std::make_unique<Console8Module>();
    if (id == "console16") return std::make_unique<Console16Module>();
    return {};
}

const std::vector<ModuleInfo>& Chain::effectTypes()
{
    static const auto all = [] { std::vector<ModuleInfo> v; for (auto* make : makers) v.push_back (make()->info); return v; }();
    return all;
}

std::unique_ptr<Module> Chain::makeEffect (const juce::String& id)
{
    const auto& types = effectTypes();
    for (size_t i = 0; i < types.size(); ++i) if (types[i].id == id) return makers[i]();
    return {};
}

int Chain::provide (const juce::String& type, const std::vector<int>& alsoInUse)
{
    const auto now = unpack (order), still = unpack (heard), next = unpack (announced);
    const auto isFree = [&] (int i)
    {
        for (auto* v : { &now, &still, &next, &alsoInUse }) if (std::find (v->begin(), v->end(), i) != v->end()) return false;
        return true;
    };
    int place = -1;
    for (int i = 0; i < poolSize && place < 0; ++i)
        if (effects[(size_t) i] != nullptr && effects[(size_t) i]->info.id == type && isFree (i)) place = i;

    if (place < 0)
    {
        const auto& types = effectTypes();
        const auto known = std::find_if (types.begin(), types.end(), [&] (auto& t) { return t.id == type; });
        if (known == types.end() && type != "plugin-effect") return -1;
        for (int i = 0; i < poolSize && place < 0; ++i) if (effects[(size_t) i] == nullptr) place = i;
        if (place < 0) // only after using dozens; then the one that has been idle for longest goes
            for (int i = 0; i < poolSize; ++i)
                if (isFree (i) && (place < 0 || lastUsed[(size_t) i] < lastUsed[(size_t) place])) place = i;
        auto fresh = known == types.end() ? std::make_unique<PluginModule> (true) : makers[known - types.begin()]();
        const std::scoped_lock l (making);
        effects[(size_t) place] = std::move (fresh);
    }

    auto& m = *effects[(size_t) place];
    m.apply ({});
    m.forgetLearned();
    m.enabled = true;
    m.cameWithSound = false;
    if (rate > 0.0) m.prepare (rate, block);
    return place;
}

ObxfModule& Chain::synth() const noexcept      { return static_cast<ObxfModule&> (made (0)); }
SamplerModule& Chain::sampler() const noexcept { return static_cast<SamplerModule&> (made (1)); }
FmModule& Chain::fm() const noexcept           { return static_cast<FmModule&> (made (2)); }
VocoderModule& Chain::vocoder() const noexcept { return static_cast<VocoderModule&> (made (3)); }
OrganModule& Chain::organ() const noexcept     { return static_cast<OrganModule&> (made (4)); }
LadderModule& Chain::ladder() const noexcept     { return static_cast<LadderModule&> (made (5)); }
ClavModule& Chain::clav() const noexcept       { return static_cast<ClavModule&> (made (6)); }
WaveModule& Chain::wave() const noexcept       { return static_cast<WaveModule&> (made (7)); }
PlayerModule& Chain::player() const noexcept   { return static_cast<PlayerModule&> (made (8)); }
PluginModule& Chain::plugin() const noexcept   { return static_cast<PluginModule&> (made (9)); }
SupersawModule& Chain::supersaw() const noexcept { return static_cast<SupersawModule&> (made (10)); }
BassLineModule& Chain::bassLine() const noexcept { return static_cast<BassLineModule&> (made (11)); }
MonoSynthModule& Chain::monoSynth() const noexcept { return static_cast<MonoSynthModule&> (made (12)); }
VintagePolyModule& Chain::vintagePoly() const noexcept { return static_cast<VintagePolyModule&> (made (13)); }
FmMatrixModule& Chain::fmMatrix() const noexcept { return static_cast<FmMatrixModule&> (made (14)); }
GrandPolyModule& Chain::grandPoly() const noexcept { return static_cast<GrandPolyModule&> (made (15)); }
MorphLeadModule& Chain::morphLead() const noexcept { return static_cast<MorphLeadModule&> (made (16)); }
HyperSynthModule& Chain::hyperSynth() const noexcept { return static_cast<HyperSynthModule&> (made (17)); }
PatchSynthModule& Chain::patchSynth() const noexcept { return static_cast<PatchSynthModule&> (made (18)); }
PipeOrganModule& Chain::pipeOrgan() const noexcept { return static_cast<PipeOrganModule&> (made (19)); }
PinSynthModule& Chain::pinSynth() const noexcept { return static_cast<PinSynthModule&> (made (20)); }
AtomicModule& Chain::atomic() const noexcept { return static_cast<AtomicModule&> (made (22)); }
DuoSynthModule& Chain::duoSynth() const noexcept { return static_cast<DuoSynthModule&> (made (21)); }
BinauralModule& Chain::binaural() const noexcept { return static_cast<BinauralModule&> (made (23)); }
ComputerChipModule& Chain::computerChip() const noexcept { return static_cast<ComputerChipModule&> (made (24)); }
Console8Module& Chain::console8() const noexcept { return static_cast<Console8Module&> (made (25)); }
Console16Module& Chain::console16() const noexcept { return static_cast<Console16Module&> (made (26)); }
PianoModule& Chain::piano() const noexcept { return static_cast<PianoModule&> (made (27)); }
PluckedModule& Chain::guitar() const noexcept { return static_cast<PluckedModule&> (made (28)); }
PluckedModule& Chain::bass() const noexcept { return static_cast<PluckedModule&> (made (29)); }
VoiceModule& Chain::voice() const noexcept { return static_cast<VoiceModule&> (made (30)); }
InputModule& Chain::input() const noexcept     { return static_cast<InputModule&> (*instruments[0]); }

Module* Chain::instrumentWithId (const juce::String& id) const
{
    if (instruments.size() < 2) return instruments[0]->info.id == id ? instruments[0].get() : nullptr;
    const auto i = placeOf (id);
    return i >= 0 ? &made (i) : nullptr;
}

Module* Chain::madeAlready (int i) const { return i < (int) instruments.size() ? instruments[(size_t) i].get() : nullptr; }
VocoderModule* Chain::vocoderIfMade() const { return static_cast<VocoderModule*> (madeAlready (vocoderAt)); }
PlayerModule* Chain::playerIfMade() const   { return static_cast<PlayerModule*> (madeAlready (playerAt)); }
PluginModule* Chain::pluginIfMade() const   { return static_cast<PluginModule*> (madeAlready (pluginAt)); }

void Chain::use (Module& m)
{
    for (size_t i = 0; i < instruments.size(); ++i)
        if (instruments[i].get() == &m) { current = (int) i; if (seq != nullptr) seq->forDrums = ! m.drumKeys().empty(); }
    if (instruments.size() < 2) return; // an audio input
    if (auto* p = pluginIfMade()) { if (&m == p) p->wake(); else p->suspend(); }
    m.chosen(); // what is big is made only when it is played, such as the pipe organ
}

Module& Chain::effectAt (int position) const { return *effects[(size_t) slot (order, position)]; }

int Chain::positionOf (const Module& m) const
{
    for (int i = 0; i < numEffects(); ++i) if (&effectAt (i) == &m) return i;
    return -1;
}

std::vector<int> Chain::unpack (juce::uint64 order)
{
    std::vector<int> v;
    for (int i = 0; i < count (order); ++i) v.push_back (slot (order, i));
    return v;
}

void Chain::setOrder (const std::vector<int>& v)
{
    ++uses;
    for (auto i : unpack (order)) lastUsed[(size_t) i] = uses;
    for (auto i : v)              lastUsed[(size_t) i] = uses;
    auto packed = (juce::uint64) v.size() << 60;
    for (size_t i = 0; i < v.size(); ++i) packed |= (juce::uint64) v[i] << (6 * i);
    order = packed;

    // Plugins run only while they are in use, as each takes a program and its memory
    for (int i = 0; i < poolSize; ++i)
        if (auto* p = dynamic_cast<PluginModule*> (effects[(size_t) i].get()))
        {
            if (std::find (v.begin(), v.end(), i) != v.end()) p->wake();
            else                                               p->suspend();
        }
}

void Chain::suspendPlugins()
{
    if (auto* p = pluginIfMade()) p->suspend();
    for (auto& m : effects) if (auto* p = dynamic_cast<PluginModule*> (m.get())) p->suspend();
}

Module* Chain::addEffect (const juce::String& type, int position)
{
    auto v = unpack (order);
    if ((int) v.size() >= maxEffects) return nullptr;
    const auto i = provide (type, {});
    if (i < 0) return nullptr;
    // Added at the end, it goes before a limiter there, so that the limiter still hears everything
    position = juce::jlimit (0, (int) v.size(), position);
    if (position == (int) v.size() && ! v.empty() && effects[(size_t) v.back()]->info.id == "limiter" && type != "limiter") --position;
    v.insert (v.begin() + position, i);
    setOrder (v);
    return effects[(size_t) i].get();
}

Module* Chain::swapEffect (int position, const juce::String& type)
{
    auto v = unpack (order);
    if (! juce::isPositiveAndBelow (position, (int) v.size())) return nullptr;
    const auto i = provide (type, {});
    if (i < 0) return nullptr;
    v[(size_t) position] = i;
    setOrder (v);
    return effects[(size_t) i].get();
}

Module* Chain::copyEffect (int position)
{
    if (! juce::isPositiveAndBelow (position, numEffects()) || numEffects() >= maxEffects) return nullptr;
    const auto& from = effectAt (position);
    const auto i = provide (from.info.id, {});
    if (i < 0) return nullptr;
    auto& copy = *effects[(size_t) i];
    copy.loadState (*from.saveState());
    if (rate > 0.0) copy.prepare (rate, block); // starts with its settings rather than gliding to them
    auto v = unpack (order);
    v.insert (v.begin() + position + 1, i);
    setOrder (v);
    return &copy;
}

void Chain::removeEffect (int position)
{
    auto v = unpack (order);
    if (! juce::isPositiveAndBelow (position, (int) v.size())) return;
    v.erase (v.begin() + position);
    setOrder (v);
}

void Chain::moveEffect (int from, int to)
{
    auto v = unpack (order);
    if (from == to || ! juce::isPositiveAndBelow (from, (int) v.size()) || ! juce::isPositiveAndBelow (to, (int) v.size()))
        return;
    const auto moved = v[(size_t) from];
    v.erase (v.begin() + from);
    v.insert (v.begin() + to, moved);
    setOrder (v);
}

void Chain::prepare (double sampleRate, int maxBlock)
{
    const std::scoped_lock l (making);
    rate = sampleRate;
    block = maxBlock;
    waiting.ensureSize (maxWaiting);
    waiting.clear();
    nothing.clear();
    for (auto& m : instruments) if (m != nullptr) m->prepare (rate, block);
    for (auto& m : effects) if (m != nullptr) m->prepare (rate, block);
    if (arp != nullptr) arp->prepare (rate, block);
    if (seq != nullptr) seq->prepare (rate, block);
    duck.reset (sampleRate, 0.008);
    duck.setCurrentAndTargetValue (1.0f);
    heard = announced = playingOrder = order;
    playingInstrument = current;
}

bool Chain::isBusy() const noexcept
{
    if (instruments[(size_t) playingInstrument]->isBusy() || (arp != nullptr && arp->isBusy()) || (seq != nullptr && seq->isBusy())) return true;
    for (int i = 0; i < count (playingOrder); ++i) // a loop goes round without a key, and a frozen sound stays
        if (const auto& e = *effects[(size_t) slot (playingOrder, i)]; e.enabled.load (std::memory_order_relaxed) && e.isBusy()) return true;
    return false;
}

bool Chain::wantsToPlay (const VoiceFeed& voices) const noexcept { return seq != nullptr && seq->listen (voices); }

bool Chain::isSettled() const noexcept
{
    return order.load() == playingOrder && current.load() == playingInstrument && ! duck.isSmoothing()
           && (instruments.size() < 2 || playingInstrument != vocoderAt); // which goes on listening, and shows it
}

juce::uint64 Chain::stamp() const noexcept
{
    // Only looks at what is playing. Anything else may be taken by the message thread.
    juce::uint64 sum = 0, switches = 0;
    const auto add = [&] (const Module& m) { sum += m.changeCount(); switches = switches * 2 + (m.enabled.load() ? 1 : 0); };
    add (*instruments[(size_t) playingInstrument]);
    if (arp != nullptr) add (*arp);
    if (seq != nullptr) add (*seq);
    for (int i = 0; i < count (playingOrder); ++i) add (*effects[(size_t) slot (playingOrder, i)]);
    return (sum << 13) + switches;
}

/** One bad sample would stay in a reverb's or a delay's tail for good, and silence everything after it, even
    at a mix of 0%: nothing times NaN is still NaN. So a block that has one is dropped, and what made it starts over. */
bool isFinite (const juce::AudioBuffer<float>& buffer)
{
    auto sum = 0.0f;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        const auto* x = buffer.getReadPointer (ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i) sum += x[i] * 0.0f; // NaN or infinity times 0 is NaN
    }
    return sum == 0.0f;
}

void Chain::render (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) { render (buffer, midi, {}); }

void Chain::render (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, const VoiceFeed& voices, float* dry)
{
    const auto wantedOrder = order.load();
    const auto wantedInstrument = current.load();
    const auto settled = [&] { return wantedOrder == playingOrder && wantedInstrument == playingInstrument; };
    if (! settled() && duck.getTargetValue() == 1.0f)
    {
        duck.setTargetValue (0.0f);
    }
    else if (! settled() && ! duck.isSmoothing())
    {
        announced = wantedOrder;
        if (order.load() == wantedOrder) heard = playingOrder = wantedOrder; // or next time, if it has just been changed again
        if (wantedInstrument != playingInstrument) instruments[(size_t) playingInstrument]->reset(); // or it would resume where it left off
        playingInstrument = wantedInstrument;
    }
    if (settled() && duck.getTargetValue() == 0.0f)
        duck.setTargetValue (1.0f);

    if (kind != Source::mix) buffer.clear();
    auto& source = *instruments[(size_t) playingInstrument];
    const auto isInput = instruments.size() < 2;
    if (! isInput && playingInstrument == vocoderAt) static_cast<VocoderModule&> (source).listenTo (voices);
    if (! isInput && playingInstrument == playerAt) static_cast<PlayerModule&> (source).isUnheard = isUnheard;
    if (arp != nullptr) arp->run (midi, buffer.getNumSamples(), voices);
    if (seq != nullptr) seq->run (midi, buffer.getNumSamples(), voices);
    if (voices.hasBeat()) // for an instrument with an LFO that follows the tempo
    {
        source.clock.set (voices);
    }
    // What is played while another instrument is about to take over is for that one. This one ends in a moment.
    if (wantedInstrument != playingInstrument)
    {
        for (const auto e : midi) if (e.numBytes <= 3 && waiting.data.size() < maxWaiting - 16) waiting.addEvent (e.data, e.numBytes, 0);
        source.process (buffer, nothing);
        nothing.clear();
    }
    else if (kind == Source::mix) {} // it is in the buffer already
    else if (! waiting.isEmpty())
    {
        waiting.addEvents (midi, 0, -1, 0);
        source.process (buffer, waiting);
        waiting.clear();
    }
    else source.process (buffer, midi);
    if (! isFinite (buffer)) { buffer.clear(); source.reset(); }
    if (dry != nullptr)
        for (int i = 0; i < buffer.getNumSamples(); ++i) dry[i] = 0.5f * (buffer.getSample (0, i) + buffer.getSample (1, i));
    const auto isDucking = duck.isSmoothing() || duck.getCurrentValue() < 1.0f;
    for (int i = 0; i < count (playingOrder); ++i)
    {
        // What goes into each effect must be seamless too, as it may come out much later. That
        // includes what the one before it still remembers from when it had another neighbour.
        if (isDucking) { auto ramp = duck; ramp.applyGain (buffer, buffer.getNumSamples()); }
        auto& e = *effects[(size_t) slot (playingOrder, i)];
        if (voices.hasBeat()) // only a song has a clock, and catching up keeps the last
        {
            e.clock.set (voices);
        }
        if (e.info.id == "vocoder-effect") static_cast<VocoderEffect&> (e).listenTo (voices, kind != Source::audioInput);
        e.process (buffer, midi);
        if (! isFinite (buffer)) { buffer.clear(); e.reset(); }
    }

    duck.applyGain (buffer, buffer.getNumSamples());
}

juce::uint64 Chain::edits() const noexcept
{
    juce::uint64 h = (juce::uint64) current.load() * 0x9e3779b97f4a7c15ull ^ order.load();
    const auto add = [&] (const Module& m)
    {
        h = (h ^ ((juce::uint64) m.changeCount() * 2 + (m.enabled.load() ? 1 : 0))) * 0x100000001b3ull;
        h = (h ^ (juce::uint64) (m.onOff.learned.code + 1)) * 0x100000001b3ull;
    };
    add (instrument());
    if (arp != nullptr) add (*arp);
    if (seq != nullptr) add (*seq);
    for (int i = 0; i < numEffects(); ++i)
    {
        add (effectAt (i));
        for (auto* m : effectAt (i).inner()) add (*m);
    }
    return h;
}

std::unique_ptr<juce::XmlElement> Chain::saveState() const
{
    auto xml = std::make_unique<juce::XmlElement> ("Chain");
    auto played = instrument().saveState();
    auto needed = saved::neededFor (*played);
    xml->addChildElement (played.release());
    // Only when it is used, or has been, so that sounds from before it compare equal
    if (arp != nullptr && ! arp->isUntouched())
        xml->addChildElement (arp->saveState().release());
    if (seq != nullptr && ! seq->isUntouched())
        xml->addChildElement (seq->saveState().release());
    for (int i = 0; i < numEffects(); ++i)
    {
        auto e = effectAt (i).saveState();
        needed = juce::jmax (needed, saved::neededFor (*e));
        xml->addChildElement (e.release());
    }
    xml->setAttribute ("format", needed);
    return xml;
}

void Chain::forgetLearned()
{
    for (auto& m : instruments) if (m != nullptr) m->forgetLearned();
    for (auto& m : effects) if (m != nullptr) m->forgetLearned();
    if (arp != nullptr) arp->forgetLearned();
    if (seq != nullptr) seq->forgetLearned();
}

void Chain::loadState (const juce::XmlElement& xml, bool keepsLearned)
{
    // Where an effect of the same kind is in use already it stays and takes the new settings, so
    // that its echoes ring on
    const auto before = unpack (order);
    std::vector<int> after;
    for (auto* m : { (Module*) arp.get(), (Module*) seq.get() })
    {
        if (m == nullptr) continue;
        const auto* e = xml.getChildByAttribute ("id", m->info.id);
        juce::XmlElement off ("Module"); // a sound without one has it switched off, with its first settings
        off.setAttribute ("enabled", false);
        m->loadState (e != nullptr ? *e : off, keepsLearned);
    }
    for (auto* e : xml.getChildWithTagNameIterator ("Module"))
    {
        const auto id = e->getStringAttribute ("id");
        if (auto* m = instrumentWithId (id)) { m->loadState (*e, keepsLearned); use (*m); }

        if ((int) after.size() >= maxEffects) continue;
        auto place = -1;
        for (auto i : before)
            if (place < 0 && effects[(size_t) i]->info.id == id && std::find (after.begin(), after.end(), i) == after.end()) place = i;
        const auto isNew = place < 0;
        if (isNew) place = provide (id, after);
        if (place < 0) continue; // an instrument, or from a later version
        auto& m = *effects[(size_t) place];
        m.loadState (*e, keepsLearned);
        if (isNew && rate > 0.0) m.prepare (rate, block);
        after.push_back (place);
    }
    setOrder (after);
}

} // namespace ek
