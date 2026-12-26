#!/usr/bin/env bash
#
# write-build-commit.sh -- record which source commit a built app came from.
#
# Writes the key BuildCommit into <app bundle>/Contents/Info.plist: the full `git rev-parse HEAD` of the source tree,
# with "-dirty" appended when tracked files differ from HEAD, or "unknown" outside git. It runs as a POST_BUILD step of
# the AgentSynth target (cmake/BuildCommit.cmake), before the dev-signing step, so the signature covers the edit.
#
# It also keeps the commit beside the bundle, in "<bundle>.build-commit": a CMake regenerate of the build folder copies
# its own generated Info.plist over the bundle's (it differs, since it has no BuildCommit), which drops the key and
# breaks the bundle's signature without rebuilding the app. --restore puts the kept commit back after such a
# regenerate (ci-local.sh --fast does, then re-signs), so the bundle still says what it was built from.
#
# Usage: bash scripts/write-build-commit.sh <path-to-app-bundle> [source-dir]
#        bash scripts/write-build-commit.sh --restore <path-to-app-bundle>   (exit 0 and does nothing when the key is
#        there; exit 2 when it is missing and there is no kept commit)

set -uo pipefail

restore=false
if [ "${1:-}" = "--restore" ]; then
    restore=true
    shift
fi
bundle="${1:?usage: write-build-commit.sh [--restore] <app bundle> [source dir]}"
bundle="${bundle%/}"
src="${2:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
plist="$bundle/Contents/Info.plist"
kept="$bundle.build-commit"

if [ "$restore" = true ]; then
    [ -f "$plist" ] || { echo "write-build-commit: no $plist" >&2; exit 1; }
    /usr/libexec/PlistBuddy -c "Print :BuildCommit" "$plist" >/dev/null 2>&1 && exit 0
    [ -s "$kept" ] || { echo "write-build-commit: $plist lost BuildCommit and no $kept to restore it from" >&2; exit 2; }
    /usr/libexec/PlistBuddy -c "Add :BuildCommit string $(head -n 1 "$kept")" "$plist"
    exit $?
fi

commit="$(git -C "$src" rev-parse HEAD 2>/dev/null)" || commit=""
if [ -z "$commit" ]; then
    commit="unknown"
elif ! git -C "$src" diff --quiet HEAD 2>/dev/null; then
    commit="$commit-dirty"
fi

if [ ! -f "$plist" ]; then
    echo "write-build-commit: no $plist" >&2
    exit 1
fi
/usr/libexec/PlistBuddy -c "Delete :BuildCommit" "$plist" >/dev/null 2>&1 || true
/usr/libexec/PlistBuddy -c "Add :BuildCommit string $commit" "$plist" && printf '%s\n' "$commit" >"$kept"
