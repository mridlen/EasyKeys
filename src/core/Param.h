#pragma once

#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>

namespace ek
{

/** One automatable value of a module. Stored normalised (0..1) in an atomic, so the UI
    can write it and the audio thread can read it without locking. */
class Param : public juce::AudioProcessorParameterWithID
{
public:
    enum class Kind { continuous, choice, toggle };

    struct Spec
    {
        juce::String id, name;
        float defaultValue = 0.0f; // normalised
        Kind kind = Kind::continuous;
        int steps = 0;        // number of positions for choice/toggle
        bool bipolar = false; // knob arc is drawn from the centre
        std::function<float (float)> toNatural;      // normalised -> engine/display units
        std::function<juce::String (float)> toText;  // normalised -> text

        // For a choice of very many: where each group begins, and a few words about each. The menu is then in parts.
        struct Group { juce::String name; int first; };
        std::vector<Group> groups {};
        juce::StringArray about {};
        // For a knob that does something else with each choice of another: what it is called now, and what that depends on
        std::function<juce::String()> calledNow {};
        std::vector<Param*> callers {};
    };

    explicit Param (Spec);

    // Ready-made kinds used by the native effects
    static Spec linear (juce::String id, juce::String name, float min, float max, float def,
                        juce::String unit, int decimals = 0);
    static Spec logarithmic (juce::String id, juce::String name, float min, float max, float def,
                             juce::String unit);
    static Spec percent (juce::String id, juce::String name, float def);
    static Spec choice (juce::String id, juce::String name, juce::StringArray texts, int def);
    static Spec toggle (juce::String id, juce::String name, bool def);
    static Spec fader (juce::String id, juce::String name);   // silence to +6 dB
    static Spec balance (juce::String id, juce::String name); // -1 left to 1 right

    const Spec spec;

    float get() const noexcept         { return value.load (std::memory_order_relaxed); }
    float natural() const              { return spec.toNatural (get()); }
    bool isOn() const noexcept         { return get() >= 0.5f; }
    int choiceIndex() const noexcept   { return juce::roundToInt (get() * (float) (spec.steps - 1)); }
    juce::String text() const          { return spec.toText (get()); }

    /** Changes the value and tells listeners. Message thread only. */
    void set (float normalised)        { setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, normalised)); }
    void reset()                       { set (spec.defaultValue); }

    float getValue() const override                         { return get(); }
    void setValue (float v) override
    {
        value.store (v, std::memory_order_relaxed);
        if (changes != nullptr) changes->fetch_add (1, std::memory_order_release);
    }
    float getDefaultValue() const override                  { return spec.defaultValue; }
    juce::String getText (float v, int) const override      { return spec.toText (v); }
    float getValueForText (const juce::String&) const override;
    int getNumSteps() const override;
    bool isDiscrete() const override                        { return spec.kind != Kind::continuous; }
    bool isBoolean() const override                         { return spec.kind == Kind::toggle && spec.steps == 2; }

    /** What moves it on the player's keyboard. Message thread, like everything to do with it. */
    struct Learned
    {
        int code = -1;           // see codeOf(), -1 for nothing
        bool isLatching = false; // a button that says itself whether it is on, rather than one for each press
        float at = -1.0f;        // where the controller is, if that is known
        float given = -1.0f;     // what it was last set to by it
        bool isCaught = false;   // it has passed the value, and so can move it without a jump
    };
    Learned learned;

    static constexpr int masterVolume = 128; // not a controller, but some volume sliders send it
    static int codeOf (int channel, int controller) { return channel * 256 + controller; }
    static int codeOf (const juce::MidiMessage&, float& value); // -1 if it isn't from a slider, knob or button
    /** Some foot controllers send notes or program changes from their switches. Only a switch that says so learns
        them (see ParamControl::takesPresses), and what it learned no longer plays or picks a layout. */
    static int pressOf (const juce::MidiMessage&, float& value); // -1 if it is neither
    static bool isNote (int code) noexcept    { return code / 256 > noteChannels && code / 256 <= noteChannels + 16; }
    static bool isProgram (int code) noexcept { return code / 256 > programChannels && code / 256 <= programChannels + 16; }
    static bool isPress (int code) noexcept   { return isNote (code) || isProgram (code); }
    static constexpr int noteChannels = 32, programChannels = 64;
    static bool isSustainPedal (int code) noexcept { return code >= 0 && code % 256 == 64 && ! isPress (code); }
    static juce::String nameOfController (int code);

    void learn (int code);
    void forget() { if (learned.code >= 0) learn (-1); }
    void follow (float controller); // 0 to 1

    void saveLearned (juce::XmlElement&, const juce::String& attribute) const; // only if there is something
    void loadLearned (const juce::XmlElement&, const juce::String& attribute);

    std::atomic<juce::uint32>* changes = nullptr; // counted there, if anywhere. Set before it is used.

private:
    std::atomic<float> value;
};

} // namespace ek
