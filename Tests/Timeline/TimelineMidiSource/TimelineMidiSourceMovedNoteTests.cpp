// A note whose start moves while it sounds (a groove being tried out over a running loop or song): every note-on gets
// exactly one note-off, at the end the note has now.

#include "TimelineMidiSourceTestHelpers.h"

namespace {

// A note over beats 1 to 2; its start moves by `shift` while the transport is at beat 1.25.
struct MovedNote {
    HeldKeys keys;
    std::vector<std::int64_t> ons, offs;
    int heldAtTheEnd = 0;

    explicit MovedNote(double shift, bool clipLoop) {
        Harness h;
        Doc d(kMyUuid, 4.0);
        const auto id = d.doc.addNote(d.clipId, makeNote(1.0, 60, 1.0));
        const auto before = d.snapshot();
        EXPECT_TRUE(d.doc.moveNote(id, 1.0 + shift, 60));
        const auto after = d.snapshot();
        if (clipLoop)
            h.module.startClipPreview(0.0, 4.0);
        else
            h.transport.play();
        const int change = blockOfBeat(1.25), end = blockOfBeat(3.5);
        for (int block = 0; block < end; ++block)
            for (const auto& e : h.renderBlock(block < change ? before.get() : after.get())) {
                keys.apply(e, "block " + juce::String(block));
                (e.isNoteOn ? ons : offs).push_back((std::int64_t)block * kBlock + e.sample);
            }
        heldAtTheEnd = h.module.getActiveNoteCount();
    }
};

} // namespace

TEST(TimelineMidiSourceMovedNote, AStartMovedLaterPastThePlayheadStartsAgainAndRunsItsWholeLength) {
    for (const bool clipLoop : {false, true}) {
        const MovedNote note(0.5, clipLoop);
        EXPECT_TRUE(note.keys.firstFailure.isEmpty()) << note.keys.firstFailure;
        ASSERT_EQ(note.ons.size(), 2u);
        ASSERT_EQ(note.offs.size(), 2u);
        EXPECT_EQ(note.ons[1], (std::int64_t)(1.5 * kSamplesPerBeat));
        EXPECT_EQ(note.offs[0], note.ons[1]) << "the first start is let go as the second comes";
        EXPECT_EQ(note.offs[1], (std::int64_t)(2.5 * kSamplesPerBeat)) << "not cut at its old end";
        EXPECT_EQ(note.keys.numDown(), 0);
        EXPECT_EQ(note.heldAtTheEnd, 0);
    }
}

TEST(TimelineMidiSourceMovedNote, AStartMovedWithinWhatHasPlayedKeepsTheNoteAndNothingHangs) {
    for (const bool clipLoop : {false, true})
        for (const double shift : {-0.5, 0.125}) {
            const MovedNote note(shift, clipLoop);
            EXPECT_TRUE(note.keys.firstFailure.isEmpty()) << note.keys.firstFailure;
            EXPECT_EQ(note.ons.size(), 1u) << "shift " << shift;
            EXPECT_EQ(note.offs.size(), 1u) << "shift " << shift;
            EXPECT_EQ(note.heldAtTheEnd, 0);
        }
}
