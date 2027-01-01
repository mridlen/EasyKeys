// Keysplits, songs and layouts, time, recording, and the threads that play them.

#include "Tests.h"
#include "../src/core/SavedFormat.h"

EK_TEST ("several processor cores")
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

EK_TEST ("sound priority")
{
   #if JUCE_LINUX && ! EASYKEYS_THREAD_CHECK // which holds signals back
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
   #else
    notHere();
   #endif
}

EK_TEST ("asking for priority from several places at once")
{
   #if JUCE_LINUX
    std::vector<std::unique_ptr<Urgency>> all;
    std::atomic<bool> stop { false };
    std::thread player ([&] { Urgency::join(); while (! stop) juce::Thread::sleep (1); Urgency::leave(); });
    for (int i = 0; i < 4; ++i) all.push_back (std::make_unique<Urgency>());
    for (int i = 0; i < 600 && Urgency::state() == Urgency::State::unknown; ++i) juce::Thread::sleep (5);
    check (Urgency::state() != Urgency::State::unknown, "gets an answer");
    stop = true;
    player.join();
   #else
    notHere();
   #endif
}

EK_TEST ("what the computer is doing")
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

EK_TEST ("audio inputs and the song's mixer")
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
    check (module.status().contains ("Settings"), "no inputs at all: " + module.status());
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

EK_TEST ("backing track")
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
        check (std::abs (cyclesOf (r.left, 48000) - 200.0) < 1.0, "and pitch" + what);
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
    check (t.isPlaying() && std::abs (t.position() - 1.0) < 0.03 && std::abs (cyclesOf (r.left, 96000) - 200.0) < 1.0, "carries on when the sound card changes: " + juce::String (t.position()));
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

EK_TEST ("sound card inputs")
{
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
}

EK_TEST ("several keyboards")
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

EK_TEST ("keysplits")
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
    const auto start = workedMs();
    play (k, { on (80), on (84), on (87), on (91) }, 375);
    judgeCost ("up to nine layers, four notes", (workedMs() - start) / 20.0, 93);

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

EK_TEST ("sounds that sleep")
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

EK_TEST ("linked parts")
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

EK_TEST ("arpeggiator, tempo and click")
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
        // The other orders go to the pattern's rhythm
        a.param ("mode").set (0.0f);
        a.param ("rhythm").set (1.0f);
        a.usePattern ({ "test", 4, { Step { 1, 50 }, Step { 0 }, Step { 0b111 }, Step { 1, 100, false, 1 } } });
        check (a.param ("mode").choiceIndex() == 0 && a.usesPattern(), "choosing a rhythm keeps the order");
        const auto began = play ({ 64, 60, 67 }, 8);
        check (ons() == std::vector<Heard> { { began, 60, true }, { began + 12000, 64, true }, { began + 18000, 79, true }, { began + 24000, 60, true }, { began + 36000, 64, true }, { began + 42000, 79, true } },
               "going up, to a rhythm:" + told());
        check (loudnesses.size() == 6 && loudnesses[0] == 50 && loudnesses[1] == 100, "as loud as its steps say");
        a.param ("mode").set (a.param ("mode").spec.steps > 1 ? 5.0f / (float) (a.param ("mode").spec.steps - 1) : 0.0f);
        play ({ 60, 64, 67 }, 3);
        check (onNotes().size() == 6, "all at once, to a rhythm:" + told());
        const auto withRhythm = a.saveState();
        check (saved::neededFor (*withRhythm) == 4, "it needs an EasyKeys that has it");
        a.param ("rhythm").set (0.0f);
        check (saved::neededFor (*a.saveState()) < 4, "and without it doesn't");
        a.param ("mode").set (0.0f);
        play ({ 64, 60, 67 }, 4);
        check (onNotes() == std::vector<int> { 60, 64, 67, 60 }, "switched off, it is even again:" + told());
        a.param ("mode").set (1.0f);
    }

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

EK_TEST ("song notes")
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

EK_TEST ("MIDI clock")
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
        const auto start = [&] { return std::find_if (heard.begin(), heard.end(), [] (const auto& e) { return e.second.isMidiStart(); }); };
        const auto ticksAfter = [&] { return start() == heard.end() ? 0 : std::count_if (start(), heard.end(), [] (const auto& e) { return e.second.isMidiClock(); }); };
        // The song plays on until a tick has followed: a busy machine's clock may only just have seen the start
        for (int k = 0; k < 60 && ticksAfter() == 0; ++k) { beat = run (beat, 0.05, true); for (auto& e : taken()) heard.push_back (e); }
        const auto after = ticksAfter();
        check (start() != heard.end() && after >= 1, "Start, from the first beat, and ticks after it: " + juce::String ((int) after));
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

EK_TEST ("recording")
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

EK_TEST ("exporting songs")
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
            z.addEntry (std::make_unique<juce::MemoryInputStream> (juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()), true), 0, path, juce::Time::getCurrentTime());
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

EK_TEST ("renaming and deleting songs")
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

EK_TEST ("set lists")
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

        // The times are given, so that it doesn't matter how evenly this machine sleeps
        const auto lastTap = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 4; ++i) view.tapTempo (lastTap - 400.0 * (3 - i));
        check (s.tempo.natural() == 150.0f, "tapped at 150 beats a minute: " + s.tempo.text());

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

EK_TEST ("songs and layouts")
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
    play (s, {}, 1500); s.sync();
    const auto resting = workedMs();
    play (s, {}, 375);
    judgeCost ("a full song at rest", (workedMs() - resting) / 20.0, 0.5);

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
                case 0: s.addInput ((AudioInput::Kind) r.nextInt (4)); break;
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
