#!/usr/bin/env bash
#
# Unit tests for scripts/write-build-commit.sh: the key it writes, the commit it keeps beside the bundle, and --restore
# after a CMake regenerate has copied a plist without the key over the bundle's. Needs PlistBuddy (macOS); skips
# elsewhere.
#
# Usage: bash scripts/tests/write-build-commit.test.sh

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SCRIPT="$SCRIPT_DIR/scripts/write-build-commit.sh"
if [ ! -x /usr/libexec/PlistBuddy ]; then
    echo "write-build-commit.test: no PlistBuddy, skipping"
    exit 0
fi
WORK="$(mktemp -d "${TMPDIR:-/tmp}/write-build-commit.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

pass=0
fail=0
check() { # name, condition result
    if [ "$2" = 0 ]; then pass=$((pass + 1)); else fail=$((fail + 1)); echo "FAIL: $1"; fi
}

APP="$WORK/Agent Synth.app"
mkdir -p "$APP/Contents"
PLAIN='<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><dict><key>CFBundleName</key><string>Agent Synth</string></dict></plist>'
echo "$PLAIN" >"$APP/Contents/Info.plist"
key() { /usr/libexec/PlistBuddy -c "Print :BuildCommit" "$APP/Contents/Info.plist" 2>/dev/null; }

bash "$SCRIPT" "$APP" "$SCRIPT_DIR" >/dev/null
written="$(key)"
[ -n "$written" ]; check "writes BuildCommit" $?
[ "$(cat "$APP.build-commit")" = "$written" ]; check "keeps the commit beside the bundle" $?

bash "$SCRIPT" --restore "$APP" >/dev/null
[ "$(key)" = "$written" ]; check "--restore leaves a bundle that has its key alone" $?

echo "$PLAIN" >"$APP/Contents/Info.plist" # what a CMake regenerate does
bash "$SCRIPT" --restore "$APP" >/dev/null
[ "$(key)" = "$written" ]; check "--restore puts the kept commit back" $?

rm -f "$APP.build-commit"
echo "$PLAIN" >"$APP/Contents/Info.plist"
bash "$SCRIPT" --restore "$APP" >/dev/null 2>&1
[ $? = 2 ]; check "--restore with nothing kept exits 2" $?

echo "write-build-commit.test: $pass passed, $fail failed"
[ "$fail" = 0 ]
