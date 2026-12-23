#!/usr/bin/env bash
#
# check-block-loops.sh -- a test-QUALITY guard with a strict, shrink-only baseline, sibling to
# check-fixed-waits.sh. A DSP test that walks a signal in whole blocks (`start += kBlock`) and copies
# or processes `kBlock` samples each step reads and writes past the end of the signal when its length
# is not a whole number of blocks. On macOS that passes; on a Linux CI shard it shows up at exit as
# `double free or corruption` followed by a wall of "Leaked objects" lines that look like a leak.
#
# WHAT IS FLAGGED. In every git-tracked Tests/** C/C++ file, a `for` loop whose step is `+= <name>`
# with a name containing "block" (any case), whose condition does not stop a whole block short
# (`start + kBlock <= n`), and whose body uses that block name again (as a count) without clamping it
# (`std::min`, `juce::jmin`). The fix is to clamp each step to `min(kBlock, size - start)` and process
# a view of that length, or to use a signal length that is a whole number of blocks and say so with a
# static_assert or a comment, then list the site in the baseline.
#
# This is a deliberate HEURISTIC scanner, not a C++ parser: comments and string literals are stripped
# and the body is the braces that follow the loop header (or the next statement).
#
# BASELINE. scripts/block-loops-baseline.txt, one line per site:
#     <path> | <the loop header, trimmed> | <one-line reason>
# Keyed by path + code text (not line number). STRICT ratchet: a flagged site without an entry fails,
# an entry that matches nothing is stale and fails (--update drops them), and --update never adds one.
#
# Usage:
#   bash scripts/check-block-loops.sh               # check the tree against the baseline
#   bash scripts/check-block-loops.sh --update      # drop stale baseline entries (never adds)
#   bash scripts/check-block-loops.sh --list        # every flagged site, ignoring the baseline
#   bash scripts/check-block-loops.sh --root <dir>  # scan a different repo root (tests)
#
# Environment:
#   BLOCK_LOOPS_BASELINE  baseline file path (default: <root>/scripts/block-loops-baseline.txt)
#
# Exit status (check mode): 0 no violation, 1 a new site / stale entry.
#
# Portable: bash 3.2 (macOS) + POSIX awk.

set -uo pipefail

unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_OBJECT_DIRECTORY GIT_COMMON_DIR

MODE="check"
ROOT_OVERRIDE=""
while [ $# -gt 0 ]; do
    case "$1" in
        --update) MODE="update"; shift ;;
        --list) MODE="list"; shift ;;
        --root)
            shift
            if [ $# -eq 0 ]; then
                echo "check-block-loops: --root requires an argument" >&2
                exit 1
            fi
            ROOT_OVERRIDE="$1"
            shift
            ;;
        -h | --help) sed -n '2,36p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *)
            echo "check-block-loops: unknown argument '$1' (see --help)" >&2
            exit 1
            ;;
    esac
done

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
if [ -n "$ROOT_OVERRIDE" ]; then
    ROOT="$(cd "$ROOT_OVERRIDE" && pwd)"
elif ! ROOT="$(cd "$SCRIPT_DIR" && git rev-parse --show-toplevel)"; then
    echo "::error::check-block-loops: 'git rev-parse --show-toplevel' failed -- pass --root explicitly" >&2
    exit 1
fi
BASELINE_FILE="${BLOCK_LOOPS_BASELINE:-$ROOT/scripts/block-loops-baseline.txt}"

SCAN_AWK='
function trim(s) { sub(/^[ \t]+/, "", s); sub(/[ \t]+$/, "", s); gsub(/[ \t]+/, " ", s); return s }
function clean(l) { sub(/\/\/.*/, "", l); gsub(/"[^"]*"/, "\"\"", l); return l }
function process(   i, j, k, n, c, L, depth, opened, body, name, var, first) {
    for (i = 1; i <= nl; i++) {
        L = code[i]
        if (L !~ /(^|[^A-Za-z0-9_])for[ ]*\(/) continue
        if (!match(L, /\+=[ ]*[A-Za-z_:]*[Bb][Ll][Oo][Cc][Kk][A-Za-z_]*[ ]*\)/)) continue
        name = substr(L, RSTART, RLENGTH); sub(/^\+=[ ]*/, "", name); sub(/[ ]*\)$/, "", name)
        # A condition that stops a whole block short is already bounded: `start + kBlock <= n`.
        if (index(L, "+ " name " <=") || index(L, "+" name " <=")) continue
        var = L; sub(/.*for[ ]*\([ ]*/, "", var); sub(/[ ]*=.*/, "", var); sub(/.*[ ]/, "", var)
        depth = 0; opened = 0; body = ""
        for (j = i; j <= nl && j < i + 60; j++) {
            if (j > i) body = body "\n" code[j]
            n = length(code[j])
            for (k = 1; k <= n; k++) {
                c = substr(code[j], k, 1)
                if (c == "{") { depth++; opened = 1 } else if (c == "}") depth--
            }
            if (opened && depth <= 0) break
            if (!opened && j > i && code[j] ~ /;[ ]*$/) break
        }
        if (body ~ /(^|[^A-Za-z0-9_])(std::)?min[ ]*[(<]|jmin[ ]*\(/) continue
        if (index(body, name) == 0) continue
        printf "%s\t%d\t%s\n", cur, i, trim(raw[i])
    }
}
FNR == 1 { if (nl) process(); nl = 0; cur = FILENAME }
{ nl++; raw[nl] = $0; code[nl] = clean($0) }
END { if (nl) process() }
'

flagged_sites() {
    (cd "$ROOT" && git ls-files 'Tests/*.cpp' 'Tests/*.h' 'Tests/*.hpp' 'Tests/*.mm' | xargs awk "$SCAN_AWK" | sort -t "$(printf '\t')" -k1,1 -k2,2n)
}

baseline_data() {
    [ -f "$BASELINE_FILE" ] || return 0
    grep -v '^#' "$BASELINE_FILE" | grep -v '^[[:space:]]*$'
}

# "path<TAB>code" for each baseline entry (reason dropped); a malformed line becomes "BAD<TAB>line".
baseline_keys() {
    baseline_data | awk '{
        i = index($0, " | "); path = substr($0, 1, i - 1); rest = substr($0, i + 3)
        j = 0; for (k = length(rest) - 2; k >= 1; k--) if (substr(rest, k, 3) == " | ") { j = k; break }
        if (i == 0 || j == 0) { printf "BAD\t%s\n", $0; next }
        printf "%s\t%s\n", path, substr(rest, 1, j - 1)
    }'
}

FIX_HINT="clamp each step to min(kBlock, size - start) and process a view of that length (docs/development/testing.md, \"Block loops\")"

run_check() {
    workdir="$(mktemp -d "${TMPDIR:-/tmp}/check-block-loops.XXXXXX")"
    trap 'rm -rf "$workdir"' EXIT
    flagged_sites >"$workdir/flagged.tsv"
    baseline_keys >"$workdir/baseline.tsv"
    if [ "$(cd "$ROOT" && git ls-files 'Tests/*.cpp' | wc -l | tr -d '[:space:]')" -eq 0 ]; then
        echo "::error::check-block-loops: 0 files scanned -- ROOT is almost certainly wrong" >&2
        return 1
    fi
    out="$(awk -F '\t' -v hint="$FIX_HINT" -v bfile="$workdir/baseline.tsv" '
        FILENAME == bfile {
            if ($1 == "BAD") { printf "::error::malformed baseline line (want \"<path> | <code> | <reason>\"): %s\n", $2; errors++; next }
            allowed[$1 SUBSEP $2]++; next
        }
        {
            key = $1 SUBSEP $3; seen[key]++; total++
            if (seen[key] > allowed[key]) {
                printf "::error file=%s,line=%s::%s:%s: unclamped block loop: %s -- %s\n", $1, $2, $1, $2, $3, hint; errors++
            } else baselined++
        }
        END {
            for (key in allowed) if (seen[key] + 0 < allowed[key]) {
                split(key, kp, SUBSEP)
                printf "::error::stale baseline entry (%d listed, %d found): %s | %s -- run --update\n", allowed[key], seen[key] + 0, kp[1], kp[2]; errors++
            }
            printf "SUMMARY %d %d\n", total + 0, baselined + 0
            exit (errors > 0 ? 1 : 0)
        }' "$workdir/baseline.tsv" "$workdir/flagged.tsv")"
    status=$?
    total=0
    baselined=0
    while IFS= read -r line; do
        case "$line" in
            "SUMMARY "*) read -r _ total baselined <<<"$line" ;;
            "") ;;
            *) echo "$line" ;;
        esac
    done <<<"$out"
    echo "check-block-loops: $total unclamped block loop(s) flagged, $baselined baselined"
    return "$status"
}

run_update() {
    workdir="$(mktemp -d "${TMPDIR:-/tmp}/check-block-loops.XXXXXX")"
    trap 'rm -rf "$workdir"' EXIT
    flagged_sites >"$workdir/flagged.tsv"
    [ -f "$BASELINE_FILE" ] || { echo "check-block-loops --update: no baseline file at $BASELINE_FILE"; return 0; }
    awk -F '\t' -v flagged="$workdir/flagged.tsv" '
        BEGIN { while ((getline line < flagged) > 0) { split(line, f, "\t"); seen[f[1] SUBSEP f[3]]++ } }
        /^#/ || /^[ \t]*$/ { print; next }
        {
            i = index($0, " | "); path = substr($0, 1, i - 1); rest = substr($0, i + 3)
            j = 0; for (k = length(rest) - 2; k >= 1; k--) if (substr(rest, k, 3) == " | ") { j = k; break }
            key = path SUBSEP substr(rest, 1, j - 1)
            if (j > 0 && used[key] < seen[key]) { used[key]++; print; next }
            print "dropped: " $0 > "/dev/stderr"
        }' "$BASELINE_FILE" >"$workdir/new.txt"
    if cmp -s "$workdir/new.txt" "$BASELINE_FILE"; then
        echo "check-block-loops --update: baseline unchanged."
    else
        cp "$workdir/new.txt" "$BASELINE_FILE"
        echo "check-block-loops --update: stale entries dropped."
    fi
}

case "$MODE" in
    check) run_check ;;
    update) run_update ;;
    list) flagged_sites | awk -F '\t' '{ printf "%s:%s: %s\n", $1, $2, $3 }' ;;
esac
