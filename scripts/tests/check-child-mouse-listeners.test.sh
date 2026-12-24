#!/usr/bin/env bash
#
# Unit tests for scripts/check-child-mouse-listeners.sh.
#
# The guard flags a Source/ class whose mouse handler reads another component while nothing adds that class
# as a mouse listener. If the scanner misses that shape, flags a registered class, or the ratchet does not
# ratchet, the rule is decorative. No compiler, no network, a few seconds.
#
# Usage: bash scripts/tests/check-child-mouse-listeners.test.sh

set -uo pipefail

unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_OBJECT_DIRECTORY GIT_COMMON_DIR

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
CHECK="$SCRIPT_DIR/scripts/check-child-mouse-listeners.sh"

TMPROOT="$(mktemp -d "${TMPDIR:-/tmp}/check-child-mouse-listeners.XXXXXX")"
trap 'rm -rf "$TMPROOT"' EXIT
REPO="$TMPROOT/repo"
BASELINE="$TMPROOT/baseline.txt"
export CHILD_MOUSE_LISTENERS_BASELINE="$BASELINE"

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
    (cd "$REPO" && git add -A && git -c user.email=t@t -c user.name=t commit -qm fixture >/dev/null)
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

# The handler most cases start from: a right click read off a child button.
write_handler() {
    write_file Source/UI/BarMenu.cpp <<'EOF'
void Bar::mouseDown(const juce::MouseEvent& e) {
    auto* button = dynamic_cast<GlyphButton*>(e.eventComponent);
    if (button != nullptr)
        showMenu(*button);
}
EOF
}

# --- the flagged shape ------------------------------------------------------------------------

reset_repo
write_handler
write_file Source/UI/Bar.cpp <<'EOF'
Bar::Bar() : glyph_{1}, other_(2) {
    addAndMakeVisible(playButton_);
    // playButton_.addMouseListener(this, false);
}
EOF
assert_fail "a class that never listens is flagged with file:line" "Source/UI/BarMenu.cpp:2:"

reset_repo
write_file Source/UI/Row.h <<'EOF'
class Row final : public juce::Component {
    void mouseUp(const juce::MouseEvent& e) override {
        if (e.originalComponent == &label_)
            rename();
    }
};
EOF
assert_fail "an inline handler comparing the component to a member is flagged" "Row reads"

reset_repo
write_handler
write_file Source/UI/Other.cpp <<'EOF'
Other::Other() {
    child_.addMouseListener(this, false);
}
EOF
assert_fail "another class listening to its own child does not count" "Bar reads"

# --- registered -------------------------------------------------------------------------------

reset_repo
write_handler
write_file Source/UI/Bar.cpp <<'EOF'
Bar::Bar() : glyph_{1}, other_(2) {
    for (auto* button : {&playButton_, &stopButton_})
        button->addMouseListener(this, false);
}
EOF
assert_pass "a registration in another unit of the class passes"

reset_repo
write_handler
write_file Source/UI/Host.cpp <<'EOF'
void Host::wire() {
    playButton_.addMouseListener(bar_.get(),
                                 false);
}
EOF
write_file Source/UI/Host.h <<'EOF'
class Host {
    std::unique_ptr<synth::ui::Bar> bar_;
};
EOF
assert_pass "a registration of the instance by another class passes"

reset_repo
write_handler
write_file Source/UI/Bar.cpp <<'EOF'
Bar::Bar() {
    juce::Desktop::getInstance().addGlobalMouseListener(this);
}
EOF
assert_pass "a global mouse listener passes"

# --- not an inspection ------------------------------------------------------------------------

reset_repo
write_file Source/UI/Plain.cpp <<'EOF'
void Plain::mouseDrag(const juce::MouseEvent& e) {
    if (e.eventComponent != this || e.originalComponent == nullptr)
        return;
    drag(getLocalPoint(e.eventComponent, e.position), "e.eventComponent");
}
void Plain::mouseMove(const juce::MouseEvent& e) {
    hover(e.eventComponent);
}
EOF
assert_pass "plain this, a null check, a conversion, a string and mouseMove are not flagged"

# --- the ratchet ------------------------------------------------------------------------------

reset_repo
write_handler
echo "Source/UI/BarMenu.cpp | Bar | listens through a helper" >"$BASELINE"
assert_pass "a baselined class passes"

cat >"$BASELINE" <<'EOF'
Source/UI/BarMenu.cpp | Bar | listens through a helper
Source/UI/Gone.cpp | Gone | was deleted
EOF
assert_fail "a baseline entry that matches nothing is stale and fails" "stale baseline entry"

bash "$CHECK" --root "$REPO" --update >/dev/null 2>&1
if grep -q "Gone" "$BASELINE" || ! grep -q "BarMenu.cpp" "$BASELINE"; then
    record 1 "--update drops the stale entry and keeps the live one"
else
    record 0 "--update drops the stale entry and keeps the live one"
fi

: >"$BASELINE"
bash "$CHECK" --root "$REPO" --update >/dev/null 2>&1
if [ -s "$BASELINE" ]; then
    record 1 "--update never adds an entry"
else
    record 0 "--update never adds an entry"
fi

echo "Source/UI/BarMenu.cpp | Bar" >"$BASELINE"
assert_fail "a baseline line without a reason is malformed" "malformed baseline line"

# --- a tree that is not a git checkout (an extracted old commit) -------------------------------

rm -f "$BASELINE"
rm -rf "$REPO/.git"
if output="$(run_check 2>&1)" || ! grep -qF "Bar reads" <<<"$output"; then
    record 1 "--root on a plain directory scans it"
    echo "$output"
else
    record 0 "--root on a plain directory scans it"
fi

echo ""
echo "check-child-mouse-listeners.test.sh: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
