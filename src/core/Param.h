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
    void setValue (float v) override                        { value.store (v, std::memory_order_relaxed); }
    float getDefaultValue() const override                  { return spec.defaultValue; }
    juce::String getText (float v, int) const override      { return spec.toText (v); }
    float getValueForText (const juce::String&) const override;
    int getNumSteps() const override;
    bool isDiscrete() const override                        { return spec.kind != Kind::continuous; }
    bool isBoolean() const override                         { return spec.kind == Kind::toggle && spec.steps == 2; }

private:
    std::atomic<float> value;
};

} // namespace ek
