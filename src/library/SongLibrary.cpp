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

std::unique_ptr<juce::XmlElement> SongLibrary::read (const juce::String& name) const
{
    return juce::parseXMLIfTagMatches (fileFor (name), "Song");
}

juce::Result SongLibrary::save (const juce::String& name, Song& song)
{
    if (juce::File::createLegalFileName (name).trim().isEmpty())
        return juce::Result::fail ("Give it a name that contains letters or numbers.");
    if (const auto r = folder.createDirectory(); r.failed())
        return r;

    const auto xml = song.saveState();
    xml->setAttribute ("name", name);
    if (! xml->writeTo (fileFor (name))) // written to a temporary file first, then swapped in
        return juce::Result::fail ("Could not write to " + folder.getFullPathName());
    song.name = name;
    return juce::Result::ok();
}

} // namespace ek
