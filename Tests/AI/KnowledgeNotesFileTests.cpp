// Concern: a notes file and the import it feeds -- what counts as a notes file, what a bad one says, one undo step for
// the set, duplicates and the list's own cap, and a note's reason: kept, dropped by an edit, never in any request.
#include "../TestWait.h"
#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AI/KnowledgeNotesFile.h"
#include "AI/KnowledgeProjectDoc.h"
#include "AI/KnowledgeStore.h"
#include <gtest/gtest.h>

using synth::KnowledgeStore;
using synth::knowledge::Note;
using synth::knowledge::parseNotesFile;
using synth::knowledge::Reach;
using synth::knowledge::Source;
using synth::knowledge::State;

namespace {

Note noteWith(const juce::String& text, const juce::String& why = {}) {
    Note note;
    note.text = text;
    note.why = why;
    return note;
}

} // namespace

TEST(KnowledgeNotesFile, ReadsEachNoteWithItsReasonAndIgnoresTheRest) {
    const auto file = parseNotesFile(R"({"version": 1, "masterOn": false, "notes": [
        {"text": "Slow, dark pads", "why": "  The pads in your\n last songs open slowly ", "enabled": false, "id": "x"},
        {"text": "No distortion"}, "Short drums"]})");
    ASSERT_TRUE(file.ok()) << file.error;
    ASSERT_EQ(file.notes.size(), 3u);
    EXPECT_EQ(file.notes[0].text, "Slow, dark pads");
    EXPECT_EQ(file.notes[0].why, "The pads in your last songs open slowly");
    EXPECT_TRUE(file.notes[0].enabled) << "an imported note arrives switched on";
    EXPECT_TRUE(file.notes[0].id.isEmpty());
    EXPECT_TRUE(file.notes[1].why.isEmpty());
    EXPECT_EQ(file.notes[2].text, "Short drums");
    EXPECT_EQ(file.cutShort + file.unreadable, 0);
    EXPECT_EQ(parseNotesFile(R"(["a", {"text": "b"}])").notes.size(), 2u) << "the list may stand alone";
}

TEST(KnowledgeNotesFile, AFileThatIsNoNotesFileSaysSo) {
    for (const auto* bad : {"", "not json", "{\"notes\": 3}", "{\"title\": \"x\"}", "{\"notes\": [", "42"}) {
        SCOPED_TRACE(bad);
        const auto file = parseNotesFile(bad);
        EXPECT_EQ(file.error, "That file isn't a list of notes");
        EXPECT_TRUE(file.notes.empty());
    }
    EXPECT_EQ(parseNotesFile("{\"notes\": []}").error, "That file has no notes in it");
    EXPECT_EQ(parseNotesFile("[{\"why\": \"no words\"}, 3, \"  \"]").error, "That file has no notes in it");
    EXPECT_EQ(synth::knowledge::readNotesFile(juce::File()).error, "That file can't be read");
}

TEST(KnowledgeNotesFile, CountsTheNotesItCutAndTheOnesWithNoWords) {
    const auto longText = juce::String::repeatedString("abcdefghi ", 20);
    juce::Array<juce::var> list{juce::var(longText), juce::var(""), juce::var("fine"),
                                juce::var(juce::String::repeatedString("x", 120))};
    const auto file = parseNotesFile(juce::JSON::toString(juce::var(list)));
    ASSERT_EQ(file.notes.size(), 3u);
    EXPECT_EQ(file.cutShort, 1) << "a note of exactly 120 characters is whole";
    EXPECT_EQ(file.unreadable, 1);
    EXPECT_LE(file.notes[0].text.length(), synth::knowledge::kMaxNoteChars);
}

TEST(KnowledgeNotesFile, AFileTooBigToBeNotesIsNotRead) {
    juce::TemporaryFile temp(".json");
    ASSERT_TRUE(temp.getFile().replaceWithText(
        juce::String::repeatedString(" ", synth::knowledge::kMaxNotesFileBytes + 1) + "[\"a\"]"));
    EXPECT_EQ(synth::knowledge::readNotesFile(temp.getFile()).error, "That file is too big for a list of notes");
}

TEST(KnowledgeImport, AddsTheSetSwitchedOnAndMarkedImportedAsOneUndoStep) {
    KnowledgeStore store;
    store.addNote("Mine", Reach::Everywhere);
    int steps = 0;
    State before, after;
    store.setRecorder([&](const State& b, const State& a, bool) {
        ++steps;
        before = b;
        after = a;
    });
    auto odd = noteWith("Slow, dark pads", "They open slowly");
    odd.enabled = false;
    odd.reach = Reach::ThisSong;
    odd.id = store.notes()[0].id;
    const auto result = store.importNotes({odd, noteWith("No distortion")});
    ASSERT_EQ(result.addedIds.size(), 2);
    EXPECT_EQ(steps, 1);
    ASSERT_EQ(store.notes().size(), 3u);
    const auto& first = store.notes()[1];
    EXPECT_EQ(first.id, result.addedIds[0]);
    EXPECT_NE(first.id, store.notes()[0].id);
    EXPECT_TRUE(first.enabled);
    EXPECT_EQ(first.reach, Reach::Everywhere);
    EXPECT_EQ(first.source, Source::Imported);
    EXPECT_EQ(first.why, "They open slowly");
    store.restoreState(before);
    EXPECT_EQ(store.notes().size(), 1u) << "one undo takes the whole set out";
    store.restoreState(after);
    EXPECT_EQ(store.notes()[1].why, "They open slowly") << "and redo brings the reasons back too";
}

TEST(KnowledgeImport, ANoteTheUserHasIsLeftOutWhateverItsCaseAndSpaces) {
    KnowledgeStore store;
    store.addNote("Slow, dark pads", Reach::ThisSong);
    int steps = 0;
    const auto result = store.importNotes({noteWith("slow,  DARK pads"), noteWith("New"), noteWith("new")});
    EXPECT_EQ(result.addedIds.size(), 1);
    EXPECT_EQ(result.alreadyHere, 2);
    store.setRecorder([&](const State&, const State&, bool) { ++steps; });
    EXPECT_TRUE(store.importNotes({noteWith("New")}).addedIds.isEmpty());
    EXPECT_EQ(steps, 0) << "nothing new: no undo step";
}

TEST(KnowledgeImport, StopsAtTheListsCapAndCountsWhatHadNoRoom) {
    KnowledgeStore store;
    std::vector<Note> many;
    for (int i = 0; i < KnowledgeStore::kMaxGlobalNotes + 5; ++i)
        many.push_back(noteWith("note " + juce::String(i)));
    const auto result = store.importNotes(many);
    EXPECT_EQ(result.addedIds.size(), KnowledgeStore::kMaxGlobalNotes);
    EXPECT_EQ(result.noRoom, 5);
}

TEST(KnowledgeReason, SurvivesTheNotesFileAndTheProjectAndAnEditDropsIt) {
    juce::TemporaryFile temp(".json");
    KnowledgeStore store;
    store.setGlobalFile(temp.getFile());
    const auto id = store.importNotes({noteWith("Slow, dark pads", "They open slowly")}).addedIds[0];
    KnowledgeStore reopened;
    reopened.setGlobalFile(temp.getFile());
    ASSERT_NE(reopened.find(id), nullptr);
    EXPECT_EQ(reopened.find(id)->why, "They open slowly");
    EXPECT_EQ(reopened.find(id)->source, Source::Imported);

    EXPECT_TRUE(store.editNote(id, "Slow, bright pads", Reach::ThisSong));
    EXPECT_EQ(store.find(id)->source, Source::FromYou);
    EXPECT_TRUE(store.find(id)->why.isEmpty()) << "the reason was for the old words";
}

TEST(KnowledgeReason, IsCutToItsLimitAndOneLine) {
    const auto why = synth::knowledge::cleanWhy(juce::String::repeatedString("a\n b ", 100));
    EXPECT_LE(why.length(), synth::knowledge::kMaxWhyChars);
    EXPECT_FALSE(why.containsAnyOf("\r\n"));
}

// The promise on the card: reasons are never sent.
TEST(KnowledgeReason, NeverReachesARequest) {
    KnowledgeStore store;
    store.importNotes({noteWith("Slow, dark pads", "SECRET reason"), noteWith("No distortion", "SECRET two")});
    ASSERT_EQ(store.linesToSend().size(), 2);
    EXPECT_FALSE(store.linesToSend().joinIntoString("|").contains("SECRET"));
    EXPECT_FALSE(juce::JSON::toString(store.tasteProfileVar()).contains("SECRET"));

    juce::AudioProcessorGraph graph;
    synth::AIIntegrationService service{graph};
    service.setKnowledgeSource([&store] { return store.linesToSend(); });
    const auto body = juce::JSON::toString(service.buildProjectRequestBody("make a beat"));
    EXPECT_TRUE(body.contains("Slow, dark pads"));
    EXPECT_FALSE(body.contains("SECRET"));
}

TEST(KnowledgeSummary, SaysReasonsStayHereOnlyWhenThereIsOneAndThatTheFirstEightGo) {
    KnowledgeStore store;
    store.importNotes({noteWith("one"), noteWith("two")});
    EXPECT_FALSE(synth::knowledge::summaryLine(store.state()).contains("Reasons"));
    store.importNotes({noteWith("three", "a fact")});
    EXPECT_EQ(synth::knowledge::summaryLine(store.state()),
              "Sent with each request: the 3 notes switched on that apply to this song, about 3 "
              "words. Reasons are never sent. Nothing else leaves your computer.");
    std::vector<Note> more;
    for (int i = 0; i < 8; ++i)
        more.push_back(noteWith("n" + juce::String(i)));
    store.importNotes(more);
    EXPECT_TRUE(synth::knowledge::summaryLine(store.state())
                    .startsWith("Sent with each request: the first 8 of the 11 notes switched on that apply to this "
                                "song, about 8 words."))
        << synth::knowledge::summaryLine(store.state());
}
