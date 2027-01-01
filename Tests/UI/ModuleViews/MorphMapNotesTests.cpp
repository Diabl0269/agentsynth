// The sounding notes on a morph map: where each named dot is drawn, that it covers no dot, ring or name, how it comes
// and goes, and that a map with nothing sounding does no work.
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/MorphMap/MorphMapNotes.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <gtest/gtest.h>

using synth::MorphNoteDot;
using synth::MorphNoteDots;
using synth::ui::AnimationMode;
using synth::ui::MorphMap;
using synth::ui::MorphMapNotes;

namespace {

constexpr double kFrame = 16.0;

class MapNotes : public ::testing::Test {
protected:
    void SetUp() override {
        previous_ = synth::ui::animationMode();
        synth::ui::setAnimationMode(AnimationMode::full);
        MorphMap::setAnimateOffScreenForTest(true);
        map.setShowLabels(true);
        map.setSize(258, 170);
        map.setDots({{"Bright", 0.2f, 0.3f}, {"Dark", 0.8f, 0.3f}, {"Low", 0.5f, 1.0f}});
        map.setCursor(0.5f, 0.5f);
    }
    void TearDown() override {
        MorphMap::setAnimateOffScreenForTest(false);
        synth::ui::setAnimationMode(previous_);
    }

    static void sound(MorphNoteDots::Dots& dots, int voice, int note, float x, float y, int shape = -1) {
        auto& d = dots[(size_t)voice];
        d.position = {x, y, 0.5f, 0.5f, 0.5f, 0.5f};
        d.note = note;
        d.shape = shape;
        d.sounding = true;
    }
    /** Runs frames until nothing moves; the number it took. */
    int settle(const MorphNoteDots::Dots& dots) {
        int frames = 0;
        while (map.syncNotes(dots, now += kFrame) && frames < 200)
            ++frames;
        return frames;
    }
    const std::vector<MorphMapNotes::Drawn>& drawn() { return map.getNotes().drawn(); }
    void expectClear() {
        const auto& notes = drawn();
        for (size_t i = 0; i < notes.size(); ++i) {
            const auto area = notes[i].bounds();
            EXPECT_TRUE(map.getPlotArea().contains(area)) << notes[i].name << " leaves the plot: " << area.toString();
            for (size_t j = i + 1; j < notes.size(); ++j)
                EXPECT_FALSE(area.intersects(notes[j].bounds())) << notes[i].name << " over " << notes[j].name;
            for (int d = 0; d < map.getNumDots(); ++d) {
                const auto dot = juce::Rectangle<float>(12.0f, 12.0f).withCentre(map.getDotCentre(d));
                EXPECT_FALSE(area.intersects(dot)) << notes[i].name << " hides " << map.getDots()[(size_t)d].name;
            }
        }
    }

    MorphMap map;
    double now = 1000.0;

private:
    AnimationMode previous_ = AnimationMode::followSystem;
};

} // namespace

TEST_F(MapNotes, ANoteInTheOpenIsDrawnWhereItsVoiceIsWithItsName) {
    MorphNoteDots::Dots dots{};
    sound(dots, 3, 60, 0.35f, 0.7f);
    settle(dots);
    ASSERT_EQ(drawn().size(), 1u);
    EXPECT_EQ(drawn()[0].name, "C3");
    EXPECT_LT(drawn()[0].centre().getDistanceFrom(map.toPixels(0.35f, 0.7f)), 0.1f);
    EXPECT_FLOAT_EQ(drawn()[0].amount, 1.0f);
}

TEST_F(MapNotes, SoundWithNoPitchOnTheCursorIsNotANote) {
    MorphNoteDots::Dots dots{};
    sound(dots, 0, -1, 0.5f, 0.5f);
    settle(dots);
    EXPECT_TRUE(drawn().empty());
    sound(dots, 0, -1, 0.2f, 0.3f, 0); // Random sent it to a snapshot
    settle(dots);
    EXPECT_EQ(drawn().size(), 1u);
}

TEST_F(MapNotes, NotesOnASnapshotStandBesideItAndCoverNothing) {
    for (int count = 1; count <= 8; ++count) {
        MorphNoteDots::Dots dots{};
        for (int v = 0; v < count; ++v)
            sound(dots, v, 60 + v, 0.2f, 0.3f, 0);
        settle(dots);
        SCOPED_TRACE(count);
        ASSERT_EQ((int)drawn().size(), count);
        expectClear();
        for (const auto& n : drawn())
            EXPECT_LT(n.centre().getDistanceFrom(map.getDotCentre(0)), 75.0f) << n.name << " belongs to its snapshot";
    }
}

TEST_F(MapNotes, NotesOnTheLowestSnapshotAndOnTheRingStayInThePlot) {
    MorphNoteDots::Dots dots{};
    for (int v = 0; v < 3; ++v)
        sound(dots, v, 48 + v, 0.5f, 1.0f, 2);
    for (int v = 3; v < 6; ++v)
        sound(dots, v, 60 + v, 0.5f, 0.5f);
    settle(dots);
    ASSERT_EQ(drawn().size(), 6u);
    expectClear();
}

TEST_F(MapNotes, ANoteGrowsInAndShrinksOutWhereItWas) {
    MorphNoteDots::Dots dots{};
    sound(dots, 0, 60, 0.35f, 0.7f);
    EXPECT_TRUE(map.syncNotes(dots, now));
    EXPECT_FLOAT_EQ(drawn().at(0).amount, 0.0f) << "the first frame is the small one";
    float last = 0.0f;
    int frames = 0;
    while (drawn().at(0).amount < 1.0f && ++frames < 100) {
        map.syncNotes(dots, now += kFrame);
        EXPECT_GE(drawn()[0].amount, last);
        EXPECT_LT(drawn()[0].amount - last, 0.25f);
        last = drawn()[0].amount;
    }
    EXPECT_GT(frames, 5);
    const auto place = drawn()[0].centre();
    dots[0].sounding = false;
    map.syncNotes(dots, now += kFrame);
    ASSERT_EQ(drawn().size(), 1u) << "it does not just vanish";
    EXPECT_TRUE(drawn()[0].leaving);
    map.syncNotes(dots, now += 3.0 * kFrame);
    ASSERT_EQ(drawn().size(), 1u);
    EXPECT_LT(drawn()[0].amount, 1.0f);
    EXPECT_EQ(drawn()[0].centre(), place);
    settle(dots);
    EXPECT_TRUE(drawn().empty());
}

TEST_F(MapNotes, AVoiceThatGlidesTakesItsDotAlongWithoutAJump) {
    MorphNoteDots::Dots dots{};
    sound(dots, 0, 60, 0.2f, 0.3f, 0);
    settle(dots);
    auto last = drawn().at(0).centre();
    for (int i = 1; i <= 60; ++i) { // past the ring's column, on to the next snapshot
        dots[0].position[0] = 0.2f + 0.6f * (float)i / 60.0f;
        map.syncNotes(dots, now += kFrame);
        const auto at = drawn().at(0).centre();
        EXPECT_LT(at.getDistanceFrom(last), 12.0f) << "step " << i;
        last = at;
    }
    settle(dots);
    EXPECT_LT(drawn()[0].centre().getDistanceFrom(map.getDotCentre(1)), 40.0f);
}

TEST_F(MapNotes, NothingSoundingAndNotesAtRestAskForNoFrames) {
    MorphNoteDots::Dots dots{};
    EXPECT_FALSE(map.syncNotes(dots, now));
    sound(dots, 0, 60, 0.35f, 0.7f);
    EXPECT_GT(settle(dots), 0);
    EXPECT_FALSE(map.syncNotes(dots, now += 500.0)) << "a held note that stays put";
}

TEST_F(MapNotes, ReduceMotionFadesInPlace) {
    synth::ui::setAnimationMode(AnimationMode::reduced);
    MorphNoteDots::Dots dots{};
    sound(dots, 0, 60, 0.35f, 0.7f);
    const int frames = settle(dots);
    EXPECT_GE(frames, 2);
    EXPECT_LE(frames, 8) << "80 ms";
    synth::ui::setAnimationMode(AnimationMode::off);
    dots[0].sounding = false;
    map.syncNotes(dots, now += kFrame);
    EXPECT_TRUE(drawn().empty()) << "animations off: gone at once";
}

// Drawn in the software renderer: the native one antialiases text differently from machine to machine.
TEST_F(MapNotes, TheDotAndItsNameAreOnTheMap) {
    const auto picture = [&] {
        juce::Image image(juce::Image::ARGB, map.getWidth(), map.getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        map.paint(g);
        return image;
    };
    const auto before = picture();
    MorphNoteDots::Dots dots{};
    sound(dots, 0, 60, 0.35f, 0.7f);
    settle(dots);
    const auto after = picture();
    const auto changedIn = [&](juce::Rectangle<int> area) {
        int changed = 0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                changed += before.getPixelAt(x, y) != after.getPixelAt(x, y) ? 1 : 0;
        return changed;
    };
    const auto& note = drawn().at(0);
    EXPECT_GT(changedIn(note.labelBounds().getSmallestIntegerContainer()), 10) << "the name";
    EXPECT_GT(changedIn(juce::Rectangle<float>(6.0f, 6.0f).withCentre(note.centre()).toNearestInt()), 10) << "the dot";
}

// The dots are painted, not components: a press on one reaches the snapshot or the ring under it.
TEST_F(MapNotes, TakeNoClicks) {
    MorphNoteDots::Dots dots{};
    const int children = map.getNumChildComponents();
    sound(dots, 0, 60, 0.35f, 0.7f);
    settle(dots);
    EXPECT_EQ(map.getNumChildComponents(), children);
}
