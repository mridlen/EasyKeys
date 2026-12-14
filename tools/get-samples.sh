#!/bin/sh
# Downloads the recordings of real instruments that aren't there yet (about 230 MB).
#   tools/get-samples.sh [folder]
set -e
case "$(uname)" in
    Darwin) folder="$HOME/Library/Application Support/EasyKeys/samples" ;;
    *)      folder="$HOME/.local/share/EasyKeys/samples" ;;
esac
folder="${1:-$folder}"
base=https://github.com/mridlen/EasyKeys/releases/download/samples-1

sha256() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }

get() { # name, checksum
    # A folder is moved into place only once it is complete
    [ -f "$folder/$1/bank.xml" ] || [ -f "$folder/$1/CREDITS.txt" ] && return 0
    mkdir -p "$folder"
    work="$(mktemp -d "$folder/.download-XXXXXX")"
    trap 'rm -rf "$work"' EXIT
    echo "Downloading the $1 samples..."
    curl -fL --progress-bar -o "$work/pack.zip" "$base/easykeys-$1-1.zip"
    [ "$(sha256 "$work/pack.zip")" = "$2" ] || { echo "The download of $1 is damaged; please try again." >&2; exit 1; }
    unzip -q "$work/pack.zip" -d "$work"
    rm -rf "${folder:?}/$1" # incomplete
    mv "$work/$1" "$folder/$1"
    rm -rf "$work"
}

get piano  5b300e7e89fdc01680be19b070d65a832f0ce417ae44855c290d5ba5538a9522
get epiano c76a9470385ac18c50067cc73787e6cdbdc276c711a34cafe7def497f570dc6e
get bells   4f1e899afacd59c3626a40df841e3da47b256ee5db0a43d6cdffb76737e8beb9
get strings dc80ec38cc66fb032edf81bda4c2711e3bdbe3f44fd7f7d6678b27208a80b05c
