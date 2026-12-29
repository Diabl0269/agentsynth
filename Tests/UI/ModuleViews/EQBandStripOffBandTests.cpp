// EQBandStripOffBandTests.cpp -- the band strip's chips for a band that is switched off but kept, Alt-click, the open
// chip's width and the buttons it hosts, and the solo that latches to its band.
#include "../../TestWait.h"
#include "EQChipTestSupport.h"
#include "Modules/FX/ParametricEQModule.h"
#include "UI/ModuleViews/EQBandChip.h"
#include "UI/ModuleViews/EQBandStrip.h"
#include "UI/ModuleViews/EQCurveComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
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

// `bands` bands on, a strip placed at the card's width, nothing selected.
struct CrossRig {
    explicit CrossRig(int bands, int width = 536) {
        for (int b = 0; b < ParametricEQModule::kMaxBands; ++b) {
            eq.setBandFreq(b, 30.0f * std::pow(1.3f, (float)b));
            eq.setBandEnabled(b, b < bands);
        }
        curve = std::make_unique<EQCurveComponent>(eq);
        curve->setBounds(0, 0, 480, 200);
        curve->setSelectedBand(-1);
        curve->timerCallback();
        strip = std::make_unique<synth::ui::EQBandStrip>(*curve);
        strip->setRowsBounds({10, 10, width, strip->heightForWidth(width)});
        strip->completeGlideForTest();
    }
    void select(int band) {
        curve->setSelectedBand(band);
        curve->timerCallback();
        strip->completeGlideForTest();
    }
    synth::ui::EQBandChip* chip(int band) const { return synth::test::eqChipOf(*strip, band); }
    void hover(int band) {
        const auto at = chip(band)->getBounds().getCentre().toFloat();
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        strip->mouseMove(juce::MouseEvent(source, at, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, strip.get(),
                                          strip.get(), juce::Time(), at, juce::Time(), 1, false));
    }
    ParametricEQModule eq;
    std::unique_ptr<EQCurveComponent> curve;
    std::unique_ptr<synth::ui::EQBandStrip> strip;
};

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
// width, even with all 24 bands: every row keeps room for the open chip.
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
        strip.setRowsBounds({0, 0, width, 400});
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
            // Chip bounds are the strip's, whose rows start kCrossOverhang down.
            ASSERT_LE(bottom - synth::ui::EQBandStrip::kCrossOverhang, height)
                << "width " << width << ", band " << b + 1 << ": every chip fits the height";
        }
    }
}

// A pick opens one chip and closes another; no two chips ever cross on the way, on any frame, at any width.
TEST(EQBandStripOffBand, NoTwoChipsEverOverlapWhileAPickReflowsTheRows) {
    ParametricEQModule eq;
    for (int b = 0; b < 9; ++b) {
        eq.setBandFreq(b, 40.0f * std::pow(1.6f, (float)b));
        eq.setBandEnabled(b, true);
    }
    EQCurveComponent curve(eq);
    curve.setBounds(0, 0, 480, 200);
    curve.timerCallback();
    synth::ui::EQBandStrip strip(curve);
    strip.forceAnimateForTest(true);
    for (int width = 200; width <= 700; width += 9) {
        curve.setSelectedBand(-1);
        curve.timerCallback();
        strip.setBounds(0, 0, width, 400);
        strip.completeGlideForTest();
        for (int b = 0; b < 9; ++b) {
            curve.setSelectedBand(b);
            curve.timerCallback();
            for (int frame = 0; frame < 40; ++frame) {
                strip.stepGlideForTest(10.0);
                const auto bands = strip.getChipBands();
                for (size_t i = 0; i < bands.size(); ++i)
                    for (size_t j = i + 1; j < bands.size(); ++j)
                        ASSERT_FALSE(
                            strip.getChip(bands[i])->getBounds().intersects(strip.getChip(bands[j])->getBounds()))
                            << "width " << width << ", picking band " << b + 1 << ", frame " << frame << ": band "
                            << bands[i] + 1 << " crosses band " << bands[j] + 1 << " ("
                            << strip.getChip(bands[i])->getBounds().toString() << " / "
                            << strip.getChip(bands[j])->getBounds().toString() << ")";
            }
            strip.completeGlideForTest();
        }
    }
}

// A band whose cable lands on its chip: the strip marks that chip, and the chip cuts a card-coloured gap in its outline
// around the dot, closed, open or off.
TEST(EQBandStripOffBand, ABadgedChipCutsAGapInItsOutlineAroundTheDot) {
    OffRig rig;
    rig.strip->setBadgedBands({3, 5});
    ASSERT_NE(rig.chip(3), nullptr);
    EXPECT_TRUE(rig.chip(3)->hasCornerBadge());
    EXPECT_FALSE(rig.chip(2)->hasCornerBadge());
    rig.curve->setSelectedBand(5);
    rig.curve->timerCallback();
    rig.strip->completeGlideForTest();
    EXPECT_TRUE(rig.chip(5)->hasCornerBadge()) << "kept through a refresh";
    rig.curve->toggleBandOn(3); // band 4 off: a dashed chip
    rig.strip->completeGlideForTest();
    ASSERT_FALSE(rig.chip(3)->isOn());

    for (int band : {3, 5}) {
        auto* chip = rig.chip(band);
        const auto centre = chip->badgeCentre();
        EXPECT_TRUE(chip->getLocalBounds().toFloat().contains(centre)) << "the dot's centre is on the chip";
        // A software image: Windows' native one is Direct2D-backed and holds its pixels until the Graphics ends.
        juce::Image image(juce::Image::ARGB, chip->getWidth(), chip->getHeight(), true, juce::SoftwareImageType());
        {
            juce::Graphics g(image);
            chip->paintEntireComponent(g, true);
        }
        const auto at = image.getPixelAt(juce::roundToInt(centre.x), juce::roundToInt(centre.y));
        const auto surface = synth::theme::themeOf(*chip).colors.surface;
        EXPECT_EQ(at.getARGB(), surface.getARGB()) << "band " << band << ": the outline is cut around the dot";
    }
    rig.strip->setBadgedBands({});
    EXPECT_FALSE(rig.chip(3)->hasCornerBadge());
}

namespace {
juce::MouseEvent moveAt(juce::Component& on, juce::Point<float> at) {
    const auto now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(),
            at,
            {},
            0.0f,
            0.0f,
            0.0f,
            0.0f,
            0.0f,
            &on,
            &on,
            now,
            at,
            now,
            0,
            false};
}
} // namespace

// The open chip reads as three click targets: its number and glyph (the type menu) show a hover of their own, as the
// power and headphones buttons do; a closed chip keeps its whole-chip hover only.
TEST(EQBandStripOffBand, TheOpenChipsNumberAndGlyphShowTheirOwnHover) {
    OffRig rig;
    rig.curve->setSelectedBand(2);
    rig.curve->timerCallback();
    rig.strip->completeGlideForTest();
    auto* chip = rig.chip(2);
    ASSERT_NE(chip, nullptr);
    ASSERT_GE(chip->openness(), 1.0f);
    const float mid = (float)chip->getHeight() * 0.5f;
    chip->mouseMove(moveAt(*chip, {12.0f, mid})); // over the number
    EXPECT_TRUE(chip->isTypeHovered());
    const auto power = rig.strip->getPowerButton().getBounds().getCentre().toFloat();
    chip->mouseMove(moveAt(*chip, power));
    EXPECT_FALSE(chip->isTypeHovered()) << "the power slot is its own target";
    chip->mouseMove(moveAt(*chip, {12.0f, mid}));
    chip->mouseExit(moveAt(*chip, {-5.0f, mid}));
    EXPECT_FALSE(chip->isTypeHovered());

    auto* closed = rig.chip(4);
    closed->mouseMove(moveAt(*closed, {12.0f, mid}));
    EXPECT_FALSE(closed->isTypeHovered()) << "a closed chip keeps its whole-chip hover";
}

// Regression test for FRO3079: opening a chip sent another chip up or down a row
TEST(EQBandStripRows, NoChipChangesRowWhicheverChipIsOpen) {
    for (const int bands : {9, 10, 11, 24})
        for (int width = 200; width <= 700; width += 7) {
            CrossRig rig(bands, width);
            std::map<int, int> rows;
            for (int b = 0; b < bands; ++b)
                rows[b] = rig.chip(b)->getY();
            const int height = rig.strip->heightForWidth(width);
            for (int open = 0; open < bands; ++open) {
                rig.select(open);
                EXPECT_EQ(rig.strip->heightForWidth(width), height);
                for (int b = 0; b < bands; ++b)
                    ASSERT_EQ(rig.chip(b)->getY(), rows[b])
                        << bands << " bands, width " << width << ", band " << open + 1 << " open, chip " << b + 1;
                ASSERT_LE(rig.chip(open)->getRight(), rig.strip->getWidth()) << "the open chip stays inside";
            }
        }
}

TEST(EQBandStripRows, NineBandsStillSitOnOneRowAtTheCardsWidth) {
    CrossRig rig(9);
    for (int b = 0; b < 9; ++b) {
        rig.select(b);
        EXPECT_EQ(rig.strip->heightForWidth(536), 22);
        EXPECT_LT(rig.chip(b)->getRight(), rig.strip->getAddChip()->getX());
    }
}

TEST(EQBandStripCross, ShowsOnTheHoveredChipWholeAndNeverOnThePlusChip) {
    CrossRig rig(5);
    auto& cross = rig.strip->getDeleteCross();
    EXPECT_FALSE(cross.isVisible());
    rig.hover(0);
    ASSERT_TRUE(cross.isVisible());
    EXPECT_EQ(cross.getPosition(), rig.chip(0)->getPosition().translated(-4, -4));
    EXPECT_TRUE(rig.strip->getLocalBounds().contains(cross.getBounds())) << "not clipped, even on the first chip";
    rig.hover(-1);
    EXPECT_FALSE(cross.isVisible());
}

TEST(EQBandStripCross, AClickDeletesExactlyThatBandAsOneUndoStep) {
    CrossRig rig(5);
    int steps = 0;
    rig.curve->onGestureStart = [&steps] { ++steps; };
    rig.select(1);
    rig.hover(3);
    rig.strip->getDeleteCross().triggerClick();
    synth::test::waitUntil([&] { return !rig.eq.isBandEnabled(3); });
    EXPECT_FALSE(rig.eq.isBandShown(3));
    EXPECT_EQ(rig.eq.getEnabledBandCount(), 4);
    EXPECT_EQ(rig.curve->getSelectedBand(), 1) << "the selection stays";
    EXPECT_EQ(steps, 1);
}

TEST(EQBandStripCross, StaysAwayWhileTheChipsSlideSoADoubleClickDeletesOneBand) {
    CrossRig rig(5);
    rig.strip->forceAnimateForTest(true);
    rig.hover(2);
    rig.strip->getDeleteCross().triggerClick();
    synth::test::waitUntil([&] { return !rig.eq.isBandEnabled(2); });
    rig.curve->timerCallback();
    ASSERT_TRUE(rig.strip->isGlideAnimatingForTest());
    EXPECT_FALSE(rig.strip->getDeleteCross().isVisible());
}

TEST(EQBandStripCross, ADoubleClickOnAChipDoesNotDeleteIt) {
    CrossRig rig(5);
    auto* chip = rig.chip(2);
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    static_cast<juce::Component*>(chip)->mouseDoubleClick(
        juce::MouseEvent(source, {20.0f, 10.0f}, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                         chip, chip, juce::Time(), {20.0f, 10.0f}, juce::Time(), 2, false));
    synth::test::flushMessageQueue();
    EXPECT_TRUE(rig.eq.isBandEnabled(2));
}

TEST(EQBandStripCross, FocusOnAChipShowsItsCross) {
    CrossRig rig(5);
    juce::Component parent;
    parent.setBounds(0, 0, 600, 200);
    parent.addAndMakeVisible(*rig.strip);
    parent.addToDesktop(0);
    parent.setVisible(true);
    rig.chip(3)->grabKeyboardFocus();
    if (rig.chip(3)->hasKeyboardFocus(false)) {
        auto& cross = rig.strip->getDeleteCross();
        EXPECT_TRUE(cross.isVisible());
        EXPECT_EQ(cross.getTitle(), "Delete band 4");
        EXPECT_FALSE(cross.getWantsKeyboardFocus()) << "Delete on the chip is the keyboard path";
    }
    parent.removeFromDesktop();
}

// A switched-off chip's dashed outline fits a whole number of dash periods around the closed path, so the seam
// where the path closes is a dash, not a longer gap. Checked on the real rounded outline at chip sizes, two-digit bands
// included (their chip is wider), and the pattern keeps the dash-to-gap ratio.
TEST(EQBandStripOffBand, TheDashedOutlineFitsAWholeNumberOfPeriodsAroundTheChip) {
    for (int w = 24; w <= 260; w += 7) {
        for (int h = 14; h <= 30; h += 4) {
            juce::Path outline;
            outline.addRoundedRectangle(0.5f, 0.5f, (float)w, (float)h, (float)h * 0.5f);
            const float length = outline.getLength();
            const auto [on, off] = synth::ui::eqChipDashPattern(length);
            const float periods = length / (on + off);
            EXPECT_NEAR(periods, std::round(periods), 1e-3f) << "w=" << w << " h=" << h;
            EXPECT_NEAR(on / off, 3.0f / 2.5f, 1e-3f) << "w=" << w << " h=" << h;
            EXPECT_GT(on, 0.0f);
            EXPECT_GT(off, 0.0f);
        }
    }
}
