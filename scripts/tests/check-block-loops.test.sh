#!/usr/bin/env bash
#
# Unit tests for scripts/check-block-loops.sh.
#
# The guard flags a Tests/ for-loop that steps a signal in whole blocks and uses the block size as a count
# without clamping it. If the scanner misses a shape, flags a clamped loop, or the ratchet does not ratchet,
# the rule is decorative. No compiler, no network, a few seconds.
#
# Usage: bash scripts/tests/check-block-loops.test.sh

set -uo pipefail

unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_OBJECT_DIRECTORY GIT_COMMON_DIR

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
CHECK="$SCRIPT_DIR/scripts/check-block-loops.sh"

TMPROOT="$(mktemp -d "${TMPDIR:-/tmp}/check-block-loops.XXXXXX")"
trap 'rm -rf "$TMPROOT"' EXIT
REPO="$TMPROOT/repo"
BASELINE="$TMPROOT/baseline.txt"
export BLOCK_LOOPS_BASELINE="$BASELINE"

pass=0
fail=0

reset_repo() {
    rm -rf "$REPO"
    mkdir -p "$REPO"
    (cd "$REPO" && git init -q && git -c user.email=t@t -c user.name=t commit -qm init --allow-empty)
    rm -f "$BASELINE"
}

# write_file <relative-path> -- writes stdin verbatim.
write_file() {
    local path="$REPO/$1"
    mkdir -p "$(dirname "$path")"
    cat >"$path"
}

commit_all() {
    (cd "$REPO" && git add -A && git -c user.email=t@t -c user.name=t commit -qm fixture)
}

record() {
    if [ "$1" -eq 0 ]; then
        echo "PASS: $2"
        pass=$((pass + 1))
    else
        echo "FAIL: $2"
        fail=$((fail + 1))
    fi
}

run_check() { bash "$CHECK" --root "$REPO"; }

assert_pass() {
    local desc="$1" output
    commit_all
    if output="$(run_check 2>&1)"; then
        record 0 "$desc"
    else
        record 1 "$desc (expected exit 0, got failure)"
        echo "$output"
    fi
}

assert_fail() {
    local desc="$1" expect="$2" output
    commit_all
    if output="$(run_check 2>&1)"; then
        record 1 "$desc (expected non-zero exit, got success)"
        echo "$output"
    elif grep -qF -- "$expect" <<<"$output"; then
        record 0 "$desc"
    else
        record 1 "$desc (exited non-zero but output didn't mention '$expect')"
        echo "$output"
    fi
}

# --- the flagged shape ------------------------------------------------------------------------

reset_repo
write_file Tests/ATests.cpp <<'EOF'
TEST(A, B) {
    std::vector<float> in(96000);
    for (size_t start = 0; start < in.size(); start += kBlock) {
        std::copy_n(in.data() + start, kBlock, out.data());
    }
}
EOF
assert_fail "an unclamped block loop that copies kBlock samples is flagged with file:line" "Tests/ATests.cpp:3:"

reset_repo
write_file Tests/ATests.cpp <<'EOF'
TEST(A, B) {
    for (int start = 0; start < total; start += kBlock)
        process(data + start, kBlock);
}
EOF
assert_fail "a loop without braces is flagged" "Tests/ATests.cpp:2:"

reset_repo
write_file Tests/ATests.cpp <<'EOF'
TEST(A, B) {
    for (size_t start = 0; start < in.size(); start += kBlock) {
        const auto n = std::min<size_t>(kBlock, in.size() - start);
        std::copy_n(in.data() + start, n, out.data());
    }
}
EOF
assert_pass "a loop that clamps with std::min is not flagged"

reset_repo
write_file Tests/ATests.cpp <<'EOF'
TEST(A, B) {
    for (int start = 0; start < total; start += kBlock) {
        const int n = juce::jmin(kBlock, total - start);
        process(data + start, n);
    }
}
EOF
assert_pass "a loop that clamps with jmin is not flagged"

reset_repo
write_file Tests/ATests.cpp <<'EOF'
TEST(A, B) {
    for (int pos = 0; pos + kBlock <= total; pos += kBlock) {
        process(data + pos, kBlock);
    }
}
EOF
assert_pass "a condition that stops a whole block short is not flagged"

reset_repo
write_file Tests/ATests.cpp <<'EOF'
TEST(A, B) {
    for (int i = 0; i < n; i += kStep) {
        process(data + i, kStep);
    }
    for (int start = 0; start < total; start += kBlock) {
        ++blocks; // kBlock is not used as a count here
    }
}
EOF
assert_pass "a loop whose step is not a block, or whose body never uses the block size, is not flagged"

reset_repo
write_file Tests/Quiet.cpp <<'EOF'
void quiet() {}
EOF
write_file Source/Real.cpp <<'EOF'
void f() {
    for (int start = 0; start < total; start += kBlock) { copy(start, kBlock); }
}
EOF
assert_pass "files outside Tests/ are not scanned"

# --- the ratchet -----------------------------------------------------------------------------

reset_repo
write_file Tests/ATests.cpp <<'EOF'
TEST(A, B) {
    for (int start = 0; start < total; start += kBlock) {
        process(data + start, kBlock);
    }
}
EOF
cat >"$BASELINE" <<'EOF'
Tests/ATests.cpp | for (int start = 0; start < total; start += kBlock) { | total is 8 whole blocks
EOF
assert_pass "a baselined site passes"

cat >"$BASELINE" <<'EOF'
Tests/ATests.cpp | for (int start = 0; start < total; start += kBlock) { | total is 8 whole blocks
Tests/Gone.cpp | for (int start = 0; start < n; start += kBlock) { | was clamped since
EOF
assert_fail "a baseline entry that matches nothing is stale and fails" "stale baseline entry"

bash "$CHECK" --root "$REPO" --update >/dev/null 2>&1
if grep -q "Gone.cpp" "$BASELINE" || ! grep -q "ATests.cpp" "$BASELINE"; then
    record 1 "--update drops the stale entry and keeps the live one"
else
    record 0 "--update drops the stale entry and keeps the live one"
fi

write_file Tests/BTests.cpp <<'EOF'
TEST(B, C) {
    for (int start = 0; start < total; start += kBlock) {
        process(data + start, kBlock);
    }
}
EOF
assert_fail "a new site not in the baseline fails" "Tests/BTests.cpp:2:"
bash "$CHECK" --root "$REPO" --update >/dev/null 2>&1
if grep -q "BTests.cpp" "$BASELINE"; then
    record 1 "--update never adds an entry"
else
    record 0 "--update never adds an entry"
fi

reset_repo
write_file Tests/ATests.cpp <<'EOF'
// for (int start = 0; start < total; start += kBlock) { process(data + start, kBlock); }
TEST(A, B) {
    const char* s = "for (int a = 0; a < n; a += kBlock) { kBlock }";
}
EOF
assert_pass "comments and string literals are not scanned"

echo ""
echo "check-block-loops.test.sh: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
