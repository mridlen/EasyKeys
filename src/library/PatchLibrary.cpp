#include "PatchLibrary.h"
#include "Resources.h"
#include "../core/Keysplit.h"
#include "../instruments/ObxfModule.h"

namespace ek
{

PatchLibrary::PatchLibrary (juce::File userFolder) : folder (std::move (userFolder))
{
    factory = std::make_unique<juce::ZipFile> (
        new juce::MemoryInputStream (Resources::obxf_patches_zip, (size_t) Resources::obxf_patches_zipSize, false), true);
    rescan();
}

void PatchLibrary::rescan()
{
    list.clear();

    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.easykeys"))
        if (const auto xml = juce::parseXMLIfTagMatches (f, "Chain"))
            list.push_back ({ xml->getStringAttribute ("name", f.getFileNameWithoutExtension()), userCategory, -1, f });
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.keysplit"))
        if (const auto xml = juce::parseXMLIfTagMatches (f, "Keysplit"))
            list.push_back ({ xml->getStringAttribute ("name", f.getFileNameWithoutExtension()), keysplitCategory, -1, f, true });

    for (int i = 0; i < factory->getNumEntries(); ++i)
    {
        const auto path = factory->getEntry (i)->filename.replaceCharacter ('\\', '/');
        if (! path.endsWithIgnoreCase (".fxp")) continue;
        const auto name = path.fromLastOccurrenceOf ("/", false, false).dropLastCharacters (4);
        const auto category = path.upToLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("/", false, false);
        list.push_back ({ name, category, i, {} });
    }

    std::stable_sort (list.begin(), list.end(), [] (const Entry& a, const Entry& b)
    {
        if (a.isUser() != b.isUser()) return a.isUser();
        if (const auto c = a.category.compareNatural (b.category); c != 0) return c < 0;
        return a.name.compareNatural (b.name) < 0;
    });
}

juce::StringArray PatchLibrary::categories() const
{
    juce::StringArray result;
    for (const auto& e : list) result.addIfNotAlreadyThere (e.category);
    return result;
}

int PatchLibrary::indexOf (const juce::String& name, const juce::String& category) const
{
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].name == name && list[i].category == category) return (int) i;
    return -1;
}

bool PatchLibrary::load (int index, Chain& chain) const
{
    if (! juce::isPositiveAndBelow (index, (int) list.size())) return false;
    const auto& e = list[(size_t) index];
    if (e.isKeysplit) return false;

    if (e.isUser())
    {
        const auto xml = juce::parseXMLIfTagMatches (e.file, "Chain");
        if (xml == nullptr) return false;
        chain.loadState (*xml);
        return true;
    }

    juce::MemoryBlock data;
    const std::unique_ptr<juce::InputStream> in (factory->createStreamForEntry (e.zipIndex));
    if (in == nullptr) return false;
    in->readIntoMemoryBlock (data);
    return chain.synth().loadFxp (data.getData(), data.getSize());
}

bool PatchLibrary::load (int index, Keysplit& k) const
{
    if (! juce::isPositiveAndBelow (index, (int) list.size()) || ! list[(size_t) index].isKeysplit) return false;
    const auto xml = juce::parseXML (list[(size_t) index].file);
    return xml != nullptr && k.loadState (*xml);
}

juce::File PatchLibrary::fileFor (const juce::String& name, bool keysplit) const
{
    return folder.getChildFile (juce::File::createLegalFileName (name) + (keysplit ? ".keysplit" : ".easykeys"));
}

juce::Result PatchLibrary::save (const juce::String& name, const Chain& c)    { return write (name, false, c.saveState()); }
juce::Result PatchLibrary::save (const juce::String& name, const Keysplit& k) { return write (name, true, k.saveState()); }

juce::Result PatchLibrary::write (const juce::String& name, bool keysplit, std::unique_ptr<juce::XmlElement> xml)
{
    if (juce::File::createLegalFileName (name).trim().isEmpty())
        return juce::Result::fail ("Give it a name that contains letters or numbers.");
    if (const auto r = folder.createDirectory(); r.failed())
        return r;

    xml->setAttribute ("name", name);
    if (! xml->writeTo (fileFor (name, keysplit))) // written to a temporary file first, then swapped in
        return juce::Result::fail ("Could not write to " + folder.getFullPathName());
    rescan();
    return juce::Result::ok();
}

} // namespace ek
