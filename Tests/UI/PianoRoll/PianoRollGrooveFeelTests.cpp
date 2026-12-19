// The piano roll's "Feel of another clip": the grid comes from the source clip (not the Snap setting), nothing merges,
// the Amount scales the move, and the small panel under the Groove chip previews the result with ghosts before Apply.

#include "PianoRollTestHelpers.h"
#include "UI/PianoRoll/GrooveFeelPanel.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollGrooveState.h"
#include <set>

// The launcher seam of PopupHost.h (UI/Layout), declared here so this file does not widen that header's reach.
namespace synth::ui::test_hooks {
using PopoverLauncher = std::function<juce::CallOutBox*(std::unique_ptr<juce::Component>, juce::Rectangle<int>)>;
PopoverLauncher& popoverLauncherForTest();
} // namespace synth::ui::test_hooks

namespace {
using synth::ClipId;
using synth::NoteId;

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

// Takes the place of the popover window: keeps the content a launch opened.
struct KeepPopover {
    KeepPopover() {
        synth::ui::test_hooks::popoverLauncherForTest() = [this](std::unique_ptr<juce::Component> c,
                                                                 juce::Rectangle<int> a) {
            area = a;
            content = std::move(c);
            return nullptr;
        };
    }
    ~KeepPopover() { synth::ui::test_hooks::popoverLauncherForTest() = nullptr; }
    juce::Rectangle<int> area;
    std::unique_ptr<juce::Component> content;
};

const std::vector<std::pair<synth::NoteId, double>>& ghostsOf(const PianoRollComponent& roll) {
    return roll.getGrooveStateForTest()->ghosts;
}

synth::ui::GrooveFeelPanel* panelOf(const PianoRollComponent& roll) {
    auto* state = roll.getGrooveStateForTest();
    return state == nullptr ? nullptr : dynamic_cast<synth::ui::GrooveFeelPanel*>(state->panel());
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

TEST(PianoRollGrooveFeelTest, ThePanelOpensUnderTheChipAndTheNotesStayUntilApply) {
    FeelFixture f;
    KeepPopover popover;
    ASSERT_TRUE(f.roll.showFeelPanel());
    auto* panel = panelOf(f.roll);
    ASSERT_NE(panel, nullptr);
    EXPECT_EQ(panel->selectedSource(), 0);
    EXPECT_EQ(panel->amountPercent(), 100);
    EXPECT_TRUE(panel->summaryTextForTest().contains("1/8T")) << panel->summaryTextForTest().toStdString();
    EXPECT_EQ(popover.area,
              f.roll.localAreaToGlobal(f.roll.getHeaderChipBounds(PianoRollComponent::HeaderButtonId::Groove)));
    // Four off-beats move; the on-beats stay.
    EXPECT_EQ(ghostsOf(f.roll).size(), 4u);
    for (int i = 0; i < 8; ++i)
        EXPECT_DOUBLE_EQ(f.start(i), 0.5 * i);
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(PianoRollGrooveFeelTest, TheAmountMovesTheGhostsAndApplyIsOneUndoStep) {
    FeelFixture f;
    KeepPopover popover;
    ASSERT_TRUE(f.roll.showFeelPanel());
    auto* panel = panelOf(f.roll);
    ASSERT_NE(panel, nullptr);
    panel->setAmountPercent(0);
    EXPECT_TRUE(ghostsOf(f.roll).empty()) << "0% has nothing to show";
    panel->setAmountPercent(50);
    ASSERT_EQ(ghostsOf(f.roll).size(), 4u);
    EXPECT_NEAR(ghostsOf(f.roll).front().second, 0.5 + 0.5 * 0.17, 0.005);
    panel->apply();
    EXPECT_NEAR(f.start(1), 0.5 + 0.5 * 0.17, 0.005);
    f.undo.undo();
    for (int i = 0; i < 8; ++i)
        EXPECT_DOUBLE_EQ(f.start(i), 0.5 * i);
    EXPECT_FALSE(f.undo.canUndo()) << "one step undoes the whole feel";
}

TEST(PianoRollGrooveFeelTest, ClosingThePanelClearsTheGhostsAndChangesNothing) {
    FeelFixture f;
    KeepPopover popover;
    ASSERT_TRUE(f.roll.showFeelPanel());
    ASSERT_FALSE(ghostsOf(f.roll).empty());
    popover.content.reset(); // Esc, Cancel and a click away all end here
    EXPECT_TRUE(ghostsOf(f.roll).empty());
    EXPECT_FALSE(f.undo.canUndo());
    for (int i = 0; i < 8; ++i)
        EXPECT_DOUBLE_EQ(f.start(i), 0.5 * i);
}

TEST(PianoRollGrooveFeelTest, ThePanelHasAccessibleNamesAndNothingToCopyOpensNothing) {
    FeelFixture f;
    KeepPopover popover;
    ASSERT_TRUE(f.roll.showFeelPanel());
    auto* panel = panelOf(f.roll);
    ASSERT_NE(panel, nullptr);
    EXPECT_EQ(panel->sourceBoxForTest().getTitle(), "Copy the feel from");
    EXPECT_EQ(panel->amountSliderForTest().getTitle(), "Amount");
    EXPECT_EQ(panel->applyButtonForTest().getTitle(), "Apply");
    EXPECT_EQ(panel->cancelButtonForTest().getTitle(), "Cancel");
    EXPECT_TRUE(panel->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_TRUE(f.undo.canUndo()) << "Return applies";

    PianoRollFixture lonely;
    const auto track = lonely.doc.addTrack(TrackKind::Midi, "Track");
    const auto only = lonely.doc.addClip(track, 0.0, 4.0, "Only");
    lonely.doc.addNote(only, makeNote(0.0, 60, 0.25));
    lonely.open(only);
    EXPECT_FALSE(lonely.roll.showFeelPanel());
}
