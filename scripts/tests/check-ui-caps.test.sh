#!/usr/bin/env bash
#
# Guard + unit tests for scripts/check-ui-caps.sh.
#
# THE RULE. UI text is never written in ALL CAPS: no toUpperCase() in Source/UI, and no string literal
# there with a 4+ letter capitals word that is not a known abbreviation (MIDI, ADSR, ...). Text that is
# not UI (a hex colour code) opts out with a trailing `// not-ui-text: <reason>` marker.
#
# The same script also rejects the default theme's accent/text colour written as a literal outside
# Source/UI/Theme/ (a fallback must go through synth::theme::themeOf); `// not-fallback: <reason>`
# marks a fixed product colour. A static juce::Font/FontOptions/Typeface::Ptr object is rejected too
# (it aborts the process at exit); `// static-font-ok: <reason>` opts out. Comments are exempt. Runs in the Lint job: no compiler, ~1 s.
#
# Usage: bash scripts/tests/check-ui-caps.test.sh

set -uo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
CHECK="$REPO_ROOT/scripts/check-ui-caps.sh"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/check-ui-caps.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

pass=0
fail=0

check() { # check <name> <what-is-being-compared> <actual> <expected>
    if [ "$3" = "$4" ]; then
        printf 'ok    %s\n' "$1"
        pass=$((pass + 1))
    else
        printf 'FAIL  %s\n      %s: expected %q, got %q\n' "$1" "$2" "$4" "$3"
        fail=$((fail + 1))
    fi
}

# flagged <file> -> "yes" when the check reports that fixture, "no" when it is clean.
flagged() {
    if bash "$CHECK" "$1" >/dev/null 2>&1; then echo "no"; else echo "yes"; fi
}

fixture() { # fixture <name> <content>
    printf '%s\n' "$2" >"$WORK/$1"
    echo "$WORK/$1"
}

# --- what must be FLAGGED ------------------------------------------------------------------
check "toUpperCase() is flagged" "verdict" \
    "$(flagged "$(fixture a.cpp 'g.drawText(name.toUpperCase(), r, j);')")" "yes"
check "a caps literal is flagged" "verdict" \
    "$(flagged "$(fixture b.cpp 'g.drawText("MODULATION MATRIX", r, j);')")" "yes"
check "a caps word inside a longer literal is flagged" "verdict" \
    "$(flagged "$(fixture c.h 'label.setText("Patch REJECTED: no", n);')")" "yes"
check "a caps literal below a comment line is flagged" "verdict" \
    "$(flagged "$(fixture d.cpp $'// MIDI\nauto s = juce::String("EXPAND ALL");')")" "yes"
check "a marker without a reason does not exempt" "verdict" \
    "$(flagged "$(fixture e.cpp 'auto s = x.toUpperCase(); // not-ui-text:')")" "yes"
check "a caps literal after a closed block comment is flagged" "verdict" \
    "$(flagged "$(fixture f.cpp $'/* MIDI */\nauto s = juce::String("SOURCE");')")" "yes"

# --- what must NOT be flagged --------------------------------------------------------------
check "the opt-out marker exempts toUpperCase()" "verdict" \
    "$(flagged "$(fixture g.cpp 'auto hex = s.toUpperCase(); // not-ui-text: hex colour code')")" "no"
check "the opt-out marker exempts a caps literal" "verdict" \
    "$(flagged "$(fixture h.cpp 'auto t = juce::String("TITLE"); // not-ui-text: pending de-cap')")" "no"
check "known abbreviations pass" "verdict" \
    "$(flagged "$(fixture i.cpp 'auto s = juce::String("MIDI Learn: ADSR, JSON and NRPN");')")" "no"
check "normal case passes" "verdict" \
    "$(flagged "$(fixture j.cpp 'g.drawText("Modulation Matrix", r, j);')")" "no"
check "a comment mentioning caps and toUpperCase() passes" "verdict" \
    "$(flagged "$(fixture k.cpp $'// was COLLAPSE ALL via toUpperCase()\n/* EXPAND ALL */\nint x = 0;')")" "no"
check "an identifier in capitals (not a literal) passes" "verdict" \
    "$(flagged "$(fixture l.cpp 'constexpr int MAXIMUM_ROWS = 4;')")" "no"
check "short capitals words (3 letters) pass" "verdict" \
    "$(flagged "$(fixture m.cpp 'auto s = juce::String("ATK DEC SUS REL");')")" "no"

# --- default-theme colour literals (outside Source/UI/Theme) ----------------------------------
check "the default accent literal is flagged" "verdict" \
    "$(flagged "$(fixture n.cpp 'auto a = lf ? lf->getTheme().colors.accent : juce::Colour(0xff00D1FF);')")" "yes"
check "the default text literal is flagged, in any case" "verdict" \
    "$(flagged "$(fixture o.h 'juce::Colour text{0xffeaeef3};')")" "yes"
check "a not-fallback marker exempts a product colour" "verdict" \
    "$(flagged "$(fixture p.cpp 'juce::Colour k{0xff00D1FF}; // not-fallback: fixed brand colour')")" "no"
check "a not-fallback marker without a reason does not exempt" "verdict" \
    "$(flagged "$(fixture q.cpp 'juce::Colour k{0xff00D1FF}; // not-fallback:')")" "yes"
check "the literal in a comment passes" "verdict" \
    "$(flagged "$(fixture r.cpp '// was 0xff00D1FF before the theme lookup')")" "no"
mkdir -p "$WORK/Source/UI/Theme"
printf '%s\n' 'juce::Colour accent{0xff00D1FF};' >"$WORK/Source/UI/Theme/Theme.h"
check "the Theme directory may hold the literals" "verdict" "$(flagged "$WORK/Source/UI/Theme/Theme.h")" "no"
check "a longer hex number is not the literal" "verdict" \
    "$(flagged "$(fixture s.cpp 'auto c = 0xff00D1FF00;')")" "no"

# --- static font objects (abort at exit) ----------------------------------------------------
check "a function-local static const Font is flagged" "verdict" \
    "$(flagged "$(fixture t.cpp 'void f() { static const juce::Font f(14.0f); }')")" "yes"
check "a namespace-scope static FontOptions is flagged" "verdict" \
    "$(flagged "$(fixture u.cpp 'static juce::FontOptions o;')")" "yes"
check "a static Typeface::Ptr is flagged" "verdict" \
    "$(flagged "$(fixture u2.cpp 'static juce::Typeface::Ptr face = load();')")" "yes"
check "a static Font without the juce:: prefix is flagged" "verdict" \
    "$(flagged "$(fixture u3.cpp 'static Font f{14.0f};')")" "yes"
check "a namespace-scope const Font without the word static is flagged" "verdict" \
    "$(flagged "$(fixture u4.cpp $'namespace {\nconst juce::Font kTitleFont(13.0f, juce::Font::bold);\n}')")" "yes"
check "a namespace-scope FontOptions with braces is flagged" "verdict" \
    "$(flagged "$(fixture u5.cpp 'juce::FontOptions kBody{12.0f};')")" "yes"
check "a free function or member definition returning Font passes" "verdict" \
    "$(flagged "$(fixture u6.cpp $'juce::Font titleFont(float height) { return {}; }\njuce::Font Card::bodyFont() const { return {}; }\nconst juce::Font& Card::ref() const;')")" "no"
check "an indented local Font passes" "verdict" \
    "$(flagged "$(fixture u7.cpp $'void f() {\n    const juce::Font font(12.0f);\n}')")" "no"
check "a static member function returning Font passes" "verdict" \
    "$(flagged "$(fixture v.h $'static juce::Font uiFont(float height);\nstatic juce::Typeface::Ptr get() { return p; }')")" "no"
check "the static-font-ok marker exempts" "verdict" \
    "$(flagged "$(fixture w.cpp 'static const juce::Font f(14.0f); // static-font-ok: leaked on purpose')")" "no"
check "a static-font-ok marker without a reason does not exempt" "verdict" \
    "$(flagged "$(fixture w2.cpp 'static const juce::Font f(14.0f); // static-font-ok:')")" "yes"
check "a commented-out static Font passes" "verdict" \
    "$(flagged "$(fixture x.cpp $'// static const juce::Font f(14.0f);\n/* static juce::FontOptions o; */')")" "no"

# --- the real thing: the repo's own Source/UI tree must be clean ---------------------------
output="$(bash "$CHECK" "$REPO_ROOT/Source/UI" 2>&1)"
status=$?
if [ "$status" -ne 0 ]; then
    printf 'FAIL  Source/UI contains all-caps UI text or a default-theme colour literal\n\n%s\n\n' "$output"
    fail=$((fail + 1))
else
    printf 'ok    Source/UI has no all-caps UI text or default-theme colour literal\n'
    pass=$((pass + 1))
fi

printf '\n%s passed, %s failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]
