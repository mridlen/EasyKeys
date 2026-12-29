#include "Later.h"

namespace ek
{

const std::vector<LaterInstrument>& laterInstruments()
{
    static const std::vector<LaterInstrument> all {
        { "mallets", "Modelled Mallets", "Mallets and bells", createMallets, malletSounds, false },
        { "tines", "Modelled Electric Piano", "Organs and keys", createElectricPiano, electricPianoSounds, false },
        { "brass", "Modelled Brass", "Brass, winds and strings", createBrass, brassSounds, false },
        { "winds", "Modelled Woodwinds", "Brass, winds and strings", createWoodwinds, woodwindSounds, false },
        { "bowed", "Modelled Strings", "Brass, winds and strings", createBowed, bowedSounds, false },
        { "strings", "String Machine", "Synths: analog polys", createStringMachine, stringMachineSounds, false },
        { "phase", "Phase Distortion", "Synths: digital", createPhase, phaseSounds, false },
        { "granular", "Granular Synth", "Synths: digital", createGranular, granularSounds, true },
        { "spectral", "Spectral Synth", "Synths: digital", createSpectral, spectralSounds, true },
        { "hybrid", "Hybrid Poly", "Synths: analog polys", createHybrid, hybridSounds, true },
        { "blocks", "Block Synth", "Synths: virtual analog", createBlocks, blockSounds, true },
        { "pocket", "Pocket Console", "Synths: chiptune", createPocket, pocketSounds, true },
        { "early", "Early Console", "Synths: chiptune", createEarlyConsole, earlyConsoleSounds, true },
        { "computer16", "16-Bit Computer", "Synths: chiptune", createComputer16, computer16Sounds, true },
        { "smallwaves", "Small Waves", "Synths: chiptune", createSmallWaves, smallWavesSounds, true },
        { "soundcard", "Sound Card", "Synths: chiptune", createSoundCard, soundCardSounds, true },
        { "soundfont", "SoundFont Player", "Samplers", createSoundFontPlayer, soundFontSounds, false },
        { "tracker", "Tracker Sampler", "Samplers", createTracker, trackerSounds, false },
        { "drums-analog", "Analog Drums", "Drum machines", createAnalogDrums, analogDrumSounds, false },
        { "drums-punch", "Punch Drums", "Drum machines", createPunchDrums, punchDrumSounds, false },
    };
    return all;
}

const LaterInstrument* laterInstrument (const juce::String& nameOrId)
{
    for (const auto& i : laterInstruments()) if (nameOrId == i.name || nameOrId == i.id) return &i;
    return nullptr;
}

} // namespace ek
