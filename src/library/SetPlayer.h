#pragma once

#include "SetLists.h"
#include "SongLibrary.h"

namespace ek
{

/** Plays the songs of a set list in order. One step goes to the next layout, and after the
    last one to the next song, so that a single button or pedal runs the whole gig.

    The next song is made ready while this one plays, and the one just left is kept, while
    they fit, so that switching either way is immediate and the old song rings out. Changes to
    a song are kept for the rest of the set, and only written to its file when the player says
    so. Message thread. Let go of it before the song. */
class SetPlayer final
{
public:
    SetPlayer (Song&, SongLibrary&);
    ~SetPlayer();

    bool isRunning() const noexcept { return running; }
    const SetList& list() const noexcept { return set; }
    int position() const noexcept { return at; } // of the song playing
    bool isAtEnd() const; // the last layout of the last song

    /** Opens the song at that position, at its first layout, and returns why it couldn't. The
        song playing now is not asked about: that is for the caller to do first. */
    juce::String start (SetList, int position = 0);

    /** Opens another song of the set, at its first layout or its last. Returns why it couldn't. */
    juce::String jump (int position, bool atLastLayout = false);

    enum class Step { none, layout, song };
    /** One layout on or back, and past either end of the song, into the one beside it in the
        set. Songs that can't be read are passed over, which `problem` then tells. Out of a set it
        only steps through the layouts. */
    Step step (int direction, juce::String& problem);

    /** Makes some more of the next song ready. Call it often. */
    void work();
    bool isReady (int position) const; // switching to it would be immediate

    /** Songs changed during the set, in set order, the one playing included if it has been. */
    juce::StringArray editedSongs() const;
    juce::Result saveEdits(); // writes all of them to their files
    void stop(); // the set ends, and the changes to other songs than this one are forgotten
    void update (SetList); // it was changed in its window
    void renamed (const juce::String& from, const juce::String& to) { if (running && set.name == from) set.name = to; }

    /** The song playing as it is in its file, to tell whether it has been changed. */
    juce::String cleanState() const;

    std::unique_ptr<juce::XmlElement> saveState() const; // for the session; null when not running
    void restoreState (const juce::XmlElement&); // after the song playing has been restored

    /** How many sounds may be in memory at once, the songs readied included: 0 for as many as one
        song may have. Tests lower it. */
    int budget = 0;

private:
    struct Kept { std::unique_ptr<Song::Spare> spare; int position = -1; };

    std::unique_ptr<juce::XmlElement> readSong (const juce::String& name) const; // with its changes
    juce::String cleanState (const juce::String& name) const;
    void remember(); // the changes to the song playing
    void dropAll();
    int sounds() const; // ready and playing
    bool isReadable (int position) const;
    bool isBeside (int position) const; // of the song playing, in the set

    Song& song;
    SongLibrary& songs;
    SetList set;
    int at = -1;
    bool running = false;
    std::map<juce::String, juce::String> edited; // by song name: how it was left
    std::map<juce::String, juce::String> clean; // as each was when read from its file, which may be worded differently
    Kept next, previous;
    int unreadable = -1; // the next one, so that it isn't read again on every call
};

} // namespace ek
