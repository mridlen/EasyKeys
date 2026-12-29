#pragma once

#if defined (__linux__)
 #include <sched.h>
#endif
#if defined (__has_feature)
 #if __has_feature (thread_sanitizer)
  #define EASYKEYS_THREAD_CHECK 1
 #endif
 #if __has_feature (thread_sanitizer) || __has_feature (address_sanitizer)
  #define EASYKEYS_SLOWED 1
 #endif
#endif
#if defined (__SANITIZE_THREAD__) || defined (__SANITIZE_ADDRESS__) || ! defined (NDEBUG)
 #define EASYKEYS_SLOWED 1
#endif
#include <chrono>
#include <complex>
#include <ctime>
#include <cstdlib>
#include <iostream>
#include <list>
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
#include "instruments/Later.h"
#include "instruments/Recordings.h"
#include "library/Levels.h"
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

/** The tests are in sections, each a function that stands alone: it gets a temporary folder with a small test bank
    in it and a sound library, both its own. EK_TEST ("name") makes one. Several that share their tools are one
    function under EK_GROUP ("a", "b"), with an if (section ("a")) for each; it runs for one of them at a time.
    CMake finds the names in these files for ctest, so there is no list to keep. */
struct TestPiece
{
    using Run = void (*) (const juce::File& temp, PatchLibrary& library);
    std::vector<const char*> names;
    const char* file;
    int line;
    Run run;

    static std::vector<TestPiece>& all() { static std::vector<TestPiece> list; return list; }
    TestPiece (std::vector<const char*> n, const char* f, int l, Run r) : names (std::move (n)), file (f), line (l), run (r) { all().push_back (*this); }
};

#define EK_JOIN_(a, b) a##b
#define EK_JOIN(a, b) EK_JOIN_ (a, b)
#define EK_GROUP(...) \
    static void EK_JOIN (sectionAt, __LINE__) (const juce::File&, PatchLibrary&); \
    static const TestPiece EK_JOIN (registeredAt, __LINE__) ({ __VA_ARGS__ }, __FILE__, __LINE__, &EK_JOIN (sectionAt, __LINE__)); \
    static void EK_JOIN (sectionAt, __LINE__) ([[maybe_unused]] const juce::File& temp, [[maybe_unused]] PatchLibrary& library)
#define EK_TEST(name) EK_GROUP (name)

inline int failures = 0, checks = 0;
inline const bool everyCheck = std::getenv ("EASYKEYS_EVERY_CHECK") != nullptr; // to see how far it gets on a machine that stalls

inline void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok) { ++failures; std::cout << "FAIL  " << what << std::endl; }
    else if (static std::set<juce::String> shown; everyCheck && shown.insert (what).second) std::cout << "ok    " << what << std::endl; // each once, as some are run thousands of times
}

/** In a group: whether this is the one to run now. */
inline juce::String currentSection;
inline bool section (const char* name) { return currentSection == name; }
/** For a section that some systems can't run. */
inline void notHere() { std::cout << "(not on this system)" << std::endl; }

int importFrom (const juce::ArgumentList&); // --import, in TestImports.cpp

struct Render { float peak = 0, rms = 0, tail = 0, maxStep = 0; bool finite = true; std::vector<float> left; };

/** Turns the message loop until `done` or the time is up, for what the message thread does in its own time:
    a busy build machine can take many times as long as a desk. */
inline bool waitFor (const std::function<bool()>& done, int ms = 3000)
{
    // By the clock: on macOS a console program's runDispatchLoopUntil() can return at once
    const auto end = juce::Time::getMillisecondCounterHiRes() + ms;
    while (! done() && juce::Time::getMillisecondCounterHiRes() < end) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    return done();
}

/** Plays a chord for `held` seconds and then lets it ring out until `total`. */
inline Render render (Chain& chain, double held, double total, double sr = 48000.0, int block = 256,
                      std::vector<int> notes = { 48, 60, 64, 67 }, std::function<void (int)> perBlock = {})
{
    chain.prepare (sr, block);
    juce::AudioBuffer<float> buffer (2, block);
    const auto blocks = (int) (total * sr / block), off = (int) (held * sr / block);
    Render r;
    double sum = 0, tailSum = 0, right = 0, rightTail = 0; // of the two sides the louder counts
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
            sum += l * l; right += q * q;
            if (b >= blocks * 9 / 10) { tailSum += l * l; rightTail += q * q; }
            r.left.push_back (l);
        }
    }
    r.rms = (float) std::sqrt (juce::jmax (sum, right) / (double) (blocks * block));
    r.tail = (float) std::sqrt (juce::jmax (tailSum, rightTail) / (double) (blocks * block / 10));
    return r;
}

/** What the sections share: sounds, played and measured. */
using Event = std::pair<double, juce::MidiMessage>; // at a time in seconds
using Sound = std::array<std::vector<float>, 2>;    // left and right

inline double hz (double key) { return 440.0 * std::pow (2.0, (key - 69.0) / 12.0); }

/** Plays events, each at its time to the sample. `isOver` may end it early: it is asked after every block. */
inline Sound play (Chain& c, const std::vector<Event>& events, double total, double sr = 48000.0, const std::function<bool (const Sound&)>& isOver = {})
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
        if (isOver && isOver (x)) break;
    }
    return x;
}

/** How much there is of one frequency: 1 for a sine at full. Fine enough to part the lowest notes. */
inline double partOf (const std::vector<float>& x, double f, double from = 0.3, double sr = 48000.0, int n = 0)
{
    if (n == 0) n = sr > 50000.0 ? 16384 : 8192;
    std::complex<double> sum, turn (1.0, 0.0);
    const auto step = std::polar (1.0, -juce::MathConstants<double>::twoPi * f / sr);
    const auto start = (size_t) (from * sr);
    jassert (start + (size_t) n <= x.size());
    for (int i = 0; i < n; ++i, turn *= step) sum += (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n)) * (double) x[start + (size_t) i] * turn;
    return 4.0 * std::abs (sum) / n;
}

inline double rmsOf (const std::vector<float>& x, double from, double to, double sr = 48000.0)
{
    double sum = 0; for (auto i = (size_t) (from * sr); i < (size_t) (to * sr); ++i) sum += x[i] * x[i];
    return std::sqrt (sum / ((to - from) * sr));
}

/** Pitch, by counting; exact for a plain tone. */
inline double cyclesOf (const float* x, int n, double sr)
{
    int count = 0, from = 0, to = 0;
    for (int i = 1; i < n; ++i) if (x[i - 1] < 0.0f && x[i] >= 0.0f) { if (from == 0) from = i; else { to = i; ++count; } }
    return count == 0 ? 0.0 : count * sr / (double) (to - from);
}
/** The same once it has settled. */
inline double cyclesOf (const std::vector<float>& x, double sr) { const auto from = x.size() / 4; return cyclesOf (x.data() + from, (int) (x.size() - from), sr); }

/** Loud enough: over the whole time, or as a short sound is, by its start. */
inline bool isHeard (const Render& r) { return r.rms > 0.02f || (r.rms > 0.008f && r.peak > 0.1f); }

/** What was measured, to go with what failed. */
inline juce::String said (const Render& one, const Render& chord)
{
    return ": rms " + juce::String (one.rms, 4) + ", peak " + juce::String (one.peak, 3) + ", left " + juce::String (one.tail, 5)
         + "; a chord's " + juce::String (chord.rms, 4) + ", " + juce::String (chord.peak, 3) + ", " + juce::String (chord.tail, 5);
}

/** How loud it is at its loudest, for 0.4 s, as ears hear it (roughly as ITU-R BS.1770 weighs it), and its peak. */
struct Loudness { float loud = -100.0f, peak = 0.0f; };
constexpr float loudTarget = -14.0f; // where a chord of a ready-made sound should be
inline Loudness loudnessOf (const Sound& sound)
{
    constexpr double sr = 48000.0; constexpr size_t block = 256, piece = 19 * block; // is 0.1 s
    Loudness result; std::vector<double> parts (sound[0].size() / piece);
    for (auto x : sound)
    {
        for (auto v : x) result.peak = juce::jmax (result.peak, std::abs (v));
        juce::IIRFilter shelf, low;
        shelf.setCoefficients (juce::IIRCoefficients::makeHighShelf (sr, 1500.0, 0.707, 1.585f));
        low.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 60.0, 0.5));
        shelf.processSamples (x.data(), (int) x.size()); low.processSamples (x.data(), (int) x.size());
        for (size_t p = 0; p < parts.size(); ++p) for (size_t i = p * piece; i < (p + 1) * piece; ++i) parts[p] += x[i] * x[i];
    }
    for (size_t i = 0; i + 4 <= parts.size(); ++i) result.loud = juce::jmax (result.loud, (float) (10.0 * std::log10 (1.0e-12 + (parts[i] + parts[i + 1] + parts[i + 2] + parts[i + 3]) / (4.0 * (double) piece))));
    return result;
}
inline Loudness loudnessOf (Chain& c, const std::vector<int>& keys, double held = 1.6, double total = 2.4)
{
    std::vector<Event> events;
    for (auto k : keys) { events.push_back ({ 0.0, juce::MidiMessage::noteOn (1, k, 0.8f) }); events.push_back ({ held, juce::MidiMessage::noteOff (1, k) }); }
    return loudnessOf (play (c, events, total));
}

inline void effectsOff (Chain& c) { for (int i = 0; i < c.numEffects(); ++i) c.effectAt (i).enabled = false; }
inline Module& effect (Chain& c, const juce::String& id)
{
    for (int i = 0; i < c.numEffects(); ++i) if (c.effectAt (i).info.id == id) return c.effectAt (i);
    auto* added = c.addEffect (id, c.numEffects());
    added->enabled = false;
    return *added;
}

/** Pitch from the strongest autocorrelation peak. */
inline double pitchOf (const std::vector<float>& x, double sr)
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

/** The pitch near one that is known, to a few cents: where the first overtone or so is strongest. */
inline double finePitchOf (const std::vector<float>& x, double near, double sr, double from = 0.3, double seconds = 0.4)
{
    double best = 0, at = 0;
    const auto n = (int) (seconds * sr);
    for (double cents = -60; cents <= 60; cents += 2)
    {
        const auto f = near * std::exp2 (cents / 1200.0);
        std::complex<double> sum, turn (1.0, 0.0); const auto step = std::polar (1.0, -juce::MathConstants<double>::twoPi * f / sr);
        for (int i = 0; i < n; ++i, turn *= step) sum += (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n)) * (double) x[(size_t) (from * sr) + (size_t) i] * turn;
        if (std::abs (sum) > best) { best = std::abs (sum); at = f; }
    }
    return at;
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
inline double shareNear (const std::vector<float>& x, double hz, double sr)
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
inline void makeTestBank (const juce::File& folder)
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
inline juce::File makeTone (const juce::File& f, double seconds, double hz, double rate, int channels = 2)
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

inline bool waitFor (const SampleBank* b)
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
/** Loads one imported sound and says whether each setting is one that our instrument has. */
inline bool fits (Module& m, const Module::Settings& settings)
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

//======================================================================================================================
// What is asked of every instrument

/** Each of these keys is at its pitch, at several rates, with nothing between its overtones: a whistle that doesn't belong. */
struct Tuning { double least = 0.05, stray = 0.05, whistle = 0.01; };
inline void inTune (Chain& c, const std::vector<int>& keys, const std::function<void()>& setUp, Tuning t = {})
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
        for (int key : keys)
        {
            setUp();
            const auto x = render (c, 1.0, 1.0, sr, 256, { key }).left;
            const auto f = hz (key), right = partOf (x, f, 0.3, sr);
            check (right > t.least && partOf (x, f * (f > 500 ? 1.03 : 1.5), 0.3, sr) < right * t.stray, "key " + juce::String (key) + " is in tune at " + juce::String (sr) + ": " + juce::String (right));
            double worst = 0; for (double between = 1.37; between < 9.0; between += 1.0) if (f * between < 0.4 * sr && f > 200) worst = juce::jmax (worst, partOf (x, f * between, 0.3, sr));
            check (worst < right * t.whistle, "no whistles at key " + juce::String (key) + ": " + juce::String (worst / right, 6));
        }
}

/** A few keys and then more than it has voices: silent once let go, whatever way it is set to play. */
inline void letsGo (Chain& c, const juce::String& how = {}, double after = 1.0)
{
    const auto few = render (c, 0.5, 0.5 + after);
    check (few.peak > 0.05f && few.tail == 0.0f, "stops when let go" + how + ": " + juce::String (few.tail));
    const auto twelve = render (c, 1.0, 1.0 + after, 48000, 256, { 40, 43, 47, 50, 53, 57, 60, 64, 67, 71, 74, 77 });
    check (twelve.finite && twelve.tail == 0.0f, "nothing hangs" + how + ": " + juce::String (twelve.tail));
}

/** Everything set by chance, and changed by chance while it plays. The volume stays: turned up, the limit would say little. */
struct Rolls { int times = 60; float loudest = 3.0f; std::vector<juce::String> calm {}; std::function<float (Param&, juce::Random&)> roll {}; };
inline void stable (Chain& c, Module& m, const Rolls& rolls = {})
{
    juce::Random rnd (21);
    float worst = 0;
    for (int k = 0; k < rolls.times; ++k)
    {
        for (auto* p : m.params()) p->set (k < 2 ? (float) k : rolls.roll ? rolls.roll (*p, rnd) : rnd.nextFloat());
        for (auto& id : rolls.calm) m.param (id).set (0.1f);
        if (auto* v = m.findParam ("volume")) v->reset();
        const double rates[] { 44100, 48000, 192000 };
        const auto r = render (c, 0.25, 0.8, rates[k % 3], 64, { 20 + k % 60, 50 + k % 40, 60, 64 }, [&] (int)
        {
            if (rnd.nextInt (6) == 0) if (auto* p = m.params()[(size_t) rnd.nextInt ((int) m.params().size())]; p->spec.id != "volume") p->set (rnd.nextFloat());
        });
        worst = juce::jmax (worst, r.peak);
        check (r.finite && r.peak < rolls.loudest, m.info.name + ": stable however it is set: " + juce::String (r.peak));
        if (! r.finite || r.peak >= rolls.loudest) { for (auto* p : m.params()) std::cout << p->spec.id << "=" << p->natural() << " "; std::cout << std::endl; } // to look into
    }
    std::cout << m.info.name << ", set by chance: peak " << worst << " at most" << std::endl;
    m.apply ({});
}

/** The time this thread has worked, in ms: others on the machine don't count, where the system can tell. */
inline double workedMs()
{
   #if defined (CLOCK_THREAD_CPUTIME_ID) && ! JUCE_WINDOWS
    timespec t {}; clock_gettime (CLOCK_THREAD_CPUTIME_ID, &t);
    return (double) t.tv_sec * 1000.0 + (double) t.tv_nsec * 1.0e-6;
   #else
    return juce::Time::getMillisecondCounterHiRes();
   #endif
}

/** How much slower this machine is than the laptop that the limits were measured on, by a sum that is always the same. */
inline double slowness()
{
    static const auto result = []
    {
        auto best = 1.0e9;
        for (int go = 0; go < 5; ++go)
        {
            const auto from = workedMs();
            volatile double sink = 0; double a = 0, b = 0;
            for (int i = 0; i < 400000; ++i) { a += 0.01 * (std::sin (0.001 * i) - a); b += a * 0.3 - b * 0.01; }
            sink = sink + b;
            best = juce::jmin (best, workedMs() - from);
        }
        std::cout << "the sum that is always the same: " << best << " ms" << std::endl;
        return juce::jmax (1.0, best / 10.3);
    }();
    return result;
}

/** Some share of one core, in percent. More than `most` is wrong: about two and a half times what it took on the laptop
    when that was written, so that only a real change is noticed. Not judged where the program is slowed down. */
inline void judgeCost (const juce::String& what, double percent, double most)
{
    std::cout << "COST " << what << ": " << percent << "% of one core, " << most << " at most" << std::endl;
   #if ! defined (EASYKEYS_SLOWED)
    check (percent < most * slowness(), what + " takes " + juce::String (percent, 1) + "% of one core; it should be under " + juce::String (most * slowness(), 1));
   #endif
}

/** What a chain takes with these keys down. */
inline void costOf (Chain& c, const juce::String& what, std::vector<int> keys, double most)
{
    auto best = 1.0e9;
    for (int go = 0; go < 3; ++go) // the best of three, as anything else can only add to it
    {
        const auto from = workedMs();
        render (c, 1.5, 1.5, 48000, 256, keys);
        best = juce::jmin (best, (workedMs() - from) / 15.0);
    }
    judgeCost (what, best, most);
}

/** What a ready-made sound is made of, and how many its instrument has. Nothing for those that aren't a list of settings. */
struct Recipe { const Module::Settings* settings = nullptr; size_t ofAll = 0; };
inline Recipe recipeOf (const PatchLibrary::Entry& e)
{
    const auto at = [] (int i, const auto& sounds) { return Recipe { &sounds[(size_t) i].settings, sounds.size() }; };
    if (e.modelled >= 0)
    {
        if (const auto* later = laterInstrument (e.instrument)) return at (e.modelled, later->sounds());
        if (e.instrument == PatchLibrary::pianoName)  return at (e.modelled, pianoSounds());
        if (e.instrument == PatchLibrary::guitarName) return at (e.modelled, guitarSounds());
        if (e.instrument == PatchLibrary::bassName)   return at (e.modelled, bassSounds());
        return at (e.modelled, voiceSounds());
    }
    if (e.ladder >= 0)       return at (e.ladder, ladderSounds());
    if (e.wave >= 0)         return at (e.wave, waveSounds());
    if (e.supersaw >= 0)     return at (e.supersaw, supersawSounds());
    if (e.bassLine >= 0)     return at (e.bassLine, bassLineSounds());
    if (e.mono >= 0)         return at (e.mono, monoSynthSounds());
    if (e.poly >= 0)         return at (e.poly, vintagePolySounds());
    if (e.fmMatrix >= 0)     return at (e.fmMatrix, fmMatrixSounds());
    if (e.grand >= 0)        return at (e.grand, grandPolySounds());
    if (e.morph >= 0)        return at (e.morph, morphLeadSounds());
    if (e.hyper >= 0)        return at (e.hyper, hyperSynthSounds());
    if (e.patch >= 0)        return at (e.patch, patchSynthSounds());
    if (e.pin >= 0)          return at (e.pin, pinSynthSounds());
    if (e.pipe >= 0)         return at (e.pipe, pipeOrganSounds());
    if (e.atomic >= 0)       return at (e.atomic, atomicSounds());
    if (e.duo >= 0)          return at (e.duo, duoSynthSounds());
    if (e.binaural >= 0)     return at (e.binaural, binauralSounds());
    if (e.computerChip >= 0) return at (e.computerChip, computerChipSounds());
    if (e.console8 >= 0)     return at (e.console8, console8Sounds());
    if (e.console16 >= 0)    return at (e.console16, console16Sounds());
    return {};
}

/** A ready-made sound, as it was played: one key and four, held for two seconds and until nothing is left. */
struct Played { Sound note, chord; };

/** What is asked of every ready-made sound, once for each: it loads, its settings arrive, it is heard and not too loud,
    and it stops, or dies away if it is one that rings. */
inline Played playSound (const PatchLibrary& library, int index, Chain& c)
{
    const auto& e = library.entries()[(size_t) index];
    const auto name = e.instrument + "/" + e.name;
    check (library.load (index, c) && c.instrument().info.name == e.instrument, "loads " + name);
    auto& m = c.instrument();
    if (const auto* settings = recipeOf (e).settings)
    {
        std::map<juce::String, float> wanted;
        for (const auto& [id, value] : *settings) wanted[id] = value; // the last of one id is what counts
        if (const auto v = wanted.find ("volume"); v != wanted.end()) v->second = juce::jmin (m.param ("volume").spec.toNatural (1.0f), v->second + levelOf (m.info.id, e.name));
        for (const auto& [id, value] : wanted) check (std::abs (m.param (id).natural() - value) <= 0.01f * std::abs (value) + 0.011f, name + " sets " + id + ": " + juce::String (m.param (id).natural()));
    }

    constexpr double held = 2.0, longest = 8.0;
    constexpr size_t rest = 24000;
    const auto playing = [&] (const std::vector<int>& keys)
    {
        std::vector<Event> events;
        for (auto k : keys) { events.push_back ({ 0.0, juce::MidiMessage::noteOn (1, k, 0.8f) }); events.push_back ({ held, juce::MidiMessage::noteOff (1, k) }); }
        size_t lastHeard = 0, seen = 0;
        return play (c, events, longest, 48000.0, [&] (const Sound& x)
        {
            for (; seen < x[0].size(); ++seen) if (! (std::abs (x[0][seen]) < 1.0e-4f && std::abs (x[1][seen]) < 1.0e-4f)) lastHeard = seen;
            return seen > (size_t) (held * 48000.0) + rest && seen - lastHeard > rest; // half a second of nothing
        });
    };
    struct Measured { double rms = 0, tail = 0; float peak = 0; bool finite = true; };
    const auto measure = [&] (const Sound& x)
    {
        Measured r;
        const auto seconds = (double) x[0].size() / 48000.0;
        for (auto& side : x)
        {
            for (auto v : side) { r.peak = juce::jmax (r.peak, std::abs (v)); r.finite = r.finite && std::isfinite (v); }
            r.rms = juce::jmax (r.rms, rmsOf (side, 0.0, held));
            r.tail = juce::jmax (r.tail, rmsOf (side, seconds - 0.5, seconds));
        }
        return r;
    };
    Played p { playing ({ 57 }), playing ({ 48, 55, 60, 64 }) };
    const auto one = measure (p.note), four = measure (p.chord);
    const auto figures = ": rms " + juce::String (one.rms, 4) + ", peak " + juce::String (one.peak, 3) + ", left " + juce::String (one.tail, 5)
                       + "; a chord's " + juce::String (four.rms, 4) + ", " + juce::String (four.peak, 3) + ", " + juce::String (four.tail, 5);
    std::cout << e.category << ": " << name << figures << std::endl;
    check (one.finite && four.finite, name + " makes sense");
    check (one.rms > 0.03 || (one.rms > 0.0075 && one.peak > 0.08f), name + " is heard" + figures); // a hit is soon over
    check (one.rms < 0.4 && one.peak < 1.3f && four.peak < (e.wave >= 0 ? 2.2f : 1.5f), name + " isn't too loud" + figures); // the wavetable synth's copies start anywhere, and may meet
    if (auto* drone = m.findParam ("drone"); drone != nullptr && drone->isOn())
        check (one.tail > 0.005, name + " goes on" + figures);
    else if (one.tail >= 1.0e-3 || four.tail >= 1.0e-3) // not over after six seconds: a bell, or something that hangs
    {
        const auto x = play (c, { { 0.0, juce::MidiMessage::noteOn (1, 57, 0.8f) }, { 1.0, juce::MidiMessage::noteOff (1, 57) } }, 16.0)[0];
        check (rmsOf (x, 14, 16) < (m.info.id == "mallets" ? 0.75 : 0.05) * rmsOf (x, 2, 4), name + " rings, and dies away: " + juce::String (rmsOf (x, 2, 4), 5) + ", " + juce::String (rmsOf (x, 14, 16), 5));
    }
    return p;
}

/** Whether "ready-made sounds: ..." (TestAlike.cpp) plays the sounds of this instrument, to tell them apart as well. */
inline bool isAmongTheSynths (const PatchLibrary& library, const juce::String& instrument)
{
    const auto group = library.groupOf (instrument);
    return group.startsWith ("Synths: ") && group != "Synths: voices";
}

/** All that are made here and come with one instrument, each checked as above unless that is done with the synths. */
inline void soundsOf (const PatchLibrary& library, Chain& c, const juce::String& instrument)
{
    size_t count = 0, all = 0;
    for (int i = 0; i < (int) library.entries().size(); ++i)
    {
        const auto& e = library.entries()[(size_t) i];
        const auto recipe = recipeOf (e);
        if (e.instrument != instrument || recipe.settings == nullptr) continue;
        ++count; all = recipe.ofAll;
        if (! isAmongTheSynths (library, instrument)) playSound (library, i, c);
    }
    check (count > 0 && count == all, instrument + ": every sound is in the library: " + juce::String ((int) count) + " of " + juce::String ((int) all));
}

/** What is asked of each: in the library and the menu, every sound as it should be, stable, not too heavy, and the same each time. */
inline void commonChecks (Chain& c, Module& m, const LaterInstrument& what, const PatchLibrary& library, double most, float loudest = 3.0f)
{
    c.use (m);
    const juce::String name (what.name);
    check (&c.instrument() == &m && m.info.isInstrument && m.info.name == name && m.info.id == what.id, name + ": an instrument of its own");
    check (library.groupOf (name) == what.group && library.groups().contains (what.group), name + " is in the menu under " + what.group);
    check (library.entries()[(size_t) library.defaultSound (name)].name == name, name + " opens with the sound of its name");
    soundsOf (library, c, name);
    stable (c, m, { 40, loudest });
    costOf (c, name + ", ten keys", { 36, 43, 48, 52, 55, 60, 64, 67, 71, 72 }, most);
    const auto once = play (c, { { 0.0, juce::MidiMessage::noteOn (1, 60, 0.8f) } }, 0.4), again = play (c, { { 0.0, juce::MidiMessage::noteOn (1, 60, 0.8f) } }, 0.4);
    check (once == again, name + " is the same each time it is played");
    if (auto* a = c.arpeggiator()) a->enabled = false;
}

struct Ready
{
    Chain c;
    const LaterInstrument& what;
    Module& m;
    Ready (const char* id, const PatchLibrary& library, double most, float loudest = 3.0f) : what (*laterInstrument (id)), m (*c.instrumentWithId (id)) { effectsOff (c); commonChecks (c, m, what, library, most, loudest); }
};
