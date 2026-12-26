#!/usr/bin/env bash
# Runs the Windows job's tests (one process) under a watchdog. A test that never ends or keeps taking memory starves
# the runner until GitHub loses it, and the job log is lost with it. So the run is stopped first, naming the test it
# was in: no new output for WINDOWS_TEST_IDLE_SECONDS, more than WINDOWS_TEST_MAX_MB of memory, or over
# WINDOWS_TEST_SECONDS in all. The slowest single test takes about 120 s, the whole run 30 to 40 minutes.
# See docs/development/ci-pipeline.md. Usage: ci-windows-run-tests.sh <path-to-Tests.exe>
set -uo pipefail

binary="${1:?usage: ci-windows-run-tests.sh <Tests binary>}"
idle_limit="${WINDOWS_TEST_IDLE_SECONDS:-600}"
max_mb="${WINDOWS_TEST_MAX_MB:-6000}"
limit="${WINDOWS_TEST_SECONDS:-3300}"
poll="${WINDOWS_TEST_POLL_SECONDS:-15}"
log="${RUNNER_TEMP:-${TMPDIR:-/tmp}}/agentsynth-windows-tests.log"

# The keyboard/focus suites first (AGE128).
bash "$(dirname "${BASH_SOURCE[0]}")/ci-early-suites.sh" "$binary" || exit 1

memory_mb() { # working set of the running Tests.exe in MB, 0 when it cannot be read
  if [ -n "${WINDOWS_TEST_MEMORY_CMD:-}" ]; then
    $WINDOWS_TEST_MEMORY_CMD
    return
  fi
  # "Tests.exe","1234","Console","1","1,234,567 K"
  MSYS_NO_PATHCONV=1 tasklist /FI "IMAGENAME eq Tests.exe" /FO CSV /NH 2>/dev/null |
    awk -F'","' '/Tests.exe/ { gsub(/[^0-9]/, "", $5); if ($5 + 0 > most) most = $5 + 0 } END { print int(most / 1024) }'
}

stop_tests() {
  MSYS_NO_PATHCONV=1 taskkill /F /T /IM Tests.exe >/dev/null 2>&1
  kill -9 "$pid" 2>/dev/null
}

: >"$log"
"$binary" >"$log" 2>&1 &
pid=$!
tail -n +1 -f "$log" &
tail_pid=$!

stopped=""
last_size=-1
last_change=$SECONDS
started=$SECONDS
last_report=$SECONDS
while kill -0 "$pid" 2>/dev/null; do
  sleep "$poll"
  size="$(wc -c <"$log")"
  if [ "$size" -ne "$last_size" ]; then
    last_size="$size"
    last_change=$SECONDS
  fi
  mb="$(memory_mb)"
  mb="${mb:-0}"
  if [ $((SECONDS - last_report)) -ge 60 ]; then
    echo "watchdog: $((SECONDS - started)) s, Tests.exe uses $mb MB"
    last_report=$SECONDS
  fi
  kill -0 "$pid" 2>/dev/null || break
  if [ "$mb" -gt "$max_mb" ]; then
    stopped="Tests.exe grew to $mb MB (limit $max_mb MB)"
  elif [ $((SECONDS - last_change)) -ge "$idle_limit" ]; then
    stopped="no output for $idle_limit s"
  elif [ $((SECONDS - started)) -ge "$limit" ]; then
    stopped="the run took over $limit s"
  fi
  if [ -n "$stopped" ]; then
    stop_tests
    break
  fi
done

rc=0
wait "$pid" || rc=$?
sleep 1
kill "$tail_pid" 2>/dev/null
wait "$tail_pid" 2>/dev/null

if [ -n "$stopped" ]; then
  echo "::error::Windows tests stopped: $stopped. It was in: $(grep -a '^\[ RUN ' "$log" | tail -n 1 | tr -d '\r')"
  exit 1
fi
if [ "$rc" -eq 0 ] && ! grep -aqE '^\[==========\] [1-9][0-9]* tests? from .* ran' "$log"; then
  echo "::error::Tests.exe reported no tests ran"
  exit 1
fi
exit "$rc"
