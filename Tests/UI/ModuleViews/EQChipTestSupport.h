#pragma once

#include "UI/ModuleViews/EQBandChip.h"
#include "UI/ModuleViews/EQBandStrip.h"
#include <gtest/gtest.h>

namespace synth::test {

/** The strip's chip for `band` (the + chip is band -1) as an EQBandChip, or null. */
inline synth::ui::EQBandChip* eqChipOf(const synth::ui::EQBandStrip& strip, int band) {
    return static_cast<synth::ui::EQBandChip*>(band < 0 ? strip.getAddChip() : strip.getChip(band));
}

/** What a click on a chip does (the chip's onPress; chips never set onClick). */
inline void pressEqChip(const synth::ui::EQBandStrip& strip, int band) {
    auto* chip = eqChipOf(strip, band);
    ASSERT_NE(chip, nullptr) << "no chip for band " << band;
    ASSERT_TRUE(chip->onPress) << "chip " << band << " has no onPress";
    chip->onPress();
}

} // namespace synth::test
