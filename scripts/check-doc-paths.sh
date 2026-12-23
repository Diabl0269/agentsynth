#!/usr/bin/env bash
#
# check-doc-paths.sh -- every `Tests/....cpp` and `scripts/....(sh|mjs|py)` path named in docs/**/*.md,
# CLAUDE.md files and the comments of Source/, Tests/ and Tools/ must exist in the repo. A test or
# script that is renamed or never written leaves a pointer that sends the next reader nowhere.
# (check-docs.sh covers the docs/*.md paths and markdown links; this covers the other two kinds.)
#
# A path that is meant to be missing (a script of the sibling suite repo, a file a test creates) is
# listed in scripts/doc-paths-allowlist.txt, one per line: `<path> | <reason>`. An entry that no
# longer matches any mention fails as stale.
#
# Usage:
#   bash scripts/check-doc-paths.sh [--root <dir>]
# Environment: DOC_PATHS_ALLOWLIST  allowlist path (default <root>/scripts/doc-paths-allowlist.txt)
# Exit status: 0 clean, 1 a missing path or a stale allowlist entry, 2 usage.

set -uo pipefail
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_OBJECT_DIRECTORY GIT_COMMON_DIR

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
case "${1:-}" in
    --root) root="$(cd "${2:?--root needs a directory}" && pwd)" ;;
    "") ;;
    *) echo "usage: check-doc-paths.sh [--root <dir>]" >&2; exit 2 ;;
esac
cd "$root" || exit 2
allowlist="${DOC_PATHS_ALLOWLIST:-$root/scripts/doc-paths-allowlist.txt}"

# A path preceded by a path character is the tail of a longer path (build/Tests/x.cpp): not ours.
pattern='(^|[^A-Za-z0-9_./-])((Tests/[A-Za-z0-9_./-]+\.cpp)|(scripts/[A-Za-z0-9_./-]+\.(sh|mjs|py)))'

known="$(git ls-files -co --exclude-standard)"
mentions="$(git grep -n -I -o -E "$pattern" -- 'docs/*.md' 'CLAUDE.md' '*/CLAUDE.md' 'Source' 'Tests' 'Tools' ':!scripts/doc-paths-allowlist.txt' 2>/dev/null || true)"

allowed=""
if [ -f "$allowlist" ]; then
    allowed="$(grep -vE '^\s*(#|$)' "$allowlist" | sed -E 's/ *\|.*$//')"
fi

bad=0
used=""
while IFS= read -r line; do
    [ -n "$line" ] || continue
    where="${line%%:*}"
    rest="${line#*:}"
    lineno="${rest%%:*}"
    match="${rest#*:}"
    path="$(printf '%s' "$match" | grep -oE '(Tests|scripts)/[A-Za-z0-9_./-]+$')"
    # A relative `Tests/...` inside Tests/ comments names a path from the repo root, as everywhere.
    if grep -qxF -- "$path" <<<"$known"; then continue; fi
    if grep -qxF -- "$path" <<<"$allowed"; then
        used="$used
$path"
        continue
    fi
    echo "check-doc-paths: $where:$lineno names $path, which does not exist" >&2
    bad=$((bad + 1))
done <<<"$mentions"

while IFS= read -r a; do
    [ -n "$a" ] || continue
    if ! grep -qxF -- "$a" <<<"$used"; then
        echo "check-doc-paths: allowlist entry $a matches no missing mention any more; remove it" >&2
        bad=$((bad + 1))
    fi
done <<<"$allowed"

if [ "$bad" -gt 0 ]; then
    echo "check-doc-paths: $bad problem(s). Point the mention at the real file, say \"no test yet\", or allowlist it with a reason." >&2
    exit 1
fi
echo "check-doc-paths: every named Tests/ and scripts/ path exists."
