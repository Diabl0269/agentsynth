#!/usr/bin/env bash
#
# Unit tests for scripts/check-portable-env.sh: a POSIX-only environment call fails, and the shared header, a comment
# and the portable helpers pass.
#
# Usage: bash scripts/tests/check-portable-env.test.sh

set -uo pipefail

unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_OBJECT_DIRECTORY GIT_COMMON_DIR

CHECK="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/check-portable-env.sh"
TMPROOT="$(mktemp -d "${TMPDIR:-/tmp}/check-portable-env.XXXXXX")"
trap 'rm -rf "$TMPROOT"' EXIT

pass=0
fail=0

# expect <exit status> <description> <file> <its one line>
expect() {
    local repo="$TMPROOT/repo" got=0
    rm -rf "$repo"
    mkdir -p "$repo/$(dirname "$3")"
    printf '%s\n' "$4" >"$repo/$3"
    (cd "$repo" && git init -q && git add -A)
    bash "$CHECK" --root "$repo" >/dev/null 2>&1 || got=$?
    if [ "$got" -eq "$1" ]; then
        echo "PASS: $2"
        pass=$((pass + 1))
    else
        echo "FAIL: $2 (exit $got, wanted $1)"
        fail=$((fail + 1))
    fi
}

expect 1 "setenv in a test" Tests/UI/ATests.cpp '    setenv(kName, "1", 1);'
expect 1 "setenv with a comment after it" Tests/UI/ATests.cpp '    setenv(kName, "1", 1); // silent'
expect 1 "a constructor that calls it" Tests/ATests.cpp '    Launch() { setenv(kName, "1", 1); }'
expect 1 "unsetenv in a header" Tests/ARig.h '    ~Launch() { unsetenv(kName); }'
expect 1 "::setenv in the app" Source/App/A.cpp '::setenv("A", "1", 1);'
expect 1 "putenv" Source/App/A.mm 'putenv(text);'
expect 0 "the shared header" Tests/TestEnv.h 'inline void setEnv(const char* n, const char* v) { setenv(n, v, 1); }'
expect 0 "a comment" Tests/ATests.cpp '// setenv() is POSIX-only'
expect 0 "the portable helpers" Tests/ATests.cpp 'setEnv("A", "1"); clearEnv("A"); _putenv_s("A", "");'

if bash "$CHECK" --root "$TMPROOT/missing" >/dev/null 2>&1; then
    echo "FAIL: a missing root passes"
    fail=$((fail + 1))
else
    echo "PASS: a missing root fails"
    pass=$((pass + 1))
fi

echo "check-portable-env.test.sh: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
