#include "FilterModels.h"
#include <algorithm>
#include <cmath>
#include <cstring>

// The filters of the Filter effect: a list of models, and the engines that they are made from

namespace ek::filters
{
namespace
{
constexpr float pi = 3.14159265358979f;

float limited (float x, float lo, float hi) { return std::min (hi, std::max (lo, x)); }
float times (float db) { return std::pow (10.0f, db / 20.0f); }

/** tanh (x) / x, near enough: how much a stage that overloads still lets through. */
float ease (float x)
{
    const auto a = std::abs (x), q = x * x;
    return a < 3.0f ? (27.0f + q) / (27.0f + 9.0f * q) : 1.0f / a;
}
float soft (float x) { return x * ease (x); }

/** The ways a loop can overload, each as what it lets through. */
enum Clip { round, hard, lopsided, dirty };
float lets (int clip, float x)
{
    switch (clip)
    {
        case hard:     return std::abs (x) < 1.0f ? 1.0f : 1.0f / std::abs (x);             // diodes that shut at once
        case lopsided: return ease (x > 0.0f ? 1.7f * x : 0.65f * x);                       // earlier on one side
        case dirty:    return ease (x > 0.0f ? 2.2f * x : x) * (std::abs (x) > 0.6f ? 0.85f : 1.0f); // a logic chip that was never meant for sound
        default:       return ease (x);
    }
}

using F = Family;
using E = Engine;

enum CleanKind { low6, low12, low18, low24, low36, low48, high6, high12, high18, high24, high36, high48, band12, band24, notch12, notch24, peak, dip, lowShelf, highShelf, tilt, turnOnly };
enum SeveralKind { twoPeaks, threePeaks, octaves, window, outside, twoNotches, fourNotches, eightNotches, peaksLow };
enum VoiceKind { man, woman, child, choir, overtone };
enum BankKind { string, pipe, bell, bar, drum };
enum CombKind { ringing, hollow, notches, hollowNotches };
enum LadderKind { ladder24, ladder18, ladder12, ladder6, ladderBand, ladderHigh, smooth24, smooth12, five24, broad24, mixed0 };
enum TwoKind { scream35Low, scream35High, scream35Band, sweep, sweepBand, brightLow, brightBand, brightHigh, chipLow, chipBand, chipHigh, harshLow, harshBand, warpCutoff, warpResonance };

/** What the fifteen ways to mix a ladder's input and four outputs come to. A stage is y = 1 / (1 + s), so that for one, 1 - 2y + 2y^2 is a notch. */
struct Mixed { float m[5]; };
constexpr Mixed mixedModes[] {
    { { 0, 1, 0, 0, 0 } }, { { 0, 0, 1, 0, 0 } }, { { 0, 0, 0, 1, 0 } }, { { 0, 0, 0, 0, 1 } },
    { { 1, -1, 0, 0, 0 } }, { { 1, -2, 1, 0, 0 } }, { { 1, -3, 3, -1, 0 } },
    { { 0, 2, -2, 0, 0 } }, { { 0, 0, 4, -8, 4 } },
    { { 1, -2, 2, 0, 0 } }, { { 1, -3, 6, -4, 0 } },
    { { 0, 2, -4, 2, 0 } }, { { 0, 2, -6, 6, -2 } }, { { 0, 1, -2, 2, 0 } }, { { 0, 1, -3, 6, -4 } } };

/** Resonances of vowels, from the averages that Gordon Peterson and Harold Barney measured (1952): men, women and children
    saying who, hawed, hod, head and heed, from the darkest to the brightest. */
constexpr float vowels[3][5][3] {
    { { 300, 870, 2240 }, { 570, 840, 2410 }, { 730, 1090, 2440 }, { 530, 1840, 2480 }, { 270, 2290, 3010 } },
    { { 370, 950, 2670 }, { 590, 920, 2710 }, { 850, 1220, 2810 }, { 610, 2330, 2990 }, { 310, 2790, 3310 } },
    { { 430, 1170, 3260 }, { 680, 1060, 3180 }, { 1030, 1370, 3170 }, { 690, 2610, 3570 }, { 370, 3200, 3730 } } };

/** The partials of things that ring, by how many times the lowest. */
constexpr int partials = 12;
constexpr float rings[5][partials] {
    { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 },
    { 1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23 },
    { 0.5f, 1, 1.183f, 1.506f, 2, 2.514f, 2.662f, 3.011f, 4.166f, 5.433f, 6.796f, 8.215f },   // a church bell's, hum to upper
    { 1, 2.756f, 5.404f, 8.933f, 13.345f, 18.638f, 24.813f, 0, 0, 0, 0, 0 },                    // a bar that is free at both ends
    { 1, 1.594f, 2.136f, 2.296f, 2.653f, 2.918f, 3.156f, 3.501f, 3.6f, 3.652f, 4.06f, 4.154f } }; // a round skin
} // namespace

const char* nameOf (Family f)
{
    static constexpr const char* names[] { "FSM's Philthy", "Classic circuits", "Fifteen ways from one ladder", "Clean and exact", "Several at once", "Voices", "Combs, phases and things that ring", "Broken on purpose" };
    return names[(int) f];
}

const std::vector<Model>& models()
{
    static const std::vector<Model> list {
        // Krzysztof Foltman's, by his own names. See Core::tuneFsm()
        { "fsm-multipeak",  "6L Multipeak",  "36 dB low-pass, three peaks a third apart",   F::fsm, E::fsm, 0,  "Thinning", 2 },
        { "fsm-separated",  "6L Separated",  "36 dB low-pass, peaks part as it resonates",  F::fsm, E::fsm, 1,  "Thinning", 0 },
        { "fsm-hisquelch",  "6L HiSquelch",  "36 dB low-pass, one huge peak",               F::fsm, E::fsm, 2,  "Thinning", 2 },
        { "fsm-skulld",     "4L Skull D",    "24 dB low-pass with a needle on top",         F::fsm, E::fsm, 3,  "Thinning", 2.5f },
        { "fsm-twinpeaks",  "4L Twin Peaks", "24 dB low-pass, another peak an octave down", F::fsm, E::fsm, 4,  "Thinning", 1 },
        { "fsm-killah",     "4L Killah",     "Two low-passes around one big peak",          F::fsm, E::fsm, 5,  "Thinning", 1.5f },
        { "fsm-phlatt4",    "4L Phlatt",     "24 dB low-pass, its peak bitten out",         F::fsm, E::fsm, 6,  "Thinning", 0.5f },
        { "fsm-phlatt2",    "2L Phlatt",     "12 dB low-pass with two bites",               F::fsm, E::fsm, 7,  "Thinning", 5.5f },
        { "fsm-frontflt",   "2L FrontFlt",   "12 dB low-pass, peaks one and two octaves down", F::fsm, E::fsm, 8, "Thinning", 1 },
        { "fsm-laserone",   "2L LaserOne",   "12 dB low-pass, two peaks close below",       F::fsm, E::fsm, 9,  "Thinning", 4 },
        { "fsm-fmish",      "2L FMish",      "12 dB low-pass, peaks that resonance moves",  F::fsm, E::fsm, 10, "Thinning", 3 },
        { "fsm-notchez",    "Notchez",       "Three notches that resonance pulls together", F::fsm, E::fsm, 11, "Not used", 5 },
        { "fsm-relaxed",    "6H Relaxed",    "36 dB high-pass, easy-going",                 F::fsm, E::fsm, 12, "Not used", 7 },
        { "fsm-plain",      "6B Plain",      "Three band-passes in a row",                  F::fsm, E::fsm, 13, "Thinning", 10 },
        { "fsm-batguy",     "6X BatGuy",     "Three peaks an octave apart, nothing cut",    F::fsm, E::fsm, 14, "Not used", 0 },
        { "fsm-vocal1",     "6X Vocal1",     "A mouth: ee, ah, oh",                         F::fsm, E::fsm, 15, "Not used", -2 },
        { "fsm-vocal2",     "6X Vocal2",     "A mouth: ah, eh, ee",                         F::fsm, E::fsm, 16, "Not used", 0 },

        // In the style of well-known circuits: how they are wired and where they overload, not anybody's measured machine
        { "ladder24",       "Transistor Ladder, 24 dB",     "Fat American bass, 1970s",           F::circuits, E::ladder, ladder24,   "Bass", 0 },
        { "ladder18",       "Transistor Ladder, 18 dB",     "The same, tapped a stage earlier",   F::circuits, E::ladder, ladder18,   "Bass", 0 },
        { "ladder12",       "Transistor Ladder, 12 dB",     "The same, half as steep",            F::circuits, E::ladder, ladder12,   "Bass", 0 },
        { "ladder6",        "Transistor Ladder, 6 dB",      "The same, only just a filter",       F::circuits, E::ladder, ladder6,    "Bass", 0 },
        { "ladder-band",    "Transistor Ladder, band",      "The middle of the same",             F::circuits, E::ladder, ladderBand, "Bass", 0 },
        { "ladder-high",    "Transistor Ladder, high-pass", "What the ladder leaves out",         F::circuits, E::ladder, ladderHigh, "Bass", 3 },
        { "acid",           "Acid Diode Ladder",            "Squelch, of silver bass boxes",      F::circuits, E::diode, 0, "Loop lows", 3 },
        { "suitcase",       "Suitcase Diode Ladder",        "Rubbery, of a British briefcase",    F::circuits, E::diode, 1, "Loop lows", 3 },
        { "patch-low",      "Screaming Low-pass",           "Japanese patch synth, 12 dB",        F::circuits, E::twoPole, scream35Low,  "Scream", -2 },
        { "patch-high",     "Screaming High-pass",          "Its other half",                     F::circuits, E::twoPole, scream35High, "Scream", 0 },
        { "patch-band",     "Screaming Band-pass",          "Both of them together",              F::circuits, E::twoPole, scream35Band, "Scream", 0 },
        { "sweep",          "Low, Notch, High",             "Californian module: sweep between",  F::circuits, E::twoPole, sweep,        "Low - high", 0 },
        { "sweep-band",     "Californian Band-pass",        "The same module's fourth way",       F::circuits, E::twoPole, sweepBand,    "Overload", 0 },
        { "broad",          "Broad Four-pole",              "Big brass polysynth, 6 to 24 dB",    F::circuits, E::ladder, broad24,       "Slope", 0 },
        { "smooth24",       "Smooth Four-pole, 24 dB",      "Japanese polysynth, silky",          F::circuits, E::ladder, smooth24,      "Bass", 0 },
        { "smooth12",       "Smooth Four-pole, 12 dB",      "The same, half as steep",            F::circuits, E::ladder, smooth12,      "Bass", 0 },
        { "five",           "Five-voice Four-pole",         "Warm and firm, late 1970s",          F::circuits, E::ladder, five24,        "Bass", 0 },
        { "bright-low",     "Bright Low-pass",              "Steiner's: open and wild",           F::circuits, E::twoPole, brightLow,    "Bite", -2 },
        { "bright-band",    "Bright Band-pass",             "The same, nasal",                    F::circuits, E::twoPole, brightBand,   "Bite", 0 },
        { "bright-high",    "Bright High-pass",             "The same, thin and wild",            F::circuits, E::twoPole, brightHigh,   "Bite", 0 },
        { "chip-low",       "Logic-chip Low-pass",          "Black and yellow, buzzing",          F::circuits, E::twoPole, chipLow,      "Dirt", -3 },
        { "chip-band",      "Logic-chip Band-pass",         "The same, through a pipe",           F::circuits, E::twoPole, chipBand,     "Dirt", 0 },
        { "chip-high",      "Logic-chip High-pass",         "The same, all edges",                F::circuits, E::twoPole, chipHigh,     "Dirt", 0 },
        { "harsh-low",      "Harsh Low-pass",               "Eastern, loud and unkind",           F::circuits, E::twoPole, harshLow,     "Harshness", -4 },
        { "harsh-band",     "Harsh Band-pass",              "The same, a siren",                  F::circuits, E::twoPole, harshBand,    "Harshness", 0 },
        { "gate",           "Low-pass Gate",                "Opens as you play, shuts like a drum", F::circuits, E::gate, 0,             "How long", -1 },

        { "mix-low1",       "Low-pass, 6 dB",               "One stage",                          F::mixed, E::ladder, mixed0 + 0,  "Overload", 0 },
        { "mix-low2",       "Low-pass, 12 dB",              "Two stages",                         F::mixed, E::ladder, mixed0 + 1,  "Overload", 0 },
        { "mix-low3",       "Low-pass, 18 dB",              "Three stages",                       F::mixed, E::ladder, mixed0 + 2,  "Overload", 0 },
        { "mix-low4",       "Low-pass, 24 dB",              "All four",                           F::mixed, E::ladder, mixed0 + 3,  "Overload", 0 },
        { "mix-high1",      "High-pass, 6 dB",              "Thins gently",                       F::mixed, E::ladder, mixed0 + 4,  "Overload", 0 },
        { "mix-high2",      "High-pass, 12 dB",             "Thins",                              F::mixed, E::ladder, mixed0 + 5,  "Overload", 0 },
        { "mix-high3",      "High-pass, 18 dB",             "Thins a lot",                        F::mixed, E::ladder, mixed0 + 6,  "Overload", 0 },
        { "mix-band2",      "Band-pass, 6 dB a side",       "Wide",                               F::mixed, E::ladder, mixed0 + 7,  "Overload", 0 },
        { "mix-band4",      "Band-pass, 12 dB a side",      "Narrow",                             F::mixed, E::ladder, mixed0 + 8,  "Overload", 0 },
        { "mix-notch",      "Notch",                        "A hole that resonates",              F::mixed, E::ladder, mixed0 + 9,  "Overload", 0 },
        { "mix-phase",      "Phase",                        "Turns the phase, for a swirl",       F::mixed, E::ladder, mixed0 + 10, "Overload", 0 },
        { "mix-high2low1",  "High 12 and low 6",            "A lopsided band",                    F::mixed, E::ladder, mixed0 + 11, "Overload", 0 },
        { "mix-high3low1",  "High 18 and low 6",            "More lopsided",                      F::mixed, E::ladder, mixed0 + 12, "Overload", 3 },
        { "mix-notchlow1",  "Notch and low 6",              "A hole, and darker above",           F::mixed, E::ladder, mixed0 + 13, "Overload", 2 },
        { "mix-phaselow1",  "Phase and low 6",              "A swirl, and darker above",          F::mixed, E::ladder, mixed0 + 14, "Overload", 0 },

        { "low6",   "Low-pass, 6 dB",   "The gentlest there is",      F::clean, E::clean, low6,   "Not used", 0 },
        { "low12",  "Low-pass, 12 dB",  "Resonates, never distorts",  F::clean, E::clean, low12,  "Not used", 0 },
        { "low18",  "Low-pass, 18 dB",  "Resonates, never distorts",  F::clean, E::clean, low18,  "Not used", 0 },
        { "low24",  "Low-pass, 24 dB",  "Resonates, never distorts",  F::clean, E::clean, low24,  "Not used", 0 },
        { "low36",  "Low-pass, 36 dB",  "Steep",                      F::clean, E::clean, low36,  "Not used", 0 },
        { "low48",  "Low-pass, 48 dB",  "Nearly a wall",              F::clean, E::clean, low48,  "Not used", 0 },
        { "high6",  "High-pass, 6 dB",  "The gentlest there is",      F::clean, E::clean, high6,  "Not used", 0 },
        { "high12", "High-pass, 12 dB", "Resonates, never distorts",  F::clean, E::clean, high12, "Not used", 0 },
        { "high18", "High-pass, 18 dB", "Resonates, never distorts",  F::clean, E::clean, high18, "Not used", 0 },
        { "high24", "High-pass, 24 dB", "Resonates, never distorts",  F::clean, E::clean, high24, "Not used", 0 },
        { "high36", "High-pass, 36 dB", "Steep",                      F::clean, E::clean, high36, "Not used", 0 },
        { "high48", "High-pass, 48 dB", "Nearly a wall",              F::clean, E::clean, high48, "Not used", 0 },
        { "band12", "Band-pass, 6 dB a side",  "Only what is near the cutoff", F::clean, E::clean, band12, "Not used", 5 },
        { "band24", "Band-pass, 12 dB a side", "Only what is nearer still",    F::clean, E::clean, band24, "Not used", 8 },
        { "notch",  "Notch",      "Resonance makes it narrower",        F::clean, E::clean, notch12,   "Not used", 0 },
        { "notch2", "Deep notch", "Two together, for a wider hole",     F::clean, E::clean, notch24,   "Not used", 0 },
        { "peak",   "Peak",       "Resonance pushes it up",             F::clean, E::clean, peak,      "Width", 0 },
        { "dip",    "Dip",        "Resonance pulls it down",            F::clean, E::clean, dip,       "Width", 0 },
        { "lowshelf",  "Low shelf",  "All below, up or down",           F::clean, E::clean, lowShelf,  "Gain", 0 },
        { "highshelf", "High shelf", "All above, up or down",           F::clean, E::clean, highShelf, "Gain", 0 },
        { "tilt",      "Tilt",       "Dark to bright, round the cutoff", F::clean, E::clean, tilt,     "Brightness", 0 },
        { "allpass",   "All-pass",   "Changes only the phase: heard at half the mix", F::clean, E::clean, turnOnly, "Not used", 0 },

        { "two-peaks",     "Two Peaks",      "Side by side, as far apart as you like", F::several, E::several, twoPeaks,     "Apart", 2.5f },
        { "three-peaks",   "Three Peaks",    "One more in the middle",                 F::several, E::several, threePeaks,   "Apart", 0 },
        { "octave-peaks",  "Octave Peaks",   "Five, like an organ's pipes",            F::several, E::several, octaves,      "Upper ones", 6 },
        { "peaks-low",     "Low-pass with a Shadow", "Its peak has another below",     F::several, E::several, peaksLow,     "Apart", 0 },
        { "window",        "Window",         "A high-pass and a low-pass around you",  F::several, E::several, window,       "Width", 0 },
        { "outside",       "Outside",        "Everything but the window",              F::several, E::several, outside,      "Width", 0 },
        { "two-notches",   "Two Notches",    "Like a slow phaser",                     F::several, E::several, twoNotches,   "Apart", 0 },
        { "four-notches",  "Four Notches",   "Like a deep one",                        F::several, E::several, fourNotches,  "Apart", 0 },
        { "eight-notches", "Eight Notches",  "Like a very deep one",                   F::several, E::several, eightNotches, "Apart", 0 },

        { "man",      "Man",      "Cutoff goes oo, aw, ah, eh, ee",      F::voices, E::voice, man,      "Mouth size", 3.5f },
        { "woman",    "Woman",    "Cutoff goes oo, aw, ah, eh, ee",      F::voices, E::voice, woman,    "Mouth size", 5 },
        { "child",    "Child",    "Cutoff goes oo, aw, ah, eh, ee",      F::voices, E::voice, child,    "Mouth size", 5 },
        { "choir",    "Choir",    "Several mouths that drift",           F::voices, E::voice, choir,    "Mouth size", 2 },
        { "overtone", "Overtone Singer", "A drone, and a whistle at the cutoff", F::voices, E::voice, overtone, "Drone", 3 },

        { "comb-ring",    "Comb, ringing",      "A tuned string of echoes",          F::combs, E::comb, ringing,       "Brightness", 0 },
        { "comb-hollow",  "Comb, hollow",       "The same, like a stopped pipe",     F::combs, E::comb, hollow,        "Brightness", 3 },
        { "comb-notches", "Comb, notches",      "A flanger that stands still",       F::combs, E::comb, notches,       "Brightness", 0 },
        { "comb-odd",     "Comb, odd notches",  "The same, without its lows",        F::combs, E::comb, hollowNotches, "Brightness", 0 },
        { "phaser4",      "Phaser, 4 stages",   "Two soft notches",                  F::combs, E::phaser, 4,  "Apart", 0 },
        { "phaser8",      "Phaser, 8 stages",   "Four",                              F::combs, E::phaser, 8,  "Apart", 0 },
        { "phaser12",     "Phaser, 12 stages",  "Six",                               F::combs, E::phaser, 12, "Apart", 0 },
        { "phaser24",     "Phaser, 24 stages",  "Twelve",                            F::combs, E::phaser, 24, "Apart", 0 },
        { "string",       "String",             "Rings at the cutoff's note",        F::combs, E::bank, string, "Brightness", 7 },
        { "pipe",         "Pipe",               "Only the odd partials",             F::combs, E::bank, pipe,   "Brightness", 7.5f },
        { "bell",         "Bell",               "Partials of a church bell",         F::combs, E::bank, bell,   "Brightness", 3 },
        { "bar",          "Bar",                "Partials of a metal bar",           F::combs, E::bank, bar,    "Brightness", 6 },
        { "drum",         "Drum Skin",          "Partials of a round skin",          F::combs, E::bank, drum,   "Brightness", 5 },

        { "warp-cutoff",    "Bent Cutoff",      "Louder is darker",                  F::broken, E::twoPole, warpCutoff,    "Bend", 0 },
        { "warp-resonance", "Bent Resonance",   "Quiet rings, loud doesn't",         F::broken, E::twoPole, warpResonance, "Bend", 0 },
        { "bend",           "Self-bender",      "The sound moves its own cutoff",    F::broken, E::bend, 0,    "Bend", 0 },
        { "scream",         "Feedback Scream",  "Distortion inside the loop",        F::broken, E::scream, 0,  "Distortion", -14 },
        { "hold",           "Sample and Hold",  "As few samples as the cutoff says", F::broken, E::hold, 0,    "Uneven", 0 },
        { "ring",           "Ring at the Cutoff", "Times a tone at the cutoff",      F::broken, E::ring, 0,    "Depth", 0 },
        { "fold",           "Fold, then Filter", "Peaks turned inside out",          F::broken, E::fold, 0,    "Folds", -5 },
        { "coarse",         "Coarse Numbers",   "A filter with too few bits",        F::broken, E::coarse, 0,  "Coarseness", 0 },
    };
    return list;
}

int indexOf (const char* id)
{
    const auto& all = models();
    for (size_t i = 0; i < all.size(); ++i) if (std::strcmp (all[i].id, id) == 0) return (int) i;
    return -1;
}

//==============================================================================
void Section::set (Shape what, float hz, float q, float v, float rate)
{
    auto t = std::tan (pi * limited (hz, 5.0f, 0.46f * rate) / rate);
    isOne = what == low1 || what == high1 || what == allPass1;
    if (isOne)
    {
        a1 = t / (1.0f + t);
        m0 = what == low1 ? 0.0f : what == high1 ? 1.0f : -1.0f;
        m2 = what == low1 ? 1.0f : what == high1 ? -1.0f : 2.0f;
        m1 = 0.0f;
        return;
    }
    const auto k = 1.0f / std::max (0.05f, q), a = std::sqrt (std::max (1.0e-3f, v));
    switch (what)
    {
        case low:       m0 = 0; m1 = 0;  m2 = 1; break;
        case high:      m0 = 1; m1 = -k; m2 = -1; break;
        case band:      m0 = 0; m1 = k;  m2 = 0; break; // as loud at its peak as what came in
        case notch:     m0 = 1; m1 = -k; m2 = 0; break;
        case bell:      m0 = 1; m1 = (v - 1.0f) * k; m2 = 0; break; // Zoelzer's, whose width is that of the peak
        case allPass:   m0 = 1; m1 = -2.0f * k; m2 = 0; break;
        case lowShelf:  t /= std::sqrt (a); m0 = 1; m1 = k * (a - 1.0f); m2 = v - 1.0f; break;
        case highShelf: t *= std::sqrt (a); m0 = v; m1 = k * (1.0f - a) * a; m2 = 1.0f - v; break;
        default:        m0 = 1; m1 = 0; m2 = 0; break;
    }
    a1 = 1.0f / (1.0f + t * (t + k));
    a2 = t * a1;
    a3 = t * a2;
}

//==============================================================================
void Core::prepare (float sampleRate)
{
    rate = sampleRate;
    int size = 1;
    while (size < (int) (rate / 20.0f) + most + 8) size *= 2; // as low as the cutoff goes
    line.assign ((size_t) size, 0.0f);
    mask = size - 1;
    reset();
}

void Core::reset()
{
    for (auto& x : sections) x.clear();
    for (auto* a : { s, held }) std::fill (a, a + 5, 0.0f);
    std::fill (line.begin(), line.end(), 0.0f);
    damped = back = turn = keep = drift = open = 0.0f;
    seed = 7;
    isFresh = true;
}

void Core::choose (int model)
{
    index = model;
    now = &models()[(size_t) model];
    level = times (now->level);
    reset();
}

void Core::tune (float cutoff, float resonance, float character, float calm)
{
    still = limited (calm, 0.0f, 1.0f);
    hz = limited (cutoff, 20.0f, std::min (20000.0f, 0.45f * rate));
    res = limited (resonance, 0.0f, 1.0f) * (1.0f - 0.2f * still);
    shape = limited (character, 0.0f, 1.0f);
    gain = 1.0f;
    plain = 0.0f;
    g = std::tan (pi * hz / rate);
    switch (now->engine)
    {
        case Engine::fsm:     tuneFsm(); break;
        case Engine::clean:   tuneClean(); break;
        case Engine::several: tuneSeveral(); break;
        case Engine::voice:   tuneVoice(); break;
        case Engine::bank:    tuneBank(); break;
        case Engine::ladder:  tuneLadder(); break;
        case Engine::twoPole: tuneTwoPole(); break;

        case Engine::diode:
            // Where the loop turns the phase half round, and how much is lost there, worked out from the circuit's equations
            g /= now->kind == 0 ? 0.7158f : 0.6069f;
            feedback = res * (now->kind == 0 ? 18.6f : 23.0f);
            damp = std::tan (pi * (20.0f + 380.0f * (1.0f - shape) * (1.0f - shape)) / rate); // what is below this isn't fed back
            lift = std::pow (1.0f + feedback, 0.6f); // makes up for what the loop takes away
            push = now->kind == 0 ? 1.0f : 1.5f;
            break;

        case Engine::gate:
            feedback = 0.4f + 1.4f * res;
            rise = 1.0f - std::exp (-1.0f / (0.002f * rate));
            fall = 1.0f - std::exp (-1.0f / (0.02f * std::pow (60.0f, shape) * rate));
            break;

        case Engine::comb:
        {
            const auto isHollow = now->kind == hollow;
            delayTo = std::max (2.0f, (isHollow ? 0.5f : 1.0f) * rate / hz);
            if (isFresh) delay = delayTo;
            // Rings for as long at every pitch, rather than for as many turns
            const auto seconds = 0.004f * std::pow (1000.0f, res);
            feedback = now->kind <= hollow ? std::pow (10.0f, -3.0f * delayTo / (seconds * rate)) : 0.9f * res;
            damp = 1.0f - std::exp (-2.0f * pi * std::min (1500.0f * std::pow (16.0f, shape), 0.45f * rate) / rate);
            gain = now->kind <= hollow ? std::sqrt (1.0f - feedback * feedback) + 0.05f : 0.6f * (1.0f - 0.5f * feedback);
            break;
        }

        case Engine::phaser:
        {
            used = now->kind;
            // Pairs of stages, spread around the cutoff
            for (int i = 0; i < used; ++i)
                sections[(size_t) i].set (Section::allPass1, hz * std::exp2 (4.0f * (shape - 0.5f) * ((float) (i / 2) / std::max (1.0f, (float) (used / 2 - 1)) - 0.5f) * 2.0f), 1.0f, 1.0f, rate);
            feedback = 0.92f * res;
            break;
        }

        case Engine::bend:
            damping = 1.6f * (1.0f - res) + 0.04f;
            push = 5.0f * shape;
            break;

        case Engine::scream:
            damping = 1.0f;
            feedback = (1.0f + 5.0f * res * res) * (1.0f - still);
            push = 1.0f + 24.0f * shape * shape;
            break;

        case Engine::hold:
            step = std::min (1.0f, 2.0f * hz / rate);
            feedback = 0.93f * res;
            break;

        case Engine::ring:
            step = hz / rate;
            push = 1.0f + 12.0f * res * res; // from a sine towards a square
            break;

        case Engine::fold:
            push = 1.0f + 14.0f * shape * shape;
            sections[0].set (Section::low, hz, 0.6f + 9.0f * res * res, 1.0f, rate);
            gain = 1.0f / (1.0f + 1.5f * res);
            break;

        case Engine::coarse:
            damping = 1.5f * (1.0f - res) + 0.06f;
            push = std::exp2 (7.0f - 5.0f * shape + 12.0f * still); // steps to a side
            break;
    }
}

/** The filters of Krzysztof Foltman's (FSM's) Infector and Philthy for Jeskola Buzz, from his FSM/Infector/Filters.cpp
    in https://github.com/Buzztrax/buzzmachines: Copyright (C) 2007 Krzysztof Foltman, under the GNU Library General Public
    License, version 2 or later. Changed for EasyKeys: three sections that can be swept at any sample rate rather than
    biquads at 44.1 kHz, the cutoff in Hz, and a higher cutoff moves every one of them up, Notchez too.

    Character is what he called the Theviderness factor: how much less a low cutoff resonates. His default is 0.4. */
void Core::tuneFsm()
{
    using S = Section;
    const auto r = res;                                                                    // his Resonance / 240
    const auto at = limited (std::log2 (hz / 132.0f) / 6.0f, 0.0f, 1.0f);                  // his CurCutoff / 240
    const auto cf = limited (hz, 33.0f, 20000.0f), top = 21000.0f;
    const auto thin = [&] (float from) { return std::pow (std::min (1.0f, cf / from), shape); };
    const auto lp = [&] (int i, float f, float q) { sections[(size_t) i].set (S::low, f, q, 1.0f, rate); };
    const auto hp = [&] (int i, float f, float q) { sections[(size_t) i].set (S::high, f, q, 1.0f, rate); };
    const auto bp = [&] (int i, float f, float q) { sections[(size_t) i].set (S::band, f, q, 1.0f, rate); };
    const auto br = [&] (int i, float f, float q) { sections[(size_t) i].set (S::notch, f, q, 1.0f, rate); };
    const auto eq = [&] (int i, float f, float q, float v) { sections[(size_t) i].set (S::bell, f, q, v, rate); };
    used = 3;
    switch (now->kind)
    {
        case 0: { const auto q = 0.707f + 7.0f * r * thin (20000); gain = std::sqrt (0.707f) / std::sqrt (q); lp (0, cf / 3, q); lp (1, 2 * cf / 3, q / 2); lp (2, cf, q / 3); break; }
        case 1:
        {
            const auto f = std::min (cf, 16000.0f), q = 1.5f + 10.6f * r * thin (22000), apart = 0.05f + 0.6f * r;
            gain = 0.3f / std::pow (q / 2.5f, 0.05f); lp (0, f, q); lp (1, f * (1 - apart), q); lp (2, std::min (f * (1 + apart), top), q);
            break;
        }
        case 2: { const auto q = 0.71f + 10 * r * thin (20000); gain = 0.6f / std::pow (std::max (q, 1.0f), 1.7f); lp (0, cf, q); lp (1, cf, q); lp (2, cf, q); break; }
        case 3: { const auto q = 1 + 10 * r * thin (21000); gain = 0.5f; lp (0, cf, 0.707f); lp (1, cf, 0.707f); eq (2, cf, q * 4, q * 2); break; }
        case 4: { const auto q = 0.71f + 5 * r * thin (20000); gain = 0.3f / std::max (std::sqrt (q) * q, 1.0f); lp (0, cf, q); lp (1, cf, q); eq (2, cf / 2, 3 * (q - 0.7f) + 1, 8 * (q - 0.7f) + 1); break; }
        case 5: { const auto q = 0.71f + 5 * r * thin (20000); gain = 0.6f / std::max (std::sqrt (q) * q, 1.0f); lp (0, cf / 1.41f, q); lp (1, std::min (cf * 1.41f, top), q); eq (2, cf, 16 / q, q * 4); break; }
        case 6: { const auto q = 0.71f + 5 * r * thin (20000); gain = 0.8f / std::max (q, 1.0f); lp (0, cf, q); lp (1, cf, q); br (2, cf, q); break; }
        case 7: { const auto q = 1 + 4 * (1 - r); gain = 0.8f / std::max (std::sqrt (q), 1.0f); lp (0, cf, 1.007f); br (1, cf * 0.707f, q / 2); br (2, cf, q / 2); break; }
        case 8: { const auto q = 0.71f + 6 * r * thin (22000), w = 3 * (q - 0.7f) + 1; gain = 0.3f / std::max (std::sqrt (q), 1.0f); lp (0, cf, 2 * q); eq (1, cf / 2, w, w); eq (2, cf / 4, w, w); break; }
        case 9: { const auto q = 0.71f + 6 * r * thin (20000), w = 2 * (q - 0.7f) + 1, v = 3 * (q - 0.7f) + 1; gain = 0.15f / std::max (std::sqrt (q), 1.0f); lp (0, cf, 2 * q); eq (1, cf * 0.75f, w, v); eq (2, cf / 2, w, v); break; }
        case 10:
        {
            const auto q = 0.71f + 3 * thin (20000), w = 2 * (q - 0.7f) + 1, v = 3 * (q - 0.7f) + 1;
            gain = 0.2f / std::max (std::sqrt (q), 1.0f); lp (0, cf, 2 * q);
            eq (1, cf * std::pow (std::min (0.89f, 0.33f + 0.2f * at), 1.5f - r), w, v); eq (2, cf * std::pow (std::min (0.9f, 0.14f + 0.1f * at), 1.5f - r), w, v);
            break;
        }
        case 11: { const auto q = 0.1f + 0.6f * r, apart = std::pow (1.3f + 3 * (1 - r), 1 - cf / 20000); br (0, cf, q); br (1, cf / apart, q); br (2, std::min (top, cf * apart), q); break; }
        case 12: { const auto q = 0.71f + 2.6f * r, apart = std::pow (1.3f + 3 * (1 - r), 1 - cf / 20000); gain = 0.71f / std::pow (q, 0.7f); hp (0, cf, q); hp (1, cf / apart, q); hp (2, std::min (top, cf * apart), q); break; }
        case 13: { const auto q = 0.1f + 2.6f * r * thin (20000); gain = std::pow (q, 0.7f) / 1.7f; bp (0, cf, q); bp (1, cf * 0.9f, q); bp (2, std::min (top, cf * 1.01f), q); break; }
        case 14: { const auto q = 2.1f + 9.6f * r; gain = 0.25f / std::sqrt (q); eq (0, cf / 4, 1, q); eq (1, cf / 2, 2, 1 / q); eq (2, cf, 1, q); break; }
        default:
        {
            const auto three = [&] (float a, float b, float c) { return at < 0.5f ? a + (b - a) * 2 * at : b + (c - b) * (2 * at - 1); };
            const auto q = 2.1f + 32.6f * r;
            const auto one = now->kind == 15 ? three (270, 800, 400) : three (650, 400, 270), two = now->kind == 15 ? three (2140, 1150, 800) : three (1080, 1700, 2140);
            gain = 1 / q; eq (0, one, 2.5f, q); lp (1, two * 1.2f, std::sqrt (q)); eq (2, two, 2.5f, std::sqrt (q));
            break;
        }
    }
}

void Core::tuneClean()
{
    using S = Section;
    const auto sharp = res * res;
    const auto set = [&] (int i, S::Shape what, float q, float v = 1.0f) { sections[(size_t) i].set (what, hz, q, v, rate); };
    const auto kind = now->kind;
    if (kind <= high48)
    {
        static constexpr int slopes[] { 1, 2, 3, 4, 6, 8 };
        const auto isHigh = kind >= high6;
        const auto poles = slopes[isHigh ? kind - high6 : kind];
        used = 0;
        if (poles % 2 == 1) set (used++, isHigh ? S::high1 : S::low1, 1);
        const auto most = 1.0f + 22.0f * sharp; // the sharpest pair of a flat (Butterworth) row does the ringing
        for (int i = 0; i < poles / 2; ++i)
        {
            const auto turnOf = poles % 2 == 1 ? pi * (float) (i + 1) / (float) poles : pi * (float) (2 * i + 1) / (float) (2 * poles);
            const auto q = 0.5f / std::cos (turnOf);
            set (used++, isHigh ? S::high : S::low, i == poles / 2 - 1 ? q * most : q);
        }
        if (poles == 1) set (used++, S::bell, 2.0f, 1.0f + 6.0f * res); // one pole can't ring, so it gets a peak
        gain = 1.0f / std::sqrt (poles == 1 ? 1.0f + 1.5f * res : std::sqrt (most));
        return;
    }
    const auto q = 0.7f + 24.0f * sharp;
    used = 1;
    switch (kind)
    {
        case band12:    set (0, S::band, q); gain = std::pow (q, 0.3f); break;
        case band24:    used = 2; set (0, S::band, q); set (1, S::band, q); gain = std::pow (q, 0.35f); break;
        case notch12:   set (0, S::notch, 0.35f + 6.0f * sharp); break;
        case notch24:   used = 2; for (int i : { 0, 1 }) sections[(size_t) i].set (S::notch, hz * (i == 0 ? 0.88f : 1.136f), 0.35f + 6.0f * sharp, 1.0f, rate); break;
        case peak:      set (0, S::bell, 0.5f * std::pow (30.0f, 1.0f - shape), times (24.0f * res)); gain = times (-6.0f * res); break;
        case dip:       set (0, S::notch, 0.35f); used = 1; set (0, S::bell, 0.4f * std::pow (20.0f, 1.0f - shape) * times (-30.0f * res), times (-30.0f * res)); break;
        case lowShelf:  set (0, S::lowShelf, 0.6f + 2.0f * sharp, times (48.0f * (shape - 0.5f))); gain = times (-16.0f * std::max (0.0f, shape - 0.5f)); break;
        case highShelf: set (0, S::highShelf, 0.6f + 2.0f * sharp, times (48.0f * (shape - 0.5f))); gain = times (-16.0f * std::max (0.0f, shape - 0.5f)); break;
        case tilt:
            used = 2; set (0, S::lowShelf, 0.5f + 1.5f * sharp, times (-30.0f * (shape - 0.5f))); set (1, S::highShelf, 0.5f + 1.5f * sharp, times (30.0f * (shape - 0.5f)));
            gain = times (-12.0f * std::abs (shape - 0.5f));
            break;
        default:        used = 2; set (0, S::allPass, 0.4f + 6.0f * sharp); set (1, S::allPass, 0.4f + 6.0f * sharp); break;
    }
}

void Core::tuneSeveral()
{
    using S = Section;
    const auto sharp = res * res, q = 1.0f + 24.0f * sharp;
    const auto set = [&] (int i, S::Shape what, float f, float sharpness, float v = 1.0f) { sections[(size_t) i].set (what, std::min (f, 20000.0f), sharpness, v, rate); };
    const auto apart = std::exp2 (0.15f + 2.35f * shape);
    std::fill (weights.begin(), weights.end(), 0.0f); // all nothing: one after the other
    switch (now->kind)
    {
        case twoPeaks:   used = 2; set (0, S::band, hz / apart, q); set (1, S::band, hz * apart, q); weights[0] = weights[1] = std::pow (q, 0.35f); break;
        case threePeaks: used = 3; set (0, S::band, hz / apart, q); set (1, S::band, hz, q); set (2, S::band, hz * apart, q); for (int i = 0; i < 3; ++i) weights[(size_t) i] = 0.9f * std::pow (q, 0.35f); break;
        case octaves:
            used = 5;
            for (int i = 0; i < 5; ++i)
            {
                const auto f = hz * std::exp2 ((float) i);
                set (i, S::band, f, 2.0f * q);
                weights[(size_t) i] = f > 16000.0f ? 0.0f : std::pow (q, 0.4f) * std::pow (0.25f + 0.95f * shape, (float) i);
            }
            break;
        case peaksLow:   used = 3; set (0, S::low, hz, 0.54f); set (1, S::low, hz, 1.31f * (1.0f + 7.0f * sharp)); set (2, S::bell, hz / (apart * apart), 3.0f, 1.0f + 6.0f * res); gain = 1.0f / (1.0f + 1.6f * res); break;
        case window:     used = 4; for (int i : { 0, 1 }) { const auto k = (i == 0 ? 0.54f : 1.31f) * (i == 1 ? 1.0f + 5.0f * sharp : 1.0f); set (i, S::high, hz / apart, k); set (i + 2, S::low, hz * apart, k); } gain = 1.0f / (1.0f + 0.8f * res); break;
        case outside:    used = 2; set (0, S::low, hz / apart, 0.6f + 6.0f * sharp); set (1, S::high, hz * apart, 0.6f + 6.0f * sharp); weights[0] = weights[1] = 1.0f / (1.0f + 1.2f * res); break;
        default:
        {
            used = now->kind == twoNotches ? 2 : now->kind == fourNotches ? 4 : 8;
            const auto gap = 0.35f + 2.2f * shape * (used == 2 ? 1.0f : used == 4 ? 0.6f : 0.4f); // octaves from one to the next
            for (int i = 0; i < used; ++i)
            {
                const auto f = hz * std::exp2 (gap * ((float) i - 0.5f * (float) (used - 1)));
                if (f < 20000.0f && f > 20.0f) set (i, S::notch, f, (1.1f + 5.0f * sharp) / gap); else sections[(size_t) i].set (S::through, 1000, 1, 1, rate);
            }
            break;
        }
    }
}

void Core::tuneVoice()
{
    using S = Section;
    // The whole way of the cutoff that is any use for a mouth goes from one vowel to the next
    const auto at = 4.0f * limited (std::log2 (hz / 150.0f) / 5.0f, 0.0f, 1.0f);
    const auto from = std::min (3, (int) at);
    const auto size = std::exp2 (1.2f * (0.5f - shape)); // a bigger mouth is lower
    const auto who = now->kind == choir ? 1 : now->kind == overtone ? 0 : now->kind;
    const auto formant = [&] (int person, int n) { return std::exp2 (std::log2 (vowels[person][from][n]) + (at - (float) from) * std::log2 (vowels[person][from + 1][n] / vowels[person][from][n])); };
    static constexpr float loud[] { 1.0f, 0.7f, 0.35f };
    const auto q = 4.0f + 22.0f * res * res;
    plain = 0.03f;
    if (now->kind == overtone)
    {
        used = 4;
        for (int n = 0; n < 3; ++n) { sections[(size_t) n].set (S::band, vowels[0][0][n], 5.0f, 1.0f, rate); weights[(size_t) n] = 1.3f * shape * loud[n]; }
        const auto whistle = 8.0f + 70.0f * res * res;
        sections[3].set (S::band, hz, whistle, 1.0f, rate); weights[3] = 1.2f * std::pow (whistle, 0.3f);
        return;
    }
    used = 0;
    const auto mouths = now->kind == choir ? 4 : 1;
    for (int m = 0; m < mouths; ++m)
    {
        // Each of the choir is a little bigger or smaller than the next, and sways
        const auto sway = mouths == 1 ? 1.0f : std::exp2 (0.22f * ((float) m - 1.5f) + 0.07f * std::sin (2.0f * pi * (drift * (1.0f + 0.23f * (float) m) + 0.31f * (float) m)));
        const auto person = mouths == 1 ? who : m < 2 ? 0 : 1;
        for (int n = 0; n < 3; ++n)
        {
            sections[(size_t) used].set (S::band, std::min (16000.0f, formant (person, n) * size * sway), q * (1.0f + 0.5f * (float) n), 1.0f, rate);
            weights[(size_t) used++] = loud[n] * std::pow (q, 0.3f) / std::sqrt ((float) mouths) * (n == 1 ? -1.0f : 1.0f); // turned round, there is no hole between the first two
        }
    }
}

void Core::tuneBank()
{
    const auto seconds = 0.03f * std::pow (200.0f, res), bright = 1.6f - 1.7f * shape;
    used = partials;
    for (int i = 0; i < partials; ++i)
    {
        const auto ratio = rings[now->kind][i], f = hz * ratio;
        const auto isIn = ratio > 0.0f && f < std::min (18000.0f, 0.45f * rate);
        weights[(size_t) i] = 0.0f;
        if (! isIn) { sections[(size_t) i].set (Section::through, 1000, 1, 1, rate); continue; }
        const auto q = std::max (0.7f, pi * f * seconds / (6.9f * std::pow (std::max (1.0f, ratio), 0.7f)));
        sections[(size_t) i].set (Section::band, f, q, 1.0f, rate);
        weights[(size_t) i] = std::pow (std::max (1.0f, ratio), -std::max (0.0f, bright)) * std::pow (q, 0.42f) * (i % 2 == 0 ? 1.0f : -1.0f);
    }
}

void Core::tuneLadder()
{
    const auto kind = now->kind;
    const auto set = [this] (float a, float b, float c, float d, float e) { mix[0] = a; mix[1] = b; mix[2] = c; mix[3] = d; mix[4] = e; };
    clip = kind < smooth24 ? 0 : kind < five24 ? 1 : kind == five24 ? 2 : 3; // where it overloads; see tickLadder()
    feedback = 4.15f * res;
    push = 1.2f;
    auto bass = shape;
    switch (kind)
    {
        case ladder24:   set (0, 0, 0, 0, 1); break;
        case ladder18:   set (0, 0, 0, 1, 0); break;
        case ladder12:   set (0, 0, 1, 0, 0); break;
        case ladder6:    set (0, 1, 0, 0, 0); break;
        case ladderBand: set (0, 0, 4, -8, 4); break;
        case ladderHigh: set (1, -4, 6, -4, 1); break;
        case smooth24:   set (0, 0, 0, 0, 1); push = 0.8f; break;
        case smooth12:   set (0, 0, 1, 0, 0); push = 0.8f; break;
        case five24:     set (0, 0, 0, 0, 1); push = 1.6f; break;
        case broad24:
        {
            // From one output to the next
            const auto at = 1.0f + 3.0f * shape; const auto i = std::min (3, (int) at);
            set (0, 0, 0, 0, 0); mix[i] = 1.0f - (at - (float) i); mix[i + 1] = at - (float) i;
            bass = 0.3f;
            break;
        }
        default:
            for (int i = 0; i < 5; ++i) mix[i] = mixedModes[kind - mixed0].m[i];
            push = 0.3f + 4.0f * shape * shape;
            bass = 0.25f;
            break;
    }
    lift = 1.0f + bass * feedback; // resonance takes away the lows, as it does in the circuit; this gives some of them back
    gain = 1.0f / (1.0f + 0.35f * bass * feedback) / push;
}

void Core::tuneTwoPole()
{
    const auto kind = now->kind;
    const auto set = [this] (float low, float band, float high) { mix[0] = low; mix[1] = band; mix[2] = high; };
    damping = 2.0f;
    bendBand = bendLow = 0.0f;
    bendLoop = 1.0f;
    clip = round;
    push = 1.0f;
    lift = 1.0f;
    switch (kind)
    {
        // Two poles in a loop whose diodes clip: beyond the edge it sings, and what goes in fights with it
        case scream35Low: case scream35High: case scream35Band:
            feedback = 2.15f * res; clip = lopsided; bendLoop = 0.7f + 3.0f * shape;
            push = 1.0f + 1.5f * shape;
            if (kind == scream35Low) set (1, 0, 0); else if (kind == scream35High) set (0, 0, 1); else set (0, 1.4f, 0);
            break;
        case sweep: case sweepBand:
            damping = 1.7f; feedback = 1.68f * res; bendLoop = 0.6f; bendBand = 0.3f;
            if (kind == sweep) set (std::min (1.0f, 2.0f - 2.0f * shape), 0, std::min (1.0f, 2.0f * shape));
            else { set (0, 1.2f, 0); push = 1.0f + 3.0f * shape * shape; }
            break;
        case brightLow: case brightBand: case brightHigh:
            damping = 1.8f; feedback = 2.0f * res; clip = hard; bendLoop = 0.5f + 1.5f * shape; push = 1.0f + shape;
            if (kind == brightLow) set (1, 0.15f, 0); else if (kind == brightBand) set (0, 1.3f, 0); else set (0, 0.15f, 1);
            break;
        case chipLow: case chipBand: case chipHigh:
            damping = 1.6f; feedback = 1.55f * res; clip = dirty; bendLoop = 1.0f; bendBand = 0.5f + 3.5f * shape; bendLow = 0.4f + 2.5f * shape; push = 1.0f + 1.5f * shape;
            if (kind == chipLow) set (1, 0, 0); else if (kind == chipBand) set (0, 1.2f, 0); else set (0, 0, 1);
            break;
        case harshLow: case harshBand:
            damping = 1.5f; feedback = 1.6f * res; clip = hard; bendLoop = 1.2f; bendBand = 1.0f + 5.0f * shape; bendLow = 1.0f + 3.0f * shape; push = 1.4f + 2.0f * shape;
            if (kind == harshLow) set (1, 0, 0); else set (0, 1.2f, 0);
            break;
        case warpCutoff:
            damping = 1.5f; feedback = 1.45f * res; bendBand = bendLow = 14.0f * shape * shape + 0.5f; bendLoop = 0.3f; set (1, 0, 0);
            break;
        case warpResonance:
            damping = 1.6f + 1.0f * shape; feedback = damping * 1.03f * res; bendLoop = 1.0f + 14.0f * shape * shape; set (1, 0, 0);
            break;
    }
    gain = 1.0f / std::pow (push, 0.8f);
}

//==============================================================================
float Core::tickLadder (float x)
{
    // Four stages in a loop without a delay. What each lets through is taken from a sample ago, so that the rest can be solved.
    x *= push * lift;
    float n[4], d[4]; // of each stage: how much of what comes to it goes in, and how much of itself comes out
    auto r = feedback;
    if (clip == 0) // transistors: a stage hears a rounded version of the one before
    {
        n[0] = ease (x - r * held[3]);
        for (int i = 0; i < 3; ++i) d[i] = n[i + 1] = ease (held[i]);
        d[3] = ease (held[3]);
    }
    else if (clip == 1 || clip == 2) // amplifiers: a stage rounds the difference between its two sides
    {
        const auto size = clip == 1 ? 0.7f : 1.0f;
        r *= ease ((clip == 1 ? 1.5f : 1.3f) * held[3]);
        auto before = x - r * held[3];
        for (int i = 0; i < 4; ++i) { n[i] = d[i] = ease (size * (before - held[i])); before = held[i]; }
    }
    else // only the loop rounds, and what is sent in
    {
        r *= ease (0.8f * held[3]);
        for (int i = 0; i < 4; ++i) n[i] = d[i] = 1.0f;
        n[0] = d[0] = ease (0.4f * (x - r * held[3] - held[0]));
    }

    float c[4], through = 1.0f, from = 0.0f;
    for (int i = 0; i < 4; ++i)
    {
        c[i] = 1.0f / (1.0f + g * d[i]);
        from = c[i] * (s[i] + g * n[i] * from);
        through *= g * n[i] * c[i];
    }
    const auto last = (from + through * x) / (1.0f + r * through);
    const auto in = x - r * last;
    auto out = mix[0] * in, y = in;
    for (int i = 0; i < 4; ++i)
    {
        y = c[i] * (s[i] + g * n[i] * y);
        s[i] = 2.0f * y - s[i];
        held[i] = y;
        out += mix[i + 1] * y;
    }
    return out * gain;
}

float Core::tickDiode (float x)
{
    // Four stages that lean on each other: each current runs through the difference between two neighbours
    x *= push * lift;
    const float half[4] { now->kind == 0 ? 1.0f : 0.5f, 0.5f, 0.5f, 0.5f };
    const auto k = feedback / (1.0f + damp);
    float t[5] { ease (0.8f * (x - k * (held[3] - s[4]))), ease (held[0] - held[1]), ease (held[1] - held[2]), ease (held[2] - held[3]), ease (held[3]) };

    // The stages as a row of equations, solved for what was there and for what comes in
    float up[4], was[4], now4[4];
    for (int i = 0; i < 4; ++i)
    {
        const auto a = i > 0 ? g * half[i] * t[i] : 0.0f, c = g * half[i] * t[i + 1];
        const auto middle = 1.0f + a + c;
        const auto under = i > 0 ? middle - a * up[i - 1] : middle;
        up[i] = c / under;
        was[i] = (s[i] + (i > 0 ? a * was[i - 1] : 0.0f)) / under;
        now4[i] = (i == 0 ? g * half[0] * t[0] : a * now4[i - 1]) / under;
    }
    const auto in = (x - k * (was[3] - s[4])) / (1.0f + k * now4[3]);
    float y[4];
    for (int i = 3; i >= 0; --i) y[i] = was[i] + now4[i] * in + (i < 3 ? up[i] * y[i + 1] : 0.0f);
    for (int i = 0; i < 4; ++i) { s[i] = 2.0f * y[i] - s[i]; held[i] = y[i]; }
    const auto low = (s[4] + damp * y[3]) / (1.0f + damp);
    s[4] = 2.0f * low - s[4];
    return y[3] / push;
}

float Core::tickTwoPole (float x)
{
    x *= push;
    const auto a = g * (bendBand > 0.0f ? lets (clip, bendBand * held[2]) : 1.0f), b = g * (bendLow > 0.0f ? lets (clip, bendLow * held[1]) : 1.0f);
    const auto isBent = now->kind == warpResonance;
    const auto k = damping - feedback * (isBent ? 1.0f / (1.0f + bendLoop * std::abs (held[1])) : lets (clip, bendLoop * feedback * held[1]));
    const auto high = (x - (k + b) * s[0] - s[1]) / (1.0f + a * (k + b));
    const auto band = s[0] + a * high, low = s[1] + b * band;
    s[0] = 2.0f * band - s[0];
    s[1] = 2.0f * low - s[1];
    held[0] = low; held[1] = band; held[2] = high;
    return gain * (mix[0] * low + mix[1] * band + mix[2] * high);
}

float Core::lineAt (float d) const
{
    // Through four points, which keeps the highs while it moves
    const auto i = (int) d;
    const auto f = d - (float) i;
    const auto at = [&] (int k) { return line[(size_t) ((place - k) & mask)]; };
    const auto a = at (i - 1), b = at (i), c = at (i + 1), e = at (i + 2);
    return b + 0.5f * f * (c - a + f * (2.0f * a - 5.0f * b + 4.0f * c - e + f * (3.0f * (b - c) + e - a)));
}

float Core::tickComb (float x)
{
    // What is read now was written a sample ago at the latest; the rounding of the highs takes its own time, which the delay makes up for
    const auto late = std::max (1.0f, delay - 1.0f - (now->kind <= hollow ? std::min (0.6f * delay, (1.0f - damp) / damp) : 0.0f));
    const auto echo = lineAt (late);
    damped += damp * (echo - damped);
    const auto isRound = now->kind <= hollow;
    const auto sign = now->kind == hollow || now->kind == hollowNotches ? -1.0f : 1.0f;
    place = (place + 1) & mask;
    line[(size_t) place] = soft (0.25f * (x + (isRound ? sign * feedback : -feedback) * damped)) * 4.0f; // can't run away
    return isRound ? gain * line[(size_t) place] : gain * (x + sign * damped);
}

float Core::tickPhaser (float x)
{
    auto y = soft (x + feedback * back);
    for (int i = 0; i < used; ++i) y = sections[(size_t) i].tick (y);
    back = y;
    return 0.6f * (x + y);
}

float Core::tick (float x)
{
    switch (now->engine)
    {
        case Engine::fsm: case Engine::clean:
            for (int i = 0; i < used; ++i) x = sections[(size_t) i].tick (x);
            return x * gain;

        case Engine::several: case Engine::voice: case Engine::bank:
        {
            if (now->engine == Engine::several && weights[0] == 0.0f)
            {
                for (int i = 0; i < used; ++i) x = sections[(size_t) i].tick (x);
                return x * gain;
            }
            auto sum = plain * x;
            for (int i = 0; i < used; ++i) if (weights[(size_t) i] != 0.0f) sum += weights[(size_t) i] * sections[(size_t) i].tick (x);
            return sum;
        }

        case Engine::ladder:  return tickLadder (x);
        case Engine::diode:   return tickDiode (x);
        case Engine::twoPole: return tickTwoPole (x);
        case Engine::comb:    delay += (delayTo - delay) * 0.02f; return tickComb (x);
        case Engine::phaser:  return tickPhaser (x);

        case Engine::gate:
        {
            // A lamp that lights a light-dependent resistor: quick to open, slower the darker it gets
            const auto lit = 1.0f - std::exp (-9.0f * std::abs (x));
            open += (lit - open) * (lit > open ? rise : fall * (0.25f + 0.75f * open));
            const auto way = open * open, t = g * (0.01f + 0.99f * way);
            const auto k = 2.0f - feedback * ease (1.5f * held[1]);
            const auto band = (s[0] + t * (x - s[1])) / (1.0f + t * (t + k)), low = s[1] + t * band;
            s[0] = 2.0f * band - s[0]; s[1] = 2.0f * low - s[1]; held[1] = band;
            return 1.3f * low * open;
        }

        case Engine::bend:
        {
            const auto t = std::min (6.0f, g * std::exp2 (push * soft (2.0f * held[1])));
            const auto band = (s[0] + t * (x - s[1])) / (1.0f + t * (t + damping)), low = s[1] + t * band;
            s[0] = 2.0f * band - s[0]; s[1] = 2.0f * low - s[1]; held[1] = soft (0.5f * band) * 2.0f;
            return low / (1.0f + 0.8f * res);
        }

        case Engine::scream:
        {
            const auto in = soft (push * (x + feedback * held[1])) ;
            const auto band = (s[0] + g * (in - s[1])) / (1.0f + g * (g + damping)), low = s[1] + g * band;
            s[0] = 2.0f * band - s[0]; s[1] = 2.0f * low - s[1]; held[1] = band - 0.3f * low;
            return low / (0.6f + 0.4f * std::sqrt (push));
        }

        case Engine::hold:
            turn += step;
            if (turn >= 1.0f)
            {
                seed = seed * 1664525u + 1013904223u;
                turn = std::min (0.95f, turn - 1.0f + 0.9f * shape * ((float) (seed >> 8) / 16777216.0f)); // some come early
                back = keep;
                keep = soft (x - feedback * back);
            }
            return keep;

        case Engine::ring:
        {
            turn += step; if (turn >= 1.0f) turn -= 1.0f;
            const auto tone = soft (push * std::sin (2.0f * pi * turn)) / soft (push);
            return x * (1.0f - shape + 1.3f * shape * tone);
        }

        case Engine::fold: return gain * sections[0].tick (std::sin (push * x) / std::pow (push, 0.45f));

        case Engine::coarse:
        {
            const auto rounded = [this] (float v) { return std::round (limited (v, -4.0f, 4.0f) * push) / push; };
            const auto high = x - (damping + g) * rounded (s[0]) - rounded (s[1]);
            const auto t = high / (1.0f + g * (g + damping)), band = s[0] + g * t, low = s[1] + g * band;
            s[0] = limited (2.0f * band - s[0], -8.0f, 8.0f); s[1] = limited (2.0f * low - s[1], -8.0f, 8.0f);
            return rounded (low) / (1.0f + 0.8f * res);
        }
    }
    return x;
}

void Core::run (float* x, int n)
{
    if (now->engine == Engine::voice) drift += 0.17f * (float) n / rate; // how fast the choir sways
    if (drift > 100.0f) drift -= 100.0f;
    isFresh = false;
    for (int i = 0; i < n; ++i)
    {
        const auto y = level * tick (x[i]);
        // As it is below full scale; beyond that it is rounded off, so that no resonance can be too much for the ears
        const auto a = std::abs (y);
        x[i] = a <= 1.0f ? y : std::copysign (1.0f + soft (a - 1.0f), y);
    }
}

} // namespace ek::filters
