// EQCurveTests.cpp
// Tests for the Parametric EQ visualiser, its interaction model, and the axis maths it shares
// with FrequencyResponseComponent:
//   • synth::ui::FrequencyGrid — log-frequency and dB mappings, their inverses, label formatting
//   • FrequencyResponseComponent's public statics still agree with the shared grid after the
//     mapping code was hoisted out of it
//   • EQCurveComponent — coordinate mapping, hit-testing, and the add/remove/drag/scroll gestures
//     (exercised through the same methods the mouse handlers call)
//   • EQCurveComponent / EQWindow — paint smoke tests including the empty state and FFT overlay

#include "../Graph/Snapshots/SnapshotsCardRig.h"
#include "EqControlsRig.h"
#include "Modules/FX/ParametricEQModule.h"
#include "Modules/Snapshots/RestingValue.h"
#include "UI/ModuleViews/EQCurveComponent.h"
#include "UI/ModuleViews/EQWindow.h"
#include "UI/ModuleViews/FrequencyGrid.h"
#include "UI/ModuleViews/FrequencyResponseComponent.h"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <set>

using synth::ui::FrequencyGrid;

namespace {

constexpr int kCurveWidth = 400;
constexpr int kCurveHeight = 180;

// True if the image has at least one non-transparent pixel.
bool hasOpaquePixel(const juce::Image& img) {
    for (int y = 0; y < img.getHeight(); ++y)
        for (int x = 0; x < img.getWidth(); ++x)
            if (img.getPixelAt(x, y).getAlpha() > 0)
                return true;
    return false;
}

void paintInto(EQCurveComponent& comp, int w = kCurveWidth, int h = kCurveHeight) {
    comp.setBounds(0, 0, w, h);
    // SoftwareImageType(): on Windows the default (native) image type is Direct2D-backed, and
    // painting into it then reading pixels back on a GPU-less CI runner yields an all-zero image
    // Force a software-backed bitmap so getPixelAt() reads what paint() actually drew.
    juce::Image img(juce::Image::ARGB, std::max(1, w), std::max(1, h), true, juce::SoftwareImageType());
    juce::Graphics g(img);
    EXPECT_NO_THROW(comp.paint(g));
    if (w > 0 && h > 0)
        EXPECT_TRUE(hasOpaquePixel(img)) << "painted image should have at least one opaque pixel";
}

} // namespace

// ---------------------------------------------------------------------------
// FrequencyGrid — frequency axis
// ---------------------------------------------------------------------------

TEST(FrequencyGridTest, FreqToXSpansTheFullWidth) {
    constexpr float w = 400.0f;
    EXPECT_NEAR(FrequencyGrid::freqToX(FrequencyGrid::kMinFreq, w), 0.0f, 0.01f);
    EXPECT_NEAR(FrequencyGrid::freqToX(FrequencyGrid::kMaxFreq, w), w, 0.01f);
}

TEST(FrequencyGridTest, FreqToXIsLogarithmic) {
    constexpr float w = 400.0f;
    // Equal frequency ratios must map to equal pixel distances on a log axis.
    const float d1 = FrequencyGrid::freqToX(200.0f, w) - FrequencyGrid::freqToX(20.0f, w);
    const float d2 = FrequencyGrid::freqToX(2000.0f, w) - FrequencyGrid::freqToX(200.0f, w);
    const float d3 = FrequencyGrid::freqToX(20000.0f, w) - FrequencyGrid::freqToX(2000.0f, w);
    EXPECT_NEAR(d1, d2, 0.01f);
    EXPECT_NEAR(d2, d3, 0.01f);
}

TEST(FrequencyGridTest, FreqToXIsMonotonic) {
    constexpr float w = 512.0f;
    float previous = -1.0f;
    for (float freq = 20.0f; freq <= 20000.0f; freq *= 1.3f) {
        const float x = FrequencyGrid::freqToX(freq, w);
        EXPECT_GT(x, previous) << "at " << freq << " Hz";
        previous = x;
    }
}

TEST(FrequencyGridTest, XToFreqInvertsFreqToX) {
    constexpr float w = 400.0f;
    for (float freq : {20.0f, 100.0f, 440.0f, 1000.0f, 7500.0f, 20000.0f}) {
        const float roundTripped = FrequencyGrid::xToFreq(FrequencyGrid::freqToX(freq, w), w);
        EXPECT_NEAR(roundTripped, freq, freq * 0.001f) << "at " << freq << " Hz";
    }
}

TEST(FrequencyGridTest, XToFreqHandlesZeroWidth) {
    EXPECT_FLOAT_EQ(FrequencyGrid::xToFreq(10.0f, 0.0f), FrequencyGrid::kMinFreq);
    EXPECT_FLOAT_EQ(FrequencyGrid::xToFreq(10.0f, -5.0f), FrequencyGrid::kMinFreq);
}

TEST(FrequencyGridTest, IndexToFreqSpansTheAxisAndIsMonotonic) {
    constexpr int numPoints = 256;
    EXPECT_NEAR(FrequencyGrid::indexToFreq(0, numPoints), FrequencyGrid::kMinFreq, 0.01f);
    EXPECT_NEAR(FrequencyGrid::indexToFreq(numPoints - 1, numPoints), FrequencyGrid::kMaxFreq, 1.0f);

    float previous = 0.0f;
    for (int i = 0; i < numPoints; ++i) {
        const float freq = FrequencyGrid::indexToFreq(i, numPoints);
        EXPECT_GT(freq, previous) << "index " << i;
        previous = freq;
    }
}

TEST(FrequencyGridTest, IndexToFreqHandlesDegenerateCounts) {
    EXPECT_FLOAT_EQ(FrequencyGrid::indexToFreq(0, 1), FrequencyGrid::kMinFreq);
    EXPECT_FLOAT_EQ(FrequencyGrid::indexToFreq(0, 0), FrequencyGrid::kMinFreq);
}

// ---------------------------------------------------------------------------
// FrequencyGrid — dB axis
// ---------------------------------------------------------------------------

TEST(FrequencyGridTest, DbToYPutsMaxAtTopAndMinAtBottom) {
    constexpr float h = 120.0f;
    EXPECT_NEAR(FrequencyGrid::dbToY(30.0f, h, -30.0f, 30.0f), 0.0f, 0.01f);
    EXPECT_NEAR(FrequencyGrid::dbToY(-30.0f, h, -30.0f, 30.0f), h, 0.01f);
    // A symmetric window puts 0 dB exactly halfway down.
    EXPECT_NEAR(FrequencyGrid::dbToY(0.0f, h, -30.0f, 30.0f), h * 0.5f, 0.01f);
}

TEST(FrequencyGridTest, DbToYIsMonotonicDownwards) {
    constexpr float h = 200.0f;
    float previous = -1.0f;
    for (float db = 50.0f; db >= -40.0f; db -= 5.0f) {
        const float y = FrequencyGrid::dbToY(db, h, -40.0f, 50.0f);
        EXPECT_GT(y, previous) << "at " << db << " dB";
        previous = y;
    }
}

TEST(FrequencyGridTest, YToDbInvertsDbToY) {
    constexpr float h = 130.0f;
    for (float db : {-30.0f, -12.0f, 0.0f, 6.0f, 30.0f}) {
        const float roundTripped = FrequencyGrid::yToDb(FrequencyGrid::dbToY(db, h, -30.0f, 30.0f), h, -30.0f, 30.0f);
        EXPECT_NEAR(roundTripped, db, 0.01f) << "at " << db << " dB";
    }
}

TEST(FrequencyGridTest, YToDbHandlesZeroHeight) {
    EXPECT_FLOAT_EQ(FrequencyGrid::yToDb(5.0f, 0.0f, -30.0f, 30.0f), 30.0f);
}

// ---------------------------------------------------------------------------
// FrequencyGrid — labels and peak finding
// ---------------------------------------------------------------------------

TEST(FrequencyGridTest, FormatHzLabel) {
    EXPECT_EQ(FrequencyGrid::formatHzLabel(100.0f), "100Hz");
    EXPECT_EQ(FrequencyGrid::formatHzLabel(999.0f), "999Hz");
    EXPECT_EQ(FrequencyGrid::formatHzLabel(1000.0f), "1kHz");
    EXPECT_EQ(FrequencyGrid::formatHzLabel(1500.0f), "1.5kHz");
    EXPECT_EQ(FrequencyGrid::formatHzLabel(10000.0f), "10kHz");
}

TEST(FrequencyGridTest, FindPeakBin) {
    const float mags[] = {0.1f, 0.4f, 0.9f, 0.3f};
    EXPECT_EQ(FrequencyGrid::findPeakBin(mags, 4), 2);
    // Ties resolve to the first occurrence.
    const float tied[] = {0.5f, 0.5f};
    EXPECT_EQ(FrequencyGrid::findPeakBin(tied, 2), 0);
    EXPECT_EQ(FrequencyGrid::findPeakBin(mags, 0), -1);
    EXPECT_EQ(FrequencyGrid::findPeakBin(nullptr, 4), -1);
}

// ---------------------------------------------------------------------------
// The two visualisers agree with the shared grid
// ---------------------------------------------------------------------------

TEST(FrequencyGridTest, FilterViewStaticsDelegateToTheSharedGrid) {
    constexpr float w = 400.0f;
    constexpr float h = 200.0f;
    for (float freq : {20.0f, 440.0f, 5000.0f, 20000.0f})
        EXPECT_FLOAT_EQ(FrequencyResponseComponent::freqToXStatic(freq, w), FrequencyGrid::freqToX(freq, w));
    for (float db : {-40.0f, 0.0f, 20.0f, 50.0f})
        EXPECT_FLOAT_EQ(
            FrequencyResponseComponent::dbToYStatic(db, h),
            FrequencyGrid::dbToY(db, h, FrequencyResponseComponent::minDb, FrequencyResponseComponent::maxDb));
    EXPECT_EQ(FrequencyResponseComponent::formatHzLabel(1500.0f), FrequencyGrid::formatHzLabel(1500.0f));
}

TEST(EQCurveTest, StaticsUseASymmetricThirtyDbWindow) {
    constexpr float h = 130.0f;
    EXPECT_FLOAT_EQ(EQCurveComponent::minDb, -30.0f);
    EXPECT_FLOAT_EQ(EQCurveComponent::maxDb, 30.0f);
    // 0 dB is the visual centre — that is what makes boosts and cuts read symmetrically.
    EXPECT_NEAR(EQCurveComponent::dbToYStatic(0.0f, h), h * 0.5f, 0.01f);
    EXPECT_NEAR(EQCurveComponent::dbToYStatic(30.0f, h), 0.0f, 0.01f);
    EXPECT_NEAR(EQCurveComponent::dbToYStatic(-30.0f, h), h, 0.01f);
    EXPECT_FLOAT_EQ(EQCurveComponent::freqToXStatic(1000.0f, 400.0f), FrequencyGrid::freqToX(1000.0f, 400.0f));
}

// ---------------------------------------------------------------------------
// EQCurveComponent — coordinate mapping against its own bounds
// ---------------------------------------------------------------------------

TEST(EQCurveTest, SpectrumIsOnByDefaultSoTheCurveHasABackdrop) {
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    EXPECT_TRUE(comp.getShowSpectrum());
    comp.setShowSpectrum(false);
    EXPECT_FALSE(comp.getShowSpectrum());
}

TEST(EQCurveTest, FreqAtXAndGainAtYInvertTheDrawingTransform) {
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);

    for (float freq : {50.0f, 440.0f, 1000.0f, 9000.0f}) {
        const float x = comp.xForFreq(freq);
        EXPECT_NEAR(comp.freqAtX(x), freq, freq * 0.002f) << "at " << freq << " Hz";
    }
    for (float db : {-18.0f, -6.0f, 0.0f, 6.0f, 18.0f}) {
        const float y = comp.yForDb(db);
        EXPECT_NEAR(comp.gainAtY(y), db, 0.05f) << "at " << db << " dB";
    }
}

TEST(EQCurveTest, GainAtYClampsToTheBandGainRange) {
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);
    // The ±30 dB window is wider than the ±24 dB parameter range, so the top of the view must
    // clamp rather than asking for a gain the parameter cannot hold.
    EXPECT_FLOAT_EQ(comp.gainAtY(0.0f), ParametricEQModule::kMaxGainDb);
    EXPECT_FLOAT_EQ(comp.gainAtY((float)kCurveHeight), -ParametricEQModule::kMaxGainDb);
}

// ---------------------------------------------------------------------------
// EQCurveComponent — add / remove / drag / scroll
// ---------------------------------------------------------------------------

TEST(EQCurveInteraction, AddPointEnablesTheBandAtTheClickedPosition) {
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);
    ASSERT_EQ(eq.getEnabledBandCount(), 0);

    const float x = comp.xForFreq(2000.0f);
    const float y = comp.yForDb(6.0f);
    const int band = comp.addPointAt({x, y});

    ASSERT_GE(band, 0);
    EXPECT_TRUE(eq.isBandEnabled(band));
    EXPECT_EQ(eq.getEnabledBandCount(), 1);
    EXPECT_EQ(comp.getSelectedBand(), band);

    const auto bands = eq.getBandSnapshots();
    EXPECT_NEAR(bands[(size_t)band].freqHz, 2000.0f, 30.0f);
    EXPECT_NEAR(bands[(size_t)band].gainDb, 6.0f, 0.3f);
    EXPECT_NEAR(bands[(size_t)band].q, ParametricEQModule::kDefaultQ, 0.01f);
}

TEST(EQCurveInteraction, AddPointPicksTheSlotMatchingTheClickedFrequency) {
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);

    const float lowX = comp.xForFreq(60.0f);
    EXPECT_EQ(comp.addPointAt({lowX, (float)kCurveHeight * 0.5f}), 0) << "a low click should take the low shelf";

    const float highX = comp.xForFreq(14000.0f);
    EXPECT_EQ(comp.addPointAt({highX, (float)kCurveHeight * 0.5f}), 3) << "a high click should take the high shelf";
}

// A band asked for at one frequency is a Bell even where a click would take a home shelf.
TEST(EQCurveInteraction, AddBellIsABellInAShelfsHomeSlotToo) {
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);

    const int low = comp.addBellAt(60.0f);
    ASSERT_EQ(low, 0) << "the low shelf's home slot";
    EXPECT_EQ(eq.getBandType(low), synth::eq::BandType::Peak);
    EXPECT_NEAR(eq.getBandSnapshots()[(size_t)low].freqHz, 60.0f, 1.0f);
    EXPECT_NEAR(eq.getBandSnapshots()[(size_t)low].gainDb, 0.0f, 0.01f);
    EXPECT_EQ(comp.getSelectedBand(), low);
}

TEST(EQCurveInteraction, AddPointPastFourTakesTheLowestFreeSlotAsABellUntilAll24AreOn) {
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);

    std::set<int> slots;
    for (int i = 0; i < ParametricEQModule::kMaxBands; ++i) {
        const int slot = comp.addPointAt({(float)(10 + i * 15), (float)kCurveHeight * 0.5f});
        ASSERT_GE(slot, 0) << "point " << i;
        slots.insert(slot);
        if (i >= ParametricEQModule::kOriginalBands)
            EXPECT_EQ(eq.getBandType(slot), synth::eq::BandType::Peak) << "a band past four is a Bell";
    }
    EXPECT_EQ(slots.size(), (size_t)ParametricEQModule::kMaxBands) << "every point took its own slot";

    EXPECT_EQ(eq.getEnabledBandCount(), ParametricEQModule::kMaxBands);
    EXPECT_EQ(comp.addPointAt({200.0f, 50.0f}), -1) << "a 25th point has nowhere to go";
    EXPECT_EQ(eq.getEnabledBandCount(), ParametricEQModule::kMaxBands);
}

// A slot past the fourth that is on is a point like any other: it is drawn, can be hit, selected and removed.
TEST(EQCurveInteraction, ASlotPastFourThatIsOnIsAPointTheCurveReaches) {
    ParametricEQModule eq;
    eq.setBandFreq(9, 1000.0f);
    eq.setBandGain(9, 9.0f);
    eq.setBandEnabled(9, true);
    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);
    const float x = comp.xForFreq(1000.0f);
    const float y = comp.yForDb(9.0f);
    EXPECT_EQ(comp.hitTestBand({x, y}), 9);
    EXPECT_EQ(comp.getAccessibilityValueText(), "No band selected, 1 of 24 bands on");
    comp.selectBandRelative(+1); // the first press selects the first shown band
    EXPECT_EQ(comp.getSelectedBand(), 9);
    comp.removeBand(9);
    EXPECT_FALSE(eq.isBandEnabled(9));
}

TEST(EQCurveInteraction, RemoveBandDisablesItAndClearsSelection) {
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);

    const int band = comp.addPointAt({150.0f, 60.0f});
    ASSERT_GE(band, 0);
    ASSERT_EQ(comp.getSelectedBand(), band);

    comp.removeBand(band);
    EXPECT_FALSE(eq.isBandEnabled(band));
    EXPECT_EQ(eq.getEnabledBandCount(), 0);
    EXPECT_EQ(comp.getSelectedBand(), -1);

    // Removing an already-disabled or out-of-range band is a no-op, not a crash.
    EXPECT_NO_FATAL_FAILURE(comp.removeBand(band));
    EXPECT_NO_FATAL_FAILURE(comp.removeBand(-1));
    EXPECT_NO_FATAL_FAILURE(comp.removeBand(ParametricEQModule::kMaxBands));
}

TEST(EQCurveInteraction, HitTestFindsEnabledHandlesAndIgnoresDisabledOnes) {
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);

    const float x = comp.xForFreq(1000.0f);
    const float y = comp.yForDb(9.0f);
    const int band = comp.addPointAt({x, y});
    ASSERT_GE(band, 0);

    EXPECT_EQ(comp.hitTestBand({x, y}), band) << "dead on the handle";
    EXPECT_EQ(comp.hitTestBand({x + 3.0f, y - 3.0f}), band) << "just inside the hit radius";
    EXPECT_EQ(comp.hitTestBand({x + 60.0f, y}), -1) << "well away from any handle";

    // Once disabled, the handle is gone and must not be hit-testable.
    comp.removeBand(band);
    EXPECT_EQ(comp.hitTestBand({x, y}), -1);
}

TEST(EQCurveInteraction, DragMovesTheBandInBothFrequencyAndGain) {
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);

    const int band = comp.addPointAt({comp.xForFreq(500.0f), comp.yForDb(0.0f)});
    ASSERT_GE(band, 0);

    const float targetX = comp.xForFreq(4000.0f);
    const float targetY = comp.yForDb(-12.0f);
    comp.dragBandTo(band, {targetX, targetY});

    const auto bands = eq.getBandSnapshots();
    EXPECT_NEAR(bands[(size_t)band].freqHz, 4000.0f, 60.0f);
    EXPECT_NEAR(bands[(size_t)band].gainDb, -12.0f, 0.3f);

    // Dragging past the edges clamps to the parameter range instead of wrapping.
    comp.dragBandTo(band, {-500.0f, -500.0f});
    const auto clamped = eq.getBandSnapshots();
    EXPECT_GE(clamped[(size_t)band].freqHz, ParametricEQModule::kMinFreq - 0.5f);
    EXPECT_LE(clamped[(size_t)band].gainDb, ParametricEQModule::kMaxGainDb + 0.01f);

    EXPECT_NO_FATAL_FAILURE(comp.dragBandTo(-1, {10.0f, 10.0f}));
    EXPECT_NO_FATAL_FAILURE(comp.dragBandTo(ParametricEQModule::kMaxBands, {10.0f, 10.0f}));
}

TEST(EQCurveInteraction, ScrollAdjustsQMultiplicatively) {
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);

    const int band = comp.addPointAt({200.0f, 60.0f});
    ASSERT_GE(band, 0);
    const float startQ = eq.getBandSnapshots()[(size_t)band].q;

    comp.nudgeBandQ(band, 1.0f); // one notch "up" doubles Q
    const float narrowed = eq.getBandSnapshots()[(size_t)band].q;
    EXPECT_GT(narrowed, startQ);
    EXPECT_NEAR(narrowed, startQ * 2.0f, startQ * 0.1f);

    comp.nudgeBandQ(band, -1.0f); // and back down again
    EXPECT_NEAR(eq.getBandSnapshots()[(size_t)band].q, startQ, startQ * 0.1f);

    // Q saturates at the parameter bounds rather than running away.
    for (int i = 0; i < 12; ++i)
        comp.nudgeBandQ(band, 1.0f);
    EXPECT_NEAR(eq.getBandSnapshots()[(size_t)band].q, ParametricEQModule::kMaxQ, 0.05f);
    for (int i = 0; i < 24; ++i)
        comp.nudgeBandQ(band, -1.0f);
    EXPECT_NEAR(eq.getBandSnapshots()[(size_t)band].q, ParametricEQModule::kMinQ, 0.05f);

    EXPECT_NO_FATAL_FAILURE(comp.nudgeBandQ(-1, 1.0f));
    EXPECT_NO_FATAL_FAILURE(comp.nudgeBandQ(ParametricEQModule::kMaxBands, 1.0f));
}

TEST(EQCurveInteraction, EveryEditIsBracketedByExactlyOneGesture) {
    // The host wires these to undo capture/push, so an unbalanced pair would corrupt the undo
    // stack or drop the edit out of history entirely.
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);

    int starts = 0;
    int ends = 0;
    comp.onGestureStart = [&starts] { ++starts; };
    comp.onGestureEnd = [&ends] { ++ends; };

    const int band = comp.addPointAt({200.0f, 60.0f});
    ASSERT_GE(band, 0);
    EXPECT_EQ(starts, 1);
    EXPECT_EQ(ends, 1);

    comp.nudgeBandQ(band, 0.5f);
    EXPECT_EQ(starts, 2);
    EXPECT_EQ(ends, 2);

    comp.removeBand(band);
    EXPECT_EQ(starts, 3);
    EXPECT_EQ(ends, 3);

    // A rejected add (all slots full) must not open a gesture at all.
    for (int i = 0; i < ParametricEQModule::kMaxBands; ++i)
        comp.addPointAt({(float)(40 + i * 60), 60.0f});
    const int startsAfterFill = starts;
    EXPECT_EQ(comp.addPointAt({210.0f, 60.0f}), -1);
    EXPECT_EQ(starts, startsAfterFill);
    EXPECT_EQ(ends, startsAfterFill);
}

TEST(EQCurveInteraction, DragIsNotBracketedPerStepSoOneDragIsOneUndoStep) {
    // dragBandTo is called repeatedly during a mouse drag; the gesture is opened once by
    // mouseDrag, so the primitive itself must not push undo entries.
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);

    const int band = comp.addPointAt({200.0f, 60.0f});
    ASSERT_GE(band, 0);

    int starts = 0;
    comp.onGestureStart = [&starts] { ++starts; };
    for (int i = 0; i < 10; ++i)
        comp.dragBandTo(band, {200.0f + i, 60.0f});
    EXPECT_EQ(starts, 0);
}

TEST(EQCurveInteraction, ComponentPicksUpBandChangesMadeOnTheModule) {
    // The pop-out window and the inline card edit the same module, so each view has to notice
    // the other's edits on its next timer tick.
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);

    const float x = comp.xForFreq(1000.0f);
    const float y = comp.yForDb(0.0f);
    EXPECT_EQ(comp.hitTestBand({x, y}), -1);

    eq.setBandFreq(1, 1000.0f);
    eq.setBandGain(1, 0.0f);
    eq.setBandEnabled(1, true);
    comp.timerCallback();

    EXPECT_EQ(comp.hitTestBand({x, y}), 1) << "the handle should appear after the snapshot refresh";
}

// ---------------------------------------------------------------------------
// EQCurveComponent — paint smoke tests
// ---------------------------------------------------------------------------

TEST(EQCurveTest, PaintSmokeEmptyShowsTheHint) {
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    ASSERT_EQ(eq.getEnabledBandCount(), 0);
    paintInto(comp);
}

TEST(EQCurveTest, PaintSmokeWithActiveBands) {
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);

    comp.addPointAt({comp.xForFreq(120.0f), comp.yForDb(12.0f)});
    comp.addPointAt({comp.xForFreq(1500.0f), comp.yForDb(-18.0f)});
    ASSERT_EQ(eq.getEnabledBandCount(), 2);

    paintInto(comp);
}

TEST(EQCurveTest, PaintSmokeWithAllFourBandsAndSpectrum) {
    ParametricEQModule eq;
    eq.prepareToPlay(48000.0, 512);

    // Feed the module real audio so its VisualBuffer has something for the FFT to chew on.
    juce::AudioBuffer<float> buffer(6, 512);
    juce::MidiBuffer midi;
    for (int b = 0; b < 4; ++b) {
        buffer.clear();
        for (int i = 0; i < 512; ++i) {
            const float s = 0.5f * std::sin(juce::MathConstants<float>::twoPi * 1000.0f *
                                            static_cast<float>(b * 512 + i) / 48000.0f);
            buffer.setSample(0, i, s);
            buffer.setSample(1, i, s);
        }
        eq.processBlock(buffer, midi);
    }

    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);
    for (int i = 0; i < ParametricEQModule::kOriginalBands; ++i)
        comp.addPointAt({(float)(40 + i * 80), (float)(40 + i * 20)});

    ASSERT_TRUE(comp.getShowSpectrum());
    // timerCallback drives the FFT; run it explicitly since no message loop is pumping here.
    EXPECT_NO_THROW(comp.timerCallback());
    paintInto(comp);
}

TEST(EQCurveTest, SilentInputDoesNotLeaveTheSpectrumRunning) {
    // The analyser gates on signal so a default-on spectrum costs nothing on an idle patch.
    ParametricEQModule eq;
    eq.prepareToPlay(48000.0, 512);

    juce::AudioBuffer<float> buffer(6, 512);
    juce::MidiBuffer midi;
    buffer.clear();
    eq.processBlock(buffer, midi);

    EQCurveComponent comp(eq);
    comp.setBounds(0, 0, kCurveWidth, kCurveHeight);
    ASSERT_TRUE(comp.getShowSpectrum());
    EXPECT_NO_THROW(comp.timerCallback());
    EXPECT_NO_THROW(comp.timerCallback());
    paintInto(comp);
}

TEST(EQCurveTest, PaintAtDegenerateSizesDoesNotCrash) {
    ParametricEQModule eq;
    EQCurveComponent comp(eq);
    comp.addPointAt({100.0f, 40.0f});

    // Zero size: paint must bail out rather than divide by a zero width/height.
    comp.setBounds(0, 0, 0, 0);
    juce::Image tiny(juce::Image::ARGB, 1, 1, true, juce::SoftwareImageType());
    juce::Graphics gTiny(tiny);
    EXPECT_NO_THROW(comp.paint(gTiny));

    // Narrower than the readout/hint threshold: text is skipped, nothing overflows.
    comp.setBounds(0, 0, 20, 40);
    juce::Image narrow(juce::Image::ARGB, 20, 40, true, juce::SoftwareImageType());
    juce::Graphics gNarrow(narrow);
    EXPECT_NO_THROW(comp.paint(gNarrow));
}

// ---------------------------------------------------------------------------
// EQWindow — the pop-out editor
// ---------------------------------------------------------------------------

TEST(EQWindowTest, HostsACurveOverTheSameModule) {
    ParametricEQModule eq;
    EQWindow window(eq);

    // The window sizes itself to something usable and lays the curve out inside it.
    EXPECT_GT(window.getWidth(), 400);
    EXPECT_GT(window.getHeight(), 300);
    window.resized();
    EXPECT_GT(window.getCurve().getWidth(), 0);
    EXPECT_GT(window.getCurve().getHeight(), 0);

    // Edits through the window land on the shared module.
    const int band = window.getCurve().addPointAt({100.0f, 80.0f});
    ASSERT_GE(band, 0);
    EXPECT_TRUE(eq.isBandEnabled(band));
}

TEST(EQWindowTest, SpectrumToggleTracksTheCurve) {
    ParametricEQModule eq;
    synth::test::EqControlsRig controls;
    EQWindow window(eq);
    controls.bind(window);
    EXPECT_TRUE(controls.spectrum.getToggleState());

    controls.spectrum.setToggleState(false, juce::sendNotificationSync);
    EXPECT_FALSE(window.getCurve().getShowSpectrum());
}

TEST(EQWindowTest, ForwardsGestureCallbacksToTheCurve) {
    ParametricEQModule eq;
    EQWindow window(eq);

    int starts = 0;
    int ends = 0;
    window.setGestureCallbacks([&starts] { ++starts; }, [&ends] { ++ends; });

    window.resized();
    ASSERT_GE(window.getCurve().addPointAt({100.0f, 80.0f}), 0);
    EXPECT_EQ(starts, 1);
    EXPECT_EQ(ends, 1);
}

TEST(EQWindowTest, PaintSmoke) {
    ParametricEQModule eq;
    EQWindow window(eq);
    window.setSize(700, 400);
    window.resized();

    juce::Image img(juce::Image::ARGB, 700, 400, true, juce::SoftwareImageType());
    juce::Graphics g(img);
    EXPECT_NO_THROW(window.paintEntireComponent(g, false));
}

// A muted EQ's spectrum falls to the floor: its curve ticks through spectrumTickForTest after the audio has run through
// ModuleBase::processBlock past the click-free mute fade.
namespace {

constexpr double kMuteRate = 44100.0;
constexpr int kMuteBlock = 512;
constexpr float kMuteFloor = -80.0f;

void feedTone(ModuleBase& m, int blocks, long& phase) {
    juce::MidiBuffer midi;
    for (int b = 0; b < blocks; ++b) {
        juce::AudioBuffer<float> buffer(std::max(m.getTotalNumInputChannels(), m.getTotalNumOutputChannels()),
                                        kMuteBlock);
        buffer.clear();
        for (int i = 0; i < kMuteBlock; ++i, ++phase) {
            const auto v =
                (float)(0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 1000.0 * (double)phase / kMuteRate));
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample(ch, i, v);
        }
        m.processBlock(buffer, midi);
    }
}

float muteDbPeak(const std::vector<float>& db) { return *std::max_element(db.begin(), db.end()); }

} // namespace

// The EQ's own spectrum used to skip a silent buffer and leave the last picture painted.
TEST(MuteSpectrumFallEQ, TheEqCurveFallsToTheFloorAfterMuteAndPaintsIt) {
    ParametricEQModule eq;
    eq.prepareToPlay(kMuteRate, kMuteBlock);
    long phase = 0;
    feedTone(eq, 20, phase);
    EQCurveComponent view(eq);
    view.setBounds(0, 0, 400, 180);
    view.setShowSpectrum(true);
    for (int i = 0; i < 12; ++i)
        view.spectrumTickForTest();
    ASSERT_GT(muteDbPeak(view.getSpectrumDbForTest()), -30.0f) << "the tone must show before the mute";

    eq.setMuted(true);
    feedTone(eq, 40, phase);
    int repaints = 0;
    bool lastRepainted = false;
    for (int i = 0; i < 120; ++i) {
        lastRepainted = view.spectrumTickForTest();
        repaints += lastRepainted ? 1 : 0;
    }
    EXPECT_FLOAT_EQ(muteDbPeak(view.getSpectrumDbForTest()), kMuteFloor);
    EXPECT_GT(repaints, 5) << "the fall is painted frame by frame";
    EXPECT_FALSE(lastRepainted) << "once at rest, an idle patch repaints nothing";
}

TEST(MuteSpectrumFallEQ, TheLastFallingFrameIsPainted) {
    ParametricEQModule eq;
    eq.prepareToPlay(kMuteRate, kMuteBlock);
    long phase = 0;
    feedTone(eq, 20, phase);
    EQCurveComponent view(eq);
    view.setShowSpectrum(true);
    for (int i = 0; i < 12; ++i)
        view.spectrumTickForTest();
    eq.setMuted(true);
    feedTone(eq, 40, phase);
    int lastPainted = -1;
    int firstAtFloor = -1;
    for (int i = 0; i < 120; ++i) {
        if (view.spectrumTickForTest())
            lastPainted = i;
        if (firstAtFloor < 0 && muteDbPeak(view.getSpectrumDbForTest()) <= kMuteFloor)
            firstAtFloor = i;
    }
    ASSERT_GE(firstAtFloor, 0);
    EXPECT_GT(lastPainted, firstAtFloor - 1) << "the frame that reaches the floor is painted";
}

// Frame by frame: the audio runs through the real mute fade in 3-block steps while the curve ticks, so the
// fall is one motion (no frame above the one before, no point above where it started) and un-mute is one rise.
TEST(MuteSpectrumFallEQ, MuteIsOneFallAndUnmuteOneRiseFrameByFrame) {
    ParametricEQModule eq;
    eq.prepareToPlay(kMuteRate, kMuteBlock);
    long phase = 0;
    EQCurveComponent view(eq);
    view.setBounds(0, 0, 400, 180);
    view.setShowSpectrum(true);
    constexpr float eps = 0.01f;
    auto frame = [&] {
        feedTone(eq, 3, phase);
        view.spectrumTickForTest();
    };
    for (int i = 0; i < 20; ++i)
        frame();
    const auto start = view.getSpectrumDbForTest();
    const float startPeak = muteDbPeak(start);
    ASSERT_GT(startPeak, -30.0f);

    eq.setMuted(true);
    float prev = startPeak;
    for (int i = 0; i < 120; ++i) {
        frame();
        const auto& now = view.getSpectrumDbForTest();
        const float peak = muteDbPeak(now);
        ASSERT_LE(peak, prev + eps) << "fall frame " << i << " rose above the one before";
        prev = peak;
        for (size_t k = 0; k < now.size(); ++k)
            ASSERT_LE(now[k], start[k] + eps) << "fall frame " << i << " point " << k << " is above its start";
    }
    EXPECT_FLOAT_EQ(prev, kMuteFloor);

    eq.setMuted(false);
    float last = kMuteFloor;
    for (int i = 0; i < 40; ++i) {
        frame();
        const float peak = muteDbPeak(view.getSpectrumDbForTest());
        ASSERT_GE(peak, last - eps) << "rise frame " << i << " dipped";
        ASSERT_LE(peak, startPeak + 0.5f) << "rise frame " << i << " overshot the live level";
        last = peak;
    }
    EXPECT_GT(last, -30.0f);
}

// Regression test for FRO2858: a band dot at 20 Hz, 20 kHz, +24 dB or -24 dB sat on the plot's edge, so half of it
// (ring and halo) was cut by the card.
TEST(EQCurveDotEdgesTest, ADotAtEitherEndOfTheAxisAndOfTheGainRangeIsWholeInsideTheComponent) {
    for (const int width : {400, 220, 150}) {
        ParametricEQModule eq;
        EQCurveComponent curve(eq);
        curve.setBounds(0, 0, width, 160);
        const juce::Rectangle<float> bounds(0.0f, 0.0f, (float)width, 160.0f);
        const float r = EQCurveComponent::kDotEdgeClear * curve.dotScale();
        for (const float hz : {20.0f, 25.0f, 19000.0f, 20000.0f}) {
            for (const float gain : {-ParametricEQModule::kMaxGainDb, 0.0f, ParametricEQModule::kMaxGainDb}) {
                eq.setBandFreq(0, hz);
                eq.setBandGain(0, gain);
                eq.setBandEnabled(0, true);
                const auto p = curve.bandPosition(eq.getBandSnapshots()[0]);
                EXPECT_TRUE(bounds.contains(juce::Rectangle<float>(p.x - r, p.y - r, 2.0f * r, 2.0f * r)))
                    << "width " << width << " " << hz << " Hz " << gain << " dB: dot at " << p.x << "," << p.y
                    << " cut by an edge";
            }
        }
    }
}

TEST(EQCurveDotEdgesTest, AMidAxisDotStaysWhereItsFrequencyIs) {
    ParametricEQModule eq;
    EQCurveComponent curve(eq);
    curve.setBounds(0, 0, 400, 160);
    eq.setBandFreq(0, 1000.0f);
    eq.setBandEnabled(0, true);
    EXPECT_FLOAT_EQ(curve.bandPosition(eq.getBandSnapshots()[0]).x, curve.xForFreq(1000.0f));
}

// ---- under a module's snapshots ----

TEST(EQCurveSnapshots, ABandDraggedOnTheCurveStaysUnderThePointerWhileItIsHeld) {
    snapshot_test::CardRig rig(snapshot_test::choicePatch("Parametric EQ", "band2Gain"));
    auto& eq = dynamic_cast<ParametricEQModule&>(rig.delay());
    eq.setBandEnabled(1, true);
    rig.playFor(40);
    EQCurveComponent* curve = nullptr;
    for (auto* child : rig.card().getChildren())
        if (auto* c = dynamic_cast<EQCurveComponent*>(child))
            curve = c;
    ASSERT_NE(curve, nullptr);
    static_cast<juce::Timer*>(curve)->timerCallback();
    const auto& gain = rig.param("band2Gain");
    const float before = gain.getValue();
    float atStop = 0.0f;
    rig.drag(*curve, curve->getDrawnBandPosition(1), {0.0f, -40.0f}, [&] {
        atStop = gain.getValue();
        rig.playFor(600); // longer than a knob let go of waits before it glides back
        EXPECT_FLOAT_EQ(gain.getValue(), atStop);
    });
    EXPECT_GT(atStop, before + 0.05f);
    EXPECT_FALSE(synth::isHandOn(gain)) << "let go with the pointer";
    EXPECT_TRUE(rig.undo.undo());
    EXPECT_FALSE(rig.undo.canUndo()) << "the whole drag is one step";
    rig.playFor(600);
    EXPECT_NEAR(gain.getValue(), before, 1e-3f);
}
