#!/bin/sh
# Seals programs and plugins for macOS with a signature that names nobody (ad hoc), which is free: tools/mac-sign.sh <bundle>...
# macOS wants every program to have one, and finds a bundle damaged if it was changed after it.
set -e
for bundle in "$@"; do
    for f in "$bundle"/Contents/MacOS/*; do codesign --force --sign - "$f"; done # what is inside first
    codesign --force --sign - "$bundle"
    codesign --verify --deep --strict "$bundle"
done
