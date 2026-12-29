#include "SongPack.h"
#include "../core/SavedFormat.h"
#include "../effects/Capture.h"
#include "SamplePacks.h"
#include "../instruments/Samples.h"

namespace ek
{

namespace
{
constexpr auto contentsName = "EasyKeys pack.xml";
constexpr auto trackPrefix = "packed:"; // a backing track that is in the pack, by its number

bool isPlainName (const juce::String& n) { return n.isNotEmpty() && juce::File::createLegalFileName (n) == n && ! n.startsWith ("."); }
}

/** Where one of the player's own files is: a capture of an amplifier, or else a recording. */
static juce::File ownFile (const juce::String& name)
{
    return (name.endsWithIgnoreCase (".nam") ? Capture::folder() : SampleStore::ownFolder()).getChildFile (name);
}

void SongPack::Uses::add (const juce::XmlElement& song)
{
    if (auto* t = song.getChildByName ("Track"))
        if (const auto path = t->getStringAttribute ("file"); juce::File::isAbsolutePath (path) && ! tracks.contains (juce::File (path)))
            tracks.add (juce::File (path));
    std::function<void (const juce::XmlElement&)> look = [&] (const juce::XmlElement& e)
    {
        if (e.hasTagName ("Module"))
        {
            if (e.getStringAttribute ("id") == "player")
                for (auto* k : e.getChildWithTagNameIterator ("Key")) recordings.addIfNotAlreadyThere (k->getStringAttribute ("file"));
            if (const auto id = e.getStringAttribute ("id"); id == "convolution" || id == "amp")
                if (auto* i = e.getChildByName ("Impulse")) recordings.addIfNotAlreadyThere (i->getStringAttribute ("file"));
            if (auto* r = e.getChildByName ("Recording")) recordings.addIfNotAlreadyThere (r->getStringAttribute ("file")); // the Granular Synth's
            if (auto* c = e.getChildByName ("Capture")) recordings.addIfNotAlreadyThere (c->getStringAttribute ("file")); // of an amplifier
            if (auto* f = e.getChildByName ("SoundFont")) fonts.addIfNotAlreadyThere (f->getStringAttribute ("file")); // too big, and mostly not ours to hand on
            if (const auto bank = e.getStringAttribute ("bank"); bank.isNotEmpty()) packs.addIfNotAlreadyThere (bank);
            if (const auto plugin = e.getStringAttribute ("plugin"); plugin.isNotEmpty()) plugins.addIfNotAlreadyThere (plugin);
        }
        for (auto* c : e.getChildIterator()) look (*c);
    };
    look (song);
    recordings.removeEmptyStrings();
}

juce::Result SongPack::write (const juce::File& to, const std::vector<std::pair<juce::String, std::unique_ptr<juce::XmlElement>>>& list,
                              const SetList* setList, juce::StringArray& leftOut)
{
    Uses uses;
    for (auto& [name, xml] : list) if (xml != nullptr) uses.add (*xml);

    juce::ZipFile::Builder zip;
    juce::XmlElement contents ("EasyKeysPack");
    contents.setAttribute ("version", 1);

    // Backing tracks, by number, as two may have the same name
    std::map<juce::String, int> trackNumbers;
    for (int i = 0; i < uses.tracks.size(); ++i)
    {
        const auto& f = uses.tracks.getReference (i);
        if (! f.existsAsFile()) { leftOut.add ("the backing track " + f.getFileName() + ", which isn't where it was"); continue; }
        const auto entry = "tracks/" + juce::String (i) + f.getFileExtension();
        zip.addFile (f, 0, entry); // audio files don't get much smaller
        auto* e = contents.createNewChildElement ("Track");
        e->setAttribute ("name", f.getFileName());
        e->setAttribute ("entry", entry);
        trackNumbers[f.getFullPathName()] = contents.getNumChildElements() - 1;
    }
    for (const auto& f : uses.fonts) leftOut.add ("the SoundFont " + f.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false) + ", which has to be copied by itself");
    for (const auto& r : uses.recordings)
    {
        const auto f = ownFile (r);
        if (! isPlainName (r) || ! f.existsAsFile()) { leftOut.add ("the recording " + SampleStore::nameOfOwn (r) + ", which is missing"); continue; }
        zip.addFile (f, 0, "recordings/" + r);
        contents.createNewChildElement ("Recording")->setAttribute ("file", r);
    }
    for (size_t i = 0; i < list.size(); ++i)
    {
        if (list[i].second == nullptr) { leftOut.add ("the song " + list[i].first + ", which can't be read"); continue; }
        juce::XmlElement song (*list[i].second);
        if (auto* t = song.getChildByName ("Track"))
        {
            const auto it = trackNumbers.find (t->getStringAttribute ("file"));
            if (it != trackNumbers.end()) t->setAttribute ("file", trackPrefix + juce::String (it->second));
        }
        const auto entry = "songs/" + juce::String ((int) i) + ".song";
        auto text = std::make_unique<juce::MemoryInputStream> (juce::MemoryBlock (song.toString().toRawUTF8(), song.toString().getNumBytesAsUTF8()), true);
        zip.addEntry (std::move (text), 9, entry, juce::Time::getCurrentTime());
        auto* e = contents.createNewChildElement ("Song");
        e->setAttribute ("name", list[i].first);
        e->setAttribute ("entry", entry);
    }
    for (const auto& p : uses.packs)
        for (const auto& known : SamplePack::all())
            if (known.id == p) contents.createNewChildElement ("Pack")->setAttribute ("id", p);
    for (const auto& p : uses.plugins) contents.createNewChildElement ("Plugin")->setAttribute ("name", p);
    if (setList != nullptr) contents.addChildElement (setList->toXml().release());

    const auto text = contents.toString();
    zip.addEntry (std::make_unique<juce::MemoryInputStream> (juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()), true), 9, contentsName, juce::Time::getCurrentTime());

    juce::TemporaryFile temp (to); // only replaces what is there once it is whole
    {
        auto out = temp.getFile().createOutputStream();
        if (out == nullptr || ! zip.writeToStream (*out, nullptr)) return juce::Result::fail ("Can't write " + to.getFullPathName());
        out->flush();
        if (out->getStatus().failed()) return juce::Result::fail ("There isn't enough space for " + to.getFileName());
    }
    return temp.overwriteTargetFileWithTemporary() ? juce::Result::ok() : juce::Result::fail ("Can't write " + to.getFullPathName());
}

//==============================================================================
std::unique_ptr<SongPack> SongPack::open (const juce::File& f, juce::String& problem)
{
    std::unique_ptr<SongPack> p (new SongPack());
    p->file = f;
    p->zip = std::make_unique<juce::ZipFile> (f);
    const auto stream = p->entry (contentsName);
    const auto contents = stream != nullptr ? juce::parseXMLIfTagMatches (stream->readEntireStreamAsString(), "EasyKeysPack") : nullptr;
    if (contents == nullptr) { problem = f.getFileName() + " isn't a song exported from EasyKeys"; return nullptr; }
    const auto isNewer = [&] { problem = f.getFileName() + " is from a newer EasyKeys. Update this one to open it."; return nullptr; };
    if (contents->getIntAttribute ("version") > 1 || saved::isNewer (*contents)) return isNewer();

    for (auto* e : contents->getChildIterator())
    {
        if (e->hasTagName ("Song") && e->getStringAttribute ("name").trim().isNotEmpty())
            p->songs.push_back ({ e->getStringAttribute ("name").trim(), e->getStringAttribute ("entry") });
        else if (e->hasTagName ("Track"))
            p->tracks.push_back ({ juce::File::createLegalFileName (e->getStringAttribute ("name")), e->getStringAttribute ("entry") });
        else if (e->hasTagName ("Recording") && isPlainName (e->getStringAttribute ("file")))
            p->recordings.add (e->getStringAttribute ("file"));
        else if (e->hasTagName ("Pack")) p->packs.add (e->getStringAttribute ("id"));
        else if (e->hasTagName ("Plugin")) p->plugins.add (e->getStringAttribute ("name"));
        else if (e->hasTagName ("SetList")) p->set = SetList::fromXml (*e);
    }
    if (p->songs.empty()) { problem = f.getFileName() + " has no songs in it"; return nullptr; }
    for (auto& s : p->songs) // before anything of it is put in; one that can't be read is said so then
        if (auto in = p->entry (s.entry))
            if (const auto song = juce::parseXMLIfTagMatches (in->readEntireStreamAsString(), "Song"); song != nullptr && saved::isNewer (*song)) return isNewer();
    return p;
}

std::unique_ptr<juce::InputStream> SongPack::entry (const juce::String& path) const
{
    const auto i = zip->getIndexOfFileName (path);
    return i < 0 ? nullptr : std::unique_ptr<juce::InputStream> (zip->createStreamForEntry (i));
}

bool SongPack::copyOut (const juce::String& path, const juce::File& to) const
{
    auto in = entry (path);
    if (in == nullptr || ! to.getParentDirectory().createDirectory()) return false;
    juce::TemporaryFile temp (to);
    {
        auto out = temp.getFile().createOutputStream();
        if (out == nullptr) return false;
        out->writeFromInputStream (*in, -1);
        out->flush();
        if (out->getStatus().failed()) return false;
    }
    return temp.overwriteTargetFileWithTemporary();
}

juce::StringArray SongPack::songNames() const
{
    juce::StringArray names;
    for (auto& s : songs) names.add (s.name);
    return names;
}

juce::StringArray SongPack::clashes (const SongLibrary& library, const SetLists& lists) const
{
    juce::StringArray result;
    for (auto& s : songs) if (library.exists (s.name)) result.add (s.name);
    if (set && lists.exists (set->name)) result.add (set->name + " (set list)");
    return result;
}

juce::StringArray SongPack::missingPacks() const
{
    juce::StringArray result;
    for (const auto& id : packs)
        for (const auto& known : SamplePack::all())
            if (known.id == id && ! known.isInstalled()) result.add (known.name);
    return result;
}

juce::Result SongPack::install (SongLibrary& library, SetLists& lists, const juce::File& tracksFolder, bool replace, juce::StringArray& added)
{
    // Recordings are named by what is in them, so one that is there already is the same
    for (const auto& r : recordings)
        if (const auto to = ownFile (r); ! to.existsAsFile() && ! copyOut ("recordings/" + r, to))
            return juce::Result::fail ("Can't write the recording " + SampleStore::nameOfOwn (r) + " to " + to.getParentDirectory().getFullPathName());

    // Backing tracks go in their folder; a file of the same name and size is taken to be the same
    std::vector<juce::String> trackPaths;
    for (auto& t : tracks)
    {
        const auto i = zip->getIndexOfFileName (t.entry);
        if (i < 0 || t.name.isEmpty()) { trackPaths.emplace_back(); continue; }
        auto to = tracksFolder.getChildFile (t.name);
        if (! (to.existsAsFile() && to.getSize() == zip->getEntry (i)->uncompressedSize))
        {
            to = to.getNonexistentSibling (true);
            if (! copyOut (t.entry, to)) return juce::Result::fail ("Can't write the backing track " + t.name + " to " + tracksFolder.getFullPathName());
        }
        trackPaths.push_back (to.getFullPathName());
    }

    // Songs, with new names for those that would replace others, if they mustn't
    std::map<juce::String, juce::String> renamed;
    const auto freeName = [] (const juce::String& name, auto taken)
    {
        if (! taken (name)) return name;
        for (int n = 2;; ++n) if (const auto tried = name + " " + juce::String (n); ! taken (tried)) return tried;
    };
    for (auto& s : songs)
    {
        auto stream = entry (s.entry);
        auto xml = stream != nullptr ? juce::parseXMLIfTagMatches (stream->readEntireStreamAsString(), "Song") : nullptr;
        if (xml == nullptr) return juce::Result::fail ("The song " + s.name + " in it can't be read");
        if (auto* t = xml->getChildByName ("Track"))
        {
            const auto path = t->getStringAttribute ("file");
            const auto n = path.startsWith (trackPrefix) ? path.fromFirstOccurrenceOf (trackPrefix, false, false).getIntValue() : -1;
            // Only a track that came with it; a path from another computer means nothing here
            if (juce::isPositiveAndBelow (n, (int) trackPaths.size()) && trackPaths[(size_t) n].isNotEmpty()) t->setAttribute ("file", trackPaths[(size_t) n]);
            else xml->removeChildElement (t, true);
        }
        const auto name = replace ? s.name : freeName (s.name, [&] (const juce::String& n) { return library.exists (n); });
        if (const auto r = library.write (name, *xml); r.failed()) return r;
        renamed[s.name] = name;
        added.add (name);
    }

    if (set)
    {
        SetList l = *set;
        for (auto& song : l.songs) if (const auto it = renamed.find (song); it != renamed.end()) song = it->second;
        if (! replace) l.name = freeName (l.name, [&] (const juce::String& n) { return lists.exists (n); });
        if (const auto r = lists.save (l); r.failed()) return r;
        added.add (l.name + " (set list)");
    }
    return juce::Result::ok();
}

} // namespace ek
