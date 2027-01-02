#!/usr/bin/env bash
#
# check-portable-env.sh -- setenv(), unsetenv() and putenv() are POSIX-only. A direct call compiles on macOS and Linux
# and fails the Windows build, which only remote CI runs, close to an hour in. Tests use synth::test::setEnv(),
# clearEnv() or ScopedEnv from Tests/TestEnv.h, the one file that may call them.
#
# Flags every other git-tracked C/C++/ObjC file under Source/ and Tests/ with such a call outside a // comment. No
# baseline: there is no reason for a second copy.
#
# Usage:
#   bash scripts/check-portable-env.sh               # check the tree
#   bash scripts/check-portable-env.sh --root <dir>  # check a different repo root (tests)
#
# Exit status: 0 no violation, 1 a violation or a bad argument.

set -uo pipefail

# A git hook exports GIT_DIR and friends; strip them so git does normal discovery.
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_OBJECT_DIRECTORY GIT_COMMON_DIR

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
case "${1:-}" in
    "") ;;
    --root)
        if [ $# -ne 2 ] || ! ROOT="$(cd "$2" && pwd)"; then
            echo "check-portable-env: --root needs a directory" >&2
            exit 1
        fi
        ;;
    -h | --help) sed -n '3,15p' "${BASH_SOURCE[0]}"; exit 0 ;;
    *) echo "check-portable-env: unknown argument '$1' (see --help)" >&2; exit 1 ;;
esac

# git grep: 0 found, 1 none, anything else is a real error, which must not read as "clean".
found="$(git -C "$ROOT" grep -nE '(^|[^A-Za-z0-9_])(setenv|unsetenv|putenv)[ ]*\(' -- \
    'Source/*.h' 'Source/*.cpp' 'Source/*.mm' 'Tests/*.h' 'Tests/*.cpp' 'Tests/*.mm' ':!Tests/TestEnv.h')"
status=$?
if [ "$status" -gt 1 ]; then
    echo "::error::check-portable-env: git grep failed in $ROOT" >&2
    exit 1
fi
found="$(printf '%s' "$found" | grep -vE '^[^:]+:[0-9]+:[^"]*//.*(setenv|unsetenv|putenv)' || true)"
if [ -n "$found" ]; then
    printf '%s\n' "$found"
    echo "::error::check-portable-env: MSVC has no setenv()/unsetenv(). Use synth::test::setEnv(), clearEnv() or ScopedEnv from Tests/TestEnv.h." >&2
    exit 1
fi
echo "check-portable-env: OK"
