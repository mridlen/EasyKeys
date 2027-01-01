#!/bin/sh
# Packs what was built for people to download, with the licence and the credits, as GitHub does for a release:
#   tools/package.sh <build folder> <where to> <Linux|macOS|Windows>
# Makes EasyKeys-<system> and EasyKeys-VST3-<system>, .tar.gz for Linux and .zip for the others. For Linux also EasyKeys-Linux.AppImage,
# which is the program in one file; it downloads the tool for that, and checks that it is the one that is meant.
set -e
cd "$(dirname "$0")/.."
build="$1"; to="$2"; system="$3"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

released="$EASYKEYS_VERSION"
case "$released" in *-pr*) released= ;; esac # a pull request's has no tag
papers() { # into $1: what has to come with every copy
    cp LICENSE "$1/LICENSE.txt"
    cp CREDITS.md "$1/CREDITS.txt"
    mkdir "$1/Licences"
    for f in third_party/*/LICENSE; do cp "$f" "$1/Licences/$(basename "$(dirname "$f")").txt"; done
    cp resources/fonts/OFL.txt "$1/Licences/barlow.txt"
    # Of what was downloaded to build it, named by where each is; not of parts that aren't in EasyKeys
    (cd "$build/_deps" && find ./*-src/LICENSE* ./*-src/COPYING* ./juce-src/modules -type f \
        \( -iname '*licen[cs]e*' -o -iname 'COPYING*' \) \( -iname '*.txt' -o -iname '*.md' -o ! -name '*.*' -o -iname 'COPYING.*' \) \
        ! -path '*/AAX/*' ! -path '*/AudioUnitSDK/*' ! -path '*/oboe/*' ! -path '*/juce_javascript/*' ! -path '*/typescript/*') | sort -u | while IFS= read -r f; do
        name="$(echo "${f#./}" | sed 's/-src\//-/; s/modules\///; s/\.txt$//; s/\.md$//; s/[\/ ]/-/g')"
        cp "$build/_deps/$f" "$1/Licences/$name.txt"
    done
    [ "$(ls "$1/Licences" | wc -l)" -gt 20 ] || { echo "Licences are missing" >&2; exit 1; }
    {
        echo "EasyKeys ${EASYKEYS_VERSION:-(built from source)}"
        echo
        echo "$2"
        echo
        echo "Manual and news: https://github.com/mridlen/EasyKeys"
        echo
        echo "EasyKeys is free software, under the GNU Affero General Public License 3.0 (LICENSE.txt). It comes with no warranty."
        echo "Its source code: https://github.com/mridlen/EasyKeys${released:+/tree/v$released}"
        echo "Who made what is in it: CREDITS.txt, and the folder Licences."
    } > "$1/README.txt"
}

pack() { # the folder $1 in $work, as $to/$1-$system
    case "$system" in
        Linux)   tar -czf "$to/$1-$system.tar.gz" -C "$work" "$1" ;;
        macOS)   ditto -c -k --sequesterRsrc --keepParent "$work/$1" "$to/$1-$system.zip" ;;
        Windows) (cd "$work" && 7z a -tzip "$1.zip" "$1" > /dev/null) && mv "$work/$1.zip" "$to/$1-$system.zip" ;;
        *) echo "Which system: Linux, macOS or Windows?" >&2; exit 1 ;;
    esac
}

fetch() { # from $1 to $2, which must have the SHA-256 $3
    curl -fsSL --retry 3 -o "$2" "$1"
    echo "$3  $2" | sha256sum -c --quiet
}

# Everything that EasyKeys links to is on any Linux desktop, and differs little between them: nothing is packed with it, and plugins find
# what they expect. Its plugin workers are the program started again, which works from inside the file while it runs.
appimage() {
    case "$(uname -m)" in
        x86_64)  tool=ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0 runtime=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d ;;
        aarch64) tool=f0837e7448a0c1e4e650a93bb3e85802546e60654ef287576f46c71c126a9158 runtime=00cbdfcf917cc6c0ff6d3347d59e0ca1f7f45a6df1a428a0d6d8a78664d87444 ;;
        *) echo "No AppImage for $(uname -m)"; return ;;
    esac
    fetch "https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-$(uname -m).AppImage" "$work/appimagetool" $tool
    fetch "https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-$(uname -m)" "$work/runtime" $runtime
    chmod +x "$work/appimagetool"
    dir="$work/EasyKeys.AppDir"
    mkdir -p "$dir/usr/bin" "$dir/usr/share/doc" "$dir/usr/share/icons/hicolor/512x512/apps"
    cp "$build/EasyKeys_artefacts/Release/EasyKeys" "$dir/usr/bin/easykeys"
    sed 's/^Exec=.*/Exec=easykeys/' resources/linux/easykeys.desktop.in > "$dir/easykeys.desktop"
    cp resources/icon/easykeys.png "$dir/"
    cp resources/icon/easykeys.png "$dir/usr/share/icons/hicolor/512x512/apps/"
    ln -s easykeys.png "$dir/.DirIcon"
    ln -s usr/bin/easykeys "$dir/AppRun"
    cp -R "$program" "$dir/usr/share/doc/easykeys" # its papers
    rm "$dir/usr/share/doc/easykeys/EasyKeys"
    sed -i 's/^Unpack this folder .* It needs/This is the program in one file, to be started as it is. It needs/' "$dir/usr/share/doc/easykeys/README.txt"
    cp resources/linux/appimage-runtime.txt "$dir/usr/share/doc/easykeys/Licences/"
    "$work/appimagetool" --appimage-extract-and-run --no-appstream --runtime-file "$work/runtime" "$dir" "$to/EasyKeys-$system.AppImage" > "$work/log" 2>&1 || { cat "$work/log" >&2; exit 1; }
}

unsigned="The first time, macOS says that it can't check EasyKeys, as it isn't signed with Apple's paid certificate. Open System Settings >
Privacy & Security, and choose Open Anyway near the end of the page. Or, in Terminal: xattr -dr com.apple.quarantine"
program="$work/EasyKeys"; plugin="$work/EasyKeys-VST3"
mkdir "$program" "$plugin"
case "$system" in
    macOS)
        cp -R "$build/EasyKeys_artefacts/Release/EasyKeys.app" "$program/"
        cp -R "$build/EasyKeysPlugin_artefacts/Release/VST3/EasyKeys.vst3" "$plugin/"
        tools/mac-sign.sh "$program/EasyKeys.app" "$plugin/EasyKeys.vst3"
        papers "$program" "Move EasyKeys to your Applications folder and open it.
$unsigned /Applications/EasyKeys.app"
        papers "$plugin" "Move EasyKeys.vst3 to ~/Library/Audio/Plug-Ins/VST3, then let your DAW look for new plugins.
$unsigned ~/Library/Audio/Plug-Ins/VST3/EasyKeys.vst3" ;;
    Windows)
        cp "$build/EasyKeys_artefacts/Release/EasyKeys.exe" "$program/"
        cp -R "$build/EasyKeysPlugin_artefacts/Release/VST3/EasyKeys.vst3" "$plugin/"
        papers "$program" "Unpack this folder wherever you like and open EasyKeys.exe.
The first time, Windows may say that it protected your PC, as EasyKeys isn't signed: choose More info, then Run anyway."
        papers "$plugin" "Move EasyKeys.vst3 (the whole folder) to C:\\Program Files\\Common Files\\VST3, then let your DAW look for new plugins." ;;
    *)
        cp "$build/EasyKeys_artefacts/Release/EasyKeys" "$program/"
        cp -R "$build/EasyKeysPlugin_artefacts/Release/VST3/EasyKeys.vst3" "$plugin/"
        papers "$program" "Unpack this folder wherever you like and start EasyKeys in it. It needs a system from 2024 or later (glibc 2.38, as in Ubuntu 24.04)."
        papers "$plugin" "Move EasyKeys.vst3 to ~/.vst3, then let your DAW look for new plugins. It needs a system from 2024 or later (glibc 2.38, as in Ubuntu 24.04)." ;;
esac
pack EasyKeys
pack EasyKeys-VST3
[ "$system" != Linux ] || appimage
