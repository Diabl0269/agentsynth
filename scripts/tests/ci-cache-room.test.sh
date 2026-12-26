#!/usr/bin/env bash
#
# Unit tests for scripts/ci-cache-room.sh against a fake `gh`: no network, no compiler, ~1s. A wrong
# "yes" fills the repo's cache storage and breaks other PRs; a wrong "no" makes every sanitizer build cold.
#
# Usage: bash scripts/tests/ci-cache-room.test.sh

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
ROOM="$SCRIPT_DIR/scripts/ci-cache-room.sh"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/ci-cache-room.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/bin" "$WORK/ccache"
head -c 3145728 /dev/zero >"$WORK/ccache/objects" # 3 MB, one more with the folder's own block

# FAKE_USED / FAKE_REPLACED are bytes, or "fail" for a request that errors. Every call is logged.
cat >"$WORK/bin/gh" <<'FAKE'
#!/usr/bin/env bash
echo "$*" >>"$FAKE_LOG"
case "$*" in
    *actions/cache/usage*) value="$FAKE_USED" ;;
    *actions/caches*) value="$FAKE_REPLACED" ;;
    *) echo "unexpected gh call: $*" >&2; exit 1 ;;
esac
if [ "$value" = fail ]; then echo "HTTP 403: forbidden" >&2; exit 1; fi
echo "$value"
FAKE
chmod +x "$WORK/bin/gh"

pass=0
fail=0
MB=1048576

run() { # run <name> <true|false> <expected text> <used> <replaced> [env assignments...]
    local name="$1" want="$2" text="$3" used="$4" replaced="$5" out status got
    shift 5
    : >"$WORK/output"
    : >"$WORK/log"
    out="$(env -u CACHE_REF -u ROOM_LIMIT_MB -u HARD_LIMIT_MB PATH="$WORK/bin:$PATH" FAKE_LOG="$WORK/log" \
        FAKE_USED="$used" FAKE_REPLACED="$replaced" REPO=o/r GITHUB_REF=refs/pull/7/merge \
        GITHUB_OUTPUT="$WORK/output" CCACHE_DIR="$WORK/ccache" REPLACED_PREFIX=Linux-tsan-ccache-7/merge- \
        "$@" bash "$ROOM" 2>&1)"
    status=$?
    got="$(cat "$WORK/output")"
    if [ "$status" -ne 0 ] || [ "$got" != "save=$want" ] || ! grep -qF -- "$text" <<<"$out"; then
        printf 'FAIL  %s\n      wanted exit 0, save=%s and "%s"; got exit %s, %s\n%s\n' \
            "$name" "$want" "$text" "$status" "$got" "$out"
        fail=$((fail + 1))
        return
    fi
    printf 'ok    %s\n' "$name"
    pass=$((pass + 1))
}

logged() { # logged <name> <text the last run's gh calls must contain>
    if grep -qF -- "$2" "$WORK/log"; then
        printf 'ok    %s\n' "$1"
        pass=$((pass + 1))
    else
        printf 'FAIL  %s\n      no gh call contained: %s\n' "$1" "$2"
        fail=$((fail + 1))
    fi
}

run "room: saves" true "within the 8192 MB limit" $((5000 * MB)) 0
run "no room: skips and says so" false "over the 8192 MB limit" $((8190 * MB)) 0
run "the entry this PR replaces counts as freed" true "1000 MB replaced" $((9000 * MB)) $((1000 * MB))
logged "only this PR's ref is asked for" "ref=refs/pull/7/merge"
logged "only this job's keys are asked for" "key=Linux-tsan-ccache-7/merge-"
run "both entries must fit while the old one still exists" false "until the old entry is deleted" \
    $((10239 * MB)) $((3000 * MB))
run "usage request fails: skips and prints the error" false "HTTP 403" fail 0
run "usage is not a number: skips" false "could not be read: got 'null'" null 0
run "replaced entries unreadable: nothing counts as freed" false "0 MB replaced" $((9000 * MB)) fail
run "replaced entries unreadable but there is room anyway: saves" true "0 MB replaced" $((5000 * MB)) fail
run "no ccache folder: skips" false "no ccache folder" $((5000 * MB)) 0 CCACHE_DIR="$WORK/missing"
run "the limit can be set" false "over the 4000 MB limit" $((5000 * MB)) 0 ROOM_LIMIT_MB=4000

# Every job that saves a PR-scoped ccache asks first, and prunes only after a real save (a skipped step's
# outcome is "skipped", so the old entry stays when nothing replaced it).
for entry in ci-tsan.yml:tsan ci-rtsan.yml:rtsan ci.yml:asan; do
    file="$SCRIPT_DIR/.github/workflows/${entry%%:*}" id="${entry##*:}"
    for line in "id: $id-ccache-room" "if: always() && steps.$id-ccache-room.outputs.save == 'true'" \
        "if: steps.$id-ccache-save.outcome == 'success'"; do
        if grep -qF -- "$line" "$file"; then
            printf 'ok    %s has "%s"\n' "${entry%%:*}" "$line"
            pass=$((pass + 1))
        else
            printf 'FAIL  %s has no "%s"\n' "${entry%%:*}" "$line"
            fail=$((fail + 1))
        fi
    done
done

printf '\n%s passed, %s failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]
