#!/usr/bin/env bash
#
# Re-runs a "Build and Release" run whose jobs GitHub never started for lack of a hosted runner ("The job was not
# acquired by Runner of type hosted", mostly macOS arm64). No step inside such a job can retry, because none ran.
# Run by .github/workflows/retry-release.yml. A run with any other kind of failure is left alone.
#
# Waits for each re-run itself: an event caused by GITHUB_TOKEN is not relied on to start this workflow again.
#
# Usage: REPO=owner/name bash scripts/retry-release-runners.sh <run-id>
# Exit 0: the run went green or there was nothing to retry. Exit 1: still no runner after the last attempt.

set -euo pipefail

RUN_ID="${1:?usage: retry-release-runners.sh <run-id>}"
: "${REPO:?set REPO=owner/name}"
MAX_ATTEMPTS="${MAX_ATTEMPTS:-3}" # attempts of the run in total, counting the first
RETRY_DELAY="${RETRY_DELAY:-600}"
POLL_DELAY="${POLL_DELAY:-60}"
NO_RUNNER='was not acquired by Runner'

run_field() { gh api "repos/$REPO/actions/runs/$RUN_ID" --jq ".$1"; }

while :; do
    attempt="$(run_field run_attempt)"
    if [ "$(run_field conclusion)" = "success" ]; then
        echo "Run $RUN_ID is green (attempt $attempt)."
        exit 0
    fi

    jobs="$(gh api "repos/$REPO/actions/runs/$RUN_ID/attempts/$attempt/jobs?per_page=100" \
        --jq '.jobs[] | "\(.id)\t\(.conclusion)\t\(.name)"')"
    missed=0
    released=0
    while IFS=$'\t' read -r id conclusion name; do
        [ -n "$id" ] || continue # a superseded run has no jobs at all
        case "$conclusion" in
            success)
                [ "$name" = "Tag and Release" ] && released=1
                continue
                ;;
            skipped) continue ;;
        esac
        messages="$(gh api "repos/$REPO/check-runs/$id/annotations" --jq '.[].message')"
        case "$messages" in
            *"$NO_RUNNER"*) missed=$((missed + 1)) ;;
            *)
                echo "'$name' ($conclusion) failed for another reason, not retrying."
                exit 0
                ;;
        esac
    done <<<"$jobs"

    if [ "$missed" -eq 0 ]; then
        echo "No job was left without a runner, nothing to retry."
        exit 0
    fi
    if [ "$attempt" -ge "$MAX_ATTEMPTS" ]; then
        echo "::error::Still no runner for run $RUN_ID after $attempt attempts."
        exit 1
    fi

    echo "Attempt $attempt: $missed job(s) got no runner. Retrying in ${RETRY_DELAY}s."
    sleep "$RETRY_DELAY"

    # A newer push computes the same next version while this run has no release, so re-running this one would
    # collide with its tag. A run that already released only has its appcast left, which is safe to finish.
    if [ "$released" -eq 0 ]; then
        newest="$(gh api "repos/$REPO/actions/workflows/build-artifacts.yml/runs?branch=main&event=push&per_page=1" \
            --jq '.workflow_runs[0].id')"
        if [ "$newest" != "$RUN_ID" ]; then
            echo "A newer release run ($newest) replaces this one, not retrying."
            exit 0
        fi
    fi

    gh run rerun "$RUN_ID" --failed --repo "$REPO"
    until [ "$(run_field run_attempt)" -gt "$attempt" ] && [ "$(run_field status)" = "completed" ]; do
        sleep "$POLL_DELAY"
    done
done
