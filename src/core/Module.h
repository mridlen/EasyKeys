#pragma once

#include "Param.h"
#include "Silence.h"

namespace ek
{

/** What a module's front panel contains, described as data.

    Built-in instruments and effects never draw their own GUI. They describe pages of
    sections and controls, and one renderer (ui/ModulePanel) draws them all, so every
    built-in looks and behaves the same way. */
struct Control
{
    juce::String param, label; // how it is drawn follows from the parameter's Kind
    juce::StringArray brief {}; // shorter names for the choices, in a menu that shows the whole ones when it opens
    juce::String onlyWhen {};   // dimmed unless this other choice...
    int is = 0;                 // ...is this one
    bool isNot = false;         // or the other way round: dimmed while it is
};

struct Graph
{
    enum class Type { none, curve, envelope, picture, drawbars, arpeggio, sequence, matrix, words, drawing, list, faders, bands, inside }; // arpeggio, sequence: the arpeggiator's and the sequencer's own grids. bands: the parametric EQ's. inside: the advanced delay's effects

    Type type = Type::none;

    // curve: y (0..1, bottom to top) for x (0..1). Dragging moves dragX / dragY.
    std::function<float (float)> curve;
    juce::String dragX, dragY;
    bool bipolar = false; // fill from the centre line rather than from the bottom
    bool springsBack = false; // what is dragged goes back to its default when let go, like a ribbon

    // picture: whatever it draws. Dragging works as for a curve.
    std::function<void (juce::Graphics&, juce::Rectangle<float>)> picture;

    // envelope: attack, decay, sustain, release parameter ids
    juce::StringArray adsr;

    // drawbars: a parameter for each, pulled down for more
    juce::StringArray bars;
    std::vector<juce::uint32> barColours;
    // picture: these can be dragged from left to right, each along the whole width, such as the ends of a loop
    juce::StringArray markers;
    // list: one of many, which may change while it is shown
    std::function<juce::StringArray()> items;
    std::function<int()> chosen;
    std::function<void (int)> choose;
    // drawing: the bars again, upright and side by side, that are drawn across, as a wave is
    // faders: the same as sliders, each with its name from columnNames

    // matrix: a percentage in each cell, row by row; dragging one sets it, tapping switches it on or off
    juce::StringArray cells, rowNames, columnNames; // the last column is set apart, unless heardColumn is off
    bool heardColumn = true;    // the last column is what is heard, and the diagonal is each row on itself
    float rowNameWidth = 24.0f; // room for the names of the rows

    // words: a box to type in
    std::function<juce::String()> words;
    std::function<void (const juce::String&)> setWords;

    juce::StringArray watched; // parameters that trigger a redraw
    bool live = false;         // redrawn all the time, for showing what is being heard
};

/** A place in a section whose controls line up in columns. */
struct Cell
{
    std::vector<Control> controls {}; // one, or two on top of each other
    juce::String text {};             // the number of a line; the name of a graph, above it
    Graph graph {};
    int span = 1;                     // how many columns it takes
};

struct Section
{
    juce::String title;
    float width = 1.0f;                       // relative to the others in its row
    std::vector<std::vector<Control>> lines;  // rows of controls, top to bottom
    Graph graph {};

    // Instead of lines and a graph: rows of cells under each other, for panels with a lot on them
    std::vector<float> columns {}; // how wide each is, in pixels when the section is at its smallest
    std::vector<std::vector<Cell>> grid {};
    bool ruled = false;            // with a line between the rows
    Control corner {};             // a switch beside the title
};

struct Page
{
    juce::String title;
    std::vector<std::vector<Section>> rows;
};

struct ModuleInfo
{
    juce::String id, name, tagline;
    juce::uint32 accent = 0xffffffff;
    bool isInstrument = false;
    juce::String brief {}; // for where the name doesn't fit
};

/** Base of every built-in instrument and effect.

    It is a juce::AudioProcessor so that a third-party plugin (which JUCE also presents as
    an AudioProcessor) can take the same place in a chain. */
class Module : public juce::AudioProcessor
{
public:
    explicit Module (ModuleInfo);

    const ModuleInfo info;

    virtual std::vector<Page> panel() = 0;

    /** Something the player should know, such as that it can't play yet. Usually empty. */
    virtual juce::String status() const { return {}; }

    /** What would put that right, where one press can do it. */
    enum class Remedy { none, addVoice, inputsLive, getSamples, restartPlugin, findPlugin, chooseImpulse, chooseRecording, chooseCapture, chooseCaptureOrImpulse, chooseSoundFont };
    virtual Remedy remedy() const { return Remedy::none; }

    /** Whether it makes sound, or is about to, without a key being held. Audio thread. */
    virtual bool isBusy() const noexcept { return false; }

    /** Keys that are sounds of their own, such as a drum kit's: the main ones, in the order that a grid shows them from the
        bottom up, and what each is called. Empty for an instrument that plays notes. */
    virtual std::vector<int> drumKeys() const { return {}; }
    virtual juce::String keyName (int /*key*/) const { return {}; }

    /** The chain has chosen it to play. What is too big to keep ready in every part of every layout is made
        here rather than when it is prepared. Message thread. */
    virtual void chosen() {}

    /** Whose work is being played, for the panel. CREDITS.md has the details. */
    virtual juce::String madeBy() const { return {}; }

    Param& param (const juce::String& id) const;
    Param* findParam (const juce::String& id) const;
    const std::vector<Param*>& params() const noexcept { return paramList; }

    /** Puts everything back to its default and then sets these, in the units on the panel.
        Percentages go from 0 to 1 and choices count from 0. Message thread. */
    using Settings = std::vector<std::pair<const char*, float>>;
    void apply (const Settings&);
    /** Where a parameter is, from 0 to 1, for a value in the units on the panel. */
    static float positionOf (const Param&, float natural);

    /** Settings that come with it, offered by its Presets button beside the player's own. */
    struct FactoryPreset { juce::String name; Settings settings; juce::String group {}; }; // a group is a part of the menu
    virtual std::vector<FactoryPreset> factoryPresets() const { return {}; }
    virtual void applyPreset (const FactoryPreset& p) { apply (p.settings); }

    /** Switching is crossfaded on the audio thread, so it never clicks. */
    std::atomic<bool> enabled { true };

    /** An effect that a ready-made sound brought with it, such as a guitar's amplifier: it goes again with the
        next ready-made sound. Message thread. */
    bool cameWithSound = false;

    /** What switches it on and off from the player's keyboard or a pedal: only what it learned, as the
        switch itself is the one above. Each press switches; one learned as "on while down" holds it on. */
    Param onOff { Param::toggle ("onOff", "Switch on or off", false) };

    /** The song's tempo, and where it is in beats (below 0 without a song), for effects that keep
        time. Set by the chain before each block; panels read the tempo too. */
    struct Clock
    {
        std::atomic<double> tempo { 120.0 }, beat { -1.0 };
        std::atomic<int> beatsInBar { 4 };
        template <typename Feed> void set (const Feed& f) noexcept
        {
            tempo.store (f.tempo, std::memory_order_relaxed);
            beat.store (f.beatForWaves(), std::memory_order_relaxed);
            beatsInBar.store (f.beatsInBar, std::memory_order_relaxed);
        }
        void set (const Clock& c) noexcept // for effects inside another
        {
            tempo.store (c.tempo.load (std::memory_order_relaxed), std::memory_order_relaxed);
            beat.store (c.beat.load (std::memory_order_relaxed), std::memory_order_relaxed);
            beatsInBar.store (c.beatsInBar.load (std::memory_order_relaxed), std::memory_order_relaxed);
        }
    };
    Clock clock;

    /** Goes up whenever a setting changes, so that a sound that is asleep can tell. */
    juce::uint32 changeCount() const noexcept { return changes.load (std::memory_order_acquire); }

    /** Runs the module, applying the enabled switch. Audio thread. */
    void process (juce::AudioBuffer<float>&, juce::MidiBuffer&);
    void prepare (double sampleRate, int maxBlock);

    std::unique_ptr<juce::XmlElement> saveState() const;
    /** What the player's keyboard controls is replaced too, or with the second argument only if something
        is said about that, as for a sound that is chosen for a part that has been set up already. */
    void loadState (const juce::XmlElement&, bool keepsLearned = false);
    void forgetLearned()
    {
        for (auto* p : paramList) p->forget();
        for (auto* p : extraParams()) p->forget();
        for (auto* m : inner()) m->forgetLearned();
        onOff.forget();
    }

    /** Settings that come and go, such as those of a plugin. They are saved by whoever has them. Message thread. */
    virtual std::vector<Param*> extraParams() const { return {}; }

    /** Effects that are inside this one, as pedals are on a pedalboard. They have settings and switches of their own,
        which can follow controllers like any other, and are saved by whoever has them. Message thread. */
    virtual std::vector<Module*> inner() const { return {}; }

    /** As shown to the player: a plugin goes by its own name. */
    virtual juce::String displayName() const { return info.name; }

    // juce::AudioProcessor
    const juce::String getName() const override             { return info.name; }
    bool acceptsMidi() const override                       { return info.isInstrument; }
    bool producesMidi() const override                      { return false; }
    double getTailLengthSeconds() const override            { return 0.0; }
    bool hasEditor() const override                         { return false; }
    juce::AudioProcessorEditor* createEditor() override     { return nullptr; }
    int getNumPrograms() override                           { return 1; }
    int getCurrentProgram() override                        { return 0; }
    void setCurrentProgram (int) override                   {}
    const juce::String getProgramName (int) override        { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void releaseResources() override                        {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

protected:
    Param& add (Param::Spec);

    // For settings that are kept elsewhere
    void follow (Param& p) { p.changes = &changes; }
    void touched() { ++changes; }

    /** State that is not a parameter, such as a modulation matrix. */
    virtual void saveExtra (juce::XmlElement&) const {}
    virtual void loadExtra (const juce::XmlElement&) {}
    /** All settings are about to be replaced, and have been; loadExtra comes between, for a saved state. Message thread. */
    virtual void replacing() {}
    virtual void replaced() {}

private:
    std::atomic<juce::uint32> changes { 0 };
    std::vector<Param*> paramList;
    std::unordered_map<juce::String, Param*> paramMap;

    juce::AudioBuffer<float> dry;
    juce::SmoothedValue<float> wet { 1.0f };
};

} // namespace ek
