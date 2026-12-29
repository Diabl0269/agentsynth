// FrequencyResponseModulationTests.cpp -- the Filter card's response view and the shape map follow modulation of
// every control they read: each CV target the Filter offers either moves the plotted curve when only its CV moves,
// or is listed below with the reason it does not reach the response.
#include "Modules/Filter/CustomFilterBlend.h"
#include "Modules/Filter/CustomFilterDrive.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "ShapeEditor/ShapeEditorTestHelpers.h"
#include "UI/Layout/MotionFramePump.h"
#include "UI/ModuleViews/FrequencyResponseComponent.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/ShapeEditor/LfoShapesAdapter.h"
#include "UI/ModuleViews/ShapeEditor/ShapeListEditor.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"
#include <cmath>
#include <gtest/gtest.h>
#include <set>
#include <thread>

using namespace synth::ui;
using namespace synth::ui::test;

namespace {

constexpr double kSampleRate = 48000.0;
constexpr int kBlock = 256;
constexpr int kLpf24 = 0;
constexpr int kNotch = 6;
constexpr float kCV = 0.4f;
constexpr float kMovedDb = 0.25f; // a curve that moved by less than this anywhere did not visibly move

void setValue(FilterModule& m, const char* id, float value) {
    auto* p = findParameterByID(&m, id);
    ASSERT_NE(p, nullptr) << id;
    p->setValueNotifyingHost(p->convertTo0to1(value));
}

/** One block: a quiet sine on Audio L and, when `channel` >= 0, `cv` held on that channel. */
void runBlock(FilterModule& m, int channel, float cv) {
    juce::AudioBuffer<float> buffer(m.getTotalNumInputChannels(), kBlock);
    buffer.clear();
    for (int i = 0; i < kBlock; ++i)
        buffer.setSample(0, i, 0.05f * std::sin(juce::MathConstants<float>::twoPi * 300.0f * (float)i / 48000.0f));
    if (channel >= 0)
        for (int i = 0; i < kBlock; ++i)
            buffer.setSample(channel, i, cv);
    juce::MidiBuffer midi;
    m.processBlock(buffer, midi);
}

std::vector<float> plotted(FrequencyResponseComponent& view) {
    view.timerCallback();
    std::vector<float> db(1024);
    for (int i = 0; i < 1024; ++i)
        db[(size_t)i] = view.getMagnitudeDbForTest(i);
    return db;
}

float largestChange(const std::vector<float>& a, const std::vector<float>& b) {
    float most = 0.0f;
    for (size_t i = 0; i < a.size(); ++i)
        most = std::max(most, std::abs(a[i] - b[i]));
    return most;
}

/** The CV targets that do not reach the drawn response, per filter type, each with the reason. */
std::string whyNotPlotted(const juce::String& paramId, int type) {
    static const std::set<juce::String> customOnly{"morphX", "morphY", "morphZ", "morph4",
                                                   "morph5", "morph6", "shift",  "depth"};
    if (paramId == "outputLevel" || paramId == "mix" || paramId == "pan")
        return "the output stage after the filter, not its response";
    if (paramId == "keyTrack")
        return "moves the cutoff only through the Pitch input, which is empty here";
    if (customOnly.count(paramId) > 0 && type != FilterModule::kCustomTypeIndex)
        return "a Custom-only control";
    if (paramId == "drive" && (type == kNotch || type == FilterModule::kCustomTypeIndex))
        return "Notch and Custom ignore Drive";
    return {};
}

/** Seven shapes and Morph 4, 5 and 6 on, each shape at its own place on them. */
void addDirections(FilterModule& filter) {
    auto shapes = filter.getCustomShapes();
    while (shapes.shapes.size() < 7)
        shapes.shapes.push_back(shapes.shapes.front());
    for (size_t i = 0; i < shapes.shapes.size(); ++i) {
        shapes.shapes[i].position.resize(6, 0.5f);
        shapes.shapes[i].position[2] = i % 2 == 0 ? 0.0f : 1.0f;
        for (size_t axis = 3; axis < 6; ++axis)
            shapes.shapes[i].position[axis] = i == axis ? 1.0f : 0.0f;
    }
    filter.setCustomShapes(shapes);
    for (const auto* id : {"morph4d", "morph5d", "morph6d"})
        setValue(filter, id, 1.0f);
}

} // namespace

// Regression test for FRO1190: only Cutoff (and Resonance in Custom) followed modulation; Resonance in the other types,
// Drive and Custom's Morph X/Y, Shift and Depth stayed at the knob while the sound moved.
TEST(FrequencyResponseModulation, EveryCvTargetTheViewReadsMovesTheCurveWhenOnlyItsCvMoves) {
    for (const int type : {kLpf24, kNotch, FilterModule::kCustomTypeIndex}) {
        for (const bool poly : {false, true}) {
            FilterModule filter;
            setValue(filter, "filterType", (float)type);
            setValue(filter, "poly", poly ? 1.0f : 0.0f);
            setValue(filter, "morph3d", 1.0f); // Morph Z moves the sound only in 3D
            addDirections(filter);             // and Morph 4..6 only with their switch and enough shapes
            filter.prepareToPlay(kSampleRate, kBlock);
            FrequencyResponseComponent view(filter);
            for (const auto& target : filter.getModulationTargets()) {
                SCOPED_TRACE(target.paramId.toStdString() + " type " + std::to_string(type) +
                             (poly ? " poly" : " mono"));
                runBlock(filter, -1, 0.0f);
                const auto atRest = plotted(view);
                runBlock(filter, target.channelIndex, kCV);
                const auto modulated = plotted(view);
                const std::string reason = whyNotPlotted(target.paramId, type);
                if (reason.empty())
                    EXPECT_GT(largestChange(atRest, modulated), kMovedDb) << "the curve stayed at the knob value";
                else
                    EXPECT_LT(largestChange(atRest, modulated), kMovedDb) << "listed as not plotted: " << reason;
            }
        }
    }
}

TEST(FrequencyResponseModulation, NothingIsRecomputedWhileNothingMoves) {
    FilterModule filter;
    setValue(filter, "filterType", (float)FilterModule::kCustomTypeIndex);
    filter.prepareToPlay(kSampleRate, kBlock);
    FrequencyResponseComponent view(filter);
    runBlock(filter, FilterModule::kMorphXCVChannel, kCV);
    view.timerCallback();
    const int count = view.getRecomputeCountForTest();
    runBlock(filter, FilterModule::kMorphXCVChannel, kCV);
    view.timerCallback();
    view.timerCallback();
    EXPECT_EQ(view.getRecomputeCountForTest(), count) << "same modulated state: no recompute, no repaint";
    runBlock(filter, FilterModule::kMorphXCVChannel, -kCV);
    view.timerCallback();
    EXPECT_EQ(view.getRecomputeCountForTest(), count + 1);
}

TEST(FrequencyResponseModulation, AKnobTurnShowsWithoutAudioRunning) {
    FilterModule filter;
    FrequencyResponseComponent view(filter);
    const auto before = plotted(view);
    setValue(filter, "resonance", 0.8f);
    EXPECT_GT(largestChange(before, plotted(view)), 3.0f);
    setValue(filter, "drive", 6.0f);
    EXPECT_FLOAT_EQ(filter.getModulatedDrive(), 6.0f);
}

TEST(FrequencyResponseModulation, DriveLiftMatchesTheLadderBelowItsSaturation) {
    // The view lifts the ladder types by the Drive stage's small-signal gain; a quiet sine through the real filter
    // rises by the same.
    auto levelAt = [](float drive) {
        FilterModule filter;
        setValue(filter, "cutoff", 5000.0f);
        setValue(filter, "resonance", 0.0f);
        setValue(filter, "drive", drive);
        filter.prepareToPlay(kSampleRate, kBlock);
        float rms = 0.0f;
        for (int b = 0; b < 40; ++b) {
            juce::AudioBuffer<float> buffer(filter.getTotalNumInputChannels(), kBlock);
            buffer.clear();
            for (int i = 0; i < kBlock; ++i)
                buffer.setSample(0, i,
                                 0.001f * std::sin(juce::MathConstants<float>::twoPi * 200.0f *
                                                   (float)(b * kBlock + i) / (float)kSampleRate));
            juce::MidiBuffer midi;
            filter.processBlock(buffer, midi);
            rms = buffer.getRMSLevel(0, 0, kBlock);
        }
        return 20.0f * std::log10(rms);
    };
    const float heard = levelAt(7.0f) - levelAt(1.0f);
    const float drawn = 20.0f * std::log10(synth::customfilterdrive::smallSignalGain(7.0f) /
                                           synth::customfilterdrive::smallSignalGain(1.0f));
    EXPECT_GT(drawn, 3.0f);
    EXPECT_NEAR(heard, drawn, 1.0f);
}

TEST(FrequencyResponseModulation, TheCardMapCursorFollowsMorphCv) {
    ShapeRig rig;
    setValue(*rig.filter, "filterType", (float)FilterModule::kCustomTypeIndex);
    rig.filter->prepareToPlay(kSampleRate, kBlock);
    MorphMap map;
    map.setSize(252, 150);
    ShapeMapController controller{map, *rig.adapter};
    controller.refresh();
    runBlock(*rig.filter, FilterModule::kMorphXCVChannel, kCV);
    controller.syncCursor();
    EXPECT_NEAR(map.getCursor().x, 0.5f + kCV, 1e-4f);
    EXPECT_NEAR(map.getCursor().y, 0.5f, 1e-4f);
    EXPECT_FLOAT_EQ(rig.filter->getCurrentMorphX(), 0.5f) << "showing the modulation never writes the knob";
}

TEST(FrequencyResponseModulation, TheEditorWindowMapCursorFollowsMorphCv) {
    ShapeRig rig;
    setValue(*rig.filter, "filterType", (float)FilterModule::kCustomTypeIndex);
    rig.filter->prepareToPlay(kSampleRate, kBlock);
    ShapeListEditor editor{rig.adapter, 0};
    runBlock(*rig.filter, FilterModule::kMorphYCVChannel, -kCV);
    const auto deadline = juce::Time::getMillisecondCounter() + 3000;
    while (std::abs(editor.getMap().getCursor().y - (0.5f - kCV)) > 1e-3f &&
           juce::Time::getMillisecondCounter() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    EXPECT_NEAR(editor.getMap().getCursor().y, 0.5f - kCV, 1e-3f) << "the window's poll moves its map cursor";
}

TEST(FrequencyResponseModulation, TheAudioThreadPublishesWhileTheViewReads) {
    // The modulated values cross threads as relaxed atomics: one thread processes blocks with moving CV while this
    // one polls the view and the getters. A thread-sanitizer build reports any unsynchronised access here.
    FilterModule filter;
    setValue(filter, "filterType", (float)FilterModule::kCustomTypeIndex);
    filter.prepareToPlay(kSampleRate, kBlock);
    FrequencyResponseComponent view(filter);
    std::atomic<bool> done{false};
    std::thread audio([&] {
        for (int b = 0; b < 300; ++b)
            for (const int channel : {FilterModule::kMorphXCVChannel, FilterModule::kShiftCVChannel, 2})
                runBlock(filter, channel, 0.3f * std::sin(0.1f * (float)b));
        done = true;
    });
    int polls = 0;
    while (!done.load()) {
        view.timerCallback();
        EXPECT_TRUE(std::isfinite(filter.getModulatedMorphX() + filter.getModulatedShift() +
                                  filter.getModulatedResonance() + filter.getModulatedDrive()));
        ++polls;
    }
    audio.join();
    EXPECT_GT(polls, 0);
}

TEST(FrequencyResponseModulation, SwitchingResonanceModeRedrawsTheCustomCurveAsTheKernelIsDesigned) {
    FilterModule filter;
    setValue(filter, "filterType", (float)FilterModule::kCustomTypeIndex);
    setValue(filter, "resonance", 0.75f);
    setValue(filter, "resonanceMode", 0.0f);
    filter.prepareToPlay(kSampleRate, kBlock);
    runBlock(filter, -1, 0.0f);
    FrequencyResponseComponent view(filter);
    const auto peak = plotted(view);
    setValue(filter, "resonanceMode", 1.0f);
    const auto whole = plotted(view);
    EXPECT_GT(largestChange(peak, whole), kMovedDb) << "a mode change alone redraws";

    const auto expected = synth::customfilter::responseGridDb(
        filter.getCustomShapes(), filter.getModulatedMorphX(), filter.getModulatedMorphY(), filter.getModulatedShift(),
        filter.getModulatedDepth(), filter.getCurrentCutoff(), filter.getModulatedResonance(),
        synth::customfilter::ResonanceMode::WholeShape);
    for (int i = 0; i < 1024; ++i)
        EXPECT_FLOAT_EQ(whole[(size_t)i], FrequencyResponseComponent::plotDb(expected[(size_t)i])) << i;
}

// Regression test for FRO1741: the LFO's Morph map cursor stayed on the knob while a cable moved the morph.
namespace lfo_morph {

constexpr int kBlock = 256;
constexpr float kCV = 0.3f;

struct LfoRig {
    AudioEngine engine;
    LFOModule* lfo = nullptr;
    juce::AudioProcessorGraph::Node::Ptr node;
    AppUndoManager undo;
    std::shared_ptr<LfoShapesAdapter> adapter;

    LfoRig() {
        lfo = new LFOModule();
        node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(lfo));
        adapter = std::make_shared<LfoShapesAdapter>(*lfo, &undo, engine.getGraph(), node->nodeID, "LFO");
        lfo->prepareToPlay(48000.0, kBlock);
    }

    /** One block with `cv` held on the Morph X and Morph Y jacks. */
    void runBlock(float cv) {
        juce::AudioBuffer<float> buffer(lfo->getTotalNumInputChannels(), kBlock);
        buffer.clear();
        for (int i = 0; i < kBlock; ++i) {
            buffer.setSample(LFOModule::kMorphXChannel, i, cv);
            buffer.setSample(LFOModule::kMorphYChannel, i, cv);
        }
        juce::MidiBuffer midi;
        lfo->processBlock(buffer, midi);
    }
};

} // namespace lfo_morph

using lfo_morph::LfoRig;

TEST(LfoMorphCursorModulation, TheModulatedMorphIsTheKnobPlusTheCv) {
    LfoRig rig;
    EXPECT_FLOAT_EQ(rig.lfo->getModulatedMorphX(), rig.lfo->getCurrentMorphX()) << "no block yet, no CV";
    rig.runBlock(kCV);
    EXPECT_NE(rig.lfo->getModulatedMorphX(), rig.lfo->getCurrentMorphX());
    EXPECT_NEAR(rig.lfo->getModulatedMorphX(), rig.lfo->getCurrentMorphX() + kCV, 1e-4f);
    EXPECT_NEAR(rig.lfo->getModulatedMorphY(), rig.lfo->getCurrentMorphY() + kCV, 1e-4f);
    rig.runBlock(0.0f);
    EXPECT_FLOAT_EQ(rig.lfo->getModulatedMorphX(), rig.lfo->getCurrentMorphX()) << "the cable let go";
}

TEST(LfoMorphCursorModulation, TheAdapterCursorIsTheModulatedMorph) {
    LfoRig rig;
    rig.runBlock(kCV);
    const auto cursor = rig.adapter->getCursor();
    EXPECT_NEAR(cursor.x, rig.lfo->getCurrentMorphX() + kCV, 1e-4f);
    EXPECT_NEAR(cursor.y, rig.lfo->getCurrentMorphY() + kCV, 1e-4f);
}

TEST(LfoMorphCursorModulation, TheMapCursorFollowsMorphCvAndNeverWritesTheKnob) {
    LfoRig rig;
    const float knobX = rig.lfo->getCurrentMorphX();
    MorphMap map;
    map.setSize(252, 150);
    ShapeMapController controller{map, *rig.adapter};
    controller.refresh();
    rig.runBlock(kCV);
    controller.syncCursor();
    EXPECT_NEAR(map.getCursor().x, knobX + kCV, 1e-4f);
    EXPECT_FLOAT_EQ(rig.lfo->getCurrentMorphX(), knobX) << "showing the modulation never writes the knob";
}

namespace {
// The cursor and the curve follow a moving value on display-rate frames and run none at rest (bug kind
// timer-paced-motion). Regression test for FRO3027: both stepped at the card's 15 Hz and the view's 30 Hz ticks in a
// screen capture of automated Morph X / Y and Shift.
void quietFrames(MotionFramePump& pump, int frames) {
    for (int i = 0; i < frames; ++i)
        pump.frameForTest();
}
} // namespace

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

// Regression test for FRO3096: the knob turned to the restored Cutoff while the curve above it jumped there in a frame.
TEST(FrequencyResponseFollowsItsKnobs, TheCurveTravelsWithTheKnobARestoreGlides) {
    FilterModule filter;
    filter.prepareToPlay(kSampleRate, kBlock);
    setValue(filter, "cutoff", 100.0f);
    setValue(filter, "resonance", 0.5f);
    runBlock(filter, -1, 0.0f);
    FrequencyResponseComponent view(filter);
    std::optional<DrawnControl> cutoff;
    view.drawnControl = [&](const char* id) { return juce::String(id) == "cutoff" ? cutoff : std::nullopt; };
    const auto peakHz = [&] {
        const auto db = plotted(view);
        return synth::ui::FrequencyGrid::indexToFreq(FrequencyResponseComponent::findPeakBin(db.data(), 1024), 1024);
    };
    EXPECT_NEAR(peakHz(), 100.0f, 5.0f);

    cutoff = DrawnControl{0.2, 0.8, 100.0f, 1.0f};
    EXPECT_NEAR(peakHz(), 100.0f, 5.0f) << "the restore ran, the sound has not caught up";
    setValue(filter, "cutoff", 10000.0f);
    runBlock(filter, -1, 0.0f);
    EXPECT_NEAR(peakHz(), 100.0f, 5.0f) << "the first frame is still at the old value";
    EXPECT_TRUE(view.tick()) << "the frames keep coming while the knob travels";
    cutoff->proportion = 0.5;
    EXPECT_NEAR(peakHz(), 1000.0f, 50.0f) << "half way, by octaves";
    cutoff.reset();
    EXPECT_NEAR(peakHz(), 10000.0f, 500.0f);
    EXPECT_FALSE(view.tick()) << "at rest nothing runs";
}
