#!/bin/bash
#
# ci-local.sh — reproduce, on this machine, everything .github/workflows/ci.yml's `Lint` job
# and the current platform's build-and-test job check, so a formatting slip or a missing
# CMakeLists.txt entry is caught before `git push` instead of ten minutes later in CI.
#
# WHY THIS EXISTS: CI has repeatedly caught things a local build didn't -- a new source file
# missing from a CMakeLists.txt (compiles locally against a stale target, fails to link in a
# clean CI checkout), clang-format drift, and platform-specific build failures. This script is
# the single source of truth for "what CI will check, run locally"; scripts/pre-push-release-test.sh
# is gone -- scripts/install-hooks.sh now wires this script into the pre-push hook directly. When
# ci.yml's Lint job or a build-and-test job's flags change, update THIS script (and re-read
# ci.yml -- don't guess), not the hook.
#
# WHAT IT CHECKS (mirrors ci.yml -- see docs/development/local-ci.md for the mapping):
#   1. clang-format --dry-run --Werror over Source/ Tests/ Tools/, exactly like the Lint job's
#      "Check Formatting" step. CHECK-ONLY, never -i: a violation fails loudly here rather than
#      being silently rewritten.
#   2. scripts/utf8-literal-check.sh against the real tree -- the Lint job's "Check for
#      un-decoded UTF-8 escapes" step, run directly (not just its unit test).
#   3. scripts/check-file-sizes.sh against the real tree -- the Lint job's "Check file sizes"
#      step: hard 1000-line cap + strict ratchet baseline, run directly (not just its unit test).
#   3b. scripts/ci-cache-budget.sh against the real workflows -- the Lint job's "Check CI cache
#      budget" step (FRO341): sums one cache generation's worth of every ccache max_size plus a
#      deps allowance and fails over an 8 GiB budget, run directly (not just its unit test).
#   4. scripts/check-function-sizes.sh against the real tree -- the Lint job's "Check function
#      sizes" step: hard 200-line-per-function cap + strict ratchet baseline, run directly (not
#      just its unit test).
#   5. scripts/check-header-comments.sh against the real tree -- the Lint job's "Check header
#      comment placement" step: comment-PLACEMENT threshold (comments outnumber code, floor 60,
#      has a sibling .cpp) + strict ratchet baseline, run directly (not just its unit test).
#   5b. scripts/check-comment-provenance.sh against the real tree -- the Lint job's "Check comment
#      provenance" step: per-file count of comment lines carrying a ticket id or date + strict
#      ratchet baseline, run directly (not just its unit test).
#   5c. scripts/check-fixed-waits.sh against the real tree -- the Lint job's "Check fixed-time
#      waits" step: tests that pump the message loop for a fixed time and then assert, plus a
#      strict ratchet baseline, run directly (not just its unit test).
#   5c2. scripts/check-block-loops.sh against the real tree -- the Lint job's "Check block loops" step: DSP
#      tests that step a signal in whole blocks without clamping the last one, plus a shrink-only baseline.
#   5c3. scripts/check-child-mouse-listeners.sh against the real tree -- the Lint job's "Check child mouse
#      listeners" step: a mouse handler that reads a child's event in a class never added as its listener.
#   5d. scripts/check-header-reach.sh against the real tree -- the Lint job's "Check header reach"
#      step: how many .cpp files reach each header, capped per header + strict ratchet baseline,
#      run directly (not just its unit test).
#   5e. The ratchet guards (file sizes, function sizes, header comments, header reach) again on a trial
#      merge of HEAD with origin/main (scripts/lib/trial-merge.sh): CI tests the merge, and main grows.
#   6. scripts/check-docs.sh against the real tree -- docs link/anchor/naming integrity: markdown
#      link targets, docs/... path mentions, section (§) references, and the docs/ filename
#      convention, run directly (not just its unit test). See that script's own doc comment.
#   7. Every scripts/tests/*.test.sh -- ci-cache-check, ci-install-linux-deps,
#      check-nonascii-literals, check-ui-caps, ai-eval-ratchet, utf8-literal-check, check-file-sizes,
#      check-function-sizes, check-header-comments, check-comment-provenance, check-fixed-waits, check-header-reach, check-docs as of this writing, globbed so a
#      newly added one is picked up automatically. check-nonascii-literals.test.sh's own last case
#      scans the real Source/ tree, so this also covers the Lint job's ASCII-literal gate.
#   8. Configure (-DENABLE_TESTS=ON -DENABLE_AI_HARNESS=ON, Release) and build EVERY target the
#      macOS/Windows build-and-test jobs build with a plain
#      `cmake --build` -- Core, AppUI, AgentSynth, AgentSynthPlugin, Tests -- into
#      build-ci-local/. ccache and Ninja are picked up automatically when present (see the
#      top of CMakeLists.txt), so repeat runs are incremental.
#   8b. Configure-only into a scratch build-ci-local-ci-flags/ with CI's own flags (AGENTSYNTH_PCH,
#       explicit compiler launchers), so a configure break only CI's flags hit shows up before the push.
#   9. Dev-sign the built app bundle with scripts/dev-sign-app.sh (macOS only -- not a CI check,
#      but the point where a local build exists to sign; see that script's header for why).
#   10. Run the full suite as parallel GoogleTest shards (scripts/lib/test-shards.sh): each shard has
#       its own settings folder, temp folder and hard link of the binary, and holds one of the
#       machine-wide test slots while it runs, so several gates at once overlap rather than queue.
#
# Fair sharing: only one gate runs per build folder (a second one exits at once, naming the holder), and
# a heavy compile step (over CI_LOCAL_SLOT_MIN_EDGES build steps left, default 60) holds one of the machine-wide
# build slots, cores / jobs of them (CI_LOCAL_BUILD_SLOTS overrides), so six sessions queue their builds instead of thrashing the machine (scripts/lib/build-slots.sh).
#
# Speed: lint checks run in parallel; builds use half the cores (CI_LOCAL_JOBS). Nothing that has not
# changed runs twice (docs/development/local-ci.md, "What a gate skips"): the guards remember per-file
# results by content (scripts/lib/guard-cache.sh), step 7 reruns a script test only when it, a file it
# names or what those name changed since it last passed (scripts/lib/test-deps.py; the ones that scan
# the real tree always run), and a whole gate that already passed on this exact tree returns at once.
# Every step prints its time and the run ends with a table.
#
# --fast is the iteration mode, not a replacement for CI: clang-format on changed files only, the
# quick guards (parallel, a few seconds; the slow ones -- docs, doc paths, tests in CMake, incomplete unique_ptr,
# unity clashes -- are left to the full gate), no trial merge and only the tree-scanning script tests, the Tests target only, and
# only the test suites the change can reach
# (scripts/lib/changed-tests.py).
#
# NOT reproduced here (deliberately -- see docs/development/local-ci.md): the Ubuntu coverage gate
# (a separate opt-in, `bash scripts/coverage.sh`), the label-gated ASAN job, and actual
# cross-platform compilation -- this only exercises the toolchain installed on THIS machine.
#
# Usage:
#   bash scripts/ci-local.sh [--fast] [--priority] [--open] [--skip-tests] [-h|--help]
#
#   --fast        Check only what the change reaches, against origin/main; runs the quick guards but skips
#                 the slow guards (SLOW_GUARDS below), the trial merge and the fixture-based script tests
#                 (the tree-scanning ones run; the full gate and CI run the rest).
#   --priority    Let the compile step also take the one reserved build slot beyond the normal
#                 slots, so an urgent run does not queue behind routine builds (same as
#                 CI_LOCAL_PRIORITY=1). At most one priority build holds it at a time.
#   --open        After every check passes, `open` the built app bundle (macOS only). Default
#                 off, since this also runs headless in the pre-push hook.
#   --skip-tests  Skip step 10 (the full Tests suite, often the slowest step). Everything else
#                 still runs, including the dev-sign step, so a rebuild still keeps the same
#                 TCC identity for a live/manual app run. Default off: the pre-push hook and CI
#                 both expect the full suite, so leave this off unless you're iterating locally
#                 and will run the suite before pushing.
#   -h, --help    Show this message and exit.

set -euo pipefail

# When this runs from a git hook (scripts/install-hooks.sh wires it into pre-push), git exports
# GIT_DIR and friends into the environment. Anything below that creates or inspects a git repo
# -- the scripts/tests/*.test.sh harnesses build throwaway repos -- would then act on THIS
# repository instead (FRO82: a hook-run harness staged 683 real files as deleted). Strip the
# inherited git env up front; every git call below does normal discovery from the cwd.
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_OBJECT_DIRECTORY GIT_COMMON_DIR

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"

# Run log: one JSON line per run in the git common dir, so every worktree appends to one file. Logging is
# best-effort: its errors are ignored and it never changes the gate's result or exit status.
ORIG_ARGS=("$@")
RUN_START="$(date +%s)"
STEP_NAME=""
STEP_START=0
STEP_TIMES=""
STEP_JSON=""
RUNS_LOG="$(git rev-parse --git-common-dir 2>/dev/null || echo .git)"
case "$RUNS_LOG" in /*) : ;; *) RUNS_LOG="$REPO_ROOT/$RUNS_LOG" ;; esac
RUNS_LOG="$RUNS_LOG/ci-local-runs.jsonl"

# json_escape <text> -- escapes backslashes and double quotes for a JSON string.
json_escape() {
    local bs='\' dq='"' s="$1"
    s="${s//$bs/$bs$bs}"
    s="${s//$dq/$bs$dq}"
    printf '%s' "$s"
}

end_step() {
    if [ -n "$STEP_NAME" ]; then
        local secs=$(($(date +%s) - STEP_START))
        STEP_TIMES="$STEP_TIMES$(printf '%6s s  %s' "$secs" "$STEP_NAME")"$'\n'
        STEP_JSON="$STEP_JSON${STEP_JSON:+,}\"$(json_escape "$STEP_NAME")\":$secs"
    fi
    STEP_NAME=""
}

# ci_local_log_run <exit status> -- appends this run's JSON line to RUNS_LOG.
ci_local_log_run() {
    local rc="$1" top branch sha flags="" a ok=false
    [ "$rc" -eq 0 ] && ok=true
    top="$(basename "$(git rev-parse --show-toplevel 2>/dev/null)")"
    branch="$(git branch --show-current 2>/dev/null)"
    sha="$(git rev-parse --short HEAD 2>/dev/null)"
    # ${arr[@]+...}: bash 3.2 (macOS /bin/bash) treats an empty array as unbound under `set -u`, and that
    # error would end the script with status 1 even though every check passed.
    for a in ${ORIG_ARGS[@]+"${ORIG_ARGS[@]}"}; do
        flags="$flags${flags:+,}\"$(json_escape "$a")\""
    done
    printf '{"at":"%s","name":"ci-local","worktree":"%s","branch":"%s","sha":"%s","ok":%s,"seconds":%s,"flags":[%s],"steps":{%s}}\n' \
        "$(date -u +%Y-%m-%dT%H:%M:%SZ)" "$(json_escape "$top")" "$(json_escape "$branch")" "$(json_escape "$sha")" \
        "$ok" "$(($(date +%s) - RUN_START))" "$flags" "$STEP_JSON" >>"$RUNS_LOG"
}

# EXIT trap: closes an open step, logs the run, then releases the build folder lock (see build_dir_lock).
ci_local_on_exit() {
    local rc=$?
    end_step 2>/dev/null || true
    ci_local_log_run "$rc" 2>/dev/null || true
    if [ -n "${BUILD_DIR_LOCK_HOLDER:-}" ]; then build_dir_unlock; fi
    exit "$rc"
}
trap ci_local_on_exit EXIT

BUILD_DIR="build-ci-local"
OPEN_APP=false
SKIP_TESTS=false
FAST=false

usage() {
    cat <<'EOF'
Usage: bash scripts/ci-local.sh [--fast] [--priority] [--open] [--skip-tests] [-h|--help]

Reproduces .github/workflows/ci.yml's Lint job plus this machine's platform
build-and-test job: clang-format check, the UTF-8/ASCII literal checks, the
file-size guard, the function-size guard, the header-comment-placement guard,
the comment-provenance guard, the docs integrity guard, every scripts/tests/*.test.sh, then a full
Release build of every CMake target CI builds (Core, AppUI, AgentSynth,
AgentSynthPlugin, Tests) with
ENABLE_TESTS=ON, followed by the full test suite. See the header comment in
this file, and docs/development/local-ci.md, for the
full mapping to what CI actually runs.

  --fast        Check only what the change reaches, against origin/main:
                formatting of changed files, the Tests target, and the test
                suites that include a changed file. Runs the quick guards; skips the slow guards
                (docs, doc paths, tests in CMake, incomplete unique_ptr, unity
                clashes), the trial merge and the fixture-based script tests (the
                tree-scanning ones run; the full gate and CI run the rest).
  --open        After every check passes, `open` the built app bundle
                (macOS only). Default off, since this also runs headless
                in the pre-push hook.
  --skip-tests  Skip the Tests suite (step 10), often the slowest step.
                The suite runs as shards limited by test slots shared by every
                worktree of this repository (see scripts/lib/test-shards.sh).
                Everything else still runs, including the dev-sign step,
                so a rebuild still keeps the same TCC identity for a
                live/manual app run. Default off -- the pre-push hook and
                CI both expect the full suite; only pass this for a quick
                local iteration loop, and run the suite before pushing.
  -h, --help    Show this message and exit.
EOF
}

for arg in "$@"; do
    case "$arg" in
        --open)
            OPEN_APP=true
            ;;
        --skip-tests)
            SKIP_TESTS=true
            ;;
        --fast)
            FAST=true
            ;;
        --priority)
            export CI_LOCAL_PRIORITY=1
            ;;
        -h | --help)
            usage
            exit 0
            ;;
        *)
            echo "ci-local: unknown argument '$arg' (see --help)" >&2
            usage >&2
            exit 1
            ;;
    esac
done

CORES="$( (command -v nproc >/dev/null 2>&1 && nproc) || sysctl -n hw.ncpu 2>/dev/null || /usr/sbin/sysctl -n hw.ncpu 2>/dev/null || echo 4)"

step() {
    end_step
    STEP_NAME="$1"
    STEP_START="$(date +%s)"
    printf '\n=== %s ===\n' "$1"
}

# content_key <git pathspec>... -- a hash of what those paths hold now, committed or not.
content_key() {
    { git ls-files -s -- "$@"; git diff HEAD -- "$@"; } | git hash-object --stdin
}

# Stamps remember "this exact content passed on this machine", across worktrees and gates.
STAMP_DIR="$(git rev-parse --git-common-dir 2>/dev/null || echo .git)"
case "$STAMP_DIR" in /*) : ;; *) STAMP_DIR="$REPO_ROOT/$STAMP_DIR" ;; esac
STAMP_DIR="$STAMP_DIR/agentsynth-gate-stamps"
mkdir -p "$STAMP_DIR"
find "$STAMP_DIR" -type f -mtime +14 -delete 2>/dev/null || true

# The pinned clang-format is a pip user install that agent shells often lack on PATH; find it before anything runs it.
# shellcheck source=scripts/lib/find-clang-format.sh
source "$REPO_ROOT/scripts/lib/find-clang-format.sh"
ensure_pinned_clang_format "$(cat "$REPO_ROOT/.clang-format-version" 2>/dev/null || true)"

# gate_key -- a hash of everything this gate's answer depends on: tracked content, uncommitted changes,
# untracked files, the flags, and (for --fast) the base it diffs against.
gate_key() {
    {
        git ls-files -s
        git diff HEAD
        git ls-files -o --exclude-standard | git hash-object --no-filters --stdin-paths | paste - <(git ls-files -o --exclude-standard)
        printf 'flags fast=%s skip-tests=%s\n' "$FAST" "$SKIP_TESTS"
        [ "$FAST" = true ] && git merge-base origin/main HEAD 2>/dev/null
        # `|| true`: a missing clang-format must reach step 1's install hint, not end the run silently (exit 127).
        clang-format --version 2>/dev/null || true
    } | git hash-object --stdin
}
GATE_STAMP="$STAMP_DIR/gate-$(gate_key)"
if [ -f "$GATE_STAMP" ] && [ "$OPEN_APP" = false ] && [ "${CI_LOCAL_FORCE:-0}" != 1 ]; then
    echo "ci-local: this exact tree already passed this gate ($(cat "$GATE_STAMP")); nothing to run. CI_LOCAL_FORCE=1 runs it anyway."
    APP_PATH="$( (find "$BUILD_DIR" -name "Agent Synth.app" -type d 2>/dev/null || true) | head -n 1)"
    [ -n "$APP_PATH" ] && echo "App bundle: $APP_PATH"
    exit 0
fi

# run_parallel <max> <label::command>... -- runs them together; a failure prints its log and fails the gate.
run_parallel() {
    local max="$1" dir item i=0 rc=0 running=0
    shift
    dir="$(mktemp -d "${TMPDIR:-/tmp}/ci-local.XXXXXX")"
    local pids=() labels=()
    for item in "$@"; do
        bash -c "${item#*::}" >"$dir/$i.log" 2>&1 &
        pids+=("$!")
        labels+=("${item%%::*}")
        i=$((i + 1))
        running=$((running + 1))
        if [ "$running" -ge "$max" ]; then
            # bash 3.2 has no `wait -n`; the oldest of a batch is a fine throttle for a handful of checks.
            # Judge each check on its own exit, not on rc: once one failed, rc stays 1 and every later pass would print FAILED.
            local oldest=$((i - running)) failed=0
            wait "${pids[$oldest]}" || failed=1
            if [ "$failed" -ne 0 ]; then
                rc=1
                echo "--- ${labels[$oldest]} FAILED ---"
                cat "$dir/$oldest.log"
            fi
            running=$((running - 1))
        fi
    done
    while [ "$running" -gt 0 ]; do
        local at=$((i - running)) one=0
        wait "${pids[$at]}" || one=1
        if [ "$one" -ne 0 ]; then
            rc=1
            echo "--- ${labels[$at]} FAILED ---"
            cat "$dir/$at.log"
        fi
        running=$((running - 1))
    done
    rm -rf "$dir"
    return "$rc"
}

fail() {
    printf '\nci-local: FAILED -- %s\n' "$1" >&2
    exit 1
}

# fast_skip <what> -- under --fast, says it skipped <what> and succeeds; otherwise fails, so `fast_skip x || run x` runs x.
fast_skip() {
    [ "$FAST" = true ] || return 1
    echo "ci-local: --fast skips $1; the full gate and CI run them."
}

# --- 1. clang-format (check-only, pinned version) -------------------------------------------
step "clang-format --dry-run --Werror (Source/ Tests/ Tools/)"

pinned="$(cat .clang-format-version 2>/dev/null || true)"
if ! command -v clang-format >/dev/null 2>&1; then
    fail "clang-format not found on PATH. Install the pinned version: pip install \"clang-format==$pinned\""
fi
have="$(clang-format --version | grep -oE '[0-9]+\.[0-9]+\.[0-9]+' | head -1)"
if [ -n "$pinned" ] && [ "$have" != "$pinned" ]; then
    echo "ci-local: WARNING clang-format $have differs from the pinned $pinned (CI uses $pinned)."
    echo "          Match it: pip install \"clang-format==$pinned\""
fi

if [ "$FAST" = true ]; then
    CHANGE_BASE="$(git merge-base origin/main HEAD 2>/dev/null || echo HEAD)"
    { git diff --name-only "$CHANGE_BASE" -- Source Tests Tools; git ls-files -o --exclude-standard -- Source Tests Tools; } |
        grep -E '\.(h|cpp)$' >"$REPO_ROOT/$BUILD_DIR.format-list" || true
else
    find Source Tests Tools -name "*.h" -o -name "*.cpp" >"$REPO_ROOT/$BUILD_DIR.format-list"
fi
format_ok=true
# A deleted file in the fast list is skipped by the `test -f` filter (an `if`, so a deleted LAST entry does not make
# the loop, and under pipefail the whole check, fail).
while IFS= read -r f; do if [ -f "$f" ]; then printf '%s\n' "$f"; fi; done <"$REPO_ROOT/$BUILD_DIR.format-list" |
    xargs -n 64 -P "$CORES" clang-format --dry-run --Werror || format_ok=false
rm -f "$REPO_ROOT/$BUILD_DIR.format-list"
if [ "$format_ok" = false ]; then
    fail "clang-format violations found (see above). Fix: find Source Tests Tools -name '*.h' -o -name '*.cpp' | xargs clang-format -i"
fi
echo "ci-local: formatting OK."

# --- 2-6. Guards against the real tree, together: they only read the tree -----------------------
step "Guards: UTF-8 literals, file sizes, cache budget, function sizes, header comments, comment provenance, fixed waits, header reach, incomplete unique_ptr, docs"
# Under --fast only the quick guards run (a few seconds together); SLOW_GUARDS (about 3 minutes of CPU) are left to the
# full gate and CI. One list: a guard named in SLOW_GUARDS is the only difference between the two modes.
SLOW_GUARDS=" check-docs check-doc-paths check-tests-in-cmake check-incomplete-unique-ptr check-unity-clashes "
guard_specs=()
for g in utf8-literal-check check-file-sizes check-unity-clashes ci-cache-budget check-function-sizes \
    check-header-comments check-comment-provenance check-fixed-waits check-block-loops check-child-mouse-listeners \
    check-header-reach check-incomplete-unique-ptr check-wording check-docs check-doc-paths check-tests-in-cmake \
    check-timer-gates check-portable-env; do
    if [ "$FAST" = true ] && [[ "$SLOW_GUARDS" == *" $g "* ]]; then continue; fi
    guard_specs+=("$g::bash scripts/$g.sh")
done
if [ "$FAST" = true ]; then
    echo "ci-local: --fast runs the quick guards and skips${SLOW_GUARDS% }; the full gate and CI run them."
fi
run_parallel "$CORES" ${guard_specs[@]+"${guard_specs[@]}"} || fail "a guard failed (see above)."

# --- 2b. The ratchets on the branch merged into origin/main, which is what CI tests ---------------
step "Ratchet guards on a trial merge with origin/main"
# shellcheck source=scripts/lib/trial-merge.sh
source "$REPO_ROOT/scripts/lib/trial-merge.sh"
if ! fast_skip "the trial merge"; then
    trial_dir="$(mktemp -d "${TMPDIR:-/tmp}/ci-local.XXXXXX")"
    trial_rc=0
    TRIAL_MERGE_FETCH=1 trial_merge_tree "$REPO_ROOT" "$trial_dir/tree" origin/main || trial_rc=$?
    case "$trial_rc" in
        0)
            echo "ci-local: running the ratchets on HEAD merged with origin/main ($(git rev-parse --short origin/main))."
            # Each guard runs the merged tree's own copy of itself and its baseline, as CI does.
            (cd "$trial_dir/tree" && run_parallel "$CORES" \
                "trial-check-file-sizes::bash scripts/check-file-sizes.sh" \
                "trial-check-function-sizes::bash scripts/check-function-sizes.sh" \
                "trial-check-header-comments::bash scripts/check-header-comments.sh" \
                "trial-check-header-reach::bash scripts/check-header-reach.sh") ||
                fail "a ratchet guard fails on this branch merged with the newest origin/main (CI runs it there). Rebase on origin/main, then fix or update the baseline."
            ;;
        10) echo "ci-local: the branch already contains origin/main; nothing to merge." ;;
        11) echo "ci-local: WARNING no origin/main here; the ratchets ran on the branch alone." ;;
        12) fail "this branch conflicts with origin/main, so CI cannot merge it. Rebase on origin/main first." ;;
        *) echo "ci-local: WARNING could not build the trial merge (status $trial_rc); the ratchets ran on the branch alone." ;;
    esac
    rm -rf "$trial_dir" "$trial_dir.objects"
fi

# FetchContent patches only a fresh JUCE clone, so a long-lived build dir (the nightly scenario run's) keeps an older
# revision of a patch that later changed (FRO3042: the nightly died at juce-patch.test.sh). Bring it up to date first.
bash scripts/refresh-juce-patches.sh "$BUILD_DIR/_deps/juce-src" || fail "could not bring $BUILD_DIR/_deps/juce-src up to date with cmake/patches (see above); delete $BUILD_DIR/_deps/juce-src to fetch it again."

# --- 7. Every scripts/tests/*.test.sh ----------------------------------------------------------
step "scripts/tests/*.test.sh"
shopt -s nullglob
test_scripts=(scripts/tests/*.test.sh)
shopt -u nullglob
if [ "${#test_scripts[@]}" -eq 0 ]; then
    fail "no scripts/tests/*.test.sh found -- expected at least ci-cache-check.test.sh etc."
fi
# These scan the real tree, so they answer a new question on every run. Every other test checks a script
# against fixtures: it gives the same answer until its own file, a file it names, or what those name
# changes (scripts/lib/test-deps.py; an empty key means the mapping is in doubt, so the test runs). A pass
# leaves a stamp keyed by that hash. CI's Lint job always runs them all.
tree_scanning="check-nonascii-literals check-ui-caps check-wording no-pipe-into-grep-q no-bare-array-expansion mktemp-safe"
to_run=()
# Under --fast only the tree-scanning tests run (a few seconds in parallel): they catch what CI's Lint job
# catches on a changed script. The fixture-based tests are left to the full gate and CI.
if :; then
    [ "$FAST" = true ] && echo "ci-local: --fast runs the tree-scanning script tests and skips the fixture-based ones; the full gate and CI run them."
    dep_keys=""
    [ "$FAST" = true ] || dep_keys="$(python3 scripts/lib/test-deps.py --root "$REPO_ROOT" ${test_scripts[@]+"${test_scripts[@]}"} 2>/dev/null || true)"
    for t in ${test_scripts[@]+"${test_scripts[@]}"}; do
        name="$(basename "$t" .test.sh)"
        key="$(awk -F'\t' -v n="$name" '$1 == n { print $2 }' <<<"$dep_keys")"
        stamp="$STAMP_DIR/script-test-$name-$key"
        case " $tree_scanning " in
            *" $name "*) to_run+=("$name::bash $t") ;;
            *)
                if [ "$FAST" = true ]; then
                    :
                elif [ -n "$key" ] && [ -f "$stamp" ]; then
                    echo "ci-local: $name unchanged since it last passed, skipped."
                else
                    to_run+=("$name::bash $t${key:+ && touch \"$stamp\"}")
                fi
                ;;
        esac
    done
    if [ "${#to_run[@]}" -gt 0 ]; then
        run_parallel "$CORES" ${to_run[@]+"${to_run[@]}"} || fail "a script test failed (see above)."
    fi
fi

# --- 8. Configure + build every target the CI build-and-test jobs build -----------------------
step "Configure ($BUILD_DIR)"

# ENABLE_AI_HARNESS is ON here even though the macOS/Windows CI jobs no longer set it (only the
# Linux job does, for compile coverage). This is the pre-push gate, so catching a harness that
# stopped compiling BEFORE the push is worth the extra targets; ccache makes repeat runs cheap.
cmake_args=(-B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release -DENABLE_TESTS=ON -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DENABLE_AI_HARNESS=ON -DAGENTSYNTH_AUTOMATION=ON)
# A removed SDK (Xcode update) in a cached configure fails the juceaide build (FRO3200).
# shellcheck source=scripts/lib/stale-sdk.sh
source "$REPO_ROOT/scripts/lib/stale-sdk.sh"
for dir in "$BUILD_DIR" "$BUILD_DIR-ci-flags"; do
    stale_sdk_drop_cache "$dir"
done
# Only pick a generator on the FIRST configure. Once build-ci-local/CMakeCache.txt exists, CMake
# is locked to whatever generator created it -- re-passing -G Ninja against an existing Makefiles
# (or vice versa) cache is a hard "does not match the generator used previously" error with no
# recovery short of deleting the directory, which would defeat the point of an incremental hook.
FIRST_CONFIGURE=false
if [ ! -f "$BUILD_DIR/CMakeCache.txt" ]; then
    FIRST_CONFIGURE=true
    if command -v ninja >/dev/null 2>&1; then
        cmake_args+=(-G Ninja)
    fi
fi

# Worktree dependency-source reuse (FIRST configure only): a fresh worktree's build-ci-local/_deps
# starts empty, so FetchContent would otherwise re-download JUCE/GoogleTest/Sparkle from scratch
# even though the main checkout right next to it already has them on disk. See
# scripts/lib/deps-reuse.sh for the full rationale and the pin-match safety check.
# CI_LOCAL_NO_DEPS_REUSE=1 opts out.
if [ "$FIRST_CONFIGURE" = true ]; then
    # shellcheck source=scripts/lib/deps-reuse.sh
    source "$REPO_ROOT/scripts/lib/deps-reuse.sh"
    # Deliberately lowercase, unlike the real GIT_COMMON_DIR/GIT_WORK_TREE/etc. env vars this
    # script `unset`s above (FRO82) -- keeping this a plain local avoids ever re-creating one of
    # those exact names in a script that exists partly to strip them.
    git_common_dir="$(git rev-parse --git-common-dir 2>/dev/null || true)"
    main_checkout_root=""
    if [ -n "$git_common_dir" ]; then
        case "$git_common_dir" in
            /*) : ;;
            *) git_common_dir="$REPO_ROOT/$git_common_dir" ;;
        esac
        main_checkout_root="$(cd "$git_common_dir/.." && pwd)"
    fi
    deps_reuse_compute "$REPO_ROOT" "$main_checkout_root" "$BUILD_DIR"
    echo "$DEPS_REUSE_MESSAGE"
    # bash 3.2 (macOS's default /bin/bash) treats "${arr[@]}" on a zero-element array as an
    # unbound-variable error under `set -u` -- guard the expansion rather than relying on the
    # bash 4.4+ fix this script cannot assume.
    if [ "${#DEPS_REUSE_ARGS[@]}" -gt 0 ]; then
        cmake_args+=(${DEPS_REUSE_ARGS[@]+"${DEPS_REUSE_ARGS[@]}"})
    fi
fi

# A plain build re-runs CMake by itself when a CMake input changed, so an explicit configure only
# matters the first time and when the flags here change.
cmake_key="$(content_key CMakeLists.txt cmake Tests/CMakeLists.txt 'Tests/*.cmake' scripts/ci-local.sh)"
# shellcheck source=scripts/lib/deps-reuse.sh
source "$REPO_ROOT/scripts/lib/deps-reuse.sh"
deps_reuse_stale_args "$BUILD_DIR/CMakeCache.txt"
if [ "${#DEPS_STALE_ARGS[@]}" -gt 0 ]; then
    echo "ci-local: forgetting cached dependency sources that no longer exist: ${DEPS_STALE_ARGS[*]}"
    cmake_args+=(${DEPS_STALE_ARGS[@]+"${DEPS_STALE_ARGS[@]}"})
    rm -f "$BUILD_DIR"/.gate-configured-*
fi
if [ "$FIRST_CONFIGURE" = true ] || [ ! -f "$BUILD_DIR/.gate-configured-$cmake_key" ]; then
    rm -f "$BUILD_DIR"/.gate-configured-*
    cmake -S . ${cmake_args[@]+"${cmake_args[@]}"}
    touch "$BUILD_DIR/.gate-configured-$cmake_key"
else
    echo "ci-local: CMake inputs unchanged, build re-runs CMake itself if needed."
fi

# --- 8b. Configure-only with CI's own flags (FRO1300) -------------------------------------------
# The build above configures the way a developer does, so a problem that only CI's flags hit (the
# explicit compiler launchers JUCE 9's juceaide bootstrap choked on, AGENTSYNTH_PCH=ON) showed
# up in CI as three red build jobs while this script was green. This repeats ci.yml's macOS/Windows
# "Configure CMake" step into a scratch dir and builds nothing. It reuses the sources the build
# above already fetched, so it costs about 25 s warm.
ci_flags_stamp="$STAMP_DIR/ci-flags-$cmake_key"
if [ "$FAST" = true ]; then
    step "Configure with CI's flags (skipped: --fast)"
elif [ -f "$ci_flags_stamp" ]; then
    step "Configure with CI's flags (unchanged since it last passed)"
else
    step "Configure with CI's flags ($BUILD_DIR-ci-flags, configure only)"
    ci_flags_dir="$BUILD_DIR-ci-flags"
    ci_flags_args=(-B "$ci_flags_dir" -DCMAKE_BUILD_TYPE=Release -DENABLE_TESTS=ON -DAGENTSYNTH_PCH=ON)
    if command -v ninja >/dev/null 2>&1; then
        ci_flags_args+=(-G Ninja)
    fi
    if command -v ccache >/dev/null 2>&1; then
        ci_flags_args+=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
        if [ "$(uname)" = "Darwin" ]; then
            ci_flags_args+=(-DCMAKE_OBJC_COMPILER_LAUNCHER=ccache -DCMAKE_OBJCXX_COMPILER_LAUNCHER=ccache)
        fi
    fi
    for dep_src in "$BUILD_DIR"/_deps/*-src; do
        [ -d "$dep_src" ] || continue
        dep="$(basename "$dep_src" -src | tr '[:lower:]' '[:upper:]')"
        ci_flags_args+=("-DFETCHCONTENT_SOURCE_DIR_$dep=$REPO_ROOT/$dep_src")
    done
    # Sources borrowed from the main checkout are not under this build's _deps, only in its cache.
    while IFS= read -r cached; do
        ci_flags_args+=("-D${cached%%:*}=${cached#*=}")
    done < <(grep '^FETCHCONTENT_SOURCE_DIR_.*=.' "$BUILD_DIR/CMakeCache.txt" 2>/dev/null || true)
    # Pch.cmake refuses a precompiled header next to a ccache base_dir, which CI never sets but a
    # developer's ~/.ccache may; clear it for this one configure only.
    CCACHE_BASEDIR="" cmake -S . ${ci_flags_args[@]+"${ci_flags_args[@]}"} || fail "configure with CI's flags failed (see above): CI's configure step would fail the same way."
    touch "$ci_flags_stamp"
fi

# --- 8c. Compile only the changed .cpp files, with the build's own flags, before the long build ----
# A missing include or a wrong constructor would otherwise show up after the whole build. Only once the build
# folder has built before: a first build has not made its generated headers yet, so a compile here would fail
# for the wrong reason.
step "Early compile of changed translation units"
if [ ! -x "$BUILD_DIR/Tests/Tests" ]; then
    echo "ci-local: no earlier build in $BUILD_DIR (generated headers may be missing); skipping the early compile."
else
    early_base="$(git merge-base origin/main HEAD 2>/dev/null || echo HEAD)"
    early_list="$( { git diff --name-only "$early_base" -- Source Tests Tools; git ls-files -o --exclude-standard -- Source Tests Tools; } | grep -E '\.cpp$' | while read -r f; do [ -f "$f" ] && echo "$f"; done || true)"  # deleted files: nothing to compile
    # shellcheck disable=SC2086 -- the list is newline-separated paths without spaces
    python3 scripts/lib/compile-changed.py --build "$BUILD_DIR" $early_list || fail "a changed file does not compile (see above); the full build would fail the same way."
fi

step "Build (all CMake targets: Core, AppUI, AgentSynth, AgentSynthPlugin, Tests)"
# Half the cores, with no load limit. Measured against 60 uncached compiles on a busy 16-core machine:
# twice as fast as a quarter of the cores for one gate and no slower for six, where every core made
# six gates 2-3x slower, and a load limit (-l) starved a gate whenever other sessions held the load
# above it. CI_LOCAL_JOBS overrides.
JOBS=$((CORES / 2))
[ "$JOBS" -lt 2 ] && JOBS=2
case "${CI_LOCAL_JOBS:-}" in
    ''|*[!0-9]*|0) ;;
    *) JOBS="$CI_LOCAL_JOBS" ;;
esac
build_args=(--parallel "$JOBS")
[ "$FAST" = true ] && build_args+=(--target Tests)
# shellcheck source=scripts/lib/build-slots.sh
source "$REPO_ROOT/scripts/lib/build-slots.sh"
# One gate per build folder for the rest of the run, and a machine-wide cap on compiling at once.
build_dir_lock "$BUILD_DIR" || exit 1
# build_dir_lock replaced the EXIT trap with its own unlock; put ours back, which also unlocks.
trap ci_local_on_exit EXIT
# CI_LOCAL_BUILD_CMD is a seam for scripts/tests/ci-local-build-slots.test.sh; unset, it is cmake.
build_edges="$(build_edges_left "$BUILD_DIR" $([ "$FAST" = true ] && echo Tests))"
if [ -n "${CI_LOCAL_BUILD_CMD:-}" ]; then
    BUILD_SLOT_BUILD_DIR="$BUILD_DIR" build_slot_run "$REPO_ROOT" "$JOBS" "$build_edges" bash -c "$CI_LOCAL_BUILD_CMD"
else
    BUILD_SLOT_BUILD_DIR="$BUILD_DIR" build_slot_run "$REPO_ROOT" "$JOBS" "$build_edges" cmake --build "$BUILD_DIR" ${build_args[@]+"${build_args[@]}"}
fi

# --- 9. Dev-sign the app bundle (macOS only, before tests so a signing failure surfaces early) --
step "Dev-sign app bundle (stable TCC identity)"
# `|| true`: under `set -o pipefail`, `head -n 1` closing the pipe after its first line can make
# `find` see SIGPIPE and exit non-zero, which -- since this is a plain assignment, not `local` --
# would trip `set -e` and abort the whole script here instead of just leaving APP_PATH empty.
APP_PATH="$( (find "$BUILD_DIR" -name "Agent Synth.app" -type d 2>/dev/null || true) | head -n 1)"
if [ "$FAST" = true ]; then
    # --fast builds no app bundle, but its configure may have copied CMake's generated Info.plist over an existing
    # bundle's, dropping BuildCommit and breaking the signature (the app is then killed at launch): put the key back
    # and re-sign. A bundle that still has its key is left alone.
    if [ "$(uname)" = "Darwin" ] && [ -n "$APP_PATH" ] &&
        ! /usr/libexec/PlistBuddy -c "Print :BuildCommit" "$APP_PATH/Contents/Info.plist" >/dev/null 2>&1; then
        echo "ci-local: the configure rewrote $APP_PATH/Contents/Info.plist; restoring BuildCommit and re-signing."
        bash scripts/write-build-commit.sh --restore "$APP_PATH" &&
            bash scripts/dev-sign-app.sh "$APP_PATH" ||
            echo "ci-local: WARNING could not restore $APP_PATH (see above); a full ci-local run rebuilds and re-signs it."
    else
        echo "ci-local: --fast builds no app bundle, skipping dev-sign."
    fi
elif [ "$(uname)" = "Darwin" ]; then
    if [ -n "$APP_PATH" ]; then
        bash scripts/dev-sign-app.sh "$APP_PATH" || fail "scripts/dev-sign-app.sh failed (see above)."
    else
        echo "ci-local: WARNING could not find 'Agent Synth.app' under $BUILD_DIR -- skipping dev-sign."
    fi
else
    echo "ci-local: not macOS, skipping dev-sign."
fi

# The built app carries the starter sound pack (CMakeLists.txt copies it in as a POST_BUILD step).
if [ "$FAST" = false ] && [ -n "$APP_PATH" ]; then
    bash scripts/check-starter-pack.sh "$APP_PATH" || fail "the app bundle lacks the starter sound pack (see above)."
fi

# --- 10. Run the full test suite -----------------------------------------------------------------
if [ "$SKIP_TESTS" = true ]; then
    step "Run tests (skipped: --skip-tests)"
else
    step "Run tests"
    TESTS_BIN="$BUILD_DIR/Tests/Tests"
    if [ ! -x "$TESTS_BIN" ]; then
        fail "$TESTS_BIN not found or not executable -- the Tests target did not build."
    fi
    # shellcheck source=scripts/lib/test-shards.sh
    source "$REPO_ROOT/scripts/lib/test-shards.sh"
    # --gtest_brief=1 prints only failures and the summary. The suite keeps its windows invisible and unfocused
    # (Tests/TestMain.cpp); AGENTSYNTH_TESTS_VISIBLE=1 in the environment shows them.
    test_args=(--gtest_brief=1)
    run_suite=true
    if [ "$FAST" = true ]; then
        filter="$(python3 scripts/lib/changed-tests.py --build "$BUILD_DIR" --base "$CHANGE_BASE")"
        case "$filter" in
            ALL) echo "ci-local: --fast: the change reaches too much, running the full suite." ;;
            NONE)
                echo "ci-local: --fast: the change reaches no tests."
                run_suite=false
                ;;
            *)
                echo "ci-local: --fast: running $(tr ':' '\n' <<<"$filter" | wc -l | tr -d ' ') suites; CI runs the full suite."
                test_args+=("--gtest_filter=$filter")
                ;;
        esac
    fi
    if [ "$run_suite" = true ]; then
        test_shards_run "$REPO_ROOT" "$REPO_ROOT/$BUILD_DIR/test-shards" "$REPO_ROOT/$TESTS_BIN" ${test_args[@]+"${test_args[@]}"} ||
            fail "test suite failed (see above)."
    fi
fi

# --- Done: point at a build the user can actually launch ---------------------------------------
end_step
printf '\n=== Time per step ===\n%s%6s s  total\n' "$STEP_TIMES" "$(($(date +%s) - RUN_START))"
if [ "$FAST" = true ]; then
    # shellcheck source=scripts/lib/stale-binaries.sh
    source "$REPO_ROOT/scripts/lib/stale-binaries.sh"
    warn_stale_binaries "$BUILD_DIR" "$CHANGE_BASE" "$APP_PATH"
fi
[ "$FAST" = true ] && echo "ci-local: --fast passed; the full gate and CI still run the slow guards, the trial merge, the fixture-based script tests, every test and every target."
step "All checks passed"
echo "passed $(date '+%Y-%m-%d %H:%M')" >"$GATE_STAMP"

if [ -n "$APP_PATH" ]; then
    echo "App bundle: $APP_PATH"
    if [ "$OPEN_APP" = true ]; then
        if [ "$(uname)" = "Darwin" ]; then
            open "$APP_PATH"
        else
            echo "ci-local: --open is macOS-only; skipping (uname is $(uname))."
        fi
    else
        echo "Run it yourself:  open \"$APP_PATH\""
        echo "(or re-run with --open to launch it automatically once everything passes)"
    fi
elif [ "$FAST" = false ]; then
    echo "ci-local: WARNING could not find 'Agent Synth.app' under $BUILD_DIR -- the AgentSynth target may not have built an app bundle on this platform."
fi

echo
echo "ci-local: all checks passed."
