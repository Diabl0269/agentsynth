#!/usr/bin/env bash
# Runs every scenario in Tools/ui-verify/scenarios with N parallel workers (each scenario is its own
# app instance on its own port) and writes the names of the failing ones to <out>/failures.txt.
#
#   bash Tools/ui-verify/run-all.sh [--app <Agent Synth.app>] [--out <dir>] [--jobs N] [--only <glob>] [--list <file of scenario names>]
#
# <out>/results.txt has one PASS/FAIL/SKIPPED line per scenario, <out>/<name>/ the run's pictures and
# run.log. Exit 1 when any scenario failed. Default: --jobs 3, --out Tools/ui-verify/out-all.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
JOBS=3
OUT="$HERE/out-all"
APP=""
ONLY="*"
LIST=""
while [ $# -gt 0 ]; do
    case "$1" in
        --app) APP="$2"; shift 2 ;;
        --out) OUT="$2"; shift 2 ;;
        --jobs) JOBS="$2"; shift 2 ;;
        --only) ONLY="$2"; shift 2 ;;
        --list) LIST="$2"; shift 2 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done
mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd)"
: > "$OUT/results.txt"
export HERE OUT APP
run_one() {
    file="$1"
    name="$(basename "$file" .yaml)"
    args=("$file" --out "$OUT/$name")
    [ -n "$APP" ] && args+=(--app "$APP")
    line="$(python3 "$HERE/run.py" "${args[@]}" 2>&1 | grep -E '^(PASS|FAIL|SKIPPED) ' | head -n 1)"
    [ -z "$line" ] && line="FAIL $name: runner printed no result"
    echo "$line" >> "$OUT/results.txt"
    echo "$line"
}
export -f run_one
{
    if [ -n "$LIST" ]; then
        while read -r n; do [ -n "$n" ] && echo "$HERE/scenarios/$n.yaml"; done < "$LIST"
    else
        find "$HERE/scenarios" -maxdepth 1 -name "$ONLY.yaml" ! -name '_*' | sort
    fi
} | xargs -P "$JOBS" -I{} bash -c 'run_one "$1"' _ {}
grep '^FAIL ' "$OUT/results.txt" | sed -E 's/^FAIL ([^ :]+).*/\1/' | sort > "$OUT/failures.txt"
echo "$(grep -c '^PASS ' "$OUT/results.txt") passed, $(wc -l < "$OUT/failures.txt" | tr -d ' ') failed (list: $OUT/failures.txt)"
[ ! -s "$OUT/failures.txt" ]
