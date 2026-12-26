#!/usr/bin/env bash
# Tests scripts/ci-linux-run-tests.sh with a fake Tests binary: every shard runs with its own settings
# folder and profile, and a failed, crashed or empty shard fails the step.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/ci-linux-run-tests.XXXXXX")"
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
    echo "early $*" >>"$FAKE_OUT/early"
    echo "[==========] 3 tests from 1 test suite ran. (1 ms total)"
    exit "${FAKE_EARLY_RC:-0}" ;;
esac
echo "$GTEST_TOTAL_SHARDS $AGENTSYNTH_SETTINGS_DIR $LLVM_PROFILE_FILE" >"$FAKE_OUT/shard-$GTEST_SHARD_INDEX"
echo "$GTEST_SHARD_INDEX" >>"$FAKE_OUT/ran"
[ "$GTEST_SHARD_INDEX" = "${FAKE_FAIL:-}" ] && exit 3
[ "$GTEST_SHARD_INDEX" = "${FAKE_EMPTY:-}" ] && exit 0
[ "$GTEST_SHARD_INDEX" = "${FAKE_HANG:-}" ] && sleep 30
echo "[==========] 5 tests from 2 test suites ran. (1 ms total)"
FAKE
chmod +x "$WORK/Tests"

run() { # run [VAR=value...]
    rm -rf "$WORK/out" "$WORK/tmp"
    mkdir -p "$WORK/out" "$WORK/tmp"
    (cd "$WORK" && env -u GITHUB_ACTIONS FAKE_OUT="$WORK/out" RUNNER_TEMP="$WORK/tmp" TESTS_BINARY="$WORK/Tests" \
        LINUX_TEST_SHARDS=3 LINUX_TEST_WORKERS=2 "$@" bash "$ROOT/scripts/ci-linux-run-tests.sh" 2>&1)
}

run >/dev/null
check "all shards passing passes" [ $? -eq 0 ]
check "every shard ran" [ "$(ls "$WORK/out"/shard-* | wc -l | tr -d ' ')" = 3 ]
check "each worker writes one merged profile" grep -qE 'default-[01]-%m.profraw' "$WORK/out/shard-1"
check "shards have their own settings folder" grep -q 'agentsynth-settings-2' "$WORK/out/shard-2"

check "the early suites ran once, with the listed filter" grep -q 'KeyStandards\*.\*' "$WORK/out/early"

# A mkdir that succeeds on an existing folder must not let two workers run the same shard.
mkdir -p "$WORK/shim"
printf '#!/bin/sh\nexec %s -p "$@"\n' "$(command -v mkdir)" >"$WORK/shim/mkdir"
chmod +x "$WORK/shim/mkdir"
run PATH="$WORK/shim:$PATH" >/dev/null
check "each shard runs exactly once" [ "$(sort "$WORK/out/ran" | tr '\n' ' ')" = "0 1 2 " ]

out="$(run FAKE_EARLY_RC=1)"
check "a failing early suite fails the step" [ $? -ne 0 ]
check "no full shard starts after an early failure" [ ! -e "$WORK/out/shard-0" ]

out="$(run FAKE_FAIL=1)"
check "a failed shard fails the step" [ $? -ne 0 ]
check "the failure names the shard" grep -q 'Shard 1 failed (exit 3)' <<<"$out"

run FAKE_EMPTY=2 >/dev/null
check "a shard with no summary line fails the step" [ $? -ne 0 ]

out="$(run FAKE_HANG=0 LINUX_TEST_SHARD_SECONDS=1)"
check "a hung shard is killed and fails the step" [ $? -ne 0 ]
check "the hung shard is named" grep -q 'Shard 0 failed' <<<"$out"

out="$(run FAKE_HANG=0 LINUX_TEST_WORKERS=1 LINUX_TEST_SHARD_SECONDS=1)"
check "a shard left unstarted at the deadline fails the step" grep -q 'Shard 2 failed (exit 124)' <<<"$out"

run FAKE_HANG=0 LINUX_TEST_SHARD_SECONDS=4 >/dev/null
check "a hung shard does not hold back the other shards" grep -q '5 tests' "$WORK/tmp/agentsynth-tests-shard-2.log"

# Regression test: the early-suites list was a .txt, which .gitignore drops, so CI saw no list.
check "the early-suites list is not git-ignored" bash -c '! git check-ignore -q scripts/ci-early-suites.list'
check "the early-suites list names at least one suite" grep -qE '^[A-Za-z]' scripts/ci-early-suites.list

# The CI step must outlive the script's own run budget, or the watchdog (with its thread stacks) never fires.
budget="$(sed -nE 's/^limit="\$\{LINUX_TEST_SHARD_SECONDS:-([0-9]+)\}"/\1/p' "$ROOT/scripts/ci-linux-run-tests.sh")"
step_min="$(grep -B3 'bash scripts/ci-linux-run-tests.sh' "$ROOT/.github/workflows/ci.yml" | sed -nE 's/.*timeout-minutes: ([0-9]+).*/\1/p')"
check "the Run Tests step timeout is above the run budget" bash -c '[ -n "$1" ] && [ -n "$2" ] && [ $(($2 * 60)) -gt "$1" ]' _ "$budget" "$step_min"

echo
echo "$pass passed, $fail failed"
[ "$fail" -eq 0 ]
