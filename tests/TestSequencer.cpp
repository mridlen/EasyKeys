// The sequencer that every sound has, and the two drum machines (src/effects/Sequencer.cpp, src/instruments/DrumsModule.cpp).

#include "Tests.h"
#include "core/Keyboards.h"
#include "effects/Arpeggiator.h"
#include "effects/Sequencer.h"
#include "ui/SequencerGrid.h"
#include "core/TapTempo.h"

namespace
{
using M = juce::MidiMessage;

/** A sequencer by itself with a song's clock. Everything that comes out is kept, with its time in samples. */
struct Jam
{
    static constexpr int block = 256;
    struct Heard { int at, note, velocity; bool on; };

    Jam() { s.prepare (48000.0, block); s.enabled = true; }
    void run (int samples, std::vector<std::pair<int, M>> events = {}) // events: times from now
    {
        std::vector<bool> sent (events.size());
        for (const auto from = now, until = now + samples; now < until; now += block)
        {
            juce::MidiBuffer m;
            for (size_t i = 0; i < events.size(); ++i)
                if (! sent[i] && from + events[i].first < now + block) { m.addEvent (events[i].second, juce::jmax (0, from + events[i].first - now)); sent[i] = true; }
            VoiceFeed f;
            f.tempo = tempo; f.beat = beat; f.runs = runs; f.isPlayed = isPlayed; f.beatsInBar = beatsInBar;
            s.run (m, block, f);
            for (const auto e : m)
            {
                const auto x = e.getMessage();
                if (x.isNoteOnOrOff()) heard.push_back ({ now + e.samplePosition, x.getNoteNumber(), (int) x.getVelocity(), x.isNoteOn() });
                if (x.isControllerOfType (64)) ++pedals;
            }
            beat += block * tempo / 60.0 / 48000.0;
        }
    }
    void start() { beat = 0.0; now = 0; runs = true; heard.clear(); }
    std::vector<Heard> ons (int note = -1) const { std::vector<Heard> v; for (auto& h : heard) if (h.on && (note < 0 || h.note == note)) v.push_back (h); return v; }
    juce::String told() const { juce::String t; for (auto& h : heard) t << " " << h.at << (h.on ? "+" : "-") << h.note; return t; }
    /** Every note that began has ended, and none is left without its end. */
    bool isSilent() const { std::map<int, int> n; for (auto& h : heard) { n[h.note] = h.on ? 1 : 0; } return std::all_of (n.begin(), n.end(), [] (auto& x) { return x.second == 0; }); }

    Sequencer s;
    std::vector<Heard> heard;
    double beat = 0.3, tempo = 120.0; // a sixteenth is 6000 samples
    int now = 0, beatsInBar = 4, pedals = 0;
    bool runs = false, isPlayed = true;
};
constexpr int sixteenth = 6000, bar = 16 * sixteenth;
bool isNear (int a, int b, int by = 2) { return std::abs (a - b) <= by; }

int keysplitSize (Song& s) { return (int) s.current().keysplit.parts().size(); }

const Sequencer::ReadyMade& patternCalled (const juce::String& name)
{
    for (auto& r : Sequencer::readyMade()) if (name == r.name) return r;
    jassertfalse; return Sequencer::readyMade()[0];
}
} // namespace

EK_TEST ("sequencer: what it plays, and when")
{
    Jam j;
    check (Sequencer().isUntouched() && ! Sequencer().enabled, "a new one is off and empty");
    for (int i = 0; i < 16; i += 4) j.s.setNote (0, i, { 36 });
    j.s.setNote (0, 6, { 48, 80, 3 });
    j.run (bar);
    check (j.heard.empty(), "nothing plays until the song runs" + j.told());
    j.start();
    j.run (2 * bar - Jam::block);
    auto kicks = j.ons (36);
    check (kicks.size() == 8, "four in each bar: " + juce::String ((int) kicks.size()) + j.told());
    for (size_t i = 0; i < kicks.size(); ++i) check (isNear (kicks[i].at, (int) i * 4 * sixteenth), "on the beat, to the sample: " + juce::String (kicks[i].at));
    check (j.ons (48).size() == 2 && isNear (j.ons (48)[0].at, 6 * sixteenth) && j.ons (48)[0].velocity == 80, "as loud as it was drawn");
    for (auto& h : j.heard) if (! h.on && h.note == 48 && h.at < bar) check (isNear (h.at, (int) (8.8 * sixteenth), 4), "three steps long, less what Length leaves: " + juce::String (h.at));
    j.runs = false;
    j.run (Jam::block * 4);
    const auto count = j.heard.size();
    j.run (bar);
    check (j.heard.size() == count && j.isSilent(), "silent once the song stops" + j.told());

    // Speed, swing, and a pattern of another length than the bar
    j.s.param ("rate").set (Module::positionOf (j.s.param ("rate"), 1)); // eighths
    j.s.param ("swing").set (0.5f);
    j.s.clear (0);
    j.s.setPatternLength (0, 3);
    for (int i = 0; i < 3; ++i) j.s.setNote (0, i, { 60 + i });
    j.start();
    j.run (bar - Jam::block);
    const auto notes = j.ons();
    check (notes.size() == 8, "eight eighths in a bar: " + juce::String ((int) notes.size()));
    for (size_t i = 0; i < notes.size(); ++i)
        check (notes[i].note == 60 + (int) i % 3 && isNear (notes[i].at, (int) i * 12000 + (i % 2 == 1 ? 3000 : 0)), "three steps go round over the bar, every second one late: " + juce::String (notes[i].at));

    // Accents, chance, and slides
    j.s.param ("rate").reset(); j.s.param ("swing").reset();
    j.s.clear (0);
    j.s.setPatternLength (0, 4);
    j.s.setNote (0, 0, { 40, 50 }); j.s.setAccent (0, 0, true); j.s.setSlide (0, 0, true);
    j.s.setNote (0, 1, { 43, 50 }); j.s.setSlide (0, 1, true);
    j.s.setNote (0, 2, { 43, 50 });
    j.s.setNote (0, 3, { 90, 100, 1, 30 });
    j.start();
    j.run (64 * bar);
    check (j.ons (40)[0].velocity == 127 && j.ons (43)[0].velocity == 50, "an accent is as hard as can be");
    const auto rare = (double) j.ons (90).size() / 256.0;
    check (rare > 0.2 && rare < 0.4, "a chance of 30% comes about so often: " + juce::String (rare));
    int onAt = -1, offAt = -1;
    for (auto& h : j.heard) { if (h.on && h.note == 43 && onAt < 0) onAt = h.at; if (! h.on && h.note == 40 && offAt < 0) offAt = h.at; }
    check (offAt > onAt && offAt < onAt + sixteenth / 2, "a slide holds until the next has begun: " + juce::String (offAt - onAt));
    check (j.ons (43).size() == 256, "a note that slides into itself isn't struck again: " + juce::String ((int) j.ons (43).size()));

    // Up and down, and where a key would be off the keyboard
    j.s.clear (0);
    j.s.setNote (0, 0, { 60 }); j.s.setNote (0, 1, { 120 });
    j.s.param ("transpose").set (Module::positionOf (j.s.param ("transpose"), 12));
    j.start();
    j.run (4 * sixteenth - Jam::block);
    check (j.ons().size() == 1 && j.ons()[0].note == 72, "transposed, without what there is no key for" + j.told());

    // A layout that isn't played any more falls silent, and one that is comes in where the others are
    j.start();
    j.s.param ("transpose").reset(); j.s.clear (0); j.s.setPatternLength (0, 16);
    j.s.setNote (0, 0, { 60, 100, 16 }); j.s.setNote (0, 8, { 62 });
    j.run (sixteenth * 2);
    j.isPlayed = false;
    j.run (Jam::block);
    check (j.isSilent(), "a layout that was left is silent");
    j.run (sixteenth);
    j.isPlayed = true;
    j.run (bar / 2);
    check (j.ons (62).size() == 1 && isNear (j.ons (62)[0].at, 8 * sixteenth), "and back at its place in the bar" + j.told());
}

EK_TEST ("steps between two blocks")
{
    // A step may fall between the last sample of a block and the first of the next. Each must come out once all the same, at
    // its sample, whatever the sample rate, the block, the tempo and the swing
    int cases = 0;
    for (const double sr : { 44100.0, 48000.0, 96000.0 })
        for (const int block : { 32, 128, 441, 1024 })
            for (const double tempo : { 97.0, 120.0, 123.4, 133.0 })
                for (const float swing : { 0.0f, 0.37f })
                {
                    Sequencer s; Arpeggiator a;
                    s.prepare (sr, block); a.prepare (sr, block);
                    s.enabled = true; a.enabled = true;
                    for (int i = 0; i < 16; ++i) s.setNote (0, i, { 40 + i });
                    s.param ("swing").set (swing); a.param ("swing").set (swing);
                    const auto beats = tempo / 60.0 / sr;
                    double beat = 0.0;
                    juce::int64 now = 0;
                    std::vector<juce::int64> on, struck;
                    std::vector<int> notes;
                    for (int b = 0; beat < 128.0; ++b)
                    {
                        VoiceFeed f; f.tempo = tempo; f.beat = beat; f.runs = true;
                        juce::MidiBuffer m, k;
                        if (b == 0) k.addEvent (M::noteOn (1, 60, 0.8f), 0);
                        s.run (m, block, f); a.run (k, block, f);
                        for (const auto e : m) if (e.getMessage().isNoteOn()) { on.push_back (now + e.samplePosition); notes.push_back (e.getMessage().getNoteNumber()); }
                        for (const auto e : k) if (e.getMessage().isNoteOn()) struck.push_back (now + e.samplePosition);
                        now += block;
                        beat += block * beats;
                    }
                    const auto placeOf = [&] (size_t k) { return ((double) k * 0.25 + (k % 2 == 1 ? swing * 0.125 : 0.0)) / beats; };
                    size_t due = 0; while (placeOf (due) <= (double) (now - 1)) ++due;
                    auto off = 0;
                    for (size_t i = 0; i < juce::jmin (due, on.size()); ++i) off += std::abs ((double) on[i] - placeOf (i)) > 1.01 || notes[i] != 40 + (int) (i % 16) ? 1 : 0;
                    for (size_t i = 0; i < juce::jmin (due, struck.size()); ++i) off += std::abs ((double) struck[i] - placeOf (i)) > 1.01 ? 1 : 0;
                    check (on.size() == due && struck.size() == due && off == 0, "every step once, at " + juce::String (sr) + " Hz, " + juce::String (block) + ", " + juce::String (tempo) + " BPM, swing "
                           + juce::String (swing) + ": " + juce::String (on.size()) + " and " + juce::String (struck.size()) + " of " + juce::String (due) + ", " + juce::String (off) + " out of place");
                    ++cases;
                }
    check (cases == 96, "all were tried");

    // The click of a song too
    for (const int block : { 64, 128, 500 })
    {
        Song song;
        song.prepare (44100.0, block);
        song.setTempo (133.0);
        song.click.set (1.0f);
        juce::AudioBuffer<float> b (2, block), clicks (2, block);
        const auto each = 44100.0 * 60.0 / 133.0;
        std::vector<int> at;
        for (int n = 0; n < (int) (each * 100.0); n += block)
        {
            song.render (b, {}, {}, &clicks);
            for (int i = 0; i < block; ++i) if (std::abs (clicks.getSample (0, i)) > 0.0f && (at.empty() || n + i - at.back() > 6000)) at.push_back (n + i);
        }
        auto off = 0;
        for (size_t i = 0; i < at.size(); ++i) off += std::abs ((double) at[i] - (double) i * each) > 3.0 ? 1 : 0; // a click's first sample is 0
        check (at.size() >= 100 && at.size() <= 101 && off == 0, "a click on every beat, in blocks of " + juce::String (block) + ": " + juce::String (at.size()) + ", " + juce::String (off) + " out of place");
    }

    // A clock that comes from elsewhere may be a little uneven
    {
        Sequencer s; s.prepare (48000.0, 256); s.enabled = true;
        for (int i = 0; i < 16; ++i) s.setNote (0, i, { 40 + i });
        juce::Random r (5);
        std::vector<int> notes;
        for (double beat = 0.0; beat < 64.0; beat += 256 / 24000.0)
        {
            VoiceFeed f; f.beat = juce::jmax (0.0, beat + (r.nextDouble() - 0.5) * 0.03); f.runs = true;
            juce::MidiBuffer m; s.run (m, 256, f);
            for (const auto e : m) if (e.getMessage().isNoteOn()) notes.push_back (e.getMessage().getNoteNumber());
        }
        auto inOrder = true;
        for (size_t i = 0; i < notes.size(); ++i) inOrder = inOrder && notes[i] == 40 + (int) (i % 16);
        check (inOrder && std::abs ((int) notes.size() - 256) <= 1, "nor is any lost or played twice when the clock is uneven: " + juce::String (notes.size()));
    }

    // Before the song's first beat it waits, and the first step is not lost
    {
        Jam j; j.s.setNote (0, 0, { 40 }); j.s.setNote (0, 15, { 55 });
        j.start(); j.beat = -1.013;
        j.run (bar);
        const auto o = j.ons();
        check (! o.empty() && o[0].note == 40 && isNear (o[0].at, (int) std::ceil (1.013 * 24000)) && j.ons (55).empty(), "it begins on the first beat, not before:" + j.told());
    }
}

EK_TEST ("tapping a tempo")
{
    juce::Random r (3);
    const auto error = [&] (int taps, double bpm, double stray) // the mean of many tries
    {
        auto sum = 0.0;
        for (int tries = 0; tries < 200; ++tries)
        {
            TapTempo t;
            for (int i = 0; i < taps; ++i) t.tap (5000.0 + i * 60000.0 / bpm + (r.nextDouble() - 0.5) * 2.0 * stray);
            sum += t.found() ? std::abs (t.found()->bpm - bpm) : 1000.0;
        }
        return sum / 200.0;
    };
    TapTempo t;
    check (t.tap (0) == 1 && t.tap (500) == 2 && ! t.found() && t.tap (1000) == 3 && t.found() && std::abs (t.found()->bpm - 120.0) < 0.001, "three taps give a tempo");
    const auto few = error (6, 120.0, 30.0), many = error (32, 120.0, 30.0);
    check (many < 0.15 && many < few * 0.3, "more taps come closer: " + juce::String (few, 3) + ", then " + juce::String (many, 3));
    for (const double bpm : { 41.0, 77.3, 174.0, 239.0 }) check (error (24, bpm, 0.01 * 60000.0 / bpm) < 0.003 * bpm, "slow and fast: " + juce::String (bpm));

    const auto after = [] (std::vector<double> times) { TapTempo x; for (auto w : times) x.tap (w); return x; };
    {
        std::vector<double> v; for (int i = 0; i < 16; ++i) if (i != 5 && i != 11) v.push_back (i * 500.0);
        const auto x = after (v); check (x.found() && std::abs (x.found()->bpm - 120.0) < 0.01 && x.count() == 14, "missed taps are allowed for");
        v.clear(); for (int i = 0; i < 16; ++i) { v.push_back (i * 500.0); if (i == 7) v.push_back (i * 500.0 + 210.0); }
        const auto y = after (v); check (y.found() && std::abs (y.found()->bpm - 120.0) < 0.01 && y.found()->used == 16, "and one too many is left out");
        v = { -330.0 }; for (int i = 0; i < 12; ++i) v.push_back (i * 500.0);
        const auto z = after (v); check (z.found() && std::abs (z.found()->bpm - 120.0) < 0.01, "also when it is the first: " + juce::String (z.found() ? z.found()->bpm : 0.0));
        v.clear(); for (int i = 0; i < 16; ++i) v.push_back (i * 500.0 + (i == 9 ? 90.0 : 0.0));
        const auto w = after (v); check (w.found() && std::abs (w.found()->bpm - 120.0) < 0.1, "or a late one: " + juce::String (w.found() ? w.found()->bpm : 0.0));
        v.clear(); for (int i = 0; i < 12; ++i) v.push_back (i * 500.0); for (int i = 1; i < 8; ++i) v.push_back (5500.0 + i * 700.0);
        const auto n = after (v); check (n.found() && std::abs (n.found()->bpm - 60000.0 / 700.0) < 0.5, "another tempo takes over: " + juce::String (n.found() ? n.found()->bpm : 0.0));
        v.clear(); for (int i = 0; i < 12; ++i) v.push_back (i * 500.0); v.push_back (9000.0);
        const auto p = after (v); check (p.count() == 1 && ! p.found() && p.goesOn (10900.0) && ! p.goesOn (11100.0), "a pause starts again");
    }

    // Tenths, if they are asked for
    Song song;
    song.setTempo (120.37);
    check (song.tempo.natural() == 120.0f && song.tempo.text() == "120 BPM", "whole beats a minute, as it was");
    check (! song.saveState()->hasAttribute ("decimalTempo"), "which isn't written");
    song.decimalTempo.set (1.0f);
    check (std::abs (song.tempoNow() - 120.4) < 1.0e-4 && song.tempo.text() == "120.4 BPM", "or tenths: " + song.tempo.text());
    Song other;
    check (other.loadState (*song.saveState()) && other.tempo.text() == "120.4 BPM", "saved with the song");
    other.clear();
    check (! other.decimalTempo.isOn() && other.tempo.text() == "120 BPM", "and a new one has whole ones");
}

EK_TEST ("the first beat of a backing track")
{
    temp.createDirectory();
    const auto file = makeTone (temp.getChildFile ("lead-in.wav"), 6.0, 220.0, 48000.0);
    Song song;
    song.prepare (48000.0, 256);
    check (song.track.open (file).wasOk() && song.track.firstBeat < 0.0, "nobody has said where it is");
    auto& part = *song.current().keysplit.parts().front();
    library.load (library.defaultSound (PatchLibrary::ladderName), part.sound());
    auto& s = *part.sound().sequencer();
    for (int i = 0; i < 16; ++i) s.setNote (0, i, { 40 });
    s.enabled = true;
    song.track.firstBeat = 1.1;
    juce::AudioBuffer<float> b (2, 256);
    // What the beat should be, for the place that the block starts at
    auto worst = 0.0;
    int tooEarly = 0;
    const auto runTo = [&] (double seconds)
    {
        for (int i = 0; i < 4000 && song.track.isPlaying() && song.track.position() < seconds; ++i)
        {
            const auto place = song.track.position();
            song.render (b, {});
            worst = juce::jmax (worst, std::abs (song.beatNow() - 256.0 / 24000.0 - (place - 1.1) * 2.0));
            if (place < 1.09 && s.playingStep() >= 0) ++tooEarly;
        }
    };
    song.track.play(); runTo (1.05);
    check (song.beatNow() < 0.0 && tooEarly == 0 && s.isRunning(), "before it the sequencers wait");
    runTo (2.0);
    check (worst < 0.01 && s.playingStep() >= 0 && s.playingStep() == ((int) std::floor (song.beatNow() * 4.0) % 16), "and from it on they go with the recording: " + juce::String (worst, 5) + ", step " + juce::String (s.playingStep()));
    song.track.seek (4.1); runTo (4.6);
    check (worst < 0.01 && std::abs (song.beatNow() - 7.0) < 0.05, "also from the middle: " + juce::String (song.beatNow()));
    song.setTempo (90.0); song.render (b, {});
    check (std::abs (song.beatNow() - (song.track.position() - 1.1) * 1.5) < 0.02, "and at another tempo");

    const auto saved = song.saveState();
    Song other;
    check (other.loadState (*saved) && std::abs (other.track.firstBeat - 1.1) < 1.0e-9, "it is saved with the song");
    other.track.open (file);
    check (other.track.firstBeat < 0.0, "and is another recording's own");
}

EK_TEST ("sequencer: patterns, and playing along")
{
    Jam j;
    for (int p = 0; p < 4; ++p) for (int i = 0; i < 16; i += 2) j.s.setNote (p, i, { 40 + p });
    j.s.clear (3); // D is a rest
    j.start();
    j.run (bar / 2);
    j.s.choosePattern (1);
    j.run (bar);
    check (j.ons (40).back().at < bar && isNear (j.ons (41).front().at, bar), "another pattern waits for the bar" + j.told());
    j.s.param ("change").set (1.0f); // at once
    j.s.choosePattern (2);
    j.run (sixteenth * 3);
    check (j.ons (42).front().at < bar * 3 / 2 + sixteenth * 2 + 4, "or comes in at once");
    j.s.param ("change").reset();
    j.start(); // goes back to the first beat
    j.s.choosePattern (3);
    j.run (bar);
    j.heard.clear();
    j.run (bar + sixteenth);
    check (j.ons().empty(), "a pattern without notes is a rest" + j.told());
    check (! j.s.isBusy(), "during which the sound may sleep");
    j.s.choosePattern (0);
    j.run (bar);
    check (! j.ons().empty() && isNear (j.ons().front().at, 3 * bar), "and the next one comes in at a bar all the same" + j.told());

    // The player's keys and the pattern's don't cut each other short
    Jam k;
    k.s.setNote (0, 0, { 60, 100, 2 }); k.s.setNote (0, 4, { 60, 100, 2 });
    k.start();
    k.run (bar - Jam::block, { { sixteenth, M::noteOn (1, 60, 0.5f) }, { 5 * sixteenth, M::noteOff (1, 60) } });
    const std::vector<int> times { 0, 6000, 6000, 24000, 24000, 34800 };
    auto isRight = k.heard.size() == times.size();
    for (size_t i = 0; isRight && i < times.size(); ++i) isRight = isNear (k.heard[i].at, times[i]) && k.heard[i].on == (i % 2 == 0);
    check (isRight, "the same key, by hand and by itself:" + k.told());
    k.start();
    k.run (bar - Jam::block, { { 1000, M::controllerEvent (1, 64, 127) }, { 2000, M::noteOn (1, 72, 0.5f) }, { 3000, M::noteOff (1, 72) }, { 40000, M::controllerEvent (1, 64, 0) } });
    int end60 = 0, end72 = 0;
    for (auto& h : k.heard) if (! h.on) { if (h.note == 60 && end60 == 0) end60 = h.at; if (h.note == 72) end72 = h.at; }
    check (k.pedals == 0 && isNear (end60, 10800, 4) && isNear (end72, 40000), "the pedal holds the player's notes and not the pattern's" + k.told());
    k.runs = false; k.run (Jam::block); k.pedals = 0;
    k.run (4 * Jam::block, { { 0, M::controllerEvent (1, 64, 127) }, { 600, M::controllerEvent (1, 64, 0) } });
    check (k.pedals == 2, "and goes to the instrument while nothing plays");

    // Recording
    Jam r;
    r.s.recording = true;
    r.start();
    r.run (2 * bar, { { 5500, M::noteOn (1, 50, 0.7f) }, { 17500, M::noteOff (1, 50) }, { 25000, M::noteOn (1, 55, 0.9f) }, { 26000, M::noteOff (1, 55) } });
    const auto first = r.s.noteAt (0, 1, 50), second = r.s.noteAt (0, 4, 55);
    check (first && first->length == 2 && first->velocity == 89, "a note goes to the nearest step, as loud and long as it was played: " + (first ? juce::String (first->length) + " " + juce::String (first->velocity) : juce::String ("none")));
    check (second && second->length == 1, "and one that is a little late to the step before it");
    check (r.ons (50).size() == 2 && isNear (r.ons (50)[1].at, bar + sixteenth), "it isn't heard twice at first, and comes round" + r.told());
    r.s.recording = false;
    r.run (sixteenth, { { 100, M::noteOn (1, 70, 0.5f) }, { 200, M::noteOff (1, 70) } });
    for (int i = 0; i < 16; ++i) check (! r.s.noteAt (0, i, 70), "nothing is written unless it is recording");

    // One note when it is drawn, without the song
    Jam a;
    a.s.audition (64, 90);
    a.run (24000);
    check (a.heard.size() == 2 && a.heard[0].at == 0 && isNear (a.heard[1].at, 14400), "a note that is drawn is heard for a moment:" + a.told());

    // Drawn, cleared and copied while it plays
    Jam w;
    w.start();
    juce::Random rnd (3);
    for (int i = 0; i < 4000; ++i)
    {
        const auto p = rnd.nextInt (4), step = rnd.nextInt (64);
        switch (rnd.nextInt (9))
        {
            case 0: w.s.removeNote (p, step, 30 + rnd.nextInt (60)); break;
            case 1: w.s.setPatternLength (p, 1 + rnd.nextInt (64)); break;
            case 2: w.s.choosePattern (p); break;
            case 3: w.s.setSlide (p, step, rnd.nextBool()); break;
            case 4: if (rnd.nextInt (40) == 0) w.s.clear (p); break;
            case 5: for (auto* q : w.s.params()) if (rnd.nextInt (20) == 0) q->set (rnd.nextFloat()); break;
            default: w.s.setNote (p, step, { 30 + rnd.nextInt (60), 1 + rnd.nextInt (127), 1 + rnd.nextInt (64), rnd.nextInt (101) });
        }
        w.run (Jam::block, rnd.nextInt (6) == 0 ? std::vector<std::pair<int, M>> { { 3, M::noteOn (1, 30 + rnd.nextInt (60), 0.5f) } } : rnd.nextInt (6) == 0 ? std::vector<std::pair<int, M>> { { 3, M::noteOff (1, 30 + rnd.nextInt (60)) } } : std::vector<std::pair<int, M>> {});
        if (rnd.nextInt (300) == 0) w.beat = rnd.nextInt (32);
    }
    std::vector<std::pair<int, M>> offs; for (int n = 0; n < 128; ++n) offs.push_back ({ 0, M::noteOff (1, n) });
    w.runs = false;
    w.run (Jam::block, offs);
    check (w.isSilent(), "nothing hangs, whatever is changed while it plays");
}

EK_TEST ("sequencer: saved with the sound, and ready-made patterns")
{
    Chain c;
    check (c.saveState()->getChildByAttribute ("id", "sequencer") == nullptr, "a sound without one is saved as before");
    auto& s = *c.sequencer();
    s.setNote (0, 3, { 61, 77, 5, 35 }); s.setNote (0, 3, { 64 }); s.setAccent (0, 3, true);
    s.setNote (2, 63, { 20 }); s.setSlide (2, 9, true); s.setPatternLength (2, 64);
    s.choosePattern (2);
    s.enabled = true;
    const auto saved = c.saveState();
    Chain other;
    other.loadState (*juce::parseXML (saved->toString()));
    auto& t = *other.sequencer();
    check (t.notesAt (0, 3) == s.notesAt (0, 3) && t.notesAt (0, 3).size() == 2 && t.isAccent (0, 3) && t.isSlide (2, 9) && t.patternLength (2) == 64 && t.patternLength (0) == 16
           && t.pattern() == 2 && t.enabled && t.noteAt (2, 63, 20), "it comes back as it was saved");
    check (other.saveState()->toString() == saved->toString(), "to the letter");
    other.loadState (*Chain().saveState());
    check (t.isUntouched(), "a sound without one empties it");
    for (int i = 0; i < 12; ++i) s.setNote (1, 0, { 30 + i });
    check (s.notesAt (1, 0).size() == Sequencer::notesAtOnce && ! s.setNote (1, 0, { 90 }) && ! s.setNote (1, 64, {}) && ! s.setNote (4, 0, {}) && ! s.setNote (0, 0, { 128 }), "what there is no place for is left out");
    juce::XmlElement broken (*saved);
    auto* e = broken.getChildByAttribute ("id", "sequencer")->getFirstChildElement();
    while (e != nullptr && ! e->hasTagName ("Pattern")) e = e->getNextElement();
    e->setAttribute ("length", 900);
    auto* odd = e->createNewChildElement ("Step"); odd->setAttribute ("at", 5); odd->setAttribute ("notes", "nonsense 300/1 -5 60/999/999/999");
    other.loadState (broken);
    check (t.patternLength (0) == 64 && t.notesAt (0, 5).size() <= 2, "a damaged file doesn't harm it");

    juce::StringArray names;
    for (const auto& r : Sequencer::readyMade())
    {
        names.add (r.name);
        Sequencer q;
        q.useAll (r);
        for (int p = 0; p < 4; ++p)
        {
            int count = 0;
            for (int i = 0; i < 64; ++i) count += (int) q.notesAt (p, i).size();
            check ((count > 0) == (r.parts[(size_t) p] != nullptr) && q.patternLength (p) == r.length, juce::String (r.name) + " has what it says in " + juce::String (p + 1) + ": " + juce::String (count));
        }
        check (q.param ("rate").choiceIndex() == r.rate, juce::String (r.name) + " sets its speed");
    }
    names.removeDuplicates (false);
    check (names.size() == (int) Sequencer::readyMade().size(), "each pattern has a name of its own");
    Sequencer q;
    q.use (patternCalled ("Acid Bass"), 0, 1);
    check (q.noteAt (1, 0, 36) && q.isAccent (1, 0) && q.isSlide (1, 2) && q.notesAt (1, 4).empty() && q.isEmpty (0), "a line is read as it is written");
    q.use (patternCalled ("Long Low Notes"), 0, 0);
    check (q.noteAt (0, 0, 36)->length == 6 && q.noteAt (0, 8, 36)->length == 2, "with its long notes");
}

EK_TEST ("sequencer in a song")
{
    Song song;
    auto& part = *song.current().keysplit.parts().front();
    check (library.load (library.defaultSound ("Analog Drums"), part.sound()), "a drum machine loads");
    part.markClean();
    auto& s = *part.sound().sequencer();
    check (s.enabled && ! s.isEmpty (0) && s.isAsBrought(), "and brings a beat");
    song.prepare (48000, 256);
    juce::AudioBuffer<float> b (2, 256);
    const auto runFor = [&] (double seconds) { auto peak = 0.0f; for (int i = 0; i < (int) (seconds * 48000 / 256); ++i) { song.render (b, {}); peak = juce::jmax (peak, b.getMagnitude (0, 256)); } return peak; };
    check (runFor (6.0) < 1.0e-4f, "nothing sounds before Play");
    song.startClock();
    check (runFor (2.0) > 0.05f, "it wakes and plays by itself, without a key");
    check (runFor (8.0) > 0.05f && s.playingStep() >= 0, "and goes on");
    song.stopClock();
    runFor (4.0);
    check (runFor (1.0) < 1.0e-4f && s.playingStep() < 0, "until Stop");

    // The next kit keeps the beat, and another kind of sound doesn't play it
    const auto beat = part.sound().saveState()->getChildByAttribute ("id", "sequencer")->toString();
    library.load (library.defaultSound ("Punch Drums"), part.sound());
    check (part.sound().saveState()->getChildByAttribute ("id", "sequencer")->toString() == beat, "another kit goes on with the beat");
    library.load (library.defaultSound (PatchLibrary::ladderName), part.sound());
    check (s.isUntouched(), "which goes with the next sound that isn't drums");
    library.load (library.defaultSound ("Punch Drums"), part.sound());
    s.setNote (0, 1, { 56 });
    library.load (library.defaultSound (PatchLibrary::ladderName), part.sound());
    check (! s.isUntouched() && s.noteAt (0, 1, 56), "unless it has been changed, as it is the player's then");

    // Two sounds begin together, and a layout that comes in later is at the same place
    auto& other = *song.current().keysplit.addPart();
    library.load (library.defaultSound (PatchLibrary::ladderName), other.sound());
    auto& t = *other.sound().sequencer();
    t.use (patternCalled ("Octave Bass"), 0, 0); t.enabled = true;
    song.startClock();
    runFor (3.1);
    check (s.playingStep() == t.playingStep() && s.playingStep() >= 0, "every sequencer is at the same step: " + juce::String (s.playingStep()) + ", " + juce::String (t.playingStep()));
    song.stopClock(); runFor (0.1);

    // The backing track's Play, and a DAW's, run them too
    song.followDaw (120.0, 16.0, true); runFor (0.01);
    check (t.playingStep() == 0, "with the DAW, from its place");
    song.followDaw (120.0, 17.0, true); runFor (0.01);
    check (t.playingStep() == 4, "wherever that is: " + juce::String (t.playingStep()));
    song.followDaw (120.0, 17.0, false); runFor (0.01);
    check (t.playingStep() < 0, "and stop with it");
    song.stopFollowingDaw();

    // Cut in pieces, only one goes on playing it
    check (song.current().keysplit.divide (other, 3), "a part is cut in three");
    int withPattern = 0;
    for (auto* p : song.current().keysplit.parts()) if (! p->sound().sequencer()->isEmpty (0) && p != &part) ++withPattern;
    check (withPattern == 1, "of which one has the pattern: " + juce::String (withPattern));

    // Transposed, the grid stays as it is and what sounds moves; a drum machine's never does
    {
        Jam j;
        j.s.setNote (0, 0, { 40 });
        j.s.transposeBy (12); j.s.transposeBy (-5);
        check (j.s.transposed() == 7, "transposing adds up");
        j.start(); j.run (sixteenth);
        check (j.ons (47).size() == 1 && j.ons().size() == 1 && j.s.noteAt (0, 0, 40), "it sounds seven higher:" + j.told());
        j.s.transposeBy (1); j.run (sixteenth);
        check (j.isSilent(), "a note that was sounding ends as it began:" + j.told());
        j.s.transposeBy (100);
        check (j.s.transposed() == 24, "two octaves at most");
        library.load (library.defaultSound ("Punch Drums"), part.sound());
        check (s.forDrums && ! t.forDrums, "a sequencer knows whether it plays drums");
        s.transposeBy (3);
        check (s.transposed() == 0, "whose keys aren't notes");
        s.param ("transpose").reset();
    }

    // Without a keyboard, only the sequencer plays it
    {
        Song alone;
        auto& p = *alone.current().keysplit.parts().front();
        library.load (library.defaultSound (PatchLibrary::ladderName), p.sound());
        for (int i = 0; i < p.chain.numEffects(); ++i) p.chain.effectAt (i).enabled = false;
        alone.prepare (48000, 256);
        const auto hear = [&] (std::vector<std::pair<M, int>> events, double seconds)
        {
            juce::MidiBuffer m;
            for (auto& [e, from] : events) keyboards::add (m, e, from, 0);
            auto peak = 0.0f;
            for (int i = 0; i < (int) (seconds * 48000 / 256); ++i) { alone.render (b, m); m.clear(); peak = i > (int) (seconds * 24000 / 256) ? juce::jmax (peak, b.getMagnitude (0, 256)) : 0.0f; }
            return peak;
        };
        check (hear ({ { M::noteOn (1, 48, 0.9f), 1 }, { M::controllerEvent (1, 64, 127), 1 } }, 0.5) > 0.01f, "it plays from the keyboard");
        p.param ("noKeyboard").set (1.0f);
        hear ({ { M::noteOff (1, 48), 1 } }, 6.0);
        check (hear ({}, 1.0) < 1.0e-4f, "until it has none, which ends what was held, by the pedal too");
        for (int from : { 0, 1, 2 }) check (hear ({ { M::noteOn (1, 50, 0.9f), from } }, 0.5) < 1.0e-4f && hear ({ { M::noteOff (1, 50), from } }, 0.1) < 1.0e-4f, "nothing that is played reaches it, from " + juce::String (from));
        auto& q = *p.sound().sequencer();
        q.setNote (0, 0, { 40, 110, 16 }); q.enabled = true;
        alone.startClock();
        check (hear ({}, 1.0) > 0.01f, "its sequencer does");
        alone.stopClock(); hear ({}, 6.0);
        q.recording = true;
        check (hear ({ { M::noteOn (1, 50, 0.9f), 1 } }, 0.5) > 0.01f, "while it records, it hears what is to be recorded");
        q.recording = false;
        hear ({ { M::noteOff (1, 50), 1 } }, 6.0);
        check (hear ({}, 0.5) < 1.0e-4f, "and a key let go after that ends");
        check (alone.current().keysplit.deepestLayer() == 0, "it is on no key");
        const auto saved = alone.saveState();
        Song again;
        check (again.loadState (*saved) && again.current().keysplit.parts().front()->isDeaf(), "a song keeps it");
        check (! Part().isDeaf() && Part().keyboard() == 0, "a new sound plays from any keyboard");
    }

    // Recording clicks, whether the click is on or not
    Song quiet;
    quiet.prepare (48000, 256);
    quiet.startClock();
    const auto clicks = [&] { auto peak = 0.0f; for (int i = 0; i < 200; ++i) { quiet.render (b, {}); peak = juce::jmax (peak, b.getMagnitude (0, 256)); } return peak; };
    check (clicks() < 1.0e-5f, "no click by itself");
    quiet.clicksForTake = true;
    check (clicks() > 0.05f, "but one to record to");
}

EK_TEST ("sequencer on screen")
{
    Song song; AudioHost host (song);
    SongLibrary songs (temp.getChildFile ("Songs"));
    MainView view (song, host, library, songs, nullptr);
    library.load (library.defaultSound ("Analog Drums"), view.selectedPart().sound());
    view.select (view.selectedPart());
    auto& s = *view.selectedPart().sound().sequencer();
    s.empty();
    view.show (s);
    const std::function<SequencerGrid* (juce::Component&)> find = [&] (juce::Component& c) -> SequencerGrid*
    {
        for (auto* x : c.getChildren()) { if (auto* g = dynamic_cast<SequencerGrid*> (x)) return g; if (auto* g = find (*x)) return g; }
        return nullptr;
    };
    auto* grid = find (view);
    check (grid != nullptr && grid->getHeight() > 250, "the panel is a grid with room for fingers: " + juce::String (grid != nullptr ? grid->getHeight() : 0));
    if (grid == nullptr) return;
    const auto event = [&] (juce::Point<int> at, juce::Point<int> from, bool moved)
    {
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(), juce::ModifierKeys::leftButtonModifier, 1.0f, 0, 0, 0, 0, grid, grid, juce::Time::getCurrentTime(), from.toFloat(), juce::Time::getCurrentTime(), 1, moved);
    };
    const auto tap = [&] (juce::Point<int> at) { grid->mouseDown (event (at, at, false)); grid->mouseUp (event (at, at, false)); };
    const auto drag = [&] (juce::Point<int> from, juce::Point<int> to)
    {
        grid->mouseDown (event (from, from, false));
        for (int i = 1; i <= 8; ++i) grid->mouseDrag (event (from + (to - from) * i / 8, from, true));
        grid->mouseUp (event (to, from, true));
    };
    tap (grid->middleOf (2, 38));
    check (s.noteAt (0, 2, 38).has_value(), "a tap puts a drum in");
    tap (grid->middleOf (2, 38));
    check (s.isEmpty (0), "and takes it out");
    drag (grid->middleOf (4, 42), grid->middleOf (8, 42));
    int count = 0; for (int i = 0; i < 16; ++i) count += s.noteAt (0, i, 42) ? 1 : 0;
    check (count == 5, "dragging paints a row: " + juce::String (count));
    tap (grid->patternTab (1).getCentre());
    tap (grid->middleOf (0, 36));
    check (s.pattern() == 1 && s.noteAt (1, 0, 36) && ! s.noteAt (0, 0, 36), "each letter is a pattern of its own");

    // On an instrument with notes, dragging makes one longer
    library.load (library.defaultSound (PatchLibrary::ladderName), view.selectedPart().sound());
    s.empty();
    view.select (view.selectedPart()); view.show (s);
    grid = find (view);
    grid->scrollTo (48);
    drag (grid->middleOf (4, 52), grid->middleOf (7, 52));
    check (s.noteAt (0, 4, 52) && s.noteAt (0, 4, 52)->length == 4, "a note is drawn as long as it is dragged");
    tap (grid->middleOf (6, 52));
    check (s.isEmpty (0), "and goes when it is tapped anywhere");

    grid->transposeButton (true).onClick(); grid->transposeButton (true).onClick(); grid->transposeButton (false).onClick();
    check (s.transposed() == 1 && grid->transposeButton (true).isVisible(), "the panel transposes");
    s.param ("transpose").reset();

    // The keyboard can be left out from here
    {
        auto& p = view.selectedPart();
        p.param ("keyboard").set (2.0f / (float) keyboards::count); p.param ("channel").set (3.0f / 16.0f);
        auto& button = grid->keyboardButton();
        check (button.isVisible() && button.getButtonText() == "Keyboard: On" && button.getToggleState(), "the keyboard plays it: " + button.getButtonText());
        button.onClick();
        check (p.isDeaf() && button.getButtonText() == "Keyboard: Off" && ! button.getToggleState(), "until it is switched off");
        button.onClick();
        check (! p.isDeaf() && p.keyboard() == 2 && p.channel() == 3, "and then it is the keyboard and the channel it had");
        p.param ("noKeyboard").set (1.0f);
        check (waitFor ([&] { return button.getButtonText() == "Keyboard: Off"; }), "it follows the keysplit page");
        p.param ("noKeyboard").set (0.0f); p.param ("keyboard").set (0.0f); p.param ("channel").set (0.0f);
        view.linkPart();
        if (check (keysplitSize (song) == 2, "a sound in two places"); keysplitSize (song) == 2)
        {
            auto& keys = song.current().keysplit;
            keys.playFromKeyboard (view.selectedPart(), false);
            check (keys.parts()[0]->isDeaf() && keys.parts()[1]->isDeaf() && ! keys.playsFromKeyboard (*keys.parts()[1]), "is left out in both");
            keys.playFromKeyboard (*keys.parts()[1], true);
            check (! keys.parts()[0]->isDeaf() && ! keys.parts()[1]->isDeaf(), "and comes back in both");
            keys.removePart (*keys.parts()[1]);
        }
        view.select (*song.current().keysplit.parts().front()); view.show (s);
        grid = find (view);
    }

    // Another sound beside one without a keyboard is there to be played
    {
        auto& first = view.selectedPart();
        first.param ("noKeyboard").set (1.0f);
        view.showSplit (true);
        auto* added = view.addPart (PartTabs::NewPart::right);
        check (added != nullptr && ! added->isDeaf() && added->lowKey() == 0 && added->highKey() == 127 && first.isDeaf(), "a sound added next to it has all the keys");
        if (added != nullptr) song.current().keysplit.removePart (*added);
        first.param ("noKeyboard").set (0.0f);
        view.showSplit (false);
        view.select (first); view.show (s);
        grid = find (view);
    }

    // Play in the panel starts the song, as only the main window can
    s.enabled = true;
    s.wish = Sequencer::Wish::play;
    check (waitFor ([&] { return song.clockRuns.load(); }), "Play in the panel starts the song");
    host.panic();
    check (! song.clockRuns, "Panic stops it");
    s.wish = Sequencer::Wish::play; waitFor ([&] { return song.clockRuns.load(); });
    s.recording = true;
    check (waitFor ([&] { return song.clicksForTake.load(); }), "recording has a click");
    s.recording = false;
    check (waitFor ([&] { return ! song.clicksForTake; }), "until it is over");
    s.wish = Sequencer::Wish::stop;
    check (waitFor ([&] { return ! song.clockRuns; }), "and Stop stops it");

    // From another program
    const auto ask = [&] (const juce::String& json) { return view.control (juce::JSON::parse (json)); };
    check ((bool) ask ("{\"do\":\"load-pattern\",\"name\":\"house\"}")["ok"] && ! s.isEmpty (3) && s.enabled, "a pattern by its name");
    check ((bool) ask ("{\"do\":\"play\"}")["ok"] && song.clockRuns && (bool) ask ("{\"do\":\"play\",\"on\":false}")["ok"] && ! song.clockRuns, "play, and stop");
    check ((bool) ask ("{\"do\":\"set\",\"module\":\"sequencer\",\"param\":\"pattern\",\"value\":\"C\"}")["ok"] && s.pattern() == 2, "and which pattern");

    // A sound that is tried out is played with the pattern there is
    view.loadSound (library.defaultSound (PatchLibrary::fmName));
    check (! s.isEmpty (0) && s.enabled, "the pattern stays while sounds are tried out");
}

EK_TEST ("drum machines")
{
    for (const auto* id : { "drums-analog", "drums-punch" })
    {
        const auto& what = *laterInstrument (id);
        const juce::String name (what.name);
        Chain c; effectsOff (c);
        auto& m = *c.instrumentWithId (id);
        c.use (m);
        soundsOf (library, c, name);
        c.sequencer()->empty();
        stable (c, m, { 40, 3.0f });
        costOf (c, name + ", ten drums", { 36, 38, 39, 42, 46, 49, 51, 41, 56, 70 }, 6);
        m.apply ({});
        const auto hit = [&] (int key, double seconds = 1.0, float v = 0.8f) { return play (c, { { 0.0, M::noteOn (1, key, v) }, { 0.05, M::noteOff (1, key) } }, seconds)[0]; };
        check (hit (36) == hit (36), name + " is the same each time");

        const auto keys = m.drumKeys();
        juce::StringArray names;
        for (auto k : keys) std::cout << name << ", " << m.keyName (k) << ": " << loudnessOf (c, { k }).loud << " dB" << std::endl;
        for (auto k : keys)
        {
            names.add (m.keyName (k));
            const auto x = hit (k);
            auto peak = 0.0f; for (auto v : x) peak = juce::jmax (peak, std::abs (v));
            check (peak > 0.08f && peak < 1.2f, name + ", " + m.keyName (k) + " is heard: " + juce::String (peak));
        }
        names.removeDuplicates (false);
        check (names.size() == 16 && ! names.contains (""), name + " names its drums");
        for (int k = 0; k < 128; ++k) check (rmsOf (hit (k, 0.12), 0.0, 0.1) > 0.002 && m.keyName (k).isNotEmpty(), name + ": no key is silent: " + juce::String (k));

        // Low is low and high is high
        const auto share = [&] (int key, double from, double to)
        {
            const auto x = hit (key, 0.5);
            double in = 0, all = 1.0e-12;
            for (double f = 30; f < 20000; f *= 1.03) { const auto p = partOf (x, f, 0.0, 48000, 8192); all += p * p * f; if (f >= from && f < to) in += p * p * f; }
            return in / all;
        };
        check (share (36, 30, 200) > 0.6, name + ": the bass drum is low: " + juce::String (share (36, 30, 200)));
        check (share (42, 4000, 20000) > 0.8, name + ": the hat is high: " + juce::String (share (42, 4000, 20000)));
        check (share (38, 120, 450) > 0.1 && share (38, 1000, 20000) > 0.1, name + ": a snare has a skin and wires");

        // Its knobs
        const auto length = [&] (int key) { const auto x = hit (key, 4.0); size_t last = 0; for (size_t i = 0; i < x.size(); ++i) if (std::abs (x[i]) > 0.01f) last = i; return (double) last / 48000.0; };
        for (auto k : keys)
        {
            const auto drum = m.params()[(size_t) (std::find (keys.begin(), keys.end(), k) - keys.begin()) * 4 + 1];
            check (drum->spec.id.endsWith ("Decay"), "the knobs are in order");
            drum->set (0.1f); const auto brief = length (k);
            drum->set (0.95f); const auto full = length (k);
            drum->reset();
            check (full > 1.5 * brief, name + ", " + m.keyName (k) + ": Decay makes it longer: " + juce::String (brief) + " to " + juce::String (full));
        }
        m.param ("kickDecay").set (0.8f);
        const auto low = cyclesOf (hit (36, 0.6).data() + 12000, 12000, 48000);
        m.param ("kickTune").set (Module::positionOf (m.param ("kickTune"), 12));
        const auto high = cyclesOf (hit (36, 0.6).data() + 12000, 12000, 48000);
        check (std::abs (high / low - 2.0) < 0.06, name + ": Tune is in semitones: " + juce::String (low) + " to " + juce::String (high));
        m.apply ({});

        // A closed hat stops an open one, and hard is louder than soft
        const auto open = play (c, { { 0.0, M::noteOn (1, 46, 0.8f) } }, 0.4)[0], choked = play (c, { { 0.0, M::noteOn (1, 46, 0.8f) }, { 0.1, M::noteOn (1, 42, 0.01f) } }, 0.4)[0];
        check (rmsOf (choked, 0.2, 0.35) < 0.3 * rmsOf (open, 0.2, 0.35), name + ": the closed hat shuts the open one");
        check (rmsOf (hit (38, 0.3, 1.0f), 0, 0.2) > 1.7 * rmsOf (hit (38, 0.3, 0.3f), 0, 0.2), name + ": hard is louder than soft");
        m.param ("accent").set (0.0f);
        check (std::abs (rmsOf (hit (38, 0.3, 1.0f), 0, 0.2) / rmsOf (hit (38, 0.3, 0.3f), 0, 0.2) - 1.0) < 0.05, name + ": unless Accent is down");
        m.apply ({});

        // Rolls don't click: the step from one hit to the next is no larger than a hit's own
        std::vector<Event> roll; for (int i = 0; i < 40; ++i) roll.push_back ({ i * 0.03, M::noteOn (1, 36, 0.8f) });
        m.param ("kickColour").set (0.0f);
        const auto x = play (c, roll, 1.4)[0], alone = hit (36, 0.5);
        auto step = 0.0f, one = 0.0f;
        for (size_t i = 1; i < x.size(); ++i) step = juce::jmax (step, std::abs (x[i] - x[i - 1]));
        for (size_t i = 1; i < alone.size(); ++i) one = juce::jmax (one, std::abs (alone[i] - alone[i - 1]));
        check (step < 2.5f * one + 0.02f, name + ": a roll doesn't click: " + juce::String (step) + " against " + juce::String (one));
        m.apply ({});

        // Each kit is its own, and brings a beat that there is
        std::vector<std::vector<float>> kits;
        for (const auto& s : what.sounds())
        {
            m.apply (s.settings);
            auto all = hit (36, 0.4); for (auto k : { 38, 42, 45 }) { const auto more = hit (k, 0.3); all.insert (all.end(), more.begin(), more.end()); }
            for (const auto& k : kits)
            {
                double apart = 0, sum = 1.0e-9; for (size_t i = 0; i < k.size(); ++i) { apart += std::abs (k[i] - all[i]); sum += std::abs (k[i]); }
                check (apart > 0.05 * sum, name + ": " + s.name + " isn't the same as another");
            }
            kits.push_back (std::move (all));
            check (std::any_of (Sequencer::readyMade().begin(), Sequencer::readyMade().end(), [&] (auto& r) { return beatFor (s.name) == r.name && r.isBeat; }), juce::String (s.name) + " has a beat");
        }
        m.apply ({});
    }
}
