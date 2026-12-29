#include "ChipParts.h"
#include "Later.h"

namespace ek
{
using namespace chip::names;

/** By name, so that the sounds can be read. In the order of chip::waves(). */
namespace w { enum { sine, triangle, saw, square, quarter, thin, organ, reed, bell, harp, strings, brass, ah, oo, softBass, hollow, stairs, doubleSaw, teeth, metal, own }; }

/** A wave drawn by hand: its 32 steps, added to the rest. */
static Module::Settings with (Module::Settings s, std::array<int, 32> steps)
{
    static constexpr const char* names[] { "step1", "step2", "step3", "step4", "step5", "step6", "step7", "step8", "step9", "step10", "step11", "step12", "step13", "step14", "step15", "step16",
                                           "step17", "step18", "step19", "step20", "step21", "step22", "step23", "step24", "step25", "step26", "step27", "step28", "step29", "step30", "step31", "step32" };
    for (size_t i = 0; i < steps.size(); ++i) s.push_back ({ names[i], (float) steps[i] });
    return s;
}

//==============================================================================
const std::vector<LaterSound>& pocketSounds()
{
    enum { eighth, quarter, half, threeQuarters };
    enum { left, middle, right };
    static const std::vector<LaterSound> sounds {
        { "Pocket Console", "Pocket Console leads", { { "duty1", half }, { "level2", 0.5f }, { "duty2", quarter }, { "fine2", 6 }, { "side1", left }, { "side2", right }, { "wave", 0.35f }, { "waveKind", w::triangle }, { "sustain", 0.6f }, { "vibrato", 0.25f }, { "vibratoDelay", 300 } } },
        { "Handheld Hero", "Pocket Console leads", { { "duty1", quarter }, { "ornament", halfUp }, { "ornamentSpeed", 45 }, { "sustain", 0.7f }, { "vibrato", 0.35f }, { "mode", single } } },
        { "Tower Of Blocks", "Pocket Console leads", { { "duty1", half }, { "decay", 350 }, { "sustain", 0.25f }, { "release", 120 }, { "level2", 0.55f }, { "duty2", eighth }, { "tune2", -12 }, { "side2", left } } },
        { "Thin Air", "Pocket Console leads", { { "duty1", eighth }, { "attack", 25 }, { "sustain", 0.8f }, { "release", 180 }, { "vibrato", 0.5f }, { "vibratoDelay", 150 }, { "mode", singleJoined }, { "glide", 40 } } },
        { "Little Trumpet", "Pocket Console leads", { { "level1", 0 }, { "wave", 0.9f }, { "waveKind", w::brass }, { "waveTune", 0 }, { "attack", 20 }, { "sustain", 0.8f }, { "ornament", slideUp }, { "ornamentSpeed", 60 }, { "vibrato", 0.35f }, { "mode", single } } },
        { "Wide Awake", "Pocket Console leads", { { "duty1", half }, { "fine1", -9 }, { "level2", 0.8f }, { "duty2", eighth }, { "tune2", 12 }, { "fine2", 9 }, { "side1", left }, { "side2", right }, { "sustain", 0.7f }, { "release", 140 } } },
        { "Link Cable Duet", "Pocket Console leads", { { "duty1", half }, { "level2", 0.7f }, { "duty2", half }, { "tune2", 4 }, { "side1", left }, { "side2", right }, { "sustain", 0.6f }, { "vibrato", 0.2f }, { "mode", single } } },
        { "Whistling Home", "Pocket Console leads", { { "level1", 0 }, { "wave", 1 }, { "waveKind", w::sine }, { "waveTune", 12 }, { "waveShaped", 0 }, { "vibrato", 0.55f }, { "vibratoRate", 5 }, { "ornament", slideUp }, { "mode", singleJoined }, { "glide", 30 } } },
        { "Weak Battery", "Pocket Console leads", { { "duty1", quarter }, { "pitchDrop", -1.5f }, { "pitchDropTime", 700 }, { "vibrato", 0.7f }, { "vibratoRate", 3 }, { "speaker", 1 }, { "sustain", 0.7f }, { "volume", 4 } } },
        { "Grey Brick", "Pocket Console leads", { { "duty1", half }, { "level2", 0.6f }, { "duty2", threeQuarters }, { "tune2", 7 }, { "speaker", 0.8f }, { "sustain", 0.5f }, { "ornament", above }, { "ornamentSpeed", 50 }, { "volume", 3 } } },
        { "Seaside Route", "Pocket Console leads", { { "duty1", eighth }, { "level2", 0.6f }, { "duty2", half }, { "wave", 0.5f }, { "waveKind", w::harp }, { "waveTune", 0 }, { "decay", 900 }, { "sustain", 0.4f }, { "release", 250 }, { "vibrato", 0.25f } } },

        { "Cave Bass", "Pocket Console basses", { { "level1", 0 }, { "wave", 1 }, { "waveKind", w::softBass }, { "waveTune", -12 }, { "sustain", 1 }, { "mode", single } } },
        { "Growling Wave", "Pocket Console basses", { { "level1", 0 }, { "wave", 1 }, { "waveKind", w::doubleSaw }, { "waveTune", -24 }, { "sustain", 1 }, { "mode", singleJoined }, { "glide", 50 } } },
        { "Drawn Bass", "Pocket Console basses", with ({ { "level1", 0 }, { "wave", 1 }, { "waveKind", w::own }, { "waveTune", -12 }, { "sustain", 0.8f }, { "mode", single } },
            { 15, 15, 14, 14, 12, 12, 10, 10, 15, 13, 11, 9, 7, 5, 3, 1, 0, 0, 1, 1, 3, 3, 5, 5, 0, 2, 4, 6, 8, 10, 12, 14 }) },
        { "Pulse Floor", "Pocket Console basses", { { "duty1", quarter }, { "tune1", -12 }, { "level2", 0.6f }, { "duty2", quarter }, { "tune2", -12 }, { "fine2", 10 }, { "decay", 300 }, { "sustain", 0.4f }, { "mode", single } } },
        { "Short Fuse Bass", "Pocket Console basses", { { "duty1", eighth }, { "tune1", -12 }, { "decay", 110 }, { "sustain", 0 }, { "wave", 0.9f }, { "waveKind", w::square }, { "waveTune", -24 }, { "waveShaped", 0 }, { "waveTime", 220 }, { "mode", single } } },
        { "Gym Bass", "Pocket Console basses", { { "duty1", half }, { "tune1", -12 }, { "ornament", octaves }, { "ornamentLoops", 1 }, { "ornamentFollow", 3 }, { "sustain", 0.6f }, { "wave", 0.6f }, { "waveKind", w::triangle }, { "waveTune", -24 }, { "mode", single } } },
        { "Rubber Sole", "Pocket Console basses", { { "level1", 0 }, { "wave", 1 }, { "waveKind", w::oo }, { "waveTune", -12 }, { "waveShaped", 0 }, { "waveTime", 300 }, { "pitchDrop", 12 }, { "pitchDropTime", 35 }, { "mode", single } } },
        { "Hall Of Bosses", "Pocket Console basses", { { "duty1", eighth }, { "tune1", -24 }, { "side1", left }, { "level2", 0.9f }, { "duty2", eighth }, { "tune2", -24 }, { "fine2", 15 }, { "side2", right }, { "wave", 0.8f }, { "waveKind", w::saw }, { "waveTune", -24 }, { "sustain", 0.8f }, { "mode", single } } },

        { "Caught One", "Pocket Console arpeggios", { { "ornament", major }, { "ornamentLoops", 1 }, { "ornamentSpeed", 60 }, { "duty1", half }, { "decay", 800 }, { "sustain", 0.3f }, { "release", 250 } } },
        { "Lost In Grass", "Pocket Console arpeggios", { { "ornament", minor }, { "ornamentLoops", 1 }, { "ornamentSpeed", 60 }, { "duty1", quarter }, { "level2", 0.4f }, { "duty2", eighth }, { "tune2", 12 }, { "side2", right }, { "decay", 900 }, { "sustain", 0.3f } } },
        { "Wave Runner", "Pocket Console arpeggios", { { "level1", 0 }, { "wave", 0.9f }, { "waveKind", w::organ }, { "waveTune", 0 }, { "ornament", seventh }, { "ornamentLoops", 1 }, { "ornamentSpeed", 50 }, { "sustain", 0.7f } } },
        { "Four On The Bus", "Pocket Console arpeggios", { { "ornament", suspended }, { "ornamentLoops", 1 }, { "ornamentFollow", 5 }, { "duty1", eighth }, { "sustain", 0.7f }, { "wave", 0.5f }, { "waveKind", w::softBass }, { "waveTune", -12 } } },
        { "Snowed In", "Pocket Console arpeggios", { { "ornament", minorFall }, { "ornamentLoops", 1 }, { "ornamentFollow", 5 }, { "duty1", half }, { "attack", 250 }, { "sustain", 0.7f }, { "release", 700 }, { "stepped", 0 } } },
        { "Left And Right", "Pocket Console arpeggios", { { "ornament", fallingOctaves }, { "ornamentLoops", 1 }, { "ornamentFollow", 3 }, { "duty1", quarter }, { "side1", left }, { "level2", 0.8f }, { "duty2", quarter }, { "tune2", 7 }, { "side2", right }, { "sustain", 0.5f } } },
        { "Badge Earned", "Pocket Console arpeggios", { { "ornament", mine }, { "ornamentLength", 5 }, { "ornamentSpeed", 13 }, { "ornament1", -12 }, { "ornament2", -5 }, { "ornament3", 0 }, { "ornament4", 4 }, { "ornament5", 7 }, { "duty1", half }, { "level2", 0.6f }, { "duty2", quarter }, { "tune2", -12 }, { "decay", 1500 }, { "sustain", 0.4f } } },

        { "Pocket Harp", "Pocket Console keys", { { "level1", 0 }, { "wave", 1 }, { "waveKind", w::harp }, { "waveTune", 0 }, { "decay", 700 }, { "sustain", 0 }, { "release", 300 }, { "stepped", 0 } } },
        { "Save Point", "Pocket Console keys", { { "duty1", half }, { "tune1", 12 }, { "decay", 1300 }, { "sustain", 0 }, { "release", 800 }, { "wave", 0.6f }, { "waveKind", w::bell }, { "waveTune", 0 }, { "stepped", 0 } } },
        { "Town Theme Keys", "Pocket Console keys", { { "duty1", quarter }, { "decay", 450 }, { "sustain", 0.15f }, { "release", 130 }, { "wave", 0.6f }, { "waveKind", w::triangle }, { "waveTune", -12 }, { "waveShaped", 0 }, { "waveTime", 250 } } },
        { "Tiny Organ", "Pocket Console keys", { { "level1", 0.3f }, { "duty1", half }, { "tune1", 12 }, { "wave", 0.9f }, { "waveKind", w::organ }, { "waveTune", 0 }, { "sustain", 1 }, { "release", 20 }, { "touch", 0 } } },
        { "One Cartridge For Three", "Pocket Console keys", { { "mode", shareChip }, { "duty1", half }, { "level2", 0.8f }, { "duty2", quarter }, { "wave", 0.9f }, { "waveKind", w::triangle }, { "waveTune", -12 }, { "side1", left }, { "side2", right }, { "vibrato", 0.2f } } },
        { "Music Box Machine", "Pocket Console keys", { { "duty1", eighth }, { "tune1", 24 }, { "decay", 350 }, { "sustain", 0 }, { "release", 300 }, { "wave", 0.8f }, { "waveKind", w::sine }, { "waveTune", 12 }, { "speaker", 0.5f }, { "volume", 3 } } },
        { "Harpsichord To Go", "Pocket Console keys", { { "duty1", eighth }, { "side1", left }, { "level2", 0.7f }, { "duty2", eighth }, { "tune2", 12 }, { "side2", right }, { "decay", 600 }, { "sustain", 0 }, { "release", 90 }, { "touch", 0.1f } } },

        { "Pocket Strings", "Pocket Console pads", { { "duty1", quarter }, { "fine1", -8 }, { "side1", left }, { "level2", 0.8f }, { "duty2", quarter }, { "fine2", 8 }, { "side2", right }, { "wave", 0.5f }, { "waveKind", w::strings }, { "waveTune", 0 }, { "attack", 300 }, { "sustain", 0.8f }, { "release", 600 }, { "stepped", 0 }, { "vibrato", 0.15f } } },
        { "Fog On The Screen", "Pocket Console pads", { { "level1", 0 }, { "wave", 1 }, { "waveKind", w::oo }, { "waveTune", 0 }, { "attack", 600 }, { "sustain", 0.9f }, { "release", 1200 }, { "stepped", 0 }, { "vibrato", 0.3f }, { "vibratoRate", 4 } } },
        { "Hollow Tree", "Pocket Console pads", { { "duty1", half }, { "level1", 0.4f }, { "wave", 0.8f }, { "waveKind", w::hollow }, { "waveTune", -12 }, { "attack", 200 }, { "sustain", 0.7f }, { "release", 700 }, { "stepped", 0 } } },
        { "Four-Step Swell", "Pocket Console pads", { { "level1", 0 }, { "wave", 1 }, { "waveKind", w::strings }, { "waveTune", 0 }, { "attack", 900 }, { "sustain", 1 }, { "release", 900 }, { "vibrato", 0.2f } } },
        { "Choir Of Two", "Pocket Console pads", { { "level1", 0.25f }, { "duty1", eighth }, { "wave", 0.9f }, { "waveKind", w::ah }, { "waveTune", 0 }, { "attack", 120 }, { "sustain", 0.8f }, { "release", 400 }, { "vibrato", 0.4f }, { "stepped", 0 } } },

        { "Pocket Hat", "Pocket Console drums and effects", { { "level1", 0 }, { "noise", 1 }, { "noisePitch", 260000 }, { "noiseDecay", 60 }, { "volume", 4 } } },
        { "Pocket Snare", "Pocket Console drums and effects", { { "level1", 0.5f }, { "duty1", half }, { "tune1", -12 }, { "decay", 60 }, { "sustain", 0 }, { "pitchDrop", 14 }, { "pitchDropTime", 40 }, { "noise", 1 }, { "noisePitch", 40000 }, { "noiseDecay", 170 } } },
        { "Pocket Kick", "Pocket Console drums and effects", { { "duty1", half }, { "tune1", -12 }, { "sweep", -4 }, { "sweepTime", 1 }, { "decay", 250 }, { "sustain", 0 }, { "release", 200 }, { "noise", 0.4f }, { "noisePitch", 9000 }, { "noiseDecay", 25 } } },
        { "Metal Shutter", "Pocket Console drums and effects", { { "level1", 0 }, { "noise", 1 }, { "noiseShort", 1 }, { "noiseFollow", 1 }, { "noisePitch", 32000 }, { "noiseDecay", 700 } } },
        { "Boing", "Pocket Console drums and effects", { { "duty1", half }, { "sweep", 3 }, { "sweepTime", 3 }, { "decay", 500 }, { "sustain", 0 }, { "release", 300 } } },
        { "Laser Pointer", "Pocket Console drums and effects", { { "duty1", eighth }, { "tune1", 24 }, { "sweep", -3 }, { "sweepTime", 2 }, { "decay", 700 }, { "sustain", 0 }, { "release", 300 } } },
        { "Fainted", "Pocket Console drums and effects", { { "duty1", half }, { "sweep", -2 }, { "sweepTime", 7 }, { "decay", 1500 }, { "sustain", 0 }, { "vibrato", 0.6f }, { "vibratoDelay", 0 }, { "vibratoRate", 9 } } },
        { "Startup Chime", "Pocket Console drums and effects", { { "duty1", half }, { "tune1", 12 }, { "ornament", mine }, { "ornamentLength", 1 }, { "ornament1", -12 }, { "ornamentSpeed", 9 }, { "decay", 1400 }, { "sustain", 0 }, { "release", 900 } } },
        { "Ocean In A Pocket", "Pocket Console drums and effects", { { "level1", 0 }, { "noise", 0.8f }, { "noisePitch", 15000 }, { "noiseDecay", 3000 }, { "stepped", 0 }, { "mode", single }, { "volume", 2 } } },
        { "Engine Room", "Pocket Console drums and effects", { { "level1", 0 }, { "noise", 0.9f }, { "noiseShort", 1 }, { "noiseFollow", 1 }, { "noisePitch", 4000 }, { "noiseDecay", 3000 }, { "wave", 0.6f }, { "waveKind", w::metal }, { "waveTune", -24 } } },
        { "Cry Of A Creature", "Pocket Console drums and effects", with ({ { "duty1", eighth }, { "sweep", 1 }, { "sweepTime", 5 }, { "level2", 0.7f }, { "duty2", threeQuarters }, { "tune2", -5 }, { "noise", 0.4f }, { "noisePitch", 12000 }, { "noiseDecay", 500 }, { "wave", 0.5f }, { "waveKind", w::own }, { "waveTune", -12 }, { "decay", 700 }, { "sustain", 0 }, { "vibrato", 0.8f }, { "vibratoRate", 14 }, { "vibratoDelay", 0 } },
            { 15, 0, 14, 2, 12, 4, 9, 7, 15, 0, 11, 3, 13, 1, 8, 8, 0, 15, 1, 13, 3, 11, 6, 9, 2, 15, 4, 10, 1, 14, 5, 7 }) },
        { "Menu Blip", "Pocket Console drums and effects", { { "duty1", quarter }, { "tune1", 12 }, { "ornament", fifthOctave }, { "ornamentSpeed", 30 }, { "decay", 90 }, { "sustain", 0 }, { "release", 60 }, { "volume", 4 } } },
    };
    return sounds;
}

//==============================================================================
const std::vector<LaterSound>& earlyConsoleSounds()
{
    enum { pure, buzz, engine, hollow, gravel, slowBuzz, rattle, lowEngine, crackle, noise };
    enum { console, computer };
    static const std::vector<LaterSound> sounds {
        { "Early Console", "Early Console leads", { { "tone1", buzz }, { "level2", 0.4f }, { "tone2", pure }, { "tune2", -12 }, { "sustain", 0.6f }, { "vibrato", 0.25f } } },
        { "Joystick Lead", "Early Console leads", { { "tone1", pure }, { "startTone", 1 + buzz }, { "startTime", 40 }, { "sustain", 0.7f }, { "vibrato", 0.35f }, { "mode", single } } },
        { "One Red Button", "Early Console leads", { { "tone1", engine }, { "sustain", 0.75f }, { "ornament", halfUp }, { "ornamentSpeed", 40 }, { "mode", single } } },
        { "As Out Of Tune As It Was", "Early Console leads", { { "tone1", pure }, { "ownPitches", 1 }, { "sustain", 0.7f }, { "level2", 0.5f }, { "tone2", buzz }, { "tune2", -24 }, { "mode", single } } },
        { "Maze Chaser", "Early Console leads", { { "tone1", pure }, { "level2", 0.7f }, { "tone2", pure }, { "tune2", 12 }, { "fine2", 12 }, { "ornament", trill }, { "ornamentLoops", 1 }, { "ornamentSpeed", 14 }, { "sustain", 0.7f } } },
        { "Cutting Voices", "Early Console leads", { { "tone1", pure }, { "tone2", pure }, { "tune2", 7 }, { "cut", 1 }, { "sustain", 0.7f }, { "vibrato", 0.2f }, { "mode", single } } },
        { "Scratchy Hero", "Early Console leads", { { "tone1", buzz }, { "fine1", -8 }, { "level2", 0.7f }, { "tone2", buzz }, { "fine2", 8 }, { "sustain", 0.6f }, { "glide", 35 }, { "mode", singleJoined } } },
        { "Four Voice Computer", "Early Console leads", { { "model", computer }, { "tone1", pure }, { "ownPitches", 1 }, { "level2", 0.6f }, { "tone2", buzz }, { "sustain", 0.6f }, { "decay", 700 }, { "vibrato", 0.3f } } },
        { "Living Room", "Early Console leads", { { "tone1", buzz }, { "television", 1 }, { "sustain", 0.7f }, { "ornament", above }, { "ornamentSpeed", 40 }, { "volume", 3 } } },
        { "Wood Grain Whistle", "Early Console leads", { { "tone1", pure }, { "tune1", 12 }, { "television", 0.6f }, { "attack", 30 }, { "sustain", 0.8f }, { "vibrato", 0.6f }, { "vibratoRate", 5 }, { "mode", singleJoined }, { "glide", 40 } } },
        { "Rusty Fiddle", "Early Console leads", { { "tone1", hollow }, { "level2", 0.6f }, { "tone2", engine }, { "attack", 60 }, { "sustain", 0.8f }, { "vibrato", 0.4f }, { "mode", single } } },

        { "Tank Bass", "Early Console basses", { { "tone1", engine }, { "tune1", -12 }, { "sustain", 0.8f }, { "mode", single } } },
        { "Buzz Bass", "Early Console basses", { { "tone1", buzz }, { "tune1", -24 }, { "decay", 350 }, { "sustain", 0.4f }, { "mode", single } } },
        { "Gravel Road", "Early Console basses", { { "tone1", gravel }, { "tune1", -12 }, { "level2", 0.7f }, { "tone2", pure }, { "tune2", -12 }, { "sustain", 0.7f }, { "mode", single } } },
        { "Slow Buzz Bass", "Early Console basses", { { "tone1", slowBuzz }, { "tune1", -12 }, { "sustain", 0.8f }, { "level2", 0.4f }, { "tone2", hollow }, { "tune2", -12 }, { "mode", singleJoined }, { "glide", 40 } } },
        { "Square Foot", "Early Console basses", { { "tone1", pure }, { "tune1", -12 }, { "startTone", 1 + noise }, { "startTime", 12 }, { "decay", 250 }, { "sustain", 0.3f }, { "mode", single } } },
        { "Hollow Log", "Early Console basses", { { "tone1", hollow }, { "tune1", -24 }, { "decay", 300 }, { "sustain", 0.2f }, { "release", 100 }, { "mode", single } } },
        { "Two Tracks", "Early Console basses", { { "tone1", buzz }, { "tune1", -12 }, { "ornament", octaves }, { "ornamentLoops", 1 }, { "ornamentFollow", 3 }, { "sustain", 0.6f }, { "mode", single } } },
        { "Low Rattle", "Early Console basses", { { "tone1", rattle }, { "tune1", -12 }, { "level2", 0.6f }, { "tone2", lowEngine }, { "tune2", -24 }, { "sustain", 0.8f }, { "mode", single } } },
        { "Computer Bass", "Early Console basses", { { "model", computer }, { "tone1", buzz }, { "tune1", -24 }, { "ownPitches", 1 }, { "level2", 0.6f }, { "tone2", buzz }, { "tune2", -24 }, { "fine2", 20 }, { "decay", 500 }, { "sustain", 0.5f }, { "mode", single } } },

        { "Bitwise Major", "Early Console arpeggios", { { "tone1", pure }, { "ornament", major }, { "ornamentLoops", 1 }, { "ornamentSpeed", 60 }, { "decay", 700 }, { "sustain", 0.3f }, { "release", 150 } } },
        { "Bitwise Minor", "Early Console arpeggios", { { "tone1", buzz }, { "ornament", minor }, { "ornamentLoops", 1 }, { "ornamentSpeed", 50 }, { "decay", 700 }, { "sustain", 0.4f }, { "release", 150 } } },
        { "Climbing The Vine", "Early Console arpeggios", { { "tone1", pure }, { "ownPitches", 1 }, { "ornament", mine }, { "ornamentLoops", 1 }, { "ornamentLength", 6 }, { "ornamentSpeed", 10 }, { "ornament1", 0 }, { "ornament2", 3 }, { "ornament3", 5 }, { "ornament4", 7 }, { "ornament5", 10 }, { "ornament6", 12 }, { "sustain", 0.6f } } },
        { "Falling Cubes", "Early Console arpeggios", { { "tone1", hollow }, { "ornament", majorFall }, { "ornamentLoops", 1 }, { "ornamentFollow", 5 }, { "sustain", 0.6f }, { "level2", 0.4f }, { "tone2", pure }, { "tune2", 12 } } },
        { "Two Note Chord", "Early Console arpeggios", { { "tone1", engine }, { "tune1", 12 }, { "ornament", fifthOctave }, { "ornamentLoops", 1 }, { "ornamentSpeed", 30 }, { "sustain", 0.6f } } },

        { "Plastic Organ", "Early Console keys", { { "tone1", pure }, { "level2", 0.6f }, { "tone2", pure }, { "tune2", 19 }, { "sustain", 1 }, { "release", 20 }, { "touch", 0 } } },
        { "Paddle Keys", "Early Console keys", { { "tone1", pure }, { "decay", 450 }, { "sustain", 0.1f }, { "release", 120 }, { "level2", 0.4f }, { "tone2", buzz } } },
        { "Tin Music Box", "Early Console keys", { { "tone1", pure }, { "tune1", 24 }, { "level2", 0.5f }, { "tone2", hollow }, { "tune2", 12 }, { "decay", 500 }, { "sustain", 0 }, { "release", 400 }, { "stepped", 0 } } },
        { "Four Keys One Computer", "Early Console keys", { { "model", computer }, { "mode", shareChip }, { "tone1", pure }, { "level2", 0.8f }, { "tone2", buzz }, { "decay", 900 }, { "sustain", 0.4f } } },
        { "Ringing Cartridge", "Early Console keys", { { "tone1", pure }, { "tone2", pure }, { "tune2", 16 }, { "cut", 1 }, { "decay", 900 }, { "sustain", 0 }, { "release", 500 }, { "stepped", 0 } } },
        { "Clicking Harpsichord", "Early Console keys", { { "tone1", engine }, { "level2", 0.6f }, { "tone2", engine }, { "tune2", 12 }, { "decay", 500 }, { "sustain", 0 }, { "release", 70 } } },

        { "Dusty Strings", "Early Console pads", { { "tone1", buzz }, { "fine1", -9 }, { "level2", 0.8f }, { "tone2", hollow }, { "fine2", 9 }, { "attack", 350 }, { "sustain", 0.8f }, { "release", 600 }, { "television", 0.7f }, { "stepped", 0 } } },
        { "Test Card", "Early Console pads", { { "tone1", pure }, { "level2", 0.8f }, { "tone2", pure }, { "fine2", 8 }, { "attack", 250 }, { "sustain", 0.9f }, { "release", 500 }, { "television", 0.9f }, { "stepped", 0 }, { "volume", 2 } } },
        { "Desert Planet", "Early Console pads", { { "tone1", lowEngine }, { "level2", 0.7f }, { "tone2", pure }, { "tune2", 7 }, { "attack", 700 }, { "sustain", 0.8f }, { "release", 1200 }, { "vibrato", 0.3f }, { "vibratoRate", 4 }, { "television", 0.5f }, { "stepped", 0 } } },
        { "Hum Of The Computer", "Early Console pads", { { "model", computer }, { "tone1", rattle }, { "level2", 0.7f }, { "tone2", engine }, { "fine2", 14 }, { "attack", 400 }, { "sustain", 0.8f }, { "release", 700 }, { "stepped", 0 }, { "television", 0.4f } } },

        { "Tank On The Move", "Early Console drums and effects", { { "tone1", lowEngine }, { "tune1", -24 }, { "level2", 0.6f }, { "tone2", crackle }, { "tune2", -24 }, { "sustain", 0.9f }, { "vibrato", 0.5f }, { "vibratoRate", 9 }, { "vibratoDelay", 0 } } },
        { "Asteroid Hit", "Early Console drums and effects", { { "tone1", noise }, { "tune1", -12 }, { "pitchDrop", 24 }, { "pitchDropTime", 400 }, { "decay", 900 }, { "sustain", 0 }, { "release", 500 } } },
        { "Falling Bomb", "Early Console drums and effects", { { "tone1", pure }, { "tune1", 12 }, { "pitchDrop", 30 }, { "pitchDropTime", 1300 }, { "ownPitches", 1 }, { "sustain", 0.7f }, { "decay", 2500 } } },
        { "Player One Ready", "Early Console drums and effects", { { "tone1", buzz }, { "ornament", mine }, { "ornamentLength", 4 }, { "ornamentSpeed", 9 }, { "ornament1", 0 }, { "ornament2", 0 }, { "ornament3", 7 }, { "ornament4", 7 }, { "ownPitches", 1 }, { "decay", 900 }, { "sustain", 0.2f } } },
        { "Early Snare", "Early Console drums and effects", { { "tone1", noise }, { "decay", 160 }, { "sustain", 0 }, { "release", 120 }, { "level2", 0.6f }, { "tone2", buzz }, { "tune2", -12 }, { "volume", 3 } } },
        { "Early Kick", "Early Console drums and effects", { { "tone1", pure }, { "tune1", -24 }, { "pitchDrop", 36 }, { "pitchDropTime", 60 }, { "decay", 200 }, { "sustain", 0 }, { "release", 150 }, { "startTone", 1 + noise }, { "startTime", 10 }, { "volume", 2 } } },
        { "Early Hat", "Early Console drums and effects", { { "tone1", noise }, { "tune1", 24 }, { "decay", 60 }, { "sustain", 0 }, { "release", 40 }, { "volume", 6 } } },
        { "Racing Start", "Early Console drums and effects", { { "tone1", engine }, { "tune1", -12 }, { "level2", 0.5f }, { "tone2", engine }, { "tune2", -12 }, { "fine2", 25 }, { "pitchDrop", -24 }, { "pitchDropTime", 1500 }, { "sustain", 0.9f }, { "ownPitches", 0.6f } } },
        { "Crackling Fire", "Early Console drums and effects", { { "tone1", crackle }, { "tune1", -24 }, { "sustain", 0.8f }, { "level2", 0.3f }, { "tone2", noise }, { "tune2", -12 }, { "release", 300 } } },
        { "Robot Says No", "Early Console drums and effects", { { "tone1", gravel }, { "tone2", pure }, { "tune2", -5 }, { "cut", 1 }, { "ornament", below }, { "ornamentLoops", 1 }, { "ornamentSpeed", 8 }, { "decay", 700 }, { "sustain", 0.3f } } },
        { "Swamp Jump", "Early Console drums and effects", { { "tone1", pure }, { "pitchDrop", -19 }, { "pitchDropTime", 250 }, { "ownPitches", 1 }, { "decay", 400 }, { "sustain", 0 }, { "release", 100 }, { "volume", 3 } } },
        { "Laser Sweep", "Early Console drums and effects", { { "tone1", hollow }, { "tune1", 12 }, { "pitchDrop", 36 }, { "pitchDropTime", 250 }, { "decay", 450 }, { "sustain", 0 }, { "volume", 2 } } },
        { "Alarm In Sector Two", "Early Console drums and effects", { { "tone1", buzz }, { "tune1", 12 }, { "ornament", mine }, { "ornamentLoops", 1 }, { "ornamentLength", 2 }, { "ornamentSpeed", 5 }, { "ornament1", 0 }, { "ornament2", -6 }, { "sustain", 0.8f } } },
        { "Descending Fleet", "Early Console drums and effects", { { "tone1", rattle }, { "tune1", -12 }, { "ornament", mine }, { "ornamentLoops", 1 }, { "ornamentLength", 4 }, { "ornamentSpeed", 4 }, { "ornament1", 0 }, { "ornament2", -1 }, { "ornament3", -3 }, { "ornament4", -5 }, { "sustain", 0.7f }, { "mode", single } } },
        { "Broken Aerial", "Early Console drums and effects", { { "tone1", noise }, { "tone2", engine }, { "tune2", -12 }, { "cut", 1 }, { "television", 1 }, { "sustain", 0.8f }, { "volume", 3 } } },
        { "Score Counting Up", "Early Console drums and effects", { { "tone1", pure }, { "tune1", 24 }, { "ornament", trill }, { "ornamentLoops", 1 }, { "ornamentSpeed", 25 }, { "decay", 500 }, { "sustain", 0 }, { "ownPitches", 1 }, { "volume", 2 } } },
    };
    return sounds;
}

//==============================================================================
const std::vector<LaterSound>& computer16Sounds()
{
    enum { falling, rising, upAndDown };
    enum { inMiddle, across, twoApart };
    static const std::vector<LaterSound> sounds {
        { "16-Bit Computer", "16-Bit Computer leads", { { "level2", 0.6f }, { "fine2", 9 }, { "level3", 0.5f }, { "place", twoApart }, { "sustain", 0.75f }, { "vibrato", 0.3f }, { "buzz", 0.35f }, { "buzzTune", -24 } } },
        { "Demo Scene Lead", "16-Bit Computer leads", { { "timer", 1 }, { "timerFine", 12 }, { "sustain", 0.8f }, { "vibrato", 0.35f }, { "ornament", halfUp }, { "ornamentSpeed", 50 }, { "mode", single } } },
        { "Cracktro", "16-Bit Computer leads", { { "timer", 0.8f }, { "timerFine", 18 }, { "level2", 0.6f }, { "tune2", 12 }, { "place", twoApart }, { "sustain", 0.75f }, { "mode", singleJoined }, { "glide", 40 } } },
        { "Plain Squares", "16-Bit Computer leads", { { "level2", 0.7f }, { "fine2", 7 }, { "place", twoApart }, { "sustain", 0.8f }, { "vibrato", 0.3f } } },
        { "Beige Case Flute", "16-Bit Computer leads", { { "attack", 60 }, { "tune1", 12 }, { "sustain", 0.85f }, { "noise", 0.15f }, { "noisePitch", 28 }, { "noiseDecay", 60 }, { "vibrato", 0.5f }, { "vibratoRate", 5 }, { "mode", single } } },
        { "Green Desktop", "16-Bit Computer leads", { { "decay", 900 }, { "sustain", 0.6f }, { "level2", 0.6f }, { "tune2", 7 }, { "ornament", flick }, { "ornamentSpeed", 50 }, { "vibrato", 0.25f } } },
        { "Hollow Timer", "16-Bit Computer leads", { { "timer", 1 }, { "timerTune", 12 }, { "timerFine", 3 }, { "sustain", 0.8f }, { "attack", 15 }, { "vibrato", 0.3f }, { "mode", single } } },
        { "Fifth Column", "16-Bit Computer leads", { { "timer", 1 }, { "timerTune", 7 }, { "timerFine", 0 }, { "sustain", 0.8f }, { "ornament", slideUp }, { "mode", single } } },
        { "Tape Loading Hero", "16-Bit Computer leads", { { "level1", 0.6f }, { "buzz", 0.7f }, { "buzzTune", 0 }, { "buzzShape", rising }, { "coarse", 1 }, { "sustain", 0.7f }, { "vibrato", 0.35f }, { "mode", single } } },
        { "Shooting Star", "16-Bit Computer leads", { { "timer", 0.9f }, { "timerFine", 30 }, { "pitchDrop", 12 }, { "pitchDropTime", 80 }, { "sustain", 0.7f }, { "release", 350 }, { "vibrato", 0.3f } } },

        { "Buzzer Bass", "16-Bit Computer basses", { { "level1", 0 }, { "buzz", 1 }, { "buzzShape", falling }, { "buzzTune", -12 }, { "mode", single } } },
        { "Buzz And Square", "16-Bit Computer basses", { { "level1", 0.6f }, { "tune1", -12 }, { "fine1", 5 }, { "buzz", 0.9f }, { "buzzTune", -12 }, { "sustain", 0.7f }, { "mode", single } } },
        { "Cut Buzz", "16-Bit Computer basses", { { "level1", 0 }, { "tune1", -12 }, { "fine1", 8 }, { "buzz", 1 }, { "buzzTune", -12 }, { "buzzCut", 1 }, { "mode", single } } },
        { "Octave Cut", "16-Bit Computer basses", { { "level1", 0 }, { "tune1", 0 }, { "buzz", 1 }, { "buzzTune", -12 }, { "buzzCut", 1 }, { "buzzShape", rising }, { "mode", single } } },
        { "Triangle Buzz", "16-Bit Computer basses", { { "level1", 0 }, { "buzz", 1 }, { "buzzShape", upAndDown }, { "buzzTune", -12 }, { "mode", singleJoined }, { "glide", 60 } } },
        { "Spectral Keys Bass", "16-Bit Computer basses", { { "level1", 0 }, { "buzz", 1 }, { "buzzTune", -24 }, { "coarse", 1 }, { "chipTuning", 1 }, { "mode", single } } },
        { "Syncing Drive", "16-Bit Computer basses", { { "level1", 0.3f }, { "tune1", 7 }, { "buzz", 1 }, { "buzzTune", -12 }, { "buzzCut", 0.8f }, { "pitchDrop", 7 }, { "pitchDropTime", 120 }, { "mode", single } } },
        { "Short Buzz", "16-Bit Computer basses", { { "level1", 0.4f }, { "tune1", -12 }, { "decay", 200 }, { "sustain", 0 }, { "buzz", 1 }, { "buzzTune", -12 }, { "buzzTime", 140 }, { "mode", single } } },
        { "Square Cellar", "16-Bit Computer basses", { { "tune1", -12 }, { "level3", 0.6f }, { "tune3", -24 }, { "decay", 350 }, { "sustain", 0.4f }, { "mode", single } } },
        { "Timer Bass", "16-Bit Computer basses", { { "tune1", -12 }, { "timer", 1 }, { "timerTune", -12 }, { "timerFine", 6 }, { "decay", 500 }, { "sustain", 0.6f }, { "mode", single } } },
        { "Octaves In Rom", "16-Bit Computer basses", { { "tune1", -12 }, { "level1", 0.6f }, { "buzz", 0.8f }, { "buzzTune", -24 }, { "ornament", octaves }, { "ornamentLoops", 1 }, { "ornamentFollow", 3 }, { "sustain", 0.6f }, { "mode", single } } },

        { "Major Disk", "16-Bit Computer arpeggios", { { "ornament", major }, { "ornamentLoops", 1 }, { "ornamentSpeed", 50 }, { "decay", 1200 }, { "sustain", 0.5f }, { "release", 250 } } },
        { "Minor Disk", "16-Bit Computer arpeggios", { { "ornament", minor }, { "ornamentLoops", 1 }, { "ornamentSpeed", 50 }, { "level2", 0.6f }, { "tune2", 12 }, { "place", twoApart }, { "decay", 1200 }, { "sustain", 0.5f } } },
        { "Seventh Floppy", "16-Bit Computer arpeggios", { { "ornament", seventh }, { "ornamentLoops", 1 }, { "ornamentSpeed", 50 }, { "timer", 0.8f }, { "timerFine", 14 }, { "sustain", 0.7f }, { "release", 300 } } },
        { "Greetings Scroller", "16-Bit Computer arpeggios", { { "ornament", mine }, { "ornamentLoops", 1 }, { "ornamentLength", 6 }, { "ornamentFollow", 5 }, { "ornament1", 0 }, { "ornament2", 7 }, { "ornament3", 12 }, { "ornament4", 15 }, { "ornament5", 12 }, { "ornament6", 7 }, { "sustain", 0.7f }, { "level2", 0.5f }, { "fine2", 10 }, { "place", twoApart } } },
        { "Suspended Raster", "16-Bit Computer arpeggios", { { "ornament", suspended }, { "ornamentLoops", 1 }, { "ornamentSpeed", 25 }, { "attack", 120 }, { "sustain", 0.75f }, { "release", 500 }, { "buzz", 0.4f }, { "buzzTune", -12 } } },
        { "Buzzing Chord", "16-Bit Computer arpeggios", { { "level1", 0 }, { "buzz", 1 }, { "buzzTune", 0 }, { "ornament", minorFall }, { "ornamentLoops", 1 }, { "ornamentSpeed", 50 } } },

        { "Office Piano", "16-Bit Computer keys", { { "decay", 900 }, { "sustain", 0 }, { "release", 200 }, { "level2", 0.6f }, { "tune2", 12 } } },
        { "Three Keys, Three Squares", "16-Bit Computer keys", { { "mode", shareChip }, { "level2", 0.8f }, { "level3", 0.8f }, { "tune3", 0 }, { "place", across }, { "decay", 1500 }, { "sustain", 0.6f }, { "vibrato", 0.2f } } },
        { "Icon Bells", "16-Bit Computer keys", { { "tune1", 12 }, { "level2", 0.7f }, { "tune2", 31 }, { "level3", 0.5f }, { "tune3", 0 }, { "decay", 1500 }, { "sustain", 0 }, { "release", 1200 }, { "stepped", 0 } } },
        { "Public Domain Organ", "16-Bit Computer keys", { { "level2", 0.7f }, { "tune2", 12 }, { "level3", 0.6f }, { "tune3", 19 }, { "sustain", 1 }, { "release", 20 }, { "touch", 0 } } },
        { "Wire Harp", "16-Bit Computer keys", { { "timer", 1 }, { "timerFine", 5 }, { "decay", 800 }, { "sustain", 0 }, { "release", 600 }, { "stepped", 0 }, { "place", inMiddle } } },
        { "Mouse Click Marimba", "16-Bit Computer keys", { { "decay", 220 }, { "sustain", 0 }, { "release", 180 }, { "level3", 0.7f }, { "tune3", -12 }, { "noise", 0.4f }, { "noisePitch", 30 }, { "noiseDecay", 12 } } },
        { "Buzz Clavier", "16-Bit Computer keys", { { "level1", 0.5f }, { "decay", 350 }, { "sustain", 0 }, { "buzz", 0.9f }, { "buzzTune", 0 }, { "buzzTime", 350 }, { "buzzShape", rising } } },

        { "Monochrome Strings", "16-Bit Computer pads", { { "level1", 0.7f }, { "fine1", -8 }, { "level2", 0.7f }, { "fine2", 8 }, { "level3", 0.5f }, { "place", twoApart }, { "timer", 0.8f }, { "timerFine", 10 }, { "attack", 400 }, { "sustain", 0.8f }, { "release", 800 }, { "stepped", 0 } } },
        { "Slow Raster Bars", "16-Bit Computer pads", { { "timer", 1 }, { "timerFine", 2 }, { "attack", 600 }, { "sustain", 0.85f }, { "release", 1000 }, { "stepped", 0 }, { "vibrato", 0.15f } } },
        { "Night Shift", "16-Bit Computer pads", { { "level2", 0.6f }, { "tune2", 7 }, { "level3", 0.7f }, { "tune3", -12 }, { "place", across }, { "attack", 300 }, { "sustain", 0.7f }, { "release", 900 }, { "stepped", 0 }, { "vibrato", 0.2f }, { "vibratoRate", 4 } } },
        { "Humming Monitor", "16-Bit Computer pads", { { "level1", 0.5f }, { "attack", 250 }, { "sustain", 0.8f }, { "release", 500 }, { "buzz", 0.5f }, { "buzzShape", upAndDown }, { "buzzTune", 0 }, { "buzzFine", 6 }, { "stepped", 0 } } },

        { "Computer Kick", "16-Bit Computer drums and effects", { { "tune1", -24 }, { "pitchDrop", 36 }, { "pitchDropTime", 70 }, { "decay", 260 }, { "sustain", 0 }, { "release", 200 }, { "noise", 0.5f }, { "noisePitch", 26 }, { "noiseDecay", 20 }, { "volume", 2 } } },
        { "Computer Snare", "16-Bit Computer drums and effects", { { "level1", 0.6f }, { "tune1", -5 }, { "pitchDrop", 12 }, { "pitchDropTime", 40 }, { "decay", 130 }, { "sustain", 0 }, { "noise", 1 }, { "noisePitch", 25 }, { "noiseDecay", 220 } } },
        { "Computer Hat", "16-Bit Computer drums and effects", { { "level1", 0 }, { "noise", 1 }, { "noisePitch", 31 }, { "noiseDecay", 60 }, { "volume", 5 } } },
        { "Low Noise Rumble", "16-Bit Computer drums and effects", { { "level1", 0 }, { "noise", 1 }, { "noisePitch", 1 }, { "noiseDecay", 2500 }, { "mode", single } } },
        { "Key Click", "16-Bit Computer drums and effects", { { "tune1", 24 }, { "decay", 60 }, { "sustain", 0 }, { "release", 40 }, { "pitchDrop", 24 }, { "pitchDropTime", 15 }, { "volume", 6 } } },
        { "Bombs On The Screen", "16-Bit Computer drums and effects", { { "level1", 0.5f }, { "tune1", -12 }, { "pitchDrop", 24 }, { "pitchDropTime", 700 }, { "noise", 0.9f }, { "noisePitch", 6 }, { "noiseDecay", 1400 }, { "decay", 1400 }, { "sustain", 0 } } },
        { "Buzz Siren", "16-Bit Computer drums and effects", { { "level1", 0 }, { "buzz", 1 }, { "buzzTune", 0 }, { "buzzCut", 1 }, { "tune1", 5 }, { "vibrato", 1 }, { "vibratoRate", 2 }, { "vibratoDelay", 0 }, { "ornament", trill }, { "ornamentLoops", 1 }, { "ornamentSpeed", 6 } } },
        { "Drive Seeking", "16-Bit Computer drums and effects", { { "level1", 0.6f }, { "tune1", -24 }, { "ornament", mine }, { "ornamentLoops", 1 }, { "ornamentLength", 5 }, { "ornamentSpeed", 14 }, { "ornament1", 0 }, { "ornament2", 12 }, { "ornament3", -5 }, { "ornament4", 7 }, { "ornament5", 0 }, { "noise", 0.3f }, { "noisePitch", 12 }, { "noiseDecay", 1500 }, { "sustain", 0.6f } } },
        { "Extra Life", "16-Bit Computer drums and effects", { { "ornament", mine }, { "ornamentLength", 6 }, { "ornamentSpeed", 16 }, { "ornament1", -12 }, { "ornament2", -5 }, { "ornament3", 0 }, { "ornament4", 4 }, { "ornament5", 7 }, { "ornament6", 12 }, { "timer", 0.7f }, { "decay", 1500 }, { "sustain", 0.4f } } },
        { "Diving Submarine", "16-Bit Computer drums and effects", { { "level1", 0 }, { "buzz", 1 }, { "buzzShape", upAndDown }, { "buzzTune", -12 }, { "pitchDrop", 24 }, { "pitchDropTime", 1200 } } },
        { "Timer Gone Wild", "16-Bit Computer drums and effects", { { "timer", 1 }, { "timerTune", 13 }, { "timerFine", 40 }, { "pitchDrop", -24 }, { "pitchDropTime", 400 }, { "decay", 900 }, { "sustain", 0.3f } } },
        { "Printer Chatter", "16-Bit Computer drums and effects", { { "level1", 0.4f }, { "tune1", 19 }, { "ornament", fallingOctaves }, { "ornamentLoops", 1 }, { "ornamentSpeed", 18 }, { "noise", 0.5f }, { "noisePitch", 22 }, { "noiseDecay", 700 }, { "decay", 700 }, { "sustain", 0 } } },
    };
    return sounds;
}

//==============================================================================
const std::vector<LaterSound>& smallWavesSounds()
{
    enum { card, cartridge, arcade };
    static const std::vector<LaterSound> sounds {
        { "Small Waves", "Small Waves leads", { { "wave1", w::strings }, { "level2", 0.6f }, { "wave2", w::triangle }, { "fine2", 8 }, { "apart", 0.6f }, { "sustain", 0.7f }, { "vibrato", 0.25f } } },
        { "Card Slot Lead", "Small Waves leads", { { "wave1", w::reed }, { "sustain", 0.8f }, { "ornament", halfUp }, { "ornamentSpeed", 50 }, { "vibrato", 0.35f }, { "mode", single } } },
        { "Spaceship Solo", "Small Waves leads", { { "model", cartridge }, { "wave1", w::doubleSaw }, { "level2", 0.6f }, { "wave2", w::saw }, { "fine2", 11 }, { "apart", 0.5f }, { "sustain", 0.8f }, { "mode", singleJoined }, { "glide", 45 }, { "vibrato", 0.3f } } },
        { "Cabinet In The Corner", "Small Waves leads", { { "model", arcade }, { "wave1", w::teeth }, { "level2", 0.45f }, { "wave2", w::hollow }, { "tune2", 7 }, { "sustain", 0.55f }, { "decay", 1400 }, { "pitchDrop", -5 }, { "pitchDropTime", 70 }, { "vibrato", 0.2f } } },
        { "Insert Coin", "Small Waves leads", { { "model", arcade }, { "wave1", w::organ }, { "sustain", 0.7f }, { "decay", 700 }, { "ornament", flick }, { "ornamentSpeed", 45 } } },
        { "Paper Trumpet", "Small Waves leads", { { "wave1", w::brass }, { "startWave", 1 + w::thin }, { "startTime", 40 }, { "attack", 15 }, { "sustain", 0.8f }, { "vibrato", 0.35f }, { "mode", single } } },
        { "Ghost In The Maze", "Small Waves leads", { { "model", arcade }, { "wave1", w::sine }, { "tune1", 12 }, { "vibrato", 1 }, { "vibratoRate", 7 }, { "vibratoDelay", 0 }, { "sustain", 0.8f }, { "mode", singleJoined }, { "glide", 60 } } },
        { "Shrine Flute", "Small Waves leads", { { "wave1", w::triangle }, { "attack", 45 }, { "sustain", 0.85f }, { "noise", 0.12f }, { "noisePitch", 60000 }, { "noiseDecay", 90 }, { "vibrato", 0.45f }, { "ornament", slideUp }, { "mode", single } } },
        { "Long Tail Lead", "Small Waves leads", { { "model", cartridge }, { "wave1", w::quarter }, { "level2", 0.7f }, { "wave2", w::brass }, { "tune2", -12 }, { "sustain", 0.75f }, { "vibrato", 0.3f }, { "mode", single } } },
        { "Hand Drawn", "Small Waves leads", with ({ { "wave1", w::own }, { "sustain", 0.75f }, { "vibrato", 0.3f }, { "ornament", above }, { "ornamentSpeed", 45 } },
            { 16, 22, 27, 30, 31, 30, 27, 22, 26, 29, 28, 23, 16, 10, 8, 9, 15, 22, 23, 21, 15, 8, 3, 2, 5, 9, 4, 1, 0, 1, 4, 9 }) },
        { "Vowel Movement", "Small Waves leads", { { "wave1", w::ah }, { "startWave", 1 + w::oo }, { "startTime", 180 }, { "attack", 30 }, { "sustain", 0.85f }, { "vibrato", 0.4f }, { "mode", singleJoined }, { "glide", 50 } } },

        { "Card Bass", "Small Waves basses", { { "wave1", w::softBass }, { "tune1", -12 }, { "startWave", 1 + w::doubleSaw }, { "startTime", 30 }, { "decay", 400 }, { "sustain", 0.6f }, { "mode", single } } },
        { "Cartridge Bass", "Small Waves basses", { { "model", cartridge }, { "wave1", w::doubleSaw }, { "tune1", -24 }, { "level2", 0.6f }, { "wave2", w::square }, { "tune2", -12 }, { "fine2", 5 }, { "decay", 350 }, { "sustain", 0.5f }, { "mode", single } } },
        { "Bent Bass", "Small Waves basses", { { "wave1", w::sine }, { "tune1", -12 }, { "wave2", w::sine }, { "tune2", -12 }, { "fine2", 0 }, { "bends", 0.7f }, { "bendFade", 300 }, { "decay", 600 }, { "sustain", 0.5f }, { "mode", single } } },
        { "Slap Card", "Small Waves basses", { { "wave1", w::reed }, { "tune1", -12 }, { "startWave", 1 + w::teeth }, { "startTime", 25 }, { "decay", 220 }, { "sustain", 0.25f }, { "mode", single } } },
        { "Stair Bass", "Small Waves basses", { { "model", arcade }, { "wave1", w::stairs }, { "tune1", -12 }, { "level2", 0.6f }, { "wave2", w::triangle }, { "tune2", -24 }, { "sustain", 0.7f }, { "mode", singleJoined }, { "glide", 35 } } },
        { "Hollow Cartridge", "Small Waves basses", { { "model", cartridge }, { "wave1", w::hollow }, { "tune1", -12 }, { "decay", 500 }, { "sustain", 0.4f }, { "release", 60 }, { "mode", single } } },
        { "Octave Runner", "Small Waves basses", { { "wave1", w::doubleSaw }, { "tune1", -12 }, { "ornament", octaves }, { "ornamentLoops", 1 }, { "ornamentFollow", 3 }, { "sustain", 0.5f }, { "mode", single } } },
        { "Grinding Metal Bass", "Small Waves basses", { { "wave1", w::metal }, { "tune1", -24 }, { "level2", 0.8f }, { "wave2", w::sine }, { "tune2", -12 }, { "decay", 700 }, { "sustain", 0.6f }, { "mode", single } } },

        { "Card Harp", "Small Waves keys", { { "wave1", w::harp }, { "decay", 800 }, { "sustain", 0 }, { "release", 500 }, { "stepped", 0 }, { "level2", 0.4f }, { "wave2", w::sine }, { "tune2", 12 } } },
        { "Temple Bells", "Small Waves keys", { { "wave1", w::bell }, { "level2", 0.5f }, { "wave2", w::bell }, { "tune2", 19 }, { "apart", 0.5f }, { "decay", 2000 }, { "sustain", 0 }, { "release", 1500 }, { "stepped", 0 } } },
        { "Bent Tines", "Small Waves keys", { { "wave1", w::sine }, { "wave2", w::sine }, { "tune2", 24 }, { "fine2", 2 }, { "bends", 0.5f }, { "bendFade", 250 }, { "decay", 1300 }, { "sustain", 0 }, { "release", 300 }, { "stepped", 0 } } },
        { "Arcade Organ", "Small Waves keys", { { "model", arcade }, { "wave1", w::organ }, { "level2", 0.6f }, { "wave2", w::organ }, { "tune2", 12 }, { "sustain", 1 }, { "release", 30 }, { "touch", 0 } } },
        { "Cartridge Piano", "Small Waves keys", { { "model", cartridge }, { "wave1", w::strings }, { "startWave", 1 + w::saw }, { "startTime", 35 }, { "decay", 1000 }, { "sustain", 0 }, { "release", 180 } } },
        { "Kalimba Card", "Small Waves keys", { { "wave1", w::sine }, { "startWave", 1 + w::teeth }, { "startTime", 20 }, { "decay", 450 }, { "sustain", 0 }, { "release", 350 }, { "level2", 0.3f }, { "wave2", w::sine }, { "tune2", 31 }, { "stepped", 0 } } },
        { "Koto Of 32 Steps", "Small Waves keys", { { "wave1", w::reed }, { "startWave", 1 + w::thin }, { "startTime", 60 }, { "decay", 700 }, { "sustain", 0 }, { "release", 250 }, { "ornament", below }, { "ornamentSpeed", 60 }, { "pitchDrop", 0.6f }, { "pitchDropTime", 120 } } },
        { "Clavinet Chip", "Small Waves keys", { { "model", cartridge }, { "wave1", w::teeth }, { "decay", 400 }, { "sustain", 0.1f }, { "release", 50 }, { "level2", 0.5f }, { "wave2", w::quarter }, { "fine2", 4 } } },

        { "Cartridge Strings", "Small Waves pads", { { "model", cartridge }, { "wave1", w::strings }, { "fine1", -8 }, { "level2", 0.8f }, { "wave2", w::strings }, { "fine2", 8 }, { "apart", 0.9f }, { "attack", 350 }, { "sustain", 0.85f }, { "release", 700 }, { "stepped", 0 } } },
        { "Card Choir", "Small Waves pads", { { "wave1", w::ah }, { "fine1", -6 }, { "level2", 0.8f }, { "wave2", w::oo }, { "fine2", 7 }, { "apart", 0.7f }, { "attack", 250 }, { "sustain", 0.85f }, { "release", 600 }, { "vibrato", 0.25f }, { "stepped", 0 } } },
        { "Space Between Stars", "Small Waves pads", { { "wave1", w::sine }, { "wave2", w::sine }, { "tune2", -12 }, { "bends", 0.25f }, { "attack", 900 }, { "sustain", 0.9f }, { "release", 1600 }, { "stepped", 0 }, { "vibrato", 0.2f }, { "vibratoRate", 3.5f } } },
        { "Slow Reeds", "Small Waves pads", { { "wave1", w::reed }, { "level2", 0.7f }, { "wave2", w::hollow }, { "tune2", -12 }, { "fine2", 5 }, { "apart", 0.4f }, { "attack", 450 }, { "sustain", 0.8f }, { "release", 800 }, { "stepped", 0 } } },
        { "Glass Harbour", "Small Waves pads", { { "wave1", w::bell }, { "level2", 0.7f }, { "wave2", w::triangle }, { "fine2", 9 }, { "apart", 0.8f }, { "attack", 500 }, { "sustain", 0.75f }, { "release", 1300 }, { "stepped", 0 } } },
        { "Melting Snow", "Small Waves pads", { { "model", cartridge }, { "wave1", w::oo }, { "startWave", 1 + w::strings }, { "startTime", 700 }, { "level2", 0.5f }, { "wave2", w::harp }, { "tune2", 12 }, { "attack", 200 }, { "sustain", 0.8f }, { "release", 1000 }, { "stepped", 0 } } },

        { "Stage Clear", "Small Waves arpeggios", { { "ornament", major }, { "ornamentLoops", 1 }, { "ornamentSpeed", 60 }, { "wave1", w::quarter }, { "decay", 900 }, { "sustain", 0.4f }, { "release", 250 } } },
        { "Stage Lost", "Small Waves arpeggios", { { "ornament", minorFall }, { "ornamentLoops", 1 }, { "ornamentSpeed", 30 }, { "wave1", w::reed }, { "decay", 1200 }, { "sustain", 0.4f }, { "release", 300 } } },
        { "Cartridge Cascade", "Small Waves arpeggios", { { "model", cartridge }, { "ornament", seventh }, { "ornamentLoops", 1 }, { "ornamentFollow", 5 }, { "wave1", w::harp }, { "level2", 0.6f }, { "wave2", w::harp }, { "tune2", 12 }, { "apart", 0.8f }, { "sustain", 0.6f }, { "release", 400 } } },
        { "Twinkling Arcade", "Small Waves arpeggios", { { "model", arcade }, { "ornament", suspended }, { "ornamentLoops", 1 }, { "ornamentSpeed", 22 }, { "wave1", w::sine }, { "tune1", 12 }, { "decay", 900 }, { "sustain", 0.4f }, { "release", 400 } } },
        { "Racing The Sun", "Small Waves arpeggios", { { "ornament", mine }, { "ornamentLoops", 1 }, { "ornamentLength", 8 }, { "ornamentFollow", 3 }, { "ornament1", 0 }, { "ornament2", 0 }, { "ornament3", 12 }, { "ornament4", 0 }, { "ornament5", 10 }, { "ornament6", 0 }, { "ornament7", 7 }, { "ornament8", 5 }, { "wave1", w::doubleSaw }, { "tune1", -12 }, { "sustain", 0.7f }, { "mode", single } } },

        { "Card Kick", "Small Waves drums and effects", { { "wave1", w::sine }, { "tune1", -24 }, { "pitchDrop", 36 }, { "pitchDropTime", 80 }, { "decay", 300 }, { "sustain", 0 }, { "release", 200 }, { "volume", 2 } } },
        { "Card Snare", "Small Waves drums and effects", { { "wave1", w::triangle }, { "decay", 110 }, { "sustain", 0 }, { "pitchDrop", 9 }, { "pitchDropTime", 40 }, { "noise", 1 }, { "noisePitch", 45000 }, { "noiseDecay", 200 } } },
        { "Card Hat", "Small Waves drums and effects", { { "level1", 0 }, { "noise", 1 }, { "noisePitch", 110000 }, { "noiseDecay", 70 }, { "volume", 5 } } },
        { "Player Down", "Small Waves drums and effects", { { "model", arcade }, { "wave1", w::sine }, { "pitchDrop", 24 }, { "pitchDropTime", 900 }, { "vibrato", 1 }, { "vibratoRate", 12 }, { "vibratoDelay", 0 }, { "decay", 1300 }, { "sustain", 0 } } },
        { "Eating Dots", "Small Waves drums and effects", { { "model", arcade }, { "wave1", w::softBass }, { "ornament", mine }, { "ornamentLoops", 1 }, { "ornamentLength", 4 }, { "ornamentSpeed", 28 }, { "ornament1", -12 }, { "ornament2", -5 }, { "ornament3", 2 }, { "ornament4", -5 }, { "sustain", 0.8f } } },
        { "Bonus Fruit", "Small Waves drums and effects", { { "model", arcade }, { "wave1", w::quarter }, { "tune1", 12 }, { "pitchDrop", -19 }, { "pitchDropTime", 180 }, { "decay", 350 }, { "sustain", 0 }, { "release", 100 }, { "volume", 2 } } },
        { "Wobbling Saucer", "Small Waves drums and effects", { { "wave1", w::hollow }, { "wave2", w::sine }, { "tune2", -36 }, { "bends", 0.6f }, { "sustain", 0.8f }, { "vibrato", 0.6f }, { "vibratoRate", 3 }, { "vibratoDelay", 0 } } },
        { "Broken Radio Card", "Small Waves drums and effects", { { "wave1", w::metal }, { "wave2", w::metal }, { "tune2", -7 }, { "bends", 0.8f }, { "decay", 1200 }, { "sustain", 0.4f } } },
        { "Boss Explodes", "Small Waves drums and effects", { { "level1", 0.5f }, { "wave1", w::metal }, { "tune1", -24 }, { "pitchDrop", 24 }, { "pitchDropTime", 500 }, { "noise", 1 }, { "noisePitch", 7000 }, { "noiseDecay", 1600 }, { "mode", single }, { "decay", 1300 }, { "sustain", 0 } } },
        { "Warp Zone", "Small Waves drums and effects", { { "wave1", w::saw }, { "wave2", w::triangle }, { "tune2", 5 }, { "bends", 0.75f }, { "bendFade", 900 }, { "pitchDrop", -24 }, { "pitchDropTime", 1000 }, { "sustain", 0.7f }, { "release", 500 } } },
        { "Card Tom", "Small Waves drums and effects", { { "wave1", w::triangle }, { "tune1", -12 }, { "pitchDrop", 12 }, { "pitchDropTime", 160 }, { "decay", 450 }, { "sustain", 0 }, { "release", 250 }, { "noise", 0.25f }, { "noisePitch", 15000 }, { "noiseDecay", 40 } } },
        { "Shuffled Papers", "Small Waves drums and effects", { { "level1", 0.3f }, { "wave1", w::teeth }, { "tune1", 24 }, { "ornament", fallingOctaves }, { "ornamentLoops", 1 }, { "ornamentSpeed", 40 }, { "noise", 0.7f }, { "noisePitch", 30000 }, { "noiseDecay", 500 }, { "decay", 500 }, { "sustain", 0 } } },
    };
    return sounds;
}

//==============================================================================
const std::vector<LaterSound>& soundCardSounds()
{
    enum { two, twoSideBySide, chain, oneAndChain, pairs, threeHeard };
    enum { sine, halfSine, folded, quarterSine, rests, foldedRests, square, curvedSaw };
    enum { x05, x1, x2, x3, x4, x5, x6, x7, x8, x9, x10, x12, x15 };
    static const std::vector<LaterSound> sounds {
        { "Sound Card", "Sound Card keys", { { "arrangement", pairs }, { "feedback", 4 }, { "level1", 0.62f }, { "decay1", 700 }, { "sustain1", 0.3f }, { "level2", 0.9f }, { "ratio3", x2 }, { "level3", 0.55f }, { "ratio4", x1 }, { "wave4", halfSine }, { "decay2", 2500 }, { "sustain2", 0.5f }, { "decay4", 2500 }, { "sustain4", 0.5f }, { "twice", 8 }, { "release2", 250 }, { "release4", 250 } } },
        { "Shareware Piano", "Sound Card keys", { { "feedback", 3 }, { "ratio1", x1 }, { "level1", 0.63f }, { "decay1", 500 }, { "sustain1", 0.15f }, { "wave2", halfSine }, { "decay2", 1800 }, { "sustain2", 0 }, { "release2", 180 } } },
        { "Honky Tonk Card", "Sound Card keys", { { "feedback", 4 }, { "ratio1", x3 }, { "level1", 0.55f }, { "decay1", 600 }, { "sustain1", 0.1f }, { "decay2", 1600 }, { "sustain2", 0 }, { "twice", 20 } } },
        { "Adventure Harpsichord", "Sound Card keys", { { "feedback", 5 }, { "wave1", folded }, { "ratio1", x4 }, { "level1", 0.6f }, { "sustain1", 0.7f }, { "wave2", foldedRests }, { "decay2", 1200 }, { "sustain2", 0 }, { "release2", 90 }, { "touchBright", 0 } } },
        { "Tine Driver", "Sound Card keys", { { "arrangement", pairs }, { "feedback", 1 }, { "ratio1", x15 }, { "level1", 0.42f }, { "decay1", 150 }, { "sustain1", 0 }, { "level2", 0.75f }, { "decay2", 1800 }, { "sustain2", 0 }, { "ratio3", x1 }, { "level3", 0.5f }, { "decay3", 1300 }, { "sustain3", 0.2f }, { "decay4", 2200 }, { "sustain4", 0 }, { "touchBright", 0.7f } } },
        { "Castle Organ", "Sound Card keys", { { "arrangement", threeHeard }, { "feedback", 3 }, { "ratio1", x1 }, { "level1", 0.8f }, { "sustain1", 1 }, { "ratio2", x4 }, { "level2", 0.45f }, { "ratio3", x2 }, { "level3", 0.8f }, { "sustain3", 1 }, { "ratio4", x3 }, { "level4", 0.7f }, { "sustain4", 1 }, { "release1", 60 }, { "release3", 60 }, { "release4", 60 }, { "touch", 0 } } },
        { "Drawbar Driver", "Sound Card keys", { { "arrangement", twoSideBySide }, { "feedback", 4 }, { "ratio1", x05 }, { "level1", 0.85f }, { "sustain1", 1 }, { "ratio2", x3 }, { "level2", 0.8f }, { "sustain2", 1 }, { "release1", 30 }, { "release2", 30 }, { "tremolo", 0.4f }, { "touch", 0 } } },
        { "Dungeon Bells", "Sound Card keys", { { "feedback", 0 }, { "ratio1", x7 }, { "level1", 0.6f }, { "decay1", 3000 }, { "sustain1", 0 }, { "ratio2", x2 }, { "decay2", 3500 }, { "sustain2", 0 }, { "release2", 2500 } } },
        { "Crystal Cavern", "Sound Card keys", { { "arrangement", pairs }, { "wave1", halfSine }, { "ratio1", x5 }, { "level1", 0.5f }, { "sustain1", 0 }, { "decay2", 2500 }, { "sustain2", 0 }, { "ratio3", x12 }, { "level3", 0.45f }, { "sustain3", 0 }, { "ratio4", x3 }, { "level4", 0.75f }, { "decay4", 1500 }, { "sustain4", 0 }, { "release2", 1800 }, { "release4", 1200 }, { "twice", 10 } } },
        { "Marimba Driver", "Sound Card keys", { { "feedback", 1 }, { "ratio1", x4 }, { "level1", 0.5f }, { "decay1", 90 }, { "sustain1", 0 }, { "decay2", 450 }, { "sustain2", 0 }, { "release2", 300 } } },
        { "Music Box Driver", "Sound Card keys", { { "ratio1", x9 }, { "level1", 0.4f }, { "decay1", 300 }, { "sustain1", 0 }, { "ratio2", x4 }, { "decay2", 1000 }, { "sustain2", 0 }, { "release2", 900 }, { "wave2", folded } } },
        { "Quarter Clavier", "Sound Card keys", { { "feedback", 6 }, { "wave1", quarterSine }, { "level1", 0.6f }, { "decay1", 400 }, { "sustain1", 0.2f }, { "wave2", quarterSine }, { "decay2", 900 }, { "sustain2", 0 }, { "release2", 60 } } },

        { "Shareware Bass", "Sound Card basses", { { "feedback", 5 }, { "ratio1", x1 }, { "level1", 0.65f }, { "decay1", 250 }, { "sustain1", 0.2f }, { "wave2", sine }, { "decay2", 900 }, { "sustain2", 0.5f }, { "release2", 60 }, { "mode", single } } },
        { "Slap Interrupt", "Sound Card basses", { { "feedback", 6 }, { "wave1", folded }, { "ratio1", x3 }, { "level1", 0.63f }, { "decay1", 110 }, { "sustain1", 0.1f }, { "wave2", halfSine }, { "decay2", 600 }, { "sustain2", 0.4f }, { "release2", 60 }, { "mode", single } } },
        { "Square Wave Seven", "Sound Card basses", { { "feedback", 0 }, { "level1", 0.35f }, { "ratio1", x05 }, { "wave2", square }, { "ratio2", x05 }, { "decay2", 700 }, { "sustain2", 0.6f }, { "release2", 60 }, { "mode", single } } },
        { "Curved Saw Bass", "Sound Card basses", { { "feedback", 2 }, { "level1", 0.45f }, { "decay1", 300 }, { "sustain1", 0 }, { "wave2", curvedSaw }, { "ratio2", x05 }, { "decay2", 900 }, { "sustain2", 0.6f }, { "release2", 60 }, { "mode", singleJoined }, { "glide", 40 } } },
        { "Corridor Bass", "Sound Card basses", { { "arrangement", chain }, { "feedback", 5 }, { "level1", 0.5f }, { "level2", 0.5f }, { "ratio2", x2 }, { "decay2", 300 }, { "sustain2", 0.2f }, { "level3", 0.58f }, { "sustain3", 0.4f }, { "ratio4", x05 }, { "sustain4", 0.7f }, { "release4", 60 }, { "mode", single } } },
        { "Fretless Port", "Sound Card basses", { { "feedback", 3 }, { "ratio1", x1 }, { "level1", 0.55f }, { "attack1", 40 }, { "decay1", 900 }, { "sustain1", 0.4f }, { "attack2", 15 }, { "sustain2", 0.7f }, { "release2", 80 }, { "mode", singleJoined }, { "glide", 70 }, { "vibrato", 0.3f }, { "vibratoDelay", 400 } } },
        { "Growl Address 220", "Sound Card basses", { { "arrangement", pairs }, { "feedback", 7 }, { "ratio1", x05 }, { "level1", 0.6f }, { "ratio2", x05 }, { "wave3", folded }, { "level3", 0.6f }, { "wave4", square }, { "ratio4", x05 }, { "level4", 0.6f }, { "sustain2", 0.7f }, { "sustain4", 0.6f }, { "twice", 12 }, { "mode", single } } },
        { "Rubber Chip Bass", "Sound Card basses", { { "feedback", 0 }, { "wave1", halfSine }, { "ratio1", x2 }, { "level1", 0.62f }, { "decay1", 160 }, { "sustain1", 0 }, { "decay2", 500 }, { "sustain2", 0.3f }, { "release2", 60 }, { "pitchDrop", 5 }, { "pitchDropTime", 30 }, { "mode", single } } },

        { "Knight's Trumpet", "Sound Card brass and winds", { { "feedback", 5 }, { "ratio1", x1 }, { "level1", 0.63f }, { "attack1", 60 }, { "sustain1", 0.75f }, { "attack2", 25 }, { "sustain2", 0.9f }, { "release2", 90 }, { "vibrato", 0.25f }, { "vibratoDelay", 400 } } },
        { "Fanfare Port", "Sound Card brass and winds", { { "arrangement", pairs }, { "feedback", 6 }, { "level1", 0.62f }, { "attack1", 80 }, { "sustain1", 0.8f }, { "attack2", 30 }, { "sustain2", 0.9f }, { "level3", 0.58f }, { "attack3", 110 }, { "sustain3", 0.8f }, { "attack4", 40 }, { "sustain4", 0.9f }, { "ratio4", x1 }, { "twice", 14 } } },
        { "Quest Flute", "Sound Card brass and winds", { { "feedback", 1 }, { "ratio1", x1 }, { "level1", 0.42f }, { "attack1", 30 }, { "attack2", 55 }, { "sustain2", 0.9f }, { "release2", 120 }, { "vibrato", 0.4f }, { "vibratoRate", 5 }, { "tremolo", 0.25f }, { "mode", single } } },
        { "Swamp Clarinet", "Sound Card brass and winds", { { "feedback", 1 }, { "ratio1", x2 }, { "level1", 0.56f }, { "attack1", 40 }, { "sustain1", 0.8f }, { "attack2", 35 }, { "sustain2", 0.9f }, { "vibrato", 0.2f }, { "mode", single } } },
        { "Nasal Oboe Card", "Sound Card brass and winds", { { "feedback", 3 }, { "wave1", rests }, { "ratio1", x4 }, { "level1", 0.55f }, { "sustain1", 0.9f }, { "wave2", halfSine }, { "attack2", 40 }, { "sustain2", 0.9f }, { "vibrato", 0.35f }, { "mode", single } } },
        { "Mines Horn", "Sound Card brass and winds", { { "feedback", 4 }, { "ratio1", x1 }, { "level1", 0.5f }, { "attack1", 150 }, { "sustain1", 0.7f }, { "attack2", 90 }, { "sustain2", 0.9f }, { "release2", 250 }, { "ratio2", x1 }, { "twice", 6 } } },

        { "Two Card Strings", "Sound Card pads", { { "arrangement", pairs }, { "feedback", 6 }, { "level1", 0.55f }, { "sustain1", 0.8f }, { "attack2", 300 }, { "sustain2", 0.9f }, { "release2", 500 }, { "ratio3", x2 }, { "level3", 0.5f }, { "sustain3", 0.8f }, { "attack4", 400 }, { "sustain4", 0.85f }, { "release4", 600 }, { "twice", 18 }, { "coarse", 0 } } },
        { "Winter Level", "Sound Card pads", { { "arrangement", pairs }, { "feedback", 2 }, { "ratio1", x4 }, { "level1", 0.4f }, { "attack1", 700 }, { "attack2", 400 }, { "sustain2", 0.8f }, { "release2", 1200 }, { "wave4", folded }, { "ratio3", x1 }, { "level3", 0.4f }, { "attack4", 700 }, { "level4", 0.7f }, { "sustain4", 0.8f }, { "release4", 1200 }, { "twice", 14 }, { "coarse", 0 } } },
        { "Choir Driver", "Sound Card pads", { { "feedback", 1 }, { "wave1", halfSine }, { "ratio1", x2 }, { "level1", 0.48f }, { "attack1", 200 }, { "sustain1", 0.8f }, { "attack2", 200 }, { "sustain2", 0.9f }, { "release2", 500 }, { "vibrato", 0.3f }, { "twice", 16 } } },
        { "Title Screen Pad", "Sound Card pads", { { "arrangement", oneAndChain }, { "level1", 0.7f }, { "attack1", 500 }, { "sustain1", 0.9f }, { "release1", 900 }, { "feedback", 3 }, { "ratio2", x3 }, { "level2", 0.5f }, { "level3", 0.5f }, { "attack3", 900 }, { "attack4", 500 }, { "level4", 0.8f }, { "sustain4", 0.9f }, { "release4", 900 }, { "twice", 12 } } },
        { "Square Fog", "Sound Card pads", { { "feedback", 0 }, { "level1", 0.3f }, { "ratio1", x05 }, { "wave2", square }, { "level2", 0.7f }, { "attack2", 600 }, { "sustain2", 0.8f }, { "release2", 900 }, { "twice", 22 }, { "tremolo", 0.3f } } },
        { "Echoing Vault", "Sound Card pads", { { "arrangement", chain }, { "feedback", 4 }, { "ratio1", x7 }, { "level1", 0.45f }, { "ratio2", x1 }, { "level2", 0.5f }, { "ratio3", x2 }, { "level3", 0.45f }, { "attack3", 1200 }, { "attack4", 300 }, { "sustain4", 0.8f }, { "release4", 1500 }, { "twice", 10 } } },

        { "Commander Lead", "Sound Card leads", { { "feedback", 6 }, { "ratio1", x1 }, { "level1", 0.63f }, { "sustain1", 0.8f }, { "wave2", folded }, { "sustain2", 0.85f }, { "release2", 80 }, { "vibrato", 0.3f }, { "ornament", halfUp }, { "ornamentSpeed", 50 }, { "mode", single } } },
        { "Square One", "Sound Card leads", { { "level1", 0 }, { "wave2", square }, { "sustain2", 0.8f }, { "release2", 100 }, { "vibrato", 0.35f }, { "mode", single }, { "twice", 6 } } },
        { "Overdriven Port", "Sound Card leads", { { "arrangement", chain }, { "feedback", 7 }, { "level1", 0.62f }, { "sustain1", 0.9f }, { "level2", 0.55f }, { "sustain2", 0.9f }, { "level3", 0.6f }, { "sustain3", 0.9f }, { "wave4", folded }, { "sustain4", 0.8f }, { "mode", singleJoined }, { "glide", 40 }, { "vibrato", 0.3f } } },
        { "Curved Saw Solo", "Sound Card leads", { { "level1", 0.4f }, { "ratio1", x2 }, { "sustain1", 0.3f }, { "wave2", curvedSaw }, { "sustain2", 0.85f }, { "release2", 120 }, { "twice", 15 }, { "vibrato", 0.3f }, { "mode", singleJoined }, { "glide", 55 } } },
        { "Half Sine Lead", "Sound Card leads", { { "feedback", 2 }, { "wave1", foldedRests }, { "ratio1", x2 }, { "level1", 0.55f }, { "wave2", rests }, { "sustain2", 0.8f }, { "ornament", slideUp }, { "ornamentSpeed", 60 }, { "vibrato", 0.35f }, { "mode", single } } },
        { "Space Pilot Whistle", "Sound Card leads", { { "level1", 0.25f }, { "ratio1", x1 }, { "ratio2", x2 }, { "attack2", 40 }, { "sustain2", 0.9f }, { "vibrato", 0.6f }, { "vibratoRate", 5.5f }, { "mode", singleJoined }, { "glide", 80 } } },

        { "Driver Installed", "Sound Card arpeggios", { { "ornament", major }, { "ornamentLoops", 1 }, { "ornamentSpeed", 40 }, { "feedback", 4 }, { "ratio1", x2 }, { "level1", 0.55f }, { "decay2", 1200 }, { "sustain2", 0.3f }, { "release2", 300 } } },
        { "Interrupt Conflict", "Sound Card arpeggios", { { "ornament", minor }, { "ornamentLoops", 1 }, { "ornamentFollow", 5 }, { "wave2", square }, { "level1", 0.4f }, { "ratio1", x3 }, { "decay2", 1200 }, { "sustain2", 0.4f }, { "release2", 200 } } },
        { "Falling Through Levels", "Sound Card arpeggios", { { "ornament", minorFall }, { "ornamentLoops", 1 }, { "ornamentFollow", 3 }, { "feedback", 2 }, { "ratio1", x5 }, { "level1", 0.45f }, { "decay1", 300 }, { "sustain1", 0 }, { "sustain2", 0.6f }, { "release2", 700 }, { "twice", 12 } } },

        { "Card Kick Drum", "Sound Card drums and effects", { { "feedback", 4 }, { "level1", 0.5f }, { "ratio1", x05 }, { "decay1", 60 }, { "sustain1", 0 }, { "ratio2", x05 }, { "decay2", 300 }, { "sustain2", 0 }, { "release2", 250 }, { "pitchDrop", 24 }, { "pitchDropTime", 60 }, { "volume", 2 } } },
        { "Card Snare Drum", "Sound Card drums and effects", { { "feedback", 7 }, { "ratio1", x15 }, { "level1", 0.95f }, { "sustain1", 1 }, { "ratio2", x2 }, { "decay2", 220 }, { "sustain2", 0 }, { "release2", 200 }, { "touchBright", 0 }, { "volume", 2 } } },
        { "Card Cymbal", "Sound Card drums and effects", { { "arrangement", chain }, { "feedback", 7 }, { "ratio1", x15 }, { "level1", 0.95f }, { "sustain1", 1 }, { "ratio2", x12 }, { "level2", 0.8f }, { "sustain2", 1 }, { "ratio3", x9 }, { "level3", 0.7f }, { "sustain3", 1 }, { "ratio4", x15 }, { "decay4", 1600 }, { "sustain4", 0 }, { "release4", 1200 }, { "touchBright", 0 } } },
        { "Card Tom Drum", "Sound Card drums and effects", { { "feedback", 2 }, { "ratio1", x2 }, { "level1", 0.5f }, { "decay1", 80 }, { "sustain1", 0 }, { "ratio2", x05 }, { "decay2", 500 }, { "sustain2", 0 }, { "release2", 350 }, { "pitchDrop", 7 }, { "pitchDropTime", 150 } } },
        { "Plasma Rifle", "Sound Card drums and effects", { { "feedback", 7 }, { "wave1", square }, { "ratio1", x3 }, { "level1", 0.7f }, { "decay2", 450 }, { "sustain2", 0 }, { "pitchDrop", 36 }, { "pitchDropTime", 200 } } },
        { "Door Of The Base", "Sound Card drums and effects", { { "feedback", 6 }, { "ratio1", x05 }, { "level1", 0.8f }, { "attack2", 100 }, { "decay2", 1200 }, { "sustain2", 0 }, { "ratio2", x05 }, { "pitchDrop", -12 }, { "pitchDropTime", 700 } } },
        { "Helicopter Mission", "Sound Card drums and effects", { { "feedback", 7 }, { "ratio1", x05 }, { "level1", 0.9f }, { "ratio2", x05 }, { "wave2", foldedRests }, { "sustain2", 0.9f }, { "tremolo", 1 }, { "ornament", trill }, { "ornamentLoops", 1 }, { "ornamentSpeed", 12 }, { "mode", single } } },
        { "Teleporter", "Sound Card drums and effects", { { "arrangement", pairs }, { "feedback", 3 }, { "ratio1", x7 }, { "level1", 0.6f }, { "attack1", 900 }, { "ratio3", x9 }, { "level3", 0.6f }, { "attack3", 1300 }, { "ratio4", x2 }, { "sustain2", 0.8f }, { "sustain4", 0.8f }, { "release2", 900 }, { "release4", 900 }, { "pitchDrop", -24 }, { "pitchDropTime", 1200 }, { "twice", 25 } } },
        { "Key Found", "Sound Card drums and effects", { { "ornament", mine }, { "ornamentLength", 3 }, { "ornamentSpeed", 12 }, { "ornament1", -12 }, { "ornament2", -5 }, { "ornament3", 4 }, { "feedback", 1 }, { "ratio1", x3 }, { "level1", 0.5f }, { "ratio2", x2 }, { "decay2", 1300 }, { "sustain2", 0 }, { "release2", 900 } } },
    };
    return sounds;
}

} // namespace ek
