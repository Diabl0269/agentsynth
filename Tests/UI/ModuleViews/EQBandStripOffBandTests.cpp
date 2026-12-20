// EQBandStripOffBandTests.cpp -- the band strip's chips for a band that is switched off but kept, Alt-click, the open
// chip's width and the buttons it hosts, and the solo that latches to its band.
#include "EQChipTestSupport.h"
#include "Modules/FX/ParametricEQModule.h"
#include "UI/ModuleViews/EQBandChip.h"
#include "UI/ModuleViews/EQBandStrip.h"
#include "UI/ModuleViews/EQCurveComponent.h"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace {

// Bands 0..7 on, spread across the spectrum, a strip wide enough for every chip in one row.
struct OffRig {
    OffRig() {
        for (int b = 0; b < 8; ++b) {
            eq.setBandFreq(b, 100.0f * std::pow(1.4f, (float)b));
            eq.setBandEnabled(b, true);
        }
        curve = std::make_unique<EQCurveComponent>(eq);
        curve->setBounds(0, 0, 480, 200);
        curve->timerCallback();
        strip = std::make_unique<synth::ui::EQBandStrip>(*curve);
        strip->setBounds(0, 0, 700, strip->heightForWidth(700));
        strip->completeGlideForTest();
    }
    synth::ui::EQBandChip* chip(int band) const { return synth::test::eqChipOf(*strip, band); }
    ParametricEQModule eq;
    std::unique_ptr<EQCurveComponent> curve;
    std::unique_ptr<synth::ui::EQBandStrip> strip;
};

bool hasBand(const std::vector<int>& bands, int band) {
    return std::find(bands.begin(), bands.end(), band) != bands.end();
}

} // namespace

// Regression test for FRO3063: a switched-off band's chip vanished when another band was selected
TEST(EQBandStripOffBand, SwitchedOffBandKeepsItsChipAfterAnotherIsSelected) {
    OffRig rig;
    rig.curve->setSelectedBand(2);
    ASSERT_TRUE(rig.curve->toggleSelectedBand()); // Return
    ASSERT_FALSE(rig.eq.isBandEnabled(2));
    rig.curve->setSelectedBand(5);
    rig.curve->timerCallback();
    rig.strip->completeGlideForTest();

    EXPECT_TRUE(hasBand(rig.strip->getChipBands(), 2)) << "the off band keeps its chip";
    ASSERT_NE(rig.chip(2), nullptr);
    EXPECT_FALSE(rig.chip(2)->isOn());
    EXPECT_TRUE(rig.chip(5)->isOn());
}

TEST(EQBandStripOffBand, AltClickOnAnUnselectedChipSwitchesItOffWithoutSelectingIt) {
    OffRig rig;
    rig.curve->setSelectedBand(2);
    auto* chip = rig.chip(5);
    ASSERT_NE(chip, nullptr);
    ASSERT_TRUE(chip->onAltClick);
    chip->onAltClick();
    EXPECT_FALSE(rig.eq.isBandEnabled(5));
    EXPECT_TRUE(rig.eq.isBandShown(5)) << "switched off, kept";
    EXPECT_EQ(rig.curve->getSelectedBand(), 2) << "the selection did not move";
    ASSERT_NE(rig.chip(5), nullptr);
    EXPECT_FALSE(rig.chip(5)->isOn());

    rig.chip(5)->onAltClick();
    EXPECT_TRUE(rig.eq.isBandEnabled(5)) << "Alt-click again switches it back on";
    EXPECT_EQ(rig.curve->getSelectedBand(), 2);
}

TEST(EQBandStripOffBand, TheSelectedChipIsOpenTheOthersAreClosedAndTheButtonsMoveWithTheSelection) {
    OffRig rig;
    rig.curve->setSelectedBand(1);
    rig.strip->completeGlideForTest();
    auto* first = rig.chip(1);
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(first->getWidth(), first->openWidth());
    EXPECT_GT(first->openWidth(), first->closedWidth());
    for (const int band : rig.strip->getChipBands())
        if (band != 1)
            EXPECT_EQ(rig.chip(band)->getWidth(), rig.chip(band)->closedWidth()) << "band " << band + 1;
    EXPECT_EQ(rig.strip->getPowerButton().getParentComponent(), first);
    EXPECT_EQ(rig.strip->getSoloButton().getParentComponent(), first);

    rig.curve->setSelectedBand(4);
    rig.strip->completeGlideForTest();
    EXPECT_EQ(rig.chip(1)->getWidth(), rig.chip(1)->closedWidth()) << "the old chip closes again";
    EXPECT_EQ(rig.chip(4)->getWidth(), rig.chip(4)->openWidth());
    EXPECT_EQ(rig.strip->getPowerButton().getParentComponent(), rig.chip(4));
    EXPECT_EQ(rig.strip->getSoloButton().getParentComponent(), rig.chip(4));
}

TEST(EQBandStripOffBand, TheSoloLatchesToItsBandAndEndsWhenAnotherIsSelected) {
    OffRig rig;
    rig.curve->setSelectedBand(1);
    ASSERT_TRUE(rig.curve->toggleSoloSelectedBand());
    EXPECT_EQ(rig.curve->getSoloBand(), 1);
    rig.curve->setSelectedBand(3);
    EXPECT_EQ(rig.curve->getSoloBand(), -1);
}

// Picking a band never resizes the strip (so never the card): its height already holds any one chip open, at every
// width, even with all 24 bands and the open chip pushing its row's last chip onto the next row.
TEST(EQBandStripOffBand, PickingAnyBandNeverChangesTheStripsHeightEvenWithTwentyFourBands) {
    ParametricEQModule eq;
    for (int b = 0; b < ParametricEQModule::kMaxBands; ++b) {
        eq.setBandFreq(b, 30.0f * std::pow(1.3f, (float)b));
        eq.setBandEnabled(b, true);
    }
    EQCurveComponent curve(eq);
    curve.setBounds(0, 0, 480, 200);
    curve.timerCallback();
    synth::ui::EQBandStrip strip(curve);
    for (int width = 200; width <= 700; width += 7) {
        curve.setSelectedBand(-1);
        strip.setBounds(0, 0, width, 400);
        strip.completeGlideForTest();
        const int height = strip.heightForWidth(width);
        for (int b = 0; b < ParametricEQModule::kMaxBands; ++b) {
            curve.setSelectedBand(b);
            curve.timerCallback();
            strip.completeGlideForTest();
            ASSERT_EQ(strip.heightForWidth(width), height) << "width " << width << ", band " << b + 1;
            int bottom = 0;
            for (const int band : strip.getChipBands())
                bottom = std::max(bottom, strip.getChip(band)->getBottom());
            ASSERT_LE(bottom, height) << "width " << width << ", band " << b + 1 << ": every chip fits the height";
        }
    }
}
