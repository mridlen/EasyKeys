#pragma once

#include <array>
#include <vector>

// Every model of the Filter effect. Nothing here allocates while it plays, and nothing depends on JUCE, so that a model can
// be tried by itself.

namespace ek::filters
{

enum class Family { fsm, circuits, mixed, clean, several, voices, combs, broken };
inline constexpr int numFamilies = 8;
const char* nameOf (Family);

/** What a model is made from; see FilterModels.cpp. */
enum class Engine { fsm, clean, several, voice, bank, comb, phaser, ladder, diode, twoPole, gate, bend, scream, hold, ring, fold, coarse };

struct Model
{
    const char* id;    // saved in songs: never change one
    const char* name;
    const char* about; // for the menu: a few words
    Family family;
    Engine engine;
    int kind;          // which of the engine's
    const char* shape; // what the Character knob does
    float level;       // dB that bring it near the others' loudness, measured
};

const std::vector<Model>& models();
int indexOf (const char* id); // -1 if there is none

/** Two poles that give any of the usual shapes, and stay in tune and stable while they are swept (after Andrew Simper's
    "Solving the continuous SVF equations using trapezoidal integration", 2013). */
struct Section
{
    enum Shape { low, high, band, notch, bell, lowShelf, highShelf, allPass, low1, high1, allPass1, through };
    void set (Shape, float hz, float q, float gain, float rate); // gain: how many times, for a bell or a shelf
    void clear() { z1 = z2 = 0.0f; }
    float tick (float x)
    {
        if (isOne)
        {
            const auto v = (x - z1) * a1, l = v + z1;
            z1 = l + v;
            return m0 * x + m2 * l;
        }
        const auto v3 = x - z2, v1 = a1 * z1 + a2 * v3, v2 = z2 + a2 * z1 + a3 * v3;
        z1 = 2.0f * v1 - z1;
        z2 = 2.0f * v2 - z2;
        return m0 * x + m1 * v1 + m2 * v2;
    }

private:
    float a1 = 0, a2 = 0, a3 = 0, m0 = 1, m1 = 0, m2 = 0, z1 = 0, z2 = 0;
    bool isOne = false;
};

/** One side of one filter. */
class Core
{
public:
    void prepare (float sampleRate); // makes room for the longest comb
    void choose (int model);         // starts from silence
    void reset();
    int model() const noexcept { return index; }

    /** Where the knobs are. Called every few samples: cutoff in Hz, the others from 0 to 1.
        calm is 1 once nothing has come in for a while: what could ring for ever then dies away. */
    void tune (float hz, float resonance, float shape, float calm = 0.0f);
    void run (float* x, int n);

    static constexpr int most = 32; // samples at a time

private:
    float tick (float);
    float tickLadder (float), tickDiode (float), tickTwoPole (float), tickComb (float), tickPhaser (float);
    void tuneFsm(), tuneClean(), tuneSeveral(), tuneVoice(), tuneBank(), tuneLadder(), tuneTwoPole();
    float lineAt (float delay) const;

    const Model* now = nullptr;
    int index = -1;
    float rate = 96000.0f, hz = 1000.0f, res = 0.0f, shape = 0.5f, level = 1.0f, still = 0.0f;

    std::array<Section, 24> sections;
    std::array<float, 24> weights {};
    int used = 0;
    float gain = 1.0f, plain = 0.0f; // how much of what comes in goes by

    // The circuits
    float g = 0.1f, feedback = 0.0f, push = 1.0f, lift = 1.0f;
    float s[5] {}, held[5] {}, mix[5] {};
    float damping = 2.0f, bendBand = 0.0f, bendLow = 0.0f, bendLoop = 1.0f;
    float open = 0.0f, fall = 0.0f, rise = 0.0f;
    int clip = 0;

    // Combs, and what holds or turns
    std::vector<float> line;
    int place = 0, mask = 0;
    float delay = 100.0f, delayTo = 100.0f, damped = 0.0f, damp = 1.0f, back = 0.0f, turn = 0.0f, step = 0.0f, keep = 0.0f, drift = 0.0f;
    unsigned seed = 7;
    bool isFresh = true;
};

} // namespace ek::filters
