// Renders real audio offline, so it needs neither a sound card nor a MIDI keyboard.

#include <atomic>
#include <cstdio>
#include "Tests.h"
#if JUCE_LINUX
 #include <dlfcn.h>
#endif
#include "effects/Sequencer.h"
#include "effects/Pedalboard.h"
#include "effects/DelayAdvanced.h"
#include "effects/Equalizers.h"
#include "ui/PedalboardPanel.h"

#if JUCE_WINDOWS
 #define EK_POPEN _popen
 #define EK_PCLOSE _pclose
#else
 #define EK_POPEN popen
 #define EK_PCLOSE pclose
#endif

static constexpr const char* passedMark = "SECTION PASSED";

/** The names of all sections, in the order of the files. */
static juce::StringArray sectionNames()
{
    auto& all = TestPiece::all();
    std::sort (all.begin(), all.end(), [] (const TestPiece& a, const TestPiece& b) { const auto c = std::strcmp (a.file, b.file); return c != 0 ? c < 0 : a.line < b.line; });
    juce::StringArray names;
    for (const auto& s : all) for (auto* n : s.names) names.add (n);
    return names;
}

/** One section in this very process. */
static bool runHere (const juce::String& name, const juce::File& temp, PatchLibrary& library)
{
    for (const auto& s : TestPiece::all())
        for (auto* n : s.names)
            if (name == n)
            {
                currentSection = name;
                const auto failedBefore = failures, checkedBefore = checks;
                const auto from = juce::Time::getMillisecondCounterHiRes();
                std::cout << "--- " << name << std::endl;
                s.run (temp, library);
                const auto count = checks - checkedBefore, failed = failures - failedBefore;
                std::cout << count << " checks in " << (int) ((juce::Time::getMillisecondCounterHiRes() - from) / 1000.0) << " s: " << name << std::endl;
                std::cout << (failed == 0 ? juce::String (passedMark) : juce::String (failed) + " FAILED") << std::endl;
                return failed == 0;
            }
    std::cout << "There is no section called " << name << std::endl;
    return false;
}

/** All of them, each in a process of its own, so that a crash or too little memory costs one and not the rest.
    What has passed is noted beside this program, with its fingerprint: --resume leaves those out, unless the
    program was built anew. --jobs=2 runs two at a time. */
static int runAll (const juce::StringArray& names, bool resume, int jobs)
{
    const auto me = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    const auto notes = me.getSiblingFile (me.getFileNameWithoutExtension() + ".passed");
    const auto print = juce::SHA256 (me).toHexString();
    auto passed = juce::StringArray::fromLines (notes.loadFileAsString());
    if (! resume || passed.isEmpty() || passed[0] != print)
    {
        if (resume) std::cout << "Nothing to resume for this build: starting afresh" << std::endl;
        passed = juce::StringArray (print);
    }
    notes.replaceWithText (passed.joinIntoString ("\n") + "\n");

    std::mutex lock;
    std::atomic<int> next { 0 };
    juce::StringArray bad;
    juce::int64 total = 0;
    int skipped = 0;
    const auto work = [&]
    {
        for (int i; (i = next++) < names.size();)
        {
            const auto name = names[i];
            {
                const std::scoped_lock hold (lock);
                if (passed.indexOf (name, false, 1) > 0) { ++skipped; continue; }
            }
            auto command = me.getFullPathName().quoted() + " " + ("--only=" + name).quoted() + " 2>&1";
           #if JUCE_WINDOWS
            command = command.quoted(); // cmd.exe takes one pair away
           #endif
            std::string said;
            auto* out = EK_POPEN (command.toRawUTF8(), "r");
            if (out != nullptr)
                for (char line[4096]; std::fgets (line, sizeof (line), out) != nullptr;)
                {
                    if (jobs == 1) std::cout << line << std::flush; // as it comes, to show where it stalls
                    said += line;
                }
            // Both: a crash while it ends comes after the mark, and one before it has no mark
            const auto isOk = out != nullptr && EK_PCLOSE (out) == 0 && said.find (passedMark) != std::string::npos;
            const std::scoped_lock hold (lock);
            if (jobs > 1) std::cout << said << std::flush;
            if (const auto at = said.rfind (" checks in "); at != std::string::npos) total += juce::String (said.substr (said.rfind ('\n', at) + 1, 12)).getLargeIntValue();
            if (isOk) { passed.add (name); notes.appendText (name + "\n"); }
            else { bad.add (name); std::cout << "FAILED OR STOPPED: " << name << std::endl; }
        }
    };
    std::vector<std::thread> others;
    for (int i = 1; i < jobs; ++i) others.emplace_back (work);
    work();
    for (auto& t : others) t.join();
    std::cout << names.size() - skipped - bad.size() << " sections passed, " << total << " checks";
    if (skipped > 0) std::cout << "; " << skipped << " had passed before";
    std::cout << std::endl << (bad.isEmpty() ? juce::String ("ALL PASSED") : juce::String (bad.size()) + " FAILED: " + bad.joinIntoString ("; ") + "\nRun again with --resume for only these") << std::endl;
    return bad.isEmpty() ? 0 : 1;
}

int makeSaved (const juce::File& folder, PatchLibrary& library); // TestSaved.cpp

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::ScopedNoDenormals noDenormals;
    const juce::ArgumentList args (argc, argv);

   #if JUCE_LINUX
    // X11 makes tables when the first cursor needs them, and keeps them. JUCE unloads it at the end, and the memory check, which looks after
    // that, then takes them for leaks. So it stays loaded here; where there is none, nothing needs it
    dlopen ("libX11.so.6", RTLD_NOW | RTLD_NODELETE);
   #endif

    // Plugins run in another copy of this very program
    PluginWorker::extraFormats = [] (juce::AudioPluginFormatManager& m) { m.addFormat (std::make_unique<TestFormat>()); };
    if (const juce::StringArray all (argv + 1, argc - 1); PluginWorker::isWorker (all))
    {
        const auto worker = PluginWorker::start (all);
        // Turned by hand: on macOS a console program's runDispatchLoop() can return at once, leaving the work undone
        while (! juce::MessageManager::getInstance()->hasStopMessageBeenSent()) juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        return 0;
    }

    // A process to watch, for the test of what the computer is doing: it waits, then ends
    if (args.containsOption ("--idle"))
    {
        juce::Thread::sleep (juce::jlimit (0, 10000, args.getValueForOption ("--idle").getIntValue()));
        return 0;
    }

    // Each line as it is written, so that a crash on a build machine still shows how far it got, and where
    std::cout << std::unitbuf;

    // Every built-in instrument's settings, one a line, for working on them
    if (args.containsOption ("--list-settings"))
    {
        Chain c;
        juce::StringArray ids { "obxf", "fm", "ladder", "wave", "supersaw", "bassline", "mono", "poly", "fmmatrix", "grand", "morph", "hyper", "patch", "pin", "duo", "atomic", "binaural", "computer8", "console8", "console16" };
        for (const auto& later : laterInstruments()) ids.add (later.id);
        for (const auto& id : ids)
            if (auto* m = c.instrumentWithId (id))
            for (auto* p : m->params())
                std::cout << m->info.id << "\t" << p->spec.id << "\t" << p->spec.name << "\t" << (int) p->spec.kind << "\t"
                          << p->spec.toNatural (0.0f) << "\t" << p->spec.toNatural (1.0f) << "\t" << p->spec.toNatural (p->spec.defaultValue) << std::endl;
        return 0;
    }
    if (args.containsOption ("--import")) return importFrom (args);
    if (args.containsOption ("--notes")) // --notes=<folder> --instrument=<id> --keys=36,48 [--velocity=0.8] [--held=5] [--set=place:20,tone:0.5]: a file for each, to measure
    {
        const auto folder = args.getFileForOption ("--notes");
        folder.createDirectory();
        Chain c; effectsOff (c);
        auto* m = c.instrumentWithId (args.getValueForOption ("--instrument"));
        if (m == nullptr) { std::cout << "no such instrument" << std::endl; return 2; }
        c.use (*m);
        for (const auto& s : juce::StringArray::fromTokens (args.getValueForOption ("--set"), ",", {}))
            if (auto* p = m->findParam (s.upToFirstOccurrenceOf (":", false, false))) p->set (Module::positionOf (*p, s.fromFirstOccurrenceOf (":", false, false).getFloatValue()));
            else { std::cout << "no such setting: " << s << std::endl; return 2; }
        const auto velocity = args.containsOption ("--velocity") ? args.getValueForOption ("--velocity").getFloatValue() : 0.8f;
        const auto held = args.containsOption ("--held") ? args.getValueForOption ("--held").getDoubleValue() : 5.0;
        for (const auto& k : juce::StringArray::fromTokens (args.getValueForOption ("--keys"), ",", {}))
        {
            c.prepare (48000, 256);
            juce::AudioBuffer<float> all (2, (int) (held * 48000)), b (2, 256);
            for (int at = 0; at + 256 <= all.getNumSamples(); at += 256)
            {
                juce::MidiBuffer midi;
                if (at == 0) midi.addEvent (juce::MidiMessage::noteOn (1, k.getIntValue(), velocity), 0);
                c.render (b, midi);
                for (int ch = 0; ch < 2; ++ch) all.copyFrom (ch, at, b, ch, 0, 256);
            }
            const auto file = folder.getChildFile (juce::MidiMessage::getMidiNoteName (k.getIntValue(), true, true, 4).toLowerCase() + "_m.wav");
            file.deleteFile();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> to (file.createOutputStream());
            if (auto w = wav.createWriterFor (to, juce::AudioFormatWriterOptions {}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (24))) w->writeFromAudioSampleBuffer (all, 0, all.getNumSamples());
        }
        return 0;
    }

    const auto names = sectionNames();
    if (args.containsOption ("--list-sections")) { std::cout << names.joinIntoString ("\n") << std::endl; return 0; }
    // --only=<name> is one section, --section=<part of a name> all that have it, both in this process
    juce::StringArray chosen;
    if (args.containsOption ("--only")) { if (const auto n = args.getValueForOption ("--only"); names.contains (n)) chosen.add (n); }
    else if (args.containsOption ("--section")) { for (const auto& n : names) if (n.containsIgnoreCase (args.getValueForOption ("--section"))) chosen.add (n); }
    if (chosen.isEmpty() && (args.containsOption ("--only") || args.containsOption ("--section")))
    {
        std::cout << "No section is called that. There are:\n" << names.joinIntoString ("\n") << std::endl;
        return 2;
    }
    if (argc == 1 || args.containsOption ("--resume") || args.containsOption ("--jobs"))
        return runAll (names, args.containsOption ("--resume"), juce::jlimit (1, 8, juce::jmax (1, args.getValueForOption ("--jobs").getIntValue())));
    // The plugin, as a DAW sees it: found in its bundle, played, its screen opened, saved into a
    // project and opened again from it. Run with a home folder of its own (see CMakeLists.txt).
    if (args.containsOption ("--vst3"))
    {
        std::cout << "--- the VST3 plugin" << std::endl;
        const auto bundle = juce::File (args.getValueForOption ("--vst3"));
        juce::VST3PluginFormat format;
        juce::OwnedArray<juce::PluginDescription> found;
        format.findAllTypesForFile (found, bundle.getFullPathName());
        check (found.size() == 1 && found[0]->isInstrument && found[0]->name == "EasyKeys", "a DAW finds one instrument in " + bundle.getFullPathName());
        if (found.size() != 1) return 1;
        const auto make = [&]
        {
            juce::String error;
            auto p = format.createInstanceFromDescription (*found[0], 48000.0, 512, error);
            check (p != nullptr, "it loads " + error);
            return p;
        };
        const auto settle = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (300); };

        // JUCE's host keeps what the plugin saved, which is XML in binary form, as text within XML of its own
        const auto unwrapped = [] (const juce::MemoryBlock& block) -> std::unique_ptr<juce::XmlElement>
        {
            const auto outer = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize());
            const auto* inner = outer != nullptr ? outer->getChildByName ("IComponent") : nullptr;
            juce::MemoryBlock own;
            if (inner == nullptr || ! own.fromBase64Encoding (inner->getAllSubText())) return nullptr;
            return juce::AudioProcessor::getXmlFromBinary (own.getData(), (int) own.getSize());
        };
        const auto wrapped = [] (const juce::XmlElement& project)
        {
            juce::MemoryBlock own, block;
            juce::AudioProcessor::copyXmlToBinary (project, own);
            juce::XmlElement outer ("VST3PluginState");
            outer.createNewChildElement ("IComponent")->addTextElement (own.toBase64Encoding());
            juce::AudioProcessor::copyXmlToBinary (outer, block);
            return block;
        };

        auto plugin = make();
        if (plugin == nullptr) return 1;
        check (plugin->getTotalNumOutputChannels() == 2 && plugin->getTotalNumInputChannels() == 0, "it plays in stereo, with its input off at first");
        plugin->prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> b (2, 512);
        juce::MidiBuffer m;
        const auto play = [&] (juce::AudioProcessor& p, double seconds, int note, int size = 512) // never more than it was told of
        {
            auto peak = 0.0f;
            b.setSize (2, size, false, false, true);
            for (int done = 0; done < (int) (seconds * p.getSampleRate()); done += size)
            {
                b.clear();
                if (done == 0 && note >= 0) m.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 10);
                p.processBlock (b, m);
                m.clear();
                const auto level = b.getMagnitude (0, size);
                if (! std::isfinite (level)) return -1.0f;
                peak = juce::jmax (peak, level);
            }
            return peak;
        };
        settle();
        const auto peak = play (*plugin, 1.5, 60);
        check (peak > 0.01f && peak <= 1.0f, "it plays a note: " + juce::String (peak));

        if (std::unique_ptr<juce::AudioProcessorEditor> editor (plugin->createEditorAndMakeActive()); editor != nullptr)
        {
            check (editor->getWidth() >= 800 && editor->getHeight() >= 500, "its screen opens");
            editor->setSize (1000, 625);
            settle();
            plugin->editorBeingDeleted (editor.get());
        }
        else check (false, "its screen opens");
        check (play (*plugin, 0.2, -1) >= 0.0f, "and it plays on when its screen is closed");

        juce::MemoryBlock state;
        plugin->getStateInformation (state);
        if (args.containsOption ("--make-saved")) // --make-saved=tests/saved/<version>, after the same without --vst3: a project with the song that made
        {
            const auto folder = args.getFileForOption ("--make-saved");
            auto xml = unwrapped (state);
            if (xml == nullptr) return 1;
            auto* value = xml->getChildByName ("Session")->getChildByAttribute ("name", "song");
            value->setAttribute ("val", folder.getChildFile ("Everything.song").loadFileAsString());
            juce::AudioProcessor::copyXmlToBinary (*xml, state);
            return folder.getChildFile ("Project.state").replaceWithData (state.getData(), state.getSize()) ? 0 : 1;
        }
        check (state.getSize() > 100, "it saves into the project");
        plugin->releaseResources();
        plugin = nullptr;

        auto again = make();
        if (again == nullptr) return 1;
        again->setStateInformation (state.getData(), (int) state.getSize());
        settle();
        juce::MemoryBlock reopened;
        again->getStateInformation (reopened);
        check (reopened == state, "and opens from it as it was");
        if (auto other = make()) // some DAWs do both on a thread of their own, before the screen has had its turn
        {
            juce::MemoryBlock atOnce;
            std::atomic<bool> isDone { false };
            std::thread daw ([&] { other->setStateInformation (state.getData(), (int) state.getSize()); other->getStateInformation (atOnce); isDone = true; });
            for (int i = 0; i < 1000 && ! isDone; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            daw.join();
            check (atOnce == state, "and says so at once when asked");
        }
        for (const auto& version : juce::File (EK_SAVED_FILES).findChildFiles (juce::File::findDirectories, false)) // projects of earlier releases
        {
            juce::MemoryBlock file, now;
            check (version.getChildFile ("Project.state").loadFileAsData (file), "a project from " + version.getFileName());
            auto old = make();
            if (old == nullptr) return 1;
            const auto was = juce::AudioProcessor::getXmlFromBinary (file.getData(), (int) file.getSize());
            if (was == nullptr) { check (false, "that can be read"); continue; }
            const auto project = wrapped (*was);
            old->setStateInformation (project.getData(), (int) project.getSize());
            settle();
            old->getStateInformation (now);
            const auto is = unwrapped (now);
            const auto song = [] (const juce::XmlElement* xml)
            {
                const auto* session = xml != nullptr ? xml->getChildByName ("Session") : nullptr;
                const auto* value = session != nullptr ? session->getChildByAttribute ("name", "song") : nullptr;
                return value != nullptr ? juce::parseXML (value->getStringAttribute ("val")) : nullptr;
            };
            const auto before = song (was.get()), after = song (is.get());
            check (before != nullptr && after != nullptr && before->getStringAttribute ("name").isNotEmpty() && after->getStringAttribute ("name") == before->getStringAttribute ("name")
                       && after->getNumChildElements() == before->getNumChildElements(), "opens with its song");
            // One from a later release goes back into the project just as it was, whether all of it is newer or only the song
            juce::String later;
            const auto held = [&] { const auto x = unwrapped (now); return x != nullptr ? x->toString() : juce::String(); };
            for (const auto onlySong : { false, true })
            {
                juce::XmlElement changed (*was);
                auto* value = changed.getChildByName ("Session")->getChildByAttribute ("name", "song");
                if (onlySong) value->setAttribute ("val", value->getStringAttribute ("val").replace ("<Song format=\"1\"", "<Song format=\"1000\""));
                else          changed.setAttribute ("version", 1000);
                later = changed.toString();
                check (later != was->toString(), "a project from a newer EasyKeys");
                const auto block = wrapped (changed);
                old->setStateInformation (block.getData(), (int) block.getSize());
                settle();
                old->getStateInformation (now);
                check (held() == later, onlySong ? "with a newer song is left as it is" : "is left as it is");
            }
            old->setStateInformation (project.getData(), (int) project.getSize());
            settle();
            old->getStateInformation (now);
            check (held() != later, "until another is opened");
        }
        again->prepareToPlay (44100.0, 256);
        const auto replayed = play (*again, 1.5, 64, 256);
        check (replayed > 0.01f && replayed <= 1.0f, "and plays again: " + juce::String (replayed));
        again->releaseResources();
        again = nullptr;
        settle();
        std::cout << (failures == 0 ? "All passed" : juce::String (failures) + " failed") << std::endl;
        return failures == 0 ? 0 : 1;
    }

   #if JUCE_LINUX && defined (__GLIBC__)
    // What each instrument costs when it is ready to play, as every part of every loaded layout holds one of each
    if (args.containsOption ("--levels")) // [--names=<file with a name in each line>] [--of=<instrument's name>]: what Levels.cpp should say; without names, for the later instruments
    {
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("easykeys-levels-" + juce::Uuid().toString()); PatchLibrary lib (folder);
        juce::StringArray names; if (args.containsOption ("--names")) args.getFileForOption ("--names").readLines (names);
        const auto only = args.getValueForOption ("--of");
        Chain c; effectsOff (c);
        for (int i = 0; i < (int) lib.entries().size(); ++i)
        {
            const auto& e = lib.entries()[(size_t) i];
            if (e.isUser() || e.isPreset || e.isKeysplit || (only.isNotEmpty() && e.instrument != only) || (names.isEmpty() ? only.isEmpty() && laterInstrument (e.instrument) == nullptr : ! names.contains (e.name))) continue;
            if (! lib.load (i, c)) continue;
            const auto id = c.instrument().info.id;
            const auto chord = loudnessOf (c, { 48, 55, 60, 64 }), single = loudnessOf (c, { 57 }), low = loudnessOf (c, { 36 });
            const auto now = levelOf (id, e.name);
            const auto more = std::min ({ loudTarget - std::max (chord.loud, std::max (single.loud, low.loud) + 3.0f), juce::Decibels::gainToDecibels (1.1f / chord.peak), juce::Decibels::gainToDecibels (0.8f / juce::jmax (low.peak, single.peak)) });
            std::cout << "        { \"" << id << "\", \"" << e.name << "\", " << juce::String (now + more, 1) << "f }, // " << juce::String (chord.loud, 1) << " " << juce::String (single.loud, 1) << " " << juce::String (low.loud, 1) << " peaks " << juce::String (chord.peak, 2) << " " << juce::String (single.peak, 2) << " off by " << juce::String (more, 1) << std::endl;
        }
        folder.deleteRecursively();
        return 0;
    }
    if (args.containsOption ("--memory"))
    {
        const auto heap = [] { const auto m = mallinfo2(); return (double) (m.uordblks + m.hblkhd) / 1048576.0; };
        const auto cost = [&] (const char* name, auto make)
        {
            auto first = make(); // what all copies share, made by the first, isn't counted
            first->prepareToPlay (48000, 256);
            if (auto* mod = dynamic_cast<Module*> (first.get())) mod->chosen();
            const auto before = heap();
            std::vector<std::unique_ptr<juce::AudioProcessor>> made;
            for (int i = 0; i < 4; ++i) { made.push_back (make()); made.back()->prepareToPlay (48000, 256); }
            const auto ready = heap();
            for (auto& m : made) if (auto* mod = dynamic_cast<Module*> (m.get())) mod->chosen();
            std::cout << name << ": " << (ready - before) / 4.0 << " MB, and " << (heap() - ready) / 4.0 << " MB more once chosen" << std::endl;
        };
        cost ("Chain, everything in it", [] { struct C : juce::AudioProcessor {
            Chain c; C() {} const juce::String getName() const override { return {}; } void prepareToPlay (double r, int b) override { c.prepare (r, b); }
            void releaseResources() override {} void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
            double getTailLengthSeconds() const override { return 0; } bool acceptsMidi() const override { return true; } bool producesMidi() const override { return false; }
            juce::AudioProcessorEditor* createEditor() override { return nullptr; } bool hasEditor() const override { return false; }
            int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; } void setCurrentProgram (int) override {}
            const juce::String getProgramName (int) override { return {}; } void changeProgramName (int, const juce::String&) override {}
            void getStateInformation (juce::MemoryBlock&) override {} void setStateInformation (const void*, int) override {} };
            return std::make_unique<C>(); });
       #define EASYKEYS_COST(T) cost (#T, [] { return std::make_unique<T>(); });
        EASYKEYS_COST (ObxfModule) EASYKEYS_COST (FmModule) EASYKEYS_COST (OrganModule) EASYKEYS_COST (LadderModule) EASYKEYS_COST (ClavModule)
        EASYKEYS_COST (SupersawModule) EASYKEYS_COST (BassLineModule) EASYKEYS_COST (MonoSynthModule) EASYKEYS_COST (VintagePolyModule)
        EASYKEYS_COST (FmMatrixModule) EASYKEYS_COST (GrandPolyModule) EASYKEYS_COST (MorphLeadModule) EASYKEYS_COST (HyperSynthModule)
        EASYKEYS_COST (PatchSynthModule) EASYKEYS_COST (PinSynthModule) EASYKEYS_COST (DuoSynthModule) EASYKEYS_COST (AtomicModule) EASYKEYS_COST (BinauralModule) EASYKEYS_COST (ComputerChipModule) EASYKEYS_COST (Console8Module) EASYKEYS_COST (Console16Module) EASYKEYS_COST (PipeOrganModule) EASYKEYS_COST (PianoModule) EASYKEYS_COST (GuitarModule) EASYKEYS_COST (BassModule) EASYKEYS_COST (VoiceModule) EASYKEYS_COST (WaveModule) EASYKEYS_COST (VocoderModule)
        EASYKEYS_COST (SamplerModule) EASYKEYS_COST (PlayerModule) EASYKEYS_COST (Arpeggiator)
        for (const auto& later : laterInstruments()) cost (later.name, [&later] { return std::unique_ptr<juce::AudioProcessor> (later.make().release()); });
        cost ("PluginModule", [] { return std::make_unique<PluginModule>(); });
        cost ("drive", [] { return std::unique_ptr<juce::AudioProcessor> (createDrive().release()); });
        cost ("filter", [] { return std::unique_ptr<juce::AudioProcessor> (createFilter().release()); });
        for (auto* id : { "eq31", "parameq", "delayadv" }) cost (id, [id] { return std::unique_ptr<juce::AudioProcessor> (Chain::makeEffect (id).release()); });
        cost ("eq", [] { return std::unique_ptr<juce::AudioProcessor> (createEq().release()); });
        cost ("chorus", [] { return std::unique_ptr<juce::AudioProcessor> (createChorus().release()); });
        cost ("delay", [] { return std::unique_ptr<juce::AudioProcessor> (createDelay().release()); });
        cost ("tape", [] { return std::unique_ptr<juce::AudioProcessor> (createTape().release()); });
        cost ("amp", [] { return std::unique_ptr<juce::AudioProcessor> (createAmplifier().release()); });
        cost ("pedalboard", [] { return std::unique_ptr<juce::AudioProcessor> (createPedalboard().release()); });
        cost ("reverb", [] { return std::unique_ptr<juce::AudioProcessor> (createReverb().release()); });
       #undef EASYKEYS_COST
        return 0;
    }
   #endif
   #if ! JUCE_LINUX // where the memory and thread checks have handlers of their own
    juce::SystemStats::setApplicationCrashHandler ([] (void*)
    {
        std::cout << "CRASHED\n" << juce::SystemStats::getStackBacktrace() << std::endl;
        std::_Exit (3);
    });
   #endif

    // Not getNonexistentChildFile: two test processes started at once can choose the same one
    auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("easykeys-test-" + juce::Uuid().toString());
    deletedGoToTrash = false; // the tests leave the player's Trash alone
    makeTestBank (temp.getChildFile ("samples/test"));
   #if JUCE_WINDOWS
    _putenv_s ("EASYKEYS_SAMPLES", temp.getChildFile ("samples").getFullPathName().toRawUTF8());
   #else
    setenv ("EASYKEYS_SAMPLES", temp.getChildFile ("samples").getFullPathName().toRawUTF8(), 1);
   #endif
    SampleStore::patient = BackingTrack::patient = true;
    PluginLink::patient = true;
    PluginList::settings = temp.getChildFile ("Plugins.xml");
    PatchLibrary library (temp);

    const auto tablesFrom = juce::Time::getMillisecondCounterHiRes();
    wavetables();
    std::cout << "wavetables worked out in " << juce::Time::getMillisecondCounterHiRes() - tablesFrom << " ms" << std::endl;

    if (args.containsOption ("--make-saved")) // --make-saved=tests/saved/<version>: what this version saves, for later ones to open (see TestSaved.cpp)
    {
        const auto r = makeSaved (args.getFileForOption ("--make-saved"), library);
        temp.deleteRecursively();
        return r;
    }

    if (args.containsOption ("--download")) // the real thing, into a folder that must be empty
    {
        SampleStore::onlyIn = args.getFileForOption ("--download");
        SampleDownloads downloads;
        const auto& pack = *std::find_if (SamplePack::all().begin(), SamplePack::all().end(), [] (auto& p) { return p.id == "epiano"; });
        const auto follow = [&] (float stopAt)
        {
            downloads.start (pack);
            auto shown = -1;
            while (downloads.isBusy())
            {
                const auto s = downloads.statusOf (pack);
                if (const auto now = (int) (s.done * 10); now != shown) { shown = now; std::cout << (int) s.state << ":" << now * 10 << "% " << std::flush; }
                if (s.state == SampleDownloads::State::downloading && s.done >= stopAt) downloads.cancel (pack);
                juce::Thread::sleep (20);
            }
            juce::Thread::sleep (2500);
            std::cout << "-> installed " << pack.isInstalled() << " " << downloads.statusOf (pack).problem << ", left there: "
                      << SampleStore::onlyIn.findChildFiles (juce::File::findFilesAndDirectories, false, "*").size() << std::endl;
        };
        follow (0.3f);
        follow (2.0f);
        return pack.isInstalled() ? 0 : 1;
    }

    if (args.containsOption ("--probe")) // one plugin file, loaded here rather than in another program, to see what it is like
    {
        juce::AudioPluginFormatManager formats;
        PluginWorker::addFormats (formats);
        for (auto* f : formats.getFormats())
        {
            juce::OwnedArray<juce::PluginDescription> found;
            f->findAllTypesForFile (found, args.getValueForOption ("--probe"));
            for (auto* d : found)
            {
                juce::String problem;
                auto p = formats.createPluginInstance (*d, 48000.0, 256, problem);
                std::cout << d->name << ": " << (p == nullptr ? "not loaded, " + problem : juce::String()) << std::endl;
                if (p == nullptr) continue;
                std::cout << "  parameters " << p->getParameters().size() << ", editor " << p->hasEditor() << ", in " << p->getTotalNumInputChannels() << ", out " << p->getTotalNumOutputChannels()
                          << ", programs " << p->getNumPrograms() << ", tail " << p->getTailLengthSeconds() << ", latency " << p->getLatencySamples() << std::endl;
                if (args.containsOption ("--editor"))
                {
                    std::cout << "  making its window" << std::endl;
                    juce::DocumentWindow w (d->name, juce::Colours::grey, 0);
                    w.setUsingNativeTitleBar (true);
                    auto* e = p->createEditorAndMakeActive();
                    std::cout << "  editor " << (e != nullptr) << std::endl;
                    if (e != nullptr) { w.setContentOwned (e, true); w.setVisible (true); }
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (3000);
                    std::cout << "  shown for 3 s" << std::endl;
                }
                for (auto* x : p->getParameters()) std::cout << "  " << x->getName (40) << " = " << x->getCurrentValueAsText() << (x->isAutomatable() ? "" : " (not automatable)") << std::endl;
            }
        }
        return 0;
    }

    if (args.containsOption ("--windows")) // plugin files of yours, all started as in a song, then their windows opened one at a time
    {
        juce::SharedResourcePointer<PluginList> list;
        juce::StringArray folders;
        const auto files = juce::StringArray::fromTokens (args.getValueForOption ("--windows"), ";", {});
        for (const auto& f : files) folders.addIfNotAlreadyThere (juce::File (f).getParentDirectory().getFullPathName());
        list->setFolders (folders);
        while (list->isScanning()) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        std::vector<std::unique_ptr<Chain>> chains;
        for (const auto& f : files)
            for (const auto& d : list->instruments())
                if (d.fileOrIdentifier == f)
                {
                    auto& c = *chains.emplace_back (std::make_unique<Chain>());
                    effectsOff (c);
                    c.prepare (48000.0, 256);
                    c.plugin().choose (d);
                    c.use (c.plugin());
                }
        juce::AudioBuffer<float> b (2, 256);
        const auto play = [&] (int ms)
        {
            for (const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms; juce::Time::getMillisecondCounter() < end;)
            {
                for (auto& c : chains) { juce::MidiBuffer midi; c->render (b, midi); }
                juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
            }
        };
        play (3000);
        for (size_t i = 0; i < chains.size(); ++i)
        {
            auto& m = chains[i]->plugin();
            std::cout << i << ": " << m.status() << (m.isRunning() ? " running" : "") << ", window " << m.hasWindow() << std::endl;
            m.openWindow();
            play (2500);
            std::cout << "window " << i << " open: " << m.status() << (m.isRunning() ? " running" : "") << ", wanted " << m.isWindowWanted() << std::endl;
            play (3000);
        }
        return 0;
    }

    if (args.containsOption ("--plugins")) // the real ones in a folder of yours: what is there, and how the instruments sound
    {
        juce::SharedResourcePointer<PluginList> list;
        list->setFolders ({ args.getFileForOption ("--plugins").getFullPathName() });
        while (list->isScanning()) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        for (const auto& f : list->files()) std::cout << f.path << ": " << f.plugins.size() << " plugins" << std::endl;
        for (const auto& d : list->instruments())
        {
            Chain c; effectsOff (c);
            auto& m = c.plugin();
            const auto from = juce::Time::getMillisecondCounterHiRes();
            c.prepare (48000.0, 256);
            m.choose (d);
            c.use (m);
            for (int i = 0; i < 2000 && m.status().startsWith ("Starting"); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            std::cout << d.name << " by " << d.manufacturerName << ", " << (m.isRunning() ? "running" : m.status()) << " after " << juce::Time::getMillisecondCounterHiRes() - from << " ms, "
                      << m.extraParams().size() << " controls" << std::endl;
            for (size_t i = 0; i < juce::jmin<size_t> (12, m.extraParams().size()); ++i) std::cout << "  " << m.extraParams()[i]->spec.name << ": " << m.extraParams()[i]->text() << std::endl;
            const auto r = render (c, 1.0, 2.0);
            std::cout << "  a chord: peak " << r.peak << ", loudness " << r.rms << ", tail " << r.tail << ", finite " << r.finite << std::endl;

            // As fast as a sound card asks for it, to see whether it answers in time
            PluginLink::patient = false;
            juce::AudioBuffer<float> b (2, 256);
            int silent = 0; double longest = 0, sum = 0;
            for (int i = 0; i < 1000; ++i)
            {
                juce::MidiBuffer midi;
                if (i == 0) for (int n : { 48, 60, 64, 67 }) midi.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 0);
                const auto t = juce::Time::getMillisecondCounterHiRes();
                c.render (b, midi);
                const auto took = juce::Time::getMillisecondCounterHiRes() - t;
                longest = juce::jmax (longest, took); sum += took;
                if (i > 20 && b.getMagnitude (0, 256) == 0.0f) ++silent;
                juce::Thread::sleep (juce::jmax (0, (int) (5.33 - took)));
            }
            std::cout << "  in time with a sound card: " << sum / 1000 << " ms for a block of 5.3, at most " << longest << ", late " << silent << " times in 1000" << std::endl;
            PluginLink::patient = true;
            if (args.containsOption ("--window"))
            {
                m.openWindow();
                for (int i = 0; i < 300; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
                std::cout << "  its window: " << (m.hasWindow() ? "has one" : "has none") << ", " << (m.isWindowWanted() ? "open" : "closed") << std::endl;
                juce::File (args.getValueForOption ("--window")).getChildFile (d.name + ".shown").create();
                for (int i = 0; i < 400; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10); // for a picture of it
            }
        }
        for (const auto& d : list->effects())
        {
            Chain c; effectsOff (c);
            c.prepare (48000.0, 256);
            c.use (c.wave());
            const auto dryChord = render (c, 0.5, 2.0);
            auto* m = dynamic_cast<PluginModule*> (c.addEffect ("plugin-effect", 0));
            m->choose (d);
            const auto from = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 2000 && m->status().startsWith ("Starting"); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            std::cout << d.name << " by " << d.manufacturerName << " (" << d.category << "), " << (m->isRunning() ? "running" : m->status()) << " after " << juce::Time::getMillisecondCounterHiRes() - from << " ms, "
                      << m->extraParams().size() << " controls, " << (m->hasWindow() ? "a window" : "no window") << std::endl;
            for (size_t i = 0; i < juce::jmin<size_t> (16, m->extraParams().size()); ++i) std::cout << "  " << m->extraParams()[i]->spec.name << ": " << m->extraParams()[i]->text() << std::endl;
            const auto r = render (c, 0.5, 2.0);
            std::cout << "  a chord without it: peak " << dryChord.peak << ", tail " << dryChord.tail << "; with it: peak " << r.peak << ", loudness " << r.rms << ", tail " << r.tail << ", finite " << r.finite << std::endl;
            PluginLink::patient = false;
            juce::AudioBuffer<float> b (2, 256);
            double longest = 0, sum = 0;
            for (int i = 0; i < 1000; ++i)
            {
                juce::MidiBuffer midi;
                if (i == 0) for (int n : { 48, 60, 64, 67 }) midi.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 0);
                const auto t = juce::Time::getMillisecondCounterHiRes();
                c.render (b, midi);
                const auto took = juce::Time::getMillisecondCounterHiRes() - t;
                longest = juce::jmax (longest, took); sum += took;
                juce::Thread::sleep (juce::jmax (0, (int) (5.33 - took)));
            }
            std::cout << "  in time with a sound card: " << sum / 1000 << " ms for a block of 5.3 with the synth, at most " << longest << std::endl;
            PluginLink::patient = true;
            if (args.containsOption ("--window"))
            {
                m->openWindow();
                for (int i = 0; i < 300; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
                std::cout << "  its window: " << (m->isWindowWanted() ? "open" : "closed") << ", " << m->status() << std::endl;
                juce::File (args.getValueForOption ("--window")).getChildFile (d.name + ".shown").create();
                for (int i = 0; i < 400; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            }
        }
        return 0;
    }

    if (args.containsOption ("--track")) // plays a file of your own, such as an MP3, and says what came out
    {
        Song s; s.prepare (48000, 256);
        const auto opened = s.track.open (args.getFileForOption ("--track"));
        std::cout << (opened.wasOk() ? "opened" : opened.getErrorMessage()) << ", " << s.track.length() << " s" << std::endl;
        s.track.play();
        juce::AudioBuffer<float> out (2, 256);
        float peak = 0, last = 0, step = 0; int rises = 0, blocks = 0; bool low = false;
        for (; s.track.isPlaying() && blocks < 48000; ++blocks)
        {
            s.render (out, {});
            peak = juce::jmax (peak, out.getMagnitude (0, 256));
            for (int i = 0; i < 256; ++i) { const auto x = out.getSample (0, i); step = juce::jmax (step, std::abs (x - last)); last = x; if (x < -0.02f) low = true; else if (low && x > 0.02f) { low = false; ++rises; } }
        }
        const auto played = blocks * 256 / 48000.0;
        std::cout << "played " << played << " s, peak " << peak << ", about " << rises / juce::jmax (0.001, played) << " Hz, largest step " << step << std::endl;
        s.stopped();
        return opened.wasOk() ? 0 : 1;
    }

    if (args.containsOption ("--screenshots")) // the README's pictures: --screenshots=docs/screenshots
    {
        const auto folder = args.getExistingFolderForOption ("--screenshots");
        bool found = true;
        // A song of its own for each, so that all that is on the picture belongs together
        const auto picture = [&] (const juce::String& name, const juce::StringArray& sounds, const std::function<void (MainView&, Song&)>& arrange)
        {
            Song song;
            AudioHost host (song);
            SongLibrary songs (temp);
            MainView view (song, host, library, songs, nullptr);
            view.setSize (1280, 800);
            for (int i = 0; i < sounds.size(); ++i)
            {
                // An instrument, or an instrument's sound: "Pin Synth/Pin Fanfare"
                const auto instrument = sounds[i].upToFirstOccurrenceOf ("/", false, false), sound = sounds[i].fromFirstOccurrenceOf ("/", false, false);
                auto entry = library.defaultSound (instrument);
                if (sound.isNotEmpty())
                {
                    entry = -1;
                    for (size_t e = 0; e < library.entries().size(); ++e) if (library.entries()[e].name == sound) { entry = (int) e; break; }
                }
                if (entry < 0) { std::cout << "there is no " << sounds[i] << std::endl; found = false; return; }
                if (i > 0) view.addPart (PartTabs::NewPart::layer);
                view.loadSound (entry);
            }
            arrange (view, song);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (600);
            const auto file = folder.getChildFile (name + ".png");
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (view.createComponentSnapshot (view.getLocalBounds()), out);
        };
        const auto nothing = [] (MainView&, Song&) {};
        picture ("analog", { PatchLibrary::ladderName }, nothing);
        picture ("hyper-synth", { PatchLibrary::hyperName }, nothing);
        picture ("pin-synth", { "Pin Synth/Pin Fanfare" }, nothing);
        picture ("sequencer", { "Analog Drums" }, [] (MainView& view, Song& song)
        {
            song.name = "Friday Jam";
            view.show (*view.selectedPart().sound().sequencer());
        });
        picture ("keysplit", { PatchLibrary::ladderName, PatchLibrary::organName, PatchLibrary::polyName, PatchLibrary::morphName }, [] (MainView& view, Song& song)
        {
            song.name = "Friday Jam";
            const auto& parts = song.current().keysplit.parts();
            const int ranges[][2] = { { 0, 47 }, { 48, 71 }, { 60, 83 }, { 84, 127 } };
            for (size_t i = 0; i < parts.size(); ++i) parts[i]->setRange (ranges[i][0], ranges[i][1]);
            for (auto* n : { "Verse", "Chorus", "Solo" }) view.addLayout (true)->name = n;
            view.selectLayout (1);
            view.showSplit (true);
        });
        picture ("filter", { PatchLibrary::supersawName }, [] (MainView& view, Song&)
        {
            auto& c = view.selectedPart().chain;
            if (auto* m = c.addEffect ("filter", 0)) { m->enabled = true; view.show (*m); }
        });
        const auto pedals = [] (MainView& view) -> Pedalboard&
        {
            auto& c = view.selectedPart().chain;
            while (c.numEffects() > 0) c.removeEffect (0);
            auto& board = dynamic_cast<Pedalboard&> (*c.addEffect ("pedalboard", 0));
            board.enabled = true;
            board.applyPreset (board.factoryPresets()[0]);
            return board;
        };
        picture ("pedalboard", { PatchLibrary::guitarName }, [&] (MainView& view, Song&) { view.show (pedals (view)); });
        return found ? 0 : 1;
    }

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
        c.use (c.ladder()); view.show (c.ladder()); save ("surprise-button"); c.use (c.synth());
        {
            PerformanceView monitor (host);
            monitor.setSize (600, PerformanceView::heightFor (juce::SystemStats::getNumCpus()));
            for (int i = 0; i < 3; ++i) { juce::Thread::sleep (250); monitor.sampleNow(); }
            const auto image = monitor.createComponentSnapshot (monitor.getLocalBounds());
            juce::FileOutputStream out (folder.getChildFile ("monitor.png"));
            out.setPosition (0); out.truncate();
            juce::PNGImageFormat().writeImageToStream (image, out);
        }
        {
            const auto before = c.saveState();
            for (int i = 0; i < c.numEffects(); ++i) { view.show (c.effectAt (i)); save (c.effectAt (i).info.id); }
            // Every kind, as many at a time as a chain holds
            const auto& types = Chain::effectTypes();
            for (size_t from = 0; from < types.size(); from += Chain::maxEffects)
            {
                while (c.numEffects() > 0) c.removeEffect (0);
                for (size_t t = from; t < juce::jmin (types.size(), from + Chain::maxEffects); ++t)
                    if (auto* m = c.addEffect (types[t].id, c.numEffects())) m->enabled = false;
                for (int i = 0; i < c.numEffects(); ++i)
                {
                    view.show (c.effectAt (i)); save (c.effectAt (i).info.id);
                    if (c.effectAt (i).info.id == "delayadv")
                    {
                        auto& d = dynamic_cast<DelayAdvanced&> (c.effectAt (i));
                        for (const auto& p : d.factoryPresets()) if (p.name == "Climbing") d.applyPreset (p);
                        for (int p = 0; p < 4; ++p) { view.show (d, p); save ("delayadv" + juce::String (p)); }
                    }
                    if (auto* eq = dynamic_cast<ParametricEq*> (&c.effectAt (i)))
                    {
                        eq->applyPreset (eq->factoryPresets()[1]); eq->param ("phase").set (1.0f);
                        view.show (*eq); save ("parameq-vocal");
                        c.effectAt (i).param ("phase").set (0.0f);
                    }
                    if (c.effectAt (i).info.id == "eq31") { c.effectAt (i).applyPreset (c.effectAt (i).factoryPresets()[0]); view.show (c.effectAt (i)); save ("eq31-smile"); }
                    if (c.effectAt (i).info.id == "filter") { view.show (c.effectAt (i), 1); save ("filter-movement"); }
                }
            }
            while (c.numEffects() > 3) c.removeEffect (3);
            c.swapEffect (0, "drive"); c.effectAt (2).enabled = true;
            view.show (c.effectAt (2)); save ("two-drives");
            {
                auto& board = dynamic_cast<Pedalboard&> (*c.swapEffect (0, "pedalboard"));
                board.applyPreset (board.factoryPresets()[0]);
                view.show (board); save ("pedalboard-first");
                board.applyPreset (board.factoryPresets()[4]);
                view.show (board); save ("pedalboard-metal");
                if (auto* p = dynamic_cast<PedalboardPanel*> (view.shownPanel()))
                {
                    p->choose (nullptr); save ("pedalboard-whole");
                    for (const auto& x : board.pedals()) if (x->type.id == "tuner") p->choose (x);
                    save ("pedalboard-tuner");
                    p->openPicker(); save ("pedal-picker");
                    p->picking()->showGroup ("Drive"); save ("pedal-picker-drive");
                }
                view.openStage (board); save ("stage-metal");
                for (const auto& p : board.pedals()) if (p->type.id == "tuner") p->module->enabled = true;
                while (board.addPedal ("tape-echo") != nullptr) {}
                juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
                save ("stage-full"); view.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
                view.show (board); save ("pedalboard-full");
            }
            c.loadState (*before);
            view.show (c.instrument());
        }
        {
            SampleStore::onlyIn = folder.getChildFile ("player-samples");
            const auto files = folder.getChildFile ("player-files");
            files.createDirectory();
            juce::Array<juce::File> kit;
            for (auto* n : { "Kick deep", "Snare tight", "Clap", "Hat closed", "Hat open", "Crowd cheering in the hall", "Riser" }) kit.add (makeTone (files.getChildFile (juce::String (n) + ".wav"), 0.5, 100.0 + 40.0 * kit.size(), 48000.0));
            c.use (c.player());
            view.show (c.player()); save ("player-empty");
            c.player().import (kit, 48);
            while (c.player().isImporting()) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
            view.show (c.player()); save ("player");
            view.show (c.wave(), (int) c.wave().panel().size() - 1);
            c.wave().param ("volume").learn (Param::codeOf (1, 7));
            host.mainVolume.learn (Param::codeOf (1, 7));
            view.learning().open(); save ("learn");
            std::function<juce::Component* (juce::Component&)> first = [&] (juce::Component& x) -> juce::Component*
            {
                for (auto* child : x.getChildren())
                {
                    if (auto* k = dynamic_cast<ParamControl*> (child); k != nullptr && &k->controlled() == &c.wave().param ("volume")) return child;
                    if (auto* f = first (*child)) return f;
                }
                return nullptr;
            };
            view.learning().choose (first (view)); save ("learn-chosen");
            c.wave().param ("volume").follow (0.2f);
            view.learning().close(); save ("learn-after");
            c.wave().param ("volume").forget(); host.mainVolume.forget();
            c.player().clear();
            SampleStore::onlyIn = juce::File();
        }
        {
            const auto place = folder.getChildFile ("plugins");
            for (auto* n : { "Glass Bells", "Warm Strings", "Crashes when looked at", "Shimmer effect", "Tape effect" }) place.getChildFile (juce::String (n) + ".testplugin").create();
            juce::SharedResourcePointer<PluginList> list;
            list->setFolders ({ place.getFullPathName(), "/usr/lib64/vst3", "/home/somebody/Plugins" });
            const auto turn = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (20); };
            while (list->isScanning()) turn();
            PluginsView plugins;
            plugins.setLookAndFeel (&view.getLookAndFeel());
            {
                folder.getChildFile ("plugins.png").deleteFile();
                juce::FileOutputStream out (folder.getChildFile ("plugins.png"));
                juce::PNGImageFormat().writeImageToStream (plugins.createComponentSnapshot (plugins.getLocalBounds()), out);
            }
            plugins.setLookAndFeel (nullptr);
            {
                PluginPicker picker (true, {}, {});
                picker.setLookAndFeel (&view.getLookAndFeel());
                folder.getChildFile ("picker.png").deleteFile();
                juce::FileOutputStream out (folder.getChildFile ("picker.png"));
                juce::PNGImageFormat().writeImageToStream (picker.createComponentSnapshot (picker.getLocalBounds()), out);
                picker.setLookAndFeel (nullptr);
            }
            auto& m = c.plugin();
            m.choose (list->instruments()[0]);
            c.use (m);
            while (m.extraParams().empty()) turn();
            view.show (m); save ("plugin");
            m.extraParams()[1]->learn (Param::codeOf (1, 7));
            PluginPanel page (m);
            page.setLookAndFeel (&view.getLookAndFeel());
            page.setSize (1000, 420);
            for (auto* x : page.getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (x); b != nullptr && b->getButtonText() == "All controls") b->setToggleState (true, juce::sendNotificationSync);
            {
                folder.getChildFile ("plugin-all.png").deleteFile();
                juce::FileOutputStream out (folder.getChildFile ("plugin-all.png"));
                juce::PNGImageFormat().writeImageToStream (page.createComponentSnapshot (page.getLocalBounds()), out);
            }
            page.setLookAndFeel (nullptr);
            m.extraParams()[1]->forget();
            auto* fx = dynamic_cast<PluginModule*> (c.addEffect ("plugin-effect", c.numEffects()));
            fx->choose (list->effects()[0]);
            while (fx->extraParams().empty()) turn();
            view.show (*fx); save ("plugin-effect");
            c.removeEffect (c.numEffects() - 1);
            m.unload(); list->setFolders ({});
            while (list->isScanning()) turn();
        }
        view.show (c.instrument());
        c.use (c.sampler());
        c.sampler().setBank ("test");
        waitFor (c.sampler().bank());
        if (SampleStore::isInstalled ("piano"))
        {
            c.sampler().setBank ("piano");
            waitFor (c.sampler().bank());
        }
        {
            CreditsView credits;
            juce::FileOutputStream out (folder.getChildFile ("credits.png"));
            juce::PNGImageFormat().writeImageToStream (credits.createComponentSnapshot (credits.getLocalBounds()), out);
        }
        view.select (view.selectedPart());
        save ("sampler");
        {
            SampleStore::onlyIn = folder.getChildFile ("no-samples");
            PatchLibrary bare (folder.getChildFile ("no-sounds"));
            PatchBrowser browser (bare);
            browser.setLookAndFeel (&view.getLookAndFeel()); browser.setSize (240, 490);
            SampleDownloads downloads ("https://localhost:1/"); // where nobody answers
            downloads.start (SamplePack::all()[1]);
            SamplePacksView packs (downloads, {});
            packs.setLookAndFeel (&view.getLookAndFeel());
            for (int i = 0; i < 100 && downloads.isBusy(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
            for (auto [c, name] : { std::pair<juce::Component*, const char*> (&browser, "packs-browser.png"), { &packs, "packs.png" } })
            {
                folder.getChildFile (name).deleteFile();
                juce::FileOutputStream out (folder.getChildFile (name));
                juce::PNGImageFormat().writeImageToStream (c->createComponentSnapshot (c->getLocalBounds()), out);
                c->setLookAndFeel (nullptr);
            }
            SampleStore::onlyIn = juce::File();
        }
        library.load (library.defaultSound (PatchLibrary::fmName), c);
        view.select (view.selectedPart());
        for (int p = 0; p < (int) c.fm().panel().size(); ++p) { view.show (c.fm(), p); save ("fm" + juce::String (p)); }
        for (int a = 0; a < 32; ++a)
        {
            c.fm().param ("algorithm").set ((float) a / 31.0f);
            view.show (c.fm(), 0);
            save ("fm-algorithm" + juce::String (a + 1));
        }
        library.load (library.indexOf ("Classic Lead", "3-Osc leads"), c);
        view.select (view.selectedPart()); save ("ladder");
        view.setSize (800, 600); view.show (c.ladder()); save ("ladder-small"); view.setSize (1280, 800);
        library.load (library.indexOf ("Electric Clav", "Clavs"), c);
        view.select (view.selectedPart()); save ("clav");
        view.setSize (800, 600); save ("clav-small"); view.setSize (1280, 800);
        library.load (library.indexOf ("Talk To Me", "Wave growls"), c);
        view.select (view.selectedPart());
        for (int p = 0; p < 3; ++p) { view.show (c.wave(), p); save ("wave" + juce::String (p)); }
        for (int p = 0; p < 2; ++p) { view.show (c.supersaw(), p); save ("supersaw" + juce::String (p)); }
        view.show (c.bassLine()); save ("bassline");
        for (int p = 0; p < 2; ++p) { view.show (c.monoSynth(), p); save ("mono" + juce::String (p)); }
        for (int p = 0; p < 2; ++p) { view.show (c.vintagePoly(), p); save ("poly" + juce::String (p)); }
        for (int p : { 0, 1, 7, 8, 9 }) { view.show (c.fmMatrix(), p); save ("fmmatrix" + juce::String (p)); }
        for (int p = 0; p < 3; ++p) { view.show (c.grandPoly(), p); save ("grand" + juce::String (p)); }
        for (int p = 0; p < 3; ++p) { view.show (c.morphLead(), p); save ("morph" + juce::String (p)); }
        for (int p = 0; p < 5; ++p) { view.show (c.hyperSynth(), p); save ("hyper" + juce::String (p)); }
        for (int p = 0; p < 4; ++p) { view.show (c.patchSynth(), p); save ("patch" + juce::String (p)); }
        for (int p = 0; p < 3; ++p) { view.show (c.pinSynth(), p); save ("pin" + juce::String (p)); }
        for (int p = 0; p < (int) c.duoSynth().panel().size(); ++p) { view.show (c.duoSynth(), p); save ("duo" + juce::String (p)); }
        for (Module* m : std::initializer_list<Module*> { &c.binaural(), &c.computerChip(), &c.console8(), &c.console16(), &c.piano(), &c.guitar(), &c.bass(), &c.voice() })
            for (int p = 0; p < (int) m->panel().size(); ++p) { view.show (*m, p); save (m->info.id + "-" + juce::String (p)); }
        for (int p = 0; p < (int) c.atomic().panel().size(); ++p) { view.show (c.atomic(), p); save ("atomic" + juce::String (p)); }
        for (const auto& later : laterInstruments())
            if (auto* m = c.instrumentWithId (later.id); m != nullptr && (c.use (*m), true))
                for (int p = 0; p < (int) m->panel().size(); ++p) { view.show (*m, p); save (m->info.id + "-" + juce::String (p)); }
        for (int p = 0; p < 5; ++p) { view.show (c.pipeOrgan(), p); save ("pipe" + juce::String (p)); }
        view.setSize (800, 600); view.show (c.supersaw()); save ("supersaw-small"); view.setSize (1280, 800);
        view.setSize (800, 600); view.show (c.wave()); save ("wave-small"); view.show (c.wave(), 1); save ("wave1-small"); view.setSize (1280, 800);
        library.load (library.indexOf ("Rock Drive", "Drawbar organs"), c);
        view.select (view.selectedPart()); save ("organ");
        view.setSize (800, 600); save ("organ-small"); view.setSize (1280, 800);
        library.load (library.defaultSound (PatchLibrary::vocoderName), c);
        {
            juce::AudioBuffer<float> in (1, 256), out (2, 256);
            auto singer = Singer::ah();
            const auto hear = [&] { song.prepare (48000, 256); for (int i = 0; i < 200; ++i) { singer.sing (in.getWritePointer (0), 256); song.render (out, {}, { in.getArrayOfReadPointers(), 1 }); } };
            hear(); view.select (view.selectedPart()); save ("vocoder-no-voice");
            auto* voice = view.addInput (AudioInput::Kind::voice);
            song.inputsLive = true; hear();
            view.select (view.selectedPart()); view.show (c.vocoder()); save ("vocoder");
            view.setSize (800, 600); save ("vocoder-small");
            song.inputsLive = false; song.stopped(); song.removeInput (*voice);
        }
        library.load (library.defaultSound (PatchLibrary::fmName), c);
        view.select (view.selectedPart());
        view.setSize (800, 600); save ("fm-small"); view.setSize (1280, 800);
        c.use (c.synth());
        view.select (view.selectedPart());
        view.setSize (1920, 1000); save ("wide");
        view.setSize (800, 600); save ("small");
        view.setSize (1280, 800);
        view.addPart (PartTabs::NewPart::left);
        view.addPart (PartTabs::NewPart::right);
        save ("split-sound");
        view.showSplit (true); save ("split");
        while (view.addPart (PartTabs::NewPart::layer) != nullptr) {}
        save ("split-full");
        view.showScreen (MainView::Screen::parts); save ("parts"); view.showSplit (true);
        {
            // One key each, as for triggering things, with a few wide ones
            const auto& all = song.current().keysplit.parts();
            for (size_t i = 3; i < all.size(); ++i) all[i]->setRange (33 + (int) i, 33 + (int) i);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
            view.select (*all[all.size() / 2]); save ("split-keys");
            view.showScreen (MainView::Screen::parts); save ("parts-keys"); view.showSplit (true);
        }
        view.showSplit (false);
        for (auto* n : { "Verse", "Chorus", "Solo" }) view.addLayout (false)->name = n;
        song.name = "Into Cinemas";
        view.selectLayout (1);
        save ("layouts");
        {
            auto& arp = *view.selectedPart().chain.arpeggiator();
            arp.enabled = true;
            arp.param ("mode").set (2.0f / 6.0f);
            arp.param ("octaves").set (1.0f / 3.0f);
            arp.param ("swing").set (0.4f);
            song.click.set (1.0f);
            view.show (arp);
            save ("arpeggiator");
            arp.usePattern (Arpeggiator::readyMade()[4]);
            arp.setPatternLength (24);
            arp.setStep (17, { 0b1001, 140, true, 1, 50 });
            arp.setStep (19, { 0b110, 60, false, -1, 100 });
            view.show (arp);
            save ("arpeggiator-pattern");
            {
                std::function<PatternGrid* (juce::Component&)> find = [&] (juce::Component& c) -> PatternGrid*
                {
                    for (auto* x : c.getChildren()) { if (auto* p = dynamic_cast<PatternGrid*> (x)) return p; if (auto* p = find (*x)) return p; }
                    return nullptr;
                };
                if (auto* grid = find (view))
                {
                    grid->showPage (1);
                    grid->showLane (PatternGrid::Lane::octave);
                }
                save ("arpeggiator-page2");
            }
            {
                auto& seq = *view.selectedPart().sound().sequencer();
                view.loadSound (library.defaultSound ("Analog Drums"));
                view.show (seq); save ("sequencer-drums");
                view.show (seq, 1); save ("sequencer-timing");
                view.setSize (800, 600); view.show (seq); save ("sequencer-small"); view.setSize (1280, 800);
                seq.empty();
                view.loadSound (library.defaultSound (PatchLibrary::ladderName));
                for (const auto& r : Sequencer::readyMade()) if (juce::String (r.name) == "Funk Bass") seq.useAll (r);
                seq.setNote (0, 8, { 43, 60, 3, 50 });
                seq.setPatternLength (0, 64); seq.transposeBy (-12); view.show (seq); save ("sequencer-notes");
                view.selectedPart().param ("noKeyboard").set (1.0f); view.showSplit (true); juce::MessageManager::getInstance()->runDispatchLoopUntil (300); save ("split-none"); view.showScreen (MainView::Screen::parts); save ("parts-none");
                view.showSplit (false); view.selectedPart().param ("noKeyboard").set (0.0f);
                seq.empty();
            }
            MidiClock clock; clock.follows = true;
            TempoView tempo (song, clock, view.tapParam(), {}, {});
            tempo.setLookAndFeel (&view.getLookAndFeel());
            juce::FileOutputStream out (folder.getChildFile ("tempo.png"));
            out.setPosition (0); out.truncate();
            juce::PNGImageFormat().writeImageToStream (tempo.createComponentSnapshot (tempo.getLocalBounds()), out);
            tempo.setLookAndFeel (nullptr);
            arp.loadState (*Arpeggiator().saveState());
            song.click.set (0.0f);
            view.show (view.selectedPart().chain.instrument());
        }
        song.notes = "Intro: 4 bars of pads, then in on the keys\n\nVerse\n  Am        F           C        G\n  Walking down the river, the lights are going on\n\nChorus (twice, louder the second time)\n  F   G   Am   Am\n\nEnd: hold the last chord, fade with the volume pedal";
        view.showScreen (MainView::Screen::notes);
        save ("notes");
        song.notes = {};
        view.addInput (AudioInput::Kind::voice);
        view.showScreen (MainView::Screen::mixer);
        save ("mixer");
        view.editMix(); save ("mix-empty");
        song.mix.addEffect ("compressor", 0); song.mix.addEffect ("limiter", 1);
        view.editMix(); save ("mix");
        view.showScreen (MainView::Screen::mixer); juce::MessageManager::getInstance()->runDispatchLoopUntil (100); save ("mixer-effects");
        while (song.mix.numEffects() > 0) song.mix.removeEffect (0);
        view.edit (*song.inputs()[0]);
        song.inputsLive = true;
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        save ("input");
        view.setSize (800, 600); save ("input-small"); view.setSize (1280, 800);
        while (view.addLayout (true) != nullptr) {}
        view.showSplit (false);
        save ("layouts-full");
        while (view.addInput (AudioInput::Kind::guitar) != nullptr) {}
        view.showScreen (MainView::Screen::mixer);
        save ("mixer-full");
        {
            // Something that looks like music
            const auto f = folder.getChildFile ("Into Cinemas (no keys).wav");
            juce::AudioBuffer<float> b (2, 44100 * 60); juce::Random rnd (3);
            for (int i = 0; i < b.getNumSamples(); ++i)
                for (int ch = 0; ch < 2; ++ch)
                    b.setSample (ch, i, (rnd.nextFloat() - 0.5f) * std::exp (-(float) (i % 22050) / 6000.0f) * (i / (44100 * 12) % 2 ? 1.6f : 0.7f));
            f.deleteFile();
            std::unique_ptr<juce::OutputStream> out = f.createOutputStream();
            if (auto w = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (44100).withNumChannels (2).withBitsPerSample (16))) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            view.setTrack (f);
            song.track.seek (23.0); song.track.loop = true;
            juce::MessageManager::getInstance()->runDispatchLoopUntil (1500);
            save ("mixer-track");
            song.decimalTempo.set (1.0f); song.setTempo (123.4); song.track.firstBeat = 0.42;
            {
                MidiClock clock;
                TempoView tempo (song, clock, view.tapParam(), {}, {});
                tempo.setLookAndFeel (&view.getLookAndFeel());
                juce::FileOutputStream out2 (folder.getChildFile ("tempo-track.png"));
                out2.setPosition (0); out2.truncate();
                juce::PNGImageFormat().writeImageToStream (tempo.createComponentSnapshot (tempo.getLocalBounds()), out2);
                tempo.setLookAndFeel (nullptr);
            }
            view.showScreen (MainView::Screen::sound); save ("track");
            view.showSplit (true); save ("track-split"); view.showScreen (MainView::Screen::parts); save ("track-parts"); view.showSplit (false);
            view.setSize (800, 600); save ("track-small"); view.setSize (1280, 800);
            f.deleteFile();
            view.setTrack (f); save ("track-missing");
        }
        {
            // Last, as the song is replaced
            for (auto* n : { "Opening", "Ballad" }) { Song s; songs.save (n, s); }
            songs.save ("Into Cinemas", song);
            SetLists sets (temp.getChildFile ("Set lists"));
            sets.save ({ "Friday at the Anchor", { "Opening", "Into Cinemas", "Ballad", "Gone missing", "Opening" } });
            sets.save ({ "Wedding", { "Opening" } });
            view.setPlayer().start (*sets.read ("Friday at the Anchor"), 1);
            view.select (*song.current().keysplit.parts().front()); // before the song that it shows is tidied away
            view.stepThrough (0);
            save ("layouts-set");
            SetListsView v (sets, songs);
            v.setLookAndFeel (&view.getLookAndFeel());
            v.choose ("Friday at the Anchor");
            v.showPlaying ("Friday at the Anchor", 1);
            {
                juce::FileOutputStream out (folder.getChildFile ("setlists.png"));
                out.setPosition (0); out.truncate();
                juce::PNGImageFormat().writeImageToStream (v.createComponentSnapshot (v.getLocalBounds()), out);
            }
            {
                auto picker = v.makePicker();
                picker->setLookAndFeel (&view.getLookAndFeel());
                juce::FileOutputStream out (folder.getChildFile ("setlists-picker.png"));
                out.setPosition (0); out.truncate();
                juce::PNGImageFormat().writeImageToStream (picker->createComponentSnapshot (picker->getLocalBounds()), out);
                picker->setLookAndFeel (nullptr);
            }
            v.setLookAndFeel (nullptr);
            {
                SongsView sv (songs, sets);
                sv.setLookAndFeel (&view.getLookAndFeel());
                sv.openSong = [] { return juce::String ("Into Cinemas"); };
                sv.reload ({ "Ballad", "Opening" });
                juce::FileOutputStream out (folder.getChildFile ("songs.png"));
                out.setPosition (0); out.truncate();
                juce::PNGImageFormat().writeImageToStream (sv.createComponentSnapshot (sv.getLocalBounds()), out);
                sv.setLookAndFeel (nullptr);
            }
            view.setPlayer().stop();
            temp.getChildFile ("Set lists").deleteRecursively();
            for (auto* n : { "Opening", "Ballad", "Into Cinemas" }) temp.getChildFile (juce::String (n) + ".song").deleteFile();
        }
        return 0;
    }
    for (const auto& name : chosen) runHere (name, temp, library);
    temp.deleteRecursively();
    return failures == 0 ? 0 : 1;
}
