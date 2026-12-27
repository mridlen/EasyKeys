#include "SongLibrary.h"

namespace ek
{

juce::File SongLibrary::fileFor (const juce::String& name) const
{
    return folder.getChildFile (juce::File::createLegalFileName (name) + ".song");
}

juce::StringArray SongLibrary::names() const
{
    juce::StringArray result;
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.song"))
        result.add (f.getFileNameWithoutExtension());
    result.sortNatural();
    return result;
}

juce::StringArray SongLibrary::recent (const juce::StringArray& used, int most) const
{
    const auto all = names();
    juce::StringArray result;
    for (const auto& n : used) if (result.size() < most && all.contains (n)) result.addIfNotAlreadyThere (n);
    if (result.size() >= most) return result;
    std::vector<std::pair<juce::int64, juce::String>> others;
    for (const auto& n : all) if (! result.contains (n)) others.emplace_back (fileFor (n).getLastModificationTime().toMilliseconds(), n);
    std::stable_sort (others.begin(), others.end(), [] (const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& [when, n] : others) if (result.size() < most) result.add (n);
    return result;
}

std::unique_ptr<juce::XmlElement> SongLibrary::read (const juce::String& name) const
{
    return juce::parseXMLIfTagMatches (fileFor (name), "Song");
}

juce::Result SongLibrary::save (const juce::String& name, Song& song)
{
    const auto r = write (name, *song.saveState());
    if (r.wasOk()) song.name = name;
    return r;
}

juce::Result SongLibrary::write (const juce::String& name, const juce::XmlElement& state)
{
    if (juce::File::createLegalFileName (name).trim().isEmpty())
        return juce::Result::fail ("Give it a name that contains letters or numbers.");
    if (const auto r = folder.createDirectory(); r.failed())
        return r;

    juce::XmlElement xml (state);
    xml.setAttribute ("name", name);
    if (! xml.writeTo (fileFor (name))) // written to a temporary file first, then swapped in
        return juce::Result::fail ("Could not write to " + folder.getFullPathName());
    return juce::Result::ok();
}

juce::Result SongLibrary::rename (const juce::String& from, const juce::String& to)
{
    const auto xml = read (from);
    if (xml == nullptr) return juce::Result::fail ("\"" + from + "\" could not be read.");
    const auto onlySpelling = fileFor (from) == fileFor (to);
    if (! onlySpelling && exists (to)) return juce::Result::fail ("There is already a song called \"" + to + "\".");
    if (const auto r = write (to, *xml); r.failed()) return r;
    if (! onlySpelling) fileFor (from).deleteFile(); // it lives on under the new name
    else if (fileFor (from).getFileName() != fileFor (to).getFileName())
    {
        // Where names ignore case (macOS, Windows) the file keeps its old spelling unless it is moved, by way of another name
        const auto between = fileFor (to).getSiblingFile (fileFor (to).getFileName() + ".renaming");
        if (! fileFor (from).moveFileTo (between) || ! between.moveFileTo (fileFor (to))) return juce::Result::fail ("\"" + from + "\" could not be renamed.");
    }
    return juce::Result::ok();
}

bool SongLibrary::remove (const juce::String& name)
{
    return removeFile (fileFor (name));
}

} // namespace ek
