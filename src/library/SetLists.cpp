#include "SetLists.h"
#include "../core/SavedFormat.h"
#include "SongLibrary.h"

namespace ek
{

std::unique_ptr<juce::XmlElement> SetList::toXml() const
{
    auto xml = std::make_unique<juce::XmlElement> ("SetList");
    xml->setAttribute ("format", 1);
    xml->setAttribute ("name", name);
    for (const auto& s : songs) xml->createNewChildElement ("Song")->setAttribute ("name", s);
    return xml;
}

SetList SetList::fromXml (const juce::XmlElement& xml)
{
    SetList s;
    s.name = xml.getStringAttribute ("name");
    for (auto* e : xml.getChildWithTagNameIterator ("Song"))
        if (const auto n = e->getStringAttribute ("name"); n.isNotEmpty()) s.songs.add (n);
    return s;
}

//==============================================================================
juce::File SetLists::fileFor (const juce::String& name) const
{
    return folder.getChildFile (juce::File::createLegalFileName (name) + ".setlist");
}

juce::StringArray SetLists::names() const
{
    juce::StringArray result;
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.setlist"))
        result.add (f.getFileNameWithoutExtension());
    result.sortNatural();
    return result;
}

std::optional<SetList> SetLists::read (const juce::String& name) const
{
    const auto xml = juce::parseXMLIfTagMatches (fileFor (name), "SetList");
    if (xml == nullptr || saved::isNewer (*xml)) return std::nullopt; // saving it again would lose what is new in it
    auto s = SetList::fromXml (*xml);
    s.name = name; // the file's, which is what it is found by
    return s;
}

juce::Result SetLists::save (const SetList& s)
{
    if (juce::File::createLegalFileName (s.name).trim().isEmpty())
        return juce::Result::fail ("Give it a name that contains letters or numbers.");
    if (const auto r = folder.createDirectory(); r.failed())
        return r;
    if (! s.toXml()->writeTo (fileFor (s.name))) // written to a temporary file first, then swapped in
        return juce::Result::fail ("Could not write to " + folder.getFullPathName());
    return juce::Result::ok();
}

bool SetLists::remove (const juce::String& name)
{
    return removeFile (fileFor (name));
}

juce::StringArray SetLists::containing (const juce::String& song) const
{
    juce::StringArray result;
    for (const auto& n : names())
        if (const auto s = read (n); s && s->songs.contains (song)) result.add (s->name);
    return result;
}

juce::StringArray SetLists::renameSong (const juce::String& from, const juce::String& to)
{
    juce::StringArray changed;
    for (const auto& n : names())
        if (auto s = read (n); s && s->songs.contains (from))
        {
            for (auto& song : s->songs) if (song == from) song = to;
            if (save (*s).wasOk()) changed.add (s->name);
        }
    return changed;
}

juce::Result SetLists::rename (const juce::String& from, const juce::String& to)
{
    auto s = read (from);
    if (! s) return juce::Result::fail ("\"" + from + "\" could not be read.");
    if (juce::File::createLegalFileName (from) == juce::File::createLegalFileName (to)) // only its spelling
    {
        s->name = to;
        return save (*s);
    }
    if (exists (to)) return juce::Result::fail ("There is already a set list called \"" + to + "\".");
    s->name = to;
    if (const auto r = save (*s); r.failed()) return r;
    fileFor (from).deleteFile(); // it lives on under the new name
    return juce::Result::ok();
}

juce::String SetLists::unusedName() const
{
    for (int i = 1;; ++i)
        if (const auto n = "Set " + juce::String (i); ! exists (n)) return n;
}

} // namespace ek
