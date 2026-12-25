#pragma once

#include "EffectTools.h"
#include <juce_dsp/juce_dsp.h>

namespace ek::tools
{

/** The slight curve of good analog equipment, for the effects that colour a sound rather than distort it.

    It gives only what the curve adds, to be put on top of the sound. The sound itself never goes through the
    oversampling, so nothing happens to its highs or its timing, and any amount of it can be mixed in. */
class Tint
{
public:
    enum Kind { tube, transformer, console, exciter };

    /** What the curve adds to a sample. A push of 1 bends a full-scale sound clearly, and a usual one slightly. */
    static float added (Kind kind, float x, float push, float lean = 1.0f) { const auto o = offset (kind, lean); return curve (x, push, o, std::tanh (o)); }

    /** How far off the middle of its curve a tube works, as a multiple of the usual: more keeps it to the octaves when it is pushed hard. */
    float tubeLean = 1.0f;

    /** How much louder than the rest it hears the part of the sound that it is about. */
    static constexpr float emphasis (Kind kind) { return kind == transformer ? 2.8f : 1.0f; }
    /** The same push is about as subtle for each: lows are loud in a sound. */
    static constexpr float strength (Kind kind) { return kind == transformer ? 0.4f : 1.0f; }
    static constexpr float exciterFrom = 700.0f, exciterTo = 2500.0f; // it hears from the one up, and adds from the other up

    void prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate;
        oversampler.initProcessing ((size_t) maxBlock);
        extra.setSize (2, maxBlock);
        fade.prepare (sr, 1.0f, 0.01);
        reset();
    }

    void reset()
    {
        oversampler.reset();
        before.clear(); after.clear();
        for (auto& f : dc) { f.z = 0.0f; f.setCutoff (10.0f, sr); }
        asleep = true;
    }

    /** What to add to these two sides, for how far each sample is pushed. Nothing at all if that is nowhere. */
    const juce::AudioBuffer<float>* process (const float* left, const float* right, const float* push, int n, Kind wanted)
    {
        const auto isNeeded = std::any_of (push, push + n, [] (float p) { return p >= 0.01f; });
        if (! isNeeded && asleep) return nullptr;
        if (asleep)
        {
            reset();
            asleep = false;
            fade.setCurrentAndTargetValue (1.0f);
            choose (wanted);
        }
        else if (wanted != playing)
        {
            // The old kind goes before the new one comes, so that changing it doesn't click
            fade.setTargetValue (0.0f);
            if (! fade.isSmoothing()) choose (wanted);
        }
        if (wanted == playing) fade.setTargetValue (1.0f);

        extra.copyFrom (0, 0, left, n);
        extra.copyFrom (1, 0, right, n);
        const auto isShelved = playing == transformer, isHigh = playing == exciter;
        if (isShelved || isHigh)
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* x = extra.getWritePointer (ch);
                for (int i = 0; i < n; ++i) x[i] = before.tick (ch, x[i]);
            }

        juce::dsp::AudioBlock<float> block (extra.getArrayOfWritePointers(), 2, (size_t) n);
        auto big = oversampler.processSamplesUp (block);
        const auto kind = playing;
        const auto keen = strength (kind), off = offset (kind, tubeLean), mid = std::tanh (off);
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* x = big.getChannelPointer ((size_t) ch);
            for (size_t i = 0; i < big.getNumSamples(); ++i) x[i] = curve (x[i], push[i / 2] * keen, off, mid);
        }
        oversampler.processSamplesDown (block);

        auto* l = extra.getWritePointer (0);
        auto* r = extra.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const auto f = fade.getNextValue();
            if (isShelved || isHigh) { l[i] = after.tick (0, l[i]); r[i] = after.tick (1, r[i]); }
            l[i] = dc[0].high (l[i]) * f;
            r[i] = dc[1].high (r[i]) * f;
        }
        if (! isNeeded) asleep = true; // this block was what still came out
        return &extra;
    }

private:
    static constexpr float offset (Kind kind, float lean) { return kind == tube ? 0.15f * lean : kind == exciter ? 0.15f : kind == transformer ? 0.06f : 0.0f; }
    static float curve (float x, float push, float off, float mid) // mid: the curve at `off`
    {
        // Off the middle of the curve both sides bend differently, which gives the even overtones
        return push < 0.01f ? 0.0f : (std::tanh (x * push + off) - mid) / (push * (1.0f - mid * mid)) - x;
    }

    void choose (Kind kind)
    {
        playing = kind;
        before.clear(); after.clear();
        if (kind == exciter)
        {
            // Highs for a sound that has few are made from its middle
            before.set (Biquad::highPass, exciterFrom, 0.7f, 0.0f, sr);
            after.set (Biquad::highPass, exciterTo, 0.7f, 0.0f, sr);
        }
        if (kind == transformer)
        {
            // Iron fills up in the lows first. Turned up before the curve and down again after it
            before.set (Biquad::lowShelf, 160.0f, 0.7f, 9.0f, sr);
            after.set (Biquad::lowShelf, 160.0f, 0.7f, -9.0f, sr);
        }
    }

    double sr = 48000.0;
    juce::dsp::Oversampling<float> oversampler { 2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, false };
    juce::AudioBuffer<float> extra;
    Biquad before, after;
    OnePole dc[2];
    Smooth fade;
    Kind playing = tube;
    bool asleep = true;
};

} // namespace ek::tools
