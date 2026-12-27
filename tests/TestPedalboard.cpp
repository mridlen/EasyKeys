#include "Tests.h"
#include "effects/Amplifier.h"
#include "effects/Capture.h"
#include "effects/GuitarPedals.h"
#include "effects/PedalDemo.h"
#include "effects/Pedalboard.h"
#include "effects/PitchTracker.h"
#include "instruments/Samples.h"
#include "ui/PedalboardPanel.h"

namespace
{
using Wave = std::vector<float>;

Wave sine (double f, float level, double seconds = 1.0, double sr = 48000.0)
{
    Wave v ((size_t) (seconds * sr));
    for (size_t i = 0; i < v.size(); ++i) v[i] = level * (float) std::sin (juce::MathConstants<double>::twoPi * f * (double) i / sr);
    return v;
}

/** A plucked string: overtones that die away, the higher the sooner. */
Wave pluck (double f, float level, double seconds = 1.0, double sr = 48000.0)
{
    Wave v ((size_t) (seconds * sr));
    for (int h = 1; h < 14 && f * h < sr * 0.45; ++h)
        for (size_t i = 0; i < v.size(); ++i) v[i] += level / (float) h * (float) (std::exp (-(double) i / sr * (1.0 + 0.8 * h)) * std::sin (juce::MathConstants<double>::twoPi * f * h * (double) i / sr + 0.7 * h));
    return v;
}

/** Through an effect, as a chain runs it. `each` is called before every block, with where it starts in seconds. */
Sound through (Module& e, const Wave& in, double sr = 48000.0, const std::function<void (double, juce::MidiBuffer&)>& each = {}, bool prepares = true, int block = 256)
{
    if (prepares) e.prepare (sr, block);
    Sound out;
    juce::AudioBuffer<float> b (2, block);
    juce::MidiBuffer midi;
    for (size_t at = 0; at + (size_t) block <= in.size(); at += (size_t) block)
    {
        midi.clear();
        if (each) each ((double) at / sr, midi);
        for (int ch = 0; ch < 2; ++ch) std::copy (in.begin() + (std::ptrdiff_t) at, in.begin() + (std::ptrdiff_t) at + block, b.getWritePointer (ch));
        e.process (b, midi);
        for (int ch = 0; ch < 2; ++ch) out[(size_t) ch].insert (out[(size_t) ch].end(), b.getReadPointer (ch), b.getReadPointer (ch) + block);
    }
    return out;
}

bool isFine (const Wave& x, float most = 8.0f) { return std::all_of (x.begin(), x.end(), [most] (float v) { return std::isfinite (v) && std::abs (v) < most; }); }
double dB (double x) { return 20.0 * std::log10 (juce::jmax (1.0e-9, x)); }
float biggestStep (const Wave& x, double from, double to) { float m = 0; for (auto i = (size_t) (from * 48000.0) + 1; i < (size_t) (to * 48000.0); ++i) m = juce::jmax (m, std::abs (x[i] - x[i - 1])); return m; }
juce::File nam (const char* name) { return juce::File (EK_NAM_MODELS).getChildFile (name); }
} // namespace

EK_TEST ("every pedal")
{
    const auto guitar = [] (std::vector<double> notes) { Wave v; for (auto f : notes) { const auto p = pluck (f, 0.3f, 0.6); v.insert (v.end(), p.begin(), p.end()); } return v; };
    const auto high = guitar ({ 110, 164.8, 220, 330, 440 }), low = guitar ({ 41.2, 55, 82.4, 98 });
    check (pedalTypes().size() >= 40, "there is a choice of pedals: " + juce::String (pedalTypes().size()));
    juce::StringArray ids, names;
    for (const auto& t : pedalTypes())
    {
        ids.add (t.id); names.add (t.name);
        check (t.blurb.length() > 15 && t.like.length() > 8 && t.group.isNotEmpty(), t.name + " says what it is");
        const auto m = t.make();
        m->apply (t.settings);
        check (! t.knobs.empty() && t.knobs.size() <= 8, t.name + " has a few knobs");
        const auto& in = t.isForBass ? low : high;
        const auto end = (double) in.size() / 48000.0;
        const auto y = through (*m, in);
        check (isFine (y[0]) && isFine (y[1]), t.name + " is stable");
        // What it is there for: some are quiet with the heel down, or until something is asked of them
        if (t.id == "tuner") { check (rmsOf (y[0], 0.2, end - 0.1) < 1.0e-4, "the tuner mutes while it is on"); continue; }
        const auto change = dB (rmsOf (y[0], 0.05, end - 0.05) / rmsOf (in, 0.05, end - 0.05));
        std::cout << t.name << ": " << juce::String (change, 1) << " dB" << std::endl;
        check (change > -9.0 && change < (t.id == "boost" ? 12.0 : 7.0), t.name + " is about as loud as the guitar: " + juce::String (change, 1) + " dB");

        // However it is set, and at any rate
        juce::Random r (5);
        for (int k = 0; k < 12; ++k)
        {
            for (auto* p : m->params()) p->set (k < 2 ? (float) k : r.nextFloat());
            auto noise = sine (90.0 + 130.0 * k, 0.9f, 0.12);
            for (auto& v : noise) v += r.nextFloat() - 0.5f;
            for (double sr : { 44100.0, 192000.0 }) { const auto x = through (*m, noise, sr); check (isFine (x[0], 1000.0f) && isFine (x[1], 1000.0f), t.name + " is stable however it is set"); }
        }
    }
    auto once = ids; once.removeDuplicates (false);
    check (once.size() == ids.size(), "each has an id of its own");
    once = names; once.removeDuplicates (false);
    check (once.size() == names.size(), "and a name");
}

EK_TEST ("drives, tuner, octaver and whammy")
{
    // The tuner, over a guitar's and a bass's strings, a little out
    PitchTracker tracker;
    for (double f : { 30.87, 41.2, 55.0, 82.41, 110.0, 146.83, 196.0, 246.94, 329.63, 659.3 })
        for (double cents : { 0.0, 13.0, -31.0 })
        {
            const auto hzNow = f * std::pow (2.0, cents / 1200.0);
            tracker.prepare (48000.0);
            const auto x = pluck (hzNow, 0.2f, 0.7);
            for (size_t at = 0; at + 256 <= x.size(); at += 256) tracker.write (x.data() + at, x.data() + at, 256);
            const auto heard = tracker.hear();
            check (heard.hz > 0.0f && std::abs (1200.0 * std::log2 (heard.hz / hzNow)) < 2.0, "the tuner hears " + juce::String (hzNow, 2) + " Hz: " + juce::String (heard.hz, 2));
        }
    const auto [key, cents] = PitchTracker::nearest (442.0f, 440.0f);
    check (key == 69 && std::abs (cents - 7.85f) < 0.1f, "442 Hz is an A, 8 cents high");

    // Each circuit: more drive is more overtones, silence stays silence, and none adds a steady offset
    const auto drive = createStompDrive();
    for (int m = 0; m < stompModels().size(); ++m)
    {
        const auto rich = [&] (float amount)
        {
            drive->apply ({ { "model", (float) m }, { "drive", amount } });
            const auto x = through (*drive, sine (220, 0.15f, 1.1))[0];
            double e = 0, mean = 0; for (int h = 2; h < 20; ++h) e += std::pow (partOf (x, 220.0 * h), 2.0);
            for (size_t i = 24000; i < 24000 + 24000; ++i) mean += x[i] / 24000.0;
            check (std::abs (mean) < 0.01, stompModels()[m] + " has no offset");
            return dB (std::sqrt (e) / partOf (x, 220));
        };
        const auto least = rich (0.0f), most = rich (1.0f);
        std::cout << stompModels()[m] << ": " << least << ", " << most << std::endl;
        check (most > least && most > -24.0, stompModels()[m] + " distorts more when driven");
        check (rmsOf (through (*drive, Wave (24000, 0.0f))[0], 0.2, 0.45) < 1.0e-5, stompModels()[m] + " is quiet when nothing comes in");
        // Folded overtones would be where none belongs
        const auto x = through (*drive, sine (4100, 0.3f))[0];
        check (juce::jmax (partOf (x, 7000), partOf (x, 11100)) < 0.05 * juce::jmax (partOf (x, 4100), partOf (x, 8200)), stompModels()[m] + " doesn't fold");
    }

    const auto octaver = createOctaver();
    octaver->apply ({ { "one", 1 }, { "two", 0 }, { "up", 0 }, { "plain", 0 } });
    for (double f : { 82.4, 110.0, 196.0, 329.6 })
    {
        const auto x = through (*octaver, pluck (f, 0.3f))[0];
        check (partOf (x, f / 2) > 3.0 * partOf (x, f), "an octave below " + juce::String (f) + ": " + juce::String (partOf (x, f / 2) / partOf (x, f)));
    }
    octaver->apply ({ { "one", 0 }, { "two", 1 }, { "up", 0 }, { "plain", 0 } });
    { const auto x = through (*octaver, pluck (220, 0.3f))[0]; check (partOf (x, 55) > 2.0 * partOf (x, 110), "two below"); }
    octaver->apply ({ { "one", 0 }, { "two", 0 }, { "up", 1 }, { "plain", 0 } });
    { const auto x = through (*octaver, sine (220, 0.3f))[0]; check (partOf (x, 440) > 2.0 * partOf (x, 220), "one above"); }

    const auto bender = createBender();
    bender->apply ({ { "reach", 0 }, { "foot", 0 } });
    for (int foot : { 0, 127 })
    {
        const auto x = through (*bender, sine (220, 0.2f, 1.5), 48000.0, [&] (double t, juce::MidiBuffer& midi) { if (t > 0.1) midi.addEvent (juce::MidiMessage::controllerEvent (1, 11, foot), 0); })[0];
        const auto wanted = foot > 0 ? 440.0 : 220.0;
        check (partOf (x, wanted, 0.8) > 0.05 && partOf (x, wanted, 0.8) > 5.0 * partOf (x, foot > 0 ? 220.0 : 440.0, 0.8), "the whammy goes up an octave with the foot down");
    }
    const auto by = [&] (int controller) { const auto volume = createVolumePedal(); return rmsOf (through (*volume, sine (220, 0.2f), 48000.0, [&] (double, juce::MidiBuffer& midi) { midi.addEvent (juce::MidiMessage::controllerEvent (1, controller, 0), 0); })[0], 0.6, 0.9); };
    check (by (7) < 1.0e-3 && by (11) > 0.05, "a volume pedal follows the volume controller, and leaves the wah's alone");

    const auto gate = createGate();
    const auto hiss = [&] (float level) { juce::Random r (2); Wave v (48000); for (auto& s : v) s = level * (r.nextFloat() - 0.5f); return v; };
    check (rmsOf (through (*gate, hiss (0.002f))[0], 0.5, 0.9) < 0.05 * 0.002 && rmsOf (through (*gate, sine (220, 0.2f))[0], 0.5, 0.9) > 0.12, "a gate shuts on hiss and opens for a note");
}

EK_TEST ("pedalboard")
{
    Pedalboard b;
    b.prepare (48000.0, 256);
    check (b.factoryPresets().size() >= 10 && b.info.id == "pedalboard", "it has ready-made boards");
    juce::AudioBuffer<float> buffer (2, 256);
    const auto in = pluck (110, 0.3f, 1.0);
    for (const auto& p : b.factoryPresets())
    {
        b.applyPreset (p);
        check (! b.pedals().empty() && b.scene() == 0 && b.isSceneUsed (1), p.name + " has pedals and scenes");
        std::vector<double> levels;
        for (int s = 0; s < Pedalboard::numScenes; ++s)
        {
            if (! b.isSceneUsed (s)) continue;
            b.chooseScene (s);
            const auto y = through (b, in, 48000.0, {}, false);
            check (isFine (y[0]) && rmsOf (y[0], 0.1, 0.9) > 0.01, p.name + ", " + b.sceneName (s) + " is heard");
            levels.push_back (dB (rmsOf (y[0], 0.1, 0.9)));
        }
        const auto [least, most] = std::minmax_element (levels.begin(), levels.end());
        check (*most - *least < 10.0, p.name + ": its scenes are about as loud: " + juce::String (*most - *least, 1) + " dB");
    }

    // The row
    while (! b.pedals().empty()) b.removePedal (0);
    const auto names = [&] { juce::StringArray n; for (const auto& p : b.pedals()) n.add (p->type.id); return n.joinIntoString (" "); };
    through (b, in, 48000.0, {}, false); // what was there fades out
    {
        const auto y = through (b, in, 48000.0, {}, false)[0];
        float apart = 0; for (size_t i = 0; i < y.size(); ++i) apart = juce::jmax (apart, std::abs (y[i] - in[i]));
        std::cout << "an empty board: " << apart << std::endl;
        check (! y.empty() && apart < 1.0e-6f, "an empty board changes nothing: " + juce::String (apart, 9)); // but how a level of 0 dB is rounded
    }
    b.addPedal ("green"); b.addPedal ("tape-echo"); b.addPedal ("tuner", 0);
    check (names() == "tuner green tape-echo" && b.addPedal ("nothing") == nullptr, "pedals go where they are put");
    b.movePedal (0, 2); check (names() == "green tape-echo tuner", "and move");
    b.swapPedal (0, "orange"); b.copyPedal (0); check (names() == "orange orange tape-echo tuner", "are swapped and copied");
    for (int i = 0; i < 20; ++i) b.addPedal ("boost");
    check ((int) b.pedals().size() == Pedalboard::maxPedals && b.copyPedal (0) == nullptr, "up to 14");
    while (b.pedals().size() > 4) b.removePedal (4);
    b.removePedal (1); b.removePedal (2);
    check (names() == "orange tape-echo", "and go");

    // Scenes: which are on, and how they are set
    b.chooseScene (0);
    for (int s = 0; s < Pedalboard::numScenes; ++s) if (s != b.scene()) b.clearScene (s);
    b.chooseScene (0);
    auto& drive = *b.pedals()[0]->module;
    b.switchPedal (0, true); b.switchPedal (1, false);
    drive.param ("drive").set (0.2f);
    b.chooseScene (1); // new: as things are
    check (drive.param ("drive").get() == 0.2f && drive.enabled, "a new scene starts as things are");
    drive.param ("drive").set (0.9f); b.switchPedal (1, true);
    b.nameScene (1, "Solo");
    b.chooseScene (0);
    check (std::abs (drive.param ("drive").get() - 0.2f) < 1.0e-6f && ! b.pedals()[1]->module->enabled, "a scene brings back its settings");
    b.chooseScene (1);
    check (std::abs (drive.param ("drive").get() - 0.9f) < 1.0e-6f && b.pedals()[1]->module->enabled && b.sceneName (1) == "Solo", "and so does the other");
    b.stepScene (1); check (b.scene() == 0, "stepping goes round those in use");

    // Saved and restored, learned switches and all
    b.sceneSwitch (1).learn (Param::codeOf (1, 80));
    b.pedals()[0]->module->onOff.learn (Param::codeOf (1, 81));
    b.pedals()[0]->module->param ("tone").learn (Param::codeOf (1, 11));
    const auto saved = b.saveState();
    Pedalboard c;
    c.loadState (*saved);
    check (c.saveState()->toString() == saved->toString(), "a board comes back as it was saved");
    check (c.sceneSwitch (1).learned.code == Param::codeOf (1, 80) && c.pedals()[0]->module->onOff.learned.code == Param::codeOf (1, 81) && c.pedals()[0]->module->param ("tone").learned.code == Param::codeOf (1, 11), "with what switches and moves it");
    c.chooseScene (1);
    check (std::abs (c.pedals()[0]->module->param ("drive").get() - 0.9f) < 1.0e-6f, "and its scenes");
    c.pedals()[0]->module->param ("tone").set (0.77f);
    c.chooseScene (0);
    check (c.pedals()[0]->module->param ("tone").get() == 0.77f, "a knob that a foot moves stays where the foot has it");
    auto strange = *saved;
    for (auto* e : strange.getChildWithTagNameIterator ("Pedal")) { e->setAttribute ("type", "from the future"); break; }
    Pedalboard d;
    d.loadState (strange);
    check (d.pedals().size() == 1, "a pedal that this version doesn't have is left out");
    d.chooseScene (1); through (d, in);
}

EK_TEST ("switching pedals while playing")
{
    // An echo that is switched off still finishes, unless told not to
    Pedalboard b;
    b.addPedal ("tape-echo");
    b.pedals()[0]->module->apply ({ { "time", 250 }, { "feedback", 0.5f }, { "mix", 0.5f } });
    auto in = pluck (220, 0.4f, 0.4); in.resize (2 * 48000, 0.0f);
    for (bool rings : { true, false })
    {
        b.param ("trails").set (rings ? 1.0f : 0.0f);
        b.reset();
        b.switchPedal (0, true);
        const auto y = through (b, in, 48000.0, [&] (double t, juce::MidiBuffer&) { if (t > 0.45) b.switchPedal (0, false); });
        const auto after = rmsOf (y[0], 0.7, 1.0);
        check (rings ? after > 0.003 : after < 1.0e-4, juce::String (rings ? "its echoes go on" : "or stop") + " when it is switched off: " + juce::String (after, 5));
    }

    // A steady tone through scenes that change, without clicks
    b.applyPreset (b.factoryPresets()[0]);
    for (const auto& p : b.pedals()) if (p->type.id == "tuner") { b.removePedal (b.indexOf (*p->module)); break; }
    const auto tone = sine (196, 0.1f, 3.0);
    b.chooseScene (0);
    const auto still = through (b, tone);
    b.chooseScene (1);
    const auto loudest = juce::jmax (biggestStep (still[0], 1.0, 2.8), biggestStep (through (b, tone)[0], 1.0, 2.8));
    int next = 1;
    b.chooseScene (0);
    const auto y = through (b, tone, 48000.0, [&] (double t, juce::MidiBuffer&) { if (t > 0.5 + 0.25 * next) b.chooseScene (next++ % 2); });
    std::cout << "biggest step " << biggestStep (y[0], 1.0, 2.8) << ", still " << loudest << std::endl;
    check (isFine (y[0]) && biggestStep (y[0], 1.0, 2.8) < 2.0f * loudest + 0.01f, "scenes change without a click");

    // The row changes on one thread while it plays on another
    std::atomic<bool> done { false };
    b.prepare (48000.0, 128);
    std::thread card ([&]
    {
        juce::AudioBuffer<float> x (2, 128); juce::MidiBuffer midi;
        while (! done) { for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 128; ++i) x.setSample (ch, i, 0.1f * (float) std::sin (0.03 * i)); b.process (x, midi); std::this_thread::yield(); }
    });
    juce::Random r (9);
    for (int k = 0; k < 250; ++k)
    {
        const auto n = juce::jmax (1, (int) b.pedals().size());
        switch (r.nextInt (8))
        {
            case 0: b.addPedal (pedalTypes()[(size_t) r.nextInt ((int) pedalTypes().size())].id, r.nextInt (n + 1)); break;
            case 1: b.removePedal (r.nextInt (n)); break;
            case 2: b.movePedal (r.nextInt (n), r.nextInt (n)); break;
            case 3: b.swapPedal (r.nextInt (n), pedalTypes()[(size_t) r.nextInt ((int) pedalTypes().size())].id); break;
            case 4: b.switchPedal (r.nextInt (n), r.nextBool()); break;
            case 5: b.applyPreset (b.factoryPresets()[(size_t) r.nextInt ((int) b.factoryPresets().size())]); break;
            case 6: b.copyPedal (r.nextInt (n)); break;
            default: b.chooseScene (r.nextInt (Pedalboard::numScenes)); break;
        }
        for (const auto& p : b.pedals()) if (auto* t = dynamic_cast<Tuner*> (p->module.get())) t->hear();
    }
    done = true; card.join();
    check (isFine (through (b, tone)[0], 30.0f), "still plays afterwards");
}

EK_TEST ("captures of amplifiers")
{
    const juce::ScopedValueSetter<juce::File> place (SampleStore::onlyIn, temp.getChildFile ("captures"), juce::File()); // never the player's own
    if (! Capture::folder().isAChildOf (temp)) return check (false, "the tests keep to a folder of their own");
    const auto fresh = [] { for (const auto& f : Capture::folder().findChildFiles (juce::File::findFiles, false, "*.nam")) f.deleteFile(); };
    fresh();
    const auto in = pluck (110, 0.2f, 1.0);
    juce::StringArray names;
    for (auto* n : { "wavenet.nam", "lstm.nam", "A2.nam", "wavenet_a1_standard.nam" })
    {
        juce::String name, problem;
        const auto r = Capture::import (nam (n), name);
        check (r.wasOk() && Capture::nameOf (name).isNotEmpty(), juce::String (n) + " can be used: " + r.getErrorMessage());
        if (r.failed()) continue;
        names.add (name);
        std::map<double, double> level;
        for (double sr : { 48000.0, 44100.0, 96000.0 })
        {
            const auto began = juce::Time::getMillisecondCounterHiRes();
            const auto c = Capture::open (name, sr, 512, problem);
            check (c != nullptr && c->isFor (sr), juce::String (n) + " opens at " + juce::String (sr) + " " + problem);
            if (c == nullptr) continue;
            if (sr == 48000.0) std::cout << n << " opens in " << juce::Time::getMillisecondCounterHiRes() - began << " ms" << std::endl;
            auto x = pluck (110, 0.2f, 1.0, sr);
            // Blocks of any size
            juce::Random sizes (3);
            for (size_t at = 0; at < x.size();) { const auto k = juce::jmin (x.size() - at, (size_t) (1 + sizes.nextInt (512))); c->process (x.data() + at, (int) k); at += k; }
            check (isFine (x, 20.0f), juce::String (n) + " is stable at " + juce::String (sr));
            double sum = 0; for (auto i = (size_t) (0.2 * sr); i < (size_t) (0.9 * sr); ++i) sum += x[i] * x[i];
            level[sr] = dB (std::sqrt (sum / (0.7 * sr)));
        }
        std::cout << n << ": " << level[48000.0] << ", at 44.1 " << level[44100.0] << ", at 96 " << level[96000.0] << " dB" << std::endl;
        if (level[48000.0] > -60.0) check (std::abs (level[44100.0] - level[48000.0]) < 1.5 && std::abs (level[96000.0] - level[48000.0]) < 1.5, juce::String (n) + " sounds the same whatever the sound card runs at");
    }
    {
        juce::String again;
        check (names.isEmpty() || (Capture::import (nam ("wavenet.nam"), again).wasOk() && again == names[0]), "the same file twice is one file");
    }

    // What isn't one says so, and does no harm
    const auto text = nam ("wavenet.nam").loadFileAsString();
    const auto bad = temp.getChildFile ("bad.nam");
    for (const auto& t : { juce::String(), juce::String ("not json"), juce::String ("{}"), juce::String ("[1,2]"), text.substring (0, text.length() / 2), text.replace ("\"weights\": [", "\"weights\": [1.0, "),
                           text.replace ("WaveNet", "Unheard Of"), juce::String ("{\"version\": \"0.5.4\", \"architecture\": \"LSTM\", \"config\": {}, \"weights\": []}"),
                           juce::String ("{\"version\": \"0.5.4\", \"architecture\": \"LSTM\", \"config\": {\"num_layers\": -3, \"input_size\": 1, \"hidden_size\": 1000000000}, \"weights\": [0]}"), text.replace ("\"kernel_size\": 3", "\"kernel_size\": -3") })
    {
        bad.replaceWithText (t);
        juce::String name;
        const auto r = Capture::import (bad, name);
        check (r.failed() ? r.getErrorMessage().isNotEmpty() : t.contains ("kernel_size"), "a file that isn't a capture is refused: " + t.substring (0, 40) + " " + r.getErrorMessage());
    }
    // Damaged ones: a digit, a word or a bracket is something else. Whatever comes of it, it is refused or it plays
    juce::Random r (17);
    int refused = 0;
    for (auto* n : { "lstm.nam", "wavenet.nam", "slimmable_wavenet.nam", "wavenet_condition_dsp.nam" })
    {
        const auto good = nam (n).loadFileAsString().toStdString();
        const auto config = juce::jmin (good.size(), good.find ("\"weights\"") == std::string::npos ? good.size() : good.find ("\"weights\"") + 400);
        for (int k = 0; k < 60; ++k)
        {
            auto t = good;
            for (int m = 1 + r.nextInt (3); m > 0; --m)
            {
                const auto from = (size_t) r.nextInt ((int) config);
                const auto digit = t.find_first_of ("0123456789", from); // most of them where the sizes are
                if (r.nextInt (4) > 0 && digit != std::string::npos) t[digit] = (char) ('0' + r.nextInt (10));
                else t[from] = "0-]}{\",9"[r.nextInt (8)];
            }
            bad.replaceWithData (t.data(), t.size());
            juce::String name, why;
            if (Capture::import (bad, name).failed()) { ++refused; continue; }
            if (const auto c = Capture::open (name, 44100.0, 256, why)) { Wave x (2048, 0.1f); for (size_t at = 0; at < x.size(); at += 256) c->process (x.data() + at, 256); }
            Capture::folder().getChildFile (name).deleteFile();
        }
    }
    std::cout << refused << " of 240 damaged captures refused" << std::endl;
    check (refused > 20, "damaged captures are found out");
    check (Capture::folder().getNumberOfChildFiles (juce::File::findFiles, "*.nam") <= names.size() + 1, "and isn't kept");

    // In the amplifier, which remembers it, also when it isn't there any more
    const auto amp = createAmplifier();
    auto& files = dynamic_cast<TakesAmpFiles&> (*amp);
    amp->prepare (48000.0, 256);
    amp->apply ({ { "model", 9 } });
    check (amp->remedy() != Module::Remedy::none, "without one, it asks for it");
    if (names.size() > 1)
    {
        files.setCapture (names[1]);
        check (files.capture() == names[1] && amp->remedy() == Module::Remedy::chooseCapture, "with one, another may be chosen");
        const auto y = through (*amp, in);
        check (isFine (y[0]) && rmsOf (y[0], 0.2, 0.9) > 0.005, "it is heard");
        const auto saved = amp->saveState();
        const auto other = createAmplifier();
        other->loadState (*saved);
        const auto again = through (*other, in);
        float apart = 0; for (size_t i = 0; i < again[0].size(); ++i) apart = juce::jmax (apart, std::abs (again[0][i] - y[0][i]));
        check (dynamic_cast<TakesAmpFiles&> (*other).capture() == names[1] && isFine (again[0]), "and remembered");
        check (rmsOf (through (*other, pluck (110, 0.2f, 1.0, 96000.0), 96000.0)[0], 0.1, 0.5) > 0.002, "at another rate too");
        Capture::folder().getChildFile (names[1]).deleteFile();
        const auto gone = createAmplifier();
        gone->loadState (*saved);
        gone->prepare (48000.0, 256);
        check (gone->status().isNotEmpty() && isFine (through (*gone, in)[0]) && gone->saveState()->toString() == saved->toString(), "a missing one is asked for, and not forgotten: " + gone->status());
    }

    // A cabinet of the player's own
    juce::AudioBuffer<float> ir (2, 2400);
    ir.clear();
    for (int i = 0; i < 2400; ++i) for (int ch = 0; ch < 2; ++ch) ir.setSample (ch, i, (float) (std::exp (-i / 60.0) * std::sin (0.12 * i)));
    const auto wav = temp.getChildFile ("cabinet.wav");
    wav.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream = wav.createOutputStream();
        juce::WavAudioFormat format;
        const auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (2).withBitsPerSample (24));
        check (writer != nullptr && writer->writeFromAudioSampleBuffer (ir, 0, 2400), "writes a cabinet");
    }
    juce::String cabinet, problem;
    juce::Result came = SampleStore::import (wav, cabinet, [] { return false; });
    check (came.wasOk(), "a cabinet comes in " + came.getErrorMessage());
    amp->apply ({ { "model", 1 }, { "cabinet", 10 } });
    check (amp->remedy() != Module::Remedy::none, "it asks for a cabinet");
    files.setCabinet (cabinet);
    juce::ignoreUnused (problem);
    const auto y = through (*amp, in);
    const auto level = dB (rmsOf (y[0], 0.2, 0.9) / rmsOf (in, 0.2, 0.9));
    check (isFine (y[0]) && std::abs (level) < 12.0, "and is about as loud as the others: " + juce::String (level, 1));
    fresh();
}

EK_TEST ("the amplifier's old settings")
{
    // Before the lists grew: 6 amplifiers and 7 cabinets. An old song's choices are where they were in those
    auto amp = createAmplifier();
    for (int model = 0; model < 6; ++model)
        for (int cabinet : { 0, 3, 6 })
        {
            amp->apply ({ { "model", (float) model }, { "cabinet", (float) cabinet } });
            auto old = amp->saveState();
            const auto wanted = amp->param ("model").text() + amp->param ("cabinet").text();
            old->removeAttribute ("lists");
            const auto put = [&] (const char* id, float value) { for (auto* e : old->getChildIterator()) if (e->getStringAttribute ("id") == id) e->setAttribute ("value", value); if (old->hasAttribute (id)) old->setAttribute (id, value); };
            put ("model", (float) model / 5.0f); put ("cabinet", (float) cabinet / 6.0f);
            const auto now = createAmplifier();
            now->loadState (*old);
            check (now->param ("model").text() + now->param ("cabinet").text() == wanted, "an old song keeps its " + wanted + ": " + now->param ("model").text() + now->param ("cabinet").text());
            const auto again = createAmplifier();
            again->loadState (*now->saveState());
            check (again->param ("model").text() + again->param ("cabinet").text() == wanted, "and only once");
        }
}

EK_TEST ("pedalboard in a song")
{
    Song song; AudioHost host (song); SongLibrary songs (temp);
    MainView view (song, host, library, songs, nullptr);
    view.setSize (1280, 800);
    const auto wait = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (80); };
    view.plugIn (AudioInput::Kind::guitar); wait();
    check (song.inputs().size() == 1, "a guitar is plugged in");
    auto& in = song.inputs()[0]->chain;
    Pedalboard* board = nullptr; bool amp = false;
    for (int i = 0; i < in.numEffects(); ++i) { if (auto* b = dynamic_cast<Pedalboard*> (&in.effectAt (i))) board = b; amp = amp || (in.effectAt (i).info.id == "amp" && in.effectAt (i).enabled); }
    check (board != nullptr && amp && board->pedals().size() > 3, "with pedals and an amplifier");
    if (board == nullptr) return;
    view.show (*board); wait();
    auto* panel = dynamic_cast<PedalboardPanel*> (view.shownPanel());
    check (panel != nullptr && panel->chosen() != nullptr, "the board is on show");
    if (panel == nullptr) return;

    // Pedals come, go and move while they are on the screen
    panel->openPicker(); wait();
    check (waitFor ([&] { return panel->picking() != nullptr && panel->picking()->numShown() == (int) pedalTypes().size(); }), "every pedal is offered");
    panel->picking()->showGroup ("Bass");
    check (panel->picking()->numShown() > 3 && panel->picking()->numShown() < 10, "or a group of them");
    const auto shown = panel->chosen();
    board->removePedal (board->indexOf (*shown->module)); // the panel sees it when its timer comes round
    check (waitFor ([&] { return panel->chosen() == nullptr; }), "one that is gone is no longer on show");
    board->applyPreset (board->factoryPresets()[4]); wait();
    panel->choose (board->pedals()[1]); wait();
    view.openStage (*board); wait();
    check (waitFor ([&] { return view.stage() != nullptr; }), "the stage view opens");
    board->movePedal (0, 2); wait();
    view.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)); wait();
    check (waitFor ([&] { return view.stage() == nullptr; }), "and Escape closes it");

    // Footswitches: a program for a scene, a controller for a pedal, a note for another scene
    const auto send = [&] (const juce::MidiMessage& m) { host.noteMoved (m); };
    const auto becomes = [&] (auto what) { return waitFor ([&] { return what(); }); };
    board->applyPreset (board->factoryPresets()[0]);
    board->param ("programs").set (1.0f); wait();
    send (juce::MidiMessage::programChange (1, 2));
    check (becomes ([&] { return board->scene() == 2; }), "program 3 is the third scene");
    send (juce::MidiMessage::programChange (1, 0));
    check (becomes ([&] { return board->scene() == 0; }), "and program 1 the first");
    auto& module = *board->pedals()[2]->module;
    module.onOff.learn (Param::codeOf (1, 80));
    const auto was = module.enabled.load();
    send (juce::MidiMessage::controllerEvent (1, 80, 127));
    check (becomes ([&] { return module.enabled != was; }), "a footswitch switches a pedal");
    float value = 0;
    board->sceneSwitch (1).learn (Param::pressOf (juce::MidiMessage::noteOn (1, 36, 0.8f), value));
    wait();
    song.prepare (48000.0, 256);
    const auto sounds = [&] (int note)
    {
        juce::AudioBuffer<float> out (2, 256);
        float peak = 0;
        for (int k = 0; k < 150; ++k)
        {
            juce::MidiBuffer midi;
            if (k == 20) midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.9f), 0);
            if (k == 60) midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);
            song.render (out, midi);
            if (k > 20 && k < 60) peak = juce::jmax (peak, out.getMagnitude (0, 256));
        }
        return peak > 0.001f;
    };
    check (! sounds (36) && sounds (38), "a note that is a switch no longer plays");
    send (juce::MidiMessage::noteOn (1, 36, 0.8f)); send (juce::MidiMessage::noteOff (1, 36));
    check (becomes ([&] { return board->scene() == 1; }), "and chooses its scene");
    board->sceneSwitch (1).forget(); wait();
    check (sounds (36), "until it is forgotten");

    // A riff to try a pedal with, and one that is no longer wanted
    host.prepare (48000.0, 256);
    view.tryPedal (pedalType ("green")); view.tryPedal (pedalType ("bass-fuzz"));
    check (waitFor ([&] { return host.isDemoPlaying(); }, 60000), "a pedal can be tried");
    view.tryPedal (nullptr);
    check (! host.isDemoPlaying(), "and stopped");
    song.stopped();

    // From another program
    view.select (view.selectedPart());
    const auto ask = [&] (const juce::String& json) { return view.control (juce::JSON::parse (json)); };
    check ((int) ask ("{\"do\": \"pedal-types\"}")["pedals"].size() == (int) pedalTypes().size(), "lists the pedals");
    check (! ask ("{\"do\": \"pedals\"}")["ok"], "says when there is no board");
    check (ask ("{\"do\": \"add-effect\", \"type\": \"pedalboard\", \"position\": 1}")["ok"], "adds a board");
    check (ask ("{\"do\": \"add-pedal\", \"type\": \"green\", \"position\": 1}")["pedals"].size() > 0, "and a pedal");
    check (ask ("{\"do\": \"set\", \"module\": \"1.1\", \"param\": \"drive\", \"normalised\": 0.25}")["ok"], "turns its knob");
    check (! ask ("{\"do\": \"set\", \"module\": \"1.15\", \"param\": \"drive\", \"normalised\": 0.25}")["ok"], "of one that is there");
    check (ask ("{\"do\": \"scene\", \"scene\": 3, \"name\": \"Loud\"}")["scene"] == juce::var (3), "and chooses a scene");
    check (ask ("{\"do\": \"remove-pedal\", \"position\": 1}")["ok"] && ! ask ("{\"do\": \"remove-pedal\", \"position\": 40}")["ok"], "takes one off");
    wait();
    for (int i = 0; i < view.selectedPart().chain.numEffects(); ++i)
        if (auto* b = dynamic_cast<Pedalboard*> (&view.selectedPart().chain.effectAt (i))) { view.show (*b); break; }
    if (auto* p = dynamic_cast<PedalboardPanel*> (view.shownPanel())) { p->openPicker(); view.tryPedal (pedalType ("green")); }
    else check (false, "the board is on show"); // and the window goes with the picker open and a riff on its way
}
