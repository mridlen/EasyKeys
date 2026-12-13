#!/bin/sh
# Builds EasyKeys and installs it for the current user (Linux): an entry in the app menu
# and an `easykeys` command. Run it again to update. `./install.sh --remove` uninstalls;
# settings, saved sounds and samples are kept.
set -e
cd "$(dirname "$0")"
prefix="$HOME/.local"

if [ "$(uname)" != Linux ]; then
    echo "This script is for Linux; see the README for other systems." >&2
    exit 1
fi

if [ "$1" = --remove ]; then
    rm -f "$prefix/bin/easykeys" "$prefix/share/applications/easykeys.desktop" \
          "$prefix/share/icons/hicolor/512x512/apps/easykeys.png" \
          "$prefix/share/icons/hicolor/scalable/apps/easykeys.svg"
    echo "EasyKeys removed."
    exit 0
fi

cmake --preset linux -DCMAKE_INSTALL_PREFIX="$prefix"
cmake --build --preset linux --target EasyKeys
cmake --install "$HOME/.cache/easykeys/build" --component easykeys

# Let the desktop notice the new entry and icon
touch "$prefix/share/icons/hicolor"
command -v update-desktop-database >/dev/null && update-desktop-database -q "$prefix/share/applications" || true
tools/get-samples.sh || echo "The piano sounds could not be downloaded. Run tools/get-samples.sh to try again." >&2
echo "Installed. Open EasyKeys from your app menu, or run: easykeys"
