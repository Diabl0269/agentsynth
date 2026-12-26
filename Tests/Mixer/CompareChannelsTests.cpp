// What an EQ can be compared with (docs/architecture/channel-listening.md#what-an-eq-can-be-compared-with): the rows of
// the Compare list, and which channels count as playing at the same time.

#include "Mixer/CompareChannels.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "MixerModel/MixerModelTestFixture.h"
#include "Transport/TransportDoc.h"

namespace {
using Uuids = std::vector<juce::String>;

struct CompareRig {
    AudioEngine engine;
    synth::TimelineDoc doc;
    synth::MacroSet macros;
    std::vector<LinearChannelRigMMT> channels;
    std::vector<synth::TrackId> tracks;

    CompareRig() { graph().setPlayConfigDetails(0, 2, 44100.0, 512); }
    juce::AudioProcessorGraph& graph() { return engine.getGraph(); }

    int addTrack(const juce::String& name) {
        tracks.push_back(doc.addTrack(synth::TrackKind::Audio, name));
        channels.push_back(buildLinearChannelRigMMT(graph(), doc, tracks.back()));
        return (int)tracks.size() - 1;
    }
    juce::AudioProcessorGraph::Node* addBus(std::vector<juce::AudioProcessorGraph::Node*> from) {
        juce::String uuid;
        auto* bus = addPlainNodeMMT(graph(), "Channel Strip", uuid);
        for (auto* strip : from)
            EXPECT_GE(synth::addSend(graph(), strip->nodeID, bus->nodeID), 0);
        return bus;
    }
    static juce::String uuidOf(juce::AudioProcessorGraph::Node* node) { return node->properties["uuid"].toString(); }
    juce::String strip(int track) { return uuidOf(channels[(size_t)track].strip); }
    void clip(int track, double start, double length) {
        ASSERT_TRUE(doc.addClip(tracks[(size_t)track], start, length, "Clip").isValid());
    }
    synth::CompareChannels ask(juce::AudioProcessorGraph::Node* eq, std::optional<synth::BeatSpan> locators = {}) {
        return synth::findCompareChannels(graph(), doc, macros, eq->nodeID, locators);
    }
    synth::CompareChannels ask(int track, std::optional<synth::BeatSpan> locators = {}) {
        return ask(channels[(size_t)track].eq, locators);
    }
};

Uuids idsOf(const std::vector<synth::CompareRow>& rows) {
    Uuids ids;
    for (const auto& row : rows)
        ids.push_back(row.id);
    return ids;
}
} // namespace

TEST(CompareChannels, ListsEveryOtherChannelInMixerOrder) {
    CompareRig rig;
    const int bass = rig.addTrack("Bass"), vocal = rig.addTrack("Vocal"), guitar = rig.addTrack("Guitar");
    const auto found = rig.ask(vocal);
    EXPECT_EQ(idsOf(found.tracks), (Uuids{rig.strip(bass), rig.strip(guitar)}));
    EXPECT_EQ(found.tracks[0].name, "Bass");
    EXPECT_EQ(found.editedName, "Vocal");
    EXPECT_FALSE(found.noSingleChannel);
    EXPECT_TRUE(found.groups.empty());
}

TEST(CompareChannels, AProjectWithOneTrackHasNothingToCompare) {
    CompareRig rig;
    EXPECT_TRUE(rig.ask(rig.addTrack("Bass")).tracks.empty());
}

TEST(CompareChannels, ThereIsNoLimitOnHowManyAreListed) {
    CompareRig rig;
    for (int i = 0; i < 25; ++i)
        rig.clip(rig.addTrack("T" + juce::String(i)), 0.0, 4.0);
    const auto found = rig.ask(0);
    EXPECT_EQ(found.tracks.size(), 24u);
    EXPECT_EQ(found.playingTogether.size(), 24u);
}

TEST(CompareChannels, AFolderStandsForItsTracksWithoutTheEditedOne) {
    CompareRig rig;
    const int bass = rig.addTrack("Bass"), vocal = rig.addTrack("Vocal"), guitar = rig.addTrack("Guitar");
    ASSERT_TRUE(
        rig.doc.groupTracks({rig.tracks[(size_t)bass], rig.tracks[(size_t)vocal]}, "Band", 0xff808080).isValid());
    const auto outside = rig.ask(guitar);
    ASSERT_EQ(outside.groups.size(), 1u);
    EXPECT_EQ(outside.groups[0].name, "Band");
    EXPECT_EQ(outside.groups[0].kind, synth::CompareRow::Kind::Folder);
    EXPECT_EQ(outside.groups[0].strips, (Uuids{rig.strip(bass), rig.strip(vocal)}));
    EXPECT_EQ(rig.ask(vocal).groups[0].strips, Uuids{rig.strip(bass)});
}

TEST(CompareChannels, ABusStandsForItsTracksAndIsNeverHeardItself) {
    CompareRig rig;
    const int kick = rig.addTrack("Kick"), snare = rig.addTrack("Snare"), bass = rig.addTrack("Bass");
    auto* drums = rig.addBus({rig.channels[(size_t)kick].strip, rig.channels[(size_t)snare].strip});
    auto* all = rig.addBus({drums, rig.channels[(size_t)bass].strip}); // a bus in a bus
    const auto fromKick = rig.ask(kick);
    ASSERT_EQ(fromKick.groups.size(), 2u);
    for (const auto& group : fromKick.groups) {
        EXPECT_EQ(group.kind, synth::CompareRow::Kind::Bus);
        EXPECT_EQ(group.strips, group.id == CompareRig::uuidOf(all) ? (Uuids{rig.strip(snare), rig.strip(bass)})
                                                                    : Uuids{rig.strip(snare)});
    }
    EXPECT_EQ(idsOf(fromKick.tracks), (Uuids{rig.strip(snare), rig.strip(bass)})) << "no bus among what is heard";
}

// The channel holds the edited one's sound, so it would clash with itself.
TEST(CompareChannels, AChannelTheEditedOneSendsIntoIsLeftOut) {
    CompareRig rig;
    const int vocal = rig.addTrack("Vocal"), guitar = rig.addTrack("Guitar"), pad = rig.addTrack("Pad");
    ASSERT_GE(synth::addSend(rig.graph(), rig.channels[(size_t)vocal].strip->nodeID,
                             rig.channels[(size_t)guitar].strip->nodeID),
              0);
    EXPECT_EQ(idsOf(rig.ask(vocal).tracks), Uuids{rig.strip(pad)});
}

TEST(CompareChannels, AKeySendDoesNotHideTheChannelItKeys) {
    CompareRig rig;
    const int kick = rig.addTrack("Kick"), bass = rig.addTrack("Bass");
    ASSERT_GE(synth::addSend(rig.graph(), rig.channels[(size_t)kick].strip->nodeID,
                             synth::SendTarget{rig.channels[(size_t)bass].compressor->nodeID, true}),
              0);
    rig.clip(kick, 0.0, 4.0);
    rig.clip(bass, 0.0, 4.0);
    EXPECT_EQ(rig.ask(kick).playingTogether, Uuids{rig.strip(bass)});
    EXPECT_EQ(rig.ask(bass).playingTogether, Uuids{rig.strip(kick)});
}

TEST(CompareChannels, WhatFeedsAnEditedBusIsListedButNotPlayingTogether) {
    CompareRig rig;
    const int kick = rig.addTrack("Kick"), bass = rig.addTrack("Bass");
    rig.clip(kick, 0.0, 4.0);
    rig.clip(bass, 0.0, 4.0);
    juce::String unused;
    auto* eq = addPlainNodeMMT(rig.graph(), "Parametric EQ", unused);
    auto* bus = rig.addBus({rig.channels[(size_t)kick].strip});
    connectStereoMMT(rig.graph(), *eq, *bus);
    ASSERT_TRUE(rig.graph().addConnection({{rig.channels[(size_t)kick].strip->nodeID, 0}, {eq->nodeID, 0}}));
    const auto found = rig.ask(eq);
    EXPECT_EQ(idsOf(found.tracks), (Uuids{rig.strip(kick), rig.strip(bass)}));
    EXPECT_EQ(found.playingTogether, Uuids{rig.strip(bass)});
    EXPECT_FALSE(found.noSingleChannel);
}

TEST(CompareChannels, AnEqOnTheMasterIsNotCalledChannelless) {
    CompareRig rig;
    const int bass = rig.addTrack("Bass");
    const auto master = buildMasterRigMMT(rig.graph(), false);
    ASSERT_NE(master.master, nullptr);
    juce::String unused;
    auto* eq = addPlainNodeMMT(rig.graph(), "Parametric EQ", unused);
    EXPECT_TRUE(rig.ask(eq).noSingleChannel) << "wired to nothing";
    ASSERT_TRUE(rig.graph().addConnection({{rig.channels[(size_t)bass].strip->nodeID, 0}, {master.master->nodeID, 0}}));
    connectStereoMMT(rig.graph(), *master.master, *eq);
    rig.clip(bass, 0.0, 4.0);
    const auto found = rig.ask(eq);
    EXPECT_FALSE(found.noSingleChannel);
    EXPECT_EQ(idsOf(found.tracks), Uuids{rig.strip(bass)});
    EXPECT_TRUE(found.playingTogether.empty());
}

TEST(CompareChannels, AnEqIntoTwoChannelsComparesWithNeither) {
    CompareRig rig;
    const int one = rig.addTrack("One"), two = rig.addTrack("Two"), other = rig.addTrack("Other");
    connectStereoMMT(rig.graph(), *rig.channels[(size_t)one].eq, *rig.channels[(size_t)two].strip);
    const auto found = rig.ask(one);
    EXPECT_TRUE(found.noSingleChannel);
    EXPECT_EQ(idsOf(found.tracks), Uuids{rig.strip(other)});
}

TEST(CompareChannels, PlayingTogetherFollowsTheEditedTracksClips) {
    CompareRig rig;
    const int vocal = rig.addTrack("Vocal"), before = rig.addTrack("Before"), during = rig.addTrack("During"),
              silent = rig.addTrack("Silent");
    rig.clip(vocal, 4.0, 4.0);
    rig.clip(before, 0.0, 4.0); // ends on the beat the vocal starts
    rig.clip(during, 7.0, 4.0);
    juce::ignoreUnused(silent);
    EXPECT_EQ(rig.ask(vocal).playingTogether, Uuids{rig.strip(during)});
    EXPECT_EQ(rig.ask(vocal, synth::BeatSpan{0.0, 2.0}).playingTogether, Uuids{rig.strip(before)});
}

TEST(CompareChannels, WithNoClipsOfItsOwnEveryTrackWithAClipCounts) {
    CompareRig rig;
    const int vocal = rig.addTrack("Vocal"), late = rig.addTrack("Late");
    rig.addTrack("Empty");
    rig.clip(late, 64.0, 4.0);
    EXPECT_EQ(rig.ask(vocal).playingTogether, Uuids{rig.strip(late)});
}

TEST(CompareChannels, WhatIsMutedIsNotPlaying) {
    CompareRig rig;
    const int vocal = rig.addTrack("Vocal"), track = rig.addTrack("Track"), member = rig.addTrack("Member"),
              strip = rig.addTrack("Strip"), clip = rig.addTrack("Clip");
    for (int i = vocal; i <= strip; ++i)
        rig.clip(i, 0.0, 4.0);
    const auto muted = rig.doc.addClip(rig.tracks[(size_t)clip], 0.0, 4.0, "Clip");
    EXPECT_EQ(rig.ask(vocal).playingTogether.size(), 4u);
    rig.doc.setClipMuted(muted, true);
    rig.doc.setTrackMuted(rig.tracks[(size_t)track], true);
    rig.doc.setTrackMuted(rig.doc.groupTracks({rig.tracks[(size_t)member]}, "Muted folder", 0xff808080), true);
    dynamic_cast<ChannelStripModule&>(*rig.channels[(size_t)strip].strip->getProcessor()).setMuted(true);
    EXPECT_TRUE(rig.ask(vocal).playingTogether.empty());
    EXPECT_EQ(rig.ask(vocal).tracks.size(), 4u) << "still there to tick by hand";
}

TEST(CompareChannels, AChannelDrivenByASequencerPlaysWithoutClips) {
    CompareRig rig;
    const int vocal = rig.addTrack("Vocal");
    rig.clip(vocal, 0.0, 4.0);
    juce::String unused, stripUuid;
    auto* sequencer = addPlainNodeMMT(rig.graph(), "Sequencer", unused);
    auto* oscillator = addPlainNodeMMT(rig.graph(), "Oscillator", unused);
    auto* strip = addPlainNodeMMT(rig.graph(), "Channel Strip", stripUuid);
    connectStereoMMT(rig.graph(), *oscillator, *strip);
    EXPECT_TRUE(rig.ask(vocal).playingTogether.empty()) << "nothing plays the oscillator yet";
    const int midi = juce::AudioProcessorGraph::midiChannelIndex;
    ASSERT_TRUE(rig.graph().addConnection({{sequencer->nodeID, midi}, {oscillator->nodeID, midi}}));
    EXPECT_EQ(rig.ask(vocal).playingTogether, Uuids{stripUuid});
    dynamic_cast<ModuleBase&>(*sequencer->getProcessor()).setBypassed(true);
    EXPECT_TRUE(rig.ask(vocal).playingTogether.empty());
}

TEST(CompareChannels, TheSpanANewProjectStartsWithIsNotSetLocators) {
    synth::TransportDoc transport;
    EXPECT_FALSE(synth::setLocators(transport).has_value());
    transport.loopEnabled = true;
    ASSERT_TRUE(synth::setLocators(transport).has_value());
    transport.loopEnabled = false;
    transport.loopStartBeat = 8.0;
    transport.loopEndBeat = 16.0;
    const auto span = synth::setLocators(transport);
    ASSERT_TRUE(span.has_value());
    EXPECT_EQ(span->start, 8.0);
    EXPECT_EQ(span->end, 16.0);
    transport.loopEndBeat = 8.0;
    EXPECT_FALSE(synth::setLocators(transport).has_value()) << "an empty span";
}
