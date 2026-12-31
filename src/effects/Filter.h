#pragma once

#include "../core/Module.h"

namespace ek
{

/** The Filter's ready-made settings: at least one for every model, and a part of the menu for each family. */
std::vector<Module::FactoryPreset> filterPresets();

} // namespace ek
