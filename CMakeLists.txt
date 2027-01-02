cmake_minimum_required(VERSION 3.24)

# ---- Version ---------------------------------------------------------------
# The first two numbers are chosen here. GitHub adds the third to each release, one more than the last one's (see
# tools/next-version.sh), and gives it all to this as EASYKEYS_VERSION. While there is a stage, main makes previews such
# as 1.0.0-rc.1: empty it to make the real release.
set(EASYKEYS_SERIES 1.0)
set(EASYKEYS_STAGE)
set(EASYKEYS_VERSION "" CACHE STRING "The release this is built for, such as 1.0.3. Empty when it isn't one")
if(EASYKEYS_VERSION)
    set(EASYKEYS_VERSION_TEXT "${EASYKEYS_VERSION}")
    string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+" EASYKEYS_NUMBERS "${EASYKEYS_VERSION}")
    if(NOT EASYKEYS_NUMBERS)
        message(FATAL_ERROR "EASYKEYS_VERSION is \"${EASYKEYS_VERSION}\", not like 1.0.3")
    endif()
else() # the release that this source comes after, if git knows, and how many changes later: 1.0.0-rc.1+3
    execute_process(COMMAND git describe --tags --match "v${EASYKEYS_SERIES}.*" --long
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} OUTPUT_VARIABLE EASYKEYS_TAG ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(EASYKEYS_TAG MATCHES "^v(([0-9]+\\.[0-9]+\\.[0-9]+).*)-([0-9]+)-g[0-9a-f]+$")
        set(EASYKEYS_VERSION_TEXT "${CMAKE_MATCH_1}")
        set(EASYKEYS_NUMBERS "${CMAKE_MATCH_2}")
        if(CMAKE_MATCH_3 GREATER 0)
            string(APPEND EASYKEYS_VERSION_TEXT "+${CMAKE_MATCH_3}")
        endif()
    else() # none yet
        set(EASYKEYS_NUMBERS ${EASYKEYS_SERIES}.0)
        set(EASYKEYS_VERSION_TEXT ${EASYKEYS_NUMBERS})
        if(EASYKEYS_STAGE)
            string(APPEND EASYKEYS_VERSION_TEXT "-${EASYKEYS_STAGE}")
        endif()
    endif()
    string(APPEND EASYKEYS_VERSION_TEXT ", built from source")
endif()
project(EasyKeys VERSION ${EASYKEYS_NUMBERS} LANGUAGES C CXX)
message(STATUS "EasyKeys ${EASYKEYS_VERSION_TEXT}")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # no redistributable to install
set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "Minimum macOS version")
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# GCC may use MMX registers for a pair of numbers (13 does so in the OB's voices), and doesn't clear up after them. The x87 unit
# shares them, and answers "not a number" from then on: std::fmod, which uses it, silenced the next synth with an LFO on the beat.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|i[3-6]86)$")
    add_compile_options(-mno-mmx)
endif()

# ---- Dependencies, pinned --------------------------------------------------
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.7 GIT_SHALLOW ON)
# Header-only: SOURCE_SUBDIR points nowhere so their own CMake projects are not added.
FetchContent_Declare(simde
    GIT_REPOSITORY https://github.com/simd-everywhere/simde.git
    GIT_TAG 71fd833d9666141edcd1d3c109a80e228303d8d7 SOURCE_SUBDIR none)
FetchContent_Declare(sst_basic_blocks
    GIT_REPOSITORY https://github.com/surge-synthesizer/sst-basic-blocks.git
    GIT_TAG 50cedabd79b863e530e1906da2826946f1039c15 SOURCE_SUBDIR none)
FetchContent_Declare(fmt
    GIT_REPOSITORY https://github.com/fmtlib/fmt.git
    GIT_TAG 407c905e45ad75fc29bf0f9bb7c5c2fd3475976f SOURCE_SUBDIR none)
FetchContent_Declare(clap
    GIT_REPOSITORY https://github.com/free-audio/clap.git
    GIT_TAG e0657772aac32bb40ab383d9bc2e342ee77aab6a SOURCE_SUBDIR none) # 1.2.11
# Neural Amp Modeler Core, which plays captures of real amplifiers, and the two header-only libraries that it needs.
# Its own copy of Eigen is a submodule, and left out.
FetchContent_Declare(nam
    GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore.git
    GIT_TAG c52bc01c510fefeb466b674a6f4441719f690177 GIT_SUBMODULES "" SOURCE_SUBDIR none) # 0.6.2
FetchContent_Declare(eigen
    GIT_REPOSITORY https://gitlab.com/libeigen/eigen.git
    GIT_TAG bc3b39870ecb690a623a3f49149a358b95c5781d SOURCE_SUBDIR none)
FetchContent_MakeAvailable(JUCE simde sst_basic_blocks fmt clap nam eigen)

# ---- Embedded resources ----------------------------------------------------
set(PATCH_ZIP ${CMAKE_CURRENT_BINARY_DIR}/obxf_patches.zip)
file(GLOB_RECURSE PATCH_FILES CONFIGURE_DEPENDS resources/obxf-patches/*.fxp)
add_custom_command(OUTPUT ${PATCH_ZIP}
    COMMAND ${CMAKE_COMMAND} -E tar cf ${PATCH_ZIP} --format=zip .
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/resources/obxf-patches
    DEPENDS ${PATCH_FILES} VERBATIM)
juce_add_binary_data(easykeys_resources NAMESPACE Resources HEADER_NAME Resources.h SOURCES
    resources/fonts/Barlow-Medium.ttf resources/fonts/Barlow-SemiBold.ttf
    resources/fonts/BarlowCondensed-Medium.ttf resources/fonts/BarlowCondensed-SemiBold.ttf
    ${PATCH_ZIP} CREDITS.md resources/sample-packs.txt
    resources/impulses/CanyonShort.flac resources/impulses/Canyon.flac resources/impulses/CanyonLong.flac
    resources/impulses/StoneChurch.flac resources/impulses/Minster.flac resources/impulses/Mausoleum.flac)
set_target_properties(easykeys_resources PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---- Everything except main() ----------------------------------------------
set_source_files_properties(src/core/Version.cpp PROPERTIES COMPILE_DEFINITIONS EASYKEYS_VERSION_TEXT="${EASYKEYS_VERSION_TEXT}")
add_library(easykeys_core STATIC
    src/core/Version.cpp
    src/core/Param.cpp src/core/Module.cpp src/core/Keyboards.cpp src/core/Chain.cpp src/core/Keysplit.cpp
    src/core/AudioInput.cpp src/core/BackingTrack.cpp src/core/Song.cpp src/core/TapTempo.cpp src/core/Recorder.cpp src/core/MidiClock.cpp src/core/Crew.cpp src/core/Urgency.cpp src/core/SystemUse.cpp src/core/Randomizer.cpp
    src/instruments/ObxfModule.cpp src/instruments/SamplerModule.cpp src/instruments/PlayerModule.cpp src/instruments/PluginModule.cpp src/instruments/Samples.cpp
    src/instruments/FmModule.cpp src/instruments/FmSounds.cpp src/instruments/DxVoice.cpp
    src/instruments/VocoderModule.cpp src/instruments/OrganModule.cpp src/instruments/LadderModule.cpp
    src/instruments/ClavModule.cpp src/instruments/WaveModule.cpp src/instruments/SupersawModule.cpp src/instruments/BassLineModule.cpp src/instruments/MonoSynthModule.cpp src/instruments/VintagePolyModule.cpp src/instruments/FmMatrixModule.cpp src/instruments/GrandPolyModule.cpp src/instruments/MorphLeadModule.cpp src/instruments/HyperSynthModule.cpp src/instruments/PatchSynthModule.cpp src/instruments/PinSynthModule.cpp src/instruments/AtomicModule.cpp src/instruments/DuoSynthModule.cpp src/instruments/BinauralModule.cpp src/instruments/ChipModule.cpp src/instruments/ComputerChipModule.cpp src/instruments/Console8Module.cpp src/instruments/Console16Module.cpp src/instruments/PocketModule.cpp src/instruments/EarlyConsoleModule.cpp src/instruments/Computer16Module.cpp src/instruments/SmallWavesModule.cpp src/instruments/SoundCardModule.cpp src/instruments/ChipSounds.cpp src/instruments/TrackerModule.cpp src/instruments/SoundFont.cpp src/instruments/SoundFontModule.cpp src/instruments/PipeOrganModule.cpp src/instruments/Wavetables.cpp
    src/instruments/PianoModule.cpp src/instruments/Later.cpp src/instruments/MalletsModule.cpp src/instruments/ElectricPianoModule.cpp src/instruments/HeldModule.cpp src/instruments/HeldSounds.cpp src/instruments/StringMachineModule.cpp src/instruments/DrumsModule.cpp src/instruments/PhaseModule.cpp src/instruments/GranularModule.cpp src/instruments/Recordings.cpp src/instruments/SpectralModule.cpp src/instruments/HybridModule.cpp src/instruments/BlocksModule.cpp src/instruments/PluckedModule.cpp src/instruments/VoiceModule.cpp src/instruments/Speech.cpp
    src/effects/Effects.cpp src/effects/Convolution.cpp src/effects/Arpeggiator.cpp src/effects/Sequencer.cpp src/effects/ReadyPatterns.cpp src/effects/InputModule.cpp src/effects/Rotary.cpp src/effects/Pedals.cpp src/effects/TapeAndAmp.cpp src/effects/Capture.cpp src/effects/GuitarPedals.cpp src/effects/PedalTypes.cpp src/effects/Pedalboard.cpp src/effects/PedalDemo.cpp src/effects/AnalogColor.cpp src/effects/VocoderEffect.cpp src/effects/Modulators.cpp src/effects/Grains.cpp src/effects/Looper.cpp src/effects/Filter.cpp src/effects/FilterModels.cpp src/effects/FilterPresets.cpp src/effects/Equalizers.cpp src/effects/DelayAdvanced.cpp
    src/library/PatchLibrary.cpp src/library/Levels.cpp src/library/PresetImport.cpp src/library/SamplePacks.cpp src/library/SongLibrary.cpp src/library/SetLists.cpp src/library/SongPack.cpp src/library/SetPlayer.cpp
    src/plugins/Bell.cpp src/plugins/PluginLink.cpp src/plugins/PluginWorker.cpp src/plugins/PluginList.cpp src/plugins/ClapFormat.cpp
    src/app/AudioHost.cpp src/app/ControlServer.cpp
    src/ui/Theme.cpp src/ui/Controls.cpp src/ui/Graphs.cpp src/ui/ModulePanel.cpp src/ui/EffectViews.cpp
    src/ui/PatchBrowser.cpp src/ui/ChainStrip.cpp src/ui/KeyboardBar.cpp src/ui/TopBar.cpp
    src/ui/CreditsView.cpp src/ui/LayoutBar.cpp src/ui/LearnView.cpp src/ui/PartMixer.cpp src/ui/PartTabs.cpp src/ui/PlayerPanel.cpp src/ui/PluginPanel.cpp src/ui/PluginsView.cpp src/ui/PluginPicker.cpp src/ui/SamplePacksView.cpp src/ui/SplitView.cpp src/ui/KeyboardNumbers.cpp src/ui/PerformanceView.cpp
    src/ui/SongMixer.cpp src/ui/SongPicker.cpp src/ui/MixPanel.cpp src/ui/SetListsView.cpp src/ui/SongsView.cpp src/ui/TempoView.cpp src/ui/NotesView.cpp src/ui/PatternGrid.cpp src/ui/SequencerGrid.cpp src/ui/InputPanel.cpp src/ui/PedalboardPanel.cpp src/ui/TrackBar.cpp src/ui/MainView.cpp src/ui/MainViewControl.cpp
    third_party/mts-esp/libMTSClient.cpp
    third_party/msfa/dx7note.cc third_party/msfa/env.cc third_party/msfa/exp2.cc third_party/msfa/fm_core.cc
    third_party/msfa/fm_op_kernel.cc third_party/msfa/freqlut.cc third_party/msfa/lfo.cc third_party/msfa/pitchenv.cc
    third_party/msfa/porta.cpp third_party/msfa/sin.cc)

# JUCE's documented pattern for static libraries: modules are compiled in here once,
# and only include paths and definitions are passed on to the executables.
target_link_libraries(easykeys_core
    PRIVATE easykeys_resources
        juce::juce_audio_utils juce::juce_cryptography juce::juce_dsp juce::juce_gui_extra
    PUBLIC juce::juce_recommended_config_flags ${CMAKE_DL_LIBS})
target_compile_definitions(easykeys_core PUBLIC
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_USE_MP3AUDIOFORMAT=1 JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_LV2=1
        JUCE_APPLICATION_NAME_STRING="EasyKeys"
        JUCE_STRICT_REFCOUNTEDPOINTER=1 JUCE_MODAL_LOOPS_PERMITTED=1
        $<$<PLATFORM_ID:Windows>:JUCE_ASIO=1>
        $<$<PLATFORM_ID:Linux>:JUCE_JACK=1 JUCE_ALSA=1>
        FMT_HEADER_ONLY=1
    INTERFACE $<TARGET_PROPERTY:easykeys_core,COMPILE_DEFINITIONS>)
target_include_directories(easykeys_core
    PUBLIC src
    PRIVATE third_party/mts-esp
    INTERFACE $<TARGET_PROPERTY:easykeys_core,INCLUDE_DIRECTORIES>)
# Hidden, C too (zlib, FLAC, Opus...), so that the plugin shows a DAW nothing that could be taken for its own
set_target_properties(easykeys_core PROPERTIES
    C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON POSITION_INDEPENDENT_CODE ON)

# Forked engines are third-party code: their headers are kept to the files that wrap
# them, as system includes so that their warnings don't hide ours.
add_library(obxf_engine INTERFACE)
target_include_directories(obxf_engine SYSTEM INTERFACE
    third_party/obxf third_party/obxf/engine third_party/obxf/core third_party/obxf/parameter
    ${simde_SOURCE_DIR} ${sst_basic_blocks_SOURCE_DIR}/include ${fmt_SOURCE_DIR}/include)
add_library(fm_engine INTERFACE)
# By folder name: on Windows and macOS its lfo.h would be taken for the Lfo.h above
target_include_directories(fm_engine SYSTEM INTERFACE third_party)
add_library(clap_headers INTERFACE)
target_include_directories(clap_headers SYSTEM INTERFACE ${clap_SOURCE_DIR}/include)
target_link_libraries(easykeys_core PRIVATE obxf_engine fm_engine clap_headers)

# A library of its own, always made fast: a debug build of it couldn't keep up. Only Capture.cpp knows it.
# A copy that looks whether a file has the numbers it should have: see src/effects/CaptureChecks.h
set(NAM_CHECKED ${CMAKE_BINARY_DIR}/nam-checked)
file(GLOB_RECURSE NAM_FILES RELATIVE ${nam_SOURCE_DIR} ${nam_SOURCE_DIR}/NAM/*.h ${nam_SOURCE_DIR}/NAM/*.cpp)
set(NAM_SOURCES)
foreach(f ${NAM_FILES})
    file(READ ${nam_SOURCE_DIR}/${f} text)
    string(REPLACE "std::vector<float>::iterator it = weights.begin();" "ek::capture::Reader it (weights);" text "${text}")
    string(REPLACE "std::vector<float>::iterator" "ek::capture::Reader" text "${text}")
    string(REGEX REPLACE "([^_A-Za-z])assert\\(" "\\1eigen_assert(" text "${text}") # which throws, and in every build
    file(GENERATE OUTPUT ${NAM_CHECKED}/${f} CONTENT "${text}")
    if(f MATCHES "\\.cpp$")
        list(APPEND NAM_SOURCES ${NAM_CHECKED}/${f})
    endif()
endforeach()
add_library(nam_core STATIC ${NAM_SOURCES})
target_include_directories(nam_core SYSTEM PUBLIC ${NAM_CHECKED} ${nam_SOURCE_DIR}/Dependencies/nlohmann ${eigen_SOURCE_DIR})
target_compile_definitions(nam_core PUBLIC NAM_SAMPLE_FLOAT NAM_ENABLE_A2_FAST EIGEN_MPL2_ONLY)
set_target_properties(nam_core PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(nam_core PRIVATE /utf-8 /bigobj /w /FI${CMAKE_CURRENT_SOURCE_DIR}/src/effects/CaptureChecks.h)
    target_compile_definitions(nam_core PRIVATE _USE_MATH_DEFINES NOMINMAX)
else()
    target_compile_options(nam_core PRIVATE -w "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/src/effects/CaptureChecks.h")
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
        target_compile_options(nam_core PRIVATE -msse4.2) # as the rest: Eigen's types must be the same size on both sides
    endif()
endif()
target_link_libraries(easykeys_core PRIVATE nam_core)

# Aeolus, the pipe organ: compiled in here like the rest, so that JUCE is compiled once; its stops are embedded
file(GLOB AEOLUS_SOURCES CONFIGURE_DEPENDS third_party/aeolus/aeolus/*.cpp third_party/aeolus/aeolus/dsp/*.cpp)
file(GLOB AEOLUS_STOPS CONFIGURE_DEPENDS third_party/aeolus/resources/stops/*.ae0 third_party/aeolus/resources/stops/custom/*.json)
juce_add_binary_data(aeolus_resources NAMESPACE AeolusData HEADER_NAME AeolusData.h SOURCES
    ${AEOLUS_STOPS} third_party/aeolus/resources/default_organ.json)
set_target_properties(aeolus_resources PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_sources(easykeys_core PRIVATE ${AEOLUS_SOURCES})
target_include_directories(easykeys_core SYSTEM PRIVATE third_party/aeolus)
target_link_libraries(easykeys_core PRIVATE aeolus_resources)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64" AND NOT MSVC)
    target_compile_options(easykeys_core PRIVATE -msse4.2)
endif()

if(MSVC)
    # fmt needs UTF-8 source, sst needs the true C++ version and M_PI
    target_compile_options(easykeys_core PUBLIC /utf-8 /Zc:__cplusplus /bigobj)
    target_compile_definitions(easykeys_core PUBLIC _USE_MATH_DEFINES NOMINMAX)
endif()

# ---- Application -----------------------------------------------------------
juce_add_gui_app(EasyKeys
    PRODUCT_NAME "EasyKeys" COMPANY_NAME "EasyKeys" BUNDLE_ID "org.easykeys.EasyKeys"
    ICON_BIG resources/icon/easykeys.png
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "EasyKeys uses audio inputs for microphones and guitars.")
target_sources(EasyKeys PRIVATE src/app/Main.cpp)
target_link_libraries(EasyKeys PRIVATE easykeys_core)

# ---- Plugin: the same, inside a DAW ------------------------------------------
option(EASYKEYS_PLUGIN "Build EasyKeys as a VST3 plugin too" ON)
if(EASYKEYS_PLUGIN)
    # Runs the plugins that the plugin plays, in a process of their own, as the application
    # does by starting itself again; a plugin can't, being part of the DAW. Carried in its bundle.
    # A plain program, not a console one: on Windows the core is made for programs that start at
    # WinMain, and so this has no console window either.
    add_executable(easykeys-worker WIN32 src/app/WorkerMain.cpp)
    target_compile_definitions(easykeys-worker PRIVATE JUCE_STANDALONE_APPLICATION=1)
    target_link_libraries(easykeys-worker PRIVATE easykeys_core)

    juce_add_plugin(EasyKeysPlugin
        PRODUCT_NAME "EasyKeys" COMPANY_NAME "EasyKeys" BUNDLE_ID "org.easykeys.EasyKeys.plugin"
        DESCRIPTION "Keyboard instruments for playing live"
        PLUGIN_MANUFACTURER_CODE Ezky PLUGIN_CODE Ekys
        FORMATS VST3
        IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        VST3_CATEGORIES Instrument Synth
        ICON_BIG resources/icon/easykeys.png)
    target_sources(EasyKeysPlugin PRIVATE src/plugin/Plugin.cpp)
    # The JUCE modules are compiled into easykeys_core already: the plugin client must not bring
    # them in a second time, only itself.
    set_property(TARGET juce_audio_plugin_client PROPERTY INTERFACE_LINK_LIBRARIES "")
    target_link_libraries(EasyKeysPlugin PRIVATE easykeys_core)
    # There was never a VST2 to replace. This sets the plugin's ID, by which DAWs find it in their
    # projects: never change it once released.
    target_compile_definitions(EasyKeysPlugin PUBLIC JUCE_VST3_CAN_REPLACE_VST2=0)
    # As easykeys_core hosts plugins, so that the wrapper leaves the VST3 SDK to it
    target_compile_definitions(EasyKeysPlugin_VST3 PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_LV2=1)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_options(EasyKeysPlugin_VST3 PRIVATE "LINKER:--exclude-libs,ALL") # only the VST3 entry points are seen
    endif()
    add_dependencies(EasyKeysPlugin_VST3 easykeys-worker)
    add_custom_command(TARGET EasyKeysPlugin_VST3 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:easykeys-worker> $<TARGET_FILE_DIR:EasyKeysPlugin_VST3>
        VERBATIM)
endif()

# Use with --component easykeys (see install.sh), or JUCE's own files are installed too.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    include(GNUInstallDirs)
    configure_file(resources/linux/easykeys.desktop.in easykeys.desktop @ONLY)
    install(PROGRAMS $<TARGET_FILE:EasyKeys> DESTINATION ${CMAKE_INSTALL_BINDIR}
        RENAME easykeys COMPONENT easykeys)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/easykeys.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications COMPONENT easykeys)
    install(FILES resources/icon/easykeys.png
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps COMPONENT easykeys)
    install(FILES resources/icon/easykeys.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps COMPONENT easykeys)
endif()

# ---- Tests: renders real audio offline, no sound card needed ----------------
enable_testing()
juce_add_console_app(easykeys_tests PRODUCT_NAME "easykeys_tests")
set(TEST_FILES tests/Tests.cpp tests/TestInstruments.cpp tests/TestLaterInstruments.cpp tests/TestModels.cpp tests/TestChipsAndSamplers.cpp tests/TestSequencer.cpp tests/TestImports.cpp tests/TestSounds.cpp tests/TestAlike.cpp
    tests/TestEffects.cpp tests/TestFilter.cpp tests/TestEqualizers.cpp tests/TestDelayAdvanced.cpp tests/TestPedalboard.cpp tests/TestSongs.cpp tests/TestMix.cpp tests/TestPlugins.cpp tests/TestScreens.cpp tests/TestReview.cpp tests/TestSaved.cpp)
target_sources(easykeys_tests PRIVATE ${TEST_FILES})
target_link_libraries(easykeys_tests PRIVATE easykeys_core)
if(MSVC)
    # As much stack as the main thread has elsewhere: whole songs are locals here, and Windows gives 1 MB
    target_link_options(easykeys_tests PRIVATE /STACK:8388608)
endif()
# A CLAP plugin of the tests' own, so that EasyKeys's CLAP host is tried on a real file
add_library(easykeys_test_clap MODULE tests/TestClap.cpp)
target_link_libraries(easykeys_test_clap PRIVATE clap_headers)
set_target_properties(easykeys_test_clap PROPERTIES PREFIX "" SUFFIX ".clap" CXX_VISIBILITY_PRESET hidden)
add_dependencies(easykeys_tests easykeys_test_clap)
target_compile_definitions(easykeys_tests PRIVATE EK_TEST_CLAP="$<TARGET_FILE:easykeys_test_clap>")
target_compile_definitions(easykeys_tests PRIVATE EK_SAVED_FILES="${CMAKE_CURRENT_SOURCE_DIR}/tests/saved")
# Small captures that come with the library that plays them
target_compile_definitions(easykeys_tests PRIVATE EK_NAM_MODELS="${nam_SOURCE_DIR}/example_models")
# Each section a test of its own, in its own process: ctest -R <name>, or --rerun-failed. Their names are read
# from the files, again whenever one changes.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${TEST_FILES})
foreach(TEST_FILE IN LISTS TEST_FILES)
    file(READ ${TEST_FILE} TEST_SOURCE)
    string(REGEX MATCHALL "(EK_TEST|if \\(section) \\(\"[^\"]+\"\\)" TEST_SECTIONS "${TEST_SOURCE}")
    foreach(TEST_SECTION IN LISTS TEST_SECTIONS)
        string(REGEX REPLACE "^[^\"]+\"([^\"]+)\".*$" "\\1" TEST_SECTION "${TEST_SECTION}")
        add_test(NAME "${TEST_SECTION}" COMMAND easykeys_tests "--only=${TEST_SECTION}")
        set_tests_properties("${TEST_SECTION}" PROPERTIES TIMEOUT 1500)
    endforeach()
endforeach()
if(EASYKEYS_PLUGIN)
    # Loads the built plugin as a DAW does. In a home folder of its own, so that it reads none of
    # the player's sounds or plugins (Windows keeps its own folders, which a build machine starts without).
    add_test(NAME easykeys_vst3
        COMMAND easykeys_tests "--vst3=$<GENEX_EVAL:$<TARGET_PROPERTY:EasyKeysPlugin_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
    set_tests_properties(easykeys_vst3 PROPERTIES ENVIRONMENT "HOME=${CMAKE_CURRENT_BINARY_DIR}/vst3-test-home")
endif()
