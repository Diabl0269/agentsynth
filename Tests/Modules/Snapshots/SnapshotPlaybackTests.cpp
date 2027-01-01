// What the ring does to the sound: it writes the blended values once per block, exactly as a lane would, and gives way
// to a hand and to a lane.
#include "../Filter/AllocationCounter.h"
#include "AppUndoManager.h"
#include "Modules/Snapshots/RestingValue.h"
#include "Modules/Snapshots/SnapshotRemoval.h"
#include "SnapshotTestRig.h"
#include "Timeline/AutomationRecorder.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <cmath>
#include <set>

using namespace snapshot_test;
using synth::ModuleSnapshot;

namespace {

constexpr const char* kTypes[] = {"Noise",
                                  "Distortion",
                                  "Delay",
                                  "Chorus",
                                  "Phaser",
                                  "Flanger",
                                  "Filter",
                                  "Oscillator",
                                  "Wavetable",
                                  "VCA",
                                  "ADSR",
                                  "Reverb",
                                  "Compressor",
                                  "Limiter",
                                  "Gate",
                                  "Bitcrusher",
                                  "Pitch Shifter",
                                  "Ring Modulator",
                                  "Multiband Compressor",
                                  "Parametric EQ",
                                  "Math",
                                  "Comparator",
                                  "Sample & Hold",
                                  "Envelope Follower",
                                  "LFO",
                                  "Sampler",
                                  "Pluck",
                                  "Mallet",
                                  "Drum Kit"};

// No twin to compare: two noise sources never match (ANoisesLevelRampsUnderAJumpingRing listens to it instead). The
// rest need notes, or their output is a control signal.
bool hasNoAudibleTwin(const juce::String& type) {
    return juce::StringArray{"Noise", "Math",    "Comparator", "Sample & Hold", "Envelope Follower",
                             "LFO",   "Sampler", "Pluck",      "Mallet",        "Drum Kit"}
        .contains(type);
}

std::unique_ptr<ModuleBase> makePrepared(const juce::String& type) {
    auto processor = synth::AIStateMapper::createModule(type);
    std::unique_ptr<ModuleBase> module(dynamic_cast<ModuleBase*>(processor.release()));
    module->setRateAndBufferSizeDetails(kSampleRate, kBlock);
    module->prepareToPlay(kSampleRate, kBlock);
    return module;
}

// Two snapshots at the left and right edges, far apart in every value.
void storeFarPair(ModuleBase& module) {
    auto& snapshots = *module.getSnapshots();
    ModuleSnapshot a = snapshots.capture("A"), b = a;
    a.position = {0.0f, 0.5f, 0.5f};
    b.position = {1.0f, 0.5f, 0.5f};
    for (size_t p = 0; p < a.values.size(); ++p) {
        a.values[p] = 0.1f;
        b.values[p] = 0.9f;
        if (snapshots.params()[p]->paramID == "dither") // random noise, never the same twice
            a.values[p] = b.values[p] = 0.0f;
    }
    snapshots.setList({a, b});
}

struct Render {
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    double phase = 0.0;
    bool gate; // an envelope hears a held gate, not a tone
    explicit Render(ModuleBase& m)
        : gate(m.getModuleType() == ModuleType::ADSR)
        , buffer(juce::jmax(m.getTotalNumInputChannels(), m.getTotalNumOutputChannels()), kBlock) {}
    void block(ModuleBase& m, int cvChannel = -1, float cv = 0.0f) {
        buffer.clear();
        for (int i = 0; i < kBlock; ++i, phase += juce::MathConstants<double>::twoPi * 440.0 / kSampleRate)
            for (int ch = 0; ch < 2; ++ch)
                buffer.setSample(ch, i, gate ? 1.0f : 0.5f * (float)std::sin(phase));
        if (cvChannel >= 0)
            juce::FloatVectorOperations::fill(buffer.getWritePointer(cvChannel), cv, kBlock);
        m.processBlock(buffer, midi);
    }
};

void setParam(ModuleBase& m, const juce::String& id, float normalised) {
    findParameterByID(&m, id)->setValueNotifyingHost(normalised);
}

float wetMix(Rig& rig) { return rig.param("mix").getValue(); }

} // namespace

// The ring adds no step of its own: a module it drives sounds, bit for bit, like one whose knobs a lane writes to the
// same values, through small moves and jumps across the whole map.
TEST(SnapshotPlaybackTest, AMovingOrJumpingRingSoundsLikeAutomationToTheSameValues) {
    for (const juce::String type : kTypes) {
        if (hasNoAudibleTwin(type))
            continue;
        SCOPED_TRACE(type);
        auto driven = makePrepared(type), automated = makePrepared(type);
        storeFarPair(*driven);
        driven->prepareToPlay(kSampleRate, kBlock);
        const auto follow = [&] {
            for (const auto& snapshots = *driven->getSnapshots(); const auto* p : snapshots.params())
                findParameterByID(automated.get(), p->paramID)
                    ->setValue(driven->getSnapshots()->restingValue(*p).value());
        };
        follow();
        automated->prepareToPlay(kSampleRate, kBlock);
        Render a(*driven), b(*automated);
        float loudest = 0.0f;
        for (int k = 0; k < 60; ++k) {
            const float x = k < 40 ? (float)k / 40.0f : ((k / 3) % 2 == 0 ? 0.0f : 1.0f); // a ramp, then jumps
            setParam(*driven, "snapX", x);
            follow();
            a.block(*driven);
            b.block(*automated);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < kBlock; ++i) {
                    ASSERT_EQ(a.buffer.getSample(ch, i), b.buffer.getSample(ch, i)) << "block " << k << " sample " << i;
                    loudest = juce::jmax(loudest, std::abs(a.buffer.getSample(ch, i)));
                }
        }
        EXPECT_GT(loudest, 0.05f);
    }
}

// Noise has no twin to compare with, so its loudness is measured: a ring that jumps between a quiet and a loud snapshot
// must ramp the level inside the block, not step it at the block's edge, which would click.
TEST(SnapshotPlaybackTest, ANoisesLevelRampsUnderAJumpingRing) {
    auto noise = makePrepared("Noise");
    storeFarPair(*noise);
    auto list = noise->getSnapshots()->list();
    const auto params = noise->getSnapshots()->params();
    for (size_t p = 0; p < params.size(); ++p)
        if (params[p]->paramID != "color" && params[p]->paramID != "level")
            for (auto& snapshot : list)
                snapshot.values[p] = 0.0f;
    noise->getSnapshots()->setList(list);
    noise->prepareToPlay(kSampleRate, kBlock);
    setParam(*noise, "level", 1.0f);
    Render out(*noise);
    const auto rms = [&](int start, int count) { return out.buffer.getRMSLevel(0, start, count); };
    double early = 0.0, late = 0.0, wasLoud = 0.0;
    for (int jump = 0; jump < 60; ++jump) {
        for (const float x : {0.0f, 1.0f}) {
            setParam(*noise, "snapX", x);
            for (int block = 0; block < 4; ++block) {
                out.block(*noise);
                if (block == 0 && x > 0.5f)
                    early += rms(0, 16);
                if (block == 3)
                    (x > 0.5f ? late : wasLoud) += rms(0, kBlock);
            }
        }
    }
    const double settledChange = std::abs(late - wasLoud);
    ASSERT_GT(settledChange, 0.02 * (late + wasLoud)) << "the two snapshots must differ in loudness";
    EXPECT_LT(std::abs(early - wasLoud), 0.4 * settledChange) << "the first samples already have the new sound";
}

TEST(SnapshotPlaybackTest, TheJacksMoveTheRingOnTopOfTheKnob) {
    for (const juce::String type : kTypes) {
        SCOPED_TRACE(type);
        auto module = makePrepared(type);
        storeFarPair(*module);
        Render r(*module);
        setParam(*module, "snapX", 0.0f);
        auto& first = *module->getSnapshots()->params().front();
        for (int a = 0; a < 3; ++a) {
            r.block(*module, module->getSnapshots()->channelFor(a), 0.25f);
            EXPECT_NEAR(module->getSnapshots()->currentRing()[(size_t)a], a == 0 ? 0.25f : 0.75f, 1e-6f);
        }
        for (int k = 0; k < 4; ++k)
            r.block(*module, module->getSnapshots()->channelFor(0), 1.0f);
        EXPECT_NEAR(first.getValue(), dynamic_cast<juce::AudioParameterFloat*>(&first) != nullptr ? 0.9f : 1.0f, 0.26f);
        EXPECT_NEAR(module->getSnapshots()->currentRing()[0], 1.0f, 1e-6f);
        r.block(*module);
        EXPECT_NEAR(module->getSnapshots()->currentRing()[0], 0.0f, 1e-6f) << "an unpatched jack adds nothing";
    }
}

TEST(SnapshotPlaybackTest, SteppedParametersTakeTheNearestSnapshotAndFloatsBlend) {
    Rig rig(false); // the ring sits halfway; "Dry" is at the left, "Wet" at the right
    auto& pingPong = rig.param("pingPong");
    for (const auto& [x, on] : {std::pair{0.1f, 0.0f}, {0.49f, 0.0f}, {0.51f, 1.0f}, {0.9f, 1.0f}}) {
        rig.param("snapX").setValueNotifyingHost(x);
        rig.driver->renderBlocks(2);
        EXPECT_EQ(pingPong.getValue(), on) << x;
        EXPECT_GT(wetMix(rig), 0.0f);
        EXPECT_LT(wetMix(rig), 1.0f);
        EXPECT_EQ(wetMix(rig), synth::restingValueOf(rig.param("mix")));
    }
    rig.param("snapX").setValueNotifyingHost(1.0f);
    rig.driver->renderBlocks(2);
    EXPECT_NEAR(wetMix(rig), 1.0f, 2e-4f) << "on a snapshot the module is that snapshot, bar the weights' floor";
}

// Regression test for FRO3277: with the ring on a snapshot its neighbours still counted, 2 % at a tenth of the map.
TEST(SnapshotPlaybackTest, OnASnapshotTheKnobsAreTheOnesItWasSavedWith) {
    Rig rig(/*withLfo=*/false);
    auto list = rig.snapshots().list();
    auto near = list[1];
    near.id = 0;
    near.name = "Near";
    near.position = {0.1f, 0.5f, 0.5f};
    list.push_back(near);
    rig.snapshots().setList(list);
    auto& mix = rig.param("mix");
    for (const bool threeD : {false, true}) {
        rig.param("snap3D").setValueNotifyingHost(threeD ? 1.0f : 0.0f);
        for (size_t s = 0; s < list.size(); ++s) {
            SCOPED_TRACE(s);
            const float stored = rig.snapshots().list()[s].values[(size_t)rig.snapshots().slotOf(mix)];
            rig.param("snapX").setValueNotifyingHost(list[s].position[0]);
            EXPECT_NEAR(*rig.snapshots().restingValue(mix), stored, 1e-6f);
            rig.driver->renderBlocks(8);
            EXPECT_NEAR(mix.getValue(), stored, 1e-6f);
            // Close by it is still a smooth way there, no step onto the snapshot.
            rig.param("snapX").setValueNotifyingHost(list[s].position[0] + (s == 1 ? -0.002f : 0.002f));
            EXPECT_NEAR(*rig.snapshots().restingValue(mix), stored, 1e-3f);
        }
    }
}

TEST(SnapshotPlaybackTest, AKeptOutParameterStaysOnItsKnob) {
    Rig rig(true);
    rig.snapshots().setKeptOut({"mix", "not-a-parameter"});
    EXPECT_EQ(rig.snapshots().keptOut(), juce::StringArray{"mix"});
    rig.param("mix").setValueNotifyingHost(0.3f);
    rig.driver->renderBlocks(20);
    EXPECT_FLOAT_EQ(wetMix(rig), 0.3f);
    EXPECT_FALSE(rig.snapshots().restingValue(rig.param("mix")).has_value());
    EXPECT_TRUE(rig.snapshots().restingValue(rig.param("feedback")).has_value());
}

// The value the hand gives wins while it holds the knob and for the wait after, then glides back; the lane does the
// same (AutomationHandWinsTests).
TEST(SnapshotPlaybackTest, AHeldKnobWinsOverTheRing) {
    Rig rig(true);
    synth::SnapshotBlend::setHandWaitSeconds(0.0);
    rig.snapshots().setSelected(0);
    auto& mix = rig.param("mix");
    rig.driver->renderBlocks(4);
    mix.beginChangeGesture();
    for (const float v : {0.9f, 0.95f}) {
        mix.setValueNotifyingHost(v);
        for (int k = 0; k < 30; ++k) {
            rig.driver->renderBlocks(1);
            ASSERT_FLOAT_EQ(mix.getValue(), v) << "the ring overwrote the hand";
        }
        EXPECT_FLOAT_EQ(synth::shownValueOf(mix), v);
    }
    EXPECT_FLOAT_EQ(rig.snapshots().list()[0].values[2], 0.95f) << "the edit went to the selected snapshot";
    mix.endChangeGesture();
    float last = mix.getValue(), largest = 0.0f;
    for (int k = 0; k < 60; ++k) {
        rig.driver->renderBlocks(1);
        largest = juce::jmax(largest, std::abs(mix.getValue() - last));
        last = mix.getValue();
    }
    EXPECT_LT(largest, 0.1f) << "letting go must glide, not jump";

    // A key step is over before the audio thread looks; it is still heard for a moment, with no wait set too.
    rig.snapshots().setSelected(1);
    rig.param("snapX").setValueNotifyingHost(0.0f);
    rig.driver->renderBlocks(1);
    mix.beginChangeGesture();
    mix.setValueNotifyingHost(0.2f);
    mix.endChangeGesture();
    rig.driver->renderBlocks(3);
    EXPECT_FLOAT_EQ(mix.getValue(), 0.2f);
    synth::SnapshotBlend::setHandWaitSeconds(0.25);
}

TEST(SnapshotPlaybackTest, ALaneWinsOverTheRingAlsoWhenItIsFlat) {
    Rig rig(true);
    synth::TimelineDoc doc;
    const auto track = doc.addTrack(synth::TrackKind::Midi, "Track 1");
    synth::AutomationLane::RangeSnapshot range;
    range.minValue = 0.0f;
    range.maxValue = 1.0f;
    const auto lane = doc.addLane(track, kDelayUuid, "mix", range);
    ASSERT_TRUE(lane.isValid());
    doc.addBreakpoint(lane, 0.0, 0.42, 0.0f, (int)synth::BreakpointCurve::Hold);
    rig.engine.publishTimeline(doc);
    ASSERT_TRUE(rig.driver->getTransport().play());
    rig.driver->renderBlocks(2);
    auto& mix = rig.param("mix");
    const float before = rig.param("feedback").getValue();
    for (int k = 0; k < 40; ++k) {
        rig.driver->renderBlocks(1);
        ASSERT_NEAR(mix.getValue(), 0.42f, 1e-5f) << "block " << k;
    }
    EXPECT_NE(rig.param("feedback").getValue(), before) << "the parameters without a lane still follow the ring";

    // Transport stopped: the lane writes nothing, so the ring takes the knob back.
    rig.driver->getTransport().stop();
    rig.driver->renderBlocks(120);
    std::set<float> seen;
    for (int k = 0; k < 20; ++k) {
        rig.driver->renderBlocks(1);
        seen.insert(mix.getValue());
    }
    EXPECT_GT(seen.size(), 10u);
}

// Two renders of the same project from the start are the same samples: the blend holds no state of its own.
// A Drum Kit's group knob writes every pad it reaches. Automated, it takes those pads from the ring while it moves, and
// the ring glides them back once it stands still.
TEST(SnapshotPlaybackTest, AnAutomatedDrumGroupWinsOverTheRingWhileItMoves) {
    synth::SnapshotBlend::setHandWaitSeconds(0.0);
    auto kit = makePrepared("Drum Kit");
    auto& pad = *findParameterByID(kit.get(), "pad1Level"); // a kick
    auto& group = *findParameterByID(kit.get(), "kickLevel");
    storeFarPair(*kit);
    Render out(*kit);
    setParam(*kit, "snapX", 0.0f);
    for (int k = 0; k < 40; ++k)
        out.block(*kit);
    const float blended = pad.getValue();
    for (int k = 0; k < 30; ++k) {
        const float lane = 0.5f + (float)k * 0.01f;
        static_cast<juce::AudioProcessorParameter&>(group).setValue(lane); // as a lane writes: nobody is told
        out.block(*kit);
        ASSERT_NEAR(pad.getValue(), lane, 1e-5f) << k;
    }
    float last = pad.getValue(), largest = 0.0f;
    for (int k = 0; k < 80; ++k) {
        out.block(*kit);
        largest = juce::jmax(largest, std::abs(pad.getValue() - last));
        last = pad.getValue();
    }
    EXPECT_NEAR(last, blended, 1e-4f);
    EXPECT_LT(largest, 0.15f) << "the pad must glide back, not jump";
    synth::SnapshotBlend::setHandWaitSeconds(0.25);
}

TEST(SnapshotPlaybackTest, BlendsAreRepeatable) {
    std::vector<float> runs[2];
    for (auto& run : runs) {
        Rig rig(true);
        for (int k = 0; k < 80; ++k) {
            rig.driver->renderBlocks(1);
            run.push_back(wetMix(rig));
        }
    }
    EXPECT_EQ(runs[0], runs[1]);
}

TEST(SnapshotPlaybackTest, TheBlendNeverAllocatesOnTheAudioThread) {
    for (const juce::String type : kTypes) {
        SCOPED_TRACE(type);
        auto module = makePrepared(type);
        auto& snapshots = *module->getSnapshots();
        std::vector<ModuleSnapshot> full;
        for (int i = 0; i < 64; ++i) {
            auto s = snapshots.capture("S" + juce::String(i));
            s.position = {(float)(i % 8) / 7.0f, (float)(i / 8) / 7.0f, (float)(i % 5) / 4.0f};
            full.push_back(s);
        }
        snapshots.setList(full);
        Render r(*module);
        r.block(*module);
        for (int k = 0; k < 6; ++k) {
            setParam(*module, "snap3D", k % 2 == 0 ? 1.0f : 0.0f);
            setParam(*module, "snapX", (float)k / 6.0f);
            full.pop_back();
            snapshots.setList(k == 5 ? std::vector<ModuleSnapshot>{} : full); // a table to adopt, then one to retire
            const synth::SnapshotBlend& blend = snapshots.blend();
            std::array<float, 3> cv{0.1f, 0.0f, 0.0f};
            const synth::test::AllocationScope scope;
            snapshots.blend().process(cv, kBlock);
            EXPECT_EQ(scope.count(), 0) << k;
            EXPECT_EQ(blend.isActive(), k != 5);
        }
    }
}

// Taking the last snapshot away hides the Snap jacks, so what was patched into them goes in the same step, and one undo
// brings all of it back.
TEST(SnapshotPlaybackTest, RemovingTheLastSnapshotTakesItsCablesAndLanes) {
    Rig rig(true);
    auto& graph = rig.engine.getGraph();
    synth::TimelineDoc doc;
    const auto track = doc.addTrack(synth::TrackKind::Midi, "Track 1");
    doc.addLane(track, kDelayUuid, "snapY", {});
    doc.addLane(track, kDelayUuid, "mix", {});
    AppUndoManager undo;
    rig.driver->renderBlocks(5);
    const auto before = rig.json();
    const auto docBefore = juce::JSON::toString(doc.toVar());
    const auto nodes = graph.getNumNodes();
    const float resting = *rig.snapshots().restingValue(rig.param("mix"));
    const auto delayId = rig.node(kDelayUuid)->nodeID;

    ASSERT_TRUE(undo.recordCombinedChange(graph, doc, [&] { synth::removeAllSnapshots(graph, doc, delayId); }));
    EXPECT_TRUE(rig.snapshots().isEmpty());
    EXPECT_EQ(graph.getNumNodes(), nodes - 1) << "the cable's attenuverter goes with it";
    for (const auto& c : graph.getConnections())
        EXPECT_FALSE(c.destination.nodeID == delayId && c.destination.channelIndex >= 7);
    EXPECT_EQ(doc.getLaneForParam(kDelayUuid, "snapY"), nullptr);
    EXPECT_NE(doc.getLaneForParam(kDelayUuid, "mix"), nullptr);
    rig.driver->renderBlocks(5);
    EXPECT_FLOAT_EQ(wetMix(rig), resting) << "the knob keeps what the snapshots rested at";
    EXPECT_FALSE(rig.snapshots().blend().isActive());

    ASSERT_TRUE(undo.getUndoManager().undo());
    EXPECT_EQ(rig.json(), before);
    EXPECT_EQ(juce::JSON::toString(doc.toVar()), docBefore);
    ASSERT_TRUE(undo.getUndoManager().redo());
    EXPECT_TRUE(rig.snapshots().isEmpty());
    EXPECT_FALSE(synth::removeAllSnapshots(graph, doc, delayId));
}
