#!/usr/bin/env bash
#
# check-tests-in-cmake.sh -- every Tests/**/*Tests.cpp must be named in a CMakeLists.txt or *.cmake file.
# A test file that no CMake list names is never built, so its tests never run and nobody notices
# (a green suite proves nothing about a file that is not in it). Matches on the file's basename.
#
# Usage:
#   bash scripts/check-tests-in-cmake.sh [--root <dir>]
# Exit status: 0 every test file is listed, 1 some are missing (listed on stderr), 2 usage.

set -uo pipefail
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_OBJECT_DIRECTORY GIT_COMMON_DIR

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
case "${1:-}" in
    --root) root="$(cd "${2:?--root needs a directory}" && pwd)" ;;
    "") ;;
    *) echo "usage: check-tests-in-cmake.sh [--root <dir>]" >&2; exit 2 ;;
esac
cd "$root" || exit 2

files="$(git ls-files -co --exclude-standard)"
cmake_text="$(printf '%s\n' "$files" | grep -E '(^|/)CMakeLists\.txt$|\.cmake$' | while IFS= read -r f; do cat "$f"; done)"

missing=0
while IFS= read -r t; do
    [ -f "$t" ] || continue
    base="$(basename "$t")"
    if ! grep -qF -- "$base" <<<"$cmake_text"; then
        echo "check-tests-in-cmake: $t is named in no CMakeLists.txt or .cmake file, so it is never built" >&2
        missing=$((missing + 1))
    fi
done < <(printf '%s\n' "$files" | grep -E '^Tests/.*Tests\.cpp$')

if [ "$missing" -gt 0 ]; then
    echo "check-tests-in-cmake: $missing test file(s) not built. Add each to Tests/CMakeLists.txt (or delete it)." >&2
    exit 1
fi
echo "check-tests-in-cmake: every Tests/**/*Tests.cpp is in a CMake list."
