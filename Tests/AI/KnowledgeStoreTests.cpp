// Concern: the Knowledge store -- add, edit, delete, switch, the reach filter, the caps of 8 notes and 120 characters,
// the master and per-song switches, the file the everywhere-notes live in, and what the undo recorder is told.
#include "../TestWait.h"
#include "AI/KnowledgeStore.h"
#include <gtest/gtest.h>
#include <tuple>

using synth::KnowledgeStore;
using synth::knowledge::Reach;
using synth::knowledge::Source;
using synth::knowledge::State;

namespace {
juce::File tempFile(const juce::String& name) {
    return juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("agentsynth-knowledge-tests-" + juce::String(juce::Time::currentTimeMillis()) + "-" + name);
}
} // namespace

TEST(KnowledgeStore, AddsEditsTogglesAndRemovesNotes) {
    KnowledgeStore store;
    const auto id = store.addNote("  Slow, dark pads  ", Reach::Everywhere);
    ASSERT_FALSE(id.isEmpty());
    ASSERT_EQ(store.notes().size(), 1u);
    EXPECT_EQ(store.notes()[0].text, "Slow, dark pads");
    EXPECT_TRUE(store.notes()[0].enabled);
    EXPECT_EQ(store.notes()[0].source, Source::FromYou);

    EXPECT_TRUE(store.setNoteEnabled(id, false));
    EXPECT_FALSE(store.find(id)->enabled);
    EXPECT_TRUE(store.editNote(id, "Warm bass", Reach::ThisSong));
    EXPECT_EQ(store.find(id)->text, "Warm bass");
    EXPECT_EQ(store.find(id)->reach, Reach::ThisSong);
    EXPECT_TRUE(store.removeNote(id));
    EXPECT_TRUE(store.notes().empty());
    EXPECT_FALSE(store.removeNote(id));
    EXPECT_FALSE(store.editNote(id, "x", Reach::Everywhere));
}

TEST(KnowledgeStore, AnEmptyNoteIsRefused) {
    KnowledgeStore store;
    EXPECT_TRUE(store.addNote("   ", Reach::Everywhere).isEmpty());
    const auto id = store.addNote("keep", Reach::Everywhere);
    EXPECT_FALSE(store.editNote(id, "  ", Reach::Everywhere));
    EXPECT_EQ(store.find(id)->text, "keep");
}

TEST(KnowledgeStore, EditingALearnedNoteMakesItFromYou) {
    KnowledgeStore store;
    const auto id = store.addNote("Likes wide stereo", Reach::Everywhere);
    auto state = store.state();
    state.notes[0].source = Source::Learned;
    store.restoreState(state);
    ASSERT_EQ(store.find(id)->source, Source::Learned);
    store.editNote(id, "Likes wide stereo pads", Reach::Everywhere);
    EXPECT_EQ(store.find(id)->source, Source::FromYou);
}

TEST(KnowledgeStore, ANoteIsCutToOneHundredTwentyCharacters) {
    KnowledgeStore store;
    const auto id = store.addNote(juce::String::repeatedString("a", 200), Reach::Everywhere);
    EXPECT_EQ(store.find(id)->text.length(), synth::knowledge::kMaxNoteChars);
    ASSERT_EQ(store.linesToSend().size(), 1);
    EXPECT_LE(store.linesToSend()[0].length(), 120);
}

TEST(KnowledgeStore, SendsOnlyEnabledNotesThatApplyAndAtMostEightInListOrder) {
    KnowledgeStore store;
    for (int i = 0; i < 10; ++i)
        store.addNote("note " + juce::String(i), Reach::Everywhere);
    const auto skipped = store.addNote("off note", Reach::Everywhere);
    store.setNoteEnabled(skipped, false);
    const auto lines = store.linesToSend();
    ASSERT_EQ(lines.size(), synth::knowledge::kMaxSentNotes);
    EXPECT_EQ(lines[0], "note 0");
    EXPECT_EQ(lines[7], "note 7");
    EXPECT_FALSE(lines.contains("off note"));
}

TEST(KnowledgeStore, TheMasterAndTheSongSwitchesEachSilenceEverything) {
    KnowledgeStore store;
    store.addNote("everywhere", Reach::Everywhere);
    store.addNote("this song", Reach::ThisSong);
    EXPECT_EQ(store.linesToSend().size(), 2);

    store.setMasterOn(false);
    EXPECT_TRUE(store.linesToSend().isEmpty());
    EXPECT_TRUE(store.tasteProfileVar().isVoid()) << "an empty list leaves the field out";
    EXPECT_EQ(store.notes().size(), 2u) << "the list stays";
    store.setMasterOn(true);

    store.setSongOn(false);
    EXPECT_TRUE(store.linesToSend().isEmpty()) << "off for this song sends nothing whatever the master says";
    store.setSongOn(true);
    EXPECT_EQ(store.linesToSend().size(), 2);
}

TEST(KnowledgeStore, TheProjectKeepsOnlyThisSongsNotesAndItsSwitch) {
    KnowledgeStore store;
    store.addNote("everywhere", Reach::Everywhere);
    store.addNote("this song", Reach::ThisSong);
    store.setSongOn(false);
    const auto doc = store.projectDoc();
    ASSERT_EQ(doc.notes.size(), 1u);
    EXPECT_EQ(doc.notes[0].text, "this song");
    EXPECT_FALSE(doc.songOn);

    KnowledgeStore other;
    other.addNote("mine", Reach::Everywhere);
    other.loadProjectDoc(doc);
    ASSERT_EQ(other.notes().size(), 2u);
    EXPECT_EQ(other.notes()[0].text, "mine") << "the everywhere-notes come first";
    EXPECT_EQ(other.notes()[1].text, "this song");
    EXPECT_FALSE(other.songOn());

    other.loadProjectDoc({}); // a new project: no notes of its own, Knowledge on
    EXPECT_EQ(other.notes().size(), 1u);
    EXPECT_TRUE(other.songOn());
}

TEST(KnowledgeStore, EverywhereNotesAndTheMasterSwitchSurviveARestart) {
    const auto file = tempFile("notes.json");
    {
        KnowledgeStore store(file);
        store.addNote("kept", Reach::Everywhere);
        store.addNote("not kept here", Reach::ThisSong);
        store.setMasterOn(false);
    }
    KnowledgeStore again(file);
    ASSERT_EQ(again.notes().size(), 1u) << "a This-song note belongs to its project, not to this computer";
    EXPECT_EQ(again.notes()[0].text, "kept");
    EXPECT_FALSE(again.masterOn());
    file.getParentDirectory().getChildFile(file.getFileName()).deleteFile();
}

TEST(KnowledgeStore, ADamagedFileReadsAsNoNotes) {
    const auto file = tempFile("damaged.json");
    file.replaceWithText("{ not json");
    KnowledgeStore store(file);
    EXPECT_TRUE(store.notes().empty());
    EXPECT_TRUE(store.masterOn());
    store.addNote("fresh", Reach::Everywhere);
    KnowledgeStore again(file);
    EXPECT_EQ(again.notes().size(), 1u);
    file.deleteFile();
}

TEST(KnowledgeStore, EveryEditReachesTheRecorderOnceAndRestoreDoesNot) {
    KnowledgeStore store;
    int calls = 0;
    bool lastSongScoped = false;
    State lastBefore, lastAfter;
    store.setRecorder([&](const State& before, const State& after, bool songScoped) {
        ++calls;
        lastBefore = before;
        lastAfter = after;
        lastSongScoped = songScoped;
    });
    const auto id = store.addNote("a", Reach::Everywhere);
    EXPECT_EQ(calls, 1);
    EXPECT_FALSE(lastSongScoped) << "a note that applies everywhere is not a change to the project";
    store.addNote("b", Reach::ThisSong);
    EXPECT_TRUE(lastSongScoped);
    store.setSongOn(false);
    EXPECT_TRUE(lastSongScoped);
    EXPECT_EQ(calls, 3);

    store.setNoteEnabled(id, true); // already on: nothing changed, nothing recorded
    EXPECT_EQ(calls, 3);

    store.restoreState(lastBefore);
    EXPECT_EQ(calls, 3) << "undo and redo put a state back without recording a new step";
    EXPECT_TRUE(store.songOn());
}

TEST(KnowledgeStore, TellsItsListenersAboutEveryChange) {
    struct Listener : juce::ChangeListener {
        int count = 0;
        void changeListenerCallback(juce::ChangeBroadcaster*) override { ++count; }
    } listener;
    KnowledgeStore store;
    store.addChangeListener(&listener);
    store.addNote("a", Reach::Everywhere);
    store.setMasterOn(false);
    EXPECT_EQ(listener.count, 2);
    store.removeChangeListener(&listener);
}

TEST(KnowledgeNote, TheSummaryLineSaysHowManyNotesAndWordsAreSent) {
    KnowledgeStore store;
    EXPECT_TRUE(synth::knowledge::summaryLine(store.state()).contains("no notes"));
    store.addNote("Slow, dark pads", Reach::Everywhere);
    store.addNote("No distortion", Reach::ThisSong);
    const auto line = synth::knowledge::summaryLine(store.state());
    EXPECT_EQ(line, "Sent with each request: the 2 notes switched on that apply to this song, about 5 words. Nothing "
                    "else leaves your computer.");
}

TEST(KnowledgeNote, ALineForTheRequestCollapsesWhitespaceAndStaysInTheServersLimit) {
    EXPECT_EQ(synth::knowledge::lineForRequest("  a \n  b\t c "), "a b c");
    const auto emoji = juce::String::repeatedString(juce::String::fromUTF8("\xF0\x9F\x8E\xB9"), 100);
    const auto cut = synth::knowledge::lineForRequest(emoji);
    EXPECT_LE(cut.toUTF16().length(), 120u) << "an emoji counts as two units on the server";
}

// ---- Multi-line notes, the learn switch, the delete rows (Preferences > Knowledge) ----

namespace {
// A store with one note you wrote and two Learned ones, as the Preferences rows meet it.
State mixedState() {
    State state;
    for (const auto& [id, text, source] : {std::tuple<const char*, const char*, Source>{"a", "mine", Source::FromYou},
                                           {"b", "learned one", Source::Learned},
                                           {"c", "learned two", Source::Learned}}) {
        synth::knowledge::Note note;
        note.id = id;
        note.text = text;
        note.source = source;
        note.reach = Reach::Everywhere;
        state.notes.push_back(note);
    }
    return state;
}
} // namespace

TEST(KnowledgeStore, ANoteKeepsItsLinesAndTheRequestSendsThemAsOneEntry) {
    KnowledgeStore store;
    const auto id = store.addNote("  Slow, dark pads \n\n   with a long tail  \n", Reach::Everywhere);
    EXPECT_EQ(store.find(id)->text, "Slow, dark pads\nwith a long tail");
    const auto lines = store.linesToSend();
    ASSERT_EQ(lines.size(), 1);
    EXPECT_EQ(lines[0], "Slow, dark pads with a long tail");
    EXPECT_FALSE(lines[0].containsAnyOf("\r\n\t"));
    const auto var = store.tasteProfileVar();
    ASSERT_TRUE(var.isArray());
    EXPECT_EQ(var.size(), 1) << "one array entry per note";
}

TEST(KnowledgeStore, ANewlineCountsOneCharacterTowardTheCapOf120) {
    KnowledgeStore store;
    const juce::String text = juce::String::repeatedString("a", 60) + "\n" + juce::String::repeatedString("b", 100);
    const auto id = store.addNote(text, Reach::Everywhere);
    const auto kept = store.find(id)->text;
    EXPECT_EQ(kept.length(), synth::knowledge::kMaxNoteChars);
    EXPECT_EQ(kept[60], '\n');
    for (const auto& line : store.linesToSend()) {
        EXPECT_GE(line.length(), 1);
        EXPECT_LE(line.length(), synth::knowledge::kMaxNoteChars);
    }
}

TEST(KnowledgeStore, LearnFromEditsDefaultsOnAndIsKeptWithTheNotes) {
    const auto file = tempFile("learn.json");
    {
        KnowledgeStore store;
        store.setGlobalFile(file);
        EXPECT_TRUE(store.learnFromEditsOn());
        int changes = 0;
        struct Counter : juce::ChangeListener {
            int* n;
            void changeListenerCallback(juce::ChangeBroadcaster*) override { ++*n; }
        } counter;
        counter.n = &changes;
        store.addChangeListener(&counter);
        store.setLearnFromEditsOn(false);
        EXPECT_FALSE(store.learnFromEditsOn());
        EXPECT_GE(changes, 1) << "the Preferences rows hear the change";
        store.removeChangeListener(&counter);
    }
    KnowledgeStore reopened;
    reopened.setGlobalFile(file);
    EXPECT_FALSE(reopened.learnFromEditsOn());
    reopened.setLearnFromEditsOn(true);
    KnowledgeStore again;
    again.setGlobalFile(file);
    EXPECT_TRUE(again.learnFromEditsOn());
    file.deleteFile();
}

TEST(KnowledgeStore, TheLearnSwitchIsNotAnUndoStep) {
    KnowledgeStore store;
    int recorded = 0;
    store.setRecorder([&](const State&, const State&, bool) { ++recorded; });
    store.setLearnFromEditsOn(false);
    EXPECT_EQ(recorded, 0);
}

TEST(KnowledgeStore, CountsFollowTheNotes) {
    KnowledgeStore store;
    store.restoreState(mixedState());
    EXPECT_EQ(store.learnedCount(), 2);
    EXPECT_EQ(store.globalCount(), 3);
    store.addNote("only here", Reach::ThisSong);
    EXPECT_EQ(store.globalCount(), 3) << "a This song note is not counted by Everything";
    store.removeNote("a");
    EXPECT_EQ(store.globalCount(), 2);
}

TEST(KnowledgeStore, DeleteLearnedKeepsTheNotesYouWroteAndIsOneUndoStep) {
    KnowledgeStore store;
    store.restoreState(mixedState());
    int steps = 0;
    State before, after;
    store.setRecorder([&](const State& b, const State& a, bool) {
        ++steps;
        before = b;
        after = a;
    });
    EXPECT_EQ(store.removeLearnedNotes(), 2);
    EXPECT_EQ(steps, 1);
    ASSERT_EQ(store.notes().size(), 1u);
    EXPECT_EQ(store.notes()[0].id, "a");
    EXPECT_EQ(store.learnedCount(), 0);
    store.restoreState(before);
    EXPECT_EQ(store.notes().size(), 3u) << "undo brings the learned notes back";
    EXPECT_EQ(store.removeLearnedNotes(), 2);
    EXPECT_EQ(store.removeLearnedNotes(), 0) << "nothing left: no change";
    EXPECT_EQ(steps, 2);
}

TEST(KnowledgeStore, DeleteAllRemovesEveryGlobalNoteButKeepsThisSongsAndUndoBringsThemBack) {
    KnowledgeStore store;
    store.restoreState(mixedState());
    store.addNote("song only", Reach::ThisSong);
    State before;
    store.setRecorder([&](const State& b, const State&, bool) { before = b; });
    EXPECT_EQ(store.removeAllGlobalNotes(), 3);
    ASSERT_EQ(store.notes().size(), 1u);
    EXPECT_EQ(store.notes()[0].text, "song only");
    EXPECT_EQ(store.globalCount(), 0);
    store.restoreState(before);
    EXPECT_EQ(store.notes().size(), 4u);
    EXPECT_EQ(store.globalCount(), 3);
    EXPECT_EQ(store.learnedCount(), 2);
}

TEST(KnowledgeStore, TheMasterSwitchBroadcastsSoEveryViewStaysInSync) {
    KnowledgeStore store;
    int heard = 0;
    struct Counter : juce::ChangeListener {
        int* n;
        void changeListenerCallback(juce::ChangeBroadcaster*) override { ++*n; }
    } counter;
    counter.n = &heard;
    store.addChangeListener(&counter);
    store.setMasterOn(false);
    EXPECT_FALSE(store.masterOn());
    EXPECT_TRUE(synth::test::waitUntil([&] { return heard >= 1; }));
    store.removeChangeListener(&counter);
}
