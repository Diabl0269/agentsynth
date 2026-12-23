#!/usr/bin/env bash
#
# check-prompt-pins.sh -- the app may only pin a system-prompt version the live service already serves. A build that
# pins a newer one reaches users before the deploy and its AI requests fail until the service catches up.
#
# The service has no version-list endpoint, so each capability is probed with a deliberately unknown version (9999).
# It answers HTTP 400 {"error":{"code":"UNSUPPORTED_PROMPT_VERSION",...,"latestPromptVersion":N}} and N is live; the
# older "... Known versions: 1, 2, ... N" message is still read. The pins are read from source (one constant per
# capability, table below).
#
# Usage: bash scripts/check-prompt-pins.sh
# Environment: PROMPT_PINS_API_BASE overrides the service URL (default: kApiBaseUrl in Source/Branding.h);
#   PROMPT_PINS_SRC overrides the repo root that holds Source/ (script tests).
# Exit: 0 every pin is served (or could not be checked for a passing reason: no answer, or HTTP 408/429/5xx,
#   which print a ::warning::), 1 a pin is ahead of the live service, 2 a pin could not be read from source,
#   3 the service answered but the live version cannot be read from the reply (the check would otherwise be skipped
#   on every run without anyone noticing).

set -uo pipefail

ROOT="${PROMPT_PINS_SRC:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"

# capability | source file | constant
PINS=(
    "project.generate|Source/AI/AIIntegrationService/AIIntegrationServiceProjectEdit.cpp|kProjectGeneratePromptVersion"
    "patch.generate|Source/AI/RemoteProvider.cpp|kPatchGeneratePromptVersion"
    "timeline.generate|Source/AI/AIIntegrationService/AIIntegrationServiceRequestSending.cpp|kTimelineGeneratePromptVersion"
)

BASE="${PROMPT_PINS_API_BASE:-$(sed -n 's/.*kApiBaseUrl *= *"\([^"]*\)".*/\1/p' "$ROOT/Source/Branding.h" | head -1)}"
[ -n "$BASE" ] || { echo "check-prompt-pins: FAIL cannot read kApiBaseUrl from Source/Branding.h" >&2; exit 2; }

# Probe body: every field any capability's input schema requires; unknown fields are ignored by the service.
PROBE='{"productName":"prompt-pin-probe","userPrompt":"probe","arrangementContext":"","paramTargets":[],"availableTracks":[],"promptVersion":9999}'

# latest_version <reply body>: error.latestPromptVersion, else the largest integer after "Known versions:" (so the comma
# list and an "A to B" range both work); prints nothing when the body has neither.
latest_version() {
    local n
    n=$(printf '%s' "$1" | tr -d '\n' | sed -n 's/.*"latestPromptVersion"[[:space:]]*:[[:space:]]*\([0-9][0-9]*\).*/\1/p')
    if [ -z "$n" ]; then
        n=$(printf '%s' "$1" | sed -n 's/.*Known versions:\([^"]*\).*/\1/p' | grep -oE '[0-9]+' | sort -n | tail -1)
    fi
    printf '%s' "$n"
}

ahead=0
unreadable=0
for entry in ${PINS[@]+"${PINS[@]}"}; do
    IFS='|' read -r capability file constant <<<"$entry"
    pin=$(sed -n "s/.*constexpr int ${constant} *= *\([0-9][0-9]*\);.*/\1/p" "$ROOT/$file" | head -1)
    if [ -z "$pin" ]; then
        echo "check-prompt-pins: FAIL cannot read $constant from $file" >&2
        exit 2
    fi
    # The status code is the last line of the output, after the body.
    out=$(curl -s -m 30 -w '\n%{http_code}' -X POST "$BASE/v1/capability/$capability" \
        -H 'Content-Type: application/json' -H 'X-Device-Id: ci-prompt-pin-probe' -d "$PROBE")
    curl_status=$?
    code=${out##*$'\n'}
    reply=${out%$'\n'*}
    if [ "$curl_status" -ne 0 ] || [ "$code" = "000" ]; then
        echo "::warning::check-prompt-pins: could not reach $BASE for $capability (curl exit $curl_status, skipped)"
        continue
    fi
    known=$(latest_version "$reply")
    if [ -z "$known" ]; then
        case "$code" in
        408 | 429 | 5??)
            echo "::warning::check-prompt-pins: $BASE answered HTTP $code for $capability (passing trouble, skipped)"
            ;;
        *)
            echo "check-prompt-pins: FAIL cannot read the live $capability version from the HTTP $code reply:" \
                "$(printf '%s' "$reply" | head -c 300)" >&2
            unreadable=1
            ;;
        esac
        continue
    fi
    if [ "$pin" -gt "$known" ]; then
        echo "check-prompt-pins: FAIL $capability pins prompt version $pin but the live service only knows up to $known" >&2
        ahead=1
    else
        echo "check-prompt-pins: ok $capability pins $pin, live knows up to $known"
    fi
done

if [ "$ahead" -ne 0 ]; then
    echo "Deploy the service's newer prompt first, or lower the pin; a build pinning an undeployed version cannot answer AI requests." >&2
    exit 1
fi
if [ "$unreadable" -ne 0 ]; then
    echo "The service answered without error.latestPromptVersion: deploy the service that sends it, or teach this script its new reply." >&2
    exit 3
fi
exit 0
