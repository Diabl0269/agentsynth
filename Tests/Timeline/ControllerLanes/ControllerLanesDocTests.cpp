// A clip's controller curves in the document: what a write accepts, what every clip operation keeps, what is saved,
// exported and never sent to the AI.

#include "Timeline/ArrangementContext.h"
#include "Timeline/ControllerLanes.h"
#include "Timeline/MidiClipFile.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <gtest/gtest.h>

using synth::CcLane;
using synth::CcPoint;
using synth::ClipId;
using synth::TimelineDoc;
using synth::TrackKind;

namespace {

struct CcDoc {
    TimelineDoc doc;
    synth::TrackId track;
    ClipId clip;

    CcDoc() {
        track = doc.addTrack(TrackKind::Midi, "Lead");
        clip = doc.addClip(track, 0.0, 8.0, "Clip");
    }

    // A mod wheel ramp from 0 at beat 0 to 127 at beat 8.
    void ramp() { ASSERT_TRUE(doc.setClipControllerLane(clip, 1, {{0.0, 0.0}, {8.0, 127.0}})); }

    static double valueAt(const synth::Clip& c, double beat, int controller = 1) {
        const auto* lane = synth::findCcLane(c.ccLanes, controller);
        return lane != nullptr ? synth::evaluateCc(lane->points, beat) : -1.0;
    }
};

const synth::Clip& clipAt(const TimelineDoc& doc, synth::TrackId track, size_t index) {
    return doc.getTrack(track)->clips[index];
}

} // namespace

TEST(ControllerLanesDoc, AWriteSortsClampsAndKeepsOneLanePerController) {
    CcDoc d;
    ASSERT_TRUE(d.doc.setClipControllerLane(d.clip, 11, {{4.0, 200.0}, {1.0, -5.0}, {4.0, 90.0}}));
    ASSERT_TRUE(d.doc.setClipControllerLane(d.clip, 1, {{0.0, 64.0}}));

    const auto& lanes = d.doc.getClip(d.clip)->ccLanes;
    ASSERT_EQ(lanes.size(), 2u);
    EXPECT_EQ(lanes[0].controller, 1);
    EXPECT_EQ(lanes[1].points, (std::vector<CcPoint>{{1.0, 0.0}, {4.0, 90.0}}));

    ASSERT_TRUE(d.doc.setClipControllerLane(d.clip, 1, {}));
    EXPECT_EQ(d.doc.getClip(d.clip)->ccLanes.size(), 1u);
}

TEST(ControllerLanesDoc, RefusesBadControllersPointsAndAudioClips) {
    CcDoc d;
    const auto revision = d.doc.getRevision();
    EXPECT_FALSE(d.doc.setClipControllerLane(d.clip, 120, {{0.0, 1.0}}));
    EXPECT_FALSE(d.doc.setClipControllerLane(d.clip, -1, {{0.0, 1.0}}));
    EXPECT_FALSE(d.doc.setClipControllerLane(d.clip, 1, {{-1.0, 1.0}}));
    EXPECT_FALSE(d.doc.setClipControllerLane(ClipId{999}, 1, {{0.0, 1.0}}));
    EXPECT_EQ(d.doc.getRevision(), revision);
}

TEST(ControllerLanesDoc, SavesOnlyWhenDrawnAndReadsBack) {
    CcDoc d;
    const auto before = juce::JSON::toString(d.doc.toVar());
    EXPECT_FALSE(before.contains("controllers")) << "a project without curves saves as it did before";

    TimelineDoc old;
    ASSERT_TRUE(old.fromVar(juce::JSON::parse(before))) << "and such a file loads unchanged";
    EXPECT_EQ(juce::JSON::toString(old.toVar()), before);

    d.ramp();
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(juce::JSON::parse(juce::JSON::toString(d.doc.toVar()))));
    EXPECT_EQ(loaded.getClip(d.clip)->ccLanes, d.doc.getClip(d.clip)->ccLanes);
}

TEST(ControllerLanesDoc, AnIllegalCurveInAFileRejectsIt) {
    CcDoc d;
    d.ramp();
    const auto json = juce::JSON::toString(d.doc.toVar(), true);
    ASSERT_TRUE(json.contains("\"controller\": 1"));
    TimelineDoc loaded;
    EXPECT_FALSE(loaded.fromVar(juce::JSON::parse(json.replace("\"controller\": 1", "\"controller\": 400"))));
}

TEST(ControllerLanesDoc, SplitKeepsTheCurveOnBothSides) {
    CcDoc d;
    d.ramp();
    ASSERT_TRUE(d.doc.splitClip(d.clip, 4.0).second.isValid());
    const auto& left = clipAt(d.doc, d.track, 0);
    const auto& right = clipAt(d.doc, d.track, 1);
    EXPECT_NEAR(CcDoc::valueAt(left, 4.0), 63.5, 0.01);
    EXPECT_NEAR(CcDoc::valueAt(right, 0.0), 63.5, 0.01);
    EXPECT_NEAR(CcDoc::valueAt(right, 4.0), 127.0, 0.01);
    EXPECT_NEAR(CcDoc::valueAt(left, 2.0), 31.75, 0.01);
}

TEST(ControllerLanesDoc, DuplicateAndJoinCarryTheCurve) {
    CcDoc d;
    d.ramp();
    const auto copy = d.doc.duplicateClip(d.clip);
    ASSERT_TRUE(copy.isValid());
    EXPECT_EQ(d.doc.getClip(copy)->ccLanes, d.doc.getClip(d.clip)->ccLanes);

    ASSERT_TRUE(d.doc.joinClips(d.clip, copy));
    const auto& joined = *d.doc.getClip(d.clip);
    EXPECT_NEAR(CcDoc::valueAt(joined, 4.0), 63.5, 0.01);
    EXPECT_NEAR(CcDoc::valueAt(joined, 12.0), 63.5, 0.01);
}

TEST(ControllerLanesDoc, TrimAndRangeCutTheCurveWithTheNotes) {
    CcDoc d;
    d.ramp();
    const auto fragment = TimelineDoc::clipToRange(*d.doc.getClip(d.clip), 2.0, 6.0, 0.5);
    ASSERT_TRUE(fragment.has_value());
    EXPECT_NEAR(CcDoc::valueAt(*fragment, 0.0), 31.75, 0.01);
    EXPECT_NEAR(CcDoc::valueAt(*fragment, 4.0), 95.25, 0.01);

    ASSERT_TRUE(d.doc.trimClipStart(d.clip, 4.0, 0.5));
    EXPECT_NEAR(CcDoc::valueAt(*d.doc.getClip(d.clip), 0.0), 63.5, 0.01);
    ASSERT_TRUE(d.doc.trimClipEnd(d.clip, 6.0));
    EXPECT_NEAR(CcDoc::valueAt(*d.doc.getClip(d.clip), 2.0), 95.25, 0.01);
}

TEST(ControllerLanesDoc, LinkedClipsShareTheCurve) {
    CcDoc d;
    const auto copy = d.doc.duplicateClipLinked(d.clip);
    ASSERT_TRUE(copy.isValid());
    d.ramp();
    EXPECT_EQ(d.doc.getClip(copy)->ccLanes, d.doc.getClip(d.clip)->ccLanes);
}

TEST(ControllerLanesDoc, MidiExportWritesTheControllerAheadOfItsNote) {
    CcDoc d;
    d.ramp();
    synth::MidiNote note;
    note.pitch = 60;
    note.lengthBeats = 1.0;
    ASSERT_TRUE(d.doc.addNote(d.clip, note).isValid());

    juce::MemoryOutputStream out;
    ASSERT_TRUE(synth::MidiClipFile::exportClip(d.doc, d.clip, out));
    juce::MemoryInputStream in(out.getData(), out.getDataSize(), false);
    juce::MidiFile file;
    ASSERT_TRUE(file.readFrom(in));

    std::vector<int> values;
    bool noteSeen = false, controllerFirst = false;
    for (const auto* holder : *file.getTrack(0)) {
        const auto& m = holder->message;
        if (m.isControllerOfType(1))
            values.push_back(m.getControllerValue());
        if (m.isNoteOn()) {
            noteSeen = true;
            controllerFirst = !values.empty();
        }
    }
    EXPECT_TRUE(noteSeen && controllerFirst);
    ASSERT_GT(values.size(), 60u);
    EXPECT_EQ(values.front(), 0);
    EXPECT_GE(values.back(), 126);
}

TEST(ControllerLanesDoc, TheArrangementSentToTheAiNeverCarriesCurves) {
    CcDoc d;
    ASSERT_TRUE(d.doc.setClipControllerLane(d.clip, 74, {{0.0, 77.0}}));
    CcDoc plain;
    juce::AudioProcessorGraph graph;
    const synth::TransportService::PositionSnapshot transport;
    EXPECT_EQ(synth::ArrangementContext::summarize(d.doc, graph, transport),
              synth::ArrangementContext::summarize(plain.doc, graph, transport));
}
