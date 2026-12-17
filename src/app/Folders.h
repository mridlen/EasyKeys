#pragma once

#include <juce_data_structures/juce_data_structures.h>

namespace ek
{

/** Where the application keeps its settings. The plugin keeps its sounds, songs and list of
    plugins in the same folder, so that both find the same ones. */
inline juce::PropertiesFile::Options settingsOptions()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "EasyKeys";
   #if JUCE_LINUX || JUCE_BSD
    o.folderName = ".config/EasyKeys"; // JUCE puts this directly in the home folder
   #else
    o.folderName = "EasyKeys";
   #endif
    o.filenameSuffix = ".settings";
    o.osxLibrarySubFolder = "Application Support";
    return o;
}

} // namespace ek
