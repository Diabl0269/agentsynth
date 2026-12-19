// MotionFollowTests.cpp -- a view that follows a moving value draws it on display-rate frames while it moves and on no
// frame while it rests: the morph map's cursor (card and editor window) and the Filter's response curve. Guards the
// bug kind timer-paced-motion: every UI file that reads a modulated value follows it on MotionFramePump frames or is
// owed by an open ticket.
// Regression test for FRO3027: the Filter card's morph cursor and response curve stepped at the card's 15 Hz and the
// view's 30 Hz ticks in a screen capture of automated Morph X / Y and Shift.
#include "../SourceScan.h"
#include "Modules/FilterModule.h"
#include "ShapeEditor/ShapeEditorTestHelpers.h"
#include "UI/Layout/MotionFramePump.h"
#include "UI/ModuleViews/FrequencyResponseComponent.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"
#include <cmath>
#include <gtest/gtest.h>
#include <map>
#include <regex>
#include <set>

using namespace synth::ui;
using namespace synth::ui::test;

namespace {

constexpr double kSampleRate = 48000.0;
constexpr int kBlock = 256;

void setValue(FilterModule& m, const char* id, float value) {
    auto* p = findParameterByID(&m, id);
    ASSERT_NE(p, nullptr) << id;
    p->setValueNotifyingHost(p->convertTo0to1(value));
}

/** One block with `cv` held on `channel`. */
void runBlock(FilterModule& m, int channel, float cv) {
    juce::AudioBuffer<float> buffer(m.getTotalNumInputChannels(), kBlock);
    buffer.clear();
    for (int i = 0; i < kBlock; ++i)
        buffer.setSample(channel, i, cv);
    juce::MidiBuffer midi;
    m.processBlock(buffer, midi);
}

void quietFrames(MotionFramePump& pump, int frames) {
    for (int i = 0; i < frames; ++i)
        pump.frameForTest();
}

} // namespace

TEST(MotionFramePump, RunsNoFrameUntilStartedAndStopsAfterTheQuietFrames) {
    juce::Component host;
    MotionFramePump pump{host};
    int calls = 0;
    bool moving = true;
    pump.onFrame = [&] {
        ++calls;
        return moving;
    };
    pump.frameForTest();
    EXPECT_EQ(calls, 0) << "an idle pump runs no frame";
    pump.start();
    quietFrames(pump, 10);
    EXPECT_EQ(calls, 10);
    EXPECT_TRUE(pump.isRunning()) << "frames that move keep it running";
    moving = false;
    quietFrames(pump, MotionFramePump::kQuietFrames - 1);
    EXPECT_TRUE(pump.isRunning());
    pump.frameForTest();
    EXPECT_FALSE(pump.isRunning()) << "it stops on its own once the value rests";
    const int before = calls;
    quietFrames(pump, 5);
    EXPECT_EQ(calls, before) << "a stopped pump costs nothing";
}

TEST(MotionFramePump, AStartWhileRunningRestartsTheQuietCount) {
    juce::Component host;
    MotionFramePump pump{host};
    pump.onFrame = [] { return false; };
    pump.start();
    quietFrames(pump, MotionFramePump::kQuietFrames - 1);
    pump.start();
    quietFrames(pump, MotionFramePump::kQuietFrames - 1);
    EXPECT_TRUE(pump.isRunning());
}

TEST(MotionFollow, AMovingMorphCursorFollowsOnEveryFrameAndAnIdleOneRunsNone) {
    ShapeRig rig;
    setValue(*rig.filter, "filterType", (float)FilterModule::kCustomTypeIndex);
    rig.filter->prepareToPlay(kSampleRate, kBlock);
    MorphMap map;
    map.setSize(252, 150);
    ShapeMapController controller{map, *rig.adapter};
    controller.refresh();
    auto& pump = controller.getFollowPump();

    controller.pollCursor();
    controller.pollCursor();
    EXPECT_FALSE(pump.isRunning()) << "a resting cursor starts no frames";

    runBlock(*rig.filter, FilterModule::kMorphXCVChannel, 0.1f);
    controller.pollCursor();
    ASSERT_TRUE(pump.isRunning()) << "the tick that sees the cursor move starts the frames";
    // Between two ticks the value moves on every audio block; each display frame draws where it is now.
    for (int step = 2; step <= 6; ++step) {
        const float cv = 0.05f * (float)step;
        runBlock(*rig.filter, FilterModule::kMorphXCVChannel, cv);
        pump.frameForTest();
        EXPECT_NEAR(map.getCursor().x, 0.5f + cv, 1e-4f) << "frame " << step;
    }
    quietFrames(pump, MotionFramePump::kQuietFrames);
    EXPECT_FALSE(pump.isRunning()) << "the frames stop once the cursor rests";
}

TEST(MotionFollow, TheCursorsSpokenNamesCatchUpOnlyWhenItRests) {
    ShapeRig rig;
    setValue(*rig.filter, "filterType", (float)FilterModule::kCustomTypeIndex);
    rig.filter->prepareToPlay(kSampleRate, kBlock);
    MorphMap map;
    map.setSize(252, 150);
    ShapeMapController controller{map, *rig.adapter};
    controller.refresh();
    runBlock(*rig.filter, FilterModule::kMorphXCVChannel, 0.1f);
    controller.pollCursor();
    auto* stop = map.getCursorStop();
    ASSERT_NE(stop, nullptr);
    const auto named = stop->getTitle();

    runBlock(*rig.filter, FilterModule::kMorphXCVChannel, 0.3f);
    controller.getFollowPump().frameForTest();
    EXPECT_EQ(stop->getTitle(), named) << "a frame in motion leaves the name alone (no screen-reader flood)";
    controller.getFollowPump().frameForTest();
    EXPECT_NE(stop->getTitle(), named) << "the first frame at rest names where the cursor is";
}

TEST(MotionFollow, TheResponseCurveFollowsOnFramesWhileItMovesAndRunsNoneAtRest) {
    FilterModule filter;
    setValue(filter, "filterType", (float)FilterModule::kCustomTypeIndex);
    filter.prepareToPlay(kSampleRate, kBlock);
    FrequencyResponseComponent view(filter);
    auto& pump = view.getCurvePump();
    view.timerCallback();
    pump.stop();
    const int settled = view.getRecomputeCountForTest();
    view.timerCallback();
    view.timerCallback();
    EXPECT_FALSE(pump.isRunning()) << "a resting curve starts no frames";
    EXPECT_EQ(view.getRecomputeCountForTest(), settled);

    runBlock(filter, FilterModule::kShiftCVChannel, 0.1f);
    view.timerCallback();
    ASSERT_TRUE(pump.isRunning());
    for (int step = 2; step <= 5; ++step) {
        runBlock(filter, FilterModule::kShiftCVChannel, 0.1f * (float)step);
        pump.frameForTest();
    }
    EXPECT_EQ(view.getRecomputeCountForTest(), settled + 5) << "one recompute per frame that moved";
    view.timerCallback();
    EXPECT_EQ(view.getRecomputeCountForTest(), settled + 5) << "a tick after the frames drew it recomputes nothing";
    quietFrames(pump, MotionFramePump::kQuietFrames);
    EXPECT_FALSE(pump.isRunning());
    EXPECT_EQ(view.getRecomputeCountForTest(), settled + 5) << "quiet frames recompute nothing";
}

namespace {

/** Every Source/UI file that reads a processor's getModulated... getter, and how its picture follows the value. */
const std::map<std::string, const char*>& followsOnFrames() {
    static const std::map<std::string, const char*> files{
        {"Source/UI/ModuleViews/FrequencyResponseComponent.h", "its own curvePump"},
        {"Source/UI/ModuleViews/ShapeEditor/ModuleShapesAdapter.cpp",
         "the cursor it feeds is followed by ShapeMapController's pump"},
        {"Source/UI/ModuleViews/ShapeEditor/FilterShapesAdapter.cpp",
         "the blend it feeds is read on the same frames (the card's curve view, onFollowFrame)"},
    };
    return files;
}

/** Readers that still step at a timer's rate, each owed by an open ticket. Only shrinks. */
const std::map<std::string, const char*>& owedReaders() {
    static const std::map<std::string, const char*> files{
        {"Source/UI/ModuleViews/WavetableDisplayComponent.h", "FRO3028"},
        {"Source/UI/Graph/ModuleComponent/ModuleComponentEnvelopeCard.cpp", "FRO3028"},
    };
    return files;
}
constexpr size_t kOwedWhenBuilt = 2;

} // namespace

TEST(MotionFollow, EveryModulatedReaderFollowsOnDisplayRateFrames) {
    namespace scan = synth::test::source_scan;
    const std::regex reads(R"(\bgetModulated\w*\s*\()");
    std::set<std::string> readers;
    for (const auto& [file, text] : scan::sourceTexts())
        if (file.rfind("Source/UI/", 0) == 0 && std::regex_search(text, reads))
            readers.insert(file);
    ASSERT_FALSE(readers.empty());
    for (const auto& file : readers)
        EXPECT_TRUE(followsOnFrames().count(file) || owedReaders().count(file))
            << file << " draws a modulated value: follow it on a MotionFramePump while it moves (a gated tick steps "
            << "it in a capture), and register it in followsOnFrames()";
    for (const auto& [file, why] : followsOnFrames())
        EXPECT_TRUE(readers.count(file)) << "stale: " << file;
    for (const auto& [file, ticket] : owedReaders())
        EXPECT_TRUE(readers.count(file)) << "stale: " << file << " (" << ticket << ")";
    EXPECT_LE(owedReaders().size(), kOwedWhenBuilt) << "the owed list only shrinks";
    const auto texts = scan::sourceTexts();
    EXPECT_NE(texts.at("Source/UI/ModuleViews/FrequencyResponseComponent.h").find("MotionFramePump"),
              std::string::npos);
    EXPECT_NE(texts.at("Source/UI/ModuleViews/ShapeEditor/ShapeMapController.h").find("MotionFramePump"),
              std::string::npos);
}
