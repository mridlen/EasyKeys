// Renders real audio offline, so it needs neither a sound card nor a MIDI keyboard.

#include <iostream>
#include <thread>
#include <juce_audio_utils/juce_audio_utils.h>

#include "core/Song.h"
#include "instruments/ObxfModule.h"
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
    jassertfalse; return c.effectAt (0);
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

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::ScopedNoDenormals noDenormals;
    const juce::ArgumentList args (argc, argv);

    auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("easykeys-test", "");
    PatchLibrary library (temp);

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
        for (int i = 0; i < c.numEffects(); ++i) { view.show (c.effectAt (i)); save (c.effectAt (i).info.id); }
        view.show (c.instrument());
        view.setSize (1920, 1000); save ("wide");
        view.setSize (800, 600); save ("small");
        view.setSize (1280, 800);
        view.addPart (PartTabs::NewPart::left);
        view.addPart (PartTabs::NewPart::right);
        save ("split-sound");
        view.showSplit (true); save ("split");
        while (view.addPart (PartTabs::NewPart::layer) != nullptr) {}
        save ("split-full");
        view.showSplit (false);
        for (auto* n : { "Verse", "Chorus", "Solo" }) view.addLayout (false)->name = n;
        song.name = "Into Cinemas";
        view.selectLayout (1);
        save ("layouts");
        while (view.addLayout (true) != nullptr) {}
        save ("layouts-full");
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

    section ("every panel control names a real parameter");
    {
        Chain c;
        std::vector<Module*> all { &c.instrument() };
        for (int i = 0; i < c.numEffects(); ++i) all.push_back (&c.effectAt (i));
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
        const auto start = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < (int) library.entries().size(); ++i)
        {
            const auto& e = library.entries()[(size_t) i];
            const auto name = e.category + "/" + e.name;
            check (library.load (i, c), "loads " + name);
            auto r = render (c, 1.0, 1.5);
            ++count;
            check (r.finite, "finite " + name);
            if (r.peak < 1.0e-3f) { ++silent; std::cout << "quiet: " << name << " " << r.peak << std::endl; }
            if (r.peak > 1.0f) ++loud;
            maxPeak = juce::jmax (maxPeak, r.peak);
            c.prepare (48000, 256);
            juce::AudioBuffer<float> b (2, 256); juce::MidiBuffer m; m.addEvent (juce::MidiMessage::allSoundOff (1), 0);
            c.render (b, m);
        }
        const auto secs = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;
        std::cout << count << " sounds, " << silent << " quiet, " << loud << " peak over 0 dBFS, loudest " << maxPeak
                  << ", average CPU " << 100.0 * secs / (count * 1.5) << "% of one core" << std::endl;
        check (count == 621, "all 621 factory sounds are listed");
        check (silent < 10, "almost none are silent");
    }

    section ("effects");
    for (auto* id : { "drive", "eq", "chorus", "delay", "reverb" })
    {
        Chain c; effectsOff (c);
        const auto dry = render (c, 0.5, 1.0);
        auto& fx = effect (c, id);
        fx.enabled = true;
        if (juce::String (id) == "eq") fx.param ("low").set (1.0f);
        const auto wet = render (c, 0.5, 1.0);
        check (wet.finite && std::abs (wet.rms - dry.rms) > 1.0e-5f, juce::String (id) + " changes the sound");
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
        check ((int) k.parts().size() == Keysplit::maxParts, "eight parts at most");
        for (int i = 0; i < Keysplit::maxParts; ++i)
        {
            library.load (i * 70 + 3, k.parts()[(size_t) i]->chain);
            k.parts()[(size_t) i]->setRange (i * 10, 127);
            k.parts()[(size_t) i]->soundName = "Part " + juce::String (i);
        }
        k.name = "Everything";
        const auto start = juce::Time::getMillisecondCounterHiRes();
        play (k, { on (80), on (84), on (87), on (91) }, 375);
        std::cout << "eight layers, four notes: " << (juce::Time::getMillisecondCounterHiRes() - start) / 20.0 << "% of one core" << std::endl;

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

        // Edit and switch from one thread while another plays, as in the real program
        {
            std::atomic<bool> stop { false }, finite { true };
            std::thread audio ([&]
            {
                const juce::ScopedNoDenormals fast;
                juce::AudioBuffer<float> x (2, block);
                juce::MidiBuffer m;
                juce::Random r (1);
                while (! stop)
                {
                    m.clear();
                    m.addEvent (M::programChange (1, r.nextInt (5)), 3);
                    m.addEvent (r.nextBool() ? on (50 + r.nextInt (5)) : off (50 + r.nextInt (5)), 9);
                    s.render (x, m);
                    if (! std::isfinite (x.getMagnitude (0, block))) finite = false;
                }
            });
            juce::Random r (2);
            for (int i = 0; i < 300; ++i)
            {
                s.sync();
                auto& c = s.current();
                switch (r.nextInt (7))
                {
                    case 0: if (s.layouts().size() < 5) s.addLayout (&c); break;
                    case 1: s.removeLayout (c); break;
                    case 2: s.moveLayout (c, r.nextInt ((int) s.layouts().size())); break;
                    case 3: s.select (*s.layouts()[(size_t) r.nextInt ((int) s.layouts().size())]); break;
                    case 4: c.keysplit.addPart(); break;
                    case 5: c.keysplit.removePart (*c.keysplit.parts().back()); break;
                    case 6: if (i % 5 == 0) s.loadState (*s.saveState(), r.nextInt (3)); break;
                }
                check (s.indexOf (s.current()) >= 0, "the current layout is always in the song");
                juce::Thread::sleep (2);
            }
            stop = true;
            audio.join();
            check (finite, "survives being edited while playing");
        }
        temp.deleteRecursively();
    }

    std::cout << (failures == 0 ? "ALL PASSED" : juce::String (failures) + " FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
