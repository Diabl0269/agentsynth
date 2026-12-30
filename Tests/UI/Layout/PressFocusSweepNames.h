#pragma once

// PressFocusSweepNames.h -- the rows of the press-focus table (PressFocusSweep.h), one per surface that keeps a
// keyboard cursor of its own. The registry test in PressFocusSweepTests.cpp checks that each is run and that every
// file that paints such a cursor names one.
namespace synth::test::press_focus {

inline constexpr const char* kRows[] = {
    "step grid cell",       "step grid page",
    "drum pattern slot",    "shape key strip",
    "wavetable frame",      "harmonic bar",
    "drum grid cell",       "drum row name",
    "drum hit lane",        "lane chip",
    "curve point",          "morph map dot",
    "chat name link",       "key ring stop",
    "track header",         "automation lane header",
    "automation lane chip", "automation lane point",
    "modulator row",        "take header",
    "piano roll note",      "mixer insert row",
    "mixer send row",       "mixer EQ row",
    "mixer output row",     "mixer loudness cell",
    "all EQs row",          "mixer channel row",
    "mixer channel eye",    "library row",
    "app toolbar",          "canvas toolbar",
};

} // namespace synth::test::press_focus
