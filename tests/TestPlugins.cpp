// Plugins: ours in a DAW, and others in ours.

#include "Tests.h"

EK_TEST ("plugins")
{
    const auto place = temp.getChildFile ("plugins"), first = place.getChildFile ("first"), second = place.getChildFile ("second");
    for (auto* n : { "Sine", "Refuses", "Some effect", "Crashes when looked at", "Hangs when looked at" }) first.getChildFile (juce::String (n) + ".testplugin").create();
    second.getChildFile ("deeper/Other.testplugin").create();
    second.getChildFile ("Sine.testplugin").create(); // in both
    const auto turn = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    const auto until = [&] (auto isSo) // for up to 30 seconds by the clock, as on macOS a turn can be over at once
    {
        for (const auto end = juce::Time::getMillisecondCounterHiRes() + 30000.0; ! isSo() && juce::Time::getMillisecondCounterHiRes() < end;) turn (10);
        return isSo();
    };

    juce::SharedResourcePointer<PluginList> list;
    PluginList::patience = 3;
    list->setFolders ({ first.getFullPathName(), second.getFullPathName(), place.getChildFile ("not there").getFullPathName() });
    check (list->isScanning() && until ([&] { return ! list->isScanning(); }), "looks in several folders");
    check (list->files().size() == 7, "finds every file: " + juce::String (list->files().size()));
    juce::StringArray names;
    for (const auto& d : list->instruments()) names.add (d.name);
    check (names.joinIntoString (",") == "Refuses,Sine,Other", "those that crash or hang are passed over, effects aren't instruments, and nothing is there twice: " + names.joinIntoString (","));
    if (names.isEmpty()) // then say why, for a machine that can't be looked at directly
    {
        const auto request = temp.getChildFile ("scan.txt");
        request.replaceWithText ("Test\n" + first.getChildFile ("Sine.testplugin").getFullPathName() + "\n");
        juce::ChildProcess p;
        const auto program = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
        const auto started = p.start (juce::StringArray { program.getFullPathName(), "--plugin-scan=" + request.getFullPathName() });
        const auto said = started ? p.readAllProcessOutput() : juce::String();
        std::cout << "scanning by hand: " << program.getFullPathName() << (started ? " started" : " didn't start") << ", ended " << (int) p.getExitCode()
                  << ", said [" << said << "], answer " << (request.withFileExtension ("xml").existsAsFile() ? request.withFileExtension ("xml").loadFileAsString() : juce::String ("missing")) << std::endl;
    }
    const auto sineOf = [&] { for (const auto& d : list->instruments()) if (d.name == "Sine") return d; return juce::PluginDescription(); };
    check (juce::File (sineOf().fileOrIdentifier).getParentDirectory() == first, "the first folder goes first");
    const auto looked = PluginList::looks.load();
    list->setFolders ({ second.getFullPathName(), first.getFullPathName() });
    until ([&] { return ! list->isScanning(); });
    // Counted rather than timed: a busy build machine can be slow at merely walking the folders
    check (juce::File (sineOf().fileOrIdentifier).getParentDirectory() == second && PluginList::looks.load() == looked,
           "in the order of the player, and what is known isn't looked at again: " + juce::String (PluginList::looks.load() - looked) + " looked at");
    {
        PluginList again; // as the program finds it when it is started
        check (again.folders() == list->folders() && again.files().size() == 7 && again.instruments().size() == 3, "all of it is remembered");
    }
    library.rescan();
    check (library.instruments().contains ("Sine") && library.defaultSound ("Sine") >= 0 && library.isPlugin ("Sine") && ! library.isPlugin ("FM Digital"), "they are known with the other instruments");
    {
        PatchBrowser b (library);
        int items = 0;
        for (int i = 0; i < 10000; ++i) if (b.getChildren().size() > 0) break;
        juce::StringArray menu;
        for (auto* x : b.getChildren()) if (auto* box = dynamic_cast<juce::ComboBox*> (x)) for (int i = 0; i < box->getNumItems(); ++i) menu.add (box->getItemText (i));
        items = menu.size();
        check (items > 5 && ! menu.contains ("Sine") && menu.contains ("Plugins..."), "but aren't all in the menu, which can find them: " + menu.joinIntoString (","));
        int listed = 0;
        for (size_t i = 0; i < library.entries().size(); ++i) listed += library.entries()[i].plugin.isNotEmpty() && b.lists ((int) i);
        check (listed == 0, "nor among all sounds");
    }
    {
        PluginPicker picker (true, {}, {});
        check (picker.shown.size() == 3, "the plugin browser has them all");
        for (auto* x : picker.getChildren()) if (auto* t = dynamic_cast<juce::TextEditor*> (x)) t->setText ("nobody sin", true);
        turn (50);
        check (picker.shown.size() == 1 && picker.shown[0].name == "Sine", "and finds one by name and maker");
        for (auto* x : picker.getChildren()) if (auto* t = dynamic_cast<juce::TextEditor*> (x)) t->setText ({}, true);
        turn (50);
        PluginPicker effects (false, {}, {});
        check (effects.shown.size() == 1, "or effects only");
    }

    Chain c; effectsOff (c);
    c.prepare (48000.0, 256);
    auto& m = c.plugin();
    const auto isUp = [&] { return m.isRunning() && m.extraParams().size() == 2; };
    check (library.load (library.defaultSound ("Sine"), c) && &c.instrument() == &m && m.status().startsWith ("Starting"), "one is chosen");
    check (until (isUp) && m.status().isEmpty(), "and starts: " + m.status());
    const auto upAt = juce::Time::getMillisecondCounterHiRes();
    juce::AudioBuffer<float> b (2, 256);
    std::vector<float> heard;
    const auto run = [&] (double seconds, std::vector<juce::MidiMessage> begin = {}, int size = 256)
    {
        auto peak = 0.0f;
        heard.clear();
        for (int done = 0; done < (int) (seconds * 48000.0); done += size)
        {
            juce::MidiBuffer midi;
            if (done == 0) for (auto& e : begin) midi.addEvent (e, 3);
            b.setSize (2, size, false, false, true);
            c.render (b, midi);
            peak = b.getMagnitude (0, size);
            for (int i = 0; i < size; ++i) heard.push_back (b.getSample (0, i));
        }
        return peak;
    };
    const auto hertz = [&] { int n = 0; for (size_t i = 1; i < heard.size(); ++i) n += heard[i - 1] < 0.0f && heard[i] >= 0.0f; return n / ((double) heard.size() / 48000.0); };
    const auto on = [] (int n) { return juce::MidiMessage::noteOn (1, n, 0.8f); };
    const auto off = [] (int n) { return juce::MidiMessage::noteOff (1, n); };
    run (0.1);
    check (std::abs (run (0.5, { on (69) }) - 0.5f) < 0.02f && std::abs (hertz() - 440.0) < 4.0, "it plays: " + juce::String (hertz()));
    check (run (0.2, { off (69) }) == 0.0f, "and stops");
    juce::MidiBuffer exact; exact.addEvent (on (69), 100);
    b.setSize (2, 256); c.render (b, exact);
    check (b.getMagnitude (0, 100) == 0.0f && b.getMagnitude (101, 155) > 0.1f, "without any delay");
    run (0.1, { off (69) });
    check (run (0.0001, { on (69) }, 5000) > 0.4f && std::abs (hertz() - 440.0) < 20.0, "in blocks longer than it can take at once");
    run (0.1, { off (69) });

    {
        // The song's time
        VoiceFeed song; song.tempo = 93.0; song.beatsInBar = 3;
        auto beat = 30.0, worst = 0.0;
        auto bpm = 0.0f;
        for (int i = 0; i < 40; ++i)
        {
            juce::MidiBuffer midi;
            if (i == 0) midi.addEvent (on (TestPlugin::tellsTime), 0);
            if (i == 39) midi.addEvent (off (TestPlugin::tellsTime), 0);
            song.beat = beat;
            b.setSize (2, 256); c.render (b, midi, song);
            if (i > 5) { bpm = b.getSample (0, 0); worst = juce::jmax (worst, std::abs (b.getSample (1, 0) * 100.0 - beat)); }
            beat += 256.0 / 48000.0 * 93.0 / 60.0;
        }
        check (std::abs (bpm - 3.093f) < 1.0e-4f, "it hears the song's tempo and bars: " + juce::String (bpm, 4));
        check (worst < 0.001, "and where it is: off by " + juce::String (worst, 5) + " beats");
        run (0.1);
    }

    // Its controls
    auto* level = m.extraParams()[0]; auto* high = m.extraParams()[1];
    check (level->spec.name == "Level" && level->get() == 0.5f && high->spec.kind == Param::Kind::toggle, "it has controls");
    const auto before = c.saveState()->toString();
    turn (500);
    check (c.saveState()->toString() == before, "nothing counts as changed yet");
    level->set (0.25f); high->set (1.0f);
    run (0.01, { on (69) }); // they reach it in its own time
    until ([&] { return std::abs (run (0.05) - 0.25f) < 0.02f && std::abs (hertz() - 880.0) < 60.0; });
    check (std::abs (run (0.3) - 0.25f) < 0.02f && std::abs (hertz() - 880.0) < 8.0, "they do what they say");
    waitFor ([&] { return level->text().contains ("0.25") && c.saveState()->toString() != before; });
    check (level->text().contains ("0.25") && c.saveState()->toString() != before, "it says so itself, and it is kept: " + level->text());
    run (0.1, { off (69) });
    check (m.recentlyMoved().empty(), "what EasyKeys moves isn't news");
    check (! m.hasWindow() && ! m.isWindowWanted(), "one without a window of its own doesn't open one");
    // What it says about itself in its first second isn't news, so that is waited out: at least that long, however slow
    while (juce::Time::getMillisecondCounterHiRes() - upAt < 1200.0) turn (20);
    run (0.05, { on (TestPlugin::turnsItself) });
    until ([&] { return ! m.recentlyMoved().empty(); });
    check (m.recentlyMoved().size() == 1 && m.recentlyMoved()[0] == high && ! high->isOn(), "what is moved in its window is shown: "
               + juce::String ((int) m.recentlyMoved().size()) + (high->isOn() ? " on " : " off ") + m.status());
    {
        PluginPanel panel (m);
        panel.setSize (900, 400);
        int knobs = 0;
        for (auto* c : panel.getChildren()) if (auto* v = dynamic_cast<juce::Viewport*> (c)) knobs = v->getViewedComponent()->getNumChildComponents();
        check (knobs == 2, "and nothing else on its page: " + juce::String (knobs)); // a heading and the switch
        for (auto* c : panel.getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == "All controls") b->setToggleState (! b->getToggleState(), juce::sendNotificationSync);
        for (auto* c : panel.getChildren()) if (auto* v = dynamic_cast<juce::Viewport*> (c)) knobs = v->getViewedComponent()->getNumChildComponents();
        check (knobs == 4, "unless all are asked for: " + juce::String (knobs)); // and another heading and the knob
        for (auto* c : panel.getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == "All controls") b->setToggleState (! b->getToggleState(), juce::sendNotificationSync);
    }
    high->set (1.0f);
    turn (500);
    level->learn (Param::codeOf (1, 7));
    level->follow (0.1f); level->follow (0.6f);
    run (0.01, { on (69) });
    until ([&] { return std::abs (run (0.05) - 0.6f) < 0.02f; });
    check (std::abs (run (0.2) - 0.6f) < 0.02f, "a slider on the keyboard moves them");
    run (0.1, { off (69) });

    // It says what it keeps a moment after the last change, in its own time: until then a save has what came before
    const auto kept = [&] (const Module& which)
    {
        std::array<float, 2> v { -1.0f, -1.0f };
        const auto xml = which.saveState();
        std::function<const juce::XmlElement* (const juce::XmlElement&)> find = [&] (const juce::XmlElement& e) -> const juce::XmlElement*
        {
            if (e.hasTagName ("State")) return &e;
            for (auto* x : e.getChildIterator()) if (auto* f = find (*x)) return f;
            return nullptr;
        };
        juce::MemoryBlock m;
        if (auto* st = find (*xml); st != nullptr && m.fromBase64Encoding (st->getAllSubText()) && m.getSize() == 8) memcpy (v.data(), m.getData(), 8);
        return v;
    };
    check (until ([&] { const auto v = kept (m); return std::abs (v[0] - 0.6f) < 0.001f && v[1] == 1.0f; }), "it says what it keeps");
    const auto saved = c.saveState();
    {
        Chain other; effectsOff (other);
        other.prepare (44100.0, 128);
        other.loadState (*saved);
        auto& o = other.plugin();
        check (until ([&] { return o.isRunning() && o.extraParams().size() == 2; }), "a saved one starts");
        check (std::abs (o.extraParams()[0]->get() - 0.6f) < 0.001f && o.extraParams()[1]->isOn() && o.extraParams()[0]->learned.code == Param::codeOf (1, 7), "with its settings and what moves them");
        juce::AudioBuffer<float> x (2, 128); juce::MidiBuffer midi;
        for (int i = 0; i < 40; ++i) other.render (x, midi); // past the change of instrument
        midi.addEvent (on (60), 0);
        other.render (x, midi); midi.clear(); for (int i = 0; i < 20; ++i) other.render (x, midi);
        check (x.getMagnitude (0, 128) > 0.5f, "and plays");
    }

    // What goes wrong in it stays there
    check (run (0.1, { on (TestPlugin::isBroken) }) == 0.0f && [&] { for (auto v : heard) if (! std::isfinite (v)) return false; return true; }(), "nonsense in its sound is taken out");
    PluginLink::patient = false;
    run (0.0001, { on (TestPlugin::isSlow) });
    run (0.0001, { on (69) });
    check (b.getMagnitude (0, 256) == 0.0f, "when it is late there is silence");
    PluginLink::patient = true; // the next piece waits until it is ready again
    check (until ([&] { return run (0.05) > 0.5f; }), "but no note is lost");
    run (0.2, { off (69) });
    run (0.0001, { on (TestPlugin::crashes) });
    check (until ([&] { return m.remedy() == Module::Remedy::restartPlugin; }) && m.status().contains ("stopped working"), "a crash is noticed: " + m.status());
    check (run (0.2, { on (69) }) == 0.0f, "and silent");
    m.restart();
    check (until (isUp) && std::abs (m.extraParams()[0]->get() - 0.6f) < 0.001f, "it comes back as it was");
    run (0.1);
    check (std::abs (run (0.2, { on (69) }) - 0.6f) < 0.02f, "and plays on");

    // As an effect
    check (list->effects().size() == 1 && list->effects()[0].name == "Some effect", "effects are found");
    auto* fx = dynamic_cast<PluginModule*> (c.addEffect ("plugin-effect", 0));
    check (fx != nullptr && fx->displayName() == "Plugin" && ! fx->info.isInstrument, "an effect can be a plugin");
    fx->choose (list->effects()[0]);
    check (fx->displayName() == "Some effect", "and goes by its name");
    const auto fxUp = [&] { return fx->isRunning() && fx->extraParams().size() == 2; };
    check (until (fxUp), "it starts: " + fx->status());
    check (std::abs (run (0.3) - 0.6f) < 0.02f, "and lets the sound through");
    fx->extraParams()[0]->set (0.25f);
    until ([&] { return std::abs (run (0.05) - 0.3f) < 0.02f; });
    check (std::abs (run (0.3) - 0.3f) < 0.02f, "and does what it does to it");
    check (until ([&] { return std::abs (kept (*fx)[0] - 0.25f) < 0.001f; }), "and says what it keeps");
    {
        Chain other; effectsOff (other);
        other.loadState (*c.saveState());
        auto* o = dynamic_cast<PluginModule*> (&other.effectAt (0));
        check (o != nullptr && until ([&] { return o->isRunning() && o->extraParams().size() == 2 && std::abs (o->extraParams()[0]->get() - 0.25f) < 0.001f; }), "it is kept in a sound");
    }
    {
        // Presets, which are kept for each plugin apart
        PatchLibrary lib (temp.getChildFile ("plugin presets"));
        const auto key = PatchLibrary::presetKey (*fx), other = PatchLibrary::presetKey (m);
        check (key != other && key.contains (fx->pluginName()) && other.contains (m.pluginName()), "each plugin has presets of its own: " + key + ", " + other);
        check (lib.savePreset ("Quarter", *fx).wasOk() && lib.presetsOf (key) == juce::StringArray { "Quarter" } && lib.presetsOf (other).isEmpty(), "a plugin's settings can be kept as a preset");
        check (std::none_of (lib.entries().begin(), lib.entries().end(), [] (const auto& e) { return e.name == "Quarter"; }), "an effect's is not a sound");
        fx->extraParams()[0]->set (0.75f);
        check (until ([&] { return std::abs (kept (*fx)[0] - 0.75f) < 0.001f; }) && lib.loadPreset ("Quarter", *fx)
                   && until ([&] { return fxUp() && std::abs (fx->extraParams()[0]->get() - 0.25f) < 0.001f; }), "and come back: " + juce::String (fx->extraParams().empty() ? -1.0f : fx->extraParams()[0]->get()));
        check (lib.savePreset ("Loud", m).wasOk(), "an instrument's too");
        const auto entry = std::find_if (lib.entries().begin(), lib.entries().end(), [] (const auto& e) { return e.name == "Loud"; });
        Chain fresh; effectsOff (fresh);
        check (entry != lib.entries().end() && entry->isPreset && lib.load ((int) (entry - lib.entries().begin()), fresh), "which is a sound in the list");
        auto* again = dynamic_cast<PluginModule*> (&fresh.instrument());
        check (again != nullptr && again->pluginName() == m.pluginName() && until ([&] { return again->isRunning() && again->extraParams().size() == 2 && std::abs (again->extraParams()[0]->get() - m.extraParams()[0]->get()) < 0.001f; }),
               "and brings the plugin with its settings");
    }
    check (until ([&] { return std::abs (run (0.05) - 0.3f) < 0.02f; }), "it plays on as before");
    fx->extraParams()[1]->set (1.0f);
    turn (100);
    check (until ([&] { run (0.01); return fx->remedy() == Module::Remedy::restartPlugin; }), "a crash is noticed: " + fx->status());
    check (std::abs (run (0.3) - 0.6f) < 0.02f, "and the sound goes on as it was");
    check (m.isRunning(), "the instrument is left alone");
    fx->restart();
    check (until (fxUp) && ! fx->extraParams()[1]->isOn() && std::abs (run (0.3) - 0.3f) < 0.02f, "it comes back as it was before");
    c.removeEffect (0);
    check (until ([&] { return ! fx->isRunning(); }), "it ends once it is taken out");
    check (std::abs (run (0.3) - 0.6f) < 0.02f, "and the sound is as before");
    run (0.1, { off (69) });
    PluginLink::patient = false;
    {
        const auto t = juce::Time::getMillisecondCounterHiRes();
        run (0.5, { on (TestPlugin::hangs) });
        // Waiting for it as patiently as when it starts (ten seconds a block) would take far longer than
        // this; how much less is up to the machine, so only that is checked
        check (juce::Time::getMillisecondCounterHiRes() - t < 8000.0, "one that hangs holds nothing up");
    }
    PluginLink::patient = true;
    check (until ([&] { return m.remedy() == Module::Remedy::restartPlugin; }), "and is noticed: " + m.status());
    m.restart();
    check (until (isUp), "and can be restarted");

    // Only while it is wanted
    c.use (c.wave());
    check (until ([&] { return ! m.isRunning(); }), "it ends when another instrument is chosen");
    c.use (m);
    check (until (isUp) && std::abs (m.extraParams()[0]->get() - 0.6f) < 0.001f, "and is as it was afterwards");
    library.load (library.defaultSound ("Refuses"), c);
    check (until ([&] { return m.remedy() == Module::Remedy::restartPlugin; }) && m.status().contains ("doesn't want to"), "one that can't be loaded says why: " + m.status());
    {
        auto strange = *saved;
        for (auto* e : strange.getChildWithTagNameIterator ("Module"))
            if (e->getStringAttribute ("id") == "plugin") for (auto* d : e->getChildIterator()) if (d->hasTagName ("PLUGIN")) { d->setAttribute ("name", "Evil"); d->setAttribute ("file", first.getChildFile ("Sine.testplugin").getFullPathName()); }
        c.loadState (strange);
        check (m.remedy() == Module::Remedy::findPlugin && ! m.isRunning() && c.saveState()->toString().contains ("Evil"), "a song can't start what isn't in the folders, but keeps what it had: " + m.status());
    }
    {
        Song song; AudioHost host (song); SongLibrary songs (temp);
        MainView view (song, host, library, songs, nullptr);
        for (const auto& d : list->instruments()) if (d.name == "Sine") view.playPlugin (d);
        auto& p = view.selectedPart().chain.plugin();
        check (until ([&] { return p.isRunning() && p.extraParams().size() == 2; }), "chosen on screen");
        int controls = 0;
        song.forEachControl ([&] (Param& x) { controls += x.spec.name == "Octave up"; });
        check (controls == 1, "its controls can be learned");
        auto* extra = view.addLayout (true);
        auto& copy = extra->keysplit.parts().front()->chain.plugin();
        check (until ([&] { return copy.isRunning(); }), "a copied layout has one of its own");
        list->setFolders ({ first.getFullPathName() });
        until ([&] { return ! list->isScanning(); }); turn (50);
        check (! library.instruments().contains ("Other") && p.isRunning(), "a folder can be taken away while playing");
    }
    list->setFolders ({});
    until ([&] { return ! list->isScanning(); });
    library.rescan();
    check (library.instruments().indexOf ("Sine") < 0, "without folders there are none");
   #if JUCE_LINUX
    c.use (c.wave());
    check (until ([] { return juce::File ("/dev/shm").findChildFiles (juce::File::findFiles, false, "*ek*").isEmpty(); }), "no shared memory is left behind");
   #endif
    place.deleteRecursively();
}

EK_TEST ("CLAP and LV2 plugins")
{
    const auto turn = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    const auto until = [&] (auto isSo) // for up to 30 seconds by the clock, as on macOS a turn can be over at once
    {
        for (const auto end = juce::Time::getMillisecondCounterHiRes() + 30000.0; ! isSo() && juce::Time::getMillisecondCounterHiRes() < end;) turn (10);
        return isSo();
    };
    const auto place = temp.getChildFile ("clap"), file = place.getChildFile ("deeper/Test.clap");
    file.getParentDirectory().createDirectory();
    check (juce::File (EK_TEST_CLAP).copyFileTo (file), "the test plugin is there");
    place.getChildFile ("Not a plugin.clap").replaceWithText ("nothing");
    place.getChildFile ("A folder.clap").createDirectory();

    {
        juce::AudioPluginFormatManager all;
        PluginWorker::addFormats (all);
        juce::StringArray names;
        for (auto* f : all.getFormats()) names.add (f->getName());
        check (names.contains ("VST3") && names.contains ("LV2") && names.contains ("CLAP"), "VST3, LV2 and CLAP plugins can be used: " + names.joinIntoString (","));
        const auto kept = PluginList::settings;
        PluginList::settings = temp.getChildFile ("Older plugins.xml");
        PluginList::settings.replaceWithText ("<Plugins><Folder path=\"/somewhere/vst3\"/></Plugins>");
        {
            const auto isLinux = (juce::SystemStats::getOperatingSystemType() & juce::SystemStats::Linux) != 0; // JUCE_LINUX is only defined on Linux
            PluginList older;
            check (older.folders()[0] == "/somewhere/vst3" && older.folders().contains (juce::File ("~/.clap").getFullPathName()) == isLinux, "a list of folders from before LV2 and CLAP gains their usual ones: " + older.folders().joinIntoString (";"));
            older.setFolders ({ "/somewhere/vst3", "/elsewhere" });
        }
        {
            PluginList later;
            check (later.folders().joinIntoString (";") == "/somewhere/vst3;/elsewhere", "but only once, so they can be taken away: " + later.folders().joinIntoString (";"));
        }
        PluginList::settings = kept;
       #if JUCE_LINUX
        check (PluginList::usualFolders().contains (juce::File ("~/.clap").getFullPathName()) && PluginList::usualFolders().contains (juce::File ("~/.lv2").getFullPathName()), "and are looked for where they are usually put");
       #endif
    }

    ClapFormat format;
    const auto paths = format.searchPathsForPlugins (juce::FileSearchPath (place.getFullPathName()), true, false);
   #if JUCE_MAC
    const auto expected = 3; // there a plugin is a folder, a bundle
   #else
    const auto expected = 2;
   #endif
    check (paths.size() == expected && paths.contains (file.getFullPathName()), "CLAP files are found, and folders named so aren't: " + paths.joinIntoString (","));
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, place.getChildFile ("Not a plugin.clap").getFullPathName());
    check (found.isEmpty(), "a file that isn't one is passed over");
    format.findAllTypesForFile (found, file.getFullPathName());
    check (found.size() == 2 && found[0]->name == "Test sine" && found[0]->isInstrument && found[0]->category == "Instrument|Synth" && found[0]->manufacturerName == "Nobody"
               && found.getLast()->name == "Test louder" && ! found.getLast()->isInstrument && found.getLast()->category == "Fx|Delay" && found[0]->uniqueId != found.getLast()->uniqueId,
           "each plugin in a file is known");

    // Played here, on threads like those of the program plugins run in
    juce::AudioPluginFormatManager formats;
    formats.addFormat (std::make_unique<ClapFormat>());
    juce::String problem;
    auto sine = formats.createPluginInstance (*found[0], 48000.0, 256, problem);
    check (sine != nullptr, "one starts: " + problem);
    const auto savedBy = [] (juce::AudioPluginInstance& p)
    {
        juce::MemoryBlock m;
        p.getStateInformation (m);
        std::array<float, 5> v {};
        if (m.getSize() == sizeof (v)) memcpy (v.data(), m.getData(), sizeof (v));
        return v;
    };
    if (sine != nullptr)
    {
        const auto& ps = sine->getParameters();
        check (ps.size() == 2 && ps[0]->getName (32) == "Level" && ps[1]->isBoolean() && dynamic_cast<juce::HostedAudioProcessorParameter*> (ps[0])->getParameterID() == "7", "with its controls");
        check (ps[0]->getCurrentValueAsText() == "50 %" && ps[1]->getText (1.0f, 16) == "On", "which are set as it says, in its words: " + ps[0]->getCurrentValueAsText());
        check (sine->getTotalNumInputChannels() == 0 && sine->getTotalNumOutputChannels() == 2 && sine->acceptsMidi() && ! sine->hasEditor(), "an instrument has an output only");
        sine->prepareToPlay (48000.0, 256);
        juce::AudioBuffer<float> b (2, 256);
        std::vector<float> heard;
        const auto play = [&] (juce::AudioPluginInstance& p, int blocks, std::vector<juce::MidiMessage> begin = {}, float input = 0.0f)
        {
            auto peak = 0.0f;
            heard.clear();
            std::thread ([&]
            {
                for (int i = 0; i < blocks; ++i)
                {
                    juce::MidiBuffer midi;
                    if (i == 0) for (auto& e : begin) midi.addEvent (e, 3);
                    for (int ch = 0; ch < 2; ++ch) juce::FloatVectorOperations::fill (b.getWritePointer (ch), input, 256);
                    const juce::ScopedLock l (p.getCallbackLock());
                    p.processBlock (b, midi);
                    peak = b.getMagnitude (0, 256);
                    for (int s = 0; s < 256; ++s) heard.push_back (b.getSample (0, s));
                }
            }).join();
            return peak;
        };
        const auto hertz = [&] { int n = 0; for (size_t i = 1; i < heard.size(); ++i) n += heard[i - 1] < 0.0f && heard[i] >= 0.0f; return n / ((double) heard.size() / 48000.0); };
        const auto on = [] (int n) { return juce::MidiMessage::noteOn (1, n, 0.8f); };
        const auto firstPeak = play (*sine, 100, { on (69) }); // half a second, to count the waves in
        check (std::abs (firstPeak - 0.5f) < 0.02f && std::abs (hertz() - 440.0) < 4.0, "it plays: " + juce::String (firstPeak) + ", " + juce::String (hertz()) + " Hz");
        check (play (*sine, 4, { juce::MidiMessage::noteOff (1, 69) }) == 0.0f, "and stops");
        ps[0]->setValueNotifyingHost (0.25f);
        check (std::abs (play (*sine, 40, { on (69) }) - 0.25f) < 0.02f, "its controls are passed on");
        struct Heard final : juce::AudioProcessorParameter::Listener
        {
            void parameterValueChanged (int, float v) override { last = v; ++times; }
            void parameterGestureChanged (int, bool) override {}
            std::atomic<float> last { -1.0f };
            std::atomic<int> times { 0 };
        } heardMoving;
        ps[1]->addListener (&heardMoving);
        play (*sine, 2, { on (5) });
        check (heardMoving.times == 1 && heardMoving.last == 1.0f && ps[1]->getValue() == 1.0f, "what it moves itself is heard");
        ps[1]->removeListener (&heardMoving);
        check (std::abs (play (*sine, 40, { on (69) }) - 0.25f) < 0.02f && std::abs (hertz() - 880.0) < 8.0, "and is what it plays: " + juce::String (hertz()));
        turn (300);
        for (int i = 0; i < 100 && savedBy (*sine)[3] <= 2.0f; ++i) turn (20); // however busy the machine
        const auto v = savedBy (*sine);
        check (v[0] == 0.25f && v[1] == 1.0f, "its settings are saved");
        check (v[2] == 0.0f, "everything is asked of it from the thread CLAP says: " + juce::String (v[2]) + " mistakes");
        check (v[3] > 2.0f && v[4] >= 1.0f, "it is given the timers and calls it asks for: " + juce::String (v[3]) + " ticks, " + juce::String (v[4]) + " calls");
        {
            juce::MemoryBlock m;
            sine->getStateInformation (m);
            auto again = formats.createPluginInstance (*found[0], 48000.0, 256, problem);
            again->setStateInformation (m.getData(), (int) m.getSize());
            check (again->getParameters()[0]->getValue() == 0.25f && again->getParameters()[1]->getValue() == 1.0f, "and come back in another");
            again->prepareToPlay (44100.0, 128);
            again->releaseResources();
            again->prepareToPlay (48000.0, 256);
            again = nullptr;
        }
        sine->releaseResources();
        check (savedBy (*sine)[2] == 0.0f, "and when it stops");
        sine = nullptr;
    }
    if (auto louder = formats.createPluginInstance (*found.getLast(), 48000.0, 256, problem))
    {
        check (louder->getTotalNumInputChannels() == 2 && ! louder->acceptsMidi(), "an effect has an input");
        louder->prepareToPlay (48000.0, 256);
        juce::AudioBuffer<float> b (2, 256);
        juce::MidiBuffer none;
        std::thread ([&]
        {
            for (int ch = 0; ch < 2; ++ch) juce::FloatVectorOperations::fill (b.getWritePointer (ch), 0.3f, 256);
            louder->processBlock (b, none);
        }).join();
        check (std::abs (b.getSample (1, 100) - 0.3f) < 0.001f, "and does what it does to it");
        check (savedBy (*louder)[2] == 0.0f, "on the right threads");
    }
    else check (false, "an effect starts: " + problem);

    // In the program plugins run in, as the player would choose one
    {
        juce::SharedResourcePointer<PluginList> list;
        list->setFolders ({ place.getFullPathName() });
        check (until ([&] { return ! list->isScanning(); }), "the folder is looked in");
        check (list->instruments().size() == 1 && list->instruments()[0].name == "Test sine" && list->effects().size() == 1, "CLAP plugins are in the plugin list");
        library.rescan();
        Chain c; effectsOff (c);
        c.prepare (48000.0, 256);
        auto& m = c.plugin();
        check (library.load (library.defaultSound ("Test sine"), c) && until ([&] { return m.isRunning() && m.extraParams().size() == 2; }), "one starts in its own program: " + m.status());
        juce::AudioBuffer<float> b (2, 256);
        auto peak = 0.0f;
        for (int i = 0; i < 80; ++i)
        {
            juce::MidiBuffer midi;
            if (i == 20) midi.addEvent (juce::MidiMessage::noteOn (1, 69, 0.8f), 0);
            c.render (b, midi);
            peak = b.getMagnitude (0, 256);
        }
        check (std::abs (peak - 0.5f) < 0.02f, "and plays: " + juce::String (peak));
        const auto before = c.saveState()->toString();
        m.extraParams()[0]->set (0.25f);
        const auto kept = until ([&] { return c.saveState()->toString() != before; }); // from its program, however slow the machine
        check (kept && m.extraParams()[0]->text() == "25 %", "and its settings are kept: " + m.extraParams()[0]->text());
        c.use (c.wave());
        check (until ([&] { return ! m.isRunning(); }), "and ends when it isn't wanted");
        list->setFolders ({});
        until ([&] { return ! list->isScanning(); });
        library.rescan();
    }
    place.deleteRecursively();
}

EK_TEST ("inside a DAW")
{
    Song s;
    AudioHost host (s, AudioHost::Kind::plugin);
    check (host.isPlugin() && host.devices.getCurrentAudioDevice() == nullptr && host.useInputs().isEmpty(), "no sound card is opened: the DAW has it");
    juce::AudioBuffer<float> b (2, 512);
    juce::MidiBuffer m;
    int clock = 0;
    const auto block = [&] (int size, bool tone = false, int outs = 2)
    {
        // As a DAW gives it: the input in the same channels as the output
        b.setSize (2, size, false, false, true);
        for (int i = 0; i < size; ++i) { b.setSample (0, i, tone ? 0.25f * (float) std::sin (0.05 * clock++) : 1.0f); b.setSample (1, i, tone ? 0.0f : 1.0f); }
        host.process (b.getArrayOfReadPointers(), tone ? 2 : 0, b.getArrayOfWritePointers(), outs, size, &m);
        m.clear();
        return b.getMagnitude (0, 0, size);
    };
    check (block (256) == 0.0f, "silent until the DAW has prepared it");
    host.prepare (48000.0, 256);
    host.prepare (44100.0, 512); // again, without releasing in between, as some DAWs do

    SongLibrary songs (temp);
    juce::PropertySet session;
    auto view = std::make_unique<MainView> (s, host, library, songs, &session);
    m.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 100); // to the sound a new EasyKeys starts with
    auto peak = 0.0f;
    for (int i = 0; i < 130; ++i) peak = juce::jmax (peak, block (512));
    check (peak > 0.01f && peak < 1.0f, "plays the DAW's notes: " + juce::String (peak));
    check (host.lastNote == 60 && host.midiCount > 0, "and shows them");
    for (int size : { 4096, 37 }) check (std::isfinite (block (size)), "in blocks larger than it was told of, and smaller");

    host.takeMoved();
    m.addEvent (juce::MidiMessage::controllerEvent (1, 7, 100), 3);
    block (512);
    const auto moved = host.takeMoved();
    check (! moved.empty() && moved.back().code == Param::codeOf (1, 7), "its controllers can be learned");
    host.usePedalAsSwitch (true);
    m.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 0);
    block (512);
    check (! host.sustain, "a pedal that is a switch doesn't sustain");
    host.usePedalAsSwitch (false);

    // Its tempo and transport
    check (! s.transportRuns() && s.tempoNow() == (double) s.tempo.natural(), "keeps its own tempo while the DAW says none");
    host.setDawPosition ({ true, 123.4, 16.0, true, 3 });
    block (441);
    check (s.tempoNow() == 123.4 && s.transportRuns(), "plays at the DAW's exact tempo, and with its transport");
    const auto expected = 16.0 + 441.0 * 123.4 / 60.0 / 44100.0;
    check (std::abs (s.beatNow() - expected) < 1.0e-6, "on its beat: " + juce::String (s.beatNow(), 6));
    host.setDawPosition ({ true, 123.4, 4.0, true, 3 }); // looped back
    block (441);
    check (s.beatNow() < 4.1, "and goes back with it when it loops");
    host.setDawPosition ({ true, 90.0, 4.0, false, 3 });
    block (441);
    check (! s.transportRuns() && s.tempoNow() == 90.0 && host.dawTempo == 90.0 && host.dawBeatsInBar == 3, "stops with it, still at its tempo");
    check (waitFor ([&] { return s.tempo.natural() == 90.0f && s.beatsInBar.choiceIndex() + 2 == 3; }), "and the screen shows its tempo and bars");
    host.followsDaw = false;
    host.setDawPosition ({ true, 140.0, 4.0, true, 4 });
    block (441);
    check (! s.transportRuns() && s.tempoNow() == (double) s.tempo.natural() && host.dawTempo == 0.0, "or keeps its own, if told to");
    host.followsDaw = true;
    view->saveSession();
    check (session.getBoolValue ("followsDaw", false), "which is saved with the project");
    host.setDawPosition ({});
    block (441);

    host.panic();
    for (int i = 0; i < 40; ++i) block (512);
    s.addInput (AudioInput::Kind::other);
    s.inputsLive = true;
    auto heard = 0.0f;
    for (int i = 0; i < 30; ++i) heard = block (512, true);
    check (std::abs (heard - 0.2f) < 0.03f, "the DAW's input is heard: " + juce::String (heard) + ", expected 0.2");
    const auto stereo = 0.5f * (b.getMagnitude (0, 0, 512) + b.getMagnitude (1, 0, 512));
    const auto mono = block (512, true, 1);
    check (mono > 0.05f && mono < stereo + 0.03f, "and in mono: " + juce::String (mono));
    s.removeInput (*s.inputs().front());

    // The session goes into the DAW's project, as the application's goes into its settings file
    s.level.set (0.3f);
    view->saveSession();
    const auto xml = session.createXml ("Session");
    check (xml != nullptr && session.getXmlValue ("song") != nullptr, "the session is kept for the project");
    Song other;
    AudioHost otherHost (other, AudioHost::Kind::plugin);
    juce::PropertySet reopened;
    MainView again (other, otherHost, library, songs, &reopened);
    reopened.restoreFromXml (*xml);
    again.reloadSession();
    check (other.saveState()->toString() == s.saveState()->toString(), "and opened from it");
    check (juce::approximatelyEqual (other.level.get(), 0.3f), "as it was left");

    // The size of its window, which not every DAW lets the player drag
    check (view->windowSizes().getNumItems() == 0, "no sizes to choose from where there is no window to change");
    float size = 1.0f;
    view->windowScale = [&] { return size; };
    view->setWindowScale = [&] (float to) { size = to; };
    int sizes = 0; juce::String ticked, names;
    const auto menu = view->windowSizes();
    for (juce::PopupMenu::MenuItemIterator i (menu); i.next();)
        if (const auto& item = i.getItem(); item.action)
        {
            ++sizes; names << item.text << " ";
            if (item.isTicked) ticked << item.text;
            if (item.text.startsWith ("1.5x")) item.action();
        }
    check (sizes == 6 && ticked.startsWith ("1x") && names.contains ("2x") && size == 1.5f, "the window can be made larger: " + names);

    view = nullptr;
    host.release();
    check (block (256) == 0.0f, "silent once the DAW has let it go");
    host.prepare (48000.0, 256);
}
