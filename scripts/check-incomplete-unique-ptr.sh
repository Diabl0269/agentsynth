#!/usr/bin/env bash
#
# check-incomplete-unique-ptr.sh -- catches on any machine what only GCC catches: a header member
# `std::unique_ptr<T> name = call();` (a default member initializer that calls something) where T is
# only forward-declared in that header. GCC builds the unique_ptr destructor for the call's temporary
# at the declaration and fails with "invalid application of 'sizeof' to incomplete type"; clang accepts
# it, so macOS and PR CI's clang legs pass (FRO2066, FRO2453). Make the pointer in the constructor
# (in the .cpp that sees the complete type) instead. A unique_ptr with a custom deleter (two template
# arguments) or one whose type the header defines itself is not flagged. Text scan, not a C++ parser.
#
# Usage: bash scripts/check-incomplete-unique-ptr.sh [root-dir]   (default: the repo; scans tracked *.h)

set -uo pipefail
root="${1:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
cd "$root" || exit 2
bad=0
scanned=0
while IFS= read -r header; do
    scanned=$((scanned + 1))
    while IFS= read -r hit; do
        type="$(printf '%s' "$hit" | sed -E 's/^[0-9]+:[[:space:]]*std::unique_ptr<([A-Za-z0-9_:]+)>.*/\1/')"
        short="${type##*::}"
        # Defined in this header: `struct T {`, `class T final :`, ... (a `;` straight after the name is a forward declaration).
        if grep -Eq "^[[:space:]]*(struct|class)[[:space:]]+${short}([[:space:]]+final)?[[:space:]]*(\{|:[^:])" "$header"; then continue; fi
        echo "check-incomplete-unique-ptr: $header:${hit%%:*}: '${short}' is not defined in this header; make the pointer in the constructor"
        bad=$((bad + 1))
    done < <(grep -nE '^[[:space:]]*std::unique_ptr<[A-Za-z0-9_:]+>[[:space:]]+[A-Za-z0-9_]+[[:space:]]*(=[[:space:]]*[A-Za-z_][A-Za-z0-9_:]*\(|\{[^}])' "$header" | grep -vE 'nullptr')
done < <(git ls-files '*.h' | grep -E '^(Source|Tests)/')
echo "check-incomplete-unique-ptr: $scanned headers scanned, $bad flagged"
[ "$bad" -eq 0 ]
