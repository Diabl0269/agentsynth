// MotionFollowTests.cpp -- a view that follows a moving value draws it on display-rate frames while it moves and on no
// frame while it rests: the pump itself, and the sweep over every UI file that reads a modulated value (the morph
// cursor and the response curve on frames: FrequencyResponseModulationTests.cpp, MotionFollow.*). Guards the
// bug kind timer-paced-motion: every UI file that reads a modulated value follows it on MotionFramePump frames or is
// owed by an open ticket.
// Regression test for FRO3027: the Filter card's morph cursor and response curve stepped at the card's 15 Hz and the
// view's 30 Hz ticks in a screen capture of automated Morph X / Y and Shift.
#include "../SourceScan.h"
#include "UI/Layout/MotionFramePump.h"
#include <gtest/gtest.h>
#include <map>
#include <regex>
#include <set>

using namespace synth::ui;

namespace {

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

namespace {

/** Every Source/UI file that reads a processor's getModulated... getter, and how its picture follows the value. */
const std::map<std::string, const char*>& followsOnFrames() {
    static const std::map<std::string, const char*> files{
        {"Source/UI/ModuleViews/FrequencyResponseComponent.h", "its own curvePump"},
        {"Source/UI/ModuleViews/ShapeEditor/ModuleShapesAdapter.cpp",
         "the cursor it feeds is followed by ShapeMapController's pump"},
        {"Source/UI/ModuleViews/ShapeEditor/FilterShapesAdapter.cpp",
         "the blend it feeds is read on the same frames (the card's curve view, onFollowFrame)"},
        {"Source/UI/ModuleViews/WavetableDisplayComponent.h", "its own framePump"},
        {"Source/UI/Graph/ModuleComponent/ModuleComponentEnvelopeCard.cpp", "the card's envelopePump"},
    };
    return files;
}

/** Readers that still step at a timer's rate, each owed by an open ticket. Only shrinks. */
const std::map<std::string, const char*>& owedReaders() {
    static const std::map<std::string, const char*> files{};
    return files;
}
constexpr size_t kOwedWhenBuilt = 0;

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
    EXPECT_NE(texts.at("Source/UI/ModuleViews/WavetableDisplayComponent.h").find("MotionFramePump"), std::string::npos);
    EXPECT_NE(texts.at("Source/UI/Graph/ModuleComponent/ModuleComponentEnvelopeCard.cpp").find("MotionFramePump"),
              std::string::npos);
}
