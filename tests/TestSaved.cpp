#include "Tests.h"
#include "effects/DelayAdvanced.h"
#include "core/SavedFormat.h"
#include "core/Version.h"
#include "library/SongPack.h"
#include "effects/Sequencer.h"
#include "effects/Arpeggiator.h"

// Songs from every release open for ever, and those from a later one aren't spoiled.
// tests/saved/<version> has files as that version wrote them, made with: easykeys_tests --make-saved=tests/saved/<version>
// Never make a folder anew once its version is out: add another when the format has grown.

static const juce::File savedFiles() { return juce::File (EK_SAVED_FILES); }

/** What of the first isn't in the second: nothing, if whatever was saved is still there after opening and saving it. More may be there. */
static juce::String lost (const juce::XmlElement& was, const juce::XmlElement& is, const juce::String& where = {})
{
    const auto here = where + "/" + was.getTagName() + (was.hasAttribute ("id") ? " " + was.getStringAttribute ("id") : juce::String());
    if (! is.hasTagName (was.getTagName())) return here + " is now " + is.getTagName();
    for (int i = 0; i < was.getNumAttributes(); ++i)
    {
        const auto name = was.getAttributeName (i), a = was.getAttributeValue (i), b = is.getStringAttribute (name);
        if (name == "format" || a == b) continue;
        if (name == "withSound" && was.getStringAttribute ("id") == "sequencer") continue; // one that was saved is the player's own from then on
        const auto isNumber = a.isNotEmpty() && a.containsOnly ("0123456789.-e") && b.isNotEmpty() && b.containsOnly ("0123456789.-e");
        if (! isNumber || std::abs (a.getDoubleValue() - b.getDoubleValue()) > 1.0e-4 * juce::jmax (1.0, std::abs (a.getDoubleValue())))
            return here + " " + name + " was " + a.substring (0, 60) + ", is " + b.substring (0, 60);
    }
    std::map<juce::String, int> seen;
    for (auto* e : was.getChildIterator())
    {
        if (e->isTextElement()) { if (was.getAllSubText().trim() != is.getAllSubText().trim()) return here + " has another text"; continue; }
        const juce::XmlElement* same = nullptr;
        if (e->hasTagName ("Param")) same = is.getChildByAttribute ("id", e->getStringAttribute ("id")); // more may have come in between
        else
        {
            auto n = seen[e->getTagName()]++;
            for (auto* o : is.getChildWithTagNameIterator (e->getTagName())) if (n-- == 0) { same = o; break; }
        }
        if (same == nullptr) return here + " has lost " + e->getTagName() + " " + e->getStringAttribute ("id");
        if (const auto l = lost (*e, *same, here); l.isNotEmpty()) return l;
    }
    return {};
}

/** Every knob somewhere else than usual, the same each time. */
static void turnAll (Module& m, juce::Random& r)
{
    for (auto* p : m.params()) p->set (0.05f + 0.9f * r.nextFloat());
    if (auto* d = dynamic_cast<DelayAdvanced*> (&m)) for (auto* id : { "harmonizer", "chorus" }) turnAll (*d->putInside (id[0] == 'h' ? 0 : 2, id), r);
}

int makeSaved (const juce::File& folder, PatchLibrary& library)
{
    juce::Random r (10);
    Song song;
    juce::StringArray instruments;
    for (const auto& e : library.entries()) if (! e.isKeysplit && ! e.isUser() && ! e.isPreset) instruments.addIfNotAlreadyThere (e.instrument);
    auto* layout = song.layouts().front();
    layout->name = "First";
    size_t effect = 0;
    const auto& effects = Chain::effectTypes();
    for (int i = 0; i < instruments.size(); ++i)
    {
        if (i > 0 && i % 8 == 0) { layout = song.addLayout(); layout->name = "Layout " + juce::String (i / 8 + 1); }
        auto* part = i % 8 == 0 ? layout->keysplit.parts().front() : layout->keysplit.addPart();
        const auto entry = library.defaultSound (instruments[i]);
        if (! library.load (entry, part->sound())) { std::cout << "Can't load " << instruments[i] << std::endl; return 1; }
        part->soundPart().soundName = library.entries()[(size_t) entry].name;
        part->soundPart().soundCategory = library.entries()[(size_t) entry].category;
        part->setRange (i % 8 * 12, i % 8 * 12 + 20);
        turnAll (part->sound().instrument(), r);
        if (i % 3 == 0) { part->sound().arpeggiator()->enabled = true; turnAll (*part->sound().arpeggiator(), r); }
        if (i % 4 == 0) { part->sound().sequencer()->enabled = true; turnAll (*part->sound().sequencer(), r); }
        for (int n = 0; n < 2; ++n, ++effect)
            if (auto* m = part->sound().addEffect (effects[effect % effects.size()].id, part->sound().numEffects())) turnAll (*m, r);
    }
    if (effect < effects.size()) { std::cout << "Not every effect is in it" << std::endl; return 1; }
    song.addInput (AudioInput::Kind::guitar);
    song.mix.addEffect ("compressor", 0);
    song.tempo.set (0.4f);
    song.level.set (0.6f);
    song.notes = "Capo 2\nSlowly & softly <3";
    song.tempo.learned.code = Param::codeOf (1, 21);

    SongLibrary songs (folder);
    SetLists sets (folder);
    juce::StringArray leftOut;
    std::vector<std::pair<juce::String, std::unique_ptr<juce::XmlElement>>> list;
    const SetList gig { "Gig", { "Everything", "Everything" } };
    auto& first = *song.layouts().front();
    auto& chain = first.keysplit.parts().front()->sound();
    const auto put = [] (const juce::Result& result) { if (result.failed()) std::cout << result.getErrorMessage() << std::endl; return result.wasOk(); };
    auto ok = put (songs.save ("Everything", song)) && put (sets.save (gig));
    PatchLibrary own (folder);
    ok = ok && put (own.save ("Sound", chain)) && put (own.save ("Split", first.keysplit)) && put (own.savePreset ("Preset", chain.instrument()));
    list.emplace_back ("Everything", song.saveState());
    ok = ok && put (SongPack::write (folder.getChildFile ("Pack.pack"), list, &gig, leftOut));
    std::cout << instruments.size() << " instruments, " << effects.size() << " effects" << std::endl;
    return ok ? 0 : 1;
}

EK_TEST ("files saved by every release")
{
    const auto versions = savedFiles().findChildFiles (juce::File::findDirectories, false);
    check (! versions.isEmpty(), "there are some");
    for (const auto& folder : versions)
    {
        const auto v = folder.getFileName() + ": ";
        SongLibrary songs (folder);
        const auto xml = songs.read ("Everything");
        Song song;
        check (xml != nullptr && song.loadState (*xml), v + "the song opens");
        if (xml == nullptr) continue;
        const auto l = lost (*xml, *song.saveState());
        check (l.isEmpty(), v + "and is all there: " + l);

        const auto set = SetLists (folder).read ("Gig");
        check (set && set->songs == juce::StringArray { "Everything", "Everything" }, v + "the set list opens");

        PatchLibrary own (folder);
        const auto sound = own.indexOf ("Sound", PatchLibrary::userCategory);
        Chain c;
        const auto soundFile = juce::parseXML (folder.getChildFile ("Sound.easykeys"));
        check (sound >= 0 && own.load (sound, c), v + "the sound opens");
        if (soundFile != nullptr) { soundFile->removeAttribute ("name"); const auto gone = lost (*soundFile, *c.saveState()); check (gone.isEmpty(), v + "and is all there: " + gone); }
        const auto splitFile = juce::parseXML (folder.getChildFile ("Split.keysplit"));
        Song other;
        auto& k = other.layouts().front()->keysplit;
        check (splitFile != nullptr && k.loadState (*splitFile), v + "the keysplit opens");
        if (splitFile != nullptr) { const auto gone = lost (*splitFile, *k.saveState()); check (gone.isEmpty(), v + "and is all there: " + gone); }
        const auto presets = folder.getChildFile ("Presets").findChildFiles (juce::File::findFiles, true, "*.preset");
        check (presets.size() == 1 && PatchLibrary::loadPreset (presets[0], c.instrument()), v + "the preset opens");

        juce::String problem;
        const auto pack = SongPack::open (folder.getChildFile ("Pack.pack"), problem);
        const auto into = temp.getChildFile ("Unpacked " + folder.getFileName());
        SongLibrary theirSongs (into); SetLists theirSets (into);
        juce::StringArray added;
        check (pack != nullptr && pack->install (theirSongs, theirSets, into, false, added).wasOk() && added.size() == 2, v + "the exported songs open: " + problem);
    }
}

EK_TEST ("files from a newer EasyKeys")
{
    const juce::String newer ("format=\"" + juce::String (saved::newest + 1) + "\"");
    check (juce::String (version()).startsWithChar ('1') && juce::String (version()).contains ("."), juce::String ("this one is ") + version());
    const auto folder = temp.getChildFile ("Newer");
    SongLibrary songs (folder.getChildFile ("Songs"));
    SetLists sets (folder.getChildFile ("Songs"));
    Song song;
    song.name = "Now";
    check (songs.save ("Now", song).wasOk(), "a song of today");
    const auto older = song.saveState()->toString();
    check (! saved::isNewer (*song.saveState()), "isn't newer");

    // The number may be the song's, or only that of something in it
    for (auto* tag : { "Song", "Keysplit", "Chain" })
    {
        const auto text = older.replace (juce::String ("<") + tag + " format=\"1\"", juce::String ("<") + tag + " " + newer);
        check (text != older, juce::String ("a newer ") + tag);
        const auto xml = juce::parseXML (text);
        check (xml != nullptr && ! song.loadState (*xml) && song.name == "Now", juce::String ("isn't opened, and the song that is open stays: ") + tag);
        check (songs.write ("Later", *xml).wasOk(), "it is still a file");
    }
    const auto file = songs.where().getChildFile ("Later.song");
    const auto asItWas = file.loadFileAsString();

    // In a set it is passed over, and says why
    check (sets.save ({ "Gig", { "Later", "Now" } }).wasOk(), "a set");
    SetPlayer player (song, songs);
    const auto why = player.start (*sets.read ("Gig"), 0);
    check (why.contains ("newer EasyKeys") && player.position() == 1, "it is passed over in a set: " + why);
    player.stop();

    const auto list = songs.where().getChildFile ("Gig.setlist");
    check (list.replaceWithText (list.loadFileAsString().replace ("format=\"1\"", newer)) && ! sets.read ("Gig"), "a newer set list isn't opened");
    const auto listWas = list.loadFileAsString();
    sets.renameSong ("Now", "Then");
    check (list.loadFileAsString() == listWas, "or changed");

    // Sounds and presets
    PatchLibrary own (folder.getChildFile ("Sounds"));
    Chain c;
    check (own.save ("Mine", c).wasOk() && own.savePreset ("Mine", c.instrument()).wasOk(), "a sound and a preset");
    for (const auto& f : folder.getChildFile ("Sounds").findChildFiles (juce::File::findFiles, true, "*"))
    {
        const auto isPreset = f.hasFileExtension ("preset");
        check (! isPreset || PatchLibrary::loadPreset (f, c.instrument()), "a preset of today opens");
        f.replaceWithText (f.loadFileAsString().replaceFirstOccurrenceOf ("format=\"1\"", newer));
        if (isPreset) check (! PatchLibrary::loadPreset (f, c.instrument()), "a newer preset isn't opened");
    }
    check (! own.load (own.indexOf ("Mine", PatchLibrary::userCategory), c), "a newer sound isn't opened");

    // One exported
    {
        std::vector<std::pair<juce::String, std::unique_ptr<juce::XmlElement>>> packed;
        packed.emplace_back ("Later", songs.read ("Later"));
        juce::StringArray leftOut;
        const auto pack = temp.getChildFile ("newer.easykeys");
        check (SongPack::write (pack, packed, nullptr, leftOut).wasOk(), "it can be passed on");
        juce::String problem;
        check (SongPack::open (pack, problem) == nullptr && problem.contains ("newer EasyKeys"), "but isn't put in: " + problem);
    }

    // The song that was open in a newer EasyKeys, used last: it is kept, as the session is saved over
    {
        juce::PropertySet settings;
        settings.setValue ("song", songs.read ("Later").get());
        Song s; AudioHost host (s);
        MainView view (s, host, own, songs, &settings);
        const auto kept = songs.read ("Later (from a newer EasyKeys)");
        check (kept != nullptr && saved::isNewer (*kept), "the song that was open is kept: " + songs.names().joinIntoString (", "));
        view.saveSession();
        const auto now = settings.getXmlValue ("song");
        check (now != nullptr && ! saved::isNewer (*now), "and the session is one of today");
    }
    check (file.loadFileAsString() == asItWas, "the newer song is as it was");
}
