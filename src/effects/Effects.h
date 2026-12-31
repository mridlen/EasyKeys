#pragma once

#include "../core/Module.h"

namespace ek
{

std::unique_ptr<Module> createDrive();
std::unique_ptr<Module> createEq();
std::unique_ptr<Module> createChorus();
std::unique_ptr<Module> createDelay();
std::unique_ptr<Module> createReverb();

std::unique_ptr<Module> createVocoder(); // in VocoderEffect.cpp

/** The distortion's curve for each of its models, for the tests. */
float distortionShape (int model, float x, float gain, float bias);

// In TapeAndAmp.cpp
std::unique_ptr<Module> createTape();
std::unique_ptr<Module> createAmplifier();

std::unique_ptr<Module> createAnalogColor(); // in AnalogColor.cpp

// In Modulators.cpp
std::unique_ptr<Module> createFlanger();
std::unique_ptr<Module> createCrusher();
std::unique_ptr<Module> createShifter();

// In Grains.cpp
std::unique_ptr<Module> createHarmonizer();
std::unique_ptr<Module> createShimmer();
std::unique_ptr<Module> createGrainDelay();

std::unique_ptr<Module> createFilter(); // in Filter.cpp

std::unique_ptr<Module> createLooper(); // in Looper.cpp

std::unique_ptr<Module> createPedalboard(); // in Pedalboard.cpp

// In GuitarPedals.cpp: only for the pedalboard, see pedalTypes()
std::unique_ptr<Module> createStompDrive();
std::unique_ptr<Module> createOctaver();
std::unique_ptr<Module> createBender();
std::unique_ptr<Module> createVibe();
std::unique_ptr<Module> createGate();
std::unique_ptr<Module> createBoost();
std::unique_ptr<Module> createVolumePedal();
std::unique_ptr<Module> createGraphicEq();
std::unique_ptr<Module> createTalker();
std::unique_ptr<Module> createTouchFilter();
std::unique_ptr<Module> createTuner();

// In Pedals.cpp
std::unique_ptr<Module> createCompressor();
std::unique_ptr<Module> createLimiter();
std::unique_ptr<Module> createWah();
std::unique_ptr<Module> createPhaser();
std::unique_ptr<Module> createTremolo();

} // namespace ek
