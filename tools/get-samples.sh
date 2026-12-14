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

list="$(dirname "$0")/../resources/sample-packs.txt"
while IFS='|' read -r name checksum rest; do
    case "$name" in '#'*|'') ;; *) get "$name" "$checksum" </dev/null ;; esac
done < "$list"
