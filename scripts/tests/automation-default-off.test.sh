#!/usr/bin/env bash
#
# Guard: test mode is opt-in. AGENTSYNTH_AUTOMATION defaults to OFF in cmake/TestModeSources.cmake, so a build nobody
# asked for refuses `--automation`; scripts/ci-local.sh (the build ui-verify drives) configures it ON, and the
# packaged-build and Linux workflows keep passing OFF. A chat inside a project is read only in such a build: the one call
# that allows it sits in Main.cpp inside the option's #if. No compiler, no network.
#
# Usage: bash scripts/tests/automation-default-off.test.sh

set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
fail=0
check() { if ! "$@"; then echo "FAIL: $*"; fail=1; fi; }

check grep -Eq '^option\(AGENTSYNTH_AUTOMATION "[^"]*" OFF\)' "$ROOT/cmake/TestModeSources.cmake"
check grep -q -- '-DAGENTSYNTH_AUTOMATION=ON' "$ROOT/scripts/ci-local.sh"
check grep -q -- '-DAGENTSYNTH_AUTOMATION=OFF' "$ROOT/.github/workflows/build-artifacts.yml"
check grep -q -- '-DAGENTSYNTH_AUTOMATION=OFF' "$ROOT/.github/workflows/ci-gcc.yml"

allow='reviewchat::allowForProcess(true)'
callers="$(cd "$ROOT" && grep -rlF "$allow" Source)"
check [ "$callers" = "Source/Main.cpp" ]
# Main.cpp's text outside every `#if AGENTSYNTH_AUTOMATION` block.
outside="$(awk '/^#if AGENTSYNTH_AUTOMATION/ {depth = 1; next}
                depth && /^#if/ {depth++} depth && /^#endif/ {depth--; next}
                depth == 1 && /^#el/ {skip = 1} !depth {skip = 0} !depth || skip' "$ROOT/Source/Main.cpp")"
check [ "$(grep -cF "$allow" <<<"$outside")" -eq 0 ]

[ "$fail" -eq 0 ] && echo "PASS: automation-default-off"
exit "$fail"
