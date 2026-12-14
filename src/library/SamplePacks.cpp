#include "SamplePacks.h"
#include "Resources.h"
#include "../instruments/Samples.h"
#include <juce_cryptography/juce_cryptography.h>

namespace ek
{

const std::vector<SamplePack>& SamplePack::all()
{
    static const auto packs = []
    {
        std::vector<SamplePack> v;
        for (const auto& line : juce::StringArray::fromLines (juce::String::fromUTF8 (Resources::samplepacks_txt, Resources::samplepacks_txtSize)))
        {
            const auto f = juce::StringArray::fromTokens (line, "|", {});
            if (line.startsWith ("#") || f.size() != 5) continue;
            v.push_back ({ f[0], f[1], f[3], f[4], f[2].getLargeIntValue() });
        }
        return v;
    }();
    return packs;
}

/** Some hold one instrument, and others a folder for each. */
static bool isComplete (const juce::File& folder)
{
    return folder.getChildFile ("bank.xml").existsAsFile() || folder.getChildFile ("CREDITS.txt").existsAsFile();
}

bool SamplePack::isInstalled() const
{
    for (const auto& place : SampleStore::folders()) if (isComplete (place.getChildFile (id))) return true;
    return false;
}

bool SamplePack::canBeRemoved() const { return isComplete (SampleStore::downloadFolder().getChildFile (id)); }

juce::Result SamplePack::remove() const
{
    if (! canBeRemoved()) return juce::Result::fail ("It isn't there");
    if (juce::SharedResourcePointer<SampleStore>()->isUsing (id)) return juce::Result::fail ("It has been played. Restart EasyKeys to remove it");
    return SampleStore::downloadFolder().getChildFile (id).deleteRecursively() ? juce::Result::ok() : juce::Result::fail ("Some of its files could not be removed");
}

//==============================================================================
SampleDownloads::SampleDownloads (juce::String a) : Thread ("Sample download"), address (std::move (a)) {}

SampleDownloads::~SampleDownloads()
{
    signalThreadShouldExit();
    notify();
    stopThread (10000);
}

void SampleDownloads::start (const SamplePack& p)
{
    {
        const juce::ScopedLock l (lock);
        if (std::find (queue.begin(), queue.end(), &p) != queue.end()) return;
        queue.push_back (&p);
        statuses[p.id] = { State::waiting, 0.0f, {} };
    }
    if (! isThreadRunning()) startThread (Priority::low);
    notify();
}

void SampleDownloads::cancel (const SamplePack& p)
{
    const juce::ScopedLock l (lock);
    queue.erase (std::remove (queue.begin(), queue.end(), &p), queue.end());
    statuses[p.id] = {};
}

SampleDownloads::Status SampleDownloads::statusOf (const SamplePack& p) const
{
    const juce::ScopedLock l (lock);
    const auto it = statuses.find (p.id);
    return it != statuses.end() ? it->second : Status();
}

bool SampleDownloads::isBusy() const
{
    const juce::ScopedLock l (lock);
    return ! queue.empty();
}

bool SampleDownloads::isCancelled (const SamplePack& p) const
{
    const juce::ScopedLock l (lock);
    return threadShouldExit() || queue.empty() || queue.front() != &p;
}

void SampleDownloads::show (const SamplePack& p, State s, float done, juce::String problem)
{
    const juce::ScopedLock l (lock);
    if (! queue.empty() && queue.front() == &p) statuses[p.id] = { s, done, std::move (problem) };
}

void SampleDownloads::run()
{
    while (! threadShouldExit())
    {
        const SamplePack* p = nullptr;
        {
            const juce::ScopedLock l (lock);
            if (! queue.empty()) p = queue.front();
        }
        if (p == nullptr) { wait (500); continue; }

        const auto problem = p->isInstalled() ? juce::String() : fetch (*p);
        if (isCancelled (*p)) continue;
        show (*p, problem.isEmpty() ? State::idle : State::failed, 0.0f, problem);
        {
            const juce::ScopedLock l (lock);
            if (! queue.empty() && queue.front() == p) queue.erase (queue.begin());
        }
        if (problem.isEmpty()) triggerAsyncUpdate();
    }
}

juce::String SampleDownloads::fetch (const SamplePack& p)
{
    const auto folder = SampleStore::downloadFolder();
    const auto work = folder.getChildFile (".download-" + p.id); // may be left from a time when the power went
    const juce::ScopeGuard tidy { [&] { work.deleteRecursively(); } };
    work.deleteRecursively();
    if (! work.createDirectory()) return "Can't write to " + folder.getFullPathName();
    if (const auto space = folder.getBytesFreeOnVolume(); space > 0 && space < p.bytes * 5 / 2) return "There isn't enough space on the disk";

    // curl comes with Windows, macOS and nearly every Linux, and knows about certificates and proxies
    show (p, State::downloading);
    const auto zip = work.getChildFile ("pack.zip");
    juce::ChildProcess curl;
    if (! curl.start (juce::StringArray { "curl", "-fLsS", "--proto", address.startsWith ("file:") ? "=file" : "=https", "--connect-timeout", "20", "--speed-limit", "500", "--speed-time", "30",
                                          "--max-filesize", juce::String (p.bytes), "-o", zip.getFullPathName(), address + "easykeys-" + p.id + "-1.zip" }))
        return "The program \"curl\" is needed to download";
    while (curl.isRunning())
    {
        if (isCancelled (p)) { curl.kill(); curl.waitForProcessToFinish (2000); return "Cancelled"; }
        show (p, State::downloading, juce::jlimit (0.0f, 1.0f, (float) ((double) zip.getSize() / (double) p.bytes)));
        wait (60);
    }
    switch (const auto code = (int) curl.getExitCode())
    {
        case 0:           break;
        case 5: case 6: case 7: return "No connection. Is this computer online?";
        case 22: case 37: return "The download can't be found";
        case 23:          return "It couldn't be saved. Is the disk full?";
        case 28: case 18: case 56: return "The connection was lost. Please try again";
        case 127: case 255: return "The program \"curl\" is needed to download";
        default:          return "The download failed (" + juce::String (code) + "). Please try again";
    }

    show (p, State::checking);
    if (zip.getSize() != p.bytes || juce::SHA256 (zip).toHexString() != p.checksum) return "The download was damaged. Please try again";
    {
        juce::ZipFile files (zip);
        for (int i = 0; i < files.getNumEntries(); ++i)
        {
            if (isCancelled (p)) return "Cancelled";
            if (files.uncompressEntry (i, work).failed()) return "It couldn't be unpacked. Is the disk full?";
            show (p, State::checking, (float) (i + 1) / (float) files.getNumEntries());
        }
    }
    const auto made = work.getChildFile (p.id), place = folder.getChildFile (p.id);
    if (! isComplete (made)) return "The download was damaged. Please try again";
    if (isCancelled (p)) return "Cancelled";
    if (place.exists() && ! isComplete (place)) place.deleteRecursively(); // what an earlier version may have left
    return made.moveFileTo (place) ? juce::String() : "It couldn't be moved into place";
}

} // namespace ek
