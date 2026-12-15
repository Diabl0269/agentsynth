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

# Unit tests for scripts/check-timer-gates.sh.
CHECK="$SCRIPT_DIR/scripts/check-timer-gates.sh"
export TIMER_GATES_BASELINE="$TMPROOT/base.txt"
put Source/UI/A.cpp <<<'void f() { startTimerHz(10); } void g() { stopTimer(); }'
expect 0 "a timer with a stopTimer passes" bash "$CHECK" --root "$REPO"
put Source/UI/B.cpp <<<'void tick() { if (!isShowing()) return; } void f() { startTimer(5); }'
expect 0 "a timer with an isShowing check passes" bash "$CHECK" --root "$REPO"
put Source/UI/C.cpp <<<'void f() { startTimerHz(30); }'
expect 1 "an ungated timer outside the baseline fails" bash "$CHECK" --root "$REPO"
echo 'Source/UI/C.cpp | bounded' >"$TIMER_GATES_BASELINE"
expect 0 "a baselined file passes" bash "$CHECK" --root "$REPO"
put Source/UI/C.cpp <<<'void f() { startTimerHz(30); } void tick() { if (isScrolledOutOfView(*this)) return; }'
expect 1 "a baseline entry that is gated now is stale" bash "$CHECK" --root "$REPO"
echo "$pass passed, $fail failed"; [ "$fail" -eq 0 ]
