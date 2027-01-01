// FadeCurveTests.cpp -- the one fade curve (Timeline/FadeCurve.h) that playback and both handle surfaces read: its
// ends, its shape, that a straight curve is the linear fade bit for bit, and that the painter and the engine call it.
#include "../../UI/SourceScan.h"
#include "Timeline/AudioClipCrossfade.h"
#include "Timeline/FadeCurve.h"
#include <cmath>
#include <gtest/gtest.h>
#include <string>

namespace {

std::string fadeCurveSourceText(const char* relative) {
    return synth::test::source_scan::stripComments(
        synth::test::source_scan::sourceDir().getChildFile(relative).loadFileAsString().toStdString());
}

} // namespace

TEST(FadeCurve, EveryCurveStartsSilentAndEndsAtFullLevel) {
    for (double curve = -1.0; curve <= 1.0001; curve += 0.25) {
        EXPECT_EQ(synth::fadeCurveGain(0.0, curve), 0.0) << curve;
        EXPECT_EQ(synth::fadeCurveGain(1.0, curve), 1.0) << curve;
        EXPECT_EQ(synth::fadeCurveGain(-3.0, curve), 0.0) << "before the fade: silent";
        EXPECT_EQ(synth::fadeCurveGain(7.0, curve), 1.0) << "after the fade: full";
    }
}

TEST(FadeCurve, EveryCurveRisesAllTheWay) {
    for (double curve = -1.0; curve <= 1.0001; curve += 0.1) {
        double last = -1.0;
        for (int i = 0; i <= 1000; ++i) {
            const double g = synth::fadeCurveGain(i / 1000.0, curve);
            ASSERT_GE(g, last) << "curve " << curve << " at " << i;
            last = g;
        }
    }
}

// The null test: a fade with no curve plays exactly the ramp it always did, so no existing project changes sound.
TEST(FadeCurve, AStraightCurveIsTheOldLinearFadeBitForBit) {
    for (int i = -10; i <= 1010; ++i) {
        const double t = i / 1000.0;
        const double linear = t < 0.0 ? 0.0 : t > 1.0 ? 1.0 : t;
        EXPECT_EQ(synth::fadeCurveGain(t, 0.0), linear);
        EXPECT_EQ(synth::fadeCurveGainWithExponent(t, synth::fadeCurveExponent(0.0)), linear);
    }
    EXPECT_EQ(synth::fadeCurveExponent(0.0), 1.0);
}

TEST(FadeCurve, UpBowsTheRampUpAndDownMakesItSag) {
    EXPECT_NEAR(synth::fadeCurveGain(0.5, 1.0), std::pow(0.5, 0.25), 1e-12) << "k = 4^-1";
    EXPECT_NEAR(synth::fadeCurveGain(0.5, -1.0), std::pow(0.5, 4.0), 1e-12) << "k = 4^1";
    EXPECT_GT(synth::fadeCurveGain(0.5, 0.4), 0.5);
    EXPECT_LT(synth::fadeCurveGain(0.5, -0.4), 0.5);
    EXPECT_EQ(synth::fadeCurveExponent(5.0), synth::fadeCurveExponent(1.0)) << "clamped to -1..1";
    EXPECT_FALSE(synth::isValidFadeCurve(1.5));
    EXPECT_FALSE(synth::isValidFadeCurve(std::nan("")));
    EXPECT_TRUE(synth::isValidFadeCurve(-1.0));
}

// Where a crossfade wins, that side plays straight so the two clips still sum to one; a longer own fade keeps its
// curve. Painter and snapshot both go through raisedFades.
TEST(FadeCurve, ACrossfadedSidePlaysStraightAndALongerOwnFadeKeepsItsCurve) {
    const auto raised = synth::raisedFades({0.5, 3.0, 0.8, -0.6}, 2.0, 2.0);
    EXPECT_EQ(raised.fadeInBeats, 2.0);
    EXPECT_EQ(raised.fadeInCurve, 0.0);
    EXPECT_EQ(raised.fadeOutBeats, 3.0);
    EXPECT_EQ(raised.fadeOutCurve, -0.6);

    const auto both =
        synth::crossfadedFades({{0.0, 4.0, true}, {2.0, 4.0, true}}, {{0, 0, 0.5, 0.5}, {0, 0, 0.5, 0.5}});
    EXPECT_EQ(both[0].fadeOutCurve, 0.0);
    EXPECT_EQ(both[1].fadeInCurve, 0.0);
    EXPECT_EQ(both[0].fadeInCurve, 0.5) << "the side with no crossfade keeps its curve";
}

// What is drawn and what plays are the same curve: the lane's ramp, the dots and the engine all call the shared
// function, and none of them works out a fade of its own.
TEST(FadeCurve, ThePictureAndTheSoundCallTheSameCurveFunction) {
    const auto engine = fadeCurveSourceText("Modules/TimelineAudioSourceModule.h");
    const auto painter = fadeCurveSourceText("UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandlesPaint.cpp");
    const auto dots = fadeCurveSourceText("UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandlesCurve.cpp");
    const auto snapshot = fadeCurveSourceText("Timeline/TimelineSnapshot.cpp");
    EXPECT_NE(engine.find("synth::fadeCurveGainWithExponent("), std::string::npos);
    EXPECT_NE(engine.find("synth::fadeCurveExponent("), std::string::npos);
    EXPECT_NE(painter.find("synth::fadeCurveGain("), std::string::npos);
    EXPECT_NE(painter.find("synth::raisedFades("), std::string::npos);
    EXPECT_NE(dots.find("synth::fadeCurveGain("), std::string::npos);
    EXPECT_NE(snapshot.find("crossfadedFades("), std::string::npos);
    for (const auto* text : {&engine, &dots}) // the painter's one pow is the waveform's dB scale
        EXPECT_EQ(text->find("std::pow("), std::string::npos) << "a fade shape of its own";
}
