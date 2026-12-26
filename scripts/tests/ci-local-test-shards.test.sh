#!/usr/bin/env bash
#
# Tests scripts/lib/test-shards.sh with a fake test binary: the slot limit holds across gates, a slot
# frees when its holder dies, each shard gets its own state, and a red or crashed shard fails the run.

set -uo pipefail
REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
# shellcheck source=scripts/lib/test-shards.sh
source "$REPO_ROOT/scripts/lib/test-shards.sh"

TMP="$(mktemp -d "${TMPDIR:-/tmp}/ci-local-test-shards.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
failures=0
check() { # check <name> <condition...>
    local name="$1"
    shift
    if "$@"; then echo "ok: $name"; else echo "FAIL: $name"; failures=$((failures + 1)); fi
}

mkdir -p "$TMP/repo"
git -C "$TMP/repo" init -q

fake() { # fake <path> <body>
    { printf '#!/usr/bin/env bash\n'; printf '%s\n' "$2"; } >"$1"
    chmod +x "$1"
}

# --- every shard runs, with its own folders -----------------------------------------------------
fake "$TMP/ok" "echo \"\$GTEST_SHARD_INDEX/\$GTEST_TOTAL_SHARDS \$AGENTSYNTH_SETTINGS_DIR \$TMPDIR \$0\" >>\"$TMP/seen\"
echo '[==========] 5 tests from 1 test suite ran. (1 ms total)'"
out="$(CI_LOCAL_TEST_SHARDS=4 test_shards_run "$TMP/repo" "$TMP/work" "$TMP/ok" 2>&1)"
check "a green run succeeds" test $? -eq 0
check "the tests of all shards are counted" grep -q '20 tests ran in 4 shards' <<<"$out"
check "the work folder goes after a green run" test ! -e "$TMP/work"
check "each shard has its own index" test "$(cut -d' ' -f1 "$TMP/seen" | sort -u | wc -l | tr -d ' ')" = 4
check "each shard has its own settings" test "$(cut -d' ' -f2 "$TMP/seen" | sort -u | wc -l | tr -d ' ')" = 4
check "each shard has its own temp folder" test "$(cut -d' ' -f3 "$TMP/seen" | sort -u | wc -l | tr -d ' ')" = 4
check "each shard has its own executable name" test "$(cut -d' ' -f4 "$TMP/seen" | xargs -n1 basename | sort -u | wc -l | tr -d ' ')" = 4

# --- failures -----------------------------------------------------------------------------------
fake "$TMP/red" "[ \"\$GTEST_SHARD_INDEX\" = 1 ] && { echo '[  FAILED  ] Suite.Name'; exit 1; }
echo '[==========] 1 test from 1 test suite ran.'"
out="$(CI_LOCAL_TEST_SHARDS=3 test_shards_run "$TMP/repo" "$TMP/work" "$TMP/red" 2>&1)"
check "a shard red twice fails the run" test $? -ne 0
check "the failing test is printed" grep -q 'FAILED  \] Suite.Name' <<<"$out"
check "a red run keeps its logs" test -f "$TMP/work/shard-1/log"

fake "$TMP/flaky" "if [ \"\$GTEST_SHARD_INDEX\" = 1 ] && [ ! -e \"$TMP/flaked\" ]; then touch \"$TMP/flaked\"; echo '[  FAILED  ] Suite.Flaky'; exit 1; fi
echo '[==========] 1 test from 1 test suite ran.'"
out="$(CI_LOCAL_TEST_SHARDS=3 test_shards_run "$TMP/repo" "$TMP/work" "$TMP/flaky" 2>&1)"
check "a shard green the second time passes the run" test $? -eq 0
check "the flaky test is named" grep -q 'FAILED  \] Suite.Flaky' <<<"$out"
check "the flaky shard is called out" grep -q 'FLAKY shard 1 passed' <<<"$out"
check "the second run's tests are counted once" grep -q '3 tests ran' <<<"$out"

fake "$TMP/dirty" "[ -e \"\$AGENTSYNTH_SETTINGS_DIR/left\" ] && exit 1
touch \"\$AGENTSYNTH_SETTINGS_DIR/left\"
[ ! -e \"$TMP/dirtied\" ] && { touch \"$TMP/dirtied\"; exit 1; }
echo '[==========] 1 test from 1 test suite ran.'"
CI_LOCAL_TEST_SHARDS=1 test_shards_run "$TMP/repo" "$TMP/work" "$TMP/dirty" >/dev/null 2>&1
check "a re-run does not see what the red attempt saved" test $? -eq 0

fake "$TMP/silent" "exit 0"
CI_LOCAL_TEST_SHARDS=2 test_shards_run "$TMP/repo" "$TMP/work" "$TMP/silent" >/dev/null 2>&1
check "a shard that exits 0 with no summary fails the run" test $? -ne 0

# --- a shard that goes silent is killed and run again -------------------------------------------
# Regression test for FRO1693: one shard hung for 1.5 h at 0% CPU and stalled the whole gate.
# The sleep length carries this run's pid, so the leftover check below sees no other process's sleep.
HANG="60.$$"
fake "$TMP/hang" "if [ \"\$GTEST_SHARD_INDEX\" = 1 ] && [ ! -e \"$TMP/hung\" ]; then touch \"$TMP/hung\"; echo '[ RUN      ] Suite.Stuck'; sleep $HANG; fi
echo '[==========] 1 test from 1 test suite ran.'"
out="$(CI_LOCAL_TEST_STALL_SECONDS=2 CI_LOCAL_TEST_STALL_POLL=1 CI_LOCAL_TEST_SHARDS=3 test_shards_run "$TMP/repo" "$TMP/work" "$TMP/hang" 2>&1)"
check "a silent shard is killed and its re-run passes the gate" test $? -eq 0
check "the stalled shard is called out" grep -q 'FLAKY shard 1 passed' <<<"$out"
fake "$TMP/slow" "echo start; for _ in 1 2 3 4 5 6; do sleep 1; echo tick; done
echo '[==========] 1 test from 1 test suite ran.'"
out="$(CI_LOCAL_TEST_STALL_SECONDS=3 CI_LOCAL_TEST_STALL_POLL=1 CI_LOCAL_TEST_SHARDS=1 test_shards_run "$TMP/repo" "$TMP/work" "$TMP/slow" 2>&1)"
check "a killed shard's child does not keep the slot locked" bash -c '! pgrep -f "sleep ${1/./[.]}\$" >/dev/null' _ "$HANG"
check "a shard that keeps printing is never killed" test $? -eq 0
check "no re-run for a shard that kept printing" bash -c '! grep -q FLAKY <<<"$1"' _ "$out"

# --- the slot limit holds across overlapping gates ----------------------------------------------
fake "$TMP/count" "n=\$(mktemp \"$TMP/running.XXXXXX\")
ls \"$TMP\"/running.* | wc -l >>\"$TMP/peak\"
sleep 0.3
rm -f \"\$n\"
echo '[==========] 1 test from 1 test suite ran.'"
(CI_LOCAL_TEST_SLOTS=2 CI_LOCAL_TEST_SHARDS=3 test_shards_run "$TMP/repo" "$TMP/w1" "$TMP/count" >/dev/null 2>&1) &
one=$!
(CI_LOCAL_TEST_SLOTS=2 CI_LOCAL_TEST_SHARDS=3 test_shards_run "$TMP/repo" "$TMP/w2" "$TMP/count" >/dev/null 2>&1) &
two=$!
wait "$one"; rc1=$?
wait "$two"; rc2=$?
check "both overlapping gates finish" test "$rc1$rc2" = 00
check "never more test processes than slots" test "$(sort -n "$TMP/peak" | tail -1 | tr -d ' ')" -le 2

# --- a slot waits, times out, and frees when its holder dies ------------------------------------
dir="$(test_slots_dir "$TMP/repo")"
# The holder is the test process itself, so killing it is what a crashed test does.
test_slot_run "$dir" 1 60 bash -c "echo \$\$ >\"$TMP/holder\"; exec sleep 30" &
holder=$!
sleep 1
test_slot_run "$dir" 1 1 true
check "a full machine times out with the distinct status" test $? -eq "$TEST_SLOT_TIMEOUT_STATUS"
kill "$(cat "$TMP/holder")" 2>/dev/null
wait "$holder" 2>/dev/null
test_slot_run "$dir" 1 5 true
check "a dead holder frees its slot" test $? -eq 0

TEST_SLOT_TOOL=none test_slot_run "$dir" 1 1 true
check "no lock tool still runs the command" test $? -eq 0

# --- holding every slot keeps new test runs off, and releases ------------------------------------
# hold-test-slots.sh finds its own repository, so these run on a copy of the scripts inside the fixture.
mkdir -p "$TMP/repo/scripts/lib"
cp "$REPO_ROOT/scripts/hold-test-slots.sh" "$TMP/repo/scripts/"
cp "$REPO_ROOT/scripts/lib/test-shards.sh" "$TMP/repo/scripts/lib/"
CI_LOCAL_TEST_SLOTS=2 bash "$TMP/repo/scripts/hold-test-slots.sh" "$TMP/got" "$TMP/release" &
hold=$!
for _ in $(seq 1 50); do [ -f "$TMP/got" ] && break; sleep 0.1; done
check "the holder reports it holds the slots" test -f "$TMP/got"
test_slot_run "$(test_slots_dir "$TMP/repo")" 2 1 true
check "a test run can't start while they are held" test $? -eq "$TEST_SLOT_TIMEOUT_STATUS"
touch "$TMP/release"
wait "$hold"
test_slot_run "$(test_slots_dir "$TMP/repo")" 2 5 true
check "a test run starts once they are released" test $? -eq 0

# --- every core is counted when /usr/sbin (home of macOS sysctl) is not on PATH -------------------
if [ "$(uname)" = Darwin ]; then
    cores="$(/usr/sbin/sysctl -n hw.ncpu)"
    gate_line="$(grep '^CORES=' "$REPO_ROOT/scripts/ci-local.sh")"
    check "test-shards.sh counts every core without /usr/sbin on PATH" \
        test "$(PATH=/usr/bin:/bin test_shards_cores)" = "$cores"
    check "ci-local.sh counts every core without /usr/sbin on PATH" \
        test "$(PATH=/usr/bin:/bin bash -c "$gate_line; echo \"\$CORES\"")" = "$cores"
fi

# --- the slot folder is shared between worktrees ------------------------------------------------
git -C "$TMP/repo" -c user.name=t -c user.email=t@t commit -q --allow-empty -m x
git -C "$TMP/repo" worktree add -q "$TMP/wt"
check "worktrees share one slot folder" test "$(test_slots_dir "$TMP/repo")" = "$(test_slots_dir "$TMP/wt")"

[ "$failures" -eq 0 ] && echo "ci-local-test-shards: all passed" || exit 1
