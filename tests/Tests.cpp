// Renders real audio offline, so it needs neither a sound card nor a MIDI keyboard.

#if defined (__linux__)
 #include <sched.h>
#endif
#if defined (__has_feature)
 #if __has_feature (thread_sanitizer)
  #define EASYKEYS_THREAD_CHECK 1
 #endif
#endif
#include <complex>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <juce_audio_utils/juce_audio_utils.h>

#include "core/Song.h"
#include "core/Keyboards.h"
#include "ui/KeyboardNumbers.h"
#include "ui/SplitView.h"
#include "ui/PerformanceView.h"
#include "core/Randomizer.h"
#include "core/SystemUse.h"
#include "effects/Effects.h"
#include "effects/Convolution.h"
#include "effects/VocoderEffect.h"
#if defined (__GLIBC__)
 #include <malloc.h>
#endif
#include "instruments/FmModule.h"
#include "instruments/ObxfModule.h"
#include "instruments/LadderModule.h"
#include "instruments/OrganModule.h"
#include "instruments/ClavModule.h"
#include "instruments/SamplerModule.h"
#include "instruments/Samples.h"
#include "instruments/VocoderModule.h"
#include "instruments/WaveModule.h"
#include "instruments/SupersawModule.h"
#include "instruments/BassLineModule.h"
#include "instruments/MonoSynthModule.h"
#include "instruments/VintagePolyModule.h"
#include "instruments/FmMatrixModule.h"
#include "instruments/GrandPolyModule.h"
#include "instruments/MorphLeadModule.h"
#include "instruments/HyperSynthModule.h"
#include "instruments/PatchSynthModule.h"
#include "instruments/PinSynthModule.h"
#include "instruments/DuoSynthModule.h"
#include "instruments/BinauralModule.h"
#include "instruments/ComputerChipModule.h"
#include "instruments/Console8Module.h"
#include "instruments/Console16Module.h"
#include "instruments/AtomicModule.h"
#include "app/ControlServer.h"
#if ! JUCE_WINDOWS
 #include <sys/stat.h>
#endif
#include "instruments/PipeOrganModule.h"
#include "instruments/PianoModule.h"
#include "instruments/PluckedModule.h"
#include "instruments/VoiceModule.h"
#include "ui/PlayerPanel.h"
#include "instruments/PlayerModule.h"
#include "instruments/PluginModule.h"
#include "plugins/PluginWorker.h"
#include "plugins/ClapFormat.h"
#include "plugins/PluginList.h"
#include "ui/PluginPanel.h"
#include "ui/PluginPicker.h"
#include "TestPlugin.h"
#include "effects/Arpeggiator.h"
#include "core/Recorder.h"
#include "core/MidiClock.h"
#include <map>
#include <mutex>
#include "library/SongPack.h"
#include "library/SamplePacks.h"
#include "ui/PatternGrid.h"
#include "ui/SongsView.h"
#include <set>
#include "ui/SamplePacksView.h"
#include <juce_cryptography/juce_cryptography.h>
#include "library/SamplePacks.h"
#include "library/PatchLibrary.h"
#include "ui/MainView.h"

using namespace ek;

static int failures = 0;
static const bool everyCheck = std::getenv ("EASYKEYS_EVERY_CHECK") != nullptr; // to see how far it gets on a machine that stalls

static void check (bool ok, const juce::String& what)
{
    if (! ok) { ++failures; std::cout << "FAIL  " << what << std::endl; }
    else if (static std::set<juce::String> shown; everyCheck && shown.insert (what).second) std::cout << "ok    " << what << std::endl; // each once, as some are run thousands of times
}
/** With --section, only the sections whose names contain that are run, for a quicker look at one. */
static juce::String onlySection;
static bool section (const char* name)
{
    if (onlySection.isNotEmpty() && ! juce::String (name).containsIgnoreCase (onlySection)) return false;
    std::cout << "--- " << name << std::endl;
    return true;
}

struct Render { float peak = 0, rms = 0, tail = 0, maxStep = 0; bool finite = true; std::vector<float> left; };

/** Turns the message loop until `done` or the time is up, for what the message thread does in its own time:
    a busy build machine can take many times as long as a desk. */
static bool waitFor (const std::function<bool()>& done, int ms = 3000)
{
    // By the clock: on macOS a console program's runDispatchLoopUntil() can return at once
    const auto end = juce::Time::getMillisecondCounterHiRes() + ms;
    while (! done() && juce::Time::getMillisecondCounterHiRes() < end) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    return done();
}

/** Plays a chord for `held` seconds and then lets it ring out until `total`. */
static Render render (Chain& chain, double held, double total, double sr = 48000.0, int block = 256,
                      std::vector<int> notes = { 48, 60, 64, 67 }, std::function<void (int)> perBlock = {})
{
    chain.prepare (sr, block);
    juce::AudioBuffer<float> buffer (2, block);
    const auto blocks = (int) (total * sr / block), off = (int) (held * sr / block);
    Render r;
    double sum = 0, tailSum = 0;
    float previous = 0;
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer midi;
        if (b == 0)   for (auto n : notes) midi.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 5);
        if (b == off) for (auto n : notes) midi.addEvent (juce::MidiMessage::noteOff (1, n), 17 % block);
        if (perBlock) perBlock (b);
        chain.render (buffer, midi);
        for (int i = 0; i < block; ++i)
        {
            const auto l = buffer.getSample (0, i), q = buffer.getSample (1, i);
            if (! std::isfinite (l) || ! std::isfinite (q)) r.finite = false;
            r.peak = juce::jmax (r.peak, std::abs (l), std::abs (q));
            r.maxStep = juce::jmax (r.maxStep, std::abs (l - previous));
            previous = l;
            sum += l * l;
            if (b >= blocks * 9 / 10) tailSum += l * l;
            r.left.push_back (l);
        }
    }
    r.rms = (float) std::sqrt (sum / (double) (blocks * block));
    r.tail = (float) std::sqrt (tailSum / (double) (blocks * block / 10));
    return r;
}

static void effectsOff (Chain& c) { for (int i = 0; i < c.numEffects(); ++i) c.effectAt (i).enabled = false; }
static Module& effect (Chain& c, const juce::String& id)
{
    for (int i = 0; i < c.numEffects(); ++i) if (c.effectAt (i).info.id == id) return c.effectAt (i);
    auto* added = c.addEffect (id, c.numEffects());
    added->enabled = false;
    return *added;
}

/** Pitch from the strongest autocorrelation peak. */
static double pitchOf (const std::vector<float>& x, double sr)
{
    const auto start = x.size() / 3; const size_t n = 8192;
    double best = 0; int bestLag = 1;
    for (int lag = (int) (sr / 1000); lag < (int) (sr / 80); ++lag)
    {
        double s = 0;
        for (size_t i = 0; i < n; ++i) s += x[start + i] * x[start + i + (size_t) lag];
        if (s > best * 1.02) { best = s; bestLag = lag; }
    }
    return sr / bestLag;
}

/** A singer made of code: a buzz at one pitch through the resonances of a vowel. */
struct Singer
{
    explicit Singer (std::array<float, 3> resonances, double pitchHz = 130.0, double sr = 48000.0) : pitch (pitchHz), rate (sr)
    {
        for (size_t i = 0; i < 3; ++i) { filters[i].setCoefficients (juce::IIRCoefficients::makeBandPass (sr, resonances[i], 8.0)); filters[i].reset(); }
    }
    static Singer ah() { return Singer ({ 750.0f, 1150.0f, 2600.0f }); }
    static Singer ee() { return Singer ({ 280.0f, 2300.0f, 3100.0f }); }

    /** About as loud as a microphone that has been set up by the marks. */
    void sing (float* to, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            phase += pitch / rate; if (phase >= 1.0) phase -= 1.0;
            const auto buzz = (float) (1.0 - 2.0 * phase);
            to[i] = 1.1f * (filters[0].processSingleSampleRaw (buzz) + 0.8f * filters[1].processSingleSampleRaw (buzz) + 0.6f * filters[2].processSingleSampleRaw (buzz));
            if (silent) to[i] = 0.0f;
        }
    }
    bool silent = false;
    double pitch, rate, phase = 0;
    std::array<juce::IIRFilter, 3> filters;
};

/** How much of a sound is near a frequency, as a share of all of it. */
static double shareNear (const std::vector<float>& x, double hz, double sr)
{
    juce::IIRFilter a, b;
    for (auto* f : { &a, &b }) f->setCoefficients (juce::IIRCoefficients::makeBandPass (sr, hz, 3.0));
    double part = 0, all = 0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const auto y = b.processSingleSampleRaw (a.processSingleSampleRaw (x[i]));
        if (i > x.size() / 3) { part += y * y; all += x[i] * x[i]; }
    }
    return part / juce::jmax (1.0e-12, all);
}

/** A small sampled instrument: steady tones, so that any gap or seam stands out. */
static void makeTestBank (const juce::File& folder)
{
    folder.createDirectory();
    const auto write = [&] (const char* name, float seconds, double hz, float amplitude)
    {
        const auto n = (int) (seconds * 44100.0f);
        juce::AudioBuffer<float> b (2, n);
        for (int i = 0; i < n; ++i)
            for (int ch = 0; ch < 2; ++ch)
                b.setSample (ch, i, amplitude * (ch == 0 ? 1.0f : 0.5f) * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / 44100.0));
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::OutputStream> out = folder.getChildFile (name).createOutputStream();
        auto writer = flac.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (44100).withNumChannels (2).withBitsPerSample (16));
        check (writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, n), "writes a test recording");
    };
    write ("soft.flac", 5.0f, 440.0, 0.1f);
    write ("hard.flac", 5.0f, 440.0, 0.5f);
    write ("up.flac", 0.2f, 2000.0, 0.1f);
    folder.getChildFile ("bank.xml").replaceWithText (
        "<Bank name='Test'><Zone file='soft.flac' root='69' low='36' high='96' hard='64'/>"
        "<Zone file='hard.flac' root='69' low='36' high='96' soft='65'/>"
        "<Zone file='up.flac' root='69' low='36' high='96' on='release'/></Bank>");
}

/** A steady tone for a backing track. The right side, if there is one, is half as loud. */
static juce::File makeTone (const juce::File& f, double seconds, double hz, double rate, int channels = 2)
{
    const auto n = (int) (seconds * rate);
    juce::AudioBuffer<float> b (channels, n);
    for (int ch = 0; ch < channels; ++ch)
        for (int i = 0; i < n; ++i) b.setSample (ch, i, (ch == 0 ? 0.5f : 0.25f) * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> out = f.createOutputStream();
    auto writer = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (channels).withBitsPerSample (24));
    check (writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, n), "writes a test track");
    return f;
}

static bool waitFor (const SampleBank* b)
{
    for (int i = 0; i < 6000 && b != nullptr && b->state() == SampleBank::State::loading; ++i) juce::Thread::sleep (5);
    return b != nullptr && b->state() == SampleBank::State::ready;
}

/** A sound card made of code: plays into nothing and hears a tone on its first input. */
struct FakeCard final : juce::AudioIODevice
{
    FakeCard (bool in) : AudioIODevice ("Fake", "Fake"), hasInput (in) {}
    juce::StringArray getOutputChannelNames() override { return { "L", "R" }; }
    juce::StringArray getInputChannelNames() override  { return hasInput ? juce::StringArray { "Mic", "Line" } : juce::StringArray(); }
    juce::Array<double> getAvailableSampleRates() override { return { 48000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override    { return { 128, 256 }; }
    int getDefaultBufferSize() override                    { return 256; }
    juce::String open (const juce::BigInteger& i, const juce::BigInteger& o, double, int b) override
    {
        ins = i; outs = o; ins.setRange (hasInput ? 2 : 0, 64, false); block = b;
        return ins.isZero() || ! refuse ? juce::String() : "in use";
    }
    void close() override                              {}
    bool isOpen() override                             { return true; }
    void start (juce::AudioIODeviceCallback* c) override { callback = c; if (c != nullptr) c->audioDeviceAboutToStart (this); }
    void stop() override                               { if (auto* c = std::exchange (callback, nullptr)) c->audioDeviceStopped(); }
    bool isPlaying() override                          { return callback != nullptr; }
    juce::String getLastError() override               { return {}; }
    int getCurrentBufferSizeSamples() override         { return block; }
    double getCurrentSampleRate() override             { return 48000.0; }
    int getCurrentBitDepth() override                  { return 24; }
    juce::BigInteger getActiveOutputChannels() const override { return outs; }
    juce::BigInteger getActiveInputChannels() const override  { return ins; }
    int getOutputLatencyInSamples() override           { return block; }
    int getInputLatencyInSamples() override            { return block; }

    /** Runs the program for a while. Returns the peak, or -1 if it isn't connected. */
    float run (double seconds, int size = 0)
    {
        if (callback == nullptr) return -1.0f;
        if (size == 0) size = block;
        juce::AudioBuffer<float> in (2, size), out (2, size);
        float peak = 0;
        for (int done = 0; done < (int) (seconds * 48000.0); done += size)
        {
            for (int i = 0; i < size; ++i) { in.setSample (0, i, 0.25f * (float) std::sin (0.05 * clock++)); in.setSample (1, i, 0.0f); }
            callback->audioDeviceIOCallbackWithContext (in.getArrayOfReadPointers(), ins.countNumberOfSetBits(), out.getArrayOfWritePointers(), 2, size, {});
            peak = out.getMagnitude (0, size);
        }
        return peak;
    }

    static inline bool refuse = false;
    bool hasInput;
    int block = 256, clock = 0;
    juce::BigInteger ins, outs;
    juce::AudioIODeviceCallback* callback = nullptr;
};

struct FakeCards final : juce::AudioIODeviceType
{
    FakeCards (bool in) : AudioIODeviceType ("Fake"), input (in) {}
    void scanForDevices() override {}
    juce::StringArray getDeviceNames (bool wantInput) const override { return wantInput && ! input ? juce::StringArray() : juce::StringArray { "Fake" }; }
    int getDefaultDeviceIndex (bool) const override { return 0; }
    int getIndexOfDevice (juce::AudioIODevice* d, bool) const override { return d != nullptr ? 0 : -1; }
    bool hasSeparateInputsAndOutputs() const override { return true; }
    juce::AudioIODevice* createDevice (const juce::String&, const juce::String& in) override { return new FakeCard (in.isNotEmpty()); }
    bool input;
};

/** Files such as other synths send, made here: nobody else's sounds are in them. */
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
        for (const auto& [name, data] : files) builder.addEntry (new juce::MemoryInputStream (data, true), 5, name, {});
        juce::MemoryOutputStream out;
        builder.writeToStream (out, nullptr);
        return out.getMemoryBlock();
    }
}

/** Loads one imported sound and says whether each setting is one that our instrument has. */
static bool fits (Module& m, const Module::Settings& settings)
{
    if (settings.empty()) return false;
    m.apply (settings);
    std::map<juce::String, float> last; // what comes later wins
    for (const auto& [id, value] : settings) last[id] = value;
    for (const auto& [id, value] : last)
        if (! std::isfinite (value) || std::abs (m.param (id).natural() - value) > 0.02f * std::abs (value) + 0.02f)
        {
            std::cout << m.info.id << " " << id << " should be " << value << " and is " << m.param (id).natural() << std::endl;
            return false;
        }
    return true;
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

static void testPresetImport (const juce::File& where)
{
    section ("presets for other synths");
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
        Data dump { 0xf0, 0x00, 0x20, 0x33, 0x01, 0x10, 0x10, 0x01, 0x05 };
        dump.insert (dump.end(), t.begin(), t.begin() + 256);
        dump.push_back (0x11);
        dump.insert (dump.end(), t.begin() + 256, t.end());
        dump.push_back (0x22);
        dump.push_back (0xf7);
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
        preset::read (t % 2 == 0 ? K::synth1 : K::prophet5, "bad.zip", bad);
        auto bank = preset::pack (preset::read (K::prophet5, "x", block (both))[0].sounds);
        for (int i = 0; i < 4; ++i) bank[(size_t) rnd.nextInt ((int) bank.getSize())] = (char) rnd.nextInt (256);
        if (t % 3 == 0) bank.setSize ((size_t) rnd.nextInt ((int) bank.getSize()));
        preset::Sound s;
        for (int i = 0; i < preset::namesIn (bank).size(); ++i) preset::unpack (bank, i, s);
    }
    check (true, "damaged zips and banks are survived");
    std::cout << "imports tested" << std::endl;
}

/** For trying real preset packs: --import=virus followed by files or folders. Plays every sound in them. */
static int importFrom (const juce::ArgumentList& args)
{
    const auto id = args.getValueForOption ("--import");
    const auto format = std::find_if (preset::formats().begin(), preset::formats().end(), [&] (const auto& f) { return id == f.id; });
    if (format == preset::formats().end()) { std::cout << "nordlead, nordlead3, nordlead4, nordlead4set, synth1, virus, micron, voyager, prophet5, fm8, dx7 or obxf?" << std::endl; return 1; }
    juce::Array<juce::File> files;
    for (int i = 1; i < args.size(); ++i)
        if (! args[i].isOption())
        {
            const auto f = args[i].resolveAsFile();
            if (f.isDirectory()) for (const auto& inside : f.findChildFiles (juce::File::findFiles, true)) files.add (inside);
            else files.add (f);
        }
    const auto quick = args.containsOption ("--quick"); // without playing them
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
                const auto r = render (c, 1.0, 1.5, 48000, 256, isMono ? std::vector<int> { 45 } : std::vector<int> { 48, 60, 64, 67 });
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

//==============================================================================
/** The synths after old sound chips, the one with a synth for each ear, and those made by modelling. */
static void testLaterInstruments (const PatchLibrary& library)
{
    using M = juce::MidiMessage;
    using Event = std::pair<double, M>;
    using Sound = std::array<std::vector<float>, 2>;
    const auto hz = [] (double key) { return 440.0 * std::pow (2.0, (key - 69) / 12.0); };
    const auto play = [] (Chain& c, std::vector<Event> events, double total, double sr = 48000.0)
    {
        const int block = 256;
        c.prepare (sr, block);
        juce::AudioBuffer<float> b (2, block);
        Sound x;
        for (int at = 0; at < (int) (total * sr); at += block)
        {
            juce::MidiBuffer midi;
            for (auto& [when, msg] : events)
                if (const auto i = (int) (when * sr) - at; i >= 0 && i < block) midi.addEvent (msg, i);
            c.render (b, midi);
            for (int ch = 0; ch < 2; ++ch) x[(size_t) ch].insert (x[(size_t) ch].end(), b.getReadPointer (ch), b.getReadPointer (ch) + block);
        }
        return x;
    };
    const auto partOf = [] (const std::vector<float>& x, double f, double from = 0.3, double sr = 48000.0, int n = 8192)
    {
        std::complex<double> sum;
        for (int i = 0; i < n; ++i) sum += (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n)) * x[(size_t) (from * sr) + (size_t) i] * std::polar (1.0, -juce::MathConstants<double>::twoPi * f * i / sr);
        return 4.0 * std::abs (sum) / n;
    };
    const auto rmsOf = [] (const std::vector<float>& x, double from, double to, double sr = 48000.0)
    {
        double sum = 0; for (auto i = (size_t) (from * sr); i < (size_t) (to * sr); ++i) sum += x[i] * x[i];
        return std::sqrt (sum / ((to - from) * sr));
    };
    const auto on = [] (int key, float v = 0.8f) { return M::noteOn (1, key, v); };

    /** What is asked of each: in the library, loud enough and not too loud, silent when let go, and stable. */
    const auto common = [&] (Chain& c, Module& m, const char* name, int PatchLibrary::Entry::* which, const auto& sounds, int fewest = 20)
    {
        juce::Random rnd (21);
        c.use (m);
        check (&c.instrument() == &m && m.info.isInstrument && m.info.name == name, juce::String (name) + ": an instrument of its own");
        int count = 0;
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.*which < 0 || e.instrument != name) continue;
            ++count;
            check ( library.load (i, c) && &c.instrument() == &m, "loads " + e.name);
            for (const auto& [id, value] : sounds[(size_t) (e.*which)].settings)
                check (std::abs (m.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.011f, e.name + " sets " + id + ": " + juce::String (m.param (id).natural()));
            const auto single = render (c, 1.5, 7.0, 48000, 256, { 57 }), chord = render (c, 1.5, 7.0, 48000, 256, { 48, 55, 60, 64 });
            std::cout << e.category << ": " << e.name << ": rms " << single.rms << " peak " << single.peak << ", chord rms " << chord.rms << " peak " << chord.peak << std::endl;
            check (single.finite && chord.finite && single.rms > 0.004f && single.peak > 0.08f && single.peak < 1.0f && chord.peak < 1.3f, "level of " + e.name);
            check (single.tail < 1.0e-3f && chord.tail < 1.0e-3f, e.name + " stops: " + juce::String (juce::jmax (single.tail, chord.tail)));
        }
        check (count == (int) sounds.size() && count >= fewest, juce::String (name) + ": every sound is in the library");
        for (int k = 0; k < 40; ++k)
        {
            for (auto* p : m.params()) p->set (k < 2 ? (float) k : rnd.nextFloat());
            const double rates[] { 44100, 48000, 192000 };
            const auto q = render (c, 0.25, 0.5, rates[k % 3], 64, { 20 + k, 50 + k, 90 }, [&] (int) { if (rnd.nextInt (6) == 0) m.params()[(size_t) rnd.nextInt ((int) m.params().size())]->set (rnd.nextFloat()); });
            check (q.finite && q.peak < 6.0f, juce::String (name) + ": stable however it is set: " + juce::String (q.peak));
        }
        m.apply ({});
        {
            const auto from = juce::Time::getMillisecondCounterHiRes();
            render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 52, 55, 60, 64, 67, 71, 72 });
            std::cout << name << ", ten keys: " << (juce::Time::getMillisecondCounterHiRes() - from) / 50.0 << "% of one core" << std::endl;
        }
        // Set back, and played as it was, it sounds as it did
        const auto once = play (c, { { 0.0, on (60) } }, 0.4), again = play (c, { { 0.0, on (60) } }, 0.4);
        check (once == again, juce::String (name) + " is the same each time it is played");
        c.arpeggiator()->enabled = false;
    };

    if (section ("8-bit computer"))
    {
        Chain c; effectsOff (c);
        auto& m = c.computerChip();
        common (c, m, PatchLibrary::computerChipName, &PatchLibrary::Entry::computerChip, computerChipSounds());
        const auto set = [&] (Module::Settings more)
        {
            Module::Settings all { { "sustain1", 1 }, { "sustain2", 1 }, { "sustain3", 1 }, { "filtered1", 0 }, { "filtered2", 0 }, { "filtered3", 0 }, { "touch", 0 }, { "tune3", 0 } };
            all.insert (all.end(), more.begin(), more.end());
            m.apply (all);
        };
        for (int w : { 0, 1, 2 })
            for (int key : { 33, 57, 81 })
            {
                set ({ { "wave1", (float) w } });
                const auto x = play (c, { { 0.0, on (key) } }, 0.6)[0];
                const auto right = partOf (x, hz (key));
                double worst = 0; for (double k : { 1.41, 2.37, 3.43 }) worst = juce::jmax (worst, partOf (x, hz (key) * k));
                check (right > 0.05 && (key < 40 || worst < 0.01 * right), "wave " + juce::String (w) + " is in tune and clean at " + juce::String (key) + ": " + juce::String (right) + ", " + juce::String (worst / right, 5));
            }
        // A triangle rung by another oscillator has the sum and the difference, and hardly itself
        set ({ { "wave1", 0 }, { "ring1", 1 }, { "tune3", 7 } });
        auto x = play (c, { { 0.0, on (60) } }, 0.6)[0];
        check (partOf (x, hz (67) - hz (60)) > 3 * partOf (x, hz (60)), "ring modulation");
        // Synced, it keeps to the pitch of the one that syncs it
        set ({ { "wave1", 1 }, { "sync1", 1 }, { "tune1", 7 } });
        x = play (c, { { 0.0, on (60) } }, 0.6)[0];
        check (partOf (x, hz (60)) > 0.03 && partOf (x, hz (67)) < 0.1 * partOf (x, hz (60)), "sync");
        for (int chip : { 0, 1 })
        {
            set ({ { "wave1", 1 }, { "filtered1", 1 }, { "model", (float) chip }, { "cutoff", 300 }, { "keyFollow", 0 } });
            const auto low = play (c, { { 0.0, on (45) } }, 0.6)[0];
            set ({ { "wave1", 1 }, { "filtered1", 1 }, { "model", (float) chip }, { "cutoff", 1500 }, { "keyFollow", 0 }, { "filterType", 2 } });
            const auto high = play (c, { { 0.0, on (45) } }, 0.6)[0];
            check (partOf (low, 110) > 15 * partOf (low, 1760) && partOf (high, 110) < partOf (high, 1760), "the filter lets the low or the high through");
        }
        // Three keys on one chip have an oscillator each
        set ({ { "mode", 3 }, { "wave1", 2 }, { "level2", 0.8f }, { "wave2", 1 }, { "fine2", 0 }, { "level3", 0.8f }, { "tune3", 12 }, { "wave3", 0 } });
        x = play (c, { { 0.0, on (48) }, { 0.0, on (55) }, { 0.0, on (64) } }, 0.6)[0];
        check (partOf (x, hz (48)) > 0.03 && partOf (x, hz (55)) > 0.03 && partOf (x, hz (76)) > 0.03 && partOf (x, hz (64)) < 0.01, "three keys, an oscillator each");
    }

    if (section ("ornaments"))
    {
        Chain c; effectsOff (c);
        auto& m = c.console8();
        c.use (m);
        const auto heard = [&] (const std::vector<float>& x, double at, int key) // whether this key, and none beside it, sounds then
        {
            const auto it = partOf (x, hz (key), at, 48000.0, 4096);
            for (int other = key - 13; other <= key + 13; ++other)
                if (std::abs (other - key) > 1 && partOf (x, hz (other), at, 48000.0, 4096) > 0.5 * it) return false;
            return it > 0.03;
        };
        const auto called = [] (const char* name) { const auto& all = ChipModule::ornaments(); for (size_t i = 0; i < all.size(); ++i) if (juce::String (all[i].name) == name) return (float) i; return -1.0f; };
        m.apply ({ { "ornament", called ("From above") }, { "ornamentSpeed", 5 }, { "sustain", 1 } });
        auto x = play (c, { { 0.0, on (69) } }, 1.0)[0];
        check (heard (x, 0.05, 71) && heard (x, 0.3, 69) && heard (x, 0.8, 69), "a key starts with its ornament and then stays on its own note");
        m.apply ({ { "ornament", called ("Major chord") }, { "ornamentLoops", 1 }, { "ornamentSpeed", 5 }, { "sustain", 1 } });
        x = play (c, { { 0.0, on (69) } }, 1.6)[0];
        check (heard (x, 0.05, 69) && heard (x, 0.25, 73) && heard (x, 0.45, 76) && heard (x, 0.65, 69) && heard (x, 0.85, 73), "going round, it is a chord of one voice");
        m.apply ({ { "ornament", (float) ChipModule::ornaments().size() }, { "ornamentLength", 2 }, { "ornament1", -7 }, { "ornament2", 12 }, { "ornamentSpeed", 5 }, { "sustain", 1 } });
        x = play (c, { { 0.0, on (69) }, { 1.0, M::noteOff (1, 69) }, { 1.0, on (74) } }, 1.6)[0];
        check (heard (x, 0.05, 62) && heard (x, 0.25, 81) && heard (x, 0.6, 69) && heard (x, 1.05, 67), "the player's own, for every key again");
        m.apply ({ { "mode", 2 }, { "ornament", called ("From above") }, { "ornamentSpeed", 5 }, { "sustain", 1 } });
        x = play (c, { { 0.0, on (69) }, { 0.6, on (74) } }, 1.2)[0];
        check (heard (x, 0.65, 76) && heard (x, 0.9, 74), "joined notes have theirs too");
        // As fast as the song says: at 120, an eighth is a quarter of a second
        m.apply ({ { "ornament", called ("Octave flick") }, { "ornamentFollow", 1 }, { "sustain", 1 } });
        m.clock.tempo = 120.0;
        x = play (c, { { 0.0, on (69) } }, 0.8)[0];
        check (heard (x, 0.12, 81) && heard (x, 0.3, 69), "or in time with the song");
        for (Module* other : std::initializer_list<Module*> { &c.computerChip(), &c.console16() })
        {
            c.use (*other);
            other->apply ({ { "ornament", called ("Octave flick") }, { "ornamentSpeed", 5 } });
            x = play (c, { { 0.0, on (69) } }, 0.8)[0];
            check (partOf (x, hz (69), 0.03, 48000.0, 4096) < 0.1 * partOf (x, hz (81), 0.03, 48000.0, 4096) && partOf (x, hz (69), 0.4) > 0.03, other->info.name + " has them too");
        }
    }

    if (section ("8-bit console"))
    {
        Chain c; effectsOff (c);
        auto& m = c.console8();
        common (c, m, PatchLibrary::console8Name, &PatchLibrary::Entry::console8, console8Sounds());
        // A pulse has no harmonic where its width divides the turn
        m.apply ({ { "duty1", 2 }, { "sustain", 1 } });
        auto x = play (c, { { 0.0, on (57) } }, 0.6)[0];
        check (partOf (x, 220) > 0.1 && partOf (x, 440) < 0.01 * partOf (x, 220), "a half pulse has no second harmonic");
        m.apply ({ { "duty1", 1 }, { "sustain", 1 } });
        x = play (c, { { 0.0, on (57) } }, 0.6)[0];
        check (partOf (x, 440) > 0.3 * partOf (x, 220) && partOf (x, 880) < 0.01 * partOf (x, 220), "a quarter pulse has it, and no fourth");
        double worst = 0; for (double k : { 1.37, 2.41, 5.43 }) worst = juce::jmax (worst, partOf (x, 220 * k));
        check (worst < 0.01 * partOf (x, 220), "no whistles: " + juce::String (worst / partOf (x, 220), 5));
        m.apply ({ { "level1", 0 }, { "triangle", 1 }, { "triangleTune", 0 } });
        x = play (c, { { 0.0, on (69) }, { 0.7, M::noteOff (1, 69) } }, 1.0)[0];
        check (partOf (x, 440) > 0.1 && partOf (x, 1320) > 0.05 * partOf (x, 440) && partOf (x, 1320) < 0.2 * partOf (x, 440), "a triangle");
        check (partOf (x, 440 * 31) > 0.01 * partOf (x, 440), "made of steps: " + juce::String (partOf (x, 440 * 31) / partOf (x, 440), 4));
        check (rmsOf (x, 0.75, 1.0) < 1.0e-3, "that stops with the key");
        // The echo comes after its key has gone
        m.apply ({ { "level2", 0.8f }, { "echo", 300 }, { "sustain", 1 }, { "release", 10 } });
        x = play (c, { { 0.0, on (69) }, { 0.2, M::noteOff (1, 69) } }, 1.0)[0];
        check (rmsOf (x, 0.24, 0.29) < 0.1 * rmsOf (x, 0.05, 0.15) && rmsOf (x, 0.35, 0.45) > 0.5 * rmsOf (x, 0.05, 0.15) && rmsOf (x, 0.8, 0.95) < 1.0e-3, "pulse 2 echoes pulse 1");
        // Metallic noise repeats every 93 steps, so it has a pitch
        const auto same = [&] (bool isShort)
        {
            m.apply ({ { "level1", 0 }, { "noise", 1 }, { "noiseShort", isShort ? 1.0f : 0.0f }, { "noisePitch", 10 }, { "noiseDecay", 3000 } });
            const auto y = play (c, { { 0.0, on (60) } }, 0.6)[0];
            const auto lag = 93.0 * 96.0 / 1789773.0 * 48000.0; // 96 ticks of the clock for each
            double both = 0, power = 0;
            for (size_t i = 10000; i < 20000; ++i) { const auto at = (double) i + lag; const auto k = (size_t) at; both += y[i] * (y[k] + (at - (double) k) * (y[k + 1] - y[k])); power += y[i] * y[i]; }
            return both / power;
        };
        check (same (true) > 0.7 && same (false) < 0.3, "metallic noise: " + juce::String (same (true)) + ", " + juce::String (same (false)));
        m.apply ({ { "mode", 3 }, { "duty1", 2 }, { "duty2", 2 }, { "level2", 0.8f }, { "triangle", 1 }, { "triangleTune", -12 }, { "sustain", 1 } });
        x = play (c, { { 0.0, on (60) }, { 0.0, on (64) }, { 0.0, on (55) } }, 0.6)[0];
        check (partOf (x, hz (60)) > 0.05 && partOf (x, hz (64)) > 0.05 && partOf (x, hz (43)) > 0.05 && partOf (x, hz (55)) < 0.02, "three keys, a channel each");
        // The chip's own tuning is off at the top, where its steps are wide
        m.apply ({ { "chipTuning", 1 }, { "sustain", 1 } });
        x = play (c, { { 0.0, on (103) } }, 0.6)[0];
        const auto nearest = 1789773.0 / 16.0 / std::round (1789773.0 / 16.0 / hz (103));
        check (partOf (x, nearest) > 2 * partOf (x, hz (103)), "the chip's own tuning");
    }

    if (section ("16-bit console"))
    {
        Chain c; effectsOff (c);
        auto& m = c.console16();
        common (c, m, PatchLibrary::console16Name, &PatchLibrary::Entry::console16, console16Sounds());
        const Module::Settings plain { { "algorithm", 7 }, { "feedback", 0 }, { "grit", 0 }, { "level1", 0.9f }, { "level2", 0 }, { "level3", 0 }, { "level4", 0 }, { "sustain1", 1 }, { "sustain2", 1 }, { "sustain3", 1 }, { "sustain4", 1 } };
        const auto set = [&] (Module::Settings more) { auto all = plain; all.insert (all.end(), more.begin(), more.end()); m.apply (all); };
        set ({});
        auto x = play (c, { { 0.0, on (69) } }, 0.6)[0];
        check (partOf (x, 440) > 0.03 && partOf (x, 880) < 0.005 * partOf (x, 440), "an operator is a sine");
        set ({ { "grit", 1 } });
        x = play (c, { { 0.0, on (69) } }, 0.6)[0];
        check (partOf (x, 1320) > 0.01 * partOf (x, 440), "and the converter roughens it");
        set ({ { "ratio2", 3 }, { "level2", 0.9f } });
        x = play (c, { { 0.0, on (69) } }, 0.6)[0];
        check (partOf (x, 1320) > 0.8 * partOf (x, 440), "side by side, each is heard");
        for (int a = 0; a < 7; ++a)
        {
            // Operator 1 bends another in all but the last: turning it up changes what is heard, but not into its own pitch alone
            set ({ { "algorithm", (float) a }, { "level1", 0.0f }, { "level2", 0.8f }, { "level3", 0.8f }, { "level4", 0.8f } });
            const auto without = play (c, { { 0.0, on (57) } }, 0.6)[0];
            set ({ { "algorithm", (float) a }, { "level1", 0.85f }, { "ratio1", 2 }, { "level2", 0.8f }, { "level3", 0.8f }, { "level4", 0.8f } });
            const auto with = play (c, { { 0.0, on (57) } }, 0.6)[0];
            double apart = 0; for (int h = 1; h < 12; ++h) apart += std::abs (partOf (with, 220.0 * h) - partOf (without, 220.0 * h));
            check (apart > 0.03, "arrangement " + juce::String (a + 1) + ": operator 1 bends: " + juce::String (apart));
        }
        set ({ { "place", 1 } });
        const auto both = play (c, { { 0.0, on (60) }, { 0.0, on (67) } }, 0.6);
        check (std::abs (partOf (both[0], hz (60)) - partOf (both[1], hz (60))) > 0.03 && std::abs (partOf (both[0], hz (67)) - partOf (both[1], hz (67))) > 0.03
               && (partOf (both[0], hz (60)) > partOf (both[1], hz (60))) != (partOf (both[0], hz (67)) > partOf (both[1], hz (67))), "channels in turn are on one side each");
        set ({ { "level1", 0 }, { "square", 1 }, { "squareSustain", 1 }, { "squareDetune", 0 } });
        x = play (c, { { 0.0, on (69) } }, 0.6)[0];
        check (partOf (x, 440) > 0.05 && partOf (x, 880) < 0.01 * partOf (x, 440) && partOf (x, 1320) > 0.2 * partOf (x, 440) && partOf (x, 603) < 0.01 * partOf (x, 440), "the squares are clean");
        set ({ { "fade1", 300 } });
        x = play (c, { { 0.0, on (69) } }, 1.5)[0];
        check (rmsOf (x, 1.2, 1.4) < 0.1 * rmsOf (x, 0.05, 0.1), "an operator can fade while its key is held");
    }

    //==============================================================================
    // Made by modelling
    /** How far from a pitch the strongest tone near it is, in cents. */
    const auto centsOff = [&] (const std::vector<float>& x, double f, double from, int range = 60)
    {
        double best = 0, at = 0;
        const auto look = [&] (double middle, int width, double step) { best = 0; double found = middle; for (double c = middle - width; c <= middle + width; c += step) if (const auto v = partOf (x, f * std::pow (2.0, c / 1200.0), from, 48000.0, 32768); v > best) { best = v; found = c; } return found; };
        at = look (0.0, range, 6.0);
        return look (at, 6, 0.5);
    };
    const auto brightness = [&] (const std::vector<float>& x, double from, double to) // the middle of its spectrum, by how fast it changes
    {
        double d = 0, e = 1e-12;
        for (auto i = (size_t) (from * 48000) + 1; i < (size_t) (to * 48000); ++i) { d += (x[i] - x[i - 1]) * (x[i] - x[i - 1]); e += x[i] * x[i]; }
        return 48000.0 / juce::MathConstants<double>::twoPi * std::sqrt (d / e);
    };

    if (section ("modelled piano"))
    {
        Chain c; effectsOff (c);
        auto& m = c.piano();
        common (c, m, PatchLibrary::pianoName, &PatchLibrary::Entry::modelled, pianoSounds());
        m.apply ({ { "stretch", 0 }, { "unison", 0 }, { "condition", 0 } });
        for (int key : { 28, 40, 60, 76, 93 })
        {
            const auto x = play (c, { { 0.0, on (key, 0.6f) } }, 1.0)[0];
            const auto off = centsOff (x, hz (key), 0.15);
            check (std::abs (off) < 6.0, "in tune at " + juce::String (key) + ": " + juce::String (off, 1) + " cents");
        }
        m.apply ({});
        check (m.centsOf (21) < -5.0f && m.centsOf (108) > 5.0f && std::abs (m.centsOf (69)) < 2.0f, "tuned with a stretch, as pianos are: " + juce::String (m.centsOf (21)) + " to " + juce::String (m.centsOf (108)));
        double wasBright = 0, wasLoud = 0;
        for (float v : { 0.2f, 0.5f, 1.0f })
        {
            const auto x = play (c, { { 0.0, on (60, v) } }, 0.6)[0];
            const auto b = brightness (x, 0.02, 0.4), l = rmsOf (x, 0.0, 0.5);
            check (b > 1.05 * wasBright && l > 1.3 * wasLoud, "harder is louder and brighter: " + juce::String (b, 0) + " Hz");
            wasBright = b; wasLoud = l;
        }
        // Dampers and pedals. CC 64 is the damper pedal, and half of it damps less; 66 the sostenuto; 67 the soft one
        const auto after = [&] (std::vector<Event> events) { return rmsOf (play (c, std::move (events), 2.0)[0], 1.5, 1.9); };
        const auto let = after ({ { 0.0, on (55) }, { 0.5, M::noteOff (1, 55) } });
        const auto kept = after ({ { 0.0, on (55) } });
        const auto pedal = after ({ { 0.0, M::controllerEvent (1, 64, 127) }, { 0.1, on (55) }, { 0.5, M::noteOff (1, 55) } });
        const auto half = after ({ { 0.0, M::controllerEvent (1, 64, 64) }, { 0.1, on (55) }, { 0.5, M::noteOff (1, 55) } });
        check (kept > 0.004 && let < 0.02 * kept && pedal > 0.6 * kept, "the dampers stop it unless the pedal is down: " + juce::String (kept) + ", " + juce::String (let) + ", " + juce::String (pedal));
        check (half > 2.0 * let && half < 0.8 * pedal, "and half the pedal does half of it: " + juce::String (half));
        const auto sostenuto = after ({ { 0.0, on (55) }, { 0.2, M::controllerEvent (1, 66, 127) }, { 0.5, M::noteOff (1, 55) } });
        const auto later = after ({ { 0.0, M::controllerEvent (1, 66, 127) }, { 0.2, on (55) }, { 0.5, M::noteOff (1, 55) } });
        check (sostenuto > 0.6 * kept && later < 0.02 * kept, "the middle pedal holds only the keys that were down");
        const auto top = play (c, { { 0.0, on (100) }, { 0.1, M::noteOff (1, 100) } }, 1.0)[0], topHeld = play (c, { { 0.0, on (100) } }, 1.0)[0];
        check (rmsOf (top, 0.4, 0.6) > 0.3 * rmsOf (topHeld, 0.4, 0.6), "the highest strings have no dampers");
        const auto loudness = [&] (bool soft) { return rmsOf (play (c, { { 0.0, M::controllerEvent (1, 67, soft ? 127 : 0) }, { 0.05, on (60) } }, 0.5)[0], 0.05, 0.45); };
        check (loudness (true) < 0.95 * loudness (false), "the soft pedal is softer");
        // A string that is held but hardly struck rings along with another
        const auto along = [&] (float amount)
        {
            m.apply ({ { "sympathy", amount }, { "keyNoise", 0 }, { "hammerNoise", 0 } });
            const auto x = play (c, { { 0.0, on (48, 0.01f) }, { 0.3, on (60, 1.0f) }, { 0.6, M::noteOff (1, 60) } }, 1.8)[0];
            return partOf (x, hz (60), 1.2);
        };
        const auto none = along (0.0f), much = along (1.0f);
        check (much > 3.0 * none && much > 1.0e-4, "strings ring along: " + juce::String (none, 6) + ", " + juce::String (much, 6));
        // Which knobs change it
        m.apply ({ { "hardness", 0.1f } });
        const auto softer = brightness (play (c, { { 0.0, on (60) } }, 0.5)[0], 0.02, 0.4);
        m.apply ({ { "hardness", 0.9f } });
        const auto harder = brightness (play (c, { { 0.0, on (60) } }, 0.5)[0], 0.02, 0.4);
        check (harder > 1.3 * softer, "harder hammers are brighter: " + juce::String (softer, 0) + ", " + juce::String (harder, 0));
        m.apply ({ { "ring", 0.25f } });
        const auto brief = rmsOf (play (c, { { 0.0, on (60) } }, 2.0)[0], 1.5, 1.9);
        m.apply ({ { "ring", 4.0f } });
        const auto lasting = rmsOf (play (c, { { 0.0, on (60) } }, 2.0)[0], 1.5, 1.9);
        check (lasting > 3.0 * brief, "Ring is how long");
    }

    if (section ("modelled guitar"))
    {
        Chain c; effectsOff (c);
        auto& m = c.guitar();
        common (c, m, PatchLibrary::guitarName, &PatchLibrary::Entry::modelled, guitarSounds());
        for (int kind = 0; kind < 4; ++kind)
            for (int key : { 40, 52, 64, 76 })
            {
                m.apply ({ { "instrument", (float) kind }, { "noises", 0 }, { "buzz", 0 } });
                const auto off = centsOff (play (c, { { 0.0, on (key, 0.5f) } }, 1.0)[0], hz (key), 0.2);
                check (std::abs (off) < 6.0, m.param ("instrument").text() + " is in tune at " + juce::String (key) + ": " + juce::String (off, 1) + " cents");
            }
        const auto frets = [&] { std::vector<int> v; for (int i = 0; i < PluckedModule::numStrings; ++i) v.push_back (m.fretOf (i)); return v; };
        const auto told = [&] { juce::String t; for (auto f : frets()) t << " " << f; return t; };
        const auto numPlayed = [&] { const auto f = frets(); return (int) std::count_if (f.begin(), f.end(), [] (int x) { return x >= 0; }); };
        m.apply ({ { "hands", 1 } });
        play (c, { { 0.0, on (48) }, { 0.0, on (52) }, { 0.0, on (55) }, { 0.0, on (60) }, { 0.0, on (64) } }, 0.4);
        check (numPlayed() == 5, "a chord has a string for each note:" + told());
        play (c, { { 0.0, on (40) }, { 0.0, on (45) }, { 0.0, on (50) }, { 0.0, on (55) }, { 0.0, on (59) }, { 0.0, on (64) } }, 0.4);
        check (frets() == std::vector<int> { 0, 0, 0, 0, 0, 0 }, "the open strings are played open:" + told());

        // A second key on one string is hammered on, and pulled off again
        m.apply ({ { "hands", 2 }, { "joins", 0 }, { "noises", 0 } });
        const auto both = play (c, { { 0.0, on (52) }, { 0.5, on (57, 0.5f) }, { 1.0, M::noteOff (1, 57) } }, 1.5)[0];
        check (partOf (both, hz (52), 0.2) > 0.002 && partOf (both, hz (57), 0.7) > 4 * partOf (both, hz (52), 0.7) && partOf (both, hz (52), 1.2) > 4 * partOf (both, hz (57), 1.2), "a hammer-on, and a pull-off: " + juce::String (partOf (both, hz (52), 0.2), 4) + "; " + juce::String (partOf (both, hz (57), 0.7), 4) + ", " + juce::String (partOf (both, hz (52), 0.7), 4) + "; " + juce::String (partOf (both, hz (52), 1.2), 4) + ", " + juce::String (partOf (both, hz (57), 1.2), 4));
        check (numPlayed() == 1, "all on one string:" + told());
        m.apply ({ { "hands", 2 }, { "joins", 1 }, { "slideMs", 400 }, { "noises", 0 } });
        const auto slid = play (c, { { 0.0, on (52) }, { 0.4, on (59) } }, 1.3)[0];
        check (partOf (slid, hz (59), 1.0) > 4 * partOf (slid, hz (52), 1.0) && partOf (slid, hz (59), 0.42) < 0.5 * partOf (slid, hz (59), 1.0), "or a slide");

        // Key switches are off until the player says where they are
        m.apply ({});
        check (m.param ("switches").choiceIndex() == 0, "there are no key switches to begin with");
        check (rmsOf (play (c, { { 0.0, on (41) } }, 0.5)[0], 0.0, 0.4) > 0.01, "so that every key plays");
        int fromE = 0; while (fromE < 9 && m.param ("switches").spec.toText ((float) fromE / 9.0f) != "From C2") ++fromE;
        const auto way = [&] (int which, int key = 57) // C2 is 36
        {
            m.apply ({ { "switches", (float) fromE }, { "noises", 0 }, { "wood", 0 }, { "instrument", 2 }, { "pickup", 0 } });
            return play (c, { { 0.0, on (36 + which) }, { 0.1, on (key) } }, 1.6)[0];
        };
        const auto plain = way (PluckedModule::normal), muted = way (PluckedModule::palmMute), dead = way (PluckedModule::dead), harmonic = way (PluckedModule::harmonic);
        check (rmsOf (plain, 0.0, 0.09) < 1.0e-4 && rmsOf (plain, 0.2, 0.5) > 0.01, "a key switch makes no sound of its own");
        check (rmsOf (muted, 0.6, 0.9) < 0.3 * rmsOf (plain, 0.6, 0.9) && rmsOf (muted, 0.1, 0.2) > 0.15 * rmsOf (plain, 0.1, 0.2), "a palm mute is short");
        check (rmsOf (dead, 0.4, 0.6) < 0.05 * rmsOf (plain, 0.4, 0.6), "a dead note shorter still");
        check (partOf (harmonic, 2 * hz (57), 0.3) > 4 * partOf (harmonic, hz (57), 0.3), "a harmonic is an octave up: " + juce::String (partOf (harmonic, hz (57), 0.3)) + ", " + juce::String (partOf (harmonic, 2 * hz (57), 0.3)));

        // A strum goes over the strings
        m.apply ({ { "strum", 1 }, { "strumMs", 300 }, { "noises", 0 } });
        const auto strummed = play (c, { { 0.0, on (48) }, { 0.0, on (55) }, { 0.0, on (64) } }, 1.2)[0];
        check (partOf (strummed, hz (48), 0.7) > 0.0015 && partOf (strummed, hz (64), 0.7) > 0.0015 && rmsOf (strummed, 0.0, 0.06) < rmsOf (strummed, 0.35, 0.5), "a strum down, slowly: " + juce::String (partOf (strummed, hz (48), 0.7), 4) + ", " + juce::String (partOf (strummed, hz (64), 0.7), 4) + "; " + juce::String (rmsOf (strummed, 0.0, 0.06), 4) + ", " + juce::String (rmsOf (strummed, 0.35, 0.5), 4) + told());
        check (numPlayed() >= 4, "uses the strings there are:" + told());
        // One key or two are strummed as they are, on any string and below the lowest
        for (auto keys : std::vector<std::vector<int>> { { 39 }, { 45 }, { 57 }, { 72 }, { 50, 64 }, { 55, 74 } })
        {
            m.apply ({ { "strum", 1 }, { "strumMs", 10 }, { "noises", 0 }, { "buzz", 0 } });
            std::vector<std::pair<double, M>> events;
            for (auto k : keys) events.push_back ({ 0.0, on (k, 0.5f) });
            const auto x = play (c, events, 1.2)[0];
            for (auto k : keys)
            {
                const auto right = partOf (x, hz (k), 0.3), wrong = juce::jmax (partOf (x, hz (k - 5), 0.3), partOf (x, hz (k - 4), 0.3));
                check (right > 0.0008 && right > 4.0 * wrong, "strummed, key " + juce::String (k) + " is that note: " + juce::String (right, 4) + ", a string off " + juce::String (wrong, 4));
            }
        }
        // Bent, and plucked in the middle, where there is no second harmonic
        m.apply ({ { "bendRange", 2 }, { "noises", 0 } });
        const auto bent = play (c, { { 0.0, M::pitchWheel (1, 16383) }, { 0.0, on (57) } }, 1.0)[0];
        check (std::abs (centsOff (bent, hz (59), 0.2)) < 10.0, "bends by two semitones");
        const auto second = [&] (float place) { m.apply ({ { "instrument", 2 }, { "place", place }, { "noises", 0 }, { "buzz", 0 }, { "wood", 0 } }); const auto x = play (c, { { 0.0, on (57, 0.5f) } }, 0.6)[0]; return partOf (x, 2 * hz (57), 0.1) / partOf (x, hz (57), 0.1); };
        check (second (50.0f) < 0.3 * second (12.0f), "where it is plucked is heard");
        // Twelve strings, and lower tunings
        m.apply ({ { "twelve", 1 }, { "noises", 0 } });
        check (partOf (play (c, { { 0.0, on (45) } }, 0.8)[0], hz (57), 0.2) > 0.005, "twelve strings");
        m.apply ({ { "tuning", 1 } });
        play (c, { { 0.0, on (38) } }, 0.3);
        check (m.param ("tuning").text().containsIgnoreCase ("D") && m.fretOf (0) == 0, "tuned down, its lowest string is a D: " + m.param ("tuning").text() + told());
    }

    if (section ("modelled bass"))
    {
        Chain c; effectsOff (c);
        auto& m = c.bass();
        common (c, m, PatchLibrary::bassName, &PatchLibrary::Entry::modelled, bassSounds(), 15);
        for (int kind = 0; kind < 3; ++kind)
            for (int key : { 28, 36, 48, 55 })
            {
                m.apply ({ { "instrument", (float) kind }, { "noises", 0 }, { "buzz", 0 } });
                const auto off = centsOff (play (c, { { 0.0, on (key, 0.5f) } }, 1.2)[0], hz (key), 0.3);
                check (std::abs (off) < 7.0, m.param ("instrument").text() + " is in tune at " + juce::String (key) + ": " + juce::String (off, 1) + " cents");
            }
        m.apply ({});
        check (m.stringsUsed() == 4 || (play (c, { { 0.0, on (40) } }, 0.1), m.stringsUsed() == 4), "it has four strings");
        const auto most = m.param ("tuning").spec.steps - 1;
        auto five = false, six = false;
        for (int t = 0; t <= most; ++t) { m.apply ({ { "tuning", (float) t } }); play (c, { { 0.0, on (40) } }, 0.1); five = five || m.stringsUsed() == 5; six = six || m.stringsUsed() == 6; }
        check (five && six, "or five, or six");
        const auto with = [&] (float plucker) { m.apply ({ { "plucker", plucker }, { "noises", 0 } }); return brightness (play (c, { { 0.0, on (40) } }, 0.6)[0], 0.01, 0.4); };
        const auto fingers = with (0), pick = with (1), slap = with (2);
        check (pick > 1.1 * fingers && slap > 1.1 * fingers, "a plectrum and a slap are brighter than fingers: " + juce::String (fingers, 0) + ", " + juce::String (pick, 0) + ", " + juce::String (slap, 0));
    }

    if (section ("talking synth"))
    {
        // Words into sounds
        const std::pair<const char*, const char*> said[] {
            { "hello", "HH AX L OW" }, { "computer", "K AX M P Y UW T ER" }, { "one", "W AH N" }, { "the", "DH AX" }, { "sing", "S IH NG" }, { "make", "M EY K" }, { "phone", "F OW N" },
            { "night", "N AY T" }, { "she", "SH IY" }, { "ship", "SH IH P" }, { "bed", "B EH D" }, { "music", "M Y UW Z IH K" }, { "singing", "S IH NG IH NG" }, { "changing", "CH EY N JH IH NG" }, { "finger", "F IH NG G ER" } };
        for (const auto& [word, wanted] : said)
        {
            juce::StringArray names;
            for (auto x : speech::soundsOf (word)) names.add (speech::nameOf (x));
            check (names.joinIntoString (" ") == wanted, juce::String (word) + " is " + wanted + ": " + names.joinIntoString (" "));
        }
        const auto count = [] (const juce::String& t) { return (int) speech::syllablesOf (t).size(); };
        check (count ("hello") == 2 && count ("computer") == 3 && count ("one two three") == 3 && count ("") == 0 && count ("...") == 0 && count ("[HH AH L OW]") == 2, "syllables are counted");
        check (count ("la ~ ~") == 3 && speech::syllablesOf ("la ~")[1].carriesOn, "~ is another note for the same syllable");
        check (speech::syllablesOf ("is it?").back().asks && speech::syllablesOf ("it is.").back().endsPhrase, "questions and ends of phrases");
        {
            juce::Random r (4);
            for (int i = 0; i < 300; ++i)
            {
                juce::String t;
                for (int k = 0; k < 40; ++k) t << juce::String::charToString ((juce::juce_wchar) (r.nextInt (12) == 0 ? 0x4e00 + r.nextInt (500) : 32 + r.nextInt (95)));
                for (const auto& x : speech::syllablesOf (t)) check (x.numBefore <= speech::Syllable::most && x.numAfter <= speech::Syllable::most && x.vowel < speech::numSounds && x.from >= 0 && x.from <= x.to && x.to <= t.length(), "any text can be said");
            }
        }

        Chain c; effectsOff (c);
        auto& m = c.voice();
        common (c, m, PatchLibrary::voiceName, &PatchLibrary::Entry::modelled, voiceSounds());
        for (const auto& e : library.entries()) if (e.instrument == PatchLibrary::voiceName && ! e.isUser()) { check (library.load (library.indexOf (e.name, e.category), c) && m.words() == voiceSounds()[(size_t) e.modelled].words, e.name + " brings its words"); }
        effectsOff (c);

        m.apply ({ { "vibrato", 0 }, { "natural", 0 } });
        m.setWords ("one two three");
        play (c, { { 0.0, on (57) } }, 0.1);
        check (m.nextSyllable() == 1, "a key sings a syllable, and the next is ready: " + juce::String (m.nextSyllable()));
        play (c, { { 0.0, on (57) }, { 0.3, M::noteOff (1, 57) }, { 0.4, on (59) }, { 0.7, M::noteOff (1, 59) }, { 0.8, on (60) } }, 1.0);
        check (m.nextSyllable() == 0, "after the last comes the first: " + juce::String (m.nextSyllable()));
        m.setWords ("ah"); m.apply ({ { "vibrato", 0 }, { "natural", 0 }, { "glide", 1 } });
        const auto held = play (c, { { 0.0, on (57) } }, 4.0)[0];
        check (rmsOf (held, 3.5, 3.9) > 0.5 * rmsOf (held, 0.5, 0.9) && rmsOf (held, 3.5, 3.9) > 0.01, "a vowel lasts as long as its key: " + juce::String (rmsOf (held, 0.5, 0.9)) + ", " + juce::String (rmsOf (held, 3.5, 3.9)));
        check (std::abs (centsOff (held, hz (57), 1.0)) < 5.0, "in tune");
        // Vowels by their resonances: "ee" has its first one low and its second high, "ah" the two together
        const auto vowel = [&] (const char* t) { m.setWords (t); const auto x = play (c, { { 0.0, on (45) } }, 1.2)[0]; const auto band = [&] (double lo, double hi) { double e = 0; for (int h = 1; h < 40; ++h) if (const auto f = h * hz (45); f >= lo && f < hi) e += std::pow (partOf (x, f, 0.6), 2.0); return e; }; return band (550, 1300) / (band (1900, 3000) + band (150, 450)); };
        const auto ah = vowel ("[AA]"), ee = vowel ("[IY]");
        check (ah > 8.0 * ee, "ah and ee have mouths of their own: " + juce::String (ah) + ", " + juce::String (ee));

        // The key that starts it again is off until it is chosen; then it does only that
        m.apply ({});
        m.setWords ("one two three");
        check (m.param ("resetKey").choiceIndex() == 0, "there is no key to start over to begin with");
        play (c, { { 0.0, on (36) }, { 0.2, M::noteOff (1, 36) }, { 0.3, on (57) } }, 0.5);
        check (m.nextSyllable() == 2, "so that every key sings");
        m.apply ({ { "resetKey", (float) (1 + 36 - VoiceModule::firstResetKey) } });
        const auto x = play (c, { { 0.0, on (57) }, { 0.3, M::noteOff (1, 57) }, { 0.4, on (59) }, { 0.7, M::noteOff (1, 59) }, { 1.4, on (36) } }, 1.8)[0];
        check (m.nextSyllable() == 0 && rmsOf (x, 1.42, 1.8) < 1.0e-3, "chosen, it goes back to the first word, and is silent: " + juce::String (m.nextSyllable()));
        // Everything at once
        m.apply ({ { "mode", 3 } });
        const auto all = play (c, { { 0.0, on (57) } }, 3.0)[0];
        check (rmsOf (all, 0.05, 0.5) > 0.005 && rmsOf (all, 2.6, 2.9) < 1.0e-3, "one key says everything, and then is silent");
        m.apply ({ { "mode", 0 } });

        m.setWords ("kept with the sound");
        const auto saved = c.saveState();
        m.setWords ("something else");
        c.loadState (*saved);
        check (m.words() == "kept with the sound", "its words are saved with the sound");
        m.setWords (juce::String::repeatedString ("la ", 5000));
        check (m.words().length() <= VoiceModule::mostLetters, "there is an end to how much it is given");
        const auto lots = render (c, 0.3, 0.3);
        check (lots.finite, "and it sings that");
        {
            // Words changed while it sings
            m.setWords ("one two three");
            const auto r = render (c, 1.0, 0.5, 48000, 128, { 57, 60 }, [&] (int i) { if (i % 20 == 0) m.setWords (i % 40 == 0 ? "a" : "many more words than there were before"); });
            check (r.finite && r.peak < 1.3f, "words can change while it sings");
        }
    }

    if (section ("tape and amplifier"))
    {
        const auto through = [&] (Module& e, const std::vector<float>& in, double sr = 48000.0)
        {
            e.enabled = true;
            e.prepare (sr, 256);
            e.reset();
            Sound out;
            juce::AudioBuffer<float> b (2, 256);
            juce::MidiBuffer none;
            for (size_t at = 0; at + 256 <= in.size(); at += 256)
            {
                for (int ch = 0; ch < 2; ++ch) std::copy (in.begin() + (long) at, in.begin() + (long) at + 256, b.getWritePointer (ch));
                e.processBlock (b, none);
                for (int ch = 0; ch < 2; ++ch) out[(size_t) ch].insert (out[(size_t) ch].end(), b.getReadPointer (ch), b.getReadPointer (ch) + 256);
            }
            return out;
        };
        const auto tone = [] (double f, float level, double seconds = 1.0, double sr = 48000.0) { std::vector<float> v ((size_t) (seconds * sr)); for (size_t i = 0; i < v.size(); ++i) v[i] = level * (float) std::sin (juce::MathConstants<double>::twoPi * f * (double) i / sr); return v; };
        const auto db = [] (double x) { return 20.0 * std::log10 (juce::jmax (1.0e-9, x)); };
        const auto steady = [] (Module::Settings more) { Module::Settings all { { "wow", 0 }, { "flutter", 0 } }; all.insert (all.end(), more.begin(), more.end()); return all; };

        const auto tape = createTape();
        check (tape != nullptr && ! tape->info.isInstrument, "there is a tape effect");
        tape->apply (steady ({}));
        auto out = through (*tape, tone (1000, 0.1f))[0];
        check (std::abs (db (partOf (out, 1000)) - db (0.1)) < 3.0, "a quiet sound comes back about as loud: " + juce::String (db (partOf (out, 1000)) + 20.0, 1) + " dB");
        const auto third = [&] (float drive, float level) { tape->apply (steady ({ { "drive", drive } })); const auto x = through (*tape, tone (300, level))[0]; return db (partOf (x, 900) / partOf (x, 300)); };
        const auto clean = third (-6, 0.1f), hot = third (18, 0.5f);
        check (clean < -30.0 && hot > clean + 12.0, "driven, it is richer: " + juce::String (clean, 1) + ", " + juce::String (hot, 1) + " dB");
        tape->apply (steady ({ { "drive", 18 } }));
        {
            const auto x = through (*tape, tone (300, 0.5f))[0];
            check (partOf (x, 600) < 0.1 * partOf (x, 900), "evenly up and down, as tape is");
            // It remembers: going up and coming down pass by different ways, so that the loudest does not come with the input's
            const auto phase = [&] (float level) { const auto y = through (*tape, tone (100, level))[0]; double a = 0, b = 0; for (int i = 24000; i < 24000 + 4800; ++i) { const auto w = juce::MathConstants<double>::twoPi * 100 * i / 48000.0; a += y[(size_t) i] * std::sin (w); b += y[(size_t) i] * std::cos (w); } return std::atan2 (b, a); };
            check (std::abs (phase (0.02f) - phase (0.5f)) > 0.02, "it lags by how loud it is, which only something that remembers does: " + juce::String (phase (0.02f)) + ", " + juce::String (phase (0.5f)));
        }
        tape->apply (steady ({}));
        check (through (*tape, tone (1000, 0.0f))[0] == std::vector<float> (through (*tape, tone (1000, 0.0f))[0].size(), 0.0f), "silence stays silence");
        tape->apply ({ { "hiss", 1 } });
        check (rmsOf (through (*tape, tone (1000, 0.0f))[0], 0.5, 0.9) > 1.0e-4, "until there is hiss");
        const auto high = [&] (float speed) { tape->apply (steady ({ { "speed", speed } })); const auto x = through (*tape, tone (14000, 0.05f))[0]; return partOf (x, 14000); };
        check (high (4) > 1.5 * high (0), "faster tape has more highs");
        tape->apply ({ { "wow", 1 }, { "flutter", 1 } });
        out = through (*tape, tone (1000, 0.1f, 2.0))[0];
        check (partOf (out, 1000, 0.3, 48000.0, 65536) < 0.9 * 0.1, "wow and flutter move the pitch");

        const auto amp = createAmplifier();
        check (amp != nullptr && ! amp->info.isInstrument, "there is an amplifier");
        const auto rich = [&] (float model, float gain) { amp->apply ({ { "model", model }, { "gain", gain }, { "cabinet", 0 } }); const auto x = through (*amp, tone (200, 0.2f))[0]; double e = 0; for (int h = 2; h < 20; ++h) e += std::pow (partOf (x, 200.0 * h), 2.0); return db (std::sqrt (e) / partOf (x, 200)); };
        const auto quiet = rich (0, 0.1f), lead = rich (3, 0.9f);
        check (quiet < -25.0 && lead > -14.0, "clean, or distorted: " + juce::String (quiet, 1) + ", " + juce::String (lead, 1) + " dB");
        const auto fizz = [&] (float cabinet) { amp->apply ({ { "model", 3 }, { "gain", 0.7f }, { "cabinet", cabinet } }); const auto x = through (*amp, tone (200, 0.2f))[0]; double e = 0; for (int h = 35; h < 60; h += 2) e += std::pow (partOf (x, 200.0 * h), 2.0); return std::sqrt (e) / partOf (x, 200); };
        for (int cab = 1; cab <= 6; ++cab) check (fizz ((float) cab) < 0.5 * fizz (0), "a loudspeaker takes the fizz away: " + juce::String (cab));
        for (int model = 0; model < 6; ++model)
            for (float gain : { 0.0f, 0.5f, 1.0f })
            {
                amp->apply ({ { "model", (float) model }, { "gain", gain } });
                const auto x = through (*amp, tone (220, 0.2f))[0];
                const auto level = db (rmsOf (x, 0.4, 0.9) / (0.2 * std::sqrt (0.5)));
                check (level > -12.0 && level < 9.0, amp->param ("model").text() + " at " + juce::String (gain) + " is about as loud as what goes in: " + juce::String (level, 1) + " dB");
            }
        amp->apply ({ { "gate", 0.6f }, { "model", 3 } });
        check (rmsOf (through (*amp, tone (200, 0.0005f))[0], 0.5, 0.9) < 0.3 * [&] { amp->apply ({ { "model", 3 } }); return rmsOf (through (*amp, tone (200, 0.0005f))[0], 0.5, 0.9); }(), "a gate keeps what is hardly there quiet");
        for (auto* e : { tape.get(), amp.get() })
        {
            juce::Random r (8);
            for (int k = 0; k < 60; ++k)
            {
                for (auto* q : e->params()) q->set (k < 2 ? (float) k : r.nextFloat());
                auto noise = tone (100.0 + 50.0 * k, 1.0f, 0.15);
                for (auto& v : noise) v += r.nextFloat() - 0.5f;
                for (double sr : { 44100.0, 192000.0 })
                {
                    const auto y = through (*e, noise, sr);
                    check (std::all_of (y[0].begin(), y[0].end(), [] (float v) { return std::isfinite (v) && std::abs (v) < 12.0f; }), e->info.name + " is stable however it is set");
                }
            }
            for (const auto& preset : e->factoryPresets()) { e->apply (preset.settings); check (rmsOf (through (*e, tone (220, 0.2f))[0], 0.4, 0.9) > 0.02, e->info.name + ": " + preset.name); }
        }
        // A sound that brings an amplifier: it is there with that sound, and goes with it
        Chain c;
        const auto& sounds = guitarSounds();
        const auto it = std::find_if (sounds.begin(), sounds.end(), [] (const auto& g) { return ! g.amplifier.empty(); });
        const auto has = [&] { for (int i = 0; i < c.numEffects(); ++i) if (c.effectAt (i).info.id == "amp") return true; return false; };
        check (it != sounds.end() && library.load (library.indexOf (it->name, it->category), c) && has(), "a guitar with an amplifier brings one");
        check (library.load (library.indexOf (PatchLibrary::pianoName, pianoSounds()[0].category), c) && ! has(), "which goes when another sound comes");
        check (library.load (library.indexOf (it->name, it->category), c), "and comes back");
        const auto state = c.saveState();
        Chain d;
        d.loadState (*state);
        check (library.load (library.indexOf (PatchLibrary::pianoName, pianoSounds()[0].category), d), "also after it was saved");
        auto left = false; for (int i = 0; i < d.numEffects(); ++i) left = left || d.effectAt (i).info.id == "amp";
        check (! left, "it still goes with its sound");
    }

    if (section ("binaural poly"))
    {
        Chain c; effectsOff (c);
        auto& m = c.binaural();
        common (c, m, PatchLibrary::binauralName, &PatchLibrary::Entry::binaural, binauralSounds());
        const auto set = [&] (Module::Settings more)
        {
            Module::Settings all { { "super", 0 }, { "mix", 0 }, { "cutoff", 18000 }, { "resonance", 0 }, { "envelope", 0 }, { "keyFollow", 0 }, { "touch", 0 }, { "tune2", 0 }, { "drift", 0 }, { "sustain2", 1 }, { "spread", 0 } };
            all.insert (all.end(), more.begin(), more.end());
            m.apply (all);
        };
        const auto apart = [&] (const Sound& x) { double sum = 0, all = 0; for (size_t i = 4800; i < x[0].size(); ++i) { const double d = x[0][i] - x[1][i]; sum += d * d; all += x[0][i] * x[0][i]; } return std::sqrt (sum / juce::jmax (1.0e-12, all)); };
        for (int w : { 0, 1, 2, 3, 5 })
            for (int key : { 33, 57, 81 })
            {
                set ({ { "wave1", (float) w } });
                const auto x = play (c, { { 0.0, on (key) } }, 0.6)[0];
                double most = 0; for (int h = 1; h < 6; ++h) most = juce::jmax (most, partOf (x, hz (key) * h));
                double worst = 0; for (double k : { 1.41, 2.37, 3.43 }) worst = juce::jmax (worst, partOf (x, hz (key) * k));
                check (most > (w == 5 ? 0.015 : 0.05) && (key < 40 || worst < 0.01 * most), "oscillator 1, wave " + juce::String (w) + " at " + juce::String (key) + ": " + juce::String (most) + ", " + juce::String (worst / most, 5));
                set ({ { "wave2", (float) w }, { "mix", 1 } });
                const auto y = play (c, { { 0.0, on (key) } }, 0.6)[0];
                check (partOf (y, hz (key)) > 0.05, "oscillator 2, wave " + juce::String (w));
            }
        // Both ears hear the same until something is different between them
        set ({});
        check (apart (play (c, { { 0.0, on (57) } }, 0.6)) < 1.0e-3, "one oscillator is in the middle");
        set ({ { "super", 2 }, { "detune", 0.5f } });
        check (apart (play (c, { { 0.0, on (57) } }, 0.6)) > 0.3, "its sisters are on either side");
        set ({ { "cutoff", 800 }, { "filterLfo", 0.5f }, { "lfoRate", 3 }, { "lfoPhase", 0 } });
        check (apart (play (c, { { 0.0, on (57) } }, 0.8)) < 1.0e-3, "an LFO in step moves both ears alike");
        set ({ { "cutoff", 800 }, { "filterLfo", 0.5f }, { "lfoRate", 3 }, { "lfoPhase", 0.5f } });
        check (apart (play (c, { { 0.0, on (57) } }, 0.8)) > 0.2, "and half a turn apart, each on its own");
        set ({ { "cutoff", 800 }, { "filterLfo", 0.5f }, { "lfoRate", 3 }, { "lfoPhase", 0.5f }, { "super", 2 }, { "binaural", 0 } });
        check (apart (play (c, { { 0.0, on (57) } }, 0.8)) < 1.0e-3, "switched off, it is mono");
        set ({ { "wave2", 1 }, { "relation", 2 }, { "tune2", 7 }, { "mix", 1 } });
        auto x = play (c, { { 0.0, on (60) } }, 0.6)[0];
        check (partOf (x, hz (60)) > 0.03 && partOf (x, hz (67)) < 0.1 * partOf (x, hz (60)), "sync");
        set ({ { "wave1", 0 }, { "wave2", 0 }, { "relation", 1 }, { "tune2", 7 }, { "mix", 1 } });
        x = play (c, { { 0.0, on (60) } }, 0.6)[0];
        check (partOf (x, hz (67) - hz (60)) > 5 * partOf (x, hz (60)), "ring modulation");
        set ({ { "wave1", 4 }, { "cutoff", 700 }, { "resonance", 1 } });
        x = play (c, { { 0.0, on (45) } }, 0.8)[0];
        check (std::abs (pitchOf (x, 48000) - 700) < 60, "the filter sings: " + juce::String (pitchOf (x, 48000)));
        set ({ { "cutoff", 500 }, { "m46", 60 } }); // touch to the low-pass
        const auto soft = play (c, { { 0.0, on (45, 0.1f) } }, 0.6)[0], hard = play (c, { { 0.0, on (45, 1.0f) } }, 0.6)[0];
        check (partOf (hard, 1760) > 4 * partOf (soft, 1760), "the matrix: touch opens the filter");
        set ({ { "cutoff", 1500 }, { "m46", -60 } });
        const auto down = play (c, { { 0.0, on (45, 1.0f) } }, 0.6)[0];
        set ({ { "cutoff", 1500 } });
        check (partOf (down, 1760) < 0.3 * partOf (play (c, { { 0.0, on (45, 1.0f) } }, 0.6)[0], 1760), "or closes it");
        set ({ { "wave1", 0 }, { "ribbonRange", 12 } });
        m.param ("ribbon").set (1.0f);
        x = play (c, { { 0.0, on (57) } }, 0.6)[0];
        check (partOf (x, 440) > 10 * partOf (x, 220), "the ribbon bends");
        set ({ { "wave1", 0 }, { "mode", 2 }, { "unison", 3 }, { "unisonDetune", 0 } });
        x = play (c, { { 0.0, on (57) } }, 0.6)[0];
        check (partOf (x, 220) > 0.03 && partOf (x, 440) > 0.03, "unison in octaves");
        // Round and round, envelope 1 opens the filter again and again
        set ({ { "cutoff", 200 }, { "envelope", 60 }, { "mode1", 2 }, { "attack1", 60 }, { "decay1", 150 }, { "sustain1", 0 } });
        x = play (c, { { 0.0, on (45) } }, 2.0)[0];
        int opened = 0; auto was = false;
        for (double t = 0.2; t < 1.9; t += 0.01) { double jumps = 0; for (auto i = (size_t) (t * 48000); i < (size_t) (t * 48000) + 480; ++i) jumps += std::abs (x[i + 1] - x[i]); const auto isOpen = jumps / 480 > 0.0015; opened += isOpen && ! was; was = isOpen; }
        check (opened >= 4, "envelope 1 goes round: " + juce::String (opened));
        // More keys than voices: it takes the oldest, and all stop
        set ({});
        std::vector<Event> many;
        for (int k = 0; k < 16; ++k) many.push_back ({ 0.02 * k, on (48 + k) });
        for (int k = 0; k < 16; ++k) many.push_back ({ 0.8, M::noteOff (1, 48 + k) });
        x = play (c, many, 3.0)[0];
        check (rmsOf (x, 0.5, 0.7) > 0.05 && rmsOf (x, 2.5, 2.9) < 1.0e-4, "more keys than voices");
    }
}

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::ScopedNoDenormals noDenormals;
    const juce::ArgumentList args (argc, argv);
    onlySection = args.getValueForOption ("--section");

    // Plugins run in another copy of this very program
    PluginWorker::extraFormats = [] (juce::AudioPluginFormatManager& m) { m.addFormat (std::make_unique<TestFormat>()); };
    if (const juce::StringArray all (argv + 1, argc - 1); PluginWorker::isWorker (all))
    {
        const auto worker = PluginWorker::start (all);
        // Turned by hand: on macOS a console program's runDispatchLoop() can return at once, leaving the work undone
        while (! juce::MessageManager::getInstance()->hasStopMessageBeenSent()) juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        return 0;
    }

    // A process to watch, for the test of what the computer is doing: it waits, then ends
    if (args.containsOption ("--idle"))
    {
        juce::Thread::sleep (juce::jlimit (0, 10000, args.getValueForOption ("--idle").getIntValue()));
        return 0;
    }

    // Each line as it is written, so that a crash on a build machine still shows how far it got, and where
    std::cout << std::unitbuf;

    // Every built-in instrument's settings, one a line, for working on them
    if (args.containsOption ("--list-settings"))
    {
        Chain c;
        for (auto* id : { "obxf", "fm", "ladder", "wave", "supersaw", "bassline", "mono", "poly", "fmmatrix", "grand", "morph", "hyper", "patch", "pin", "duo", "atomic", "binaural", "computer8", "console8", "console16" })
            if (auto* m = c.instrumentWithId (id))
            for (auto* p : m->params())
                std::cout << m->info.id << "\t" << p->spec.id << "\t" << p->spec.name << "\t" << (int) p->spec.kind << "\t"
                          << p->spec.toNatural (0.0f) << "\t" << p->spec.toNatural (1.0f) << "\t" << p->spec.toNatural (p->spec.defaultValue) << std::endl;
        return 0;
    }
    if (args.containsOption ("--import")) return importFrom (args);
    if (args.containsOption ("--imports-only"))
    {
        auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("easykeys-imports", "");
        testPresetImport (folder);
        folder.deleteRecursively();
        std::cout << failures << " failures" << std::endl;
        return failures == 0 ? 0 : 1;
    }

    // The plugin, as a DAW sees it: found in its bundle, played, its screen opened, saved into a
    // project and opened again from it. Run with a home folder of its own (see CMakeLists.txt).
    if (args.containsOption ("--vst3"))
    {
        section ("the VST3 plugin");
        const auto bundle = juce::File (args.getValueForOption ("--vst3"));
        juce::VST3PluginFormat format;
        juce::OwnedArray<juce::PluginDescription> found;
        format.findAllTypesForFile (found, bundle.getFullPathName());
        check (found.size() == 1 && found[0]->isInstrument && found[0]->name == "EasyKeys", "a DAW finds one instrument in " + bundle.getFullPathName());
        if (found.size() != 1) return 1;
        const auto make = [&]
        {
            juce::String error;
            auto p = format.createInstanceFromDescription (*found[0], 48000.0, 512, error);
            check (p != nullptr, "it loads " + error);
            return p;
        };
        const auto settle = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (300); };

        auto plugin = make();
        if (plugin == nullptr) return 1;
        check (plugin->getTotalNumOutputChannels() == 2 && plugin->getTotalNumInputChannels() == 0, "it plays in stereo, with its input off at first");
        plugin->prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> b (2, 512);
        juce::MidiBuffer m;
        const auto play = [&] (juce::AudioProcessor& p, double seconds, int note, int size = 512) // never more than it was told of
        {
            auto peak = 0.0f;
            b.setSize (2, size, false, false, true);
            for (int done = 0; done < (int) (seconds * p.getSampleRate()); done += size)
            {
                b.clear();
                if (done == 0 && note >= 0) m.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 10);
                p.processBlock (b, m);
                m.clear();
                const auto level = b.getMagnitude (0, size);
                if (! std::isfinite (level)) return -1.0f;
                peak = juce::jmax (peak, level);
            }
            return peak;
        };
        settle();
        const auto peak = play (*plugin, 1.5, 60);
        check (peak > 0.01f && peak <= 1.0f, "it plays a note: " + juce::String (peak));

        if (std::unique_ptr<juce::AudioProcessorEditor> editor (plugin->createEditorIfNeeded()); editor != nullptr)
        {
            check (editor->getWidth() >= 800 && editor->getHeight() >= 500, "its screen opens");
            editor->setSize (1000, 625);
            settle();
            plugin->editorBeingDeleted (editor.get());
        }
        else check (false, "its screen opens");
        check (play (*plugin, 0.2, -1) >= 0.0f, "and it plays on when its screen is closed");

        juce::MemoryBlock state;
        plugin->getStateInformation (state);
        check (state.getSize() > 100, "it saves into the project");
        plugin->releaseResources();
        plugin = nullptr;

        auto again = make();
        if (again == nullptr) return 1;
        again->setStateInformation (state.getData(), (int) state.getSize());
        settle();
        juce::MemoryBlock reopened;
        again->getStateInformation (reopened);
        check (reopened == state, "and opens from it as it was");
        again->prepareToPlay (44100.0, 256);
        const auto replayed = play (*again, 1.5, 64, 256);
        check (replayed > 0.01f && replayed <= 1.0f, "and plays again: " + juce::String (replayed));
        again->releaseResources();
        again = nullptr;
        settle();
        std::cout << (failures == 0 ? "All passed" : juce::String (failures) + " failed") << std::endl;
        return failures == 0 ? 0 : 1;
    }

   #if JUCE_LINUX && defined (__GLIBC__)
    // What each instrument costs when it is ready to play, as every part of every loaded layout holds one of each
    if (args.containsOption ("--memory"))
    {
        const auto heap = [] { const auto m = mallinfo2(); return (double) (m.uordblks + m.hblkhd) / 1048576.0; };
        const auto cost = [&] (const char* name, auto make)
        {
            auto first = make(); // what all copies share, made by the first, isn't counted
            first->prepareToPlay (48000, 256);
            if (auto* mod = dynamic_cast<Module*> (first.get())) mod->chosen();
            const auto before = heap();
            std::vector<std::unique_ptr<juce::AudioProcessor>> made;
            for (int i = 0; i < 4; ++i) { made.push_back (make()); made.back()->prepareToPlay (48000, 256); }
            const auto ready = heap();
            for (auto& m : made) if (auto* mod = dynamic_cast<Module*> (m.get())) mod->chosen();
            std::cout << name << ": " << (ready - before) / 4.0 << " MB, and " << (heap() - ready) / 4.0 << " MB more once chosen" << std::endl;
        };
        cost ("Chain, everything in it", [] { struct C : juce::AudioProcessor {
            Chain c; C() {} const juce::String getName() const override { return {}; } void prepareToPlay (double r, int b) override { c.prepare (r, b); }
            void releaseResources() override {} void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
            double getTailLengthSeconds() const override { return 0; } bool acceptsMidi() const override { return true; } bool producesMidi() const override { return false; }
            juce::AudioProcessorEditor* createEditor() override { return nullptr; } bool hasEditor() const override { return false; }
            int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; } void setCurrentProgram (int) override {}
            const juce::String getProgramName (int) override { return {}; } void changeProgramName (int, const juce::String&) override {}
            void getStateInformation (juce::MemoryBlock&) override {} void setStateInformation (const void*, int) override {} };
            return std::make_unique<C>(); });
       #define EASYKEYS_COST(T) cost (#T, [] { return std::make_unique<T>(); });
        EASYKEYS_COST (ObxfModule) EASYKEYS_COST (FmModule) EASYKEYS_COST (OrganModule) EASYKEYS_COST (LadderModule) EASYKEYS_COST (ClavModule)
        EASYKEYS_COST (SupersawModule) EASYKEYS_COST (BassLineModule) EASYKEYS_COST (MonoSynthModule) EASYKEYS_COST (VintagePolyModule)
        EASYKEYS_COST (FmMatrixModule) EASYKEYS_COST (GrandPolyModule) EASYKEYS_COST (MorphLeadModule) EASYKEYS_COST (HyperSynthModule)
        EASYKEYS_COST (PatchSynthModule) EASYKEYS_COST (PinSynthModule) EASYKEYS_COST (DuoSynthModule) EASYKEYS_COST (AtomicModule) EASYKEYS_COST (BinauralModule) EASYKEYS_COST (ComputerChipModule) EASYKEYS_COST (Console8Module) EASYKEYS_COST (Console16Module) EASYKEYS_COST (PipeOrganModule) EASYKEYS_COST (PianoModule) EASYKEYS_COST (GuitarModule) EASYKEYS_COST (BassModule) EASYKEYS_COST (VoiceModule) EASYKEYS_COST (WaveModule) EASYKEYS_COST (VocoderModule)
        EASYKEYS_COST (SamplerModule) EASYKEYS_COST (PlayerModule) EASYKEYS_COST (Arpeggiator)
        cost ("PluginModule", [] { return std::make_unique<PluginModule>(); });
        cost ("drive", [] { return std::unique_ptr<juce::AudioProcessor> (createDrive().release()); });
        cost ("eq", [] { return std::unique_ptr<juce::AudioProcessor> (createEq().release()); });
        cost ("chorus", [] { return std::unique_ptr<juce::AudioProcessor> (createChorus().release()); });
        cost ("delay", [] { return std::unique_ptr<juce::AudioProcessor> (createDelay().release()); });
        cost ("tape", [] { return std::unique_ptr<juce::AudioProcessor> (createTape().release()); });
        cost ("amp", [] { return std::unique_ptr<juce::AudioProcessor> (createAmplifier().release()); });
        cost ("reverb", [] { return std::unique_ptr<juce::AudioProcessor> (createReverb().release()); });
       #undef EASYKEYS_COST
        return 0;
    }
   #endif
   #if ! JUCE_LINUX // where the memory and thread checks have handlers of their own
    juce::SystemStats::setApplicationCrashHandler ([] (void*)
    {
        std::cout << "CRASHED\n" << juce::SystemStats::getStackBacktrace() << std::endl;
        std::_Exit (3);
    });
   #endif

    auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("easykeys-test", "");
    deletedGoToTrash = false; // the tests leave the player's Trash alone
    makeTestBank (temp.getChildFile ("samples/test"));
   #if JUCE_WINDOWS
    _putenv_s ("EASYKEYS_SAMPLES", temp.getChildFile ("samples").getFullPathName().toRawUTF8());
   #else
    setenv ("EASYKEYS_SAMPLES", temp.getChildFile ("samples").getFullPathName().toRawUTF8(), 1);
   #endif
    SampleStore::patient = BackingTrack::patient = true;
    PluginLink::patient = true;
    PluginList::settings = temp.getChildFile ("Plugins.xml");
    PatchLibrary library (temp);

    const auto tablesFrom = juce::Time::getMillisecondCounterHiRes();
    wavetables();
    std::cout << "wavetables worked out in " << juce::Time::getMillisecondCounterHiRes() - tablesFrom << " ms" << std::endl;

    if (args.containsOption ("--download")) // the real thing, into a folder that must be empty
    {
        SampleStore::onlyIn = args.getFileForOption ("--download");
        SampleDownloads downloads;
        const auto& pack = *std::find_if (SamplePack::all().begin(), SamplePack::all().end(), [] (auto& p) { return p.id == "epiano"; });
        const auto follow = [&] (float stopAt)
        {
            downloads.start (pack);
            auto shown = -1;
            while (downloads.isBusy())
            {
                const auto s = downloads.statusOf (pack);
                if (const auto now = (int) (s.done * 10); now != shown) { shown = now; std::cout << (int) s.state << ":" << now * 10 << "% " << std::flush; }
                if (s.state == SampleDownloads::State::downloading && s.done >= stopAt) downloads.cancel (pack);
                juce::Thread::sleep (20);
            }
            juce::Thread::sleep (2500);
            std::cout << "-> installed " << pack.isInstalled() << " " << downloads.statusOf (pack).problem << ", left there: "
                      << SampleStore::onlyIn.findChildFiles (juce::File::findFilesAndDirectories, false, "*").size() << std::endl;
        };
        follow (0.3f);
        follow (2.0f);
        return pack.isInstalled() ? 0 : 1;
    }

    if (args.containsOption ("--probe")) // one plugin file, loaded here rather than in another program, to see what it is like
    {
        juce::AudioPluginFormatManager formats;
        PluginWorker::addFormats (formats);
        for (auto* f : formats.getFormats())
        {
            juce::OwnedArray<juce::PluginDescription> found;
            f->findAllTypesForFile (found, args.getValueForOption ("--probe"));
            for (auto* d : found)
            {
                juce::String problem;
                auto p = formats.createPluginInstance (*d, 48000.0, 256, problem);
                std::cout << d->name << ": " << (p == nullptr ? "not loaded, " + problem : juce::String()) << std::endl;
                if (p == nullptr) continue;
                std::cout << "  parameters " << p->getParameters().size() << ", editor " << p->hasEditor() << ", in " << p->getTotalNumInputChannels() << ", out " << p->getTotalNumOutputChannels()
                          << ", programs " << p->getNumPrograms() << ", tail " << p->getTailLengthSeconds() << ", latency " << p->getLatencySamples() << std::endl;
                if (args.containsOption ("--editor"))
                {
                    std::cout << "  making its window" << std::endl;
                    juce::DocumentWindow w (d->name, juce::Colours::grey, 0);
                    w.setUsingNativeTitleBar (true);
                    auto* e = p->createEditorAndMakeActive();
                    std::cout << "  editor " << (e != nullptr) << std::endl;
                    if (e != nullptr) { w.setContentOwned (e, true); w.setVisible (true); }
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (3000);
                    std::cout << "  shown for 3 s" << std::endl;
                }
                for (auto* x : p->getParameters()) std::cout << "  " << x->getName (40) << " = " << x->getCurrentValueAsText() << (x->isAutomatable() ? "" : " (not automatable)") << std::endl;
            }
        }
        return 0;
    }

    if (args.containsOption ("--windows")) // plugin files of yours, all started as in a song, then their windows opened one at a time
    {
        juce::SharedResourcePointer<PluginList> list;
        juce::StringArray folders;
        const auto files = juce::StringArray::fromTokens (args.getValueForOption ("--windows"), ";", {});
        for (const auto& f : files) folders.addIfNotAlreadyThere (juce::File (f).getParentDirectory().getFullPathName());
        list->setFolders (folders);
        while (list->isScanning()) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        std::vector<std::unique_ptr<Chain>> chains;
        for (const auto& f : files)
            for (const auto& d : list->instruments())
                if (d.fileOrIdentifier == f)
                {
                    auto& c = *chains.emplace_back (std::make_unique<Chain>());
                    effectsOff (c);
                    c.prepare (48000.0, 256);
                    c.plugin().choose (d);
                    c.use (c.plugin());
                }
        juce::AudioBuffer<float> b (2, 256);
        const auto play = [&] (int ms)
        {
            for (const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms; juce::Time::getMillisecondCounter() < end;)
            {
                for (auto& c : chains) { juce::MidiBuffer midi; c->render (b, midi); }
                juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
            }
        };
        play (3000);
        for (size_t i = 0; i < chains.size(); ++i)
        {
            auto& m = chains[i]->plugin();
            std::cout << i << ": " << m.status() << (m.isRunning() ? " running" : "") << ", window " << m.hasWindow() << std::endl;
            m.openWindow();
            play (2500);
            std::cout << "window " << i << " open: " << m.status() << (m.isRunning() ? " running" : "") << ", wanted " << m.isWindowWanted() << std::endl;
            play (3000);
        }
        return 0;
    }

    if (args.containsOption ("--plugins")) // the real ones in a folder of yours: what is there, and how the instruments sound
    {
        juce::SharedResourcePointer<PluginList> list;
        list->setFolders ({ args.getFileForOption ("--plugins").getFullPathName() });
        while (list->isScanning()) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        for (const auto& f : list->files()) std::cout << f.path << ": " << f.plugins.size() << " plugins" << std::endl;
        for (const auto& d : list->instruments())
        {
            Chain c; effectsOff (c);
            auto& m = c.plugin();
            const auto from = juce::Time::getMillisecondCounterHiRes();
            c.prepare (48000.0, 256);
            m.choose (d);
            c.use (m);
            for (int i = 0; i < 2000 && m.status().startsWith ("Starting"); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            std::cout << d.name << " by " << d.manufacturerName << ", " << (m.isRunning() ? "running" : m.status()) << " after " << juce::Time::getMillisecondCounterHiRes() - from << " ms, "
                      << m.extraParams().size() << " controls" << std::endl;
            for (size_t i = 0; i < juce::jmin<size_t> (12, m.extraParams().size()); ++i) std::cout << "  " << m.extraParams()[i]->spec.name << ": " << m.extraParams()[i]->text() << std::endl;
            const auto r = render (c, 1.0, 2.0);
            std::cout << "  a chord: peak " << r.peak << ", loudness " << r.rms << ", tail " << r.tail << ", finite " << r.finite << std::endl;

            // As fast as a sound card asks for it, to see whether it answers in time
            PluginLink::patient = false;
            juce::AudioBuffer<float> b (2, 256);
            int silent = 0; double longest = 0, sum = 0;
            for (int i = 0; i < 1000; ++i)
            {
                juce::MidiBuffer midi;
                if (i == 0) for (int n : { 48, 60, 64, 67 }) midi.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 0);
                const auto t = juce::Time::getMillisecondCounterHiRes();
                c.render (b, midi);
                const auto took = juce::Time::getMillisecondCounterHiRes() - t;
                longest = juce::jmax (longest, took); sum += took;
                if (i > 20 && b.getMagnitude (0, 256) == 0.0f) ++silent;
                juce::Thread::sleep (juce::jmax (0, (int) (5.33 - took)));
            }
            std::cout << "  in time with a sound card: " << sum / 1000 << " ms for a block of 5.3, at most " << longest << ", late " << silent << " times in 1000" << std::endl;
            PluginLink::patient = true;
            if (args.containsOption ("--window"))
            {
                m.openWindow();
                for (int i = 0; i < 300; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
                std::cout << "  its window: " << (m.hasWindow() ? "has one" : "has none") << ", " << (m.isWindowWanted() ? "open" : "closed") << std::endl;
                juce::File (args.getValueForOption ("--window")).getChildFile (d.name + ".shown").create();
                for (int i = 0; i < 400; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10); // for a picture of it
            }
        }
        for (const auto& d : list->effects())
        {
            Chain c; effectsOff (c);
            c.prepare (48000.0, 256);
            c.use (c.wave());
            const auto dryChord = render (c, 0.5, 2.0);
            auto* m = dynamic_cast<PluginModule*> (c.addEffect ("plugin-effect", 0));
            m->choose (d);
            const auto from = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 2000 && m->status().startsWith ("Starting"); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            std::cout << d.name << " by " << d.manufacturerName << " (" << d.category << "), " << (m->isRunning() ? "running" : m->status()) << " after " << juce::Time::getMillisecondCounterHiRes() - from << " ms, "
                      << m->extraParams().size() << " controls, " << (m->hasWindow() ? "a window" : "no window") << std::endl;
            for (size_t i = 0; i < juce::jmin<size_t> (16, m->extraParams().size()); ++i) std::cout << "  " << m->extraParams()[i]->spec.name << ": " << m->extraParams()[i]->text() << std::endl;
            const auto r = render (c, 0.5, 2.0);
            std::cout << "  a chord without it: peak " << dryChord.peak << ", tail " << dryChord.tail << "; with it: peak " << r.peak << ", loudness " << r.rms << ", tail " << r.tail << ", finite " << r.finite << std::endl;
            PluginLink::patient = false;
            juce::AudioBuffer<float> b (2, 256);
            double longest = 0, sum = 0;
            for (int i = 0; i < 1000; ++i)
            {
                juce::MidiBuffer midi;
                if (i == 0) for (int n : { 48, 60, 64, 67 }) midi.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 0);
                const auto t = juce::Time::getMillisecondCounterHiRes();
                c.render (b, midi);
                const auto took = juce::Time::getMillisecondCounterHiRes() - t;
                longest = juce::jmax (longest, took); sum += took;
                juce::Thread::sleep (juce::jmax (0, (int) (5.33 - took)));
            }
            std::cout << "  in time with a sound card: " << sum / 1000 << " ms for a block of 5.3 with the synth, at most " << longest << std::endl;
            PluginLink::patient = true;
            if (args.containsOption ("--window"))
            {
                m->openWindow();
                for (int i = 0; i < 300; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
                std::cout << "  its window: " << (m->isWindowWanted() ? "open" : "closed") << ", " << m->status() << std::endl;
                juce::File (args.getValueForOption ("--window")).getChildFile (d.name + ".shown").create();
                for (int i = 0; i < 400; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            }
        }
        return 0;
    }

    if (args.containsOption ("--track")) // plays a file of your own, such as an MP3, and says what came out
    {
        Song s; s.prepare (48000, 256);
        const auto opened = s.track.open (args.getFileForOption ("--track"));
        std::cout << (opened.wasOk() ? "opened" : opened.getErrorMessage()) << ", " << s.track.length() << " s" << std::endl;
        s.track.play();
        juce::AudioBuffer<float> out (2, 256);
        float peak = 0, last = 0, step = 0; int rises = 0, blocks = 0; bool low = false;
        for (; s.track.isPlaying() && blocks < 48000; ++blocks)
        {
            s.render (out, {});
            peak = juce::jmax (peak, out.getMagnitude (0, 256));
            for (int i = 0; i < 256; ++i) { const auto x = out.getSample (0, i); step = juce::jmax (step, std::abs (x - last)); last = x; if (x < -0.02f) low = true; else if (low && x > 0.02f) { low = false; ++rises; } }
        }
        const auto played = blocks * 256 / 48000.0;
        std::cout << "played " << played << " s, peak " << peak << ", about " << rises / juce::jmax (0.001, played) << " Hz, largest step " << step << std::endl;
        s.stopped();
        return opened.wasOk() ? 0 : 1;
    }

    if (args.containsOption ("--snapshot")) // pictures of every panel, for checking the design
    {
        const auto folder = args.getExistingFolderForOption ("--snapshot");
        Song song;
        AudioHost host (song);
        SongLibrary songs (temp);
        MainView view (song, host, library, songs, nullptr);
        auto& c = view.selectedPart().chain;
        const auto save = [&] (const juce::String& name)
        {
            const auto image = view.createComponentSnapshot (view.getLocalBounds());
            juce::FileOutputStream out (folder.getChildFile (name + ".png"));
            out.setPosition (0); out.truncate();
            juce::PNGImageFormat().writeImageToStream (image, out);
        };
        view.setSize (1280, 800);
        for (int p = 0; p < (int) c.instrument().panel().size(); ++p) { view.show (c.instrument(), p); save ("synth" + juce::String (p)); }
        c.use (c.ladder()); view.show (c.ladder()); save ("surprise-button"); c.use (c.synth());
        {
            PerformanceView monitor (host);
            monitor.setSize (600, PerformanceView::heightFor (juce::SystemStats::getNumCpus()));
            for (int i = 0; i < 3; ++i) { juce::Thread::sleep (250); monitor.sampleNow(); }
            const auto image = monitor.createComponentSnapshot (monitor.getLocalBounds());
            juce::FileOutputStream out (folder.getChildFile ("monitor.png"));
            out.setPosition (0); out.truncate();
            juce::PNGImageFormat().writeImageToStream (image, out);
        }
        {
            const auto before = c.saveState();
            for (int i = 0; i < c.numEffects(); ++i) { view.show (c.effectAt (i)); save (c.effectAt (i).info.id); }
            // Every kind, as many at a time as a chain holds
            const auto& types = Chain::effectTypes();
            for (size_t from = 0; from < types.size(); from += Chain::maxEffects)
            {
                while (c.numEffects() > 0) c.removeEffect (0);
                for (size_t t = from; t < juce::jmin (types.size(), from + Chain::maxEffects); ++t)
                    if (auto* m = c.addEffect (types[t].id, c.numEffects())) m->enabled = false;
                for (int i = 0; i < c.numEffects(); ++i) { view.show (c.effectAt (i)); save (c.effectAt (i).info.id); }
            }
            while (c.numEffects() > 3) c.removeEffect (3);
            c.swapEffect (0, "drive"); c.effectAt (2).enabled = true;
            view.show (c.effectAt (2)); save ("two-drives");
            c.loadState (*before);
            view.show (c.instrument());
        }
        {
            SampleStore::onlyIn = folder.getChildFile ("player-samples");
            const auto files = folder.getChildFile ("player-files");
            files.createDirectory();
            juce::Array<juce::File> kit;
            for (auto* n : { "Kick deep", "Snare tight", "Clap", "Hat closed", "Hat open", "Crowd cheering in the hall", "Riser" }) kit.add (makeTone (files.getChildFile (juce::String (n) + ".wav"), 0.5, 100.0 + 40.0 * kit.size(), 48000.0));
            c.use (c.player());
            view.show (c.player()); save ("player-empty");
            c.player().import (kit, 48);
            while (c.player().isImporting()) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
            view.show (c.player()); save ("player");
            view.show (c.wave(), (int) c.wave().panel().size() - 1);
            c.wave().param ("volume").learn (Param::codeOf (1, 7));
            host.mainVolume.learn (Param::codeOf (1, 7));
            view.learning().open(); save ("learn");
            std::function<juce::Component* (juce::Component&)> first = [&] (juce::Component& x) -> juce::Component*
            {
                for (auto* child : x.getChildren())
                {
                    if (auto* k = dynamic_cast<ParamControl*> (child); k != nullptr && &k->controlled() == &c.wave().param ("volume")) return child;
                    if (auto* f = first (*child)) return f;
                }
                return nullptr;
            };
            view.learning().choose (first (view)); save ("learn-chosen");
            c.wave().param ("volume").follow (0.2f);
            view.learning().close(); save ("learn-after");
            c.wave().param ("volume").forget(); host.mainVolume.forget();
            c.player().clear();
            SampleStore::onlyIn = juce::File();
        }
        {
            const auto place = folder.getChildFile ("plugins");
            for (auto* n : { "Glass Bells", "Warm Strings", "Crashes when looked at", "Shimmer effect", "Tape effect" }) place.getChildFile (juce::String (n) + ".testplugin").create();
            juce::SharedResourcePointer<PluginList> list;
            list->setFolders ({ place.getFullPathName(), "/usr/lib64/vst3", "/home/somebody/Plugins" });
            const auto turn = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (20); };
            while (list->isScanning()) turn();
            PluginsView plugins;
            plugins.setLookAndFeel (&view.getLookAndFeel());
            {
                folder.getChildFile ("plugins.png").deleteFile();
                juce::FileOutputStream out (folder.getChildFile ("plugins.png"));
                juce::PNGImageFormat().writeImageToStream (plugins.createComponentSnapshot (plugins.getLocalBounds()), out);
            }
            plugins.setLookAndFeel (nullptr);
            {
                PluginPicker picker (true, {}, {});
                picker.setLookAndFeel (&view.getLookAndFeel());
                folder.getChildFile ("picker.png").deleteFile();
                juce::FileOutputStream out (folder.getChildFile ("picker.png"));
                juce::PNGImageFormat().writeImageToStream (picker.createComponentSnapshot (picker.getLocalBounds()), out);
                picker.setLookAndFeel (nullptr);
            }
            auto& m = c.plugin();
            m.choose (list->instruments()[0]);
            c.use (m);
            while (m.extraParams().empty()) turn();
            view.show (m); save ("plugin");
            m.extraParams()[1]->learn (Param::codeOf (1, 7));
            PluginPanel page (m);
            page.setLookAndFeel (&view.getLookAndFeel());
            page.setSize (1000, 420);
            for (auto* x : page.getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (x); b != nullptr && b->getButtonText() == "All controls") b->setToggleState (true, juce::sendNotificationSync);
            {
                folder.getChildFile ("plugin-all.png").deleteFile();
                juce::FileOutputStream out (folder.getChildFile ("plugin-all.png"));
                juce::PNGImageFormat().writeImageToStream (page.createComponentSnapshot (page.getLocalBounds()), out);
            }
            page.setLookAndFeel (nullptr);
            m.extraParams()[1]->forget();
            auto* fx = dynamic_cast<PluginModule*> (c.addEffect ("plugin-effect", c.numEffects()));
            fx->choose (list->effects()[0]);
            while (fx->extraParams().empty()) turn();
            view.show (*fx); save ("plugin-effect");
            c.removeEffect (c.numEffects() - 1);
            m.unload(); list->setFolders ({});
            while (list->isScanning()) turn();
        }
        view.show (c.instrument());
        c.use (c.sampler());
        c.sampler().setBank ("test");
        waitFor (c.sampler().bank());
        if (SampleStore::isInstalled ("piano"))
        {
            c.sampler().setBank ("piano");
            waitFor (c.sampler().bank());
        }
        {
            CreditsView credits;
            juce::FileOutputStream out (folder.getChildFile ("credits.png"));
            juce::PNGImageFormat().writeImageToStream (credits.createComponentSnapshot (credits.getLocalBounds()), out);
        }
        view.select (view.selectedPart());
        save ("sampler");
        {
            SampleStore::onlyIn = folder.getChildFile ("no-samples");
            PatchLibrary bare (folder.getChildFile ("no-sounds"));
            PatchBrowser browser (bare);
            browser.setLookAndFeel (&view.getLookAndFeel()); browser.setSize (240, 490);
            SampleDownloads downloads ("https://localhost:1/"); // where nobody answers
            downloads.start (SamplePack::all()[1]);
            SamplePacksView packs (downloads, {});
            packs.setLookAndFeel (&view.getLookAndFeel());
            for (int i = 0; i < 100 && downloads.isBusy(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
            for (auto [c, name] : { std::pair<juce::Component*, const char*> (&browser, "packs-browser.png"), { &packs, "packs.png" } })
            {
                folder.getChildFile (name).deleteFile();
                juce::FileOutputStream out (folder.getChildFile (name));
                juce::PNGImageFormat().writeImageToStream (c->createComponentSnapshot (c->getLocalBounds()), out);
                c->setLookAndFeel (nullptr);
            }
            SampleStore::onlyIn = juce::File();
        }
        library.load (library.defaultSound (PatchLibrary::fmName), c);
        view.select (view.selectedPart());
        for (int p = 0; p < (int) c.fm().panel().size(); ++p) { view.show (c.fm(), p); save ("fm" + juce::String (p)); }
        for (int a = 0; a < 32; ++a)
        {
            c.fm().param ("algorithm").set ((float) a / 31.0f);
            view.show (c.fm(), 0);
            save ("fm-algorithm" + juce::String (a + 1));
        }
        library.load (library.indexOf ("Classic Lead", "3-Osc leads"), c);
        view.select (view.selectedPart()); save ("ladder");
        view.setSize (800, 600); view.show (c.ladder()); save ("ladder-small"); view.setSize (1280, 800);
        library.load (library.indexOf ("Electric Clav", "Clavs"), c);
        view.select (view.selectedPart()); save ("clav");
        view.setSize (800, 600); save ("clav-small"); view.setSize (1280, 800);
        library.load (library.indexOf ("Talk To Me", "Wave growls"), c);
        view.select (view.selectedPart());
        for (int p = 0; p < 3; ++p) { view.show (c.wave(), p); save ("wave" + juce::String (p)); }
        for (int p = 0; p < 2; ++p) { view.show (c.supersaw(), p); save ("supersaw" + juce::String (p)); }
        view.show (c.bassLine()); save ("bassline");
        for (int p = 0; p < 2; ++p) { view.show (c.monoSynth(), p); save ("mono" + juce::String (p)); }
        for (int p = 0; p < 2; ++p) { view.show (c.vintagePoly(), p); save ("poly" + juce::String (p)); }
        for (int p : { 0, 1, 7, 8, 9 }) { view.show (c.fmMatrix(), p); save ("fmmatrix" + juce::String (p)); }
        for (int p = 0; p < 3; ++p) { view.show (c.grandPoly(), p); save ("grand" + juce::String (p)); }
        for (int p = 0; p < 3; ++p) { view.show (c.morphLead(), p); save ("morph" + juce::String (p)); }
        for (int p = 0; p < 5; ++p) { view.show (c.hyperSynth(), p); save ("hyper" + juce::String (p)); }
        for (int p = 0; p < 4; ++p) { view.show (c.patchSynth(), p); save ("patch" + juce::String (p)); }
        for (int p = 0; p < 3; ++p) { view.show (c.pinSynth(), p); save ("pin" + juce::String (p)); }
        for (int p = 0; p < (int) c.duoSynth().panel().size(); ++p) { view.show (c.duoSynth(), p); save ("duo" + juce::String (p)); }
        for (Module* m : std::initializer_list<Module*> { &c.binaural(), &c.computerChip(), &c.console8(), &c.console16(), &c.piano(), &c.guitar(), &c.bass(), &c.voice() })
            for (int p = 0; p < (int) m->panel().size(); ++p) { view.show (*m, p); save (m->info.id + "-" + juce::String (p)); }
        for (int p = 0; p < (int) c.atomic().panel().size(); ++p) { view.show (c.atomic(), p); save ("atomic" + juce::String (p)); }
        for (int p = 0; p < 5; ++p) { view.show (c.pipeOrgan(), p); save ("pipe" + juce::String (p)); }
        view.setSize (800, 600); view.show (c.supersaw()); save ("supersaw-small"); view.setSize (1280, 800);
        view.setSize (800, 600); view.show (c.wave()); save ("wave-small"); view.show (c.wave(), 1); save ("wave1-small"); view.setSize (1280, 800);
        library.load (library.indexOf ("Rock Drive", "Drawbar organs"), c);
        view.select (view.selectedPart()); save ("organ");
        view.setSize (800, 600); save ("organ-small"); view.setSize (1280, 800);
        library.load (library.defaultSound (PatchLibrary::vocoderName), c);
        {
            juce::AudioBuffer<float> in (1, 256), out (2, 256);
            auto singer = Singer::ah();
            const auto hear = [&] { song.prepare (48000, 256); for (int i = 0; i < 200; ++i) { singer.sing (in.getWritePointer (0), 256); song.render (out, {}, { in.getArrayOfReadPointers(), 1 }); } };
            hear(); view.select (view.selectedPart()); save ("vocoder-no-voice");
            auto* voice = view.addInput (AudioInput::Kind::voice);
            song.inputsLive = true; hear();
            view.select (view.selectedPart()); view.show (c.vocoder()); save ("vocoder");
            view.setSize (800, 600); save ("vocoder-small");
            song.inputsLive = false; song.stopped(); song.removeInput (*voice);
        }
        library.load (library.defaultSound (PatchLibrary::fmName), c);
        view.select (view.selectedPart());
        view.setSize (800, 600); save ("fm-small"); view.setSize (1280, 800);
        c.use (c.synth());
        view.select (view.selectedPart());
        view.setSize (1920, 1000); save ("wide");
        view.setSize (800, 600); save ("small");
        view.setSize (1280, 800);
        view.addPart (PartTabs::NewPart::left);
        view.addPart (PartTabs::NewPart::right);
        save ("split-sound");
        view.showSplit (true); save ("split");
        while (view.addPart (PartTabs::NewPart::layer) != nullptr) {}
        save ("split-full");
        view.showScreen (MainView::Screen::parts); save ("parts"); view.showSplit (true);
        {
            // One key each, as for triggering things, with a few wide ones
            const auto& all = song.current().keysplit.parts();
            for (size_t i = 3; i < all.size(); ++i) all[i]->setRange (33 + (int) i, 33 + (int) i);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
            view.select (*all[all.size() / 2]); save ("split-keys");
            view.showScreen (MainView::Screen::parts); save ("parts-keys"); view.showSplit (true);
        }
        view.showSplit (false);
        for (auto* n : { "Verse", "Chorus", "Solo" }) view.addLayout (false)->name = n;
        song.name = "Into Cinemas";
        view.selectLayout (1);
        save ("layouts");
        {
            auto& arp = *view.selectedPart().chain.arpeggiator();
            arp.enabled = true;
            arp.param ("mode").set (2.0f / 6.0f);
            arp.param ("octaves").set (1.0f / 3.0f);
            arp.param ("swing").set (0.4f);
            song.click.set (1.0f);
            view.show (arp);
            save ("arpeggiator");
            arp.usePattern (Arpeggiator::readyMade()[4]);
            arp.setPatternLength (24);
            arp.setStep (17, { 0b1001, 140, true, 1, 50 });
            arp.setStep (19, { 0b110, 60, false, -1, 100 });
            view.show (arp);
            save ("arpeggiator-pattern");
            {
                std::function<PatternGrid* (juce::Component&)> find = [&] (juce::Component& c) -> PatternGrid*
                {
                    for (auto* x : c.getChildren()) { if (auto* p = dynamic_cast<PatternGrid*> (x)) return p; if (auto* p = find (*x)) return p; }
                    return nullptr;
                };
                if (auto* grid = find (view))
                {
                    grid->showPage (1);
                    grid->showLane (PatternGrid::Lane::octave);
                }
                save ("arpeggiator-page2");
            }
            MidiClock clock; clock.follows = true;
            TempoView tempo (song, clock, {}, {});
            tempo.setLookAndFeel (&view.getLookAndFeel());
            juce::FileOutputStream out (folder.getChildFile ("tempo.png"));
            out.setPosition (0); out.truncate();
            juce::PNGImageFormat().writeImageToStream (tempo.createComponentSnapshot (tempo.getLocalBounds()), out);
            tempo.setLookAndFeel (nullptr);
            arp.loadState (*Arpeggiator().saveState());
            song.click.set (0.0f);
            view.show (view.selectedPart().chain.instrument());
        }
        song.notes = "Intro: 4 bars of pads, then in on the keys\n\nVerse\n  Am        F           C        G\n  Walking down the river, the lights are going on\n\nChorus (twice, louder the second time)\n  F   G   Am   Am\n\nEnd: hold the last chord, fade with the volume pedal";
        view.showScreen (MainView::Screen::notes);
        save ("notes");
        song.notes = {};
        view.addInput (AudioInput::Kind::voice);
        view.showScreen (MainView::Screen::mixer);
        save ("mixer");
        view.edit (*song.inputs()[0]);
        song.inputsLive = true;
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        save ("input");
        view.setSize (800, 600); save ("input-small"); view.setSize (1280, 800);
        while (view.addLayout (true) != nullptr) {}
        view.showSplit (false);
        save ("layouts-full");
        while (view.addInput (AudioInput::Kind::guitar) != nullptr) {}
        view.showScreen (MainView::Screen::mixer);
        save ("mixer-full");
        {
            // Something that looks like music
            const auto f = folder.getChildFile ("Into Cinemas (no keys).wav");
            juce::AudioBuffer<float> b (2, 44100 * 60); juce::Random rnd (3);
            for (int i = 0; i < b.getNumSamples(); ++i)
                for (int ch = 0; ch < 2; ++ch)
                    b.setSample (ch, i, (rnd.nextFloat() - 0.5f) * std::exp (-(float) (i % 22050) / 6000.0f) * (i / (44100 * 12) % 2 ? 1.6f : 0.7f));
            f.deleteFile();
            std::unique_ptr<juce::OutputStream> out = f.createOutputStream();
            if (auto w = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (44100).withNumChannels (2).withBitsPerSample (16))) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            view.setTrack (f);
            song.track.seek (23.0); song.track.loop = true;
            juce::MessageManager::getInstance()->runDispatchLoopUntil (1500);
            save ("mixer-track");
            view.showScreen (MainView::Screen::sound); save ("track");
            view.showSplit (true); save ("track-split"); view.showScreen (MainView::Screen::parts); save ("track-parts"); view.showSplit (false);
            view.setSize (800, 600); save ("track-small"); view.setSize (1280, 800);
            f.deleteFile();
            view.setTrack (f); save ("track-missing");
        }
        {
            // Last, as the song is replaced
            for (auto* n : { "Opening", "Ballad" }) { Song s; songs.save (n, s); }
            songs.save ("Into Cinemas", song);
            SetLists sets (temp.getChildFile ("Set lists"));
            sets.save ({ "Friday at the Anchor", { "Opening", "Into Cinemas", "Ballad", "Gone missing", "Opening" } });
            sets.save ({ "Wedding", { "Opening" } });
            view.setPlayer().start (*sets.read ("Friday at the Anchor"), 1);
            view.stepThrough (0);
            save ("layouts-set");
            SetListsView v (sets, songs);
            v.setLookAndFeel (&view.getLookAndFeel());
            v.choose ("Friday at the Anchor");
            v.showPlaying ("Friday at the Anchor", 1);
            {
                juce::FileOutputStream out (folder.getChildFile ("setlists.png"));
                out.setPosition (0); out.truncate();
                juce::PNGImageFormat().writeImageToStream (v.createComponentSnapshot (v.getLocalBounds()), out);
            }
            v.setLookAndFeel (nullptr);
            {
                SongsView sv (songs, sets);
                sv.setLookAndFeel (&view.getLookAndFeel());
                sv.openSong = [] { return juce::String ("Into Cinemas"); };
                sv.reload ({ "Ballad", "Opening" });
                juce::FileOutputStream out (folder.getChildFile ("songs.png"));
                out.setPosition (0); out.truncate();
                juce::PNGImageFormat().writeImageToStream (sv.createComponentSnapshot (sv.getLocalBounds()), out);
                sv.setLookAndFeel (nullptr);
            }
            view.setPlayer().stop();
            temp.getChildFile ("Set lists").deleteRecursively();
            for (auto* n : { "Opening", "Ballad", "Into Cinemas" }) temp.getChildFile (juce::String (n) + ".song").deleteFile();
        }
        return 0;
    }

    if (section ("synth plays in tune and stops"))
    {
        Chain c; effectsOff (c);
        for (auto* id : { "FilterSlop", "EnvelopeSlop", "PortamentoSlop", "LevelSlop" })
            if (auto* p = c.synth().findParam (id)) p->set (0.0f);
        auto r = render (c, 1.0, 2.0, 48000, 256, { 69 });
        const auto hz = pitchOf (std::vector<float> (r.left.begin(), r.left.begin() + 48000), 48000);
        std::cout << "A4 = " << hz << " Hz, peak " << r.peak << std::endl;
        check (std::abs (hz - 440.0) < 5.0 , "A4 is 440 Hz");
        check (r.peak > 0.01f && r.tail < 1.0e-4f, "sounds, then falls silent after release");
    }

    if (section ("sampler"))
    {
        Chain c; effectsOff (c);
        auto& s = c.sampler();
        c.use (s);
        s.setBank ("test");
        check (waitFor (s.bank()), "the test instrument loads");
        s.param ("keyNoise").set (0.0f);

        for (auto [note, sr] : { std::pair { 69, 48000.0 }, std::pair { 72, 48000.0 }, std::pair { 57, 44100.0 }, std::pair { 70, 96000.0 } })
        {
            const auto wanted = 440.0 * std::exp2 ((note - 69) / 12.0);
            const auto r = render (c, 3.0, 4.0, sr, 256, { note });
            int cycles = 0;
            float maxStep = 0.0f; // after the first moment, as the recording starts abruptly
            for (size_t i = 200; i < (size_t) (2.0 * sr) + 200; ++i)
            {
                cycles += r.left[i - 1] < 0.0f && r.left[i] >= 0.0f;
                maxStep = juce::jmax (maxStep, std::abs (r.left[i] - r.left[i - 1]));
            }
            const auto hz = cycles / 2.0;
            check (std::abs (hz - wanted) < 1.0, "sample plays in tune: " + juce::String (hz) + " for " + juce::String (wanted));
            // Reading from memory, then from disk, and then fading must not leave a seam
            const auto steepest = r.peak * juce::MathConstants<double>::twoPi * wanted / sr;
            check (maxStep < steepest * 1.02 + 1.0e-4, "no seam in a sample at " + juce::String (sr) + ": " + juce::String (maxStep) + " against " + juce::String (steepest));
            check (r.peak > 0.1f && r.tail < 1.0e-3f, "sample stops after release, " + juce::String (r.tail));
            check (s.voicesPlaying() == 0, "voices are given back");
        }

        juce::AudioBuffer<float> b (2, 256);
        using M = juce::MidiMessage;
        const auto play = [&] (std::vector<M> events, int blocks)
        {
            float peak = 0.0f;
            for (int i = 0; i < blocks; ++i)
            {
                juce::MidiBuffer m;
                if (i == 0) for (auto& e : events) m.addEvent (e, 3);
                c.render (b, m);
                peak = i >= blocks - 4 ? juce::jmax (peak, b.getMagnitude (0, 256)) : peak;
            }
            return peak; // at the end
        };
        c.prepare (48000, 256);
        const auto soft = play ({ M::noteOn (1, 69, (juce::uint8) 30) }, 40);
        play ({ M::allSoundOff (1) }, 60);
        const auto hard = play ({ M::noteOn (1, 69, (juce::uint8) 120) }, 40);
        check (hard > soft * 3.0f, "velocity chooses the recording");
        play ({ M::controllerEvent (1, 64, 127), M::noteOff (1, 69) }, 200);
        check (play ({}, 10) > hard * 0.8f, "the pedal holds a sample");
        check (play ({ M::controllerEvent (1, 64, 0) }, 300) < 1.0e-3f, "and lets it go");

        s.param ("keyNoise").set (1.0f);
        play ({ M::noteOn (1, 69, (juce::uint8) 100) }, 10);
        play ({ M::noteOff (1, 69) }, 4);
        check (s.voicesPlaying() == 2, "letting go adds its own sound");
        play ({}, 300);

        juce::Random random (3);
        bool finite = true;
        for (int i = 0; i < 600; ++i) // far more notes than there are voices or streams
        {
            play ({ M::noteOn (1, 36 + random.nextInt (60), (juce::uint8) (1 + random.nextInt (126))) }, 1);
            finite &= std::isfinite (b.getMagnitude (0, 256));
        }
        check (finite && s.voicesPlaying() >= 60, "survives too many notes, " + juce::String (s.voicesPlaying()));
        play ({ M::allSoundOff (1) }, 60);
        check (s.voicesPlaying() == 0, "all sound off means all");

        // To another instrument and back while a note is down
        play ({ M::noteOn (1, 69, (juce::uint8) 100) }, 10);
        c.use (c.synth());
        check (play ({}, 60) < 1.0e-3f, "changing instrument ends the old one's notes");
        c.use (s);
        check (play ({}, 60) < 1.0e-3f, "which don't come back later");
        check (play ({ M::noteOn (1, 69, (juce::uint8) 100) }, 20) > 0.05f, "and it plays again");

        const auto state = c.saveState();
        Chain d;
        d.loadState (*state);
        check (&d.instrument() == &d.sampler() && d.sampler().bank() == s.bank(), "a chain remembers its instrument, and shares the recordings");
        check (d.saveState()->toString() == state->toString(), "and its settings");
        d.sampler().setBank ("not there");
        check (d.sampler().status().isNotEmpty(), "says when recordings are missing");
        check (render (d, 0.2, 0.3).peak == 0.0f, "and is silent");
    }

    if (section ("samples that loop and take turns"))
    {
        const auto folder = temp.getChildFile ("samples/loop");
        makeTestBank (folder);
        folder.getChildFile ("bank.xml").replaceWithText (
            "<Bank name='Loop' by='nobody'>"
            "<Zone file='hard.flac' root='69' low='60' high='80' loopStart='30070' loopEnd='70161'/>" // 400 cycles apart
            "<Zone file='soft.flac' root='69' low='0' high='59' turn='0' turns='2'/><Zone file='hard.flac' root='69' low='0' high='59' turn='1' turns='2'/>"
            "<Zone file='up.flac' root='69' low='81' high='127' loopStart='100' loopEnd='5000'/></Bank>"); // too short to loop, and so it doesn't
        Chain c; effectsOff (c);
        auto& s = c.sampler();
        c.use (s);
        s.setBank ("loop");
        check (waitFor (s.bank()), "the looped instrument loads");
        s.param ("keyNoise").set (0.0f);
        for (int note : { 69, 64, 80 })
        {
            const auto r = render (c, 14.0, 17.5, 48000, 256, { note });
            float step = 0, quietest = 10, loudest = 0;
            for (size_t i = 200; i < 13 * 48000; ++i) step = juce::jmax (step, std::abs (r.left[i] - r.left[i - 1]));
            for (size_t i = 4800; i < 13 * 48000; i += 480) { float p = 0; for (size_t k = 0; k < 480; ++k) p = juce::jmax (p, std::abs (r.left[i + k])); quietest = juce::jmin (quietest, p); loudest = juce::jmax (loudest, p); }
            const auto steepest = r.peak * juce::MathConstants<double>::twoPi * 440.0 * std::exp2 ((note - 69) / 12.0) / 48000.0;
            check (quietest > loudest * 0.97f && step < steepest * 1.1, "goes round without a seam: " + juce::String (quietest / loudest) + ", step " + juce::String (step / steepest));
            check (r.tail < 1.0e-3f && s.voicesPlaying() == 0, "and stops when let go");
        }
        c.prepare (48000, 256);
        juce::AudioBuffer<float> b (2, 256);
        float levels[4] {};
        for (auto& level : levels)
            for (int i = 0; i < 80; ++i)
            {
                juce::MidiBuffer m;
                if (i == 0) m.addEvent (juce::MidiMessage::noteOn (1, 50, 0.8f), 0);
                if (i == 20) m.addEvent (juce::MidiMessage::allSoundOff (1), 0);
                c.render (b, m);
                if (i == 15) level = b.getMagnitude (0, 256);
            }
        check (levels[1] > levels[0] * 3 && std::abs (levels[2] - levels[0]) < 0.01f && std::abs (levels[3] - levels[1]) < 0.01f, "two recordings of a note take turns");
        check (render (c, 1.0, 1.5, 48000, 256, { 90 }).tail < 1.0e-5f, "a loop that is too short is ignored");
    }

    if (section ("credits"))
    {
        const auto shown = CreditsView().contents();
        for (auto* name : { "OB-Xf", "Vadim Filatov", "Alexander Holm", "Jeff Learman", "VSCO 2", "Versilian", "CC BY 3.0", "CC BY 4.0", "JUCE", "Barlow", "msfa", "Dexed", "Apache 2.0" })
            check (shown.contains (name), juce::String ("credits ") + name);
        check (Chain().synth().madeBy().isNotEmpty(), "the synth's panel says whose it is");
    }

    if (section ("installed sample packs"))
    for (int i = 0; i < (int) library.entries().size(); ++i)
    {
        if (library.entries()[(size_t) i].sampled < 0) continue;
        Chain c; effectsOff (c);
        library.load (i, c);
        check (waitFor (c.sampler().bank()), "loads " + library.entries()[(size_t) i].name);
        check (c.sampler().madeBy().isNotEmpty(), "a sample pack says whose it is");
        const auto r = render (c, 2.0, 3.0);
        std::cout << library.entries()[(size_t) i].name << ": chord peak " << r.peak << " rms " << r.rms << " MB " << c.sampler().bank()->bytesInMemory() / 1000000;
        const auto& bank = *c.sampler().bank();
        if (library.entries()[(size_t) i].category == "Strings" && bank.find (60, 100, false)->loopEnd > 0)
        {
            const auto held = render (c, 24.0, 24.0, 48000, 512);
            float quietest = 10, loudest = 0;
            for (size_t k = 4 * 48000; k + 24000 < held.left.size(); k += 12000)
            {
                double sum = 0; for (size_t j = 0; j < 24000; ++j) sum += held.left[k + j] * held.left[k + j];
                const auto level = (float) std::sqrt (sum / 24000); quietest = juce::jmin (quietest, level); loudest = juce::jmax (loudest, level);
            }
            std::cout << " held " << quietest << ".." << loudest;
            check (quietest > loudest * 0.5f, "a held chord stays as loud");
        }
        for (int v : { 10, 64, 100, 127 })
        {
            float quietest = 100.0f, loudest = 0.0f;
            for (int n = 21; n <= 108; ++n)
            {
                check (bank.find (n, v, false) != nullptr, "every key has a sound");
                c.prepare (48000, 256);
                juce::AudioBuffer<float> x (2, 256);
                float peak = 0;
                for (int k = 0; k < 40; ++k)
                {
                    juce::MidiBuffer m;
                    if (k == 0) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) v), 0);
                    c.render (x, m);
                    peak = juce::jmax (peak, x.getMagnitude (0, 256));
                }
                quietest = juce::jmin (quietest, peak); loudest = juce::jmax (loudest, peak);
            }
            std::cout << " | v" << v << " " << quietest << ".." << loudest;
            check (quietest > 1.0e-4f, "no silent keys");
        }
        std::cout << std::endl;
    }

    if (section ("FM synth"))
    {
        Chain c; effectsOff (c);
        auto& fm = c.fm();
        c.use (fm);
        fm.load (DxVoice());
        for (const auto& [note, hz] : { std::pair { 69, 440.0 }, { 45, 110.0 }, { 81, 880.0 } })
            for (double sr : { 44100.0, 48000.0, 96000.0 })
            {
                const auto r = render (c, 1.0, 2.0, sr, 256, { note });
                int crossings = 0;
                const auto from = (size_t) (sr * 0.2), to = (size_t) (sr * 0.9);
                for (auto i = from; i < to; ++i) crossings += r.left[i - 1] < 0.0f && r.left[i] >= 0.0f;
                check (std::abs (crossings / 0.7 - hz) < 2.0, "FM note " + juce::String (note) + " at " + juce::String (sr) + " Hz: " + juce::String (crossings / 0.7));
                check (r.tail < 1.0e-4f, "FM falls silent after release");
            }

        const auto find = [] (const char* name) { for (auto& s : fmSounds()) if (juce::String (s.name) == name) return s.voice; jassertfalse; return DxVoice(); };
        const auto marimba = find ("Marimba");
        fm.load (marimba);
        fm.param ("bright").set (1.0f);
        check (std::equal (marimba.data.begin(), marimba.data.begin() + 145, fm.voice().data.begin()), "an FM sound survives being loaded");
        const auto xml = c.saveState();
        Chain d; d.loadState (*xml);
        check (&d.instrument() == &d.fm() && d.fm().voice().data == fm.voice().data && d.fm().param ("bright").get() == 1.0f, "a chain remembers its FM sound");

        // Turning a knob must not strike the notes again
        fm.load (marimba);
        const auto moved = render (c, 4.0, 4.0, 48000, 256, { 60 }, [&] (int b) { if (b > 560) fm.param ("op2level").set ((float) (b % 40) / 40.0f); });
        float late = 0;
        for (size_t i = 560 * 256; i < moved.left.size(); ++i) late = juce::jmax (late, std::abs (moved.left[i]));
        check (late < moved.peak * 0.1f, "turning a knob doesn't restart a decayed note: " + juce::String (late / moved.peak));

        // More notes than there are voices, all at once
        std::vector<int> all; for (int n = 30; n < 90; ++n) all.push_back (n);
        fm.load (DxVoice());
        check (render (c, 0.5, 1.5, 48000, 64, all).tail < 1.0e-4f, "no FM note hangs when voices run out");

        std::vector<float> peaks;
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.fm < 0) continue;
            check (library.load (i, c) && &c.instrument() == &fm, "loads " + e.name);
            const auto start = juce::Time::getMillisecondCounterHiRes();
            const auto r = render (c, 2.0, 8.0);
            const auto cpu = (juce::Time::getMillisecondCounterHiRes() - start) / 80.0;
            float low = 100, high = 0;
            for (int n : { 36, 48, 60, 72, 84 }) { const auto p = render (c, 0.6, 0.8, 48000, 256, { n }).peak; low = juce::jmin (low, p); high = juce::jmax (high, p); }
            std::cout << e.name.paddedRight (' ', 18) << " chord peak " << juce::String (r.peak, 2) << " rms " << juce::String (r.rms, 3)
                      << " single " << juce::String (low, 2) << ".." << juce::String (high, 2) << " tail " << juce::String (r.tail, 5) << " cpu " << juce::String (cpu, 1) << "%" << std::endl;
            check (r.finite && r.peak > 0.25f && r.peak < 0.95f, e.name + " has a sensible level");
            check (r.tail < 2.0e-3f, e.name + " dies away");
        }
        fm.load (DxVoice()); // leave nothing sounding
    }

    if (section ("DX7 cartridges"))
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
                for (int i = 0; i < 145; ++i) check (v.data[(size_t) i] <= DxVoice::limitOf (i), "damaged values are brought into range");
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

    testPresetImport (temp.getChildFile ("imports"));

    if (section ("presets"))
    {
        const auto where = temp.getChildFile ("presets");
        PatchLibrary lib (where);
        Chain c, d;
        auto& s = c.supersaw();
        s.apply ({ { "detune", 0.8f }, { "cutoff", 1234 } });
        s.param ("cutoff").learn (256 + 74);
        check (lib.savePreset ("  ", s).failed(), "a preset needs a name");
        check (lib.savePreset ("Wide Lead", s).wasOk() && lib.presetsOf ("supersaw") == juce::StringArray { "Wide Lead" } && lib.presetExists ("Wide Lead", "supersaw"), "saved under its name");
        {
            const auto xml = juce::parseXML (where.getChildFile ("Presets/supersaw/Wide Lead.preset"));
            bool anyLearned = xml == nullptr || xml->hasAttribute ("enabled");
            if (xml != nullptr) for (auto* e : xml->getChildWithTagNameIterator ("Param")) anyLearned = anyLearned || e->hasAttribute ("cc");
            check (! anyLearned, "only the sound is in it, not what the keyboard controls");
        }
        auto& t = d.supersaw();
        t.param ("detune").learn (256 + 1);
        check (lib.loadPreset ("Wide Lead", t) && std::abs (t.param ("cutoff").natural() - 1234.0f) < 1.0f && std::abs (t.param ("detune").get() - 0.8f) < 0.01f
               && t.param ("detune").learned.code == 257 && t.param ("cutoff").learned.code < 0, "it loads into another, which keeps what it had learned");
        const auto i = lib.indexOf ("Wide Lead", PatchLibrary::presetCategory (PatchLibrary::supersawName));
        check (i >= 0 && lib.entries()[(size_t) i].isPreset && lib.entries()[(size_t) i].isUser() && lib.entries()[(size_t) i].instrument == PatchLibrary::supersawName,
               "an instrument's preset is a sound in the list, under a heading of its own");
        {
            Chain e;
            check (i >= 0 && lib.load (i, e) && &e.instrument() == &e.supersaw() && std::abs (e.supersaw().param ("cutoff").natural() - 1234.0f) < 1.0f, "which brings its instrument");
        }

        auto& delay = effect (c, "delay");
        delay.params()[0]->set (0.77f);
        check (lib.savePreset ("Long Echo", delay).wasOk() && lib.presetsOf ("delay") == juce::StringArray { "Long Echo" }, "effects have presets too");
        check (std::none_of (lib.entries().begin(), lib.entries().end(), [] (const auto& e) { return e.name == "Long Echo"; }), "which aren't sounds");
        auto& other = effect (d, "delay");
        check (lib.loadPreset ("Long Echo", other) && std::abs (other.params()[0]->get() - 0.77f) < 0.01f, "and load into another");
        check (! lib.loadPreset ("Long Echo", t), "but not into something else");
        check (lib.removePreset ("Long Echo", "delay") && lib.presetsOf ("delay").isEmpty(), "and can be deleted");

        Song song; AudioHost host (song); SongLibrary songs (where);
        MainView view (song, host, lib, songs, nullptr);
        view.setSize (1280, 800);
        auto& part = view.selectedPart();
        part.chain.use (part.chain.supersaw());
        view.select (part);
        view.show (part.chain.instrument());
        bool hasButton = false;
        const std::function<void (juce::Component&)> look = [&] (juce::Component& x)
        {
            for (auto* child : x.getChildren())
            {
                if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->getButtonText() == "Presets" && b->isVisible()) hasButton = true;
                look (*child);
            }
        };
        look (view);
        check (hasButton, "its panel has a Presets button");
        auto& mine = part.chain.supersaw();
        mine.apply ({ { "detune", 0.9f } });
        check (view.savePreset (mine, "Mine").wasOk() && part.soundName == "Mine" && part.soundCategory == PatchLibrary::presetCategory (PatchLibrary::supersawName) && ! part.isEdited(),
               "saving names the sound");
        mine.apply ({});
        check (view.loadPreset (part.chain.instrument(), "Mine") && std::abs (part.chain.supersaw().param ("detune").get() - 0.9f) < 0.01f && part.soundName == "Mine", "and loads it back");
        auto& echo = effect (part.chain, "delay");
        echo.params()[0]->set (0.3f);
        check (view.savePreset (echo, "Short").wasOk() && part.soundName == "Mine", "an effect's preset leaves the sound's name");
        echo.params()[0]->set (0.9f);
        check (view.loadPreset (echo, "Short") && std::abs (echo.params()[0]->get() - 0.3f) < 0.01f, "and comes back");
        Chain elsewhere;
        check (! view.loadPreset (elsewhere.supersaw(), "Mine") && ! view.savePreset (elsewhere.supersaw(), "X").wasOk(), "only for the part being worked on");
    }

    if (section ("choosing an instrument"))
    {
        Song song; AudioHost host (song); SongLibrary songs (temp);
        MainView view (song, host, library, songs, nullptr);
        view.setSize (1280, 800);
        juce::ComboBox* menu = nullptr;
        const std::function<void (juce::Component&)> look = [&] (juce::Component& x)
        {
            for (auto* child : x.getChildren())
            {
                if (auto* box = dynamic_cast<juce::ComboBox*> (child); box != nullptr && box->getItemText (0) == "All instruments") menu = box;
                look (*child);
            }
        };
        look (view);
        check (menu != nullptr, "there is an instrument menu");
        if (menu != nullptr)
        {
            const auto choose = [&] (const juce::String& name)
            {
                for (int i = 0; i < menu->getNumItems(); ++i) if (menu->getItemText (i) == name) return menu->setSelectedItemIndex (i, juce::sendNotificationSync);
                check (false, "the menu has " + name);
            };
            const auto& part = view.selectedPart();
            const auto instrument = [&] { const auto i = library.indexOf (part.soundName, part.soundCategory); return i < 0 ? juce::String() : library.entries()[(size_t) i].instrument; };
            choose (PatchLibrary::fmName);
            check (&view.selectedPart().chain.instrument() == &view.selectedPart().chain.fm(), "choosing FM plays the FM synth");
            for (int i = 0; i < 3; ++i) view.keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
            const auto left = part.soundName;
            choose ("OB Analog");
            check (instrument() == "OB Analog" && &view.selectedPart().chain.instrument() == &view.selectedPart().chain.synth(), "and back to the analog synth");
            for (int i = 0; i < 700; ++i) { view.keyPressed (juce::KeyPress (juce::KeyPress::leftKey)); if (instrument() != "OB Analog") break; }
            check (instrument() == "OB Analog", "stepping stays with the instrument");
            choose (PatchLibrary::fmName);
            check (part.soundName == left, "an instrument comes back with the sound it had: " + part.soundName + ", not " + left);
            choose ("All instruments");
            check (part.soundName == left && menu->getText() == "All instruments", "showing all changes nothing");
            choose ("OB Analog"); choose (PatchLibrary::fmName);
            for (int i = 0; i < library.instruments().size(); ++i) { choose (library.instruments()[i]); check (instrument() == library.instruments()[i], "plays " + library.instruments()[i]); }
        }
        {
            check (library.groupOf (PatchLibrary::vocoderName) == "Synthesizers" && library.groupOf (PatchLibrary::bassLineName) == "Synthesizers"
                   && library.groupOf (PatchLibrary::organName) == "Organs and keys" && library.groupOf (PatchLibrary::clavName) == "Organs and keys"
                   && library.groupOf (PatchLibrary::playerName) == "Samplers", "the menu groups them");
            for (auto* name : { PatchLibrary::computerChipName, PatchLibrary::console8Name, PatchLibrary::console16Name })
                check (library.groupOf (name) == "Chiptune synthesizers", juce::String (name) + " is with the chips");
            int last = 0; bool inOrder = true;
            juce::String before;
            for (const auto& name : library.instruments())
            {
                const auto g = PatchLibrary::groups().indexOf (library.groupOf (name));
                inOrder = inOrder && (g > last || (g == last && before.compareNatural (name) <= 0));
                last = g;
                before = name;
            }
            check (inOrder, "group by group, and by name in each");
            if (menu != nullptr)
            {
                juce::StringArray top;
                for (juce::PopupMenu::MenuItemIterator it (*menu->getRootMenu(), false); it.next();)
                    if (const auto& item = it.getItem(); item.subMenu != nullptr)
                    {
                        top.add (item.text);
                        int inside = 0;
                        for (juce::PopupMenu::MenuItemIterator in (*item.subMenu, false); in.next();) inside += in.getItem().itemID != 0;
                        check (inside > 0, item.text + " pops out a menu of its own");
                    }
                    else if (item.itemID != 0) top.add (item.text);
                check (top.joinIntoString (",") == "All instruments,Chiptune synthesizers,Guitars and basses,Organs and keys,Plugins,Samplers,Synthesizers", "the menu is the groups, each opening out: " + top.joinIntoString (","));
            }
        }
    }

    if (section ("several processor cores"))
    {
        using M = juce::MidiMessage;
        Crew crew;
        crew.start (3, 48000, 256);
        check (crew.size() == 3, "has its helpers");
        struct Tally { std::array<std::atomic<int>, 40> times {}; } tally;
        juce::Random rnd (3);
        bool once = true;
        for (int round = 0; round < 20000; ++round)
        {
            const auto count = rnd.nextInt (41);
            for (auto& t : tally.times) t.store (0, std::memory_order_relaxed);
            crew.run (count, [] (void* c, int i) { static_cast<Tally*> (c)->times[(size_t) i].fetch_add (1, std::memory_order_relaxed); }, &tally);
            for (int i = 0; i < 40; ++i) once = once && tally.times[(size_t) i].load (std::memory_order_relaxed) == (i < count ? 1 : 0);
        }
        check (once, "every job is done once, and before going on");

        // Two copies of a song, one made by one thread and the other by four, must be the same to the last bit
        Song first, second;
        const std::pair<const char*, const char*> picks[] { { "Full Gospel", "Drawbar organs" }, { "Brass Section", "3-Osc chords" }, { "Slow Pad", "3-Osc chords" }, { "Wall of Saws", "3-Osc leads" },
                                                            { "Jazz Trio", "Drawbar organs" }, { "Glassy Plucks", "3-Osc chords" } };
        auto& k = first.current().keysplit;
        for (size_t i = 0; i < std::size (picks); ++i)
        {
            auto* p = i == 0 ? k.parts()[0] : k.addPart();
            check (library.load (library.indexOf (picks[i].first, picks[i].second), p->chain), picks[i].first);
            if (i % 2 == 0) effect (p->chain, "delay").enabled = true;
        }
        first.addLayout (&first.current());
        second.loadState (*first.saveState());
        first.prepare (48000, 256); second.prepare (48000, 256);
        second.crew = &crew;
        juce::AudioBuffer<float> a (2, 256), b (2, 256);
        bool same = true;
        double took[2] {}, worst[2] {};
        float loudest = 0.0f;
        for (int i = 0; i < 1500; ++i)
        {
            juce::MidiBuffer m;
            if (i % 40 == 0)  for (int n : { 48, 55, 60, 64 }) m.addEvent (M::noteOn (1, n + i / 40 % 5, 0.8f), n);
            if (i % 40 == 33) for (int n : { 48, 55, 60, 64 }) m.addEvent (M::noteOff (1, n + i / 40 % 5), n);
            if (i % 300 == 299) m.addEvent (M::programChange (1, i / 300 % 2), 17);
            int which = 0;
            for (auto [song, out] : { std::pair (&first, &a), std::pair (&second, &b) })
            {
                const auto began = juce::Time::getMillisecondCounterHiRes();
                song->render (*out, m);
                const auto t = juce::Time::getMillisecondCounterHiRes() - began;
                took[which] += t;
                worst[which] = juce::jmax (worst[which], t);
                ++which;
            }
            loudest = juce::jmax (loudest, a.getMagnitude (0, 256));
            for (int ch = 0; ch < 2; ++ch) same = same && std::memcmp (a.getReadPointer (ch), b.getReadPointer (ch), 256 * sizeof (float)) == 0;
        }
        check (same && loudest > 0.05f, "sounds exactly the same as on one core");
        std::cout << "six big sounds, of the time there is: one core " << took[0] / 80.0 << "%, four cores " << took[1] / 80.0
                  << "%; slowest block " << worst[0] << " ms and " << worst[1] << " ms of 5.3" << std::endl;
        crew.stop();
        second.render (b, {});
        check (crew.size() == 0, "and carries on without them");
    }

   #if JUCE_LINUX && ! EASYKEYS_THREAD_CHECK // which holds signals back
    if (section ("sound priority"))
    {
        Urgency urgency;
        std::atomic<int> step { 0 };
        std::atomic<bool> ordinary { false };
        const auto isOrdinary = [] { return (sched_getscheduler (0) & ~SCHED_RESET_ON_FORK) == SCHED_OTHER; };
        const auto await = [] (auto what, int ms) { for (int i = 0; i < ms / 5 && ! what(); ++i) juce::Thread::sleep (5); return what(); };
        Crew crew;
        crew.start (3, 48000, 256);
        std::thread player ([&]
        {
            Urgency::join();
            while (step == 0) juce::Thread::sleep (1);
            // Far longer without a pause than the system stands for
            const auto began = juce::Time::getMillisecondCounterHiRes();
            while (step == 1 && juce::Time::getMillisecondCounterHiRes() - began < 600.0) {}
            ordinary = isOrdinary();
            step = 2;
            while (step == 2) juce::Thread::sleep (1);
            Urgency::leave();
        });
        await ([] { return Urgency::state() != Urgency::State::unknown; }, 5000);
        const auto granted = Urgency::state() == Urgency::State::granted;
        std::cout << "going before other programs: " << (granted ? "granted" : "refused") << std::endl;
        check (Urgency::state() != Urgency::State::unknown, "gets an answer");
        check (! Urgency::isUneven(), "all of them or none");
        std::atomic<int> done { 0 };
        for (int i = 0; i < 100; ++i) crew.run (8, [] (void* d, int) { ++*static_cast<std::atomic<int>*> (d); }, &done);
        check (done == 800, "the helpers work");
        step = 1;
        check (await ([&] { return step == 2; }, 5000) && ordinary, "steps back instead of being killed");
        if (granted) check (await ([] { return Urgency::state() == Urgency::State::granted; }, 8000), "and asks again later");
        step = 3;
        player.join();
        crew.stop();
        check (await ([] { return Urgency::state() == Urgency::State::unknown; }, 3000), "forgets threads that have ended");
    }
   #endif

   #if JUCE_LINUX
    if (section ("asking for priority from several places at once"))
    {
        std::vector<std::unique_ptr<Urgency>> all;
        std::atomic<bool> stop { false };
        std::thread player ([&] { Urgency::join(); while (! stop) juce::Thread::sleep (1); Urgency::leave(); });
        for (int i = 0; i < 4; ++i) all.push_back (std::make_unique<Urgency>());
        for (int i = 0; i < 600 && Urgency::state() == Urgency::State::unknown; ++i) juce::Thread::sleep (5);
        check (Urgency::state() != Urgency::State::unknown, "gets an answer");
        stop = true;
        player.join();
    }
   #endif

    if (section ("3-osc analog"))
    {
        using M = juce::MidiMessage;
        Chain c; effectsOff (c);
        auto& m = c.ladder();
        c.use (m);
        const auto cents = [] (double a, double b) { return a <= 0.0 ? 1.0e6 : 1200.0 * std::log2 (a / b); };
        const auto cycles = [] (const float* x, int n, double sr) // of something close to a sine
        {
            int count = 0, from = 0, to = 0;
            for (int i = 1; i < n; ++i) if (x[i - 1] < 0.0f && x[i] >= 0.0f) { if (from == 0) from = i; else { to = i; ++count; } }
            return count == 0 ? 0.0 : count * sr / (double) (to - from);
        };
        const auto pure = [&] // one triangle
        {
            m.apply ({ { "wave1", 0 }, { "level2", 0 }, { "level3", 0 }, { "drift", 0 }, { "touch", 0 }, { "contour", 0 }, { "track", 1 }, { "cutoff", 600 }, { "resonance", 0 }, { "loudSustain", 1 } });
        };
        /** Plays events, each at its time in seconds. */
        const auto play = [&] (std::vector<std::pair<double, M>> events, double seconds, double sr = 48000.0, int block = 64)
        {
            c.prepare (sr, block);
            juce::AudioBuffer<float> b (2, block);
            std::vector<float> all;
            for (int k = 0; k < (int) (seconds * sr / block); ++k)
            {
                juce::MidiBuffer midi;
                for (auto& [t, e] : events) if ((int) (t * sr) / block == k) midi.addEvent (e, (int) (t * sr) % block);
                c.render (b, midi);
                all.insert (all.end(), b.getReadPointer (0), b.getReadPointer (0) + block);
            }
            return all;
        };
        const auto on = [] (int k, float v = 0.8f) { return M::noteOn (1, k, v); };
        const auto off = [] (int k) { return M::noteOff (1, k); };
        const auto hz = [] (double key) { return 440.0 * std::pow (2.0, (key - 69.0) / 12.0); };
        const auto pitchAt = [&] (const std::vector<float>& x, double t, double sr = 48000.0) { return cycles (x.data() + (int) (t * sr), (int) (0.15 * sr), sr); };

        pure();
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            check (std::abs (cents (pitchAt (play ({ { 0, on (69) } }, 0.5, sr), 0.2, sr), 440.0)) < 3.0, "in tune at " + juce::String (sr));
        for (int r = 1; r < 6; ++r)
        {
            m.param ("range1").set ((float) r / 5.0f);
            const double up[] { 0, -24, -12, 0, 12, 24 };
            check (std::abs (cents (pitchAt (play ({ { 0, on (69) } }, 0.6), 0.3), hz (69 + up[r]))) < 8.0, "range " + juce::String (r));
        }

        // One note at a time, and which
        pure();
        const std::vector<std::pair<double, M>> three { { 0, on (60) }, { 0.3, on (67) }, { 0.6, on (55) }, { 0.9, off (55) }, { 1.2, off (67) }, { 1.5, off (60) } };
        const double wanted[3][5] { { 60, 67, 55, 67, 60 }, { 60, 60, 55, 60, 60 }, { 60, 67, 67, 67, 60 } };
        for (int p = 0; p < 3; ++p)
        {
            m.param ("priority").set ((float) p * 0.5f);
            const auto x = play (three, 2.2);
            for (int k = 0; k < 5; ++k)
                check (std::abs (cents (pitchAt (x, 0.12 + 0.3 * k), hz (wanted[p][k]))) < 12.0, "priority " + juce::String (p) + ", step " + juce::String (k));
            float left = 0; for (size_t i = x.size() - 2000; i < x.size(); ++i) left = juce::jmax (left, std::abs (x[i]));
            check (left == 0.0f, "silent when all keys are up");
        }
        pure();
        auto x = play ({ { 0, on (60) }, { 0.2, M::controllerEvent (1, 64, 127) }, { 0.3, off (60) }, { 0.9, M::controllerEvent (1, 64, 0) } }, 1.6);
        check (std::abs (cents (pitchAt (x, 0.6), hz (60))) < 12.0 && x.back() == 0.0f, "the sustain pedal holds the note");
        x = play ({ { 0, on (60) }, { 0.2, M::pitchWheel (1, 16383) } }, 0.6);
        check (std::abs (cents (pitchAt (x, 0.4), hz (62))) < 12.0, "bends two semitones");

        // Glide
        m.apply ({ { "wave1", 0 }, { "level2", 0 }, { "level3", 0 }, { "drift", 0 }, { "contour", 0 }, { "track", 1 }, { "glide", 400 }, { "loudSustain", 1 } });
        x = play ({ { 0, on (48) }, { 1.0, on (72) } }, 2.2);
        const auto half = cents (pitchAt (x, 1.05), hz (48));
        check (half > 700.0 && half < 2350.0 && std::abs (cents (pitchAt (x, 1.9), hz (72))) < 12.0, "glides: " + juce::String (half) + " cents on the way");

        // The filter sings at its cutoff
        for (auto f : { 200.0f, 1000.0f, 4000.0f })
        {
            m.apply ({ { "level1", 0 }, { "level2", 0 }, { "level3", 0 }, { "noise", 0.02f }, { "contour", 0 }, { "track", 0 }, { "cutoff", f }, { "resonance", 1 }, { "loudSustain", 1 } });
            x = play ({ { 0, on (60) } }, 1.2);
            float loudest = 0; for (size_t i = x.size() - 4800; i < x.size(); ++i) loudest = juce::jmax (loudest, std::abs (x[i]));
            const auto sung = pitchAt (x, 0.9);
            check (loudest > 0.02f && loudest < 1.0f && std::abs (cents (sung, f)) < 60.0, "the filter sings at " + juce::String (f) + ": " + juce::String (sung) + " Hz, " + juce::String (loudest));
        }

        // High notes have their overtones and nothing between them
        for (int w : { 2, 3, 1 })
        {
            m.apply ({ { "wave1", (float) w }, { "level2", 0 }, { "level3", 0 }, { "drift", 0 }, { "contour", 0 }, { "track", 0 }, { "cutoff", 18000 }, { "resonance", 0 }, { "loudSustain", 1 } });
            x = play ({ { 0, on (100) } }, 1.0);
            const auto n = 24000; const auto* from = x.data() + 20000; const auto f0 = hz (100);
            std::vector<double> win ((size_t) n); double all = 0, weight = 0;
            for (int i = 0; i < n; ++i) { const auto h = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n); win[(size_t) i] = h * from[i]; all += win[(size_t) i] * win[(size_t) i]; weight += h * h; }
            double wanted2 = 0;
            for (double f = f0; f < 24000.0; f += f0)
            {
                std::complex<double> sum; double gain = 0;
                for (int i = 0; i < n; ++i) { const auto h = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n); sum += win[(size_t) i] * std::polar (1.0, -juce::MathConstants<double>::twoPi * f * i / 48000.0); gain += h; }
                const auto amp = 2.0 * std::abs (sum) / gain;
                wanted2 += amp * amp * 0.5 * weight;
            }
            const auto stray = 10.0 * std::log10 (juce::jmax (1.0e-12, (all - wanted2) / all));
            std::cout << "wave " << w << " at " << f0 << " Hz: what doesn't belong is at " << stray << " dB" << std::endl;
            check (stray < -38.0, "clean high notes");
        }

        // Moving things while playing
        m.apply ({ { "wave1", 0 }, { "level2", 0 }, { "level3", 0 }, { "drift", 0 }, { "contour", 0 }, { "cutoff", 500 }, { "loudSustain", 1 } });
        const auto calm = render (c, 2.0, 2.0, 48000, 256, { 45 }).maxStep;
        const auto busy = render (c, 2.0, 2.0, 48000, 256, { 45 }, [&] (int b)
        {
            if (b % 30 == 0) m.param ("cutoff").set (b / 30 % 2 ? 0.42f : 0.5f);
            if (b % 40 == 0) m.param ("level2").set (b / 40 % 2 ? 0.0f : 0.1f);
            if (b % 50 == 0) m.param ("wave1").set (b / 50 % 2 ? 0.2f : 0.0f);
            if (b % 70 == 0) m.param ("resonance").set (b / 70 % 2 ? 0.3f : 0.0f);
        }).maxStep;
        std::cout << "largest sample step: steady " << calm << ", while changing things " << busy << std::endl;
        check (busy < calm * 3.0f, "changing things is click-free");

        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.ladder < 0) continue;
            check (library.load (i, c) && &c.instrument() == &m, "loads " + e.name);
            for (const auto& [id, value] : ladderSounds()[(size_t) e.ladder].settings) check (std::abs (m.param (id).natural() - value) <= 0.01f * std::abs (value) + 1.0e-3f, e.name + " sets " + id);
            const auto key = e.category == "3-Osc basses" ? 48 : 67;
            const auto r = render (c, 1.0, 9.0, 48000, 256, { key });
            double early = 0; for (size_t k = 2400; k < 26400; ++k) early += r.left[k] * r.left[k];
            const auto rms = std::sqrt (early / 24000.0);
            std::cout << e.name << ": rms " << rms << " peak " << r.peak << std::endl;
            const auto dies = m.param ("loudSustain").get() == 0.0f; // then its start counts for more
            const auto swells = m.param ("loudAttack").natural() > 1000.0f; // still coming in, where it is measured
            check (r.finite && rms > (dies || swells ? 0.015 : 0.03) && r.peak > (dies ? 0.15f : 0.05f) && rms < 0.3 && r.peak < 1.0f && r.tail < 1.0e-4f, "level of " + e.name);
        }

        for (float v : { 0.0f, 1.0f })
            for (double sr : { 44100.0, 192000.0 })
            {
                for (auto* p : m.params()) p->set (v);
                for (auto* id : { "loudRelease", "filterRelease", "loudAttack" }) m.param (id).set (0.1f);
                const auto r = render (c, 0.6, 1.5, sr, 64);
                check (r.finite && r.peak < 8.0f && r.tail < 1.0e-3f, "stable at " + juce::String (v) + ", peak " + juce::String (r.peak));
            }
        juce::Random rnd (9);
        for (int k = 0; k < 40; ++k)
        {
            for (auto* p : m.params()) p->set (rnd.nextFloat());
            check (render (c, 0.2, 0.3, 48000, 256, { 20 + k * 2 }).finite, "stable however it is set");
        }
        // Chords
        const auto partOf = [] (const std::vector<float>& x, double f, double from, double sr) // how much of one pitch there is
        {
            std::complex<double> sum; const auto n = 9600;
            for (int i = 0; i < n; ++i) sum += (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n)) * x[(size_t) (from * sr) + (size_t) i] * std::polar (1.0, -juce::MathConstants<double>::twoPi * f * i / sr);
            return 4.0 * std::abs (sum) / n;
        };
        pure(); m.param ("voices").set (1.0f); m.param ("spread").set (0.0f);
        x = play ({ { 0, on (60) }, { 0.01, on (64) }, { 0.02, on (67) }, { 0.5, off (64) } }, 1.6);
        for (int key : { 60, 64, 67 }) check (partOf (x, hz (key), 0.2, 48000) > 0.04, "a chord has note " + juce::String (key));
        check (partOf (x, hz (64), 1.0, 48000) < 0.001 && partOf (x, hz (60), 1.0, 48000) > 0.04 && partOf (x, hz (67), 1.0, 48000) > 0.04, "letting one go leaves the others");
        x = play ({ { 0, on (60) }, { 0, on (64) }, { 0.1, M::controllerEvent (1, 64, 127) }, { 0.2, off (60) }, { 0.2, off (64) }, { 0.8, M::controllerEvent (1, 64, 0) } }, 2.2);
        check (partOf (x, hz (60), 0.5, 48000) > 0.04 && partOf (x, hz (64), 0.5, 48000) > 0.04 && x.back() == 0.0f, "the sustain pedal holds a chord");
        std::vector<std::pair<double, M>> many;
        for (int k = 0; k < 12; ++k) many.push_back ({ 0.05 * k, on (48 + 2 * k) });
        x = play (many, 1.4);
        check (partOf (x, hz (48), 1.0, 48000) < 0.003 && partOf (x, hz (54), 1.0, 48000) < 0.003 && partOf (x, hz (70), 1.0, 48000) > 0.03 && partOf (x, hz (56), 1.0, 48000) > 0.03, "a ninth key takes the oldest voice");
        for (int k = 0; k < 12; ++k) many.push_back ({ 0.8, off (48 + 2 * k) });
        check (play (many, 2.2).back() == 0.0f, "and nothing hangs");
        for (int from = 0; from < 3; ++from)
        {
            m.param ("voices").set ((float) from / 2.0f);
            const auto r = render (c, 1.0, 2.5, 48000, 256, { 60, 67 }, [&] (int b) { if (b == 60) m.param ("voices").set ((float) ((from + 1) % 3) / 2.0f); });
            check (r.finite && r.tail == 0.0f, "nothing hangs when the voices are changed with keys down");
        }

        // Unison is wider than one note
        library.load (library.indexOf ("Wall of Saws", "3-Osc leads"), c);
        const auto apart = [&]
        {
            c.prepare (48000, 480);
            juce::AudioBuffer<float> b (2, 480);
            double side = 0, all = 0;
            for (int k = 0; k < 100; ++k)
            {
                juce::MidiBuffer midi; if (k == 0) midi.addEvent (on (60), 0);
                c.render (b, midi);
                for (int i = 0; i < 480; ++i) { const auto l = b.getSample (0, i), r = b.getSample (1, i); side += (l - r) * (l - r); all += (l + r) * (l + r); }
            }
            return side / all;
        };
        const auto wide = apart(); m.param ("voices").set (0.0f);
        check (wide > 0.05 && apart() < 1.0e-9, "unison is spread out: " + juce::String (wide));
        library.load (library.indexOf ("Brass Section", "3-Osc chords"), c);
        const auto fifth = render (c, 1.5, 2.5, 48000, 256, { 48, 55, 60, 64, 67 });
        std::cout << "brass section, five keys: rms " << fifth.rms << " peak " << fifth.peak << std::endl;
        check (fifth.rms < 0.4 && fifth.peak < 1.5f, "level of a chord");
        const auto chordBegan = juce::Time::getMillisecondCounterHiRes();
        render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 52, 55, 60, 64, 67 });
        std::cout << "3-osc analog, eight notes: " << (juce::Time::getMillisecondCounterHiRes() - chordBegan) / 50.0 << "% of one core" << std::endl;

        library.load (library.indexOf ("Screamer", "3-Osc leads"), c);
        const auto began = juce::Time::getMillisecondCounterHiRes();
        render (c, 5.0, 5.0, 48000, 256, { 60 });
        std::cout << "3-osc analog, one note: " << (juce::Time::getMillisecondCounterHiRes() - began) / 50.0 << "% of one core" << std::endl;
    }

    if (section ("tonewheel organ"))
    {
        const auto cents = [] (double a, double b) { return 1200.0 * std::log2 (a / b); };
        double worst = 0;
        for (int w = 0; w < OrganModule::numWheels; ++w) worst = juce::jmax (worst, std::abs (cents (OrganModule::wheelHz (w), 440.0 * std::pow (2.0, (w + 24 - 69) / 12.0))));
        check (worst < 2.1, "the wheels are in tune, as nearly as they were: " + juce::String (worst) + " cents");
        for (int key = 0; key < 128; ++key) for (int b = 0; b < 9; ++b) check (juce::isPositiveAndBelow (OrganModule::wheelFor (key, b), 91), "every key has wheels");

        const auto cycles = [] (const std::vector<float>& x, double sr)
        {
            int n = 0; size_t from = 0, to = 0;
            for (size_t i = x.size() / 4; i < x.size(); ++i)
                if (x[i - 1] < 0.0f && x[i] >= 0.0f) { if (from == 0) from = i; else { to = i; ++n; } }
            return n == 0 ? 0.0 : n * sr / (double) (to - from);
        };
        Chain c; effectsOff (c);
        auto& o = c.organ();
        c.use (o);
        const auto plain = [&] { for (auto* p : o.params()) p->reset(); for (auto* id : { "speaker", "drive", "leakage" }) o.param (id).set (0.0f); };
        plain();
        const double ratios[] { 0.5, 1.5, 1, 2, 3, 4, 5, 6, 8 };
        for (int b = 0; b < 9; ++b)
        {
            o.setDrawbars (juce::String::repeatedString ("0", b) + "8" + juce::String::repeatedString ("0", 8 - b));
            const auto r = render (c, 1.0, 1.0, 48000, 256, { 60 });
            check (std::abs (cents (cycles (r.left, 48000), 261.626 * ratios[b])) < 16.0, "drawbar " + juce::String (b + 1) + " sounds at its pitch"); // the fifth is 14 cents from 5, and belongs there
        }
        o.setDrawbars ("888000000");
        check (o.drawbars() == "888000000", "drawbars read back");
        auto r = render (c, 0.5, 1.0);
        check (r.peak > 0.1f && r.tail < 1.0e-5f, "stops when let go: " + juce::String (r.tail, 7));
        o.setDrawbars ("008000000");
        for (auto rate : { 44100.0, 96000.0 })
            check (std::abs (cents (cycles (render (c, 1.0, 1.0, rate, 64, { 69 }).left, rate), 440.0)) < 3.0, "in tune at " + juce::String (rate));
        o.setDrawbars ("888000000");

        // Percussion is for the first key of a phrase only
        o.param ("perc").set (1.0f);
        const auto start = [&] (bool legato)
        {
            c.prepare (48000, 256);
            juce::AudioBuffer<float> b (2, 256);
            float loudest = 0;
            for (int i = 0; i < 220; ++i)
            {
                juce::MidiBuffer m;
                if (i == 0 && legato) m.addEvent (juce::MidiMessage::noteOn (1, 36, 0.8f), 0);
                if (i == 200) { o.setDrawbars ("000000000"); }
                if (i == 205) m.addEvent (juce::MidiMessage::noteOn (1, 72, 0.8f), 0);
                c.render (b, m);
                if (i > 205) loudest = juce::jmax (loudest, b.getMagnitude (0, 256));
            }
            o.setDrawbars ("888000000");
            return loudest;
        };
        const auto first = start (false), later = start (true);
        check (first > 0.02f && later < first * 0.05f, "percussion only on the first key: " + juce::String (first) + ", then " + juce::String (later));

        // Moving things while playing
        plain(); o.setDrawbars ("800000000"); o.param ("click").set (0.0f);
        const auto calm = render (c, 2.0, 2.0, 48000, 256, { 48, 55 }).maxStep;
        const auto busy = render (c, 2.0, 2.0, 48000, 256, { 48, 55 }, [&] (int b)
        {
            if (b % 30 == 15) o.param ("bar1").set (b / 30 % 2 ? 0.5f : 1.0f);
            if (b % 40 == 0) o.param ("vibrato").set ((float) (b / 40 % 7) / 6.0f);
            if (b % 50 == 0) o.param ("speaker").set ((float) (b / 50 % 4) / 3.0f);
            if (b % 70 == 0) o.param ("drive").set (b / 70 % 2 ? 0.3f : 0.0f);
        }).maxStep;
        std::cout << "largest sample step: steady " << calm << ", while changing things " << busy << std::endl;
        check (busy < calm * 2.5f, "changing things is click-free");

        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.organ < 0) continue;
            o.param ("pedalUse").set (1.0f);
            check (library.load (i, c) && &c.instrument() == &o && o.param ("pedalUse").isOn() && o.drawbars() == organSounds()[(size_t) e.organ].drawbars, "loads " + e.name);
            const auto one = render (c, 1.5, 2.5, 48000, 256, { 60 }), chord = render (c, 1.5, 2.5, 48000, 256, { 48, 55, 60, 64, 67 });
            std::cout << e.name << " " << o.drawbars() << ": one note rms " << one.rms << " peak " << one.peak << ", chord rms " << chord.rms << " peak " << chord.peak << std::endl;
            check (one.finite && chord.finite && chord.rms > 0.06f && chord.rms < 0.3f && chord.peak < 1.5f && chord.tail < 1.0e-4f, "level of " + e.name);
        }

        std::vector<int> all; for (int n = 0; n < 128; n += 3) all.push_back (n);
        for (float x : { 0.0f, 1.0f })
            for (double sr : { 44100.0, 192000.0 })
            {
                for (auto* p : o.params()) p->set (x);
                r = render (c, 0.5, 1.5, sr, 64, all);
                check (r.finite && r.peak < 12.0f && r.tail < 1.0e-3f, "stable at " + juce::String (x) + ", peak " + juce::String (r.peak));
            }
        library.load (library.indexOf ("Full Gospel", "Drawbar organs"), c);
        auto began = juce::Time::getMillisecondCounterHiRes();
        render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 52, 55, 60, 64, 67, 72, 76 });
        std::cout << "all drawbars, ten keys, speaker: " << (juce::Time::getMillisecondCounterHiRes() - began) / 50.0 << "% of one core" << std::endl;

        // The speaker by itself
        RotarySpeaker sp;
        using Sp = RotarySpeaker::Speed;
        sp.prepare (48000, Sp::slow);
        juce::AudioBuffer<float> b (2, 480);
        juce::Random rnd (5);
        double in = 0, out = 0, apart = 0;
        const auto spin = [&] (Sp speed, double seconds)
        {
            in = out = apart = 0;
            for (int k = 0; k < (int) (seconds * 100); ++k)
            {
                for (int i = 0; i < 480; ++i) { const auto x = rnd.nextFloat() * 0.5f - 0.25f; b.setSample (0, i, x); b.setSample (1, i, x); in += x * x; }
                sp.process (b.getWritePointer (0), b.getWritePointer (1), 480, { speed, 0.5f, 0.7f, 1.0f });
                for (int i = 0; i < 480; ++i) { out += 0.5 * (b.getSample (0, i) * b.getSample (0, i) + b.getSample (1, i) * b.getSample (1, i)); apart += std::abs (b.getSample (0, i) - b.getSample (1, i)); }
            }
        };
        spin (Sp::slow, 2.0);
        std::cout << "rotary speaker: level " << std::sqrt (out / in) << std::endl;
        check (std::abs (sp.hornSpeed() - 0.83f) < 0.01f && apart > 10.0 && out / in > 0.1 && out / in < 1.5, "turns slowly, in stereo");
        spin (Sp::fast, 0.3); const auto rising = sp.hornSpeed(); spin (Sp::fast, 4.0);
        check (rising > 1.5f && rising < 6.0f && sp.hornSpeed() > 6.6f, "takes its time to speed up: " + juce::String (rising));
        spin (Sp::stopped, 8.0); check (sp.hornSpeed() < 0.01f, "and can stop");
    }

    if (section ("electric clav"))
    {
        Chain c; effectsOff (c);
        auto& m = c.clav();
        c.use (m);
        // The pitch, from how well the sound matches itself one period later
        const auto hzOf = [] (const std::vector<float>& x, double sr, double near)
        {
            const auto match = [&] (int lag) { double sum = 0, a = 0, b = 0; const auto n = (size_t) (0.25 * sr);
                for (size_t i = 0; i < n; ++i) { const auto p = x[(size_t) (0.1 * sr) + i], q = x[(size_t) (0.1 * sr) + i + (size_t) lag]; sum += p * q; a += p * p; b += q * q; } return sum / std::sqrt (a * b + 1.0e-20); };
            const auto cycles = juce::jmax (1, (int) (0.05 * near)); // over several periods, to be exact
            const auto middle = sr / near * cycles;
            int best = 0; double most = -2;
            for (int lag = (int) (middle - 0.45 * sr / near); lag <= (int) (middle + 0.45 * sr / near) + 1; ++lag) if (const auto v = match (lag); v > most) { most = v; best = lag; }
            const auto a = match (best - 1), b = match (best + 1);
            return sr * cycles / (best + 0.5 * (a - b) / (a - 2 * most + b));
        };
        const auto cents = [] (double a, double b) { return 1200.0 * std::log2 (a / b); };
        const auto hz = [] (int key) { return 440.0 * std::pow (2.0, (key - 69) / 12.0); };
        m.param ("age").set (0.0f);
        for (auto rate : { 44100.0, 48000.0, 96000.0 })
            for (int key = 29; key <= 88; key += rate == 48000.0 ? 1 : 12)
            {
                const auto r = render (c, 1.0, 1.0, rate, 256, { key });
                const auto off = cents (hzOf (r.left, rate, hz (key)), hz (key));
                check (std::abs (off) < 6.0, "key " + juce::String (key) + " is in tune at " + juce::String (rate) + ": " + juce::String (off) + " cents");
                if (key % 6 == 5) std::cout << "key " << key << " at " << rate << ": " << juce::String (off, 2) << " cents, rms " << juce::String (r.rms, 4) << ", peak " << juce::String (r.peak, 3) << std::endl;
            }
        m.param ("age").reset();

        for (int key : { 36, 60, 84 })
        {
            const auto r = render (c, 0.6, 1.4, 48000, 256, { key });
            check (r.peak > 0.03f && r.tail < 1.0e-4f, "key " + juce::String (key) + " stops when let go: " + juce::String (r.tail, 7));
        }
        const auto open = render (c, 1.5, 1.5);
        m.param ("mute").set (0.8f);
        const auto muted = render (c, 1.5, 1.5);
        m.param ("mute").reset();
        check (open.tail > 0.004f && muted.tail < open.tail * 0.05f, "mute shortens it: " + juce::String (open.tail) + ", " + juce::String (muted.tail, 6));

        for (auto pickup : { 0, 1, 2, 3 })
        {
            m.param ("pickups").set ((float) pickup / 3.0f);
            check (render (c, 0.5, 0.5).rms > 0.02f, "pickups " + m.param ("pickups").text() + " are heard");
        }
        m.param ("pickups").reset();
        for (auto* id : { "soft", "medium", "treble", "brilliant" }) m.param (id).set (0.0f);
        check (render (c, 0.5, 0.5).rms > 0.02f, "heard with every switch off");
        m.param ("soft").set (1.0f); const auto dark = render (c, 0.5, 0.5);
        m.param ("soft").set (0.0f); m.param ("brilliant").set (1.0f); const auto bright = render (c, 0.5, 0.5);
        check (bright.maxStep / bright.rms > 2.0f * dark.maxStep / dark.rms, "brilliant is brighter than soft");
        for (auto* id : { "soft", "medium", "treble", "brilliant" }) m.param (id).reset();

        // Everything at its limits, with every key, the wheel and the pedal
        juce::Random rnd (21);
        for (int k = 0; k < 30; ++k)
        {
            for (auto* p : m.params()) p->set (rnd.nextInt (3) == 0 ? (float) rnd.nextInt (2) : rnd.nextFloat());
            const auto rate = k % 3 == 0 ? 44100.0 : k % 3 == 1 ? 48000.0 : 192000.0;
            c.prepare (rate, 64);
            juce::AudioBuffer<float> b (2, 64);
            float most = 0;
            for (int i = 0; i < 400; ++i)
            {
                juce::MidiBuffer e;
                if (rnd.nextBool()) e.addEvent (juce::MidiMessage::noteOn (1, rnd.nextInt (128), rnd.nextFloat()), rnd.nextInt (64));
                if (rnd.nextBool()) e.addEvent (juce::MidiMessage::noteOff (1, rnd.nextInt (128)), rnd.nextInt (64));
                if (i % 7 == 0)  e.addEvent (juce::MidiMessage::pitchWheel (1, rnd.nextInt (16384)), rnd.nextInt (64));
                if (i % 50 == 0) e.addEvent (juce::MidiMessage::controllerEvent (1, 64, rnd.nextInt (128)), 0);
                if (i % 20 == 0) m.params()[(size_t) rnd.nextInt ((int) m.params().size())]->set (rnd.nextFloat());
                c.render (b, e);
                most = juce::jmax (most, b.getMagnitude (0, 64));
            }
            check (std::isfinite (most) && most < 12.0f, "stays within bounds: " + juce::String (most));
        }
        for (auto* p : m.params()) p->reset();

        // Moving things while a soft chord rings
        m.param ("hammer").set (0.0f);
        const auto ringing = [] (const Render& r) { float most = 0; for (size_t i = 12000; i < r.left.size(); ++i) most = juce::jmax (most, std::abs (r.left[i] - r.left[i - 1])); return most; };
        const auto calm = ringing (render (c, 2.0, 2.0));
        const auto busy = ringing (render (c, 2.0, 2.0, 48000, 256, { 48, 60, 64, 67 }, [&] (int b)
        {
            if (b % 30 == 15) m.param ("pickups").set ((float) (b / 30 % 4) / 3.0f);
            if (b % 25 == 12) m.param ("brilliant").set (b / 25 % 2 ? 1.0f : 0.0f);
            if (b % 45 == 20) m.param ("soft").set (b / 45 % 2 ? 0.0f : 1.0f);
            if (b % 60 == 30) m.param ("growl").set (b / 60 % 2 ? 0.25f : 0.6f);
        }));
        std::cout << "largest sample step: steady " << calm << ", while changing things " << busy << std::endl;
        check (busy < calm * 2.0f, "changing things is click-free");

        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.clav < 0) continue;
            check (library.load (i, c) && &c.instrument() == &m, "loads " + e.name);
            for (const auto& [id, value] : clavSounds()[(size_t) e.clav].settings) check (std::abs (m.param (id).get() - value) < 0.01f, e.name + " sets " + id);
            const auto one = render (c, 1.0, 1.5, 48000, 256, { 60 }), four = render (c, 1.0, 1.5);
            std::cout << e.name << ": one note rms " << one.rms << " peak " << one.peak << ", chord rms " << four.rms << " peak " << four.peak << std::endl;
            check (four.finite && four.peak < 1.2f && four.rms > 0.02f, e.name + " is at a good level");
        }
        check (library.defaultSound (PatchLibrary::clavName) == library.indexOf ("Electric Clav", "Clavs"), "begins with its plain sound");
        Chain d; d.loadState (*c.saveState());
        check (&d.instrument() == &d.clav() && d.saveState()->toString() == c.saveState()->toString(), "is remembered");
    }

    if (section ("wavetable synth"))
    {
        const auto& tables = wavetables();
        check ((int) tables.size() == wavetableNames().size(), "every wavetable has a name");
        for (const auto& t : tables)
        {
            float peak = 0, roughest = 0, unlike = 0; bool finite = true;
            std::vector<float> before;
            for (int f = 0; f <= 126; ++f)
            {
                std::vector<float> w; double sum = 0;
                for (int i = 0; i < 1024; ++i) { const auto x = t.read (1, (float) f / 126.0f, (float) i / 1024.0f); w.push_back (x); sum += x * x; peak = juce::jmax (peak, std::abs (x)); finite = finite && std::isfinite (x); }
                check (std::sqrt (sum / 1024) > 0.15 && std::sqrt (sum / 1024) < 0.4, t.name + " is evenly loud");
                if (! before.empty()) { double d = 0; for (size_t i = 0; i < w.size(); ++i) d += (w[i] - before[i]) * (w[i] - before[i]); roughest = juce::jmax (roughest, (float) std::sqrt (d / 1024)); }
                double d = 0; for (size_t i = 0; i < w.size(); ++i) { const auto x = w[i] - t.read (1, 0.0f, (float) i / 1024.0f); d += x * x; } unlike = juce::jmax (unlike, (float) std::sqrt (d / 1024));
                before = w;
            }
            std::cout << t.name << ": peak " << peak << ", largest step along the row " << roughest << ", furthest from the start " << unlike << std::endl;
            check (finite && peak < 3.2f && unlike > 0.15f, t.name + " is well made");
        }

        Chain c; effectsOff (c);
        auto& m = c.wave();
        c.use (m);
        const auto partOf = [] (const std::vector<float>& x, double f, double sr)
        {
            std::complex<double> sum; const auto n = 16384;
            for (int i = 0; i < n; ++i) sum += (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n)) * x[(size_t) (0.3 * sr) + (size_t) i] * std::polar (1.0, -juce::MathConstants<double>::twoPi * f * i / sr);
            return 4.0 * std::abs (sum) / n;
        };
        const auto hz = [] (int key) { return 440.0 * std::pow (2.0, (key - 69) / 12.0); };
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (int key : { 33, 57, 69, 88, 100 })
            {
                m.apply ({ { "wave1", 0.5f } }); // a saw
                const auto x = render (c, 1.0, 1.0, sr, 256, { key }).left;
                const auto right = partOf (x, hz (key), sr);
                check (right > 0.05 && partOf (x, hz (key) * (hz (key) > 500 ? 1.03 : 1.5), sr) < right * 0.05, "key " + juce::String (key) + " is in tune at " + juce::String (sr) + ": " + juce::String (right));
                // Anything between the harmonics would be a whistle that doesn't belong
                double worst = 0; for (double between = 1.37; between < 9.0; between += 1.0) if (hz (key) * between < 0.4 * sr && hz (key) > 200) worst = juce::jmax (worst, partOf (x, hz (key) * between, sr));
                check (worst < right * 0.002, "no whistles at key " + juce::String (key) + ": " + juce::String (worst / right, 6));
            }

        // The vowel filter puts the sound where a mouth would
        const auto band = [&] (const std::vector<float>& x, double lo, double hi) { double sum = 0; for (double f = std::ceil (lo / 55.0) * 55.0; f < hi; f += 55.0) sum += std::pow (partOf (x, f, 48000), 2); return std::sqrt (sum); };
        m.apply ({ { "wave1", 0.5f }, { "filterType", 4 }, { "cutoff", 130 }, { "resonance", 0.5f } });
        const auto oo = render (c, 1.0, 1.0, 48000, 256, { 33 }).left;
        m.param ("cutoff").set (0.9f);
        const auto ee = render (c, 1.0, 1.0, 48000, 256, { 33 }).left;
        const auto a = band (ee, 1900, 3300) / band (ee, 200, 1000), b = band (oo, 1900, 3300) / band (oo, 200, 1000);
        check (a > 4.0 * b, "ee and oo are different: " + juce::String (a) + ", " + juce::String (b));

        // Held and let go, with one voice and with many
        for (int mode : { 0, 1 })
        {
            m.apply ({ { "wave1", 0.5f }, { "voices", (float) mode } });
            const auto r = render (c, 0.5, 1.5);
            check (r.peak > 0.1f && r.tail == 0.0f, "stops when let go: " + juce::String (r.tail));
            const auto twelve = render (c, 1.0, 2.0, 48000, 256, { 40, 43, 47, 50, 53, 57, 60, 64, 67, 71, 74, 77 });
            check (twelve.finite && twelve.tail == 0.0f, "nothing hangs");
        }

        juce::Random rnd (31);
        for (int k = 0; k < 60; ++k)
        {
            for (auto* p : m.params()) p->set (k < 2 ? (float) k : rnd.nextFloat());
            for (auto* id : { "loudRelease", "loudAttack" }) m.param (id).set (0.1f);
            const double rates[] { 44100, 48000, 192000 };
            const auto r = render (c, 0.25, 0.8, rates[k % 3], 64, { 20 + k, 50 + k }, [&] (int) { if (rnd.nextInt (6) == 0) m.params()[(size_t) rnd.nextInt ((int) m.params().size())]->set (rnd.nextFloat()); });
            check (r.finite && r.peak < 9.0f, "stable however it is set: " + juce::String (r.peak));
        }

        // Changing what can't glide, on a calm sound
        m.apply ({ { "wave1", 0.05f }, { "octave1", 1 } });
        const auto calm = render (c, 2.0, 2.0, 48000, 256, { 48 }).maxStep;
        const auto busy = render (c, 2.0, 2.0, 48000, 256, { 48 }, [&] (int i)
        {
            if (i % 40 == 20) m.param ("copies").set ((float) (i / 40 % 3) / 6.0f);
            if (i % 60 == 30) m.param ("filterType").set (i / 60 % 2 ? 0.0f : 0.25f);
            if (i % 50 == 10) m.param ("level1").set (i / 50 % 2 ? 0.8f : 0.5f);
            if (i % 70 == 15) m.param ("warpType1").set (i / 70 % 2 ? 0.0f : 1.0f);
            if (i % 33 == 5)  m.param ("wave1").set (i / 33 % 2 ? 0.05f : 0.1f);
        }).maxStep;
        std::cout << "largest sample step: steady " << calm << ", while changing things " << busy << std::endl;
        check (busy < calm * 3.0f, "changing things is click-free");

        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.wave < 0) continue;
            check (library.load (i, c) && &c.instrument() == &m, "loads " + e.name);
            for (const auto& [id, value] : waveSounds()[(size_t) e.wave].settings) check (std::abs (m.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.01f, e.name + " sets " + id + ": " + juce::String (m.param (id).natural()));
            const auto isChords = m.param ("voices").isOn();
            const auto one = render (c, 2.0, 5.5, 48000, 256, { isChords ? 60 : 45 }), four = render (c, 2.0, 2.0);
            std::cout << e.category << ": " << e.name << ": one note rms " << one.rms << " peak " << one.peak << ", chord rms " << four.rms << " peak " << four.peak << std::endl;
            check (one.finite && four.finite && one.rms > 0.02f && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f, "level of " + e.name);
        }
        library.load (library.indexOf ("Huge Saws", "Wave leads"), c);
        const auto busyFrom = juce::Time::getMillisecondCounterHiRes();
        render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 52, 55, 60, 64, 67 });
        std::cout << "wavetable synth, eight notes of fourteen waves: " << (juce::Time::getMillisecondCounterHiRes() - busyFrom) / 50.0 << "% of one core" << std::endl;
    }

    if (section ("supersaw"))
    {
        check (SupersawModule::detuneOf (0.0f, 0, 7) == 0.0f && SupersawModule::detuneOf (1.0f, 3, 7) == 0.0f, "without detune, and the middle saw, in tune");
        check (SupersawModule::detuneOf (0.6f, 0, 7) < SupersawModule::detuneOf (0.3f, 0, 7) && SupersawModule::detuneOf (0.3f, 0, 7) < 0.0f
               && std::abs (SupersawModule::detuneOf (1.0f, 0, 7) + 1.2f) < 0.01f, "more detune spreads them further, up to more than a semitone");
        for (int count : { 3, 5, 7, 9 })
        {
            std::set<float> apart;
            for (int i = 0; i < count; ++i) apart.insert (std::abs (SupersawModule::detuneOf (0.5f, i, count)));
            check ((int) apart.size() == count, juce::String (count) + " saws are each somewhere else, never mirrored");
        }

        Chain c; effectsOff (c);
        auto& m = c.supersaw();
        c.use (m);
        check (&c.instrument() == &m && m.info.isInstrument, "an instrument of its own");
        const auto partOf = [] (const std::vector<float>& x, double f, double sr)
        {
            std::complex<double> sum; const auto n = 16384;
            for (int i = 0; i < n; ++i) sum += (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n)) * x[(size_t) (0.3 * sr) + (size_t) i] * std::polar (1.0, -juce::MathConstants<double>::twoPi * f * i / sr);
            return 4.0 * std::abs (sum) / n;
        };
        const auto hz = [] (double key) { return 440.0 * std::pow (2.0, (key - 69) / 12.0); };
        // Free-running saws in tune with each other can cancel; started alike they can't, much
        const Module::Settings plain { { "detune", 0 }, { "lowCut", 0 }, { "cutoff", 20000 }, { "touch", 0 }, { "freeRun", 0 } };
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (int key : { 33, 57, 69, 88, 100 })
            {
                m.apply (plain);
                const auto x = render (c, 1.0, 1.0, sr, 256, { key }).left;
                const auto right = partOf (x, hz (key), sr);
                check (right > 0.05 && partOf (x, hz (key) * (hz (key) > 500 ? 1.03 : 1.5), sr) < right * 0.05, "key " + juce::String (key) + " is in tune at " + juce::String (sr) + ": " + juce::String (right));
                double worst = 0; for (double between = 1.37; between < 9.0; between += 1.0) if (hz (key) * between < 0.4 * sr && hz (key) > 200) worst = juce::jmax (worst, partOf (x, hz (key) * between, sr));
                check (worst < right * 0.01, "no whistles at key " + juce::String (key) + ": " + juce::String (worst / right, 6));
            }
        {
            m.apply ({ { "detune", 0.5f }, { "lowCut", 0 }, { "cutoff", 20000 }, { "mix", 1 } });
            const auto x = render (c, 1.0, 1.0, 48000, 256, { 81 }).left;
            const auto outer = hz (81) * std::exp2 (SupersawModule::detuneOf (0.5f, 6, 7) / 12.0);
            check (partOf (x, outer, 48000) > 0.2 * partOf (x, hz (81), 48000) && partOf (x, hz (81) * 1.1, 48000) < 0.05 * partOf (x, hz (81), 48000), "detuned saws sound around the note, not elsewhere");
        }

        // Wide, or all in the middle
        const auto sides = [&] (float width)
        {
            m.apply ({ { "width", width } });
            c.prepare (48000, 256);
            juce::AudioBuffer<float> b (2, 256);
            double diff = 0, all = 0;
            for (int k = 0; k < 100; ++k)
            {
                juce::MidiBuffer midi;
                if (k == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
                c.render (b, midi);
                for (int i = 0; i < 256; ++i) { diff += std::pow (b.getSample (0, i) - b.getSample (1, i), 2); all += std::pow (b.getSample (0, i), 2); }
            }
            return std::sqrt (diff / juce::jmax (1.0e-12, all));
        };
        const auto narrow = sides (0.0f), wide = sides (1.0f);
        check (narrow < 1.0e-4 && wide > 0.3, "the width spreads them: " + juce::String (narrow) + ", " + juce::String (wide));

        // Free-running, each note starts somewhere new; else always alike
        const auto firstOf = [&] { const auto x = render (c, 0.1, 0.1, 48000, 256, { 60 }).left; return std::vector<float> (x.begin(), x.begin() + 2000); };
        m.apply ({ { "freeRun", 1 } });
        check (firstOf() != firstOf(), "free-running notes start differently");
        m.apply ({ { "freeRun", 0 } });
        check (firstOf() == firstOf(), "or every one alike");

        // Held and let go, in every way of playing
        for (int mode : { 0, 1, 2 })
        {
            m.apply ({ { "voices", (float) mode } });
            const auto r = render (c, 0.5, 1.5);
            check (r.peak > 0.1f && r.tail == 0.0f, "stops when let go: " + juce::String (r.tail));
            const auto twelve = render (c, 1.0, 2.0, 48000, 256, { 40, 43, 47, 50, 53, 57, 60, 64, 67, 71, 74, 77 });
            check (twelve.finite && twelve.tail == 0.0f, "nothing hangs");
        }

        // A gate on the beat: sixteenths at 120 and then at 150 beats a minute
        const auto gates = [&] (double tempo)
        {
            m.apply ({ { "lfoShape", 2 }, { "lfoFollow", 7 }, { "lfoVolume", 1 }, { "modBase", 1 }, { "lfoPitch", 0 } });
            m.clock.tempo = tempo;
            const auto x = render (c, 2.0, 2.0, 48000, 240, { 60 }).left;
            int opened = 0; bool open = false;
            for (size_t from = 24000; from + 240 < 72000; from += 240)
            {
                double sum = 0; for (size_t i = from; i < from + 240; ++i) sum += x[i] * x[i];
                const auto loud = std::sqrt (sum / 240) > 0.03;
                if (loud && ! open) ++opened;
                open = loud;
            }
            return opened; // in one second
        };
        const auto at120 = gates (120.0), at150 = gates (150.0);
        check (std::abs (at120 - 8) <= 1 && std::abs (at150 - 10) <= 1, "the gate follows the tempo: " + juce::String (at120) + ", " + juce::String (at150));
        m.clock.tempo = 120.0;

        juce::Random rnd (37);
        for (int k = 0; k < 60; ++k)
        {
            for (auto* p : m.params()) p->set (k < 2 ? (float) k : rnd.nextFloat());
            for (auto* id : { "loudRelease", "loudAttack" }) m.param (id).set (0.1f);
            const double rates[] { 44100, 48000, 192000 };
            const auto r = render (c, 0.25, 0.8, rates[k % 3], 64, { 20 + k, 50 + k }, [&] (int) { if (rnd.nextInt (6) == 0) m.params()[(size_t) rnd.nextInt ((int) m.params().size())]->set (rnd.nextFloat()); });
            check (r.finite && r.peak < 9.0f, "stable however it is set: " + juce::String (r.peak));
        }

        int count = 0;
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.supersaw < 0) continue;
            ++count;
            check (e.instrument == PatchLibrary::supersawName && library.load (i, c) && &c.instrument() == &m, "loads " + e.name);
            for (const auto& [id, value] : supersawSounds()[(size_t) e.supersaw].settings) check (std::abs (m.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.01f, e.name + " sets " + id + ": " + juce::String (m.param (id).natural()));
            const auto isChords = m.param ("voices").choiceIndex() == 0;
            const auto one = render (c, 2.0, 5.5, 48000, 256, { isChords ? 60 : 45 }), four = render (c, 2.0, 2.0);
            std::cout << e.category << ": " << e.name << ": one note rms " << one.rms << " peak " << one.peak << ", chord rms " << four.rms << " peak " << four.peak << std::endl;
            check (one.finite && four.finite && one.rms > 0.02f && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f, "level of " + e.name);
        }
        check (count == (int) supersawSounds().size() && count >= 20, "every sound is in the library");
        library.load (library.indexOf ("Euphoria", "Supersaw leads"), c);
        const auto busyFrom = juce::Time::getMillisecondCounterHiRes();
        render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 52, 55, 60, 64, 67 });
        std::cout << "supersaw, eight notes of nine saws: " << (juce::Time::getMillisecondCounterHiRes() - busyFrom) / 50.0 << "% of one core" << std::endl;
    }

    {
        // The instruments that share these tools, each a section of its own
        Chain c; effectsOff (c);
        auto& m = c.bassLine();
        c.use (m);
        check (&c.instrument() == &m && m.info.isInstrument, "an instrument of its own");
        const auto partOf = [] (const std::vector<float>& x, double f, double sr, double from = 0.3)
        {
            std::complex<double> sum; const auto n = sr > 50000 ? 16384 : 8192; // fine enough to part the lowest notes
            for (int i = 0; i < n; ++i) sum += (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n)) * x[(size_t) (from * sr) + (size_t) i] * std::polar (1.0, -juce::MathConstants<double>::twoPi * f * i / sr);
            return 4.0 * std::abs (sum) / n;
        };
        const auto hz = [] (double key) { return 440.0 * std::pow (2.0, (key - 69) / 12.0); };
        // What happens when, as samples from the start
        using Event = std::pair<double, juce::MidiMessage>;
        const auto play = [&] (std::vector<Event> events, double total, double sr = 48000.0)
        {
            const int block = 256;
            c.prepare (sr, block);
            juce::AudioBuffer<float> b (2, block);
            std::vector<float> x;
            for (int at = 0; at < (int) (total * sr); at += block)
            {
                juce::MidiBuffer midi;
                for (auto& [when, msg] : events)
                    if (const auto i = (int) (when * sr) - at; i >= 0 && i < block) midi.addEvent (msg, i);
                c.render (b, midi);
                x.insert (x.end(), b.getReadPointer (0), b.getReadPointer (0) + block);
            }
            return x;
        };
        const auto rmsOf = [] (const std::vector<float>& x, double from, double to, double sr = 48000.0)
        {
            double sum = 0; for (auto i = (size_t) (from * sr); i < (size_t) (to * sr); ++i) sum += x[i] * x[i];
            return std::sqrt (sum / ((to - from) * sr));
        };
        using M = juce::MidiMessage;
        juce::Random rnd (41);
        int count = 0;

        if (section ("bass line"))
        {

        const Module::Settings plain { { "cutoff", 8000 }, { "resonance", 0 }, { "envMod", 0 }, { "loudDecay", 10000 } };
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (int key : { 24, 36, 48, 60, 76 })
            {
                m.apply (plain);
                const auto x = render (c, 1.0, 1.0, sr, 256, { key }).left;
                const auto right = partOf (x, hz (key), sr);
                check (right > 0.05 && partOf (x, hz (key) * 1.5, sr) < right * 0.05, "key " + juce::String (key) + " is in tune at " + juce::String (sr) + ": " + juce::String (right));
                double worst = 0; for (double between = 1.37; between < 9.0; between += 1.0) if (hz (key) * between < 0.4 * sr && hz (key) > 200) worst = juce::jmax (worst, partOf (x, hz (key) * between, sr));
                check (worst < right * 0.01, "no whistles at key " + juce::String (key) + ": " + juce::String (worst / right, 6));
            }

        // One note at a time: the newest
        m.apply (plain);
        {
            const auto x = render (c, 1.0, 1.0, 48000, 256, { 48, 55 }).left;
            check (partOf (x, hz (55), 48000) > 5 * partOf (x, hz (48), 48000), "plays the newest key only");
        }

        // Held into the next key, it slides there without starting again; let go first, it starts again
        m.apply ({ { "cutoff", 8000 }, { "resonance", 0 }, { "envMod", 0 }, { "loudDecay", 300 }, { "slide", 60 } });
        const auto legato = play ({ { 0.0, M::noteOn (1, 48, 0.6f) }, { 0.5, M::noteOn (1, 60, 0.6f) }, { 0.6, M::noteOff (1, 48) }, { 1.2, M::noteOff (1, 60) } }, 1.5);
        const auto apart = play ({ { 0.0, M::noteOn (1, 48, 0.6f) }, { 0.45, M::noteOff (1, 48) }, { 0.5, M::noteOn (1, 60, 0.6f) }, { 1.2, M::noteOff (1, 60) } }, 1.5);
        check (partOf (legato, hz (60), 48000, 0.75) > 5 * partOf (legato, hz (48), 48000, 0.75), "it slides to the new key");
        check (rmsOf (apart, 0.52, 0.6) > 3 * rmsOf (legato, 0.52, 0.6), "and goes on without starting again: " + juce::String (rmsOf (apart, 0.52, 0.6)) + ", " + juce::String (rmsOf (legato, 0.52, 0.6)));
        {
            // halfway, mid-slide, it is somewhere between
            const auto at = [&] (double key) { return partOf (legato, hz (key), 48000, 0.5); };
            check (at (48) < 0.6 * partOf (legato, hz (48), 48000, 0.2), "the slide takes a little while, not a jump");
        }

        // Struck hard, accented: louder and brighter, and in a row brighter still
        m.apply ({ { "cutoff", 300 }, { "resonance", 0.85f }, { "envMod", 0.5f }, { "accent", 1 } });
        const auto soft = play ({ { 0.0, M::noteOn (1, 36, (juce::uint8) 64) }, { 0.12, M::noteOff (1, 36) } }, 0.3);
        const auto hard = play ({ { 0.0, M::noteOn (1, 36, (juce::uint8) 127) }, { 0.12, M::noteOff (1, 36) } }, 0.3);
        check (rmsOf (hard, 0.0, 0.12) > 1.4 * rmsOf (soft, 0.0, 0.12), "accented notes are louder: " + juce::String (rmsOf (hard, 0.0, 0.12) / rmsOf (soft, 0.0, 0.12)));
        {
            std::vector<Event> run;
            for (int n = 0; n < 8; ++n) { run.push_back ({ n * 0.125, M::noteOn (1, 36, (juce::uint8) 127) }); run.push_back ({ n * 0.125 + 0.06, M::noteOff (1, 36) }); }
            const auto x = play (run, 1.1);
            const auto edge = [&] (int n) { double sum = 0; for (auto i = (size_t) (n * 0.125 * 48000) + 1; i < (size_t) ((n * 0.125 + 0.05) * 48000); ++i) sum += std::pow (x[i] - x[i - 1], 2); return std::sqrt (sum); }; // from the second sample of each
            check (edge (7) > 1.15 * edge (0), "accents in a row climb: " + juce::String (edge (0)) + ", " + juce::String (edge (7)));
        }

        const auto r = render (c, 0.5, 1.5);
        check (r.peak > 0.05f && r.tail == 0.0f, "stops when let go: " + juce::String (r.tail));

        for (int k = 0; k < 60; ++k)
        {
            for (auto* p : m.params()) p->set (k < 2 ? (float) k : rnd.nextFloat());
            const double rates[] { 44100, 48000, 192000 };
            const auto q = render (c, 0.25, 0.8, rates[k % 3], 64, { 20 + k, 50 + k }, [&] (int) { if (rnd.nextInt (6) == 0) m.params()[(size_t) rnd.nextInt ((int) m.params().size())]->set (rnd.nextFloat()); });
            check (q.finite && q.peak < 4.0f, "stable however it is set: " + juce::String (q.peak));
        }

        count = 0;
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.bassLine < 0) continue;
            ++count;
            check (e.instrument == PatchLibrary::bassLineName && library.load (i, c) && &c.instrument() == &m, "loads " + e.name);
            for (const auto& [id, value] : bassLineSounds()[(size_t) e.bassLine].settings) check (std::abs (m.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.01f, e.name + " sets " + id + ": " + juce::String (m.param (id).natural()));
            std::vector<Event> line;
            const int keys[] { 36, 36, 48, 36, 39, 36, 43, 41 };
            for (int n = 0; n < 16; ++n) { line.push_back ({ n * 0.125, M::noteOn (1, keys[n % 8], (juce::uint8) (n % 4 == 0 ? 127 : 90)) }); line.push_back ({ n * 0.125 + 0.09, M::noteOff (1, keys[n % 8]) }); }
            const auto x = play (line, 3.0);
            const auto level = rmsOf (x, 0.0, 2.0);
            float peak = 0; bool finite = true; for (auto v : x) { peak = juce::jmax (peak, std::abs (v)); finite = finite && std::isfinite (v); }
            std::cout << e.category << ": " << e.name << ": line rms " << level << " peak " << peak << std::endl;
            check (finite && level > 0.03 && level < 0.3 && peak < 1.3f && rmsOf (x, 2.7, 3.0) == 0.0, "level of " + e.name);
        }
        check (count == (int) bassLineSounds().size() && count >= 15, "every sound is in the library");
        const auto busyFrom = juce::Time::getMillisecondCounterHiRes();
        render (c, 10.0, 10.0, 48000, 256, { 36 });
        std::cout << "bass line, one note: " << (juce::Time::getMillisecondCounterHiRes() - busyFrom) / 100.0 << "% of one core" << std::endl;
        }

        if (section ("mono synth"))
        {
        auto& mono = c.monoSynth();
        c.use (mono);
        check (&c.instrument() == &mono && mono.info.isInstrument, "an instrument of its own");
        const Module::Settings bare { { "cutoff", 16000 }, { "resonance", 0 }, { "envelope", 0 }, { "sustain", 1 }, { "keyFollow", 0 }, { "touch", 0 } };
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (int key : { 24, 36, 48, 60, 76 })
            {
                mono.apply (bare);
                const auto x = render (c, 1.0, 1.0, sr, 256, { key }).left;
                const auto right = partOf (x, hz (key), sr);
                check (right > 0.05 && partOf (x, hz (key) * 1.5, sr) < right * 0.05, "key " + juce::String (key) + " is in tune at " + juce::String (sr) + ": " + juce::String (right));
                double worst = 0; for (double between = 1.37; between < 9.0; between += 1.0) if (hz (key) * between < 0.4 * sr && hz (key) > 200) worst = juce::jmax (worst, partOf (x, hz (key) * between, sr));
                check (worst < right * 0.01, "no whistles at key " + juce::String (key) + ": " + juce::String (worst / right, 6));
            }
        {
            mono.apply (bare);
            const auto x = render (c, 1.0, 1.0, 48000, 256, { 48, 55 }).left;
            check (partOf (x, hz (55), 48000) > 5 * partOf (x, hz (48), 48000), "plays the newest key only");
        }
        {
            // A square has no even harmonics; narrowed, it does
            const auto second = [&] (float width)
            {
                mono.apply ({ { "cutoff", 16000 }, { "resonance", 0 }, { "envelope", 0 }, { "sustain", 1 }, { "saw", 0 }, { "pulse", 1 }, { "pulseWidth", width } });
                const auto x = render (c, 1.0, 1.0, 48000, 256, { 57 }).left;
                return partOf (x, 2 * hz (57), 48000) / partOf (x, hz (57), 48000);
            };
            const auto square = second (0.0f), narrow = second (1.0f);
            check (square < 0.05 && narrow > 0.3, "the pulse width changes the sound: " + juce::String (square) + ", " + juce::String (narrow));
            for (int type : { 0, 1, 2 })
            {
                mono.apply ({ { "cutoff", 16000 }, { "resonance", 0 }, { "envelope", 0 }, { "sustain", 1 }, { "saw", 0 }, { "sub", 1 }, { "subType", (float) type } });
                const auto x = render (c, 1.0, 1.0, 48000, 256, { 69 }).left;
                const auto below = type == 0 ? 2.0 : 4.0;
                check (partOf (x, hz (69) / below, 48000) > 3 * partOf (x, hz (69), 48000), "the sub is " + juce::String (below) + " times lower");
            }
        }

        // Glide only between joined notes; the envelope starts again on new notes, or on every key
        {
            const auto glideOf = [&] (bool joined)
            {
                mono.apply ({ { "cutoff", 16000 }, { "resonance", 0 }, { "envelope", 0 }, { "sustain", 1 }, { "glideMode", 2 }, { "glideTime", 400 } });
                return play (joined ? std::vector<Event> { { 0.0, M::noteOn (1, 48, 0.6f) }, { 0.5, M::noteOn (1, 60, 0.6f) }, { 0.7, M::noteOff (1, 48) }, { 1.2, M::noteOff (1, 60) } }
                                    : std::vector<Event> { { 0.0, M::noteOn (1, 48, 0.6f) }, { 0.49, M::noteOff (1, 48) }, { 0.5, M::noteOn (1, 60, 0.6f) }, { 1.2, M::noteOff (1, 60) } }, 1.5);
            };
            const auto joined = glideOf (true), apart = glideOf (false);
            check (partOf (joined, hz (60), 48000, 0.5) < 0.5 * partOf (apart, hz (60), 48000, 0.5) && partOf (joined, hz (60), 48000, 1.0) > 0.7 * partOf (apart, hz (60), 48000, 1.0),
                   "joined notes glide, others don't");
            const auto attackOf = [&] (int trigger)
            {
                mono.apply ({ { "decay", 80 }, { "sustain", 0 }, { "trigger", (float) trigger } });
                const auto x = play ({ { 0.0, M::noteOn (1, 48, 0.6f) }, { 0.5, M::noteOn (1, 55, 0.6f) }, { 0.7, M::noteOff (1, 48) }, { 0.8, M::noteOff (1, 55) } }, 1.2);
                return rmsOf (x, 0.5, 0.56);
            };
            const auto onNew = attackOf (0), onEvery = attackOf (1);
            check (onEvery > 10 * onNew, "a joined key starts the envelope only when asked: " + juce::String (onNew) + ", " + juce::String (onEvery));
            mono.apply ({ { "decay", 80 }, { "sustain", 0 }, { "loudBy", 1 } });
            const auto x = render (c, 1.0, 1.5, 48000, 256, { 48 });
            check (rmsOf (x.left, 0.7, 0.9) > 0.03 && x.tail == 0.0f, "loudness can follow the key instead");
        }
        {
            // The LFO starting the envelope: sixteenths at 120 and then at 150 beats a minute
            const auto trills = [&] (double tempo)
            {
                mono.apply ({ { "decay", 50 }, { "sustain", 0 }, { "trigger", 2 }, { "lfoShape", 1 }, { "lfoFollow", 7 }, { "lfoPitch", 0 } });
                mono.clock.tempo = tempo;
                const auto x = render (c, 2.0, 2.0, 48000, 240, { 60 }).left;
                int opened = 0; bool loud = false;
                for (size_t from = 24000; from + 240 < 72000; from += 240)
                {
                    double sum = 0; for (size_t i = from; i < from + 240; ++i) sum += x[i] * x[i];
                    const auto now = std::sqrt (sum / 240) > 0.02;
                    if (now && ! loud) ++opened;
                    loud = now;
                }
                return opened;
            };
            const auto at120 = trills (120.0), at150 = trills (150.0);
            check (std::abs (at120 - 8) <= 1 && std::abs (at150 - 10) <= 1, "the LFO starts the envelope in time: " + juce::String (at120) + ", " + juce::String (at150));
            mono.clock.tempo = 120.0;
        }
        for (int by : { 0, 1 })
        {
            mono.apply ({ { "loudBy", (float) by } });
            const auto q = render (c, 0.5, 1.5);
            check (q.peak > 0.05f && q.tail == 0.0f, "stops when let go: " + juce::String (q.tail));
        }
        for (int k = 0; k < 60; ++k)
        {
            for (auto* p : mono.params()) p->set (k < 2 ? (float) k : rnd.nextFloat());
            for (auto* id : { "release", "attack" }) mono.param (id).set (0.1f);
            const double rates[] { 44100, 48000, 192000 };
            const auto q = render (c, 0.25, 0.8, rates[k % 3], 64, { 20 + k, 50 + k }, [&] (int) { if (rnd.nextInt (6) == 0) mono.params()[(size_t) rnd.nextInt ((int) mono.params().size())]->set (rnd.nextFloat()); });
            check (q.finite && q.peak < 4.0f, "stable however it is set: " + juce::String (q.peak));
        }
        count = 0;
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.mono < 0) continue;
            ++count;
            check (e.instrument == PatchLibrary::monoName && library.load (i, c) && &c.instrument() == &mono, "loads " + e.name);
            for (const auto& [id, value] : monoSynthSounds()[(size_t) e.mono].settings) check (std::abs (mono.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.01f, e.name + " sets " + id + ": " + juce::String (mono.param (id).natural()));
            std::vector<Event> line;
            const int keys[] { 45, 45, 57, 45, 48, 45, 52, 50 };
            for (int n = 0; n < 16; ++n) { line.push_back ({ n * 0.125, M::noteOn (1, keys[n % 8], (juce::uint8) 100) }); line.push_back ({ n * 0.125 + 0.09, M::noteOff (1, keys[n % 8]) }); }
            const auto x = play (line, 4.0);
            const auto held = render (c, 2.0, 4.0, 48000, 256, { 57 });
            const auto level = juce::jmax (rmsOf (x, 0.0, 2.0), rmsOf (held.left, 0.0, 2.0));
            float peak = held.peak; bool finite = held.finite; for (auto v : x) { peak = juce::jmax (peak, std::abs (v)); finite = finite && std::isfinite (v); }
            std::cout << e.category << ": " << e.name << ": rms " << level << " peak " << peak << std::endl;
            check (finite && level > 0.03 && level < 0.3 && peak < 1.3f && rmsOf (x, 3.6, 4.0) < 1.0e-3 && held.tail < 1.0e-3f, "level of " + e.name);
        }
        check (count == (int) monoSynthSounds().size() && count >= 18, "every sound is in the library");
        {
            const auto from = juce::Time::getMillisecondCounterHiRes();
            render (c, 10.0, 10.0, 48000, 256, { 36 });
            std::cout << "mono synth, one note: " << (juce::Time::getMillisecondCounterHiRes() - from) / 100.0 << "% of one core" << std::endl;
        }
        }

        if (section ("duophonic synth"))
        {
        auto& duo = c.duoSynth();
        c.use (duo);
        check (&c.instrument() == &duo && duo.info.isInstrument, "an instrument of its own");
        const auto playing = [&] (Module::Settings more)
        {
            Module::Settings all { { "cutoff", 18000 }, { "resonance", 0 }, { "envelope", 0 }, { "keyFollow", 0 }, { "touch", 0 }, { "tune2", 0 }, { "sustain", 1 } };
            all.insert (all.end(), more.begin(), more.end());
            duo.apply (all);
        };
        {
            // One key plays both oscillators; of several, the first has the lowest and the second the highest
            playing ({ { "level2", 0 } });
            auto x = render (c, 1.0, 1.0, 48000, 256, { 52, 48, 55 }).left;
            check (partOf (x, hz (48), 48000) > 10 * partOf (x, hz (55), 48000) && partOf (x, hz (48), 48000) > 10 * partOf (x, hz (52), 48000), "the first oscillator has the lowest key");
            playing ({ { "level1", 0 } });
            x = render (c, 1.0, 1.0, 48000, 256, { 52, 55, 48 }).left;
            check (partOf (x, hz (55), 48000) > 10 * partOf (x, hz (48), 48000) && partOf (x, hz (55), 48000) > 10 * partOf (x, hz (52), 48000), "the second has the highest");
            playing ({});
            x = render (c, 1.0, 1.0, 48000, 256, { 48, 55 }).left;
            check (partOf (x, hz (48), 48000) > 0.05 && partOf (x, hz (55), 48000) > 0.05, "so two keys are two notes");
            playing ({ { "twoNotes", 0 } });
            x = render (c, 1.0, 1.0, 48000, 256, { 48, 55 }).left;
            check (partOf (x, hz (55), 48000) > 10 * partOf (x, hz (48), 48000), "or only the newest, when that is switched off");
            playing ({});
            x = play ({ { 0.0, M::noteOn (1, 48, 0.8f) }, { 0.0, M::noteOn (1, 55, 0.8f) }, { 0.5, M::noteOff (1, 48) }, { 1.5, M::noteOff (1, 55) } }, 1.5);
            check (partOf (x, hz (48), 48000, 1.0) < 0.05 * partOf (x, hz (55), 48000, 1.0), "the key that is left gets both");
        }
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (int key : { 24, 48, 60, 76 })
                for (int w : { 0, 1 })
                {
                    playing ({ { "level2", 0 }, { "wave1", (float) w }, { "width1", 0.4f } });
                    const auto x = render (c, 1.0, 1.0, sr, 256, { key }).left;
                    const auto right = partOf (x, hz (key), sr);
                    double worst = 0; for (double between = 1.37; between < 9.0; between += 1.0) if (hz (key) * between < 0.4 * sr && hz (key) > 200) worst = juce::jmax (worst, partOf (x, hz (key) * between, sr));
                    check (right > 0.03 && worst < right * 0.01, "in tune and without whistles, key " + juce::String (key) + " at " + juce::String (sr) + ": " + juce::String (right) + ", " + juce::String (worst / right, 6));
                }
        {
            // Synced, the second oscillator keeps to the pitch of the first whatever its tuning, and cleanly
            playing ({ { "level1", 0 }, { "tune2", 7.3f }, { "sync", 1 } });
            auto x = render (c, 1.0, 1.0, 48000, 256, { 69 }).left;
            double worst = 0; for (double between : { 1.37, 1.52, 2.37, 3.44, 4.6 }) worst = juce::jmax (worst, partOf (x, 440.0 * between, 48000));
            check (partOf (x, 440.0, 48000) > 0.02 && worst < 0.01 * partOf (x, 440.0, 48000), "sync: " + juce::String (partOf (x, 440.0, 48000)) + ", " + juce::String (worst, 6));
            playing ({ { "level1", 0 }, { "level2", 0 }, { "ring", 1 }, { "tune2", 7 } });
            x = render (c, 1.0, 1.0, 48000, 256, { 60 }).left;
            check (partOf (x, hz (67) - hz (60), 48000) > 3 * partOf (x, hz (60), 48000), "the ring modulator gives the difference");
        }
        {
            // The filters: each lets the bass through and not the top, the early one more of it, and each can sing
            float above[3] {};
            for (int type : { 0, 1, 2 })
            {
                playing ({ { "level2", 0 }, { "cutoff", 300 }, { "filterType", (float) type } });
                const auto x = render (c, 1.0, 1.0, 48000, 256, { 45 }).left;
                above[type] = (float) (partOf (x, 1100, 48000) / partOf (x, 110, 48000));
                playing ({ { "level1", 0 }, { "level2", 0 }, { "noise", 0.02f }, { "cutoff", 700 }, { "resonance", 1 }, { "filterType", (float) type } });
                const auto q = render (c, 1.0, 1.0, 48000, 256, { 45 });
                check (q.finite && q.peak < 1.5f && std::abs (pitchOf (q.left, 48000) - 700.0) < 70.0, "filter " + juce::String (type) + " sings: " + juce::String (pitchOf (q.left, 48000)) + ", " + juce::String (q.peak));
            }
            check (above[0] > 2 * above[1] && above[0] > 2 * above[2], "the early one is gentler: " + juce::String (above[0]) + ", " + juce::String (above[1]) + ", " + juce::String (above[2]));
            playing ({ { "highPass", 2000 } });
            const auto thin = render (c, 1.0, 1.0, 48000, 256, { 45 }).left;
            playing ({});
            check (partOf (thin, 110, 48000) < 0.1 * partOf (render (c, 1.0, 1.0, 48000, 256, { 45 }).left, 110, 48000), "the high-pass takes the bass away");
        }
        {
            // Started by the LFO, the envelope opens once a turn
            playing ({ { "adsrStarts", 2 }, { "loudBy", 1 }, { "decay", 40 }, { "sustain", 0 }, { "release", 20 }, { "lfoRate", 4 } });
            const auto x = render (c, 2.0, 2.0, 48000, 240, { 60 }).left;
            int opened = 0; bool loud = false;
            for (size_t from = 0; from + 240 < 96000; from += 240)
            {
                double sum = 0; for (size_t i = from; i < from + 240; ++i) sum += x[i] * x[i];
                const auto isLoud = std::sqrt (sum / 240) > 0.02;
                if (isLoud && ! loud) ++opened;
                loud = isLoud;
            }
            check (std::abs (opened - 8) <= 1, "the LFO starts the envelope: " + juce::String (opened));
            playing ({ { "pitchB1", 0.7f }, { "pitchBBy1", 0 }, { "level2", 0 }, { "lfoRate", 2 } });
            const auto steps = render (c, 5.0, 5.0, 48000, 240, { 60 }).left;
            std::vector<double> pitches;
            for (size_t from = 0; from + 20000 < steps.size(); from += 24000) pitches.push_back (pitchOf (std::vector<float> (steps.begin() + (std::ptrdiff_t) from, steps.begin() + (std::ptrdiff_t) from + 20000), 48000));
            std::sort (pitches.begin(), pitches.end());
            check (pitches.back() > 1.2 * pitches.front(), "sample and hold steps the pitch: " + juce::String (pitches.front()) + " to " + juce::String (pitches.back()));
        }
        for (int by : { 0, 1 })
        {
            duo.apply ({ { "loudBy", (float) by } });
            const auto q = render (c, 0.5, 1.5);
            check (q.peak > 0.05f && q.tail == 0.0f, "stops when let go: " + juce::String (q.tail));
        }
        for (int k = 0; k < 60; ++k)
        {
            for (auto* p : duo.params()) p->set (k < 2 ? (float) k : rnd.nextFloat());
            const double rates[] { 44100, 48000, 192000 };
            const auto q = render (c, 0.25, 0.8, rates[k % 3], 64, { 20 + k, 50 + k }, [&] (int) { if (rnd.nextInt (6) == 0) duo.params()[(size_t) rnd.nextInt ((int) duo.params().size())]->set (rnd.nextFloat()); });
            check (q.finite && q.peak < 4.0f, "stable however it is set: " + juce::String (q.peak));
        }
        count = 0;
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.duo < 0) continue;
            ++count;
            check (e.instrument == PatchLibrary::duoName && library.load (i, c) && &c.instrument() == &duo, "loads " + e.name);
            for (const auto& [id, value] : duoSynthSounds()[(size_t) e.duo].settings) check (std::abs (duo.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.01f, e.name + " sets " + id + ": " + juce::String (duo.param (id).natural()));
            const auto single = render (c, 2.0, 5.5, 48000, 256, { 57 }), pair = render (c, 2.0, 5.5, 48000, 256, { 50, 62 });
            std::cout << e.category << ": " << e.name << ": rms " << single.rms << " peak " << single.peak << ", two keys rms " << pair.rms << " peak " << pair.peak << std::endl;
            check (single.finite && pair.finite && single.rms > 0.015f && single.rms < 0.25f && single.peak > 0.08f && pair.peak < 1.3f && single.peak < 1.3f, "level of " + e.name);
            check (single.tail < 1.0e-3f && pair.tail < 1.0e-3f, e.name + " stops");
        }
        check (count == (int) duoSynthSounds().size() && count >= 20, "every sound is in the library");
        {
            const auto from = juce::Time::getMillisecondCounterHiRes();
            render (c, 10.0, 10.0, 48000, 256, { 36 });
            std::cout << "duophonic synth: " << (juce::Time::getMillisecondCounterHiRes() - from) / 100.0 << "% of one core" << std::endl;
        }
        }

        if (section ("atomic galaxy"))
        {
        auto& atom = c.atomic();
        c.use (atom);
        check (&c.instrument() == &atom && atom.info.isInstrument, "an instrument of its own");
        {
            // Bare: one oscillator, nothing filtered, nothing moved
            const auto clear = [&] (Module::Settings more)
            {
                Module::Settings all { { "filter1", 0 }, { "level2", 0 }, { "fine2", 0 }, { "drift", 0 }, { "width", 0 }, { "touch1", 0 }, { "touch2", 0 }, { "sustain1", 100 }, { "envelope1", 0 }, { "keys1", 0 }, { "resonance1", 0 } };
                all.insert (all.end(), more.begin(), more.end());
                atom.apply (all);
            };
            const auto play1 = [&] (int key, double sr = 48000) { return render (c, 1.0, 1.0, sr, 256, { key }).left; };
            for (double sr : { 44100.0, 96000.0 })
                for (int key : { 24, 48, 60, 76 })
                    for (int w : { 0, 1, 2 })
                        for (float shape : { 0.0f, 60.0f, -100.0f })
                        {
                            clear ({ { "wave1", (float) w }, { "shape1", shape } });
                            const auto x = play1 (key, sr);
                            const auto right = partOf (x, hz (key), sr);
                            double worst = 0; for (double between = 1.37; between < 9.0; between += 1.0) if (hz (key) * between < 0.4 * sr && hz (key) > 200) worst = juce::jmax (worst, partOf (x, hz (key) * between, sr));
                            check ((right > 0.03 || (w == 2 && shape < -90)) && worst < juce::jmax (0.02, right) * 0.012, "wave " + juce::String (w) + " bent to " + juce::String (shape) + ", key " + juce::String (key) + " at " + juce::String (sr) + ": " + juce::String (right) + ", " + juce::String (worst, 6));
                        }
            clear ({ { "shape1", 0 } });
            const auto triangle = play1 (57);
            clear ({ { "shape1", 100 } });
            const auto sawn = play1 (57);
            check (partOf (triangle, 440, 48000) < 0.02 * partOf (triangle, 220, 48000) && partOf (sawn, 440, 48000) > 0.35 * partOf (sawn, 220, 48000), "a triangle bends into a saw");

            // 100% is ten octaves, or one for the fine kind; a route from the keyboard can undo it
            clear ({ { "from1", AtomicModule::sWheel }, { "to1", AtomicModule::dPitch }, { "amount1", 10 }, { "offset1", 0 } });
            auto x = play ({ { 0.0, M::controllerEvent (1, 1, 127) }, { 0.01, M::noteOn (1, 57, 0.8f) } }, 1.0);
            check (partOf (x, 440, 48000) > 20 * partOf (x, 220, 48000), "a tenth of the wheel is an octave");
            clear ({ { "from1", AtomicModule::sKey }, { "to1", AtomicModule::dPitch }, { "amount1", -100 } });
            check (std::abs (pitchOf (play1 (48), 48000) - hz (60)) < 2.0 && std::abs (pitchOf (play1 (72), 48000) - hz (60)) < 2.0, "every key the same note");
            clear ({ { "level1", 0 }, { "level2", 1 }, { "semi2", 7 }, { "sync", 2 } });
            x = play1 (57);
            check (partOf (x, 220, 48000) > 0.02 && partOf (x, 220 * 1.4983, 48000) < 0.05 * partOf (x, 220, 48000), "hard sync keeps to the first oscillator");
            clear ({ { "wave1", 0 }, { "shape1", 0 }, { "wave2", 0 }, { "shape2", 0 }, { "fm", 0.03125f } });
            x = play1 (57); // an index of 1: Bessel's 0.44 and 0.77 either side
            check (partOf (x, 440, 48000) > 0.1 * partOf (x, 220, 48000), "FM adds what was not there");
            clear ({ { "level1", 0 }, { "ring", 1 }, { "wave1", 0 }, { "shape1", 0 }, { "wave2", 0 }, { "shape2", 0 }, { "semi2", 7 } });
            x = play1 (57);
            check (partOf (x, 220 * 2.4983, 48000) > 0.05 && partOf (x, 220, 48000) < 0.01, "ring gives the sum and the difference");

            // Every filter: heard, finite and of a sensible level, however resonant; the low-passes let less through above
            for (int type = 0; type < AtomicModule::numFilterTypes; ++type)
            {
                float levels[2] {};
                for (float res : { 0.0f, 1.0f })
                {
                    clear ({ { "filter1", (float) type }, { "cutoff1", 700 }, { "resonance1", res } });
                    const auto q = render (c, 1.0, 1.0, 48000, 256, { 45 });
                    levels[res > 0] = q.rms;
                    check (q.finite && q.rms > 0.01f && q.peak < 1.6f, "filter " + juce::String (type) + " at " + juce::String (res) + ": rms " + juce::String (q.rms) + " peak " + juce::String (q.peak));
                }
                std::cout << "filter " << type << ": rms " << levels[0] << ", at full resonance " << levels[1] << std::endl;
            }
            for (int type : { AtomicModule::ladder4, AtomicModule::clean2, AtomicModule::clipped4, AtomicModule::silver3, AtomicModule::creamy4 })
            {
                clear ({ { "level1", 0 }, { "noise", 0.03f }, { "filter1", (float) type }, { "cutoff1", 700 }, { "resonance1", 1 } });
                const auto sung = pitchOf (play1 (45), 48000);
                check (std::abs (sung - 700.0) < 80.0, "filter " + juce::String (type) + " sings at its cutoff: " + juce::String (sung));
            }
            clear ({ { "level1", 0 }, { "noise", 0.3f }, { "filter1", AtomicModule::comb1 }, { "cutoff1", 261.63f }, { "keys1", 100 }, { "resonance1", 0.95f } });
            const auto rung = pitchOf (play1 (69), 48000);
            check (std::abs (rung - 440.0) < 12.0, "a comb rings at the key: " + juce::String (rung));
            clear ({ { "out1", 0 }, { "series", 1 }, { "filter1", AtomicModule::clean2 }, { "cutoff1", 300 }, { "filter2", 0 }, { "out2", 1 }, { "balance1", 0 } });
            x = play1 (45);
            check (partOf (x, 110, 48000) > 0.02 && partOf (x, 1760, 48000) < 0.02 * partOf (x, 110, 48000), "one filter into the other");

            // The first envelope: a sustain that falls away, and one that goes round until the key is let go
            clear ({ { "fade1", 300 }, { "decay1", 10 } });
            auto q = render (c, 2.0, 2.0, 48000, 256, { 60 });
            check (q.tail == 0.0f, "a sustain that falls away ends the note");
            clear ({ { "loop1", 1 }, { "attack1", 20 }, { "decay1", 100 }, { "sustain1", 0 }, { "release1", 50 }, { "runs1", 1 } });
            q = render (c, 2.0, 2.6, 48000, 256, { 60 });
            check (q.rms > 0.01f && q.tail < 1.0e-4f, "however it goes round, the loudness stops with the key: " + juce::String (q.tail));
            clear ({ { "from1", AtomicModule::sPressure }, { "to1", AtomicModule::dVolume }, { "amount1", -100 } });
            x = play ({ { 0.0, M::noteOn (1, 60, 0.8f) }, { 0.3, M::channelPressureChange (1, 127) } }, 0.9);
            check (partOf (x, hz (60), 48000, 0.6) < 1.0e-3, "pressure can move the volume");
            for (int kind = 0; kind <= 6; ++kind)
                for (float a : { 0.0f, 1.0f })
                {
                    clear ({ { "drive", (float) kind }, { "driveAmount", a } });
                    const auto d = render (c, 1.0, 1.0, 48000, 256, { 48, 55, 60 });
                    check (d.finite && d.rms > 0.03f && d.rms < 0.6f && d.peak < 1.8f, "drive " + juce::String (kind) + " at " + juce::String (a) + ": rms " + juce::String (d.rms) + " peak " + juce::String (d.peak));
                }
        }
        for (int k = 0; k < 90; ++k)
        {
            for (auto* p : atom.params()) p->set (k < 2 ? (float) k : rnd.nextFloat());
            const double rates[] { 44100, 48000, 192000 };
            const auto q = render (c, 0.25, 0.5, rates[k % 3], 64, { 20 + k, 60 }, [&] (int) { if (rnd.nextInt (6) == 0) atom.params()[(size_t) rnd.nextInt ((int) atom.params().size())]->set (rnd.nextFloat()); });
            check (q.finite && q.peak < 8.0f, "stable however it is set: " + juce::String (q.peak));
        }
        count = 0;
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.atomic < 0) continue;
            ++count;
            check (e.instrument == PatchLibrary::atomicName && library.load (i, c) && &c.instrument() == &atom, "loads " + e.name);
            for (const auto& [id, value] : atomicSounds()[(size_t) e.atomic].settings) check (std::abs (atom.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.01f, e.name + " sets " + id + ": " + juce::String (atom.param (id).natural()));
            const auto single = render (c, 2.0, 7.0, 48000, 256, { 57 }), pair = render (c, 2.0, 7.0, 48000, 256, { 48, 60, 64, 67 });
            std::cout << e.category << ": " << e.name << ": rms " << single.rms << " peak " << single.peak << ", chord rms " << pair.rms << " peak " << pair.peak << std::endl;
            check (single.finite && pair.finite && (single.rms > 0.02f || single.peak > 0.3f) && single.rms < 0.25f && single.peak > 0.08f && pair.peak < 1.4f && single.peak < 1.3f, "level of " + e.name);
            check (single.tail < 1.0e-3f && pair.tail < 1.0e-3f, e.name + " stops: " + juce::String (pair.tail));
        }
        check (count == (int) atomicSounds().size() && count >= 24, "every sound is in the library");
        {
            check (library.load (library.indexOf ("Event Horizon", "Atomic Galaxy pads"), c), "a pad to time");
            const auto from = juce::Time::getMillisecondCounterHiRes();
            render (c, 5.0, 5.0, 48000, 256, { 36, 40, 43, 48, 52, 55, 60, 64 });
            std::cout << "atomic galaxy: " << (juce::Time::getMillisecondCounterHiRes() - from) / 50.0 << "% of one core, eight notes" << std::endl;
        }
        }

        if (section ("vintage poly"))
        {
        auto& poly = c.vintagePoly();
        c.use (poly);
        check (&c.instrument() == &poly && poly.info.isInstrument, "an instrument of its own");
        const Module::Settings onlyA { { "bSaw", 0 }, { "bLevel", 0 }, { "bTune", 0 }, { "cutoff", 18000 }, { "resonance", 0 }, { "envAmount", 0 }, { "vintage", 0 }, { "touch", 0 } };
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (int key : { 24, 36, 48, 60, 76 })
            {
                poly.apply (onlyA);
                const auto x = render (c, 1.0, 1.0, sr, 256, { key }).left;
                const auto right = partOf (x, hz (key), sr);
                check (right > 0.05 && partOf (x, hz (key) * 1.5, sr) < right * 0.05, "key " + juce::String (key) + " is in tune at " + juce::String (sr) + ": " + juce::String (right));
                double worst = 0; for (double between = 1.37; between < 9.0; between += 1.0) if (hz (key) * between < 0.4 * sr && hz (key) > 200) worst = juce::jmax (worst, partOf (x, hz (key) * between, sr));
                check (worst < right * 0.01, "no whistles at key " + juce::String (key) + ": " + juce::String (worst / right, 6));
            }
        {
            // A synced two octaves up, to B a fourth down, comes round with B, without whistles
            const auto synced = [&] (bool on)
            {
                poly.apply ({ { "bLevel", 0 }, { "bTune", -5 }, { "aOctave", 4 }, { "aSync", on ? 1.0f : 0.0f }, { "cutoff", 18000 }, { "resonance", 0 }, { "envAmount", 0 }, { "vintage", 0 } });
                return render (c, 1.0, 1.0, 48000, 256, { 50 }).left;
            };
            const auto with = synced (true), without = synced (false);
            const auto right = partOf (with, hz (45), 48000);
            check (right > 0.004 && partOf (without, hz (45), 48000) < 0.1 * right, "sync makes A come round with B: " + juce::String (right) + ", without " + juce::String (partOf (without, hz (45), 48000)));
            double worst = 0; for (double between = 1.37; between < 40.0; between += 1.0) worst = juce::jmax (worst, partOf (with, hz (45) * between, 48000));
            check (worst < right * 0.02, "and without whistles: " + juce::String (worst / right, 6));

            // The envelope bends A down to its note
            poly.apply ({ { "bLevel", 0 }, { "bTune", 0 }, { "pmEnv", 0.6f }, { "pmFreqA", 1 }, { "filterDecay", 200 }, { "filterSustain", 0 }, { "cutoff", 18000 }, { "envAmount", 0 }, { "vintage", 0 } });
            const auto x = render (c, 1.5, 1.5, 48000, 256, { 57 }).left;
            check (partOf (x, hz (57), 48000, 0.0) < 0.3 * partOf (x, hz (57), 48000, 1.0), "poly mod sweeps A's pitch");
        }
        {
            // Seven keys at once: five voices let the first two go, ten keep them
            const auto first = [&] (int voicing)
            {
                poly.apply ({ { "voicing", (float) voicing }, { "bLevel", 0 }, { "cutoff", 18000 }, { "envAmount", 0 }, { "vintage", 0 } });
                const auto x = render (c, 1.0, 1.0, 48000, 256, { 45, 52, 55, 59, 62, 66, 69 }).left;
                return partOf (x, hz (45), 48000) / partOf (x, hz (69), 48000);
            };
            const auto inFive = first (0), inTen = first (1);
            check (inFive < 0.1 && inTen > 0.3, "five voices, or ten: " + juce::String (inFive) + ", " + juce::String (inTen));
            poly.apply ({ { "voicing", 0 } });
            const auto one = render (c, 1.0, 1.0, 48000, 256, { 57 }).rms;
            poly.apply ({ { "voicing", 2 } });
            const auto stacked = render (c, 1.0, 1.0, 48000, 256, { 57 }).rms;
            check (stacked > 1.5f * one, "in unison every voice plays the key: " + juce::String (stacked / one));
        }
        for (int voicing : { 0, 1, 2 })
        {
            poly.apply ({ { "voicing", (float) voicing } });
            const auto q = render (c, 0.5, 1.5);
            check (q.peak > 0.05f && q.tail == 0.0f, "stops when let go: " + juce::String (q.tail));
            const auto twelve = render (c, 1.0, 2.0, 48000, 256, { 40, 43, 47, 50, 53, 57, 60, 64, 67, 71, 74, 77 });
            check (twelve.finite && twelve.tail == 0.0f, "nothing hangs");
        }
        for (int k = 0; k < 60; ++k)
        {
            for (auto* p : poly.params()) p->set (k < 2 ? (float) k : rnd.nextFloat());
            for (auto* id : { "loudRelease", "loudAttack" }) poly.param (id).set (0.1f);
            const double rates[] { 44100, 48000, 192000 };
            const auto q = render (c, 0.25, 0.8, rates[k % 3], 64, { 20 + k, 50 + k, 60, 64 }, [&] (int) { if (rnd.nextInt (6) == 0) poly.params()[(size_t) rnd.nextInt ((int) poly.params().size())]->set (rnd.nextFloat()); });
            check (q.finite && q.peak < 9.0f, "stable however it is set: " + juce::String (q.peak));
        }
        count = 0;
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.poly < 0) continue;
            ++count;
            check (e.instrument == PatchLibrary::polyName && library.load (i, c) && &c.instrument() == &poly, "loads " + e.name);
            for (const auto& [id, value] : vintagePolySounds()[(size_t) e.poly].settings) check (std::abs (poly.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.01f, e.name + " sets " + id + ": " + juce::String (poly.param (id).natural()));
            const auto isUnison = poly.param ("voicing").choiceIndex() == 2;
            const auto one = render (c, 2.0, 5.5, 48000, 256, { isUnison ? 45 : 60 }), four = render (c, 2.0, 5.5);
            std::cout << e.category << ": " << e.name << ": one note rms " << one.rms << " peak " << one.peak << ", chord rms " << four.rms << " peak " << four.peak << std::endl;
            check (one.finite && four.finite && one.rms > 0.02f && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f && four.tail < 1.0e-3f, "level of " + e.name);
        }
        check (count == (int) vintagePolySounds().size() && count >= 20, "every sound is in the library");
        {
            library.load (library.indexOf ("Ten Voice Choir", "Vintage Poly pads"), c);
            const auto from = juce::Time::getMillisecondCounterHiRes();
            render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 52, 55, 60, 64, 67, 71, 74 });
            std::cout << "vintage poly, ten notes: " << (juce::Time::getMillisecondCounterHiRes() - from) / 50.0 << "% of one core" << std::endl;
        }
        }

        if (section ("fm matrix"))
        {
        auto& fx = c.fmMatrix();
        c.use (fx);
        check (&c.instrument() == &fx && fx.info.isInstrument, "an instrument of its own");
        check (FmMatrixModule::depthOf (0.0f) == 0.0f && FmMatrixModule::ratioOf (2, 0.0f) == 1.0f && FmMatrixModule::ratioOf (3, 0.5f) == 3.0f && FmMatrixModule::ratioOf (0, 0.0f) == 0.25f,
               "ratios and depths");
        const Module::Settings pure { { "op1sustain", 1 }, { "op1touch", 0 }, { "touch", 0 } };
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (int key : { 24, 36, 48, 60, 76, 100 })
            {
                fx.apply (pure);
                const auto x = render (c, 1.0, 1.0, sr, 256, { key }).left;
                const auto right = partOf (x, hz (key), sr);
                check (right > 0.05 && partOf (x, hz (key) * 2.5, sr) < right * 0.01, "key " + juce::String (key) + " is in tune at " + juce::String (sr) + ": " + juce::String (right));
            }
        for (int wave = 1; wave < 8; ++wave)
        {
            fx.apply ({ { "op1sustain", 1 }, { "op1wave", (float) wave } });
            const auto x = render (c, 1.0, 1.0, 48000, 256, { 100 }).left;
            double worst = 0; for (double between = 1.37; between < 9.0; between += 1.0) if (hz (100) * between < 19000) worst = juce::jmax (worst, partOf (x, hz (100) * between, 48000));
            const auto loudest = juce::jmax (partOf (x, hz (100), 48000), partOf (x, 2 * hz (100), 48000)); // bumps start an octave up
            check (worst < loudest * 0.01, "wave " + juce::String (wave) + " has no whistles at the top: " + juce::String (worst, 6));
        }
        {
            const auto overtone = [&] (const Module::Settings& s)
            {
                fx.apply (s);
                const auto x = render (c, 1.0, 1.0, 48000, 256, { 57 }).left;
                return partOf (x, 2 * hz (57), 48000) / partOf (x, hz (57), 48000);
            };
            const auto plain = overtone ({ { "op1sustain", 1 } }), changed = overtone ({ { "op1sustain", 1 }, { "op2sustain", 1 }, { "mod12", 0.4f } }),
                       itself = overtone ({ { "op1sustain", 1 }, { "mod11", 0.6f } });
            check (plain < 0.01 && changed > 0.1 && itself > 0.1, "one operator changes another, or itself: " + juce::String (plain) + ", " + juce::String (changed) + ", " + juce::String (itself));
            fx.apply ({ { "op1sustain", 1 }, { "out1", 0 }, { "op2sustain", 1 }, { "op2coarse", 3 }, { "out2", 1 } });
            const auto x = render (c, 1.0, 1.0, 48000, 256, { 57 }).left;
            check (partOf (x, 2 * hz (57), 48000) > 10 * partOf (x, hz (57), 48000), "what is heard is chosen, at its own ratio");
            for (int key : { 40, 64 })
            {
                fx.apply ({ { "op1sustain", 1 }, { "op1fixed", 1 }, { "op1hz", 1000 } });
                const auto y = render (c, 1.0, 1.0, 48000, 256, { key }).left;
                check (partOf (y, 1000, 48000) > 0.05, "a fixed pitch stays, whatever the key");
            }
            // The wheel deepens all of it, through a route
            const auto withWheel = [&] (int value)
            {
                fx.apply ({ { "op1sustain", 1 }, { "op2sustain", 1 }, { "mod12", 0.25f }, { "route1from", 4 }, { "route1to", 7 }, { "route1amount", 100 } });
                const auto y = play ({ { 0.0, M::controllerEvent (1, 1, value) }, { 0.01, M::noteOn (1, 57, 0.8f) }, { 1.0, M::noteOff (1, 57) } }, 1.3);
                return partOf (y, 3 * hz (57), 48000) / partOf (y, hz (57), 48000);
            };
            check (withWheel (127) > 2.0 * withWheel (0), "routes move it: " + juce::String (withWheel (0)) + ", " + juce::String (withWheel (127)));
        }
        for (int mode : { 0, 1, 2 })
        {
            fx.apply ({ { "voices", (float) mode }, { "op2sustain", 1 }, { "mod12", 0.3f }, { "mod22", 0.3f } });
            const auto q = render (c, 0.5, 1.5);
            check (q.peak > 0.05f && q.tail == 0.0f, "stops when let go: " + juce::String (q.tail));
            const auto twelve = render (c, 1.0, 2.0, 48000, 256, { 40, 43, 47, 50, 53, 57, 60, 64, 67, 71, 74, 77 });
            check (twelve.finite && twelve.tail == 0.0f, "nothing hangs");
        }
        for (int k = 0; k < 60; ++k)
        {
            for (auto* p : fx.params()) p->set (k < 2 ? (float) k : rnd.nextFloat());
            for (int n = 1; n <= 6; ++n) { fx.param ("op" + juce::String (n) + "release").set (0.1f); fx.param ("op" + juce::String (n) + "attack").set (0.1f); }
            fx.param ("volume").reset(); // six operators at full over four notes are loud by design; this is about staying stable
            const double rates[] { 44100, 48000, 192000 };
            const auto q = render (c, 0.25, 0.8, rates[k % 3], 64, { 20 + k, 50 + k, 60, 64 }, [&] (int) { if (rnd.nextInt (6) == 0) fx.params()[(size_t) rnd.nextInt ((int) fx.params().size())]->set (rnd.nextFloat()); });
            check (q.finite && q.peak < 9.0f, "stable however it is set: " + juce::String (q.peak));
        }
        count = 0;
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.fmMatrix < 0) continue;
            ++count;
            check (e.instrument == PatchLibrary::fmMatrixName && library.load (i, c) && &c.instrument() == &fx, "loads " + e.name);
            for (const auto& [id, value] : fmMatrixSounds()[(size_t) e.fmMatrix].settings) check (std::abs (fx.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.01f, e.name + " sets " + id + ": " + juce::String (fx.param (id).natural()));
            const auto isChords = fx.param ("voices").choiceIndex() == 0;
            const auto one = render (c, 2.0, 7.0, 48000, 256, { isChords ? 60 : 45 }), four = render (c, 2.0, 7.0);
            std::cout << e.category << ": " << e.name << ": one note rms " << one.rms << " peak " << one.peak << ", chord rms " << four.rms << " peak " << four.peak << std::endl;
            check (one.finite && four.finite && one.rms > 0.02f && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f && four.tail < 1.0e-3f, "level of " + e.name);
        }
        check (count == (int) fmMatrixSounds().size() && count >= 24, "every sound is in the library");
        {
            library.load (library.indexOf ("Tine Piano", "FM Matrix keys"), c);
            const auto from = juce::Time::getMillisecondCounterHiRes();
            render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 52, 55, 60, 64, 67 });
            std::cout << "fm matrix, eight notes of four operators: " << (juce::Time::getMillisecondCounterHiRes() - from) / 50.0 << "% of one core" << std::endl;
        }
        }

        if (section ("grand poly"))
        {
        auto& gp = c.grandPoly();
        c.use (gp);
        check (&c.instrument() == &gp && gp.info.isInstrument, "an instrument of its own");
        {
            // The filters' envelope: from its start to the attack level, down to nothing, and back to the start when let go
            GrandPolyModule::Sweep w;
            w.start = 0.2f; w.peak = 1.0f; w.rise = 0.1f; w.fall = 0.5f; w.back = 0.5f;
            w.strike();
            const auto first = w.next (true);
            auto top = first;
            for (int k = 0; k < 12; ++k) top = juce::jmax (top, w.next (true));
            for (int k = 0; k < 40; ++k) w.next (true);
            const auto fallen = w.next (true);
            for (int k = 0; k < 40; ++k) w.next (false);
            check (std::abs (first - 0.3f) < 1.0e-4f && top == 1.0f && fallen < 1.0e-6f && std::abs (w.next (false) - 0.2f) < 1.0e-4f,
                   "the filter envelope: " + juce::String (first) + " " + juce::String (top) + " " + juce::String (fallen) + " " + juce::String (w.level));
            w.start = 0.9f; w.peak = 0.1f; w.fall = 0.0f; w.strike();
            for (int k = 0; k < 12; ++k) w.next (true);
            check (w.level == 0.1f, "and falls to its attack level when that is lower: " + juce::String (w.level));
        }
        const Module::Settings plainOne { { "twoLevel", 0 }, { "oneLow", 18000 }, { "oneLowRes", 0 }, { "onePeak", 0 }, { "drift", 0 }, { "oneTouchBright", 0 }, { "oneTouchLevel", 0 },
                                          { "pressBright", 0 }, { "pressVibrato", 0 }, { "wheelVibrato", 0 } };
        const auto sines = [&] (Module::Settings more)
        {
            Module::Settings all { { "oneSaw", 0 }, { "oneSine", 1 }, { "twoSaw", 0 }, { "twoSine", 1 }, { "twoLevel", 0 }, { "oneLow", 18000 }, { "twoLow", 18000 },
                                   { "onePeak", 0 }, { "twoPeak", 0 }, { "drift", 0 }, { "oneTouchBright", 0 }, { "twoTouchBright", 0 }, { "pressBright", 0 },
                                   { "pressVibrato", 0 }, { "wheelVibrato", 0 } };
            all.insert (all.end(), more.begin(), more.end());
            gp.apply (all);
        };
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (int key : { 24, 36, 48, 60, 76 })
            {
                gp.apply (plainOne);
                const auto x = render (c, 1.0, 1.0, sr, 256, { key }).left;
                const auto right = partOf (x, hz (key), sr);
                check (right > 0.05 && partOf (x, hz (key) * 1.5, sr) < right * 0.05, "key " + juce::String (key) + " is in tune at " + juce::String (sr) + ": " + juce::String (right));
                double worst = 0; for (double between = 1.37; between < 9.0; between += 1.0) if (hz (key) * between < 0.4 * sr && hz (key) > 200) worst = juce::jmax (worst, partOf (x, hz (key) * between, sr));
                check (worst < right * 0.01, "no whistles at key " + juce::String (key) + ": " + juce::String (worst / right, 6));
            }
        {
            // Layer II sounds with layer I, a fifth up here
            sines ({ { "twoLevel", 0.8f }, { "twoTune", 7 } });
            auto x = render (c, 1.0, 1.0, 48000, 256, { 48 }).left;
            const auto one = partOf (x, hz (48), 48000), two = partOf (x, hz (55), 48000);
            sines ({ { "twoTune", 7 } });
            x = render (c, 1.0, 1.0, 48000, 256, { 48 }).left;
            check (one > 0.03 && two > 0.03 && partOf (x, hz (55), 48000) < 0.01 * two, "two layers: " + juce::String (one) + ", " + juce::String (two));

            // The high-pass filter takes the low notes away
            sines ({});
            const auto open = partOf (render (c, 1.0, 1.0, 48000, 256, { 48 }).left, hz (48), 48000);
            sines ({ { "oneHigh", 2000 } });
            const auto cut = partOf (render (c, 1.0, 1.0, 48000, 256, { 48 }).left, hz (48), 48000);
            check (cut < 0.05 * open, "high-pass: " + juce::String (cut / open));

            // The filter envelope opens the low-pass, then closes it again
            gp.apply ({ { "twoLevel", 0 }, { "oneLow", 200 }, { "oneStart", 0 }, { "onePeak", 1 }, { "oneAttack", 1 }, { "oneDecay", 150 }, { "drift", 0 } });
            x = render (c, 1.5, 1.5, 48000, 256, { 45 }).left;
            check (partOf (x, hz (45) * 10, 48000, 0.0) > 3 * partOf (x, hz (45) * 10, 48000, 1.0), "the filter envelope sweeps: " + juce::String (partOf (x, hz (45) * 10, 48000, 0.0))
                   + ", " + juce::String (partOf (x, hz (45) * 10, 48000, 1.0)));
        }
        {
            // Struck harder: brighter and louder
            gp.apply ({ { "twoLevel", 0 }, { "onePeak", 0 }, { "oneLow", 800 }, { "oneTouchBright", 1 }, { "oneTouchLevel", 0 }, { "drift", 0 } });
            const auto brightness = [&] (int strength)
            {
                const auto x = play ({ { 0.0, M::noteOn (1, 45, (juce::uint8) strength) } }, 1.0);
                return partOf (x, hz (45) * 8, 48000) / partOf (x, hz (45), 48000);
            };
            const auto soft = brightness (30), hard = brightness (127);
            check (hard > 3 * soft, "harder is brighter: " + juce::String (soft) + ", " + juce::String (hard));
            gp.apply ({ { "twoLevel", 0 }, { "oneTouchBright", 0 }, { "oneTouchLevel", 0.8f } });
            const auto quiet = rmsOf (play ({ { 0.0, M::noteOn (1, 45, (juce::uint8) 30) } }, 1.0), 0.3, 1.0);
            const auto loud = rmsOf (play ({ { 0.0, M::noteOn (1, 45, (juce::uint8) 127) } }, 1.0), 0.3, 1.0);
            check (loud > 2 * quiet, "and louder: " + juce::String (loud / quiet));

            // Pressing into the key brightens it, from the whole keyboard, from that key alone or from the wheel standing in
            const Module::Settings pressed { { "twoLevel", 0 }, { "onePeak", 0 }, { "oneLow", 400 }, { "oneTouchBright", 0 }, { "pressBright", 1 }, { "pressVibrato", 0 }, { "drift", 0 } };
            const auto after = [&] (M message)
            {
                const auto x = play ({ { 0.0, M::noteOn (1, 45, (juce::uint8) 100) }, { 0.2, message } }, 1.0);
                return partOf (x, hz (45) * 8, 48000, 0.5) / partOf (x, hz (45), 48000, 0.5);
            };
            gp.apply (pressed);
            const auto none = after (M::aftertouchChange (1, 60, 127)), all = after (M::channelPressureChange (1, 127)), one = after (M::aftertouchChange (1, 45, 127));
            const auto wheelAlone = after (M::controllerEvent (1, 1, 127));
            auto byWheel = pressed; byWheel.push_back ({ "wheelPressure", 1 });
            gp.apply (byWheel);
            const auto wheelAsPressure = after (M::controllerEvent (1, 1, 127));
            check (all > 3 * none && one > 3 * none && wheelAsPressure > 3 * wheelAlone, "pressure brightens: " + juce::String (none) + ", " + juce::String (all) + ", "
                   + juce::String (one) + ", wheel " + juce::String (wheelAlone) + " or " + juce::String (wheelAsPressure));

            // It can swell and bend it too
            sines ({ { "pressLevel", 1 } });
            const auto unpressed = rmsOf (play ({ { 0.0, M::noteOn (1, 57, (juce::uint8) 100) } }, 1.0), 0.5, 1.0);
            const auto swelled = rmsOf (play ({ { 0.0, M::noteOn (1, 57, (juce::uint8) 100) }, { 0.1, M::channelPressureChange (1, 127) } }, 1.0), 0.5, 1.0);
            check (swelled > 3 * unpressed, "pressure swells: " + juce::String (swelled / unpressed));
            sines ({ { "pressPitch", 2 } });
            const auto x = play ({ { 0.0, M::noteOn (1, 57, (juce::uint8) 100) }, { 0.1, M::channelPressureChange (1, 127) } }, 1.0);
            check (partOf (x, hz (59), 48000, 0.5) > 10 * partOf (x, hz (57), 48000, 0.5), "and bends it up");
        }
        {
            // The ribbon bends every note, as far as its range, and springs back; the pitch wheel too
            sines ({});
            gp.param ("ribbon").set (1.0f);
            auto x = render (c, 1.0, 1.0, 48000, 256, { 57 }).left;
            check (partOf (x, hz (69), 48000) > 10 * partOf (x, hz (57), 48000), "the ribbon bends up an octave");
            sines ({ { "ribbonRange", 5 } });
            gp.param ("ribbon").set (0.0f);
            x = render (c, 1.0, 1.0, 48000, 256, { 57 }).left;
            check (partOf (x, hz (52), 48000) > 10 * partOf (x, hz (57), 48000), "or down as far as it is set");
            sines ({ { "bendRange", 12 } });
            x = play ({ { 0.0, M::noteOn (1, 57, (juce::uint8) 100) }, { 0.1, M::pitchWheel (1, 16383) } }, 1.0);
            check (partOf (x, hz (69), 48000, 0.5) > 10 * partOf (x, hz (57), 48000, 0.5), "and the pitch wheel");
        }
        {
            // The ring modulator: a sine times a sine is their sum and their difference
            sines ({ { "ringDepth", 1 }, { "ringKeys", 1 }, { "ringSpeed", 261.63f * 1.5f } });
            auto x = render (c, 1.0, 1.0, 48000, 256, { 57 }).left;
            check (partOf (x, 550, 48000) > 0.02 && partOf (x, 110, 48000) > 0.02 && partOf (x, 220, 48000) < 0.05 * partOf (x, 550, 48000), "ring modulation follows the keys: "
                   + juce::String (partOf (x, 550, 48000)) + ", " + juce::String (partOf (x, 220, 48000)));
            sines ({ { "ringDepth", 1 }, { "ringSpeed", 100 } });
            x = render (c, 1.0, 1.0, 48000, 256, { 57 }).left;
            check (partOf (x, 320, 48000) > 0.02 && partOf (x, 120, 48000) > 0.02 && partOf (x, 220, 48000) < 0.05 * partOf (x, 320, 48000), "or is set in hertz");
            sines ({ { "ringDepth", 1 }, { "ringSpeed", 100 }, { "ringDecay", 300 } });
            x = render (c, 1.5, 1.5, 48000, 256, { 57 }).left;
            check (partOf (x, 320, 48000, 1.0) < 0.1 * partOf (x, 320, 48000, 0.0) && partOf (x, 220, 48000, 1.0) > 1.5 * partOf (x, 220, 48000, 0.0),
                   "and its envelope fades it: " + juce::String (partOf (x, 320, 48000, 0.0)) + " to " + juce::String (partOf (x, 320, 48000, 1.0)));
        }
        {
            // Nine keys at once: eight voices let the first go
            const auto first = [&] (std::vector<int> keys)
            {
                sines ({});
                const auto x = render (c, 1.0, 1.0, 48000, 256, keys).left;
                return partOf (x, hz (45), 48000) / partOf (x, hz (keys.back()), 48000);
            };
            const auto eight = first ({ 45, 47, 49, 51, 53, 55, 58, 60 }), nine = first ({ 45, 47, 49, 51, 53, 55, 58, 60, 62 });
            check (eight > 0.3 && nine < 0.1, "eight voices: " + juce::String (eight) + ", " + juce::String (nine));
        }
        {
            gp.apply ({});
            const auto q = render (c, 0.5, 2.0);
            check (q.peak > 0.05f && q.tail == 0.0f, "stops when let go: " + juce::String (q.tail));
            const auto twelve = render (c, 1.0, 3.0, 48000, 256, { 40, 43, 47, 50, 53, 57, 60, 64, 67, 71, 74, 77 });
            check (twelve.finite && twelve.tail == 0.0f, "nothing hangs");
        }
        for (int k = 0; k < 60; ++k)
        {
            for (auto* p : gp.params()) p->set (k < 2 ? (float) k : rnd.nextFloat());
            for (auto* id : { "oneLoudRelease", "oneLoudAttack", "twoLoudRelease", "twoLoudAttack" }) gp.param (id).set (0.1f);
            const double rates[] { 44100, 48000, 192000 };
            const auto q = render (c, 0.25, 0.8, rates[k % 3], 64, { 20 + k, 50 + k, 60, 64 }, [&] (int) { if (rnd.nextInt (6) == 0) gp.params()[(size_t) rnd.nextInt ((int) gp.params().size())]->set (rnd.nextFloat()); });
            check (q.finite && q.peak < 9.0f, "stable however it is set: " + juce::String (q.peak));
        }
        count = 0;
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.grand < 0) continue;
            ++count;
            check (e.instrument == PatchLibrary::grandName && library.load (i, c) && &c.instrument() == &gp, "loads " + e.name);
            for (const auto& [id, value] : grandPolySounds()[(size_t) e.grand].settings) check (std::abs (gp.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.01f, e.name + " sets " + id + ": " + juce::String (gp.param (id).natural()));
            const auto one = render (c, 2.0, 8.0, 48000, 256, { 60 }), four = render (c, 2.0, 8.0);
            std::cout << e.category << ": " << e.name << ": one note rms " << one.rms << " peak " << one.peak << ", chord rms " << four.rms << " peak " << four.peak << std::endl;
            check (one.finite && four.finite && one.rms > 0.02f && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f && four.tail < 1.0e-3f, "level of " + e.name);
        }
        check (count == (int) grandPolySounds().size() && count >= 24, "every sound is in the library");
        {
            library.load (library.indexOf ("Grand Strings", "Grand Poly pads"), c);
            const auto from = juce::Time::getMillisecondCounterHiRes();
            render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 52, 55, 60, 64, 67 });
            std::cout << "grand poly, eight notes of two layers: " << (juce::Time::getMillisecondCounterHiRes() - from) / 50.0 << "% of one core" << std::endl;
        }
        }

        if (section ("morph lead"))
        {
        auto& ml = c.morphLead();
        c.use (ml);
        check (&c.instrument() == &ml && ml.info.isInstrument, "an instrument of its own");
        const auto lead = [&] (Module::Settings more)
        {
            Module::Settings all { { "mix", 0 }, { "fine2", 0 }, { "filterType", 0 }, { "cutoff", 18000 }, { "resonance", 0 }, { "filterEnv", 0 }, { "keyTrack", 0 },
                                   { "loudTouch", 0 }, { "filterTouch", 0 }, { "vibrato", 0 } };
            all.insert (all.end(), more.begin(), more.end());
            ml.apply (all);
        };
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (int key : { 24, 36, 48, 60, 76 })
            {
                lead ({});
                const auto x = render (c, 1.0, 1.0, sr, 256, { key }).left;
                const auto right = partOf (x, hz (key), sr);
                check (right > 0.05 && partOf (x, hz (key) * 1.5, sr) < right * 0.05, "key " + juce::String (key) + " is in tune at " + juce::String (sr) + ": " + juce::String (right));
                double worst = 0; for (double between = 1.37; between < 9.0; between += 1.0) if (hz (key) * between < 0.4 * sr && hz (key) > 200) worst = juce::jmax (worst, partOf (x, hz (key) * between, sr));
                check (worst < right * 0.01, "no whistles at key " + juce::String (key) + ": " + juce::String (worst / right, 6));
            }
        {
            // Oscillator 2, 17 semitones up and synced, comes round with 1, without whistles
            const auto synced = [&] (bool on)
            {
                lead ({ { "mix", 1 }, { "semi2", 17 }, { "sync", on ? 1.0f : 0.0f } });
                return render (c, 1.0, 1.0, 48000, 256, { 45 }).left;
            };
            const auto with = synced (true), without = synced (false);
            const auto right = partOf (with, hz (45), 48000);
            check (right > 0.004 && partOf (without, hz (45), 48000) < 0.1 * right, "sync makes 2 come round with 1: " + juce::String (right));
            double worst = 0; for (double between = 1.37; between < 40.0; between += 1.0) worst = juce::jmax (worst, partOf (with, hz (45) * between, 48000));
            check (worst < right * 0.02, "and without whistles: " + juce::String (worst / right, 6));

            // FM: a sine bent by a sine grows overtones
            const auto bentBy = [&] (float amount)
            {
                lead ({ { "wave1", 3 }, { "wave2", 3 }, { "mix", 1 }, { "fm", amount } });
                const auto x = render (c, 1.0, 1.0, 48000, 256, { 57 }).left;
                return partOf (x, hz (57) * 2, 48000) / partOf (x, hz (57), 48000);
            };
            const auto plainSine = bentBy (0.0f), bent = bentBy (0.6f);
            check (plainSine < 0.01 && bent > 0.1, "FM: " + juce::String (plainSine) + ", " + juce::String (bent));

            // The kinds of filter: high-pass takes the low notes away, the notch one pitch
            lead ({ { "wave1", 3 } });
            const auto open = partOf (render (c, 1.0, 1.0, 48000, 256, { 48 }).left, hz (48), 48000);
            lead ({ { "wave1", 3 }, { "filterType", 2 }, { "cutoff", 2000 } });
            const auto highPassed = partOf (render (c, 1.0, 1.0, 48000, 256, { 48 }).left, hz (48), 48000);
            lead ({ { "wave1", 3 }, { "filterType", 4 }, { "cutoff", (float) hz (48) } });
            const auto notched = partOf (render (c, 1.0, 1.0, 48000, 256, { 48 }).left, hz (48), 48000);
            lead ({ { "wave1", 3 }, { "filterType", 3 }, { "cutoff", (float) hz (48) } });
            const auto banded = partOf (render (c, 1.0, 1.0, 48000, 256, { 48 }).left, hz (48), 48000);
            check (highPassed < 0.05 * open && notched < 0.1 * open && banded > 0.5 * open, "filters: " + juce::String (highPassed / open) + ", " + juce::String (notched / open)
                   + ", " + juce::String (banded / open));
        }
        {
            // The morph moves the cutoff from the wheel, from how hard a key is struck, or from pressure
            const Module::Settings dark { { "cutoff", 250 }, { "morphCutoff", 100 }, { "loudTouch", 0 }, { "filterTouch", 0 }, { "filterEnv", 0 }, { "vibrato", 0 } };
            const auto brightness = [&] (std::vector<Event> events)
            {
                const auto x = play (events, 1.0);
                return partOf (x, hz (45) * 8, 48000, 0.5) / partOf (x, hz (45), 48000, 0.5);
            };
            ml.apply (dark);
            const auto still = brightness ({ { 0.0, M::noteOn (1, 45, (juce::uint8) 127) } });
            const auto wheeled = brightness ({ { 0.0, M::noteOn (1, 45, (juce::uint8) 127) }, { 0.1, M::controllerEvent (1, 1, 127) } });
            auto touched = dark; touched.push_back ({ "morphFrom", 1 });
            ml.apply (touched);
            const auto soft = brightness ({ { 0.0, M::noteOn (1, 45, (juce::uint8) 10) } }), hard = brightness ({ { 0.0, M::noteOn (1, 45, (juce::uint8) 127) } });
            auto pressed = dark; pressed.push_back ({ "morphFrom", 2 });
            ml.apply (pressed);
            const auto squeezed = brightness ({ { 0.0, M::noteOn (1, 45, (juce::uint8) 100) }, { 0.1, M::channelPressureChange (1, 127) } });
            check (wheeled > 3 * still && hard > 3 * soft && squeezed > 3 * still, "the morph: " + juce::String (still) + ", wheel " + juce::String (wheeled) + ", touch "
                   + juce::String (soft) + " to " + juce::String (hard) + ", pressure " + juce::String (squeezed));

            // One note: a new key starts the envelopes again; legato only moves the pitch
            const auto restruck = [&] (int playing)
            {
                ml.apply ({ { "mode", (float) playing }, { "cutoff", 200 }, { "filterEnv", 100 }, { "filterDecay", 80 }, { "filterSustain", 0 }, { "vibrato", 0 } });
                const auto x = play ({ { 0.0, M::noteOn (1, 45, (juce::uint8) 100) }, { 0.5, M::noteOn (1, 52, (juce::uint8) 100) } }, 1.0);
                return partOf (x, hz (52) * 8, 48000, 0.5);
            };
            const auto again = restruck (1), smooth = restruck (2);
            check (again > 3 * smooth, "one note starts again, legato slides on: " + juce::String (again) + ", " + juce::String (smooth));
        }
        {
            // Unison takes three voices for a key: five keys are more than twelve voices hold
            const auto first = [&] (bool together)
            {
                lead ({ { "wave1", 3 }, { "unison", together ? 1.0f : 0.0f }, { "unisonDetune", 0 } });
                const auto x = render (c, 1.0, 1.0, 48000, 256, { 45, 49, 53, 58, 62 }).left;
                return partOf (x, hz (45), 48000) / partOf (x, hz (62), 48000);
            };
            const auto apart = first (false), together = first (true);
            check (apart > 0.3 && together < 0.1, "unison: " + juce::String (apart) + ", " + juce::String (together));
        }
        for (int playing : { 0, 1, 2 })
            for (bool together : { false, true })
            {
                ml.apply ({ { "mode", (float) playing }, { "unison", together ? 1.0f : 0.0f } });
                const auto q = render (c, 0.5, 1.5);
                check (q.peak > 0.05f && q.tail == 0.0f, "stops when let go: " + juce::String (q.tail));
                const auto twelve = render (c, 1.0, 2.0, 48000, 256, { 40, 43, 47, 50, 53, 57, 60, 64, 67, 71, 74, 77 });
                check (twelve.finite && twelve.tail == 0.0f, "nothing hangs");
            }
        for (int k = 0; k < 60; ++k)
        {
            for (auto* p : ml.params()) p->set (k < 2 ? (float) k : rnd.nextFloat());
            for (auto* id : { "loudRelease", "loudAttack" }) ml.param (id).set (0.1f);
            const double rates[] { 44100, 48000, 192000 };
            const auto q = render (c, 0.25, 0.8, rates[k % 3], 64, { 20 + k, 50 + k, 60, 64 }, [&] (int) { if (rnd.nextInt (6) == 0) ml.params()[(size_t) rnd.nextInt ((int) ml.params().size())]->set (rnd.nextFloat()); });
            check (q.finite && q.peak < 9.0f, "stable however it is set: " + juce::String (q.peak));
        }
        count = 0;
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.morph < 0) continue;
            ++count;
            check (e.instrument == PatchLibrary::morphName && library.load (i, c) && &c.instrument() == &ml, "loads " + e.name);
            for (const auto& [id, value] : morphLeadSounds()[(size_t) e.morph].settings) check (std::abs (ml.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.01f, e.name + " sets " + id + ": " + juce::String (ml.param (id).natural()));
            const auto isChords = ml.param ("mode").choiceIndex() == 0;
            const auto one = render (c, 2.0, 6.0, 48000, 256, { isChords ? 60 : 45 }), four = render (c, 2.0, 6.0);
            std::cout << e.category << ": " << e.name << ": one note rms " << one.rms << " peak " << one.peak << ", chord rms " << four.rms << " peak " << four.peak << std::endl;
            check (one.finite && four.finite && one.rms > 0.02f && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f && four.tail < 1.0e-3f, "level of " + e.name);
        }
        check (count == (int) morphLeadSounds().size() && count >= 20, "every sound is in the library");
        {
            library.load (library.indexOf ("Morph Pad", "Morph Lead pads"), c);
            const auto from = juce::Time::getMillisecondCounterHiRes();
            render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 52, 55, 60, 64, 67, 71, 74, 77, 79 });
            std::cout << "morph lead, twelve notes: " << (juce::Time::getMillisecondCounterHiRes() - from) / 50.0 << "% of one core" << std::endl;
        }
        }

        if (section ("hyper synth"))
        {
        auto& hs = c.hyperSynth();
        c.use (hs);
        check (&c.instrument() == &hs && hs.info.isInstrument, "an instrument of its own");
        const auto hyper = [&] (Module::Settings more)
        {
            Module::Settings all { { "osc1Model", 0 }, { "osc1Shape", 0 }, { "osc2Level", 0 }, { "cutoff1", 18000 }, { "res1", 0 }, { "filterEnv", 0 }, { "keyTrack", 0 },
                                   { "loudTouch", 0 }, { "filterTouch", 0 }, { "route1Amount", 0 } };
            all.insert (all.end(), more.begin(), more.end());
            hs.apply (all);
        };
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (int key : { 24, 36, 48, 60, 76 })
            {
                hyper ({});
                const auto x = render (c, 1.0, 1.0, sr, 256, { key }).left;
                const auto right = partOf (x, hz (key), sr);
                check (right > 0.03 && partOf (x, hz (key) * 1.5, sr) < right * 0.05, "key " + juce::String (key) + " is in tune at " + juce::String (sr) + ": " + juce::String (right));
                double worst = 0; for (double between = 1.37; between < 9.0; between += 1.0) if (hz (key) * between < 0.4 * sr && hz (key) > 200) worst = juce::jmax (worst, partOf (x, hz (key) * between, sr));
                check (worst < right * 0.01, "no whistles at key " + juce::String (key) + ": " + juce::String (worst / right, 6));
            }
        {
            // The HyperSaw: in tune, however far apart its saws
            hyper ({ { "osc1Model", 1 }, { "osc1Shape", 0.4f } });
            const auto heard = pitchOf (render (c, 1.0, 1.0, 48000, 256, { 57 }).left, 48000);
            check (std::abs (heard / hz (57) - 1.0) < 0.02, "the HyperSaw is in tune: " + juce::String (heard));

            // A wavetable sounds different from one end to the other; grains keep their resonance where it is set
            const auto bright = [&] (Module::Settings more)
            {
                hyper (more);
                const auto x = render (c, 1.0, 1.0, 48000, 256, { 45 }).left;
                return partOf (x, hz (45) * 4, 48000) / partOf (x, hz (45), 48000);
            };
            const auto start = bright ({ { "osc1Model", 2 }, { "osc1Shape", 0 } }), end = bright ({ { "osc1Model", 2 }, { "osc1Shape", 1 } });
            check (std::abs (std::log (start / end)) > std::log (2.0), "the wavetable sweeps: " + juce::String (start) + ", " + juce::String (end));
            const auto low = bright ({ { "osc1Model", 3 }, { "osc1Formant", 0 } }), high = bright ({ { "osc1Model", 3 }, { "osc1Formant", 24 } });
            check (high > 3 * low, "grains sing higher: " + juce::String (low) + ", " + juce::String (high));
            hyper ({ { "osc1Model", 3 }, { "osc1Formant", 17 } });
            const auto x = render (c, 1.0, 1.0, 48000, 256, { 45 }).left;
            check (partOf (x, hz (45) * 1.5, 48000) < 0.05 * partOf (x, hz (45), 48000) + 0.05 * partOf (x, hz (45) * 6, 48000), "and stay on the note");
        }
        {
            // Two filters: in a row a low-pass and a high-pass leave nothing, side by side both; one for each oscillator
            const Module::Settings both { { "osc2Level", 0.8f }, { "osc2Model", 0 }, { "cutoff1", 300 }, { "type2", 1 }, { "cutoff2", 3000 } };
            auto inRow = both; inRow.push_back ({ "routing", 0 });
            hyper (inRow);
            const auto row = render (c, 1.0, 1.0, 48000, 256, { 45 }).rms;
            auto apart = both; apart.push_back ({ "routing", 1 });
            hyper (apart);
            const auto sideBySide = render (c, 1.0, 1.0, 48000, 256, { 45 }).rms;
            check (sideBySide > 4 * row, "filters in a row or side by side: " + juce::String (row) + ", " + juce::String (sideBySide));
            const auto twoAt = [&] (int routed)
            {
                hyper ({ { "osc2Level", 0.8f }, { "osc2Semi", 19 }, { "cutoff1", 60 }, { "type2", 0 }, { "cutoff2", 18000 }, { "routing", (float) routed } });
                return partOf (render (c, 1.0, 1.0, 48000, 256, { 45 }).left, hz (64), 48000);
            };
            const auto alone = twoAt (2), shared = twoAt (0);
            check (alone > 10 * shared, "one filter for each oscillator: " + juce::String (alone) + ", " + juce::String (shared));
        }
        {
            // Routes: the wheel opens the filters, the key moves the pitch
            const auto brightness = [&] (std::vector<Event> events)
            {
                hyper ({ { "cutoff1", 250 }, { "route1From", 6 }, { "route1To", 6 }, { "route1Amount", 100 } });
                const auto x = play (events, 1.0);
                return partOf (x, hz (45) * 8, 48000, 0.5) / partOf (x, hz (45), 48000, 0.5);
            };
            const auto still = brightness ({ { 0.0, M::noteOn (1, 45, (juce::uint8) 100) } });
            const auto wheeled = brightness ({ { 0.0, M::noteOn (1, 45, (juce::uint8) 100) }, { 0.1, M::controllerEvent (1, 1, 127) } });
            check (wheeled > 3 * still, "the wheel opens the filters: " + juce::String (still) + ", " + juce::String (wheeled));
            hyper ({ { "osc1Model", 2 }, { "route3From", 9 }, { "route3To", 0 }, { "route3Amount", 50 } });
            const auto x = render (c, 1.0, 1.0, 48000, 256, { 72 }).left;
            check (partOf (x, hz (78), 48000) > 5 * partOf (x, hz (72), 48000), "the key moves the pitch");
        }
        {
            // Four voices to a key: five keys are more than sixteen voices hold
            const auto first = [&] (int perKey)
            {
                hyper ({ { "osc1Model", 2 }, { "unison", (float) perKey }, { "unisonDetune", 0 } });
                const auto x = render (c, 1.0, 1.0, 48000, 256, { 45, 49, 53, 58, 62 }).left;
                return partOf (x, hz (45), 48000) / partOf (x, hz (62), 48000);
            };
            const auto alone = first (0), four = first (3);
            check (alone > 0.3 && four < 0.1, "unison: " + juce::String (alone) + ", " + juce::String (four));
        }
        {
            // The effects: echoes come back, the reverb rings on, chorus and phaser keep the level, and then all falls silent
            const auto after = [&] (Module::Settings more, double from, double to)
            {
                more.push_back ({ "loudRelease", 20 });
                hyper (more);
                return rmsOf (play ({ { 0.0, M::noteOn (1, 57, (juce::uint8) 100) }, { 0.1, M::noteOff (1, 57) } }, 1.5), from, to);
            };
            const auto dry = after ({}, 0.35, 0.5), echoed = after ({ { "delayMix", 0.6f }, { "delayTime", 3 } }, 0.35, 0.5);
            check (echoed > 0.01 && dry < 0.001, "echoes come back: " + juce::String (dry) + ", " + juce::String (echoed));
            const auto ringing = after ({ { "reverbMix", 0.6f } }, 0.6, 1.0);
            check (ringing > 0.002 && ringing > 20 * after ({}, 0.6, 1.0), "the reverb rings on: " + juce::String (ringing));
            for (int kind : { 1, 2, 3 })
            {
                hyper ({ { "chorusMode", 0 } });
                const auto plain = render (c, 1.0, 1.0, 48000, 256, { 57 }).rms;
                hyper ({ { "chorusMode", (float) kind }, { "chorusMix", 0.5f } });
                const auto q = render (c, 1.0, 1.0, 48000, 256, { 57 });
                check (q.finite && q.rms > 0.5f * plain && q.rms < 1.5f * plain, juce::String (kind == 1 ? "chorus" : kind == 2 ? "phaser" : "flanger") + " keeps the level: " + juce::String (q.rms / plain));
            }
            hyper ({ { "delayMix", 0.6f }, { "delayFeedback", 0.8f }, { "reverbMix", 0.6f }, { "chorusMode", 1 }, { "drive", 0.5f }, { "eqHigh", 6 } });
            const auto q = render (c, 0.5, 25.0, 48000, 256, { 57 });
            check (q.finite && q.tail == 0.0f, "and all falls silent: " + juce::String (q.tail));
        }
        {
            // Sync: the second starts again with the first, so it is heard at the first one's pitch; FM brings partials that were not there
            const auto heard = [&] (float synced)
            {
                hyper ({ { "osc1Level", 0 }, { "osc2Model", 0 }, { "osc2Semi", 7 }, { "osc2Level", 0.8f }, { "sync", synced } });
                return pitchOf (render (c, 1.0, 1.0, 48000, 256, { 45 }).left, 48000);
            };
            const auto free = heard (0), synced = heard (1);
            check (std::abs (synced / hz (45) - 1.0) < 0.02 && std::abs (free / hz (52) - 1.0) < 0.02, "sync: " + juce::String (free) + ", " + juce::String (synced));
            const auto below = [&] (float amount)
            {
                hyper ({ { "osc1Level", 0 }, { "osc1Semi", 7 }, { "osc2Model", 0 }, { "osc2Level", 0.8f }, { "fm", amount } });
                const auto x = render (c, 1.0, 1.0, 48000, 256, { 45 }).left;
                return partOf (x, hz (33), 48000) / partOf (x, hz (45), 48000);
            };
            const auto plain = below (0), bent = below (0.6f);
            check (bent > 0.1 && bent > 10 * plain, "FM: " + juce::String (plain) + ", " + juce::String (bent));

            // The third oscillator, an octave above here
            const auto third = [&] (float wave)
            {
                hyper ({ { "osc1Level", 0 }, { "osc3Wave", wave }, { "osc3Semi", 12 }, { "osc3Level", 0.8f } });
                return partOf (render (c, 1.0, 1.0, 48000, 256, { 45 }).left, hz (57), 48000);
            };
            const auto none = third (0), sine = third (3);
            check (sine > 0.05 && none < 0.001, "the third oscillator: " + juce::String (none) + ", " + juce::String (sine));

            // The ladder with fewer stages lets more through above its cutoff
            const auto through = [&] (float type)
            {
                hyper ({ { "osc1Model", 0 }, { "type1", type }, { "cutoff1", 300 } });
                const auto x = render (c, 1.0, 1.0, 48000, 256, { 45 }).left;
                return partOf (x, hz (45) * 8, 48000) / partOf (x, hz (45), 48000);
            };
            const auto six = through (5), twelve = through (6), eighteen = through (7), full = through (0);
            check (six > 2 * twelve && twelve > 2 * eighteen && eighteen > 2 * full, "ladders: " + juce::String (six) + ", " + juce::String (twelve) + ", " + juce::String (eighteen) + ", " + juce::String (full));
        }
        {
            // The new kinds of oscillator play in tune; saturation of every kind keeps a level
            for (int model : { 4, 5, 6 })
            {
                hyper ({ { "osc1Model", (float) model }, { "osc1Shape", 0.3f } });
                const auto q = render (c, 1.0, 1.0, 48000, 256, { 45 });
                const auto heard = pitchOf (q.left, 48000);
                check (q.finite && q.rms > 0.02f && q.peak < 1.5f && std::abs (heard / hz (45) - 1.0) < 0.03, "kind " + juce::String (model) + " plays in tune: " + juce::String (heard) + ", rms " + juce::String (q.rms));
            }
            for (int kind = 0; kind < 6; ++kind)
            {
                hyper ({ { "osc1Model", 0 }, { "saturation", 0.6f }, { "satType", (float) kind } });
                const auto q = render (c, 1.0, 1.0, 48000, 256, { 45 });
                check (q.finite && q.rms > 0.02f && q.peak < 1.5f, "saturation " + juce::String (kind) + ": rms " + juce::String (q.rms) + " peak " + juce::String (q.peak));
            }
        }
        {
            // The sustain falls or rises while the key is held; envelope 3 moves what it is routed to
            const auto late = [&] (Module::Settings more)
            {
                more.push_back ({ "loudDecay", 50 });
                hyper (more);
                return rmsOf (play ({ { 0.0, M::noteOn (1, 57, (juce::uint8) 100) } }, 1.5), 1.0, 1.4);
            };
            const auto level = late ({ { "loudSustain", 0.5f } }), falling = late ({ { "loudSustain", 0.5f }, { "loudSlope", -100 } }), rising = late ({ { "loudSustain", 0.2f }, { "loudSlope", 100 } });
            check (falling < 0.1 * level && rising > 2.0 * late ({ { "loudSustain", 0.2f } }), "sustain slopes: " + juce::String (level) + ", " + juce::String (falling) + ", " + juce::String (rising));
            hyper ({ { "osc1Model", 0 }, { "cutoff1", 200 }, { "route1From", 10 }, { "route1To", 6 }, { "route1Amount", 100 }, { "env3Attack", 1 }, { "env3Decay", 600 }, { "env3Sustain", 0 } });
            const auto x = play ({ { 0.0, M::noteOn (1, 45, (juce::uint8) 100) } }, 1.3);
            const auto early = partOf (x, hz (45) * 8, 48000, 0.0) / partOf (x, hz (45), 48000, 0.0), after = partOf (x, hz (45) * 8, 48000, 1.0) / partOf (x, hz (45), 48000, 1.0);
            check (early > 5 * after, "envelope 3 closes the filter: " + juce::String (early) + ", " + juce::String (after));
        }
        {
            // Eight voices to a key: three keys are more than sixteen voices hold
            hyper ({ { "osc1Model", 2 }, { "unison", 7 }, { "unisonDetune", 0 } });
            const auto x = render (c, 1.0, 1.0, 48000, 256, { 45, 53, 62 }).left;
            check (partOf (x, hz (45), 48000) < 0.1 * partOf (x, hz (62), 48000), "eight to a key");
        }
        {
            // The EQ lifts and cuts where it is set, and drive keeps a level
            const auto band = [&] (Module::Settings more, double f)
            {
                more.push_back ({ "osc1Model", 0 });
                hyper (more);
                return partOf (render (c, 1.0, 1.0, 48000, 256, { 33 }).left, f, 48000);
            };
            const auto lowPlain = band ({}, hz (33)), lowUp = band ({ { "eqLow", 12 } }, hz (33));
            const auto highPlain = band ({}, hz (33) * 128), highDown = band ({ { "eqHigh", -12 } }, hz (33) * 128);
            check (lowUp > 2.5 * lowPlain && highDown < 0.4 * highPlain, "the EQ: " + juce::String (lowUp / lowPlain) + ", " + juce::String (highDown / highPlain));
            hyper ({});
            const auto plain = render (c, 1.0, 1.0, 48000, 256, { 57 }).rms;
            for (int kind = 0; kind < 3; ++kind)
            {
                hyper ({ { "drive", 0.7f }, { "driveType", (float) kind } });
                const auto q = render (c, 1.0, 1.0, 48000, 256, { 57 });
                check (q.finite && q.rms > 0.3f * plain && q.rms < 3.0f * plain && q.peak < 1.5f, "drive " + juce::String (kind) + " keeps a level: " + juce::String (q.rms / plain));
            }
        }
        {
            // A sound saved before the lists grew keeps its choices; one saved now keeps the new ones
            hs.apply ({ { "osc1Model", 2 }, { "type1", 4 }, { "unison", 3 }, { "chorusMode", 2 }, { "route1From", 9 }, { "route1To", 13 } });
            auto old = hs.saveState();
            old->removeAttribute ("hyperVersion");
            const std::pair<const char*, double> before[] { { "osc1Model", 2.0 / 3 }, { "type1", 1.0 }, { "unison", 1.0 }, { "chorusMode", 1.0 }, { "route1From", 1.0 }, { "route1To", 1.0 } };
            for (auto* e : old->getChildWithTagNameIterator ("Param"))
                for (const auto& [id, value] : before) if (e->getStringAttribute ("id") == id) e->setAttribute ("value", value);
            hs.apply ({});
            hs.loadState (*old);
            check (hs.param ("osc1Model").choiceIndex() == 2 && hs.param ("type1").choiceIndex() == 4 && hs.param ("unison").choiceIndex() == 3 && hs.param ("chorusMode").choiceIndex() == 2
                   && hs.param ("route1From").choiceIndex() == 9 && hs.param ("route1To").choiceIndex() == 13, "a sound saved before keeps its choices");
            hs.apply ({ { "osc1Model", 6 }, { "chorusMode", 3 }, { "unison", 7 } });
            const auto now = hs.saveState();
            hs.apply ({});
            hs.loadState (*now);
            check (hs.param ("osc1Model").choiceIndex() == 6 && hs.param ("chorusMode").choiceIndex() == 3 && hs.param ("unison").choiceIndex() == 7, "and one saved now keeps the new ones");
        }
        for (int playing : { 0, 1, 2 })
            for (int perKey : { 0, 3, 7 })
            {
                hs.apply ({ { "mode", (float) playing }, { "unison", (float) perKey } });
                const auto q = render (c, 0.5, 1.5);
                check (q.peak > 0.05f && q.tail == 0.0f, "stops when let go: " + juce::String (q.tail));
                const auto twelve = render (c, 1.0, 2.0, 48000, 256, { 40, 43, 47, 50, 53, 57, 60, 64, 67, 71, 74, 77 });
                check (twelve.finite && twelve.tail == 0.0f, "nothing hangs");
            }
        for (int k = 0; k < 60; ++k)
        {
            for (auto* p : hs.params()) p->set (k < 2 ? (float) k : rnd.nextFloat());
            for (auto* id : { "loudRelease", "loudAttack" }) hs.param (id).set (0.1f);
            const double rates[] { 44100, 48000, 192000 };
            const auto q = render (c, 0.25, 0.8, rates[k % 3], 64, { 20 + k, 50 + k, 60, 64 }, [&] (int) { if (rnd.nextInt (6) == 0) hs.params()[(size_t) rnd.nextInt ((int) hs.params().size())]->set (rnd.nextFloat()); });
            check (q.finite && q.peak < 9.0f, "stable however it is set: " + juce::String (q.peak));
        }
        count = 0;
        Chain fresh; // the LFOs never stop, and where the tests above left them changes how a sound ends
        auto& own = fresh.hyperSynth();
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.hyper < 0) continue;
            ++count;
            check (e.instrument == PatchLibrary::hyperName && library.load (i, fresh) && &fresh.instrument() == &own, "loads " + e.name);
            for (const auto& [id, value] : hyperSynthSounds()[(size_t) e.hyper].settings) check (std::abs (own.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.01f, e.name + " sets " + id + ": " + juce::String (own.param (id).natural()));
            const auto isChords = own.param ("mode").choiceIndex() == 0;
            const auto one = render (fresh, 2.0, 8.0, 48000, 256, { isChords ? 60 : 45 }), four = render (fresh, 2.0, 8.0);
            std::cout << e.category << ": " << e.name << ": one note rms " << one.rms << " peak " << one.peak << ", chord rms " << four.rms << " peak " << four.peak << std::endl;
            check (one.finite && four.finite && one.rms > 0.02f && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f && four.tail < 1.0e-3f, "level of " + e.name + ", and what is left at the end: " + juce::String (juce::jmax (one.tail, four.tail), 5));
        }
        check (count == (int) hyperSynthSounds().size() && count >= 20, "every sound is in the library");
        {
            library.load (library.indexOf ("Trance Pad", "Hyper Synth pads"), c);
            const auto from = juce::Time::getMillisecondCounterHiRes();
            render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 52, 55, 60, 64, 67 });
            std::cout << "hyper synth, eight notes of nine saws with effects: " << (juce::Time::getMillisecondCounterHiRes() - from) / 50.0 << "% of one core" << std::endl;
        }
        }

        if (section ("patch synth"))
        {
        auto& ps = c.patchSynth();
        c.use (ps);
        check (&c.instrument() == &ps && ps.info.isInstrument, "an instrument of its own");
        using PS = PatchSynthModule;
        const auto patch = [&] (Module::Settings more)
        {
            for (auto* p : ps.params()) p->reset();
            ps.apply (more);
        };
        {
            // Wired from the start: it plays, and says so
            patch ({});
            const auto q = render (c, 0.5, 1.5);
            check (q.peak > 0.05f && q.tail == 0.0f, "plays as it comes: " + juce::String (q.peak));
            check (ps.connections().joinIntoString ("\n").contains ("VCO 1 saw to the filter") && ps.connections().joinIntoString ("\n").contains ("ADSR to the amplifier"),
                   "says what goes where: " + ps.connections().joinIntoString (", "));
            patch ({ { "vcaFrom", PS::none } });
            check (render (c, 1.0, 1.0).peak < 1.0e-6f, "and nothing is heard with nothing in the amplifier");
            patch ({ { "vcaFrom", PS::none }, { "vcaInitial", 1 } });
            const auto open = render (c, 0.5, 1.5);
            check (open.peak > 0.05f && open.tail == 0.0f, "left open it plays, and still stops: " + juce::String (open.tail));
        }
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (int key : { 24, 48, 76 })
            {
                patch ({ { "mix2Amount", 0 }, { "cutoff", 18000 }, { "filterMod1Amount", 0 } });
                const auto x = render (c, 1.0, 1.0, sr, 256, { key }).left;
                const auto right = partOf (x, hz (key), sr);
                check (right > 0.02 && partOf (x, hz (key) * 1.5, sr) < right * 0.05, "key " + juce::String (key) + " is in tune at " + juce::String (sr) + ": " + juce::String (right));
                double worst = 0; for (double between = 1.37; between < 9.0; between += 1.0) if (hz (key) * between < 0.4 * sr && hz (key) > 200) worst = juce::jmax (worst, partOf (x, hz (key) * between, sr));
                check (worst < right * 0.01, "no whistles at key " + juce::String (key) + ": " + juce::String (worst / right, 6));
            }
        {
            // An input switched to an oscillator: VCO 2 an octave down, into VCO 1's pitch, makes sidebands
            const auto side = [&] (float amount)
            {
                patch ({ { "mix1From", PS::vco1Saw }, { "mix2Amount", 0 }, { "cutoff", 18000 }, { "filterMod1Amount", 0 }, { "vco2Semi", -12 }, { "vco2Keys", 1 },
                         { "vco1Fm1From", PS::vco2Sine }, { "vco1Fm1Amount", amount } });
                const auto x = render (c, 1.0, 1.0, 48000, 256, { 57 }).left;
                return partOf (x, hz (57) * 1.5, 48000) / partOf (x, hz (57), 48000);
            };
            const auto plain = side (0), swept = side (40);
            check (swept > 10 * plain + 0.05, "an oscillator into another's pitch: " + juce::String (plain) + ", " + juce::String (swept));

            // A slow oscillator into the pitch: vibrato that keeps the note
            patch ({ { "mix2Amount", 0 }, { "cutoff", 18000 }, { "filterMod1Amount", 0 }, { "vco3Low", 1 }, { "vco3Keys", 0 }, { "vco1Fm1From", PS::vco3Saw }, { "vco1Fm1Amount", 10 } });
            const auto heard = pitchOf (render (c, 1.0, 1.0, 48000, 256, { 57 }).left, 48000);
            check (std::abs (heard / hz (57) - 1.0) < 0.03, "slow, it sweeps around the note: " + juce::String (heard));
        }
        {
            // The ring modulator gives sum and difference, not the inputs
            patch ({ { "mix1Amount", 0 }, { "mix2Amount", 0 }, { "mix5Amount", 1 }, { "ringA", PS::vco2Sine }, { "ringB", PS::vco2Sine }, { "cutoff", 18000 }, { "filterMod1Amount", 0 } });
            const auto x = render (c, 1.0, 1.0, 48000, 256, { 57 }).left;
            check (partOf (x, hz (57) * 2, 48000) > 10 * partOf (x, hz (57), 48000), "the ring modulator squares a sine: an octave up");
        }
        {
            // Sample and hold: stepped noise into the pitch makes the pitch jump; by the keys, it holds still
            const auto spread = [&] (int clock)
            {
                patch ({ { "mix2Amount", 0 }, { "cutoff", 18000 }, { "filterMod1Amount", 0 }, { "vco1Fm2From", PS::sampleHold }, { "vco1Fm2Amount", 40 }, { "shRate", 2 }, { "shClock", (float) clock } });
                const auto x = render (c, 4.0, 4.0, 48000, 256, { 57 }).left;
                std::vector<double> heard; // the strongest pitch near the key, in quarter semitones, in each fifth of a second
                for (int part = 1; part < 19; ++part)
                {
                    double best = 0, at = hz (57); // partOf listens to 8192 samples from where it is told
                    for (int q = -40; q <= 40; ++q)
                        if (const auto f = hz (57) * std::exp2 (q / 48.0), p = partOf (x, f, 48000, part * 0.2); p > best) { best = p; at = f; }
                    heard.push_back (at);
                }
                return std::log2 (*std::max_element (heard.begin(), heard.end()) / *std::min_element (heard.begin(), heard.end())) * 12.0;
            };
            const auto running = spread (0), byKey = spread (1);
            check (running > 1.0 && byKey < 0.3, "sample and hold steps on its clock, or holds for the key: " + juce::String (running) + ", " + juce::String (byKey));
            // The lag slurs it: no step left
            patch ({ { "mix2Amount", 0 }, { "filterMod1Amount", 0 }, { "lagFrom", PS::vco3Pulse }, { "vco3Low", 1 }, { "vco3Keys", 0 }, { "lagTime", 3000 }, { "filterMod2From", PS::lagOut }, { "filterMod2Amount", 100 } });
            const auto q = render (c, 1.0, 1.0);
            check (q.finite && q.peak > 0.01f, "the lag feeds the filter");
        }
        for (int playing : { 0, 1, 2 })
        {
            patch ({ { "mode", (float) playing } });
            const auto q = render (c, 0.5, 1.5);
            check (q.peak > 0.05f && q.tail == 0.0f, "stops when let go: " + juce::String (q.tail));
            const auto twelve = render (c, 1.0, 2.0, 48000, 256, { 40, 43, 47, 50, 53, 57, 60, 64, 67, 71, 74, 77 });
            check (twelve.finite && twelve.tail == 0.0f, "nothing hangs");
        }
        for (int k = 0; k < 80; ++k)
        {
            for (auto* p : ps.params()) p->set (k < 2 ? (float) k : rnd.nextFloat());
            for (auto* id : { "adsrRelease", "adsrAttack", "arRelease", "arAttack" }) ps.param (id).set (0.1f);
            const double rates[] { 44100, 48000, 192000 };
            const auto q = render (c, 0.25, 0.8, rates[k % 3], 64, { 20 + k % 60, 50 + k % 40, 60, 64 }, [&] (int) { if (rnd.nextInt (6) == 0) ps.params()[(size_t) rnd.nextInt ((int) ps.params().size())]->set (rnd.nextFloat()); });
            check (q.finite && q.peak < 9.0f, "stable however it is patched: " + juce::String (q.peak));
        }
        count = 0;
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.patch < 0) continue;
            ++count;
            check (e.instrument == PatchLibrary::patchName && library.load (i, c) && &c.instrument() == &ps, "loads " + e.name);
            for (const auto& [id, value] : patchSynthSounds()[(size_t) e.patch].settings) check (std::abs (ps.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.01f, e.name + " sets " + id + ": " + juce::String (ps.param (id).natural()));
            const auto isChords = ps.param ("mode").choiceIndex() == 0;
            const auto one = render (c, 2.0, 8.0, 48000, 256, { isChords ? 60 : 45 }), four = render (c, 2.0, 8.0);
            std::cout << e.category << ": " << e.name << ": one note rms " << one.rms << " peak " << one.peak << ", chord rms " << four.rms << " peak " << four.peak << std::endl;
            check (one.finite && four.finite && one.rms > 0.02f && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f && four.tail < 1.0e-3f, "level of " + e.name);
        }
        check (count == (int) patchSynthSounds().size() && count >= 18, "every sound is in the library");
        {
            library.load (library.indexOf ("Slow Sweep Pad", "Patch Synth pads"), c);
            const auto from = juce::Time::getMillisecondCounterHiRes();
            render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 52, 55, 60 });
            std::cout << "patch synth, six notes: " << (juce::Time::getMillisecondCounterHiRes() - from) / 50.0 << "% of one core" << std::endl;
        }
        }

        if (section ("pin synth"))
        {
        auto& pn = c.pinSynth();
        c.use (pn);
        check (&c.instrument() == &pn && pn.info.isInstrument, "an instrument of its own");
        check (pn.findParam (PinSynthModule::pinId (PinSynthModule::spring, PinSynthModule::filterIn)) != nullptr
               && pn.params().size() > (size_t) PinSynthModule::numRows * (size_t) PinSynthModule::numColumns, "a pin for every source into every destination");
        using PN = PinSynthModule;
        const auto pinned = [&] (Module::Settings more) { pn.apply (more); };
        const auto unwired = Module::Settings { { "osc1RampToFilter", 0 }, { "osc2SquareToFilter", 0 }, { "filterToEnvelope", 0 }, { "envelopeToOut1", 0 },
                                                { "envelopeToOut2", 0 }, { "trapezoidToCutoff", 0 } };
        const auto with = [&] (Module::Settings more) { auto all = unwired; all.insert (all.end(), more.begin(), more.end()); return all; };
        {
            pinned ({});
            const auto q = render (c, 0.5, 1.5);
            check (q.peak > 0.05f && q.tail == 0.0f, "plays as it comes: " + juce::String (q.peak));
            check (pn.pins().joinIntoString ("\n").contains ("Filter to Env (100%)"), "says what is pinned: " + pn.pins().joinIntoString (", "));
            pinned (unwired);
            check (render (c, 1.0, 1.0).peak < 1.0e-6f, "and nothing is heard with no pins");
        }
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (int key : { 24, 48, 76 })
            {
                pinned ({ { "osc2SquareToFilter", 0 }, { "cutoff", 18000 }, { "trapezoidToCutoff", 0 } });
                const auto x = render (c, 1.0, 1.0, sr, 256, { key }).left;
                const auto right = partOf (x, hz (key), sr);
                check (right > 0.02 && partOf (x, hz (key) * 1.5, sr) < right * 0.05, "key " + juce::String (key) + " is in tune at " + juce::String (sr) + ": " + juce::String (right));
                double worst = 0; for (double between = 1.37; between < 9.0; between += 1.0) if (hz (key) * between < 0.4 * sr && hz (key) > 200) worst = juce::jmax (worst, partOf (x, hz (key) * between, sr));
                check (worst < right * 0.01, "no whistles at key " + juce::String (key) + ": " + juce::String (worst / right, 6));
            }
        {
            // The ring modulator: a sine times itself is an octave up
            pinned (with ({ { "osc1SineToRingA", 1 }, { "osc1SineToRingB", 1 }, { "ringToEnvelope", 1 }, { "envelopeToOut1", 1 } }));
            const auto x = render (c, 1.0, 1.0, 48000, 256, { 57 }).left;
            check (partOf (x, hz (57) * 2, 48000) > 10 * partOf (x, hz (57), 48000), "the ring modulator squares a sine: an octave up");

            // The filter sings with nothing going into it, at the key it follows
            pinned (with ({ { "filterToOut1", 1 }, { "resonance", 1 }, { "keyFollow", 1 }, { "cutoff", 440 } })); // where it is at middle C
            const auto sings = render (c, 2.0, 2.0, 48000, 256, { 60 });
            const auto heard = pitchOf (std::vector<float> (sings.left.begin() + 48000, sings.left.end()), 48000);
            check (sings.peak > 0.02f && heard > 300 && heard < 600, "the filter sings on its own: " + juce::String (sings.peak) + " at " + juce::String (heard) + " Hz");
            pinned (with ({ { "filterToOut1", 1 }, { "resonance", 0.3f } }));
            check (render (c, 1.0, 1.0).peak < 1.0e-3f, "but not below the top of Response");

            // The stick moves a pitch, as far as its pin says
            pinned (with ({ { "osc1SineToOut1", 1 }, { "stickXToPitch1", 0.5f }, { "stickX", 1 } }));
            const auto bent = pitchOf (render (c, 1.0, 1.0, 48000, 256, { 57 }).left, 48000);
            check (std::abs (bent / hz (57 + 9) - 1.0) < 0.03, "the stick bends the pitch: " + juce::String (bent));

            // The spring alone, heard through its pin
            pinned (with ({ { "osc1SineToSpring", 1 }, { "springToOut1", 1 } }));
            check (render (c, 1.0, 1.0).peak > 0.01f, "the spring is a source on the board");
        }
        {
            // The trapezoid starts again by itself while the key is down, and only once when Off is all the way
            const auto bursts = [&] (float off)
            {
                pinned ({ { "trapHeld", 0 }, { "trapAttack", 2 }, { "trapOn", 20 }, { "trapDecay", 30 }, { "trapOff", off }, { "trapezoidToCutoff", 0 }, { "cutoff", 5000 } });
                const auto x = render (c, 1.5, 1.6, 48000, 256, { 60 }).left;
                int n = 0; bool loud = false;
                for (size_t from = 0; from + 240 < 72000; from += 240)
                {
                    float m = 0; for (size_t k = from; k < from + 240; ++k) m = juce::jmax (m, std::abs (x[k]));
                    if (! loud && m > 0.05f) ++n;
                    loud = m > (loud ? 0.01f : 0.05f);
                }
                return n;
            };
            const auto again = bursts (100), once = bursts (10000);
            check (again >= 6 && once == 1, "repeats by itself, or once: " + juce::String (again) + ", " + juce::String (once));
        }
        {
            // A drone keeps sounding when let go, until it is switched off
            pinned ({ { "drone", 1 } });
            check (render (c, 0.3, 1.5).tail > 0.01f, "a drone goes on when let go");
            const auto stopped = render (c, 0.3, 3.0, 48000, 256, { 48, 60 }, [&] (int b) { if (b == 300) pn.param ("drone").set (0); });
            check (stopped.tail == 0.0f && ! pn.isBusy(), "and stops when Drone is switched off: " + juce::String (stopped.tail));
            pn.apply ({});
        }
        for (int playing : { 0, 1, 2 })
        {
            pinned ({ { "mode", (float) playing } });
            const auto q = render (c, 0.5, 1.5);
            check (q.peak > 0.05f && q.tail == 0.0f, "stops when let go: " + juce::String (q.tail));
            const auto twelve = render (c, 1.0, 2.0, 48000, 256, { 40, 43, 47, 50, 53, 57, 60, 64, 67, 71, 74, 77 });
            check (twelve.finite && twelve.tail == 0.0f, "nothing hangs");
        }
        for (int k = 0; k < 80; ++k)
        {
            for (auto* p : pn.params()) p->set (k < 2 ? (float) k : rnd.nextFloat() < 0.75f && p->spec.id.contains ("To") ? 0.0f : rnd.nextFloat());
            const double rates[] { 44100, 48000, 192000 };
            const auto q = render (c, 0.25, 0.8, rates[k % 3], 64, { 20 + k % 60, 50 + k % 40, 60, 64 }, [&] (int) { if (rnd.nextInt (6) == 0) pn.params()[(size_t) rnd.nextInt ((int) pn.params().size())]->set (rnd.nextFloat()); });
            check (q.finite && q.peak < 9.0f, "stable however it is pinned: " + juce::String (q.peak));
        }
        count = 0;
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.pin < 0) continue;
            ++count;
            check (e.instrument == PatchLibrary::pinName && library.load (i, c) && &c.instrument() == &pn, "loads " + e.name);
            const auto& settings = pinSynthSounds()[(size_t) e.pin].settings;
            for (size_t k = 0; k < settings.size(); ++k)
            {
                const auto& [id, value] = settings[k];
                if (std::any_of (settings.begin() + (std::ptrdiff_t) k + 1, settings.end(), [&] (const auto& later) { return juce::String (later.first) == id; })) continue; // the last of one id is what counts
                check (std::abs (pn.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.01f, e.name + " sets " + id + ": " + juce::String (pn.param (id).natural()));
            }
            const auto isChords = pn.param ("mode").choiceIndex() == 0, isDrone = pn.param ("drone").isOn();
            const auto one = render (c, 2.0, 8.0, 48000, 256, { isChords ? 60 : 45 }), four = render (c, 2.0, 8.0);
            std::cout << e.category << ": " << e.name << ": one note rms " << one.rms << " peak " << one.peak << ", chord rms " << four.rms << " peak " << four.peak << ", tail " << one.tail << std::endl;
            check (one.finite && four.finite && one.rms > 0.02f && one.rms < 0.3f && four.peak < 1.3f, "level of " + e.name);
            check (isDrone ? one.tail > 0.005f : one.tail < 1.0e-3f && four.tail < 1.0e-3f, e.name + (isDrone ? " goes on" : " stops"));
        }
        check (count == (int) pinSynthSounds().size() && count >= 20, "every sound is in the library");
        {
            library.load (library.indexOf ("Pinned Strings", "Pin Synth pads"), c);
            const auto from = juce::Time::getMillisecondCounterHiRes();
            render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 52 });
            std::cout << "pin synth, four notes: " << (juce::Time::getMillisecondCounterHiRes() - from) / 50.0 << "% of one core" << std::endl;
        }
        {
            // Each way the stick moves can be connected to a controller, from the stick itself
            const Graph* stick = nullptr;
            const auto pages = pn.panel();
            for (const auto& page : pages) for (const auto& row : page.rows) for (const auto& sec : row)
                if (sec.graph.dragX == "stickX") stick = &sec.graph;
            check (stick != nullptr, "the stick is on the panel");
            if (stick != nullptr)
            {
                GraphView view (pn, *stick, juce::Colours::white);
                view.setSize (200, 200);
                const auto axes = view.learnable();
                const auto paramOf = [] (juce::Component* c) { return dynamic_cast<ParamControl&> (*c).controlled().spec.id; };
                check (axes.size() == 2 && paramOf (axes[0]) == "stickX" && paramOf (axes[1]) == "stickY", "both of its ways can learn a controller");
                check (axes[0]->getBounds().getBottom() == 200 && axes[1]->getBounds().getRight() == 200 && ! axes[0]->getBounds().intersects (axes[1]->getBounds()),
                       "left and right along the bottom, up and down along the side");
                bool clicks = true, childClicks = true;
                axes[0]->getInterceptsMouseClicks (clicks, childClicks);
                check (! clicks, "and the stick is dragged as before");
            }
        }
        }

        if (section ("pipe organ"))
        {
        auto& po = c.pipeOrgan();
        c.use (po);
        check (&c.instrument() == &po && po.info.isInstrument, "an instrument of its own");
        check (po.numDivisions() == 4 && po.numStops (0) + po.numStops (1) + po.numStops (2) + po.numStops (3) == 54, "three manuals and a pedal, fifty-four stops");
        const auto organWith = [&] (Module::Settings more)
        {
            more.push_back ({ "room", 0 });
            po.apply (more);
        };
        {
            organWith ({});
            check (render (c, 1.0, 1.0).peak < 1.0e-6f, "no stop drawn, no sound");
            // Every stop speaks, at the pitch of its footage, and stops when let go
            for (int d = 0; d < 4; ++d)
                for (int s = 0; s < po.numStops (d); ++s)
                {
                    organWith ({ { PipeOrganModule::stopId (d, s).toRawUTF8(), 1 }, { "keys", (float) d } });
                    const auto q = render (c, 1.0, 2.0, 48000, 256, { 48 });
                    check (q.finite && q.peak > 0.005f && q.peak < 1.5f && q.tail == 0.0f, po.param (PipeOrganModule::stopId (d, s)).spec.name + " speaks: " + juce::String (q.peak) + ", " + juce::String (q.tail));
                }
            organWith ({ { PipeOrganModule::stopId (2, 1).toRawUTF8(), 1 } }); // Open Diapason 8 on Manual I
            const auto x = render (c, 1.0, 1.0, 48000, 256, { 57 }).left;
            const auto right = partOf (x, hz (57), 48000);
            check (right > 3 * partOf (x, hz (56), 48000) && right > 3 * partOf (x, hz (58), 48000), "an eight-foot stop plays the key");
            organWith ({ { PipeOrganModule::stopId (2, 0).toRawUTF8(), 1 } }); // Double Open Diapason 16
            const auto y = render (c, 1.0, 1.0, 48000, 256, { 57 }).left;
            check (partOf (y, hz (45), 48000, 0.25) > partOf (y, hz (57), 48000, 0.25), "a sixteen-foot stop an octave down");
        }
        {
            // The keys play one manual; a coupler brings in another
            static const auto swellStop = PipeOrganModule::stopId (0, 1); // the settings keep only a pointer to its text
            const Module::Settings swellOnly { { swellStop.toRawUTF8(), 1 } };
            organWith (swellOnly);
            check (render (c, 1.0, 1.0).peak < 1.0e-6f, "a stop on another manual is not heard");
            auto coupled = swellOnly; coupled.push_back ({ "couple2_1", 1 }); // Manual III to Manual I
            organWith (coupled);
            check (render (c, 1.0, 1.0).peak > 0.005f, "until it is coupled");
            auto played = swellOnly; played.push_back ({ "keys", 0 });
            organWith (played);
            check (render (c, 1.0, 1.0).peak > 0.005f, "or the keys play that manual");
            // The keys can play the pedal, which is then all they play
            organWith ({ { PipeOrganModule::stopId (3, 1).toRawUTF8(), 1 }, { PipeOrganModule::stopId (2, 1).toRawUTF8(), 1 } });
            const auto manual = render (c, 1.0, 1.0, 48000, 256, { 45 }).left;
            organWith ({ { PipeOrganModule::stopId (3, 1).toRawUTF8(), 1 }, { PipeOrganModule::stopId (2, 1).toRawUTF8(), 1 }, { "keys", 3 } });
            const auto pedal = render (c, 1.0, 1.0, 48000, 256, { 45 }).left;
            check (partOf (pedal, hz (33), 48000) > 3 * partOf (manual, hz (33), 48000) && partOf (manual, hz (45), 48000) > 3 * partOf (pedal, hz (45), 48000) * 0.5,
                   "the keys play the pedal's sixteen-foot Bourdon, or the manual's Diapason");
            // Moved to another division while a key is down, nothing is left sounding
            organWith ({ { PipeOrganModule::stopId (2, 1).toRawUTF8(), 1 }, { PipeOrganModule::stopId (0, 1).toRawUTF8(), 1 } });
            const auto after = render (c, 1.0, 3.0, 48000, 256, { 60 }, [&] (int b) { if (b == 100) po.param ("keys").set (0.0f); }); // half a second in, still held
            check (after.tail == 0.0f && po.voicesSounding() == 0, "no pipe hangs when the keys move: " + juce::String (after.tail));
        }
        {
            // The swell box closes with the expression pedal, and the room rings on
            const auto at = [&] (int expression)
            {
                organWith ({ { "keys", 0 }, { PipeOrganModule::stopId (0, 0).toRawUTF8(), 1 } });
                return rmsOf (play ({ { 0.0, M::controllerEvent (1, 11, expression) }, { 0.01, M::noteOn (1, 60, (juce::uint8) 100) } }, 1.0), 0.5, 1.0);
            };
            const auto open = at (127), shut = at (0);
            check (open > 2.5 * shut && shut > 0, "the swell box: " + juce::String (open) + ", " + juce::String (shut));
            const auto ringing = [&] (int room)
            {
                po.apply ({ { PipeOrganModule::stopId (2, 1).toRawUTF8(), 1 }, { "room", (float) room } });
                return rmsOf (play ({ { 0.0, M::noteOn (1, 60, (juce::uint8) 100) }, { 0.5, M::noteOff (1, 60) } }, 2.0), 1.0, 1.5);
            };
            check (ringing (3) > 20 * ringing (0), "a cathedral rings on");
            // Held by the sustain pedal, let go with it
            organWith ({ { PipeOrganModule::stopId (2, 1).toRawUTF8(), 1 } });
            const auto x = play ({ { 0.0, M::controllerEvent (1, 64, 127) }, { 0.05, M::noteOn (1, 60, (juce::uint8) 100) }, { 0.3, M::noteOff (1, 60) }, { 1.0, M::controllerEvent (1, 64, 0) } }, 2.0);
            check (rmsOf (x, 0.6, 0.9) > 0.01 && rmsOf (x, 1.5, 2.0) == 0.0, "held by the sustain pedal");
        }
        for (int k = 0; k < 30; ++k)
        {
            for (auto* p : po.params()) p->set (k < 2 ? (float) k : (rnd.nextInt (4) == 0 ? 1.0f : 0.0f));
            po.param ("room").set (0.0f); // and the volume may be 12 dB up, with a third of the stops drawn
            const double rates[] { 44100, 48000, 96000 };
            const auto q = render (c, 0.25, 2.5, rates[k % 3], 64, { 36 + k, 48, 60, 64, 67 }, [&] (int)
            {
                if (rnd.nextInt (6) == 0) po.params()[(size_t) rnd.nextInt ((int) po.params().size())]->set (rnd.nextFloat());
                po.param ("room").set (0.0f); // dry, so that what is left at the end is pipes
            });
            check (q.finite && q.peak < 10.0f && q.tail == 0.0f, "stable however it is drawn, and every pipe stops: " + juce::String (q.peak) + ", " + juce::String (q.tail));
        }
        count = 0;
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.pipe < 0) continue;
            ++count;
            check (e.instrument == PatchLibrary::pipeName && library.load (i, c) && &c.instrument() == &po, "loads " + e.name);
            for (const auto& [id, value] : pipeOrganSounds()[(size_t) e.pipe].settings) check (std::abs (po.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.01f, e.name + " sets " + id);
            const auto one = render (c, 2.0, 8.0, 48000, 256, { 60 }), four = render (c, 2.0, 8.0, 48000, 256, { 43, 60, 64, 67 });
            std::cout << e.category << ": " << e.name << ": one note rms " << one.rms << " peak " << one.peak << ", chord rms " << four.rms << " peak " << four.peak << std::endl;
            check (one.finite && four.finite && one.rms > 0.02f && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f && four.tail < 1.0e-3f, "level of " + e.name);
        }
        check (count == (int) pipeOrganSounds().size() && count >= 20, "every registration is in the library");
        check (library.groupOf (PatchLibrary::pipeName) == "Organs and keys", "with the organs");
        {
            library.load (library.indexOf ("Full Organ", "Pipe organs"), c);
            const auto from = juce::Time::getMillisecondCounterHiRes();
            render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 55, 60, 64, 67, 72 });
            std::cout << "pipe organ, full organ, eight keys: " << (juce::Time::getMillisecondCounterHiRes() - from) / 50.0 << "% of one core" << std::endl;
        }
        }
    }

    testLaterInstruments (library);

    if (section ("safe randomizer"))
    {
        juce::Random random (11);
        Chain c;
        int synths = 0;
        for (auto* id : { "obxf", "fm", "ladder", "wave", "supersaw", "bassline", "mono", "poly", "fmmatrix", "grand", "morph", "hyper", "patch", "pin", "duo", "atomic", "binaural", "computer8", "console8", "console16" })
        {
            auto* m = c.instrumentWithId (id);
            if (m == nullptr) { check (false, juce::String ("there is a ") + id); continue; }
            ++synths;
            const auto name = m->info.name;
            check (randomizer::canChange (*m), name + " can be given new sounds");
            int safe = 0;
            juce::StringArray wrong;
            for (auto* p : m->params())
            {
                float lo = 0.0f, hi = 1.0f;
                if (! randomizer::isSafe (*m, *p, lo, hi)) continue;
                ++safe;
                const auto i = p->spec.id.toLowerCase();
                if (i == "volume" || i.startsWith ("tune") || i == "transpose" || i == "voices" || i.contains ("glide") || i.contains ("bend") || lo > hi)
                    wrong.add (p->spec.id);
            }
            check (safe >= 6 && wrong.isEmpty(), name + ": " + juce::String (safe) + " settings may change, none of them volume, tuning, voices, glide or bend " + wrong.joinIntoString (" "));

            c.use (*m);
            m->enabled = true;
            const auto volume = m->findParam ("volume") != nullptr ? m->param ("volume").get() : -1.0f;
            for (const auto how : { randomizer::How::fresh, randomizer::How::little, randomizer::How::lot })
            {
                const auto began = juce::Time::getMillisecondCounterHiRes();
                const auto r = randomizer::make (*m, how, random);
                const auto took = juce::Time::getMillisecondCounterHiRes() - began;
                const juce::String what = how == randomizer::How::fresh ? "a new sound" : how == randomizer::How::little ? "a little different" : "a lot different";
                check (r.found && ! r.values.empty(), name + ": " + what + " is found");
                if (how == randomizer::How::fresh) std::cout << name << ": a new sound in " << r.tries << " tries, " << juce::roundToInt (took) << " ms" << std::endl;
                for (const auto& [p, v] : r.values) p->set (v);
                check (volume < 0.0f || m->param ("volume").get() == volume, name + ": " + what + " leaves the volume alone");
                const auto heard = render (c, 0.6, 0.6);
                check (heard.finite && heard.rms > 0.002f && heard.peak < 2.0f, name + ": " + what + " plays: " + juce::String (heard.rms));
            }

            // Each setting that may change, at either end, doesn't make it run away (a sample of them)
            auto copy = Chain::makeSynth (id);
            const auto start = copy->saveState();
            std::vector<Param*> chosen;
            for (auto* p : copy->params()) { float lo, hi; if (randomizer::isSafe (*copy, *p, lo, hi)) chosen.push_back (p); }
            juce::StringArray loud;
            for (int k = 0; k < juce::jmin (12, (int) chosen.size()); ++k)
            {
                auto* p = chosen[(size_t) random.nextInt ((int) chosen.size())];
                float lo = 0.0f, hi = 1.0f;
                randomizer::isSafe (*copy, *p, lo, hi);
                for (const auto end : { lo, hi })
                {
                    copy->loadState (*start);
                    p->set (end);
                    const auto h = randomizer::listen (*copy);
                    if (! h.finite || h.peak > 4.0f) loud.add (p->spec.id + "=" + juce::String (end, 2));
                }
            }
            check (loud.isEmpty(), name + ": no setting that may change runs away at either end " + loud.joinIntoString (" "));
        }
        check (synths == 20, "all twenty synths");
        auto& organ = c.organ();
        check (! randomizer::canChange (organ) && ! randomizer::canChange (c.player()) && ! randomizer::canChange (*createLimiter()),
               "not the organs, the sample player or the effects");
    }

    if (section ("what the computer is doing"))
    {
        SystemUse use;
        use.sample();
        // Something for the cores to do between two samples
        volatile double sink = 0.0;
        const auto until = juce::Time::getMillisecondCounterHiRes() + 300.0;
        while (juce::Time::getMillisecondCounterHiRes() < until) sink = sink + std::sin (sink + 1.0);
        use.sample();
        const auto& cores = use.cores();
        check (! cores.empty() && (int) cores.size() <= juce::SystemStats::getNumCpus() * 2, "each core is read: " + juce::String ((int) cores.size()));
        check (std::all_of (cores.begin(), cores.end(), [] (float c) { return c >= 0.0f && c <= 1.0f; })
                   && std::any_of (cores.begin(), cores.end(), [] (float c) { return c > 0.0f; }), "between none and all of it, and some is in use");
        const auto& own = use.processes();
        check (! own.empty() && own[0].memoryMB > 1.0 && own[0].threads >= 1 && own[0].cpu > 0.1,
               "this program is first, with its memory, threads and use: " + (own.empty() ? juce::String() : juce::String (own[0].cpu, 2)));
        std::cout << "a sample of what the computer is doing: " << use.lastCostMs() << " ms" << std::endl;

        // A process it starts is counted, and seen while it runs, and not once it has ended
        const auto before = (int) own.size(), startedBefore = SystemUse::processesStarted();
        juce::ChildProcess child;
        SystemUse::processStarted();
        check (SystemUse::processesStarted() == startedBefore + 1, "a process started is counted");
        const auto me = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName();
        if (child.start (juce::StringArray { me, "--idle=4000" }, 0))
        {
            check (waitFor ([&] { use.sample(); return (int) use.processes().size() > before; }, 8000), "a process it started is seen while it runs");
            child.kill();
            child.waitForProcessToFinish (5000);
            check (waitFor ([&] { use.sample(); return (int) use.processes().size() <= before; }, 8000), "and not once it has ended");
        }
        else check (false, "the test could start a process to watch");
    }

    if (section ("limiter"))
    {
        auto lim = createLimiter();
        const auto run = [&] (bool ahead, float ceilingDb, const std::function<float (int)>& wave, int n, std::vector<float>& outL, std::vector<float>& outR)
        {
            lim->apply ({ { "ceiling", ceilingDb }, { "lookahead", ahead ? 1.0f : 0.0f } });
            lim->prepare (48000.0, 64);
            outL.clear(); outR.clear();
            juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
            for (int start = 0; start < n; start += 64)
            {
                for (int i = 0; i < 64; ++i) { b.setSample (0, i, wave (start + i)); b.setSample (1, i, 0.5f * wave (start + i)); }
                lim->process (b, none);
                for (int i = 0; i < 64; ++i) { outL.push_back (b.getSample (0, i)); outR.push_back (b.getSample (1, i)); }
            }
        };
        const auto sine = [] (float level) { return [level] (int i) { return level * std::sin (0.05f * (float) i); }; };
        std::vector<float> l, r;
        for (const bool ahead : { false, true })
        {
            const juce::String how = ahead ? " (looking ahead)" : "";
            const auto delay = ahead ? 48 : 0;
            run (ahead, -1.0f, sine (0.5f), 48000, l, r);
            bool same = true;
            for (int i = delay; i < 48000; ++i) same = same && std::abs (l[(size_t) i] - sine (0.5f) (i - delay)) < 1e-6f;
            check (same, "under the ceiling, nothing changes" + how);

            // A burst far over the ceiling, in a quiet sound
            const auto c = juce::Decibels::decibelsToGain (-3.0f);
            const auto burst = [&] (int i) { return (i >= 12000 && i < 12480 ? 4.0f : 0.2f) * std::sin (0.05f * (float) i); };
            run (ahead, -3.0f, burst, 48000, l, r);
            float loudest = 0.0f, ratio = 0.0f; bool finite = true;
            for (size_t i = 0; i < l.size(); ++i)
            {
                finite = finite && std::isfinite (l[i]) && std::isfinite (r[i]);
                loudest = juce::jmax (loudest, std::abs (l[i]), std::abs (r[i]));
                if (std::abs (l[i]) > 0.05f) ratio = juce::jmax (ratio, std::abs (r[i] / l[i] - 0.5f));
            }
            check (finite && loudest <= c + 1e-5f && loudest > 0.8f * c, "a burst comes out at the ceiling, no higher" + how + ": " + juce::String (loudest));
            check (ratio < 0.01f, "both sides are turned down together" + how);
            float after = 0.0f;
            for (int i = 40000; i < 48000; ++i) after = juce::jmax (after, std::abs (l[(size_t) i]));
            check (after > 0.19f, "and lets go after it" + how);
        }
        // Looking ahead turns down before the peak arrives, rather than at it; with none, at it
        std::vector<float> l2, r2;
        const auto step = [] (int i) { return i < 4800 ? 0.1f : 2.0f; };
        run (true, -1.0f, step, 9600, l2, r2);
        const auto c1 = juce::Decibels::decibelsToGain (-1.0f);
        check (l2[4800 + 47] < 0.06f && std::abs (l2[4800 + 60] - c1) < 0.02f * c1,
               "looking ahead, the sound is already turned down when a loud step arrives, a millisecond later");
        run (false, -1.0f, step, 9600, l2, r2);
        check (std::abs (l2[4799] - 0.1f) < 1e-6f && std::abs (l2[4800] - c1) < 1e-4f, "with none, at the moment it arrives");
        // Settings that make no sense don't make a noise
        lim->param ("ceiling").set (0.0f); lim->param ("release").set (0.0f);
        juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
        b.clear(); b.setSample (0, 3, std::numeric_limits<float>::infinity());
        lim->process (b, none);
        check (std::isfinite (b.getMagnitude (0, 0, 64)) && std::isfinite (b.getMagnitude (1, 0, 64)), "the lowest settings, and a sample that is no number, are fine");
    }

    if (section ("adding, swapping and removing effects"))
    {
        const auto names = [] (const Chain& c) { juce::StringArray n; for (int i = 0; i < c.numEffects(); ++i) n.add (c.effectAt (i).info.id); return n.joinIntoString (" "); };
        Chain c, d;
        check (names (c) == "drive eq chorus delay reverb limiter" && Chain::effectTypes().size() == 15, "starts with the usual ones, and a limiter last");
        check (c.effectAt (5).enabled && ! c.effectAt (0).enabled && Chain (Chain::Source::audioInput).effectAt (5).enabled, "the limiter is on, for an input too");
        check (c.copyEffect (0) != nullptr && names (c) == "drive drive eq chorus delay reverb limiter", "two drives");
        c.effectAt (0).param ("amount").set (0.2f); c.effectAt (1).param ("amount").set (0.9f);
        check (c.effectAt (0).param ("amount").get() == 0.2f && c.effectAt (1).param ("amount").get() == 0.9f, "each with its own settings");
        auto* copy = c.copyEffect (1);
        check (copy != nullptr && copy->param ("amount").get() == 0.9f && c.positionOf (*copy) == 2, "a copy has the same settings");
        c.removeEffect (2);
        auto* wah = c.swapEffect (2, "wah");
        check (wah != nullptr && wah->enabled && names (c) == "drive drive wah chorus delay reverb limiter" && c.positionOf (*wah) == 2, "swaps");
        {
            Chain f;
            auto* added = f.addEffect ("phaser", f.numEffects());
            check (added != nullptr && names (f) == "drive eq chorus delay reverb phaser limiter", "added at the end, it goes before the limiter, which stays last");
            f.addEffect ("tremolo", 0);
            check (names (f).startsWith ("tremolo") && names (f).endsWith ("limiter"), "and anywhere else where it is put");
        }
        d.loadState (*c.saveState());
        check (names (d) == names (c) && d.saveState()->toString() == c.saveState()->toString(), "comes back from a file");
        check (c.addEffect ("nonsense", 0) == nullptr && c.swapEffect (99, "eq") == nullptr && c.swapEffect (0, "synth") == nullptr, "refuses what there isn't");
        while (c.addEffect ("eq", 3) != nullptr) {}
        check (c.numEffects() == Chain::maxEffects && c.copyEffect (0) == nullptr, "ten at most");
        while (c.numEffects() > 0) c.removeEffect (0);
        d.loadState (*c.saveState());
        check (d.numEffects() == 0 && render (d, 0.3, 0.5).rms > 0.005f, "none at all is fine too");

        // Files from before there was a choice list every effect, whether it is on or not
        const auto older = juce::parseXML ("<Chain><Module id='chorus' enabled='0'/><Module id='drive'/><Module id='later'/><Module id='eq' enabled='0'/><Module id='delay' enabled='0'/><Module id='reverb'/></Chain>");
        c.loadState (*older);
        check (names (c) == "chorus drive eq delay reverb" && ! c.effectAt (0).enabled && c.effectAt (1).enabled, "older files keep theirs, and later ones what is known: " + names (c));

        // Something that was removed must not come back with its old echoes or settings
        Chain e; effectsOff (e);
        auto& first = effect (e, "delay"); first.enabled = true; first.param ("mix").set (1.0f);
        render (e, 0.3, 0.4);
        e.removeEffect (e.positionOf (first));
        render (e, 0.1, 0.1);
        auto* again = e.addEffect ("delay", 0);
        check (again->param ("mix").get() == again->param ("mix").spec.defaultValue, "an effect that is added again is as new");

        // Changing the chain again and again while playing, also faster than it can follow
        Chain f; effectsOff (f);
        f.synth().param ("FilterCutoff").set (0.35f);
        const auto calm = render (f, 2.0, 2.0).maxStep;
        while (f.numEffects() > 0) f.removeEffect (0);
        juce::Random rnd (8);
        const auto busy = render (f, 3.0, 3.0, 48000, 256, { 48, 60, 64, 67 }, [&] (int b)
        {
            if (b % 12 != 0) return;
            for (int k = rnd.nextInt (3); k >= 0; --k)
                switch (rnd.nextInt (3))
                {
                    case 0: if (f.numEffects() < 2) f.addEffect (rnd.nextBool() ? "chorus" : "eq", rnd.nextInt (5)); break; // each chorus makes it louder
                    case 1: f.removeEffect (rnd.nextInt (juce::jmax (1, f.numEffects()))); break;
                    default: f.swapEffect (rnd.nextInt (juce::jmax (1, f.numEffects())), rnd.nextBool() ? "eq" : "chorus"); break;
                }
        });
        std::cout << "largest sample step: steady " << calm << ", while changing the chain " << busy.maxStep << std::endl;
        check (busy.finite && busy.maxStep < calm * 3.0f, "changing the chain is click-free");

        // The same for effects that remember, as one may hand its echoes to another
        for (int seed = 0; seed < 12; ++seed)
        {
            juce::Random other (seed);
            while (f.numEffects() > 0) f.removeEffect (0);
            f.addEffect ("chorus", 0); f.addEffect ("delay", 1);
            const auto most = render (f, 1.5, 1.5, 48000, 256, { 48, 60, 64, 67 }, [&] (int b)
            {
                if (b % 15 != 5) return;
                if (other.nextBool()) f.moveEffect (0, 1); else f.swapEffect (other.nextInt (2), other.nextBool() ? "chorus" : "delay");
            }).maxStep;
            check (most < calm * 3.0f, "moving echoes about is click-free: " + juce::String (most));
        }

        for (int k = 0; k < 400; ++k) // far more than the pool holds, without sound and so without any being let go
        {
            while (f.numEffects() > 0) f.removeEffect (0);
            for (int i = 0; i < 10; ++i) check (f.addEffect (Chain::effectTypes()[(size_t) rnd.nextInt (10)].id, i) != nullptr, "there is always one to be had");
        }
        check (render (f, 0.2, 0.3).finite, "and they work");
    }

    if (section ("vocoder"))
    {
        /** Plays notes for `held` seconds while somebody sings, or nobody does. */
        const auto play = [] (Chain& c, Singer* singer, std::vector<int> notes, double held, double total, double sr = 48000.0, int block = 256,
                              std::function<void (int)> perBlock = {})
        {
            c.prepare (sr, block);
            std::vector<float> voice ((size_t) block);
            juce::AudioBuffer<float> out (2, block);
            Render r;
            float last = 0; double sum = 0;
            const auto blocks = (int) (total * sr / block), off = (int) (held * sr / block);
            for (int b = 0; b < blocks; ++b)
            {
                juce::MidiBuffer m;
                if (b == 0)   for (auto n : notes) m.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 5 % block);
                if (b == off) for (auto n : notes) m.addEvent (juce::MidiMessage::noteOff (1, n), 17 % block);
                if (perBlock) perBlock (b);
                VoiceFeed feed;
                feed.count = 1; feed.live = true;
                if (singer != nullptr) { singer->sing (voice.data(), block); feed.signal[0] = voice.data(); }
                c.render (out, m, feed);
                for (int i = 0; i < block; ++i)
                {
                    const auto x = out.getSample (0, i);
                    if (! std::isfinite (x) || ! std::isfinite (out.getSample (1, i))) r.finite = false;
                    r.peak = juce::jmax (r.peak, std::abs (x)); r.maxStep = juce::jmax (r.maxStep, std::abs (x - last));
                    last = x; sum += x * x;
                    r.left.push_back (x);
                }
                r.tail = out.getMagnitude (0, block);
            }
            r.rms = (float) std::sqrt (sum / (double) (blocks * block));
            return r;
        };

        Chain c; effectsOff (c);
        auto& v = c.vocoder();
        c.use (v);
        auto ah = Singer::ah(), ee = Singer::ee();

        check (play (c, nullptr, { 48, 60, 64 }, 0.5, 0.5).peak == 0.0f, "without a voice it is silent");
        check (play (c, &ah, {}, 0.5, 0.5).peak < 1.0e-4f, "without keys too");
        auto r = play (c, &ah, { 57 }, 1.0, 1.0);
        const auto pitch = pitchOf (r.left, 48000);
        check (std::abs (pitch - 220.0) < 2.5, "the keys choose the pitch, not the singer: " + juce::String (pitch));
        const auto e = play (c, &ee, { 57 }, 1.0, 1.0);
        const auto ratio = [&] (const std::vector<float>& x) { return shareNear (x, 2500, 48000) / shareNear (x, 900, 48000); };
        std::cout << "2500 Hz against 900 Hz: ah " << ratio (r.left) << ", ee " << ratio (e.left) << std::endl;
        check (ratio (e.left) > 8.0 * ratio (r.left), "ah and ee are told apart");
        r = play (c, &ah, { 48, 60, 64 }, 0.5, 2.0);
        check (r.peak > 0.05f && r.tail < 1.0e-4f, "stops when the keys are let go");
        r = play (c, &ah, { 48 }, 2.0, 2.0, 48000, 256, [&] (int b) { ah.silent = b > 90; });
        check (r.tail < 1.0e-3f, "and when the singer stops: " + juce::String (r.tail, 6));
        ah.silent = false;

        // Voice shift moves the vowel, not the note
        v.param ("formant").set (1.0f);
        r = play (c, &ah, { 45 }, 1.0, 1.0);
        v.param ("formant").set (0.0f);
        const auto deep = play (c, &ah, { 45 }, 1.0, 1.0);
        check (ratio (r.left) > 3.0 * ratio (deep.left) && std::abs (pitchOf (r.left, 48000) - 110.0) < 2.0, "voice shift");
        v.param ("formant").reset();

        // Every sound, at a level like the other instruments'
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& entry = library.entries()[(size_t) i];
            if (entry.vocoder < 0) continue;
            v.setVoice (2);
            check (library.load (i, c) && &c.instrument() == &v && v.voice() == 2, "loads " + entry.name + " without changing who sings");
            v.setVoice (0);
            const auto one = play (c, &ah, { 60 }, 1.5, 1.5), chord = play (c, &ah, { 48, 55, 60, 64, 67 }, 1.5, 1.5);
            std::cout << entry.name << ": one note rms " << one.rms << " peak " << one.peak << ", chord rms " << chord.rms << " peak " << chord.peak << std::endl;
            check (one.finite && chord.finite && chord.rms > 0.04f && chord.rms < 0.25f && chord.peak < 1.2f, "level of " + entry.name);
        }

        // No clicks
        for (auto* p : v.params()) p->reset();
        v.param ("consonants").set (0.0f);
        v.param ("bright").set (0.0f);
        const auto calm = play (c, &ah, { 36, 43 }, 3.0, 3.0).maxStep;
        const auto busy = play (c, &ah, { 36, 43 }, 3.0, 3.0, 48000, 256, [&] (int b)
        {
            if (b % 40 == 0) v.param ("bands").set ((float) (b / 40 % 3) * 0.5f);
            if (b % 25 == 0) v.param ("formant").set (b / 25 % 2 ? 0.4f : 0.6f);
            if (b % 60 == 0) v.param ("volume").set (b / 60 % 2 ? 0.4f : 0.66f);
            if (b % 70 == 0) c.use (b / 70 % 2 ? (Module&) c.fm() : v);
        }).maxStep;
        std::cout << "largest sample step: steady " << calm << ", while changing things " << busy << std::endl;
        check (busy < calm * 2.0f, "changing things is click-free");
        c.use (v);

        // Extremes, and more keys than it has notes
        std::vector<int> all; for (int n = 20; n < 127; n += 5) all.push_back (n);
        for (float x : { 0.0f, 1.0f })
            for (double sr : { 44100.0, 192000.0 })
            {
                for (auto* p : v.params()) p->set (x);
                v.setVoice (0);
                Singer loud ({ 750.0f, 1150.0f, 2600.0f }, 130.0, sr);
                r = play (c, &loud, all, 0.5, 1.0, sr, 64);
                check (r.finite && r.peak < 30.0f, "stable at " + juce::String (x) + ", peak " + juce::String (r.peak));
            }
        for (auto* p : v.params()) p->reset();

        v.param ("bands").set (1.0f);
        const auto start = juce::Time::getMillisecondCounterHiRes();
        play (c, &ah, all, 5.0, 5.0);
        std::cout << "24 bands, 12 notes: " << (juce::Time::getMillisecondCounterHiRes() - start) / 50.0 << "% of one core" << std::endl;
    }

    if (section ("vocoder effect"))
    {
        constexpr int block = 256;
        auto ah = Singer::ah(), ee = Singer::ee();
        /** What comes out for a sound that goes in: 0 a saw at 110 Hz, 1 a sine at 220 Hz, 2 silence. */
        const auto run = [&] (Module& e, Singer* singer, int sound, double seconds, double sr = 48000.0, std::function<void (int)> perBlock = {}, bool isPlayed = true)
        {
            auto& v = dynamic_cast<VocoderEffect&> (e);
            std::vector<float> voice ((size_t) block);
            juce::AudioBuffer<float> out (2, block);
            juce::MidiBuffer none;
            Render r;
            double sum = 0, phase = 0; float last = 0; juce::int64 count = 0;
            for (int b = 0; b < (int) (seconds * sr / block); ++b)
            {
                if (perBlock) perBlock (b);
                VoiceFeed feed; feed.live = true; feed.isPlayed = isPlayed;
                if (singer != nullptr) { singer->sing (voice.data(), block); feed.count = 1; feed.signal[0] = voice.data(); }
                for (int i = 0; i < block; ++i)
                {
                    phase += (sound == 1 ? 220.0 : 110.0) / sr; if (phase >= 1.0) phase -= 1.0;
                    const auto x = sound == 0 ? 0.3f * (float) (1.0 - 2.0 * phase) : sound == 1 ? 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * phase) : 0.0f;
                    out.setSample (0, i, x); out.setSample (1, i, x);
                }
                v.listenTo (feed, true);
                e.process (out, none);
                for (int i = 0; i < block; ++i)
                {
                    const auto x = out.getSample (0, i);
                    if (! std::isfinite (x) || ! std::isfinite (out.getSample (1, i))) r.finite = false;
                    r.peak = juce::jmax (r.peak, std::abs (x)); r.maxStep = juce::jmax (r.maxStep, std::abs (x - last));
                    last = x; r.left.push_back (x);
                    if (b > 40) { sum += x * x; ++count; }
                }
                r.tail = out.getMagnitude (0, block);
            }
            r.rms = (float) std::sqrt (sum / (double) juce::jmax ((juce::int64) 1, count));
            return r;
        };
        auto made = createVocoder();
        auto& e = *made;
        const auto fresh = [&] { for (auto* p : e.params()) p->reset(); e.prepare (48000, block); };
        fresh();
        const auto a = run (e, &ah, 0, 1.0); fresh();
        const auto i = run (e, &ee, 0, 1.0);
        const auto ratio = [&] (const std::vector<float>& x) { return shareNear (x, 2500, 48000) / shareNear (x, 900, 48000); };
        check (ratio (i.left) > 8.0 * ratio (a.left), "ah and ee are told apart");
        check (std::abs (pitchOf (a.left, 48000) - 110.0) < 1.5, "at the pitch of the sound, not the singer's");
        fresh();
        check (run (e, &ah, 2, 0.5).peak == 0.0f, "no sound, no words");
        fresh();
        const auto open = run (e, nullptr, 0, 0.5);
        check (std::abs (open.peak - 0.3f) < 0.01f && e.remedy() == Module::Remedy::addVoice && e.status().isNotEmpty(), "without any voice the sound goes through, and it asks for one");
        fresh(); ah.silent = true;
        check (run (e, &ah, 0, 1.0).tail < 1.0e-3f, "a singer who is silent makes silence");
        ah.silent = false;
        fresh(); e.param ("mix").set (0.0f); e.prepare (48000, block);
        check (std::abs (run (e, &ah, 0, 0.5).tail - 0.3f) < 0.01f, "at a mix of 0% nothing changes");

        // The level stays near that of what goes in
        for (int n = 0; n < 4; ++n)
        {
            fresh(); e.param ("bands").set ((float) n / 3.0f); e.prepare (48000, block);
            const auto x = run (e, &ah, 0, 1.0);
            std::cout << e.param ("bands").text() << " bands: rms " << x.rms << " peak " << x.peak << " (0.173 went in)" << std::endl;
            check (x.finite && x.rms > 0.06f && x.rms < 0.4f && x.peak < 1.5f, "level with " + e.param ("bands").text() + " bands: " + juce::String (x.rms));
        }
        for (const auto& p : e.factoryPresets())
        {
            fresh(); e.apply (p.settings); e.prepare (48000, block);
            const auto x = run (e, &ah, 0, 1.0);
            std::cout << p.name << ": rms " << x.rms << " peak " << x.peak << std::endl;
            check (x.finite && x.rms > 0.05f && x.rms < 0.4f && x.peak < 1.5f, "level of " + p.name);
        }

        // No clicks when things change, a voice coming and going among them
        fresh(); e.param ("consonants").set (0.0f); e.prepare (48000, block);
        const auto calm = juce::jmax (0.6f, run (e, &ah, 0, 1.0).maxStep); // the saw itself jumps by that
        const auto busy = run (e, &ah, 0, 3.0, 48000, [&] (int b)
        {
            if (b % 40 == 0) e.param ("bands").set ((float) (b / 40 % 4) / 3.0f);
            if (b % 25 == 0) e.param ("formant").set (b / 25 % 2 ? 0.4f : 0.6f);
            if (b % 60 == 0) e.param ("mix").set (b / 60 % 2 ? 0.4f : 1.0f);
        }).maxStep;
        check (busy < calm * 2.0f, "changing things is click-free: " + juce::String (calm) + ", " + juce::String (busy));

        for (float x : { 0.0f, 1.0f })
            for (double sr : { 44100.0, 192000.0 })
                for (int sound : { 0, 1, 2 })
                {
                    for (auto* p : e.params()) p->set (x);
                    e.param ("voice").reset(); e.prepare (sr, block);
                    Singer loud ({ 750.0f, 1150.0f, 2600.0f }, 130.0, sr);
                    const auto y = run (e, &loud, sound, 0.5, sr);
                    check (y.finite && y.peak < 60.0f, "stable at " + juce::String (x) + ", peak " + juce::String (y.peak));
                }

        // In a song: on an organ, following its input, saved with the sound, and not on an input itself
        Song s; s.prepare (48000, block);
        auto& c = s.current().keysplit.parts()[0]->chain;
        effectsOff (c);
        c.use (c.organ());
        auto* v = dynamic_cast<VocoderEffect*> (c.addEffect ("vocoder-effect", 0));
        check (v != nullptr, "it can be added");
        juce::AudioBuffer<float> in (2, block), out (2, block);
        const auto play = [&] (double seconds, int note = 0)
        {
            float peak = 0;
            for (int b = 0; b < (int) (seconds * 48000 / block); ++b)
            {
                juce::MidiBuffer m; if (b == 0 && note > 0) m.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
                in.clear(); ah.sing (in.getWritePointer (1), block);
                s.render (out, m, { in.getArrayOfReadPointers(), 2 });
                peak = out.getMagnitude (0, block);
            }
            return peak;
        };
        play (0.1);
        check (play (0.5, 48) > 0.01f && v->remedy() == Module::Remedy::addVoice, "an organ is heard while it asks for a voice");
        auto* guitar = s.addInput (AudioInput::Kind::guitar);
        auto* voice = s.addInput (AudioInput::Kind::voice);
        voice->param ("mute").set (1.0f);
        s.inputsLive = true;
        check (play (0.7) < 0.01f && v->status().isEmpty(), "a guitar that isn't played says nothing");
        v->setVoice (1);
        check (play (0.7) > 0.005f, "a muted voice reaches it");
        s.removeInput (*guitar);
        check (v->voice() == 0 && play (0.7) > 0.005f, "and does after another input is removed");
        const auto saved = s.saveState();
        check (s.loadState (*saved) && s.saveState()->toString() == saved->toString(), "a song remembers it");
        s.stopped();

        Chain forInput (Chain::Source::audioInput);
        forInput.prepare (48000, block);
        auto* there = forInput.addEffect ("vocoder-effect", 0);
        juce::MidiBuffer none; for (int b = 0; b < 20; ++b) forInput.render (out, none);
        check (there != nullptr && there->remedy() == Module::Remedy::none && there->status().isNotEmpty(), "on an input it says where it belongs");
    }

    if (section ("vocoder in a song"))
    {
        constexpr int block = 256;
        Song s; s.prepare (48000, block);
        auto& c = s.current().keysplit.parts()[0]->chain;
        effectsOff (c);
        c.use (c.vocoder());
        auto& v = c.vocoder();
        juce::AudioBuffer<float> in (2, block), out (2, block);
        auto ah = Singer::ah();
        const auto play = [&] (double seconds, int note = 0)
        {
            float peak = 0;
            for (int b = 0; b < (int) (seconds * 48000 / block); ++b)
            {
                juce::MidiBuffer m; if (b == 0 && note > 0) m.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
                in.clear(); ah.sing (in.getWritePointer (1), block); // on the second socket
                s.render (out, m, { in.getArrayOfReadPointers(), 2 });
                peak = out.getMagnitude (0, block);
            }
            return peak;
        };
        play (0.1); // the instrument has changed by the time a key goes down
        check (play (0.3, 57) == 0.0f && v.remedy() == Module::Remedy::addVoice && v.status().isNotEmpty(), "asks for a voice");
        auto* guitar = s.addInput (AudioInput::Kind::guitar);
        auto* voice = s.addInput (AudioInput::Kind::voice);
        voice->param ("mute").set (1.0f);
        play (0.3);
        check (v.remedy() == Module::Remedy::inputsLive, "says that inputs are off");
        s.inputsLive = true;
        check (play (0.5) < 0.01f && v.status().isEmpty() && v.remedy() == Module::Remedy::none, "the guitar says nothing");
        v.setVoice (1);
        check (play (0.5) > 0.02f, "a muted voice still reaches the vocoder");
        s.removeInput (*guitar);
        check (v.voice() == 0 && play (0.5) > 0.02f, "and does after another input is removed");
        const auto saved = s.saveState();
        check (s.loadState (*saved) && s.saveState()->toString() == saved->toString(), "a song remembers its vocoder");
        check (&s.current().keysplit.parts()[0]->chain.instrument() == &s.current().keysplit.parts()[0]->chain.vocoder(), "as the instrument");
        play (0.1, 57);
        check (play (0.5) > 0.02f, "and it sings after loading");
        s.inputsLive = false; play (0.5);
        check (play (0.1) < 1.0e-4f, "silent when inputs go off");
        auto& now = s.current().keysplit.parts()[0]->chain.vocoder();
        now.setVoice (3); play (0.1);
        check (now.status().contains ("4th") && now.remedy() == Module::Remedy::none, now.status());
        s.stopped();
    }

    if (section ("audio inputs and the song's mixer"))
    {
        constexpr int block = 256;
        constexpr double sr = 48000.0;
        juce::AudioBuffer<float> in (4, block), out (2, block);
        juce::int64 clock = 0;
        float volume = 0.25f;
        /** Plays the song with a low tone on input 1, half of it on input 2, and nothing on 3 and 4. */
        const auto play = [&] (Song& s, double seconds, int channels = 4, const juce::MidiBuffer& first = {})
        {
            Render r;
            static float last = 0.0f;
            double sum = 0; int count = 0;
            for (int b = 0; b < (int) (seconds * sr / block); ++b)
            {
                in.clear();
                for (int i = 0; i < block; ++i, ++clock)
                {
                    const auto x = volume * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * (double) clock / sr);
                    in.setSample (0, i, x); in.setSample (1, i, 0.5f * x);
                }
                s.render (out, b == 0 ? first : juce::MidiBuffer(), { in.getArrayOfReadPointers(), channels });
                for (int i = 0; i < block; ++i)
                {
                    const auto x = out.getSample (0, i);
                    if (! std::isfinite (x)) r.finite = false;
                    r.maxStep = juce::jmax (r.maxStep, std::abs (x - last));
                    last = x;
                    sum += x * x; ++count;
                }
                r.peak = juce::jmax (r.peak, out.getMagnitude (0, block));
                r.tail = out.getMagnitude (0, block);
            }
            r.rms = (float) std::sqrt (sum / juce::jmax (1, count));
            return r;
        };

        Song s;
        s.prepare (sr, block);
        check (play (s, 0.2).peak == 0.0f, "without inputs nothing is heard");
        auto* a = s.addInput (AudioInput::Kind::other);
        check (a != nullptr && ! s.inputsLive, "a new input starts off");
        check (play (s, 0.5).peak == 0.0f, "and silent");
        s.inputsLive = true;
        play (s, 0.5);
        auto r = play (s, 0.5);
        check (std::abs (r.tail - 0.25f) < 0.005f, "an input goes through at the level it came in: " + juce::String (r.tail));
        const auto smooth = r.maxStep;

        // Nothing here may click
        auto& module = a->chain.input();
        const auto gentle = [&] (const juce::String& what, float allowed = 1.6f)
        {
            const auto step = play (s, 0.4).maxStep;
            check (step < smooth * allowed, what + " doesn't click: " + juce::String (step / smooth));
        };
        module.setSource (1); gentle ("changing the source");
        check (std::abs (play (s, 0.1).tail - 0.125f) < 0.005f, "input 2 is heard");
        check (module.status().isEmpty(), "with nothing to complain about");
        module.setSource (InputModule::numMono); gentle ("changing to stereo");
        check (std::abs (out.getMagnitude (0, 0, block) - 0.25f) < 0.005f && std::abs (out.getMagnitude (1, 0, block) - 0.125f) < 0.005f, "a stereo pair keeps its sides");
        module.setSource (0); gentle ("going back");
        a->param ("mute").set (1.0f); gentle ("muting");
        check (play (s, 0.1).tail == 0.0f, "a muted input is silent");
        a->param ("mute").set (0.0f); gentle ("unmuting");
        s.inputsLive = false; gentle ("switching inputs off");
        s.inputsLive = true; gentle ("switching inputs on");
        a->param ("pan").set (0.0f); gentle ("panning");
        check (out.getMagnitude (1, 0, block) < 1.0e-4f, "panned to one side");
        a->param ("pan").reset(); play (s, 0.2);

        module.setSource (6);
        play (s, 0.2);
        check (play (s, 0.1).tail < 1.0e-4f && module.status().isNotEmpty(), "a socket that isn't there is silent, and says so");
        play (s, 0.1, 0);
        check (module.status().contains ("Audio"), "no inputs at all: " + module.status());
        module.setSource (0); play (s, 0.3);

        module.param ("gain").set ((6.0f + 12.0f) / 60.0f); play (s, 0.3);
        check (std::abs (play (s, 0.1).tail - 0.5f) < 0.01f, "gain of 6 dB doubles it");
        module.param ("gain").set (12.0f / 60.0f);
        module.param ("lowCut").set (1.0f); play (s, 0.3);
        r = play (s, 0.1);
        check (r.tail < 0.11f && r.tail > 0.03f, "low cut at 400 Hz holds back 220 Hz: " + juce::String (r.tail));
        module.param ("lowCut").set (0.0f); play (s, 0.3);

        module.param ("gate").set (0.5f); // opens at -50 dB
        play (s, 0.3);
        check (std::abs (play (s, 0.1).tail - 0.25f) < 0.005f, "an open gate changes nothing");
        volume = 0.001f; play (s, 1.0);
        check (play (s, 0.1).tail < 1.0e-5f, "a closed gate is silent");
        volume = 0.25f; play (s, 0.1);
        check (std::abs (play (s, 0.1).tail - 0.25f) < 0.005f, "and opens again");
        module.param ("gate").set (0.0f);

        module.param ("comp").set (1.0f);
        volume = 0.9f; play (s, 0.5); const auto loud = play (s, 0.2).tail;
        volume = 0.03f; play (s, 0.8); const auto quiet = play (s, 0.2).tail;
        check (loud < 0.9f && quiet > 0.03f && loud / quiet < 12.0f, "the compressor narrows 30:1 to " + juce::String (loud / quiet) + ":1, loudest " + juce::String (loud));
        module.param ("comp").set (0.0f); volume = 0.25f; play (s, 0.3);

        in.clear();
        const auto bad = std::numeric_limits<float>::quiet_NaN();
        for (int i = 0; i < 20; ++i) in.setSample (0, i, bad);
        s.render (out, {}, { in.getArrayOfReadPointers(), 4 });
        check (play (s, 0.2).finite && std::abs (play (s, 0.2).tail - 0.25f) < 0.005f, "recovers from a broken sample");

        // The other channels
        for (int n = 1; n < Song::maxInputs; ++n) check (s.addInput (AudioInput::Kind::voice) != nullptr, "four inputs fit");
        check (s.addInput (AudioInput::Kind::voice) == nullptr, "and no more");
        juce::StringArray names; for (auto* x : s.inputs()) names.addIfNotAlreadyThere (x->name);
        check (names.size() == 4 && s.inputs()[3]->chain.input().source() == 3, "each has its own name and socket");
        s.inputsLive = true;
        play (s, 0.3);
        while (s.inputs().size() > 1) s.removeInput (*s.inputs().back());
        play (s, 0.5); gentle ("removing inputs");

        // Layouts and their levels
        s.inputsLive = false; play (s, 0.2);
        juce::MidiBuffer chord; for (auto n : { 48, 60, 64 }) chord.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 0);
        s.takeKeysPeak(); s.current().takePeak();
        const auto full = play (s, 1.0, 4, chord).rms;
        check (full > 0.01f && s.takeKeysPeak() > 0.02f && s.current().takePeak() > 0.02f, "the keys have meters");
        s.current().level.set (std::cbrt (0.25f)); play (s, 0.1); // half
        const auto half = play (s, 1.0).rms;
        s.keysLevel.set (0.0f); play (s, 0.1);
        check (play (s, 0.2).peak == 0.0f, "the keys can be turned down to nothing");
        check (half < full * 0.75f && half > full * 0.2f, "a layout's level: " + juce::String (half / full));

        // Saving
        auto* second = s.addLayout(); second->level.set (0.5f);
        a = s.inputs()[0];
        a->name = "Lead vocal"; a->param ("level").set (0.6f); module.param ("gain").set (0.4f);
        a->chain.effectAt (3).enabled = true; a->chain.moveEffect (3, 0);
        const auto saved = s.saveState()->toString();
        Song t;
        check (t.loadState (*juce::parseXML (saved)) && t.saveState()->toString() == saved, "a song remembers its inputs and mixer");
        check (! t.inputsLive && t.inputs().size() == 1 && t.inputs()[0]->name == "Lead vocal", "but they start off");
        t.clear();
        check (t.inputs().empty() && t.keysLevel.get() == t.keysLevel.spec.defaultValue, "a new song has none");
        check (! t.saveState()->toString().contains ("evel="), "levels nobody touched aren't written"); // so older songs still match their files

        // Opening songs one after another while playing
        s.inputsLive = true;
        for (int k = 0; k < 30; ++k)
        {
            auto xml = juce::parseXML (saved);
            if (k % 2 == 0) xml->removeChildElement (xml->getChildByName ("Module"), true);
            check (s.loadState (*xml), "opens");
            const auto p = play (s, 0.06);
            s.sync();
            check (p.finite && s.inputs().size() == (size_t) (k % 2), "keeps its inputs when songs change");
        }
        s.stopped();
    }

    if (section ("backing track"))
    {
        constexpr int block = 256;
        const auto folder = temp.getChildFile ("tracks"); folder.createDirectory();
        Song s; s.prepare (48000, block);
        auto& t = s.track;
        juce::AudioBuffer<float> out (2, block);
        float last = 0;
        const auto play = [&] (double seconds, double sr = 48000, const juce::MidiBuffer& first = {})
        {
            Render r;
            for (int b = 0; b < (int) std::ceil (seconds * sr / block); ++b)
            {
                s.render (out, b == 0 ? first : juce::MidiBuffer());
                for (int i = 0; i < block; ++i)
                {
                    const auto x = out.getSample (0, i);
                    if (! std::isfinite (x)) r.finite = false;
                    r.maxStep = juce::jmax (r.maxStep, std::abs (x - last)); last = x;
                    r.left.push_back (x);
                }
                r.peak = juce::jmax (r.peak, out.getMagnitude (0, block)); r.tail = out.getMagnitude (0, 0, block);
            }
            return r;
        };
        const auto cycles = [] (const std::vector<float>& x, double sr) // pitch, by counting; exact for a plain tone
        {
            int n = 0; size_t from = 0, to = 0;
            for (size_t i = x.size() / 4; i < x.size(); ++i)
                if (x[i - 1] < 0.0f && x[i] >= 0.0f) { if (from == 0) from = i; else { to = i; ++n; } }
            return n == 0 ? 0.0 : n * sr / (double) (to - from);
        };
        check (play (0.1).peak == 0.0f && ! t.isPlaying(), "no track, no sound");
        t.play(); check (! t.isPlaying(), "nothing to play");

        for (double rate : { 48000.0, 44100.0, 22050.0, 96000.0 })
        {
            const auto what = " at " + juce::String (rate);
            check (t.open (makeTone (folder.getChildFile ("tone.wav"), 2.0, 200.0, rate)).wasOk() && std::abs (t.length() - 2.0) < 0.001, "opens" + what);
            check (play (0.1).peak == 0.0f, "waits to be started" + what);
            t.play();
            auto r = play (1.0);
            check (std::abs (r.tail - 0.5f) < 0.01f && std::abs (out.getMagnitude (1, 0, block) - 0.25f) < 0.005f, "plays at its own level, in stereo" + what + ": " + juce::String (r.tail));
            check (std::abs (cycles (r.left, 48000) - 200.0) < 1.0, "and pitch" + what);
            check (r.maxStep < 0.0140f, "without clicks" + what + ": " + juce::String (r.maxStep, 4)); // the tone alone has 0.0131
            check (std::abs (t.position() - 1.0) < 0.02, "knows where it is" + what + ": " + juce::String (t.position()));
            t.pause(); r = play (0.2);
            check (r.maxStep < 0.0140f && r.tail == 0.0f && ! t.isPlaying(), "pauses without a click" + what);
            const auto at = t.position(); play (0.2);
            check (t.position() == at, "and stays there" + what);
            t.play(); check (play (0.2).maxStep < 0.0140f && t.position() > at, "and goes on" + what);
            t.seek (0.5); r = play (0.2);
            check (r.maxStep < 0.0140f && t.position() > 0.6 && t.position() < 0.72, "jumps without a click" + what + ": " + juce::String (r.maxStep, 4) + " at " + juce::String (t.position()));
            t.seek (1.9); r = play (0.3);
            check (! t.isPlaying() && t.position() == 0.0 && r.tail == 0.0f && r.maxStep < 0.03f, "stops at the end, back at the start" + what + ": " + juce::String (r.maxStep, 4));

            t.loop = true; t.play(); r = play (7.0); // the tone fits a whole number of times, so a seam would show
            check (t.isPlaying() && r.maxStep < 0.0140f && std::abs (r.tail - 0.5f) < 0.01f, "loops without a seam" + what + ": " + juce::String (r.maxStep, 4));
            check (std::abs (t.position() - 1.0) < 0.05, "position after looping" + what + ": " + juce::String (t.position()));
            t.loop = false; play (1.3);
            check (! t.isPlaying() && t.position() == 0.0, "loop off: plays to the end and stops" + what);
        }

        // What is played is what is in the file, sample for sample
        {
            auto f = makeTone (folder.getChildFile ("exact.wav"), 1.0, 331.0, 48000.0);
            t.open (f); t.play();
            const auto r = play (0.5);
            float worst = 0;
            size_t begin = 0; while (begin < r.left.size() && r.left[begin] == 0.0f) ++begin;
            for (size_t i = 2000; i < 20000; ++i)
            {
                const auto file = (double) (i - (begin - 1)); // the first frame is zero, and so is its gain
                worst = juce::jmax (worst, std::abs (r.left[i] - 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 331.0 * file / 48000.0)));
            }
            check (worst < 1.0e-4f, "exact: " + juce::String (worst, 6));
        }

        // The song's own volume
        t.open (makeTone (folder.getChildFile ("tone.wav"), 2.0, 200.0, 48000.0)); t.play(); play (0.3);
        s.level.set (std::cbrt (0.25f));
        check (play (0.2).maxStep < 0.0140f && std::abs (play (0.1).tail - 0.25f) < 0.005f, "the song's volume turns everything down, without a click");
        {
            Song x; const auto plain = x.saveState()->toString();
            check (! plain.contains (" level="), "isn't written while nobody touched it");
            check (x.loadState (*s.saveState()) && std::abs (x.level.get() - s.level.get()) < 1.0e-5f, "is saved with the song");
            x.clear(); check (x.level.get() == x.level.spec.defaultValue, "and starts afresh in a new one");
        }
        s.level.reset(); play (0.1);

        // Level, mono, very short, and another sound card rate on the way
        t.level.set (std::cbrt (0.25f)); play (0.1);
        check (std::abs (play (0.1).tail - 0.25f) < 0.005f, "its level");
        t.level.reset();
        t.open (makeTone (folder.getChildFile ("mono.wav"), 3.0, 200.0, 44100.0, 1)); t.play(); play (0.5);
        check (std::abs (out.getMagnitude (1, 0, block) - 0.5f) < 0.01f, "mono is heard on both sides");
        s.stopped(); s.prepare (96000, block);
        auto r = play (0.5, 96000);
        check (t.isPlaying() && std::abs (t.position() - 1.0) < 0.03 && std::abs (cycles (r.left, 96000) - 200.0) < 1.0, "carries on when the sound card changes: " + juce::String (t.position()));
        s.stopped(); s.prepare (48000, block);
        t.open (makeTone (folder.getChildFile ("short.wav"), 0.001, 1000.0, 48000.0)); t.loop = true; t.play();
        check (play (0.5).finite && t.isPlaying() && play (0.1).peak > 0.4f, "a tiny loop");
        t.loop = false; play (0.1); check (! t.isPlaying(), "ends");

        // Transport buttons
        t.open (folder.getChildFile ("mono.wav"));
        const auto send = [] (juce::MidiMessage m) { juce::MidiBuffer b; b.addEvent (m, 0); return b; };
        play (0.5, 48000, send (juce::MidiMessage::midiStart())); check (t.isPlaying() && t.position() > 0.4, "MIDI start");
        play (0.1, 48000, send (juce::MidiMessage::midiStop()));  check (! t.isPlaying() && t.position() > 0.4, "MIDI stop");
        play (0.2, 48000, send (juce::MidiMessage::midiContinue())); check (t.isPlaying() && t.position() > 0.6, "MIDI continue");
        s.addLayout(); s.select (*s.layouts()[1]); play (0.2);
        check (t.isPlaying() && t.position() > 0.8, "carries on when the layout changes");

        // Saving
        t.loop = true; t.level.set (0.6f);
        const auto saved = s.saveState();
        Song other; other.prepare (48000, block);
        check (other.loadState (*saved) && other.saveState()->toString() == saved->toString(), "a song remembers its track");
        check (other.track.problem().isEmpty() && other.track.length() > 2.9 && ! other.track.isPlaying(), "and has it ready, but not playing");
        folder.getChildFile ("mono.wav").moveFileTo (folder.getChildFile ("moved.wav"));
        check (other.loadState (*saved) && other.track.problem().isNotEmpty() && other.saveState()->toString() == saved->toString(), "a missing file is reported, not forgotten");
        other.track.play(); check (! other.track.isPlaying(), "and can't be played");
        folder.getChildFile ("text.wav").replaceWithText ("not a recording");
        check (other.track.open (folder.getChildFile ("text.wav")).failed(), "nor can a file that isn't one");
        other.clear();
        check (! other.track.exists() && ! other.saveState()->toString().contains ("Track"), "a new song has none");

        // On screen
        t.open (folder.getChildFile ("moved.wav"));
        AudioHost host (s); SongLibrary songs (temp);
        MainView view (s, host, library, songs, nullptr);
        view.setSize (1280, 800);
        view.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)); check (t.isPlaying(), "space plays");
        view.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)); check (! t.isPlaying(), "and pauses");
        t.play(); host.panic(); check (! t.isPlaying(), "panic stops it");
        view.setTrack ({}); check (! t.exists() && play (0.1).tail == 0.0f, "can be removed");
        view.setTrack (folder.getChildFile ("moved.wav")); check (t.exists(), "and added");
        check (TrackBar::clock (65.9) == "1:05" && TrackBar::clock (0) == "0:00", "time is readable");
        s.stopped();

        // Heard once: a short burst in the track comes out once, with nothing after it, even with echoes and a
        // reverb on the keys, and from a file at another rate. Kept for the echo once heard with a backing track.
        {
            s.current().keysplit.parts()[0]->chain.addEffect ("delay", 0);
            s.current().keysplit.parts()[0]->chain.addEffect ("reverb", 1);
            for (double rate : { 48000.0, 44100.0 })
            {
                const auto n = (int) (2.0 * rate);
                juce::AudioBuffer<float> b (2, n);
                b.clear();
                for (int i = (int) (0.5 * rate); i < (int) (0.52 * rate); ++i)
                    for (int ch = 0; ch < 2; ++ch) b.setSample (ch, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / rate));
                const auto f = folder.getChildFile ("burst.wav");
                f.deleteFile();
                {
                    std::unique_ptr<juce::OutputStream> o = f.createOutputStream();
                    auto writer = juce::WavAudioFormat().createWriterFor (o, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
                    check (writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, n), "writes a burst");
                }
                check (t.open (f).wasOk(), "opens a burst");
                t.loop = false;
                t.seek (0.0);
                play (0.1);
                t.play();
                const auto r = play (1.8);
                float inside = 0.0f, after = 0.0f;
                for (size_t i = 0; i < r.left.size(); ++i)
                {
                    const auto at = (double) i / 48000.0;
                    if (at > 0.45 && at < 0.6) inside = juce::jmax (inside, std::abs (r.left[i]));
                    if (at > 0.65) after = juce::jmax (after, std::abs (r.left[i]));
                }
                check (inside > 0.05f && after < 1.0e-4f, "a backing track is heard once, without an echo, at " + juce::String (rate) + ": "
                                                           + juce::String (inside) + " then " + juce::String (after));
                t.pause();
            }
        }
    }

    if (section ("sound card inputs"))
    for (const auto hasInput : { true, false })
        for (const auto refuse : { false, true })
        {
            FakeCard::refuse = refuse;
            Song s; AudioHost host (s);
            host.devices.addAudioDeviceType (std::make_unique<FakeCards> (hasInput));
            check (host.start (nullptr).isEmpty(), "the output opens");
            const auto card = [&] { return dynamic_cast<FakeCard*> (host.devices.getCurrentAudioDevice()); };
            check (card() != nullptr && card()->ins.isZero(), "the microphone isn't touched until it is wanted");
            s.addInput (AudioInput::Kind::other);
            const auto error = host.useInputs();
            check (error.isEmpty() == (hasInput && ! refuse), "says whether it worked: " + error);
            check (card() != nullptr && card()->isPlaying(), "and plays on either way");
            if (card() == nullptr) continue;
            s.inputsLive = true;
            const auto expected = hasInput && ! refuse ? 0.2f : 0.0f; // the master volume is 0.8
            for (int size : { 0, 1000, 37 }) // whatever was agreed, and not
            {
                const auto peak = card()->run (0.3, size);
                check (std::abs (peak - expected) < 0.03f, "the tone is heard: " + juce::String (peak) + ", expected " + juce::String (expected));
            }
            host.panic();
            card()->run (0.2);
            check (card()->run (0.1) < 1.0e-4f && ! s.inputsLive, "panic silences inputs");

            AudioHost again (s); // a song that has inputs from the start
            again.devices.addAudioDeviceType (std::make_unique<FakeCards> (hasInput));
            check (again.start (nullptr).isEmpty() == (hasInput && ! refuse), "and they are opened at the start");
        }

    if (section ("inside a DAW"))
    {
        Song s;
        AudioHost host (s, AudioHost::Kind::plugin);
        check (host.isPlugin() && host.devices.getCurrentAudioDevice() == nullptr && host.useInputs().isEmpty(), "no sound card is opened: the DAW has it");
        juce::AudioBuffer<float> b (2, 512);
        juce::MidiBuffer m;
        int clock = 0;
        const auto block = [&] (int size, bool tone = false, int outs = 2)
        {
            // As a DAW gives it: the input in the same channels as the output
            b.setSize (2, size, false, false, true);
            for (int i = 0; i < size; ++i) { b.setSample (0, i, tone ? 0.25f * (float) std::sin (0.05 * clock++) : 1.0f); b.setSample (1, i, tone ? 0.0f : 1.0f); }
            host.process (b.getArrayOfReadPointers(), tone ? 2 : 0, b.getArrayOfWritePointers(), outs, size, &m);
            m.clear();
            return b.getMagnitude (0, 0, size);
        };
        check (block (256) == 0.0f, "silent until the DAW has prepared it");
        host.prepare (48000.0, 256);
        host.prepare (44100.0, 512); // again, without releasing in between, as some DAWs do

        SongLibrary songs (temp);
        juce::PropertySet session;
        auto view = std::make_unique<MainView> (s, host, library, songs, &session);
        m.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 100); // to the sound a new EasyKeys starts with
        auto peak = 0.0f;
        for (int i = 0; i < 130; ++i) peak = juce::jmax (peak, block (512));
        check (peak > 0.01f && peak < 1.0f, "plays the DAW's notes: " + juce::String (peak));
        check (host.lastNote == 60 && host.midiCount > 0, "and shows them");
        for (int size : { 4096, 37 }) check (std::isfinite (block (size)), "in blocks larger than it was told of, and smaller");

        host.takeMoved();
        m.addEvent (juce::MidiMessage::controllerEvent (1, 7, 100), 3);
        block (512);
        const auto moved = host.takeMoved();
        check (! moved.empty() && moved.back().code == Param::codeOf (1, 7), "its controllers can be learned");
        host.usePedalAsSwitch (true);
        m.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 0);
        block (512);
        check (! host.sustain, "a pedal that is a switch doesn't sustain");
        host.usePedalAsSwitch (false);

        // Its tempo and transport
        check (! s.transportRuns() && s.tempoNow() == (double) s.tempo.natural(), "keeps its own tempo while the DAW says none");
        host.setDawPosition ({ true, 123.4, 16.0, true, 3 });
        block (441);
        check (s.tempoNow() == 123.4 && s.transportRuns(), "plays at the DAW's exact tempo, and with its transport");
        const auto expected = 16.0 + 441.0 * 123.4 / 60.0 / 44100.0;
        check (std::abs (s.beatNow() - expected) < 1.0e-6, "on its beat: " + juce::String (s.beatNow(), 6));
        host.setDawPosition ({ true, 123.4, 4.0, true, 3 }); // looped back
        block (441);
        check (s.beatNow() < 4.1, "and goes back with it when it loops");
        host.setDawPosition ({ true, 90.0, 4.0, false, 3 });
        block (441);
        check (! s.transportRuns() && s.tempoNow() == 90.0 && host.dawTempo == 90.0 && host.dawBeatsInBar == 3, "stops with it, still at its tempo");
        check (waitFor ([&] { return s.tempo.natural() == 90.0f && s.beatsInBar.choiceIndex() + 2 == 3; }), "and the screen shows its tempo and bars");
        host.followsDaw = false;
        host.setDawPosition ({ true, 140.0, 4.0, true, 4 });
        block (441);
        check (! s.transportRuns() && s.tempoNow() == (double) s.tempo.natural() && host.dawTempo == 0.0, "or keeps its own, if told to");
        host.followsDaw = true;
        view->saveSession();
        check (session.getBoolValue ("followsDaw", false), "which is saved with the project");
        host.setDawPosition ({});
        block (441);

        host.panic();
        for (int i = 0; i < 40; ++i) block (512);
        s.addInput (AudioInput::Kind::other);
        s.inputsLive = true;
        auto heard = 0.0f;
        for (int i = 0; i < 30; ++i) heard = block (512, true);
        check (std::abs (heard - 0.2f) < 0.03f, "the DAW's input is heard: " + juce::String (heard) + ", expected 0.2");
        const auto stereo = 0.5f * (b.getMagnitude (0, 0, 512) + b.getMagnitude (1, 0, 512));
        const auto mono = block (512, true, 1);
        check (mono > 0.05f && mono < stereo + 0.03f, "and in mono: " + juce::String (mono));
        s.removeInput (*s.inputs().front());

        // The session goes into the DAW's project, as the application's goes into its settings file
        s.level.set (0.3f);
        view->saveSession();
        const auto xml = session.createXml ("Session");
        check (xml != nullptr && session.getXmlValue ("song") != nullptr, "the session is kept for the project");
        Song other;
        AudioHost otherHost (other, AudioHost::Kind::plugin);
        juce::PropertySet reopened;
        MainView again (other, otherHost, library, songs, &reopened);
        reopened.restoreFromXml (*xml);
        again.reloadSession();
        check (other.saveState()->toString() == s.saveState()->toString(), "and opened from it");
        check (juce::approximatelyEqual (other.level.get(), 0.3f), "as it was left");

        view = nullptr;
        host.release();
        check (block (256) == 0.0f, "silent once the DAW has let it go");
        host.prepare (48000.0, 256);
    }

    if (section ("several keyboards"))
    {
        // Between threads a keyboard's message is one; in a block, its keyboard and itself
        const auto note = juce::MidiMessage::noteOn (3, 64, 0.5f);
        const auto wrapped = keyboards::wrap (note, 2);
        check (wrapped.isSysEx() && keyboards::wrap (note, 0).getRawDataSize() == 3 && keyboards::wrap (juce::MidiMessage::midiClock(), 2).getRawDataSize() == 1,
               "a keyboard's message travels as one");
        {
            juce::MidiBuffer in, out;
            in.addEvent (wrapped, 7);
            in.addEvent (juce::MidiMessage::controllerEvent (1, 7, 9), 7);
            check (keyboards::hasWrapped (in), "and is found");
            keyboards::unwrap (in, out);
            std::vector<std::pair<int, juce::MidiMessage>> got;
            for (const auto e : out) got.emplace_back (e.samplePosition, e.getMessage());
            check (got.size() == 3 && keyboards::markerOf (got[0].second) == 2 && got[1].second.getRawDataSize() == 3
                   && std::memcmp (got[1].second.getRawData(), note.getRawData(), 3) == 0 && keyboards::markerOf (got[2].second) == 0
                   && got[2].second.isController() && got[0].first == 7 && got[1].first == 7 && ! keyboards::hasWrapped (out),
                   "and is spread out into its keyboard and itself, in place");
        }

        // Parts that play from one keyboard: the first is heard on the left, the second on the right
        constexpr int block = 256;
        Keysplit k;
        k.prepare (48000, block);
        auto& a = *k.parts()[0];
        auto& b = *k.addPart();
        for (auto* p : { &a, &b })
        {
            for (int i = 0; i < p->chain.numEffects(); ++i) p->chain.effectAt (i).enabled = false;
            p->chain.use (p->chain.wave());
        }
        a.param ("pan").set (0.0f);
        b.param ("pan").set (1.0f);
        a.param ("keyboard").set (1.0f / keyboards::count);
        b.param ("keyboard").set (2.0f / keyboards::count);
        check (a.keyboard() == 1 && b.keyboard() == 2 && a.channel() == 0 && a.param ("keyboard").text() == "Keyboard 1", "each part plays from a keyboard of its own");
        juce::AudioBuffer<float> out (2, block);
        using From = std::vector<std::pair<juce::MidiMessage, int>>;
        const auto play = [&] (From events, int blocks = 30)
        {
            juce::MidiBuffer m;
            for (auto& [e, from] : events) keyboards::add (m, e, from, 3);
            std::pair<float, float> level;
            for (int i = 0; i < blocks; ++i)
            {
                k.render (out, m);
                m.clear();
                if (i >= blocks / 2) level = { juce::jmax (level.first, out.getMagnitude (0, 0, block)), juce::jmax (level.second, out.getMagnitude (1, 0, block)) };
            }
            return level;
        };
        constexpr float quiet = 1.0e-3f, heard = 1.0e-2f;
        const auto on = [] (int n, int ch = 1) { return juce::MidiMessage::noteOn (ch, n, 0.8f); };
        const auto off = [] (int n, int ch = 1) { return juce::MidiMessage::noteOff (ch, n); };
        const auto silence = [&] { play ({ { juce::MidiMessage::allNotesOff (1), 0 }, { juce::MidiMessage::allNotesOff (10), 0 } }, 300); };

        const auto levels = [] (std::pair<float, float> l) { return ": " + juce::String (l.first) + ", " + juce::String (l.second); };
        play ({}, 100); // until the instruments just chosen have faded in
        auto l = play ({ { on (60), 1 } });
        check (l.first > heard && l.second < quiet, "keyboard 1 plays the first part alone" + levels (l));
        l = play ({ { off (60), 2 } });
        check (l.first > heard, "the same key coming up on another keyboard doesn't end it" + levels (l));
        l = play ({ { juce::MidiMessage::controllerEvent (1, 64, 127), 2 }, { off (60), 1 } }, 300);
        check (l.first < quiet, "it ends when it comes up on its own, and another keyboard's pedal doesn't hold it");
        play ({ { juce::MidiMessage::controllerEvent (1, 64, 0), 2 } });
        l = play ({ { on (62), 2 } });
        check (l.second > heard && l.first < quiet, "keyboard 2 plays the second");
        play ({ { off (62), 2 } }, 300);
        l = play ({ { on (64), 0 } });
        check (l.first > heard && l.second > heard, "the screen and the DAW play both");
        play ({ { off (64), 0 } }, 300);

        b.param ("keyboard").set (0.0f);
        b.param ("channel").set (10.0f / 16.0f);
        check (b.channel() == 10, "a part can play from one channel");
        l = play ({ { on (60, 10), 2 } });
        check (l.second > heard && l.first < quiet, "on any keyboard");
        silence();
        l = play ({ { on (60, 1), 2 } });
        check (l.first < quiet && l.second < quiet, "and not from another channel");
        silence();
        l = play ({ { on (60, 10), 0 } });
        check (l.second > heard, "a DAW's track plays it by its channel");
        silence();

        // Numbers for keyboards, which songs name, and swapping them
        Song s;
        AudioHost host (s);
        host.setKeyboardNumbers ({ "KeyStudio MIDI 1", "Kurzweil PC3 MIDI 1" });
        check (host.numberOf ("KeyStudio MIDI 1") == 1 && host.numberOf ("Kurzweil PC3 MIDI 1") == 2 && host.numberOf ("Other") == 0 && host.numberOf ({}) == 0,
               "keyboards have numbers");
        host.setKeyboardNumber ("Kurzweil PC3 MIDI 1", 1);
        check (host.numberOf ("Kurzweil PC3 MIDI 1") == 1 && host.numberOf ("KeyStudio MIDI 1") == 2 && host.keyboardNumbers().size() == 2, "and can swap them");
        host.setKeyboardNumber ("New", 4);
        check (host.numberOf ("New") == 4 && host.keyboardNumbers().size() == 4 && host.keyboardNumbers()[2].isEmpty(), "or take a free one");
        host.setKeyboardNumbers ({ "A", "A", "B" });
        check (host.numberOf ("A") == 1 && host.numberOf ("B") == 3 && host.keyboardNumbers().size() == 3, "each once");

        // From a keyboard through the song to its part
        host.setKeyboardNumbers ({ "KeyStudio MIDI 1", "Kurzweil PC3 MIDI 1" });
        host.prepare (48000.0, block);
        auto& first = *s.current().keysplit.parts().front();
        auto& second = *s.current().keysplit.addPart();
        for (auto* p : { &first, &second })
        {
            for (int i = 0; i < p->chain.numEffects(); ++i) p->chain.effectAt (i).enabled = false;
            p->chain.use (p->chain.wave());
        }
        first.param ("pan").set (0.0f);
        second.param ("pan").set (1.0f);
        first.param ("keyboard").set (1.0f / keyboards::count);
        second.param ("keyboard").set (2.0f / keyboards::count);
        juce::AudioBuffer<float> card (2, block);
        const auto run = [&] (int blocks)
        {
            std::pair<float, float> level;
            for (int i = 0; i < blocks; ++i)
            {
                host.process (nullptr, 0, card.getArrayOfWritePointers(), 2, block);
                if (i >= blocks / 2) level = { juce::jmax (level.first, card.getMagnitude (0, 0, block)), juce::jmax (level.second, card.getMagnitude (1, 0, block)) };
            }
            return level;
        };
        const auto now = [] (juce::MidiMessage m) { m.setTimeStamp (juce::Time::getMillisecondCounterHiRes() * 0.001); return m; };
        run (4);
        host.receive (now (on (67)), host.numberOf ("Kurzweil PC3 MIDI 1"));
        l = run (40);
        check (l.second > heard && l.first < quiet, "the PC3 plays the part set to Keyboard 2: " + juce::String (l.first) + ", " + juce::String (l.second));
        host.receive (now (off (67)), 2);
        run (300);
        host.receive (now (on (67)), 1);
        l = run (40);
        check (l.first > heard && l.second < quiet, "and the KeyStudio the one set to Keyboard 1");
        host.receive (now (off (67)), 1);
        run (300);

        const auto saved = s.saveState();
        Song again;
        check (again.loadState (*saved) && again.current().keysplit.parts()[1]->keyboard() == 2, "a song keeps which keyboard each part plays from");

        // Numbered by playing a key on each in turn
        {
            KeyboardNumbers numbers (host);
            numbers.setSize (440, KeyboardNumbers::heightFor (numbers.count()));
            juce::TextButton* byPlaying = nullptr;
            for (auto* c : numbers.getChildren())
                if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == "Set by playing") byPlaying = b;
            check (byPlaying != nullptr, "keyboards can be numbered by playing them");
            if (byPlaying != nullptr)
            {
                byPlaying->triggerClick();
                check (waitFor ([&] { return byPlaying->getButtonText() != "Set by playing"; }), "it asks for the first"); // however slow the computer is
                host.heardFrom ("Kurzweil PC3 MIDI 1", juce::MidiMessage::noteOff (1, 40)); // only a key going down counts
                juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
                check (host.numberOf ("KeyStudio MIDI 1") == 1, "not by letting go of one");
                host.heardFrom ("Kurzweil PC3 MIDI 1", on (40));
                juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
                host.heardFrom ("Kurzweil PC3 MIDI 1", on (41)); // again, while it asks for the next
                check (waitFor ([&] { return host.numberOf ("Kurzweil PC3 MIDI 1") == 1 && host.numberOf ("KeyStudio MIDI 1") == 2; }), "the first played is Keyboard 1");
                juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
                host.heardFrom ("KeyStudio MIDI 1", on (40));
                check (waitFor ([&] { return host.numberOf ("KeyStudio MIDI 1") == 2 && byPlaying->getButtonText() == "Set by playing"; }), "and the next Keyboard 2, which is all of them");
            }
            host.setKeyboardNumbers ({ "KeyStudio MIDI 1", "Kurzweil PC3 MIDI 1" });
        }

        // The keysplit page, a keyboard at a time
        {
            auto& any = *s.current().keysplit.addPart();
            SplitView page (s, host, { [] (int a, int b) { return juce::Range<float> ((float) a * 8.0f, (float) (b + 1) * 8.0f); },
                                       [] (float x) { return (int) (x / 8.0f); } });
            page.setSize (1200, 400);
            int asked = -1;
            page.onShowKeyboard = [&] (int k) { asked = k; };
            page.update (&first);
            juce::StringArray tabs;
            for (auto* c : page.getChildren())
                if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->isVisible()) tabs.add (b->getButtonText());
            check (tabs.contains ("All keyboards") && tabs.contains ("1  KeyStudio") && tabs.contains ("2  Kurzweil PC3") && tabs.contains ("Number keyboards..."),
                   "the keysplit page offers each keyboard: " + tabs.joinIntoString (", "));
            check (page.partsShown().size() == 3, "and shows every part until one is chosen");
            page.showKeyboard (2);
            check (asked == 2 && page.partsShown() == std::vector<Part*> { &second }, "a keyboard shows the parts that play from it alone");
            page.showKeyboard (0);
            check (page.partsShown().size() == 3, "and All keyboards every part again");
            s.current().keysplit.removePart (any);
        }
        host.release();
    }

    if (section ("downloading instruments"))
    {
        check (SamplePack::all().size() == 4, "the packs are listed");
        for (const auto& p : SamplePack::all()) check (p.checksum.length() == 64 && p.bytes > 1000000 && p.name.isNotEmpty() && p.description.isNotEmpty(), p.id + " is described");

        const auto place = temp.getChildFile ("downloads"), server = place.getChildFile ("server"), samples = place.getChildFile ("samples");
        server.createDirectory();
        SampleStore::onlyIn = samples;
        const auto pack = [&] (const juce::String& id, const juce::String& inside)
        {
            juce::MemoryBlock recording;
            {
                std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::MemoryOutputStream> (recording, false);
                auto w = juce::FlacAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (16));
                juce::AudioBuffer<float> b (2, 48000);
                for (int i = 0; i < 48000; ++i) for (int ch = 0; ch < 2; ++ch) b.setSample (ch, i, 0.3f * (float) std::sin (i * 0.04));
                w->writeFromAudioSampleBuffer (b, 0, 48000);
            }
            juce::ZipFile::Builder zip;
            const juce::String xml ("<Bank by='nobody'><Zone file='a.flac' root='60'/></Bank>");
            zip.addEntry (std::make_unique<juce::MemoryInputStream> (xml.toRawUTF8(), xml.getNumBytesAsUTF8(), true), 9, inside + "/bank.xml", {});
            zip.addEntry (std::make_unique<juce::MemoryInputStream> (recording, true), 0, inside + "/a.flac", {});
            const auto f = server.getChildFile ("easykeys-" + id + "-1.zip");
            { juce::FileOutputStream out (f); zip.writeToStream (out, nullptr); }
            return SamplePack { id, juce::SHA256 (f).toHexString(), id, "for testing", f.getSize() };
        };
        const auto good = pack ("good", "good"), wrong = pack ("wrong", "elsewhere"), second = pack ("second", "second");
        auto damaged = pack ("damaged", "damaged"), gone = good;
        damaged.checksum = good.checksum;
        gone.id = "gone";

        SampleDownloads downloads (juce::URL (server).toString (false).trimCharactersAtEnd ("/") + "/");
        int told = 0;
        downloads.onInstalled = [&] { ++told; };
        // Patient, as a checked build on a busy machine can take many times as long
        const auto finish = [&] { for (int i = 0; i < 2400 && downloads.isBusy(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (25); juce::MessageManager::getInstance()->runDispatchLoopUntil (400); };
        const auto things = [&] { return samples.findChildFiles (juce::File::findFilesAndDirectories, false, "*").size(); };

        // A sound that was waiting for it starts to play once it is there
        Chain c; effectsOff (c);
        c.use (c.sampler());
        c.sampler().setBank ("good");
        check (c.sampler().remedy() == Module::Remedy::getSamples && c.sampler().status().isNotEmpty(), "a sound says that its recordings are missing");
        check (render (c, 0.3, 0.5).peak == 0.0f, "and is silent");
        samples.getChildFile ("good").createDirectory(); // half a pack, as an accident may leave
        samples.getChildFile ("good").getChildFile ("a.flac").replaceWithText ("nonsense");
        check (! good.isInstalled() && ! good.canBeRemoved(), "half a pack doesn't count");
        downloads.start (good); downloads.start (good); finish();
        check (good.isInstalled() && told == 1 && downloads.statusOf (good).problem.isEmpty(), "downloads: " + downloads.statusOf (good).problem);
        check (things() == 1 && samples.getChildFile ("good").findChildFiles (juce::File::findFiles, false, "*").size() == 2, "and leaves nothing else");
        juce::SharedResourcePointer<SampleStore>()->lookAgain();
        for (int i = 0; i < 200 && c.sampler().status().isNotEmpty(); ++i) juce::Thread::sleep (10);
        check (c.sampler().remedy() == Module::Remedy::none && render (c, 0.3, 0.5).peak > 0.02f, "then the sound plays");
        check (good.remove().failed() && good.isInstalled(), "what is being played stays");

        for (const SamplePack* p : std::initializer_list<const SamplePack*> { &damaged, &wrong, &gone })
        {
            downloads.start (*p); finish();
            check (! p->isInstalled() && downloads.statusOf (*p).state == SampleDownloads::State::failed && downloads.statusOf (*p).problem.isNotEmpty() && things() == 1,
                   p->id + " isn't installed: " + downloads.statusOf (*p).problem);
        }
        check (told == 1, "and nobody is told otherwise");
        downloads.start (damaged); downloads.start (second); downloads.cancel (second); finish();
        check (! second.isInstalled() && downloads.statusOf (second).state == SampleDownloads::State::idle, "one can be taken back while it waits");
        downloads.start (gone); downloads.start (second); finish();
        check (second.isInstalled() && told == 2, "a failure doesn't hold up the next");
        check (second.remove().wasOk() && ! second.isInstalled() && things() == 1, "and it can be removed");
        { SampleDownloads left (juce::URL (server).toString (false).trimCharactersAtEnd ("/") + "/"); left.start (second); } // closing the program at once
        check (things() <= 2 && ! samples.getChildFile (".download-second").exists(), "nothing half done is left when the program closes");

        // On screen
        SampleStore::onlyIn = place.getChildFile ("empty");
        PatchLibrary bare (place.getChildFile ("sounds"));
        check (! bare.instruments().contains ("Strings"), "without packs their sounds aren't listed");
        {
            PatchBrowser browser (bare);
            browser.setSize (240, 490);
            int asked = 0; browser.onDownload = [&] { ++asked; };
            const auto find = [&] (auto match) { for (auto* child : browser.getChildren()) if (match (child)) return child; return (juce::Component*) nullptr; };
            auto* button = find ([] (juce::Component* x) { auto* b = dynamic_cast<juce::TextButton*> (x); return b != nullptr && b->isVisible() && b->getButtonText().contains ("Download"); });
            auto* menu = dynamic_cast<juce::ComboBox*> (find ([] (juce::Component* x) { return dynamic_cast<juce::ComboBox*> (x) != nullptr; }));
            check (button != nullptr && menu != nullptr, "but there is a button to get them");
            if (menu != nullptr)
            {
                int offered = 0;
                for (int i = 0; i < menu->getNumItems(); ++i) if (menu->getItemText (i).endsWith ("(download)")) { ++offered; if (offered == 1) menu->setSelectedItemIndex (i, juce::sendNotificationSync); }
                check (offered == 4 && asked == 1 && menu->getSelectedId() == 1, "and the menu offers them too");
            }
        }
        SampleStore::onlyIn = juce::File();
        place.deleteRecursively();
    }

    if (section ("sample player"))
    {
        const auto place = temp.getChildFile ("player"), mine = place.getChildFile ("my files");
        mine.createDirectory();
        SampleStore::onlyIn = place.getChildFile ("samples");
        const auto wait = [] (PlayerModule& m)
        {
            waitFor ([&] { return ! m.isImporting(); }, 8000);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (40);
        };
        const auto low = makeTone (mine.getChildFile ("low-tone.wav"), 1.5, 220.0, 44100.0), high = makeTone (mine.getChildFile ("high.wav"), 1.5, 440.0, 48000.0),
                   tiny = makeTone (mine.getChildFile ("tiny.wav"), 0.01, 400.0, 48000.0, 1);
        mine.getChildFile ("notes.txt").replaceWithText ("not audio");

        // Exact for a pure tone: the time between the first and the last upward crossing. From the middle on.
        const auto toneOf = [] (const std::vector<float>& x, double sr)
        {
            double first = -1, last = -1; int cycles = -1;
            for (auto i = x.size() / 3 + 1; i < x.size() * 5 / 6; ++i)
                if (x[i - 1] < 0.0f && x[i] >= 0.0f)
                {
                    last = (double) i - x[i] / (double) (x[i] - x[i - 1]);
                    if (first < 0) first = last;
                    ++cycles;
                }
            return cycles > 0 ? cycles * sr / (last - first) : 0.0;
        };

        Chain c; effectsOff (c);
        auto& m = c.player();
        c.use (m);
        check (! m.isUsed (60) && render (c, 0.2, 0.3).peak == 0.0f, "empty keys are silent");
        m.import ({ low }, 60); wait (m);
        check (m.isUsed (60) && m.nameOf (60) == "low-tone" && m.status().isEmpty(), "a file goes on its key: " + m.status());
        low.deleteFile();
        auto& k = *m.key (60);
        const auto set = [] (Param& p, int i) { p.set ((float) i / (float) (p.spec.steps - 1)); };
        const auto isPlaying = [&] { return m.isLit (60); };

        // One block at a time, for what happens between
        juce::AudioBuffer<float> b (2, 256);
        const auto run = [&] (double seconds, std::vector<juce::MidiMessage> first = {})
        {
            auto peak = 0.0f;
            for (int i = 0; i < juce::jmax (1, (int) (seconds * 48000 / 256)); ++i)
            {
                juce::MidiBuffer midi;
                if (i == 0) for (auto& e : first) midi.addEvent (e, 0);
                c.render (b, midi);
                peak = b.getMagnitude (0, 256);
            }
            return peak; // at the end of it
        };
        const auto on = [] (int n) { return juce::MidiMessage::noteOn (1, n, 0.8f); };
        const auto off = [] (int n) { return juce::MidiMessage::noteOff (1, n); };
        SampleStore::patient = true;
        c.prepare (48000.0, 256);

        const auto r = render (c, 0.1, 1.2, 48000.0, 256, { 60 });
        check (r.peak > 0.02f && std::abs (toneOf (r.left, 48000.0) - 220.0) < 0.2, "the copy plays at its own pitch although the original is gone: " + juce::String (toneOf (r.left, 48000.0)));
        c.prepare (48000.0, 256);
        check (run (0.1, { on (60) }) > 0.01f && run (0.5, { off (60) }) > 0.01f, "to the end: letting go changes nothing");
        check (run (1.2) == 0.0f && ! m.isBusy(), "and then it is over");
        set (k.mode, PlayerModule::whileHeld);
        check (run (0.1, { on (60) }) > 0.01f && run (0.4, { off (60) }) == 0.0f, "while held: it stops");
        run (0.1, { on (60), juce::MidiMessage::controllerEvent (1, 64, 127) });
        check (run (0.3, { off (60) }) > 0.01f && run (0.4, { juce::MidiMessage::controllerEvent (1, 64, 0) }) == 0.0f, "or with the pedal");
        set (k.mode, PlayerModule::loopWhileHeld);
        check (run (4.0, { on (60) }) > 0.01f && run (0.4, { off (60) }) == 0.0f, "loop while held");
        set (k.mode, PlayerModule::loopOnOff);
        check (run (0.1, { on (60) }) > 0.01f && run (4.0, { off (60) }) > 0.01f && isPlaying(), "on/off: it goes on by itself");
        check (run (0.4, { on (60), off (60) }) == 0.0f && ! m.isBusy(), "until the key is pressed again");
        run (0.1, { on (60), off (60) });
        check (run (0.1, { juce::MidiMessage::allSoundOff (1) }) == 0.0f, "panic stops it");
        run (0.1, { on (60), off (60) });
        m.endLoops();
        check (run (0.4) == 0.0f, "and so does taking it away");

        m.import ({ tiny }, 61); wait (m);
        set (m.key (61)->mode, PlayerModule::loopOnOff);
        const auto t = render (c, 0.1, 2.5, 48000.0, 256, { 61 });
        check (std::abs (toneOf (t.left, 48000.0) - 400.0) < 0.5 && std::abs (t.left[t.left.size() - 1000]) + std::abs (t.left[t.left.size() - 1030]) > 0.001f, "a very short one loops evenly, long after what is in memory: " + juce::String (toneOf (t.left, 48000.0)));
        c.prepare (48000.0, 256);

        // Groups, several files, folders
        m.import ({ mine }, 60); wait (m); // high.wav and tiny.wav
        check (m.nameOf (60) == "high" && m.nameOf (62) == "tiny" && m.nameOf (61) == "tiny" && ! m.isUsed (63), "a folder fills its key and the free ones above");
        check (SampleStore::ownFolder().getNumberOfChildFiles (juce::File::findFiles) == 3, "the same file is kept only once");
        set (m.key (60)->mode, PlayerModule::loopOnOff);
        set (m.key (60)->group, 2); set (m.key (61)->group, 2); set (m.key (61)->mode, PlayerModule::toTheEnd);
        run (0.1, { on (60), off (60) });
        check (run (0.2, { on (61) }) == 0.0f, "one cuts off the other in its group");
        run (0.1, { on (60), off (60) });
        set (m.key (61)->group, 3);
        check (run (0.2, { on (61) }) > 0.01f, "but not in another group");
        run (0.2, { juce::MidiMessage::allSoundOff (1) });

        // Listening, and what replaces what
        m.strike (60);
        check (run (0.2) > 0.01f && isPlaying(), "it can be heard without playing a key");
        m.hush (60);
        check (run (0.2) == 0.0f, "and stopped");
        run (0.1, { on (60), off (60) });
        m.remove (60);
        check (run (0.1) == 0.0f && ! m.isUsed (60) && m.key (60)->mode.choiceIndex() == 0, "taken off its key it falls silent");
        m.import ({ mine.getChildFile ("notes.txt") }, 70); wait (m);
        check (! m.isUsed (70) && m.status().contains ("notes.txt"), "what isn't audio is refused: " + m.status());
        m.import ({ high, tiny }, 127); wait (m);
        check (m.isUsed (127) && m.status().isNotEmpty(), "and what doesn't fit is mentioned");

        // Kept with the sound
        m.key (61)->tune.set (0.75f);
        const auto saved = c.saveState();
        {
            Chain other; effectsOff (other);
            other.loadState (*saved);
            check (&other.instrument() == &other.player() && other.player().nameOf (61) == "tiny" && other.player().key (61)->tune.get() == 0.75f && other.player().key (61)->group.choiceIndex() == 3, "saved and loaded");
            check (render (other, 0.1, 0.2, 48000.0, 256, { 127 }).peak > 0.01f, "and plays");
            auto copy = *saved;
            auto* e = copy.getChildByAttribute ("id", "player")->getChildByName ("Key");
            e->setAttribute ("file", "../../secret.flac");
            other.loadState (copy);
            check (other.player().status().contains ("missing"), "a recording that isn't there is mentioned, and no other folder is looked in");
        }

        // In a song: wakes to be listened to, goes on while a loop runs, and ends with its part
        {
            Song song;
            song.prepare (48000.0, 256);
            auto& part = *song.current().keysplit.parts().front();
            effectsOff (part.chain);
            part.chain.loadState (*saved);
            auto& p = part.chain.player();
            set (p.key (61)->mode, PlayerModule::loopOnOff);
            juce::AudioBuffer<float> out (2, 256);
            const auto play = [&] (double seconds, std::vector<juce::MidiMessage> first = {})
            {
                auto peak = 0.0f, start = 0.0f;
                for (int i = 0; i < (int) (seconds * 48000 / 256); ++i)
                {
                    juce::MidiBuffer midi;
                    if (i == 0) for (auto& e : first) midi.addEvent (e, 0);
                    out.clear();
                    song.render (out, midi);
                    peak = out.getMagnitude (0, 256);
                    if (i < 8) start = juce::jmax (start, peak);
                }
                return std::pair (start, peak);
            };
            play (5.0);
            check (part.isAsleep(), "an idle kit sleeps");
            play (0.1, { juce::MidiMessage::controllerEvent (1, 1, 90) });
            p.strike (62); // only 10 ms long
            check (play (0.2).first > 0.005f, "it wakes to be listened to, from the very beginning");
            play (6.0, { on (61), off (61) });
            check (! part.isAsleep() && play (0.1).second > 0.005f, "it stays awake while a loop runs");
            auto& before = song.current();
            auto* next = song.addLayout();
            check (next != nullptr, "there is room for a layout");
            if (next != nullptr) song.select (*next);
            play (5.0);
            song.removeLayout (before);
            check (play (12.0).second == 0.0f, "a loop ends when its layout is removed");
        }

        // On screen
        {
            PlayerPanel panel (m);
            panel.setSize (1000, 480);
            check (panel.chosen() == 61, "the panel begins with the first key in use");
            run (0.05, { on (64), off (64) });
            waitFor ([&] { return panel.chosen() == 64; }); // as soon as the screen looks, which a busy build machine may put off
            check (panel.chosen() == 64, "playing a key picks it");
            check (panel.isInterestedInFileDrag ({ high.getFullPathName() }) && ! panel.isInterestedInFileDrag ({ mine.getChildFile ("notes.txt").getFullPathName() }), "it takes audio files");
            // Moving: key 61 is the third white key's left neighbour, found by asking for it
            const auto placeOf = [&] (int n)
            {
                for (int x = 0; x < 1000; ++x)
                {
                    const juce::Point<int> p (x, 60);
                    panel.beginDrag (61); panel.dragOver (p, false);
                    const auto there = panel.keyUnder (p) == n;
                    panel.endDrag ({ -50, -50 }, false); // dropped nowhere
                    if (there) return p;
                }
                return juce::Point<int> (-1, -1);
            };
            const auto tuned = m.key (61)->tune.get();
            const auto at70 = placeOf (70), at62 = placeOf (62), at61 = placeOf (61);
            check (m.nameOf (61) == "tiny" && at70.x >= 0, "dropped beside the keys nothing moves");
            panel.beginDrag (61); panel.endDrag (at70, false);
            check (! m.isUsed (61) && m.nameOf (70) == "tiny" && m.key (70)->tune.get() == tuned && m.key (70)->group.choiceIndex() == 3 && m.key (61)->tune.get() == 0.5f && panel.chosen() == 70, "dragged to another key with its settings");
            m.import ({ high }, 61); wait (m);
            panel.beginDrag (70); panel.endDrag (at61, false);
            check (m.nameOf (70) == "high" && m.nameOf (61) == "tiny" && m.key (61)->tune.get() == tuned, "two change places");
            panel.beginDrag (61); panel.endDrag (at62, true);
            check (m.nameOf (61) == "tiny" && m.nameOf (62) == "tiny" && m.key (62)->tune.get() == tuned, "or it is copied");
            panel.choose (70);
            panel.startMoving (true);
            run (0.05, { on (72), off (72) });
            for (int i = 0; i < 100 && m.isUsed (70); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (20); // however busy the machine
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            check (! m.isUsed (70) && m.nameOf (72) == "high" && panel.chosen() == 72, "or it goes to the next key that is played");
            panel.startMoving (true); panel.startMoving (false);
            run (0.05, { on (73), off (73) });
            juce::MessageManager::getInstance()->runDispatchLoopUntil (120);
            check (m.nameOf (72) == "high" && ! m.isUsed (73), "unless that is cancelled");

            panel.filesDropped ({ high.getFullPathName() }, 5, 60); wait (m); // the leftmost key
            check (m.nameOf (21) == "high" && panel.chosen() == 21, "a file can be dropped on a key");
            {
                // Presets: a set of keys under a name, which is also in the list of sounds
                PatchLibrary mineToo (place.getChildFile ("library"));
                const auto key = PatchLibrary::presetKey (m);
                check (key == m.info.id && mineToo.savePreset ("My keys", m).wasOk() && mineToo.presetsOf (key) == juce::StringArray { "My keys" }, "its keys can be kept as a preset");
                m.clear();
                check (waitFor ([&] { return ! m.isUsed (21); }) && mineToo.loadPreset ("My keys", m) && waitFor ([&] { return m.isUsed (21); }) && m.nameOf (21) == "high" && m.nameOf (62) == "tiny", "which brings them back");
                const auto entry = std::find_if (mineToo.entries().begin(), mineToo.entries().end(), [] (const auto& e) { return e.name == "My keys"; });
                Chain other; effectsOff (other);
                check (entry != mineToo.entries().end() && entry->isPreset && mineToo.load ((int) (entry - mineToo.entries().begin()), other) && &other.instrument() == &other.player(), "and is a sound too");
                check (waitFor ([&] { return other.player().isUsed (21); }) && other.player().nameOf (21) == "high", "with its recordings");
                bool hasButton = false;
                panel.onPresets = [&] (juce::Component&) { hasButton = true; };
                for (auto* child : panel.getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->getButtonText() == "Presets" && b->onClick) b->onClick();
                check (hasButton, "its page has a Presets button");
            }
            m.clear();
            check (waitFor ([&] { return ! m.isUsed (21) && ! m.isUsed (127); }), "and all can be cleared");
        }
        { Chain brief; brief.player().import ({ high, tiny }, 10); } // gone before they are copied
        check (SampleStore::ownFolder().getNumberOfChildFiles (juce::File::findFiles) == 3, "no half copies are left");
        SampleStore::patient = false;
        SampleStore::onlyIn = juce::File();
        place.deleteRecursively();
    }

    if (section ("plugins"))
    {
        const auto place = temp.getChildFile ("plugins"), first = place.getChildFile ("first"), second = place.getChildFile ("second");
        for (auto* n : { "Sine", "Refuses", "Some effect", "Crashes when looked at", "Hangs when looked at" }) first.getChildFile (juce::String (n) + ".testplugin").create();
        second.getChildFile ("deeper/Other.testplugin").create();
        second.getChildFile ("Sine.testplugin").create(); // in both
        const auto turn = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        const auto until = [&] (auto isSo) // for up to 30 seconds by the clock, as on macOS a turn can be over at once
        {
            for (const auto end = juce::Time::getMillisecondCounterHiRes() + 30000.0; ! isSo() && juce::Time::getMillisecondCounterHiRes() < end;) turn (10);
            return isSo();
        };

        juce::SharedResourcePointer<PluginList> list;
        PluginList::patience = 3;
        list->setFolders ({ first.getFullPathName(), second.getFullPathName(), place.getChildFile ("not there").getFullPathName() });
        check (list->isScanning() && until ([&] { return ! list->isScanning(); }), "looks in several folders");
        check (list->files().size() == 7, "finds every file: " + juce::String (list->files().size()));
        juce::StringArray names;
        for (const auto& d : list->instruments()) names.add (d.name);
        check (names.joinIntoString (",") == "Refuses,Sine,Other", "those that crash or hang are passed over, effects aren't instruments, and nothing is there twice: " + names.joinIntoString (","));
        if (names.isEmpty()) // then say why, for a machine that can't be looked at directly
        {
            const auto request = temp.getChildFile ("scan.txt");
            request.replaceWithText ("Test\n" + first.getChildFile ("Sine.testplugin").getFullPathName() + "\n");
            juce::ChildProcess p;
            const auto program = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
            const auto started = p.start (juce::StringArray { program.getFullPathName(), "--plugin-scan=" + request.getFullPathName() });
            const auto said = started ? p.readAllProcessOutput() : juce::String();
            std::cout << "scanning by hand: " << program.getFullPathName() << (started ? " started" : " didn't start") << ", ended " << (int) p.getExitCode()
                      << ", said [" << said << "], answer " << (request.withFileExtension ("xml").existsAsFile() ? request.withFileExtension ("xml").loadFileAsString() : juce::String ("missing")) << std::endl;
        }
        const auto sineOf = [&] { for (const auto& d : list->instruments()) if (d.name == "Sine") return d; return juce::PluginDescription(); };
        check (juce::File (sineOf().fileOrIdentifier).getParentDirectory() == first, "the first folder goes first");
        const auto looked = PluginList::looks.load();
        list->setFolders ({ second.getFullPathName(), first.getFullPathName() });
        until ([&] { return ! list->isScanning(); });
        // Counted rather than timed: a busy build machine can be slow at merely walking the folders
        check (juce::File (sineOf().fileOrIdentifier).getParentDirectory() == second && PluginList::looks.load() == looked,
               "in the order of the player, and what is known isn't looked at again: " + juce::String (PluginList::looks.load() - looked) + " looked at");
        {
            PluginList again; // as the program finds it when it is started
            check (again.folders() == list->folders() && again.files().size() == 7 && again.instruments().size() == 3, "all of it is remembered");
        }
        library.rescan();
        check (library.instruments().contains ("Sine") && library.defaultSound ("Sine") >= 0 && library.isPlugin ("Sine") && ! library.isPlugin ("FM Digital"), "they are known with the other instruments");
        {
            PatchBrowser b (library);
            int items = 0;
            for (int i = 0; i < 10000; ++i) if (b.getChildren().size() > 0) break;
            juce::StringArray menu;
            for (auto* x : b.getChildren()) if (auto* box = dynamic_cast<juce::ComboBox*> (x)) for (int i = 0; i < box->getNumItems(); ++i) menu.add (box->getItemText (i));
            items = menu.size();
            check (items > 5 && ! menu.contains ("Sine") && menu.contains ("Plugins..."), "but aren't all in the menu, which can find them: " + menu.joinIntoString (","));
            int listed = 0;
            for (size_t i = 0; i < library.entries().size(); ++i) listed += library.entries()[i].plugin.isNotEmpty() && b.lists ((int) i);
            check (listed == 0, "nor among all sounds");
        }
        {
            PluginPicker picker (true, {}, {});
            check (picker.shown.size() == 3, "the plugin browser has them all");
            for (auto* x : picker.getChildren()) if (auto* t = dynamic_cast<juce::TextEditor*> (x)) t->setText ("nobody sin", true);
            turn (50);
            check (picker.shown.size() == 1 && picker.shown[0].name == "Sine", "and finds one by name and maker");
            for (auto* x : picker.getChildren()) if (auto* t = dynamic_cast<juce::TextEditor*> (x)) t->setText ({}, true);
            turn (50);
            PluginPicker effects (false, {}, {});
            check (effects.shown.size() == 1, "or effects only");
        }

        Chain c; effectsOff (c);
        c.prepare (48000.0, 256);
        auto& m = c.plugin();
        const auto isUp = [&] { return m.isRunning() && m.extraParams().size() == 2; };
        check (library.load (library.defaultSound ("Sine"), c) && &c.instrument() == &m && m.status().startsWith ("Starting"), "one is chosen");
        check (until (isUp) && m.status().isEmpty(), "and starts: " + m.status());
        const auto upAt = juce::Time::getMillisecondCounterHiRes();
        juce::AudioBuffer<float> b (2, 256);
        std::vector<float> heard;
        const auto run = [&] (double seconds, std::vector<juce::MidiMessage> begin = {}, int size = 256)
        {
            auto peak = 0.0f;
            heard.clear();
            for (int done = 0; done < (int) (seconds * 48000.0); done += size)
            {
                juce::MidiBuffer midi;
                if (done == 0) for (auto& e : begin) midi.addEvent (e, 3);
                b.setSize (2, size, false, false, true);
                c.render (b, midi);
                peak = b.getMagnitude (0, size);
                for (int i = 0; i < size; ++i) heard.push_back (b.getSample (0, i));
            }
            return peak;
        };
        const auto hertz = [&] { int n = 0; for (size_t i = 1; i < heard.size(); ++i) n += heard[i - 1] < 0.0f && heard[i] >= 0.0f; return n / ((double) heard.size() / 48000.0); };
        const auto on = [] (int n) { return juce::MidiMessage::noteOn (1, n, 0.8f); };
        const auto off = [] (int n) { return juce::MidiMessage::noteOff (1, n); };
        run (0.1);
        check (std::abs (run (0.5, { on (69) }) - 0.5f) < 0.02f && std::abs (hertz() - 440.0) < 4.0, "it plays: " + juce::String (hertz()));
        check (run (0.2, { off (69) }) == 0.0f, "and stops");
        juce::MidiBuffer exact; exact.addEvent (on (69), 100);
        b.setSize (2, 256); c.render (b, exact);
        check (b.getMagnitude (0, 100) == 0.0f && b.getMagnitude (101, 155) > 0.1f, "without any delay");
        run (0.1, { off (69) });
        check (run (0.0001, { on (69) }, 5000) > 0.4f && std::abs (hertz() - 440.0) < 20.0, "in blocks longer than it can take at once");
        run (0.1, { off (69) });

        // Its controls
        auto* level = m.extraParams()[0]; auto* high = m.extraParams()[1];
        check (level->spec.name == "Level" && level->get() == 0.5f && high->spec.kind == Param::Kind::toggle, "it has controls");
        const auto before = c.saveState()->toString();
        turn (500);
        check (c.saveState()->toString() == before, "nothing counts as changed yet");
        level->set (0.25f); high->set (1.0f);
        run (0.01, { on (69) }); // they reach it in its own time
        until ([&] { return std::abs (run (0.05) - 0.25f) < 0.02f && std::abs (hertz() - 880.0) < 60.0; });
        check (std::abs (run (0.3) - 0.25f) < 0.02f && std::abs (hertz() - 880.0) < 8.0, "they do what they say");
        waitFor ([&] { return level->text().contains ("0.25") && c.saveState()->toString() != before; });
        check (level->text().contains ("0.25") && c.saveState()->toString() != before, "it says so itself, and it is kept: " + level->text());
        run (0.1, { off (69) });
        check (m.recentlyMoved().empty(), "what EasyKeys moves isn't news");
        check (! m.hasWindow() && ! m.isWindowWanted(), "one without a window of its own doesn't open one");
        // What it says about itself in its first second isn't news, so that is waited out: at least that long, however slow
        while (juce::Time::getMillisecondCounterHiRes() - upAt < 1200.0) turn (20);
        run (0.05, { on (TestPlugin::turnsItself) });
        until ([&] { return ! m.recentlyMoved().empty(); });
        check (m.recentlyMoved().size() == 1 && m.recentlyMoved()[0] == high && ! high->isOn(), "what is moved in its window is shown: "
                   + juce::String ((int) m.recentlyMoved().size()) + (high->isOn() ? " on " : " off ") + m.status());
        {
            PluginPanel panel (m);
            panel.setSize (900, 400);
            int knobs = 0;
            for (auto* c : panel.getChildren()) if (auto* v = dynamic_cast<juce::Viewport*> (c)) knobs = v->getViewedComponent()->getNumChildComponents();
            check (knobs == 2, "and nothing else on its page: " + juce::String (knobs)); // a heading and the switch
            for (auto* c : panel.getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == "All controls") b->setToggleState (! b->getToggleState(), juce::sendNotificationSync);
            for (auto* c : panel.getChildren()) if (auto* v = dynamic_cast<juce::Viewport*> (c)) knobs = v->getViewedComponent()->getNumChildComponents();
            check (knobs == 4, "unless all are asked for: " + juce::String (knobs)); // and another heading and the knob
            for (auto* c : panel.getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == "All controls") b->setToggleState (! b->getToggleState(), juce::sendNotificationSync);
        }
        high->set (1.0f);
        turn (500);
        level->learn (Param::codeOf (1, 7));
        level->follow (0.1f); level->follow (0.6f);
        run (0.01, { on (69) });
        until ([&] { return std::abs (run (0.05) - 0.6f) < 0.02f; });
        check (std::abs (run (0.2) - 0.6f) < 0.02f, "a slider on the keyboard moves them");
        run (0.1, { off (69) });

        // It says what it keeps a moment after the last change, in its own time: until then a save has what came before
        const auto kept = [&] (const Module& which)
        {
            std::array<float, 2> v { -1.0f, -1.0f };
            const auto xml = which.saveState();
            std::function<const juce::XmlElement* (const juce::XmlElement&)> find = [&] (const juce::XmlElement& e) -> const juce::XmlElement*
            {
                if (e.hasTagName ("State")) return &e;
                for (auto* x : e.getChildIterator()) if (auto* f = find (*x)) return f;
                return nullptr;
            };
            juce::MemoryBlock m;
            if (auto* st = find (*xml); st != nullptr && m.fromBase64Encoding (st->getAllSubText()) && m.getSize() == 8) memcpy (v.data(), m.getData(), 8);
            return v;
        };
        check (until ([&] { const auto v = kept (m); return std::abs (v[0] - 0.6f) < 0.001f && v[1] == 1.0f; }), "it says what it keeps");
        const auto saved = c.saveState();
        {
            Chain other; effectsOff (other);
            other.prepare (44100.0, 128);
            other.loadState (*saved);
            auto& o = other.plugin();
            check (until ([&] { return o.isRunning() && o.extraParams().size() == 2; }), "a saved one starts");
            check (std::abs (o.extraParams()[0]->get() - 0.6f) < 0.001f && o.extraParams()[1]->isOn() && o.extraParams()[0]->learned.code == Param::codeOf (1, 7), "with its settings and what moves them");
            juce::AudioBuffer<float> x (2, 128); juce::MidiBuffer midi;
            for (int i = 0; i < 40; ++i) other.render (x, midi); // past the change of instrument
            midi.addEvent (on (60), 0);
            other.render (x, midi); midi.clear(); for (int i = 0; i < 20; ++i) other.render (x, midi);
            check (x.getMagnitude (0, 128) > 0.5f, "and plays");
        }

        // What goes wrong in it stays there
        check (run (0.1, { on (TestPlugin::isBroken) }) == 0.0f && [&] { for (auto v : heard) if (! std::isfinite (v)) return false; return true; }(), "nonsense in its sound is taken out");
        PluginLink::patient = false;
        run (0.0001, { on (TestPlugin::isSlow) });
        run (0.0001, { on (69) });
        check (b.getMagnitude (0, 256) == 0.0f, "when it is late there is silence");
        juce::Thread::sleep (500);
        PluginLink::patient = true;
        check (run (0.2) > 0.5f, "but no note is lost");
        run (0.2, { off (69) });
        run (0.0001, { on (TestPlugin::crashes) });
        check (until ([&] { return m.remedy() == Module::Remedy::restartPlugin; }) && m.status().contains ("stopped working"), "a crash is noticed: " + m.status());
        check (run (0.2, { on (69) }) == 0.0f, "and silent");
        m.restart();
        check (until (isUp) && std::abs (m.extraParams()[0]->get() - 0.6f) < 0.001f, "it comes back as it was");
        run (0.1);
        check (std::abs (run (0.2, { on (69) }) - 0.6f) < 0.02f, "and plays on");

        // As an effect
        check (list->effects().size() == 1 && list->effects()[0].name == "Some effect", "effects are found");
        auto* fx = dynamic_cast<PluginModule*> (c.addEffect ("plugin-effect", 0));
        check (fx != nullptr && fx->displayName() == "Plugin" && ! fx->info.isInstrument, "an effect can be a plugin");
        fx->choose (list->effects()[0]);
        check (fx->displayName() == "Some effect", "and goes by its name");
        const auto fxUp = [&] { return fx->isRunning() && fx->extraParams().size() == 2; };
        check (until (fxUp), "it starts: " + fx->status());
        check (std::abs (run (0.3) - 0.6f) < 0.02f, "and lets the sound through");
        fx->extraParams()[0]->set (0.25f);
        until ([&] { return std::abs (run (0.05) - 0.3f) < 0.02f; });
        check (std::abs (run (0.3) - 0.3f) < 0.02f, "and does what it does to it");
        check (until ([&] { return std::abs (kept (*fx)[0] - 0.25f) < 0.001f; }), "and says what it keeps");
        {
            Chain other; effectsOff (other);
            other.loadState (*c.saveState());
            auto* o = dynamic_cast<PluginModule*> (&other.effectAt (0));
            check (o != nullptr && until ([&] { return o->isRunning() && o->extraParams().size() == 2 && std::abs (o->extraParams()[0]->get() - 0.25f) < 0.001f; }), "it is kept in a sound");
        }
        {
            // Presets, which are kept for each plugin apart
            PatchLibrary lib (temp.getChildFile ("plugin presets"));
            const auto key = PatchLibrary::presetKey (*fx), other = PatchLibrary::presetKey (m);
            check (key != other && key.contains (fx->pluginName()) && other.contains (m.pluginName()), "each plugin has presets of its own: " + key + ", " + other);
            check (lib.savePreset ("Quarter", *fx).wasOk() && lib.presetsOf (key) == juce::StringArray { "Quarter" } && lib.presetsOf (other).isEmpty(), "a plugin's settings can be kept as a preset");
            check (std::none_of (lib.entries().begin(), lib.entries().end(), [] (const auto& e) { return e.name == "Quarter"; }), "an effect's is not a sound");
            fx->extraParams()[0]->set (0.75f);
            check (until ([&] { return std::abs (kept (*fx)[0] - 0.75f) < 0.001f; }) && lib.loadPreset ("Quarter", *fx)
                       && until ([&] { return fxUp() && std::abs (fx->extraParams()[0]->get() - 0.25f) < 0.001f; }), "and come back: " + juce::String (fx->extraParams().empty() ? -1.0f : fx->extraParams()[0]->get()));
            check (lib.savePreset ("Loud", m).wasOk(), "an instrument's too");
            const auto entry = std::find_if (lib.entries().begin(), lib.entries().end(), [] (const auto& e) { return e.name == "Loud"; });
            Chain fresh; effectsOff (fresh);
            check (entry != lib.entries().end() && entry->isPreset && lib.load ((int) (entry - lib.entries().begin()), fresh), "which is a sound in the list");
            auto* again = dynamic_cast<PluginModule*> (&fresh.instrument());
            check (again != nullptr && again->pluginName() == m.pluginName() && until ([&] { return again->isRunning() && again->extraParams().size() == 2 && std::abs (again->extraParams()[0]->get() - m.extraParams()[0]->get()) < 0.001f; }),
                   "and brings the plugin with its settings");
        }
        check (until ([&] { return std::abs (run (0.05) - 0.3f) < 0.02f; }), "it plays on as before");
        fx->extraParams()[1]->set (1.0f);
        turn (100);
        check (until ([&] { run (0.01); return fx->remedy() == Module::Remedy::restartPlugin; }), "a crash is noticed: " + fx->status());
        check (std::abs (run (0.3) - 0.6f) < 0.02f, "and the sound goes on as it was");
        check (m.isRunning(), "the instrument is left alone");
        fx->restart();
        check (until (fxUp) && ! fx->extraParams()[1]->isOn() && std::abs (run (0.3) - 0.3f) < 0.02f, "it comes back as it was before");
        c.removeEffect (0);
        check (until ([&] { return ! fx->isRunning(); }), "it ends once it is taken out");
        check (std::abs (run (0.3) - 0.6f) < 0.02f, "and the sound is as before");
        run (0.1, { off (69) });
        PluginLink::patient = false;
        {
            const auto t = juce::Time::getMillisecondCounterHiRes();
            run (0.5, { on (TestPlugin::hangs) });
            // Waiting for it as patiently as when it starts (ten seconds a block) would take far longer than
            // this; how much less is up to the machine, so only that is checked
            check (juce::Time::getMillisecondCounterHiRes() - t < 8000.0, "one that hangs holds nothing up");
        }
        PluginLink::patient = true;
        check (until ([&] { return m.remedy() == Module::Remedy::restartPlugin; }), "and is noticed: " + m.status());
        m.restart();
        check (until (isUp), "and can be restarted");

        // Only while it is wanted
        c.use (c.wave());
        check (until ([&] { return ! m.isRunning(); }), "it ends when another instrument is chosen");
        c.use (m);
        check (until (isUp) && std::abs (m.extraParams()[0]->get() - 0.6f) < 0.001f, "and is as it was afterwards");
        library.load (library.defaultSound ("Refuses"), c);
        check (until ([&] { return m.remedy() == Module::Remedy::restartPlugin; }) && m.status().contains ("doesn't want to"), "one that can't be loaded says why: " + m.status());
        {
            auto strange = *saved;
            for (auto* e : strange.getChildWithTagNameIterator ("Module"))
                if (e->getStringAttribute ("id") == "plugin") for (auto* d : e->getChildIterator()) if (d->hasTagName ("PLUGIN")) { d->setAttribute ("name", "Evil"); d->setAttribute ("file", first.getChildFile ("Sine.testplugin").getFullPathName()); }
            c.loadState (strange);
            check (m.remedy() == Module::Remedy::findPlugin && ! m.isRunning() && c.saveState()->toString().contains ("Evil"), "a song can't start what isn't in the folders, but keeps what it had: " + m.status());
        }
        {
            Song song; AudioHost host (song); SongLibrary songs (temp);
            MainView view (song, host, library, songs, nullptr);
            for (const auto& d : list->instruments()) if (d.name == "Sine") view.playPlugin (d);
            auto& p = view.selectedPart().chain.plugin();
            check (until ([&] { return p.isRunning() && p.extraParams().size() == 2; }), "chosen on screen");
            int controls = 0;
            song.forEachControl ([&] (Param& x) { controls += x.spec.name == "Octave up"; });
            check (controls == 1, "its controls can be learned");
            auto* extra = view.addLayout (true);
            auto& copy = extra->keysplit.parts().front()->chain.plugin();
            check (until ([&] { return copy.isRunning(); }), "a copied layout has one of its own");
            list->setFolders ({ first.getFullPathName() });
            until ([&] { return ! list->isScanning(); }); turn (50);
            check (! library.instruments().contains ("Other") && p.isRunning(), "a folder can be taken away while playing");
        }
        list->setFolders ({});
        until ([&] { return ! list->isScanning(); });
        library.rescan();
        check (library.instruments().indexOf ("Sine") < 0, "without folders there are none");
       #if JUCE_LINUX
        c.use (c.wave());
        check (until ([] { return juce::File ("/dev/shm").findChildFiles (juce::File::findFiles, false, "*ek*").isEmpty(); }), "no shared memory is left behind");
       #endif
        place.deleteRecursively();
    }

    if (section ("CLAP and LV2 plugins"))
    {
        const auto turn = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        const auto until = [&] (auto isSo) // for up to 30 seconds by the clock, as on macOS a turn can be over at once
        {
            for (const auto end = juce::Time::getMillisecondCounterHiRes() + 30000.0; ! isSo() && juce::Time::getMillisecondCounterHiRes() < end;) turn (10);
            return isSo();
        };
        const auto place = temp.getChildFile ("clap"), file = place.getChildFile ("deeper/Test.clap");
        file.getParentDirectory().createDirectory();
        check (juce::File (EK_TEST_CLAP).copyFileTo (file), "the test plugin is there");
        place.getChildFile ("Not a plugin.clap").replaceWithText ("nothing");
        place.getChildFile ("A folder.clap").createDirectory();

        {
            juce::AudioPluginFormatManager all;
            PluginWorker::addFormats (all);
            juce::StringArray names;
            for (auto* f : all.getFormats()) names.add (f->getName());
            check (names.contains ("VST3") && names.contains ("LV2") && names.contains ("CLAP"), "VST3, LV2 and CLAP plugins can be used: " + names.joinIntoString (","));
            const auto kept = PluginList::settings;
            PluginList::settings = temp.getChildFile ("Older plugins.xml");
            PluginList::settings.replaceWithText ("<Plugins><Folder path=\"/somewhere/vst3\"/></Plugins>");
            {
                const auto isLinux = (juce::SystemStats::getOperatingSystemType() & juce::SystemStats::Linux) != 0; // JUCE_LINUX is only defined on Linux
                PluginList older;
                check (older.folders()[0] == "/somewhere/vst3" && older.folders().contains (juce::File ("~/.clap").getFullPathName()) == isLinux, "a list of folders from before LV2 and CLAP gains their usual ones: " + older.folders().joinIntoString (";"));
                older.setFolders ({ "/somewhere/vst3", "/elsewhere" });
            }
            {
                PluginList later;
                check (later.folders().joinIntoString (";") == "/somewhere/vst3;/elsewhere", "but only once, so they can be taken away: " + later.folders().joinIntoString (";"));
            }
            PluginList::settings = kept;
           #if JUCE_LINUX
            check (PluginList::usualFolders().contains (juce::File ("~/.clap").getFullPathName()) && PluginList::usualFolders().contains (juce::File ("~/.lv2").getFullPathName()), "and are looked for where they are usually put");
           #endif
        }

        ClapFormat format;
        const auto paths = format.searchPathsForPlugins (juce::FileSearchPath (place.getFullPathName()), true, false);
       #if JUCE_MAC
        const auto expected = 3; // there a plugin is a folder, a bundle
       #else
        const auto expected = 2;
       #endif
        check (paths.size() == expected && paths.contains (file.getFullPathName()), "CLAP files are found, and folders named so aren't: " + paths.joinIntoString (","));
        juce::OwnedArray<juce::PluginDescription> found;
        format.findAllTypesForFile (found, place.getChildFile ("Not a plugin.clap").getFullPathName());
        check (found.isEmpty(), "a file that isn't one is passed over");
        format.findAllTypesForFile (found, file.getFullPathName());
        check (found.size() == 2 && found[0]->name == "Test sine" && found[0]->isInstrument && found[0]->category == "Instrument|Synth" && found[0]->manufacturerName == "Nobody"
                   && found.getLast()->name == "Test louder" && ! found.getLast()->isInstrument && found.getLast()->category == "Fx|Delay" && found[0]->uniqueId != found.getLast()->uniqueId,
               "each plugin in a file is known");

        // Played here, on threads like those of the program plugins run in
        juce::AudioPluginFormatManager formats;
        formats.addFormat (std::make_unique<ClapFormat>());
        juce::String problem;
        auto sine = formats.createPluginInstance (*found[0], 48000.0, 256, problem);
        check (sine != nullptr, "one starts: " + problem);
        const auto savedBy = [] (juce::AudioPluginInstance& p)
        {
            juce::MemoryBlock m;
            p.getStateInformation (m);
            std::array<float, 5> v {};
            if (m.getSize() == sizeof (v)) memcpy (v.data(), m.getData(), sizeof (v));
            return v;
        };
        if (sine != nullptr)
        {
            const auto& ps = sine->getParameters();
            check (ps.size() == 2 && ps[0]->getName (32) == "Level" && ps[1]->isBoolean() && dynamic_cast<juce::HostedAudioProcessorParameter*> (ps[0])->getParameterID() == "7", "with its controls");
            check (ps[0]->getCurrentValueAsText() == "50 %" && ps[1]->getText (1.0f, 16) == "On", "which are set as it says, in its words: " + ps[0]->getCurrentValueAsText());
            check (sine->getTotalNumInputChannels() == 0 && sine->getTotalNumOutputChannels() == 2 && sine->acceptsMidi() && ! sine->hasEditor(), "an instrument has an output only");
            sine->prepareToPlay (48000.0, 256);
            juce::AudioBuffer<float> b (2, 256);
            std::vector<float> heard;
            const auto play = [&] (juce::AudioPluginInstance& p, int blocks, std::vector<juce::MidiMessage> begin = {}, float input = 0.0f)
            {
                auto peak = 0.0f;
                heard.clear();
                std::thread ([&]
                {
                    for (int i = 0; i < blocks; ++i)
                    {
                        juce::MidiBuffer midi;
                        if (i == 0) for (auto& e : begin) midi.addEvent (e, 3);
                        for (int ch = 0; ch < 2; ++ch) juce::FloatVectorOperations::fill (b.getWritePointer (ch), input, 256);
                        const juce::ScopedLock l (p.getCallbackLock());
                        p.processBlock (b, midi);
                        peak = b.getMagnitude (0, 256);
                        for (int s = 0; s < 256; ++s) heard.push_back (b.getSample (0, s));
                    }
                }).join();
                return peak;
            };
            const auto hertz = [&] { int n = 0; for (size_t i = 1; i < heard.size(); ++i) n += heard[i - 1] < 0.0f && heard[i] >= 0.0f; return n / ((double) heard.size() / 48000.0); };
            const auto on = [] (int n) { return juce::MidiMessage::noteOn (1, n, 0.8f); };
            const auto firstPeak = play (*sine, 100, { on (69) }); // half a second, to count the waves in
            check (std::abs (firstPeak - 0.5f) < 0.02f && std::abs (hertz() - 440.0) < 4.0, "it plays: " + juce::String (firstPeak) + ", " + juce::String (hertz()) + " Hz");
            check (play (*sine, 4, { juce::MidiMessage::noteOff (1, 69) }) == 0.0f, "and stops");
            ps[0]->setValueNotifyingHost (0.25f);
            check (std::abs (play (*sine, 40, { on (69) }) - 0.25f) < 0.02f, "its controls are passed on");
            struct Heard final : juce::AudioProcessorParameter::Listener
            {
                void parameterValueChanged (int, float v) override { last = v; ++times; }
                void parameterGestureChanged (int, bool) override {}
                std::atomic<float> last { -1.0f };
                std::atomic<int> times { 0 };
            } heardMoving;
            ps[1]->addListener (&heardMoving);
            play (*sine, 2, { on (5) });
            check (heardMoving.times == 1 && heardMoving.last == 1.0f && ps[1]->getValue() == 1.0f, "what it moves itself is heard");
            ps[1]->removeListener (&heardMoving);
            check (std::abs (play (*sine, 40, { on (69) }) - 0.25f) < 0.02f && std::abs (hertz() - 880.0) < 8.0, "and is what it plays: " + juce::String (hertz()));
            turn (300);
            for (int i = 0; i < 100 && savedBy (*sine)[3] <= 2.0f; ++i) turn (20); // however busy the machine
            const auto v = savedBy (*sine);
            check (v[0] == 0.25f && v[1] == 1.0f, "its settings are saved");
            check (v[2] == 0.0f, "everything is asked of it from the thread CLAP says: " + juce::String (v[2]) + " mistakes");
            check (v[3] > 2.0f && v[4] >= 1.0f, "it is given the timers and calls it asks for: " + juce::String (v[3]) + " ticks, " + juce::String (v[4]) + " calls");
            {
                juce::MemoryBlock m;
                sine->getStateInformation (m);
                auto again = formats.createPluginInstance (*found[0], 48000.0, 256, problem);
                again->setStateInformation (m.getData(), (int) m.getSize());
                check (again->getParameters()[0]->getValue() == 0.25f && again->getParameters()[1]->getValue() == 1.0f, "and come back in another");
                again->prepareToPlay (44100.0, 128);
                again->releaseResources();
                again->prepareToPlay (48000.0, 256);
                again = nullptr;
            }
            sine->releaseResources();
            check (savedBy (*sine)[2] == 0.0f, "and when it stops");
            sine = nullptr;
        }
        if (auto louder = formats.createPluginInstance (*found.getLast(), 48000.0, 256, problem))
        {
            check (louder->getTotalNumInputChannels() == 2 && ! louder->acceptsMidi(), "an effect has an input");
            louder->prepareToPlay (48000.0, 256);
            juce::AudioBuffer<float> b (2, 256);
            juce::MidiBuffer none;
            std::thread ([&]
            {
                for (int ch = 0; ch < 2; ++ch) juce::FloatVectorOperations::fill (b.getWritePointer (ch), 0.3f, 256);
                louder->processBlock (b, none);
            }).join();
            check (std::abs (b.getSample (1, 100) - 0.3f) < 0.001f, "and does what it does to it");
            check (savedBy (*louder)[2] == 0.0f, "on the right threads");
        }
        else check (false, "an effect starts: " + problem);

        // In the program plugins run in, as the player would choose one
        {
            juce::SharedResourcePointer<PluginList> list;
            list->setFolders ({ place.getFullPathName() });
            check (until ([&] { return ! list->isScanning(); }), "the folder is looked in");
            check (list->instruments().size() == 1 && list->instruments()[0].name == "Test sine" && list->effects().size() == 1, "CLAP plugins are in the plugin list");
            library.rescan();
            Chain c; effectsOff (c);
            c.prepare (48000.0, 256);
            auto& m = c.plugin();
            check (library.load (library.defaultSound ("Test sine"), c) && until ([&] { return m.isRunning() && m.extraParams().size() == 2; }), "one starts in its own program: " + m.status());
            juce::AudioBuffer<float> b (2, 256);
            auto peak = 0.0f;
            for (int i = 0; i < 80; ++i)
            {
                juce::MidiBuffer midi;
                if (i == 20) midi.addEvent (juce::MidiMessage::noteOn (1, 69, 0.8f), 0);
                c.render (b, midi);
                peak = b.getMagnitude (0, 256);
            }
            check (std::abs (peak - 0.5f) < 0.02f, "and plays: " + juce::String (peak));
            const auto before = c.saveState()->toString();
            m.extraParams()[0]->set (0.25f);
            const auto kept = until ([&] { return c.saveState()->toString() != before; }); // from its program, however slow the machine
            check (kept && m.extraParams()[0]->text() == "25 %", "and its settings are kept: " + m.extraParams()[0]->text());
            c.use (c.wave());
            check (until ([&] { return ! m.isRunning(); }), "and ends when it isn't wanted");
            list->setFolders ({});
            until ([&] { return ! list->isScanning(); });
            library.rescan();
        }
        place.deleteRecursively();
    }

    if (section ("MIDI learn"))
    {
        const auto cc = [] (int c, int v, int channel = 1) { return juce::MidiMessage::controllerEvent (channel, c, v); };
        {
            float v = -1;
            check (Param::codeOf (cc (7, 127), v) == Param::codeOf (1, 7) && v == 1.0f, "a volume slider");
            check (Param::codeOf (cc (123, 0), v) < 0 && Param::codeOf (juce::MidiMessage::noteOn (1, 60, 1.0f), v) < 0, "commands and keys aren't learned");
            check (Param::codeOf (cc (64, 127), v) == Param::codeOf (1, 64) && Param::isSustainPedal (Param::codeOf (1, 64)) && ! Param::isSustainPedal (Param::codeOf (1, 7)), "the sustain pedal is, for buttons and switches");
            const juce::uint8 master[] { 0x7f, 0x7f, 4, 1, 0, 127 }, other[] { 0x7e, 0x7f, 9, 1, 0, 0 };
            check (Param::codeOf (juce::MidiMessage::createSysExMessage (master, 6), v) == Param::codeOf (1, Param::masterVolume) && v == 1.0f, "nor is a master volume slider forgotten");
            check (Param::codeOf (juce::MidiMessage::createSysExMessage (other, 6), v) < 0, "but no other message of that kind");
            check (Param::nameOfController (Param::codeOf (1, 7)) == "Volume (CC 7)" && Param::nameOfController (Param::codeOf (3, 74)) == "CC 74 (channel 3)", "they have names");
        }
        {
            Param p (Param::percent ("x", "X", 0.5f));
            p.learn (Param::codeOf (1, 7));
            p.follow (0.1f); p.follow (0.3f);
            check (p.get() == 0.5f && strayController (p) == 0.3f, "a value waits for the slider, without a jump");
            p.follow (0.6f); check (p.get() == 0.6f && strayController (p) < 0.0f, "is picked up when that passes it");
            p.follow (0.0f); check (p.get() == 0.0f, "and then follows, however fast");
            p.set (0.8f); p.follow (0.1f); check (p.get() == 0.8f, "until something else moves it");
            p.follow (1.0f); check (p.get() == 1.0f, "and so on");
            Param t (Param::toggle ("t", "T", false));
            t.learn (Param::codeOf (1, 20));
            t.follow (1.0f); const auto first = t.isOn(); t.follow (0.0f); const auto released = t.isOn(); t.follow (1.0f);
            check (first && released && ! t.isOn(), "each press of a button switches");
            t.learned.isLatching = true;
            t.follow (1.0f); const auto down = t.isOn(); t.follow (0.0f);
            check (down && ! t.isOn(), "or it does as the button says");
            Param c (Param::choice ("c", "C", { "a", "b", "c", "d", "e" }, 0));
            c.learn (Param::codeOf (1, 7));
            c.follow (0.0f); c.follow (0.52f); check (c.choiceIndex() == 2, "a slider picks from a list");
        }

        Song song; AudioHost host (song); SongLibrary songs (temp);
        PatchLibrary library (temp.getChildFile ("learn-sounds"));
        MainView view (song, host, library, songs, nullptr);
        // For that long by the clock: on macOS a console program's runDispatchLoopUntil() can return at once,
        // before the screen has looked at the controllers
        // And until it has looked, however late a busy machine is: 30 times a second, so at least once between two turns of something slower
        struct Looks : juce::Timer { int count = 0; void timerCallback() override { ++count; } } looks;
        looks.startTimer (40);
        const auto turn = [&looks] (int ms)
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            const auto before = looks.count;
            const auto since = [start] { return juce::Time::getMillisecondCounterHiRes() - start; };
            while (since() < ms || (looks.count < before + 2 && since() < 5000.0)) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        };
        const auto sweep = [&] (int c, int to) { for (int v : { 0, 40, 80, 127, 64, to }) host.noteMoved (cc (c, v)); turn (60); };
        std::function<juce::Component* (juce::Component&, const Param&)> find = [&] (juce::Component& c, const Param& p) -> juce::Component*
        {
            for (auto* x : c.getChildren())
            {
                if (auto* k = dynamic_cast<ParamControl*> (x); k != nullptr && &k->controlled() == &p && x->isVisible()) return x;
                if (auto* f = find (*x, p)) return f;
            }
            return nullptr;
        };
        auto& learn = view.learning();
        view.playInstrument (PatchLibrary::waveName);
        auto& part = view.selectedPart();
        auto& volume = part.chain.wave().param ("volume");
        const auto start = volume.get();
        sweep (7, 10);
        check (volume.get() == start, "nothing is connected by itself");
        juce::Component* knob = nullptr;
        for (int page = 0; page < (int) part.chain.wave().panel().size() && knob == nullptr; ++page)
        {
            view.show (part.chain.wave(), page);
            knob = find (view, volume);
        }
        check (knob != nullptr, "the knob is on screen");
        learn.open (knob);
        check (learn.isOpen() && learn.message().contains ("Now move"), "asks for a movement");
        host.noteMoved (cc (7, 60)); host.noteMoved (cc (7, 61)); turn (60);
        check (volume.learned.code < 0, "a tremble isn't one");
        host.noteMoved (cc (7, 70)); turn (60);
        check (waitFor ([&] { return volume.learned.code == Param::codeOf (1, 7) && learn.message().contains ("Volume (CC 7)"); }), "connects: " + learn.message());
        sweep (7, 100);
        check (std::abs (volume.get() - 100.0f / 127.0f) < 0.001f, "and moves it");
        host.noteMoved (cc (7, 100, 2)); sweep (74, 5);
        check (std::abs (volume.get() - 100.0f / 127.0f) < 0.001f, "other controllers don't");

        // One slider for two things at once
        auto* main = find (view, host.mainVolume);
        check (main != nullptr, "the main volume can be connected");
        learn.choose (main);
        host.noteMoved (cc (7, 0));
        waitFor ([&] { return host.mainVolume.learned.code == Param::codeOf (1, 7) && learn.message().contains ("also moves Volume"); });
        check (host.mainVolume.learned.code == Param::codeOf (1, 7) && learn.message().contains ("also moves Volume"), "says what else it moves: " + learn.message());
        learn.close();
        sweep (7, 64);
        waitFor ([&] { return std::abs (host.mainVolume.get() - 64.0f / 127.0f) < 0.001f && std::abs (volume.get() - 64.0f / 127.0f) < 0.001f; });
        check (std::abs (host.mainVolume.get() - 64.0f / 127.0f) < 0.001f && std::abs (volume.get() - 64.0f / 127.0f) < 0.001f, "one slider moves both");
        host.mainVolume.forget();
        sweep (7, 127);
        check (std::abs (host.mainVolume.get() - 64.0f / 127.0f) < 0.001f, "disconnected it stays");

        // Only the layout that is played, and copies keep what they had
        auto* second = view.addLayout (true);
        check (second != nullptr, "a second layout");
        view.selectLayout (1);
        auto& other = song.current().keysplit.parts().front()->chain.wave().param ("volume");
        check (&other != &volume && other.learned.code == volume.learned.code, "a copy of a layout is connected like the first");
        sweep (7, 20);
        check (std::abs (other.get() - 20.0f / 127.0f) < 0.001f && volume.get() == 1.0f, "only the current layout follows");
        song.level.learn (Param::codeOf (1, 11)); song.current().level.learn (Param::codeOf (2, 12));

        const auto saved = song.saveState();
        {
            Song again;
            check (again.loadState (*saved, 1), "loads");
            check (again.current().keysplit.parts().front()->chain.wave().param ("volume").learned.code == Param::codeOf (1, 7)
                   && again.level.learned.code == Param::codeOf (1, 11) && again.current().level.learned.code == Param::codeOf (2, 12), "saved with the song");
            check (again.saveState()->toString() == saved->toString(), "and the same again");
            again.clear();
            int left = 0;
            again.forEachControl ([&] (Param& p) { left += p.learned.code >= 0; });
            check (left == 0, "a new song starts without");
        }
        {
            auto& now = *song.current().keysplit.parts().front();
            view.playInstrument (PatchLibrary::fmName); view.playInstrument (PatchLibrary::waveName);
            check (now.chain.wave().param ("volume").learned.code >= 0, "another sound of the same instrument stays connected");
            auto& keys = song.current().keysplit;
            auto* extra = keys.addPart();
            extra->chain.wave().param ("volume").learn (Param::codeOf (1, 7));
            extra->param ("level").learn (Param::codeOf (1, 7));
            keys.removePart (*extra);
            auto* reused = keys.addPart();
            check (reused->chain.wave().param ("volume").learned.code < 0 && reused->param ("level").learned.code < 0, "a new sound starts unconnected");
        }
        juce::XmlElement bad ("x"); bad.setAttribute ("cc", 99999999);
        Param p (Param::percent ("x", "X", 0.5f)); p.loadLearned (bad, "cc");
        check (p.learned.code < 0, "nonsense in a file is ignored");

        // The sustain pedal as a footswitch
        const auto pedal = [&] (int v) { host.receive (cc (64, v)); turn (60); };
        view.selectLayout (0);
        auto& first = view.selectedPart();
        juce::Component* firstKnob = nullptr;
        for (int page = 0; page < (int) first.chain.wave().panel().size() && firstKnob == nullptr; ++page)
        {
            view.show (first.chain.wave(), page);
            firstKnob = find (view, first.chain.wave().param ("volume"));
        }
        learn.open (firstKnob);
        pedal (127); pedal (0);
        check (! Param::isSustainPedal (first.chain.wave().param ("volume").learned.code) && ! host.pedalIsSwitch, "a knob doesn't take the sustain pedal, which sustains as before");
        auto* nextButton = find (view, view.stepParam (1));
        check (nextButton != nullptr, "Next is on screen");
        learn.choose (nextButton);
        pedal (127);
        learn.close();
        pedal (0);
        check (waitFor ([&] { return view.stepParam (1).learned.code == Param::codeOf (1, 64) && host.pedalIsSwitch; }), "Next can follow it, and then it doesn't sustain");
        host.hasQueued(); // what it let go of
        const auto layoutBefore = song.indexOf (song.current());
        host.receive (cc (64, 127));
        check (! host.hasQueued(), "nothing of it reaches the sounds");
        host.receive (cc (1, 10));
        check (host.hasQueued(), "unlike the rest of the keyboard");
        host.receive (cc (64, 0)); turn (60);
        check (waitFor ([&] { return song.indexOf (song.current()) == layoutBefore + 1; }), "a press steps on");

        auto& fx = view.selectedPart().chain.effectAt (0);
        view.show (fx);
        auto* lamp = find (view, fx.onOff);
        check (lamp != nullptr, "an effect's switch can be connected");
        learn.open (lamp);
        pedal (127);
        learn.close();
        pedal (0);
        const auto wasOn = fx.enabled.load();
        pedal (127);
        waitFor ([&] { return fx.onOff.learned.code == Param::codeOf (1, 64) && fx.enabled != wasOn; });
        check (fx.onOff.learned.code == Param::codeOf (1, 64) && fx.enabled != wasOn, "and the pedal switches it");
        pedal (0);
        check (fx.enabled != wasOn, "once for each press");
        check (fx.saveState()->hasAttribute ("onCc"), "which is kept with the sound");
        {
            auto copy = view.selectedPart().chain.effectAt (0).saveState();
            fx.forgetLearned();
            check (fx.onOff.learned.code < 0, "it can be forgotten");
            fx.loadState (*copy);
            check (fx.onOff.learned.code == Param::codeOf (1, 64), "and comes back with it");
        }
        auto* arp = view.selectedPart().chain.arpeggiator();
        arp->param ("hold").learn (Param::codeOf (1, 21));
        host.noteMoved (cc (21, 127)); turn (60); host.noteMoved (cc (21, 0)); turn (60);
        check (waitFor ([&] { return arp->param ("hold").isOn(); }), "the arpeggiator's hold follows a button");
        arp->param ("hold").forget(); arp->param ("hold").set (0.0f);

        view.stepParam (1).forget();
        fx.onOff.forget();
        check (waitFor ([&] { return ! host.pedalIsSwitch; }), "with nothing following it, the pedal sustains again");
    }

    if (section ("every knob is whole on every panel"))
    {
        Song song; AudioHost host (song); SongLibrary songs (temp);
        MainView view (song, host, library, songs, nullptr);
        view.setSize (1280, 800);
        auto& c = view.selectedPart().chain;
        // Each knob is a knob's height, wide enough to be a knob and not a dot, and inside what holds it
        std::function<void (juce::Component&, const juce::String&)> inspect = [&] (juce::Component& parent, const juce::String& where)
        {
            for (auto* child : parent.getChildren())
            {
                if (! child->isVisible()) continue;
                if (dynamic_cast<Knob*> (child) != nullptr)
                {
                    const auto b = child->getBounds();
                    // Its dial is as wide as it can be above the 20 pixels of its name; squeezed to a line, it is a dot of 4
                    const auto dial = juce::jmin (b.getWidth(), b.getHeight() - 20) - 6;
                    check (dial >= 24 && parent.getLocalBounds().contains (b),
                           where + ": " + child->getTitle() + " is a whole knob " + b.toString());
                }
                else if (dynamic_cast<Switch*> (child) != nullptr || dynamic_cast<Selector*> (child) != nullptr)
                    check (parent.getLocalBounds().contains (child->getBounds()) && child->getHeight() >= 24 && child->getWidth() >= 26, where + ": there is room for " + child->getTitle() + " " + child->getBounds().toString());
                else inspect (*child, where);
            }
        };
        const auto look = [&] (Module& m, int page)
        {
            view.show (m, page);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            inspect (view, m.info.id + " page " + juce::String (page + 1));
        };
        for (Module* m : std::initializer_list<Module*> { &c.synth(), &c.sampler(), &c.fm(), &c.vocoder(), &c.organ(), &c.ladder(), &c.clav(),
                                                         &c.wave(), &c.supersaw(), &c.bassLine(), &c.monoSynth(), &c.vintagePoly(),
                                                         &c.fmMatrix(), &c.grandPoly(), &c.morphLead(), &c.hyperSynth(), &c.patchSynth(),
                                                         &c.pinSynth(), &c.duoSynth(), &c.atomic(), &c.binaural(), &c.computerChip(), &c.console8(), &c.console16(), &c.pipeOrgan(), &c.piano(), &c.guitar(), &c.bass(), &c.voice(), &c.player() })
            for (int p = 0; p < (int) m->panel().size(); ++p) look (*m, p);
        const auto before = c.saveState();
        while (c.numEffects() > 0) c.removeEffect (0);
        for (auto& t : Chain::effectTypes())
        {
            if (t.id == "plugin-effect") continue;
            if (c.numEffects() == Chain::maxEffects) c.removeEffect (0);
            if (auto* e = c.addEffect (t.id, c.numEffects()))
                for (int p = 0; p < (int) e->panel().size(); ++p) look (*e, p);
        }
        c.loadState (*before);
    }

    if (section ("keysplit and mixer on screen"))
    {
        using Keys = juce::Range<int>;
        check (Keysplit::rowsFor ({ Keys (0, 60), Keys (60, 128), Keys (30, 70), Keys (0, 30), Keys (70, 71) }) == std::vector<int> ({ 0, 0, 1, 1, 1 }), "sounds that don't overlap share a row");

        Song song; AudioHost host (song); SongLibrary songs (temp);
        MainView view (song, host, library, songs, nullptr);
        view.setSize (1280, 800);
        const auto wait = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (80); };
        auto& split = song.current().keysplit;

        // Nothing may be squeezed or cut off, whatever else is on the screen
        std::function<void (juce::Component&, const juce::String&)> inspect = [&] (juce::Component& c, const juce::String& where)
        {
            for (auto* child : c.getChildren())
            {
                if (! child->isVisible()) continue;
                const auto isControl = dynamic_cast<juce::Slider*> (child) != nullptr || dynamic_cast<juce::Button*> (child) != nullptr;
                if (isControl && child->getComponentID() != "scroll")
                {
                    check (c.getLocalBounds().contains (child->getBounds()) && child->getWidth() >= 26 && child->getHeight() >= 26, where + ": room for " + child->getTitle() + " " + child->getBounds().toString());
                    if (dynamic_cast<Knob*> (child) != nullptr) check (child->getHeight() >= Knob::height, where + ": knobs are whole");
                    for (auto* other : c.getChildren())
                        if (other != child && other->isVisible()) check (! other->getBounds().intersects (child->getBounds()), where + ": nothing on top of " + child->getTitle());
                }
                else if (dynamic_cast<juce::ScrollBar*> (child) == nullptr) inspect (*child, where);
            }
        };
        const auto inspectPages = [&] (const juce::String& when)
        {
            for (auto s : { MainView::Screen::keysplit, MainView::Screen::parts })
            {
                view.showScreen (s); wait();
                for (auto* page : view.getChildren()[0]->getChildren())
                    if (page->isVisible() && (dynamic_cast<SplitView*> (page) != nullptr || dynamic_cast<PartMixer*> (page) != nullptr || dynamic_cast<PartTabs*> (page) != nullptr)) inspect (*page, when);
            }
        };
        inspectPages ("one sound");
        view.setTrack (temp.getChildFile ("not there.wav")); wait();
        while (view.addPart (PartTabs::NewPart::layer) != nullptr) {}
        inspectPages ("full, with a backing track");
        view.setTrack ({});

        // Dragging on the map
        while (split.parts().size() > 2) split.removePart (*split.parts().back());
        auto &a = *split.parts()[0], &b = *split.parts()[1];
        a.setRange (0, 59); b.setRange (60, 127);
        view.select (a); view.showSplit (true); wait();
        std::function<juce::Component* (juce::Component&)> findMap = [&] (juce::Component& c) -> juce::Component*
        {
            if (c.getComponentID() == "key map") return &c;
            for (auto* child : c.getChildren()) if (auto* m = findMap (*child)) return m;
            return nullptr;
        };
        auto* map = findMap (view);
        check (map != nullptr && map->getHeight() > 100, "there is a map");
        const auto mouse = [&] (juce::Point<float> at, juce::Point<float> from)
        {
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 0.5f, 0, 0, 0, 0, map, map, juce::Time(), from, juce::Time(), 1, at != from);
        };
        const auto dragged = [&] (juce::Point<float> from, juce::Point<float> to) { map->mouseDown (mouse (from, from)); map->mouseDrag (mouse (to, from)); wait(); map->mouseUp (mouse (to, from)); wait(); };
        const auto y = (float) map->getHeight() - 15.0f; // both are in the row next to the keys
        dragged ({ (float) map->getWidth() - 20.0f, y }, { (float) map->getWidth() - 200.0f, y });
        check (&view.selectedPart() == &b && b.lowKey() == 60 && b.highKey() < 108 && b.highKey() > 90, "a bar's end can be dragged: " + juce::String (b.highKey()));
        check (a.lowKey() == 0 && a.highKey() == 59, "and the other stays");
        for (int k = 21; k < 108; ++k)
        {
            // Through the map: every key has a place of its own there
            b.setRange (k, k); a.setRange (k + 1, k + 1);
            check (split.rows() == std::vector<int> ({ 0, 0 }), "neighbours share a row");
        }
        a.setRange (0, 59); b.setRange (60, 127); wait();
        dragged ({ (float) map->getWidth() - 400.0f, y }, { (float) map->getWidth() - 400.0f, y });
        check (b.lowKey() == 60 && b.highKey() == 127, "a click moves nothing");
        b.setRange (70, 80); wait();
        host.lastNote = -1;
        view.showScreen (MainView::Screen::parts); wait();
        auto* gone = &b;
        split.removePart (*gone); view.select (a); wait();
        check (split.parts().size() == 1, "a sound can be removed with the mixer open");
        view.showScreen (MainView::Screen::sound);
    }

    if (section ("control by other programs"))
    {
        const auto folder = temp.getChildFile ("control");
        PatchLibrary lib (folder.getChildFile ("Sounds"));
        Song song; AudioHost host (song); SongLibrary songs (folder.getChildFile ("Songs"));
        MainView view (song, host, lib, songs, nullptr);
        view.setSize (1280, 800);
        const auto ask = [&] (const juce::String& json) { juce::var v; juce::JSON::parse (json, v); return view.control (v); };
        const auto ok = [&] (const juce::String& json) { const auto r = ask (json); if (! (bool) r["ok"]) std::cout << "  " << json << ": " << r["error"].toString() << std::endl; return (bool) r["ok"]; };
        check (! view.controlAllowed(), "off until the player allows it");

        auto r = ask (R"({"do": "status"})");
        check (r["ok"] && r["parts"].size() == 1 && r["layouts"].size() == 1, "says what is there");
        check (ask (R"({"do": "help"})")["commands"].size() > 10 && ! ask (R"({"do": "fly"})")["ok"], "says what it can do, and refuses what it can't");
        check (ok (R"({"do": "play-sound", "name": "Low Drone"})") && view.selectedPart().chain.instrument().info.id == "pin" && view.selectedPart().soundName == "Low Drone",
               "plays a sound by its name");
        check (ask (R"({"do": "sounds", "instrument": "Pin Synth"})")["found"] == juce::var ((int) pinSynthSounds().size()), "lists the sounds of an instrument");
        check (ok (R"({"do": "set", "param": "cutoff", "value": 800})") && std::abs (view.selectedPart().chain.instrument().param ("cutoff").natural() - 800.0f) < 5.0f,
               "sets a knob in the units on the panel");
        check (ok (R"({"do": "set", "param": "mode", "value": "Legato"})") && view.selectedPart().chain.instrument().param ("mode").choiceIndex() == 2, "a choice by its name");
        check (ok (R"({"do": "set", "param": "drone", "value": false})") && ! view.selectedPart().chain.instrument().param ("drone").isOn(), "a switch");
        check (! ask (R"({"do": "set", "param": "nonsense", "value": 1})")["ok"] && ! ask (R"({"do": "set", "param": "cutoff", "value": "loud"})")["ok"], "nonsense is refused");
        check (ok (R"({"do": "set", "module": "song", "param": "tempo", "value": 133})") && song.tempo.natural() == 133.0f, "the song's tempo");
        check (ok (R"({"do": "set", "module": "part", "param": "low", "value": 36})") && view.selectedPart().lowKey() == 36, "a part's keys");
        check (view.isEdited(), "the song shows that it has changed");

        const auto effects = view.selectedPart().chain.numEffects();
        check (ok (R"({"do": "add-effect", "type": "delay"})") && view.selectedPart().chain.numEffects() == effects + 1
               && ask (R"({"do": "modules"})")["modules"].size() == effects + 3, "adds an effect");
        {
            const auto added = juce::String (effects + 1);
            const auto first = ask ("{\"do\": \"params\", \"module\": " + added + "}")["params"][0]["id"].toString();
            check (first.isNotEmpty() && ok ("{\"do\": \"set\", \"module\": " + added + ", \"param\": \"" + first + "\", \"normalised\": 0.25}")
                   && std::abs (view.selectedPart().chain.effectAt (effects).param (first).get() - 0.25f) < 0.01f, "sets an effect's settings");
        }
        check (ok ("{\"do\": \"switch\", \"module\": " + juce::String (effects + 1) + ", \"on\": false}") && ! view.selectedPart().chain.effectAt (effects).enabled, "switches it off");
        check (ok ("{\"do\": \"remove-effect\", \"position\": " + juce::String (effects + 1) + "}") && view.selectedPart().chain.numEffects() == effects, "and takes it out");

        check (ok (R"({"do": "add-part", "where": "left"})") && song.current().keysplit.parts().size() == 2, "adds a part");
        {
            auto* second = song.current().keysplit.parts()[1];
            check (ok (R"({"do": "move-part", "part": 2, "to": 1})") && song.current().keysplit.parts()[0] == second
                       && ! ask (R"({"do": "move-part", "to": 3})")["ok"], "moves a part, but only to a place there is");
        }
        check (ok (R"({"do": "remove-part", "part": 1})") && song.current().keysplit.parts().size() == 1 && ! ask (R"({"do": "remove-part", "part": 1})")["ok"], "removes one, but not the last");
        check (ok (R"({"do": "add-layout"})") && song.layouts().size() == 2 && &song.current() == song.layouts()[1], "adds a layout");
        check (ok (R"({"do": "rename-layout", "name": "Chorus"})") && song.layouts()[1]->name == "Chorus", "renames it");
        check (ok (R"({"do": "move-layout", "to": 1})") && song.layouts()[0]->name == "Chorus", "moves it");
        check (ok (R"({"do": "select-layout", "layout": 2})") && &song.current() == song.layouts()[1], "selects one");
        check (ok (R"({"do": "remove-layout", "layout": 1})") && song.layouts().size() == 1 && song.layouts()[0]->name != "Chorus", "removes one");

        check (ok (R"({"do": "save-sound", "name": "Mine"})") && lib.exists ("Mine", false) && view.selectedPart().soundName == "Mine", "saves a sound");
        check (ok (R"({"do": "save-preset", "name": "Dark"})") && ! ask (R"({"do": "save-preset", "name": "Dark"})")["ok"]
               && ok (R"({"do": "save-preset", "name": "Dark", "replace": true})"), "saves a preset, and only replaces one when told to");
        check (ask (R"({"do": "presets"})")["presets"].size() == 1 && ok (R"({"do": "load-preset", "name": "Dark"})"), "lists and loads presets");

        check (! ask (R"({"do": "new-song"})")["ok"], "won't throw away changes unless told to");
        check (ok (R"({"do": "save-song", "name": "Controlled"})") && songs.exists ("Controlled") && ! view.isEdited(), "saves the song");
        check (ok (R"({"do": "new-song"})") && song.name.isEmpty(), "starts a new one");
        check (ok (R"({"do": "open-song", "name": "Controlled"})") && song.name == "Controlled" && song.tempo.natural() == 133.0f, "opens a song");
        check (ask (R"({"do": "songs"})")["songs"].size() == 1, "lists the songs");
    }
    {
        // Over the network: only from this computer, only with the key, and the key's file goes when it stops
        const auto info = temp.getChildFile ("control-test.json");
        ControlServer server (info, [] (const juce::var& r)
        {
            juce::DynamicObject::Ptr o = new juce::DynamicObject();
            o->setProperty ("heard", r["do"]);
            return juce::var (o.get());
        });
        check (server.start().wasOk() && info.existsAsFile() && server.port() > 0, "starts, and says where");
       #if ! JUCE_WINDOWS
        struct stat st {};
        check (::stat (info.getFullPathName().toRawUTF8(), &st) == 0 && (st.st_mode & 077) == 0, "only this user can read the key");
       #endif
        const auto where = juce::JSON::parse (info);
        const auto key = where["key"].toString();
        check (key.length() == 64 && key.containsOnly ("0123456789abcdef") && (int) where["port"] == server.port(), "a long random key");
        const auto send = [&] (const juce::String& line)
        {
            juce::StreamingSocket s;
            juce::String got;
            if (! s.connect ("127.0.0.1", server.port(), 3000)) return got;
            const auto bytes = line.toStdString() + "\n";
            s.write (bytes.data(), (int) bytes.size());
            waitFor ([&]
            {
                if (s.waitUntilReady (true, 0) == 1)
                {
                    char b[4096];
                    const auto n = s.read (b, (int) sizeof (b), false);
                    if (n <= 0) return true;
                    got += juce::String::fromUTF8 (b, n);
                }
                return got.endsWith ("\n");
            }, 10000);
            return got;
        };
        auto reply = juce::JSON::parse (send ("{\"key\": \"" + key + "\", \"do\": \"hello\"}"));
        check (reply["ok"] && reply["heard"] == juce::var ("hello"), "answers with the key");
        reply = juce::JSON::parse (send ("{\"key\": \"" + key.replaceCharacter (key[0], key[0] == 'a' ? 'b' : 'a') + "\", \"do\": \"hello\"}"));
        check (! reply["ok"] && reply["heard"].isVoid(), "not without it");
        check (! juce::JSON::parse (send ("GET / HTTP/1.1"))["ok"], "nor to a web page");
        server.stop();
        check (! info.exists() && ! server.isRunning(), "stops, and its key is gone");
    }

    if (section ("inputs on screen"))
    {
        Song song; AudioHost host (song); SongLibrary songs (temp);
        MainView view (song, host, library, songs, nullptr);
        view.setSize (1280, 800);
        const auto wait = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (80); };
        view.showScreen (MainView::Screen::mixer);
        auto* in = view.addInput (AudioInput::Kind::voice);
        view.edit (*in); wait();
        const auto sound = view.selectedPart().soundName;
        view.keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
        check (view.selectedPart().soundName == sound, "arrow keys leave the hidden sound alone");
        view.addLayout (true); wait();
        song.select (*song.layouts()[0]); view.selectLayout (1); wait();
        view.addPart (PartTabs::NewPart::layer); wait();
        view.edit (*in); view.showSplit (true); wait(); view.showSplit (false);
        view.edit (*in); view.removeInput (*in); wait();
        check (song.inputs().empty(), "an input can be removed while its effects are on show");
        view.showScreen (MainView::Screen::mixer);
        for (int i = 0; i < 4; ++i) view.addInput (AudioInput::Kind::guitar);
        while (! song.inputs().empty()) { view.removeInput (*song.inputs()[0]); wait(); }
        for (int i = 0; i < 3; ++i) view.addLayout (false);
        wait();
        song.removeLayout (*song.layouts()[1]); view.selectLayout (0); wait();

        // The vocoder says what it lacks, and a button puts it right
        for (int i = 0; i < (int) library.entries().size(); ++i)
            if (library.entries()[(size_t) i].vocoder == 0) library.load (i, view.selectedPart().chain);
        view.select (view.selectedPart());
        song.prepare (48000, 256);
        juce::AudioBuffer<float> out (2, 256);
        const auto press = [&] (const juce::String& text)
        {
            for (int i = 0; i < 20; ++i) song.render (out, {});
            juce::MessageManager::getInstance()->runDispatchLoopUntil (400); // for one that should go to have gone
            juce::TextButton* found = nullptr;
            const std::function<void (juce::Component&)> look = [&] (juce::Component& x)
            {
                for (auto* child : x.getChildren())
                    if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->isVisible() && b->getButtonText() == text) found = b;
                    else look (*child);
            };
            waitFor ([&] { found = nullptr; look (view); return found != nullptr; }); // the screen looks in its own time
            if (found != nullptr) found->triggerClick();
            wait();
            return found != nullptr;
        };
        check (press ("Add a microphone") && song.inputs().size() == 1 && song.inputs()[0]->param ("mute").isOn() && ! song.inputsLive, "the vocoder's button adds a muted voice");
        check (press ("Switch inputs live") && song.inputsLive, "and the next one switches it on");
        check (! press ("Add a microphone") && ! press ("Switch inputs live"), "after which there is none");
        song.stopped();
    }

    if (section ("every panel control names a real parameter"))
    {
        Chain c;
        Chain forInput (Chain::Source::audioInput);
        std::vector<Module*> all { &c.synth(), &c.sampler(), &c.fm(), &c.vocoder(), &c.organ(), &c.ladder(), &c.clav(), &c.wave(), &forInput.input() };
        Chain more; // a sound holds only so many
        for (auto* x : { &c, &more }) while (x->numEffects() > 0) x->removeEffect (0);
        for (auto& t : Chain::effectTypes())
        {
            auto* into = c.numEffects() < 8 ? &c : &more;
            all.push_back (into->addEffect (t.id, into->numEffects()));
            check (all.back() != nullptr, "there is room for " + t.id);
        }
        all.erase (std::remove (all.begin(), all.end(), nullptr), all.end());
        for (auto* m : all)
        {
            juce::StringArray shown;
            for (auto& page : m->panel()) for (auto& row : page.rows) for (auto& s : row)
            {
                std::vector<Control> controls;
                for (auto& line : s.lines) controls.insert (controls.end(), line.begin(), line.end());
                for (auto& line : s.grid) for (auto& cell : line)
                {
                    controls.insert (controls.end(), cell.controls.begin(), cell.controls.end());
                    for (auto& id : cell.graph.watched) check (m->findParam (id) != nullptr, m->info.id + " graph " + id);
                }
                if (s.corner.param.isNotEmpty()) controls.push_back (s.corner);
                for (auto& line : s.grid)
                {
                    int across = 0;
                    for (auto& cell : line) across += cell.span;
                    check (across == (int) s.columns.size(), m->info.id + " fills its columns: " + s.title);
                }
                for (auto& k : controls)
                {
                    check (k.onlyWhen.isEmpty() || m->findParam (k.onlyWhen) != nullptr, m->info.id + " " + k.param + " follows " + k.onlyWhen);
                    if (auto* p = m->findParam (k.param)) check (k.brief.isEmpty() || k.brief.size() == p->spec.steps, m->info.id + " has a brief name for each " + k.param);
                    check (m->findParam (k.param) != nullptr, m->info.id + " " + k.param);
                    check (! shown.contains (k.param), m->info.id + " shows twice: " + k.param);
                    shown.add (k.param);
                }
                for (auto& id : s.graph.bars) { check (m->findParam (id) != nullptr && ! shown.contains (id), m->info.id + " drawbar " + id); shown.add (id); }
                for (auto& id : s.graph.watched) check (m->findParam (id) != nullptr, m->info.id + " graph " + id);
                if (s.graph.curve)
                    for (float x = 0; x <= 1.0f; x += 0.01f)
                        check (std::isfinite (s.graph.curve (x)), m->info.id + " graph is finite");
            }
            for (auto* p : m->params())
            {
                check (shown.contains (p->spec.id), m->info.id + " hides " + p->spec.id);
                check (p->text().isNotEmpty(), m->info.id + " no text for " + p->spec.id);
            }
        }
    }

    if (section ("every factory sound"))
    {
        Chain c; effectsOff (c);
        int silent = 0, loud = 0, count = 0;
        float maxPeak = 0;
        std::vector<float> peaks;
        const auto start = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            if (e.zipIndex < 0) continue; // sampled, and only there if its recordings are installed
            const auto name = e.category + "/" + e.name;
            check (library.load (i, c), "loads " + name);
            auto r = render (c, 1.0, 1.5);
            ++count;
            check (r.finite, "finite " + name);
            if (r.peak < 1.0e-3f) { ++silent; std::cout << "quiet: " << name << " " << r.peak << std::endl; }
            if (r.peak > 1.0f) ++loud;
            maxPeak = juce::jmax (maxPeak, r.peak);
            peaks.push_back (r.peak);
            c.prepare (48000, 256);
            juce::AudioBuffer<float> b (2, 256); juce::MidiBuffer m; m.addEvent (juce::MidiMessage::allSoundOff (1), 0);
            c.render (b, m);
        }
        const auto secs = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;
        std::sort (peaks.begin(), peaks.end());
        std::cout << count << " sounds, typical peak " << peaks[peaks.size() / 2] << ", " << silent << " quiet, " << loud << " peak over 0 dBFS, loudest " << maxPeak
                  << ", average CPU " << 100.0 * secs / (count * 1.5) << "% of one core" << std::endl;
        check (count == 621, "all 621 factory sounds are listed");
        check (silent < 10, "almost none are silent");
    }

    if (section ("effects"))
    for (auto* id : { "compressor", "wah", "drive", "eq", "phaser", "chorus", "rotary", "tremolo", "delay", "reverb" })
    {
        Chain c; effectsOff (c);
        // The FM synth plays the same every time, so any difference is the effect's doing
        c.fm().load (DxVoice());
        c.use (c.fm());
        const auto difference = [] (const Render& x, const Render& y)
        {
            float d = 0;
            for (size_t i = 0; i < x.left.size(); ++i) d = juce::jmax (d, std::abs (x.left[i] - y.left[i]));
            return d;
        };
        render (c, 0.5, 1.0);
        const auto dry = render (c, 0.5, 1.0);
        auto& fx = effect (c, id);
        check (difference (dry, render (c, 0.5, 1.0)) < 1.0e-4f, "plays the same twice");
        fx.enabled = true;
        if (juce::String (id) == "eq") fx.param ("low").set (1.0f);
        const auto wet = render (c, 0.5, 1.0);
        check (wet.finite && difference (dry, wet) > 0.005f, juce::String (id) + " changes the sound");
        c.use (c.synth());
        std::cout << id << ": rms " << dry.rms << " -> " << wet.rms << std::endl;

        for (float v : { 0.0f, 1.0f }) // extremes must stay stable and die away
            for (double sr : { 44100.0, 96000.0 })
            {
                for (auto* p : fx.params()) p->set (v);
                const auto r = render (c, 0.5, 3.0, sr, 64);
                check (r.finite && r.peak < 20.0f, juce::String (id) + " stable at " + juce::String (v) + ", peak " + juce::String (r.peak));
            }
    }
    {
        Chain c; effectsOff (c);
        auto& rv = effect (c, "reverb"); rv.enabled = true; rv.param ("mix").set (1.0f);
        const auto r = render (c, 0.3, 8.0);
        check (r.tail < 2.0e-3f, "2 s reverb has died away after 8 s: " + juce::String (r.tail, 6));
    }

    if (section ("compressor, wah, phaser and tremolo"))
    {
        /** Runs an effect by itself over something, half a second for settling first. */
        const auto through = [] (Module& m, auto signal, double seconds, std::vector<std::pair<int, int>> controls = {})
        {
            m.enabled = true;
            m.prepare (48000, 64);
            std::vector<float> left, right;
            juce::AudioBuffer<float> b (2, 64);
            for (int k = 0; k < juce::roundToInt (seconds * 750); ++k)
            {
                juce::MidiBuffer midi;
                if (k == 0) for (auto [cc, v] : controls) midi.addEvent (juce::MidiMessage::controllerEvent (1, cc, v), 0);
                for (int i = 0; i < 64; ++i) { const auto x = (float) signal (k * 64 + i); b.setSample (0, i, x); b.setSample (1, i, x); }
                m.process (b, midi);
                left.insert (left.end(), b.getReadPointer (0), b.getReadPointer (0) + 64);
                right.insert (right.end(), b.getReadPointer (1), b.getReadPointer (1) + 64);
            }
            return std::pair (left, right);
        };
        const auto rms = [] (const std::vector<float>& x, double from, double to)
        {
            double s = 0; const auto a = (size_t) (from * 48000), b = juce::jmin (x.size(), (size_t) (to * 48000));
            for (auto i = a; i < b; ++i) s += x[i] * x[i];
            return std::sqrt (s / (double) (b - a));
        };
        const auto tone = [] (double hz, double size) { return [=] (int i) { return size * std::sin (juce::MathConstants<double>::twoPi * hz * i / 48000.0); }; };
        const auto db = [] (double g) { return 20.0 * std::log10 (g); };
        const auto set = [] (Module& m, const char* id, float natural) // in the units on the panel
        {
            auto& p = m.param (id); float lo = 0, hi = 1;
            for (int i = 0; i < 24; ++i) { const auto mid = 0.5f * (lo + hi); (p.spec.toNatural (mid) < natural ? lo : hi) = mid; }
            p.set (hi);
        };

        auto comp = createCompressor();
        set (*comp, "threshold", -20); set (*comp, "ratio", 4); set (*comp, "makeup", 0);
        const auto change = [&] (double level) { const auto size = std::pow (10.0, level / 20.0); return db (rms (through (*comp, tone (500, size), 1.5).first, 1.0, 1.5) / (size * std::sqrt (0.5))); };
        check (std::abs (change (-40)) < 0.1, "leaves soft sounds alone");
        check (std::abs (change (0) + 15.0) < 1.0, "turns loud ones down by its ratio: " + juce::String (change (0)) + " dB"); // 20 over, a quarter stays
        check (std::abs (change (-10) + 7.5) < 1.0, "and those in between: " + juce::String (change (-10)) + " dB");

        auto trem = createTremolo();
        set (*trem, "rate", 5); trem->param ("depth").set (1.0f);
        auto [l, r] = through (*trem, tone (1000, 0.5), 2.0);
        int dips = 0; bool low = false; double least = 1, most = 0;
        for (double t = 1.0; t < 2.0; t += 0.005)
        {
            const auto now = rms (l, t, t + 0.005); least = juce::jmin (least, now); most = juce::jmax (most, now);
            if (now < 0.1 && ! low) { ++dips; low = true; } else if (now > 0.25) low = false;
        }
        check (dips == 5 && least < 0.02 && most > 0.3 && l == r, "pulses five times a second: " + juce::String (dips));
        trem->param ("kind").set (0.5f);
        std::tie (l, r) = through (*trem, tone (1000, 0.5), 1.2);
        double together = 0; for (double t = 1.0; t < 1.2; t += 0.005) together = juce::jmax (together, juce::jmin (rms (l, t, t + 0.005), rms (r, t, t + 0.005)));
        check (rms (l, 1.0, 1.2) > 0.2 && rms (r, 1.0, 1.2) > 0.2 && together < 0.3, "or goes from side to side");

        auto wah = createWah();
        wah->param ("mode").set (0.5f); set (*wah, "position", 0); set (*wah, "amount", 100);
        const auto at = [&] (double hz, int pedal, int cc) { return rms (through (*wah, tone (hz, 0.2), 0.6, { { cc, pedal } }).first, 0.4, 0.6); };
        for (int cc : { 1, 4, 11 })
            check (at (330, 0, cc) > 2.0 * at (2640, 0, cc) && at (2640, 127, cc) > 2.0 * at (330, 127, cc), "the pedal moves the peak, controller " + juce::String (cc));
        wah->param ("mode").set (0.0f);
        const auto loud = through (*wah, tone (2000, 0.5), 0.5).first, soft = through (*wah, tone (2000, 0.005), 0.5).first;
        check (rms (loud, 0.3, 0.5) / 0.5 > 2.0 * rms (soft, 0.3, 0.5) / 0.005, "playing harder opens it");

        auto phaser = createPhaser();
        phaser->param ("depth").set (0.0f); phaser->param ("feedback").set (0.0f);
        double deepest = 1.0, highest = 0.0;
        for (double hz = 150; hz < 5000; hz *= 1.03) { const auto g = rms (through (*phaser, tone (hz, 0.2), 0.3).first, 0.2, 0.3) / (0.2 * std::sqrt (0.5)); deepest = juce::jmin (deepest, g); highest = juce::jmax (highest, g); }
        check (deepest < 0.12 && highest > 0.9 && highest < 1.5, "has notches: from " + juce::String (deepest) + " to " + juce::String (highest));
        phaser->param ("depth").set (1.0f); phaser->param ("feedback").set (1.0f); phaser->param ("stages").set (1.0f);
        const auto wild = through (*phaser, tone (300, 0.8), 4.0).first;
        check (*std::max_element (wild.begin(), wild.end()) < 6.0f, "holds together with full feedback");

        // Every control may be moved while playing
        for (auto* m : { comp.get(), trem.get(), wah.get(), phaser.get() })
        {
            for (auto* p : m->params()) p->reset();
            m->prepare (48000, 64);
            const auto play = [&] (bool turning)
            {
                juce::Random rnd (4);
                juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
                float before = 0, step = 0;
                for (int k = 0; k < 3000; ++k)
                {
                    for (int i = 0; i < 64; ++i) { const auto x = (float) tone (150, 0.3) (k * 64 + i); b.setSample (0, i, x); b.setSample (1, i, x); }
                    if (turning && k % 60 == 0 && k > 0) for (auto* p : m->params()) if (p->spec.id != "peak" && p->spec.id != "makeup") p->set (rnd.nextFloat());
                    m->process (b, none);
                    for (int i = 0; i < 64; ++i) { if (k > 100) step = juce::jmax (step, std::abs (b.getSample (0, i) - before)); before = b.getSample (0, i); }
                }
                return step;
            };
            const auto calm = play (false), busy = play (true);
            std::cout << m->info.id << ": largest sample step steady " << calm << ", while turning everything " << busy << std::endl;
            check (busy < 0.06f, m->info.id + " is click-free");
        }
    }

    if (section ("distortion models"))
    {
        const auto run = [] (Module& m, double hz, double size, double seconds = 0.6)
        {
            m.enabled = true;
            m.prepare (48000, 64);
            std::vector<float> left, right;
            juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
            for (int k = 0; k < juce::roundToInt (seconds * 750); ++k)
            {
                for (int i = 0; i < 64; ++i)
                {
                    const auto x = (float) (size * std::sin (juce::MathConstants<double>::twoPi * hz * (k * 64 + i) / 48000.0));
                    b.setSample (0, i, x); b.setSample (1, i, x);
                }
                m.process (b, none);
                left.insert (left.end(), b.getReadPointer (0), b.getReadPointer (0) + 64);
                right.insert (right.end(), b.getReadPointer (1), b.getReadPointer (1) + 64);
            }
            return std::pair (left, right);
        };
        const auto rms = [] (const std::vector<float>& x, double from, double to)
        {
            double s = 0; const auto a = (size_t) (from * 48000), b = juce::jmin (x.size(), (size_t) (to * 48000));
            for (auto i = a; i < b; ++i) s += x[i] * x[i];
            return std::sqrt (s / (double) (b - a));
        };

        auto d = createDrive();
        check (d->info.id == "drive" && d->info.name == "Distortion", "is called Distortion, and saved as it always was");
        check (d->param ("model").choiceIndex() == 0 && d->param ("model").text() == "Tube", "tube by default, as before");
        {
            // A save from before the models has none, and must stay a tube
            auto older = d->saveState();
            older->removeAttribute ("model");
            for (auto* c : older->getChildIterator()) if (c->getStringAttribute ("id") == "model") { older->removeChildElement (c, true); break; }
            d->param ("model").set (1.0f);
            d->loadState (*older);
            check (d->param ("model").choiceIndex() == 0, "an older save stays a tube");
        }
        std::vector<std::vector<float>> outputs;
        const auto models = d->param ("model").spec.steps;
        check (models == 6, "has six models");
        for (int k = 0; k < models; ++k)
        {
            d->apply ({ { "model", (float) k }, { "amount", 20 } });
            const auto [l, r] = run (*d, 220, 0.5);
            const auto level = rms (l, 0.3, 0.6);
            const auto peak = *std::max_element (l.begin(), l.end(), [] (float a, float b) { return std::abs (a) < std::abs (b); });
            check (std::isfinite (level) && level > 0.05 && level < 1.5 && std::abs (peak) < 3.0f && l == r,
                   d->param ("model").text() + " plays at a sensible level: " + juce::String (level));
            outputs.push_back (l);
        }
        for (int a = 0; a < models; ++a)
            for (int b = a + 1; b < models; ++b)
            {
                float most = 0;
                for (size_t i = 24000; i < outputs[(size_t) a].size(); ++i) most = juce::jmax (most, std::abs (outputs[(size_t) a][i] - outputs[(size_t) b][i]));
                check (most > 0.02f, "model " + juce::String (a) + " and " + juce::String (b) + " sound different");
            }
        // Each model goes through zero when nothing is played, whatever the asymmetry
        for (int k = 0; k < models; ++k)
            for (float bias : { 0.0f, 0.5f, 1.0f })
                check (std::abs (distortionShape (k, 0.0f, 4.0f, bias)) < 1.0e-5f, "model " + juce::String (k) + " is silent in silence");

        // Changing the model while playing is crossfaded
        d->apply ({ { "amount", 24 } });
        d->prepare (48000, 64);
        juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
        float before = 0, step = 0;
        for (int k = 0; k < 1500; ++k)
        {
            for (int i = 0; i < 64; ++i) { const auto x = 0.3f * std::sin (juce::MathConstants<float>::twoPi * 110.0f * (float) (k * 64 + i) / 48000.0f); b.setSample (0, i, x); b.setSample (1, i, x); }
            if (k % 100 == 50) d->param ("model").set ((float) ((k / 100) % models) / (float) (models - 1));
            d->process (b, none);
            for (int i = 0; i < 64; ++i) { if (k > 20) step = juce::jmax (step, std::abs (b.getSample (0, i) - before)); before = b.getSample (0, i); }
        }
        check (step < 0.25f, "changing the model doesn't click: " + juce::String (step));
        check (d->factoryPresets().size() >= 6, "has ready-made presets");
        for (const auto& p : d->factoryPresets()) { d->apply (p.settings); check (std::isfinite (rms (run (*d, 330, 0.3).first, 0.3, 0.6)), p.name + " plays"); }
    }

    if (section ("reverb controls"))
    {
        const auto impulse = [] (Module& m, double seconds, int clickAt = 0)
        {
            m.enabled = true;
            m.prepare (48000, 64);
            std::vector<float> left, right;
            juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
            for (int k = 0; k < juce::roundToInt (seconds * 750); ++k)
            {
                b.clear();
                if (k == clickAt) { b.setSample (0, 0, 1.0f); b.setSample (1, 0, 1.0f); }
                m.process (b, none);
                left.insert (left.end(), b.getReadPointer (0), b.getReadPointer (0) + 64);
                right.insert (right.end(), b.getReadPointer (1), b.getReadPointer (1) + 64);
            }
            return std::pair (left, right);
        };
        const auto energy = [] (const std::vector<float>& x, double from, double to)
        {
            double s = 0; const auto a = (size_t) (from * 48000), b = juce::jmin (x.size(), (size_t) (to * 48000));
            for (auto i = a; i < b; ++i) s += x[i] * x[i];
            return s;
        };
        const auto firstSound = [] (const std::vector<float>& x, size_t after)
        {
            for (size_t i = after; i < x.size(); ++i) if (std::abs (x[i]) > 1.0e-4f) return (double) i / 48000.0;
            return 99.0;
        };
        /** How much of the sound is above 4 kHz, by a crude difference filter. */
        const auto brightness = [] (const std::vector<float>& x)
        {
            double all = 0, high = 0;
            for (size_t i = 1; i < x.size(); ++i) { all += x[i] * x[i]; const auto dx = x[i] - x[i - 1]; high += dx * dx; }
            return high / juce::jmax (1.0e-12, all);
        };

        auto rv = createReverb();
        rv->apply ({ { "mix", 1.0f }, { "predelay", 0 } });
        const auto plain = impulse (*rv, 1.5).first;
        for (auto* id : { "type", "highcut", "color", "bellGain", "width", "modulation", "early", "ducking", "follow" })
            check (rv->param (id).get() == rv->param (id).getDefaultValue(), juce::String ("starts where it changes nothing: ") + id);
        check (rv->param ("type").text() == "Hall", "a hall by default, as before");

        // The types differ
        std::vector<std::vector<float>> byType;
        for (int t = 0; t < 4; ++t) { rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "type", (float) t } }); byType.push_back (impulse (*rv, 1.5).first); }
        for (int a = 0; a < 4; ++a)
            for (int b = a + 1; b < 4; ++b)
            {
                double diff = 0; for (size_t i = 0; i < byType[0].size(); ++i) diff += std::abs (byType[(size_t) a][i] - byType[(size_t) b][i]);
                check (diff > 1.0, "types " + juce::String (a) + " and " + juce::String (b) + " sound different");
            }
        {
            // Two that start alike: a reverb's slow wobble carries on from one use to the next
            auto a = createReverb(), b = createReverb();
            a->apply ({ { "mix", 1.0f }, { "predelay", 0 } });
            b->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "type", 0 }, { "color", 0 }, { "width", 100 }, { "early", 0 }, { "ducking", 0 } });
            check (impulse (*a, 1.5).first == impulse (*b, 1.5).first, "the hall is the reverb it always was");
        }

        // Low-pass and color darken it; a raised bell adds
        rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "highcut", 1500 } });
        check (brightness (impulse (*rv, 1.5).first) < 0.5 * brightness (plain), "the low-pass darkens it");
        rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "color", -100 } });
        const auto dark = brightness (impulse (*rv, 1.5).first);
        rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "color", 100 } });
        const auto bright = brightness (impulse (*rv, 1.5).first);
        check (dark < brightness (plain) && bright > brightness (plain), "color goes from dark to bright: " + juce::String (dark) + " " + juce::String (bright));
        rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "bellGain", 12 } });
        check (energy (impulse (*rv, 1.5).first, 0, 1.5) > 1.3 * energy (plain, 0, 1.5), "a raised bell makes it louder");

        // Width
        rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "width", 0 } });
        const auto [ml, mr] = impulse (*rv, 1.0);
        float apart = 0; for (size_t i = 0; i < ml.size(); ++i) apart = juce::jmax (apart, std::abs (ml[i] - mr[i]));
        check (apart < 1.0e-5f, "no width is mono");

        // Early reflections come before the tail
        rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "early", 1.0f }, { "size", 0.5f } });
        const auto early = impulse (*rv, 1.0).first;
        check (energy (early, 0, 0.03) > 2.0 * energy (plain, 0, 0.03), "early reflections arrive early");

        // Pre-delay at the song's tempo: a sixteenth at 120 bpm is 125 ms
        const auto soonest = firstSound (plain, 0);
        rv->apply ({ { "mix", 1.0f }, { "follow", 3 } });
        rv->clock.tempo = 120.0;
        const auto late = firstSound (impulse (*rv, 1.0).first, 0) - soonest;
        check (late > 0.12 && late < 0.13, "pre-delay follows the tempo: " + juce::String (late));

        // Ducking: quieter while playing, back once it stops
        const auto withNotes = [&] (float duck)
        {
            rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "ducking", duck } });
            rv->enabled = true;
            rv->prepare (48000, 64);
            std::vector<float> out;
            juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
            for (int k = 0; k < 1500; ++k) // a note for a second, then silence
            {
                for (int i = 0; i < 64; ++i) { const auto x = k < 750 ? 0.3f * std::sin (juce::MathConstants<float>::twoPi * 440.0f * (float) (k * 64 + i) / 48000.0f) : 0.0f; b.setSample (0, i, x); b.setSample (1, i, x); }
                rv->process (b, none);
                out.insert (out.end(), b.getReadPointer (0), b.getReadPointer (0) + 64);
            }
            return out;
        };
        const auto open = withNotes (0.0f), ducked = withNotes (1.0f);
        check (energy (ducked, 0.5, 1.0) < 0.1 * energy (open, 0.5, 1.0), "ducks while playing");
        check (energy (ducked, 1.6, 2.0) > 0.5 * energy (open, 1.6, 2.0), "and swells back after");

        // Moving every control while it plays stays stable
        for (const auto& p : rv->factoryPresets())
        {
            rv->apply (p.settings);
            const auto r = impulse (*rv, 1.0).first;
            check (std::all_of (r.begin(), r.end(), [] (float x) { return std::isfinite (x) && std::abs (x) < 4.0f; }), p.name + " plays");
        }
    }

    if (section ("the dry sound gets through the effects"))
    {
        // With the last effect's mix at 0%, or that effect off, a sound is as loud as with no effects at all
        const auto place = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("easykeys-dry-sounds");
        place.deleteRecursively();
        PatchLibrary lib (place);
        int tried = 0;
        for (int i = 0; i < (int) lib.entries().size() && tried < 12; i += 37)
        {
            Chain c;
            if (lib.entries()[(size_t) i].instrument == PatchLibrary::vocoderName) continue; // silent until someone speaks
            if (! lib.load (i, c) || c.numEffects() == 0) continue;
            ++tried;
            const auto name = lib.entries()[(size_t) i].name;
            auto& last = c.effectAt (c.numEffects() - 1);
            // Several times over, as oscillators that start anywhere can make one time twice as loud as the next
            const auto level = [&] { auto sum = 0.0f; for (int k = 0; k < 8; ++k) sum += render (c, 0.5, 0.6).rms; return sum / 8.0f; };
            std::vector<bool> was;
            for (int k = 0; k < c.numEffects(); ++k) was.push_back (c.effectAt (k).enabled.load());
            effectsOff (c);
            const auto none = level();
            for (int k = 0; k < c.numEffects(); ++k) c.effectAt (k).enabled = was[(size_t) k];
            for (int k = 0; k + 1 < c.numEffects(); ++k) c.effectAt (k).enabled = false;
            last.enabled = false;
            const auto off = level();
            check (off > 0.5f * none, name + ": the last effect (" + last.info.id + ") switched off: " + juce::String (off) + " against " + juce::String (none));
            if (auto* mix = last.findParam ("mix"))
            {
                last.enabled = true;
                mix->set (0.0f);
                const auto dry = level();
                check (dry > 0.5f * none, name + ": the last effect (" + last.info.id + ") at mix 0%: " + juce::String (dry) + " against " + juce::String (none));
            }
        }
        check (tried > 3, "sounds with effects were tried: " + juce::String (tried));

        // And through a whole song, as it is played, with the last effect switched and turned as the screen does
        for (int i = 0; i < (int) lib.entries().size(); i += 97)
        {
            Song song;
            song.prepare (48000, 256);
            auto& part = *song.current().keysplit.parts()[0];
            if (lib.entries()[(size_t) i].instrument == PatchLibrary::vocoderName) continue; // silent until someone speaks
            if (! lib.load (i, part.chain) || part.chain.numEffects() == 0) continue;
            const auto name = lib.entries()[(size_t) i].name;
            juce::AudioBuffer<float> out (2, 256);
            const auto level = [&]
            {
                juce::MidiBuffer m;
                for (int n : { 48, 60, 64, 67 }) m.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 0);
                double sum = 0;
                for (int b = 0; b < 120; ++b)
                {
                    song.render (out, m); m.clear();
                    if (b > 4) sum += out.getRMSLevel (0, 0, 256); // from the start, or a short pluck would be only its reverb
                }
                for (int n : { 48, 60, 64, 67 }) m.addEvent (juce::MidiMessage::noteOff (1, n), 0);
                for (int b = 0; b < 400; ++b) { song.render (out, m); m.clear(); }
                song.sync();
                return (float) (sum / 115.0);
            };
            auto& last = part.chain.effectAt (part.chain.numEffects() - 1);
            last.enabled = true;
            { juce::MidiBuffer none; for (int b = 0; b < 100; ++b) song.render (out, none); song.sync(); } // done switching to the sound
            const auto on = level();
            last.enabled = false;
            const auto off = level();
            check (off > 0.1f * on, name + " in a song: the last effect (" + last.info.id + ") off: " + juce::String (off) + " against " + juce::String (on));
            if (auto* mix = last.findParam ("mix"))
            {
                last.enabled = true;
                mix->set (0.0f);
                const auto dry = level();
                check (dry > 0.1f * on, name + " in a song: the last effect (" + last.info.id + ") at mix 0%: " + juce::String (dry) + " against " + juce::String (on));
            }
        }
        place.deleteRecursively();
    }

    if (section ("convolution reverb"))
    {
        using CR = ConvolutionReverb;
        const auto& types = Chain::effectTypes();
        check (std::any_of (types.begin(), types.end(), [] (const ModuleInfo& t) { return t.id == "convolution" && t.name == "Convolution Reverb"; }), "it is among the effects");

        // Its own spaces
        const auto lengthOf = [] (int space, float length = 1.0f) { return CR::makeSpace (space, 48000.0, length).getNumSamples(); };
        check (lengthOf (0) < lengthOf (1) && lengthOf (1) < lengthOf (3) && lengthOf (3) < lengthOf (4), "rooms are shorter than halls, and a cathedral longest");
        check (lengthOf (4) <= 8 * 48000, "and none is very long");
        check (lengthOf (3, 0.5f) < lengthOf (3) * 0.6, "Length shortens it");
        for (int space = 0; space < CR::ownSpace(); ++space)
        {
            const auto a = CR::makeSpace (space, 48000.0), b = CR::makeSpace (space, 48000.0);
            bool same = true, finite = true; double left = 0, apart = 0, early = 0, late = 0;
            const auto n = a.getNumSamples();
            for (int i = 0; i < n; ++i)
            {
                const auto l = a.getSample (0, i), r = a.getSample (1, i);
                same = same && l == b.getSample (0, i);
                finite = finite && std::isfinite (l) && std::isfinite (r);
                left += l * l; apart += (l - r) * (l - r);
                (i < n / 4 ? early : late) += l * l;
            }
            const auto name = CR::spaces()[space];
            check (same && finite && left > 0.0, name + " is made the same every time");
            check (apart > 0.2 * left, name + " differs from side to side");
            check (late < early, name + " dies away");
            check (a.getMagnitude (0, n - 32, 32) < 0.01f * a.getMagnitude (0, 0, n), name + " ends quietly, not with a click");
        }

        // The recordings that come with it
        check (CR::spaces().size() > CR::ownSpace() + 1 && ! CR::isRecorded (CR::ownSpace()) && ! CR::isRecorded (0), "it comes with recorded spaces, after your own file");
        for (int space = CR::ownSpace() + 1; space < CR::spaces().size(); ++space)
        {
            const auto name = CR::spaces()[space];
            double rate = 0.0;
            const auto a = CR::recordedSpace (space, rate);
            const auto n = a.getNumSamples();
            check (a.getNumChannels() == 2 && n > (int) rate && rate >= 44100.0 && n < 11 * (int) rate, name + " is read, in stereo, a few seconds long");
            if (n == 0) continue;
            bool finite = true; double left = 0, apart = 0, early = 0, late = 0;
            for (int i = 0; i < n; ++i)
            {
                const auto l = a.getSample (0, i), r = a.getSample (1, i);
                finite = finite && std::isfinite (l) && std::isfinite (r);
                left += l * l; apart += (l - r) * (l - r);
                (i < n / 4 ? early : late) += l * l;
            }
            check (finite && left > 0.0 && apart > 0.05 * left, name + " is heard, and differs from side to side");
            check (late < early, name + " dies away");
            check (a.getMagnitude (0, n - 32, 32) < 0.01f * a.getMagnitude (0, 0, n), name + " ends quietly, not with a click");
            double again = 0.0;
            check (CR::recordedSpace (space, again, 0.5f).getNumSamples() < n * 0.6 && again == rate, name + " is shortened by Length");
        }
        {
            double rate = 0.0;
            check (CR::recordedSpace (0, rate).getNumSamples() == 0 && CR::recordedSpace (CR::ownSpace(), rate).getNumSamples() == 0, "no other space is a recording");
        }

        // Played
        const auto play = [] (Module& m, double seconds, bool click = true)
        {
            std::vector<float> left, right;
            juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
            for (int k = 0; k < juce::roundToInt (seconds * 750); ++k)
            {
                b.clear();
                if (k == 0 && click) { b.setSample (0, 0, 1.0f); b.setSample (1, 0, 1.0f); }
                m.process (b, none);
                left.insert (left.end(), b.getReadPointer (0), b.getReadPointer (0) + 64);
                right.insert (right.end(), b.getReadPointer (1), b.getReadPointer (1) + 64);
            }
            return std::pair (left, right);
        };
        // A space is made ready on another thread; until it is heard there is only the dry sound
        const auto ready = [&] (CR& m, int length)
        {
            return waitFor ([&] { play (m, 0.01, false); return m.heardLength() == length; }, 10000);
        };
        const auto energy = [] (const std::vector<float>& x, double from, double to)
        {
            double s = 0; const auto a = (size_t) (from * 48000), b = juce::jmin (x.size(), (size_t) (to * 48000));
            for (auto i = a; i < b; ++i) s += x[i] * x[i];
            return s;
        };
        const auto firstSound = [] (const std::vector<float>& x)
        {
            for (size_t i = 0; i < x.size(); ++i) if (std::abs (x[i]) > 1.0e-4f) return (double) i / 48000.0;
            return 99.0;
        };

        auto made = createConvolution();
        auto& cr = dynamic_cast<CR&> (*made);
        cr.enabled = true;
        cr.prepare (48000, 64);
        check (cr.param ("space").text() == "Concert Hall" && cr.status().isEmpty() && cr.remedy() == Module::Remedy::none, "a concert hall to begin with");
        check (ready (cr, lengthOf (3)), "which is soon heard: " + juce::String (cr.heardLength()));
        cr.apply ({ { "mix", 1.0f } });
        cr.reset();
        auto [hl, hr] = play (cr, 3.0);
        check (energy (hl, 0.0, 0.5) > 1.0e-3 && energy (hl, 2.0, 3.0) < 0.1 * energy (hl, 0.0, 0.5), "it rings and dies away: " + juce::String (energy (hl, 0.0, 0.5)));
        check (energy (hl, 0.0, 3.0) != energy (hr, 0.0, 3.0), "differently on each side");
        cr.apply ({ { "mix", 0.0f } });
        play (cr, 0.1, false); // as it fades
        cr.reset();
        {
            const auto dry = play (cr, 0.1).first;
            check (dry[0] == 1.0f && energy (dry, 0.0, 0.1) == 1.0, "none of it with the mix down");
        }

        cr.apply ({ { "space", 0 }, { "mix", 1.0f } });
        check (waitFor ([&] { play (cr, 0.01, false); return cr.heardLength() == lengthOf (0); }, 10000), "another space is made when it is chosen");
        cr.reset();
        const auto room = play (cr, 1.0).first;
        check (energy (room, 0.5, 1.0) < 0.01 * energy (room, 0.0, 0.5), "a small room is short");

        cr.apply ({ { "space", 3 }, { "mix", 1.0f }, { "predelay", 100.0f } });
        ready (cr, lengthOf (3));
        cr.reset();
        check (std::abs (firstSound (play (cr, 0.5).first) - 0.1) < 0.02, "pre-delay holds it back");
        cr.apply ({ { "space", 3 }, { "mix", 1.0f }, { "width", 0.0f } });
        cr.reset();
        {
            auto [l, r] = play (cr, 1.0);
            check (l == r, "no width is the middle only");
        }
        cr.apply ({ { "space", 3 }, { "mix", 1.0f }, { "highcut", 1500.0f } });
        cr.reset();
        {
            const auto dark = play (cr, 1.0).first;
            cr.apply ({ { "space", 3 }, { "mix", 1.0f } });
            cr.reset();
            const auto bright = play (cr, 1.0).first;
            double d = 0, b = 0;
            for (size_t i = 1; i < dark.size(); ++i) { d += std::pow (dark[i] - dark[i - 1], 2); b += std::pow (bright[i] - bright[i - 1], 2); }
            check (d / energy (dark, 0, 1) < 0.5 * b / energy (bright, 0, 1), "the low-pass darkens it");
        }

        // One's own
        const auto place = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("easykeys-test-spaces");
        place.deleteRecursively();
        SampleStore::onlyIn = place;
        cr.apply ({ { "space", (float) CR::ownSpace() }, { "mix", 1.0f } });
        check (cr.remedy() == Module::Remedy::chooseImpulse && cr.status().contains ("Choose"), "one's own asks for a file");
        check (waitFor ([&] { cr.reset(); return energy (play (cr, 0.1).first, 0.05, 0.1) < 1.0e-12; }), "and is silent until then");
        {
            // A short echo, as a mono file: a click, then another 50 ms later
            const auto wav = place.getChildFile ("Echo.wav");
            place.createDirectory();
            juce::AudioBuffer<float> b (1, 24000);
            b.clear();
            b.setSample (0, 0, 0.9f); b.setSample (0, 2400, 0.5f);
            {
                std::unique_ptr<juce::OutputStream> out = wav.createOutputStream();
                auto w = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (1).withBitsPerSample (24));
                check (w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()), "a file of a space");
            }
            juce::String name;
            check (SampleStore::import (wav, name, [] { return false; }).wasOk() && name.startsWith ("Echo-"), "is copied among one's recordings: " + name);
            cr.setOwn (name);
            check (cr.own() == name && cr.status().contains ("Echo") && cr.remedy() == Module::Remedy::chooseImpulse, "which says what it plays, and offers another");
            check (ready (cr, 24000), "and plays it: " + juce::String (cr.heardLength()));
            cr.reset();
            const auto [l, r] = play (cr, 0.2);
            const auto at = [&] (size_t i) { return std::abs (l[i]); };
            check (at (0) > 0.1f && at (2400) > 0.05f && at (1200) < 0.01f && l == r, "as it is: " + juce::String (at (0)) + ", " + juce::String (at (2400)));

            const auto saved = cr.saveState();
            auto again = createConvolution();
            again->prepare (48000, 64);
            again->loadState (*saved);
            check (dynamic_cast<CR&> (*again).own() == name && again->param ("space").choiceIndex() == CR::ownSpace(), "it is kept with the sound");
            juce::XmlElement song ("Song");
            song.addChildElement (new juce::XmlElement (*saved));
            SongPack::Uses uses;
            uses.add (song);
            check (uses.recordings.contains (name), "and goes with a song to another computer");

            again->loadState (*createConvolution()->saveState());
            check (dynamic_cast<CR&> (*again).own().isEmpty(), "a sound without one has none");
            cr.setOwn ("Gone-123456789abc.flac");
            check (cr.status().contains ("missing"), "a file that has gone is said to be missing: " + cr.status());
            cr.setOwn ("../../elsewhere.flac");
            check (cr.status().contains ("missing"), "and a song can't point just anywhere");
        }
        SampleStore::onlyIn = juce::File();
        place.deleteRecursively();

        for (const auto& preset : cr.factoryPresets())
        {
            auto m = createConvolution();
            auto& c = dynamic_cast<CR&> (*m);
            c.prepare (48000, 256);
            m->apply (preset.settings);
            c.prepare (48000, 256);
            ready (c, lengthOf (m->param ("space").choiceIndex(), m->param ("length").natural()));
            juce::AudioBuffer<float> b (2, 256); juce::MidiBuffer none;
            float peak = 0; bool finite = true;
            for (int k = 0; k < 200; ++k)
            {
                for (int i = 0; i < 256; ++i) { const auto x = k < 40 ? 0.3f * std::sin (0.05f * (float) (k * 256 + i)) : 0.0f; b.setSample (0, i, x); b.setSample (1, i, x); }
                m->process (b, none);
                peak = juce::jmax (peak, b.getMagnitude (0, 256)); finite = finite && std::isfinite (b.getSample (0, 100));
            }
            check (finite && peak > 0.05f && peak < 1.5f, "the preset " + preset.name + " plays: " + juce::String (peak));
        }
    }

    if (section ("no clicks from switching, moving or sweeping while playing"))
    {
        Chain c; effectsOff (c);
        c.synth().param ("FilterCutoff").set (0.35f); // dark, so that any click stands out
        const auto calm = render (c, 2.0, 2.0).maxStep;
        const auto toggled = render (c, 2.0, 2.0, 48000, 256, { 48, 60, 64, 67 }, [&] (int b)
        {
            if (b % 20 == 0) effect (c, "chorus").enabled = (b / 20) % 2 == 0;
            if (b % 33 == 0) effect (c, "reverb").enabled = (b / 33) % 2 == 0;
            if (b % 50 == 49) c.moveEffect (2, 4);
        }).maxStep;
        std::cout << "largest sample step: steady " << calm << ", while switching " << toggled << std::endl;
        check (toggled < calm * 2.0f, "switching effects is click-free");
    }

    if (section ("save and restore"))
    {
        Chain a, b;
        juce::Random rnd (42);
        library.load (100, a);
        for (int i = 0; i < a.numEffects(); ++i)
        {
            for (auto* p : a.effectAt (i).params()) p->set (rnd.nextFloat());
            a.effectAt (i).enabled = rnd.nextBool();
        }
        a.moveEffect (0, 3);
        check (library.save ("Test: sound / 1", a).wasOk(), "saves");
        check (library.save ("  ", a).failed(), "refuses an empty name");
        const auto index = library.indexOf ("Test: sound / 1", PatchLibrary::userCategory);
        check (index >= 0 && library.load (index, b), "is listed and loads");
        check (a.saveState()->toString() == b.saveState()->toString(), "is identical after a round trip");
        b.loadState (*juce::parseXML ("<Chain><Module id='nonsense'/></Chain>"));
        check (render (b, 0.2, 0.5).finite, "survives an unfamiliar file");
        check (! b.synth().loadFxp ("CcnKjunk", 8), "rejects a broken preset");
        temp.deleteRecursively();
    }

    if (section ("keysplits"))
    {
        constexpr int block = 256;
        const auto play = [&] (Keysplit& k, std::vector<juce::MidiMessage> events, int blocks = 40)
        {
            juce::AudioBuffer<float> b (2, block);
            juce::MidiBuffer m;
            for (auto& e : events) m.addEvent (e, 3);
            struct { float left = 0, right = 0; } level; // loudness over the second half
            for (int i = 0; i < blocks; ++i)
            {
                k.render (b, m);
                m.clear();
                for (int ch = 0; ch < 2; ++ch)
                    if (i >= blocks / 2) (ch == 0 ? level.left : level.right) = juce::jmax (ch == 0 ? level.left : level.right, b.getMagnitude (ch, 0, block));
            }
            return level;
        };
        const auto on = [] (int n) { return juce::MidiMessage::noteOn (1, n, 0.8f); };
        const auto off = [] (int n) { return juce::MidiMessage::noteOff (1, n); };
        const auto plain = [] (Part& p) { for (int i = 0; i < p.chain.numEffects(); ++i) p.chain.effectAt (i).enabled = false; };
        constexpr float quiet = 1.0e-3f, heard = 1.0e-2f;

        Keysplit k;
        k.prepare (48000, block);
        auto& right = *k.parts()[0];
        auto& left = *k.split (right, true);
        plain (left); plain (right);
        check (left.lowKey() == 0 && left.highKey() == 59 && right.lowKey() == 60 && right.highKey() == 127, "splits at middle C");
        {
            Keysplit again;
            auto& lower = *again.split (*again.parts()[0], true);
            auto& bottom = *again.split (lower, true);
            check (bottom.highKey() == 47 && lower.lowKey() == 48 && lower.highKey() == 59, "splitting the lower half lands on C3");
            bottom.setRange (5, 5);
            check (again.split (bottom, true) == nullptr && again.parts().size() == 3, "a single key can't be split");
            bottom.setRange (3, 6);
            check (again.split (bottom, false) != nullptr && bottom.lowKey() == 3 && bottom.highKey() == 4, "ranges off a controller still split");
        }
        left.param ("pan").set (0.0f);  // hard left and hard right tell the parts apart
        right.param ("pan").set (1.0f);

        auto l = play (k, { on (40) });
        check (l.left > heard && l.right < quiet, "a low key plays only the left part");
        l = play (k, { off (40), on (72) }, 200);
        check (l.left < quiet && l.right > heard, "a high key plays only the right part");

        right.setRange (80, 127);
        l = play (k, { off (72) }, 200);
        check (l.right < quiet, "a key held while its range moves away is still released");
        right.setRange (60, 127);
        play (k, { on (72) });
        right.param ("octave").set (0.75f);
        l = play (k, { off (72) }, 200);
        check (l.right < quiet, "a key held during an octave change is still released");
        check (right.param ("octave").text() == "+2", "octave steps");
        right.param ("octave").reset();

        left.setRange (0, 127);
        l = play (k, { on (72) });
        check (l.left > heard && l.right > heard, "overlapping parts are layered");
        left.param ("mute").set (1.0f);
        l = play (k, {});
        check (l.left < quiet && l.right > heard, "mute");
        left.param ("mute").set (0.0f);
        left.param ("solo").set (1.0f);
        l = play (k, {});
        check (l.left > heard && l.right < quiet, "solo, and unmuting joins a held note");
        left.param ("solo").set (0.0f);

        left.param ("pedal").set (0.0f);
        play (k, { juce::MidiMessage::controllerEvent (1, 64, 127) });
        l = play (k, { off (72) }, 200);
        check (l.left < quiet && l.right > heard, "the pedal holds only the parts that use it");
        play (k, { juce::MidiMessage::controllerEvent (1, 64, 0) }, 200);

        // Remove a sounding part, then bring it back: it must fade, and come back silent
        play (k, { on (72) });
        k.removePart (left);
        l = play (k, {}, 20);
        check (l.left < quiet && k.parts().size() == 1, "a removed part fades out");
        Part* again = k.addPart();
        again->param ("pan").set (0.0f);
        plain (*again);
        l = play (k, {});
        check (l.left < quiet, "a reused part starts silent");
        check (again->lowKey() == 0 && again->param ("pedal").isOn(), "and with its settings cleared");
        k.removePart (*again);
        k.removePart (right);
        check (k.parts().size() == 1, "the last part stays");

        while (k.addPart() != nullptr) {}
        check ((int) k.parts().size() == Keysplit::maxParts, "sixty-four parts at most");
        for (int i = 0; i < Keysplit::maxParts; ++i)
        {
            library.load ((i * 70 + 3) % 600, k.parts()[(size_t) i]->chain);
            k.parts()[(size_t) i]->setRange (i < 8 ? i * 10 : i + 8, i < 8 ? 127 : i + 8);
            k.parts()[(size_t) i]->soundName = "Part " + juce::String (i);
        }
        k.name = "Everything";
        const auto start = juce::Time::getMillisecondCounterHiRes();
        play (k, { on (80), on (84), on (87), on (91) }, 375);
        std::cout << "up to nine layers, four notes: " << (juce::Time::getMillisecondCounterHiRes() - start) / 20.0 << "% of one core" << std::endl;

        check (library.save ("Everything", k).wasOk(), "saves a keysplit");
        Keysplit copy;
        const auto index = library.indexOf ("Everything", PatchLibrary::keysplitCategory);
        check (index >= 0 && library.load (index, copy), "is listed and loads");
        check (copy.saveState()->toString() == k.saveState()->toString(), "is identical after a round trip");
        check (! library.load (index, copy.parts()[0]->chain), "a keysplit can't be loaded as a sound");

        check (copy.loadState (*k.parts()[2]->chain.saveState()) && copy.parts().size() == 1, "a session from 0.1 still loads");
        check (! copy.loadState (*juce::parseXML ("<Keysplit/>")) && copy.parts().size() == 1, "an empty file changes nothing");
        temp.deleteRecursively();
    }

    if (section ("sounds that sleep"))
    {
        constexpr int block = 256;
        using M = juce::MidiMessage;
        const auto on = [] (int n, int channel = 1) { return M::noteOn (channel, n, 0.8f); };
        const auto off = [] (int n) { return M::noteOff (1, n); };
        const auto play = [&] (Keysplit& k, std::vector<M> events, double seconds) // everything it gave, left and right by turns
        {
            juce::AudioBuffer<float> b (2, block);
            juce::MidiBuffer m;
            for (auto& e : events) m.addEvent (e, 3);
            std::vector<float> all;
            for (int i = 0; i < (int) (seconds * 48000 / block); ++i)
            {
                k.render (b, m); m.clear();
                for (int s = 0; s < block; ++s) { all.push_back (b.getSample (0, s)); all.push_back (b.getSample (1, s)); }
            }
            return all;
        };
        const auto most = [] (const std::vector<float>& x) { float p = 0; for (auto v : x) p = juce::jmax (p, std::abs (v)); return p; };

        // Whatever the sound, it falls asleep after it has ended, and not before
        for (auto* name : { "5 AM Pad", "FM", "Organ", "Ladder", "Clav", "Wave", "Sampler" })
        {
            Keysplit k; auto& p = *k.parts()[0]; auto& c = p.chain; const juce::String id (name);
            Module* modules[] { &c.synth(), &c.fm(), &c.organ(), &c.ladder(), &c.clav(), &c.wave(), &c.sampler() };
            static int which = 0;
            c.use (*modules[which++ % 7]);
            for (int i = 0; i < c.numEffects(); ++i) c.effectAt (i).enabled = true;
            k.prepare (48000, block);
            play (k, {}, 1.0);
            check (p.isAsleep(), id + " sleeps when there is nothing to do");
            const auto x = play (k, { on (60) }, 1.0);
            check (! p.isAsleep() && (most (x) > 0.01f || id == "Sampler"), id + " wakes for its key");
            play (k, {}, 5.0);
            check (! p.isAsleep(), id + " stays awake while the key is down");
            play (k, { off (60) }, 1.0);
            check (! p.isAsleep(), id + " lets its echoes finish");
            play (k, {}, 30.0);
            check (p.isAsleep(), id + " sleeps again");
        }
        {
            Keysplit k; auto& p = *k.parts()[0];
            p.chain.use (p.chain.vocoder());
            k.prepare (48000, block);
            play (k, {}, 6.0);
            check (! p.isAsleep(), "a vocoder goes on listening");
        }

        // A first note sounds the same whether or not it has to wake up, also after knobs, wheels
        // and the sound itself have changed in the meantime
        const auto compare = [&] (const juce::String& what, auto change, std::vector<M> moves, bool isWave = false)
        {
            std::vector<float> got[2];
            for (int wake : { 0, 1 }) // 1 is kept awake by the pedal of another channel until just before
            {
                Keysplit k; auto& p = *k.parts()[0]; auto& c = p.chain;
                c.use (c.ladder());
                c.ladder().param ("drift").set (0.0f);
                if (isWave) { c.use (c.wave()); c.wave().apply ({ { "table1", 1 }, { "wave1", 0 }, { "wheelWave1", 0.9f } }); } // the wheel brings no vibrato here
                for (int i = 0; i < c.numEffects(); ++i) c.effectAt (i).enabled = false;
                k.prepare (48000, block);
                if (wake == 1) play (k, { M::controllerEvent (2, 64, 127) }, 0.1);
                play (k, {}, 1.0);
                check (p.isAsleep() == (wake == 0), what + ": as intended");
                change (p);
                play (k, moves, 1.0);
                if (wake == 0 && moves.size() > 0) check (p.isAsleep(), what + ": moving a wheel wakes nobody");
                got[wake] = play (k, { on (48) }, 1.0);
            }
            double power = 0, difference = 0;
            for (size_t i = 0; i < got[0].size(); ++i) { power += got[0][i] * got[0][i]; difference += std::pow (got[0][i] - got[1][i], 2); }
            std::cout << what << ": differs by " << 10.0 * std::log10 (difference / power + 1e-12) << " dB" << std::endl;
            return std::pair (power, difference);
        };
        for (auto& [what, result] : std::vector<std::pair<juce::String, std::pair<double, double>>> {
                 { "untouched", compare ("untouched", [] (Part&) {}, {}) },
                 { "bent", compare ("bent", [] (Part&) {}, { M::pitchWheel (1, 12000) }) },
                 { "swept by the wheel", compare ("swept", [] (Part&) {}, { M::controllerEvent (1, 1, 90) }, true) },
                 { "turned", compare ("turned", [] (Part& p) { p.chain.ladder().param ("cutoff").set (0.9f); p.param ("level").set (0.4f); }, {}) } })
            check (result.first > 1.0 && result.second < result.first * 0.02, "the first note of a sound that was " + what + " is as it should be");
        {
            Keysplit k; auto& p = *k.parts()[0];
            k.prepare (48000, block); play (k, {}, 1.0);
            p.chain.use (p.chain.organ()); play (k, {}, 0.1);
            check (! p.isAsleep(), "another instrument wakes it, to be ready");
            play (k, {}, 1.0); check (p.isAsleep(), "and it goes back to sleep");
            p.chain.addEffect ("delay", 0); play (k, {}, 0.1); check (! p.isAsleep(), "so does another effect");
            play (k, {}, 1.0);
            k.split (p, true); k.removePart (p); play (k, {}, 0.1);
            check (k.parts().size() == 1, "one can be removed in its sleep");
            play (k, { on (30) }, 0.5); play (k, {}, 0.1);
            check (! k.parts()[0]->isAsleep(), "and the other still plays");
        }

        // Many
        Keysplit k;
        k.prepare (48000, block);
        check (! k.divide (*k.parts()[0], 65), "there is a limit");
        k.parts()[0]->setRange (36, 99);
        k.parts()[0]->param ("pan").set (0.25f);
        auto start = juce::Time::getMillisecondCounterHiRes();
        const auto lap = [&start] { const auto now = juce::Time::getMillisecondCounterHiRes(); const auto t = now - start; start = now; return t; };
        check (k.divide (*k.parts()[0], 64) && k.parts().size() == 64, "one sound for each key");
        std::cout << "making 64 sounds: " << lap() << " ms" << std::endl;
        for (int i = 0; i < 64; ++i)
        {
            auto& p = *k.parts()[(size_t) i];
            check (p.lowKey() == 36 + i && p.highKey() == 36 + i && p.param ("pan").get() == 0.25f, "in order, and alike");
        }
        check (k.deepestLayer() == 1, "none on top of another");
        play (k, {}, 1.0); lap();
        play (k, {}, 5.0);
        const auto rest = lap() / 50.0;
        // Counted, not timed: a part that sleeps costs nothing, however fast or busy the machine is
        int sleeping = 0; for (auto* p : k.parts()) sleeping += p->isAsleep();
        play (k, { M::controllerEvent (1, 1, 60), M::pitchWheel (1, 9000) }, 1.0); lap();
        const auto chord = play (k, { on (48), on (52), on (55), on (60) }, 5.0);
        std::cout << "64 sounds at rest: " << rest << "% of one core, with four keys down " << lap() / 50.0 << "%" << std::endl;
        check (most (chord) > 0.01f && sleeping == 64, "and only those that play cost anything: " + juce::String (sleeping) + " of 64 asleep at rest");
        int awake = 0; for (auto* p : k.parts()) awake += ! p->isAsleep();
        check (awake == 4, "four are awake: " + juce::String (awake));
        Keysplit wide;
        check (wide.divide (*wide.parts()[0], 4) && wide.parts()[0]->lowKey() == 0 && wide.parts()[3]->highKey() == 127
                   && wide.parts()[1]->lowKey() == 51 && wide.parts()[2]->lowKey() == 66, "zones are even on an ordinary keyboard");
    }

    if (section ("linked parts"))
    {
        Keysplit k;
        k.prepare (48000.0, 256);
        auto& bass = *k.parts()[0];
        bass.chain.use (bass.chain.organ());
        bass.soundName = "Organ"; bass.soundCategory = "Drawbar organs"; bass.markClean();
        bass.setRange (36, 96);
        auto* treble = k.addLinked (bass);
        check (treble != nullptr && k.parts().size() == 2 && k.parts()[1] == treble, "another range goes next to it");
        check (bass.isLinked() && treble->link == bass.link && k.linkedTo (bass) == std::vector<Part*> { treble }, "and the two are linked");
        check (bass.highKey() == 59 && treble->lowKey() == 60 && treble->highKey() == 96, "on the keys to its right");
        check (treble->host() == &bass && ! bass.isRange() && &treble->sound() == &bass.chain && treble->soundName == "Organ",
               "it plays the first one's instrument, by name too");
        check (Keysplit::colourOf (k.parts(), *treble) == Keysplit::colourOf (k.parts(), bass), "and looks the same");

        // The gap in the middle: each range has its own keys and octave
        bass.setRange (36, 52);
        treble->setRange (72, 96);
        treble->param ("octave").set (0.75f);
        check (bass.lowKey() == 36 && bass.highKey() == 52 && bass.param ("octave").get() != treble->param ("octave").get(),
               "their places on the keyboard are their own");

        // Notes in either range sound in the one instrument, at its level
        juce::AudioBuffer<float> out (2, 256);
        const auto play = [&] (int key)
        {
            juce::MidiBuffer m;
            m.addEvent (juce::MidiMessage::noteOn (1, key, (juce::uint8) 100), 0);
            auto loudest = 0.0f;
            for (int i = 0; i < 40; ++i) { k.render (out, m); m.clear(); loudest = juce::jmax (loudest, out.getMagnitude (0, 256)); }
            m.addEvent (juce::MidiMessage::noteOff (1, key), 0);
            for (int i = 0; i < 200; ++i) { k.render (out, m); m.clear(); }
            return loudest;
        };
        k.settle(); // as it is by the time anyone plays
        check (play (80) > 1.0e-3f, "a key in the second range sounds");
        bass.param ("mute").set (1.0f);
        for (int i = 0; i < 40; ++i) k.render (out, juce::MidiBuffer()); // once it has faded out
        { const auto x = play (80); check (x < 1.0e-6f, "through the first one's instrument, so muting that one mutes both"); }
        bass.param ("mute").set (0.0f);
        { const auto x = play (40), y = play (60); check (x > 1.0e-3f && y < 0.02f * x, // only what is left of the organ
               "the first range sounds too, and the gap doesn't"); }

        // A mono sound glides from one range to the other, as one instrument
        bass.chain.use (bass.chain.monoSynth());
        k.settle();
        {
            juce::MidiBuffer m;
            m.addEvent (juce::MidiMessage::noteOn (1, 40, (juce::uint8) 100), 0);
            m.addEvent (juce::MidiMessage::noteOn (1, 80, (juce::uint8) 100), 10);
            k.render (out, m);
            k.render (out, juce::MidiBuffer());
            check (out.getMagnitude (0, out.getNumSamples()) > 0.001f, "held keys in both ranges keep the one sound playing");
            m.clear();
            m.addEvent (juce::MidiMessage::noteOff (1, 40), 0);
            m.addEvent (juce::MidiMessage::noteOff (1, 80), 0);
            for (int i = 0; i < 400; ++i) { k.render (out, m); m.clear(); }
        }
        bass.chain.use (bass.chain.organ());

        // Saved and read back: the sound once
        const auto saved = k.saveState();
        check (saved->getChildElement (1)->getChildByName ("Chain") == nullptr, "only the first range saves the sound");
        Keysplit again;
        check (again.loadState (*saved) && again.parts().size() == 2 && again.parts()[1]->host() == again.parts()[0]
                   && &again.parts()[1]->sound().instrument() == &again.parts()[0]->chain.organ() && again.parts()[1]->soundName == "Organ",
               "the link is saved, and read back as one sound");
        {
            // Parts from before links compare the same
            Keysplit plain;
            const auto xml = plain.saveState()->toString();
            check (! xml.contains ("link="), "a part that isn't linked saves as before");

            // A song from the first linked parts gave each its own copy: only the first is kept
            auto old = k.saveState();
            auto* second = old->getChildElement (1);
            Part copy;
            copy.chain.use (copy.chain.clav());
            second->addChildElement (copy.chain.saveState().release());
            Keysplit converted;
            check (converted.loadState (*old) && converted.parts()[1]->isRange()
                       && &converted.parts()[1]->sound().instrument() == &converted.parts()[0]->chain.organ(),
                   "linked parts saved as copies become ranges of the first one's sound");
        }

        // Unlinking: the range becomes a sound of its own, a copy of the one it played
        k.unlink (*treble);
        check (! bass.isLinked() && ! treble->isLinked() && ! treble->isRange() && &treble->sound() == &treble->chain
                   && &treble->chain.instrument() == &treble->chain.organ() && treble->soundName == "Organ",
               "unlinked, it keeps the sound as its own");
        bass.chain.organ().params().front()->set (0.123f);
        check (treble->chain.organ().params().front()->get() != 0.123f, "and a change stays in one");
        k.settle();
        check (play (80) > 1.0e-3f, "and it plays by itself");

        // Three in a link
        auto* third = k.addLinked (bass);
        auto* fourth = k.addLinked (*third);
        check (third != nullptr && fourth != nullptr && k.linkedTo (bass).size() == 2 && ! treble->isLinked()
                   && third->host() == &bass && fourth->host() == &bass, "more than two ranges can share a sound");
        k.unlink (*third);
        check (bass.isLinked() && fourth->isLinked() && ! third->isLinked() && fourth->host() == &bass, "taking one out leaves the others linked");

        // Removing the one that plays: the next range plays the sound now
        bass.param ("level").set (0.4f);
        const auto organ = bass.chain.organ().params().front()->get();
        k.removePart (bass);
        check (! fourth->isRange() && ! fourth->isLinked() && &fourth->chain.instrument() == &fourth->chain.organ()
                   && fourth->chain.organ().params().front()->get() == organ && fourth->param ("level").get() == 0.4f,
               "when the first one goes, the next takes over its sound");
    }

    if (section ("rearranging and copying sounds"))
    {
        // In the keysplit: only the order changes, and every part keeps its colour
        Keysplit k;
        while (k.parts().size() < 4) k.addPart();
        for (int i = 0; i < 4; ++i)
        {
            auto* p = k.parts()[(size_t) i];
            library.load (i * 5 + 1, p->chain);
            p->soundName = "S" + juce::String (i);
            p->setRange (i * 20, i * 20 + 19);
        }
        const auto names = [&] { juce::StringArray s; for (auto* p : k.parts()) s.add (p->soundName); return s.joinIntoString (" "); };
        std::map<Part*, juce::String> before;
        std::map<Part*, int> colours;
        for (auto* p : k.parts()) { before[p] = p->saveState()->toString(); colours[p] = Keysplit::colourOf (k.parts(), *p); }
        check (! k.movePart (*k.parts()[0], 0) && ! k.saveState()->toString().contains ("colour="), "putting a part where it is moves nothing, and saves as before");
        auto* moved = k.parts()[0];
        check (k.movePart (*moved, 2) && names() == "S1 S2 S0 S3", "a part moves to another place");
        auto same = true, sameColours = true;
        for (auto* p : k.parts())
        {
            auto now = p->saveState();
            now->removeAttribute ("colour");
            same = same && now->toString() == before[p];
            sameColours = sameColours && Keysplit::colourOf (k.parts(), *p) == colours[p];
        }
        check (same, "nothing else about the parts changes");
        check (sameColours, "every part keeps its colour");
        check (k.movePart (*moved, 99) && names() == "S1 S2 S3 S0", "past the end it goes last");
        {
            auto* fresh = k.addPart();
            auto unique = fresh != nullptr;
            for (auto* p : k.parts()) unique = unique && (p == fresh || Keysplit::colourOf (k.parts(), *p) != Keysplit::colourOf (k.parts(), *fresh));
            check (unique, "a part added after that has a colour of its own");
            k.removePart (*fresh);
        }
        {
            Keysplit copy;
            auto sameAfter = copy.loadState (*k.saveState()) && copy.saveState()->toString() == k.saveState()->toString();
            for (size_t i = 0; sameAfter && i < k.parts().size(); ++i)
                sameAfter = Keysplit::colourOf (copy.parts(), *copy.parts()[i]) == Keysplit::colourOf (k.parts(), *k.parts()[i]);
            check (sameAfter, "the order and the colours are saved and loaded");
        }
        {
            // A linked sound's ranges go together, and the first still plays it
            auto* bass = k.parts()[0];
            auto* treble = k.addLinked (*bass);
            check (treble != nullptr && treble->host() == bass, "a linked sound to move");
            check (k.movePart (*treble, 3) && k.parts()[3] == bass && k.parts()[4] == treble && treble->host() == bass && ! bass->isRange(),
                   "its ranges move together, in their order");
            check (Keysplit::colourOf (k.parts(), *treble) == Keysplit::colourOf (k.parts(), *bass), "and still look alike");
        }

        // On the screen
        const auto folder = temp.getChildFile ("rearranging");
        Song song; AudioHost host (song); SongLibrary songs (folder.getChildFile ("Songs"));
        MainView view (song, host, library, songs, nullptr);
        view.setSize (1280, 800);
        const auto wait = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (80); };
        auto& split = song.current().keysplit;
        std::function<juce::Component* (juce::Component&, const std::function<bool (juce::Component&)>&)> find
            = [&] (juce::Component& c, const std::function<bool (juce::Component&)>& is) -> juce::Component*
        {
            if (is (c)) return &c;
            for (auto* child : c.getChildren()) if (auto* f = find (*child, is)) return f;
            return nullptr;
        };
        auto* tabs = dynamic_cast<PartTabs*> (find (view, [] (juce::Component& c) { return dynamic_cast<PartTabs*> (&c) != nullptr; }));
        auto* bar = dynamic_cast<LayoutBar*> (find (view, [] (juce::Component& c) { return dynamic_cast<LayoutBar*> (&c) != nullptr; }));
        check (tabs != nullptr && bar != nullptr, "the sound and layout bars are there");
        if (tabs == nullptr || bar == nullptr) return failures > 0 ? 1 : 0;
        const auto mouse = [] (juce::Component& c, juce::Point<float> at, juce::Point<float> from)
        {
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 0.5f, 0, 0, 0, 0, &c, &c, juce::Time(), from, juce::Time(), 1, at != from);
        };
        const auto drag = [&] (juce::Component& c, juce::Point<float> from, juce::Point<float> to, bool holdFirst, const std::function<bool()>& held)
        {
            c.mouseDown (mouse (c, from, from));
            if (holdFirst)
                for (int i = 0; i < 200 && ! held(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            c.mouseDrag (mouse (c, from + juce::Point<float> (10.0f, 0.0f), from));
            c.mouseDrag (mouse (c, to, from));
            c.mouseUp (mouse (c, to, from));
            wait();
        };

        // A layer starts as a copy of the sound as it is now, effects and all
        view.loadSound (0); wait();
        auto& first = view.selectedPart();
        first.setRange (36, 84);
        first.chain.instrument().params().front()->set (0.3f);
        if (auto* fx = first.chain.addEffect ("delay", first.chain.numEffects())) { fx->params().front()->set (0.7f); fx->enabled = false; }
        const auto sound = first.chain.saveState()->toString();
        auto* layer = view.addPart (PartTabs::NewPart::layer); wait();
        check (layer != nullptr && layer != &first && layer->chain.saveState()->toString() == sound && layer->soundName == first.soundName,
               "a new layer is a copy of the sound it is layered on, effects and all");
        check (layer != nullptr && layer->lowKey() == 36 && layer->highKey() == 84 && ! layer->isLinked(), "on the same keys, and a sound of its own");
        if (layer != nullptr) layer->chain.instrument().params().front()->set (0.9f);
        check (first.chain.saveState()->toString() == sound, "changing the layer leaves the other as it was");
        auto* left = view.addPart (PartTabs::NewPart::left); wait();
        check (left != nullptr && left->soundCategory == "Basses", "a split still starts from a bass: " + (left == nullptr ? juce::String() : left->soundCategory));

        // Dragging a sound's tab to another place, while they all fit
        auto& row = tabs->tabRow();
        auto parts = split.parts();
        check (parts.size() == 3 && row.getWidth() <= tabs->getWidth(), "three sounds that fit");
        const auto w = (float) row.getWidth() / (float) parts.size(), y = (float) row.getHeight() / 2.0f;
        const auto colour = Keysplit::colourOf (split.parts(), *parts[0]);
        drag (row, { w * 0.5f, y }, { w * 2.5f, y }, false, [] { return true; });
        check (split.parts() == std::vector<Part*> { parts[1], parts[2], parts[0] }, "a sound's tab is dragged to the end");
        check (Keysplit::colourOf (split.parts(), *parts[0]) == colour, "and keeps its colour");
        drag (row, { w * 1.5f, y }, { w * 1.6f, y }, false, [] { return true; });
        check (split.parts() == std::vector<Part*> { parts[1], parts[2], parts[0] }, "a small wobble moves nothing");

        // With more than fit, a quick drag scrolls; held still first, it moves the tab
        while (split.parts().size() < 16 && view.addPart (PartTabs::NewPart::layer) != nullptr) {}
        wait();
        parts = split.parts();
        const auto w2 = (float) row.getWidth() / (float) parts.size();
        check (row.getWidth() > tabs->getWidth(), "more sounds than fit");
        drag (row, { w2 * 1.5f, y }, { w2 * 3.5f, y }, false, [] { return true; });
        check (split.parts() == parts, "a quick drag doesn't move a tab while they scroll");
        drag (row, { w2 * 1.5f, y }, { w2 * 3.5f, y }, true, [&] { return tabs->isCarrying(); });
        auto expected = parts;
        expected.erase (expected.begin() + 1);
        expected.insert (expected.begin() + 3, parts[1]);
        check (split.parts() == expected, "held still first, it moves");

        // Deleting from a tab's menu
        if (tabs->onRemove) tabs->onRemove (*split.parts()[2]);
        wait();
        check (split.parts().size() == parts.size() - 1 && std::find (split.parts().begin(), split.parts().end(), expected[2]) == split.parts().end(),
               "a tab's menu deletes its sound");
        check (song.saveState()->toString().contains ("colour="), "the colours are kept in the song");

        // Layouts: dragging one moves it as Move left and right would, with its sounds
        view.addLayout (false); wait();
        view.addLayout (false); wait();
        check (song.layouts().size() == 3, "three layouts");
        for (int i = 0; i < 3; ++i) song.layouts()[(size_t) i]->name = juce::String::charToString ((juce::juce_wchar) ('A' + i));
        bar->update();
        auto* a = song.layouts()[0];
        const auto* aSounds = a->keysplit.parts().front();
        const auto from = bar->tabBounds (0).getCentre().toFloat();
        const auto step = (float) (bar->tabBounds (1).getX() - bar->tabBounds (0).getX());
        drag (*bar, from, from + juce::Point<float> (step * 2.0f, 0.0f), false, [] { return true; });
        const auto order = [&] { juce::String s; for (auto* l : song.layouts()) s << l->name; return s; };
        check (order() == "BCA", "a layout's tab is dragged to the end: " + order());
        check (&song.current() == a && a->keysplit.parts().front() == aSounds, "it is still the one playing, with its sounds");
        drag (*bar, bar->tabBounds (2).getCentre().toFloat(), bar->tabBounds (1).getCentre().toFloat(), false, [] { return true; });
        check (order() == "BAC", "and back one place: " + order());
        {
            auto saved = song.saveState();
            Song other;
            check (other.loadState (*saved) && other.layouts().size() == 3 && other.layouts()[1]->name == "A", "the order is saved");
        }
        folder.deleteRecursively();
    }

    if (section ("arpeggiator, tempo and click"))
    {
        using M = juce::MidiMessage;
        using Notes = std::vector<std::vector<int>>;
        enum { up, down, upAndDown, asPlayed, randomly, chord };
        check (Arpeggiator::pattern ({ 64, 60, 67 }, up, 1, 4) == Notes { { 60 }, { 64 }, { 67 }, { 60 } }, "up");
        check (Arpeggiator::pattern ({ 64, 60, 67 }, down, 1, 4) == Notes { { 67 }, { 64 }, { 60 }, { 67 } }, "down");
        check (Arpeggiator::pattern ({ 64, 60, 67 }, upAndDown, 1, 6) == Notes { { 60 }, { 64 }, { 67 }, { 64 }, { 60 }, { 64 } }, "up and down, without playing the ends twice");
        check (Arpeggiator::pattern ({ 67, 60, 64 }, asPlayed, 1, 3) == Notes { { 67 }, { 60 }, { 64 } }, "as played");
        check (Arpeggiator::pattern ({ 60, 64, 67 }, up, 2, 6) == Notes { { 60 }, { 64 }, { 67 }, { 72 }, { 76 }, { 79 } }, "over two octaves");
        check (Arpeggiator::pattern ({ 60, 64 }, chord, 1, 2) == Notes { { 60, 64 }, { 60, 64 } }, "all at once");
        check (Arpeggiator::pattern ({ 120, 125 }, up, 2, 3) == Notes { { 120 }, { 125 }, { 120 } }, "never above the top key");
        {
            const auto r = Arpeggiator::pattern ({ 60, 64, 67 }, randomly, 1, 30);
            bool repeats = false; std::set<int> seen;
            for (size_t i = 0; i < r.size(); ++i) { seen.insert (r[i][0]); repeats = repeats || (i > 0 && r[i] == r[i - 1]); }
            check (! repeats && seen.size() == 3, "random, without the same note twice in a row");
        }

        // In time: one note on each sixteenth at 120 beats a minute, which is 6000 samples
        constexpr int block = 256;
        struct Heard { int at, note; bool on; bool operator== (const Heard&) const = default; };
        Arpeggiator a;
        a.prepare (48000, block);
        a.enabled = true;
        std::vector<Heard> heard;
        std::vector<int> loudnesses;
        bool pedalPassed = false;
        int now = 0;
        double beat = 0.3;
        const auto runTo = [&] (int until, std::vector<std::pair<int, M>> events = {}, double tempo = 120.0)
        {
            std::vector<bool> sent (events.size());
            for (; now < until; now += block)
            {
                juce::MidiBuffer m;
                for (size_t i = 0; i < events.size(); ++i) // any that fall before the first block arrive at its start
                    if (! sent[i] && events[i].first < now + block) { m.addEvent (events[i].second, juce::jmax (0, events[i].first - now)); sent[i] = true; }
                VoiceFeed f;
                f.tempo = tempo;
                f.beat = beat;
                a.run (m, block, f);
                for (const auto e : m)
                {
                    const auto x = e.getMessage();
                    if (x.isNoteOnOrOff()) heard.push_back ({ now + e.samplePosition, x.getNoteNumber(), x.isNoteOn() });
                    if (x.isNoteOn()) loudnesses.push_back (x.getVelocity());
                    if (x.isControllerOfType (64)) pedalPassed = true;
                }
                beat += block * tempo / 60.0 / 48000.0;
            }
        };
        const auto ons = [&] { std::vector<Heard> v; for (auto& h : heard) if (h.on) v.push_back (h); return v; };
        const auto told = [&] { juce::String t; for (auto& h : heard) t << " " << h.at << (h.on ? "+" : "-") << h.note; return t; };
        const auto last = [&] { return heard.empty() ? Heard { -1, -1, true } : heard.back(); };
        runTo (1000);
        runTo (20000, { { 1100, M::noteOn (1, 60, 0.8f) }, { 1100, M::noteOn (1, 64, 0.8f) }, { 1100, M::noteOn (1, 67, 0.8f) } });
        // The keys go down at beat 0.3458. The step at 0.5 is far enough away to have its own note.
        check (ons() == std::vector<Heard> { { 1100, 60, true }, { 4800, 64, true }, { 10800, 67, true }, { 16800, 60, true } },
               "the first note at once, then on the beat: " + juce::String (ons().size()) + (ons().empty() ? juce::String() : " from " + juce::String (ons()[0].at)));
        check (heard.size() > 1 && heard[1] == Heard { 4100, 60, false }, "each lasts half a step");
        runTo (40000, { { 20000, M::noteOff (1, 60) }, { 20000, M::noteOff (1, 64) }, { 20000, M::noteOff (1, 67) } });
        check (! last().on && last().at <= 20224 && ! a.isBusy(), "letting go ends it");

        heard.clear();
        a.param ("hold").set (1.0f);
        runTo (60000, { { 40500, M::noteOn (1, 60, 0.8f) }, { 40500, M::noteOn (1, 64, 0.8f) }, { 41000, M::noteOff (1, 60) }, { 41000, M::noteOff (1, 64) } });
        check (ons().size() > 3 && ons().back().at > 50000 && a.isBusy(), "Hold keeps it going after the keys are let go");
        heard.clear();
        runTo (80000, { { 60100, M::noteOn (1, 72, 0.8f) } });
        {
            const auto o = ons();
            check (! o.empty() && std::all_of (o.begin(), o.end(), [] (auto& h) { return h.note == 72; }), "and new keys replace those:" + told());
        }
        runTo (81000, { { 80000, M::noteOff (1, 72) } });
        a.param ("hold").set (0.0f);
        runTo (82000);
        check (! a.isBusy(), "switching Hold off lets them go:" + told());

        heard.clear();
        runTo (100000, { { 80100, M::controllerEvent (1, 64, 127) }, { 80200, M::noteOn (1, 62, 0.8f) }, { 80300, M::noteOff (1, 62) } });
        check (ons().size() > 2 && ! pedalPassed, "the pedal holds keys for it, and isn't passed on to blur the notes");
        runTo (120000, { { 100000, M::controllerEvent (1, 64, 0) } });
        check (! a.isBusy() && ! last().on, "until it comes up:" + told());

        // Swung, every second step is late
        heard.clear();
        a.param ("swing").set (1.0f);
        beat = 0.0;
        runTo (150000, { { 120000, M::noteOn (1, 60, 0.8f) }, { 120000, M::noteOn (1, 67, 0.8f) } });
        {
            const auto o = ons();
            const auto gap = [&] (size_t i) { return o[i + 1].at - o[i].at; };
            check (o.size() > 4 && ((gap (1) == 9000 && gap (2) == 3000) || (gap (1) == 3000 && gap (2) == 9000)),
                   "swing: " + juce::String (o.size() > 4 ? gap (1) : 0) + " then " + juce::String (o.size() > 4 ? gap (2) : 0));
        }
        a.param ("swing").set (0.0f);

        // The clock going back to the start, as when the backing track starts again
        heard.clear();
        beat = 0.0;
        runTo (169000);
        check (ons().size() >= 3, "carries on when the song's beat starts again");
        runTo (170000, { { 169000, M::noteOff (1, 60) }, { 169000, M::noteOff (1, 67) } });

        // Switched off, keys pass as they are, and switching on takes over those that are down
        a.enabled = false;
        heard.clear();
        runTo (180000, { { 171000, M::noteOn (1, 50, 0.8f) } });
        check (! ons().empty() && ons().back() == Heard { 171000, 50, true } && ons().size() == 1, "switched off it lets keys through:" + told());
        a.enabled = true;
        heard.clear();
        const auto switchedOn = now;
        runTo (200000);
        check (heard.size() > 2 && heard[0] == Heard { switchedOn, 50, false } && heard[1].on && heard[1].note == 50, "switched on, a key that is down goes into the pattern:" + told());
        runTo (210000, { { 200000, M::noteOff (1, 50) } });

        // The player's own pattern. Keys go down on a step, so the steps are 6000 samples apart.
        using Step = Arpeggiator::Step;
        const auto play = [&] (std::vector<int> notes, int steps)
        {
            heard.clear();
            loudnesses.clear();
            beat = 0.0;
            const auto from = now;
            std::vector<std::pair<int, M>> e;
            for (auto n : notes) e.push_back ({ from, M::noteOn (1, n, (juce::uint8) 100) });
            for (auto n : notes) e.push_back ({ from + steps * 6000 - 1, M::noteOff (1, n) }); // just before the next step
            runTo (from + steps * 6000 + 12000, e);
            return from;
        };
        const auto onNotes = [&] { std::vector<int> v; for (auto& h : ons()) v.push_back (h.note); return v; };
        check (a.isUntouched() == false && Arpeggiator().isUntouched(), "an arpeggiator as it first is is untouched");
        a.param ("mode").set (1.0f);
        check (a.param ("mode").text() == "My pattern" && a.patternLength() == 4, "my pattern starts as four steps up");
        play ({ 64, 60, 67 }, 6);
        check (onNotes() == std::vector<int> { 60, 64, 67, 72, 60, 64 }, "rows go up the held notes, and round again an octave up:" + told());
        {
            heard.clear();
            beat = 0.0;
            const auto t = now;
            runTo (t + 15000, { { t, M::noteOn (1, 64, 0.8f) }, { t + 240, M::noteOn (1, 60, 0.8f) }, { t + 480, M::noteOn (1, 67, 0.8f) },
                                { t + 14000, M::noteOff (1, 60) }, { t + 14000, M::noteOff (1, 64) }, { t + 14000, M::noteOff (1, 67) } });
            check (ons() == std::vector<Heard> { { t, 64, true }, { t + 240, 60, true }, { t + 6000, 64, true }, { t + 12000, 67, true } }
                       && heard[1] == Heard { t + 240, 64, false }, "keys a moment late join the first step:" + told());
            runTo (now + 12000);
        }
        play ({ 50 }, 4);
        check (onNotes() == std::vector<int> { 50, 62, 74, 86 }, "so that one key plays it too:" + told());

        a.usePattern ({ "test", 2, { Step { 0b101, 50 }, Step { 0b10, 100, false, 1 } } });
        play ({ 60, 64, 67 }, 4);
        check (onNotes() == std::vector<int> { 60, 67, 76, 60, 67, 76 } || onNotes() == std::vector<int> { 67, 60, 76, 67, 60, 76 }, "notes of a step together, and an octave up:" + told());
        check (loudnesses.size() == 6 && loudnesses[0] == 50 && loudnesses[2] == 100, "each step as loud as it says: " + juce::String (loudnesses.empty() ? -1 : loudnesses[0]));

        a.usePattern ({ "test", 2, { Step { 1, 100, true }, Step { 1 } } });
        auto from = play ({ 60 }, 4);
        check (ons().size() == 2 && heard.size() > 1 && heard[1] == Heard { from + 9000, 60, false }, "a tie holds the note into the next step:" + told());
        a.usePattern ({ "test", 2, { Step { 1, 100, true }, Step { 0 } } });
        from = play ({ 60 }, 2);
        check (ons().size() == 1 && heard.size() > 1 && heard[1] == Heard { from + 9000, 60, false }, "and through a rest:" + told());
        a.usePattern ({ "test", 3, { Step { 1 }, Step { 0 }, Step { 2 } } });
        from = play ({ 60, 64 }, 3);
        check (ons() == std::vector<Heard> { { from, 60, true }, { from + 12000, 64, true } } && heard[1] == Heard { from + 3000, 60, false }, "a rest is quiet:" + told());

        a.usePattern ({ "test", 2, { Step { 1 }, Step { 2, 100, false, 0, 0 } } });
        play ({ 60, 64 }, 8);
        check (onNotes() == std::vector<int> { 60, 60, 60, 60 }, "a step with no chance never plays:" + told());
        a.usePattern ({ "test", 2, { Step { 1 }, Step { 2, 100, false, 0, 50 } } });
        play ({ 60, 64 }, 200);
        {
            const auto o = onNotes();
            const auto n = std::count (o.begin(), o.end(), 64);
            check (n > 25 && n < 75, "half a chance plays about half the time: " + juce::String ((int) n));
        }
        a.usePattern ({ "test", 2, { Step { 1 }, Step { 2 } } });
        a.param ("octaves").set (1.0f / 3.0f);
        play ({ 60, 64 }, 6);
        check (onNotes() == std::vector<int> { 60, 64, 72, 76, 60, 64 }, "Octaves plays it again higher up:" + told());
        a.param ("octaves").set (0.0f);

        {
            a.usePattern ({ "test", 40, { Step { 0b11, 70, true, -2, 30 } } });
            a.setStep (39, Step { 0b10000000 });
            const auto xml = a.saveState();
            Arpeggiator b;
            b.loadState (*xml);
            check (b.patternLength() == 40 && b.getStep (0) == Step { 0b11, 70, true, -2, 30 } && b.getStep (39) == Step { 0b10000000 } && b.getStep (1) == Step { 0 }
                       && b.param ("mode").choiceIndex() == Arpeggiator::patternMode && ! b.isUntouched(), "the pattern is saved with it");
            auto old = Arpeggiator().saveState();
            old->deleteAllChildElementsWithTagName ("Pattern");
            for (auto* e : old->getChildWithTagNameIterator ("Param")) if (e->getStringAttribute ("id") == "mode") e->setAttribute ("value", 0.6);
            b.loadState (*old);
            check (b.param ("mode").text() == "As played" && b.getStep (0) == Arpeggiator::readyMade()[0].steps[0], "one saved before there were patterns keeps its order");
        }
        {
            // A slide: the next note begins before this one ends, so that a synth of one note glides. An accent is as hard as can be
            Step slides { 1, 100 }; slides.slide = true;
            Step hard { 2, 60 }; hard.accent = true;
            a.usePattern ({ "test", 2, { slides, hard } });
            from = play ({ 60, 64 }, 2);
            check (heard.size() >= 3 && heard[0] == Heard { from, 60, true } && heard[1] == Heard { from + 6000, 64, true } && heard[2] == Heard { from + 6000, 60, false }, "a slide joins two notes:" + told());
            check (loudnesses.size() == 2 && loudnesses[0] == 100 && loudnesses[1] == 127, "an accent is louder than its step says");
            check (heard.size() == 4 && ! heard[3].on && ! a.isBusy(), "and both end");
            a.usePattern ({ "test", 2, { slides, Step { 0 } } });
            play ({ 60 }, 2);
            check (ons().size() == 1 && heard.size() == 2 && ! heard[1].on, "a slide into a rest ends:" + told());
            a.usePattern ({ "test", 1, { slides } });
            play ({ 60 }, 3);
            check (! a.isBusy() && ! heard.empty() && ! heard.back().on, "a slide to the same note ends too:" + told());
            a.setStep (0, slides); a.setStep (1, hard);
            Arpeggiator b;
            b.loadState (*a.saveState());
            check (b.getStep (0).slide && ! b.getStep (0).accent && b.getStep (1).accent && ! b.getStep (1).slide, "slides and accents are saved");
        }
        for (auto& r : Arpeggiator::readyMade())
        {
            a.usePattern (r);
            play ({ 60, 64, 67 }, 16);
            check (r.name == "Empty" ? ons().empty() : ! ons().empty(), "ready-made: " + r.name);
        }
        a.loadState (*Arpeggiator().saveState());
        a.enabled = true;

        // In a song: the tempo, the click and arpeggiators that follow them
        Song s;
        check (s.tempo.text() == "120 BPM" && s.saveState()->getStringAttribute ("tempo").isEmpty(), "a song starts at 120 beats a minute, which isn't written");
        s.prepare (48000, block);
        s.click.set (1.0f);
        juce::AudioBuffer<float> out (2, block);
        std::vector<int> clicks;
        std::vector<float> loudest;
        int lastLoud = -100000;
        for (int b = 0; b < 400; ++b)
        {
            s.render (out, {});
            for (int i = 0; i < block; ++i)
            {
                const auto v = std::abs (out.getSample (0, i));
                if (v <= 0.01f) continue;
                if (b * block + i - lastLoud > 4800) { clicks.push_back (b * block + i); loudest.push_back (0.0f); }
                loudest.back() = juce::jmax (loudest.back(), v);
                lastLoud = b * block + i;
            }
        }
        check (clicks.size() == 5 && clicks[1] - clicks[0] == 24000 && clicks[4] - clicks[0] == 96000, "a click on each beat: " + juce::String (clicks.size()));
        check (loudest.size() == 5 && loudest[0] > loudest[1] * 1.3f && loudest[4] > loudest[3] * 1.3f, "louder on the first of each bar of four");
        s.click.set (0.0f);
        s.tempo.set ((140.0f - 40.0f) / 200.0f);
        s.beatsInBar.set (1.0f / 5.0f);
        const auto saved = s.saveState();
        {
            Song t;
            check (t.loadState (*saved) && t.tempo.natural() == 140.0f && t.beatsInBar.choiceIndex() == 1, "saved with the song");
            t.clear();
            check (t.tempo.natural() == 120.0f && t.beatsInBar.choiceIndex() == 2, "and a new song starts afresh");
        }
        temp.createDirectory();
        const auto file = temp.getChildFile ("beat.wav");
        makeTone (file, 2.0, 220.0, 48000.0);
        check (s.track.open (file).wasOk(), "a backing track");
        s.track.play();
        s.render (out, {});
        check (s.beatNow() < 0.1, "starting it from the beginning starts the beat again: " + juce::String (s.beatNow()));
        s.track.close();
        file.deleteFile();

        // An arpeggiator in a sound of the song, which keeps sounding when held
        auto& chain = s.current().keysplit.parts()[0]->chain;
        auto* arp = chain.arpeggiator();
        check (arp != nullptr && ! arp->enabled && arp->isUntouched(), "every sound has one, switched off");
        check (chain.saveState()->getChildByAttribute ("id", "arpeggiator") == nullptr, "which isn't saved, so that sounds from before compare equal");
        arp->enabled = true;
        arp->param ("hold").set (1.0f);
        const auto with = chain.saveState();
        check (with->getChildByAttribute ("id", "arpeggiator") != nullptr, "switched on, it is saved with the sound");
        juce::MidiBuffer m;
        m.addEvent (M::noteOn (1, 60, 0.8f), 0);
        s.render (out, m);
        m.clear();
        m.addEvent (M::noteOff (1, 60), 0);
        s.render (out, m);
        float after = 0.0f;
        for (int b = 0; b < 200; ++b) { s.render (out, {}); if (b > 100) after = juce::jmax (after, out.getMagnitude (0, block)); }
        check (after > 0.01f && s.current().keysplit.isKeyHeld(), "held, it plays on after the key is let go");
        {
            auto* other = s.addLayout();
            s.select (*other);
            for (int b = 0; b < 1000; ++b) s.render (out, {}); // longer than an echo may ring
            check (! s.current().keysplit.isKeyHeld() && ! chain.isBusy(), "what Hold keeps ends with a switch to another layout");
            s.select (*s.layouts()[0]);
            s.removeLayout (*other);
        }
        chain.loadState (*Chain().saveState());
        check (! arp->enabled && arp->isUntouched(), "a sound without one switches it off");
        chain.loadState (*with);
        check (arp->enabled && arp->param ("hold").isOn(), "and one with it brings it back");
        chain.loadState (*Chain().saveState());
    }

    if (section ("song notes"))
    {
        Song s;
        s.clear();
        const auto before = s.saveState()->toString();
        check (s.notes.isEmpty() && ! before.contains ("Notes"), "a song starts without notes, saved as before");
        s.notes = "Verse: Am F C G\nChorus x2 <loud> & \"high\"";
        const auto saved = s.saveState();
        {
            Song t;
            check (t.loadState (*saved) && t.notes == s.notes, "saved with the song, every character: " + t.notes);
            t.clear();
            check (t.notes.isEmpty(), "and a new song starts afresh");
        }
        NotesView view (s);
        view.setSize (900, 400);
        int edits = 0;
        view.onEdited = [&] { ++edits; };
        view.update();
        view.setEditing (true);
        check (view.isEditing() && view.textEditor().getText() == s.notes, "opened for typing");
        view.textEditor().setText ("Bridge", true);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50); // the editor says so afterwards
        check (s.notes == "Bridge", "what is typed is kept at once");
        view.setEditing (false);
        check (! view.isEditing() && edits == 1, "and done says so");
        view.setEditing (true); view.setEditing (false);
        check (edits == 1, "unless nothing changed");
        view.setEditing (true);
        s.notes = "Another song";
        view.update();
        check (! view.isEditing(), "another song closes the typing");
        view.setTextSize (200.0f);
        check (view.textSize() == 72.0f, "text can be large, within reason");
        s.notes = juce::String::repeatedString ("A long line of words to wrap. ", 400);
        view.update();
        check (view.getChildren().size() > 0, "a long page");
    }

    if (section ("MIDI clock"))
    {
        using M = juce::MidiMessage;
        std::mutex lock;
        std::vector<std::pair<double, M>> sent;
        MidiClock clock;
        clock.sendInstead ([&] (const M& m) { const std::scoped_lock l (lock); sent.push_back ({ juce::Time::getMillisecondCounterHiRes(), m }); });
        const auto taken = [&] { const std::scoped_lock l (lock); auto v = sent; sent.clear(); return v; };
        // What was sent, until one message that should be among it is: the clock's thread may be behind
        const auto takenWith = [&] (std::function<bool (const juce::MidiMessage&)> is)
        {
            std::vector<std::pair<double, juce::MidiMessage>> all;
            for (const auto end = juce::Time::getMillisecondCounterHiRes() + 2000.0;;)
            {
                for (auto& e : taken()) all.push_back (e);
                if (std::any_of (all.begin(), all.end(), [&] (const auto& e) { return is (e.second); })
                    || juce::Time::getMillisecondCounterHiRes() > end) return all;
                juce::Thread::sleep (5);
            }
        };
        const auto count = [] (const std::vector<std::pair<double, M>>& v, std::function<bool (const M&)> is) { int n = 0; for (auto& [t, m] : v) n += is (m); return n; };
        const auto isTick = [] (const M& m) { return m.isMidiClock(); };

        // As a song plays at 120 beats a minute, blocks of about 10 milliseconds
        auto run = [&] (double fromBeat, double seconds, bool plays)
        {
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            for (auto t = t0; t - t0 < seconds * 1000.0; t = juce::Time::getMillisecondCounterHiRes())
            {
                clock.heard (fromBeat + (t - t0) / 500.0, 120.0, plays, t);
                juce::Thread::sleep (10);
            }
            return fromBeat + (juce::Time::getMillisecondCounterHiRes() - t0) / 500.0;
        };
        auto beat = run (0.0, 0.2, false);
        taken();
        const auto fromBeat = beat;
        beat = run (beat, 1.0, false);
        auto heard = taken();
        const auto ticks = count (heard, isTick), due = juce::roundToInt ((beat - fromBeat) * 24.0); // a busy machine runs a little long
        check (std::abs (ticks - due) <= 6 && due >= 44, "24 ticks a beat, two beats a second: " + juce::String (ticks) + " of " + juce::String (due));
        if (ticks > 10)
        {
            double first = -1, last = 0;
            for (auto& [t, m] : heard) if (m.isMidiClock()) { if (first < 0) first = t; last = t; }
            const auto each = (last - first) / (ticks - 1);
            check (std::abs (each - 500.0 / 24.0) < 3.5, "evenly, about 21 ms apart: " + juce::String (each, 2));
        }
        check (count (heard, [] (const M& m) { return m.isMidiStart() || m.isMidiStop(); }) == 0, "nothing starts by itself");

        // Ticks of the old timing may still come before Start, for as long as the clock's thread takes to see
        // that the song starts: that depends on the machine, so they aren't counted. After it, ticks of the new.
        beat = run (0.0, 0.3, true);
        heard = takenWith ([] (const M& m) { return m.isMidiStart(); });
        {
            auto start = std::find_if (heard.begin(), heard.end(), [] (const auto& e) { return e.second.isMidiStart(); });
            const auto after = start == heard.end() ? 0 : std::count_if (start, heard.end(), [] (const auto& e) { return e.second.isMidiClock(); });
            check (start != heard.end() && after >= 1, "Start, from the first beat, and ticks after it: " + juce::String ((int) after));
        }
        beat = run (beat, 0.1, false);
        check (count (takenWith ([] (const M& m) { return m.isMidiStop(); }), [] (const M& m) { return m.isMidiStop(); }) == 1, "and Stop");
        const auto continuing = juce::Time::getMillisecondCounterHiRes();
        run (5.0, 0.1, true);
        heard = takenWith ([] (const M& m) { return m.isMidiContinue(); });
        // Past any tick of the old timing that was still on its way
        while (! heard.empty() && heard.front().second.isMidiClock()) heard.erase (heard.begin());
        check (heard.size() >= 2 && heard[0].second.isSongPositionPointer() && heard[1].second.isMidiContinue(), "from the middle, where it was and Continue");
        if (! heard.empty() && heard[0].second.isSongPositionPointer())
        {
            const auto* d = heard[0].second.getRawData();
            const auto at = d[1] | (d[2] << 7);
            // On a busy machine the clock may wake late. It is then to go on from where the song has come to, not from where it was.
            const auto due = (5.0 + (heard[0].first - continuing) / 500.0) * 4.0;
            check (at >= 20 && at <= (int) std::ceil (due) && at >= (int) std::floor (due) - 1, "five beats are 20 sixteenths, then the next: " + juce::String (at) + " at " + juce::String (due, 2));
        }
        run (5.0, 0.1, false);
        clock.sendInstead ({});
        // Once that returns nothing more can arrive, as sending holds the same lock. What came before it
        // (the clock may tick between any two lines here) is cleared only now, so none is counted.
        taken();
        juce::Thread::sleep (100);
        check (taken().empty(), "nothing is sent with nowhere to send it");

        // Following
        const auto now = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 48; ++i) clock.received (M::midiClock(), now - (47 - i) * 25.0);
        check (clock.followedTempo() == 0.0, "a clock that comes in isn't followed unless asked");
        clock.follows = true;
        for (int i = 0; i < 48; ++i) clock.received (M::midiClock(), now - (47 - i) * 25.0);
        check (std::abs (clock.followedTempo() - 100.0) < 0.5, "followed: " + juce::String (clock.followedTempo()));
        check (clock.received (M::midiStart(), now) && clock.starts() == 1 && ! clock.received (M::noteOn (1, 60, 1.0f), now), "Start is taken, a key isn't");

        Song s; AudioHost host (s);
        juce::AudioBuffer<float> out (2, 256);
        s.prepare (48000, 256);
        for (int i = 0; i < 100; ++i) s.render (out, {});
        check (! s.transportRuns() && s.beatNow() > 1.0, "the song's beat runs");
        host.clock.follows = true;
        host.receive (M::midiStart());
        s.render (out, {});
        check (s.transportRuns() && s.beatNow() < 0.1, "Start from elsewhere starts it again: " + juce::String (s.beatNow()));
        host.receive (M::midiStop());
        s.render (out, {});
        check (! s.transportRuns(), "Stop stops it");
        check (! host.hasQueued(), "clock messages don't reach the sounds");
        s.startBeat(); s.clockRuns = true;
        s.render (out, {});
        check (s.transportRuns() && s.beatNow() < 0.1, "so does Start on screen");
        s.clockRuns = false;
    }

    if (section ("effects that follow the tempo"))
    {
        constexpr int block = 256;
        const auto echoAt = [&] (Module& d, double tempo)
        {
            d.prepare (48000, block);
            d.clock.tempo = tempo;
            d.clock.beat = 0.0;
            d.prepare (48000, block); // the time starts where it is going, not gliding there
            juce::AudioBuffer<float> b (2, block);
            juce::MidiBuffer m;
            int loudestAt = -1; float loudest = 0.0f;
            for (int n = 0; n < 400; ++n)
            {
                b.clear();
                if (n == 0) { b.setSample (0, 0, 1.0f); b.setSample (1, 0, 1.0f); }
                d.process (b, m);
                for (int i = 0; i < block; ++i)
                    if (const auto v = std::abs (b.getSample (0, i)) + std::abs (b.getSample (1, i)); n * block + i > 100 && v > loudest) { loudest = v; loudestAt = n * block + i; }
            }
            return loudestAt;
        };
        auto delay = createDelay();
        delay->apply ({ { "wobble", 0.0f }, { "pingpong", 0.0f } });
        check (std::abs (echoAt (*delay, 120.0) - 18000) < 30, "the delay keeps its own time while not following: " + juce::String (echoAt (*delay, 120.0)));
        delay->param ("follow").set (3.0f / 6.0f);
        check (delay->param ("follow").text() == "1/8" && std::abs (echoAt (*delay, 120.0) - 12000) < 30, "an eighth at 120 is 250 ms: " + juce::String (echoAt (*delay, 120.0)));
        check (std::abs (echoAt (*delay, 100.0) - 14400) < 30, "and follows the tempo: " + juce::String (echoAt (*delay, 100.0)));
        delay->param ("follow").set (2.0f / 6.0f);
        check (std::abs (echoAt (*delay, 40.0) - 72000) < 30, "but no longer than the delay can be: " + juce::String (echoAt (*delay, 40.0)));

        auto trem = createTremolo();
        trem->apply ({ { "depth", 1.0f } });
        trem->param ("follow").set (2.0f / 7.0f);
        check (trem->param ("follow").text() == "1/4", "the tremolo follows quarters");
        trem->prepare (48000, block);
        juce::AudioBuffer<float> b (2, block);
        juce::MidiBuffer m;
        std::vector<float> level;
        double beat = 0.0;
        float jump = 0.0f, last = -1.0f;
        for (int n = 0; n < 1500; ++n)
        {
            if (n == 900) beat = 0.37; // the backing track starting again, off the beat
            trem->clock.tempo = 120.0;
            trem->clock.beat = beat;
            for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (b.getWritePointer (c), 0.5f, block);
            trem->process (b, m);
            for (int i = 0; i < block; ++i)
            {
                const auto v = b.getSample (0, i);
                if (last >= 0.0f) jump = juce::jmax (jump, std::abs (v - last));
                last = v;
                if (i == 0) level.push_back (v);
            }
            beat += block * 2.0 / 48000.0;
        }
        // Each block starts 1/93.75 of a beat later. Look for the loudest points between blocks 300 and 700.
        std::vector<double> peaks;
        for (size_t i = 301; i + 1 < 700; ++i)
            if (level[i] > level[i - 1] && level[i] >= level[i + 1] && level[i] > 0.4f) peaks.push_back (std::fmod (i * block * 2.0 / 48000.0, 1.0));
        bool onTheBeat = peaks.size() >= 4;
        for (auto p : peaks) onTheBeat = onTheBeat && std::abs (p - 0.25) < 0.03; // its loudest is a quarter of the way through each beat
        check (onTheBeat, "the tremolo pulses with the beat: " + juce::String (peaks.size()) + (peaks.empty() ? juce::String() : " at " + juce::String (peaks[0], 3)));
        check (jump < 0.01f, "and moves to a new beat without a jump: " + juce::String (jump));
        peaks.clear();
        for (size_t i = 1201; i + 1 < level.size(); ++i)
            if (level[i] > level[i - 1] && level[i] >= level[i + 1] && level[i] > 0.4f) peaks.push_back (std::fmod ((double) (i - 900) * block * 2.0 / 48000.0 + 0.37, 1.0));
        onTheBeat = peaks.size() >= 3;
        for (auto p : peaks) onTheBeat = onTheBeat && std::abs (p - 0.25) < 0.03;
        check (onTheBeat, "but soon is on it: " + juce::String (peaks.size()) + (peaks.empty() ? juce::String() : " at " + juce::String (peaks[0], 3)));

        // A song tells them
        Song s;
        s.prepare (48000, block);
        s.tempo.set ((90.0f - 40.0f) / 200.0f);
        auto& chain = s.current().keysplit.parts()[0]->chain;
        auto* added = chain.addEffect ("delay", 0);
        juce::AudioBuffer<float> out (2, block);
        juce::MidiBuffer note;
        note.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
        s.render (out, note);
        for (int n = 0; n < 50; ++n) s.render (out, {}); // the new order fades in first
        check (added != nullptr && added->clock.tempo == 90.0 && added->clock.beat > 0.0, "a song gives its tempo to the effects: "
               + juce::String (added == nullptr ? -1.0 : added->clock.tempo.load()) + " " + juce::String (added == nullptr ? -1.0 : added->clock.beat.load()) + " " + juce::String (chain.numEffects()));
    }

    if (section ("recording"))
    {
        const auto folder = temp.getChildFile ("Recordings");
        const auto wave = [] (juce::int64 i) { return 0.5f * (float) std::sin ((double) i * 0.01) + 0.0001f * (float) (i % 7); };
        juce::int64 played = 0;
        std::vector<float> l (480), r (480);
        const auto play = [&] (Recorder& rec, int frames)
        {
            for (int done = 0; done < frames; done += 480)
            {
                const auto n = juce::jmin (480, frames - done);
                for (int i = 0; i < n; ++i) { l[(size_t) i] = wave (played + i); r[(size_t) i] = -wave (played + i); }
                rec.push (l.data(), r.data(), n);
                played += n;
                if ((played / 480) % 100 == 0) rec.flush(); // every second, as the disk would
            }
        };
        const auto read = [] (const juce::File& f, juce::AudioBuffer<float>& into)
        {
            juce::FlacAudioFormat flac;
            std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (f.createInputStream().release(), true));
            if (reader == nullptr) return std::pair<double, int> { 0.0, 0 };
            into.setSize (2, (int) reader->lengthInSamples);
            reader->read (&into, 0, (int) reader->lengthInSamples, 0, true, true);
            return std::pair<double, int> { reader->sampleRate, (int) reader->bitsPerSample };
        };
        const auto matches = [&] (const juce::AudioBuffer<float>& b, juce::int64 from)
        {
            float worst = 0.0f;
            for (int i = 0; i < b.getNumSamples(); ++i)
                worst = juce::jmax (worst, std::abs (b.getSample (0, i) - wave (from + i)), std::abs (b.getSample (1, i) + wave (from + i)));
            return worst < 1.0e-6f;
        };

        Recorder rec;
        rec.prepare (48000.0);
        play (rec, 1000);
        check (! rec.isRecording() && rec.keptSeconds() == 0.0, "nothing is kept while it isn't asked for");
        const auto file = folder.getChildFile ("one.flac");
        check (rec.start (file) && rec.isRecording(), "starts");
        const auto startedAt = played;
        play (rec, 48000 * 3 + 123);
        check (std::abs (rec.seconds() - 3.0026) < 0.001, "counts the time: " + juce::String (rec.seconds()));
        rec.stop();
        play (rec, 5000); // after it stopped
        rec.flush();
        juce::AudioBuffer<float> got;
        const auto [rate, bits] = read (file, got);
        check (rate == 48000.0 && bits == 24 && got.getNumSamples() == 48000 * 3 + 123, "a 24-bit FLAC file of exactly what came between start and stop: " + juce::String (got.getNumSamples()));
        check (matches (got, startedAt), "with the sound as it was");
        check (rec.lastSaved() == file && rec.problem().isEmpty() && rec.finishedCount() == 1, "and says it is finished");

        const auto plain = temp.getChildFile ("a plain file"); // which nothing can go inside, on any system
        plain.replaceWithText ("not a folder");
        check (! rec.start (plain.getChildFile ("x.flac")) && rec.problem().isNotEmpty() && ! rec.isRecording(), "a file that can't be written is said so");

        // The last minutes
        rec.keepLast (1);
        play (rec, 48000 * 70);
        check (std::abs (rec.keptSeconds() - 60.0) < 0.01, "keeps the last minute: " + juce::String (rec.keptSeconds()));
        const auto kept = folder.getChildFile ("kept.flac");
        const auto keptFrom = played - 48000 * 60;
        check (rec.saveKept (kept), "saves it");
        play (rec, 48000 * 2); // the music goes on meanwhile
        rec.flush();
        got.setSize (2, 0);
        read (kept, got);
        check (got.getNumSamples() == 48000 * 60 && matches (got, keptFrom), "as it was: " + juce::String (got.getNumSamples()));
        check (rec.finishedCount() == 2, "and says so");
        {
            const auto again = folder.getChildFile ("both.flac");
            rec.start (again);
            const auto from = played;
            play (rec, 24000);
            rec.stop();
            rec.flush();
            read (again, got);
            check (got.getNumSamples() == 24000 && matches (got, from), "recording while keeping");
        }
        rec.keepLast (0);
        check (rec.keptSeconds() == 0.0 && ! rec.saveKept (kept), "not keeping lets it go");

        rec.start (folder.getChildFile ("cut.flac"));
        play (rec, 4800);
        rec.prepare (44100.0);
        check (! rec.isRecording(), "a change of sample rate ends a recording");
        rec.flush();
        read (folder.getChildFile ("cut.flac"), got);
        check (got.getNumSamples() == 4800, "with what it had");

        // Played into from another thread, as by the sound card, while the buttons are pressed
        {
            Recorder busy;
            busy.prepare (48000.0);
            std::atomic<bool> done { false };
            std::thread card ([&]
            {
                std::vector<float> a (256, 0.25f), b (256, -0.25f);
                while (! done.load()) { busy.push (a.data(), b.data(), 256); std::this_thread::sleep_for (std::chrono::microseconds (500)); }
            });
            juce::Random pick (3);
            for (int i = 0; i < 60; ++i)
            {
                switch (pick.nextInt (5))
                {
                    case 0: busy.start (folder.getChildFile ("busy" + juce::String (i) + ".flac")); break;
                    case 1: busy.stop(); break;
                    case 2: busy.keepLast (pick.nextInt (2)); break;
                    case 3: busy.saveKept (folder.getChildFile ("busy-kept" + juce::String (i) + ".flac")); break;
                    default: busy.flush(); break;
                }
                std::this_thread::sleep_for (std::chrono::milliseconds (10));
            }
            done = true;
            card.join();
            busy.stop();
            busy.flush();
            check (! busy.isRecording() && ! busy.isSaving(), "starting, stopping and saving while it plays");
        }

        // The click is kept apart
        Song song;
        song.prepare (48000, 256);
        song.click.set (1.0f);
        juce::AudioBuffer<float> out (2, 256), clicks (2, 256);
        float inClicks = 0.0f, inOut = 0.0f;
        for (int b = 0; b < 200; ++b)
        {
            song.render (out, {}, {}, &clicks);
            inClicks = juce::jmax (inClicks, clicks.getMagnitude (0, 256));
            inOut = juce::jmax (inOut, out.getMagnitude (0, 256));
        }
        check (inClicks > 0.1f && inOut == 0.0f, "the click can be kept out of what is recorded");

        // From the window
        {
            Song s; AudioHost host (s);
            SongLibrary songs (temp.getChildFile ("Songs"));
            PatchLibrary sounds (temp.getChildFile ("rec-sounds"));
            MainView view (s, host, sounds, songs, nullptr);
            s.name = "Gig: night/one";
            const auto f = view.recordingFile();
            check (f.getParentDirectory() == temp.getChildFile ("Recordings") && f.getFileName().startsWith ("Gig night") && f.hasFileExtension ("flac"),
                   "recordings are named after the song, in the Recordings folder: " + f.getFileName());
            view.toggleRecording();
            check (host.recorder.isRecording() && host.recorder.file().existsAsFile(), "the Record button starts one");
            view.toggleRecording();
            host.recorder.flush();
            check (! host.recorder.isRecording() && host.recorder.lastSaved().existsAsFile(), "and stops it");
        }
    }

    if (section ("exporting songs"))
    {
        const auto before = SampleStore::onlyIn;
        const auto here = temp.getChildFile ("Export here"), there = temp.getChildFile ("Export there");
        SampleStore::onlyIn = here;
        const auto own = SampleStore::ownFolder();
        own.createDirectory();
        own.getChildFile ("Hum-0123456789ab.flac").replaceWithText ("the hum");
        temp.getChildFile ("Elsewhere").createDirectory();
        const auto track = makeTone (temp.getChildFile ("Elsewhere").getChildFile ("beat.wav"), 0.2, 220.0, 48000.0);

        // A song as it is saved: a backing track, a recording on a key, a sample pack and a plugin
        Song a;
        a.track.open (track);
        a.name = "Opener";
        auto opener = a.saveState();
        {
            // Put in by hand, as these need files and plugins the tests don't have
            auto* extra = opener->createNewChildElement ("Extra"); // anywhere in the song counts
            auto* p = extra->createNewChildElement ("Module");
            p->setAttribute ("id", "player");
            p->createNewChildElement ("Key")->setAttribute ("file", "Hum-0123456789ab.flac");
            p->createNewChildElement ("Key")->setAttribute ("file", "Gone-0123456789ab.flac");
            auto* sampler = extra->createNewChildElement ("Module");
            sampler->setAttribute ("id", "sampler");
            sampler->setAttribute ("bank", SamplePack::all().empty() ? juce::String ("strings") : SamplePack::all()[0].id);
            extra->createNewChildElement ("Module")->setAttribute ("plugin", "Fancy Verb");
        }
        SongPack::Uses uses;
        uses.add (*opener);
        check (uses.tracks.size() == 1 && uses.tracks[0] == track && uses.recordings.size() == 2 && uses.packs.size() == 1 && uses.plugins == juce::StringArray { "Fancy Verb" },
               "finds what a song uses: " + uses.recordings.joinIntoString (", "));

        Song b;
        b.name = "Closer";
        std::vector<std::pair<juce::String, std::unique_ptr<juce::XmlElement>>> list;
        list.emplace_back ("Opener", std::move (opener));
        list.emplace_back ("Closer", b.saveState());
        const SetList gig { "Gig", { "Opener", "Closer" } };
        const auto packed = temp.getChildFile ("gig.easykeys");
        juce::StringArray leftOut;
        const auto written = SongPack::write (packed, list, &gig, leftOut);
        check (written.wasOk() && packed.existsAsFile(), "writes one file: " + written.getErrorMessage());
        check (leftOut.size() == 1 && leftOut[0].contains ("Gone"), "and says what had to be left out: " + leftOut.joinIntoString ("; "));

        // On another computer, where nothing is
        SampleStore::onlyIn = there;
        juce::String problem;
        auto pack = SongPack::open (packed, problem);
        check (pack != nullptr && pack->songNames() == juce::StringArray { "Opener", "Closer" } && pack->setList() && pack->setList()->name == "Gig", "opens: " + problem);
        check (pack != nullptr && pack->pluginsUsed() == juce::StringArray { "Fancy Verb" }, "names the plugins");
        if (pack != nullptr && ! SamplePack::all().empty())
            check (pack->missingPacks().contains (SamplePack::all()[0].name) != SamplePack::all()[0].isInstalled(), "and sample packs that aren't here");
        SongLibrary theirSongs (there.getChildFile ("Songs"));
        SetLists theirSets (there.getChildFile ("Set lists"));
        const auto theirTracks = there.getChildFile ("Backing tracks");
        juce::StringArray added;
        check (pack != nullptr && pack->clashes (theirSongs, theirSets).isEmpty(), "no names are taken there");
        const auto put = pack != nullptr ? pack->install (theirSongs, theirSets, theirTracks, false, added) : juce::Result::fail ("not open");
        check (put.wasOk() && added == juce::StringArray { "Opener", "Closer", "Gig (set list)" }, "puts it all in: " + put.getErrorMessage() + " " + added.joinIntoString (", "));
        check (SampleStore::ownFolder().getChildFile ("Hum-0123456789ab.flac").loadFileAsString() == "the hum", "the recordings go with the player's own");
        check (theirTracks.getChildFile ("beat.wav").getSize() == track.getSize(), "the backing track goes in its folder");
        {
            Song c;
            const auto xml = theirSongs.read ("Opener");
            check (xml != nullptr && c.loadState (*xml) && c.track.exists() && c.track.file() == theirTracks.getChildFile ("beat.wav"), "the song finds its backing track there");
        }
        check (theirSets.read ("Gig") && theirSets.read ("Gig")->songs == gig.songs, "and the set list its songs");

        // Again: the names are taken now
        juce::StringArray clash = pack != nullptr ? pack->clashes (theirSongs, theirSets) : juce::StringArray();
        check (clash == juce::StringArray { "Opener", "Closer", "Gig (set list)" }, "says which names are taken: " + clash.joinIntoString (", "));
        added.clear();
        if (pack != nullptr) pack->install (theirSongs, theirSets, theirTracks, false, added);
        check (added == juce::StringArray { "Opener 2", "Closer 2", "Gig 2 (set list)" } && theirSets.read ("Gig 2") && theirSets.read ("Gig 2")->songs == juce::StringArray { "Opener 2", "Closer 2" },
               "keeping both numbers the new ones, and the set list follows: " + added.joinIntoString (", "));
        check (theirTracks.findChildFiles (juce::File::findFiles, false).size() == 1, "the same backing track isn't copied twice");
        added.clear();
        if (pack != nullptr) pack->install (theirSongs, theirSets, theirTracks, true, added);
        check (added == juce::StringArray { "Opener", "Closer", "Gig (set list)" } && theirSongs.names().size() == 4, "or they replace them");

        // What isn't one
        temp.getChildFile ("not.easykeys").replaceWithText ("hello");
        check (SongPack::open (temp.getChildFile ("not.easykeys"), problem) == nullptr && problem.contains ("isn't"), "something else is said so: " + problem);

        // One made to write where it shouldn't
        {
            juce::ZipFile::Builder z;
            const auto add = [&] (const juce::String& path, const juce::String& text)
            {
                z.addEntry (new juce::MemoryInputStream (juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()), true), 0, path, juce::Time::getCurrentTime());
            };
            add ("EasyKeys pack.xml", "<EasyKeysPack version=\"1\"><Recording file=\"../../evil.flac\"/><Track name=\"../../evil.wav\" entry=\"t\"/>"
                                      "<Song name=\"../Evil\" entry=\"s\"/></EasyKeysPack>");
            add ("recordings/../../evil.flac", "x");
            add ("t", "x");
            add ("s", "<Song><Track file=\"packed:0\"/></Song>");
            const auto bad = temp.getChildFile ("bad.easykeys");
            { juce::FileOutputStream out (bad); out.setPosition (0); out.truncate(); z.writeToStream (out, nullptr); }
            auto evil = SongPack::open (bad, problem);
            const auto into = temp.getChildFile ("Evil target");
            SongLibrary evilSongs (into.getChildFile ("a").getChildFile ("Songs"));
            SetLists evilSets (into.getChildFile ("a").getChildFile ("Set lists"));
            added.clear();
            if (evil != nullptr) evil->install (evilSongs, evilSets, into.getChildFile ("a").getChildFile ("Tracks"), false, added);
            const auto all = temp.findChildFiles (juce::File::findFiles, true, "evil*");
            bool outside = false;
            for (auto& f : all) outside = outside || ! f.isAChildOf (into.getChildFile ("a"));
            check (! outside, "a pack can't write outside its places: " + juce::String (all.size()));
        }
        SampleStore::onlyIn = before;
    }

    if (section ("renaming and deleting songs"))
    {
        const auto folder = temp.getChildFile ("Manage");
        SongLibrary lib (folder.getChildFile ("Songs"));
        SetLists lists (folder.getChildFile ("Set lists"));
        Song a;
        for (auto* n : { "Alpha", "Beta", "Gamma" }) lib.save (n, a);
        lists.save ({ "Gig", { "Alpha", "Beta", "Alpha" } });
        lists.save ({ "Other", { "Gamma" } });

        check (lib.rename ("Alpha", "Beta").failed() && lib.exists ("Alpha"), "a name that is taken is refused");
        check (lib.rename ("Alpha", "First").wasOk() && ! lib.exists ("Alpha") && lib.exists ("First") && lib.read ("First")->getStringAttribute ("name") == "First", "renames a song");
        check (lists.renameSong ("Alpha", "First") == juce::StringArray { "Gig" } && lists.read ("Gig")->songs == juce::StringArray { "First", "Beta", "First" }, "and in the set lists");
        check (lists.containing ("Beta") == juce::StringArray { "Gig" } && lists.containing ("Gamma") == juce::StringArray { "Other" }, "knows which set lists have a song");
        check (lib.rename ("Beta", "beta").wasOk() && lib.names().contains ("beta") && ! lib.names().contains ("Beta"), "only the spelling can change too");
        check (lib.remove ("Gamma") && ! lib.exists ("Gamma") && ! lib.remove ("Gamma"), "deletes a song");
        check (lists.remove ("Other") && ! lists.exists ("Other"), "and a set list");

        // In the window, and with the song that is open
        {
            Song s; AudioHost host (s);
            PatchLibrary sounds (temp.getChildFile ("manage-sounds"));
            MainView view (s, host, sounds, lib, nullptr);
            view.openSong ("First");
            SongsView songsView (lib, lists);
            songsView.openSong = [&] { return s.name; };
            songsView.isInPlayingSet = [&] (const juce::String& n) { return view.setPlayer().isRunning() && view.setPlayer().list().songs.contains (n); };
            songsView.onRenamed = [&] (const juce::String& from, const juce::String& to) { view.songRenamed (from, to); };
            songsView.onDeleted = [&] (const juce::StringArray& gone) { view.songsDeleted (gone); };
            songsView.select ({ "First" });
            songsView.rename ("Opener");
            check (s.name == "Opener" && lib.exists ("Opener") && lists.read ("Gig")->songs[0] == "Opener" && ! view.isEdited(), "renaming the open song keeps it open, unchanged");
            songsView.select ({ "Opener" });
            songsView.removeNow ({ "Opener" });
            check (! lib.exists ("Opener") && s.name == "Opener" && view.isEdited(), "deleting it leaves it open, to be saved again");

            lib.save ("Opener", s);
            view.openSong ("Opener");
            view.playSet (*lists.read ("Gig"), 0);
            songsView.reload ({ "Opener" });
            songsView.rename ("Elsewhere");
            songsView.removeNow ({ "Opener" });
            check (lib.exists ("Opener") && ! lib.exists ("Elsewhere"), "a song of the set that is playing stays as it is");
            view.leaveSet();
        }
    }

    if (section ("set lists"))
    {
        constexpr int block = 256;
        using M = juce::MidiMessage;
        const auto folder = temp.getChildFile ("Set test");
        SetLists lists (folder.getChildFile ("Set lists"));
        check (lists.names().isEmpty() && lists.unusedName() == "Set 1", "none at first");
        check (lists.save ({ "Friday", { "One", "Two" } }).wasOk() && lists.names() == juce::StringArray { "Friday" } && lists.unusedName() == "Set 1", "saves one");
        check (lists.save ({ "Set 1", {} }).wasOk() && lists.unusedName() == "Set 2", "new ones get a free name");
        auto read = lists.read ("Friday");
        check (read && read->name == "Friday" && read->songs == juce::StringArray { "One", "Two" }, "reads it back");
        check (lists.rename ("Friday", "Set 1").failed() && lists.rename ("Friday", "Saturday").wasOk() && lists.names() == juce::StringArray { "Saturday", "Set 1" }, "renames, but not onto another");
        check (lists.remove ("Set 1") && lists.names().size() == 1 && ! lists.read ("Set 1"), "deletes");
        check (lists.save ({ " / ", {} }).failed(), "a name needs letters");

        // Songs to play: their layouts are named after them
        SongLibrary songs (folder.getChildFile ("Songs"));
        {
            Song maker;
            for (const auto& [name, count] : { std::pair<const char*, int> { "One", 2 }, { "Two", 3 }, { "Three", 1 } })
            {
                maker.clear();
                maker.current().name = juce::String (name) + " 1";
                for (int i = 2; i <= count; ++i) { auto* l = maker.addLayout(); l->name = juce::String (name) + " " + juce::String (i); maker.select (*l); }
                check (songs.save (name, maker).wasOk(), juce::String ("saves ") + name);
            }
        }

        Song song;
        song.prepare (48000, block);
        juce::AudioBuffer<float> out (2, block);
        const auto run = [&] (std::vector<M> events, int blocks)
        {
            juce::MidiBuffer m;
            for (auto& e : events) m.addEvent (e, 3);
            float peak = 0.0f;
            for (int i = 0; i < blocks; ++i) { song.render (out, m); m.clear(); peak = juce::jmax (peak, out.getMagnitude (0, block)); }
            song.sync();
            return peak;
        };
        const auto where = [&] { return song.name + ": " + song.current().name; };
        {
            SetPlayer set (song, songs);
            juce::String problem;
            const auto ready = [&] (int p) { for (int i = 0; i < 50 && ! set.isReady (p); ++i) set.work(); return set.isReady (p); };
            const auto step = [&] (int d) { problem = {}; return set.step (d, problem); };
            using Step = SetPlayer::Step;

            check (set.start ({ "Gig", {} }).isNotEmpty() && ! set.isRunning(), "an empty set doesn't start");
            check (set.start ({ "Gig", { "Gone", "One", "Missing", "Two", "Three", "Two" } }).contains ("Gone") && set.isRunning() && set.position() == 1 && where() == "One: One 1",
                   "starts at the first song that can be read: " + where());
            check (step (1) == Step::layout && where() == "One: One 2", "steps through the layouts");
            check (ready (3) && ! set.isReady (2), "the next song is made ready while this one plays, passing over a missing one");
            run ({ M::noteOn (1, 60, 0.8f) }, 20);
            check (step (1) == Step::song && where() == "Two: Two 1" && problem.contains ("Missing") && set.position() == 3, "after the last layout, the next song, passing over a missing one: " + problem);
            check (run ({}, 20) > 0.01f, "a key held across the change of song sounds on");
            run ({ M::noteOff (1, 60) }, 400);
            check (run ({}, 20) < 1.0e-3f, "until it is let go");
            check (set.isReady (1), "the song just left is kept, to step back to");

            check (ready (4), "and then the one after");
            step (1); step (1);
            check (where() == "Two: Two 3" && ! set.isAtEnd(), "its last layout");
            {
                // Made ready, it is switched to without being read again: with its file out of the way, it still opens.
                // (Not by timing it, which a busy machine can get wrong.)
                const auto files = songs.where().findChildFiles (juce::File::findFiles, false, "Three.*");
                check (files.size() == 1 && ready (4), "the next song is ready");
                const auto away = files.isEmpty() ? juce::File() : files[0].getSiblingFile ("moved away for a moment");
                check (files.size() == 1 && files[0].moveFileTo (away), "its file can be moved away");
                check (step (1) == Step::song && where() == "Three: Three 1", "a song made ready is switched to without being read again");
                if (files.size() == 1) away.moveFileTo (files[0]);
            }

            check (step (-1) == Step::song && where() == "Two: Two 3", "back steps into the last layout of the song before");
            check (step (-1) == Step::layout && step (-1) == Step::layout && step (-1) == Step::song && where() == "One: One 2" && problem.contains ("Missing"), "and so on, back to the first");
            check (step (-1) == Step::layout && step (-1) == Step::none && where() == "One: One 1", "which is where it ends");

            // Changes are kept for the rest of the set, and only saved when asked
            song.level.set (0.3f);
            check (set.editedSongs() == juce::StringArray { "One" }, "a change is noticed");
            step (1); step (1);
            check (where() == "Two: Two 1" && set.editedSongs() == juce::StringArray { "One" }, "and remembered when the song is left");
            song.keysLevel.set (0.4f);
            step (1); step (1); step (1);
            check (where() == "Three: Three 1" && set.editedSongs() == juce::StringArray { "One", "Two" }, "a second song changed");
            check (ready (5) && step (1) == Step::song && where() == "Two: Two 1" && std::abs (song.keysLevel.get() - 0.4f) < 1.0e-6f, "a song twice in the set has its changes the second time too");
            check (set.jump (1).isEmpty() && where() == "One: One 1" && std::abs (song.level.get() - 0.3f) < 1.0e-6f, "and a song far back gets them again");
            const auto file = songs.read ("One");
            check (file != nullptr && ! file->hasAttribute ("level"), "its file is as it was");

            const auto session = set.saveState();
            {
                SetPlayer again (song, songs);
                again.restoreState (*session);
                check (again.isRunning() && again.position() == 1 && again.list().songs.size() == 6 && again.editedSongs() == juce::StringArray { "One", "Two" }, "a set and its changes come back with the session");
            }
            check (set.saveEdits().wasOk() && set.editedSongs().isEmpty(), "saves the changes");
            const auto saved = songs.read ("Two");
            check (songs.read ("One")->hasAttribute ("level") && saved != nullptr && saved->hasAttribute ("keysLevel") && saved->getStringAttribute ("name") == "Two", "to their files");

            // The set list changed while it plays
            set.update ({ "Gig", { "Three", "Two", "One" } });
            check (set.position() == 2 && where() == "One: One 1", "the song playing is found again");
            check (step (-1) == Step::song && where() == "Two: Two 3", "and steps follow the new order");
            set.update ({ "Gig", { "Three" } });
            check (set.list().songs == juce::StringArray { "Three", "Two" } && set.position() == 1, "the song playing stays in it");
            set.renamed ("Gig", "Show");
            check (set.list().name == "Show", "renamed");

            // Too much to keep in memory
            set.start ({ "Small", { "One", "Two", "Three" } });
            set.budget = 5;
            check (ready (1), "two songs of two and three sounds fit");
            step (1); step (1);
            check (where() == "Two: Two 1" && set.isReady (0), "the one left is kept while it fits");
            check (ready (2) && ! set.isReady (0), "but gives way to the next");
            set.start ({ "Small", { "Two", "One" } });
            set.budget = 4;
            check (! ready (1), "a song that doesn't fit isn't readied");
            step (1); step (1);
            check (step (1) == Step::song && where() == "One: One 1", "it opens when stepped to");
            step (1);
            check (set.isAtEnd() && step (1) == Step::none, "and the set ends with its last layout");

            set.stop();
            check (! set.isRunning() && where() == "One: One 2", "stopping leaves the song playing");
            check (step (1) == Step::none && step (-1) == Step::layout && step (-1) == Step::none && where() == "One: One 1", "out of a set, steps stay in the song");
        }
        run ({}, 1000); // longer than an echo may ring
        check (song.numLoaded() == 2, "nothing is left behind: " + juce::String (song.numLoaded()));

        // From the window, the keys and a pedal
        {
            Song s; AudioHost host (s);
            PatchLibrary sounds (temp.getChildFile ("set-sounds"));
            MainView view (s, host, sounds, songs, nullptr);
            view.setSize (1280, 800);
            const auto turn = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
            view.playSet ({ "Gig", { "One", "Two" } }, 0);
            check (waitFor ([&] { return view.setPlayer().isRunning() && s.name == "One"; }), "a set starts");
            view.keyPressed (juce::KeyPress (juce::KeyPress::pageDownKey));
            view.keyPressed (juce::KeyPress (juce::KeyPress::pageDownKey));
            check (s.name == "Two" && s.current().name == "Two 1", "Page Down steps through layouts and songs");
            view.keyPressed (juce::KeyPress (juce::KeyPress::pageUpKey));
            check (s.name == "One" && s.current().name == "One 2", "Page Up steps back");

            auto& next = view.stepParam (1);
            next.learn (Param::codeOf (1, 80));
            for (int v : { 127, 0 }) host.noteMoved (M::controllerEvent (1, 80, v));
            waitFor ([&] { return s.name == "Two"; }); // as soon as it has come through, however slow the machine
            turn (60);                                  // and a little longer, for a second step that shouldn't come
            check (s.name == "Two" && s.current().name == "Two 1", "a pedal steps once for each press");
            next.learned.isLatching = true;
            host.noteMoved (M::controllerEvent (1, 80, 127));
            waitFor ([&] { return s.current().name == "Two 2"; });
            host.noteMoved (M::controllerEvent (1, 80, 0));
            waitFor ([&] { return s.current().name == "Two 3"; });
            check (s.current().name == "Two 3", "or for each change, if it says itself whether it is down");

            // Against the time that truly passed, as a busy machine oversleeps
            const auto firstTap = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 4; ++i) { if (i > 0) juce::Thread::sleep (400); view.tapTempo(); }
            const auto tapped = (float) (60000.0 * 3.0 / (juce::Time::getMillisecondCounterHiRes() - firstTap));
            check (std::abs (s.tempo.natural() - tapped) <= 4.0f && tapped > 100.0f, "tapped at " + juce::String (tapped, 1) + " beats a minute: " + s.tempo.text());

            auto* arp = view.selectedPart().chain.arpeggiator();
            view.show (*arp);
            turn (600); // the strip looks a few times a second for what has gone
            {
                const ModulePanel* shown = nullptr;
                std::function<void (juce::Component&)> find = [&] (juce::Component& c)
                {
                    for (auto* x : c.getChildren()) { if (auto* p = dynamic_cast<ModulePanel*> (x)) shown = p; find (*x); }
                };
                find (view);
                check (shown != nullptr && &shown->shows() == arp, "the arpeggiator's panel stays open");
            }
            arp->enabled = true;
            arp->param ("mode").set (1.0f);
            for (int i = 0; i < 3; ++i) view.keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
            check (arp->enabled && arp->param ("mode").get() == 1.0f, "the arpeggiator stays while trying other sounds");

            s.level.set (0.7f);
            view.leaveSet();
            turn (50);
            check (view.setPlayer().isRunning(), "leaving a set with changes asks first");
            juce::ModalComponentManager::getInstance()->cancelAllModalComponents();
            turn (50);
            check (view.setPlayer().isRunning(), "and cancelling stays in it");
            view.setPlayer().stop();
            view.saveSession();
        }
    }

    if (section ("songs and layouts"))
    {
        constexpr int block = 256;
        constexpr float quiet = 1.0e-3f, heard = 1.0e-2f;
        using M = juce::MidiMessage;
        const auto on = [] (int n) { return M::noteOn (1, n, 0.8f); };
        const auto off = [] (int n) { return M::noteOff (1, n); };
        struct Level { float left = 0, right = 0, step = 0; };
        const auto play = [&] (Song& s, std::vector<M> events, int blocks = 40) // loudness over the second half
        {
            juce::AudioBuffer<float> b (2, block);
            juce::MidiBuffer m;
            for (auto& e : events) m.addEvent (e, 3);
            Level level;
            for (int i = 0; i < blocks; ++i)
            {
                s.render (b, m);
                m.clear();
                if (i < blocks / 2) continue;
                level.left = juce::jmax (level.left, b.getMagnitude (0, 0, block));
                level.right = juce::jmax (level.right, b.getMagnitude (1, 0, block));
            }
            return level;
        };
        const auto side = [] (Layout& l, float pan) // tells the layouts apart
        {
            auto& p = *l.keysplit.parts()[0];
            for (int i = 0; i < p.chain.numEffects(); ++i) p.chain.effectAt (i).enabled = false;
            p.param ("pan").set (pan);
        };

        Song s;
        s.prepare (48000, block);
        auto& a = s.current();
        side (a, 0.0f);
        auto& b = *s.addLayout();
        side (b, 1.0f);
        check (&s.current() == &a && s.indexOf (b) == 1 && b.name == "Layout 2", "a new layout goes after the current one");

        auto l = play (s, { on (60) });
        check (l.left > heard && l.right < quiet, "only the current layout plays");
        s.select (b);
        l = play (s, {});
        check (l.left > heard && l.right < quiet, "a held key keeps its sound when the layout changes");
        l = play (s, { on (64) });
        check (l.left > heard && l.right > heard, "new keys play the new layout alongside it");
        l = play (s, { off (60) }, 200);
        check (l.left < quiet && l.right > heard, "and letting go ends the old sound");
        play (s, { off (64) }, 200);

        play (s, { M::programChange (1, 0), on (60) });
        check (&s.current() == &b && s.sync() && &s.current() == &a && ! s.sync(), "a program change is noticed");
        l = play (s, {});
        check (l.left > heard && l.right < quiet, "a key right after a program change plays the new layout");
        play (s, { M::programChange (1, 9) });
        check (! s.sync(), "a program without a layout does nothing");

        // Pedal down across a switch
        play (s, { M::controllerEvent (1, 64, 127) });
        play (s, { off (60) });
        s.select (b);
        l = play (s, { on (64), off (64) }, 200);
        check (l.left > heard && l.right > heard, "the pedal holds the old sound and works in the new layout");
        l = play (s, { M::controllerEvent (1, 64, 0) }, 300);
        check (l.left < quiet && l.right < quiet, "and releases both");
        play (s, {}, 800); // the old layout goes to sleep
        s.select (a);
        l = play (s, { on (60), off (60) }, 200);
        check (l.left < quiet, "nothing is stuck when a layout wakes up");

        // The first note after a switch must start exactly as it would have anyway
        {
            juce::AudioBuffer<float> x (2, block), y (2, block);
            Song one, two;
            for (auto* t : { &one, &two })
            {
                t->prepare (48000, block);
                for (auto* id : { "FilterSlop", "EnvelopeSlop", "PortamentoSlop", "LevelSlop" })
                    if (auto* p = t->current().keysplit.parts()[0]->chain.synth().findParam (id)) p->set (0.0f);
            }
            auto& copy = *two.addLayout (&two.current());
            two.select (copy);
            play (one, {}, 100);
            juce::MidiBuffer m; m.addEvent (on (60), 0);
            float px = 0, py = 0;
            for (int i = 0; i < 4; ++i)
            {
                one.render (x, m); two.render (y, m); m.clear();
                px = juce::jmax (px, x.getMagnitude (0, block)); py = juce::jmax (py, y.getMagnitude (0, block));
            }
            check (px > heard && py > px * 0.6f && py < px * 1.6f, "no fade-in on the first note: " + juce::String (px) + " / " + juce::String (py));
        }

        s.moveLayout (b, 0);
        check (s.indexOf (b) == 0 && s.indexOf (a) == 1, "moves");
        play (s, { M::programChange (1, 0) }); s.sync();
        check (&s.current() == &b, "program numbers follow the order");
        play (s, { on (60) });
        s.removeLayout (b);
        check (&s.current() == &a && s.layouts().size() == 1, "deleting the current layout selects its neighbour");
        l = play (s, {});
        check (l.right > heard, "its held key sounds on");
        l = play (s, { off (60) }, 1200);
        s.sync();
        check (l.right < quiet, "until it is let go");
        s.removeLayout (a);
        check (s.layouts().size() == 1, "the last layout stays");
        {
            Song big;
            check (big.room() == 255, "a song has room for 256 sounds");
            big.maxSounds = 32;
            check (big.current().keysplit.divide (*big.current().keysplit.parts()[0], 8) && big.room() == 24, "a layout of eight");
            while (big.addLayout (&big.current()) != nullptr) {}
            check (big.layouts().size() == 4 && big.room() == 0 && big.addLayout() == nullptr, "no more sounds than the computer can hold");
        }

        // Full songs, opened one after another while notes are held
        SongLibrary songs (temp.getChildFile ("Songs"));
        while (auto* x = s.addLayout (&s.current()))
        {
            s.select (*x);
            while (auto* p = x->keysplit.parts().size() < 4 ? x->keysplit.addPart() : nullptr)
                library.load ((s.indexOf (*x) * 31 + (int) x->keysplit.parts().size() * 7) % 600, p->chain);
        }
        check ((int) s.layouts().size() == Song::maxLayouts, "sixteen layouts at most");
        check (songs.save ("Big / one", s).wasOk() && songs.names().size() == 1, "saves a song");
        const auto file = songs.read (songs.names()[0]);
        const auto before = s.saveState()->toString();
        check (file != nullptr && file->toString() == before, "the file matches the song");
        auto start = juce::Time::getMillisecondCounterHiRes();
        const auto lap = [&start] { const auto now = juce::Time::getMillisecondCounterHiRes(); const auto t = now - start; start = now; return t; };
        for (int i = 0; i < 5; ++i)
        {
            play (s, { on (50 + i) }, 4);
            check (file != nullptr && s.loadState (*file, i), "opens while playing");
            check (s.indexOf (s.current()) == i, "at the chosen layout");
            s.sync();
        }
        std::cout << "opening 16 layouts of 4 sounds: " << lap() / 5 << " ms" << std::endl;
        check (s.saveState()->toString() == before, "is identical after a round trip");
        std::cout << "saving its session: " << lap() << " ms" << std::endl;
        for (int i = 0; i < 5; ++i) play (s, { off (50 + i) }, 1);
        play (s, {}, 1500); s.sync(); lap();
        play (s, {}, 375);
        std::cout << "a full song at rest: " << lap() / 20.0 << "% of one core" << std::endl;

        check (! s.loadState (*juce::parseXML ("<Song><Layout name='x'/></Song>")) && s.saveState()->toString() == before, "a damaged song changes nothing");
        Keysplit old;
        check (s.loadState (*old.saveState()) && s.layouts().size() == 1, "a session from before songs still loads");
        s.stopped(); s.sync();
        s.prepare (96000, block);
        l = play (s, { on (60) }, 200);
        check (l.left > heard, "plays after changing the sound device");

        // Edit and switch from one thread while others play, as in the real program
        {
            Crew crew;
            crew.start (3, 48000, block);
            s.crew = &crew;
            std::atomic<bool> stop { false }, finite { true };
            BackingTrack::patient = false; // as in the real program
            const auto shortTrack = makeTone (juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("easykeys-tone", ".wav"), 0.3, 300.0, 44100.0);
            std::thread audio ([&]
            {
                const juce::ScopedNoDenormals fast;
                juce::AudioBuffer<float> x (2, block), mic (2, block);
                mic.clear();
                juce::MidiBuffer m;
                juce::Random r (1);
                while (! stop)
                {
                    m.clear();
                    m.addEvent (M::programChange (1, r.nextInt (5)), 3);
                    m.addEvent (r.nextBool() ? on (50 + r.nextInt (5)) : off (50 + r.nextInt (5)), 9);
                    for (int i = 0; i < block; ++i) mic.setSample (0, i, r.nextFloat() * 0.2f - 0.1f);
                    s.render (x, m, { mic.getArrayOfReadPointers(), 2 });
                    if (! std::isfinite (x.getMagnitude (0, block))) finite = false;
                }
            });
            juce::Random r (2), sets (3);
            std::unique_ptr<Song::Spare> spare;
            int mostLoaded = 0;
            for (int i = 0; i < 300; ++i)
            {
                s.sync();
                // Replaced layouts ring out first, but here they are replaced far faster than by any player
                mostLoaded = juce::jmax (mostLoaded, s.numLoaded());
                for (int wait = 0; s.numLoaded() > 18 && wait < 2000; ++wait) { juce::Thread::sleep (5); s.sync(); }
                // Arpeggiators and the tempo, changed while they play
                if (auto* arp = s.current().keysplit.parts()[0]->chain.arpeggiator(); sets.nextInt (3) == 0)
                {
                    arp->enabled = sets.nextBool();
                    arp->param (sets.nextBool() ? "rate" : "mode").set (sets.nextFloat());
                    arp->param ("hold").set (sets.nextBool() ? 1.0f : 0.0f);
                    s.tempo.set (sets.nextFloat());
                    s.click.set (sets.nextBool() ? 1.0f : 0.0f);
                }
                // Another song made ready, a layout at a time, and switched to, as in a set
                if (spare == nullptr && sets.nextInt (8) == 0) spare = s.spare (*s.saveState());
                else if (spare != nullptr && ! spare->isReady())   s.build (*spare);
                else if (spare != nullptr && sets.nextInt (4) == 0)
                {
                    auto old = s.switchTo (std::move (spare), sets.nextInt (3));
                    check (old != nullptr, "switches to a song made ready");
                    if (sets.nextBool()) spare = std::move (old);
                }
                auto& c = s.current();
                switch (r.nextInt (4))
                {
                    case 0: s.addInput ((AudioInput::Kind) r.nextInt (3)); break;
                    case 1: if (! s.inputs().empty()) s.removeInput (*s.inputs()[(size_t) r.nextInt ((int) s.inputs().size())]); break;
                    case 2: s.inputsLive = ! s.inputsLive; s.keysLevel.set (r.nextFloat()); c.level.set (r.nextFloat()); s.takeKeysPeak(); break;
                    default:
                        for (auto* in : s.inputs())
                        {
                            in->chain.input().setSource (r.nextInt (12));
                            in->chain.input().param ("gate").set (r.nextFloat());
                            in->takePeak(); in->chain.input().takePeak(); in->chain.input().status();
                        }
                }
                switch (r.nextInt (6))
                {
                    case 0: s.track.open (shortTrack); s.track.play(); break;
                    case 1: s.track.seek (r.nextFloat() * 0.3); s.track.play(); break;
                    case 2: s.track.loop = ! s.track.loop; s.track.level.set (r.nextFloat()); break;
                    case 3: if (r.nextInt (4) == 0) s.track.close(); else s.track.pause(); break;
                    default: s.track.position(); s.track.takePeak(); break;
                }
                if (auto& chain = c.keysplit.parts()[0]->chain; i % 3 == 0)
                {
                    Module* any[] { &chain.vocoder(), &chain.synth(), &chain.fm(), &chain.organ(), &chain.ladder(), &chain.clav(), &chain.supersaw(), &chain.bassLine(), &chain.monoSynth(), &chain.vintagePoly(), &chain.fmMatrix(), &chain.grandPoly(), &chain.morphLead(), &chain.hyperSynth(), &chain.patchSynth(), &chain.duoSynth(), &chain.atomic(), &chain.binaural(), &chain.computerChip(), &chain.console8(), &chain.console16(), &chain.pipeOrgan(), &chain.piano(), &chain.guitar(), &chain.bass(), &chain.voice(), &chain.wave(), &chain.sampler() };
                    chain.use (*any[r.nextInt ((int) std::size (any))]);
                    chain.vocoder().setVoice (r.nextInt (4));
                    chain.vocoder().param ("bands").set (r.nextFloat());
                    chain.vocoder().status(); chain.vocoder().remedy();
                }
                for (int k = r.nextInt (3); k > 0; --k)
                {
                    auto& chain = c.keysplit.parts().back()->chain;
                    const auto& type = Chain::effectTypes()[(size_t) r.nextInt ((int) Chain::effectTypes().size())].id;
                    const auto at = r.nextInt (juce::jmax (1, chain.numEffects()));
                    switch (r.nextInt (5))
                    {
                        case 0: chain.addEffect (type, at); break;
                        case 1: chain.swapEffect (at, type); break;
                        case 2: chain.copyEffect (at); break;
                        case 3: chain.moveEffect (at, r.nextInt (juce::jmax (1, chain.numEffects()))); break;
                        default: chain.removeEffect (at); break;
                    }
                }
                switch (r.nextInt (7))
                {
                    case 0: if (s.layouts().size() < 5) s.addLayout (&c); break;
                    case 1: s.removeLayout (c); break;
                    case 2: s.moveLayout (c, r.nextInt ((int) s.layouts().size())); break;
                    case 3: s.select (*s.layouts()[(size_t) r.nextInt ((int) s.layouts().size())]); break;
                    case 4:
                        if (c.keysplit.parts().size() > 6) while (c.keysplit.parts().size() > 2) c.keysplit.removePart (*c.keysplit.parts().back());
                        if (r.nextBool()) c.keysplit.addPart();
                        else              c.keysplit.divide (*c.keysplit.parts()[0], 3); // most of these get no keys, and sleep
                        break;
                    case 5: c.keysplit.removePart (*c.keysplit.parts().back()); break;
                    case 6: if (i % 5 == 0) s.loadState (*s.saveState(), r.nextInt (3)); break;
                }
                check (s.indexOf (s.current()) >= 0, "the current layout is always in the song");
                juce::Thread::sleep (2);
            }
            spare = nullptr;
            stop = true;
            audio.join();
            s.crew = nullptr;
            shortTrack.deleteFile();
            BackingTrack::patient = true;
            std::cout << "most layouts in memory while editing: " << mostLoaded << std::endl;
            check (finite, "survives being edited while playing");
        }
        temp.deleteRecursively();
    }

    std::cout << (failures == 0 ? "ALL PASSED" : juce::String (failures) + " FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
