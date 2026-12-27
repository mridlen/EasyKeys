#!/bin/sh
# Seals programs and plugins for macOS with a signature that names nobody (ad hoc), which is free: tools/mac-sign.sh <bundle>...
# macOS wants every program to have one, and finds a bundle damaged if it was changed after it.
set -e
for bundle in "$@"; do
    own="$(basename "${bundle%.*}")" # its own program, which is sealed with the bundle, once what is beside it has been
    for f in "$bundle"/Contents/MacOS/*; do [ "$(basename "$f")" = "$own" ] || codesign --force --sign - "$f"; done
    codesign --force --sign - "$bundle"
    codesign --verify --deep --strict "$bundle"
done
