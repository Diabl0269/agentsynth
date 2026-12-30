// EqDirectoryTests.cpp -- the EQ list's rows (docs/layout/visualizers.md#the-track-list): which channels and EQs there
// are, in what order, and where to go when one is gone.

#include "../../../Mixer/MixerModel/MixerModelTestFixture.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "UI/ModuleViews/AllEqs/EqDirectory.h"

namespace {
using synth::ui::EqDirectory;
using synth::ui::EqDirectoryRow;
using Kind = EqDirectoryRow::Kind;
using Names = std::vector<juce::String>;

struct DirectoryRig {
    AudioEngine engine;
    synth::TimelineDoc doc;
    synth::MacroSet macros;
    std::vector<LinearChannelRigMMT> channels;
    std::vector<synth::TrackId> tracks;

    DirectoryRig() { graph().setPlayConfigDetails(0, 2, 44100.0, 512); }
    juce::AudioProcessorGraph& graph() { return engine.getGraph(); }

    size_t addTrack(const juce::String& name) {
        tracks.push_back(doc.addTrack(synth::TrackKind::Audio, name));
        channels.push_back(buildLinearChannelRigMMT(graph(), doc, tracks.back()));
        return tracks.size() - 1;
    }
    static juce::String uuidOf(juce::AudioProcessorGraph::Node* node) { return node->properties["uuid"].toString(); }
    juce::String eq(size_t track) { return uuidOf(channels[track].eq); }
    juce::String strip(size_t track) { return uuidOf(channels[track].strip); }
    void removeEq(size_t track) {
        auto& channel = channels[track];
        graph().removeNode(channel.eq->nodeID);
        connectStereoMMT(graph(), *channel.trackAudio, *channel.compressor);
    }
    /** Puts a second EQ behind the first. */
    juce::String addSecondEq(size_t track) {
        auto& channel = channels[track];
        juce::String uuid;
        auto* added = addPlainNodeMMT(graph(), "Parametric EQ", uuid);
        for (const auto& c : graph().getConnections())
            if (c.source.nodeID == channel.eq->nodeID)
                graph().removeConnection(c);
        connectStereoMMT(graph(), *channel.eq, *added);
        connectStereoMMT(graph(), *added, *channel.compressor);
        return uuid;
    }
    EqDirectory build() { return synth::ui::buildEqDirectory(graph(), doc, macros); }
};

Names namesOf(const std::vector<EqDirectoryRow>& rows) {
    Names names;
    for (const auto& row : rows)
        names.push_back(row.name);
    return names;
}
} // namespace

TEST(EqDirectory, ListsTracksInTrackOrderThenBusesThenMaster) {
    DirectoryRig rig;
    const auto kick = rig.addTrack("Kick"), bass = rig.addTrack("Bass");
    juce::String busUuid;
    auto* bus = addPlainNodeMMT(rig.graph(), "Channel Strip", busUuid);
    ASSERT_GE(synth::addSend(rig.graph(), rig.channels[kick].strip->nodeID, bus->nodeID), 0);
    ASSERT_NE(buildMasterRigMMT(rig.graph(), false).master, nullptr);
    const auto rows = rig.build().rows;
    ASSERT_EQ(rows.size(), 4u);
    EXPECT_EQ(rows[0].name, "Kick");
    EXPECT_EQ(rows[0].kind, Kind::Track);
    EXPECT_EQ(rows[0].key, rig.strip(kick));
    EXPECT_EQ(rows[0].eq(), rig.eq(kick));
    EXPECT_EQ(rows[1].eq(), rig.eq(bass));
    EXPECT_EQ(rows[2].kind, Kind::Bus);
    EXPECT_EQ(rows[2].key, busUuid);
    EXPECT_EQ(rows[3].kind, Kind::Master);
}

TEST(EqDirectory, AFolderHoldsItsTracksOneStepInAndCountsThem) {
    DirectoryRig rig;
    const auto kick = rig.addTrack("Kick"), snare = rig.addTrack("Snare");
    rig.addTrack("Bass");
    const auto folder = rig.doc.groupTracks({rig.tracks[kick], rig.tracks[snare]}, "Drums", 0xff808080);
    ASSERT_TRUE(folder.isValid());
    const auto empty = rig.doc.addTrack(synth::TrackKind::Audio, "No channel");
    ASSERT_TRUE(rig.doc.groupTracks({empty}, "Empty", 0xff808080).isValid());
    const auto rows = rig.build().rows;
    ASSERT_EQ(namesOf(rows), (Names{"Drums", "Kick", "Snare", "Bass"})) << "a folder without a channel has no row";
    EXPECT_EQ(rows[0].kind, Kind::Folder);
    EXPECT_EQ(rows[0].trackCount, 2);
    EXPECT_EQ(rows[0].compareId(), "folder:" + juce::String((juce::int64)folder.value));
    EXPECT_TRUE(rows[0].eq().isEmpty());
    EXPECT_EQ(rows[1].depth, 1);
    EXPECT_EQ(rows[3].depth, 0);
}

TEST(EqDirectory, AChannelWithSeveralEqsListsEachUnderIt) {
    DirectoryRig rig;
    const auto guitar = rig.addTrack("Guitar");
    const auto second = rig.addSecondEq(guitar);
    const auto directory = rig.build();
    ASSERT_EQ(namesOf(directory.rows), (Names{"Guitar", "EQ 1", "EQ 2"}));
    EXPECT_TRUE(directory.rows[0].eq().isEmpty()) << "the channel's own row has a choice of two";
    EXPECT_EQ(directory.rows[2].eq(), second);
    EXPECT_EQ(directory.rows[2].depth, 1);
    EXPECT_TRUE(directory.rows[2].compareId().isEmpty());
    EXPECT_EQ(directory.rows[2].fullName(), juce::String::fromUTF8("Guitar \xC2\xB7 EQ 2"));
    EXPECT_EQ(directory.rowOfEq(second), &directory.rows[2]);
}

TEST(EqDirectory, SaysWhichChannelsTakeAnEq) {
    DirectoryRig rig;
    const auto plain = rig.addTrack("Plain"), shared = rig.addTrack("Shared"), other = rig.addTrack("Other");
    const auto has = rig.addTrack("Has one");
    for (const auto track : {plain, shared, other})
        rig.removeEq(track);
    // One compressor for two channels: neither chain can be edited row by row.
    connectStereoMMT(rig.graph(), *rig.channels[shared].compressor, *rig.channels[other].strip);
    const auto rows = rig.build().rows;
    ASSERT_EQ(rows.size(), 4u);
    EXPECT_TRUE(rows[plain].takesEq);
    EXPECT_FALSE(rows[shared].takesEq);
    EXPECT_FALSE(rows[has].takesEq);
}

TEST(EqDirectory, AnEqNoChannelHoldsIsListedLastUnderItsOwnTitle) {
    DirectoryRig rig;
    rig.addTrack("Kick");
    EXPECT_EQ(rig.build().rows.size(), 1u) << "no title without one";
    juce::String uuid;
    addPlainNodeMMT(rig.graph(), "Parametric EQ", uuid)->properties.set("displayName", "Spare");
    const auto directory = rig.build();
    ASSERT_EQ(namesOf(directory.rows), (Names{"Kick", "Not in the mixer", "Spare"}));
    EXPECT_EQ(directory.rows[1].kind, Kind::UnlistedTitle);
    EXPECT_EQ(directory.rows[2].eq(), uuid);
    EXPECT_TRUE(directory.rows[2].compareId().isEmpty());
    EXPECT_EQ(directory.eqs(), (Names{rig.eq(0), uuid}));
}

TEST(EqDirectory, TheNeighbourIsTheNextOneDownElseTheNearestAbove) {
    EqDirectory list;
    for (const auto* eq : {"a", "b", "c", "d"}) {
        EqDirectoryRow row;
        row.key = eq;
        row.eqs = {eq};
        list.rows.push_back(row);
    }
    Names left{"a", "c", "d"};
    const auto exists = [&left](const juce::String& eq) {
        return std::find(left.begin(), left.end(), eq) != left.end();
    };
    EXPECT_EQ(list.neighbourOf("b", exists), "c");
    left = {"a", "d"};
    EXPECT_EQ(list.neighbourOf("b", exists), "d") << "one that went with it is passed over";
    left = {"a", "b"};
    EXPECT_EQ(list.neighbourOf("d", exists), "b");
    EXPECT_EQ(list.neighbourOf("unknown", exists), "a");
    left.clear();
    EXPECT_EQ(list.neighbourOf("b", exists), "");
}

TEST(EqDirectory, AStepMovesOneEqAndStopsAtBothEnds) {
    DirectoryRig rig;
    rig.addTrack("Kick");
    rig.addSecondEq(rig.addTrack("Guitar"));
    const auto list = rig.build();
    const auto eqs = list.eqs();
    ASSERT_EQ(eqs.size(), 3u);
    EXPECT_EQ(list.step(eqs[0], 1), eqs[1]);
    EXPECT_EQ(list.step(eqs[2], -1), eqs[1]);
    EXPECT_EQ(list.step(eqs[0], -1), "");
    EXPECT_EQ(list.step(eqs[2], 1), "");
    EXPECT_EQ(list.step("", 1), eqs[0]);
}

TEST(EqDirectory, TheFilterFindsNamesWithoutTheirSurroundings) {
    DirectoryRig rig;
    const auto kick = rig.addTrack("Kick"), guitar = rig.addTrack("Guitar");
    ASSERT_TRUE(rig.doc.groupTracks({rig.tracks[kick]}, "Drums", 0xff808080).isValid());
    rig.addSecondEq(guitar);
    const auto directory = rig.build();
    const auto kicks = directory.matching(" kIC ");
    ASSERT_EQ(namesOf(kicks), Names{"Kick"}) << "not the folder it is in";
    EXPECT_EQ(kicks[0].depth, 0);
    EXPECT_EQ(namesOf(directory.matching("drums")), Names{"Drums"}) << "not the tracks in it";
    EXPECT_EQ(namesOf(directory.matching("guitar")), (Names{"Guitar", "EQ 1", "EQ 2"}));
    EXPECT_TRUE(directory.matching("vocal").empty());
    EXPECT_EQ(directory.matching("  "), directory.rows);
}
