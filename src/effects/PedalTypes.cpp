#include "Pedalboard.h"
#include "Effects.h"
#include "GuitarPedals.h"
#include "Rotary.h"

// Every pedal that there is for the pedalboard. The first few words of each say what it does to somebody who has never
// seen one, and the line after them which kind of pedal it takes after. A board saves a pedal by its id, so ids stay.

namespace ek
{

const std::vector<PedalType>& pedalTypes()
{
    enum { greenModel, clearModel, orangeModel, rodentModel, metalModel, roundModel, sustainModel, octaveModel, bassDriveModel, bassFuzzModel };
    enum { smoothComp = 2 };
    static const auto stomp = [] (int model, float drive, float tone) { return Module::Settings { { "model", (float) model }, { "drive", drive }, { "tone", tone } }; };
    static const std::vector<Control> threeKnobs { { "drive", "Drive" }, { "tone", "Tone" }, { "level", "Level" } };
    static const std::vector<Control> bassKnobs { { "drive", "Drive" }, { "tone", "Tone" }, { "lows", "Lows" }, { "clean", "Clean" }, { "level", "Level" } };
    static const std::vector<Control> echoKnobs { { "time", "Time" }, { "follow", "Tempo" }, { "feedback", "Repeats" }, { "tone", "Tone" }, { "wobble", "Wobble" }, { "mix", "Mix" } };
    static const std::vector<Control> roomKnobs { { "decay", "Decay" }, { "size", "Size" }, { "damp", "Tone" }, { "mix", "Mix" } };

    static const std::vector<PedalType> all {
        // Tools
        { "tuner", "Tuner", "Tools", "The tuner at the front of every board", "Shows the note you play and whether it is sharp or flat. Mutes you while it is on.", 0xff8fe0c0, createTuner, {},
          { { "mute", "Mute" }, { "a4", "A is" } } },
        { "gate", "Noise Gate", "Tools", "The gate metal players put after their distortion", "Silence between the notes, instead of hum and hiss.", 0xff9fb4bd, createGate, {},
          { { "threshold", "Threshold" }, { "release", "Release" }, { "depth", "Depth" } } },
        { "boost", "Boost", "Tools", "A clean boost with treble and bass", "Louder for a solo, or to push the next pedal harder.", 0xffd8e0e4, createBoost, {},
          { { "amount", "Boost" }, { "lows", "Lows" }, { "highs", "Highs" } } },
        { "volume", "Volume Pedal", "Tools", "A volume pedal on the floor", "Your foot makes it louder and softer.", 0xffa9d18e, createVolumePedal, {},
          { { "foot", "Pedal" }, { "least", "Heel down" } } },
        { "swell", "Slow Swell", "Tools", "The slow gear boxes of the 1980s", "Takes the pick away, so that each note fades in like a violin.", 0xffb7d69a, createVolumePedal, { { "swell", 350 } },
          { { "swell", "Swell" }, { "sense", "Sensitivity" } } },
        { "looper", "Looper", "Tools", "A one-button looper", "Records what you play and goes round with it, so that you can play along with yourself.", 0xffff7f8f, createLooper, {},
          { { "press", "Rec, play, add" }, { "stop", "Stop, clear" }, { "length", "Length" }, { "level", "Level" } } },

        // Dynamics
        { "squeezer", "Compressor", "Compressors", "The two-knob squeezers of country and funk", "Makes soft notes louder and loud ones softer: everything rings longer and sits even.", 0xfff2c14e, createCompressor,
          { { "threshold", -28 }, { "ratio", 5 }, { "attack", 5 }, { "release", 220 }, { "makeup", 13 }, { "character", smoothComp } },
          { { "threshold", "Squeeze" }, { "attack", "Attack" }, { "makeup", "Level" }, { "color", "Color" }, { "mix", "Blend" } } },

        // Drive
        { "green", "Green Overdrive", "Drive", "The green box in front of countless tube amplifiers", "Warm and singing, with a bump in the middle that cuts through a band.", 0xff5fbf6a, createStompDrive, stomp (greenModel, 0.45f, 0.5f), threeKnobs },
        { "clear", "Clear Overdrive", "Drive", "The sought-after 'transparent' overdrives", "Your own sound, only pushed a little further.", 0xffd9b75a, createStompDrive, stomp (clearModel, 0.35f, 0.5f), threeKnobs },
        { "orange", "Orange Distortion", "Drive", "The orange distortion of rock since the late 1970s", "Harder and brighter than an overdrive. Rock rhythm and solos.", 0xffff8a3c, createStompDrive, stomp (orangeModel, 0.5f, 0.45f), threeKnobs },
        { "rodent", "Rodent Distortion", "Drive", "The small black distortion box of the 1980s, with its backwards tone knob", "Thick and dirty, from a growl to nearly a fuzz.", 0xff8b8f94, createStompDrive, stomp (rodentModel, 0.5f, 0.55f), threeKnobs },
        { "metal", "Metal", "Drive", "High-gain pedals with the middle scooped out", "A great deal of distortion, tight and scooped, for heavy riffs.", 0xffc24a4a, createStompDrive, stomp (metalModel, 0.6f, 0.5f),
          { { "drive", "Drive" }, { "tone", "Tone" }, { "lows", "Lows" }, { "level", "Level" } } },
        { "round-fuzz", "Round Fuzz", "Drive", "The round fuzz of the 1960s, with germanium transistors", "Woolly, wild, and it cleans up when you play softly.", 0xff6e8fd6, createStompDrive, stomp (roundModel, 0.7f, 0.5f), threeKnobs },
        { "sustain-fuzz", "Sustaining Fuzz", "Drive", "The big fuzz with the famous scoop", "A wall of sound that hardly dies away.", 0xffb57ad6, createStompDrive, stomp (sustainModel, 0.6f, 0.5f), threeKnobs },
        { "octave-fuzz", "Octave Fuzz", "Drive", "The late 1960s fuzz with an octave above", "A fuzz with a ghostly octave on top. Best high up the neck, one note at a time.", 0xff7a6ee0, createStompDrive, stomp (octaveModel, 0.6f, 0.6f), threeKnobs },

        // Filters
        { "foot-wah", "Wah", "Wah and tone", "The rocking wah pedal", "Says 'wah' as you rock your foot. The mod wheel or an expression pedal moves it.", 0xffff9f6e, createWah, { { "mode", 1 }, { "position", 0.35f }, { "peak", 0.6f } },
          { { "position", "Pedal" }, { "peak", "Peak" }, { "mix", "Mix" } } },
        { "touch-wah", "Touch Wah", "Wah and tone", "The auto-wahs and envelope filters of funk", "Quacks by itself: the harder you play, the wider it opens.", 0xffffb07a, createWah, { { "mode", 0 }, { "position", 0.15f }, { "amount", 75 }, { "peak", 0.6f } },
          { { "position", "Start" }, { "amount", "Amount" }, { "peak", "Peak" }, { "sensitivity", "Touch" }, { "mix", "Mix" } } },
        { "talker", "Talking Filter", "Wah and tone", "Talk boxes, without the tube in your mouth", "Turns every note into a vowel: ah, eh, ee, oh, oo.", 0xffffc46b, createTalker, {},
          { { "from", "From" }, { "to", "To" }, { "mode", "Moved by" }, { "foot", "Pedal" }, { "sense", "Touch" }, { "rate", "Speed" }, { "mix", "Mix" } } },
        { "seven-bands", "Graphic EQ", "Wah and tone", "The seven sliders on many a board", "Seven sliders, from low to high. Shapes your tone, or lifts the middle for a solo.", 0xff7fd1ae, createGraphicEq, {},
          { { "band1", "100" }, { "band2", "200" }, { "band3", "400" }, { "band4", "800" }, { "band5", "1.6k" }, { "band6", "3.2k" }, { "band7", "6.4k" }, { "level", "Level" } } },

        // Pitch
        { "octaver", "Octaver", "Pitch", "The analog octave boxes of the early 1980s", "Adds a note one or two octaves below, following at once. One note at a time.", 0xffb58cff, createOctaver, {},
          { { "one", "One below" }, { "two", "Two below" }, { "up", "One above" }, { "plain", "Your sound" }, { "tone", "Tone" } } },
        { "bender", "Pitch Bender", "Pitch", "The red treadle that made whole solos leap an octave", "Your foot bends every note, up to two octaves either way.", 0xffff5a6e, createBender, {},
          { { "reach", "As far as" }, { "foot", "Pedal" }, { "plain", "Your sound" }, { "level", "Bent" } } },
        { "harmony", "Harmony", "Pitch", "Rack harmonizers", "Two more guitars play along, as far above or below as you say.", 0xfff29ac0, createHarmonizer, {},
          { { "semi1", "Voice 1" }, { "level1", "Level 1" }, { "semi2", "Voice 2" }, { "level2", "Level 2" }, { "dry", "Your sound" } } },

        // Movement
        { "bucket-chorus", "Chorus", "Movement", "The blue bucket-brigade choruses of the 1980s", "Sounds like two of you, shimmering slightly apart.", 0xff6fb7ff, createChorus, { { "mix", 0.45f } },
          { { "rate", "Speed" }, { "depth", "Depth" }, { "width", "Width" }, { "mix", "Mix" } } },
        { "slow-phaser", "Phaser", "Movement", "The one-knob orange phaser", "A slow, soft swoosh that turns chords liquid.", 0xffffa25a, createPhaser, { { "rate", 0.5f }, { "feedback", 0.25f } },
          { { "rate", "Speed" }, { "depth", "Depth" }, { "feedback", "Feedback" }, { "stages", "Stages" }, { "mix", "Mix" } } },
        { "flanger", "Flanger", "Movement", "The jet-plane flangers of the late 1970s", "A metallic sweep, from a gentle shine to a jet passing over.", 0xff7fb2ff, createFlanger, {},
          { { "rate", "Speed" }, { "depth", "Depth" }, { "delay", "Center" }, { "feedback", "Feedback" }, { "mix", "Mix" } } },
        { "vibe", "Vibe", "Movement", "The lamp-driven swirl of the late 1960s", "A deep, uneven throb between a chorus and a phaser.", 0xff7fd6ff, createVibe, {},
          { { "kind", "Kind" }, { "rate", "Speed" }, { "depth", "Depth" }, { "level", "Level" } } },
        { "opto-tremolo", "Tremolo", "Movement", "The tremolo built into old American amplifiers", "Louder and softer in a steady pulse.", 0xff6fdcc8, createTremolo, {},
          { { "kind", "What moves" }, { "rate", "Speed" }, { "depth", "Depth" }, { "shape", "Edge" } } },
        { "spinning", "Rotary Speaker", "Movement", "The spinning speaker of an organ", "A speaker that turns round and round, slowly or fast.", 0xffe0a070, createRotary, {},
          { { "speed", "Speed" }, { "balance", "Horn" }, { "width", "Width" }, { "inertia", "Spin-up" } } },
        { "ring", "Ring Modulator", "Movement", "The lab-equipment boxes of the 1970s", "Clangs like a bell or a robot. Not for every song.", 0xffff9b7a, createShifter, { { "mode", 3 }, { "hz", 220 }, { "mix", 0.5f } },
          { { "mode", "Kind" }, { "hz", "Pitch" }, { "lfoRate", "Sweep speed" }, { "lfoDepth", "Sweep" }, { "mix", "Mix" } } },
        { "crusher", "Bit Crusher", "Movement", "Lo-fi pedals", "Turns your guitar into an old video game.", 0xffb5e655, createCrusher, {},
          { { "bits", "Bits" }, { "speed", "Sample rate" }, { "tone", "Tone" }, { "mix", "Mix" } } },

        // Echo and space
        { "tape-echo", "Echo", "Echo and space", "Tape echoes, and the analog delays that followed", "Repeats what you play, a little darker each time.", 0xffc79bff, createDelay, { { "pingpong", 0 }, { "time", 380 }, { "mix", 0.28f }, { "wobble", 0.2f }, { "tone", 3500 } }, echoKnobs, true },
        { "slapback", "Slapback", "Echo and space", "The one quick echo of 1950s rock and roll", "One short echo, right behind the note.", 0xffd3aefc, createDelay, { { "pingpong", 0 }, { "time", 110 }, { "feedback", 0.08f }, { "mix", 0.32f }, { "tone", 4500 } }, echoKnobs, true },
        { "bouncing-echo", "Bouncing Echo", "Echo and space", "Stereo digital delays", "Clear echoes that jump from side to side, in time with the song if you like.", 0xffb49cff, createDelay, { { "pingpong", 1 }, { "time", 375 }, { "wobble", 0 }, { "tone", 11000 }, { "mix", 0.28f } }, echoKnobs, true },
        { "grain-echo", "Broken Echo", "Echo and space", "Boutique granular delays", "Echoes in pieces: scattered, turned round and at other pitches.", 0xff9be08f, createGrainDelay, {},
          { { "time", "Time" }, { "scatter", "Scatter" }, { "pitch", "Pitch" }, { "backwards", "Backwards" }, { "feedback", "Repeats" }, { "mix", "Mix" } }, true },
        { "spring", "Spring Reverb", "Echo and space", "The spring tank inside old combo amplifiers", "Splashy and wet. Surf music lives in it.", 0xfff2a7c3, createReverb, { { "type", 3 }, { "mix", 0.24f }, { "decay", 2200 } }, roomKnobs, true },
        { "plate", "Plate Reverb", "Echo and space", "Studio plates of the 1960s and 1970s", "Smooth and bright, behind everything you play.", 0xfff0b6cc, createReverb, { { "type", 2 }, { "mix", 0.2f }, { "decay", 1800 } }, roomKnobs, true },
        { "hall", "Hall Reverb", "Echo and space", "Digital reverbs in stereo", "A large room around you.", 0xffe79bbd, createReverb, { { "type", 0 }, { "mix", 0.26f }, { "decay", 2800 } }, roomKnobs, true },
        { "climbing-reverb", "Shimmer Reverb", "Echo and space", "The shimmer of ambient guitar", "A vast space whose echoes climb by an octave, like an organ in the clouds.", 0xffa8d8ff, createShimmer, {},
          { { "interval", "Climbs by" }, { "amount", "Shimmer" }, { "decay", "Decay" }, { "tone", "Tone" }, { "freeze", "Freeze" }, { "mix", "Mix" } }, true },

        // Bass
        { "bass-squeezer", "Bass Compressor", "Bass", "Studio compressors made for bass", "Keeps every string as loud as the next.", 0xfff0d06a, createCompressor,
          { { "threshold", -26 }, { "ratio", 4 }, { "attack", 18 }, { "release", 160 }, { "makeup", 10 }, { "character", 0 } },
          { { "threshold", "Squeeze" }, { "ratio", "Ratio" }, { "attack", "Attack" }, { "release", "Release" }, { "makeup", "Level" }, { "mix", "Blend" } }, false, true },
        { "bass-drive", "Bass Overdrive", "Bass", "Overdrives that keep the clean low end", "Grit on top, with your clean lows left underneath.", 0xff66b0a0, createStompDrive,
          { { "model", (float) bassDriveModel }, { "drive", 0.45f }, { "tone", 0.5f }, { "clean", 0.35f } }, bassKnobs, false, true },
        { "bass-fuzz", "Bass Fuzz", "Bass", "The big fuzz, in the version for bass", "A huge synth-like fuzz that doesn't lose the bottom.", 0xff9a78c8, createStompDrive,
          { { "model", (float) bassFuzzModel }, { "drive", 0.55f }, { "tone", 0.5f }, { "clean", 0.25f } }, bassKnobs, false, true },
        { "bass-filter", "Bass Envelope Filter", "Bass", "The funk filters of the 1970s, with a clean blend", "Quacks and gurgles with how hard you play, while the lows stay.", 0xff9be08f, createTouchFilter,
          { { "start", 110 }, { "range", 3.4f }, { "clean", 0.3f } },
          { { "kind", "Filter" }, { "start", "Start" }, { "range", "Range" }, { "peak", "Peak" }, { "sense", "Touch" }, { "fall", "Fall" }, { "clean", "Clean" } }, false, true },
        { "bass-bands", "Bass Graphic EQ", "Bass", "Seven sliders, at a bass's places", "Seven sliders, lower than a guitar's.", 0xff74c7a8, createGraphicEq, { { "kind", 1 } },
          { { "band1", "50" }, { "band2", "120" }, { "band3", "400" }, { "band4", "500" }, { "band5", "800" }, { "band6", "4.5k" }, { "band7", "10k" }, { "level", "Level" } }, false, true },
        { "bass-preamp", "Bass Preamp", "Bass", "The preamp boxes that bassists plug straight into the desk with", "A bass amplifier without its speaker: warmth, tone controls and a little drive.", 0xffd98a5a, createAmplifier,
          { { "model", 8 }, { "gain", 0.3f }, { "cabinet", 0 }, { "stack", 1 }, { "power", 0.1f }, { "sag", 0.1f } },
          { { "gain", "Drive" }, { "bass", "Bass" }, { "middle", "Middle" }, { "treble", "Treble" }, { "presence", "Presence" }, { "level", "Level" } }, false, true },

        // Amplifier
        { "amplifier", "Amplifier", "Amplifier", "Combos and stacks, from 1950s tweed to modern high gain", "A guitar or bass amplifier with its speaker. Put echoes and reverbs after it to hear them clearly.", 0xffe0813c, createAmplifier, {},
          { { "model", "Amplifier" }, { "gain", "Gain" }, { "bass", "Bass" }, { "middle", "Middle" }, { "treble", "Treble" }, { "cabinet", "Cabinet" }, { "level", "Level" } } } };
    return all;
}

} // namespace ek
