#!/bin/sh
# Builds EasyKeys and installs it for the current user (Linux): an entry in the app menu,
# an `easykeys` command, and the VST3 plugin in ~/.vst3 for DAWs. Run it again to update.
# `./install.sh --remove` uninstalls; settings, saved sounds and samples are kept.
set -e
cd "$(dirname "$0")"
prefix="$HOME/.local"
plugin="$HOME/.vst3/EasyKeys.vst3"

if [ "$(uname)" != Linux ]; then
    echo "This script is for Linux; see the README for other systems." >&2
    exit 1
fi

if [ "$1" = --remove ]; then
    rm -f "$prefix/bin/easykeys" "$prefix/share/applications/easykeys.desktop" \
          "$prefix/share/icons/hicolor/512x512/apps/easykeys.png" \
          "$prefix/share/icons/hicolor/scalable/apps/easykeys.svg"
    rm -rf "$plugin"
    echo "EasyKeys removed."
    exit 0
fi

cmake --preset linux -DCMAKE_INSTALL_PREFIX="$prefix"
cmake --build --preset linux --target EasyKeys EasyKeysPlugin_VST3
cmake --install "$HOME/.cache/easykeys/build" --component easykeys
# The whole bundle, replaced: the plugin and the worker that runs plugins for it
mkdir -p "$HOME/.vst3"
rm -rf "$plugin"
cp -R "$HOME/.cache/easykeys/build/EasyKeysPlugin_artefacts/Release/VST3/EasyKeys.vst3" "$plugin"

# Let the desktop notice the new entry and icon
touch "$prefix/share/icons/hicolor"
command -v update-desktop-database >/dev/null && update-desktop-database -q "$prefix/share/applications" || true
tools/get-samples.sh || echo "The piano sounds could not be downloaded. Run tools/get-samples.sh to try again." >&2
echo "Installed. Open EasyKeys from your app menu, or run: easykeys"
echo "In a DAW, EasyKeys is among the VST3 instruments (from $plugin)."
