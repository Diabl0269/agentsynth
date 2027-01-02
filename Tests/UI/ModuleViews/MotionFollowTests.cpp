// MotionFollowTests.cpp -- a view that follows a moving value draws it on display-rate frames while it moves and on no
// frame while it rests: the pump itself, and the sweep over every UI file that reads a modulated value (the morph
// cursor and the response curve on frames: FrequencyResponseModulationTests.cpp, MotionFollow.*). Guards the
// bug kind timer-paced-motion: every UI file that reads a modulated value follows it on MotionFramePump frames or is
// owed by an open ticket.
// Regression test for FRO3027: the Filter card's morph cursor and response curve stepped at the card's 15 Hz and the
// view's 30 Hz ticks in a screen capture of automated Morph X / Y and Shift.
#include "../SourceScan.h"
#include "Modules/VisualBuffer.h"
#include "UI/Layout/MotionFramePump.h"
#include "UI/ModuleViews/CurveEditor/PlayheadFollower.h"
#include <cmath>
#include <gtest/gtest.h>
#include <map>
#include <regex>
#include <set>
#include <vector>

using namespace synth::ui;
using synth::PlayheadSnapshot;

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
        {"Source/UI/ModuleViews/ModReadout/ModReadoutModel.cpp", "the open panel's pump re-reads it"},
        {"Source/UI/ModuleViews/ShapeEditor/ModuleShapesAdapter.cpp",
         "the cursor it feeds is followed by ShapeMapController's pump"},
        {"Source/UI/ModuleViews/ShapeEditor/FilterShapesAdapter.cpp",
         "the blend it feeds is read on the same frames (the card's curve view, onFollowFrame)"},
        {"Source/UI/ModuleViews/ShapeEditor/LfoShapesAdapter.cpp",
         "the blend it feeds is read on the same frames (the card's curve, onFollowFrame)"},
        {"Source/UI/ModuleViews/WavetableDisplayComponent.h", "its own framePump"},
        {"Source/UI/Graph/ModuleComponent/ModuleComponentEnvelopeCard.cpp", "the card's markerPump"},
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
    EXPECT_NE(texts.at("Source/UI/ModuleViews/ModReadout/ModReadoutPanel.h").find("MotionFramePump"),
              std::string::npos);
    EXPECT_NE(texts.at("Source/UI/ModuleViews/WavetableDisplayComponent.h").find("MotionFramePump"), std::string::npos);
    EXPECT_NE(texts.at("Source/UI/Graph/ModuleComponent/ModuleComponentEnvelopeCard.cpp").find("MotionFramePump"),
              std::string::npos);
}

TEST(MotionFollow, EveryMovingMarkerReaderFollowsOnDisplayRateFrames) {
    namespace scan = synth::test::source_scan;
    const std::regex reads(R"(\bget(PhaseForUI|Playhead(Stage|Progress|ForUI))\s*\()");
    int readers = 0;
    for (const auto& [file, text] : scan::sourceTexts()) {
        if (file.rfind("Source/UI/", 0) != 0 || !std::regex_search(text, reads))
            continue;
        ++readers;
        EXPECT_NE(text.find("MotionFramePump"), std::string::npos)
            << file << " reads a moving position: follow it on a MotionFramePump through a PlayheadFollower (a timer "
            << "tick steps the marker)";
    }
    EXPECT_GT(readers, 0);
}

// --- The marker between two published blocks (PlayheadFollower) and the one-word hand-off ----------------

namespace {

/** An audio side publishing `rate` cycles a second every `blockMs`, read by a screen drawing every `frameMs`. */
std::vector<float> run(PlayheadFollower& follower, double rate, double blockMs, double frameMs, double totalMs) {
    std::vector<float> drawn;
    for (double now = 0.0; now < totalMs; now += frameMs) {
        const double blocks = std::floor(now / blockMs);
        const double phase = rate * blocks * blockMs / 1000.0;
        PlayheadSnapshot s;
        s.position = (float)(phase - std::floor(phase));
        s.ratePerSecond = (float)rate;
        s.publish = (std::uint8_t)((int)blocks & 0x3f);
        drawn.push_back(follower.advance(s, now));
    }
    return drawn;
}

float forwardStep(float from, float to) {
    const float d = to - from;
    return d - std::floor(d);
}

} // namespace

TEST(PlayheadFollower, StepsEvenlyAt60And120HzWhateverTheBlockSize) {
    for (const double frameMs : {1000.0 / 60.0, 1000.0 / 120.0}) {
        for (const double blockMs : {512.0 / 48.0, 2048.0 / 48.0, 4096.0 / 48.0}) {
            PlayheadFollower follower(PlayheadFollower::Wrap::cycle);
            const double rate = 0.7;
            const auto drawn = run(follower, rate, blockMs, frameMs, 3000.0);
            const float ideal = (float)(rate * frameMs / 1000.0);
            for (size_t i = drawn.size() / 3; i < drawn.size(); ++i) {
                const float step = forwardStep(drawn[i - 1], drawn[i]);
                EXPECT_GT(step, ideal * 0.5f) << "frame " << frameMs << " block " << blockMs << " i " << i;
                EXPECT_LT(step, ideal * 1.5f) << "frame " << frameMs << " block " << blockMs << " i " << i;
            }
        }
    }
}

TEST(PlayheadFollower, NeverGoesBackwardsThroughManyCycleWraps) {
    PlayheadFollower follower(PlayheadFollower::Wrap::cycle);
    const auto drawn = run(follower, 3.0, 2048.0 / 48.0, 1000.0 / 60.0, 4000.0);
    for (size_t i = 1; i < drawn.size(); ++i)
        EXPECT_LT(forwardStep(drawn[i - 1], drawn[i]), 0.5f) << "a backwards step reads as almost a whole cycle " << i;
}

TEST(PlayheadFollower, ARetriggerJumpsInsteadOfGliding) {
    PlayheadFollower follower(PlayheadFollower::Wrap::cycle);
    PlayheadSnapshot s{0.6f, 1.0f, 1, 0, 0};
    follower.advance(s, 0.0);
    follower.advance(s, 16.0);
    const PlayheadSnapshot retriggered{0.0f, 1.0f, 2, 1, 0};
    EXPECT_FLOAT_EQ(follower.advance(retriggered, 32.0), 0.0f);
}

TEST(PlayheadFollower, HoldsStillOnceNothingIsPublished) {
    PlayheadFollower follower(PlayheadFollower::Wrap::cycle);
    const PlayheadSnapshot s{0.25f, 1.0f, 5, 0, 0};
    float last = 0.0f;
    for (double now = 0.0; now < 400.0; now += 16.0)
        last = follower.advance(s, now);
    EXPECT_FALSE(follower.isMoving()) << "a muted or bypassed LFO must let the frames stop";
    EXPECT_FLOAT_EQ(follower.advance(s, 1000.0), last);
    EXPECT_LT(last, 0.6f) << "it runs on only briefly after the last block";
}

TEST(PlayheadFollower, AStageStopsAtItsEndAndTheNextStageStartsFromItsOwnPosition) {
    PlayheadFollower follower(PlayheadFollower::Wrap::clamp);
    PlayheadSnapshot s{0.9f, 4.0f, 1, 0, 1};
    for (double now = 0.0; now < 200.0; now += 16.0)
        EXPECT_LE(follower.advance(s, now), 1.0f);
    const PlayheadSnapshot next{0.05f, 2.0f, 2, 1, 3};
    EXPECT_NEAR(follower.advance(next, 216.0), 0.05f, 1e-4f);
}

TEST(PlayheadSnapshot, ComesBackOutOfTheOneWordAsItWentIn) {
    synth::AtomicPlayhead word;
    word.store({0.5f, 12.25f, 63, 7, 5});
    const auto s = word.load();
    EXPECT_NEAR(s.position, 0.5f, 1.0f / 65535.0f);
    EXPECT_FLOAT_EQ(s.ratePerSecond, 12.25f);
    EXPECT_EQ(s.publish, 63);
    EXPECT_EQ(s.restart, 7);
    EXPECT_EQ(s.stage, 5);
}
