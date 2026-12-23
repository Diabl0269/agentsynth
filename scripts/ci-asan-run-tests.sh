#!/usr/bin/env bash
# Runs the sanitizer-built Tests binary as sequential GoogleTest shards (ASAN; the TSAN job sets
# SANITIZER_LABEL=TSAN, FRO188), each a fresh process, so the ASAN
# quarantine and the heavy JUCE components of ~8.5k tests never pile up in one 1.1 GB process (a
# single process stalled the runner late in the suite). Each shard gets its own settings folder
# (AGENTSYNTH_SETTINGS_DIR), as the macOS job does. A background sampler logs memory so a future
# stall shows its cause in the log. SANITIZER_SHARDS="0 3 6" runs only those shards of the total: the
# TSAN workflow splits them over several runners. See docs/development/ci-pipeline.md, "ASAN job".
set -uo pipefail

label="${SANITIZER_LABEL:-ASAN}"
total="${SANITIZER_TEST_SHARDS:-${ASAN_TEST_SHARDS:-8}}"
shards="${SANITIZER_SHARDS:-$(seq -s ' ' 0 $((total - 1)))}"
binary="${TESTS_BINARY:-./build/Tests/Tests}"
base="${RUNNER_TEMP:-${TMPDIR:-/tmp}}"

# A wrong index would run no tests and still pass (gtest aborts only on some of them), so check first.
for i in $shards; do
  case "$i" in *[!0-9]*) bad=1 ;; *) [ "$i" -lt "$total" ] && bad=0 || bad=1 ;; esac
  if [ "$bad" = 1 ]; then
    echo "::error::$label shard '$i' is not one of 0..$((total - 1))"
    exit 2
  fi
done

sampler() {
  # Its output goes nowhere: a leftover sleep would hold the caller's pipe open for up to 30 s.
  while sleep 30 >/dev/null 2>&1; do
    echo "mem: $(free -m | awk 'NR==2 {print "used=" $3 "M free=" $4 "M avail=" $7 "M"}') swap_used=$(free -m | awk 'NR==3 {print $3}')M tests_rss=$(ps -C Tests -o rss= 2>/dev/null | awk '{s+=$1} END {print int(s/1024)}')M"
  done
}
sampler &
sampler_pid=$!
trap 'kill "$sampler_pid" 2>/dev/null' EXIT

failed=0
for i in $shards; do
  dir="$base/agentsynth-$(echo "$label" | tr A-Z a-z)-settings-$i"
  mkdir -p "$dir"
  echo "::group::$label shard $i of $total"
  GTEST_TOTAL_SHARDS="$total" GTEST_SHARD_INDEX="$i" AGENTSYNTH_SETTINGS_DIR="$dir" "$binary"
  rc=$?
  echo "::endgroup::"
  if [ "$rc" -ne 0 ]; then
    echo "::error::$label shard $i failed (exit $rc)"
    failed=1
  fi
done
dmesg 2>/dev/null | grep -i -E 'out of memory|oom|killed process' | tail -5 || true
exit "$failed"
