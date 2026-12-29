#!/bin/sh
# Says which release main makes next, for GitHub (.github/workflows/build.yml), as lines of name=value:
#   version=1.0.4   last=v1.0.3   preview=false   release=true
# The first two numbers and the stage are in CMakeLists.txt, the rest is counted from the tags. release is false if only
# documents have changed since the last one.
set -e
cd "$(dirname "$0")/.."
setting() { sed -nE "s/^set\($1 ?([^ )]*)\).*/\1/p" CMakeLists.txt; }
series="$(setting EASYKEYS_SERIES)"
stage="$(setting EASYKEYS_STAGE)"
[ -n "$series" ] || { echo "No version found in CMakeLists.txt" >&2; exit 1; }

highest() { # of the tags that start with $1 and end in a number, that number
    git tag --list "$1*" | sed -nE "s/^$(echo "$1" | sed 's/\./\\./g')([0-9]+)$/\1/p" | sort -n | tail -1
}
if [ -n "$stage" ]; then
    n="$(highest "v$series.0-$stage.")"
    version="$series.0-$stage.$((${n:-0} + 1))"
    preview=true
else
    n="$(highest "v$series.")"
    version="$series.$((${n:--1} + 1))"
    preview=false
fi

# The newest release that this comes after; the sample packs have tags of their own, not counted
last="$(git describe --tags --match 'v[0-9]*' --abbrev=0 2>/dev/null || true)"
release=true
if [ -n "$last" ] && git diff --quiet "$last" HEAD -- . ':!README.md' ':!ROADMAP.md' ':!CHANGELOG.md' ':!SPEC.md' ':!docs'; then release=false; fi
printf 'version=%s\nlast=%s\npreview=%s\nrelease=%s\n' "$version" "$last" "$preview" "$release"
