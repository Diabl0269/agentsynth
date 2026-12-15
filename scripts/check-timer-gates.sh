#!/usr/bin/env bash
#
# check-timer-gates.sh -- a ratchet on timers in Source/UI (Source/UI/CLAUDE.md: "timers are gated"). A file under
# Source/UI that calls startTimerHz( or startTimer( must also contain stopTimer, an isShowing() check or an
# isScrolledOutOfView check, so a timer is stopped or skips its tick while its component is hidden or panned off
# the canvas. A heuristic by file, not a proof: it catches the timer nobody thought about, not a wrong gate.
#
# Known exceptions are in scripts/timer-gates-baseline.txt (`<path> | <reason>`). STRICT: a file that starts a timer
# with no gate and is not listed fails; a listed file that no longer starts a timer or now has a gate fails as stale.
#
# Usage:
#   bash scripts/check-timer-gates.sh [--root <dir>]
# Environment: TIMER_GATES_BASELINE  baseline path (default <root>/scripts/timer-gates-baseline.txt)
# Exit status: 0 clean, 1 a new ungated file or a stale entry, 2 usage.

set -uo pipefail
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_OBJECT_DIRECTORY GIT_COMMON_DIR

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
case "${1:-}" in
    --root) root="$(cd "${2:?--root needs a directory}" && pwd)" ;;
    "") ;;
    *) echo "usage: check-timer-gates.sh [--root <dir>]" >&2; exit 2 ;;
esac
cd "$root" || exit 2
baseline="${TIMER_GATES_BASELINE:-$root/scripts/timer-gates-baseline.txt}"

listed=""
[ -f "$baseline" ] && listed="$(grep -vE '^\s*(#|$)' "$baseline" | sed -E 's/ *\|.*$//')"

ungated=""
for f in $(git ls-files -co --exclude-standard -- 'Source/UI/*.cpp' 'Source/UI/*.h' 'Source/UI/*.mm'); do
    [ -f "$f" ] || continue
    grep -qE 'startTimer(Hz)?\(' "$f" || continue
    grep -qE 'stopTimer|isShowing\(\)|isScrolledOutOfView' "$f" && continue
    ungated="$ungated
$f"
done

bad=0
while IFS= read -r f; do
    [ -n "$f" ] || continue
    if ! grep -qxF -- "$f" <<<"$listed"; then
        echo "check-timer-gates: $f starts a timer but never stops it or checks isShowing()/isScrolledOutOfView" >&2
        bad=$((bad + 1))
    fi
done <<<"$ungated"
while IFS= read -r f; do
    [ -n "$f" ] || continue
    if ! grep -qxF -- "$f" <<<"$ungated"; then
        echo "check-timer-gates: baseline entry $f is stale (no timer, or it is gated now); remove it from the baseline" >&2
        bad=$((bad + 1))
    fi
done <<<"$listed"

if [ "$bad" -gt 0 ]; then
    echo "check-timer-gates: $bad problem(s). Gate the tick (docs/layout/rendering.md#animations-skip-what-is-out-of-view) or baseline it with a reason." >&2
    exit 1
fi
echo "check-timer-gates: every timer under Source/UI is gated or baselined."
