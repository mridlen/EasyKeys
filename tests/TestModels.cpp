// The instruments in the list of later ones (src/instruments/Later.cpp): what is asked of all of them, and of each.

#include "Tests.h"

namespace
{
using M = juce::MidiMessage;
using Event = std::pair<double, M>;
using Sound = std::array<std::vector<float>, 2>;

double hz (double key) { return 440.0 * std::pow (2.0, (key - 69) / 12.0); }
M on (int key, float v = 0.8f) { return M::noteOn (1, key, v); }
M off (int key) { return M::noteOff (1, key); }

Sound play (Chain& c, const std::vector<Event>& events, double total, double sr = 48000.0)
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
}
double partOf (const std::vector<float>& x, double f, double from = 0.3, double sr = 48000.0, int n = 8192)
{
    std::complex<double> sum;
    for (int i = 0; i < n; ++i) sum += (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n)) * x[(size_t) (from * sr) + (size_t) i] * std::polar (1.0, -juce::MathConstants<double>::twoPi * f * i / sr);
    return 4.0 * std::abs (sum) / n;
}
double rmsOf (const std::vector<float>& x, double from, double to, double sr = 48000.0)
{
    double sum = 0; for (auto i = (size_t) (from * sr); i < (size_t) (to * sr); ++i) sum += x[i] * x[i];
    return std::sqrt (sum / ((to - from) * sr));
}

/** What is asked of each: in the library, loud enough and not too loud, silent when let go (or dying away, for what
    rings on), stable however it is set, and the same each time. */
void common (Chain& c, Module& m, const LaterInstrument& what, const PatchLibrary& library, int fewest)
{
    juce::Random rnd (21);
    c.use (m);
    const auto& sounds = what.sounds();
    const juce::String name (what.name);
    check (&c.instrument() == &m && m.info.isInstrument && m.info.name == name && m.info.id == what.id, name + ": an instrument of its own");
    check (library.groupOf (name) == what.group && library.groups().contains (what.group), name + " is in the menu under " + what.group);
    check (library.entries()[(size_t) library.defaultSound (name)].name == name, name + " opens with the sound of its name");
    int count = 0;
    for (int i = 0; i < (int) library.entries().size(); ++i)
    {
        const auto& e = library.entries()[(size_t) i];
        if (e.modelled < 0 || e.instrument != name) continue;
        ++count;
        check (library.load (i, c) && &c.instrument() == &m, "loads " + e.name);
        for (const auto& [id, value] : sounds[(size_t) e.modelled].settings)
            check (std::abs (m.param (id).natural() - (juce::String (id) == "volume" ? juce::jmin (m.param (id).spec.toNatural (1.0f), value + levelOf (what.id, e.name)) : value)) <= 0.01f * std::abs (value) + 0.011f, e.name + " sets " + id + ": " + juce::String (m.param (id).natural()));
        const auto single = render (c, 1.5, 7.0, 48000, 256, { 57 }), chord = render (c, 1.5, 7.0, 48000, 256, { 48, 55, 60, 64 });
        std::cout << e.category << ": " << e.name << ": rms " << single.rms << " peak " << single.peak << ", chord rms " << chord.rms << " peak " << chord.peak << ", tail " << chord.tail << std::endl;
        check (single.finite && chord.finite && single.rms > 0.004f && single.peak > 0.08f && single.peak < 1.0f && chord.peak < 1.3f, "level of " + e.name + said (single, chord));
        if (chord.tail >= 1.0e-3f || single.tail >= 1.0e-3f)
        {
            // Bells ring on; but they do die away
            const auto x = play (c, { { 0.0, on (57) }, { 1.0, off (57) } }, 16.0)[0];
            check (rmsOf (x, 14, 16) < (juce::String (what.id) == "mallets" ? 0.75 : 0.05) * rmsOf (x, 2, 4), e.name + " rings, and dies away: " + juce::String (rmsOf (x, 2, 4), 5) + ", " + juce::String (rmsOf (x, 14, 16), 5));
        }
    }
    check (count == (int) sounds.size() && count >= fewest, name + ": every sound is in the library: " + juce::String (count));
    for (int k = 0; k < 40; ++k)
    {
        for (auto* p : m.params()) p->set (k < 2 ? (float) k : rnd.nextFloat());
        m.param ("volume").reset();
        const double rates[] { 44100, 48000, 192000 };
        const auto q = render (c, 0.25, 0.5, rates[k % 3], 64, { 20 + k, 50 + k, 90 }, [&] (int) { if (rnd.nextInt (6) == 0) if (auto* p = m.params()[(size_t) rnd.nextInt ((int) m.params().size())]; p->spec.id != "volume") p->set (rnd.nextFloat()); });
        check (q.finite && q.peak < 6.0f, name + ": stable however it is set: " + juce::String (q.peak));
        if (q.peak >= 6.0f) for (auto* p : m.params()) std::cout << p->spec.id << "=" << p->natural() << " "; // to look into
    }
    m.apply ({});
    {
        const auto from = juce::Time::getMillisecondCounterHiRes();
        render (c, 5.0, 5.0, 48000, 256, { 36, 43, 48, 52, 55, 60, 64, 67, 71, 72 });
        std::cout << name << ", ten keys: " << (juce::Time::getMillisecondCounterHiRes() - from) / 50.0 << "% of one core" << std::endl;
    }
    const auto once = play (c, { { 0.0, on (60) } }, 0.4), again = play (c, { { 0.0, on (60) } }, 0.4);
    check (once == again, name + " is the same each time it is played");
    if (auto* a = c.arpeggiator()) a->enabled = false;
}

struct Ready
{
    Chain c;
    const LaterInstrument& what;
    Module& m;
    Ready (const char* id, const PatchLibrary& library, int fewest) : what (*laterInstrument (id)), m (*c.instrumentWithId (id)) { effectsOff (c); common (c, m, what, library, fewest); }
};
} // namespace

EK_TEST ("modelled mallets")
{
    Ready q ("mallets", library, 40);
    // Each is in tune, and has the overtones that its bars were measured to have
    struct { int which; double second; } bars[] { { 0, 3.95 }, { 1, 4.0 }, { 2, 3.02 }, { 6, 6.6 }, { 7, 2.02 } };
    for (const auto& b : bars)
    {
        q.m.apply ({ { "instrument", (float) b.which }, { "hardness", 0.8f }, { "knock", 0 }, { "damper", 2 } });
        const auto x = play (q.c, { { 0.0, on (60) } }, 1.0)[0];
        const auto found = finePitchOf (x, hz (60), 48000);
        check (std::abs (1200.0 * std::log2 (found / hz (60))) < 8.0, "instrument " + juce::String (b.which) + " is in tune: " + juce::String (found, 1));
        double best = 0, at = 0;
        for (double r = b.second * 0.95; r < b.second * 1.05; r += 0.005) if (const auto p = partOf (x, hz (60) * r, 0.01, 48000, 4096); p > best) { best = p; at = r; }
        check (std::abs (at / b.second - 1.0) < 0.03 && best > 0.02 * partOf (x, hz (60), 0.01, 48000, 4096), "its second overtone is at " + juce::String (at, 2) + ": " + juce::String (best, 4));
    }
    const auto bright = [&] (Module::Settings s, float v = 0.8f) { q.m.apply (s); const auto x = play (q.c, { { 0.0, on (60, v) } }, 0.6)[0]; return partOf (x, hz (60) * 3.95, 0.01, 48000, 4096) / partOf (x, hz (60), 0.01, 48000, 4096); };
    check (bright ({ { "hardness", 1 }, { "knock", 0 } }) > 2.0 * bright ({ { "hardness", 0 }, { "knock", 0 } }), "a harder mallet is brighter");
    check (bright ({ { "knock", 0 } }, 1.0f) > 1.2 * bright ({ { "knock", 0 } }, 0.2f), "and so is a harder stroke");
    // The vibraphone's pedal and motor; the marimba needs no hand to stop it
    q.m.apply ({ { "instrument", 1 } });
    auto x = play (q.c, { { 0.0, on (60) }, { 0.5, off (60) } }, 2.5)[0];
    check (rmsOf (x, 2.0, 2.4) < 0.002 * rmsOf (x, 0.1, 0.4), "let go, a vibraphone's bar is damped");
    x = play (q.c, { { 0.0, M::controllerEvent (1, 64, 127) }, { 0.01, on (60) }, { 0.5, off (60) } }, 2.5)[0];
    check (rmsOf (x, 2.0, 2.4) > 0.2 * rmsOf (x, 0.1, 0.4), "not with the pedal down");
    q.m.apply ({ { "instrument", 1 }, { "motor", 4 }, { "motorDepth", 1 } });
    x = play (q.c, { { 0.0, on (60) } }, 2.0)[0];
    double least = 1, most = 0; for (double t = 0.6; t < 1.4; t += 0.03) { const auto r = rmsOf (x, t, t + 0.03); least = juce::jmin (least, r); most = juce::jmax (most, r); }
    check (least < 0.45 * most, "its motor opens and shuts the tubes");
    q.m.apply ({ { "playing", 1 }, { "rollSpeed", 12 } });
    x = play (q.c, { { 0.0, on (84) }, { 2.0, off (84) } }, 4.0)[0];
    check (rmsOf (x, 1.5, 1.9) > 0.5 * rmsOf (x, 0.1, 0.4) && rmsOf (x, 3.5, 3.9) < 0.05 * rmsOf (x, 1.5, 1.9), "a roll goes on for as long as the key is held");
    q.m.apply ({ { "instrument", 1 }, { "playing", 2 } });
    x = play (q.c, { { 0.0, on (60) }, { 4.0, off (60) } }, 6.0)[0];
    check (rmsOf (x, 0.0, 0.05) < 0.3 * rmsOf (x, 3.0, 3.9) && rmsOf (x, 3.0, 3.9) > 0.02, "a bow swells and holds: " + juce::String (rmsOf (x, 3.0, 3.9), 3));
}

EK_TEST ("modelled electric piano")
{
    Ready q ("tines", library, 30);
    const auto part = [&] (const std::vector<float>& x, int key, int n) { return partOf (x, hz (key) * n, 0.1, 48000, 4800); };
    for (int kind : { 0, 1, 2 })
        for (int key : { 40, 60, 76 })
        {
            q.m.apply ({ { "model", (float) kind }, { "wear", 0 }, { "noise", 0 } });
            const auto x = play (q.c, { { 0.0, on (key, 0.4f) } }, 1.0)[0];
            const auto found = finePitchOf (x, hz (key), 48000);
            check (std::abs (1200.0 * std::log2 (found / hz (key))) < 8.0, "kind " + juce::String (kind) + " is in tune at " + juce::String (key) + ": " + juce::String (found, 1));
        }
    // Struck harder it isn't only louder: its overtones come out, which is the bark
    q.m.apply ({ { "wear", 0 } });
    const auto soft = play (q.c, { { 0.0, on (45, 0.15f) } }, 1.0)[0], hard = play (q.c, { { 0.0, on (45, 1.0f) } }, 1.0)[0];
    check (part (hard, 45, 3) / part (hard, 45, 1) > 5.0 * part (soft, 45, 3) / part (soft, 45, 1), "it barks when struck hard");
    // What was measured on a real one at its loudest: the second and third louder than the first (A2: -12, 0, -3 dB)
    const auto dB = [&] (int n) { return juce::Decibels::gainToDecibels (part (hard, 45, n) / part (hard, 45, 1)); };
    std::cout << "A2 struck hard, against its first: " << dB (2) << " " << dB (3) << " " << dB (4) << " " << dB (5) << " (measured 12 9 10 10)" << std::endl;
    check (dB (2) > 4 && dB (3) > 3, "as the real one's");
    // Its overtones die sooner than itself, as they are made by how far it swings
    const auto fallOf = [&] (int n) { return juce::Decibels::gainToDecibels (partOf (soft, hz (45) * n, 0.1, 48000, 4800) / partOf (soft, hz (45) * n, 0.85, 48000, 4800)); };
    check (fallOf (2) > 1.5 * fallOf (1), "the second dies sooner than the first: " + juce::String (fallOf (2), 2) + " dB, " + juce::String (fallOf (1), 2));
    q.m.apply ({ { "voicing", 0 }, { "wear", 0 }, { "bell", 0 } });
    const auto centred = play (q.c, { { 0.0, on (60, 0.5f) } }, 1.0)[0];
    check (part (centred, 60, 2) > 10.0 * part (centred, 60, 1), "right in front of its pickup a tine sounds an octave up");
    q.m.apply ({ { "depth", 1 }, { "speed", 2 }, { "spread", 0 } });
    const auto x = play (q.c, { { 0.0, on (60) } }, 1.6);
    double most = 0; for (double t = 0.2; t < 1.4; t += 0.05) { const auto l = rmsOf (x[0], t, t + 0.05), r = rmsOf (x[1], t, t + 0.05); most = juce::jmax (most, l / (r + 1e-9)); }
    check (most > 5.0, "its tremolo goes from side to side");
    q.m.apply ({});
    const auto let = play (q.c, { { 0.0, on (60) }, { 0.5, off (60) } }, 1.5)[0];
    check (rmsOf (let, 1.2, 1.4) < 0.003 * rmsOf (let, 0.1, 0.4), "damped when let go");
}

EK_TEST ("string machine")
{
    Ready q ("strings", library, 30);
    const Module::Settings plain { { "ensemble", 0 }, { "attack", 5 }, { "release", 60 }, { "violin", 0 }, { "noise", 0 }, { "tone", 1 } };
    q.m.apply (plain);
    for (int key : { 36, 60, 84 })
    {
        const auto x = play (q.c, { { 0.0, on (key) } }, 1.0)[0];
        const auto right = partOf (x, hz (key), 0.3, 48000, 16384);
        double worst = 0; for (double k : { 1.41, 2.37, 3.43 }) worst = juce::jmax (worst, partOf (x, hz (key) * k, 0.3, 48000, 16384));
        check (right > 0.01 && worst < 0.02 * right, "in tune and clean at " + juce::String (key) + ": " + juce::String (right, 4) + ", " + juce::String (worst / right, 5));
    }
    {
        // All its keys at once: the reason it was made
        std::vector<Event> all; for (int k = 36; k < 97; ++k) all.push_back ({ 0.0, on (k, 0.7f) });
        const auto x = play (q.c, all, 1.0)[0];
        int heard = 0; for (int k = 48; k < 84; ++k) heard += partOf (x, hz (k), 0.3, 48000, 32768) > 0.004;
        check (heard >= 34, "sixty-one keys at once: " + juce::String (heard) + " of 36 heard");
        const auto from = juce::Time::getMillisecondCounterHiRes(); play (q.c, all, 2.0);
        std::cout << "sixty-one keys: " << (juce::Time::getMillisecondCounterHiRes() - from) / 20.0 << "% of one core" << std::endl;
    }
    {
        // An octave is locked to the one below: the two never beat
        const auto x = play (q.c, { { 0.0, on (48) }, { 0.0, on (60) } }, 6.0)[0];
        const auto a = partOf (x, hz (60), 0.5), b = partOf (x, hz (60), 3.0), c = partOf (x, hz (60), 5.5);
        check (std::abs (a - b) < 0.02 * a && std::abs (a - c) < 0.02 * a, "octaves stand still against each other");
    }
    q.m.apply ({ { "noise", 0 } });
    const auto wide = play (q.c, { { 0.0, on (60) } }, 3.0);
    double apart = 0; for (size_t i = 48000; i < 144000; ++i) apart += std::abs (wide[0][i] - wide[1][i]);
    check (apart / 96000 > 0.2 * rmsOf (wide[0], 1, 3), "the ensemble is wide");
    q.m.apply ({ { "attack", 1500 } });
    const auto slow = play (q.c, { { 0.0, on (60) } }, 3.0)[0];
    check (rmsOf (slow, 0.0, 0.15) < 0.2 * rmsOf (slow, 2.0, 3.0), "crescendo");
}

EK_TEST ("phase distortion")
{
    Ready q ("phase", library, 100);
    const auto part = [&] (const std::vector<float>& x, int key, int n) { return partOf (x, hz (key) * n, 0.3, 48000, 8192); };
    const auto tone = [&] (Module::Settings s, int key = 57)
    {
        Module::Settings all { { "lines", 0 }, { "chorus", 0 }, { "spread", 0 }, { "touchLoud", 0 }, { "touchWave", 0 }, { "w1l1", 99 }, { "w1sustain", 1 } };
        all.insert (all.end(), s.begin(), s.end());
        q.m.apply (all);
        return play (q.c, { { 0.0, on (key) } }, 1.0)[0];
    };
    // Not bent at all, each wave but the resonances is a cosine; bent, a saw has every overtone and a square every other
    for (int w = 0; w < 5; ++w)
    {
        const auto x = tone ({ { "wave1a", (float) w }, { "w1l1", 0 } });
        check (part (x, 57, 2) < 0.02 * part (x, 57, 1), "wave " + juce::String (w) + " begins as a cosine");
    }
    auto x = tone ({ { "wave1a", 0 } });
    check (part (x, 57, 2) > 0.3 * part (x, 57, 1) && part (x, 57, 3) > 0.2 * part (x, 57, 1), "bent, a saw");
    x = tone ({ { "wave1a", 1 } });
    check (part (x, 57, 2) < 0.03 * part (x, 57, 1) && part (x, 57, 3) > 0.2 * part (x, 57, 1), "bent, a square");
    // A resonance is where the bend puts it: sixteen times the note at the most
    x = tone ({ { "wave1a", 5 }, { "w1l1", 46.2f } });
    int top = 0; double most = 0; for (int n = 3; n < 16; ++n) if (part (x, 57, n) > most) { most = part (x, 57, n); top = n; }
    check (top == 8, "a resonance half way up is at the eighth overtone: " + juce::String (top));
    // Two waves in turn sound an octave lower as well
    x = tone ({ { "wave1a", 0 }, { "wave1b", 2 } });
    check (partOf (x, hz (57) * 0.5, 0.3) > 0.05 * part (x, 57, 1), "two waves in turn take two turns");
    for (const auto key : { 33, 57, 81 }) { x = tone ({}, key); check (std::abs (1200.0 * std::log2 (finePitchOf (x, hz (key), 48000) / hz (key))) < 3.0, "in tune at " + juce::String (key)); }
    // High notes don't whistle: next to nothing between the overtones
    x = tone ({ { "wave1a", 1 } }, 96);
    check (partOf (x, hz (96) * 1.5, 0.3) < 0.01 * part (x, 96, 1) && partOf (x, 3300, 0.3) < 0.01 * part (x, 96, 1), "high notes are clean");
    // The second line, a fifth up; rung, there are the sum and the difference
    x = tone ({ { "lines", 3 }, { "detune", 12 }, { "fine", 0 }, { "w1l1", 0 }, { "w2l1", 0 } });
    check (part (x, 57, 2) > 0.5 * part (x, 57, 1), "the second line is an octave up");
    x = tone ({ { "lines", 3 }, { "detune", 19 }, { "fine", 0 }, { "modulation", 1 }, { "w1l1", 0 }, { "w2l1", 0 } });
    check (partOf (x, hz (57) + hz (76), 0.3) > 0.3 * part (x, 57, 1), "ringing, there is the sum of both");
    // Steps: up, down to where it holds, and away once let go
    q.m.apply ({ { "a1r1", 99 }, { "a1l1", 99 }, { "a1r2", 60 }, { "a1l2", 40 }, { "a1sustain", 2 }, { "a1r3", 60 }, { "a1end", 2 }, { "lines", 0 } });
    x = play (q.c, { { 0.0, on (57) }, { 2.0, off (57) } }, 4.0)[0];
    check (rmsOf (x, 0.02, 0.1) > 1.5 * rmsOf (x, 1.5, 1.9) && rmsOf (x, 1.5, 1.9) > 0.01 && rmsOf (x, 3.6, 4.0) < 1.0e-4, "its steps: up, down to where it holds, and away");
}

EK_TEST ("Casio CZ presets")
{
    // One of our own, packed as a CZ sends it: line 1 a saw, then rung with a square an octave and five cents of sixty up
    std::vector<juce::uint8> v (128, 0);
    v[0] = 0x02 | 0x04; v[1] = 0; v[2] = 0x05; v[3] = 12; v[4] = 0x20; v[5] = 10; v[8] = 50; v[11] = 7;
    const auto line = [&] (size_t at, int first, int second, int more, int modulation)
    {
        v[at] = (juce::uint8) (first << 5 | (second >= 0 ? second << 2 | 2 : 0) | more >> 1);
        v[at + 1] = (juce::uint8) ((more & 1) << 7 | modulation << 3);
        v[at + 2] = 3; v[at + 4] = 5;
        for (int e = 0; e < 3; ++e)
        {
            const auto q = at + 6 + 17 * (size_t) e;
            v[q] = 2; // three steps
            const juce::uint8 steps[] { (juce::uint8) (e == 0 ? 0x77 : 0x7f), 0x7f, 0x40, 0xa0, 0x30, 0x00 }; // the second is held
            for (size_t i = 0; i < 6; ++i) v[q + 1 + i] = steps[i];
        }
    };
    line (14, 0, 4, 0, 4); line (71, 1, 6, 3, 0);
    juce::MemoryBlock file;
    const auto add = [&] (int b) { const auto c = (char) b; file.append (&c, 1); };
    for (int b : { 0xf0, 0x44, 0, 0, 0x70, 0x20, 0x60 }) add (b);
    for (auto b : v) { add (b & 15); add (b >> 4); }
    add (0xf7);
    const auto f = temp.getChildFile ("Phase Test.syx");
    f.replaceWithData (file.getData(), file.getSize());
    juce::MemoryBlock back; f.loadFileAsData (back);
    const auto banks = ek::preset::read (ek::preset::Kind::cz, f.getFileNameWithoutExtension(), back);
    const auto sounds = banks.empty() ? std::vector<ek::preset::Sound>() : banks[0].sounds;
    check (sounds.size() == 1 && sounds[0].name == "Phase Test", "a CZ sound, named after its file");
    if (sounds.size() != 1) return;
    std::map<juce::String, float> got;
    for (const auto& [id, value] : ek::preset::settingsOf (ek::preset::Kind::cz, sounds[0].data)) got[id] = value;
    const std::pair<const char*, float> want[] { { "lines", 2 }, { "octave", 2 }, { "detune", 12 }, { "fine", 5.0f * 100 / 60 }, { "vibratoWave", 2 }, { "vibratoDelay", 10 }, { "vibratoRate", 50 }, { "vibratoDepth", 7 },
        { "wave1a", 0 }, { "wave1b", 4 }, { "modulation", 1 }, { "wave2a", 1 }, { "wave2b", 8 }, { "loudFollow1", 3 }, { "waveFollow2", 5 },
        { "a1r1", 99 }, { "a1l1", 99 }, { "a1sustain", 2 }, { "a1end", 2 }, { "w1r1", 99 }, { "p1r1", 99 }, { "w2l2", 25 } };
    for (const auto& [id, value] : want) check (got.count (id) > 0 && std::abs (got[id] - value) < 0.02f, "CZ: " + juce::String (id) + " is " + juce::String (got[id]) + " for " + juce::String (value));
    Chain c;
    auto& m = *c.instrumentWithId ("phase");
    for (const auto& [id, value] : got) check (m.findParam (id) != nullptr, "there is a " + id);
}

EK_TEST ("granular synth")
{
    Ready q ("granular", library, 100);
    const auto tone = [&] (Module::Settings s, int key = 60, double total = 1.2) { Module::Settings all { { "source", 12.0f + 1.0f }, { "place", 0.4f }, { "travel", 0 }, { "scatter", 0 }, { "loose", 0 }, { "spread", 0 }, { "attack", 2 } }; all.insert (all.end(), s.begin(), s.end()); q.m.apply (all); return play (q.c, { { 0.0, on (key) } }, total)[0]; };
    for (const auto key : { 48, 60, 72 }) { const auto x = tone ({}, key); check (std::abs (1200.0 * std::log2 (finePitchOf (x, hz (key), 48000) / hz (key))) < 20.0, "in tune at " + juce::String (key) + ": " + juce::String (finePitchOf (x, hz (key), 48000), 1)); }
    auto x = tone ({ { "pitch", 7 } });
    check (partOf (x, hz (67), 0.3) > 5.0 * partOf (x, hz (60), 0.3), "its pitch moves by itself");
    x = tone ({ { "others", 1 } });
    check (partOf (x, hz (60), 0.3) < 0.2 * (partOf (x, hz (72), 0.3) + partOf (x, hz (48), 0.3)), "all of them in other octaves");
    // Few short grains leave gaps; many long ones none
    const auto least = [] (const std::vector<float>& y) { double l = 1; for (double t = 0.3; t < 1.1; t += 0.02) l = juce::jmin (l, rmsOf (y, t, t + 0.02)); return l / rmsOf (y, 0.3, 1.1); };
    const auto gaps = least (tone ({ { "size", 20 }, { "density", 6 }, { "uneven", 0 } })), none = least (tone ({ { "size", 300 }, { "density", 40 } }));
    check (gaps < 0.01 && none > 0.2, "few and short, there are gaps; many and long, none: " + juce::String (gaps, 4) + ", " + juce::String (none, 3));
    // The keys may choose the place instead of the pitch
    x = tone ({ { "keys", 1 } }, 72);
    check (partOf (x, hz (60), 0.3) > 3.0 * partOf (x, hz (72), 0.3), "keys that choose the place leave the pitch");
    // One of the player's own, which goes with the song
    juce::AudioBuffer<float> b (1, 48000);
    for (int i = 0; i < 48000; ++i) b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / 48000.0));
    const auto f = temp.getChildFile ("a tone.wav");
    if (auto out = f.createOutputStream()) { juce::WavAudioFormat wav; std::unique_ptr<juce::OutputStream> s (out.release()); if (auto w = wav.createWriterFor (s, juce::AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (1).withBitsPerSample (16))) w->writeFromAudioSampleBuffer (b, 0, 48000); }
    juce::String name;
    check (SampleStore::import (f, name, [] { return false; }).wasOk(), "a recording of the player's own is copied");
    q.m.apply ({ { "source", 0 }, { "root", 69 }, { "loose", 0 }, { "scatter", 0 }, { "travel", 0 }, { "attack", 2 } });
    check (q.m.remedy() == Module::Remedy::chooseRecording && q.m.status().isNotEmpty(), "without one it says what to do");
    dynamic_cast<TakesRecording&> (q.m).setOwn (name);
    x = play (q.c, { { 0.0, on (69) } }, 1.2)[0];
    check (partOf (x, 440.0, 0.3) > 0.05, "and heard at the pitch it has, on its own key: " + juce::String (partOf (x, 440.0, 0.3), 3));
    const auto xml = q.m.saveState();
    Chain other; auto& again = *other.instrumentWithId ("granular");
    again.loadState (*xml);
    check (dynamic_cast<TakesRecording&> (again).own() == name, "a song remembers it");
}

EK_TEST ("spectral synth")
{
    Ready q ("spectral", library, 100);
    enum { drawn, saw, square, triangle, sine };
    const auto tone = [&] (Module::Settings s, int key = 48) { Module::Settings all { { "apart", 0 }, { "spread", 0 }, { "cut", 18000 }, { "touchBright", 0 }, { "attack", 1 }, { "sustain", 1 }, { "follow", 0 } }; all.insert (all.end(), s.begin(), s.end()); q.m.apply (all); return play (q.c, { { 0.0, on (key) } }, 1.0)[0]; };
    const auto part = [&] (const std::vector<float>& x, double n, int key = 48) { return partOf (x, hz (key) * n); };
    auto x = tone ({ { "spectrum1", saw } });
    for (int n = 2; n < 20; n += 3) check (std::abs (part (x, n) * n / part (x, 1) - 1.0) < 0.03, "partial " + juce::String (n) + " of a saw");
    check (part (x, 60) < 0.0002, "as many as are asked for, and no more");
    x = tone ({ { "spectrum1", saw }, { "spectrum2", square }, { "morph", 1.0f / 3 } });
    check (part (x, 2) < 0.002 * part (x, 1) && part (x, 3) > 0.3 * part (x, 1), "morphed to the second, a square");
    x = tone ({ { "spectrum1", drawn }, { "bar1", 0.5f }, { "bar2", 0 }, { "bar3", 0 }, { "bar4", 0 }, { "bar5", 1 }, { "bar6", 0 } });
    check (std::abs (part (x, 5) / part (x, 1) - 2.0) < 0.05 && part (x, 2) < 0.001, "as it is drawn");
    x = tone ({ { "spectrum1", saw }, { "shift", 50 } });
    check (partOf (x, 2 * hz (48) + 50) > 20 * part (x, 2), "shifted, by so many hertz");
    x = tone ({ { "spectrum1", saw }, { "cut", 1000 }, { "slope", 24 } }); const auto y = tone ({ { "spectrum1", saw } });
    const auto falls = [&] (int n) { return juce::Decibels::gainToDecibels (part (x, n) / part (y, n)); };
    check (std::abs (falls (4)) < 0.5 && std::abs (falls (31) + 24.0 * std::log2 (31 * hz (48) / 1000.0)) < 1.5, "the filter falls by as much as it says: " + juce::String (falls (31), 1));
    x = tone ({ { "spectrum1", saw } }, 108);
    check (partOf (x, 48000 - hz (108) * 6, 0.3) < 1.0e-4 && partOf (x, 1000, 0.3) < 1.0e-4, "high notes don't fold back");
    // The envelope of many points goes round while the key is held
    q.m.apply ({ { "time1", 200 }, { "level1", 1 }, { "time2", 200 }, { "level2", 0 }, { "last", 1 }, { "loop", 1 }, { "longTo7", 100 }, { "attack", 1 }, { "sustain", 1 }, { "spectrum1", sine } });
    x = play (q.c, { { 0.0, on (60) } }, 3.0)[0];
    int turns = 0; bool isLoud = false; const auto top = rmsOf (x, 0.15, 0.25);
    for (double t = 0.05; t < 2.9; t += 0.01) { const auto r = rmsOf (x, t, t + 0.01); if (! isLoud && r > 0.7 * top) { isLoud = true; ++turns; } else if (isLoud && r < 0.3 * top) isLoud = false; }
    check (turns >= 6 && turns <= 16, "the envelope goes round: " + juce::String (turns) + " times in three seconds");
}

EK_TEST ("hybrid poly")
{
    Ready q ("hybrid", library, 100);
    const Module::Settings plain { { "wave1", 0 }, { "level1", 1 }, { "level2", 0 }, { "level3", 0 }, { "cutoff", 20000 }, { "resonance", 0 }, { "sweepBy", 0 }, { "touchCut", 0 }, { "track", 0 }, { "drive", 0 }, { "drift", 0 }, { "spread", 0 }, { "loudA", 1 }, { "loudS", 1 } };
    const auto tone = [&] (Module::Settings s, int key = 60, double total = 1.0) { auto all = plain; for (const auto& x : s) { auto i = std::find_if (all.begin(), all.end(), [&] (const auto& y) { return juce::String (y.first) == x.first; }); if (i != all.end()) i->second = x.second; else all.push_back (x); } q.m.apply (all); return play (q.c, { { 0.0, on (key) } }, total)[0]; };
    const auto c4 = hz (60);
    auto x = tone ({});
    check (std::abs (finePitchOf (x, c4, 48000) / c4 - 1.0) < 0.001 && partOf (x, 2 * c4) < 0.02 * partOf (x, c4), "a plain sine, in tune");
    // Each oscillator bends the next, all the way round
    for (int i = 0; i < 3; ++i)
    {
        const auto next = (i + 1) % 3;
        const juce::String level ("level" + juce::String (next + 1)), semi ("semi" + juce::String (i + 1)), fm ("fm" + juce::String (i + 1)), wave ("wave" + juce::String (next + 1)), mine ("wave" + juce::String (i + 1));
        const auto side = hz (67) - c4;
        Module::Settings s { { "level1", 0 }, { level.toRawUTF8(), 1 }, { "fine2", 0 }, { "fine3", 0 }, { semi.toRawUTF8(), 7 }, { wave.toRawUTF8(), 0 }, { mine.toRawUTF8(), 0 } };
        if (next == 0) s.erase (s.begin());
        const auto still = partOf (tone (s), c4 + hz (67));
        s.push_back ({ fm.toRawUTF8(), 0.6f });
        const auto bent = tone (s);
        check (still < 0.003 && partOf (bent, c4 + hz (67)) > 0.03 && partOf (bent, std::abs (side)) > 0.03, "oscillator " + juce::String (i + 1) + " bends the next");
    }
    x = tone ({ { "wave2", 0 }, { "semi2", 7 }, { "fine2", 0 }, { "level1", 0 }, { "ring", 1 } });
    check (partOf (x, hz (67) + c4) > 5 * partOf (x, c4) && partOf (x, hz (67) - c4) > 5 * partOf (x, c4), "ring: sum and difference, and not the two");
    x = tone ({ { "wave1", 2 }, { "sync1", 0.5f } });
    check (std::abs (finePitchOf (x, c4, 48000) / c4 - 1.0) < 0.002, "synced, it keeps its pitch");
    // The filters
    const auto falls = [&] (float type, double at) { return juce::Decibels::gainToDecibels (partOf (tone ({ { "wave1", 2 }, { "cutoff", 1000 }, { "type", type } }), at) / partOf (tone ({ { "wave1", 2 } }), at)); };
    const auto f24 = falls (0, c4 * 15), f12 = falls (1, c4 * 15), h24 = falls (4, c4);
    check (std::abs (f24 + 47.0) < 3.5 && std::abs (f12 + 23.7) < 2.5 && h24 < -34.0, "24 and 12 dB for each octave: " + juce::String (f24, 1) + ", " + juce::String (f12, 1) + ", " + juce::String (h24, 1));
    const auto bands = tone ({ { "wave1", 2 }, { "type", 8 }, { "cutoff", (float) (c4 * 6) }, { "apart", 24 }, { "resonance", 0.8f } }), together = tone ({ { "wave1", 2 }, { "type", 8 }, { "cutoff", (float) (c4 * 6) }, { "apart", 0 }, { "resonance", 0.8f } });
    check (partOf (bands, c4 * 3) > 1.8 * partOf (bands, c4 * 6) && partOf (together, c4 * 6) > 2.5 * partOf (together, c4 * 3), "two bands, moved apart");
    // Routes: two sources multiplied, and the buttons
    const Module::Settings route { { "wave1", 2 }, { "cutoff", 400 }, { "from1", 14 }, { "times1", 11 }, { "to1", 20 }, { "by1", 60 }, { "animateTime", 1 } }; // Animate 1 times velocity, to the cutoff
    auto pressed = route; pressed.push_back ({ "animate1", 1 });
    const auto shut = partOf (tone (route), c4 * 10), open = partOf (tone (pressed), c4 * 10);
    check (open > 8 * shut, "a route that a button opens: " + juce::String (open / shut, 1) + " times");
    x = tone ({ { "wave1", 2 } }, 108);
    check (partOf (x, 48000 - 6 * hz (108)) < 0.002 && partOf (x, 1000) < 0.002, "high notes hardly fold back");
}

EK_TEST ("block synth")
{
    Ready q ("blocks", library, 100);
    enum { nothing, sine, saw, pulse, morph, sync, bent, noise, low6, low12, low24, high12, band, notch, bell, phaser, drive, shaper, wrap, stairs, rectify, mix, ring, gain, higher, howMany };
    const auto c4 = hz (60);
    const auto at = [] (int semitones) { return ((float) semitones + 36.0f) / 72.0f; };
    const auto cut = [] (double f) { return (float) (std::log (f / 20.0) / std::log (1000.0)); };
    struct Slot { int kind; float main, second; };
    const auto tone = [&] (int wiring, std::vector<Slot> slots, Module::Settings more = {}, double total = 1.0)
    {
        std::list<juce::String> names; // settings only point to them
        Module::Settings s { { "wiring1", (float) wiring }, { "follow1", 0 }, { "drift", 0 }, { "spread", 0 }, { "attack1", 1 }, { "sustain1", 1 }, { "by12", 0 } };
        for (size_t i = 0; i < 5; ++i)
        {
            const auto b = i < slots.size() ? slots[i] : Slot { nothing, 0.5f, 0.5f };
            const auto n = juce::String (11 + (int) i);
            for (const auto& [name, v] : { std::pair<const char*, float> { "kind", (float) b.kind }, { "main", b.main }, { "second", b.second } }) { names.push_back (name + n); s.push_back ({ names.back().toRawUTF8(), v }); }
        }
        s.insert (s.end(), more.begin(), more.end());
        q.m.apply (s);
        return play (q.c, { { 0.0, on (60) } }, total)[0];
    };
    auto x = tone (0, { { sine, 0.8f, 0.5f } });
    check (std::abs (finePitchOf (x, c4, 48000) / c4 - 1.0) < 0.001 && partOf (x, 2 * c4) < 0.003 * partOf (x, c4), "a plain sine, in tune");
    // In a row, a second wave is added; where two meet, they can ring
    x = tone (0, { { sine, 0.8f, 0.5f }, { sine, 0.8f, at (7) } });
    check (std::abs (partOf (x, hz (67)) / partOf (x, c4) - 1.0) < 0.05, "a wave is added to what comes in");
    x = tone (1, { { sine, 0.9f, 0.5f }, { sine, 0.9f, at (7) }, { ring, 1, 0.5f } });
    check (partOf (x, c4 + hz (67)) > 20 * partOf (x, c4) && partOf (x, hz (67) - c4) > 20 * partOf (x, c4), "two that meet and ring: sum and difference, and not the two");
    const auto dry = tone (0, { { saw, 0.8f, 0.5f } }), wet = tone (0, { { saw, 0.8f, 0.5f }, { low24, cut (1000), 0 } }), high = tone (0, { { saw, 0.8f, 0.5f }, { high12, cut (2000), 0 } });
    const auto falls = juce::Decibels::gainToDecibels (partOf (wet, c4 * 15) / partOf (dry, c4 * 15)), below = juce::Decibels::gainToDecibels (partOf (high, c4) / partOf (dry, c4));
    check (std::abs (falls + 49.0) < 3.5 && std::abs (below + 35.0) < 3.5, "the filters fall as they say: " + juce::String (falls, 1) + ", " + juce::String (below, 1));
    // One layer through the next
    const Module::Settings second { { "level2", 0.8f }, { "wiring2", 0 }, { "kind21", low24 }, { "main21", cut (500) }, { "second21", 0 }, { "follow2", 0 }, { "touch2", 0 }, { "attack2", 1 }, { "sustain2", 1 } };
    auto through = second; through.push_back ({ "goes1", 1 });
    const auto beside = tone (0, { { saw, 0.8f, 0.5f } }, second), into = tone (0, { { saw, 0.8f, 0.5f } }, through);
    check (partOf (into, c4 * 10) / partOf (into, c4) < 0.02 * partOf (beside, c4 * 10) / partOf (beside, c4), "a layer goes through the filter of the next");
    // Two controls joined: one, caught as the other rises, holds still in between
    x = tone (0, { { sine, 0.8f, 0.5f } }, { { "pitchFrom1", 12 }, { "pitchBy1", 12 }, { "sumA1", 5 }, { "sumB1", 6 }, { "sum1", 6 }, { "rate1", 0.37f }, { "slow2", 4 }, { "rate2", 2 }, { "wheelVibrato", 0 } }, 2.0);
    std::vector<double> pitches; for (const auto t : { 0.1, 0.25, 0.6, 0.75, 1.1, 1.25 }) { std::vector<float> y (x.begin() + (int) (t * 48000), x.begin() + (int) ((t + 0.2) * 48000)); double best = 0, f = 0; for (auto h = 0.45 * c4; h < 2.2 * c4; h *= 1.004) if (const auto p = partOf (y, h, 0.0, 48000.0, 8192); p > best) { best = p; f = h; } pitches.push_back (f); }
    check (std::abs (pitches[2] / pitches[3] - 1) < 0.006 && std::abs (pitches[4] / pitches[5] - 1) < 0.006 && std::abs (pitches[2] / pitches[4] - 1) > 0.03, "caught as the other rises, and held: " + juce::String (pitches[2], 0) + ", " + juce::String (pitches[3], 0) + ", " + juce::String (pitches[4], 0) + ", " + juce::String (pitches[5], 0));
    // Whatever is in the blocks, and however they are wired: heard, and not too loud
    for (int kind = 0; kind < howMany; ++kind)
        for (int wiring = kind % 3; wiring < 12; wiring += 3)
        {
            x = tone (wiring, { { saw, 0.8f, 0.5f }, { pulse, 0.5f, 0.5f }, { kind, 0.5f, 0.5f }, { kind, 0.7f, 0.6f }, { mix, 0.5f, 0.5f } }, {}, 0.5);
            const auto r = rmsOf (x, 0.1, 0.45);
            check (std::isfinite (r) && r > 0.005 && r < 1.0, "block " + juce::String (kind) + " in wiring " + juce::String (wiring) + ": " + juce::String (r, 3));
        }
}

EK_GROUP ("modelled brass", "modelled woodwinds", "modelled strings")
{
    const Module::Settings still { { "vibrato", 0 }, { "human", 0 }, { "scoop", 0 }, { "tongue", 0 }, { "noise", -24 } };
    const auto with = [&] (Module::Settings more) { auto s = still; s.insert (s.end(), more.begin(), more.end()); return s; };
    const auto dB = [] (double a, double b) { return juce::Decibels::gainToDecibels (a / (b + 1e-12), -200.0); };
    const auto part = [&] (const std::vector<float>& x, int key, int n, double from = 0.6) { return partOf (x, hz (key) * n, from); };
    const auto high = [&] (const std::vector<float>& x, int key, double from) { double s = 0; for (int n = 5; n < 14; ++n) s += part (x, key, n, from); return s / (part (x, key, 1, from) + part (x, key, 2, from)); };
    // What is asked of all three: in tune, and the breath or bow goes on shaping a note that is held
    const auto held = [&] (Ready& q, std::initializer_list<std::array<int, 3>> ranges)
    {
        for (int which = 0; const auto& range : ranges)
        {
            q.m.apply (with ({ { "instrument", (float) which } }));
            for (int key : range)
            {
                const auto x = play (q.c, { { 0.0, on (key) } }, 1.3)[0];
                // By its first four partials, as the lowest notes hardly have a first
                double best = 0, at = 0;
                for (double c = -30; c <= 30; c += 2) { double s = 0; for (int n = 1; n < 5; ++n) s += partOf (x, hz (key + c / 100) * n, 0.4, 48000, 32768); if (s > best) { best = s; at = c; } }
                check (std::abs (at) <= 6 && best > 0.01, q.m.param ("instrument").text() + " is in tune at " + juce::String (key) + ": " + juce::String (at) + " cents");
            }
            ++which;
        }
        q.m.apply (with ({}));
        auto x = play (q.c, { { 0.0, on (60, 0.25f) }, { 1.0, M::channelPressureChange (1, 127) } }, 2.2)[0];
        check (rmsOf (x, 1.6, 2.0) > 3.0 * rmsOf (x, 0.6, 0.95) && high (x, 60, 1.6) > 1.2 * high (x, 60, 0.6), "pressing a held key makes it louder and brighter: " + juce::String (rmsOf (x, 1.6, 2.0) / rmsOf (x, 0.6, 0.95), 2) + ", " + juce::String (high (x, 60, 1.6) / high (x, 60, 0.6), 2));
        q.m.apply (with ({ { "from", 3 }, { "solo", 1 } }));
        x = play (q.c, { { 0.0, M::controllerEvent (1, 2, 0) }, { 0.01, on (60) }, { 0.7, M::controllerEvent (1, 2, 110) }, { 1.4, M::controllerEvent (1, 2, 0) } }, 2.2)[0];
        check (rmsOf (x, 0.3, 0.6) < 1e-4 && rmsOf (x, 1.0, 1.3) > 0.02 && rmsOf (x, 1.8, 2.1) < 1e-3, "a breath controller starts and stops it");
        x = play (q.c, { { 0.01, on (60) } }, 1.0)[0];
        check (rmsOf (x, 0.5, 0.9) > 0.01, "and without one it plays by touch");
        // One note into the next without a gap, and back again
        q.m.apply (with ({ { "solo", 1 }, { "from", 0 } }));
        x = play (q.c, { { 0.0, on (60) }, { 0.8, on (67) }, { 1.6, off (67) }, { 2.4, off (60) } }, 3.4)[0];
        double least = 1; for (double t = 0.5; t < 2.3; t += 0.02) least = juce::jmin (least, rmsOf (x, t, t + 0.02));
        check (least > 0.25 * rmsOf (x, 0.4, 0.7), "slurred notes have no gap: " + juce::String (least, 4));
        check (part (x, 67, 1, 1.2) > 8 * part (x, 60, 1, 1.2) && part (x, 60, 1, 2.0) > 8 * part (x, 67, 1, 2.0), "to the second note, and back to the first");
        check (rmsOf (x, 3.2, 3.4) < 2e-3, "then it stops");
        q.m.apply (with ({ { "players", 8 }, { "spread", 1 } }));
        const auto many = play (q.c, { { 0.0, on (60) } }, 2.0);
        double apart = 0, all = 0; for (size_t i = 48000; i < 90000; ++i) { apart += std::pow (many[0][i] - many[1][i], 2); all += std::pow (many[0][i], 2); }
        check (apart > 0.05 * all, "eight players are spread out");
        const auto from = juce::Time::getMillisecondCounterHiRes();
        render (q.c, 3.0, 3.0, 48000, 256, { 36, 43, 48, 52, 55, 60, 64, 67, 71, 72 });
        std::cout << "ten keys of eight players: " << (juce::Time::getMillisecondCounterHiRes() - from) / 30.0 << "% of one core" << std::endl;
    };

    if (section ("modelled brass"))
    {
        Ready q ("brass", library, 30);
        held (q, { { 55, 67, 80 }, { 53, 65, 77 }, { 41, 55, 70 }, { 40, 52, 66 }, { 34, 46, 60 }, { 38, 50, 63 }, { 30, 42, 55 } });
        // Measured on a real trumpet at the F below middle C's octave: softly its sixth is 22 dB below the first, loudly level with it
        q.m.apply (with ({ { "from", 0 }, { "touch", 1 } }));
        const auto soft = play (q.c, { { 0.0, on (57, 0.05f) } }, 1.2)[0], hard = play (q.c, { { 0.0, on (57, 1.0f) } }, 1.2)[0];
        check (dB (part (hard, 57, 6), part (hard, 57, 1)) > dB (part (soft, 57, 6), part (soft, 57, 1)) + 12, "blown hard, its edge comes out: " + juce::String (dB (part (soft, 57, 6), part (soft, 57, 1)), 1) + ", " + juce::String (dB (part (hard, 57, 6), part (hard, 57, 1)), 1));
        const auto bell = play (q.c, { { 0.0, on (63, 0.7f) } }, 1.2)[0];
        q.m.apply (with ({ { "from", 0 }, { "touch", 1 }, { "mute", 2 } }));
        const auto muted = play (q.c, { { 0.0, on (63, 0.7f) } }, 1.2)[0];
        const auto nasal = [&] (const std::vector<float>& x) { return dB (part (x, 63, 8) + part (x, 63, 9), part (x, 63, 2) + part (x, 63, 3)); };
        check (nasal (muted) > nasal (bell) + 8, "a harmon mute takes the middle and leaves the top: " + juce::String (nasal (bell), 1) + ", " + juce::String (nasal (muted), 1));
        q.m.apply (with ({ { "end", 1 }, { "fallTime", 800 } }));
        const auto x = play (q.c, { { 0.0, on (72) }, { 1.0, off (72) } }, 2.2)[0];
        const auto pitchFrom = [&x] (double from) { return pitchOf (std::vector<float> (x.begin() + (long) (from * 48000), x.begin() + (long) ((from + 0.3) * 48000)), 48000); };
        const auto before = pitchFrom (0.5), falling = pitchFrom (1.3);
        check (std::abs (before / hz (72) - 1.0) < 0.02 && falling < hz (71) && falling > hz (48) && rmsOf (x, 1.4, 1.6) > 1e-3 && rmsOf (x, 2.0, 2.2) < 1e-3,
               "it falls off when let go: " + juce::String (before, 1) + " Hz, then " + juce::String (falling, 1) + ", rms " + juce::String (rmsOf (x, 1.4, 1.6), 4));
    }
    if (section ("modelled woodwinds"))
    {
        Ready q ("winds", library, 30);
        held (q, { { 60, 74, 90 }, { 74, 86, 98 }, { 55, 67, 82 }, { 67, 79, 91 }, { 55, 69, 81 }, { 50, 67, 86 }, { 38, 55, 72 }, { 58, 70, 86 }, { 52, 64, 78 }, { 34, 50, 67 }, { 56, 70, 84 }, { 49, 63, 80 }, { 44, 58, 75 }, { 36, 52, 68 } });
        // A clarinet is shut at one end: low down its even partials are nearly missing, and it overblows to the twelfth
        q.m.apply (with ({ { "instrument", 5 } }));
        auto x = play (q.c, { { 0.0, on (53) } }, 1.2)[0];
        check (dB (part (x, 53, 2), part (x, 53, 3)) < -15, "a low clarinet has hardly any second: " + juce::String (dB (part (x, 53, 2), part (x, 53, 3)), 1));
        q.m.apply (with ({ { "instrument", 5 }, { "over", 1 } }));
        x = play (q.c, { { 0.0, on (53, 1.0f) } }, 1.2)[0];
        check (part (x, 53, 3) > 5 * part (x, 53, 1), "and jumps to its third when overblown");
        q.m.apply (with ({ { "over", 1 } }));
        x = play (q.c, { { 0.0, on (64, 1.0f) } }, 1.2)[0];
        check (part (x, 64, 2) > 5 * part (x, 64, 1), "a flute to its second");
        q.m.apply (with ({ { "noise", 18 } }));
        const auto airy = play (q.c, { { 0.0, on (72) } }, 1.2)[0];
        q.m.apply (with ({}));
        const auto clean = play (q.c, { { 0.0, on (72) } }, 1.2)[0];
        const auto between = [&] (const std::vector<float>& y) { double s = 0; for (double k : { 1.5, 2.5, 3.5, 4.5 }) s += partOf (y, hz (72) * k, 0.6); return s; };
        check (between (airy) > 10 * between (clean), "air is heard between its partials");
    }
    if (section ("modelled strings"))
    {
        Ready q ("bowed", library, 30);
        held (q, { { 55, 72, 91 }, { 48, 65, 81 }, { 36, 55, 74 }, { 28, 43, 58 } });
        // A violin's body is too small for its lowest string: measured, the second is far above the first
        q.m.apply (with ({}));
        const auto open = play (q.c, { { 0.0, on (55) } }, 1.2)[0];
        check (part (open, 55, 2) > 1.5 * part (open, 55, 1), "a violin's lowest note hardly has a fundamental: " + juce::String (dB (part (open, 55, 1), part (open, 55, 2)), 1));
        q.m.apply (with ({ { "mute", 1 } }));
        const auto muted = play (q.c, { { 0.0, on (55) } }, 1.2)[0];
        check (dB (part (muted, 55, 14), part (muted, 55, 2)) < dB (part (open, 55, 14), part (open, 55, 2)) - 6, "a mute takes the top");
        q.m.apply (with ({ { "place", 1 } }));
        const auto bridge = play (q.c, { { 0.0, on (55) } }, 1.2)[0];
        q.m.apply (with ({ { "place", 0 } }));
        const auto board = play (q.c, { { 0.0, on (55) } }, 1.2)[0];
        check (high (bridge, 55, 0.6) > 1.5 * high (board, 55, 0.6), "near the bridge it is brighter than over the fingerboard");
        q.m.apply (with ({ { "stroke", 3 } }));
        auto x = play (q.c, { { 0.0, on (60) } }, 3.0)[0];
        check (rmsOf (x, 0.02, 0.15) > 0.02 && rmsOf (x, 2.5, 3.0) < 0.02 * rmsOf (x, 0.02, 0.15), "a plucked string dies away with its key still down");
        q.m.apply (with ({ { "stroke", 2 }, { "speed", 8 } }));
        x = play (q.c, { { 0.0, on (60) } }, 2.0)[0];
        double least = 1, most = 0; for (double t = 0.8; t < 1.8; t += 0.015) { const auto r = rmsOf (x, t, t + 0.015); least = juce::jmin (least, r); most = juce::jmax (most, r); }
        check (least < 0.4 * most, "tremolo is heard as strokes");
    }
}
