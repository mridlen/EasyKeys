#include "Tests.h"
#include "effects/DelayAdvanced.h"
#include "effects/Equalizers.h"
#include "effects/Pedalboard.h"
#include "effects/Sequencer.h"
#if JUCE_LINUX
 #include <sys/resource.h>
#endif

// What the review of 2026-12-25 found (docs/code-review.md), so that it stays fixed

// Counts what asks for memory, where the C library lets us stand in between
#if defined (__GLIBC__) && ! defined (EASYKEYS_SLOWED)
 #define EASYKEYS_COUNTS_MEMORY 1
static thread_local bool isCounting = false;
static thread_local int timesAsked = 0;
extern "C"
{
    void* __libc_malloc (size_t);
    void* __libc_calloc (size_t, size_t);
    void* __libc_realloc (void*, size_t);
    void* malloc (size_t n) noexcept              { timesAsked += isCounting; return __libc_malloc (n); }
    void* calloc (size_t n, size_t each) noexcept { timesAsked += isCounting; return __libc_calloc (n, each); }
    void* realloc (void* p, size_t n) noexcept    { timesAsked += isCounting; return __libc_realloc (p, n); }
}
#endif

using M = juce::MidiMessage;
static M on (int key, float velocity = 0.8f) { return M::noteOn (1, key, velocity); }
static M off (int key) { return M::noteOff (1, key); }
static M pedal (bool down) { return M::controllerEvent (1, 64, down ? 127 : 0); }

/** The loudest of so many seconds, with these at the start. */
static float hear (Chain& c, std::vector<M> events, double seconds, double rate = 48000.0)
{
    juce::AudioBuffer<float> b (2, 256);
    juce::MidiBuffer m;
    for (auto& e : events) m.addEvent (e, 0);
    auto peak = 0.0f;
    for (int i = 0; i < juce::jmax (1, (int) (seconds * rate / 256.0)); ++i) { c.render (b, m); m.clear(); peak = juce::jmax (peak, b.getMagnitude (0, 256)); }
    return peak;
}

EK_TEST ("a keyboard's own transport buttons")
{
    const auto file = temp.getChildFile ("transport.wav");
    {
        juce::AudioBuffer<float> tone (2, 48000 * 3);
        for (int i = 0; i < tone.getNumSamples(); ++i) for (int ch = 0; ch < 2; ++ch) tone.setSample (ch, i, 0.3f * (float) std::sin (0.03 * i));
        std::unique_ptr<juce::OutputStream> out = file.createOutputStream();
        juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (16))->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
    }
    Song s; AudioHost host (s);
    host.prepare (48000.0, 256);
    check (s.track.open (file).wasOk(), "a backing track");
    juce::AudioBuffer<float> b (2, 256);
    const auto run = [&] (double seconds)
    {
        for (int i = 0; i < (int) (seconds * 48000 / 256); ++i)
        {
            host.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 256);
            if (i % 8 == 0) juce::Thread::sleep (1); // for the thread that reads it
        }
    };
    const auto press = [&] (const M& m) { host.heardFrom ("Keys", m); run (0.2); };
    press (M::midiStart());    check (s.track.isPlaying(), "Start plays the backing track");
    run (0.3);
    press (M::midiStop());     check (! s.track.isPlaying() && s.track.position() > 0.2, "Stop pauses it: " + juce::String (s.track.position()));
    press (M::midiContinue()); check (s.track.isPlaying() && s.track.position() > 0.3, "Continue goes on from there");
    press (M::midiStart());    check (s.track.isPlaying() && s.track.position() < 0.3, "Start again goes to the beginning: " + juce::String (s.track.position()));
    press (M::midiStop());

    host.clock.follows = true; // of a drum machine, whose Start is for the beat
    press (M::midiStart());    check (! s.track.isPlaying() && s.transportRuns(), "a clock that is followed starts the beat instead");
    press (M::midiStop());     check (! s.transportRuns(), "and stops it");
    press (M::midiContinue()); check (s.transportRuns(), "and goes on");
    press (M::midiStop());
    host.release();
}

EK_TEST ("the arpeggiator switched on with the pedal down")
{
    Chain c; effectsOff (c);
    c.prepare (48000.0, 256);
    c.use (c.ladder());
    auto& arp = *c.arpeggiator();
    hear (c, { pedal (true), on (60) }, 0.3);
    check (hear (c, { off (60) }, 0.3) > 0.01f, "the pedal holds a note");
    arp.enabled = true;
    hear (c, {}, 0.3);
    check (hear (c, { on (62) }, 0.5) > 0.01f, "it plays the keys that go down");
    hear (c, { off (62) }, 0.2);
    check (hear (c, {}, 0.5) > 0.01f, "the pedal holds those");
    hear (c, { pedal (false) }, 3.0);
    check (hear (c, {}, 0.5) < 1.0e-4f, "and nothing goes on once it is up");

    // And the other way round
    hear (c, { pedal (true), on (60) }, 0.3);
    arp.enabled = false;
    hear (c, {}, 0.1);
    check (hear (c, { off (60) }, 0.5) > 0.01f, "switched off, the pedal still holds what is played");
    hear (c, { pedal (false) }, 3.0);
    check (hear (c, {}, 0.5) < 1.0e-4f, "until it comes up");
}

EK_TEST ("a keyboard that is unplugged lets go")
{
    Song s; AudioHost host (s);
    host.setKeyboardNumbers ({ "One", "Two" });
    host.prepare (48000.0, 256);
    auto& part = *s.current().keysplit.parts()[0];
    part.chain.use (part.chain.ladder()); effectsOff (part.chain);
    juce::AudioBuffer<float> b (2, 256);
    const auto run = [&] (double seconds)
    {
        auto peak = 0.0f;
        for (int i = 0; i < (int) (seconds * 48000 / 256); ++i) { host.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 256); peak = b.getMagnitude (0, 256); }
        return peak;
    };
    host.heardFrom ("One", on (60)); host.heardFrom ("Two", on (67));
    run (0.3);
    host.letGo ("One");
    check (run (2.0) > 0.01f && s.current().keysplit.isKeyHeld(), "a key of another keyboard goes on");
    host.letGo ("Two");
    check (run (3.0) < 1.0e-4f && ! s.current().keysplit.isKeyHeld(), "no key is left down");
    host.heardFrom ("One", pedal (true)); host.heardFrom ("One", M::pitchWheel (1, 12000)); host.heardFrom ("One", M::controllerEvent (1, 1, 90));
    host.heardFrom ("One", on (60)); host.heardFrom ("One", off (60));
    check (run (0.3) > 0.01f && host.sustain && host.pitchBend > 0.1f && host.modWheel > 0.1f, "pedal and wheels");
    host.letGo ("One");
    check (run (3.0) < 1.0e-4f && ! host.sustain && host.pitchBend == 0.0f && host.modWheel == 0.0f, "nor they");
    host.letGo ("One"); host.letGo ("Nobody");
    check (! host.hasQueued(), "and once is enough");

    host.receive (M::createSysExMessage ("0123456789abcdef", 16));
    check (! host.hasQueued(), "long system messages stop at the door");
    host.release();
}

EK_TEST ("the guitar and the bass at every sample rate")
{
    for (auto* id : { "guitar", "bass" })
    {
        std::map<int, double> loud;
        for (int rate : { 44100, 48000, 88200, 96000, 192000 })
        {
            Chain c; effectsOff (c);
            c.prepare (rate, 256);
            c.use (*c.instrumentWithId (id));
            hear (c, {}, 0.2, rate);
            juce::AudioBuffer<float> b (2, 256); juce::MidiBuffer m;
            for (int key : { 45, 52, 57 }) m.addEvent (on (key), 0);
            double sum = 0; int n = 0;
            for (; n < rate; n += 256) { c.render (b, m); m.clear(); for (int i = 0; i < 256; ++i) sum += std::pow (b.getSample (0, i), 2) + std::pow (b.getSample (1, i), 2); }
            loud[rate] = 10.0 * std::log10 (sum / n / 2 + 1.0e-12);
        }
        for (auto& [rate, dB] : loud)
            check (std::abs (dB - loud[48000]) < 2.0, juce::String (id) + " is as loud at " + juce::String (rate) + ": " + juce::String (dB, 1) + " and " + juce::String (loud[48000], 1) + " dB");
    }
}

EK_TEST ("a recording isn't blamed for what was lost before it")
{
    Recorder rec;
    rec.prepare (48000.0);
    rec.keepLast (1);
    std::vector<float> x (4800, 0.1f);
    for (int i = 0; i < 300; ++i) rec.push (x.data(), x.data(), 4800); // half a minute at once, which no disk keeps up with
    rec.flush();
    check (rec.start (temp.getChildFile ("after.flac")), "starts");
    for (int i = 0; i < 10; ++i) { rec.push (x.data(), x.data(), 4800); rec.flush(); }
    rec.stop(); rec.flush();
    check (rec.problem().isEmpty() && rec.lastSaved() == temp.getChildFile ("after.flac"), "nothing is missing from it: " + rec.problem());
}

EK_TEST ("a note while the instrument is changed")
{
    for (int late = 0; late < 5; ++late)
    {
        Chain c; effectsOff (c);
        c.prepare (48000.0, 128);
        c.use (c.ladder());
        juce::AudioBuffer<float> b (2, 128); juce::MidiBuffer m;
        for (int i = 0; i < 50; ++i) c.render (b, m);
        c.use (c.organ());
        for (int i = 0; i < late; ++i) c.render (b, m);
        m.addEvent (on (60), 7);
        c.render (b, m); m.clear();
        for (int i = 0; i < 100; ++i) c.render (b, m);
        check (b.getMagnitude (0, 128) > 0.01f, "is played by the new one, " + juce::String (late) + " blocks after");
        m.addEvent (off (60), 0);
        for (int i = 0; i < 500; ++i) { c.render (b, m); m.clear(); }
        check (b.getMagnitude (0, 128) < 1.0e-4f, "and ends");
    }
}

EK_TEST ("controllers that aren't positions")
{
    for (int c : { 0, 1, 2, 7, 11, 64, 74, 95, 102, 119 }) check (Part::isPosition (c), juce::String (c) + " says where something is");
    for (int c : { 6, 38, 96, 97, 98, 99, 100, 101, 120, 121, 123, 127 }) check (! Part::isPosition (c), juce::String (c) + " doesn't");

    Keysplit k; auto& p = *k.parts()[0];
    k.prepare (48000.0, 256);
    juce::AudioBuffer<float> b (2, 256);
    const auto run = [&] (int blocks, std::vector<M> events = {})
    {
        juce::MidiBuffer m; for (auto& e : events) m.addEvent (e, 0);
        for (int i = 0; i < blocks; ++i) { k.render (b, m); m.clear(); }
    };
    run (400);
    check (p.isAsleep() && ! p.isCatchingUp(), "asleep");
    run (1, { M::pitchWheel (1, 12000), M::controllerEvent (1, 1, 60) });
    check (p.isAsleep() && p.isCatchingUp(), "the wheels wake nobody, but are followed");
    run (12);
    check (p.isAsleep() && ! p.isCatchingUp(), "so that nothing is left to do for the first note");
    run (1, { M::pitchWheel (1, 12000), M::controllerEvent (1, 1, 60) });
    check (! p.isCatchingUp(), "where they are already is no news");
    run (1, { M::controllerEvent (1, 101, 0), M::controllerEvent (1, 100, 0), M::controllerEvent (1, 6, 12) });
    check (! p.isAsleep(), "what only means something in its order is passed on at once");
}

EK_TEST ("sharing out keys without room for it")
{
    Keysplit k;
    k.prepare (48000.0, 256);
    juce::AudioBuffer<float> b (2, 256);
    k.render (b, {});
    for (int i = 0; i < 2; ++i) // parts that were removed keep their places until the sound has gone on
    {
        check (k.divide (*k.parts()[0], 64), "one for each key");
        while (k.parts().size() > 1) k.removePart (*k.parts().back());
        k.parts()[0]->setRange (0, 127);
    }
    check (! k.divide (*k.parts()[0], 4), "there is no room for four");
    check (k.parts().size() == 1 && k.parts()[0]->lowKey() == 0 && k.parts()[0]->highKey() == 127, "and none are left over: " + juce::String ((int) k.parts().size()));
    for (int i = 0; i < 40; ++i) k.render (b, {});
    check (k.divide (*k.parts()[0], 4) && k.parts().size() == 4, "a moment later there is");
    for (size_t i = 1; i < 4; ++i) check (k.parts()[i]->lowKey() == k.parts()[i - 1]->highKey() + 1, "in order");
}

EK_TEST ("no instrument asks for memory while it plays")
{
   #if EASYKEYS_COUNTS_MEMORY
    juce::StringArray ids { "obxf", "fm", "ladder", "wave", "supersaw", "bassline", "mono", "poly", "fmmatrix", "grand", "morph", "hyper", "patch", "pin", "atomic", "duo", "binaural",
                            "computer8", "console8", "console16", "organ", "clav", "pipe", "piano", "guitar", "bass", "voice" };
    for (const auto& l : laterInstruments()) ids.add (l.id);
    for (const auto& id : ids)
    {
        Chain c; effectsOff (c);
        c.prepare (48000.0, 256);
        auto& m = *c.instrumentWithId (id);
        c.use (m);
        if (id == "pipe") for (auto* stop : m.params()) if (stop->spec.id.startsWith ("stop")) stop->set (1.0f); // all of them, for the farthest pipes
        juce::AudioBuffer<float> b (2, 256);
        juce::MidiBuffer midi; midi.ensureSize (4096);
        c.render (b, midi);
        timesAsked = 0;
        for (int i = 0; i < 200; ++i)
        {
            midi.clear();
            const auto key = 36 + (i * 7) % 61;
            if (i % 5 == 0) midi.addEvent (on (key), 10);
            if (i % 5 == 3 || i % 7 == 6) midi.addEvent (off (36 + ((i - 3) * 7) % 61), 20);
            if (i % 50 == 10) midi.addEvent (M::pitchWheel (1, 9000 + i), 0);
            if (i == 120 || i == 160) midi.addEvent (pedal (i == 120), 0);
            isCounting = true;
            c.render (b, midi);
            isCounting = false;
        }
        check (timesAsked == 0, id + " asked " + juce::String (timesAsked) + " times");
    }
   #else
    notHere();
   #endif
}

EK_TEST ("the EQs and the advanced delay ask for no memory while they play")
{
   #if EASYKEYS_COUNTS_MEMORY
    for (auto* id : { "eq31", "parameq", "delayadv" })
    {
        const auto fx = Chain::makeEffect (id);
        fx->prepare (48000.0, 256);
        auto* eq = dynamic_cast<ParametricEq*> (fx.get());
        auto* delay = dynamic_cast<DelayAdvanced*> (fx.get());
        juce::AudioBuffer<float> b (2, 256);
        juce::MidiBuffer midi;
        juce::Random r (1);
        timesAsked = 0;
        for (int i = 0; i < 600; ++i)
        {
            if (i % 10 == 3) fx->params()[(size_t) r.nextInt ((int) fx->params().size())]->set (r.nextFloat());
            if (i % 20 == 5 && eq != nullptr) { if (i % 40 == 5) eq->addBand (tools::Shape::band, 500, 6); else eq->removeBand (eq->bands().back()->number); }
            if (i % 50 == 7 && delay != nullptr) delay->putInside (i % 3, i % 100 == 7 ? "chorus" : "");
            for (int ch = 0; ch < 2; ++ch) for (int k = 0; k < 256; ++k) b.setSample (ch, k, 0.2f * r.nextFloat() - 0.1f);
            isCounting = true;
            fx->process (b, midi);
            isCounting = false;
        }
        check (timesAsked == 0, juce::String (id) + " asked " + juce::String (timesAsked) + " times");
    }
   #else
    notHere();
   #endif
}

EK_TEST ("every instrument leaves the processor as it was")
{
    // MMX registers that aren't cleared (see CMakeLists.txt) make the x87 unit answer "not a number", and that silences whoever asks next
    const auto works = []
    {
        volatile long double a = 7.5L, b = 2.0L;
        volatile double c = 7.5, d = 2.0;
        return a / b == 3.75L && std::fmod (c, d) == 1.5;
    };
    check (works(), "it does at first");
    Chain list;
    juce::StringArray ids { "obxf", "fm", "ladder", "wave", "supersaw", "bassline", "mono", "poly", "fmmatrix", "grand", "morph", "hyper", "patch", "pin", "atomic", "duo", "binaural",
                            "computer8", "console8", "console16", "organ", "clav", "pipe", "piano", "guitar", "bass", "voice" };
    for (const auto& l : laterInstruments()) ids.add (l.id);
    for (const auto& id : ids)
    {
        Chain c;
        c.prepare (48000.0, 256);
        c.use (*c.instrumentWithId (id));
        auto isRight = true;
        juce::AudioBuffer<float> b (2, 256);
        juce::MidiBuffer m;
        for (int i = 0; i < 60; ++i)
        {
            if (i == 20) for (int key : { 48, 60, 64, 67 }) m.addEvent (on (key), 0);
            c.render (b, m);
            m.clear();
            isRight = isRight && works();
        }
        check (isRight, id);
    }
}

EK_TEST ("instruments are made when they are wanted")
{
    Chain c;
    c.prepare (48000.0, 256);
    check (c.playerIfMade() == nullptr && c.pluginIfMade() == nullptr && c.vocoderIfMade() == nullptr, "not before");
    juce::StringArray ids { "obxf", "sampler", "fm", "vocoder", "organ", "ladder", "clav", "wave", "player", "plugin", "supersaw", "bassline", "mono", "poly", "fmmatrix", "grand", "morph", "hyper", "patch",
                            "pipe", "pin", "duo", "atomic", "binaural", "computer8", "console8", "console16", "piano", "guitar", "bass", "voice" };
    for (const auto& l : laterInstruments()) ids.add (l.id);
    for (const auto& id : ids)
    {
        auto* m = c.instrumentWithId (id);
        check (m != nullptr && m->info.id == id && c.instrumentWithId (id) == m, id + " is what it says, and made once");
        check (m != nullptr && m->getSampleRate() == 48000.0, id + " is ready to play");
    }
    check (c.playerIfMade() == &c.player() && c.instrumentWithId ("drive") == nullptr && c.instrumentWithId ({}) == nullptr, "and no other");
    check (&c.binaural() == c.instrumentWithId ("binaural") && &c.voice() == c.instrumentWithId ("voice") && &c.bass() == c.instrumentWithId ("bass"), "by either name");

    // While the sound card starts, which it does on a thread of its own
    Chain d;
    std::atomic<bool> done { false };
    std::thread card ([&] { while (! done) { d.prepare (48000.0, 256); d.prepare (44100.0, 128); } });
    for (const auto& id : ids) if (id != "plugin") d.instrumentWithId (id);
    done = true; card.join();
    d.prepare (48000.0, 256);
    for (const auto& id : ids) if (id != "plugin") check (d.instrumentWithId (id)->getSampleRate() == 48000.0, id + " is ready whichever came first");
}

EK_TEST ("whether a song has changed")
{
    Song s;
    s.prepare (48000.0, 256);
    auto last = s.edits();
    check (s.edits() == last, "the same while nothing does");
    const auto changes = [&] (const juce::String& what, auto change)
    {
        const auto was = s.saveState()->toString();
        change();
        const auto now = s.edits();
        check (now != last && s.saveState()->toString() != was, what);
        last = now;
    };
    auto& p = *s.current().keysplit.parts()[0];
    changes ("a knob", [&] { p.chain.instrument().params()[3]->set (0.123f); });
    changes ("another instrument", [&] { p.chain.use (p.chain.organ()); });
    changes ("an effect", [&] { p.chain.effectAt (0).enabled = ! p.chain.effectAt (0).enabled; });
    changes ("one more effect", [&] { p.chain.addEffect ("chorus", 0); });
    changes ("effects in another order", [&] { p.chain.moveEffect (0, 2); });
    auto& board = dynamic_cast<Pedalboard&> (*p.chain.addEffect ("pedalboard", 0));
    last = s.edits();
    changes ("a pedal", [&] { board.addPedal ("round-fuzz"); });
    changes ("a pedal's knob", [&] { board.pedals().front()->module->params()[1]->set (0.77f); });
    changes ("a pedal switched", [&] { board.switchPedal (0, ! board.pedals()[0]->module->enabled); });
    changes ("another scene", [&] { board.chooseScene (1); });
    changes ("a scene's name", [&] { board.nameScene (1, "Loud"); });
    changes ("what chooses a scene", [&] { board.sceneSwitch (1).learn (Param::codeOf (1, 22)); });
    changes ("a key range", [&] { p.setRange (20, 90); });
    changes ("what moves a knob", [&] { p.chain.organ().params()[0]->learn (Param::codeOf (1, 20)); });
    changes ("what switches an effect", [&] { p.chain.effectAt (0).onOff.learn (Param::codeOf (1, 21)); });
    changes ("a step of the sequencer", [&] { p.chain.sequencer()->setNote (0, 0, { 60, 100 }); });
    changes ("a sound's name", [&] { p.soundName = "Another"; });
    changes ("another part", [&] { s.current().keysplit.addPart(); });
    changes ("a layout", [&] { s.addLayout(); });
    changes ("its name", [&] { s.layouts()[1]->name = "Solo"; });
    changes ("their order", [&] { s.moveLayout (*s.layouts()[1], 0); });
    changes ("the notes", [&] { s.notes = "Am F C G"; });
    changes ("the song's name", [&] { s.name = "Song"; });
    changes ("the tempo", [&] { s.setTempo (97); });
    changes ("the volume", [&] { s.level.set (0.2f); });
    changes ("an input", [&] { s.addInput (AudioInput::Kind::voice); });
    changes ("its level", [&] { s.inputs()[0]->param ("level").set (0.3f); });
    changes ("a backing track", [&] { s.track.open (temp.getChildFile ("missing.wav")); });
    changes ("its loop", [&] { s.track.loop = true; });
    changes ("its first beat", [&] { s.track.firstBeat = 1.5; });
    changes ("its level", [&] { s.track.level.set (0.4f); });
}

EK_TEST ("an FM voice starts from silence")
{
   #if defined (__GLIBC__) && ! defined (EASYKEYS_SLOWED)
    // Whatever was in memory before
    std::vector<float> got[2];
    for (int i : { 0, 1 })
    {
        mallopt (M_PERTURB, i == 0 ? 0xff : 0x53);
        Chain c; effectsOff (c);
        c.use (c.fm());
        mallopt (M_PERTURB, 0);
        c.fm().param ("feedback").set (1.0f);
        for (auto* id : { "lfoPitch", "pitchSens" }) c.fm().param (id).set (1.0f); // so that its LFO is heard
        c.prepare (48000.0, 256);
        juce::AudioBuffer<float> b (2, 256); juce::MidiBuffer m; m.addEvent (on (60), 0);
        for (int n = 0; n < 60; ++n) { c.render (b, m); m.clear(); got[i].insert (got[i].end(), b.getReadPointer (0), b.getReadPointer (0) + 256); }
    }
    check (got[0] == got[1], "the first note is the same every time");
   #else
    notHere();
   #endif
}

EK_TEST ("threads sleep when there is nothing to do")
{
   #if JUCE_LINUX && ! defined (EASYKEYS_SLOWED)
    Song s; AudioHost host (s);
    host.prepare (48000.0, 256);
    juce::AudioBuffer<float> b (2, 256);
    const auto run = [&] { for (int i = 0; i < 40; ++i) { host.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 256); juce::Thread::sleep (1); } };
    const auto file = temp.getChildFile ("idle.wav");
    {
        juce::AudioBuffer<float> x (2, 48000 * 4); x.clear();
        std::unique_ptr<juce::OutputStream> out = file.createOutputStream();
        juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (16))->writeFromAudioSampleBuffer (x, 0, x.getNumSamples());
    }
    s.track.open (file); s.track.play(); run(); s.track.pause(); run();
    const auto wakings = [] (const juce::String& when)
    {
        const auto count = [] { rusage u; getrusage (RUSAGE_SELF, &u); return u.ru_nvcsw; };
        juce::Thread::sleep (100);
        const auto from = count();
        juce::Thread::sleep (1000);
        const auto n = (int) (count() - from);
        check (n < 40, when + ": " + juce::String (n) + " in a second");
    };
    wakings ("with a backing track that is paused");
    s.track.close(); run();
    wakings ("and once it was taken away");
    host.release();
   #else
    notHere();
   #endif
}
