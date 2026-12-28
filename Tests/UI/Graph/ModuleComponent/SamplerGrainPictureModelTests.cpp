// SamplerGrainPictureModelTests.cpp
// What the grain picture shows: grains fade and grow in and out, a voice that stops takes its grains with it, the cap
// keeps the loudest, Reduce Motion holds them still, and a large audio buffer does not bunch them up.

#include "UI/Graph/ModuleComponent/SamplerChrome/GrainPictureModel.h"
#include <algorithm>
#include <gtest/gtest.h>

using synth::sampler::GrainBirth;
using synth::ui::GrainPictureModel;

namespace {

constexpr double kRate = 44100.0;
constexpr double kStep = 1.0 / 30.0;

struct Engine {
    GrainPictureModel model;
    GrainPictureModel::Frame state;

    Engine() {
        state.sampleRate = kRate;
        state.seconds = kStep;
        state.blockSamples = 512;
        state.clock = 44100;
        state.voices[0].level = 1.0f;
        state.voices[0].centre = 0.5f;
    }
    GrainBirth birth(float seconds = 0.5f) const {
        GrainBirth b;
        b.time = state.clock - state.blockSamples;
        b.start = 0.5f;
        b.span = 0.1f;
        b.seconds = seconds;
        return b;
    }
    void step(double seconds = kStep) {
        state.seconds = seconds;
        state.clock += (std::int64_t)(seconds * kRate);
        model.step(state);
    }
    void first() { model.step(state); }
    float alpha() const { return model.lenses().empty() ? 0.0f : model.lenses().front().alpha; }
};

} // namespace

TEST(SamplerGrainPictureModel, AGrainFadesAndGrowsInAndOut) {
    Engine e;
    e.model.add(e.birth(0.3f));
    e.first();
    ASSERT_EQ(e.model.lenses().size(), 1u);
    const float born = e.alpha();
    EXPECT_LT(born, 0.1f) << "never appears at full strength";
    EXPECT_LT(e.model.lenses().front().grow, 0.7f);
    float peak = 0.0f, last = born, widest = 0.0f;
    while (!e.model.lenses().empty()) {
        last = e.alpha();
        peak = std::max(peak, last);
        widest = std::max(widest, e.model.lenses().front().grow);
        e.step();
    }
    EXPECT_GT(peak, 0.7f);
    EXPECT_LT(last, 0.3f * peak) << "never vanishes from full strength";
    EXPECT_FLOAT_EQ(widest, 1.0f);
}

TEST(SamplerGrainPictureModel, AVeryShortGrainStaysLongEnoughToSee) {
    Engine e;
    e.model.add(e.birth(0.01f));
    e.first();
    double seconds = 0.0;
    while (!e.model.lenses().empty()) {
        e.step();
        seconds += kStep;
    }
    EXPECT_GE(seconds, GrainPictureModel::kMinLife - kStep);
}

TEST(SamplerGrainPictureModel, ReduceMotionShowsAGrainAtOnceAndDoesNotChangeIt) {
    Engine e;
    e.state.still = true;
    e.model.add(e.birth(0.3f));
    e.first();
    const float born = e.alpha();
    EXPECT_GT(born, 0.5f);
    while (!e.model.lenses().empty()) {
        EXPECT_FLOAT_EQ(e.alpha(), born);
        EXPECT_FLOAT_EQ(e.model.lenses().front().grow, 1.0f);
        e.step();
    }
}

TEST(SamplerGrainPictureModel, OnlyTheLoudestNinetySixAreDrawn) {
    Engine e;
    for (int i = 0; i < 200; ++i) {
        auto b = e.birth();
        b.gain = (float)(i + 1) / 200.0f;
        e.model.add(b);
    }
    e.first();
    e.step();
    ASSERT_EQ((int)e.model.lenses().size(), GrainPictureModel::kMaxDrawn);
    float quietest = 1.0f;
    for (const auto& lens : e.model.lenses())
        quietest = std::min(quietest, lens.loudness);
    float loudest = 0.0f;
    for (const auto& lens : e.model.lenses())
        loudest = std::max(loudest, lens.loudness);
    EXPECT_GE(quietest, loudest * (104.0f / 200.0f) - 0.001f);
}

TEST(SamplerGrainPictureModel, ALensAtTheCapsCutIsAlreadyFaded) {
    Engine e;
    for (int i = 0; i < 200; ++i) {
        auto b = e.birth();
        b.gain = (float)(i + 1) / 200.0f;
        e.model.add(b);
    }
    e.first();
    e.step();
    const auto quietest = std::min_element(e.model.lenses().begin(), e.model.lenses().end(),
                                           [](const auto& a, const auto& b) { return a.loudness < b.loudness; });
    const auto loudest = std::max_element(e.model.lenses().begin(), e.model.lenses().end(),
                                          [](const auto& a, const auto& b) { return a.loudness < b.loudness; });
    EXPECT_LT(quietest->alpha, 0.1f * loudest->alpha) << "crossing the cut is a fade, not a pop";
}

TEST(SamplerGrainPictureModel, ASilentVoiceTakesItsGrainsWithItAndTheWaveComesBack) {
    Engine e;
    e.model.add(e.birth(2.0f));
    e.first();
    for (int i = 0; i < 6; ++i)
        e.step();
    const float sounding = e.alpha();
    ASSERT_GT(sounding, 0.0f);
    EXPECT_GT(e.model.dim(), 0.9f);
    e.state.voices[0].level = 0.0f;
    e.step();
    EXPECT_GT(e.alpha(), 0.0f) << "leaves over a fade";
    EXPECT_LT(e.alpha(), sounding);
    for (int i = 0; i < 70; ++i)
        e.step();
    EXPECT_TRUE(e.model.lenses().empty());
    EXPECT_TRUE(e.model.readLines().empty());
    EXPECT_TRUE(e.model.isIdle());
}

TEST(SamplerGrainPictureModel, AReusedVoiceSlotDoesNotRelightOldGrains) {
    Engine e;
    e.model.add(e.birth(2.0f));
    e.first();
    for (int i = 0; i < 4; ++i)
        e.step();
    e.state.voices[0].generation = 1; // thrown away, and a new note took the slot
    for (int i = 0; i < 4; ++i)
        e.step();
    EXPECT_TRUE(e.model.lenses().empty());
}

TEST(SamplerGrainPictureModel, ReleaseAllFadesRatherThanPops) {
    Engine e;
    e.model.add(e.birth(2.0f));
    e.first();
    for (int i = 0; i < 4; ++i)
        e.step();
    const float before = e.alpha();
    e.model.releaseAll();
    e.step();
    ASSERT_FALSE(e.model.lenses().empty());
    EXPECT_LT(e.alpha(), before);
    e.step();
    e.step();
    EXPECT_TRUE(e.model.lenses().empty());
}

TEST(SamplerGrainPictureModel, ALargeBuffersGrainsAppearOneAfterAnother) {
    Engine e;
    e.state.blockSamples = 8192; // 186 ms
    auto early = e.birth();
    auto late = e.birth();
    late.time += 6000; // 136 ms into the block
    e.model.add(early);
    e.model.add(late);
    e.first();
    EXPECT_EQ(e.model.lenses().size(), 1u);
    e.state.seconds = kStep;
    for (int i = 0; i < 5; ++i)
        e.model.step(e.state);
    ASSERT_EQ(e.model.lenses().size(), 2u);
}

TEST(SamplerGrainPictureModel, AStoppedEngineEndsInStillness) {
    Engine e;
    e.model.add(e.birth(0.1f));
    e.first();
    e.state.seconds = kStep;
    for (int i = 0; i < 40; ++i)
        e.model.step(e.state); // the clock never moves, the voice level is left high
    EXPECT_TRUE(e.model.isIdle());
}

TEST(SamplerGrainPictureModel, AGrainThatWrapsTheRegionShowsBothParts) {
    Engine e;
    e.state.regionEnd = 0.5f;
    auto b = e.birth();
    b.start = 0.45f;
    b.span = 0.1f;
    e.model.add(b);
    e.first();
    ASSERT_EQ(e.model.lenses().size(), 2u);
    for (const auto& lens : e.model.lenses())
        EXPECT_LE(lens.to, 0.5f + 1.0e-5f);
    const auto cores =
        std::count_if(e.model.lenses().begin(), e.model.lenses().end(), [](const auto& l) { return l.core >= 0.0f; });
    EXPECT_EQ(cores, 1);
}

TEST(SamplerGrainPictureModel, SprayShadesItsReachRoundEachNote) {
    Engine e;
    e.state.spray = 0.1f;
    e.first();
    e.step();
    ASSERT_EQ(e.model.sprayBand().size(), 1u);
    EXPECT_NEAR(e.model.sprayBand().front().from, 0.4f, 1.0e-4f);
    EXPECT_NEAR(e.model.sprayBand().front().to, 0.6f, 1.0e-4f);
    ASSERT_EQ(e.model.readLines().size(), 1u);
    EXPECT_FLOAT_EQ(e.model.readLines().front().at, 0.5f);
}

TEST(SamplerGrainPictureModel, ALouderGrainIsBrighterAndEachHeldNoteHasItsOwnReadLine) {
    Engine e;
    auto quiet = e.birth();
    quiet.gain = 0.25f;
    e.model.add(e.birth());
    e.model.add(quiet);
    e.state.voices[1].level = 1.0f;
    e.state.voices[1].centre = 0.2f;
    e.first();
    for (int i = 0; i < 4; ++i)
        e.step();
    ASSERT_EQ(e.model.lenses().size(), 2u);
    EXPECT_GT(e.model.lenses()[0].alpha, 2.0f * e.model.lenses()[1].alpha);
    EXPECT_NEAR(e.model.lenses()[0].to - e.model.lenses()[0].from, 0.1f, 1.0e-4f) << "length is the share read";
    ASSERT_EQ(e.model.readLines().size(), 2u);
    EXPECT_FLOAT_EQ(e.model.readLines()[1].at, 0.2f);
}

TEST(SamplerGrainPictureModel, AReadLineFadesInWithItsNote) {
    Engine e;
    e.state.seconds = 0.01;
    e.first();
    ASSERT_EQ(e.model.readLines().size(), 1u);
    const float born = e.model.readLines().front().alpha;
    EXPECT_GT(born, 0.0f);
    EXPECT_LT(born, 0.3f);
    e.step(0.02);
    EXPECT_GT(e.model.readLines().front().alpha, born);
    EXPECT_LT(e.model.readLines().front().alpha, 1.0f);
    e.step();
    EXPECT_FLOAT_EQ(e.model.readLines().front().alpha, 1.0f);

    Engine still;
    still.state.still = true;
    still.first();
    ASSERT_EQ(still.model.readLines().size(), 1u);
    EXPECT_FLOAT_EQ(still.model.readLines().front().alpha, 1.0f);
}

TEST(SamplerGrainPictureModel, TheFirstFrameOfANoteDoesNotReadAsIdle) {
    Engine e;
    e.state.seconds = 0.0; // the frame that wakes the picture
    e.first();
    EXPECT_FALSE(e.model.isIdle());
}

TEST(SamplerGrainPictureModel, ANotesSprayStretchGrowsAndShrinksWithIt) {
    Engine e;
    e.state.spray = 0.1f;
    e.state.voices[0].centre = 0.3f;
    e.first();
    e.step();
    e.state.voices[1].level = 1.0f;
    e.state.voices[1].centre = 0.7f;
    e.step(0.01);
    ASSERT_EQ(e.model.sprayBand().size(), 2u);
    const auto width = [&] { return e.model.sprayBand()[1].to - e.model.sprayBand()[1].from; };
    EXPECT_LT(width(), 0.1f) << "a second note's stretch starts small";
    e.step();
    e.step();
    EXPECT_NEAR(width(), 0.2f, 1.0e-4f);
    e.state.voices[1].level = 0.0f;
    e.step();
    ASSERT_EQ(e.model.sprayBand().size(), 2u);
    EXPECT_LT(width(), 0.2f) << "and shrinks away";
    EXPECT_GT(width(), 0.0f);
    for (int i = 0; i < 5; ++i)
        e.step();
    EXPECT_EQ(e.model.sprayBand().size(), 1u);
}

TEST(SamplerGrainPictureModel, AShortGrainsDotTakesItsWholeTimeOnScreenToCross) {
    Engine e;
    auto b = e.birth(0.08f); // shorter than the least time on screen
    b.start = 0.4f;
    b.span = 0.2f;
    e.model.add(b);
    e.first();
    e.step(GrainPictureModel::kMinLife * 0.5);
    ASSERT_EQ(e.model.lenses().size(), 1u);
    EXPECT_NEAR(e.model.lenses().front().core, 0.5f, 0.02f) << "half way at half its time on screen";
}
