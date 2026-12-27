// Effects on the whole song, and finding one's way: the bars at the top, the tempo box, and the lists of songs.

#include "Tests.h"
#include "effects/VocoderEffect.h"
#include "ui/LayoutBar.h"
#include "ui/SetListsView.h"
#include "ui/TempoView.h"
#include "ui/TrackBar.h"

static juce::Component* findIn (juce::Component& c, const std::function<bool (juce::Component&)>& is)
{
    if (is (c)) return &c;
    for (auto* child : c.getChildren()) if (auto* f = findIn (*child, is)) return f;
    return nullptr;
}
template <typename T> static T* findIn (juce::Component& c) { return dynamic_cast<T*> (findIn (c, [] (juce::Component& x) { return dynamic_cast<T*> (&x) != nullptr; })); }

EK_TEST ("effects on the whole song")
{
    constexpr int block = 256;
    constexpr double sr = 48000.0;
    juce::AudioBuffer<float> in (4, block), out (2, block), clicks (2, block);
    juce::int64 clock = 0;
    float volume = 0.25f;
    const auto play = [&] (Song& s, double seconds) // how loud the last block is
    {
        for (int b = 0; b < (int) (seconds * sr / block); ++b)
        {
            in.clear();
            for (int i = 0; i < block; ++i, ++clock) in.setSample (0, i, volume * (float) std::sin (juce::MathConstants<double>::twoPi * 750.0 * (double) clock / sr));
            s.render (out, {}, { in.getArrayOfReadPointers(), 4 }, &clicks);
        }
        return out.getMagnitude (0, block);
    };

    Song s;
    check (s.mix.numEffects() == 0 && s.mix.addEffect ("no such effect", 0) == nullptr, "a new song has none");
    check (s.saveState()->getChildByName ("Mix") == nullptr, "and is saved as it always was");
    s.prepare (sr, block);
    s.addInput (AudioInput::Kind::other);
    s.inputsLive = true;
    play (s, 0.5);
    check (std::abs (play (s, 0.1) - 0.25f) < 0.005f, "without effects the mix is left alone");
    check (s.mix.isIdle(), "and costs nothing");

    // A drive, whose flattened tops tell how loud what comes in is
    const auto edits = s.edits();
    auto* drive = s.mix.addEffect ("drive", 0);
    check (drive != nullptr && s.edits() != edits, "adding one is a change to the song");
    if (drive == nullptr) return;
    drive->param ("amount").set (1.0f);
    volume = 0.5f;
    play (s, 0.5);
    drive->enabled = false; play (s, 0.3); const auto clean = play (s, 0.1);
    drive->enabled = true;  play (s, 0.3);
    juce::AudioBuffer<float> driven (2, block);
    play (s, 0.1);
    driven.makeCopyOf (out);
    check (std::abs (clean - 0.5f) < 0.01f, "switched off, it changes nothing: " + juce::String (clean));
    const auto shape = [] (const juce::AudioBuffer<float>& b) { return b.getMagnitude (0, block) / juce::jmax (1.0e-9f, b.getRMSLevel (0, 0, block)); };
    check (driven.getMagnitude (0, block) > 0.01f && shape (driven) < 1.3f, "an overdriven mix is flattened: " + juce::String (shape (driven)));

    // The song's volume comes after it: half as loud, but driven just as hard
    const auto before = play (s, 0.1), beforeShape = shape (out);
    s.level.set (s.level.get() * 0.7f);
    play (s, 0.2);
    const auto after = play (s, 0.1);
    check (std::abs (after / before - s.level.natural() / Song().level.natural()) < 0.03f && std::abs (shape (out) - beforeShape) < 0.02f,
           "the song's volume doesn't change how hard an effect works: " + juce::String (after / before));
    s.level.reset();

    // The click goes round it
    volume = 0.0f; play (s, 0.5);
    s.click.set (1.0f);
    auto loudestClick = 0.0f, loudestMix = 0.0f;
    for (int i = 0; i < 200; ++i) { play (s, block / sr * 1.01); loudestClick = juce::jmax (loudestClick, clicks.getMagnitude (0, block)); loudestMix = juce::jmax (loudestMix, out.getMagnitude (0, block)); }
    check (loudestClick > 0.05f && loudestMix < 0.001f, "the click doesn't go through it: " + juce::String (loudestMix, 5));
    s.click.set (0.0f);

    // Echoes ring on after everything that made them has gone quiet
    s.mix.removeEffect (0);
    auto* delay = s.mix.addEffect ("delay", 0);
    delay->param ("feedback").set (0.8f);
    delay->param ("mix").set (0.6f);
    volume = 0.5f; play (s, 1.0);
    volume = 0.0f; s.inputsLive = false;
    auto ringing = 0.0f;
    for (int i = 0; i < 100; ++i) ringing = juce::jmax (ringing, play (s, block / sr * 1.01));
    check (ringing > 0.01f, "echoes ring on: " + juce::String (ringing));

    // Saved with the song, learned controllers too, and gone from one that has none
    delay->param ("mix").learn (Param::codeOf (1, 21));
    auto reaches = false, isOne = false;
    s.forEachControl ([&] (Param& p) { reaches = reaches || &p == &delay->param ("mix"); });
    s.forEachModule ([&] (Module& m) { isOne = isOne || &m == delay; });
    check (reaches && isOne, "a controller on the keyboard reaches it");
    const auto state = s.saveState();
    Song other;
    other.prepare (sr, block);
    check (other.loadState (*state) && other.mix.numEffects() == 1 && other.mix.effectAt (0).info.id == "delay", "it is saved with the song");
    if (other.mix.numEffects() != 1) return;
    check (other.mix.effectAt (0).param ("mix").learned.code == Param::codeOf (1, 21) && std::abs (other.mix.effectAt (0).param ("mix").get() - delay->param ("mix").get()) < 1.0e-4f, "with its settings, and the controller");
    check (other.saveState()->getChildByName ("Mix")->isEquivalentTo (state->getChildByName ("Mix"), false), "and the same when it is saved again");
    check (other.loadState (*Song().saveState()) && other.mix.numEffects() == 0, "a song without any takes them away");
    other.loadState (*state);
    other.clear();
    check (other.mix.numEffects() == 0, "and so does a new one");
    for (int i = 0; i < 40; ++i) other.render (out, {}, {}, &clicks);
    check (other.mix.isIdle(), "it is idle again");

    // The vocoder is welcome too, and goes on listening to its input when one before it goes
    s.addInput (AudioInput::Kind::voice);
    auto* vocoder = dynamic_cast<VocoderEffect*> (s.mix.addEffect ("vocoder-effect", 0));
    check (vocoder != nullptr, "a vocoder fits");
    if (vocoder == nullptr) return;
    vocoder->setVoice (1);
    s.inputsLive = true;
    play (s, 0.3);
    check (vocoder->status().isEmpty(), "and hears its input: " + vocoder->status());
    s.removeInput (*s.inputs()[0]);
    check (vocoder->voice() == 0, "it follows the input when its number changes");

    // Changed while it plays, at every sort of moment, nothing breaks
    juce::Random rnd (5);
    auto finite = true;
    volume = 0.3f;
    for (int i = 0; i < 1500; ++i)
    {
        const auto n = s.mix.numEffects();
        const auto& types = Chain::effectTypes();
        if (i % 7 == 0) switch (rnd.nextInt (4))
        {
            case 0: s.mix.addEffect (types[(size_t) rnd.nextInt ((int) types.size())].id, rnd.nextInt (n + 1)); break;
            case 1: if (n > 0) s.mix.removeEffect (rnd.nextInt (n)); break;
            case 2: if (n > 1) s.mix.moveEffect (rnd.nextInt (n), rnd.nextInt (n)); break;
            default: if (n > 0) { auto& e = s.mix.effectAt (rnd.nextInt (n)); e.enabled = ! e.enabled; } break;
        }
        play (s, block / sr * 1.01);
        finite = finite && isFinite (out);
    }
    check (finite, "effects come and go while it plays");
    while (s.mix.numEffects() > 0) s.mix.removeEffect (0);
    play (s, 0.5);
    check (s.mix.isIdle(), "and with the last one gone the mix is left alone again");
}

EK_TEST ("the whole song's effects on screen")
{
    Song song; AudioHost host (song);
    SongLibrary songs (temp.getChildFile ("Songs"));
    MainView view (song, host, library, songs, nullptr);
    const auto wait = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (60); };
    view.showScreen (MainView::Screen::mixer);
    auto* mixer = findIn<SongMixer> (view);
    check (mixer != nullptr, "there is a song mixer");
    if (mixer == nullptr) return;
    mixer->effectsButton().onClick();
    check (view.showsMix() && dynamic_cast<MixIntro*> (view.shownPanel()) != nullptr, "its button opens them, with a word on what they are for");
    auto* comp = song.mix.addEffect ("compressor", 0);
    if (comp == nullptr) return check (false, "a compressor fits");
    view.editMix();
    const auto* shown = dynamic_cast<ModulePanel*> (view.shownPanel());
    check (shown != nullptr && &shown->shows() == comp, "the first one is shown");
    comp->params().front()->set (0.77f);
    check (view.savePreset (*comp, "Glue it").wasOk(), "a preset can be saved from there");
    comp->params().front()->set (0.1f);
    check (view.loadPreset (*comp, "Glue it") && std::abs (comp->params().front()->get() - 0.77f) < 0.02f, "and loaded");
    view.keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
    check (view.showsMix(), "the arrow keys leave the sounds alone meanwhile");
    view.showScreen (MainView::Screen::mixer); wait();
    check (! view.showsMix(), "back to the mixer");
    view.editMix();
    auto* in = view.addInput (AudioInput::Kind::voice);
    view.edit (*in);
    check (! view.showsMix() && view.shownPanel() != nullptr, "from there to an input");
    view.editMix();
    view.removeInput (*in); wait();
    check (view.showsMix(), "an input that goes leaves them on show");
    view.select (view.selectedPart());
    check (! view.showsMix(), "and to a sound");
    view.editMix();
    songs.save ("Plain", song);
    view.openSong ({}); wait();
    check (! view.showsMix() && song.mix.numEffects() == 0, "a new song starts without");

    // For other programs
    const auto ask = [&] (const juce::String& json) { return view.control (juce::JSON::parse (json)); };
    const auto ok = [&] (const juce::String& json) { const auto a = ask (json); return (bool) a["ok"]; };
    check (ok (R"({"do":"add-effect","part":"mix","type":"delay"})") && song.mix.numEffects() == 1, "add-effect");
    check (ok (R"({"do":"add-effect","part":"mix","type":"pedalboard"})") && song.mix.numEffects() == 2, "and another");
    check (ok (R"({"do":"set","part":"mix","module":"delay","param":"mix","normalised":0.9})") && std::abs (song.mix.effectAt (0).param ("mix").get() - 0.9f) < 0.01f, "set");
    check (ok (R"({"do":"switch","part":"mix","module":1,"on":false})") && ! song.mix.effectAt (0).enabled, "switch");
    check (ok (R"({"do":"move-effect","part":"mix","from":2,"to":1})") && song.mix.effectAt (0).info.id == "pedalboard", "move-effect");
    check (ok (R"({"do":"pedals","part":"mix"})"), "pedals");
    const auto modules = ask (R"({"do":"modules","part":"mix"})");
    const auto* list = modules["modules"].getArray();
    check (list != nullptr && list->size() == 2, "modules lists only the effects: " + juce::JSON::toString (modules));
    check (! ok (R"({"do":"params","part":"mix"})") && ! ok (R"({"do":"play-instrument","part":"mix","name":"FM Digital"})") && ! ok (R"({"do":"switch","part":"mix","module":"arpeggiator","on":true})"), "it has no instrument or arpeggiator");
    check (ok (R"({"do":"modules"})") && ! view.showsMix(), "without a part, it is about the sound again");
    check (ok (R"({"do":"remove-effect","part":"mix","position":1})") && song.mix.numEffects() == 1, "remove-effect");
}

EK_TEST ("the bars at the top")
{
    Song song; AudioHost host (song);
    SongLibrary songs (temp.getChildFile ("Songs"));
    MainView view (song, host, library, songs, nullptr);
    view.setSize (1280, 800);
    auto* bar = findIn<LayoutBar> (view);
    auto* track = findIn<TrackBar> (view);
    check (bar != nullptr && track != nullptr, "they are there");
    if (bar == nullptr || track == nullptr) return;

    // The menu is on the tab of the layout that is played, however many there are
    check (view.addLayout (true) != nullptr, "a second layout");
    for (int count = 2; count <= Song::maxLayouts; ++count)
    {
        auto whole = true;
        for (int i = 0; i < count; ++i)
        {
            view.selectLayout (i);
            const auto t = bar->tabBounds (i), m = bar->menuButton().getBounds();
            whole = whole && t.contains (m) && m.getWidth() >= 28 && t.getWidth() >= 50 && bar->menuButton().isVisible();
            for (int k = 1; k < count; ++k) whole = whole && bar->tabBounds (k).getX() >= bar->tabBounds (k - 1).getRight();
            whole = whole && bar->tabBounds (count - 1).getRight() + 82 <= bar->playButton().getX() + 1;
        }
        check (whole, "a menu on the tab that is played, of " + juce::String (count));
        if (count < Song::maxLayouts && view.addLayout (false) == nullptr) break;
    }

    // What plays what
    check (bar->playButton().getButtonText() == "Play sequencer", "one Play is for the sequencers");
    song.startClock();
    check (waitFor ([&] { return bar->playButton().getButtonText() == "Stop sequencer"; }), "and stops them");
    song.stopClock();
    const auto file = makeTone (temp.getChildFile ("A song with quite a long name, longer than there is room for in the bar.wav"), 5.0, 220.0, 48000.0);
    view.setTrack (file);
    check (track->isVisible() && track->playButton().getTitle() == "Play track" && track->playButton().getButtonText().isEmpty(), "the other is for the track, and has a symbol");
    check (track->playButton().getTooltip().contains ("Play track"), "that its tooltip explains");
    song.track.play();
    check (waitFor ([&] { return track->playButton().getTitle() == "Pause track"; }), "while it plays it is for pausing");
    song.track.pause();
    check (track->titleButton().getWidth() >= 60 && track->titleButton().getWidth() <= 230 && track->getLocalBounds().contains (track->titleButton().getBounds()), "a long name leaves room for the rest");
    for (const auto s : { Symbol::play, Symbol::pause, Symbol::toStart, Symbol::loop })
    {
        const auto r = pathOf (s, { 0, 0, 100, 100 }).getBounds();
        check (r.getWidth() > 60.0f && r.getHeight() > 60.0f && juce::Rectangle<float> (-8, -8, 116, 116).contains (r), "a symbol fills its place: " + r.toString());
    }

    // Typing the tempo
    MidiClock clock;
    int taps = 0;
    TempoView box (song, clock, view.tapParam(), [&] { ++taps; }, {});
    box.type ("97");
    check (song.tempo.natural() == 97.0f && ! song.decimalTempo.isOn() && box.field().getText() == "97 BPM", "a tempo is typed: " + box.field().getText());
    box.type ("92.5");
    check (std::abs (song.tempo.natural() - 92.5f) < 0.01f && song.decimalTempo.isOn(), "tenths switch Decimal BPM on");
    box.type ("101,3 BPM");
    check (std::abs (song.tempo.natural() - 101.3f) < 0.01f, "with a comma too");
    box.type ("9999"); check (song.tempo.natural() == 240.0f, "no faster than it goes");
    box.type ("3");    check (song.tempo.natural() == 40.0f, "nor slower");
    box.type ("nothing"); check (song.tempo.natural() == 40.0f && box.field().getText().startsWith ("40"), "what isn't a number changes nothing");
    song.setTempo (133.0);
    check (waitFor ([&] { return box.field().getText().startsWith ("133"); }), "the field follows the tempo");
    box.tapButton().onClick();
    check (taps == 1 && &dynamic_cast<ParamControl&> (box.tapButton()).controlled() == &view.tapParam(), "Tap is in the box, for a pedal too");
}

EK_TEST ("finding songs")
{
    SongLibrary songs (temp.getChildFile ("Find"));
    SetLists sets (temp.getChildFile ("Find sets"));
    Song song;
    const juce::StringArray all { "Autumn Leaves", "Blue in Green", "Blue Monday", "Green Onions", "Take Five" };
    for (const auto& n : all) check (songs.save (n, song).wasOk(), "saves " + n);
    deletedGoToTrash = false;
    juce::String opened;
    SongsView v (songs, sets);
    v.onOpen = [&] (const juce::String& n) { opened = n; };
    check (v.found() == all, "all of them at first");
    v.searchFor ("blue");
    check (v.found() == juce::StringArray { "Blue in Green", "Blue Monday" }, "part of a name, in capitals or not");
    v.openChosen();
    check (opened.isEmpty(), "with two left Enter opens neither");
    v.searchFor ("green BLUE");
    check (v.found() == juce::StringArray { "Blue in Green" }, "words in any order");
    v.openChosen();
    check (opened == "Blue in Green", "Enter opens the only one");

    // What is hidden isn't chosen
    v.searchFor ({});
    v.select ({ "Blue Monday", "Take Five" });
    check (v.chosen().size() == 2, "two are chosen");
    v.searchFor ("blue");
    check (v.chosen() == juce::StringArray { "Blue Monday" }, "one that is hidden isn't chosen any more");
    v.searchFor ({});
    check (v.chosen() == juce::StringArray { "Blue Monday" }, "nor when it is back");
    v.searchFor ("blue");
    v.select ({ "Blue Monday" });
    v.rename ("Red Monday");
    check (v.found().contains ("Red Monday") && v.chosen() == juce::StringArray { "Red Monday" }, "a renamed song stays in sight");
    v.searchFor ("blue");
    check (v.found() == juce::StringArray { "Blue in Green" }, "until something else is searched for");
    v.searchFor ("nothing like it");
    check (v.found().isEmpty() && v.chosen().isEmpty(), "with nothing found nothing is chosen");
    v.openChosen();
    v.searchFor ("onions");
    v.removeNow ({ "Green Onions" });
    check (v.found().isEmpty() && ! songs.exists ("Green Onions") && songs.names().size() == 4, "deleting leaves the search as it is");

    // The last ones that were used
    const auto older = [&] (const juce::String& n, int minutes) { temp.getChildFile ("Find").getChildFile (n + ".song").setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::minutes (minutes)); };
    older ("Autumn Leaves", 30); older ("Blue in Green", 10); older ("Red Monday", 20); older ("Take Five", 40);
    check (songs.recent ({}, 10) == juce::StringArray { "Blue in Green", "Red Monday", "Autumn Leaves", "Take Five" }, "by when they were changed at first");
    check (songs.recent ({ "Take Five", "Gone", "Red Monday" }, 3) == juce::StringArray { "Take Five", "Red Monday", "Blue in Green" }, "then those that were used, as far as they are there");
    {
        juce::PropertySet settings;
        {
            Song s; AudioHost host (s);
            MainView view (s, host, library, songs, &settings);
            view.openSong ("Autumn Leaves"); view.openSong ("Take Five");
            check (view.recentSongs()[0] == "Take Five" && view.recentSongs()[1] == "Autumn Leaves", "the last one opened comes first");
            songs.rename ("Take Five", "Take Six");
            view.songRenamed ("Take Five", "Take Six");
            check (view.recentSongs()[0] == "Take Six", "under its new name");
        }
        Song s; AudioHost host (s);
        MainView view (s, host, library, songs, &settings);
        check (view.recentSongs()[0] == "Take Six" && view.recentSongs()[1] == "Autumn Leaves", "remembered for the next time");
    }

    // Adding to a set list
    sets.save ({ "Gig", { "Red Monday" } });
    SetListsView lists (sets, songs);
    lists.choose ("Gig");
    auto picker = lists.makePicker();
    check (picker->found().size() == 4 && picker->allButton().isVisible(), "all songs, and a button for all of them");
    picker->searchFor ("autumn");
    check (picker->found() == juce::StringArray { "Autumn Leaves" } && ! picker->allButton().isVisible(), "searched, only those that are found");
    picker->addChosen();
    check (sets.read ("Gig")->songs == juce::StringArray { "Red Monday", "Autumn Leaves" }, "Enter adds the only one");
    picker->searchFor ("take");
    picker->addChosen();
    check (sets.read ("Gig")->songs == juce::StringArray { "Red Monday", "Autumn Leaves", "Take Six" }, "it stays open, and the next goes after it");
    picker->searchFor ({});
    picker->addChosen();
    check (sets.read ("Gig")->songs.size() == 3, "with several and none chosen, Enter adds none");
    picker->addAll();
    check (sets.read ("Gig")->songs.size() == 7, "all of them at once");
    deletedGoToTrash = true;
}
