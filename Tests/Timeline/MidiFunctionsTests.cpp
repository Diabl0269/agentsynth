// MidiFunctions: the pure note fixes behind the piano roll's Functions menu (Timeline/MidiFunctions.h).

#include "Timeline/MidiFunctions.h"
#include <gtest/gtest.h>
#include <set>

using synth::MidiNote;
using synth::NoteId;
using namespace synth::midifn;

namespace {
MidiNote note(std::int64_t id, double start, int pitch, double length, int velocity = 100) {
    MidiNote n;
    n.id = NoteId{id};
    n.startBeat = start;
    n.pitch = pitch;
    n.lengthBeats = length;
    n.velocity = velocity;
    return n;
}

std::vector<NoteId> all(const std::vector<MidiNote>& notes) {
    std::vector<NoteId> ids;
    for (const auto& n : notes)
        ids.push_back(n.id);
    return ids;
}

const Change* find(const std::vector<Change>& changes, std::int64_t id) {
    for (const auto& c : changes)
        if (c.id.value == id)
            return &c;
    return nullptr;
}
} // namespace

TEST(MidiFunctionsTest, LegatoStretchesEachNoteToTheNextStartAndLeavesTheLast) {
    const std::vector<MidiNote> notes = {note(1, 0.0, 60, 0.25), note(2, 1.0, 62, 0.25), note(3, 2.5, 64, 0.25)};
    const auto changes = plan(notes, all(notes), {Kind::Legato, 0.0});
    ASSERT_EQ(changes.size(), 2u);
    EXPECT_DOUBLE_EQ(find(changes, 1)->lengthBeats, 1.0);
    EXPECT_DOUBLE_EQ(find(changes, 2)->lengthBeats, 1.5);
    EXPECT_EQ(find(changes, 3), nullptr) << "the last note has no next note";
}

TEST(MidiFunctionsTest, LegatoShortensANoteThatRunsPastTheNextOneAndTreatsAChordAsOnePlace) {
    const std::vector<MidiNote> notes = {note(1, 0.0, 60, 3.0), note(2, 0.0, 64, 3.0), note(3, 1.0, 67, 0.5)};
    const auto changes = plan(notes, all(notes), {Kind::Legato, 0.0});
    EXPECT_DOUBLE_EQ(find(changes, 1)->lengthBeats, 1.0);
    EXPECT_DOUBLE_EQ(find(changes, 2)->lengthBeats, 1.0);
}

TEST(MidiFunctionsTest, ANoteOutsideTheTargetsIsNeverTheNextNote) {
    const std::vector<MidiNote> notes = {note(1, 0.0, 60, 0.25), note(2, 1.0, 62, 0.25), note(3, 2.0, 64, 0.25)};
    const auto changes = plan(notes, {NoteId{1}, NoteId{3}}, {Kind::Legato, 0.0});
    ASSERT_EQ(changes.size(), 1u);
    EXPECT_DOUBLE_EQ(find(changes, 1)->lengthBeats, 2.0);
}

TEST(MidiFunctionsTest, FixedLengthSetsEveryLengthAndSkipsNotesAlreadyThatLong) {
    const std::vector<MidiNote> notes = {note(1, 0.0, 60, 0.25), note(2, 1.0, 62, 0.5)};
    const auto changes = plan(notes, all(notes), {Kind::FixedLength, 0.5});
    ASSERT_EQ(changes.size(), 1u);
    EXPECT_EQ(changes[0].id.value, 1);
    EXPECT_DOUBLE_EQ(changes[0].lengthBeats, 0.5);
    EXPECT_TRUE(plan(notes, all(notes), {Kind::FixedLength, 0.0}).empty()) << "no length, no change";
}

TEST(MidiFunctionsTest, TransposeMovesBySemitonesAndHoldsTheRange) {
    const std::vector<MidiNote> notes = {note(1, 0.0, 60, 1.0), note(2, 1.0, 126, 1.0), note(3, 2.0, 2, 1.0)};
    const auto up = plan(notes, all(notes), {Kind::Transpose, 3.0});
    EXPECT_EQ(find(up, 1)->pitch, 63);
    EXPECT_EQ(find(up, 2)->pitch, 127) << "clamped, not dropped";
    const auto down = plan(notes, all(notes), {Kind::Transpose, -3.0});
    EXPECT_EQ(find(down, 3)->pitch, 0);
    EXPECT_TRUE(plan(notes, all(notes), {Kind::Transpose, 0.0}).empty());
}

TEST(MidiFunctionsTest, ScaleAndSetVelocityStayInOneToOneTwentySeven) {
    const std::vector<MidiNote> notes = {note(1, 0.0, 60, 1.0, 100), note(2, 1.0, 60, 1.0, 10)};
    const auto loud = plan(notes, all(notes), {Kind::ScaleVelocity, 150.0});
    EXPECT_EQ(find(loud, 1)->velocity, 127);
    EXPECT_EQ(find(loud, 2)->velocity, 15);
    const auto soft = plan(notes, all(notes), {Kind::ScaleVelocity, 1.0});
    EXPECT_EQ(find(soft, 2)->velocity, 1);
    const auto fixed = plan(notes, all(notes), {Kind::SetVelocity, 64.0});
    EXPECT_EQ(find(fixed, 1)->velocity, 64);
    EXPECT_TRUE(plan(notes, all(notes), {Kind::SetVelocity, 0.0}).empty());
}

TEST(MidiFunctionsTest, DeleteOverlapsRemovesTheLaterNoteOfTheSamePitchOnly) {
    const std::vector<MidiNote> notes = {note(1, 0.0, 60, 2.0), note(2, 1.0, 60, 1.0), note(3, 1.0, 64, 1.0),
                                         note(4, 2.0, 60, 1.0)};
    const auto changes = plan(notes, all(notes), {Kind::DeleteOverlaps, 0.0});
    ASSERT_EQ(changes.size(), 1u);
    EXPECT_EQ(changes[0].id.value, 2);
    EXPECT_TRUE(changes[0].remove);
    EXPECT_EQ(find(changes, 4), nullptr) << "a note that only touches the end is not an overlap";
}

TEST(MidiFunctionsTest, DeleteDuplicatesKeepsOneOfEachPitchAndStart) {
    const std::vector<MidiNote> notes = {note(1, 1.0, 60, 1.0), note(2, 1.0, 60, 0.5), note(3, 1.0, 62, 1.0),
                                         note(4, 2.0, 60, 1.0)};
    const auto changes = plan(notes, all(notes), {Kind::DeleteDuplicates, 0.0});
    ASSERT_EQ(changes.size(), 1u);
    EXPECT_EQ(changes[0].id.value, 2);
}

TEST(MidiFunctionsTest, ANonFiniteAmountChangesNothing) {
    const std::vector<MidiNote> notes = {note(1, 0.0, 60, 1.0)};
    EXPECT_TRUE(plan(notes, all(notes), {Kind::Transpose, std::nan("")}).empty());
}

TEST(MidiFunctionsTest, TheMenuAndTheRebindableVerbsCoverEveryKind) {
    std::set<Kind> inMenu;
    for (const auto& item : menuItems())
        inMenu.insert(item.request.kind);
    for (const auto kind : {Kind::Legato, Kind::FixedLength, Kind::Transpose, Kind::ScaleVelocity, Kind::SetVelocity,
                            Kind::DeleteOverlaps, Kind::DeleteDuplicates})
        EXPECT_EQ(inMenu.count(kind), 1u) << (int)kind;
    for (const auto& verb : verbs())
        EXPECT_NE(std::string(verb.actionId).find("pianoRoll"), std::string::npos);
}
