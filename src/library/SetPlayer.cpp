#include "SetPlayer.h"
#include "../core/SavedFormat.h"

namespace ek
{

SetPlayer::SetPlayer (Song& s, SongLibrary& l) : song (s), songs (l) {}

SetPlayer::~SetPlayer() { dropAll(); }

void SetPlayer::dropAll()
{
    next = {};
    previous = {};
    unreadable = -1;
}

bool SetPlayer::isAtEnd() const
{
    return running && at == set.songs.size() - 1 && &song.current() == song.layouts().back();
}

std::unique_ptr<juce::XmlElement> SetPlayer::readSong (const juce::String& name) const
{
    if (const auto it = edited.find (name); it != edited.end())
        if (auto xml = juce::parseXMLIfTagMatches (it->second, "Song")) return xml;
    return songs.read (name);
}

juce::String SetPlayer::cleanState (const juce::String& name) const
{
    if (const auto it = clean.find (name); it != clean.end()) return it->second;
    const auto file = songs.read (name);
    return file != nullptr ? file->toString() : juce::String();
}

juce::String SetPlayer::cleanState() const
{
    return running && juce::isPositiveAndBelow (at, set.songs.size()) ? cleanState (set.songs[at]) : juce::String();
}

bool SetPlayer::isBeside (int p) const
{
    if (p < 0 || p == at || ! juce::isPositiveAndBelow (p, set.songs.size())) return false;
    for (auto i = juce::jmin (p, at) + 1; i < juce::jmax (p, at); ++i)
        if (isReadable (i)) return false;
    return true; // or only with songs between that will be passed over
}

bool SetPlayer::isReadable (int p) const
{
    return juce::isPositiveAndBelow (p, set.songs.size()) && (edited.count (set.songs[p]) > 0 || songs.exists (set.songs[p]));
}

void SetPlayer::remember()
{
    if (! running || ! juce::isPositiveAndBelow (at, set.songs.size())) return;
    const auto& name = set.songs[at];
    const auto now = song.saveState()->toString();
    if (now == cleanState (name)) { edited.erase (name); return; }
    if (const auto it = edited.find (name); it != edited.end() && it->second == now) return;
    edited[name] = now;
    // A copy of it readied earlier, for its second time in the set, no longer is what it was
    for (auto* k : { &next, &previous })
        if (k->spare != nullptr && k->position != at && set.songs[k->position] == name) *k = {};
}

int SetPlayer::sounds() const
{
    auto n = song.maxSounds - song.room();
    for (auto* k : { &next, &previous })
        if (k->spare != nullptr) n += k->spare->sounds();
    return n;
}

//==============================================================================
juce::String SetPlayer::start (SetList s, int p)
{
    stop();
    set = std::move (s);
    if (set.songs.isEmpty()) return "\"" + set.name + "\" has no songs yet";
    running = true;
    at = -1;
    juce::String problem;
    for (int i = juce::jlimit (0, set.songs.size() - 1, p); i < set.songs.size(); ++i) // the first that opens
    {
        const auto why = jump (i);
        if (why.isEmpty()) return problem;
        if (problem.isEmpty()) problem = why;
    }
    running = false;
    return problem;
}

juce::String SetPlayer::jump (int p, bool atLastLayout)
{
    if (! running || ! juce::isPositiveAndBelow (p, set.songs.size())) return {};
    remember(); // first, as the song may be in the set again
    const auto name = set.songs[p];
    std::unique_ptr<Song::Spare> spare;
    for (auto* k : { &next, &previous })
        if (k->spare != nullptr && k->position == p) { spare = std::move (k->spare); *k = {}; }
    if (spare == nullptr)
    {
        const auto xml = readSong (name);
        if (xml == nullptr) return "\"" + name + "\" could not be found";
        if (saved::isNewer (*xml)) return saved::newerProblem (name);
        spare = song.spare (*xml);
    }

    const auto left = at;
    auto old = song.switchTo (std::move (spare), atLastLayout ? Song::maxLayouts : 0);
    if (old == nullptr) return "\"" + name + "\" could not be read";
    song.name = name; // the name it has in the library, which is the one it is saved under
    at = p;
    if (edited.count (name) == 0) clean[name] = song.saveState()->toString();
    unreadable = -1;

    // Only the songs on either side are kept, the one just left first
    for (auto* k : { &next, &previous })
        if (! isBeside (k->position) || (k == &next) != (k->position > at)) *k = {};
    if (isBeside (left))
    {
        auto& k = left > at ? next : previous;
        k.spare = std::move (old);
        k.position = left;
    }
    old = nullptr;
    const auto limit = budget > 0 ? budget : song.maxSounds;
    if (sounds() > limit) previous = {};
    if (sounds() > limit) next = {};
    return {};
}

SetPlayer::Step SetPlayer::step (int direction, juce::String& problem)
{
    const auto& all = song.layouts();
    const auto i = song.indexOf (song.current()) + direction;
    if (juce::isPositiveAndBelow (i, (int) all.size()))
    {
        song.select (*all[(size_t) i]);
        return Step::layout;
    }
    if (! running) return Step::none;
    for (auto p = at + direction; juce::isPositiveAndBelow (p, set.songs.size()); p += direction)
    {
        const auto why = jump (p, direction < 0);
        if (why.isEmpty()) return Step::song;
        problem = why + ", so it was passed over";
    }
    return Step::none;
}

void SetPlayer::work()
{
    if (! running) return;
    auto p = at + 1;
    while (p < set.songs.size() && ! isReadable (p)) ++p; // passed over when stepping, too
    if (! juce::isPositiveAndBelow (p, set.songs.size()) || p == unreadable) return;
    if (next.spare != nullptr && next.position != p) next = {};
    if (next.spare == nullptr)
    {
        const auto xml = isReadable (p) ? readSong (set.songs[p]) : nullptr;
        if (xml == nullptr) { unreadable = p; return; }
        auto spare = song.spare (*xml);
        const auto limit = budget > 0 ? budget : song.maxSounds;
        if (sounds() + spare->sounds() > limit) previous = {};
        if (sounds() + spare->sounds() > limit) { unreadable = p; return; } // it opens when it is stepped to
        next = { std::move (spare), p };
    }
    if (! next.spare->isReady()) song.build (*next.spare);
    if (next.spare->hasFailed()) { next = {}; unreadable = p; }
}

bool SetPlayer::isReady (int p) const
{
    for (auto* k : { &next, &previous })
        if (k->spare != nullptr && k->position == p) return k->spare->isReady();
    return false;
}

//==============================================================================
juce::StringArray SetPlayer::editedSongs() const
{
    auto changed = edited;
    if (running && juce::isPositiveAndBelow (at, set.songs.size()))
    {
        if (cleanState (set.songs[at]) != song.saveState()->toString()) changed[set.songs[at]] = {};
        else changed.erase (set.songs[at]);
    }
    juce::StringArray result;
    for (const auto& s : set.songs)
        if (changed.count (s) > 0) result.addIfNotAlreadyThere (s);
    for (const auto& [name, state] : changed) result.addIfNotAlreadyThere (name); // since taken out of the set
    return result;
}

juce::Result SetPlayer::saveEdits()
{
    if (running && juce::isPositiveAndBelow (at, set.songs.size()))
    {
        const auto& name = set.songs[at];
        if (const auto now = song.saveState()->toString(); now != cleanState (name))
        {
            if (const auto r = songs.save (name, song); r.failed()) return r;
            clean[name] = song.saveState()->toString();
        }
        edited.erase (name);
    }
    for (auto it = edited.begin(); it != edited.end();)
    {
        const auto xml = juce::parseXMLIfTagMatches (it->second, "Song");
        if (xml != nullptr)
            if (const auto r = songs.write (it->first, *xml); r.failed()) return r;
        clean[it->first] = it->second;
        it = edited.erase (it);
    }
    return juce::Result::ok();
}

void SetPlayer::stop()
{
    dropAll();
    edited.clear();
    clean.clear();
    running = false;
    at = -1;
    set = {};
}

void SetPlayer::update (SetList s)
{
    if (! running || s.name != set.name) return;
    const auto name = set.songs[at];
    auto best = -1;
    for (int i = 0; i < s.songs.size(); ++i) // where it is now, nearest to where it was
        if (s.songs[i] == name && (best < 0 || std::abs (i - at) < std::abs (best - at))) best = i;
    if (best < 0) { remember(); s.songs.insert (juce::jmin (at, s.songs.size()), name); best = juce::jmin (at, s.songs.size() - 1); }
    set = std::move (s);
    at = best;
    dropAll();
}

//==============================================================================
std::unique_ptr<juce::XmlElement> SetPlayer::saveState() const
{
    if (! running) return nullptr;
    auto xml = set.toXml();
    xml->setTagName ("PlayingSet");
    xml->setAttribute ("at", at);
    for (const auto& [name, state] : edited)
        if (juce::isPositiveAndBelow (at, set.songs.size()) && name == set.songs[at]) continue; // the song itself is saved with the session
        else if (auto e = juce::parseXMLIfTagMatches (state, "Song"))
        {
            auto* changed = xml->createNewChildElement ("Changed");
            changed->setAttribute ("name", name);
            changed->addChildElement (e.release());
        }
    return xml;
}

void SetPlayer::restoreState (const juce::XmlElement& xml)
{
    stop();
    auto s = SetList::fromXml (xml);
    const auto p = xml.getIntAttribute ("at", -1);
    if (! juce::isPositiveAndBelow (p, s.songs.size()) || s.songs[p] != song.name) return;
    for (auto* e : xml.getChildWithTagNameIterator ("Changed"))
        if (auto* state = e->getChildByName ("Song"))
            edited[e->getStringAttribute ("name")] = state->toString();
    set = std::move (s);
    at = p;
    running = true;
}

} // namespace ek
