#pragma once

#include "../core/Handover.h"
#include "../core/Module.h"
#include <map>
#include <mutex>

namespace ek
{

/** A pedal that can go on the board. Each is an effect with settings of its own, and a few knobs to show, as a pedal has. */
struct PedalType
{
    juce::String id, name, group;
    juce::String like;   // the kind of pedal that it takes after, for players who know them
    juce::String blurb;  // what it does, for players who don't
    juce::uint32 colour = 0xffffffff;
    std::unique_ptr<Module> (*make)() = nullptr;
    Module::Settings settings {};
    std::vector<Control> knobs {};
    bool rings = false;  // it has a tail, which goes on after it is switched off
    bool isForBass = false; // tried out with a bass
};

/** All there are, in the order they are offered: grouped, and the groups in the order they usually have on a board. */
const std::vector<PedalType>& pedalTypes();
const PedalType* pedalType (const juce::String& id); // null if there is none

/** Up to 14 pedals in a row, for a guitar, a bass or anything else, and scenes: which are on and how they are set, all
    changed with one press. */
class Pedalboard final : public Module, private juce::AudioProcessorParameter::Listener
{
public:
    static constexpr int maxPedals = 14, numScenes = 8;

    /** One on the board. Whoever shows it keeps it, so that it isn't gone while it is on the screen. */
    struct Pedal
    {
        const PedalType& type;
        std::unique_ptr<Module> module;

    private:
        friend class Pedalboard;
        explicit Pedal (const PedalType& t) : type (t), module (t.make()) {}
        // Audio thread: what goes into one that rings on, how long that has been quiet, and whether it sleeps
        juce::SmoothedValue<float> feed { 1.0f };
        int quietFor = 0;
        bool sleeps = false, wasRinging = false;
    };
    using PedalPtr = std::shared_ptr<Pedal>;

    Pedalboard();
    ~Pedalboard() override;

    // All of these on the message thread
    const std::vector<PedalPtr>& pedals() const noexcept { return row; }
    int indexOf (const Module&) const; // -1 if it isn't on the board
    PedalPtr addPedal (const juce::String& type, int position = maxPedals); // null if there is no room or no such pedal
    PedalPtr swapPedal (int position, const juce::String& type);
    PedalPtr copyPedal (int position);
    void removePedal (int position);
    void movePedal (int from, int to);
    void switchPedal (int position, bool on);

    /** Presses a scene's switch. One that is new starts as things are now. What is changed afterwards belongs to it. */
    void chooseScene (int scene);
    void stepScene (int by); // among those that are in use
    int scene() const noexcept { return sceneNow; }
    bool isSceneUsed (int scene) const;
    juce::String sceneName (int scene) const;
    void nameScene (int scene, const juce::String&);
    void clearScene (int scene); // not the one that is in use
    Param& sceneSwitch (int scene) const { return *sceneSwitches[(size_t) scene]; } // which learns
    Param& stepSwitch (int direction) const { return *(direction < 0 ? sceneBack : sceneOn); }
    bool takesPrograms() const { return programs->isOn(); }

    // Module
    std::vector<Page> panel() override;
    std::vector<FactoryPreset> factoryPresets() const override;
    void applyPreset (const FactoryPreset&) override;
    std::vector<Param*> extraParams() const override;
    std::vector<Module*> inner() const override;
    bool isBusy() const noexcept override;
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override;

    /** Another number after the row or a scene has changed, for whoever shows it. */
    int version() const noexcept { return versionNow; }

protected:
    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;
    void replacing() override;

private:
    /** The pedals as the audio thread sees them. It never changes; another is made instead. */
    struct Row { std::vector<PedalPtr> pedals; };

    struct Setting { bool on = true; std::vector<std::pair<Param*, float>> values {}; };
    struct Scene { bool used = false; juce::String name {}; std::map<const Pedal*, Setting> settings {}; };

    PedalPtr make (const PedalType&);
    void publish();
    void changed();
    static bool belongsToScenes (const Pedal&, const Param&);
    static Setting settingOf (const Pedal&);
    void keepScene();
    void clear();
    void rememberPresses();
    void run (Pedal&, juce::AudioBuffer<float>&, juce::MidiBuffer&);

    void parameterValueChanged (int, float) override;
    void parameterGestureChanged (int, bool) override {}

    std::vector<PedalPtr> row;
    std::array<Scene, numScenes> scenes;
    int sceneNow = 0, versionNow = 0;
    std::array<float, numScenes + 2> pressedAt {}; // where each switch was, to tell which has been pressed

    mutable Handover<Row> rows;
    std::mutex making; // the sound card may start on another thread while a pedal is made
    double rate = 0.0;
    int block = 0;

    Param *trails, *programs, *level;
    std::vector<std::unique_ptr<Param>> sceneSwitches;
    std::unique_ptr<Param> sceneBack, sceneOn;
    juce::AudioBuffer<float> tail;
    juce::SmoothedValue<float> duck { 1.0f }, loud { 1.0f };
};

} // namespace ek
