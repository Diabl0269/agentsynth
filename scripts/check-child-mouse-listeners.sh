#!/usr/bin/env bash
#
# check-child-mouse-listeners.sh -- a UI wiring guard with a strict, shrink-only baseline, sibling to
# check-block-loops.sh. JUCE only calls a parent's mouseDown()/mouseUp()/mouseDrag() for a press on a
# child when the parent is registered on that child with addMouseListener(). Without it the handler
# never runs in the app, while a unit test that calls mouseDown() by hand still passes.
#
# WHAT IS FLAGGED. A class in Source/ whose mouseDown/mouseUp/mouseDrag body reads e.eventComponent or
# e.originalComponent as something other than plain `this` (compared to another component,
# dynamic_cast, walked up the parents, passed to a function), when nothing registers it: no
# add[Global]MouseListener(this) in its own definitions (any unit of a split class), and no
# add[Global]MouseListener(x) anywhere whose `x` is declared with that class as its type.
# A null check and a coordinate conversion (getLocalPoint(e.eventComponent, ...)) do not count.
#
# LIMIT. It catches a class that never listens, not one button missing from a registration list.
# This is a deliberate HEURISTIC scanner, not a C++ parser.
#
# BASELINE. scripts/child-mouse-listeners-baseline.txt, one line per class:
#     <path> | <class> | <one-line reason>
# STRICT ratchet: a flagged class without an entry fails, an entry that matches nothing is stale and
# fails (--update drops them), and --update never adds one.
#
# Usage:
#   bash scripts/check-child-mouse-listeners.sh               # check the tree against the baseline
#   bash scripts/check-child-mouse-listeners.sh --update      # drop stale baseline entries (never adds)
#   bash scripts/check-child-mouse-listeners.sh --list        # every flagged class, ignoring the baseline
#   bash scripts/check-child-mouse-listeners.sh --root <dir>  # scan a different tree (tests, old commits)
#
# Environment:
#   CHILD_MOUSE_LISTENERS_BASELINE  baseline path (default: <root>/scripts/child-mouse-listeners-baseline.txt)
#
# Exit status (check mode): 0 no violation, 1 a new class / stale entry.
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
                echo "check-child-mouse-listeners: --root requires an argument" >&2
                exit 1
            fi
            ROOT_OVERRIDE="$1"
            shift
            ;;
        -h | --help) sed -n '2,37p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *)
            echo "check-child-mouse-listeners: unknown argument '$1' (see --help)" >&2
            exit 1
            ;;
    esac
done

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
if [ -n "$ROOT_OVERRIDE" ]; then
    ROOT="$(cd "$ROOT_OVERRIDE" && pwd)"
elif ! ROOT="$(cd "$SCRIPT_DIR" && git rev-parse --show-toplevel)"; then
    echo "::error::check-child-mouse-listeners: 'git rev-parse --show-toplevel' failed -- pass --root explicitly" >&2
    exit 1
fi
BASELINE_FILE="${CHILD_MOUSE_LISTENERS_BASELINE:-$ROOT/scripts/child-mouse-listeners-baseline.txt}"

# Emits, tab-separated:  H path line class   (a handler that inspects another component)
#                        S class             (class registers itself)
#                        N name              (something registers the object called `name`)
# Braces are tracked to know which class each statement belongs to; `header` is the text since the
# last `{`, `}` or `;`.
SCAN_AWK='
# Drops comments and the contents of string/char literals.
function clean(l,   out, t, q) {
    out = ""
    while (l != "") {
        if (inComment) {
            if (!match(l, /\*\//)) return out
            l = substr(l, RSTART + 2); inComment = 0; continue
        }
        if (!match(l, /\/\/|\/\*|"|\047/)) return out l
        out = out substr(l, 1, RSTART - 1); t = substr(l, RSTART, RLENGTH); l = substr(l, RSTART + RLENGTH)
        if (t == "//") return out
        if (t == "/*") { inComment = 1; continue }
        if (t == "\047" && out ~ /[0-9]$/) continue # digit separator
        while (l != "") {
            q = substr(l, 1, 1)
            if (q == "\\") { l = substr(l, 3); continue }
            l = substr(l, 2)
            if (q == t) break
        }
        out = out t t
    }
    return out
}
function lastName(s) { sub(/::~?[A-Za-z0-9_]+[ ]*\($/, "", s); sub(/.*::/, "", s); return s }
function registrations(s,   a) {
    while (match(s, /add(Global)?MouseListener[ ]*\([ ]*/)) {
        s = substr(s, RSTART + RLENGTH)
        a = s; sub(/[ ]*[,;].*/, "", a)
        sub(/\)+$/, "", a); sub(/\.get\($/, "", a); sub(/^static_cast<[^>]*>\(/, "", a)
        if (a ~ /^\*?this$/) { if (cls[depth] != "") print "S\t" cls[depth] }
        else {
            sub(/^[&*]+/, "", a); sub(/.*(\.|->)/, "", a)
            if (a ~ /^[A-Za-z_][A-Za-z0-9_]*$/) print "N\t" a
        }
    }
}
function open(   h, name) {
    h = header; sub(/[ ]+$/, "", h)
    depth++
    cls[depth] = cls[depth - 1]; handler[depth] = handler[depth - 1]; nsScope[depth] = 0
    if (h ~ /(^|[^A-Za-z0-9_])namespace([ ]+[A-Za-z0-9_:]+)?$/ || h ~ /extern[ ]*""$/) {
        cls[depth] = ""; nsScope[depth] = 1; outer = ""
    } else if (h !~ /(^|[^A-Za-z0-9_])enum[ ]/ &&
               match(h, /(^|[^A-Za-z0-9_])(class|struct)[ ]+([A-Za-z0-9_]+::)*[A-Za-z0-9_]+([ ]+final)?[ ]*(:([^:].*)?)?$/)) {
        name = substr(h, RSTART, RLENGTH)
        sub(/.*(class|struct)[ ]+/, "", name)
        # Cut the base list: the first colon that is not part of a `::`.
        gsub(/::/, "@", name); sub(/[ ]*:.*/, "", name); sub(/[ ]+final$/, "", name); sub(/.*@/, "", name)
        cls[depth] = name
    } else {
        if (nsScope[depth - 1]) {
            if (match(h, /[A-Za-z0-9_]+::~?[A-Za-z0-9_]+[ ]*\(/)) outer = lastName(substr(h, RSTART, RLENGTH))
            cls[depth] = outer
        }
        if (h ~ /(^|[^A-Za-z0-9_])mouse(Down|Up|Drag)[ ]*\(.*MouseEvent/) handler[depth] = 1
    }
}
function inspect(s,   before, after) {
    while (match(s, /(\.|->)(eventComponent|originalComponent)/)) {
        before = substr(s, 1, RSTART - 1); after = substr(s, RSTART + RLENGTH); s = after
        if (after ~ /^[A-Za-z0-9_]/) continue
        if (after ~ /^[ ]*(==|!=)[ ]*(this|nullptr)([^A-Za-z0-9_]|$)/) continue
        if (before ~ /this[ ]*(==|!=)[ ]*[A-Za-z0-9_]+$/) continue
        if (before ~ /(getLocalPoint|getLocalArea|localPointToGlobal)[ ]*\([ ]*[A-Za-z0-9_]+$/) continue
        if (cls[depth] != "") print "H\t" path "\t" FNR "\t" cls[depth]
    }
}
FNR == 1 {
    path = FILENAME; depth = 0; cls[0] = ""; handler[0] = 0; nsScope[0] = 1; outer = ""; header = ""; inComment = 0
}
/^[ \t]*#/ { next }
{
    l = clean($0); gsub(/\t/, " ", l)
    while (l != "") {
        if (!match(l, /[{};]/)) { piece = l; t = ""; l = "" }
        else { piece = substr(l, 1, RSTART - 1); t = substr(l, RSTART, 1); l = substr(l, RSTART + 1) }
        if (handler[depth]) inspect(piece)
        header = header " " piece
        if (t == "") continue
        gsub(/[ ]+/, " ", header)
        registrations(header ";")
        if (t == "{") open()
        else if (t == "}" && depth > 0) depth--
        header = ""
    }
}
'

source_files() {
    if [ -e "$ROOT/.git" ]; then
        (cd "$ROOT" && git ls-files 'Source/*.cpp' 'Source/*.h' 'Source/*.hpp' 'Source/*.mm')
    elif [ -d "$ROOT/Source" ]; then
        (cd "$ROOT" && find Source -type f \( -name '*.cpp' -o -name '*.h' -o -name '*.hpp' -o -name '*.mm' \) | LC_ALL=C sort)
    fi
}

# Writes "path<TAB>line<TAB>class" (one per path+class, its first site) for every unregistered class.
flagged_sites() {
    local scan="$workdir/scan.tsv" names classes
    source_files >"$workdir/files"
    [ -s "$workdir/files" ] || return 0
    # Only a file with one of these words can hold a handler or a registration (grep exits 1 on no match).
    (cd "$ROOT" && tr '\n' '\0' <"$workdir/files" |
        LC_ALL=C xargs -0 grep -lE 'eventComponent|originalComponent|MouseListener') >"$workdir/scanned"
    : >"$scan"
    if [ -s "$workdir/scanned" ]; then
        (cd "$ROOT" && tr '\n' '\0' <"$workdir/scanned" | LC_ALL=C xargs -0 awk "$SCAN_AWK") >"$scan" || return 1
    fi
    names="$(awk -F '\t' '$1 == "N" { print $2 }' "$scan" | sort -u | paste -s -d '|' -)"
    classes="$(awk -F '\t' '$1 == "H" { print $4 }' "$scan" | sort -u | paste -s -d '|' -)"
    : >"$workdir/decls"
    if [ -n "$names" ] && [ -n "$classes" ]; then
        # A registered object whose declaration names one of the classes: `Class name`, `Class* name`,
        # `unique_ptr<Class> name`, `name = new Class`, `name = make_unique<Class>`.
        # Only lines naming a registered object can declare one; index() is far cheaper here than a grep
        # with a two-sided alternation.
        (cd "$ROOT" && tr '\n' '\0' <"$workdir/files" | LC_ALL=C xargs -0 awk -v names="$names" \
            'BEGIN { n = split(names, name, "|") } { for (i = 1; i <= n; i++) if (index($0, name[i])) { print; next } }') \
            >"$workdir/decls"
    fi
    awk -F '\t' -v names="$names" -v decls="$workdir/decls" -v q="[^A-Za-z0-9_]" '
        BEGIN {
            n = split(names, name, "|")
            while ((getline line < decls) > 0) { sub(/\/\/.*/, "", line); text[++nd] = " " line " " }
        }
        function declared(c,   i, d) {
            for (d = 1; d <= nd; d++) {
                if (!index(text[d], c)) continue
                for (i = 1; i <= n; i++) {
                    if (!index(text[d], name[i])) continue
                    if (text[d] ~ (q c "[&*>]*[ ]+[&*]*" name[i] q)) return 1
                    if (text[d] ~ (q name[i] "[ ]*=[ ]*(new[ ]+|std::make_unique<)([A-Za-z0-9_]+::)*" c q)) return 1
                }
            }
            return 0
        }
        $1 == "S" { self[$2] = 1 }
        $1 == "H" && !(($2, $4) in first) { first[$2, $4] = 1; path[++nh] = $2; line_[nh] = $3; cls[nh] = $4 }
        END {
            for (h = 1; h <= nh; h++)
                if (!(cls[h] in self) && !declared(cls[h])) printf "%s\t%d\t%s\n", path[h], line_[h], cls[h]
        }' "$scan" | LC_ALL=C sort -t "$(printf '\t')" -k1,1 -k2,2n
}

# "path<TAB>class" for each baseline entry (reason dropped); a malformed line becomes "BAD<TAB>line".
baseline_keys() {
    [ -f "$BASELINE_FILE" ] || return 0
    awk '/^#/ || /^[ \t]*$/ { next }
        {
            n = split($0, f, / \| /)
            if (n < 3 || f[3] == "") { printf "BAD\t%s\n", $0; next }
            printf "%s\t%s\n", f[1], f[2]
        }' "$BASELINE_FILE"
}

FIX_HINT="call addMouseListener(this, false) on each child the handler reads (docs/development/testing.md, \"Child mouse listeners\")"

scan_or_die() {
    flagged_sites >"$workdir/flagged.tsv" || { echo "::error::check-child-mouse-listeners: the scan failed" >&2; exit 1; }
    if [ ! -s "$workdir/files" ]; then
        echo "::error::check-child-mouse-listeners: 0 files scanned -- ROOT is almost certainly wrong" >&2
        exit 1
    fi
}

run_check() {
    scan_or_die
    baseline_keys >"$workdir/baseline.tsv"
    awk -F '\t' -v hint="$FIX_HINT" -v bfile="$workdir/baseline.tsv" '
        FILENAME == bfile {
            if ($1 == "BAD") { printf "::error::malformed baseline line (want \"<path> | <class> | <reason>\"): %s\n", $2; errors++; next }
            allowed[$1 SUBSEP $2] = 1; next
        }
        {
            key = $1 SUBSEP $3; seen[key] = 1; total++
            if (key in allowed) baselined++
            else {
                printf "::error file=%s,line=%s::%s:%s: %s reads the event component of a child but is never added as a mouse listener -- %s\n", $1, $2, $1, $2, $3, hint; errors++
            }
        }
        END {
            for (key in allowed) if (!(key in seen)) {
                split(key, kp, SUBSEP)
                printf "::error::stale baseline entry: %s | %s -- run --update\n", kp[1], kp[2]; errors++
            }
            printf "check-child-mouse-listeners: %d class(es) flagged, %d baselined\n", total + 0, baselined + 0
            exit (errors > 0 ? 1 : 0)
        }' "$workdir/baseline.tsv" "$workdir/flagged.tsv"
}

run_update() {
    scan_or_die
    [ -f "$BASELINE_FILE" ] || { echo "check-child-mouse-listeners --update: no baseline file at $BASELINE_FILE"; return 0; }
    awk -v flagged="$workdir/flagged.tsv" '
        BEGIN { while ((getline line < flagged) > 0) { split(line, f, "\t"); seen[f[1] SUBSEP f[3]] = 1 } }
        /^#/ || /^[ \t]*$/ { print; next }
        {
            split($0, f, / \| /)
            if ((f[1] SUBSEP f[2]) in seen) { print; next }
            print "dropped: " $0 > "/dev/stderr"
        }' "$BASELINE_FILE" >"$workdir/new.txt"
    if cmp -s "$workdir/new.txt" "$BASELINE_FILE"; then
        echo "check-child-mouse-listeners --update: baseline unchanged."
    else
        cp "$workdir/new.txt" "$BASELINE_FILE"
        echo "check-child-mouse-listeners --update: stale entries dropped."
    fi
}

workdir="$(mktemp -d "${TMPDIR:-/tmp}/check-child-mouse-listeners.XXXXXX")"
trap 'rm -rf "$workdir"' EXIT
case "$MODE" in
    check) run_check ;;
    update) run_update ;;
    list) scan_or_die; awk -F '\t' '{ printf "%s:%s: %s\n", $1, $2, $3 }' "$workdir/flagged.tsv" ;;
esac
