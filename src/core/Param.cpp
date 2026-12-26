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

//==============================================================================
int Param::codeOf (const juce::MidiMessage& m, float& value)
{
    if (m.isController())
    {
        // Not what belongs to messages of several parts. The sustain pedal is, for buttons and switches only:
        // see isSustainPedal().
        const auto c = m.getControllerNumber();
        if (c >= 120 || (c >= 98 && c <= 101)) return -1;
        value = (float) m.getControllerValue() / 127.0f;
        return codeOf (m.getChannel(), c);
    }
    if (m.isSysEx() && m.getSysExDataSize() == 6)
    {
        const auto* d = m.getSysExData();
        if (d[0] != 0x7f || d[2] != 4 || d[3] != 1) return -1;
        value = (float) ((d[5] & 127) * 128 + (d[4] & 127)) / 16383.0f;
        if (d[4] == 0) value = (float) (d[5] & 127) / 127.0f; // most send only the coarse half
        return codeOf (1, masterVolume);
    }
    return -1;
}

int Param::pressOf (const juce::MidiMessage& m, float& value)
{
    if (m.isNoteOnOrOff())
    {
        value = m.isNoteOn() ? 1.0f : 0.0f;
        return codeOf (m.getChannel() + noteChannels, m.getNoteNumber());
    }
    if (! m.isProgramChange()) return -1;
    value = 1.0f;
    return codeOf (m.getChannel() + programChannels, m.getProgramChangeNumber());
}

juce::String Param::nameOfController (int code)
{
    const auto c = code % 256;
    if (isPress (code))
    {
        const auto ch = code / 256 - (isNote (code) ? noteChannels : programChannels);
        return (isNote (code) ? "Note " + juce::MidiMessage::getMidiNoteName (c, true, true, 4) : "Program " + juce::String (c + 1))
               + (ch == 1 ? juce::String() : " (channel " + juce::String (ch) + ")");
    }
    const auto channel = code / 256;
    if (c == masterVolume) return "Master volume";
    const juce::String number = "CC " + juce::String (c), where = channel == 1 ? juce::String() : ", channel " + juce::String (channel);
    const auto* name = c == 1 ? "Mod wheel" : c == 7 ? "Volume" : c == 10 ? "Pan" : c == 11 ? "Expression" : nullptr;
    return name != nullptr ? name + (" (" + number + where + ")") : where.isEmpty() ? number : number + " (" + where.substring (2) + ")";
}

void Param::learn (int code)
{
    learned = {};
    learned.code = code;
    if (changes != nullptr) changes->fetch_add (1, std::memory_order_release); // it is saved, too
    sendValueChangedMessageToListeners (get()); // so that it is drawn
}

void Param::follow (float v)
{
    auto& l = learned;
    const auto before = l.at;
    l.at = v;
    const auto last = (float) juce::jmax (1, spec.steps - 1);
    if (spec.kind == Kind::toggle)
    {
        if (l.isLatching)
        {
            if (const auto to = (float) juce::roundToInt (v * last) / last; to != get()) set (to);
        }
        else if (v >= 0.5f && before < 0.5f)
            set ((float) ((juce::roundToInt (get() * last) + 1) % ((int) last + 1)) / last);
        return;
    }

    // Something else may have moved it since: another sound, another layout or the mouse. Then it
    // stays where it is until the controller gets there, because a jump would be heard.
    const auto now = get();
    if (std::abs (now - l.given) > 1.0e-4f) l.isCaught = false;
    if (! l.isCaught)
    {
        const auto near = spec.steps > 1 ? juce::jmax (0.02f, 0.5f / last) : 0.02f;
        l.isCaught = std::abs (v - now) <= near || (before >= 0.0f && (before - now) * (v - now) <= 0.0f);
    }
    if (! l.isCaught) return sendValueChangedMessageToListeners (now); // to draw where the controller is
    const auto to = spec.steps > 1 ? (float) juce::roundToInt (v * last) / last : v;
    if (to != now) set (to);
    l.given = get();
}

void Param::saveLearned (juce::XmlElement& xml, const juce::String& attribute) const
{
    if (learned.code >= 0) xml.setAttribute (attribute, learned.code + (learned.isLatching ? 65536 : 0));
}

void Param::loadLearned (const juce::XmlElement& xml, const juce::String& attribute)
{
    const auto n = xml.getIntAttribute (attribute, -1), code = n % 65536;
    const auto isGood = n >= 0 && ((code / 256 >= 1 && code / 256 <= 16 && code % 256 <= masterVolume) || (isPress (code) && code % 256 < 128));
    if (isGood) { learn (code); learned.isLatching = n >= 65536; }
    else        forget();
}

} // namespace ek
