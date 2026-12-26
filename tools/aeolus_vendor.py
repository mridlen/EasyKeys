# Copies the Aeolus engine from the downloaded upstream into third_party/aeolus and applies EasyKeys' changes.
import sys, os, shutil, glob
up, dst = sys.argv[1], sys.argv[2]
src = os.path.join(up, 'Source', 'aeolus')
if os.path.exists(dst): shutil.rmtree(dst)
shutil.copytree(src, os.path.join(dst, 'aeolus'))
os.makedirs(os.path.join(dst, 'resources', 'stops', 'custom'))
for f in glob.glob(os.path.join(up, 'Resources', 'stops', '*.ae0')): shutil.copy(f, os.path.join(dst, 'resources', 'stops'))
for f in glob.glob(os.path.join(up, 'Resources', 'stops', 'custom', '*.json')): shutil.copy(f, os.path.join(dst, 'resources', 'stops', 'custom'))
shutil.copy(os.path.join(up, 'Resources', 'configs', 'default_organ.json'), os.path.join(dst, 'resources'))
shutil.copy(os.path.join(up, 'LICENSE.txt'), os.path.join(dst, 'LICENSE'))

def sub(rel, *pairs):
    p = os.path.join(dst, rel); s = open(p, encoding='utf-8').read()
    for a, b in pairs:
        assert s.count(a) == 1, (rel, s.count(a), a)
        s = s.replace(a, b)
    open(p, 'w', encoding='utf-8').write(s)

# No settings file, no IRs, no MTS timer; the stops are prepared once, whoever asks first
sub('aeolus/engine.cpp',
 ('''    _mtsClient = MTS_RegisterClient();

    PropertiesFile::Options options{};

    options.applicationName = ProjectInfo::projectName;
    options.filenameSuffix = ".settings";
    //options.osxLibrarySubFolder = "~/Library/Application Support";
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat = PropertiesFile::storeAsXML;

    _globalProperties.setStorageParameters(options);

    loadSettings();

    loadRankwaves();
    loadIRs();

    startTimer(100);
}''', '''    // EasyKeys: no settings file, no impulse responses and no MTS polling
    loadRankwaves();
}'''),
 ('''    if (_mtsClient != nullptr)
        MTS_DeregisterClient(_mtsClient);

    saveSettings();
    clearSingletonInstance();''', '''    clearSingletonInstance();'''),
 ('''void EngineGlobal::loadSettings()
{''', '''void EngineGlobal::loadSettings()
{
    return; // EasyKeys keeps no settings of its own for Aeolus
'''),
 ('''void EngineGlobal::saveSettings()
{''', '''void EngineGlobal::saveSettings()
{
    return;
'''),
 ('''void EngineGlobal::updateStops(float sampleRate)
{
    _sampleRate = sampleRate;
''', '''void EngineGlobal::updateStops(float sampleRate)
{
    // EasyKeys: every engine asks for this as it gets ready to play, and others may be playing then.
    // The stops are made once, at Aeolus' own rate, and never again.
    const juce::ScopedLock lock (_preparing);
    if (_prepared) return;
    _prepared = true;
    _sampleRate = sampleRate;
'''),
 ('''    if (_reverbTailCounter > 0 && _convolver.isAudible()) {''', '''    if (_reverbTailCounter > 0 && _convolver.length() > 0 && _convolver.isAudible()) { // EasyKeys: no IRs'''),
)
sub('aeolus/engine.h',
 ('''    float _uiScalingFactor{ UI_SCALING_DEFAULT };''', '''    float _uiScalingFactor{ UI_SCALING_DEFAULT };
    juce::CriticalSection _preparing; // EasyKeys
    bool _prepared{};'''),
 ('#include "mts/libMTSClient.h"', '#include "libMTSClient.h" // EasyKeys: third_party/mts-esp'),
)
# Organs are not read from the user's folders
sub('aeolus/globals.cpp',
 ('''juce::File getCustomOrganConfigFile()
{''', '''juce::File getCustomOrganConfigFile()
{
    return {}; // EasyKeys: only the organ built in
'''))
# Plain C++ everywhere: the same sound on every system
sub('aeolus/simd.cpp',
 ('#if defined (__APPLE__) && defined (__x86_64__) && TARGET_OS_OSX', '#if 0 // EasyKeys: no SIMD'),
 ('#elif defined (_MSC_VER)\n', '#elif 0 // EasyKeys: no SIMD\n'))

# Each voice's delay holds half a pipe's period at most (1,380 samples for 16 Hz), not a second: 512 voices
# of a second each were 90 MB for every organ
sub('aeolus/voice.cpp',
 ('    , _delayLine{SAMPLE_RATE}\n', '    , _delayLine{4096} // EasyKeys: enough for any pipe above 5.4 Hz\n'),
 ('    _delay = (int) jmin((float)_delayLine.size(), 0.5f * dt * SAMPLE_RATE_F);', '    _delay = (int) jmin((float)_delayLine.size() - 1.0f, 0.5f * dt * SAMPLE_RATE_F);'))

# Each pipe's place has a delay of its own length, set when it speaks: room for it is made beforehand
sub('aeolus/dsp/delay.h',
 ('    void resize(size_t size);\n', '    void resize(size_t size);\n    void reserve(size_t size) { _buffer.reserve(size); } // EasyKeys\n'))
sub('aeolus/dsp/spatial.h',
 ('    void recalculate();\n', '    void recalculate();\n    void makeRoom() { _delayLine.reserve(2048); } // EasyKeys: for 15 m\n'))
sub('aeolus/voice.h',
 ('    void reset();\n', '    void reset();\n    void makeRoom() { _spatialSource.makeRoom(); } // EasyKeys\n'))
sub('aeolus/voice.cpp',
 ('    for (auto& voice : _voices)\n        _idleVoices.append(&voice);\n', '    for (auto& voice : _voices)\n    {\n        voice.makeRoom(); // EasyKeys: here, not when it speaks. A copy of a voice would lose it.\n        _idleVoices.append(&voice);\n    }\n'))

# The same for the chiff's resonator, which holds one period of the pipe (2,700 samples for 16 Hz)
sub('aeolus/dsp/chiff.cpp',
 ('    , _pipeResonator{SAMPLE_RATE}\n', '    , _pipeResonator{4096} // EasyKeys: a period of any pipe above 10.8 Hz\n'),
 ('    _pipeDelay = SAMPLE_RATE / f;\n', '    _pipeDelay = jmin(SAMPLE_RATE / f, (float)_pipeResonator.size() - 2.0f);\n'))

# What the engine expects from a JUCE plugin project
open(os.path.join(dst, 'JuceHeader.h'), 'w').write('''// EasyKeys: stands in for the JuceHeader.h of a Projucer project, for the Aeolus engine only
#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "AeolusData.h"
namespace BinaryData = AeolusData;
using namespace juce;
''')

# The impulse responses are left out (their licences vary): nothing to load
p = os.path.join(dst, 'aeolus/engine.cpp'); s = open(p, encoding='utf-8').read()
a = s.index('void EngineGlobal::loadIRs()'); b = s.index('bool EngineGlobal::updateMTSTuningCache()')
s = s[:a] + '''void EngineGlobal::loadIRs()
{
    // EasyKeys: the impulse responses are not included; EasyKeys' own reverb takes their place
    _irs.clear();
    _longestIRLength = dsp::Convolver::BlockSize;
}

''' + s[b:]
open(p, 'w', encoding='utf-8').write(s)
