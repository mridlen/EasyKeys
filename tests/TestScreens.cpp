// The screens, without a display, and control from outside.

#include "Tests.h"
#include "effects/Pedalboard.h"
#include "ui/PedalboardPanel.h"

EK_TEST ("MIDI learn")
{
    const auto cc = [] (int c, int v, int channel = 1) { return juce::MidiMessage::controllerEvent (channel, c, v); };
    {
        float v = -1;
        check (Param::codeOf (cc (7, 127), v) == Param::codeOf (1, 7) && v == 1.0f, "a volume slider");
        check (Param::codeOf (cc (123, 0), v) < 0 && Param::codeOf (juce::MidiMessage::noteOn (1, 60, 1.0f), v) < 0, "commands and keys aren't learned");
        check (Param::codeOf (cc (64, 127), v) == Param::codeOf (1, 64) && Param::isSustainPedal (Param::codeOf (1, 64)) && ! Param::isSustainPedal (Param::codeOf (1, 7)), "the sustain pedal is, for buttons and switches");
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
    PatchLibrary sounds (temp.getChildFile ("learn-sounds"));
    MainView view (song, host, sounds, songs, nullptr);
    // For that long by the clock: on macOS a console program's runDispatchLoopUntil() can return at once,
    // before the screen has looked at the controllers
    // And until it has looked, however late a busy machine is: 30 times a second, so at least once between two turns of something slower
    struct Looks : juce::Timer { int count = 0; void timerCallback() override { ++count; } } looks;
    looks.startTimer (40);
    const auto turn = [&looks] (int ms)
    {
        const auto start = juce::Time::getMillisecondCounterHiRes();
        const auto before = looks.count;
        const auto since = [start] { return juce::Time::getMillisecondCounterHiRes() - start; };
        while (since() < ms || (looks.count < before + 2 && since() < 5000.0)) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    };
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
    check (waitFor ([&] { return volume.learned.code == Param::codeOf (1, 7) && learn.message().contains ("Volume (CC 7)"); }), "connects: " + learn.message());
    sweep (7, 100);
    check (std::abs (volume.get() - 100.0f / 127.0f) < 0.001f, "and moves it");
    host.noteMoved (cc (7, 100, 2)); sweep (74, 5);
    check (std::abs (volume.get() - 100.0f / 127.0f) < 0.001f, "other controllers don't");

    // One slider for two things at once
    auto* main = find (view, host.mainVolume);
    check (main != nullptr, "the main volume can be connected");
    learn.choose (main);
    host.noteMoved (cc (7, 0));
    waitFor ([&] { return host.mainVolume.learned.code == Param::codeOf (1, 7) && learn.message().contains ("also moves Volume"); });
    check (host.mainVolume.learned.code == Param::codeOf (1, 7) && learn.message().contains ("also moves Volume"), "says what else it moves: " + learn.message());
    learn.close();
    sweep (7, 64);
    waitFor ([&] { return std::abs (host.mainVolume.get() - 64.0f / 127.0f) < 0.001f && std::abs (volume.get() - 64.0f / 127.0f) < 0.001f; });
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

    // The sustain pedal as a footswitch
    const auto pedal = [&] (int v) { host.receive (cc (64, v)); turn (60); };
    view.selectLayout (0);
    auto& first = view.selectedPart();
    juce::Component* firstKnob = nullptr;
    for (int page = 0; page < (int) first.chain.wave().panel().size() && firstKnob == nullptr; ++page)
    {
        view.show (first.chain.wave(), page);
        firstKnob = find (view, first.chain.wave().param ("volume"));
    }
    learn.open (firstKnob);
    pedal (127); pedal (0);
    check (! Param::isSustainPedal (first.chain.wave().param ("volume").learned.code) && ! host.pedalIsSwitch, "a knob doesn't take the sustain pedal, which sustains as before");
    auto* nextButton = find (view, view.stepParam (1));
    check (nextButton != nullptr, "Next is on screen");
    learn.choose (nextButton);
    pedal (127);
    learn.close();
    pedal (0);
    check (waitFor ([&] { return view.stepParam (1).learned.code == Param::codeOf (1, 64) && host.pedalIsSwitch; }), "Next can follow it, and then it doesn't sustain");
    host.hasQueued(); // what it let go of
    const auto layoutBefore = song.indexOf (song.current());
    host.receive (cc (64, 127));
    check (! host.hasQueued(), "nothing of it reaches the sounds");
    host.receive (cc (1, 10));
    check (host.hasQueued(), "unlike the rest of the keyboard");
    host.receive (cc (64, 0)); turn (60);
    check (waitFor ([&] { return song.indexOf (song.current()) == layoutBefore + 1; }), "a press steps on");

    auto& fx = view.selectedPart().chain.effectAt (0);
    view.show (fx);
    auto* lamp = find (view, fx.onOff);
    check (lamp != nullptr, "an effect's switch can be connected");
    learn.open (lamp);
    pedal (127);
    learn.close();
    pedal (0);
    const auto wasOn = fx.enabled.load();
    pedal (127);
    waitFor ([&] { return fx.onOff.learned.code == Param::codeOf (1, 64) && fx.enabled != wasOn; });
    check (fx.onOff.learned.code == Param::codeOf (1, 64) && fx.enabled != wasOn, "and the pedal switches it");
    pedal (0);
    check (fx.enabled != wasOn, "once for each press");
    check (fx.saveState()->hasAttribute ("onCc"), "which is kept with the sound");
    {
        auto copy = view.selectedPart().chain.effectAt (0).saveState();
        fx.forgetLearned();
        check (fx.onOff.learned.code < 0, "it can be forgotten");
        fx.loadState (*copy);
        check (fx.onOff.learned.code == Param::codeOf (1, 64), "and comes back with it");
    }
    auto* arp = view.selectedPart().chain.arpeggiator();
    arp->param ("hold").learn (Param::codeOf (1, 21));
    host.noteMoved (cc (21, 127)); turn (60); host.noteMoved (cc (21, 0)); turn (60);
    check (waitFor ([&] { return arp->param ("hold").isOn(); }), "the arpeggiator's hold follows a button");
    arp->param ("hold").forget(); arp->param ("hold").set (0.0f);

    view.stepParam (1).forget();
    fx.onOff.forget();
    check (waitFor ([&] { return ! host.pedalIsSwitch; }), "with nothing following it, the pedal sustains again");
}

EK_TEST ("every knob is whole on every panel")
{
    Song song; AudioHost host (song); SongLibrary songs (temp);
    MainView view (song, host, library, songs, nullptr);
    view.setSize (1280, 800);
    auto& c = view.selectedPart().chain;
    // Each knob is a knob's height, wide enough to be a knob and not a dot, and inside what holds it
    std::function<void (juce::Component&, const juce::String&)> inspect = [&] (juce::Component& parent, const juce::String& where)
    {
        for (auto* child : parent.getChildren())
        {
            if (! child->isVisible()) continue;
            if (dynamic_cast<Knob*> (child) != nullptr)
            {
                const auto b = child->getBounds();
                // Its dial is as wide as it can be above the 20 pixels of its name; squeezed to a line, it is a dot of 4
                const auto dial = juce::jmin (b.getWidth(), b.getHeight() - 20) - 6;
                check (dial >= 24 && b.getHeight() >= Knob::height - 20 && parent.getLocalBounds().contains (b),
                       where + ": " + child->getTitle() + " is a whole knob " + b.toString());
            }
            else if (dynamic_cast<Switch*> (child) != nullptr || dynamic_cast<Selector*> (child) != nullptr)
                check (parent.getLocalBounds().contains (child->getBounds()) && child->getHeight() >= 24 && child->getWidth() >= 26, where + ": there is room for " + child->getTitle() + " " + child->getBounds().toString());
            else inspect (*child, where);
        }
    };
    juce::String when;
    const auto look = [&] (Module& m, int page)
    {
        view.show (m, page);
        inspect (view, m.info.id + " page " + juce::String (page + 1) + when); // at once: the chain's strip soon goes back to the instrument that plays
        juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
    };
    for (const auto tracked : { false, true }) // a backing track's bar takes height from the panel
    {
        if (tracked) { view.setTrack (temp.getChildFile ("not there.wav")); when = ", with a backing track"; }
        for (Module* m : std::initializer_list<Module*> { &c.synth(), &c.sampler(), &c.fm(), &c.vocoder(), &c.organ(), &c.ladder(), &c.clav(),
                                                         &c.wave(), &c.supersaw(), &c.bassLine(), &c.monoSynth(), &c.vintagePoly(),
                                                         &c.fmMatrix(), &c.grandPoly(), &c.morphLead(), &c.hyperSynth(), &c.patchSynth(),
                                                         &c.pinSynth(), &c.duoSynth(), &c.atomic(), &c.binaural(), &c.computerChip(), &c.console8(), &c.console16(), &c.pipeOrgan(), &c.piano(), &c.guitar(), &c.bass(), &c.voice(), &c.player() })
            for (int p = 0; p < (int) m->panel().size(); ++p) look (*m, p);
        for (const auto& later : laterInstruments()) { auto* m = c.instrumentWithId (later.id); for (int p = 0; p < (int) m->panel().size(); ++p) look (*m, p); }
        const auto before = c.saveState();
        while (c.numEffects() > 0) c.removeEffect (0);
        for (auto& t : Chain::effectTypes())
        {
            if (t.id == "plugin-effect") continue;
            if (c.numEffects() == Chain::maxEffects) c.removeEffect (0);
            if (auto* e = c.addEffect (t.id, c.numEffects()))
                for (int p = 0; p < (int) e->panel().size(); ++p) look (*e, p);
        }
        // Every pedal on a board, with the knobs that it shows and all its others
        while (c.numEffects() > 0) c.removeEffect (0);
        auto& board = dynamic_cast<Pedalboard&> (*c.addEffect ("pedalboard", 0));
        for (const auto& t : pedalTypes())
        {
            while (! board.pedals().empty()) board.removePedal (0);
            const auto p = board.addPedal (t.id);
            view.show (board, 0);
            auto* shown = dynamic_cast<PedalboardPanel*> (view.shownPanel());
            check (shown != nullptr && p != nullptr, t.name + " is on show");
            if (shown == nullptr || p == nullptr) continue;
            const auto pages = PedalboardPanel::pagesOf (*p);
            for (int n = 0; n < (int) pages.size(); ++n)
            {
                shown->choose (p);
                shown->knobsPanel()->showPage (n);
                inspect (*shown, "pedal " + t.name + " page " + juce::String (n + 1) + when);
                for (const auto& r : pages[(size_t) n].rows) for (const auto& s : r) for (const auto& row : s.lines) for (const auto& k : row)
                    check (p->module->findParam (k.param) != nullptr, t.name + " has the knob " + k.param);
            }
        }
        c.loadState (*before);
    }
}

EK_TEST ("keysplit and mixer on screen")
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

EK_TEST ("control by other programs")
{
    const auto folder = temp.getChildFile ("control");
    PatchLibrary lib (folder.getChildFile ("Sounds"));
    Song song; AudioHost host (song); SongLibrary songs (folder.getChildFile ("Songs"));
    MainView view (song, host, lib, songs, nullptr);
    view.setSize (1280, 800);
    const auto ask = [&] (const juce::String& json) { juce::var v; juce::JSON::parse (json, v); return view.control (v); };
    const auto ok = [&] (const juce::String& json) { const auto r = ask (json); if (! (bool) r["ok"]) std::cout << "  " << json << ": " << r["error"].toString() << std::endl; return (bool) r["ok"]; };
    check (! view.controlAllowed(), "off until the player allows it");

    auto r = ask (R"({"do": "status"})");
    check (r["ok"] && r["parts"].size() == 1 && r["layouts"].size() == 1, "says what is there");
    check (ask (R"({"do": "help"})")["commands"].size() > 10 && ! ask (R"({"do": "fly"})")["ok"], "says what it can do, and refuses what it can't");
    check (ok (R"({"do": "play-sound", "name": "Low Drone"})") && view.selectedPart().chain.instrument().info.id == "pin" && view.selectedPart().soundName == "Low Drone",
           "plays a sound by its name");
    check (ask (R"({"do": "sounds", "instrument": "Pin Synth"})")["found"] == juce::var ((int) pinSynthSounds().size()), "lists the sounds of an instrument");
    check (ok (R"({"do": "set", "param": "cutoff", "value": 800})") && std::abs (view.selectedPart().chain.instrument().param ("cutoff").natural() - 800.0f) < 5.0f,
           "sets a knob in the units on the panel");
    check (ok (R"({"do": "set", "param": "mode", "value": "Legato"})") && view.selectedPart().chain.instrument().param ("mode").choiceIndex() == 2, "a choice by its name");
    check (ok (R"({"do": "set", "param": "drone", "value": false})") && ! view.selectedPart().chain.instrument().param ("drone").isOn(), "a switch");
    check (! ask (R"({"do": "set", "param": "nonsense", "value": 1})")["ok"] && ! ask (R"({"do": "set", "param": "cutoff", "value": "loud"})")["ok"], "nonsense is refused");
    check (ok (R"({"do": "set", "module": "song", "param": "tempo", "value": 133})") && song.tempo.natural() == 133.0f, "the song's tempo");
    check (ok (R"({"do": "set", "module": "part", "param": "low", "value": 36})") && view.selectedPart().lowKey() == 36, "a part's keys");
    check (view.isEdited(), "the song shows that it has changed");

    const auto effects = view.selectedPart().chain.numEffects();
    check (ok (R"({"do": "add-effect", "type": "delay"})") && view.selectedPart().chain.numEffects() == effects + 1
           && ask (R"({"do": "modules"})")["modules"].size() == effects + 4, "adds an effect");
    {
        const auto added = juce::String (effects + 1);
        const auto first = ask ("{\"do\": \"params\", \"module\": " + added + "}")["params"][0]["id"].toString();
        check (first.isNotEmpty() && ok ("{\"do\": \"set\", \"module\": " + added + ", \"param\": \"" + first + "\", \"normalised\": 0.25}")
               && std::abs (view.selectedPart().chain.effectAt (effects).param (first).get() - 0.25f) < 0.01f, "sets an effect's settings");
    }
    check (ok ("{\"do\": \"switch\", \"module\": " + juce::String (effects + 1) + ", \"on\": false}") && ! view.selectedPart().chain.effectAt (effects).enabled, "switches it off");
    check (ok ("{\"do\": \"remove-effect\", \"position\": " + juce::String (effects + 1) + "}") && view.selectedPart().chain.numEffects() == effects, "and takes it out");

    check (ok (R"({"do": "add-part", "where": "left"})") && song.current().keysplit.parts().size() == 2, "adds a part");
    {
        auto* second = song.current().keysplit.parts()[1];
        check (ok (R"({"do": "move-part", "part": 2, "to": 1})") && song.current().keysplit.parts()[0] == second
                   && ! ask (R"({"do": "move-part", "to": 3})")["ok"], "moves a part, but only to a place there is");
    }
    check (ok (R"({"do": "remove-part", "part": 1})") && song.current().keysplit.parts().size() == 1 && ! ask (R"({"do": "remove-part", "part": 1})")["ok"], "removes one, but not the last");
    check (ok (R"({"do": "add-layout"})") && song.layouts().size() == 2 && &song.current() == song.layouts()[1], "adds a layout");
    check (ok (R"({"do": "rename-layout", "name": "Chorus"})") && song.layouts()[1]->name == "Chorus", "renames it");
    check (ok (R"({"do": "move-layout", "to": 1})") && song.layouts()[0]->name == "Chorus", "moves it");
    check (ok (R"({"do": "select-layout", "layout": 2})") && &song.current() == song.layouts()[1], "selects one");
    check (ok (R"({"do": "remove-layout", "layout": 1})") && song.layouts().size() == 1 && song.layouts()[0]->name != "Chorus", "removes one");

    check (ok (R"({"do": "save-sound", "name": "Mine"})") && lib.exists ("Mine", false) && view.selectedPart().soundName == "Mine", "saves a sound");
    check (ok (R"({"do": "save-preset", "name": "Dark"})") && ! ask (R"({"do": "save-preset", "name": "Dark"})")["ok"]
           && ok (R"({"do": "save-preset", "name": "Dark", "replace": true})"), "saves a preset, and only replaces one when told to");
    check (ask (R"({"do": "presets"})")["presets"].size() == 1 && ok (R"({"do": "load-preset", "name": "Dark"})"), "lists and loads presets");

    check (! ask (R"({"do": "new-song"})")["ok"], "won't throw away changes unless told to");
    check (ok (R"({"do": "save-song", "name": "Controlled"})") && songs.exists ("Controlled") && ! view.isEdited(), "saves the song");
    check (ok (R"({"do": "new-song"})") && song.name.isEmpty(), "starts a new one");
    check (ok (R"({"do": "open-song", "name": "Controlled"})") && song.name == "Controlled" && song.tempo.natural() == 133.0f, "opens a song");
    check (ask (R"({"do": "songs"})")["songs"].size() == 1, "lists the songs");

{
    // Over the network: only from this computer, only with the key, and the key's file goes when it stops
    const auto info = temp.getChildFile ("control-test.json");
    ControlServer server (info, [] (const juce::var& r)
    {
        juce::DynamicObject::Ptr o = new juce::DynamicObject();
        o->setProperty ("heard", r["do"]);
        return juce::var (o.get());
    });
    check (server.start().wasOk() && info.existsAsFile() && server.port() > 0, "starts, and says where");
   #if ! JUCE_WINDOWS
    struct stat st {};
    check (::stat (info.getFullPathName().toRawUTF8(), &st) == 0 && (st.st_mode & 077) == 0, "only this user can read the key");
   #endif
    const auto where = juce::JSON::parse (info);
    const auto key = where["key"].toString();
    check (key.length() == 64 && key.containsOnly ("0123456789abcdef") && (int) where["port"] == server.port(), "a long random key");
    const auto send = [&] (const juce::String& line)
    {
        juce::StreamingSocket s;
        juce::String got;
        if (! s.connect ("127.0.0.1", server.port(), 3000)) return got;
        const auto bytes = line.toStdString() + "\n";
        s.write (bytes.data(), (int) bytes.size());
        waitFor ([&]
        {
            if (s.waitUntilReady (true, 0) == 1)
            {
                char b[4096];
                const auto n = s.read (b, (int) sizeof (b), false);
                if (n <= 0) return true;
                got += juce::String::fromUTF8 (b, n);
            }
            return got.endsWith ("\n");
        }, 10000);
        return got;
    };
    auto reply = juce::JSON::parse (send ("{\"key\": \"" + key + "\", \"do\": \"hello\"}"));
    check (reply["ok"] && reply["heard"] == juce::var ("hello"), "answers with the key");
    reply = juce::JSON::parse (send ("{\"key\": \"" + key.replaceCharacter (key[0], key[0] == 'a' ? 'b' : 'a') + "\", \"do\": \"hello\"}"));
    check (! reply["ok"] && reply["heard"].isVoid(), "not without it");
    check (! juce::JSON::parse (send ("GET / HTTP/1.1"))["ok"], "nor to a web page");
    for (int i = 0; i < 20; ++i)
    {
        juce::StreamingSocket rude; // says a lot and is gone before the answers
        if (! rude.connect ("127.0.0.1", server.port(), 3000)) continue;
        const auto lines = juce::String::repeatedString ("GET / HTTP/1.1\r\n", 200).toStdString();
        rude.write (lines.data(), (int) lines.size());
        rude.close();
    }
    check (juce::JSON::parse (send ("{\"key\": \"" + key + "\", \"do\": \"hello\"}"))["ok"], "somebody who hangs up early does no harm");
    server.stop();
    check (! info.exists() && ! server.isRunning(), "stops, and its key is gone");
}
}

EK_TEST ("inputs on screen")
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
        juce::MessageManager::getInstance()->runDispatchLoopUntil (400); // for one that should go to have gone
        juce::TextButton* found = nullptr;
        const std::function<void (juce::Component&)> look = [&] (juce::Component& x)
        {
            for (auto* child : x.getChildren())
                if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->isVisible() && b->getButtonText() == text) found = b;
                else look (*child);
        };
        waitFor ([&] { found = nullptr; look (view); return found != nullptr; }); // the screen looks in its own time
        if (found != nullptr) found->triggerClick();
        wait();
        return found != nullptr;
    };
    check (press ("Add a microphone") && song.inputs().size() == 1 && song.inputs()[0]->param ("mute").isOn() && ! song.inputsLive, "the vocoder's button adds a muted voice");
    check (press ("Switch inputs live") && song.inputsLive, "and the next one switches it on");
    check (! press ("Add a microphone") && ! press ("Switch inputs live"), "after which there is none");
    song.stopped();
}

EK_TEST ("every panel control names a real parameter")
{
    Chain c;
    Chain forInput (Chain::Source::audioInput);
    std::vector<Module*> all { &c.synth(), &c.sampler(), &c.fm(), &c.vocoder(), &c.organ(), &c.ladder(), &c.clav(), &c.wave(), &forInput.input() };
    Chain more, evenMore, last; // a sound holds only so many
    for (auto* x : { &c, &more, &evenMore, &last }) while (x->numEffects() > 0) x->removeEffect (0);
    for (auto& t : Chain::effectTypes())
    {
        auto* into = c.numEffects() < 8 ? &c : more.numEffects() < 8 ? &more : evenMore.numEffects() < 8 ? &evenMore : &last;
        all.push_back (into->addEffect (t.id, into->numEffects()));
        check (all.back() != nullptr, "there is room for " + t.id);
    }
    all.erase (std::remove (all.begin(), all.end(), nullptr), all.end());
    for (auto* m : all)
    {
        juce::StringArray shown;
        for (auto& page : m->panel()) for (auto& row : page.rows) for (auto& s : row)
        {
            std::vector<Control> controls;
            for (auto& line : s.lines) controls.insert (controls.end(), line.begin(), line.end());
            for (auto& line : s.grid) for (auto& cell : line)
            {
                controls.insert (controls.end(), cell.controls.begin(), cell.controls.end());
                for (auto& id : cell.graph.watched) check (m->findParam (id) != nullptr, m->info.id + " graph " + id);
            }
            if (s.corner.param.isNotEmpty()) controls.push_back (s.corner);
            for (auto& line : s.grid)
            {
                int across = 0;
                for (auto& cell : line) across += cell.span;
                check (across == (int) s.columns.size(), m->info.id + " fills its columns: " + s.title);
            }
            for (auto& k : controls)
            {
                check (k.onlyWhen.isEmpty() || m->findParam (k.onlyWhen) != nullptr, m->info.id + " " + k.param + " follows " + k.onlyWhen);
                if (auto* p = m->findParam (k.param)) check (k.brief.isEmpty() || k.brief.size() == p->spec.steps, m->info.id + " has a brief name for each " + k.param);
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

EK_TEST ("controls that do nothing now are dimmed")
{
    auto comp = createCompressor();
    ModulePanel panel (*comp);
    panel.setSize (1000, 480);
    const auto isDim = [&]
    {
        float alpha = -1.0f;
        std::function<void (juce::Component&)> find = [&] (juce::Component& c)
        {
            if (auto* p = dynamic_cast<ParamControl*> (&c); p != nullptr && &p->controlled() == &comp->param ("color"))
                for (auto* x = &c; x != nullptr && x != &panel; x = x->getParentComponent()) alpha = (alpha < 0.0f ? 1.0f : alpha) * x->getAlpha();
            for (auto* x : c.getChildren()) find (*x);
        };
        find (panel);
        check (alpha >= 0.0f, "the panel has the control");
        return alpha < 0.9f;
    };
    // The panel hears of a change by a message
    const auto becomes = [&] (bool wanted)
    {
        for (int i = 0; i < 500 && isDim() != wanted; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        return isDim() == wanted;
    };
    check (isDim(), "Color is dimmed while the compressor is clean");
    comp->param ("character").set (1.0f);
    check (becomes (false), "and lit when it has a character");
    comp->param ("character").set (0.0f);
    check (becomes (true), "and dimmed again");
}

EK_TEST ("tooltips, tapping and stepping through a search")
{
    Song song; AudioHost host (song);
    SongLibrary songs (temp.getChildFile ("Songs"));
    MainView view (song, host, library, songs, nullptr);
    std::vector<juce::TooltipWindow*> tips;
    LayoutBar* bar = nullptr; PatchBrowser* browser = nullptr;
    const std::function<void (juce::Component&)> look = [&] (juce::Component& c)
    {
        for (auto* x : c.getChildren())
        {
            if (auto* t = dynamic_cast<juce::TooltipWindow*> (x)) tips.push_back (t);
            if (auto* l = dynamic_cast<LayoutBar*> (x)) bar = l;
            if (auto* p = dynamic_cast<PatchBrowser*> (x)) browser = p;
            look (*x);
        }
    };
    look (view);
    check (tips.size() == 1 && bar != nullptr && browser != nullptr, "one tooltip window for everything: " + juce::String (tips.size()));
    if (tips.size() != 1 || bar == nullptr || browser == nullptr) return;

    // Beside what they belong to, and whole
    for (const auto size : { juce::Point<int> (1280, 800), { 800, 500 }, { 1900, 1000 } })
    {
        view.setSize (size.x, size.y);
        auto& all = *tips[0]->getParentComponent();
        const auto near = [&] (juce::Component& c, const juce::String& text)
        {
            tips[0]->displayTip (c.localPointToGlobal (c.getLocalBounds().getCentre()), text);
            const auto it = tips[0]->getBounds(), on = all.getLocalArea (&c, c.getLocalBounds());
            const auto whole = tips[0]->getLookAndFeel().getTooltipBounds (text, {}, { 0, 0, 5000, 5000 });
            check (text.isNotEmpty() && it.getWidth() == whole.getWidth() && it.getHeight() == whole.getHeight(), "the whole of it: " + text);
            check (all.getLocalBounds().contains (it) && it.expanded (40).intersects (on), "at its button: " + text + ", " + it.toString() + " for " + on.toString());
            tips[0]->hideTip();
        };
        for (auto* b : { &bar->playButton(), &bar->tempoButton() }) near (*b, b->getTooltip());
        near (*browser, "Sounds");
    }
    view.setSize (1280, 800);

    // "<" and ">" stay with what was searched for
    const auto step = [&] (int by) { view.keyPressed (juce::KeyPress (by > 0 ? juce::KeyPress::rightKey : juce::KeyPress::leftKey)); return library.indexOf (view.selectedPart().soundName, view.selectedPart().soundCategory); };
    const auto& all = library.entries();
    for (const bool everything : { true, false })
    {
        if (everything) browser->chooseAll(); else view.playInstrument (PatchLibrary::ladderName);
        if (! everything) browser->showOnly (PatchLibrary::ladderName);
        browser->searchFor ("bass");
        std::vector<int> found;
        for (int i = 0; i < (int) all.size(); ++i) if (! all[(size_t) i].isKeysplit && browser->finds (i)) found.push_back (i);
        check (found.size() > 3 && found.size() < all.size() && std::all_of (found.begin(), found.end(), [&] (int i) { return (all[(size_t) i].name + all[(size_t) i].category).containsIgnoreCase ("bass"); }), "there are some basses: " + juce::String (found.size()));
        if (found.size() < 4) return;
        view.loadSound (found[0]);
        check (step (1) == found[1] && step (1) == found[2] && step (-1) == found[1], "from one to the next, and back");
        check (step (-1) == found[0] && step (-1) == found.back() && step (1) == found[0], "round from the last to the first");
    }
    browser->chooseAll();
    browser->searchFor ("nothing is called this");
    const auto before = library.indexOf (view.selectedPart().soundName, view.selectedPart().soundCategory);
    check (step (1) == before && step (-1) == before, "with nothing found it stays");
    browser->searchFor ({});
    check (step (1) == before + 1, "and without a search they go through all");

    // The box with the tempo
    {
        MidiClock clock;
        TempoView box (song, clock, view.tapParam(), {}, {});
        check (! box.firstBeatButton().isVisible(), "no first beat without a backing track");
        const auto file = makeTone (temp.getChildFile ("tap.wav"), 20.0, 220.0, 48000.0);
        view.setTrack (file);
        check (waitFor ([&] { return box.firstBeatButton().isVisible(); }) && box.firstBeatButton().getButtonText().contains ("start"), "and one with it");
        song.track.firstBeat = 0.42;
        check (waitFor ([&] { return box.firstBeatButton().getButtonText().contains ("0.42"); }), "it says where: " + box.firstBeatButton().getButtonText());
        song.track.firstBeat = -1.0;
    }

    // Tapped along with a recording. The place is told by hand, so that it is the arithmetic that is tested and not this machine's pace
    {
        song.prepare (48000.0, 480);
        song.decimalTempo.set (1.0f);
        song.track.play();
        juce::AudioBuffer<float> b (2, 480);
        while (song.track.position() < 5.0) song.render (b, {});
        // It stands still at `place` now; taps at 100 BPM that go back from here fall on these beats
        const auto now = juce::Time::getMillisecondCounterHiRes(), place = song.track.position() - host.behindMs() / 1000.0;
        for (int i = 0; i < 9; ++i) view.tapTempo (now - 600.0 * (8 - i));
        const auto took = (juce::Time::getMillisecondCounterHiRes() - now) / 1000.0;
        check (std::abs (song.tempo.natural() - 100.0f) < 0.01f, "the tempo of the taps: " + song.tempo.text());
        // Nine taps, two bars of four: the last is on a "one", at the place it stood at
        const auto off = std::remainder (place - song.track.firstBeat, 2.4);
        check (song.track.firstBeat >= 0.0 && song.track.firstBeat < 2.4 && std::abs (off) < 0.04 + took, "and the first beat, by the first tap: " + juce::String (song.track.firstBeat.load(), 3) + ", off by " + juce::String (off, 3));
        for (int i = 0; i < 5; ++i) view.tapTempo (now + 60000.0 + 600.0 * i); // far ahead, so that the row isn't over before the screen looks
        MidiClock clock;
        TempoView box (song, clock, view.tapParam(), {}, {});
        box.tapsNow = [&] { return view.tapsNow(); };
        check (waitFor ([&] { return box.tapButton().getButtonText() == "5"; }), "the button counts: " + box.tapButton().getButtonText());
        song.track.pause();
        song.stopped();
    }
}

EK_TEST ("rearranging and copying sounds")
{
    // In the keysplit: only the order changes, and every part keeps its colour
    Keysplit k;
    while (k.parts().size() < 4) k.addPart();
    for (int i = 0; i < 4; ++i)
    {
        auto* p = k.parts()[(size_t) i];
        library.load (i * 5 + 1, p->chain);
        p->soundName = "S" + juce::String (i);
        p->setRange (i * 20, i * 20 + 19);
    }
    const auto names = [&] { juce::StringArray s; for (auto* p : k.parts()) s.add (p->soundName); return s.joinIntoString (" "); };
    std::map<Part*, juce::String> before;
    std::map<Part*, int> colours;
    for (auto* p : k.parts()) { before[p] = p->saveState()->toString(); colours[p] = Keysplit::colourOf (k.parts(), *p); }
    check (! k.movePart (*k.parts()[0], 0) && ! k.saveState()->toString().contains ("colour="), "putting a part where it is moves nothing, and saves as before");
    auto* moved = k.parts()[0];
    check (k.movePart (*moved, 2) && names() == "S1 S2 S0 S3", "a part moves to another place");
    auto same = true, sameColours = true;
    for (auto* p : k.parts())
    {
        auto now = p->saveState();
        now->removeAttribute ("colour");
        same = same && now->toString() == before[p];
        sameColours = sameColours && Keysplit::colourOf (k.parts(), *p) == colours[p];
    }
    check (same, "nothing else about the parts changes");
    check (sameColours, "every part keeps its colour");
    check (k.movePart (*moved, 99) && names() == "S1 S2 S3 S0", "past the end it goes last");
    {
        auto* fresh = k.addPart();
        auto unique = fresh != nullptr;
        for (auto* p : k.parts()) unique = unique && (p == fresh || Keysplit::colourOf (k.parts(), *p) != Keysplit::colourOf (k.parts(), *fresh));
        check (unique, "a part added after that has a colour of its own");
        k.removePart (*fresh);
    }
    {
        Keysplit copy;
        auto sameAfter = copy.loadState (*k.saveState()) && copy.saveState()->toString() == k.saveState()->toString();
        for (size_t i = 0; sameAfter && i < k.parts().size(); ++i)
            sameAfter = Keysplit::colourOf (copy.parts(), *copy.parts()[i]) == Keysplit::colourOf (k.parts(), *k.parts()[i]);
        check (sameAfter, "the order and the colours are saved and loaded");
    }
    {
        // A linked sound's ranges go together, and the first still plays it
        auto* bass = k.parts()[0];
        auto* treble = k.addLinked (*bass);
        check (treble != nullptr && treble->host() == bass, "a linked sound to move");
        check (k.movePart (*treble, 3) && k.parts()[3] == bass && k.parts()[4] == treble && treble->host() == bass && ! bass->isRange(),
               "its ranges move together, in their order");
        check (Keysplit::colourOf (k.parts(), *treble) == Keysplit::colourOf (k.parts(), *bass), "and still look alike");
    }

    // On the screen
    const auto folder = temp.getChildFile ("rearranging");
    Song song; AudioHost host (song); SongLibrary songs (folder.getChildFile ("Songs"));
    MainView view (song, host, library, songs, nullptr);
    view.setSize (1280, 800);
    const auto wait = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (80); };
    auto& split = song.current().keysplit;
    std::function<juce::Component* (juce::Component&, const std::function<bool (juce::Component&)>&)> find
        = [&] (juce::Component& c, const std::function<bool (juce::Component&)>& is) -> juce::Component*
    {
        if (is (c)) return &c;
        for (auto* child : c.getChildren()) if (auto* f = find (*child, is)) return f;
        return nullptr;
    };
    auto* tabs = dynamic_cast<PartTabs*> (find (view, [] (juce::Component& c) { return dynamic_cast<PartTabs*> (&c) != nullptr; }));
    auto* bar = dynamic_cast<LayoutBar*> (find (view, [] (juce::Component& c) { return dynamic_cast<LayoutBar*> (&c) != nullptr; }));
    check (tabs != nullptr && bar != nullptr, "the sound and layout bars are there");
    if (tabs == nullptr || bar == nullptr) return;
    const auto mouse = [] (juce::Component& c, juce::Point<float> at, juce::Point<float> from)
    {
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 0.5f, 0, 0, 0, 0, &c, &c, juce::Time(), from, juce::Time(), 1, at != from);
    };
    const auto drag = [&] (juce::Component& c, juce::Point<float> from, juce::Point<float> to, bool holdFirst, const std::function<bool()>& held)
    {
        c.mouseDown (mouse (c, from, from));
        if (holdFirst)
            for (int i = 0; i < 200 && ! held(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        c.mouseDrag (mouse (c, from + juce::Point<float> (10.0f, 0.0f), from));
        c.mouseDrag (mouse (c, to, from));
        c.mouseUp (mouse (c, to, from));
        wait();
    };

    // A layer starts as a copy of the sound as it is now, effects and all
    view.loadSound (0); wait();
    auto& first = view.selectedPart();
    first.setRange (36, 84);
    first.chain.instrument().params().front()->set (0.3f);
    if (auto* fx = first.chain.addEffect ("delay", first.chain.numEffects())) { fx->params().front()->set (0.7f); fx->enabled = false; }
    const auto sound = first.chain.saveState()->toString();
    auto* layer = view.addPart (PartTabs::NewPart::layer); wait();
    check (layer != nullptr && layer != &first && layer->chain.saveState()->toString() == sound && layer->soundName == first.soundName,
           "a new layer is a copy of the sound it is layered on, effects and all");
    check (layer != nullptr && layer->lowKey() == 36 && layer->highKey() == 84 && ! layer->isLinked(), "on the same keys, and a sound of its own");
    if (layer != nullptr) layer->chain.instrument().params().front()->set (0.9f);
    check (first.chain.saveState()->toString() == sound, "changing the layer leaves the other as it was");
    auto* left = view.addPart (PartTabs::NewPart::left); wait();
    check (left != nullptr && left->soundCategory == "Basses", "a split still starts from a bass: " + (left == nullptr ? juce::String() : left->soundCategory));

    // Dragging a sound's tab to another place, while they all fit
    auto& row = tabs->tabRow();
    auto parts = split.parts();
    check (parts.size() == 3 && row.getWidth() <= tabs->getWidth(), "three sounds that fit");
    const auto w = (float) row.getWidth() / (float) parts.size(), y = (float) row.getHeight() / 2.0f;
    const auto colour = Keysplit::colourOf (split.parts(), *parts[0]);
    drag (row, { w * 0.5f, y }, { w * 2.5f, y }, false, [] { return true; });
    check (split.parts() == std::vector<Part*> { parts[1], parts[2], parts[0] }, "a sound's tab is dragged to the end");
    check (Keysplit::colourOf (split.parts(), *parts[0]) == colour, "and keeps its colour");
    drag (row, { w * 1.5f, y }, { w * 1.6f, y }, false, [] { return true; });
    check (split.parts() == std::vector<Part*> { parts[1], parts[2], parts[0] }, "a small wobble moves nothing");

    // With more than fit, a quick drag scrolls; held still first, it moves the tab
    while (split.parts().size() < 16 && view.addPart (PartTabs::NewPart::layer) != nullptr) {}
    wait();
    parts = split.parts();
    const auto w2 = (float) row.getWidth() / (float) parts.size();
    check (row.getWidth() > tabs->getWidth(), "more sounds than fit");
    drag (row, { w2 * 1.5f, y }, { w2 * 3.5f, y }, false, [] { return true; });
    check (split.parts() == parts, "a quick drag doesn't move a tab while they scroll");
    drag (row, { w2 * 1.5f, y }, { w2 * 3.5f, y }, true, [&] { return tabs->isCarrying(); });
    auto expected = parts;
    expected.erase (expected.begin() + 1);
    expected.insert (expected.begin() + 3, parts[1]);
    check (split.parts() == expected, "held still first, it moves");

    // Deleting from a tab's menu
    if (tabs->onRemove) tabs->onRemove (*split.parts()[2]);
    wait();
    check (split.parts().size() == parts.size() - 1 && std::find (split.parts().begin(), split.parts().end(), expected[2]) == split.parts().end(),
           "a tab's menu deletes its sound");
    check (song.saveState()->toString().contains ("colour="), "the colours are kept in the song");

    // Layouts: dragging one moves it as Move left and right would, with its sounds
    view.addLayout (false); wait();
    view.addLayout (false); wait();
    check (song.layouts().size() == 3, "three layouts");
    for (int i = 0; i < 3; ++i) song.layouts()[(size_t) i]->name = juce::String::charToString ((juce::juce_wchar) ('A' + i));
    bar->update();
    auto* a = song.layouts()[0];
    const auto* aSounds = a->keysplit.parts().front();
    const auto from = bar->tabBounds (0).getCentre().toFloat();
    const auto step = (float) (bar->tabBounds (1).getX() - bar->tabBounds (0).getX());
    drag (*bar, from, from + juce::Point<float> (step * 2.0f, 0.0f), false, [] { return true; });
    const auto order = [&] { juce::String s; for (auto* l : song.layouts()) s << l->name; return s; };
    check (order() == "BCA", "a layout's tab is dragged to the end: " + order());
    check (&song.current() == a && a->keysplit.parts().front() == aSounds, "it is still the one playing, with its sounds");
    drag (*bar, bar->tabBounds (2).getCentre().toFloat(), bar->tabBounds (1).getCentre().toFloat(), false, [] { return true; });
    check (order() == "BAC", "and back one place: " + order());
    {
        auto saved = song.saveState();
        Song other;
        check (other.loadState (*saved) && other.layouts().size() == 3 && other.layouts()[1]->name == "A", "the order is saved");
    }
    folder.deleteRecursively();
}
