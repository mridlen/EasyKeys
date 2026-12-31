#!/bin/sh
# Builds EasyKeys and installs it for the current user, on Linux or macOS. Run it again to update.
#   ./install.sh                  the program, the VST3 plugin for DAWs, and the recordings of real instruments
#   ./install.sh --program-only   without the plugin
#   ./install.sh --remove         uninstalls; settings, saved sounds and samples are kept
# On Linux: an entry in the app menu and an `easykeys` command, and the plugin in ~/.vst3.
# On macOS: EasyKeys in the Applications folder of your own home folder, and the plugin in ~/Library/Audio/Plug-Ins/VST3.
# No administrator's password is needed.
set -e
cd "$(dirname "$0")"
build="${EASYKEYS_BUILD:-$HOME/.cache/easykeys/build}"
prefix="$HOME/.local"
system="$(uname)"
case "$system" in
    Linux)  plugin="$HOME/.vst3/EasyKeys.vst3" ;;
    Darwin) plugin="$HOME/Library/Audio/Plug-Ins/VST3/EasyKeys.vst3"; app="$HOME/Applications/EasyKeys.app" ;;
    *) echo "This script is for Linux and macOS; see the README for Windows." >&2; exit 1 ;;
esac

withPlugin=ON
case "$1" in
    '') ;;
    --program-only) withPlugin=OFF ;;
    --remove)
        if [ "$system" = Darwin ]; then
            rm -rf "$app"
        else
            rm -f "$prefix/bin/easykeys" "$prefix/share/applications/easykeys.desktop" \
                  "$prefix/share/icons/hicolor/512x512/apps/easykeys.png" \
                  "$prefix/share/icons/hicolor/scalable/apps/easykeys.svg"
        fi
        rm -rf "$plugin"
        echo "EasyKeys removed."
        exit 0 ;;
    *) echo "Usage: ./install.sh [--program-only | --remove]" >&2; exit 1 ;;
esac

if [ "$system" = Darwin ]; then
    xcode-select -p >/dev/null 2>&1 || { echo "Apple's command line tools are needed first (free). Run: xcode-select --install" >&2; exit 1; }
    # CMake from cmake.org is an application, and doesn't add its command by itself
    command -v cmake >/dev/null || PATH="$PATH:/Applications/CMake.app/Contents/bin:$HOME/Applications/CMake.app/Contents/bin"
fi
command -v cmake >/dev/null || { echo "CMake 3.24 or later is needed first: see https://cmake.org/download, or brew install cmake" >&2; exit 1; }

# As many at a time as the computer has memory for, 2 GB each, but no more than it has cores
if [ "$system" = Darwin ]; then
    cores="$(sysctl -n hw.ncpu)"; memory="$(($(sysctl -n hw.memsize) / 1073741824))"
    jobs=$((memory / 2)); [ "$jobs" -le "$cores" ] || jobs="$cores"; [ "$jobs" -ge 1 ] || jobs=1
else
    jobs=2
fi

# The version shown is counted from the newest release's tag, which GitHub adds some time after the code it is of: a pull
# before then goes without it. The version is only a name, so without a connection the build goes on.
if [ -e .git ] && command -v git >/dev/null; then
    GIT_TERMINAL_PROMPT=0 git fetch --quiet --tags || echo "Could not ask for the newest release's tag: the version shown may be an earlier one's." >&2
fi

set -- -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" -DEASYKEYS_PLUGIN="$withPlugin"
if [ ! -f "$build/CMakeCache.txt" ] && command -v ninja >/dev/null; then set -- "$@" -G Ninja; fi
cmake -S . -B "$build" "$@"
targets=EasyKeys
[ "$withPlugin" = OFF ] || targets="EasyKeys EasyKeysPlugin_VST3"
cmake --build "$build" --parallel "$jobs" --target $targets

put() { # $1 in the place of $2, whole
    mkdir -p "$(dirname "$2")"
    rm -rf "$2"
    cp -R "$1" "$2"
}
[ "$withPlugin" = OFF ] || put "$build/EasyKeysPlugin_artefacts/Release/VST3/EasyKeys.vst3" "$plugin" # with the worker that runs plugins for it
if [ "$system" = Darwin ]; then
    put "$build/EasyKeys_artefacts/Release/EasyKeys.app" "$app"
    tools/mac-sign.sh "$app"
    [ "$withPlugin" = OFF ] || tools/mac-sign.sh "$plugin"
else
    cmake --install "$build" --component easykeys
    # Let the desktop notice the new entry and icon
    touch "$prefix/share/icons/hicolor"
    command -v update-desktop-database >/dev/null && update-desktop-database -q "$prefix/share/applications" || true
fi
[ -n "$EASYKEYS_NO_SAMPLES" ] || tools/get-samples.sh || echo "The recordings could not be downloaded. Run tools/get-samples.sh to try again." >&2
if [ "$system" = Darwin ]; then echo "Installed. Open it from the Applications folder in your home folder, or run: open \"$app\""
else echo "Installed. Open EasyKeys from your app menu, or run: easykeys"; fi
[ "$withPlugin" = OFF ] || echo "In a DAW, EasyKeys is among the VST3 instruments (from $plugin)."
