// The synths after old sound chips, the one with a synth for each ear, and those made by modelling.

#include "Tests.h"

// They share their tools. Each is a section of its own, and only one is run at a time.
EK_GROUP ("8-bit computer", "ornaments", "8-bit console", "16-bit console", "modelled piano", "modelled guitar",
          "modelled bass", "talking synth", "tape and amplifier", "binaural poly")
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
            check (single.finite && chord.finite && single.rms > 0.004f && single.peak > 0.08f && single.peak < 1.0f && chord.peak < 1.4f, "level of " + e.name + said (single, chord));
            check (single.tail < 1.0e-3f && chord.tail < 1.0e-3f, e.name + " stops: " + juce::String (juce::jmax (single.tail, chord.tail)));
        }
        check (count == (int) sounds.size() && count >= fewest, juce::String (name) + ": every sound is in the library");
        for (int k = 0; k < 40; ++k)
        {
            for (auto* p : m.params()) p->set (k < 2 ? (float) k : rnd.nextFloat());
            const double rates[] { 44100, 48000, 192000 };
            m.param ("volume").reset(); // all but the volume, or the limit would say little
            const auto q = render (c, 0.25, 0.5, rates[k % 3], 64, { 20 + k, 50 + k, 90 }, [&] (int) { if (rnd.nextInt (6) == 0) if (auto* p = m.params()[(size_t) rnd.nextInt ((int) m.params().size())]; p->spec.id != "volume") p->set (rnd.nextFloat()); });
            check (q.finite && q.peak < 3.0f, juce::String (name) + ": stable however it is set: " + juce::String (q.peak));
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
        m.apply ({ { "ornament", (float) ChipModule::ornaments().size() }, { "ornamentLength", 11 }, { "ornament9", 12 }, { "ornament11", -12 }, { "ornamentSpeed", 10 }, { "sustain", 1 } });
        x = play (c, { { 0.0, on (69) } }, 1.4)[0];
        check (heard (x, 0.81, 81) && heard (x, 1.01, 57) && heard (x, 1.2, 69), "it can have more than eight steps");
        {
            auto old = m.saveState(); // as it was saved when there were eight at most
            old->removeAttribute ("ornamentSteps");
            old->getChildByAttribute ("id", "ornamentLength")->setAttribute ("value", 4.0 / 7.0);
            m.loadState (*old);
            const auto then = m.param ("ornamentLength").natural();
            const auto now = m.saveState();
            m.loadState (*now);
            check (std::abs (then - 5.0f) < 0.01f && std::abs (m.param ("ornamentLength").natural() - 5.0f) < 0.01f, "one saved before keeps its length: " + juce::String (then));
        }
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
        const auto wobbles = [&] (float moves) // by how much the note itself and its brightness go up and down
        {
            set ({ { "algorithm", 4 }, { "ratio1", 1 }, { "level1", 0.75f }, { "level2", 1 }, { "sustain1", 1 }, { "sustain2", 1 }, { "level3", 0 }, { "level4", 0 }, { "tremolo", 1 }, { "tremoloRate", 2 }, { "tremoloTo", moves } });
            const auto y = play (c, { { 0.0, on (69) } }, 1.2)[0];
            double low = 1.0e9, high = 0, dull = 1.0e9, bright = 0;
            for (double t = 0.2; t < 0.7; t += 0.05)
            {
                const auto whole = rmsOf (y, t, t + 0.04), second = partOf (y, 880, t, 48000.0, 2048) / juce::jmax (1.0e-6, whole);
                low = juce::jmin (low, whole); high = juce::jmax (high, whole); dull = juce::jmin (dull, second); bright = juce::jmax (bright, second);
            }
            return std::pair { high / juce::jmax (1.0e-6, low), bright / juce::jmax (1.0e-6, dull) };
        };
        const auto sound = wobbles (0), operator1 = wobbles (1);
        check (sound.first > 3.0 && operator1.first < 1.6 && operator1.second > 2.0, "the tremolo can move the sound or one operator: " + juce::String (sound.first) + ", " + juce::String (operator1.first) + " and " + juce::String (operator1.second));
        const auto dips = [&] (std::vector<int> keys) // in two seconds
        {
            set ({ { "tremolo", 1 }, { "tremoloRate", 4 } });
            std::vector<Event> events; for (int k : keys) events.push_back ({ 0.0, on (k) });
            const auto y = play (c, events, 2.4)[0];
            int n = 0; auto low = false;
            const auto usual = rmsOf (y, 0.2, 2.2);
            for (double t = 0.2; t < 2.2; t += 0.01) { const auto now = rmsOf (y, t, t + 0.02); if (now < 0.35 * usual && ! low) { ++n; low = true; } else if (now > 0.7 * usual) low = false; }
            return n;
        };
        const auto one = dips ({ 69 }), six = dips ({ 57, 60, 64, 69, 72, 76 });
        check (std::abs (one - 8) <= 1 && std::abs (six - 8) <= 1, "it is as fast as it says, however many keys: " + juce::String (one) + ", " + juce::String (six));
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
        m.apply ({ { "capo", 3 }, { "noises", 0 }, { "strum", 1 } });
        play (c, { { 0.0, on (43) }, { 0.0, on (59) }, { 0.0, on (62) } }, 0.4); // G, as an E shape above the capo
        check (frets() == std::vector<int> { 0, 2, 2, 1, 0, 0 }, "with a capo at the third fret, an E shape is a G:" + told());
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
        // The same spelling, told apart by the words around it: the vowels of a phrase
        const std::pair<const char*, const char*> phrases[] {
            { "I read books", "AY IY UH" }, { "I have read it", "AY AE EH IH" }, { "we live here", "IY IH IH" }, { "a live band", "AX AY AE" }, { "the wind blows", "AX IH OW" },
            { "wind it up", "AY IH AH" }, { "a tear", "AX IH" }, { "tear it down", "EH IH AW" }, { "close to you", "OW UW UW" }, { "all my lives", "AO AY AY" }, { "she lives", "IY IH" }, { "live.  Music", "IH UW IH" } };
        for (const auto& [text, wanted] : phrases)
        {
            juce::StringArray names;
            for (const auto& y : speech::syllablesOf (text)) names.add (speech::nameOf (y.vowel));
            check (names.joinIntoString (" ") == wanted, juce::String (text) + " has the vowels " + wanted + ": " + names.joinIntoString (" "));
        }
        {
            const auto differs = [] (const char* a, const char* b) { return speech::syllablesOf (a).front().after[0] != speech::syllablesOf (b)[1].after[0]; };
            check (differs ("use it", "no use"), "to use, and of no use");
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

        // Waves of the player's own: a single one, a row of them, and turns of a recorded note
        const auto kept = [&] (const char* title, int length, auto&& wave)
        {
            juce::AudioBuffer<float> b (1, length);
            for (int i = 0; i < length; ++i) b.setSample (0, i, (float) wave (i));
            const auto f = temp.getChildFile (juce::String (title) + ".wav");
            if (auto out = f.createOutputStream()) { juce::WavAudioFormat wav; std::unique_ptr<juce::OutputStream> s (out.release()); if (auto w = wav.createWriterFor (s, juce::AudioFormatWriterOptions().withSampleRate (44100).withNumChannels (1).withBitsPerSample (24))) w->writeFromAudioSampleBuffer (b, 0, length); }
            juce::String name;
            check (SampleStore::import (f, name, [] { return false; }).wasOk(), juce::String ("keeps ") + title);
            return name;
        };
        const auto turn = juce::MathConstants<double>::twoPi;
        const auto lastWave = m.param ("waveA").spec.steps - 1;
        const auto ownWave = [&] (int which) { set ({ { "wave1", 5 }, { "waveA", (float) (lastWave - 1 + which) } }); return play (c, { { 0.0, on (57) } }, 0.6)[0]; };
        ownWave (0);
        check (m.remedy() == Module::Remedy::chooseRecording && m.status().isNotEmpty(), "asks for a file");
        m.setOwn (kept ("a wave", 600, [&] (int i) { return 0.4 * std::sin (turn * 3 * i / 600.0); }));
        x = ownWave (0);
        check (partOf (x, 660) > 0.05 && partOf (x, 220) < 0.01 * partOf (x, 660), "a single wave: " + m.status());
        m.setOwn (kept ("a row of waves", 4 * 2048, [&] (int i) { return 0.4 * std::sin (turn * (1 + i / 2048) * i / 2048.0); }));
        x = ownWave (0);
        auto y = ownWave (1);
        check (partOf (x, 220) > 20 * partOf (x, 880) && partOf (y, 880) > 20 * partOf (y, 220), "the first and the last of a row");
        m.setOwn (kept ("a recording", 44100, [&] (int i) { const auto p = turn * 233.7 * i / 44100.0; return 0.3 * (std::sin (p) + (i < 22050 ? 0.0 : 0.8) * std::sin (3 * p)); }));
        x = ownWave (0);
        y = ownWave (1);
        check (partOf (x, 220) > 20 * partOf (x, 660) && partOf (y, 660) > 0.4 * partOf (y, 220) && partOf (y, 330) < 0.02 * partOf (y, 220), "turns of a note, from early and late in it");
        {
            const auto saved = m.saveState();
            Chain d; auto& again = *d.instrumentWithId ("binaural");
            again.loadState (*saved);
            check (again.status() == m.status() && again.param ("waveA").choiceIndex() == lastWave, "saved with the sound: " + again.status());
            saved->removeAttribute ("waves"); // as before there were any
            for (auto* e : saved->getChildWithTagNameIterator ("Param")) if (e->getStringAttribute ("id") == "waveA") e->setAttribute ("value", 7.0 / (lastWave - 2));
            again.loadState (*saved);
            check (again.param ("waveA").choiceIndex() == 7, "one saved before keeps its wave");
        }
    }
}
