#!/usr/bin/env bash
# Brings an existing JUCE checkout (<build dir>/_deps/juce-src) up to date with cmake/patches/*.patch.
# FetchContent only patches a fresh clone, so a long-lived build dir (the nightly scenario run's, a developer's)
# keeps the revision of a patch it was first patched with; cmake/ApplyJucePatch.cmake then resets that patch's
# files to the pinned tag and applies the current revision. A no-op when the tree is current or absent.
#   [JUCE_PATCH_DIR=<dir>: the test seam] bash scripts/refresh-juce-patches.sh <juce-src dir>
# docs/development/juce-patches.md.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="${1:?usage: refresh-juce-patches.sh <juce-src dir>}"
[ -d "$SRC/modules" ] || exit 0
for patch in "${JUCE_PATCH_DIR:-$ROOT/cmake/patches}"/*.patch; do
    (cd "$SRC" && cmake -DPATCH_FILE="$patch" -P "$ROOT/cmake/ApplyJucePatch.cmake")
done
