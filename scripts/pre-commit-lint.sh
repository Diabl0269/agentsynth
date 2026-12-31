#!/bin/bash
# Pre-commit hook: clang-format lint on staged C/C++ sources, plus the file-size, function-size,
# header-comment-placement, comment-provenance, fixed-wait and docs-integrity guards.
#
# Mirrors the CI "Lint" job's clang-format --dry-run --Werror over Source/ and Tests/, but scoped
# to the files staged for THIS commit, so it runs fast and catches formatting before it ever
# reaches CI. The file-size guard (scripts/check-file-sizes.sh, FRO61), the function-size guard
# (scripts/check-function-sizes.sh, FRO78), the header-comment-placement guard
# (scripts/check-header-comments.sh, FRO183), the comment-provenance guard
# (scripts/check-comment-provenance.sh) and the docs guard (scripts/check-docs.sh, FRO169) all
# run unscoped -- they scan the whole working tree either way, and each is fast enough on its own
# that there's no benefit to staged-file scoping there the way there is for clang-format. They run
# for ANY commit with staged changes, not only ones touching C++: a doc or script edit can push a
# file over its cap just as easily as a source change can (the function-size guard only ever scans
# C++ itself, but a change anywhere can still shrink a function below the cap and leave the
# baseline stale), and a Source/**/*.h comment can go stale (check C/D) without touching docs/ at
# all. Installed by scripts/install-hooks.sh. Bypass a single commit with:
# git commit --no-verify
#
# NOTE: clang-format is PINNED — CI and this hook must run the SAME version.
# The pinned version lives in .clang-format-version (repo root). Install the
# exact binary with:  pip install "clang-format==$(cat .clang-format-version)"
# A version mismatch only WARNS below (the hook still runs) so you know why CI
# might disagree.

repo_root="$(git rev-parse --show-toplevel)"

# All staged (added/copied/modified) files -- used to decide whether this is a real commit at all
# (an empty/--allow-empty commit stages nothing, and neither check has anything to say about it).
staged_files=$(git diff --cached --name-only --diff-filter=ACM || true)

if [ -z "$staged_files" ]; then
    exit 0
fi

# --- clang-format: only the staged C/C++ files under Source/ or Tests/, and only if there are any.
cpp_files=$(printf '%s\n' "$staged_files" | grep -E '^(Source|Tests)/.*\.(h|cpp)$' || true)

if [ -n "$cpp_files" ]; then
    # shellcheck source=scripts/lib/find-clang-format.sh
    source "$repo_root/scripts/lib/find-clang-format.sh"
    ensure_pinned_clang_format "$(cat "$repo_root/.clang-format-version" 2>/dev/null || true)"
    if ! command -v clang-format >/dev/null 2>&1; then
        echo "pre-commit: clang-format not found on PATH." >&2
        echo "            Install the pinned version:  pip install \"clang-format==\$(cat .clang-format-version)\"" >&2
        echo "            Or bypass with: git commit --no-verify" >&2
        exit 1
    fi

    # Warn (don't fail) when the local clang-format differs from the pinned version
    # so a developer knows why CI might disagree with a locally-clean tree.
    pinned="$(cat "$repo_root/.clang-format-version" 2>/dev/null || true)"
    have="$(clang-format --version | grep -oE '[0-9]+\.[0-9]+\.[0-9]+' | head -1)"
    if [ -n "$pinned" ] && [ "$have" != "$pinned" ]; then
        echo "pre-commit: clang-format $have differs from pinned $pinned (CI uses $pinned)." >&2
        echo "            Match it:  pip install \"clang-format==$pinned\"" >&2
    fi

    if ! echo "$cpp_files" | xargs clang-format --dry-run --Werror; then
        echo "" >&2
        echo "pre-commit: clang-format violations in staged files (see above)." >&2
        echo "  Fix all:  find Source Tests -name '*.h' -o -name '*.cpp' | xargs clang-format -i" >&2
        echo "  Bypass:   git commit --no-verify" >&2
        exit 1
    fi
fi

# --- File-size guard: whole tree, fast, runs regardless of which files are staged (FRO61).
if ! bash "$repo_root/scripts/check-file-sizes.sh"; then
    echo "" >&2
    echo "pre-commit: file-size guard failed (see above)." >&2
    echo "  Split the offending file by concern, or run --update if it legitimately shrank." >&2
    echo "  Bypass:   git commit --no-verify" >&2
    exit 1
fi

# --- Unity-clash guard: whole tree. A name declared in an anonymous namespace in two sources of one
# Windows unity group fails only the Windows build, so catch it here.
if ! bash "$repo_root/scripts/check-unity-clashes.sh"; then
    echo "" >&2
    echo "pre-commit: unity-clash guard failed (see above)." >&2
    echo "  Rename the name in one of the two files (docs/development/ci-pipeline.md, \"Unity groups on Windows\")." >&2
    echo "  Bypass:   git commit --no-verify" >&2
    exit 1
fi

# --- Function-size guard: whole tree, same deal as the file-size guard above (FRO78).
if ! bash "$repo_root/scripts/check-function-sizes.sh"; then
    echo "" >&2
    echo "pre-commit: function-size guard failed (see above)." >&2
    echo "  Extract a named step / collaborator, or run --update if it legitimately shrank." >&2
    echo "  Bypass:   git commit --no-verify" >&2
    exit 1
fi

# --- Header-comment-placement guard: whole tree, same deal as the file-size guard above (FRO183).
if ! bash "$repo_root/scripts/check-header-comments.sh"; then
    echo "" >&2
    echo "pre-commit: header-comment-placement guard failed (see above)." >&2
    echo "  Relocate the member's rationale beside its out-of-line definition, or run --update if it legitimately shrank." >&2
    echo "  Bypass:   git commit --no-verify" >&2
    exit 1
fi

# --- Comment-provenance guard: whole tree, same deal as the file-size guard above. A comment edit
# anywhere in Source/ or Tests/ can add a ticket id or date, so it runs for every commit.
if ! bash "$repo_root/scripts/check-comment-provenance.sh"; then
    echo "" >&2
    echo "pre-commit: comment-provenance guard failed (see above)." >&2
    echo "  Rewrite the comment to state the behaviour or reason without the ticket id / date (docs/development/comment-provenance-guard.md), or run --update if it legitimately shrank." >&2
    echo "  Bypass:   git commit --no-verify" >&2
    exit 1
fi

# --- Fixed-wait guard: whole tree. Any Tests/ edit can add a fixed pump followed by an assertion.
if ! bash "$repo_root/scripts/check-fixed-waits.sh"; then
    echo "" >&2
    echo "pre-commit: fixed-wait guard failed (see above)." >&2
    echo "  Poll for the condition with waitUntil() from Tests/TestWait.h (docs/development/testing.md, \"Waiting for async work\")." >&2
    echo "  Bypass:   git commit --no-verify" >&2
    exit 1
fi

# --- Block-loop guard: whole tree. Any Tests/ edit can add a block loop that overruns a shorter signal.
if ! bash "$repo_root/scripts/check-block-loops.sh"; then
    echo "" >&2
    echo "pre-commit: block-loop guard failed (see above)." >&2
    echo "  Clamp the last block with min(kBlock, size - start) (docs/development/testing.md, \"Block loops\")." >&2
    echo "  Bypass:   git commit --no-verify" >&2
    exit 1
fi

# --- Child-mouse-listener guard: whole tree. A handler and its registration often sit in different files.
if ! bash "$repo_root/scripts/check-child-mouse-listeners.sh"; then
    echo "" >&2
    echo "pre-commit: child-mouse-listener guard failed (see above)." >&2
    echo "  Add the class as a mouse listener on the children its handler reads (docs/development/testing.md, \"Child mouse listeners\")." >&2
    echo "  Bypass:   git commit --no-verify" >&2
    exit 1
fi

# --- Docs guard: whole tree, same deal as the file-size guard above (FRO169). Only the docs/
# filename convention is baselined -- a broken link, a stale docs/... mention, a stale §-section
# reference or a docs/README.md map gap are all zero-tolerance and fail here unconditionally.
if ! bash "$repo_root/scripts/check-docs.sh"; then
    echo "" >&2
    echo "pre-commit: docs integrity guard failed (see above)." >&2
    echo "  Fix the broken link / stale reference / map gap, or run --update for a naming rename." >&2
    echo "  Bypass:   git commit --no-verify" >&2
    exit 1
fi

# --- Named-path, tests-in-CMake, timer-gate and portable-environment guards: whole tree, fast.
for guard in check-doc-paths check-tests-in-cmake check-timer-gates check-portable-env; do
    if ! bash "$repo_root/scripts/$guard.sh"; then
        echo "" >&2
        echo "pre-commit: $guard failed (see above)." >&2
        echo "  Bypass:   git commit --no-verify" >&2
        exit 1
    fi
done

exit 0
