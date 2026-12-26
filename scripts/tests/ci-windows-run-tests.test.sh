#!/usr/bin/env bash
# Tests scripts/ci-windows-run-tests.sh with a fake Tests binary: a hung or memory-hungry test is stopped and named,
# and a pass, a failure and an empty run keep their meaning.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/ci-windows-run-tests.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

pass=0
fail=0
check() { # check <description> <command...>
    local desc="$1"
    shift
    if "$@"; then
        echo "PASS: $desc"
        pass=$((pass + 1))
    else
        echo "FAIL: $desc"
        fail=$((fail + 1))
    fi
}

cat >"$WORK/Tests" <<'FAKE'
#!/usr/bin/env bash
case "$*" in *--gtest_filter=*)
    echo "[==========] 3 tests from 1 test suite ran. (1 ms total)"
    exit "${FAKE_EARLY_RC:-0}" ;;
esac
echo "[ RUN      ] Suite.TheLastOne"
[ -n "${FAKE_SLEEP:-}" ] && exec sleep "$FAKE_SLEEP"
[ -n "${FAKE_EMPTY:-}" ] && exit 0
echo "[==========] 5 tests from 2 test suites ran. (1 ms total)"
exit "${FAKE_RC:-0}"
FAKE
chmod +x "$WORK/Tests"

run() { # run [VAR=value...] -- output in $WORK/output, exit code in $rc
    env RUNNER_TEMP="$WORK" WINDOWS_TEST_POLL_SECONDS=1 WINDOWS_TEST_MEMORY_CMD="echo 100" "$@" \
        bash "$ROOT/scripts/ci-windows-run-tests.sh" "$WORK/Tests" >"$WORK/output" 2>&1
    rc=$?
}

run
check "a passing run passes" [ "$rc" -eq 0 ]
check "the test output reaches the job log" grep -q "5 tests from 2 test suites ran" "$WORK/output"
run FAKE_RC=1
check "a failing run fails" [ "$rc" -eq 1 ]
run FAKE_EARLY_RC=1
check "a failing early suite fails the job" [ "$rc" -eq 1 ]
run FAKE_EMPTY=1
check "a run with no tests fails" [ "$rc" -eq 1 ]
run FAKE_SLEEP=60 WINDOWS_TEST_IDLE_SECONDS=2
check "a silent run is stopped" [ "$rc" -eq 1 ]
check "the hung test is named" grep -q "no output for 2 s. It was in: .*Suite.TheLastOne" "$WORK/output"
run FAKE_SLEEP=60 WINDOWS_TEST_MEMORY_CMD="echo 9000"
check "a run that takes too much memory is stopped and named" grep -q "grew to 9000 MB .*Suite.TheLastOne" "$WORK/output"
run FAKE_SLEEP=60 WINDOWS_TEST_SECONDS=2
check "a run over the whole budget is stopped" grep -q "took over 2 s" "$WORK/output"

echo "$pass passed, $fail failed"
[ "$fail" -eq 0 ]
