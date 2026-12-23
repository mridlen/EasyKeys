#pragma once

#include <juce_core/juce_core.h>
#include <vector>

namespace ek::speech
{

/** The sounds of English, by the names that the ARPAbet gives them. */
enum Sound : juce::uint8
{
    AA, AE, AH, AO, AW, AX, AY, EH, ER, EY, IH, IY, OW, OY, UH, UW, // vowels
    B, CH, D, DH, F, G, HH, JH, K, L, M, N, NG, P, R, S, SH, T, TH, V, W, Y, Z, ZH,
    numSounds
};
constexpr bool isVowel (int s) { return s <= UW; }
const char* nameOf (Sound);

/** How a sound is made. Two places for the mouth, as some vowels move from one to another. */
struct Shape
{
    float f1, f2, f3;       // the resonances of the throat and mouth, in Hz, for a man's voice
    float to1, to2, to3;    // where they go, for a vowel that moves
    float voice;            // how much of the voice comes through, 0 to 1
    float hiss, hissHz, hissWidth; // the noise made at the teeth or lips
    float ms;               // how long it takes at a normal speed
    bool stops;             // shut first, then let go at once
    bool nose;              // through the nose
};
const Shape& shapeOf (Sound);

struct Syllable
{
    static constexpr int most = 5;
    Sound before[most] {}, vowel = AX, after[most] {};
    int numBefore = 0, numAfter = 0;
    bool stressed = false, endsWord = false, endsPhrase = false, asks = false;
    bool carriesOn = false; // no new syllable, only another note for the last ("~" in the text)
    int from = 0, to = 0;   // the word in the text that it is of, for showing it
};

/** Turns text into sounds by rules for English spelling, with a list of common words that don't follow them.
    Sounds can be given instead, between square brackets: [HH AH L OW]. */
std::vector<Sound> soundsOf (const juce::String& word);

std::vector<Syllable> syllablesOf (const juce::String& text);

} // namespace ek::speech
