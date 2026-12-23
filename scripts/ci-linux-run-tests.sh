#!/usr/bin/env bash
# Runs the Linux coverage job's tests as GoogleTest shards, one worker per runner core: run one at
# a time they took 13 to over 23 minutes depending on the runner. Each shard gets its own settings
# folder, as the macOS job does, and its own profile for scripts/coverage.sh to merge. A hung shard
# dies with thread stacks instead of a silent step timeout. The 5400 s budget covers the whole run
# (the suite grew: on a big PR the workers needed 3100-3600+ s, FRO3067); the step timeout in ci.yml
# must stay above it (scripts/tests/ci-linux-run-tests.test.sh checks that).
# Many more shards than workers: a free worker takes the next shard, so slow tests that fall on the
# same shard index never queue behind each other, and the last shard a worker starts is short, so the
# workers finish within a minute or two of each other (32 shards left one worker 400+ s behind).
# See docs/development/ci-pipeline.md.
set -uo pipefail

total="${LINUX_TEST_SHARDS:-64}"
workers="${LINUX_TEST_WORKERS:-4}"
binary="${TESTS_BINARY:-./build/Tests/Tests}"
limit="${LINUX_TEST_SHARD_SECONDS:-5400}"
base="${RUNNER_TEMP:-${TMPDIR:-/tmp}}"

if [ -n "${GITHUB_ACTIONS:-}" ]; then
  sudo apt-get install -y --no-install-recommends gdb >/dev/null 2>&1 || true
  ulimit -c unlimited
  echo 'core.%p' | sudo tee /proc/sys/kernel/core_pattern >/dev/null
fi

# The keyboard/focus suites first (AGE128): a break there fails in minutes, not after the full run.
early_dir="$base/agentsynth-settings-early"
mkdir -p "$early_dir"
AGENTSYNTH_SETTINGS_DIR="$early_dir" LLVM_PROFILE_FILE="default-early.profraw" \
  bash "$(dirname "$0")/ci-early-suites.sh" "$binary" || exit 1

# The limit is one deadline for the whole run: a shard that starts late gets what is left, so the
# watchdog (and its thread stacks) still fires before the CI step times out.
deadline=$((SECONDS + limit))
rm -rf "$base/agentsynth-shard-claims"
mkdir -p "$base/agentsynth-shard-claims"

run_worker() { # run_worker <worker>
  local worker="$1" i dir left rc started="$SECONDS" ran=""
  for i in $(seq 0 $((total - 1))); do
    # noclobber creates with O_EXCL, so one worker wins. Not `mkdir`: the runner image's mkdir let two
    # workers claim one shard, which then shared a settings folder and failed each other's tests.
    (set -o noclobber && : >"$base/agentsynth-shard-claims/$i") 2>/dev/null || continue # another worker has it
    dir="$base/agentsynth-settings-$i"
    mkdir -p "$dir"
    left=$((deadline - SECONDS))
    rc=124
    if [ "$left" -gt 0 ]; then
      rc=0
      # %m merges a worker's shards into one profile file instead of one file per shard.
      GTEST_TOTAL_SHARDS="$total" GTEST_SHARD_INDEX="$i" AGENTSYNTH_SETTINGS_DIR="$dir" \
        LLVM_PROFILE_FILE="default-$worker-%m.profraw" \
        timeout -s ABRT "$left" "$binary" >"$base/agentsynth-tests-shard-$i.log" 2>&1 || rc=$?
    else
      echo "not started: the ${limit}s run budget was already spent" >"$base/agentsynth-tests-shard-$i.log"
    fi
    echo "$rc" >"$base/agentsynth-shard-claims/$i.rc"
    ran="$ran $i"
  done
  echo "Worker $worker: $((SECONDS - started)) s, shards$ran"
}

pids=()
for w in $(seq 0 $((workers - 1))); do
  run_worker "$w" &
  pids+=("$!")
done
for w in $(seq 0 $((workers - 1))); do
  wait "${pids[$w]}"
done

failed=0
for i in $(seq 0 $((total - 1))); do
  rc="$(cat "$base/agentsynth-shard-claims/$i.rc" 2>/dev/null || echo 1)"
  log="$base/agentsynth-tests-shard-$i.log"
  echo "::group::Shard $i (exit $rc)"
  cat "$log"
  echo "::endgroup::"
  if [ "$rc" -ne 0 ]; then
    echo "::error::Shard $i failed (exit $rc) -- see the log group above"
    failed=1
  elif ! grep -qE '^\[==========\] [1-9][0-9]* tests? from .* ran' "$log"; then
    echo "::error::Shard $i reported no tests ran -- see the log group above"
    failed=1
  fi
done

if [ "$failed" -ne 0 ]; then
  for core in core.*; do
    [ -f "$core" ] || continue
    echo "=== hang/crash backtraces: $core ==="
    gdb -batch -ex 'thread apply all bt' "$binary" "$core" 2>/dev/null | tail -300
  done
fi
exit "$failed"
