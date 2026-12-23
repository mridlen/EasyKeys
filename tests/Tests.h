#pragma once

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
inline Loudness loudnessOf (Chain& c, const std::vector<int>& keys, double held = 1.6, double total = 2.4)
{
    constexpr double sr = 48000.0; constexpr int block = 256, piece = 19; // of them make 0.1 s
    c.prepare (sr, block);
    juce::AudioBuffer<float> b (2, block);
    juce::IIRFilter shelf[2], low[2];
    for (auto& f : shelf) f.setCoefficients (juce::IIRCoefficients::makeHighShelf (sr, 1500.0, 0.707, 1.585f));
    for (auto& f : low) f.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 60.0, 0.5));
    Loudness result; std::vector<double> parts; double sum = 0;
    for (int i = 0; i < (int) (total * sr / block); ++i)
    {
        juce::MidiBuffer midi;
        if (i == 0) for (auto k : keys) midi.addEvent (juce::MidiMessage::noteOn (1, k, 0.8f), 0);
        if (i == (int) (held * sr / block)) for (auto k : keys) midi.addEvent (juce::MidiMessage::noteOff (1, k), 0);
        c.render (b, midi);
        result.peak = juce::jmax (result.peak, b.getMagnitude (0, block));
        for (int ch = 0; ch < 2; ++ch) { auto* x = b.getWritePointer (ch); shelf[ch].processSamples (x, block); low[ch].processSamples (x, block); for (int k = 0; k < block; ++k) sum += x[k] * x[k]; }
        if (i % piece == piece - 1) { parts.push_back (sum); sum = 0; }
    }
    for (size_t i = 0; i + 4 <= parts.size(); ++i) result.loud = juce::jmax (result.loud, (float) (10.0 * std::log10 (1.0e-12 + (parts[i] + parts[i + 1] + parts[i + 2] + parts[i + 3]) / (4.0 * piece * block))));
    return result;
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
