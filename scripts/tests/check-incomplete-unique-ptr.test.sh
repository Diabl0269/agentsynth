#!/usr/bin/env bash
#
# Unit tests for scripts/check-incomplete-unique-ptr.sh: flags the FRO2453 shape, passes the safe ones.
# Usage: bash scripts/tests/check-incomplete-unique-ptr.test.sh

set -uo pipefail
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_OBJECT_DIRECTORY GIT_COMMON_DIR
CHECK="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)/scripts/check-incomplete-unique-ptr.sh"
TMPROOT="$(mktemp -d "${TMPDIR:-/tmp}/check-incomplete-unique-ptr.XXXXXX")"
trap 'rm -rf "$TMPROOT"' EXIT
pass=0
fail=0

# expect <name> <0|1> <header body>: runs the guard on a throwaway repo holding Source/A.h.
expect() {
    local repo="$TMPROOT/$1"
    mkdir -p "$repo/Source" && printf '%s\n' "$3" > "$repo/Source/A.h"
    (cd "$repo" && git init -q && git add -A)
    bash "$CHECK" "$repo" > "$repo/out.txt" 2>&1
    local got=$?
    if [ "$got" -eq "$2" ]; then pass=$((pass + 1)); else fail=$((fail + 1)); echo "FAIL $1 (exit $got, wanted $2)"; cat "$repo/out.txt"; fi
}

expect forward-declared-brace-call 1 $'struct Owner {\n    struct Parts;\n    std::unique_ptr<Parts> p_{makeParts()};\n};'
expect forward-declared-multiline 1 $'struct Owner {\n    struct Parts;\n    std::unique_ptr<Parts> p_ = makeParts(*this);\n};'
expect defined-in-header 0 $'struct Owner {\n    struct Parts { int x; };\n    std::unique_ptr<Parts> p_ = std::make_unique<Parts>();\n};'
expect null-initialiser 0 $'struct Owner {\n    struct Parts;\n    std::unique_ptr<Parts> p_ = nullptr;\n    std::unique_ptr<Parts> q_;\n};'
expect custom-deleter 0 $'struct Owner {\n    struct H;\n    std::unique_ptr<H, D> p_ = make();\n};'

echo "check-incomplete-unique-ptr tests: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
