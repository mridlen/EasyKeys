#include "Later.h"

namespace ek
{

const std::vector<LaterInstrument>& laterInstruments()
{
    static const std::vector<LaterInstrument> all {
        { "mallets", "Modelled Mallets", "Mallets and bells", createMallets, malletSounds, false },
        { "tines", "Modelled Electric Piano", "Organs and keys", createElectricPiano, electricPianoSounds, false },
        { "strings", "String Machine", "Synths: analog polys", createStringMachine, stringMachineSounds, false },
        { "phase", "Phase Distortion", "Synths: digital", createPhase, phaseSounds, false },
        { "granular", "Granular Synth", "Synths: digital", createGranular, granularSounds, true },
        { "spectral", "Spectral Synth", "Synths: digital", createSpectral, spectralSounds, true },
        { "hybrid", "Hybrid Poly", "Synths: analog polys", createHybrid, hybridSounds, true },
        { "blocks", "Block Synth", "Synths: virtual analog", createBlocks, blockSounds, true },
    };
    return all;
}

const LaterInstrument* laterInstrument (const juce::String& nameOrId)
{
    for (const auto& i : laterInstruments()) if (nameOrId == i.name || nameOrId == i.id) return &i;
    return nullptr;
}

} // namespace ek
