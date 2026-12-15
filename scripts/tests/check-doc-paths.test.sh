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

# Unit tests for scripts/check-doc-paths.sh.
D=docs
CHECK="$SCRIPT_DIR/scripts/check-doc-paths.sh"
export DOC_PATHS_ALLOWLIST="$TMPROOT/allow.txt"
put Tests/A/FooTests.cpp <<<'// x'
put "$D/a.md" <<<'See Tests/A/FooTests.cpp and build/Tests/Gone/Other.cpp.'
expect 0 "an existing path passes, a longer path's tail is ignored" bash "$CHECK" --root "$REPO"
put "$D/b.md" <<<'See Tests/A/GoneTests.cpp.'
expect 1 "a missing Tests path fails" bash "$CHECK" --root "$REPO"
echo 'Tests/A/GoneTests.cpp | a placeholder' >"$DOC_PATHS_ALLOWLIST"
expect 0 "an allowlisted path passes" bash "$CHECK" --root "$REPO"
put "$D/b.md" <<<'nothing here'
expect 1 "a stale allowlist entry fails" bash "$CHECK" --root "$REPO"
echo '' >"$DOC_PATHS_ALLOWLIST"
put Source/x.cpp <<<'// run scripts/missing-thing.sh first'
expect 1 "a missing scripts path in a Source comment fails" bash "$CHECK" --root "$REPO"
echo "$pass passed, $fail failed"; [ "$fail" -eq 0 ]
