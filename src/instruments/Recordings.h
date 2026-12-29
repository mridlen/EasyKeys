#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

namespace ek
{

/** A few seconds of sound to make grains of: one side, sixteen bits. Those that come with EasyKeys are worked out by it
    when they are first wanted, and shared by all that use the same one. */
struct Recording
{
    std::vector<juce::int16> samples; // with four more at the end, so that reading between them needs no thought
    double rate = 44100.0;
    float strength = 1.0f;            // that makes one as loud as another
    int size() const noexcept { return (int) samples.size() - 4; }
    float at (double place) const noexcept
    {
        const auto i = (int) place;
        const auto f = (float) (place - i);
        const auto* s = samples.data() + i;
        const auto a = (float) s[0], b = (float) s[1], c = (float) s[2], d = (float) s[3]; // between b and c
        const auto c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * f + c2) * f + c1) * f + b;
    }

    /** Those that come with it; all that have a pitch are at C4, the key 60. */
    static const juce::StringArray& names();
    static std::shared_ptr<const Recording> made (int which);
    /** And short ones, for the tracker's sampler. */
    static const juce::StringArray& shortNames();
    static std::shared_ptr<const Recording> madeShort (int which);
    /** One of the player's own, a copy among their recordings, up to a minute of it. Null if it isn't there. Message thread. */
    static std::shared_ptr<const Recording> own (const juce::String& file);
    /** The same file just as it is, both sides together. Empty if it isn't there. Message thread. */
    static std::vector<float> ownAsItIs (const juce::String& file, double& sampleRate);
};

/** An instrument that can be given a recording by the player. */
struct TakesRecording
{
    virtual ~TakesRecording() = default;
    virtual void setOwn (const juce::String& file) = 0; // as SampleStore::import() named it, or none. Message thread
    virtual juce::String own() const = 0;
    virtual juce::String asksFor() const { return "Choose a recording to make grains of"; }
};

} // namespace ek
