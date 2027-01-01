// The synths after old sound chips that came with 1.0.1, the cartridge page of the 8-bit console, the tracker's sampler and the SoundFont player.

#include "Tests.h"
#include "core/SavedFormat.h"
#include "core/Silence.h"
#include "instruments/ChipParts.h"
#include "instruments/SoundFont.h"
#include "ui/Graphs.h"

namespace
{
using M = juce::MidiMessage;
M on (int key, float v = 0.8f) { return M::noteOn (1, key, v); }
M off (int key) { return M::noteOff (1, key); }
double cents (double a, double b) { return 1200.0 * std::log2 (a / b); }

/** One key, with nothing on it that isn't asked for. */
std::vector<float> tone (Ready& q, Module::Settings s, int key = 60, double total = 0.8)
{
    Module::Settings all;
    for (const auto& x : Module::Settings { { "sustain", 1 }, { "attack", 1 }, { "vibrato", 0 }, { "ornament", 0 }, { "touch", 0 } })
        if (std::any_of (q.m.params().begin(), q.m.params().end(), [&] (const Param* p) { return p->spec.id == x.first; })) all.push_back (x);
    for (const auto& x : s)
    {
        const auto i = std::find_if (all.begin(), all.end(), [&] (const auto& y) { return juce::String (y.first) == x.first; });
        if (i != all.end()) i->second = x.second; else all.push_back (x);
    }
    q.m.apply (all);
    return play (q.c, { { 0.0, on (key) } }, total)[0];
}
double part (const std::vector<float>& x, int key, double n) { return partOf (x, hz (key) * n, 0.2, 48000, 16384); }
void inTuneAt (Ready& q, const Module::Settings& s, const juce::String& what, double most = 6.0)
{
    for (int key : { 48, 60, 77 })
    {
        const auto x = tone (q, s, key);
        const auto found = finePitchOf (x, hz (key), 48000);
        check (part (x, key, 1) > 0.01 && std::abs (cents (found, hz (key))) < most, what + " is in tune at " + juce::String (key) + ": " + juce::String (cents (found, hz (key)), 1) + " cents, " + juce::String (part (x, key, 1), 3));
    }
}
bool isNoisy (const std::vector<float>& x) { return rmsOf (x, 0.05, 0.4) > 0.01 && partOf (x, 440, 0.1, 48000, 16384) < 0.5 * rmsOf (x, 0.05, 0.4); }
} // namespace

EK_TEST ("pocket console")
{
    Ready q ("pocket", library, 45);
    const Module::Settings pulse { { "level1", 0.8f }, { "duty1", 2 } };
    inTuneAt (q, pulse, "a pulse");
    auto x = tone (q, pulse);
    check (part (x, 60, 2) < 0.03 * part (x, 60, 1) && std::abs (part (x, 60, 3) / part (x, 60, 1) - 1.0 / 3.0) < 0.05, "half as wide as it can be, it is a square");
    x = tone (q, { { "level1", 0.8f }, { "duty1", 1 } });
    check (part (x, 60, 4) < 0.05 * part (x, 60, 1) && part (x, 60, 2) > 0.5 * part (x, 60, 1), "a quarter wide it lacks the fourth");
    // The wave: a ready-made one, and the player's own
    const auto wave = [&] (Module::Settings more) { Module::Settings s { { "level1", 0 }, { "wave", 0.9f }, { "waveTune", 0 } }; s.insert (s.end(), more.begin(), more.end()); return s; };
    inTuneAt (q, wave ({ { "waveKind", 0 } }), "the wave");
    x = tone (q, wave ({ { "waveKind", 0 } }));
    check (part (x, 60, 3) < 0.06 * part (x, 60, 1), "a sine, as near as sixteen heights get");
    auto own = wave ({ { "waveKind", (float) chip::waves().size() } });
    static const char* const steps[] { "step1", "step2", "step3", "step4", "step5", "step6", "step7", "step8", "step9", "step10", "step11", "step12", "step13", "step14", "step15", "step16",
                                       "step17", "step18", "step19", "step20", "step21", "step22", "step23", "step24", "step25", "step26", "step27", "step28", "step29", "step30", "step31", "step32" };
    for (int i = 0; i < 32; ++i) own.push_back ({ steps[i], i % 16 < 8 ? 15.0f : 0.0f });
    x = tone (q, own);
    check (part (x, 60, 2) > 20.0 * part (x, 60, 1) && part (x, 60, 2) > 0.05, "a wave that was drawn, twice round, is an octave up");
    check (isNoisy (tone (q, { { "level1", 0 }, { "noise", 0.9f }, { "noiseDecay", 3000 } })), "its noise");
    // Each on one side only
    auto left = pulse; left.push_back ({ "side1", 0 }); left.push_back ({ "sustain", 1 });
    q.m.apply (left);
    const auto both = play (q.c, { { 0.0, on (60) } }, 0.5);
    check (rmsOf (both[0], 0.1, 0.4) > 0.02 && rmsOf (both[1], 0.1, 0.4) < 0.001, "a pulse on the left alone");
}

EK_TEST ("16-bit computer")
{
    Ready q ("computer16", library, 45);
    inTuneAt (q, { { "level1", 0.8f } }, "a square");
    auto x = tone (q, { { "level1", 0.8f } });
    check (part (x, 60, 2) < 0.03 * part (x, 60, 1) && std::abs (part (x, 60, 3) / part (x, 60, 1) - 1.0 / 3.0) < 0.05, "it is a square");
    inTuneAt (q, { { "level1", 0 }, { "buzz", 0.9f }, { "buzzTune", 0 } }, "the buzz");
    x = tone (q, { { "level1", 0 }, { "buzz", 0.9f }, { "buzzTune", 0 } });
    check (part (x, 60, 2) > 0.3 * part (x, 60, 1), "the volume, falling over and over, is a saw");
    // Two squares, the timer's a little out of tune with the other, move slowly against each other
    x = tone (q, { { "level1", 0.8f }, { "timer", 1 }, { "timerFine", 20 } }, 60, 3.0);
    double least = 1, most = 0; for (double t = 0.3; t < 2.8; t += 0.04) { const auto r = rmsOf (x, t, t + 0.04); least = juce::jmin (least, r); most = juce::jmax (most, r); }
    check (least < 0.75 * most, "the timer cuts the square: " + juce::String (least / most, 2));
    check (isNoisy (tone (q, { { "level1", 0 }, { "noise", 0.9f }, { "noiseDecay", 3000 } })), "its noise");
}

EK_TEST ("early console")
{
    Ready q ("early", library, 45);
    enum { pure, noise = 9 };
    for (int model : { 0, 1 }) inTuneAt (q, { { "model", (float) model }, { "level1", 0.8f }, { "tone1", pure } }, "chip " + juce::String (model) + " as an instrument");
    // Its own pitches are few: two keys next to each other, high up, can be the same one, and hardly any is right
    double worst = 0;
    for (int key : { 71, 83, 94, 99, 101, 103 })
    {
        const auto x = tone (q, { { "level1", 0.8f }, { "tone1", pure }, { "ownPitches", 1 } }, key);
        double best = 0, at = 0; for (double c = -500; c <= 500; c += 5) if (const auto p = partOf (x, hz (key) * std::exp2 (c / 1200), 0.2, 48000, 8192); p > best) { best = p; at = c; }
        worst = juce::jmax (worst, std::abs (at));
    }
    check (worst > 20.0, "with the chip's own pitches it is out of tune, by up to " + juce::String (worst, 0) + " cents");
    check (isNoisy (tone (q, { { "level1", 0.8f }, { "tone1", noise } })), "its noise");
}

EK_TEST ("small waves")
{
    Ready q ("smallwaves", library, 45);
    for (int model : { 0, 1, 2 })
    {
        inTuneAt (q, { { "model", (float) model }, { "wave1", 0 }, { "level1", 0.8f } }, "chip " + juce::String (model));
        const auto x = tone (q, { { "model", (float) model }, { "wave1", 0 }, { "level1", 0.8f } });
        check (part (x, 60, 3) < 0.07 * part (x, 60, 1), "its sine is nearly one");
    }
    const auto plain = tone (q, { { "wave1", 0 }, { "wave2", 0 }, { "level1", 0.8f } }), bent = tone (q, { { "wave1", 0 }, { "wave2", 0 }, { "level1", 0.8f }, { "fine2", 0 }, { "bends", 0.6f } });
    double was = 0, is = 0; for (int n = 2; n < 9; ++n) { was += part (plain, 60, n); is += part (bent, 60, n); }
    check (is > 3.0 * was, "one wave bends the other, which makes it brighter");
    check (isNoisy (tone (q, { { "level1", 0 }, { "noise", 0.9f }, { "noiseDecay", 3000 } })), "its noise");
}

EK_TEST ("sound card")
{
    Ready q ("soundcard", library, 45);
    const Module::Settings pair { { "arrangement", 0 }, { "feedback", 0 }, { "level1", 0 }, { "level2", 0.9f }, { "sustain2", 1 }, { "sustain1", 1 }, { "coarse", 0 }, { "touchBright", 0 } };
    const auto with = [&] (Module::Settings more) { auto s = pair; for (const auto& x : more) { for (auto& y : s) if (juce::String (y.first) == x.first) y.second = x.second; s.push_back (x); } return s; };
    inTuneAt (q, pair, "one operator");
    auto x = tone (q, pair);
    check (part (x, 60, 2) < 0.02 * part (x, 60, 1) && part (x, 60, 3) < 0.02 * part (x, 60, 1), "a sine by itself");
    const auto bent = tone (q, with ({ { "level1", 0.8f } }));
    check (part (bent, 60, 2) + part (bent, 60, 3) > 0.2 * part (bent, 60, 1), "bent by the other, it has overtones");
    x = tone (q, with ({ { "wave2", 1 } }));
    check (part (x, 60, 2) > 0.2 * part (x, 60, 1), "half a sine has the second");
    // Two notes of its scale of ratios, and all four operators heard
    x = tone (q, with ({ { "ratio2", 2 } }));
    check (part (x, 60, 2) > 20.0 * part (x, 60, 1), "twice the pitch");
    // Levels fall evenly in decibels
    q.m.apply (with ({ { "sustain2", 0 }, { "decay2", 1500 }, { "touch", 0 }, { "keyScale", 0 } }));
    x = play (q.c, { { 0.0, on (60) } }, 1.2)[0];
    const auto dB = [&] (double t) { return juce::Decibels::gainToDecibels (rmsOf (x, t, t + 0.05)); };
    const auto first = dB (0.1) - dB (0.4), second = dB (0.4) - dB (0.7);
    check (first > 2.0 && std::abs (first - second) < 0.25 * first, "it dies away evenly in decibels: " + juce::String (first, 1) + ", then " + juce::String (second, 1));
}

EK_TEST ("cartridges of the 8-bit console")
{
    Chain c; effectsOff (c);
    auto& m = *c.instrumentWithId ("console8");
    c.use (m);
    const auto with = [&] (Module::Settings s, int key = 60)
    {
        Module::Settings all { { "level1", 0 }, { "level2", 0 }, { "triangle", 0 }, { "sustain", 1 }, { "touch", 0 }, { "vibrato", 0 } };
        all.insert (all.end(), s.begin(), s.end());
        m.apply (all);
        return play (c, { { 0.0, on (key) } }, 0.8)[0];
    };
    check (rmsOf (with ({}), 0.1, 0.6) < 0.001, "all of them are silent unless they are asked for");
    for (const auto& [id, name] : { std::pair { "pulse3", "the third pulse" }, { "pulse4", "the fourth" }, { "saw", "the saw" }, { "disk", "the disk drive's wave" }, { "short", "the short wave" } })
        for (int key : { 48, 65 })
        {
            const auto x = with ({ { id, 0.9f }, { "diskWave", 0 }, { "shortWave", 0 } }, key);
            const auto found = finePitchOf (x, hz (key), 48000);
            check (part (x, key, 1) > 0.02 && std::abs (cents (found, hz (key))) < 8.0, juce::String (name) + " is in tune at " + juce::String (key) + ": " + juce::String (cents (found, hz (key)), 1));
        }
    const auto still = with ({ { "disk", 0.9f }, { "diskWave", 0 } }), bent = with ({ { "disk", 0.9f }, { "diskWave", 0 }, { "diskBend", 0.8f }, { "diskBendRate", 130 } });
    check (part (bent, 60, 1) < 0.8 * part (still, 60, 1), "the disk drive's wave is bent by another");

    // A song without them opens in 1.0; one with them is refused by it, as it would lose them
    m.apply ({});
    check (saved::neededFor (*m.saveState()) == 1, "without a cartridge it is saved as before");
    m.apply ({ { "saw", 0.5f } });
    check (saved::neededFor (*m.saveState()) == 2, "with one it needs the newer format");
}

EK_TEST ("tracker sampler")
{
    Ready q ("tracker", library, 30);
    // A recording of the player's own: a note a little flat of an A, which then falls silent
    const auto rate = 44100.0, was = 435.0;
    juce::AudioBuffer<float> b (1, 44100);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto t = i / rate;
        b.setSample (0, i, 0.4f * (float) ((std::sin (juce::MathConstants<double>::twoPi * was * t) + 0.5 * std::sin (juce::MathConstants<double>::twoPi * 2 * was * t))));
    }
    const auto f = temp.getChildFile ("flat a.wav");
    if (auto out = f.createOutputStream())
    {
        juce::WavAudioFormat wav; std::unique_ptr<juce::OutputStream> s (out.release());
        if (auto w = wav.createWriterFor (s, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (1).withBitsPerSample (16))) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    juce::String name;
    check (SampleStore::import (f, name, [] { return false; }).wasOk(), "a recording is copied");
    q.m.apply ({ { "source", 0 } });
    check (q.m.remedy() == Module::Remedy::chooseRecording && q.m.status().isNotEmpty(), "without one it says what to do");
    dynamic_cast<TakesRecording&> (q.m).setOwn (name);
    const auto note = q.m.param ("root").natural() + 0.01f * q.m.param ("rootFine").natural();
    check (std::abs (note - (69.0 + 12.0 * std::log2 (was / 440.0))) < 0.05, "it finds the note of it: " + juce::String (note, 2));
    // On every key it is in tune, longer than the recording is, with its loop going round
    for (int loop : { 1, 2 })
        for (int key : { 52, 69, 81 })
        {
            q.m.param ("loop").set ((float) loop / 2.0f);
            const auto x = play (q.c, { { 0.0, on (key) } }, 4.0)[0];
            const auto found = finePitchOf (x, hz (key), 48000, 2.8);
            check (rmsOf (x, 3.0, 3.9) > 0.3 * rmsOf (x, 0.1, 0.4) && std::abs (cents (found, hz (key))) < 12.0, "looped, it plays on and in tune at " + juce::String (key) + ": " + juce::String (cents (found, hz (key)), 1));
        }
    q.m.param ("loop").set (0.0f);
    auto x = play (q.c, { { 0.0, on (69) } }, 2.0)[0];
    check (rmsOf (x, 1.3, 1.9) < 0.001 && rmsOf (x, 0.1, 0.8) > 0.02, "once only, it ends where the recording does");
    // A slice of it is as long as it is, at its own pitch on every key
    q.m.param ("slices").set (0.5f);
    x = play (q.c, { { 0.0, on (62) } }, 0.6)[0];
    check (rmsOf (x, 0.02, 0.1) > 0.02 && rmsOf (x, 0.25, 0.55) < 0.002, "one of eight slices is an eighth of it");
    const auto xml = q.m.saveState();
    Chain other; auto& again = *other.instrumentWithId ("tracker");
    again.loadState (*xml);
    check (dynamic_cast<TakesRecording&> (again).own() == name && saved::neededFor (*xml) == 2, "a song remembers it");
    // Rough: with few bits it hisses, and stepping between its samples it is brighter
    q.m.param ("slices").set (0.0f);
    q.m.param ("loop").set (0.5f);
    const auto rest = [&] { const auto y = play (q.c, { { 0.0, on (69) } }, 0.8)[0]; const auto all = rmsOf (y, 0.2, 0.55); const auto a = partOf (y, 440, 0.2, 48000, 16384), bb = partOf (y, 880, 0.2, 48000, 16384); return std::sqrt (juce::jmax (0.0, all * all - 0.5 * (a * a + bb * bb))) / all; };
    const auto clean = rest();
    q.m.param ("bits").set (0.0f);
    const auto rough = rest();
    check (rough > 2.0 * clean + 0.02, "three bits are rough: " + juce::String (clean, 3) + ", " + juce::String (rough, 3));
}

//==============================================================================
namespace
{
/** Writes a SoundFont as the specification has them, with two instruments: a looped sine for the lower keys with a square one above it, and
    a short one that doesn't loop, in bank 1. */
juce::MemoryBlock makeFont()
{
    juce::MemoryOutputStream smpl;
    constexpr int size = 4410;
    for (int which = 0; which < 2; ++which)
    {
        for (int i = 0; i < size; ++i)
        {
            const auto turn = std::fmod (i / 100.0, 1.0); // 441 Hz
            smpl.writeShort ((short) (which == 0 ? 16000.0 * std::sin (juce::MathConstants<double>::twoPi * turn) : turn < 0.5 ? 12000 : -12000));
        }
        for (int i = 0; i < 46; ++i) smpl.writeShort (0);
    }
    const auto text = [] (juce::OutputStream& o, const char* s) { char c[20] {}; std::strncpy (c, s, 19); o.write (c, 20); };
    juce::MemoryOutputStream phdr, pbag, pmod, pgen, inst, ibag, imod, igen, shdr;
    const auto preset = [&] (const char* name, int program, int bank, int bag) { text (phdr, name); phdr.writeShort ((short) program); phdr.writeShort ((short) bank); phdr.writeShort ((short) bag); phdr.writeInt (0); phdr.writeInt (0); phdr.writeInt (0); };
    preset ("Low And High", 5, 0, 0); preset ("Short One", 3, 1, 1); preset ("EOP", 0, 0, 2);
    const auto gen = [] (juce::OutputStream& o, int what, int amount) { o.writeShort ((short) what); o.writeShort ((short) amount); };
    const auto bag = [] (juce::OutputStream& o, int g) { o.writeShort ((short) g); o.writeShort (0); };
    bag (pbag, 0); bag (pbag, 1); bag (pbag, 2);
    gen (pgen, SoundFont::instrumentAt, 0); gen (pgen, SoundFont::instrumentAt, 1); gen (pgen, 0, 0);
    for (int i = 0; i < 10; ++i) { pmod.writeByte (0); imod.writeByte (0); }
    text (inst, "Low And High"); inst.writeShort (0); text (inst, "Short One"); inst.writeShort (2); text (inst, "EOI"); inst.writeShort (3);
    const auto range = [&] (int low, int high) { gen (igen, SoundFont::keyRange, low | (high << 8)); };
    bag (ibag, 0); range (0, 71); gen (igen, SoundFont::sampleModes, 1); gen (igen, SoundFont::sampleAt, 0);
    bag (ibag, 3); range (72, 127); gen (igen, SoundFont::sampleModes, 1); gen (igen, SoundFont::sampleAt, 1);
    bag (ibag, 6); gen (igen, SoundFont::sampleAt, 0);
    bag (ibag, 7); gen (igen, 0, 0);
    const auto sample = [&] (const char* name, int from) { text (shdr, name); for (int x : { from, from + size, from + 1000, from + 4000, 44100 }) shdr.writeInt (x); shdr.writeByte (69); shdr.writeByte (0); shdr.writeShort (0); shdr.writeShort (1); };
    sample ("Sine", 0); sample ("Square", size + 46); text (shdr, "EOS"); for (int i = 0; i < 26; ++i) shdr.writeByte (0);

    const auto chunk = [] (juce::OutputStream& o, const char* id, const juce::MemoryBlock& data) { o.write (id, 4); o.writeInt ((int) data.getSize()); o << data; if (data.getSize() % 2 != 0) o.writeByte (0); };
    const auto list = [&] (juce::OutputStream& o, const char* kind, const std::vector<std::pair<const char*, juce::MemoryBlock>>& parts)
    {
        juce::MemoryOutputStream in; in.write (kind, 4);
        for (const auto& [id, data] : parts) chunk (in, id, data);
        chunk (o, "LIST", in.getMemoryBlock());
    };
    juce::MemoryOutputStream all; all.write ("sfbk", 4);
    list (all, "INFO", { { "ifil", juce::MemoryBlock ("\2\0\4\0", 4) }, { "INAM", juce::MemoryBlock ("Test\0\0", 6) } });
    list (all, "sdta", { { "smpl", smpl.getMemoryBlock() } });
    list (all, "pdta", { { "phdr", phdr.getMemoryBlock() }, { "pbag", pbag.getMemoryBlock() }, { "pmod", pmod.getMemoryBlock() }, { "pgen", pgen.getMemoryBlock() }, { "inst", inst.getMemoryBlock() },
                         { "ibag", ibag.getMemoryBlock() }, { "imod", imod.getMemoryBlock() }, { "igen", igen.getMemoryBlock() }, { "shdr", shdr.getMemoryBlock() } });
    juce::MemoryOutputStream file; chunk (file, "RIFF", all.getMemoryBlock());
    return file.getMemoryBlock();
}
} // namespace

EK_TEST ("soundfont player")
{
    Ready q ("soundfont", library, 30);
    auto& player = dynamic_cast<TakesSoundFont&> (q.m);
    check (q.m.remedy() == Module::Remedy::chooseSoundFont, "a file can be chosen");
    const auto whole = makeFont();
    const auto f = temp.getChildFile ("Two instruments.sf2");
    check (f.replaceWithData (whole.getData(), whole.getSize()), "a SoundFont to read");
    const auto opened = player.setFont (f);
    check (opened.wasOk() && player.font() == f, "it opens: " + opened.getErrorMessage());
    std::shared_ptr<SoundFont> font;
    check (SoundFont::open (f, font).wasOk() && font->list.size() == 2 && font->list[0].name == "Low And High" && font->list[1].bank == 1 && font->list[1].program == 3, "with both of its instruments");
    for (int key : { 45, 60, 69, 81 })
    {
        const auto x = play (q.c, { { 0.0, on (key) } }, 1.5)[0];
        const auto found = finePitchOf (x, hz (key) * 441.0 / 440.0, 48000, 0.6);
        check (rmsOf (x, 1.0, 1.4) > 0.01 && std::abs (cents (found, hz (key) * 441.0 / 440.0)) < 5.0, "looped and in tune at " + juce::String (key) + ": " + juce::String (cents (found, hz (key) * 441.0 / 440.0), 1));
        check ((part (x, key, 3.0 * 441.0 / 440.0) > 0.2 * part (x, key, 441.0 / 440.0)) == (key >= 72), "with the recording that is for that key");
    }
    auto x = play (q.c, { { 0.0, on (60) }, { 0.5, off (60) } }, 1.5)[0];
    check (rmsOf (x, 1.2, 1.4) < 0.001, "it stops when the key is let go");
    // The other instrument, and what is saved
    for (const auto& page : q.m.panel()) for (const auto& row : page.rows) for (const auto& s : row) if (s.graph.choose) { check (s.graph.items().size() == 2 && s.graph.chosen() == 0, "both are in the list"); s.graph.choose (1); }
    x = play (q.c, { { 0.0, on (69) } }, 0.8)[0];
    check (rmsOf (x, 0.01, 0.08) > 0.01 && rmsOf (x, 0.3, 0.7) < 0.001, "the short one ends by itself");
    const auto xml = q.m.saveState();
    const auto* e = xml->getChildByName ("SoundFont");
    check (e != nullptr && e->getIntAttribute ("bank") == 1 && e->getIntAttribute ("program") == 3 && saved::neededFor (*xml) == 2, "a song remembers the file and the instrument");
    {
        Chain other; auto& again = *other.instrumentWithId ("soundfont");
        again.loadState (*xml);
        check (dynamic_cast<TakesSoundFont&> (again).font() == f && again.saveState()->toString() == xml->toString(), "and finds them again");
    }
    // It has moved: nothing is lost by saving the song without it, and it is found among EasyKeys' own
    const auto moved = temp.getChildFile ("elsewhere.sf2");
    check (f.moveFileTo (moved), "moved away");
    {
        Chain other; auto& again = *other.instrumentWithId ("soundfont");
        again.loadState (*xml);
        check (dynamic_cast<TakesSoundFont&> (again).font() == juce::File() && again.status().contains ("Two instruments"), "a missing one is asked for by name");
        check (again.saveState()->toString() == xml->toString(), "and stays in the song");
        const auto put = TakesSoundFont::folder().getChildFile (f.getFileName());
        put.getParentDirectory().createDirectory();
        check (moved.copyFileTo (put), "put in EasyKeys' folder");
        again.loadState (*xml);
        check (dynamic_cast<TakesSoundFont&> (again).font() == put, "it is found there");
        put.deleteFile();
    }

    // Its instruments are sounds in the list, from wherever it is
    {
        PatchLibrary lib (temp.getChildFile ("font sounds"));
        const auto before = lib.entries().size();
        juce::String why;
        check (lib.addSoundFont (temp.getChildFile ("none.sf2"), why) == -1 && why.isNotEmpty() && lib.entries().size() == before, "one that isn't there adds nothing, and says so: " + why);
        const auto at = lib.addSoundFont (moved, why);
        check (at >= 0 && lib.entries().size() == before + 2, "both of its instruments are sounds: " + why);
        const auto sound = at >= 0 ? lib.entries()[(size_t) at] : PatchLibrary::Entry {};
        check (sound.name == "Low And High" && sound.category == "elsewhere" && ! sound.isUser() && sound.instrument == "SoundFont Player", "a small one under its own name: " + sound.category);
        Chain other;
        auto& m = *other.instrumentWithId ("soundfont");
        effectsOff (other);
        check (lib.load (lib.indexOf ("Short One", "elsewhere"), other) && &other.instrument() == &m && m.saveState()->getChildByName ("SoundFont")->getIntAttribute ("program") == 3, "the second plays");
        check (lib.load (at, other), "and the first");
        const auto heard = play (other, { { 0.0, on (57) } }, 0.6)[0];
        check (rmsOf (heard, 0.1, 0.5) > 0.01, "which is heard");
        check (lib.load (lib.indexOf ("Little Choir", lib.entries()[(size_t) lib.defaultSound ("SoundFont Player")].category), other) || lib.load (lib.defaultSound ("SoundFont Player"), other), "its own few again");
        check (dynamic_cast<TakesSoundFont&> (m).font() == juce::File() && m.saveState()->getChildByName ("SoundFont") == nullptr, "are played without the file");
        check (PatchLibrary (temp.getChildFile ("font sounds")).indexOf ("Short One", "elsewhere") >= 0, "it is still there the next time");
        check (lib.addSoundFont (moved, why) >= 0 && lib.entries().size() == before + 2, "adding it again changes nothing");
        check (lib.removeBank ("elsewhere") && lib.entries().size() == before && moved.existsAsFile(), "taken out of the list, the file stays where it is");
        // One in the folder is there by itself, and goes with its sounds
        const auto put = TakesSoundFont::folder().getChildFile ("Pads.sf2"); // also the name of another heading
        check (moved.copyFileTo (put), "a file in the folder");
        lib.rescan();
        check (lib.indexOf ("Short One", "Pads 2") >= 0 && lib.removeBank ("Pads 2") && ! put.exists() && lib.entries().size() == before, "is in the list until it is deleted");
        check (PatchLibrary::familyOf (0, 0) == "Pianos" && PatchLibrary::familyOf (0, 33) == "Basses" && PatchLibrary::familyOf (128, 0) == "Drum kits" && PatchLibrary::familyOf (8, 127) == "Sound effects", "families");
        TakesSoundFont::folder().getChildFile ("elsewhere.txt").deleteFile();
    }

    // Broken ones: cut short anywhere, or with any bytes in it wrong, it says so or plays something, and never reads what isn't there
    const auto broken = temp.getChildFile ("broken.sf2");
    juce::Random dice (3);
    int refused = 0, played = 0;
    const auto attempt = [&] (const void* data, size_t size)
    {
        broken.replaceWithData (data, size);
        if (player.setFont (broken).failed()) { ++refused; return; }
        ++played;
        for (const auto& page : q.m.panel()) for (const auto& row : page.rows) for (const auto& s : row) if (s.graph.choose)
            for (int i = 0; i < juce::jmin (3, s.graph.items().size()); ++i)
            {
                s.graph.choose (i);
                const auto y = play (q.c, { { 0.0, on (60) }, { 0.0, on (90) } }, 0.06)[0];
                for (const auto v : y) if (! std::isfinite (v) || std::abs (v) > 8.0f) { check (false, "a broken file is loud"); return; }
            }
    };
    for (int i = 0; i < 40; ++i) attempt (whole.getData(), (size_t) dice.nextInt ((int) whole.getSize()));
    const auto tables = (int) whole.getSize() - 900;
    for (int i = 0; i < 160; ++i)
    {
        auto copy = whole;
        for (int k = 0; k < 1 + i % 5; ++k) copy[(size_t) (i % 4 == 0 ? dice.nextInt (200) : tables + dice.nextInt (900))] = (char) (dice.nextBool() ? 0xff : dice.nextInt (256));
        attempt (copy.getData(), copy.getSize());
    }
    check (refused > 20 && played > 20, "broken files: " + juce::String (refused) + " refused, " + juce::String (played) + " played as far as they go");
    check (player.setFont (temp.getChildFile ("none.sf2")).failed(), "one that isn't there");
}

EK_TEST ("left alone for days")
{
    // A count of silent samples that went on for half a day used to come out below zero, and the instrument ran at full cost, or clicked
    Silence s;
    for (int i = 0; i < 1000; ++i) s += 1 << 24;
    check (s > 0 && s == Silence::most, "it stops counting where it no longer matters");
    s = 0;
    check (s == 0, "and starts again");
}

EK_TEST ("drawn waves and dragged markers")
{
    Chain c;
    const auto graphOf = [] (Module& m, const std::function<bool (const Graph&)>& is)
    {
        for (const auto& page : m.panel()) for (const auto& row : page.rows) for (const auto& s : row) if (is (s.graph)) return s.graph;
        return Graph {};
    };
    const auto mouse = [] (juce::Component& on_, juce::Point<float> at, juce::Point<float> from)
    {
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 0.5f, 0, 0, 0, 0, &on_, &on_, juce::Time(), from, juce::Time(), 1, at != from);
    };
    auto& pocket = *c.instrumentWithId ("pocket");
    GraphView wave (pocket, graphOf (pocket, [] (const Graph& g) { return g.type == Graph::Type::drawing; }), juce::Colours::green);
    wave.setSize (332, 116); // 10 for each step, within its edge
    const auto first = juce::Point<float> (8.0f, 10.0f), last = juce::Point<float> (324.0f, 106.0f);
    wave.mouseDown (mouse (wave, first, first));
    wave.mouseDrag (mouse (wave, last, first)); // in one leap, as a quick hand does
    wave.mouseUp (mouse (wave, last, first));
    auto falls = true;
    for (int i = 1; i < chip::waveSteps; ++i) falls = falls && pocket.param ("step" + juce::String (i + 1)).get() <= pocket.param ("step" + juce::String (i)).get() + 0.001f;
    check (falls && pocket.param ("step1").get() > 0.9f && pocket.param ("step32").get() < 0.1f, "a line across it draws every step");

    auto& tracker = *c.instrumentWithId ("tracker");
    c.use (tracker);
    GraphView recording (tracker, graphOf (tracker, [] (const Graph& g) { return ! g.markers.isEmpty(); }), juce::Colours::yellow);
    recording.setSize (412, 116);
    const auto at = [] (float place) { return juce::Point<float> (6.0f + 400.0f * place, 50.0f); };
    const auto drag = [&] (float from, float to) { recording.mouseDown (mouse (recording, at (from), at (from))); recording.mouseDrag (mouse (recording, at (to), at (from))); recording.mouseUp (mouse (recording, at (to), at (from))); };
    drag (0.4f, 0.55f);
    check (std::abs (tracker.param ("loopStart").get() - 0.55f) < 0.02f && tracker.param ("start").get() < 0.001f, "the loop's start goes where it is dragged: " + juce::String (tracker.param ("loopStart").get(), 2));
    drag (0.0f, 0.2f);
    check (std::abs (tracker.param ("start").get() - 0.2f) < 0.02f, "and the start of the recording");
}
