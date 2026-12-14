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
#include <iostream>
#include <thread>
#include <juce_audio_utils/juce_audio_utils.h>

#include "core/Song.h"
#include "effects/Effects.h"
#include "instruments/FmModule.h"
#include "instruments/ObxfModule.h"
#include "instruments/LadderModule.h"
#include "instruments/OrganModule.h"
#include "instruments/ClavModule.h"
#include "instruments/SamplerModule.h"
#include "instruments/Samples.h"
#include "instruments/VocoderModule.h"
#include "instruments/WaveModule.h"
#include "ui/PlayerPanel.h"
#include "instruments/PlayerModule.h"
#include "ui/SamplePacksView.h"
#include <juce_cryptography/juce_cryptography.h>
#include "library/SamplePacks.h"
#include "library/PatchLibrary.h"
#include "ui/MainView.h"

using namespace ek;

static int failures = 0;
static void check (bool ok, const juce::String& what)
{
    if (! ok) { ++failures; std::cout << "FAIL  " << what << std::endl; }
}
static void section (const char* name) { std::cout << "--- " << name << std::endl; }

struct Render { float peak = 0, rms = 0, tail = 0, maxStep = 0; bool finite = true; std::vector<float> left; };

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

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::ScopedNoDenormals noDenormals;
    const juce::ArgumentList args (argc, argv);

    auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("easykeys-test", "");
    makeTestBank (temp.getChildFile ("samples/test"));
   #if JUCE_WINDOWS
    _putenv_s ("EASYKEYS_SAMPLES", temp.getChildFile ("samples").getFullPathName().toRawUTF8());
   #else
    setenv ("EASYKEYS_SAMPLES", temp.getChildFile ("samples").getFullPathName().toRawUTF8(), 1);
   #endif
    SampleStore::patient = BackingTrack::patient = true;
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
        {
            const auto before = c.saveState();
            for (int i = 0; i < c.numEffects(); ++i) { view.show (c.effectAt (i)); save (c.effectAt (i).info.id); }
            while (c.numEffects() > 0) c.removeEffect (0);
            for (auto& t : Chain::effectTypes()) c.addEffect (t.id, c.numEffects())->enabled = false;
            for (int i = 0; i < c.numEffects(); ++i) { view.show (c.effectAt (i)); save (c.effectAt (i).info.id); }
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
        view.show (c.ladder(), 1); save ("ladder1");
        view.setSize (800, 600); view.show (c.ladder()); save ("ladder-small"); view.setSize (1280, 800);
        library.load (library.indexOf ("Electric Clav", "Clavs"), c);
        view.select (view.selectedPart()); save ("clav");
        view.setSize (800, 600); save ("clav-small"); view.setSize (1280, 800);
        library.load (library.indexOf ("Talk To Me", "Wave growls"), c);
        view.select (view.selectedPart());
        for (int p = 0; p < 3; ++p) { view.show (c.wave(), p); save ("wave" + juce::String (p)); }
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
        return 0;
    }

    section ("synth plays in tune and stops");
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

    section ("sampler");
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

    section ("samples that loop and take turns");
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

    section ("credits");
    {
        const auto shown = CreditsView().contents();
        for (auto* name : { "OB-Xf", "Vadim Filatov", "Alexander Holm", "Jeff Learman", "VSCO 2", "Versilian", "CC BY 3.0", "CC BY 4.0", "JUCE", "Barlow", "msfa", "Dexed", "Apache 2.0" })
            check (shown.contains (name), juce::String ("credits ") + name);
        check (Chain().synth().madeBy().isNotEmpty(), "the synth's panel says whose it is");
    }

    section ("installed sample packs");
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

    section ("FM synth");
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

    section ("DX7 cartridges");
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
        check (library.importCartridges ({ junk }) == -1, "refuses a file with no sounds");
        const auto first = library.importCartridges ({ junk, file });
        check (first >= 0, "imports a cartridge");
        if (first >= 0)
        {
            const auto& e = library.entries()[(size_t) first];
            check (e.category == "Pads cartridge" && e.instrument == PatchLibrary::fmName && ! e.isUser(), "it has its own heading: " + e.category);
            check (library.indexOf ("TWIN (2)", e.category) == first + 1, "equal names are told apart");
            Chain c; effectsOff (c);
            check (library.load (first + 3, c) && c.fm().voice().data[134] == voices[3].data[134] && render (c, 0.3, 0.5).peak > 0.05f, "and plays");
            check (library.importCartridges ({ file }) >= 0 && temp.getChildFile ("DX7").getNumberOfChildFiles (juce::File::findFiles) == 1, "importing again replaces it");
        }
    }

    section ("choosing an instrument");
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
    }

    section ("several processor cores");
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
    section ("sound priority");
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
    section ("asking for priority from several places at once");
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

    section ("3-osc analog");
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
            check (r.finite && rms > (dies ? 0.015 : 0.03) && r.peak > (dies ? 0.15f : 0.05f) && rms < 0.3 && r.peak < 1.0f && r.tail < 1.0e-4f, "level of " + e.name);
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

    section ("tonewheel organ");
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

    section ("electric clav");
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

    section ("wavetable synth");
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

    section ("adding, swapping and removing effects");
    {
        const auto names = [] (const Chain& c) { juce::StringArray n; for (int i = 0; i < c.numEffects(); ++i) n.add (c.effectAt (i).info.id); return n.joinIntoString (" "); };
        Chain c, d;
        check (names (c) == "drive eq chorus delay reverb" && Chain::effectTypes().size() == 10, "starts with the usual ones");
        check (c.copyEffect (0) != nullptr && names (c) == "drive drive eq chorus delay reverb", "two drives");
        c.effectAt (0).param ("amount").set (0.2f); c.effectAt (1).param ("amount").set (0.9f);
        check (c.effectAt (0).param ("amount").get() == 0.2f && c.effectAt (1).param ("amount").get() == 0.9f, "each with its own settings");
        auto* copy = c.copyEffect (1);
        check (copy != nullptr && copy->param ("amount").get() == 0.9f && c.positionOf (*copy) == 2, "a copy has the same settings");
        c.removeEffect (2);
        auto* wah = c.swapEffect (2, "wah");
        check (wah != nullptr && wah->enabled && names (c) == "drive drive wah chorus delay reverb" && c.positionOf (*wah) == 2, "swaps");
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

    section ("vocoder");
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

    section ("vocoder in a song");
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

    section ("audio inputs and the song's mixer");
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

    section ("backing track");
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
    }

    section ("sound card inputs");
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

    section ("downloading instruments");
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
        const auto finish = [&] { for (int i = 0; i < 400 && downloads.isBusy(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (25); juce::MessageManager::getInstance()->runDispatchLoopUntil (100); };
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

    section ("sample player");
    {
        const auto place = temp.getChildFile ("player"), mine = place.getChildFile ("my files");
        mine.createDirectory();
        SampleStore::onlyIn = place.getChildFile ("samples");
        const auto wait = [] (PlayerModule& m)
        {
            for (int i = 0; i < 800 && m.isImporting(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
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
            juce::MessageManager::getInstance()->runDispatchLoopUntil (120);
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
            juce::MessageManager::getInstance()->runDispatchLoopUntil (120);
            check (! m.isUsed (70) && m.nameOf (72) == "high" && panel.chosen() == 72, "or it goes to the next key that is played");
            panel.startMoving (true); panel.startMoving (false);
            run (0.05, { on (73), off (73) });
            juce::MessageManager::getInstance()->runDispatchLoopUntil (120);
            check (m.nameOf (72) == "high" && ! m.isUsed (73), "unless that is cancelled");

            panel.filesDropped ({ high.getFullPathName() }, 5, 60); wait (m); // the leftmost key
            check (m.nameOf (21) == "high" && panel.chosen() == 21, "a file can be dropped on a key");
            m.clear();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (120);
            check (! m.isUsed (21) && ! m.isUsed (127), "and all can be cleared");
        }
        { Chain brief; brief.player().import ({ high, tiny }, 10); } // gone before they are copied
        check (SampleStore::ownFolder().getNumberOfChildFiles (juce::File::findFiles) == 3, "no half copies are left");
        SampleStore::patient = false;
        SampleStore::onlyIn = juce::File();
        place.deleteRecursively();
    }

    section ("MIDI learn");
    {
        const auto cc = [] (int c, int v, int channel = 1) { return juce::MidiMessage::controllerEvent (channel, c, v); };
        {
            float v = -1;
            check (Param::codeOf (cc (7, 127), v) == Param::codeOf (1, 7) && v == 1.0f, "a volume slider");
            check (Param::codeOf (cc (64, 127), v) < 0 && Param::codeOf (cc (123, 0), v) < 0 && Param::codeOf (juce::MidiMessage::noteOn (1, 60, 1.0f), v) < 0, "pedals, commands and keys aren't learned");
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
        const auto turn = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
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
        check (volume.learned.code == Param::codeOf (1, 7) && learn.message().contains ("Volume (CC 7)"), "connects: " + learn.message());
        sweep (7, 100);
        check (std::abs (volume.get() - 100.0f / 127.0f) < 0.001f, "and moves it");
        host.noteMoved (cc (7, 100, 2)); sweep (74, 5);
        check (std::abs (volume.get() - 100.0f / 127.0f) < 0.001f, "other controllers don't");

        // One slider for two things at once
        auto* main = find (view, host.mainVolume);
        check (main != nullptr, "the main volume can be connected");
        learn.choose (main);
        host.noteMoved (cc (7, 0)); turn (60);
        check (host.mainVolume.learned.code == Param::codeOf (1, 7) && learn.message().contains ("also moves Volume"), "says what else it moves: " + learn.message());
        learn.close();
        sweep (7, 64);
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
    }

    section ("keysplit and mixer on screen");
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

    section ("inputs on screen");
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
            juce::MessageManager::getInstance()->runDispatchLoopUntil (400);
            bool found = false;
            const std::function<void (juce::Component&)> look = [&] (juce::Component& x)
            {
                for (auto* child : x.getChildren())
                    if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->isVisible() && b->getButtonText() == text) { found = true; b->triggerClick(); }
                    else look (*child);
            };
            look (view);
            wait();
            return found;
        };
        check (press ("Add a microphone") && song.inputs().size() == 1 && song.inputs()[0]->param ("mute").isOn() && ! song.inputsLive, "the vocoder's button adds a muted voice");
        check (press ("Switch inputs live") && song.inputsLive, "and the next one switches it on");
        check (! press ("Add a microphone") && ! press ("Switch inputs live"), "after which there is none");
        song.stopped();
    }

    section ("every panel control names a real parameter");
    {
        Chain c;
        Chain forInput (Chain::Source::audioInput);
        std::vector<Module*> all { &c.synth(), &c.sampler(), &c.fm(), &c.vocoder(), &c.organ(), &c.ladder(), &c.clav(), &c.wave(), &forInput.input() };
        while (c.numEffects() > 0) c.removeEffect (0);
        for (auto& t : Chain::effectTypes()) all.push_back (c.addEffect (t.id, c.numEffects()));
        for (auto* m : all)
        {
            juce::StringArray shown;
            for (auto& page : m->panel()) for (auto& row : page.rows) for (auto& s : row)
            {
                for (auto& line : s.lines) for (auto& k : line)
                {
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

    section ("every factory sound");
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

    section ("effects");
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

    section ("compressor, wah, phaser and tremolo");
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

    section ("no clicks from switching, moving or sweeping while playing");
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

    section ("save and restore");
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

    section ("keysplits");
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

    section ("sounds that sleep");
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
        play (k, { M::controllerEvent (1, 1, 60), M::pitchWheel (1, 9000) }, 1.0); lap();
        const auto chord = play (k, { on (48), on (52), on (55), on (60) }, 5.0);
        std::cout << "64 sounds at rest: " << rest << "% of one core, with four keys down " << lap() / 50.0 << "%" << std::endl;
        check (most (chord) > 0.01f && rest < 10.0, "and only those that play cost anything");
        int awake = 0; for (auto* p : k.parts()) awake += ! p->isAsleep();
        check (awake == 4, "four are awake: " + juce::String (awake));
        Keysplit wide;
        check (wide.divide (*wide.parts()[0], 4) && wide.parts()[0]->lowKey() == 0 && wide.parts()[3]->highKey() == 127
                   && wide.parts()[1]->lowKey() == 51 && wide.parts()[2]->lowKey() == 66, "zones are even on an ordinary keyboard");
    }

    section ("songs and layouts");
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
            juce::Random r (2);
            int mostLoaded = 0;
            for (int i = 0; i < 300; ++i)
            {
                s.sync();
                // Replaced layouts ring out first, but here they are replaced far faster than by any player
                mostLoaded = juce::jmax (mostLoaded, s.numLoaded());
                for (int wait = 0; s.numLoaded() > 12 && wait < 2000; ++wait) { juce::Thread::sleep (5); s.sync(); }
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
                    Module* any[] { &chain.vocoder(), &chain.synth(), &chain.fm(), &chain.organ(), &chain.ladder(), &chain.clav(), &chain.wave(), &chain.sampler() };
                    chain.use (*any[r.nextInt (6)]);
                    chain.vocoder().setVoice (r.nextInt (4));
                    chain.vocoder().param ("bands").set (r.nextFloat());
                    chain.vocoder().status(); chain.vocoder().remedy();
                }
                for (int k = r.nextInt (3); k > 0; --k)
                {
                    auto& chain = c.keysplit.parts().back()->chain;
                    const auto& type = Chain::effectTypes()[(size_t) r.nextInt (10)].id;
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
