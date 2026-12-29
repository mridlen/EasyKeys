#pragma once

#include "../core/Module.h"

namespace ek
{

/** A ready-made sound of one of the later instruments. */
struct LaterSound
{
    const char *name, *category;
    Module::Settings settings {};
};

/** The instruments that came later, all in one list: the chain makes them, the library offers their sounds, and the
    tests go through them. A new one is a line here. The first of its sounds has its name and is what it opens with. */
struct LaterInstrument
{
    const char *id, *name, *group;
    std::unique_ptr<Module> (*make)();
    const std::vector<LaterSound>& (*sounds)();
    bool randomizes; // whether the randomizer knows what to leave alone
};
const std::vector<LaterInstrument>& laterInstruments();
const LaterInstrument* laterInstrument (const juce::String& nameOrId);

std::unique_ptr<Module> createMallets();
const std::vector<LaterSound>& malletSounds();
std::unique_ptr<Module> createElectricPiano();
const std::vector<LaterSound>& electricPianoSounds();
std::unique_ptr<Module> createGranular();
const std::vector<LaterSound>& granularSounds();
std::unique_ptr<Module> createPhase();
const std::vector<LaterSound>& phaseSounds();
Module::Settings phaseSettingsFromCz (const juce::uint8* the128Bytes);
std::unique_ptr<Module> createSpectral();
const std::vector<LaterSound>& spectralSounds();
std::unique_ptr<Module> createHybrid();
const std::vector<LaterSound>& hybridSounds();
std::unique_ptr<Module> createBlocks();
const std::vector<LaterSound>& blockSounds();
std::unique_ptr<Module> createBrass();
const std::vector<LaterSound>& brassSounds();
std::unique_ptr<Module> createWoodwinds();
const std::vector<LaterSound>& woodwindSounds();
std::unique_ptr<Module> createBowed();
const std::vector<LaterSound>& bowedSounds();
std::unique_ptr<Module> createStringMachine();
const std::vector<LaterSound>& stringMachineSounds();
std::unique_ptr<Module> createPocket();
const std::vector<LaterSound>& pocketSounds();
std::unique_ptr<Module> createEarlyConsole();
const std::vector<LaterSound>& earlyConsoleSounds();
std::unique_ptr<Module> createComputer16();
const std::vector<LaterSound>& computer16Sounds();
std::unique_ptr<Module> createSmallWaves();
const std::vector<LaterSound>& smallWavesSounds();
std::unique_ptr<Module> createSoundCard();
const std::vector<LaterSound>& soundCardSounds();
std::unique_ptr<Module> createSoundFontPlayer();
const std::vector<LaterSound>& soundFontSounds();
std::unique_ptr<Module> createTracker();
const std::vector<LaterSound>& trackerSounds();
std::unique_ptr<Module> createAnalogDrums();
const std::vector<LaterSound>& analogDrumSounds();
std::unique_ptr<Module> createPunchDrums();
const std::vector<LaterSound>& punchDrumSounds();
juce::String beatFor (const juce::String& kit); // the ready-made pattern of the sequencer that goes with one of their sounds

} // namespace ek
