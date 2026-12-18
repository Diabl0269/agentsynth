// FrequencyResponseTests.cpp
// Headless unit tests for FrequencyResponseComponent static helpers.
// Paint smoke test constructs the component with a real FilterModule and
// renders into an off-screen image (no audio device or GUI window required).

#include "Modules/FilterModule.h"
#include "UI/ModuleViews/FrequencyResponseComponent.h"
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>

// ---------------------------------------------------------------------------
// findPeakBin — finds index of maximum magnitude
// ---------------------------------------------------------------------------

TEST(FrequencyResponseTest, PeakBinFindsMaximum) {
    float mags[] = {1.0f, 5.0f, 3.0f, 9.0f, 2.0f};
    int peak = FrequencyResponseComponent::findPeakBin(mags, 5);
    EXPECT_EQ(peak, 3); // index 3 holds 9.0f (the maximum)
}

TEST(FrequencyResponseTest, PeakBinFindsFirstMaxWhenTied) {
    // Ties: first occurrence of the maximum wins (loop uses strict >).
    float mags[] = {4.0f, 7.0f, 7.0f, 2.0f};
    int peak = FrequencyResponseComponent::findPeakBin(mags, 4);
    EXPECT_EQ(peak, 1); // index 1 is the first occurrence of 7.0f
}

TEST(FrequencyResponseTest, PeakBinHandlesEmpty) {
    // Contract: numBins <= 0 -> return -1.
    EXPECT_EQ(FrequencyResponseComponent::findPeakBin(nullptr, 0), -1);
    EXPECT_EQ(FrequencyResponseComponent::findPeakBin(nullptr, -5), -1);

    float dummy[] = {1.0f};
    EXPECT_EQ(FrequencyResponseComponent::findPeakBin(dummy, 0), -1);
}

TEST(FrequencyResponseTest, PeakBinSingleElement) {
    float mags[] = {42.0f};
    EXPECT_EQ(FrequencyResponseComponent::findPeakBin(mags, 1), 0);
}

// ---------------------------------------------------------------------------
// formatHzLabel — canonical labels and general rule
// ---------------------------------------------------------------------------

TEST(FrequencyResponseTest, FormatHzLabel_100Hz) {
    EXPECT_EQ(FrequencyResponseComponent::formatHzLabel(100.0f), juce::String("100Hz"));
}

TEST(FrequencyResponseTest, FormatHzLabel_1kHz) {
    EXPECT_EQ(FrequencyResponseComponent::formatHzLabel(1000.0f), juce::String("1kHz"));
}

TEST(FrequencyResponseTest, FormatHzLabel_10kHz) {
    EXPECT_EQ(FrequencyResponseComponent::formatHzLabel(10000.0f), juce::String("10kHz"));
}

TEST(FrequencyResponseTest, FormatHzLabel_SubKiloHz) {
    // Values below 1000 Hz: integer, "Hz" suffix.
    EXPECT_EQ(FrequencyResponseComponent::formatHzLabel(440.0f), juce::String("440Hz"));
    EXPECT_EQ(FrequencyResponseComponent::formatHzLabel(20.0f), juce::String("20Hz"));
}

TEST(FrequencyResponseTest, FormatHzLabel_FractionalKiloHz) {
    // Non-integer kHz values get 1 decimal place.
    juce::String label = FrequencyResponseComponent::formatHzLabel(1500.0f);
    EXPECT_TRUE(label.contains("kHz")) << "label should have kHz suffix for 1500 Hz";
    EXPECT_TRUE(label.contains("1.5")) << "label should show 1.5 for 1500 Hz";
}

// ---------------------------------------------------------------------------
// freqToXStatic — monotonicity on log scale
// ---------------------------------------------------------------------------

TEST(FrequencyResponseTest, FreqMappingMonotonic) {
    constexpr float width = 600.0f;
    float x100 = FrequencyResponseComponent::freqToXStatic(100.0f, width);
    float x1k = FrequencyResponseComponent::freqToXStatic(1000.0f, width);
    float x10k = FrequencyResponseComponent::freqToXStatic(10000.0f, width);

    EXPECT_LT(x100, x1k) << "100 Hz should map to a smaller x than 1 kHz";
    EXPECT_LT(x1k, x10k) << "1 kHz should map to a smaller x than 10 kHz";

    // All values must be within [0, width]
    EXPECT_GE(x100, 0.0f);
    EXPECT_LE(x10k, width);
}

TEST(FrequencyResponseTest, FreqMappingEndpoints) {
    // 20 Hz (minFreq) -> x = 0; 20000 Hz (maxFreq) -> x = width.
    constexpr float width = 500.0f;
    EXPECT_NEAR(FrequencyResponseComponent::freqToXStatic(20.0f, width), 0.0f, 1e-3f);
    EXPECT_NEAR(FrequencyResponseComponent::freqToXStatic(20000.0f, width), width, 1e-3f);
}

// ---------------------------------------------------------------------------
// dbToYStatic — monotonicity (higher dB -> smaller y, i.e., top of screen)
// ---------------------------------------------------------------------------

TEST(FrequencyResponseTest, DbMappingMonotonic) {
    constexpr float height = 400.0f;
    float yPlus20 = FrequencyResponseComponent::dbToYStatic(20.0f, height);
    float yZero = FrequencyResponseComponent::dbToYStatic(0.0f, height);
    float yMinus20 = FrequencyResponseComponent::dbToYStatic(-20.0f, height);

    EXPECT_LT(yPlus20, yZero) << "+20 dB should be higher on screen (smaller y) than 0 dB";
    EXPECT_LT(yZero, yMinus20) << "0 dB should be higher on screen (smaller y) than -20 dB";
}

// ---------------------------------------------------------------------------
// PaintSmoke — construct the component, set bounds, paint into an image
// ---------------------------------------------------------------------------

TEST(FrequencyResponseTest, PaintSmoke) {
    FilterModule filter;
    FrequencyResponseComponent comp(filter);
    comp.setBounds(0, 0, 400, 200);

    // SoftwareImageType(): on Windows the default (native) image type is Direct2D-backed, and
    // painting into it then reading pixels back on a GPU-less CI runner yields an all-zero image
    // Force a software-backed bitmap so getPixelAt() reads what paint() actually drew.
    juce::Image img(juce::Image::ARGB, 400, 200, true, juce::SoftwareImageType());
    juce::Graphics g(img);

    // Must not crash.
    EXPECT_NO_THROW(comp.paint(g));

    // At least one non-transparent pixel (background fill ensures this).
    bool hasOpaque = false;
    for (int y = 0; y < img.getHeight() && !hasOpaque; ++y)
        for (int x = 0; x < img.getWidth() && !hasOpaque; ++x)
            if (img.getPixelAt(x, y).getAlpha() > 0)
                hasOpaque = true;
    EXPECT_TRUE(hasOpaque) << "painted image should have at least one opaque pixel";
}

// ---------------------------------------------------------------------------
// plotDb — peaks capped, deep roll-off left unclamped (no floor stroke)
// ---------------------------------------------------------------------------

TEST(FrequencyResponseTest, PlotDbCapsPeaksButLeavesDeepCuts) {
    EXPECT_FLOAT_EQ(FrequencyResponseComponent::plotDb(80.0f), FrequencyResponseComponent::kPeakCapDb);
    EXPECT_LT(FrequencyResponseComponent::plotDb(-80.0f), FrequencyResponseComponent::minDb);
    EXPECT_FLOAT_EQ(FrequencyResponseComponent::plotDb(0.0f), 0.0f);
}

TEST(FrequencyResponseTest, DbBelowWindowMapsPastBottom) {
    // Contract paired with the unclamped path stroke: values below minDb must map to y > height
    // so the curve exits the view instead of pinning to the bottom edge.
    constexpr float height = 200.0f;
    EXPECT_GT(FrequencyResponseComponent::dbToYStatic(-80.0f, height), height);
}

TEST(FrequencyResponseTest, TimerRunsOnlyWhileVisible) {
    FilterModule filter;
    FrequencyResponseComponent comp(filter);
    // Components default to visible, but the timer is gated on visibilityChanged — force a
    // hidden→shown transition so the start path is exercised the same way the Filter card does.
    comp.setVisible(false);
    EXPECT_FALSE(comp.isTimerRunning()) << "hidden-by-default contract: no timer while hidden";

    comp.setVisible(true);
    EXPECT_TRUE(comp.isTimerRunning());

    comp.setVisible(false);
    EXPECT_FALSE(comp.isTimerRunning());
}

TEST(FrequencyResponseTest, LowpassRollOffDoesNotStrokeBottomEdge) {
    // Regression for the resonant-LPF "floor line": clamping the path to y=h left an opaque
    // accent stroke along the bottom-right after the roll-off. After the fix the path exits the
    // clip region, so the bottom row in the right quarter must not be a bright accent stroke.
    FilterModule filter;
    FrequencyResponseComponent comp(filter);
    constexpr int W = 400;
    constexpr int H = 200;
    comp.setBounds(0, 0, W, H);
    comp.timerCallback(); // recompute magnitudes from defaults (LPF24 @ 440 Hz)

    juce::Image img(juce::Image::ARGB, W, H, true, juce::SoftwareImageType());
    juce::Graphics g(img);
    comp.paint(g);

    const juce::Colour accent(0xff00b4d8);
    int brightBottom = 0;
    for (int x = W * 3 / 4; x < W; ++x) {
        const auto p = img.getPixelAt(x, H - 1);
        const int dr = std::abs((int)p.getRed() - (int)accent.getRed());
        const int dg = std::abs((int)p.getGreen() - (int)accent.getGreen());
        const int db = std::abs((int)p.getBlue() - (int)accent.getBlue());
        if (p.getAlpha() > 200 && (dr + dg + db) < 40)
            ++brightBottom;
    }
    EXPECT_LT(brightBottom, 8) << "bottom-right must not carry an opaque accent floor stroke";
}

// Regression test for FRO2739: at maximum resonance the peak stroke, dot and frequency label ran off the top of the
// scope and were clipped.
TEST(FrequencyResponseTest, PeakIsInsideThePlotAtMaxResonanceInEveryFilterType) {
    FilterModule filter;
    FrequencyResponseComponent comp(filter);
    constexpr int W = 400;
    constexpr int H = 150;
    comp.setBounds(0, 0, W, H);
    for (int type = 0; type <= 6; ++type) {
        auto* typeParam = findParameterByID(&filter, "filterType");
        auto* resonanceParam = findParameterByID(&filter, "resonance");
        ASSERT_NE(typeParam, nullptr);
        ASSERT_NE(resonanceParam, nullptr);
        typeParam->setValueNotifyingHost(typeParam->convertTo0to1((float)type));
        resonanceParam->setValueNotifyingHost(1.0f);
        comp.timerCallback();
        float peakDb = -1000.0f;
        for (int i = 0; i < 1024; ++i)
            peakDb = std::max(peakDb, comp.getMagnitudeDbForTest(i));
        // The stroke is 2 px wide and the dot is 4.5 px in radius, the label sits 14 px above the dot's centre.
        const float peakY = FrequencyResponseComponent::dbToYStatic(peakDb, (float)H);
        EXPECT_GE(peakY - 14.0f, 0.0f) << "type " << type << ": the peak label must start inside the plot";
        EXPECT_GE(peakY - 4.5f, 0.0f) << "type " << type << ": the peak dot must be inside the plot";
        EXPECT_GE(peakY - 1.0f, 0.0f) << "type " << type << ": the peak stroke must be inside the plot";
    }
}

// Regression test for FRO2858: with the cutoff at either end of the axis the peak dot was half cut by the edge and its
// label ran under the dB axis labels.
TEST(FrequencyResponseTest, PeakDotAndLabelStayWholeAndClearAtEveryCutoffAndFilterType) {
    FilterModule filter;
    FrequencyResponseComponent comp(filter);
    constexpr int W = 400;
    constexpr int H = 150;
    comp.setBounds(0, 0, W, H);
    auto* typeParam = findParameterByID(&filter, "filterType");
    auto* cutoffParam = findParameterByID(&filter, "cutoff");
    auto* resonanceParam = findParameterByID(&filter, "resonance");
    ASSERT_NE(typeParam, nullptr);
    ASSERT_NE(cutoffParam, nullptr);
    ASSERT_NE(resonanceParam, nullptr);
    const juce::Rectangle<float> view(0.0f, 0.0f, (float)W, (float)H);
    const auto axis = FrequencyResponseComponent::axisLabelRects((float)W, (float)H);
    constexpr float r = FrequencyResponseComponent::kPeakDotRadius + 1.0f;
    for (int type = 0; type <= FilterModule::kCustomTypeIndex; ++type) {
        for (float cutoff : {20.0f, 21.0f, 200.0f, 2000.0f, 19000.0f, 20000.0f}) {
            typeParam->setValueNotifyingHost(typeParam->convertTo0to1((float)type));
            cutoffParam->setValueNotifyingHost(cutoffParam->convertTo0to1(cutoff));
            resonanceParam->setValueNotifyingHost(1.0f);
            comp.timerCallback();
            std::vector<float> mags(1024);
            for (int i = 0; i < 1024; ++i)
                mags[(size_t)i] = comp.getMagnitudeDbForTest(i);
            const int bin = FrequencyResponseComponent::findPeakBin(mags.data(), 1024);
            const float peakFreq = synth::ui::FrequencyGrid::indexToFreq(bin, 1024);
            const float x = FrequencyResponseComponent::plotX(peakFreq, (float)W);
            const float y =
                juce::jlimit(0.0f, (float)H, FrequencyResponseComponent::dbToYStatic(mags[(size_t)bin], (float)H));
            const auto where = "type " + std::to_string(type) + " cutoff " + std::to_string(cutoff);
            EXPECT_TRUE(view.contains(juce::Rectangle<float>(x - r, y - r, 2 * r, 2 * r)))
                << where << ": dot cut by the edge";
            const auto label = FrequencyResponseComponent::peakLabelRect(x, y, (float)W, (float)H);
            EXPECT_TRUE(view.contains(label)) << where << ": label outside the view";
            for (const auto& a : axis)
                EXPECT_FALSE(label.intersects(a)) << where << ": label over an axis label";
            constexpr float d = FrequencyResponseComponent::kPeakDotRadius;
            EXPECT_FALSE(label.intersects(juce::Rectangle<float>(x - d, y - d, 2 * d, 2 * d)))
                << where << ": label over the dot";
        }
    }
}

TEST(FrequencyResponseTest, PlotXKeepsTheLogAxisBetweenTheSideInsets) {
    constexpr float w = 300.0f;
    EXPECT_NEAR(FrequencyResponseComponent::plotX(20.0f, w), FrequencyResponseComponent::kSideInset, 1e-3f);
    EXPECT_NEAR(FrequencyResponseComponent::plotX(20000.0f, w), w - FrequencyResponseComponent::kSideInset, 1e-3f);
}
