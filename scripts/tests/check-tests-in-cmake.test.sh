#!/usr/bin/env bash
set -uo pipefail
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_OBJECT_DIRECTORY GIT_COMMON_DIR
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TMPROOT="$(mktemp -d "${TMPDIR:-/tmp}/guard-test.XXXXXX")"
trap 'rm -rf "$TMPROOT"' EXIT
REPO="$TMPROOT/repo"
mkdir -p "$REPO" && (cd "$REPO" && git init -q)
pass=0; fail=0
# expect <want-exit> <label> <command...>
expect() { local want=$1 label=$2; shift 2; "$@" >/dev/null 2>&1; local got=$?
    if [ "$got" -eq "$want" ]; then echo "PASS: $label"; pass=$((pass + 1)); else echo "FAIL: $label (exit $got, wanted $want)"; fail=$((fail + 1)); fi; }
put() { mkdir -p "$REPO/$(dirname "$1")"; cat >"$REPO/$1"; (cd "$REPO" && git add -A); }

# Unit tests for scripts/check-tests-in-cmake.sh.
CHECK="$SCRIPT_DIR/scripts/check-tests-in-cmake.sh"
put Tests/CMakeLists.txt <<<'target_sources(Tests PRIVATE A/FooTests.cpp)'
put Tests/A/FooTests.cpp <<<'// x'
expect 0 "a listed test file passes" bash "$CHECK" --root "$REPO"
put Tests/A/BarTests.cpp <<<'// x'
expect 1 "a test file in no CMake list fails" bash "$CHECK" --root "$REPO"
put Tests/cmake/more.cmake <<<'set(X A/BarTests.cpp)'
expect 0 "a name in a .cmake file counts" bash "$CHECK" --root "$REPO"
echo "$pass passed, $fail failed"; [ "$fail" -eq 0 ]
