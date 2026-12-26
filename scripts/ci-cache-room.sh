#!/usr/bin/env bash
#
# ci-cache-room.sh -- may a label-gated sanitizer job save its PR-scoped ccache?
#
# GitHub drops the least recently used caches once a repo passes 10 GB. A sanitizer ccache is up to
# 3 GB per open PR, so a few labelled PRs together can push out main's caches, and then every other
# PR builds cold and fails its cache check. A cold sanitizer build only costs that PR time, so main's
# caches come first: the save is allowed only while there is room.
#
# Two sums must both fit:
#   - after the save and the prune: usage - the entries this one replaces + this ccache <= the limit.
#     The limit stays 2 GiB under GitHub's, enough for main to save its largest cache again.
#   - during the save: usage + this ccache <= GitHub's limit. The replaced entries are deleted only
#     once the new one is safely stored, so for a moment both count.
#
# GitHub refreshes the usage figure every few minutes, so two jobs saving together can both see the
# same room; the gap between the two limits absorbs that.
#
# Input (environment):
#   REPO            owner/name
#   GH_TOKEN        a token that may read the repo's Actions caches
#   CCACHE_DIR      the folder about to be saved
#   CACHE_REF       the ref the entry is saved under (default $GITHUB_REF)
#   REPLACED_PREFIX key prefix of the entries the prune step deletes after this save
#   ROOM_LIMIT_MB   default 8192
#   HARD_LIMIT_MB   default 10240
#
# Output: "save=true" or "save=false" in $GITHUB_OUTPUT, and one line saying why. Always exits 0: a
# skipped save never fails the job.

set -uo pipefail
export LC_ALL=C

ROOM_LIMIT_MB="${ROOM_LIMIT_MB:-8192}"
HARD_LIMIT_MB="${HARD_LIMIT_MB:-10240}"
CACHE_REF="${CACHE_REF:-${GITHUB_REF:-}}"

decide() { # decide <true|false> <why>
    if [ "$1" = true ]; then echo "cache room: saving, $2"; else echo "::notice::cache room: not saving, $2"; fi
    if [ -n "${GITHUB_OUTPUT:-}" ]; then echo "save=$1" >>"$GITHUB_OUTPUT"; fi
    exit 0
}

is_number() { case "$1" in '' | *[!0-9]*) return 1 ;; esac; }

[ -d "${CCACHE_DIR:-}" ] || decide false "there is no ccache folder at '${CCACHE_DIR:-}'"
new_kb="$(du -sk "$CCACHE_DIR" 2>/dev/null | awk '{ print $1; exit }')"
is_number "$new_kb" || decide false "the size of $CCACHE_DIR could not be read"

used="$(gh api "repos/${REPO:-}/actions/cache/usage" --jq .active_caches_size_in_bytes 2>&1)" \
    || decide false "the repo's cache usage could not be read: $used"
is_number "$used" || decide false "the repo's cache usage could not be read: got '$used'"

# An unreadable list frees nothing: that can only skip a save, never allow one too many.
replaced=0
if [ -n "${REPLACED_PREFIX:-}" ] && [ -n "$CACHE_REF" ]; then
    replaced="$(gh api -X GET "repos/${REPO:-}/actions/caches" -f "ref=$CACHE_REF" -f "key=$REPLACED_PREFIX" \
        -F per_page=100 --jq '[.actions_caches[].size_in_bytes] | add // 0' 2>/dev/null)" || replaced=0
    is_number "$replaced" || replaced=0
fi

mb=1048576
new_mb=$(((new_kb + 1023) / 1024))
used_mb=$((used / mb))
replaced_mb=$((replaced / mb))
after=$((used_mb - replaced_mb + new_mb))
during=$((used_mb + new_mb))
sum="$used_mb MB used, $replaced_mb MB replaced, $new_mb MB new"

[ "$after" -le "$ROOM_LIMIT_MB" ] || decide false "$sum: $after MB is over the $ROOM_LIMIT_MB MB limit"
[ "$during" -le "$HARD_LIMIT_MB" ] \
    || decide false "$sum: $during MB until the old entry is deleted is over GitHub's $HARD_LIMIT_MB MB"
decide true "$sum: $after MB is within the $ROOM_LIMIT_MB MB limit"
