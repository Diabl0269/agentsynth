// SequencerFilterJackTests.cpp -- the mono Sequencer's Mod jack: the Mod lane (saved as `filter`) as a stepped CV on
// raw output channel 0, set on the sample each played step's note-on fires and held until the next played hit.

#include "Modules/PolySequencerModule.h"
#include "Modules/SequencerModule.h"
#include "SequencerTestSupport.h"
#include "UI/Graph/ModMatrixEndpoints.h"
#include "UI/ModuleViews/StepGrid/StepGridModel.h"

using namespace seqtest;

namespace {

constexpr int kRate = 44100;
constexpr int kQuarter = 22050; // samples per step at 120 BPM, Rate 1/4
constexpr int kBlock = 512;     // does not divide a step, so changes land mid-block

struct Render {
    std::vector<float> cv;            // the jack, one value per sample
    std::vector<juce::int64> noteOns; // absolute sample of every note-on
};

// `bpmCable`: a constant on the BPM cable (raw input channel 0, which is also the jack's own channel).
Render renderJack(synth::SequencerModuleBase& seq, int total, bool setRun = true, float bpmCable = 0.0f) {
    if (setRun)
        run(seq, true);
    Render out;
    for (juce::int64 position = 0; position < total; position += kBlock) {
        const int n = (int)std::min<juce::int64>(kBlock, total - position);
        juce::AudioBuffer<float> buffer(seq.getTotalNumInputChannels(), n);
        buffer.clear();
        for (int i = 0; i < n; ++i)
            buffer.setSample(0, i, bpmCable);
        juce::MidiBuffer midi;
        seq.processBlock(buffer, midi);
        for (int i = 0; i < n; ++i)
            out.cv.push_back(buffer.getSample(synth::SequencerModuleBase::kFilterOutputChannel, i));
        for (const auto meta : midi)
            if (meta.getMessage().isNoteOn())
                out.noteOns.push_back(position + meta.samplePosition);
    }
    return out;
}

std::unique_ptr<SequencerModule> make() {
    auto seq = std::make_unique<SequencerModule>();
    seq->prepareToPlay(kRate, kBlock);
    return seq;
}

} // namespace

TEST(SequencerFilterJack, TheJackIsRawOutputChannelZeroNamedFilterAndAModulationSource) {
    auto seq = make();
    EXPECT_EQ(seq->getTotalNumOutputChannels(), 1);
    EXPECT_EQ(seq->getVisibleOutputPortCount(), 1);
    EXPECT_EQ(seq->getOutputPortLabel(0), "Mod");
    EXPECT_EQ(seq->getOutputPortLabel(0), synth::ui::stepgrid::laneName(synth::SequencerLane::Filter))
        << "one name with the lane";
    EXPECT_EQ(synth::SequencerModuleBase::kFilterOutputChannel, 0) << "saved cables name this channel: append only";
    const auto port = seq->mapOutputChannel(0);
    EXPECT_EQ(port.visibleJackIndex, 0);
    EXPECT_EQ(port.role, PortRole::ModCV);
    EXPECT_TRUE(port.isPolyGroupHead);
    EXPECT_FALSE(seq->isModSourceBipolar());
    // The five knob cables keep their input channels.
    EXPECT_EQ(seq->getTotalNumInputChannels(), 5);
    EXPECT_EQ(seq->getVisibleInputPortCount(), 0);

    const auto sources = synth::ui::modSourceOutputs(*seq);
    ASSERT_EQ(sources.size(), 1u) << "listed like an LFO's output in the mod source pickers";
    EXPECT_EQ(sources[0].channel, 0);
}

TEST(SequencerFilterJack, ThePolySequencerHasNoOutputJack) {
    PolySequencerModule poly;
    EXPECT_EQ(poly.getTotalNumOutputChannels(), 0);
    EXPECT_EQ(poly.getVisibleOutputPortCount(), 0);
    EXPECT_TRUE(synth::ui::modSourceOutputs(poly).empty());
}

TEST(SequencerFilterJack, EachPlayedStepSetsItsFilterValueOnTheSampleOfItsNoteOn) {
    auto seq = make();
    auto pattern = seq->getPattern();
    const float values[] = {0.2f, 0.4f, 0.6f, 0.8f};
    for (int i = 0; i < 4; ++i)
        pattern.steps[(size_t)i].filter = values[i];
    seq->setPattern(pattern);
    setNumber(*seq, "steps", 4);

    const auto r = renderJack(*seq, 4 * kQuarter);
    ASSERT_EQ(r.noteOns.size(), 4u);
    for (int i = 0; i < 4; ++i) {
        const auto at = (size_t)r.noteOns[(size_t)i];
        EXPECT_FLOAT_EQ(r.cv[at], values[i]) << "step " << i << " is at its value on its note-on sample";
        if (at > 0)
            EXPECT_NE(r.cv[at - 1], values[i]) << "and not a sample before";
        EXPECT_FLOAT_EQ(r.cv[at + kQuarter - 2], values[i]) << "held to the next step";
    }
}

TEST(SequencerFilterJack, ARatchetStepSetsItsValueAtItsFirstHit) {
    auto seq = make();
    auto pattern = seq->getPattern();
    pattern.steps[0].filter = 0.1f;
    pattern.steps[1].filter = 0.9f;
    pattern.steps[1].repeat = 3;
    seq->setPattern(pattern);
    setNumber(*seq, "steps", 2);

    const auto r = renderJack(*seq, 2 * kQuarter);
    ASSERT_EQ(r.noteOns.size(), 4u) << "one hit, then a ratchet of three";
    const auto first = (size_t)r.noteOns[1];
    EXPECT_FLOAT_EQ(r.cv[first - 1], 0.1f);
    EXPECT_FLOAT_EQ(r.cv[first], 0.9f) << "the ratchet's first hit";
    for (size_t i = 2; i < 4; ++i)
        EXPECT_FLOAT_EQ(r.cv[(size_t)r.noteOns[i]], 0.9f) << "the repeats keep it";
}

TEST(SequencerFilterJack, ASkippedStepLeavesThePreviousValue) {
    auto seq = make();
    auto pattern = seq->getPattern();
    pattern.steps[0].filter = 0.3f;
    pattern.steps[1].filter = 0.7f;
    pattern.steps[1].chance = 0; // never plays
    pattern.steps[2].filter = 0.5f;
    pattern.steps[2].on = false;
    pattern.steps[3].filter = 1.0f;
    seq->setPattern(pattern);
    setNumber(*seq, "steps", 4);

    const auto r = renderJack(*seq, 4 * kQuarter);
    ASSERT_EQ(r.noteOns.size(), 2u);
    EXPECT_FLOAT_EQ(r.cv[(size_t)r.noteOns[0]], 0.3f);
    for (size_t s = (size_t)r.noteOns[0]; s < (size_t)r.noteOns[1]; ++s)
        ASSERT_FLOAT_EQ(r.cv[s], 0.3f) << "sample " << s << ": the skipped steps change nothing";
    EXPECT_FLOAT_EQ(r.cv[(size_t)r.noteOns[1]], 1.0f);
}

TEST(SequencerFilterJack, AStopAndABypassHoldTheLastValue) {
    auto seq = make();
    auto pattern = seq->getPattern();
    pattern.steps[0].filter = 0.6f;
    seq->setPattern(pattern);
    setNumber(*seq, "steps", 1);

    EXPECT_FLOAT_EQ(renderJack(*seq, kBlock, /*setRun=*/false).cv.back(), 0.0f) << "nothing played yet";
    ASSERT_FLOAT_EQ(renderJack(*seq, kQuarter / 2).cv.back(), 0.6f);

    run(*seq, false);
    for (const float v : renderJack(*seq, 2 * kBlock, false).cv)
        ASSERT_FLOAT_EQ(v, 0.6f) << "Run off holds the value";

    run(*seq, true);
    setNumber(*seq, "bypassed", 1.0f);
    for (const float v : renderJack(*seq, 2 * kBlock, false).cv)
        ASSERT_FLOAT_EQ(v, 0.6f) << "bypass holds it too";
}

TEST(SequencerFilterJack, TheBpmCableOnTheSameRawChannelIsStillRead) {
    auto plain = make();
    auto fast = make();
    const auto slow = renderJack(*plain, 2 * kQuarter);
    const auto quick = renderJack(*fast, 2 * kQuarter, true, 1.0f); // +1.0 on BPM: 300 BPM, a step of 8820 samples
    ASSERT_GE(slow.noteOns.size(), 2u);
    ASSERT_GE(quick.noteOns.size(), 2u);
    EXPECT_EQ(slow.noteOns[1], kQuarter);
    EXPECT_NEAR((double)quick.noteOns[1], 8820.0, 1.0) << "the jack's write comes after the BPM read";
}

TEST(SequencerFilterJack, TheLanesAreShownAsModAndRatchetButStaySavedAsFilterAndRepeat) {
    using synth::SequencerLane;
    EXPECT_EQ(synth::ui::stepgrid::laneName(SequencerLane::Filter), "Mod");
    EXPECT_EQ(synth::ui::stepgrid::laneName(SequencerLane::Repeat), "Ratchet");
    EXPECT_STREQ(synth::sequencerLaneId(SequencerLane::Filter), "filter");
    EXPECT_STREQ(synth::sequencerLaneId(SequencerLane::Repeat), "repeat");
    EXPECT_EQ(synth::sequencerLaneFromId("filter"), SequencerLane::Filter) << "a saved card view keeps its lanes";
    EXPECT_EQ(synth::sequencerLaneFromId("repeat"), SequencerLane::Repeat);

    // A project saved before the rename: the step fields keep their keys.
    auto parsed = juce::JSON::parse(R"({"version": 1, "steps": [{"repeat": 3, "filter": 0.25}]})");
    const auto pattern = synth::SequencerPattern::fromVar(parsed, false, 1u);
    EXPECT_EQ(pattern.steps[0].repeat, 3);
    EXPECT_FLOAT_EQ(pattern.steps[0].filter, 0.25f);
}
