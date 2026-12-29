#!/usr/bin/env bash
#
# Guard: only a release sends usage statistics. AGENTSYNTH_RELEASE_BUILD defaults to OFF, every configure in the
# release workflow passes ON (a release without it silently stops sending), nothing else passes ON, and the one call
# that allows sending sits in Main.cpp inside the option's #if. No compiler, no network.
#
# Usage: bash scripts/tests/telemetry-release-flag.test.sh

set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
fail=0
check() { if ! "$@"; then echo "FAIL: $*"; fail=1; fi; }

release="$ROOT/.github/workflows/build-artifacts.yml"
cmake_file="$ROOT/cmake/TelemetryReleaseSources.cmake"

check grep -Eq '^option\(AGENTSYNTH_RELEASE_BUILD "[^"]*" OFF\)' "$cmake_file"
check grep -q 'target_compile_definitions(AgentSynth PRIVATE AGENTSYNTH_RELEASE_BUILD=1)' "$cmake_file"
check grep -rq 'TelemetryReleaseSources.cmake' "$ROOT/CMakeLists.txt" "$ROOT/cmake"

# Each configure of the release workflow (`cmake -B ...` / `cmake -S ...`) needs its own ON.
configures="$(grep -Ec '^[[:space:]]*cmake -[BS] ' "$release")"
flags="$(grep -Ec '^[[:space:]]*-DAGENTSYNTH_RELEASE_BUILD=ON( \\)?$' "$release")"
check [ "$configures" -ge 1 ]
check [ "$configures" -eq "$flags" ]

others="$(grep -rlF 'AGENTSYNTH_RELEASE_BUILD=ON' "$ROOT/.github" "$ROOT/scripts" --exclude-dir=tests)"
check [ "$others" = "$release" ]

allow='allowUsageStatsSendingForProcess('
callers="$(cd "$ROOT" && grep -rlF "$allow" Source | grep -v '^Source/Telemetry/UsageStatsChoice\.')"
check [ "$callers" = "Source/Main.cpp" ]
inside="$(awk '/^#if AGENTSYNTH_RELEASE_BUILD$/ {inside = 1; next} /^#(el|endif)/ {inside = 0} inside' \
    "$ROOT/Source/Main.cpp")"
check [ "$(grep -cF "$allow" <<<"$inside")" -eq 1 ]
check [ "$(grep -cF "$allow" "$ROOT/Source/Main.cpp")" -eq 1 ]

[ "$fail" -eq 0 ] && echo "PASS: telemetry-release-flag"
exit "$fail"
