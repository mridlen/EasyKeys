#include "PluginList.h"
#include "../core/SystemUse.h"
#include "PluginWorker.h"

namespace ek
{

juce::File PluginList::settings;
int PluginList::patience = 30;

PluginList::PluginList() : Thread ("Plugin scan") { load(); }
PluginList::~PluginList() { stopThread (10000); }

juce::StringArray PluginList::usualFolders (const juce::StringArray& wanted)
{
    juce::StringArray all;
    juce::AudioPluginFormatManager formats;
    PluginWorker::addFormats (formats);
    for (auto* f : formats.getFormats())
    {
        if (! wanted.isEmpty() && ! wanted.contains (f->getName())) continue;
        const auto path = f->getDefaultLocationsToSearch();
        for (int i = 0; i < path.getNumPaths(); ++i) all.addIfNotAlreadyThere (path[i].getFullPathName());
       #if JUCE_LINUX
        // Where Fedora and others have them
        for (auto* p : { "/usr/lib64/vst3", "/usr/local/lib64/vst3", "/usr/lib64/clap" })
            if (juce::String (p).containsIgnoreCase ("/" + f->getName()) && juce::File (p).isDirectory()) all.addIfNotAlreadyThere (p);
       #endif
    }
    return all;
}

juce::StringArray PluginList::formatNames()
{
    juce::StringArray all;
    juce::AudioPluginFormatManager formats;
    PluginWorker::addFormats (formats);
    for (auto* f : formats.getFormats()) all.add (f->getName());
    return all;
}

void PluginList::load()
{
    const auto xml = settings != juce::File() ? juce::parseXMLIfTagMatches (settings, "Plugins") : nullptr;
    if (xml == nullptr) { places = usualFolders(); return; }
    for (auto* e : xml->getChildWithTagNameIterator ("Folder")) places.addIfNotAlreadyThere (e->getStringAttribute ("path"));

    // A kind of plugin that is new to EasyKeys is looked for where it is usually put, once: the
    // player may take those folders away again. Lists from before this knew VST3 alone.
    const auto known = juce::StringArray::fromTokens (xml->getStringAttribute ("formats", "VST3"), ",", {});
    juce::StringArray added;
    for (const auto& f : formatNames()) if (! known.contains (f)) added.add (f);
    for (const auto& p : usualFolders (added)) if (! added.isEmpty()) places.addIfNotAlreadyThere (p);
    for (auto* e : xml->getChildWithTagNameIterator ("File"))
    {
        File f { e->getStringAttribute ("format"), e->getStringAttribute ("path"), e->getStringAttribute ("changed").getLargeIntValue(), {} };
        for (auto* p : e->getChildIterator())
            if (juce::PluginDescription d; d.loadFromXml (*p)) f.plugins.push_back (d);
        found.push_back (std::move (f));
    }
}

void PluginList::save() const
{
    if (settings == juce::File()) return;
    juce::XmlElement xml ("Plugins");
    xml.setAttribute ("formats", formatNames().joinIntoString (","));
    for (const auto& p : places) xml.createNewChildElement ("Folder")->setAttribute ("path", p);
    for (const auto& f : found)
    {
        auto* e = xml.createNewChildElement ("File");
        e->setAttribute ("format", f.format);
        e->setAttribute ("path", f.path);
        e->setAttribute ("changed", juce::String (f.changed));
        for (const auto& d : f.plugins) e->addChildElement (d.createXml().release());
    }
    settings.getParentDirectory().createDirectory();
    xml.writeTo (settings);
}

void PluginList::setFolders (juce::StringArray f)
{
    f.removeEmptyStrings();
    f.removeDuplicates (false);
    if (f == places) return;
    places = std::move (f);
    save();
    scan();
    sendChangeMessage();
}

std::vector<juce::PluginDescription> PluginList::instruments() const
{
    std::vector<juce::PluginDescription> all;
    for (const auto& f : found)
        for (const auto& d : f.plugins)
            if (d.isInstrument && find (d) == &d) all.push_back (d);
    return all;
}

std::vector<juce::PluginDescription> PluginList::effects() const
{
    std::vector<juce::PluginDescription> all;
    for (const auto& f : found)
        for (const auto& d : f.plugins)
            if (! d.isInstrument && std::none_of (all.begin(), all.end(), [&] (auto& x) { return x.name == d.name && x.uniqueId == d.uniqueId && x.pluginFormatName == d.pluginFormatName; }))
                all.push_back (d);
    return all;
}

const juce::PluginDescription* PluginList::find (const juce::PluginDescription& wanted) const
{
    for (const auto& f : found)
        for (const auto& d : f.plugins)
            if (d.pluginFormatName == wanted.pluginFormatName && d.name == wanted.name && d.uniqueId == wanted.uniqueId) return &d;
    return nullptr;
}

const juce::PluginDescription* PluginList::find (const juce::String& identifier) const
{
    for (const auto& f : found) for (const auto& d : f.plugins) if (identify (d) == identifier) return &d;
    return nullptr;
}

juce::String PluginList::scanned() const
{
    const juce::ScopedLock l (lock);
    return looking;
}

//==============================================================================
void PluginList::scan (bool alsoFaulty)
{
    if (busy) { isWantedAgain = true; wantsFaulty = wantsFaulty || alsoFaulty; return; }
    stopThread (10000); // has ended by itself
    busy = true;
    isDone = false;
    placesToScan = places;
    known = found;
    if (alsoFaulty) known.erase (std::remove_if (known.begin(), known.end(), [] (auto& f) { return f.plugins.empty(); }), known.end());
    startThread (Priority::low);
    sendChangeMessage();
}

/** Most are folders, of which the date of what is inside counts. */
static juce::int64 lastChange (const juce::String& path)
{
    const juce::File f (path);
    auto t = f.getLastModificationTime().toMilliseconds();
    if (f.isDirectory())
        for (const auto& e : juce::RangedDirectoryIterator (f, true, "*", juce::File::findFiles, juce::File::FollowSymlinks::noCycles)) t = juce::jmax (t, e.getModificationTime().toMilliseconds());
    return t;
}

void PluginList::run()
{
    juce::AudioPluginFormatManager formats;
    PluginWorker::addFormats (formats);
    std::vector<File> all;
    for (const auto& place : placesToScan)
    {
        if (! juce::File::isAbsolutePath (place) || ! juce::File (place).isDirectory()) continue;
        for (auto* format : formats.getFormats())
            for (const auto& path : format->searchPathsForPlugins (juce::FileSearchPath (place.quoted()), true, false))
            {
                if (threadShouldExit()) return;
                if (! juce::File (path).isAChildOf (juce::File (place))) continue; // LV2 answers with all it knows, from any folder
                if (std::any_of (all.begin(), all.end(), [&] (auto& f) { return f.path == path && f.format == format->getName(); })) continue;
                const auto changed = lastChange (path);
                const auto it = std::find_if (known.begin(), known.end(), [&] (auto& f) { return f.path == path && f.format == format->getName() && f.changed == changed; });
                all.push_back (it != known.end() ? *it : look (format->getName(), path, changed));
            }
    }
    if (threadShouldExit()) return;
    const juce::ScopedLock l (lock);
    result = std::move (all);
    looking.clear();
    isDone = true;
    triggerAsyncUpdate();
}

PluginList::File PluginList::look (const juce::String& format, const juce::String& path, juce::int64 changed)
{
    {
        const juce::ScopedLock l (lock);
        looking = juce::File (path).getFileNameWithoutExtension();
    }
    triggerAsyncUpdate();

    ++looks;
    File f { format, path, changed, {} };
    const auto request = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("easykeys-scan", ".txt", false), answer = request.withFileExtension ("xml");
    const juce::ScopeGuard tidy { [&] { for (auto* e : { "txt", "xml", "part" }) request.withFileExtension (e).deleteFile(); } };
    if (! request.replaceWithText (format + "\n" + path + "\n")) return f;
    juce::ChildProcess program;
    SystemUse::processStarted();
    if (! program.start (juce::StringArray { PluginWorker::program().getFullPathName(), "--plugin-scan=" + request.getFullPathName() }, 0)) return f;
    const auto from = juce::Time::getMillisecondCounter();
    while (program.isRunning() && ! threadShouldExit() && juce::Time::getMillisecondCounter() - from < (juce::uint32) patience * 1000) wait (20);
    if (program.isRunning()) { program.kill(); program.waitForProcessToFinish (2000); }

    if (const auto xml = juce::parseXMLIfTagMatches (answer, "Found"))
        for (auto* p : xml->getChildIterator())
            if (juce::PluginDescription d; d.loadFromXml (*p)) f.plugins.push_back (d);
    return f;
}

void PluginList::handleAsyncUpdate()
{
    auto ended = false;
    {
        const juce::ScopedLock l (lock);
        if (isDone) { found = std::move (result); result.clear(); ended = true; isDone = false; }
    }
    if (ended)
    {
        busy = false;
        save();
        if (std::exchange (isWantedAgain, false)) scan (std::exchange (wantsFaulty, false));
    }
    sendChangeMessage();
}

} // namespace ek
