#!/usr/bin/env bash
#
# Tests for scripts/retry-release-runners.sh with a stub `gh` (no network), plus the release gate in
# build-artifacts.yml: a cancelled build must never reach the release job.
#
# Usage: bash scripts/tests/retry-release-runners.test.sh

set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TMPROOT="$(mktemp -d "${TMPDIR:-/tmp}/retry-release-test.XXXXXX")"
trap 'rm -rf "$TMPROOT"' EXIT
mkdir -p "$TMPROOT/bin"

# State lives in files: attempt (run_attempt), reruns (count). STUB_GREEN_AT is the attempt that succeeds.
cat >"$TMPROOT/bin/gh" <<'STUB'
#!/usr/bin/env bash
attempt="$(cat "$STATE/attempt")"
if [ "$1" = "run" ]; then
    echo $((attempt + 1)) >"$STATE/attempt"
    echo x >>"$STATE/reruns"
    exit 0
fi
case "$2 $4" in
    *check-runs//*) exit 1 ;;
    *annotations*) echo "$STUB_MESSAGE" ;;
    *attempts/*) [ -n "${STUB_NO_JOBS:-}" ] || printf '1\t%s\tTag and Release\n2\tcancelled\tBuild macos-latest\n' "${STUB_RELEASE:-skipped}" ;;
    *workflows/*) echo "${STUB_NEWEST:-7}" ;;
    *" .run_attempt") echo "$attempt" ;;
    *" .status") echo completed ;;
    *" .conclusion") [ "$attempt" -ge "$STUB_GREEN_AT" ] && echo success || echo failure ;;
esac
STUB
chmod +x "$TMPROOT/bin/gh"

fails=0
NO_RUNNER="The job was not acquired by Runner of type hosted even after multiple attempts"

check() { # check <name> <want-exit> <want-reruns> [VAR=value...]
    local name="$1" want_exit="$2" want_reruns="$3" got_exit got_reruns
    shift 3
    echo 1 >"$TMPROOT/attempt"
    : >"$TMPROOT/reruns"
    env PATH="$TMPROOT/bin:$PATH" STATE="$TMPROOT" REPO=o/r RETRY_DELAY=0 POLL_DELAY=0 STUB_GREEN_AT=99 \
        STUB_MESSAGE="$NO_RUNNER" "$@" bash "$ROOT/scripts/retry-release-runners.sh" 7 >"$TMPROOT/out" 2>&1
    got_exit=$?
    got_reruns="$(wc -l <"$TMPROOT/reruns" | tr -d ' ')"
    if [ "$got_exit" = "$want_exit" ] && [ "$got_reruns" = "$want_reruns" ]; then
        echo "ok   $name"
    else
        echo "FAIL $name: exit $got_exit (want $want_exit), reruns $got_reruns (want $want_reruns)"
        cat "$TMPROOT/out"
        fails=$((fails + 1))
    fi
}

check "no runner, then green" 0 1 STUB_GREEN_AT=2
check "never a runner: gives up after three attempts" 1 2
check "a real failure is not retried" 0 0 STUB_MESSAGE="Process completed with exit code 1."
check "a superseded run with no jobs is left alone" 0 0 STUB_NO_JOBS=1
check "a newer release run replaces this one" 0 0 STUB_NEWEST=8
check "an already released run finishes its appcast anyway" 0 1 STUB_NEWEST=8 STUB_RELEASE=success STUB_GREEN_AT=2

# `!contains(needs.X.result, 'failure')` is true for a cancelled job too.
if grep -nE '!contains\(needs\.' "$ROOT"/.github/workflows/*.yml; then
    echo "FAIL a workflow gates on 'not failure'; require needs.X.result == 'success'"
    fails=$((fails + 1))
else
    echo "ok   no workflow gates on 'not failure'"
fi

[ "$fails" -eq 0 ] || exit 1
