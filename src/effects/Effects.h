#pragma once

#include "../core/Module.h"

namespace ek
{

std::unique_ptr<Module> createDrive();
std::unique_ptr<Module> createEq();
std::unique_ptr<Module> createChorus();
std::unique_ptr<Module> createDelay();
std::unique_ptr<Module> createReverb();

} // namespace ek
