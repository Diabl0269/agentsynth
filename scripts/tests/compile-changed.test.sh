#!/bin/bash
# Tests for scripts/lib/compile-changed.py: which changed files it compiles and which it skips.
set -euo pipefail
SCRIPT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../lib" && pwd)/compile-changed.py"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/compile-changed.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
fails=0
check() { # name, wanted exit code, wanted text, file
    local out rc=0
    out="$(cd "$WORK" && python3 "$SCRIPT" --build build "$4" 2>&1)" || rc=$?
    if [ "$rc" -eq "$2" ] && [[ "$out" == *"$3"* ]]; then echo "PASS: $1"; else
        echo "FAIL: $1 (exit $rc, wanted $2 and '$3')"; echo "$out"; fails=1; fi
}

mkdir -p "$WORK/build/CMakeFiles/Built.dir"
touch "$WORK/build/CMakeFiles/Built.dir/other.cpp.o"
echo 'int fine() { return 1; }' > "$WORK/good.cpp"
echo 'int broken() { return missing; }' > "$WORK/bad.cpp"
echo 'int broken() { return missing; }' > "$WORK/unbuilt.cpp"
echo 'namespace BinaryData {} int icon() { return BinaryData::new_svg; }' > "$WORK/asset.cpp"
echo 'namespace BinaryData {} int icon() { return BinaryData::new_svg + missing; }' > "$WORK/assetbad.cpp"
python3 - "$WORK" <<'PY'
import json, sys
work = sys.argv[1]
entries = [{"directory": work + "/build", "file": f"{work}/{name}.cpp", "output": f"CMakeFiles/{target}.dir/{name}.cpp.o",
            "command": f"c++ -c {work}/{name}.cpp -o CMakeFiles/{target}.dir/{name}.cpp.o"}
           for name, target in (("good", "Built"), ("bad", "Built"), ("asset", "Built"), ("assetbad", "Built"), ("unbuilt", "NeverBuilt"))]
json.dump(entries, open(work + "/build/compile_commands.json", "w"))
PY

check "a file that compiles is ok" 0 "ok good.cpp" good.cpp
check "a broken file with no object of its own still fails" 1 "bad.cpp does not compile" bad.cpp
check "a target never built here is skipped" 0 "skip unbuilt.cpp" unbuilt.cpp
check "an asset not embedded yet is left to the full build" 0 "skip asset.cpp" asset.cpp
check "a missing asset does not hide another error" 1 "assetbad.cpp does not compile" assetbad.cpp
exit "$fails"
