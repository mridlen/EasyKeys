// The library: every factory sound, the player's own, the samples and what is downloaded.

#include "Tests.h"

EK_TEST ("credits")
{
    const auto shown = CreditsView().contents();
    for (auto* name : { "OB-Xf", "Vadim Filatov", "Alexander Holm", "Jeff Learman", "VSCO 2", "Versilian", "CC BY 3.0", "CC BY 4.0", "JUCE", "Barlow", "msfa", "Dexed", "Apache 2.0" })
        check (shown.contains (name), juce::String ("credits ") + name);
    check (shown.contains ("with the order of the switches checked against real banks") && ! shown.contains ("**"), "a paragraph is broken by the window, not where the file is");
    check (shown.contains ("made for EasyKeys.\n\nWavetable Synth"), "and is still one of its own");
    check (Chain().synth().madeBy().isNotEmpty(), "the synth's panel says whose it is");
}

EK_TEST ("installed sample packs")
{
for (int i = 0; i < (int) library.entries().size(); ++i)
{
    if (library.entries()[(size_t) i].sampled < 0) continue;
    Chain c; effectsOff (c);
    library.load (i, c);
    check (waitFor (c.sampler().bank()), "loads " + library.entries()[(size_t) i].name);
    check (c.sampler().madeBy().isNotEmpty(), "a sample pack says whose it is");
    const auto r = render (c, 2.0, 3.0);
    std::cout << library.entries()[(size_t) i].name << ": chord peak " << r.peak << " rms " << r.rms << " MB " << c.sampler().bank()->bytesInMemory() / 1000000;
    const auto& bank = *c.sampler().bank();
    if (library.entries()[(size_t) i].category == "Strings" && bank.find (60, 100, false)->loopEnd > 0)
    {
        const auto held = render (c, 24.0, 24.0, 48000, 512);
        float quietest = 10, loudest = 0;
        for (size_t k = 4 * 48000; k + 24000 < held.left.size(); k += 12000)
        {
            double sum = 0; for (size_t j = 0; j < 24000; ++j) sum += held.left[k + j] * held.left[k + j];
            const auto level = (float) std::sqrt (sum / 24000); quietest = juce::jmin (quietest, level); loudest = juce::jmax (loudest, level);
        }
        std::cout << " held " << quietest << ".." << loudest;
        check (quietest > loudest * 0.5f, "a held chord stays as loud");
    }
    for (int v : { 10, 64, 100, 127 })
    {
        float quietest = 100.0f, loudest = 0.0f;
        for (int n = 21; n <= 108; ++n)
        {
            check (bank.find (n, v, false) != nullptr, "every key has a sound");
            c.prepare (48000, 256);
            juce::AudioBuffer<float> x (2, 256);
            float peak = 0;
            for (int k = 0; k < 40; ++k)
            {
                juce::MidiBuffer m;
                if (k == 0) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) v), 0);
                c.render (x, m);
                peak = juce::jmax (peak, x.getMagnitude (0, 256));
            }
            quietest = juce::jmin (quietest, peak); loudest = juce::jmax (loudest, peak);
        }
        std::cout << " | v" << v << " " << quietest << ".." << loudest;
        check (quietest > 1.0e-4f, "no silent keys");
    }
    std::cout << std::endl;
}
}

EK_TEST ("presets")
{
    const auto where = temp.getChildFile ("presets");
    PatchLibrary lib (where);
    Chain c, d;
    auto& s = c.supersaw();
    s.apply ({ { "detune", 0.8f }, { "cutoff", 1234 } });
    s.param ("cutoff").learn (256 + 74);
    check (lib.savePreset ("  ", s).failed(), "a preset needs a name");
    check (lib.savePreset ("Wide Lead", s).wasOk() && lib.presetsOf ("supersaw") == juce::StringArray { "Wide Lead" } && lib.presetExists ("Wide Lead", "supersaw"), "saved under its name");
    {
        const auto xml = juce::parseXML (where.getChildFile ("Presets/supersaw/Wide Lead.preset"));
        bool anyLearned = xml == nullptr || xml->hasAttribute ("enabled");
        if (xml != nullptr) for (auto* e : xml->getChildWithTagNameIterator ("Param")) anyLearned = anyLearned || e->hasAttribute ("cc");
        check (! anyLearned, "only the sound is in it, not what the keyboard controls");
    }
    auto& t = d.supersaw();
    t.param ("detune").learn (256 + 1);
    check (lib.loadPreset ("Wide Lead", t) && std::abs (t.param ("cutoff").natural() - 1234.0f) < 1.0f && std::abs (t.param ("detune").get() - 0.8f) < 0.01f
           && t.param ("detune").learned.code == 257 && t.param ("cutoff").learned.code < 0, "it loads into another, which keeps what it had learned");
    const auto i = lib.indexOf ("Wide Lead", PatchLibrary::presetCategory (PatchLibrary::supersawName));
    check (i >= 0 && lib.entries()[(size_t) i].isPreset && lib.entries()[(size_t) i].isUser() && lib.entries()[(size_t) i].instrument == PatchLibrary::supersawName,
           "an instrument's preset is a sound in the list, under a heading of its own");
    {
        Chain e;
        check (i >= 0 && lib.load (i, e) && &e.instrument() == &e.supersaw() && std::abs (e.supersaw().param ("cutoff").natural() - 1234.0f) < 1.0f, "which brings its instrument");
    }

    auto& delay = effect (c, "delay");
    delay.params()[0]->set (0.77f);
    check (lib.savePreset ("Long Echo", delay).wasOk() && lib.presetsOf ("delay") == juce::StringArray { "Long Echo" }, "effects have presets too");
    check (std::none_of (lib.entries().begin(), lib.entries().end(), [] (const auto& e) { return e.name == "Long Echo"; }), "which aren't sounds");
    auto& other = effect (d, "delay");
    check (lib.loadPreset ("Long Echo", other) && std::abs (other.params()[0]->get() - 0.77f) < 0.01f, "and load into another");
    check (! lib.loadPreset ("Long Echo", t), "but not into something else");
    check (lib.removePreset ("Long Echo", "delay") && lib.presetsOf ("delay").isEmpty(), "and can be deleted");

    Song song; AudioHost host (song); SongLibrary songs (where);
    MainView view (song, host, lib, songs, nullptr);
    view.setSize (1280, 800);
    auto& part = view.selectedPart();
    part.chain.use (part.chain.supersaw());
    view.select (part);
    view.show (part.chain.instrument());
    bool hasButton = false;
    const std::function<void (juce::Component&)> look = [&] (juce::Component& x)
    {
        for (auto* child : x.getChildren())
        {
            if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->getButtonText() == "Presets" && b->isVisible()) hasButton = true;
            look (*child);
        }
    };
    look (view);
    check (hasButton, "its panel has a Presets button");
    auto& mine = part.chain.supersaw();
    mine.apply ({ { "detune", 0.9f } });
    check (view.savePreset (mine, "Mine").wasOk() && part.soundName == "Mine" && part.soundCategory == PatchLibrary::presetCategory (PatchLibrary::supersawName) && ! part.isEdited(),
           "saving names the sound");
    mine.apply ({});
    check (view.loadPreset (part.chain.instrument(), "Mine") && std::abs (part.chain.supersaw().param ("detune").get() - 0.9f) < 0.01f && part.soundName == "Mine", "and loads it back");
    auto& echo = effect (part.chain, "delay");
    echo.params()[0]->set (0.3f);
    check (view.savePreset (echo, "Short").wasOk() && part.soundName == "Mine", "an effect's preset leaves the sound's name");
    echo.params()[0]->set (0.9f);
    check (view.loadPreset (echo, "Short") && std::abs (echo.params()[0]->get() - 0.3f) < 0.01f, "and comes back");
    Chain elsewhere;
    check (! view.loadPreset (elsewhere.supersaw(), "Mine") && ! view.savePreset (elsewhere.supersaw(), "X").wasOk(), "only for the part being worked on");
}

EK_TEST ("choosing an instrument")
{
    Song song; AudioHost host (song); SongLibrary songs (temp);
    MainView view (song, host, library, songs, nullptr);
    view.setSize (1280, 800);
    juce::ComboBox* menu = nullptr;
    const std::function<void (juce::Component&)> look = [&] (juce::Component& x)
    {
        for (auto* child : x.getChildren())
        {
            if (auto* box = dynamic_cast<juce::ComboBox*> (child); box != nullptr && box->getItemText (0) == "All instruments") menu = box;
            look (*child);
        }
    };
    look (view);
    check (menu != nullptr, "there is an instrument menu");
    if (menu != nullptr)
    {
        const auto choose = [&] (const juce::String& name)
        {
            for (int i = 0; i < menu->getNumItems(); ++i) if (menu->getItemText (i) == name) return menu->setSelectedItemIndex (i, juce::sendNotificationSync);
            check (false, "the menu has " + name);
        };
        const auto& part = view.selectedPart();
        const auto instrument = [&] { const auto i = library.indexOf (part.soundName, part.soundCategory); return i < 0 ? juce::String() : library.entries()[(size_t) i].instrument; };
        choose (PatchLibrary::fmName);
        check (&view.selectedPart().chain.instrument() == &view.selectedPart().chain.fm(), "choosing FM plays the FM synth");
        for (int i = 0; i < 3; ++i) view.keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
        const auto left = part.soundName;
        choose ("OB Analog");
        check (instrument() == "OB Analog" && &view.selectedPart().chain.instrument() == &view.selectedPart().chain.synth(), "and back to the analog synth");
        for (int i = 0; i < 700; ++i) { view.keyPressed (juce::KeyPress (juce::KeyPress::leftKey)); if (instrument() != "OB Analog") break; }
        check (instrument() == "OB Analog", "stepping stays with the instrument");
        choose (PatchLibrary::fmName);
        check (part.soundName == left, "an instrument comes back with the sound it had: " + part.soundName + ", not " + left);
        choose ("All instruments");
        check (part.soundName == left && menu->getText() == "All instruments", "showing all changes nothing");
        choose ("OB Analog"); choose (PatchLibrary::fmName);
        for (int i = 0; i < library.instruments().size(); ++i) { choose (library.instruments()[i]); check (instrument() == library.instruments()[i], "plays " + library.instruments()[i]); }
    }
    {
        check (library.groupOf (PatchLibrary::vocoderName) == "Synths: voices" && library.groupOf (PatchLibrary::bassLineName) == "Synths: analog monos"
               && library.groupOf (PatchLibrary::polyName) == "Synths: analog polys" && library.groupOf (PatchLibrary::fmName) == "Synths: digital" && library.groupOf (PatchLibrary::hyperName) == "Synths: virtual analog"
               && library.groupOf (PatchLibrary::organName) == "Organs and keys" && library.groupOf (PatchLibrary::clavName) == "Organs and keys"
               && library.groupOf (PatchLibrary::playerName) == "Samplers", "the menu groups them");
        for (auto* name : { PatchLibrary::computerChipName, PatchLibrary::console8Name, PatchLibrary::console16Name })
            check (library.groupOf (name) == "Synths: chiptune", juce::String (name) + " is with the chips");
        for (const auto& e : library.entries()) // so that a new one isn't left out of the groups
            if (! e.isUser() && ! e.isKeysplit && e.sampled < 0 && e.player < 0 && e.plugin.isEmpty() && e.instrument != PatchLibrary::playerName && e.instrument != "Tracker Sampler" && e.instrument != "SoundFont Player")
                check (library.groupOf (e.instrument) != "Samplers", e.instrument + " has a group that suits it");
        int last = 0; bool inOrder = true;
        juce::String before;
        for (const auto& name : library.instruments())
        {
            const auto g = PatchLibrary::groups().indexOf (library.groupOf (name));
            inOrder = inOrder && (g > last || (g == last && before.compareNatural (name) <= 0));
            last = g;
            before = name;
        }
        check (inOrder, "group by group, and by name in each");
        if (menu != nullptr)
        {
            juce::StringArray top;
            for (juce::PopupMenu::MenuItemIterator it (*menu->getRootMenu(), false); it.next();)
                if (const auto& item = it.getItem(); item.subMenu != nullptr)
                {
                    top.add (item.text);
                    int inside = 0;
                    for (juce::PopupMenu::MenuItemIterator in (*item.subMenu, false); in.next();) inside += in.getItem().itemID != 0;
                    check (inside > 0, item.text + " pops out a menu of its own");
                }
                else if (item.itemID != 0) top.add (item.text);
            check (top.joinIntoString (",") == "All instruments," + PatchLibrary::groups().joinIntoString (",") + ",Import Presets...", "the menu is the groups, each opening out: " + top.joinIntoString (","));
        }
    }
}

EK_TEST ("safe randomizer")
{
    juce::Random random (11);
    Chain c;
    int synths = 0;
    for (auto* id : { "obxf", "fm", "ladder", "wave", "supersaw", "bassline", "mono", "poly", "fmmatrix", "grand", "morph", "hyper", "patch", "pin", "duo", "atomic", "binaural", "computer8", "console8", "console16" })
    {
        auto* m = c.instrumentWithId (id);
        if (m == nullptr) { check (false, juce::String ("there is a ") + id); continue; }
        ++synths;
        const auto name = m->info.name;
        check (randomizer::canChange (*m), name + " can be given new sounds");
        int safe = 0;
        juce::StringArray wrong;
        for (auto* p : m->params())
        {
            float lo = 0.0f, hi = 1.0f;
            if (! randomizer::isSafe (*m, *p, lo, hi)) continue;
            ++safe;
            const auto i = p->spec.id.toLowerCase();
            if (i == "volume" || i.startsWith ("tune") || i == "transpose" || i == "voices" || i.contains ("glide") || i.contains ("bend") || lo > hi)
                wrong.add (p->spec.id);
        }
        check (safe >= 6 && wrong.isEmpty(), name + ": " + juce::String (safe) + " settings may change, none of them volume, tuning, voices, glide or bend " + wrong.joinIntoString (" "));

        c.use (*m);
        m->enabled = true;
        const auto volume = m->findParam ("volume") != nullptr ? m->param ("volume").get() : -1.0f;
        for (const auto how : { randomizer::How::fresh, randomizer::How::little, randomizer::How::lot })
        {
            const auto began = juce::Time::getMillisecondCounterHiRes();
            const auto r = randomizer::make (*m, how, random);
            const auto took = juce::Time::getMillisecondCounterHiRes() - began;
            const juce::String what = how == randomizer::How::fresh ? "a new sound" : how == randomizer::How::little ? "a little different" : "a lot different";
            check (r.found && ! r.values.empty(), name + ": " + what + " is found");
            if (how == randomizer::How::fresh) std::cout << name << ": a new sound in " << r.tries << " tries, " << juce::roundToInt (took) << " ms" << std::endl;
            for (const auto& [p, v] : r.values) p->set (v);
            check (volume < 0.0f || m->param ("volume").get() == volume, name + ": " + what + " leaves the volume alone");
            const auto heard = render (c, 0.6, 0.6);
            check (heard.finite && heard.rms > 0.002f && heard.peak < 2.0f, name + ": " + what + " plays: " + juce::String (heard.rms));
        }

        // Each setting that may change, at either end, doesn't make it run away (a sample of them)
        auto copy = Chain::makeSynth (id);
        const auto start = copy->saveState();
        std::vector<Param*> chosen;
        for (auto* p : copy->params()) { float lo, hi; if (randomizer::isSafe (*copy, *p, lo, hi)) chosen.push_back (p); }
        juce::StringArray loud;
        for (int k = 0; k < juce::jmin (12, (int) chosen.size()); ++k)
        {
            auto* p = chosen[(size_t) random.nextInt ((int) chosen.size())];
            float lo = 0.0f, hi = 1.0f;
            randomizer::isSafe (*copy, *p, lo, hi);
            for (const auto end : { lo, hi })
            {
                copy->loadState (*start);
                p->set (end);
                const auto h = randomizer::listen (*copy);
                if (! h.finite || h.peak > 4.0f) loud.add (p->spec.id + "=" + juce::String (end, 2));
            }
        }
        check (loud.isEmpty(), name + ": no setting that may change runs away at either end " + loud.joinIntoString (" "));
    }
    check (synths > 0, "there are synths to look at");
    auto& organ = c.organ();
    check (! randomizer::canChange (organ) && ! randomizer::canChange (c.player()) && ! randomizer::canChange (*createLimiter()),
           "not the organs, the sample player or the effects");
}

EK_TEST ("downloading instruments")
{
    check (SamplePack::all().size() == 4, "the packs are listed");
    for (const auto& p : SamplePack::all()) check (p.checksum.length() == 64 && p.bytes > 1000000 && p.name.isNotEmpty() && p.description.isNotEmpty(), p.id + " is described");

    const auto place = temp.getChildFile ("downloads"), server = place.getChildFile ("server"), samples = place.getChildFile ("samples");
    server.createDirectory();
    SampleStore::onlyIn = samples;
    const auto pack = [&] (const juce::String& id, const juce::String& inside)
    {
        juce::MemoryBlock recording;
        {
            std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::MemoryOutputStream> (recording, false);
            auto w = juce::FlacAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (16));
            juce::AudioBuffer<float> b (2, 48000);
            for (int i = 0; i < 48000; ++i) for (int ch = 0; ch < 2; ++ch) b.setSample (ch, i, 0.3f * (float) std::sin (i * 0.04));
            w->writeFromAudioSampleBuffer (b, 0, 48000);
        }
        juce::ZipFile::Builder zip;
        const juce::String xml ("<Bank by='nobody'><Zone file='a.flac' root='60'/></Bank>");
        zip.addEntry (std::make_unique<juce::MemoryInputStream> (xml.toRawUTF8(), xml.getNumBytesAsUTF8(), true), 9, inside + "/bank.xml", {});
        zip.addEntry (std::make_unique<juce::MemoryInputStream> (recording, true), 0, inside + "/a.flac", {});
        const auto f = server.getChildFile ("easykeys-" + id + "-1.zip");
        { juce::FileOutputStream out (f); zip.writeToStream (out, nullptr); }
        return SamplePack { id, juce::SHA256 (f).toHexString(), id, "for testing", f.getSize() };
    };
    const auto good = pack ("good", "good"), wrong = pack ("wrong", "elsewhere"), second = pack ("second", "second");
    auto damaged = pack ("damaged", "damaged"), gone = good;
    damaged.checksum = good.checksum;
    gone.id = "gone";

    SampleDownloads downloads (juce::URL (server).toString (false).trimCharactersAtEnd ("/") + "/");
    int told = 0;
    downloads.onInstalled = [&] { ++told; };
    // Patient, as a checked build on a busy machine can take many times as long
    const auto finish = [&] { for (int i = 0; i < 2400 && downloads.isBusy(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (25); juce::MessageManager::getInstance()->runDispatchLoopUntil (400); };
    const auto things = [&] { return samples.findChildFiles (juce::File::findFilesAndDirectories, false, "*").size(); };

    // A sound that was waiting for it starts to play once it is there
    Chain c; effectsOff (c);
    c.use (c.sampler());
    c.sampler().setBank ("good");
    check (c.sampler().remedy() == Module::Remedy::getSamples && c.sampler().status().isNotEmpty(), "a sound says that its recordings are missing");
    check (render (c, 0.3, 0.5).peak == 0.0f, "and is silent");
    samples.getChildFile ("good").createDirectory(); // half a pack, as an accident may leave
    samples.getChildFile ("good").getChildFile ("a.flac").replaceWithText ("nonsense");
    check (! good.isInstalled() && ! good.canBeRemoved(), "half a pack doesn't count");
    downloads.start (good); downloads.start (good); finish();
    check (good.isInstalled() && told == 1 && downloads.statusOf (good).problem.isEmpty(), "downloads: " + downloads.statusOf (good).problem);
    check (things() == 1 && samples.getChildFile ("good").findChildFiles (juce::File::findFiles, false, "*").size() == 2, "and leaves nothing else");
    juce::SharedResourcePointer<SampleStore>()->lookAgain();
    for (int i = 0; i < 200 && c.sampler().status().isNotEmpty(); ++i) juce::Thread::sleep (10);
    check (c.sampler().remedy() == Module::Remedy::none && render (c, 0.3, 0.5).peak > 0.02f, "then the sound plays");
    check (good.remove().failed() && good.isInstalled(), "what is being played stays");

    for (const SamplePack* p : std::initializer_list<const SamplePack*> { &damaged, &wrong, &gone })
    {
        downloads.start (*p); finish();
        check (! p->isInstalled() && downloads.statusOf (*p).state == SampleDownloads::State::failed && downloads.statusOf (*p).problem.isNotEmpty() && things() == 1,
               p->id + " isn't installed: " + downloads.statusOf (*p).problem);
    }
    check (told == 1, "and nobody is told otherwise");
    downloads.start (damaged); downloads.start (second); downloads.cancel (second); finish();
    check (! second.isInstalled() && downloads.statusOf (second).state == SampleDownloads::State::idle, "one can be taken back while it waits");
    downloads.start (gone); downloads.start (second); finish();
    check (second.isInstalled() && told == 2, "a failure doesn't hold up the next");
    check (second.remove().wasOk() && ! second.isInstalled() && things() == 1, "and it can be removed");
    { SampleDownloads left (juce::URL (server).toString (false).trimCharactersAtEnd ("/") + "/"); left.start (second); } // closing the program at once
    check (things() <= 2 && ! samples.getChildFile (".download-second").exists(), "nothing half done is left when the program closes");

    // On screen
    SampleStore::onlyIn = place.getChildFile ("empty");
    PatchLibrary bare (place.getChildFile ("sounds"));
    check (! bare.instruments().contains ("Strings"), "without packs their sounds aren't listed");
    {
        // Clicks up and down the list: opening and closing groups makes it longer and shorter, and may take away the very row that is clicked
        PatchBrowser browser (bare);
        browser.setSize (240, 490);
        browser.onChoose = [&] (int e) { browser.setCurrent (e); };
        auto* list = [&]() -> juce::ListBox* { for (auto* c : browser.getChildren()) if (auto* l = dynamic_cast<juce::ListBox*> (c)) return l; return nullptr; }();
        check (list != nullptr, "there is a list of sounds");
        int clicks = 0, gone = 0;
        juce::Random dice (3);
        for (int i = 0; list != nullptr && i < 600; ++i)
        {
            list->setVerticalPosition (dice.nextInt (4) == 0 ? 1.0 : dice.nextDouble());
            const auto row = list->getRowContainingPosition (20, 5 + dice.nextInt (list->getHeight() - 10));
            juce::Component::SafePointer<juce::Component> view (list->getComponentForRowNumber (row));
            if (view == nullptr) continue;
            const juce::Point<float> at (20.0f, 10.0f);
            const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 0.5f, 0, 0, 0, 0,
                                      view, view, juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(), 1, false);
            view->mouseDown (e);
            if (view != nullptr) view->mouseUp (e);
            ++clicks;
            if (view == nullptr) ++gone;
        }
        check (clicks > 300 && gone > 0, "a click can take away the row it lands on: " + juce::String (gone) + " of " + juce::String (clicks));
    }
    {
        PatchBrowser browser (bare);
        browser.setSize (240, 490);
        int asked = 0; browser.onDownload = [&] { ++asked; };
        const auto find = [&] (auto match) { for (auto* child : browser.getChildren()) if (match (child)) return child; return (juce::Component*) nullptr; };
        auto* button = find ([] (juce::Component* x) { auto* b = dynamic_cast<juce::TextButton*> (x); return b != nullptr && b->isVisible() && b->getButtonText().contains ("Download"); });
        auto* menu = dynamic_cast<juce::ComboBox*> (find ([] (juce::Component* x) { return dynamic_cast<juce::ComboBox*> (x) != nullptr; }));
        check (button != nullptr && menu != nullptr, "but there is a button to get them");
        if (menu != nullptr)
        {
            int offered = 0;
            for (int i = 0; i < menu->getNumItems(); ++i) if (menu->getItemText (i).endsWith ("(download)")) { ++offered; if (offered == 1) menu->setSelectedItemIndex (i, juce::sendNotificationSync); }
            check (offered == 4 && asked == 1 && menu->getSelectedId() == 1, "and the menu offers them too");
        }
    }
    SampleStore::onlyIn = juce::File();
    place.deleteRecursively();
}

EK_TEST ("sample player")
{
    const auto place = temp.getChildFile ("player"), mine = place.getChildFile ("my files");
    mine.createDirectory();
    SampleStore::onlyIn = place.getChildFile ("samples");
    const auto wait = [] (PlayerModule& m)
    {
        waitFor ([&] { return ! m.isImporting(); }, 8000);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (40);
    };
    const auto low = makeTone (mine.getChildFile ("low-tone.wav"), 1.5, 220.0, 44100.0), high = makeTone (mine.getChildFile ("high.wav"), 1.5, 440.0, 48000.0),
               tiny = makeTone (mine.getChildFile ("tiny.wav"), 0.01, 400.0, 48000.0, 1);
    mine.getChildFile ("notes.txt").replaceWithText ("not audio");

    // Exact for a pure tone: the time between the first and the last upward crossing. From the middle on.
    const auto toneOf = [] (const std::vector<float>& x, double sr)
    {
        double first = -1, last = -1; int cycles = -1;
        for (auto i = x.size() / 3 + 1; i < x.size() * 5 / 6; ++i)
            if (x[i - 1] < 0.0f && x[i] >= 0.0f)
            {
                last = (double) i - x[i] / (double) (x[i] - x[i - 1]);
                if (first < 0) first = last;
                ++cycles;
            }
        return cycles > 0 ? cycles * sr / (last - first) : 0.0;
    };

    Chain c; effectsOff (c);
    auto& m = c.player();
    c.use (m);
    check (! m.isUsed (60) && render (c, 0.2, 0.3).peak == 0.0f, "empty keys are silent");
    m.import ({ low }, 60); wait (m);
    check (m.isUsed (60) && m.nameOf (60) == "low-tone" && m.status().isEmpty(), "a file goes on its key: " + m.status());
    low.deleteFile();
    auto& k = *m.key (60);
    const auto set = [] (Param& p, int i) { p.set ((float) i / (float) (p.spec.steps - 1)); };
    const auto isPlaying = [&] { return m.isLit (60); };

    // One block at a time, for what happens between
    juce::AudioBuffer<float> b (2, 256);
    const auto run = [&] (double seconds, std::vector<juce::MidiMessage> first = {})
    {
        auto peak = 0.0f;
        for (int i = 0; i < juce::jmax (1, (int) (seconds * 48000 / 256)); ++i)
        {
            juce::MidiBuffer midi;
            if (i == 0) for (auto& e : first) midi.addEvent (e, 0);
            c.render (b, midi);
            peak = b.getMagnitude (0, 256);
        }
        return peak; // at the end of it
    };
    const auto on = [] (int n) { return juce::MidiMessage::noteOn (1, n, 0.8f); };
    const auto off = [] (int n) { return juce::MidiMessage::noteOff (1, n); };
    SampleStore::patient = true;
    c.prepare (48000.0, 256);

    const auto r = render (c, 0.1, 1.2, 48000.0, 256, { 60 });
    check (r.peak > 0.02f && std::abs (toneOf (r.left, 48000.0) - 220.0) < 0.2, "the copy plays at its own pitch although the original is gone: " + juce::String (toneOf (r.left, 48000.0)));
    c.prepare (48000.0, 256);
    check (run (0.1, { on (60) }) > 0.01f && run (0.5, { off (60) }) > 0.01f, "to the end: letting go changes nothing");
    check (run (1.2) == 0.0f && ! m.isBusy(), "and then it is over");
    set (k.mode, PlayerModule::whileHeld);
    check (run (0.1, { on (60) }) > 0.01f && run (0.4, { off (60) }) == 0.0f, "while held: it stops");
    run (0.1, { on (60), juce::MidiMessage::controllerEvent (1, 64, 127) });
    check (run (0.3, { off (60) }) > 0.01f && run (0.4, { juce::MidiMessage::controllerEvent (1, 64, 0) }) == 0.0f, "or with the pedal");
    set (k.mode, PlayerModule::loopWhileHeld);
    check (run (4.0, { on (60) }) > 0.01f && run (0.4, { off (60) }) == 0.0f, "loop while held");
    set (k.mode, PlayerModule::loopOnOff);
    check (run (0.1, { on (60) }) > 0.01f && run (4.0, { off (60) }) > 0.01f && isPlaying(), "on/off: it goes on by itself");
    check (run (0.4, { on (60), off (60) }) == 0.0f && ! m.isBusy(), "until the key is pressed again");
    run (0.1, { on (60), off (60) });
    check (run (0.1, { juce::MidiMessage::allSoundOff (1) }) == 0.0f, "panic stops it");
    run (0.1, { on (60), off (60) });
    m.endLoops();
    check (run (0.4) == 0.0f, "and so does taking it away");

    m.import ({ tiny }, 61); wait (m);
    set (m.key (61)->mode, PlayerModule::loopOnOff);
    const auto t = render (c, 0.1, 2.5, 48000.0, 256, { 61 });
    check (std::abs (toneOf (t.left, 48000.0) - 400.0) < 0.5 && std::abs (t.left[t.left.size() - 1000]) + std::abs (t.left[t.left.size() - 1030]) > 0.001f, "a very short one loops evenly, long after what is in memory: " + juce::String (toneOf (t.left, 48000.0)));
    c.prepare (48000.0, 256);

    // Groups, several files, folders
    m.import ({ mine }, 60); wait (m); // high.wav and tiny.wav
    check (m.nameOf (60) == "high" && m.nameOf (62) == "tiny" && m.nameOf (61) == "tiny" && ! m.isUsed (63), "a folder fills its key and the free ones above");
    check (SampleStore::ownFolder().getNumberOfChildFiles (juce::File::findFiles) == 3, "the same file is kept only once");
    set (m.key (60)->mode, PlayerModule::loopOnOff);
    set (m.key (60)->group, 2); set (m.key (61)->group, 2); set (m.key (61)->mode, PlayerModule::toTheEnd);
    run (0.1, { on (60), off (60) });
    check (run (0.2, { on (61) }) == 0.0f, "one cuts off the other in its group");
    run (0.1, { on (60), off (60) });
    set (m.key (61)->group, 3);
    check (run (0.2, { on (61) }) > 0.01f, "but not in another group");
    run (0.2, { juce::MidiMessage::allSoundOff (1) });

    // Listening, and what replaces what
    m.strike (60);
    check (run (0.2) > 0.01f && isPlaying(), "it can be heard without playing a key");
    m.hush (60);
    check (run (0.2) == 0.0f, "and stopped");
    run (0.1, { on (60), off (60) });
    m.remove (60);
    check (run (0.1) == 0.0f && ! m.isUsed (60) && m.key (60)->mode.choiceIndex() == 0, "taken off its key it falls silent");
    m.import ({ mine.getChildFile ("notes.txt") }, 70); wait (m);
    check (! m.isUsed (70) && m.status().contains ("notes.txt"), "what isn't audio is refused: " + m.status());
    m.import ({ high, tiny }, 127); wait (m);
    check (m.isUsed (127) && m.status().isNotEmpty(), "and what doesn't fit is mentioned");

    // Kept with the sound
    m.key (61)->tune.set (0.75f);
    const auto saved = c.saveState();
    {
        Chain other; effectsOff (other);
        other.loadState (*saved);
        check (&other.instrument() == &other.player() && other.player().nameOf (61) == "tiny" && other.player().key (61)->tune.get() == 0.75f && other.player().key (61)->group.choiceIndex() == 3, "saved and loaded");
        check (render (other, 0.1, 0.2, 48000.0, 256, { 127 }).peak > 0.01f, "and plays");
        auto copy = *saved;
        auto* e = copy.getChildByAttribute ("id", "player")->getChildByName ("Key");
        e->setAttribute ("file", "../../secret.flac");
        other.loadState (copy);
        check (other.player().status().contains ("missing"), "a recording that isn't there is mentioned, and no other folder is looked in");
    }

    // In a song: wakes to be listened to, goes on while a loop runs, and ends with its part
    {
        Song song;
        song.prepare (48000.0, 256);
        auto& part = *song.current().keysplit.parts().front();
        effectsOff (part.chain);
        part.chain.loadState (*saved);
        auto& p = part.chain.player();
        set (p.key (61)->mode, PlayerModule::loopOnOff);
        juce::AudioBuffer<float> out (2, 256);
        const auto play = [&] (double seconds, std::vector<juce::MidiMessage> first = {})
        {
            auto peak = 0.0f, start = 0.0f;
            for (int i = 0; i < (int) (seconds * 48000 / 256); ++i)
            {
                juce::MidiBuffer midi;
                if (i == 0) for (auto& e : first) midi.addEvent (e, 0);
                out.clear();
                song.render (out, midi);
                peak = out.getMagnitude (0, 256);
                if (i < 8) start = juce::jmax (start, peak);
            }
            return std::pair (start, peak);
        };
        play (5.0);
        check (part.isAsleep(), "an idle kit sleeps");
        play (0.1, { juce::MidiMessage::controllerEvent (1, 1, 90) });
        p.strike (62); // only 10 ms long
        check (play (0.2).first > 0.005f, "it wakes to be listened to, from the very beginning");
        play (6.0, { on (61), off (61) });
        check (! part.isAsleep() && play (0.1).second > 0.005f, "it stays awake while a loop runs");
        auto& before = song.current();
        auto* next = song.addLayout();
        check (next != nullptr, "there is room for a layout");
        if (next != nullptr) song.select (*next);
        play (5.0);
        song.removeLayout (before);
        check (play (12.0).second == 0.0f, "a loop ends when its layout is removed");
    }

    // On screen
    {
        PlayerPanel panel (m);
        panel.setSize (1000, 480);
        check (panel.chosen() == 61, "the panel begins with the first key in use");
        run (0.05, { on (64), off (64) });
        waitFor ([&] { return panel.chosen() == 64; }); // as soon as the screen looks, which a busy build machine may put off
        check (panel.chosen() == 64, "playing a key picks it");
        check (panel.isInterestedInFileDrag ({ high.getFullPathName() }) && ! panel.isInterestedInFileDrag ({ mine.getChildFile ("notes.txt").getFullPathName() }), "it takes audio files");
        // Moving: key 61 is the third white key's left neighbour, found by asking for it
        const auto placeOf = [&] (int n)
        {
            for (int x = 0; x < 1000; ++x)
            {
                const juce::Point<int> p (x, 60);
                panel.beginDrag (61); panel.dragOver (p, false);
                const auto there = panel.keyUnder (p) == n;
                panel.endDrag ({ -50, -50 }, false); // dropped nowhere
                if (there) return p;
            }
            return juce::Point<int> (-1, -1);
        };
        const auto tuned = m.key (61)->tune.get();
        const auto at70 = placeOf (70), at62 = placeOf (62), at61 = placeOf (61);
        check (m.nameOf (61) == "tiny" && at70.x >= 0, "dropped beside the keys nothing moves");
        panel.beginDrag (61); panel.endDrag (at70, false);
        check (! m.isUsed (61) && m.nameOf (70) == "tiny" && m.key (70)->tune.get() == tuned && m.key (70)->group.choiceIndex() == 3 && m.key (61)->tune.get() == 0.5f && panel.chosen() == 70, "dragged to another key with its settings");
        m.import ({ high }, 61); wait (m);
        panel.beginDrag (70); panel.endDrag (at61, false);
        check (m.nameOf (70) == "high" && m.nameOf (61) == "tiny" && m.key (61)->tune.get() == tuned, "two change places");
        panel.beginDrag (61); panel.endDrag (at62, true);
        check (m.nameOf (61) == "tiny" && m.nameOf (62) == "tiny" && m.key (62)->tune.get() == tuned, "or it is copied");
        panel.choose (70);
        panel.startMoving (true);
        run (0.05, { on (72), off (72) });
        for (int i = 0; i < 100 && m.isUsed (70); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (20); // however busy the machine
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        check (! m.isUsed (70) && m.nameOf (72) == "high" && panel.chosen() == 72, "or it goes to the next key that is played");
        panel.startMoving (true); panel.startMoving (false);
        run (0.05, { on (73), off (73) });
        juce::MessageManager::getInstance()->runDispatchLoopUntil (120);
        check (m.nameOf (72) == "high" && ! m.isUsed (73), "unless that is cancelled");

        panel.filesDropped ({ high.getFullPathName() }, 5, 60); wait (m); // the leftmost key
        check (m.nameOf (21) == "high" && panel.chosen() == 21, "a file can be dropped on a key");
        {
            // Presets: a set of keys under a name, which is also in the list of sounds
            PatchLibrary mineToo (place.getChildFile ("library"));
            const auto key = PatchLibrary::presetKey (m);
            check (key == m.info.id && mineToo.savePreset ("My keys", m).wasOk() && mineToo.presetsOf (key) == juce::StringArray { "My keys" }, "its keys can be kept as a preset");
            m.clear();
            check (waitFor ([&] { return ! m.isUsed (21); }) && mineToo.loadPreset ("My keys", m) && waitFor ([&] { return m.isUsed (21); }) && m.nameOf (21) == "high" && m.nameOf (62) == "tiny", "which brings them back");
            const auto entry = std::find_if (mineToo.entries().begin(), mineToo.entries().end(), [] (const auto& e) { return e.name == "My keys"; });
            Chain other; effectsOff (other);
            check (entry != mineToo.entries().end() && entry->isPreset && mineToo.load ((int) (entry - mineToo.entries().begin()), other) && &other.instrument() == &other.player(), "and is a sound too");
            check (waitFor ([&] { return other.player().isUsed (21); }) && other.player().nameOf (21) == "high", "with its recordings");
            bool hasButton = false;
            panel.onPresets = [&] (juce::Component&) { hasButton = true; };
            for (auto* child : panel.getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->getButtonText() == "Presets" && b->onClick) b->onClick();
            check (hasButton, "its page has a Presets button");
        }
        m.clear();
        check (waitFor ([&] { return ! m.isUsed (21) && ! m.isUsed (127); }), "and all can be cleared");
    }
    { Chain brief; brief.player().import ({ high, tiny }, 10); } // gone before they are copied
    check (SampleStore::ownFolder().getNumberOfChildFiles (juce::File::findFiles) == 3, "no half copies are left");
    SampleStore::patient = false;
    SampleStore::onlyIn = juce::File();
    place.deleteRecursively();
}

EK_TEST ("every factory sound")
{
    Chain c; effectsOff (c);
    int silent = 0, loud = 0, count = 0;
    float maxPeak = 0;
    std::vector<float> peaks;
    const auto start = workedMs();
    for (int i = 0; i < (int) library.entries().size(); ++i)
    {
        const auto& e = library.entries()[(size_t) i];
        if (e.zipIndex < 0) continue; // sampled, and only there if its recordings are installed
        const auto name = e.category + "/" + e.name;
        check (library.load (i, c), "loads " + name);
        auto r = render (c, 1.0, 1.5);
        ++count;
        check (r.finite, "finite " + name);
        if (r.peak < 1.0e-3f) { ++silent; std::cout << "quiet: " << name << " " << r.peak << std::endl; }
        if (r.peak > 1.0f) ++loud;
        maxPeak = juce::jmax (maxPeak, r.peak);
        peaks.push_back (r.peak);
        c.prepare (48000, 256);
        juce::AudioBuffer<float> b (2, 256); juce::MidiBuffer m; m.addEvent (juce::MidiMessage::allSoundOff (1), 0);
        c.render (b, m);
    }
    const auto secs = (workedMs() - start) / 1000.0;
    std::sort (peaks.begin(), peaks.end());
    std::cout << count << " sounds, typical peak " << peaks[peaks.size() / 2] << ", " << silent << " quiet, " << loud << " peak over 0 dBFS, loudest " << maxPeak
              << std::endl;
    judgeCost ("a factory sound, on average", 100.0 * secs / (count * 1.5), 11);
    check (count == 621, "all 621 factory sounds are listed");
    check (silent < 10, "almost none are silent");
}

EK_TEST ("save and restore")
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
