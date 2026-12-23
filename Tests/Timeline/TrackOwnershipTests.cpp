// TrackOwnershipTests.cpp -- synth::resolveTrackOwners, the pure rule deciding which timeline track plays a node
// (docs/timeline/automation.md#which-track-a-lane-lands-on). Uuids and edges only, no graph.
#include "Timeline/TrackOwnership.h"
#include <gtest/gtest.h>

namespace {

using synth::OwnershipGraph;
using synth::TrackId;

const TrackId kTrack1{1};
const TrackId kTrack2{2};

OwnershipGraph graphOf(std::initializer_list<const char*> nodes,
                       std::initializer_list<std::pair<const char*, const char*>> flow,
                       std::initializer_list<std::pair<const char*, const char*>> mod = {}) {
    OwnershipGraph g;
    for (auto n : nodes)
        g.nodes.push_back(n);
    for (auto [a, b] : flow)
        g.flowEdges.push_back({a, b});
    for (auto [a, b] : mod)
        g.modEdges.push_back({a, b});
    return g;
}

const std::vector<std::pair<TrackId, juce::String>> kTwoTracks{{kTrack1, "in1"}, {kTrack2, "in2"}};

} // namespace

TEST(TrackOwnership, SingleChainIsOwnedByItsTrack) {
    const auto g = graphOf({"in1", "synth", "fx", "out"}, {{"in1", "synth"}, {"synth", "fx"}, {"fx", "out"}});
    const auto owners = synth::resolveTrackOwners(g, {{kTrack1, "in1"}});
    EXPECT_EQ(owners.size(), 4u);
    for (auto n : {"in1", "synth", "fx", "out"})
        EXPECT_EQ(owners.at(n), kTrack1) << n;
}

TEST(TrackOwnership, NodeBothTracksReachIsUnowned) {
    const auto g =
        graphOf({"in1", "a", "in2", "b", "master"}, {{"in1", "a"}, {"a", "master"}, {"in2", "b"}, {"b", "master"}});
    const auto owners = synth::resolveTrackOwners(g, kTwoTracks);
    EXPECT_EQ(owners.at("a"), kTrack1);
    EXPECT_EQ(owners.at("b"), kTrack2);
    EXPECT_EQ(owners.count("master"), 0u);
}

TEST(TrackOwnership, InstrumentFeedingATrackChainJoinsIt) {
    // The instrument is not reachable from Track In (it feeds the channel), but only track 1 touches it.
    const auto g = graphOf({"in1", "chan", "inst"}, {{"in1", "chan"}, {"inst", "chan"}});
    const auto owners = synth::resolveTrackOwners(g, {{kTrack1, "in1"}});
    EXPECT_EQ(owners.at("inst"), kTrack1);
}

TEST(TrackOwnership, FeederTouchingTwoOwnersStaysUnowned) {
    const auto g =
        graphOf({"in1", "a", "in2", "b", "feeder"}, {{"in1", "a"}, {"in2", "b"}, {"feeder", "a"}, {"feeder", "b"}});
    const auto owners = synth::resolveTrackOwners(g, kTwoTracks);
    EXPECT_EQ(owners.count("feeder"), 0u);
}

TEST(TrackOwnership, LfoCabledIntoACvJackJoinsTheFilterTrack) {
    // lfo -> filter is a plain cable (a CV jack) and the lfo takes no input: a feeder like any other.
    const auto g = graphOf({"in1", "filter", "lfo"}, {{"in1", "filter"}, {"lfo", "filter"}});
    const auto owners = synth::resolveTrackOwners(g, {{kTrack1, "in1"}});
    EXPECT_EQ(owners.at("lfo"), kTrack1);
}

TEST(TrackOwnership, ModulatorWithConsumersInTwoTracksIsUnowned) {
    const auto g = graphOf({"in1", "a", "in2", "b", "lfo"}, {{"in1", "a"}, {"in2", "b"}}, {{"lfo", "a"}, {"lfo", "b"}});
    const auto owners = synth::resolveTrackOwners(g, kTwoTracks);
    EXPECT_EQ(owners.count("lfo"), 0u);
}

TEST(TrackOwnership, ModulatorWithConsumersInOneTrackJoinsIt) {
    const auto g = graphOf({"in1", "a", "b", "lfo"}, {{"in1", "a"}, {"a", "b"}}, {{"lfo", "a"}, {"lfo", "b"}});
    const auto owners = synth::resolveTrackOwners(g, {{kTrack1, "in1"}});
    EXPECT_EQ(owners.at("lfo"), kTrack1);
}

TEST(TrackOwnership, ModulatorRetriggeredByTrackAButModulatingTrackBBelongsToB) {
    // The incoming MIDI cable from track 1 must not claim the LFO: it has no signal leaving, so it follows
    // what it modulates (auto-arrange makes the same call).
    const auto g =
        graphOf({"in1", "a", "in2", "b", "lfo"}, {{"in1", "a"}, {"in2", "b"}, {"in1", "lfo"}}, {{"lfo", "b"}});
    const auto owners = synth::resolveTrackOwners(g, kTwoTracks);
    EXPECT_EQ(owners.at("lfo"), kTrack2);
    EXPECT_EQ(owners.at("a"), kTrack1);
}

// The shape the AI wires in recent songs (bac39-check lofi): Track In -> Macro MIDI In -> LFO -> Attenuverter
// -> a filter or wavetable of ANOTHER track. Counted as flow, track 1 reached track 2's wavetable through the LFO
// chain, so neither track owned it and its lanes landed under "Unassigned automation".
OwnershipGraph lofiLfoGraph() {
    // Track 1 (Keys): in1 -> osc1 -> master. Track 2 (Lead): in2 -> wave2 -> master.
    // Track 1's Track In also feeds a Macro MIDI In that retriggers lfo, which modulates wave2 via atten.
    auto g = graphOf({"in1", "osc1", "in2", "wave2", "master", "midiIn", "lfo", "atten"}, {{"in1", "osc1"},
                                                                                           {"osc1", "master"},
                                                                                           {"in2", "wave2"},
                                                                                           {"wave2", "master"},
                                                                                           {"in1", "midiIn"},
                                                                                           {"midiIn", "lfo"},
                                                                                           {"lfo", "atten"},
                                                                                           {"atten", "wave2"}});
    g.controlNodes = {"lfo", "atten"};
    return g;
}

TEST(TrackOwnership, MacroMidiInLfoAttenuverterChainDoesNotClaimTheOtherTracksModule) {
    const auto owners = synth::resolveTrackOwners(lofiLfoGraph(), kTwoTracks);
    ASSERT_EQ(owners.count("wave2"), 1u) << "wave2 was reached from both tracks through the LFO chain";
    EXPECT_EQ(owners.at("wave2"), kTrack2);
    EXPECT_EQ(owners.at("osc1"), kTrack1);
}

TEST(TrackOwnership, LfoAndAttenuverterFollowTheModuleTheyModulate) {
    const auto owners = synth::resolveTrackOwners(lofiLfoGraph(), kTwoTracks);
    EXPECT_EQ(owners.at("atten"), kTrack2);
    EXPECT_EQ(owners.at("lfo"), kTrack2) << "retriggered by track 1's MIDI, but it modulates track 2";
}

TEST(TrackOwnership, ControlChainIntoTwoTracksIsUnowned) {
    auto g = lofiLfoGraph();
    g.flowEdges.push_back({"atten", "osc1"});
    const auto owners = synth::resolveTrackOwners(g, kTwoTracks);
    EXPECT_EQ(owners.count("lfo"), 0u);
    EXPECT_EQ(owners.count("atten"), 0u);
    EXPECT_EQ(owners.at("wave2"), kTrack2);
    EXPECT_EQ(owners.at("osc1"), kTrack1);
}

TEST(TrackOwnership, ChainWalksThroughMacroPortNodes) {
    // A macro port node is an ordinary graph node: in1 -> portIn -> inner -> portOut -> out.
    const auto g = graphOf({"in1", "portIn", "inner", "portOut", "out"},
                           {{"in1", "portIn"}, {"portIn", "inner"}, {"inner", "portOut"}, {"portOut", "out"}});
    const auto owners = synth::resolveTrackOwners(g, {{kTrack1, "in1"}});
    EXPECT_EQ(owners.at("inner"), kTrack1);
    EXPECT_EQ(owners.at("out"), kTrack1);
}

TEST(TrackOwnership, NoTracksMeansNoOwners) {
    const auto g = graphOf({"a", "b"}, {{"a", "b"}});
    EXPECT_TRUE(synth::resolveTrackOwners(g, {}).empty());
}

TEST(TrackOwnership, UnconnectedNodeIsUnowned) {
    const auto g = graphOf({"in1", "a", "loose"}, {{"in1", "a"}});
    const auto owners = synth::resolveTrackOwners(g, {{kTrack1, "in1"}});
    EXPECT_EQ(owners.count("loose"), 0u);
}

// Regression test for FRO2670: a Sequencer voice (no Track In) into the master moved under the one other track,
// because that track owned the master and rule 2 let the whole voice chain join it through its cable into it.
TEST(TrackOwnership, ASequencerVoiceIntoTheMasterStaysUnownedBesideATrackVoice) {
    auto g = graphOf({"in1", "drumsOsc", "seq", "osc", "filter", "strip", "master", "out"}, {{"in1", "drumsOsc"},
                                                                                             {"drumsOsc", "master"},
                                                                                             {"seq", "osc"},
                                                                                             {"osc", "filter"},
                                                                                             {"filter", "strip"},
                                                                                             {"strip", "master"},
                                                                                             {"master", "out"}});
    g.sinkNodes = {"master", "out"};
    const auto owners = synth::resolveTrackOwners(g, {{kTrack1, "in1"}});
    EXPECT_EQ(owners.at("drumsOsc"), kTrack1);
    EXPECT_EQ(owners.at("master"), kTrack1) << "rule 1 still gives the only track that reaches it the master";
    for (auto n : {"seq", "osc", "filter", "strip"})
        EXPECT_EQ(owners.count(n), 0u) << n << " belongs to no track";
}

TEST(TrackOwnership, AVoiceWithoutASinkStillJoinsItsOwnedNeighbour) {
    auto g = graphOf({"in1", "chan", "inst", "master"}, {{"in1", "chan"}, {"inst", "chan"}, {"chan", "master"}});
    g.sinkNodes = {"master"};
    const auto owners = synth::resolveTrackOwners(g, {{kTrack1, "in1"}});
    EXPECT_EQ(owners.at("inst"), kTrack1)
        << "a sink elsewhere in the graph changes nothing for a voice feeding a strip";
}

TEST(TrackOwnership, ABusStripSinkNeverConfersOwnershipOnAFeeder) {
    auto g = graphOf({"in1", "bus", "feeder"}, {{"in1", "bus"}, {"feeder", "bus"}});
    g.sinkNodes = {"bus"};
    const auto owners = synth::resolveTrackOwners(g, {{kTrack1, "in1"}});
    EXPECT_EQ(owners.count("feeder"), 0u);
}
