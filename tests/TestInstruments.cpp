// The instruments: in tune, stopping when let go, and doing what makes each of them what it is.

#include "Tests.h"

EK_TEST ("synth plays in tune and stops")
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

EK_TEST ("sampler")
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

EK_TEST ("samples that loop and take turns")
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

EK_TEST ("FM synth")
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

EK_TEST ("3-osc analog")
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

EK_TEST ("tonewheel organ")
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
        check (one.finite && chord.finite && chord.rms > 0.06f && chord.rms < 0.3f && chord.peak < 1.5f && chord.tail < 1.0e-4f, "level of " + e.name + said (one, chord));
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

EK_TEST ("electric clav")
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

EK_TEST ("wavetable synth")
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
        check (one.finite && four.finite && isHeard (one) && one.rms < 0.3f && four.peak < 1.4f && one.tail < 1.0e-3f, "level of " + e.name + said (one, four)); // the copies start anywhere, and may meet
    }
    library.load (library.indexOf ("Huge Saws", "Wave leads"), c);
    const auto busyFrom = juce::Time::getMillisecondCounterHiRes();
    render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 52, 55, 60, 64, 67 });
    std::cout << "wavetable synth, eight notes of fourteen waves: " << (juce::Time::getMillisecondCounterHiRes() - busyFrom) / 50.0 << "% of one core" << std::endl;
}

EK_TEST ("supersaw")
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
        check (one.finite && four.finite && isHeard (one) && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f, "level of " + e.name + said (one, four));
    }
    check (count == (int) supersawSounds().size() && count >= 20, "every sound is in the library");
    library.load (library.indexOf ("Euphoria", "Supersaw leads"), c);
    const auto busyFrom = juce::Time::getMillisecondCounterHiRes();
    render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 52, 55, 60, 64, 67 });
    std::cout << "supersaw, eight notes of nine saws: " << (juce::Time::getMillisecondCounterHiRes() - busyFrom) / 50.0 << "% of one core" << std::endl;
}

// These share their tools. Each is a section of its own, and only one is run at a time.
EK_GROUP ("bass line", "mono synth", "duophonic synth", "atomic galaxy", "vintage poly", "fm matrix",
          "grand poly", "morph lead", "hyper synth", "patch synth", "pin synth", "pipe organ")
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
        check (single.finite && pair.finite && isHeard (single) && single.rms < 0.25f && pair.peak < 1.3f && single.peak < 1.3f, "level of " + e.name + said (single, pair));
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
        check (single.finite && pair.finite && isHeard (single) && single.rms < 0.25f && single.peak > 0.08f && pair.peak < 1.4f && single.peak < 1.3f, "level of " + e.name + said (single, pair));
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
        check (one.finite && four.finite && isHeard (one) && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f && four.tail < 1.0e-3f, "level of " + e.name + said (one, four));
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
        check (one.finite && four.finite && isHeard (one) && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f && four.tail < 1.0e-3f, "level of " + e.name + said (one, four));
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
        check (one.finite && four.finite && isHeard (one) && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f && four.tail < 1.0e-3f, "level of " + e.name + said (one, four));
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
        check (one.finite && four.finite && isHeard (one) && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f && four.tail < 1.0e-3f, "level of " + e.name + said (one, four));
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
        check (one.finite && four.finite && isHeard (one) && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f && four.tail < 1.0e-3f, "level of " + e.name + said (one, four));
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
        check (one.finite && four.finite && isHeard (one) && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f && four.tail < 1.0e-3f, "level of " + e.name + said (one, four));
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
        check (one.finite && four.finite && isHeard (one) && one.rms < 0.3f && four.peak < 1.3f, "level of " + e.name + said (one, four));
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
        check (one.finite && four.finite && isHeard (one) && one.rms < 0.3f && four.peak < 1.3f && one.tail < 1.0e-3f && four.tail < 1.0e-3f, "level of " + e.name + said (one, four));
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
