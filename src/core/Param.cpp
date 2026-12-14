#include "Param.h"

namespace ek
{

Param::Param (Spec s)
    : AudioProcessorParameterWithID (juce::ParameterID { s.id, 1 }, s.name),
      spec (std::move (s)),
      value (spec.defaultValue)
{
    jassert (spec.toNatural != nullptr && spec.toText != nullptr);
}

float Param::getValueForText (const juce::String& text) const
{
    // Every mapping here is monotonic, so invert it by bisection.
    const auto target = text.getFloatValue();
    float lo = 0.0f, hi = 1.0f;
    for (int i = 0; i < 24; ++i)
    {
        const auto mid = 0.5f * (lo + hi);
        (spec.toNatural (mid) < target ? lo : hi) = mid;
    }
    return 0.5f * (lo + hi);
}

int Param::getNumSteps() const
{
    return isDiscrete() ? spec.steps : AudioProcessorParameter::getNumSteps();
}

static juce::String withUnit (float v, const juce::String& unit, int decimals)
{
    if (unit == "Hz" && v >= 1000.0f) return juce::String (v / 1000.0f, 1) + " kHz";
    if (unit == "ms" && v >= 1000.0f) return juce::String (v / 1000.0f, 2) + " s";
    const auto number = decimals == 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, decimals);
    return unit == "%" ? number + "%" : number + " " + unit;
}

Param::Spec Param::linear (juce::String id, juce::String name, float min, float max, float def,
                           juce::String unit, int decimals)
{
    auto toNatural = [=] (float n) { return min + n * (max - min); };
    return { id, name, (def - min) / (max - min), Kind::continuous, 0, min < 0.0f && max > 0.0f, toNatural,
             [=] (float n)
             {
                 const auto v = toNatural (n);
                 return (min < 0.0f && v > 0.05f ? "+" : "") + withUnit (v, unit, decimals);
             } };
}

Param::Spec Param::logarithmic (juce::String id, juce::String name, float min, float max, float def,
                                juce::String unit)
{
    auto toNatural = [=] (float n) { return min * std::pow (max / min, n); };
    return { id, name, std::log (def / min) / std::log (max / min), Kind::continuous, 0, false, toNatural,
             [=] (float n)
             {
                 const auto v = toNatural (n);
                 return withUnit (v, unit, v < 10.0f ? 2 : 0);
             } };
}

Param::Spec Param::percent (juce::String id, juce::String name, float def)
{
    return { id, name, def, Kind::continuous, 0, false, [] (float n) { return n; },
             [] (float n) { return juce::String (juce::roundToInt (n * 100.0f)) + "%"; } };
}

Param::Spec Param::choice (juce::String id, juce::String name, juce::StringArray texts, int def)
{
    Spec s;
    s.id = std::move (id); s.name = std::move (name);
    s.kind = Kind::choice;
    s.steps = texts.size();
    const auto last = (float) (texts.size() - 1);
    s.defaultValue = (float) def / last;
    s.toNatural = [last] (float n) { return std::round (n * last); };
    s.toText = [texts, last] (float n) { return texts[(int) std::round (n * last)]; };
    return s;
}

Param::Spec Param::toggle (juce::String id, juce::String name, bool def)
{
    return { id, name, def ? 1.0f : 0.0f, Kind::toggle, 2, false, [] (float n) { return n; },
             [] (float n) { return juce::String (n >= 0.5f ? "On" : "Off"); } };
}

Param::Spec Param::fader (juce::String id, juce::String name)
{
    // Linear in decibels near the top, and reaches silence at the bottom
    auto gain = [] (float n) { return n <= 0.0f ? 0.0f : 2.0f * n * n * n; };
    return { id, name, std::cbrt (0.5f), Kind::continuous, 0, false, gain,
             [gain] (float n)
             {
                 const auto db = juce::Decibels::gainToDecibels (gain (n), -80.0f);
                 return db <= -80.0f ? juce::String ("Silent") : (db > 0.05f ? "+" : "") + juce::String (db, 1) + " dB";
             } };
}

Param::Spec Param::balance (juce::String id, juce::String name)
{
    return { id, name, 0.5f, Kind::continuous, 0, true, [] (float n) { return n * 2.0f - 1.0f; },
             [] (float n)
             {
                 const auto v = juce::roundToInt ((n * 2.0f - 1.0f) * 100.0f);
                 return v == 0 ? juce::String ("Centre") : juce::String (std::abs (v)) + (v < 0 ? " L" : " R");
             } };
}

} // namespace ek
