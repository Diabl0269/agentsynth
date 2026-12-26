#!/usr/bin/env bash
# scripts/lib/stale-sdk.sh: a build folder that cached a removed macOS SDK is reconfigured from scratch
# (FRO3200). Fixture folders only, no cmake.
#
# Usage: bash scripts/tests/stale-sdk.test.sh

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
# shellcheck source=scripts/lib/stale-sdk.sh
source "$SCRIPT_DIR/scripts/lib/stale-sdk.sh"

WORK="$(mktemp -d "${TMPDIR:-/tmp}/stale-sdk.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/MacOSX.sdk"
B="$WORK/build"
failed=0

# make_build <top_sysroot> <tools_sysroot>
make_build() {
    rm -rf "$B"
    mkdir -p "$B/CMakeFiles" "$B/_deps/juce-src" "$B/_deps/juce-subbuild" "$B/_deps/juce-build/tools"
    echo "CMAKE_OSX_SYSROOT:PATH=$1" >"$B/CMakeCache.txt"
    echo "CMAKE_OSX_SYSROOT:PATH=$2" >"$B/_deps/juce-build/tools/CMakeCache.txt"
    : >"$B/.gate-configured-abc"
}

# add_helper <sysroot>
add_helper() {
    mkdir -p "$B/vst3_helpers/Plugin"
    echo "CMAKE_OSX_SYSROOT:PATH=$1" >"$B/vst3_helpers/Plugin/CMakeCache.txt"
}

# check <name> <test args...>
check() {
    local name="$1"
    shift
    if test "$@"; then echo "ok: $name"; else
        echo "FAIL: $name"
        failed=1
    fi
}

# dropped <name>
dropped() {
    stale_sdk_drop_cache "$B" >/dev/null
    check "$1: top cache removed" ! -e "$B/CMakeCache.txt"
    check "$1: CMakeFiles removed" ! -e "$B/CMakeFiles"
    check "$1: nested juceaide state removed" ! -e "$B/_deps/juce-build"
    check "$1: configured stamp removed" ! -e "$B/.gate-configured-abc"
    check "$1: fetched sources kept" -d "$B/_deps/juce-src"
    check "$1: subbuild kept" -d "$B/_deps/juce-subbuild"
}

# kept <name>
kept() {
    stale_sdk_drop_cache "$B" >/dev/null
    check "$1: top cache kept" -f "$B/CMakeCache.txt"
    check "$1: nested state kept" -f "$B/_deps/juce-build/tools/CMakeCache.txt"
}

make_build "$WORK/MacOSX27.2.sdk" "$WORK/MacOSX27.2.sdk"
dropped "removed SDK"
make_build "$WORK/MacOSX.sdk" "$WORK/MacOSX27.2.sdk"
dropped "removed SDK in the nested cache only"
make_build "$WORK/MacOSX.sdk" "$WORK/MacOSX.sdk"
kept "SDK present"
make_build "$WORK/MacOSX.sdk" "$WORK/MacOSX.sdk"
add_helper "$WORK/MacOSX27.2.sdk"
dropped "removed SDK in the VST3 helper cache only"
check "VST3 helper state removed" ! -e "$B/vst3_helpers"
make_build "" "macosx"
kept "empty or named SDK"

# Wiring: the gate must drop both of its folders before it decides whether this is a first configure.
ci_local="$SCRIPT_DIR/scripts/ci-local.sh"
call="$(grep -n 'stale_sdk_drop_cache "\$dir"' "$ci_local" | cut -d: -f1)"
first="$(grep -n '^FIRST_CONFIGURE=false' "$ci_local" | cut -d: -f1)"
check "ci-local calls it before FIRST_CONFIGURE" "${call:-999999}" -lt "${first:-0}"
dirs="$(grep -c '^for dir in "\$BUILD_DIR" "\$BUILD_DIR-ci-flags"; do' "$ci_local")"
check "ci-local covers both build folders" "$dirs" -eq 1

exit "$failed"
