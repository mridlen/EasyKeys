#include "Filter.h"
#include "FilterModels.h"

// Ready-made settings for the Filter

namespace ek
{
namespace
{
enum { onlyA, oneAfterOther, sideBySide, leftAndRight, morph };
enum { sine, triangle, up, down, square, steps, wander };
enum { freely, bars2, bar, half, quarterDotted, quarter, quarterTriplet, eighthDotted, eighth, eighthTriplet, sixteenth };

struct Ready
{
    const char* name;
    const char* model;
    float cutoff, resonance, shape;
    Module::Settings more {};
    const char* second = nullptr; // filter B's model
};

/** Those that are for what they do, rather than for a model. */
const std::vector<Ready>& everyday()
{
    static const std::vector<Ready> list {
        { "Low Cut",             "high24", 90, 0, 0.5f },
        { "High Cut",            "low24", 7000, 0, 0.5f },
        { "Low and High Cut",    "low12", 6000, 0, 0.5f, { { "routing", oneAfterOther }, { "cutoffB", 140 } }, "high12" },
        { "Telephone",           "low24", 2900, 0.25f, 0.5f, { { "routing", oneAfterOther }, { "cutoffB", 450 }, { "resonanceB", 0.2f }, { "drive", 9 } }, "high24" },
        { "Next Room",           "low24", 420, 0.1f, 0.5f },
        { "Under Water",         "low36", 500, 0.35f, 0.5f, { { "wave", wander }, { "rate", 0.7f }, { "amount", 0.5f }, { "stereo", 0.6f } } },
        { "Old Radio",           "fsm-plain", 1500, 0.25f, 0.4f, { { "drive", 15 } } },
        { "DJ Low-pass",         "low24", 20000, 0.3f, 0.5f },
        { "DJ High-pass",        "high24", 20, 0.3f, 0.5f },
    };
    return list;
}

const std::vector<Ready>& moving()
{
    static const std::vector<Ready> list {
        { "Auto-Wah",            "patch-low", 380, 0.55f, 0.3f, { { "touch", 3.2f }, { "sense", 14 }, { "attack", 6 }, { "release", 160 } } },
        { "Auto-Wah, Upside Down", "sweep", 2600, 0.6f, 0, { { "touch", -3 }, { "sense", 14 }, { "attack", 6 }, { "release", 220 } } },
        { "Slow Tide",           "ladder24", 900, 0.35f, 0.6f, { { "rate", 0.07f }, { "amount", 1.8f }, { "stereo", 0.4f } } },
        { "Sixteenths",          "low24", 1100, 0.4f, 0.5f, { { "wave", square }, { "follow", eighth }, { "amount", 1.6f } } },
        { "Dice",                "fsm-hisquelch", 900, 0.45f, 0.4f, { { "wave", steps }, { "follow", sixteenth }, { "amount", 1.7f }, { "stereo", 0.3f } } },
        { "Pump",                "smooth24", 2200, 0.1f, 0.5f, { { "wave", up }, { "follow", quarter }, { "amount", 2 } } },
        { "Falling Quarters",    "acid", 900, 0.75f, 0.5f, { { "wave", down }, { "follow", quarter }, { "amount", 2.2f } } },
        { "Long Riser",          "ladder24", 600, 0.5f, 0.5f, { { "wave", up }, { "rate", 0.12f }, { "amount", 3 } } },
        { "Side to Side",        "band12", 1000, 0.25f, 0.5f, { { "rate", 0.25f }, { "amount", 1.5f }, { "stereo", 1 } } },
        { "Low One Side, High the Other", "low24", 900, 0.3f, 0.5f, { { "routing", leftAndRight }, { "cutoffB", 900 }, { "resonanceB", 0.3f }, { "rate", 0.2f }, { "amount", 1.2f } }, "high24" },
        { "From Vowel to Bell",  "man", 700, 0.5f, 0.5f, { { "level", -6 }, { "routing", morph }, { "cutoffB", 440 }, { "resonanceB", 0.4f }, { "rate", 0.15f }, { "morphing", 100 } }, "bell" },
        { "Two Squelches",       "acid", 600, 0.7f, 0.5f, { { "routing", sideBySide }, { "cutoffB", 1500 }, { "resonanceB", 0.6f }, { "touch", 2.5f }, { "rate", 0.3f }, { "amount", 0.8f } }, "patch-low" },
        { "Ladder and Comb",     "ladder24", 1800, 0.3f, 0.5f, { { "routing", oneAfterOther }, { "cutoffB", 220 }, { "resonanceB", 0.5f }, { "keys", 100 }, { "rate", 0.1f }, { "amount", 0.6f } }, "comb-ring" },
        { "Whistle Along",       "ladder24", 1046.5f, 0.97f, 0.7f, { { "keys", 100 }, { "mix", 0.6f } } },
    };
    return list;
}

/** Those that the notes move. */
const std::vector<Ready>& played()
{
    static const std::vector<Ready> list {
        { "Every Note Plucked",  "ladder24", 350, 0.35f, 0.6f, { { "envAmount", 4 }, { "envAttack", 2 }, { "envDecay", 350 }, { "envSustain", 0.1f }, { "envRelease", 250 }, { "keys", 50 } } },
        { "Brass Swell",         "smooth24", 500, 0.15f, 0.5f, { { "envAmount", 3 }, { "envAttack", 90 }, { "envDecay", 700 }, { "envSustain", 0.6f }, { "envRelease", 300 } } },
        { "Acid by the Note",    "acid", 320, 0.8f, 0.5f, { { "envAmount", 3.2f }, { "envAttack", 2 }, { "envDecay", 260 }, { "envSustain", 0 }, { "envVelocity", 0.8f }, { "drive", 6 } } },
        { "Slow Bloom",          "low24", 400, 0.25f, 0.5f, { { "envTrigger", 1 }, { "envAmount", 4 }, { "envAttack", 2500 }, { "envDecay", 3000 }, { "envSustain", 0.6f }, { "envRelease", 1500 } } },
        { "Closes on Each Note", "low24", 5000, 0.3f, 0.5f, { { "envAmount", -3.5f }, { "envAttack", 2 }, { "envDecay", 500 }, { "envSustain", 0 } } },
        { "Thin, Then Full",     "high24", 60, 0.25f, 0.5f, { { "envAmount", 4 }, { "envAttack", 1 }, { "envDecay", 600 }, { "envSustain", 0 } } },
        { "Says Something",      "man", 600, 0.5f, 0.2f, { { "routing", morph }, { "blend", 0 }, { "cutoffB", 900 }, { "resonanceB", 0.4f }, { "envMorph", 100 }, { "envAttack", 40 }, { "envDecay", 500 }, { "envSustain", 0 }, { "envVelocity", 0.2f } }, "low24" },
        { "Struck by the Sound", "patch-low", 350, 0.5f, 0.3f, { { "envTrigger", 2 }, { "envAmount", 3.2f }, { "envAttack", 4 }, { "envDecay", 280 }, { "envSustain", 0.1f }, { "sense", 14 } } },
    };
    return list;
}

const std::vector<Ready>& ofModels()
{
    static const std::vector<Ready> list {
        { "Three-headed",        "fsm-multipeak", 2400, 0.55f, 0.4f },
        { "Parting Peaks",       "fsm-separated", 1300, 0.4f, 0.4f, { { "rate", 0.12f }, { "amount", 1 } } },
        { "Squelch Machine",     "fsm-hisquelch", 800, 0.65f, 0.4f, { { "touch", 2.5f }, { "release", 140 } } },
        { "Needle",              "fsm-skulld", 1200, 0.5f, 0.4f, { { "rate", 0.2f }, { "amount", 1.2f } } },
        { "An Octave of Peaks",  "fsm-twinpeaks", 1500, 0.55f, 0.4f },
        { "Killer Bass",         "fsm-killah", 500, 0.6f, 0.4f, { { "drive", 9 }, { "touch", 1.8f } } },
        { "Flat and Fat",        "fsm-phlatt4", 1400, 0.5f, 0.4f },
        { "Bitten",              "fsm-phlatt2", 1700, 0.6f, 0.4f, { { "rate", 0.15f }, { "amount", 1.3f } } },
        { "Up Front",            "fsm-frontflt", 1600, 0.4f, 0.4f },
        { "Laser",               "fsm-laserone", 1100, 0.6f, 0.4f, { { "wave", down }, { "rate", 3 }, { "amount", 1.6f } } },
        { "Nearly FM",           "fsm-fmish", 1900, 0.35f, 0.4f, { { "touch", 1.5f } } },
        { "Notch Parade",        "fsm-notchez", 1000, 0.5f, 0.4f, { { "rate", 0.1f }, { "amount", 1.8f }, { "stereo", 0.5f } } },
        { "Relax",               "fsm-relaxed", 350, 0.3f, 0.4f },
        { "Plain Middle",        "fsm-plain", 900, 0.35f, 0.4f },
        { "Bat Signal",          "fsm-batguy", 2400, 0.4f, 0.4f, { { "rate", 0.3f }, { "amount", 1 } } },
        { "Ee Ah Oh",            "fsm-vocal1", 1050, 0.3f, 0.4f, { { "rate", 0.35f }, { "amount", 2.5f } } },
        { "Ah Eh Ee",            "fsm-vocal2", 1050, 0.3f, 0.4f, { { "touch", 3 }, { "attack", 40 }, { "release", 400 } } },

        { "Fat Ladder",          "ladder24", 700, 0.35f, 0.7f, { { "drive", 9 } } },
        { "Ladder, a Rung Off",  "ladder18", 900, 0.5f, 0.6f },
        { "Half a Ladder",       "ladder12", 1000, 0.45f, 0.5f, { { "touch", 1.5f } } },
        { "First Rung",          "ladder6", 800, 0.5f, 0.5f },
        { "Between the Rungs",   "ladder-band", 900, 0.5f, 0.5f, { { "rate", 0.2f }, { "amount", 1 } } },
        { "Above the Ladder",    "ladder-high", 500, 0.45f, 0.4f },
        { "Acid Line",           "acid", 450, 0.8f, 0.5f, { { "drive", 12 }, { "touch", 2.6f }, { "attack", 1.5f }, { "release", 120 } } },
        { "Rubber Suitcase",     "suitcase", 800, 0.7f, 0.5f, { { "rate", 0.15f }, { "amount", 1.4f } } },
        { "Scream for Me",       "patch-low", 900, 0.85f, 0.7f, { { "drive", 9 }, { "touch", 1.5f } } },
        { "Thin Scream",         "patch-high", 700, 0.8f, 0.6f },
        { "Scream in a Pipe",    "patch-band", 1100, 0.7f, 0.6f, { { "rate", 0.4f }, { "amount", 0.8f } } },
        { "Californian Sweep",   "sweep", 1000, 0.5f, 0.5f, { { "rate", 0.1f }, { "amount", 1.6f } } },
        { "Californian Middle",  "sweep-band", 900, 0.5f, 0.3f },
        { "Big Brass",           "broad", 700, 0.2f, 1, { { "touch", 2.4f }, { "attack", 60 }, { "release", 350 } } },
        { "Silk",                "smooth24", 1500, 0.2f, 0.6f, { { "rate", 0.3f }, { "amount", 0.3f }, { "stereo", 0.7f } } },
        { "Half Silk",           "smooth12", 1600, 0.4f, 0.5f },
        { "Five Warm Voices",    "five", 1000, 0.35f, 0.5f, { { "touch", 1.6f } } },
        { "Wide Open and Wild",  "bright-low", 1400, 0.8f, 0.5f },
        { "Wild Nose",           "bright-band", 1000, 0.65f, 0.5f, { { "touch", 2 } } },
        { "Wild Edge",           "bright-high", 600, 0.75f, 0.5f },
        { "Wasp in a Jar",       "chip-low", 1000, 0.7f, 0.6f, { { "drive", 6 } } },
        { "Wasp in a Pipe",      "chip-band", 1200, 0.6f, 0.6f },
        { "Wasp on a Wire",      "chip-high", 700, 0.6f, 0.6f },
        { "Tractor",             "harsh-low", 700, 0.75f, 0.6f, { { "drive", 6 } } },
        { "Siren",               "harsh-band", 1500, 0.8f, 0.4f, { { "rate", 0.5f }, { "amount", 1 } } },
        { "Bongo Gate",          "gate", 2200, 0.25f, 0.3f },

        { "One Stage",           "mix-low1", 700, 0.4f, 0.4f },
        { "Two Stages",          "mix-low2", 900, 0.45f, 0.4f },
        { "Three Stages",        "mix-low3", 1000, 0.45f, 0.4f },
        { "Four Stages",         "mix-low4", 1100, 0.45f, 0.4f },
        { "Lighter",             "mix-high1", 400, 0.3f, 0.3f },
        { "Lighter Still",       "mix-high2", 400, 0.4f, 0.3f },
        { "Hardly There",        "mix-high3", 500, 0.45f, 0.3f },
        { "Wide Middle",         "mix-band2", 900, 0.35f, 0.4f },
        { "Narrow Middle",       "mix-band4", 900, 0.45f, 0.4f },
        { "Ringing Hole",        "mix-notch", 1000, 0.6f, 0.3f, { { "rate", 0.2f }, { "amount", 1.5f } } },
        { "Swirl",               "mix-phase", 800, 0.55f, 0.3f, { { "rate", 0.25f }, { "amount", 1.6f }, { "mix", 0.5f } } },
        { "Lopsided",            "mix-high2low1", 800, 0.4f, 0.4f },
        { "More Lopsided",       "mix-high3low1", 900, 0.45f, 0.4f },
        { "Dark Hole",           "mix-notchlow1", 900, 0.5f, 0.3f, { { "rate", 0.15f }, { "amount", 1.2f } } },
        { "Dark Swirl",          "mix-phaselow1", 900, 0.5f, 0.3f, { { "rate", 0.3f }, { "amount", 1.4f } } },

        { "Take the Edge Off",   "low6", 3000, 0, 0.5f },
        { "Soft Top",            "low12", 2500, 0.1f, 0.5f },
        { "Rounder",             "low18", 2000, 0.2f, 0.5f },
        { "Dark",                "low24", 900, 0.15f, 0.5f },
        { "Darker",              "low36", 800, 0.15f, 0.5f },
        { "A Wall Above",        "low48", 1500, 0.1f, 0.5f },
        { "A Little Less Bass",  "high6", 200, 0, 0.5f },
        { "Less Bass",           "high12", 200, 0.1f, 0.5f },
        { "Room for the Bass Player", "high18", 180, 0.1f, 0.5f },
        { "Thin",                "high24", 500, 0.2f, 0.5f },
        { "Thinner",             "high36", 700, 0.2f, 0.5f },
        { "A Wall Below",        "high48", 300, 0.05f, 0.5f },
        { "Only the Middle",     "band12", 800, 0.1f, 0.5f },
        { "Through a Tube",      "band24", 900, 0.25f, 0.5f },
        { "A Hole",              "notch", 800, 0.1f, 0.5f },
        { "A Bigger Hole",       "notch2", 800, 0.1f, 0.5f },
        { "Presence",            "peak", 2800, 0.35f, 0.7f },
        { "Less Honk",           "dip", 600, 0.3f, 0.6f },
        { "More Body",           "lowshelf", 220, 0, 0.62f },
        { "More Air",            "highshelf", 5000, 0, 0.62f },
        { "Darker by a Tilt",    "tilt", 900, 0, 0.3f },
        { "Half a Turn",         "allpass", 900, 0.2f, 0.5f, { { "mix", 0.5f }, { "rate", 0.2f }, { "amount", 2 } } },

        { "Two Heads",           "two-peaks", 900, 0.45f, 0.4f, { { "rate", 0.15f }, { "amount", 1 } } },
        { "Three Heads",         "three-peaks", 900, 0.45f, 0.5f },
        { "Organ Loft",          "octave-peaks", 262, 0.45f, 0.5f, { { "level", -6 }, { "keys", 100 } } },
        { "Its Own Shadow",      "peaks-low", 1500, 0.5f, 0.4f, { { "touch", 1.5f } } },
        { "Letterbox",           "window", 900, 0.2f, 0.35f },
        { "Hollowed Out",        "outside", 900, 0.2f, 0.4f },
        { "Lazy Notches",        "two-notches", 900, 0.2f, 0.4f, { { "rate", 0.12f }, { "amount", 1.5f }, { "stereo", 0.4f } } },
        { "Deep Notches",        "four-notches", 900, 0.2f, 0.4f, { { "rate", 0.1f }, { "amount", 1.3f }, { "stereo", 0.4f } } },
        { "Deepest Notches",     "eight-notches", 1000, 0.15f, 0.4f, { { "rate", 0.08f }, { "amount", 1 } } },

        { "He Says Ah",          "man", 900, 0.4f, 0.4f, { { "touch", 1.8f }, { "attack", 50 }, { "release", 400 } } },
        { "She Says Ah",         "woman", 900, 0.4f, 0.5f, { { "touch", 1.8f }, { "attack", 50 }, { "release", 400 } } },
        { "Small Voice",         "child", 1100, 0.4f, 0.6f, { { "rate", 0.4f }, { "amount", 1 } } },
        { "Choir of Mouths",     "choir", 800, 0.4f, 0.5f, { { "rate", 0.1f }, { "amount", 1 }, { "stereo", 0.5f } } },
        { "Overtone Song",       "overtone", 1300, 0.6f, 0.6f, { { "wave", steps }, { "rate", 1.5f }, { "amount", 0.7f } } },

        { "Tuned String",        "comb-ring", 261.6f, 0.65f, 0.6f, { { "level", -5 }, { "keys", 100 }, { "mix", 0.6f } } },
        { "Stopped Pipe",        "comb-hollow", 261.6f, 0.6f, 0.5f, { { "level", -7 }, { "keys", 100 }, { "mix", 0.7f } } },
        { "Flanger at Rest",     "comb-notches", 300, 0.4f, 0.8f, { { "rate", 0.08f }, { "amount", 1 } } },
        { "Odd Flanger",         "comb-odd", 300, 0.5f, 0.8f, { { "rate", 0.1f }, { "amount", 1.2f }, { "stereo", 0.3f } } },
        { "Pebble",              "phaser4", 700, 0.35f, 0.5f, { { "rate", 0.3f }, { "amount", 1.6f } } },
        { "Stone",               "phaser8", 700, 0.4f, 0.6f, { { "rate", 0.2f }, { "amount", 1.5f }, { "stereo", 0.3f } } },
        { "Rock",                "phaser12", 700, 0.4f, 0.6f, { { "rate", 0.15f }, { "amount", 1.4f } } },
        { "Mountain",            "phaser24", 800, 0.4f, 0.6f, { { "rate", 0.08f }, { "amount", 1.3f } } },
        { "Sympathetic String",  "string", 130.8f, 0.6f, 0.6f, { { "level", -8 }, { "keys", 100 }, { "mix", 0.6f } } },
        { "Pan Pipe",            "pipe", 261.6f, 0.35f, 0.5f, { { "level", -8 }, { "keys", 100 }, { "mix", 0.8f } } },
        { "Church Bell",         "bell", 261.6f, 0.65f, 0.6f, { { "level", -8 }, { "keys", 100 }, { "mix", 0.6f } } },
        { "Metal Bars",          "bar", 350, 0.55f, 0.6f, { { "mix", 0.6f } } },
        { "Through a Drum",      "drum", 150, 0.4f, 0.5f, { { "mix", 0.7f } } },

        { "Louder Is Darker",    "warp-cutoff", 1800, 0.5f, 0.6f },
        { "Rings When Quiet",    "warp-resonance", 1100, 0.85f, 0.4f },
        { "Bends Itself",        "bend", 900, 0.6f, 0.5f, { { "drive", 6 } } },
        { "Feedback",            "scream", 900, 0.5f, 0.4f, { { "touch", 1.5f }, { "mix", 0.8f } } },
        { "Too Few Samples",     "hold", 3000, 0.2f, 0.1f },
        { "Ring in the Middle",  "ring", 440, 0.1f, 0.8f, { { "mix", 0.6f } } },
        { "Origami",             "fold", 2500, 0.3f, 0.35f },
        { "Too Few Bits",        "coarse", 1800, 0.4f, 0.6f },
    };
    return list;
}

Module::FactoryPreset make (const Ready& r, const juce::String& group)
{
    Module::Settings s { { "modelA", (float) filters::indexOf (r.model) }, { "cutoffA", r.cutoff }, { "resonanceA", r.resonance }, { "shapeA", r.shape } };
    if (r.second != nullptr) s.emplace_back ("modelB", (float) filters::indexOf (r.second));
    s.insert (s.end(), r.more.begin(), r.more.end());
    return { r.name, std::move (s), group };
}
} // namespace

std::vector<Module::FactoryPreset> filterPresets()
{
    std::vector<Module::FactoryPreset> all;
    for (const auto& r : everyday()) all.push_back (make (r, "Everyday"));
    for (const auto& r : moving())   all.push_back (make (r, "Moving"));
    for (const auto& r : played())   all.push_back (make (r, "With each note"));
    for (const auto& r : ofModels()) all.push_back (make (r, filters::nameOf (filters::models()[(size_t) filters::indexOf (r.model)].family)));
    return all;
}

} // namespace ek
