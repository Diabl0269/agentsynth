#!/usr/bin/env bash
#
# Unit tests for scripts/check-prompt-pins.sh with a stub `curl` (no network): pins at or below the live versions pass,
# a pin ahead fails, the structured field and both older spellings parse, an unreachable or temporarily failing
# service only warns, and an answer the script cannot read fails.
#
# Usage: bash scripts/tests/check-prompt-pins.test.sh

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
CHECK="$SCRIPT_DIR/scripts/check-prompt-pins.sh"
TMPROOT="$(mktemp -d "${TMPDIR:-/tmp}/prompt-pins-test.XXXXXX")"
trap 'rm -rf "$TMPROOT"' EXIT

SRC="$TMPROOT/src"
mkdir -p "$TMPROOT/bin" "$SRC/Source/AI/AIIntegrationService"
printf 'constexpr const char* kApiBaseUrl = "https://example.invalid";\n' >"$SRC/Source/Branding.h"

write_pins() { # write_pins <project> <patch> <timeline>
    printf 'static constexpr int kProjectGeneratePromptVersion = %s;\n' "$1" \
        >"$SRC/Source/AI/AIIntegrationService/AIIntegrationServiceProjectEdit.cpp"
    printf 'constexpr int kPatchGeneratePromptVersion = %s;\n' "$2" >"$SRC/Source/AI/RemoteProvider.cpp"
    printf 'static constexpr int kTimelineGeneratePromptVersion = %s;\n' "$3" \
        >"$SRC/Source/AI/AIIntegrationService/AIIntegrationServiceRequestSending.cpp"
}

# The stub answers like `curl -w '\n%{http_code}'`: the body from $STUB_PROJECT / $STUB_PATCH / $STUB_TIMELINE (picked
# by the capability in the URL), then $STUB_CODE. With $STUB_FAIL it fails to connect.
cat >"$TMPROOT/bin/curl" <<'STUB'
#!/usr/bin/env bash
if [ -n "${STUB_FAIL:-}" ]; then
    printf '\n000'
    exit 6
fi
body=""
for a in "$@"; do
    case "$a" in
    */project.generate) body="$STUB_PROJECT" ;;
    */patch.generate) body="$STUB_PATCH" ;;
    */timeline.generate) body="$STUB_TIMELINE" ;;
    esac
done
printf '%s\n%s' "$body" "${STUB_CODE:-400}"
STUB
chmod +x "$TMPROOT/bin/curl"

reply() { printf '{"error":{"message":"Unknown x system prompt version: 9999. Known versions: %s"}}' "$1"; }
latest() {
    printf '{"error":{"code":"UNSUPPORTED_PROMPT_VERSION","message":"Unsupported promptVersion.","requestId":"r","latestPromptVersion":%s}}' "$1"
}

pass=0
fail=0
expect() { # expect <wanted exit> <name> [grep pattern wanted in output]
    local want="$1" name="$2" pattern="${3:-}" got out
    out=$(PATH="$TMPROOT/bin:$PATH" PROMPT_PINS_SRC="$SRC" bash "$CHECK" 2>&1)
    got=$?
    if [ "$got" -eq "$want" ] && { [ -z "$pattern" ] || grep -q "$pattern" <<<"$out"; }; then
        pass=$((pass + 1)); echo "PASS: $name"
    else
        fail=$((fail + 1)); echo "FAIL: $name (exit $got, wanted $want)"; printf '%s\n' "$out"
    fi
}

export STUB_PROJECT="$(reply '1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12')" STUB_PATCH="$(reply '1, 2, 3')" STUB_TIMELINE="$(reply '1, 2')"
write_pins 12 3 2; expect 0 "pins equal to the live versions pass"
write_pins 11 3 1; expect 0 "pins below the live versions pass"
write_pins 13 3 2; expect 1 "a project pin ahead of live fails" "project.generate pins prompt version 13"
write_pins 12 4 2; expect 1 "a patch pin ahead of live fails" "patch.generate"
write_pins 12 3 3; expect 1 "a timeline pin ahead of live fails" "timeline.generate"
STUB_PROJECT="$(reply '1 to 11')"; export STUB_PROJECT
write_pins 12 3 2; expect 1 "the A to B spelling is read" "only knows up to 11"
write_pins 11 3 2; expect 0 "the A to B spelling passes when the pin is served"
export STUB_PROJECT="$(latest 13)" STUB_PATCH="$(latest 3)" STUB_TIMELINE="$(latest 2)"
write_pins 13 3 2; expect 0 "latestPromptVersion equal to the pins passes" "project.generate pins 13, live knows up to 13"
write_pins 14 3 2; expect 1 "a pin ahead of latestPromptVersion fails" "only knows up to 13"

STUB_PROJECT='{"error":{"code":"UNSUPPORTED_PROMPT_VERSION","message":"Unsupported promptVersion.","requestId":"r"}}'
export STUB_PROJECT
write_pins 13 3 2; expect 3 "a rejection without the version fails" "cannot read the live project.generate version"
write_pins 13 4 2; expect 1 "a pin ahead wins over an unreadable reply" "patch.generate pins prompt version 4"
write_pins 13 3 2
STUB_CODE=200 expect 3 "an accepted probe fails" "HTTP 200"
STUB_PROJECT='<html>boom</html>'; export STUB_PROJECT
STUB_CODE=404 expect 3 "an unreadable reply fails" "HTTP 404"
# A spent trial does not clear by itself, so it must not skip the check on every release.
STUB_CODE=402 expect 3 "HTTP 402 with no version fails" "HTTP 402"
for code in 408 429 500 503; do
    STUB_CODE=$code expect 0 "HTTP $code with no version warns and skips" "::warning::"
done
STUB_FAIL=1 expect 0 "an unreachable service warns and skips" "::warning::"
echo 'nothing here' >"$SRC/Source/AI/RemoteProvider.cpp"; expect 2 "a pin missing from source is an error"

echo "$pass passed, $fail failed"
[ "$fail" -eq 0 ]
