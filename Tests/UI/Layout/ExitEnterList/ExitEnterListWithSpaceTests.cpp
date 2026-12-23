// ExitEnterListWithSpaceTests.cpp: a new item and the space it takes are one movement
// (ExitEnterListPlan::moveWithSpace). At every moment the new slices fill exactly the room that has opened for them, on
// the way in and on the way out (bug kind: motion-out-of-step).
#include "UI/Layout/ExitEnterList/ExitEnterListMotion.h"
#include "UI/Layout/ReducedMotion.h"
#include <gtest/gtest.h>

using synth::ui::ExitEnterListItem;
using synth::ui::ExitEnterListMotion;
using synth::ui::ExitEnterListPlan;
using synth::ui::ExitEnterListRow;
using synth::ui::ExitEnterTimeline;
using synth::ui::ListAxis;

namespace {

// A, then three new rows pasted under it, then B.
std::vector<ExitEnterListRow> pasted() {
    return {{"A", 0, 40}, {"x", 40, 40}, {"y", 80, 60}, {"z", 140, 40}, {"B", 180, 40}};
}
std::vector<ExitEnterListRow> plain() { return {{"A", 0, 40}, {"B", 40, 40}}; }
const std::set<juce::String> kNew{"x", "y", "z"};

ExitEnterListMotion::Job jobFor(std::vector<ExitEnterListItem> items) {
    ExitEnterListMotion::Job job;
    job.axis = ListAxis::Vertical;
    job.area = {0, 0, 100, 300};
    job.picture = juce::Image(juce::Image::ARGB, 100, 300, true);
    job.items = std::move(items);
    return job;
}

// The new rows sit between A and B with no overlap, and their lengths add up to the room B has made.
void expectRowsFillTheSpace(const ExitEnterListMotion& motion) {
    const auto b = motion.drawnRectFor("B");
    ASSERT_TRUE(b.has_value());
    float edge = 40.0f; // A's end: the paste slot, which does not move
    float total = 0.0f;
    for (const auto& key : {"x", "y", "z"}) {
        const auto row = motion.drawnRectFor(key);
        if (!row)
            continue;
        EXPECT_NEAR(row->getY(), edge, 0.01f) << key << " overlaps its neighbour or leaves a hole";
        EXPECT_FLOAT_EQ(row->getWidth(), 100.0f) << key << " fills the opening across the list";
        edge = row->getBottom();
        total += row->getHeight();
    }
    EXPECT_NEAR(total, b->getY() - 40.0f, 0.01f);
}

struct ReducedGuard {
    explicit ReducedGuard(bool on) { synth::ui::setReducedMotionForTest(on); }
    ~ReducedGuard() { synth::ui::setReducedMotionForTest(std::nullopt); }
};

} // namespace

TEST(ExitEnterListWithSpace, NewRowsFillTheOpeningSpaceAtEveryMoment) {
    ReducedGuard reduced(false);
    auto items = ExitEnterListPlan::forInsertion(pasted(), {"x", "y", "z"}, 300.0f);
    ASSERT_TRUE(ExitEnterListPlan::moveWithSpace(items, kNew));
    const auto timeline = ExitEnterListPlan::timelineFor(items);
    EXPECT_TRUE(timeline.together);
    EXPECT_FALSE(timeline.reverse);
    EXPECT_FALSE(timeline.outline);
    EXPECT_DOUBLE_EQ(timeline.totalMs(), ExitEnterTimeline::kWithSpaceMs);

    juce::Component host;
    ExitEnterListMotion motion(host);
    ASSERT_TRUE(motion.start(jobFor(items)));
    for (const double fraction : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        SCOPED_TRACE(fraction);
        motion.applyAtMs(ExitEnterTimeline::kWithSpaceMs * fraction);
        expectRowsFillTheSpace(motion);
    }
    EXPECT_FLOAT_EQ(motion.drawnRectFor("B")->getY(), 180.0f);
    EXPECT_FLOAT_EQ(motion.drawnRectFor("y")->getHeight(), 60.0f);
}

TEST(ExitEnterListWithSpace, LeavingRowsShrinkAsTheSpaceCloses) {
    ReducedGuard reduced(false);
    auto items = ExitEnterListPlan::forRemoval(pasted(), plain(), 300.0f);
    ASSERT_TRUE(ExitEnterListPlan::moveWithSpace(items, kNew));
    const auto timeline = ExitEnterListPlan::timelineFor(items);
    EXPECT_TRUE(timeline.together);
    EXPECT_TRUE(timeline.reverse);

    juce::Component host;
    ExitEnterListMotion motion(host);
    ASSERT_TRUE(motion.start(jobFor(items)));
    for (const double fraction : {0.0, 0.25, 0.5, 0.75}) {
        SCOPED_TRACE(fraction);
        motion.applyAtMs(ExitEnterTimeline::kWithSpaceMs * fraction);
        expectRowsFillTheSpace(motion);
    }
    motion.applyAtMs(ExitEnterTimeline::kWithSpaceMs);
    EXPECT_FALSE(motion.drawnRectFor("x").has_value());
    EXPECT_FLOAT_EQ(motion.drawnRectFor("B")->getY(), 40.0f);
}

TEST(ExitEnterListWithSpace, OneUnknownRowKeepsThePlainSequence) {
    auto items = ExitEnterListPlan::forInsertion(pasted(), {"x", "y", "z"}, 300.0f);
    EXPECT_FALSE(ExitEnterListPlan::moveWithSpace(items, {"x", "y"}));
    EXPECT_FALSE(ExitEnterListPlan::timelineFor(items).together);
}

TEST(ExitEnterListWithSpace, ReduceMotionFadesInPlaceAsBefore) {
    ReducedGuard reduced(true);
    auto items = ExitEnterListPlan::forInsertion(pasted(), {"x", "y", "z"}, 300.0f);
    ASSERT_TRUE(ExitEnterListPlan::moveWithSpace(items, kNew));
    juce::Component host;
    ExitEnterListMotion motion(host);
    ASSERT_TRUE(motion.start(jobFor(items)));
    EXPECT_FALSE(motion.timeline().together);
    motion.applyAtMs(ExitEnterTimeline::kGapMs + ExitEnterTimeline::kGrowMs * 0.5);
    EXPECT_FLOAT_EQ(motion.drawnRectFor("y")->getY(), 80.0f);
    EXPECT_FLOAT_EQ(motion.drawnRectFor("y")->getHeight(), 60.0f);
}

// A row the new ones push out of view has no pixels in the picture of the new list: it slides out, never vanishes.
TEST(ExitEnterListWithSpace, ARowPushedOutOfViewIsDrawnFromThePictureOfTheOldList) {
    ReducedGuard reduced(false);
    auto items = ExitEnterListPlan::forInsertion({{"A", 0, 40}, {"x", 40, 60}, {"B", 100, 40}}, {"x"}, 90.0f);
    ASSERT_TRUE(ExitEnterListPlan::moveWithSpace(items, {"x"}));
    auto job = jobFor(items);
    job.area = {0, 0, 100, 90};
    job.picture = juce::Image(juce::Image::ARGB, 100, 90, true, juce::SoftwareImageType());
    job.otherPicture = juce::Image(juce::Image::ARGB, 100, 90, true, juce::SoftwareImageType());
    job.otherPicture.clear({0, 40, 100, 40}, juce::Colours::red); // B where it stood before
    job.otherRows = {{"A", 0, 40}, {"B", 40, 40}};
    job.background = juce::Colours::black;

    juce::Component host;
    ExitEnterListMotion motion(host);
    ASSERT_TRUE(motion.start(std::move(job)));
    auto* overlay = motion.overlayComponent();
    const auto pixelAt = [overlay](int y) {
        juce::Image frame(juce::Image::ARGB, 100, 90, true, juce::SoftwareImageType());
        juce::Graphics g(frame);
        overlay->paint(g);
        return frame.getPixelAt(50, y);
    };
    motion.applyAtMs(0.0);
    EXPECT_EQ(pixelAt(60), juce::Colours::red) << "B still shows where it was on the first frame";
    motion.applyAtMs(ExitEnterTimeline::kWithSpaceMs * 0.25);
    const int top = juce::roundToInt(motion.drawnRectFor("B")->getY());
    EXPECT_EQ(pixelAt(top + 5), juce::Colours::red) << "and slides down from there";
}
