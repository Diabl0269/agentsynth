// The piano roll's Groove panel (swing, timing drift, another clip's feel): what it draws, plays and applies are the
// same moves, and nothing but Apply touches the document. A clip's feel has a grid of its own (not the Snap setting)
// and never merges notes.

#include "../../TestWait.h"
#include "PianoRollPanelSoundFixture.h"
#include "Transport/TransportService.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/ClipLoopPreview.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollFixes.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollGrooveState.h"
#include "UI/PianoRoll/PreviewSoundRow.h"
#include "UI/PianoRoll/SoundPreview.h"
#include <set>

namespace {
using synth::ClipId;
using synth::NoteId;
using synth::ui::GrooveMode;
using synth::ui::GroovePanel;

struct FeelFixture : PianoRollFixture {
    ClipId clip, shuffle;
    std::vector<NoteId> notes;

    // Straight eighths over four beats; a second clip "Shuffle" whose off-beats sit at .67.
    explicit FeelFixture(TimelineViewState::Snap snap = TimelineViewState::Snap::Eighth) {
        state.snap = snap;
        const auto track = doc.addTrack(TrackKind::Midi, "Keys");
        clip = doc.addClip(track, 0.0, 4.0, "Straight");
        for (int i = 0; i < 8; ++i)
            notes.push_back(doc.addNote(clip, makeNote(0.5 * i, 60, 0.25)));
        shuffle = doc.addClip(track, 8.0, 4.0, "Shuffle");
        for (const double start : {0.0, 0.67, 1.0, 1.67, 2.0, 2.67, 3.0, 3.67})
            doc.addNote(shuffle, makeNote(start, 60, 0.25));
        open(clip);
    }
    double start(int i) const { return doc.getNote(notes[(size_t)i])->startBeat; }
    std::vector<double> starts() const {
        std::vector<double> out;
        for (int i = 0; i < 8; ++i)
            out.push_back(start(i));
        return out;
    }
};

synth::ui::NoteMoves movesOf(const PianoRollComponent& roll) { return roll.getGrooveStateForTest()->moves; }

// The panel opened over FeelFixture's clip, with what the engine plays meanwhile.
struct OpenPanel : FeelFixture {
    PublishedTimeline engine{roll, doc}; // outlives the panel, which lets go of the sound as it goes
    KeepPopover popover;
    const std::vector<double> straight = starts();

    explicit OpenPanel(GrooveMode mode = GrooveMode::Swing) {
        EXPECT_TRUE(roll.showGroovePanel());
        panel().setMode(mode);
    }
    GroovePanel& panel() { return dynamic_cast<GroovePanel&>(*popover.content); }
    std::vector<double> played() const { return engine.starts(8.0); }
    // A dragged slider is heard a few times a second, so a change can come a moment later.
    ::testing::AssertionResult hears(const std::vector<double>& expected) {
        if (synth::test::waitUntil([&] { return near(played(), expected); }, 1000))
            return ::testing::AssertionSuccess();
        return ::testing::AssertionFailure() << ::testing::PrintToString(played());
    }
    static bool near(const std::vector<double>& a, const std::vector<double>& b) {
        return a.size() == b.size() &&
               std::equal(a.begin(), a.end(), b.begin(), [](double x, double y) { return std::abs(x - y) < 0.005; });
    }
    // The clip's starts once every offered move is made.
    std::vector<double> offered() const {
        auto out = straight;
        for (const auto& [id, start] : movesOf(roll))
            out[(size_t)(std::find(notes.begin(), notes.end(), id) - notes.begin())] = start;
        return out;
    }
};

std::vector<double> offBeatsAt(double late) {
    std::vector<double> out;
    for (int i = 0; i < 8; ++i)
        out.push_back(0.5 * i + (i % 2 == 0 ? 0.0 : late));
    return out;
}

std::size_t distinct(const std::vector<double>& v) {
    std::set<long long> keys;
    for (const double d : v)
        keys.insert(std::llround(d * 1.0e6));
    return keys.size();
}
} // namespace

TEST(PianoRollGrooveFeelTest, TheShuffleFeelShufflesStraightEighthsOnEveryGrid) {
    for (const auto snap :
         {TimelineViewState::Snap::Quarter, TimelineViewState::Snap::Eighth, TimelineViewState::Snap::Sixteenth}) {
        FeelFixture f(snap);
        EXPECT_TRUE(f.roll.performGroove(0.0, 0.0, f.shuffle));
        for (int i = 0; i < 8; ++i)
            EXPECT_NEAR(f.start(i), i % 2 == 0 ? 0.5 * i : 0.5 * i + 0.17, 0.005)
                << "snap " << (int)snap << " note " << i;
    }
}

// The guard for "a musical edit reads a setting the dialog does not show": every grid, every kind of groove.
TEST(PianoRollGrooveFeelTest, NoGridMergesNotesWithSwingDriftOrFeel) {
    for (const auto snap : {TimelineViewState::Snap::Quarter, TimelineViewState::Snap::Eighth,
                            TimelineViewState::Snap::Sixteenth, TimelineViewState::Snap::ThirtySecond}) {
        for (int mode = 0; mode < 3; ++mode) {
            FeelFixture f(snap);
            if (mode == 0)
                f.roll.performGroove(100.0, 0.0);
            else if (mode == 1)
                f.roll.performGroove(0.0, 100.0);
            else
                f.roll.performGroove(0.0, 0.0, f.shuffle);
            EXPECT_EQ(f.doc.getClip(f.clip)->notes.size(), 8u);
            EXPECT_EQ(distinct(f.starts()), 8u) << "snap " << (int)snap << " mode " << mode;
            for (int i = 1; i < 8; ++i)
                EXPECT_LT(f.start(i - 1), f.start(i)) << "snap " << (int)snap << " mode " << mode;
        }
    }
}

TEST(PianoRollGrooveFeelTest, AnAmountOfZeroMovesNothingAndHalfLandsHalfway) {
    FeelFixture f;
    EXPECT_FALSE(f.roll.performGroove(0.0, 0.0, f.shuffle, 0.0));
    EXPECT_FALSE(f.undo.canUndo());
    EXPECT_TRUE(f.roll.performGroove(0.0, 0.0, f.shuffle, 50.0));
    EXPECT_NEAR(f.start(1), 0.5 + 0.5 * 0.17, 0.005);
    EXPECT_NEAR(f.start(0), 0.0, 1e-9);
}

TEST(PianoRollGroovePanel, OpensUnderTheChipOnSwingAndTheNotesStay) {
    OpenPanel t;
    EXPECT_EQ(t.popover.area,
              t.roll.localAreaToGlobal(t.roll.getHeaderChipBounds(PianoRollComponent::HeaderButtonId::Groove)));
    EXPECT_EQ(t.panel().choice().mode, GrooveMode::Swing);
    EXPECT_EQ(movesOf(t.roll).size(), 4u) << "the off-beats";
    EXPECT_EQ(t.starts(), t.straight);
    EXPECT_FALSE(t.undo.canUndo());
}

TEST(PianoRollGroovePanel, EveryModeAndAmountIsHeardWhereItIsDrawnAndTheDocumentStays) {
    OpenPanel t;
    const auto before = juce::JSON::toString(t.doc.toVar());
    const auto revision = t.doc.getRevision();
    EXPECT_TRUE(t.hears(offBeatsAt(0.1))) << "swing 40%, from the moment it opens";
    t.panel().setAmountPercent(100);
    EXPECT_TRUE(t.hears(offBeatsAt(0.25)));
    t.panel().setAmountPercent(0);
    EXPECT_TRUE(t.hears(t.straight));
    EXPECT_TRUE(movesOf(t.roll).empty()) << "0% of notes on the grid has nothing to show";
    t.panel().setMode(GrooveMode::Drift);
    EXPECT_TRUE(t.hears(t.offered()));
    EXPECT_NE(t.offered(), t.straight);
    t.panel().setMode(GrooveMode::Feel);
    EXPECT_TRUE(t.panel().summaryTextForTest().contains("1/8T")) << t.panel().summaryTextForTest();
    EXPECT_TRUE(t.hears(offBeatsAt(0.17)));
    t.panel().setAmountPercent(50);
    EXPECT_TRUE(t.hears(offBeatsAt(0.085)));
    EXPECT_EQ(juce::JSON::toString(t.doc.toVar()), before);
    EXPECT_EQ(t.doc.getRevision(), revision);
    EXPECT_FALSE(t.undo.canUndo());
}

TEST(PianoRollGroovePanel, ApplyMakesTheMovesThatWereHeardAsOneUndoStep) {
    for (const auto mode : {GrooveMode::Swing, GrooveMode::Drift, GrooveMode::Feel}) {
        OpenPanel t(mode);
        t.panel().setAmountPercent(80);
        t.panel().setAmountPercent(60);
        const auto offered = t.offered();
        ASSERT_NE(offered, t.straight);
        EXPECT_TRUE(t.hears(offered));
        t.panel().apply();
        EXPECT_EQ(t.starts(), offered) << (int)mode;
        EXPECT_TRUE(t.engine.trying.expired()) << "let go at once, with the panel still on screen";
        t.engine.publish();
        EXPECT_EQ(t.played(), offered) << "and not moved twice";
        t.undo.undo();
        EXPECT_EQ(t.starts(), t.straight);
        EXPECT_FALSE(t.undo.canUndo());
    }
}

TEST(PianoRollGroovePanel, TimingDriftIsDrawnOncePerOpeningAndScaledByTheAmount) {
    OpenPanel t(GrooveMode::Drift);
    t.panel().setAmountPercent(100);
    const auto full = t.offered();
    t.panel().setAmountPercent(50);
    const auto half = t.offered();
    for (int i = 0; i < 8; ++i)
        EXPECT_NEAR(half[(size_t)i] - 0.5 * i, 0.5 * (full[(size_t)i] - 0.5 * i), 1.0e-9) << i;
    t.panel().setMode(GrooveMode::Swing);
    t.panel().setMode(GrooveMode::Drift);
    t.panel().setAmountPercent(100);
    EXPECT_EQ(t.offered(), full) << "the same drift again";
    t.popover.content.reset();
    ASSERT_TRUE(t.roll.showGroovePanel());
    EXPECT_EQ(t.panel().choice().mode, GrooveMode::Drift) << "it opens as it was left";
    EXPECT_NE(t.offered(), full) << "a new opening draws new drift";
}

TEST(PianoRollGroovePanel, EveryWayOutPutsTheSoundBackAtOnceAndChangesNothing) {
    const std::vector<std::pair<const char*, std::function<void(OpenPanel&)>>> ways{
        {"Cancel", [](OpenPanel& t) { t.panel().cancelButtonForTest().onClick(); }},
        {"the window starts to leave (Escape, a click away)", [](OpenPanel& t) { t.panel().onPopoverLeaving(); }},
        {"the window is gone", [](OpenPanel& t) { t.popover.content.reset(); }},
        {"an undo", [](OpenPanel& t) { t.panel().appAboutToUndoOrRedo(); }},
        {"another clip", [](OpenPanel& t) { t.open(t.shuffle); }},
        {"the roll closes", [](OpenPanel& t) { t.roll.closeRoll(); }},
    };
    for (const auto& [name, leave] : ways) {
        OpenPanel t;
        EXPECT_TRUE(t.engine.looping) << name;
        ASSERT_NE(t.played(), t.straight) << name;
        leave(t);
        EXPECT_EQ(t.played(), t.straight) << name;
        EXPECT_FALSE(t.engine.looping) << name;
        EXPECT_TRUE(movesOf(t.roll).empty() || !t.roll.isOpen() || t.roll.getClipId() == t.shuffle) << name;
        if (t.popover.content != nullptr)
            t.panel().setAmountPercent(100); // a panel fading away is deaf
        EXPECT_EQ(t.played(), t.straight) << name;
        EXPECT_EQ(t.starts(), t.straight) << name;
        EXPECT_FALSE(t.undo.canUndo()) << name;
    }
}

TEST(PianoRollGroovePanel, ARollThatIsGoneTakesTheChangeWithIt) {
    KeepPopover popover;
    auto f = std::make_unique<FeelFixture>();
    PublishedTimeline engine{f->roll, f->doc};
    ASSERT_TRUE(f->roll.showGroovePanel());
    const auto trying = engine.trying;
    ASSERT_FALSE(trying.expired());
    f.reset();
    EXPECT_TRUE(trying.expired());
    auto& panel = dynamic_cast<GroovePanel&>(*popover.content); // its window may outlive the roll
    panel.setAmountPercent(100);
    struct Window : juce::DialogWindow {
        using juce::DialogWindow::DialogWindow;
        void closeButtonPressed() override { ++closes; }
        int closes = 0;
    } window("host", juce::Colours::black, true, false);
    window.setContentNonOwned(&panel, true);
    EXPECT_FALSE(panel.onClose()) << "nobody but the panel is left to close its window";
    panel.cancel();
    EXPECT_EQ(window.closes, 1);
    window.clearContentComponent();
    popover.content.reset();
}

TEST(PianoRollGroovePanel, PreviewSoundOffIsHeardAtOnceKeepsTheOutlinesAndIsRemembered) {
    juce::PropertiesFile::Options options;
    juce::TemporaryFile file(".settings");
    juce::PropertiesFile settings(file.getFile(), options);
    OpenPanel t;
    t.popover.content.reset();
    t.roll.setPropertiesFile(&settings);
    ASSERT_TRUE(t.roll.showGroovePanel());
    auto& row = t.panel().soundRowForTest();
    EXPECT_TRUE(row.isOn()) << "on at first";
    const auto moves = movesOf(t.roll);
    row.switchButton().setToggleState(false, juce::sendNotificationSync);
    EXPECT_EQ(t.played(), t.straight);
    EXPECT_FALSE(t.engine.looping);
    EXPECT_EQ(movesOf(t.roll), moves);
    t.panel().setAmountPercent(100);
    EXPECT_NE(movesOf(t.roll), moves) << "the outlines still follow";
    EXPECT_EQ(t.played(), t.straight);

    t.popover.content.reset();
    const int tries = t.engine.tries;
    ASSERT_TRUE(t.roll.showGroovePanel());
    EXPECT_FALSE(t.panel().soundRowForTest().isOn());
    EXPECT_EQ(t.engine.tries, tries) << "nothing is played";
    t.panel().soundRowForTest().switchButton().setToggleState(true, juce::sendNotificationSync);
    EXPECT_NE(t.played(), t.straight);
    EXPECT_TRUE(t.engine.looping);
    t.roll.setPropertiesFile(nullptr);
}

TEST(PianoRollGroovePanel, APlayingSongKeepsPlayingAndALoopThatRanBeforeKeepsRunning) {
    synth::TransportService transport;
    transport.prepare(48000.0, 64);
    transport.play();
    transport.tick(64);
    OpenPanel t;
    t.popover.content.reset();
    const int loops = t.engine.loopStarts;
    t.roll.setTransport(&transport);
    ASSERT_TRUE(transport.getPositionSnapshot().playing);
    ASSERT_TRUE(t.roll.showGroovePanel());
    EXPECT_EQ(t.engine.loopStarts, loops) << "starting the clip's loop would stop the song";
    EXPECT_NE(t.played(), t.straight);
    t.panel().cancel();
    EXPECT_TRUE(transport.getPositionSnapshot().playing);
    EXPECT_EQ(t.played(), t.straight);
    t.roll.setTransport(nullptr);

    FeelFixture f;
    PublishedTimeline engine{f.roll, f.doc};
    f.roll.getClipLoop().start();
    ASSERT_TRUE(engine.looping);
    KeepPopover popover;
    ASSERT_TRUE(f.roll.showGroovePanel());
    dynamic_cast<GroovePanel&>(*popover.content).cancel();
    EXPECT_TRUE(engine.looping) << "Play clip was pressed by hand";
}

TEST(PianoRollGroovePanel, ADragIsHeardWhileItMovesWithoutPublishingEveryStep) {
    OpenPanel t;
    const int before = t.engine.tries;
    int heardMidDrag = 0;
    const auto start = juce::Time::getMillisecondCounter();
    int steps = 0;
    juce::uint32 elapsed = 0;
    // Drag for 400 ms, and longer on a loaded machine whose throttle timer is late.
    while (elapsed < 400 || (heardMidDrag < 2 && elapsed < 10000)) {
        t.panel().setAmountPercent(5 + 5 * (++steps % 19));
        juce::MessageManager::getInstance()->runDispatchLoopUntil(2);
        heardMidDrag = t.engine.tries - before;
        elapsed = juce::Time::getMillisecondCounter() - start;
    }
    EXPECT_GE(heardMidDrag, 2);
    EXPECT_LT(heardMidDrag, steps);
    EXPECT_LE(heardMidDrag, (int)elapsed / synth::ui::SoundPreview::kThrottleMs + 2);
    t.panel().setAmountPercent(100);
    EXPECT_TRUE(t.hears(offBeatsAt(0.25))) << "the last value is always heard";
}

TEST(PianoRollGroovePanel, AClipThatMakesNoSoundSaysWhy) {
    FeelFixture f;
    KeepPopover popover;
    ASSERT_TRUE(f.roll.showGroovePanel());
    const int height = popover.content->getHeight();
    EXPECT_TRUE(dynamic_cast<GroovePanel&>(*popover.content).soundRowForTest().reasonText().isEmpty());
    popover.content.reset();
    f.roll.whySilent = [] { return juce::String("Track is muted, so you won't hear it."); };
    ASSERT_TRUE(f.roll.showGroovePanel());
    EXPECT_EQ(dynamic_cast<GroovePanel&>(*popover.content).soundRowForTest().reasonText(),
              "Track is muted, so you won't hear it.");
    EXPECT_GT(popover.content->getHeight(), height);
}

TEST(PianoRollGroovePanel, OnlyTheSelectedNotesAreOffered) {
    FeelFixture f;
    f.roll.getSelectionForTest().setSelection({f.notes[3]});
    KeepPopover popover;
    ASSERT_TRUE(f.roll.showGroovePanel());
    ASSERT_EQ(movesOf(f.roll).size(), 1u);
    EXPECT_EQ(movesOf(f.roll).front().first, f.notes[3]);
}

TEST(PianoRollGroovePanel, ItsControlsAreNamedAndClipFeelIsGreyWithNoOtherClip) {
    OpenPanel t(GrooveMode::Feel);
    EXPECT_EQ(t.panel().modeSwitchForTest().getTitle(), "Groove mode");
    EXPECT_EQ(t.panel().sourceBoxForTest().getTitle(), "Copy the feel from");
    EXPECT_EQ(t.panel().amountSliderForTest().getTitle(), "Amount");
    EXPECT_EQ(t.panel().soundRowForTest().switchButton().getTitle(), "Preview sound");
    EXPECT_EQ(t.panel().applyButtonForTest().getTitle(), "Apply");
    EXPECT_EQ(t.panel().cancelButtonForTest().getTitle(), "Cancel");
    t.popover.content.reset();
    t.doc.removeClip(t.shuffle);
    ASSERT_TRUE(t.roll.showGroovePanel());
    EXPECT_EQ(t.panel().choice().mode, GrooveMode::Swing) << "clip feel was used last, but there is nothing to copy";
    t.panel().setMode(GrooveMode::Feel);
    EXPECT_EQ(t.panel().choice().mode, GrooveMode::Swing);
}

TEST(PianoRollGroovePanel, TheOutlinesTravelBetweenAmountsAndFadeAwayWhenItCloses) {
    OpenPanel t;
    auto& ghosts = t.roll.getGrooveStateForTest()->ghosts;
    ghosts.forceAnimateForTest(true);
    ghosts.stepForTest(1000.0);
    const auto first = [&] {
        std::pair<double, float> out{-1.0, -1.0f};
        ghosts.forEach([&](NoteId id, double start, float opacity) {
            if (id == t.notes[1])
                out = {start, opacity};
        });
        return out;
    };
    const double from = first().first;
    t.panel().setAmountPercent(100);
    EXPECT_NEAR(first().first, from, 0.01) << "no jump";
    ghosts.stepForTest(0.0);
    ghosts.stepForTest(70.0);
    EXPECT_GT(first().first, from);
    EXPECT_LT(first().first, 0.75);
    ghosts.stepForTest(1000.0);
    EXPECT_NEAR(first().first, 0.75, 1.0e-6);
    t.panel().cancel();
    EXPECT_NEAR(first().second, 1.0f, 0.05f) << "still there on the first frame";
    ghosts.stepForTest(0.0);
    ghosts.stepForTest(1000.0);
    EXPECT_EQ(first().second, -1.0f) << "and none left after it";
}
