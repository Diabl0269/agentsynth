// PianoRoll header-chip tests: the header chips' hover wash + resting/active fill affordance, and
// GENERATE — add-to-existing vs replace, plus the first six chips' distinct/non-overlapping bounds
// (the Velocity and Humanize chips and the value box: PianoRollVelocityToolbarTests.cpp).
// Shared PianoRollFixture, rgbDistance and chooseMajorScaleForOpenClip live in
// PianoRollTestHelpers.h.

#include "../../TestWait.h"
#include "../Layout/NativeWindowTestGuard.h"
#include "PianoRollKeyPickerHelpers.h"
#include "PianoRollTestHelpers.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Theme/Theme.h"

// ============================================================================
// 19. Header button chip affordance (hover wash + resting/active fill).
// ============================================================================

TEST(PianoRollHeaderButtonTest, HoverEntersAndLeavesGateRepaintsConfinedToTheChipRect) {
    PianoRollFixture f;
    ASSERT_EQ(f.roll.getHoveredHeaderButtonForTest(), PianoRollComponent::HeaderButtonId::None);
    ASSERT_EQ(f.roll.headerButtonRequests, 0);

    f.roll.mouseMove(hover(f.roll, centreOf(f.roll.getQuantiseButtonBounds())));
    EXPECT_TRUE(f.roll.isHeaderButtonHoveredForTest(PianoRollComponent::HeaderButtonId::Quantise));
    EXPECT_EQ(f.roll.headerButtonRequests, 1);
    EXPECT_EQ(f.roll.lastHeaderButtonStrip, f.roll.getQuantiseButtonBounds());

    // Hovering the SAME chip again costs nothing more (the repaint invariant's state-change gate).
    f.roll.mouseMove(hover(f.roll, centreOf(f.roll.getQuantiseButtonBounds()) + juce::Point<float>(1.0f, 0.0f)));
    EXPECT_EQ(f.roll.headerButtonRequests, 1);

    // Moving to the Scale chip repaints BOTH the vacated quantise rect and the newly hovered one.
    f.roll.mouseMove(hover(f.roll, centreOf(f.roll.getScaleButtonBounds())));
    EXPECT_TRUE(f.roll.isHeaderButtonHoveredForTest(PianoRollComponent::HeaderButtonId::Scale));
    EXPECT_EQ(f.roll.headerButtonRequests, 3);

    // Leaving the header entirely clears the hover and costs exactly one more repaint.
    f.roll.mouseExit(hover(f.roll, {5.0f, 5.0f}));
    EXPECT_EQ(f.roll.getHoveredHeaderButtonForTest(), PianoRollComponent::HeaderButtonId::None);
    EXPECT_EQ(f.roll.headerButtonRequests, 4);
}

// Resting chips must be distinguishable from the header strip's own background (surfaceHi vs
// surface), and the active/toggled fill (toolActive) must be distinguishable from resting, in
// every built-in theme — token-level guards for the "buttons read as bare text" bug (they used to
// share NO fill at all with the strip, painting only a hairline outline).
TEST(PianoRollHeaderButtonTest, RestingChipFillIsDistinguishableFromTheHeaderBackgroundInEveryTheme) {
    for (const auto& t : synth::theme::builtInThemes()) {
        const auto& c = t.colors;
        EXPECT_GT(rgbDistance(c.surfaceHi, c.surface), 10.0) << "Theme '" << t.name << "'";
    }
}

TEST(PianoRollHeaderButtonTest, ActiveChipFillIsDistinguishableFromRestingFillInEveryTheme) {
    for (const auto& t : synth::theme::builtInThemes()) {
        const auto& c = t.colors;
        EXPECT_GT(rgbDistance(c.toolActive, c.surfaceHi), 40.0) << "Theme '" << t.name << "'";
    }
}

// ============================================================================
// 23. GENERATE: add-to-existing vs replace (13).
// ============================================================================

TEST(PianoRollGenerateTest, ReplaceModeClearsTheClipAndAddModeKeepsIt) {
    PianoRollFixture f;
    const auto trackId = f.doc.addTrack(TrackKind::Midi, "Track 1");
    const auto clipId = f.doc.addClip(trackId, 0.0, 4.0, "Clip");
    f.open(clipId);

    // One hand-placed note, at a pitch generation cannot produce (its range is 60..60 below).
    const auto kept = f.doc.addNote(clipId, makeNote(0.0, 30, 1.0));
    ASSERT_TRUE(kept.isValid());

    juce::Random addRng(1234);
    f.roll.generateRandomNotesIntoClip(nullptr, 60, 60, addRng, /*addToExisting=*/true);
    const auto* clip = f.doc.getClip(clipId);
    ASSERT_NE(clip, nullptr);
    EXPECT_NE(f.doc.getNote(kept), nullptr) << "add mode never clears";
    const auto addedCount = (int)clip->notes.size();
    EXPECT_GT(addedCount, 1) << "generation placed something on top of the existing note";

    // Only the NEW notes are selected — the diff, not the whole clip.
    EXPECT_EQ((int)f.roll.getSelectionForTest().getSelected().size(), addedCount - 1);
    EXPECT_FALSE(f.roll.getSelectionForTest().contains(kept)) << "the pre-existing note is not selected";

    // Replace mode on the same clip wipes everything first.
    juce::Random replaceRng(1234);
    f.roll.generateRandomNotesIntoClip(nullptr, 60, 60, replaceRng, /*addToExisting=*/false);
    EXPECT_EQ(f.doc.getNote(kept), nullptr) << "replace mode cleared the clip";
    EXPECT_EQ((int)f.doc.getClip(clipId)->notes.size(), addedCount - 1) << "only the fresh batch remains";
}

// Re-running Generate in add mode over its OWN output must not stack unison duplicates: generation
// walks the same grid steps every time, so (pitch, startBeat) is exactly the key it collides on.
TEST(PianoRollGenerateTest, AddModeSkipsNotesThatExactlyDuplicateAnExistingPitchAndStart) {
    PianoRollFixture f;
    const auto trackId = f.doc.addTrack(TrackKind::Midi, "Track 1");
    const auto clipId = f.doc.addClip(trackId, 0.0, 4.0, "Clip");
    f.open(clipId);

    // A single-pitch range makes the generated pattern fully determined: one note per grid step at
    // pitch 60, so a second run duplicates EVERY note.
    juce::Random rng1(7);
    f.roll.generateRandomNotesIntoClip(nullptr, 60, 60, rng1, /*addToExisting=*/true);
    const auto firstRun = (int)f.doc.getClip(clipId)->notes.size();
    ASSERT_GT(firstRun, 0);

    juce::Random rng2(7);
    f.roll.generateRandomNotesIntoClip(nullptr, 60, 60, rng2, /*addToExisting=*/true);
    EXPECT_EQ((int)f.doc.getClip(clipId)->notes.size(), firstRun) << "every generated note was an exact duplicate";
    EXPECT_TRUE(f.roll.getSelectionForTest().isEmpty()) << "nothing was added, so nothing is selected";

    // A DIFFERENT pitch at the same starts is a chord, not a duplicate — it is kept.
    juce::Random rng3(7);
    f.roll.generateRandomNotesIntoClip(nullptr, 67, 67, rng3, /*addToExisting=*/true);
    EXPECT_EQ((int)f.doc.getClip(clipId)->notes.size(), firstRun * 2);
    EXPECT_EQ((int)f.roll.getSelectionForTest().getSelected().size(), firstRun);

    // Two runs added something, the all-duplicates run in the middle added nothing — so exactly TWO
    // undo steps exist, which is how "a mutation that added nothing pushes no undo step" is visible.
    ASSERT_TRUE(f.undo.canUndo());
    f.undo.undo();
    EXPECT_EQ((int)f.doc.getClip(clipId)->notes.size(), firstRun);
    ASSERT_TRUE(f.undo.canUndo());
    f.undo.undo();
    EXPECT_TRUE(f.doc.getClip(clipId)->notes.empty());
    EXPECT_FALSE(f.undo.canUndo()) << "the duplicate-only run recorded nothing in between";
}

TEST(PianoRollGenerateTest, AddModeIsOneUndoStepThatLeavesTheExistingNotesAlone) {
    PianoRollFixture f;
    const auto trackId = f.doc.addTrack(TrackKind::Midi, "Track 1");
    const auto clipId = f.doc.addClip(trackId, 0.0, 4.0, "Clip");
    f.open(clipId);
    const auto kept = f.doc.addNote(clipId, makeNote(0.0, 30, 1.0));

    juce::Random rng(99);
    f.roll.generateRandomNotesIntoClip(nullptr, 60, 60, rng, /*addToExisting=*/true);
    ASSERT_GT((int)f.doc.getClip(clipId)->notes.size(), 1);
    ASSERT_TRUE(f.undo.canUndo());

    f.undo.undo();
    EXPECT_EQ((int)f.doc.getClip(clipId)->notes.size(), 1) << "ONE undo removed the whole generated batch";
    EXPECT_NE(f.doc.getNote(kept), nullptr);
    EXPECT_FALSE(f.undo.canUndo());
}

// The panel's toggle drives the roll's add path end to end (the wiring in PianoRollComponent's
// constructor), so a user pressing Generate with the box ticked really does overlay.
TEST(PianoRollGenerateTest, PanelToggleDrivesTheAddPathThroughTheRollsOwnHandler) {
    PianoRollFixture f;
    const auto trackId = f.doc.addTrack(TrackKind::Midi, "Track 1");
    const auto clipId = f.doc.addClip(trackId, 0.0, 4.0, "Clip");
    f.open(clipId);
    const auto kept = f.doc.addNote(clipId, makeNote(0.0, 30, 1.0));

    auto& panel = f.roll.getScaleAssistPanel();
    panel.getRangePicker().setRange(60, 60);

    panel.getAddToExistingToggle().setToggleState(true, juce::dontSendNotification);
    panel.getGenerateButton().onClick();
    EXPECT_NE(f.doc.getNote(kept), nullptr) << "ticked: the hand-placed note survived";
    ASSERT_GT((int)f.doc.getClip(clipId)->notes.size(), 1);

    panel.getAddToExistingToggle().setToggleState(false, juce::dontSendNotification);
    panel.getGenerateButton().onClick();
    EXPECT_EQ(f.doc.getNote(kept), nullptr) << "unticked: Generate replaced the clip";
}

// ---------------------------------------------------------------------------
// 23b. The six header chips: distinct, non-overlapping, independently hit-testable.
// ---------------------------------------------------------------------------
//
// The glyphs themselves are pixels and not worth asserting on, but the GEOMETRY is: six drawn chips
// hit-tested by position means one chip creeping over another silently steals its clicks, and the
// header only has ~220 px to lay them out in.
TEST(PianoRollHeaderButtonTest, AllSixChipsAreDistinctNonOverlappingAndInReadingOrder) {
    PianoRollFixture f;
    const std::vector<std::pair<const char*, juce::Rectangle<int>>> chips{
        {"Clips", f.roll.getBackButtonBounds()},
        {"Quantise", f.roll.getQuantiseButtonBounds()},
        {"QuantiseLength", f.roll.getQuantiseLengthButtonBounds()},
        {"QuantisePitches", f.roll.getQuantisePitchButtonBounds()},
        {"Groove", f.roll.getHeaderChipBounds(PianoRollComponent::HeaderButtonId::Groove)},
        {"Scale", f.roll.getScaleButtonBounds()},
        {"ScaleFilter", f.roll.getScaleFilterButtonBounds()},
    };

    for (const auto& [name, rect] : chips) {
        EXPECT_FALSE(rect.isEmpty()) << name;
        EXPECT_GE(rect.getY(), 0) << name;
        EXPECT_LE(rect.getBottom(), PianoRollComponent::kToolbarHeight) << name << " must stay inside the toolbar row";
    }

    for (size_t i = 0; i + 1 < chips.size(); ++i) {
        EXPECT_LT(chips[i].second.getRight(), chips[i + 1].second.getX())
            << chips[i].first << " overlaps or touches " << chips[i + 1].first;
    }

    // Each chip resolves to its OWN hover id — the same seam paintHeader's lit rect reads, so a
    // mismatch here would mean the drawn wash and the clickable area had drifted apart.
    const std::vector<std::pair<PianoRollComponent::HeaderButtonId, juce::Rectangle<int>>> ids{
        {PianoRollComponent::HeaderButtonId::Back, f.roll.getBackButtonBounds()},
        {PianoRollComponent::HeaderButtonId::Quantise, f.roll.getQuantiseButtonBounds()},
        {PianoRollComponent::HeaderButtonId::QuantiseLength, f.roll.getQuantiseLengthButtonBounds()},
        {PianoRollComponent::HeaderButtonId::QuantisePitches, f.roll.getQuantisePitchButtonBounds()},
        {PianoRollComponent::HeaderButtonId::Groove,
         f.roll.getHeaderChipBounds(PianoRollComponent::HeaderButtonId::Groove)},
        {PianoRollComponent::HeaderButtonId::Scale, f.roll.getScaleButtonBounds()},
        {PianoRollComponent::HeaderButtonId::ScaleFilter, f.roll.getScaleFilterButtonBounds()},
    };
    for (const auto& [id, rect] : ids) {
        f.roll.mouseMove(hover(f.roll, centreOf(rect)));
        EXPECT_TRUE(f.roll.isHeaderButtonHoveredForTest(id)) << "chip id " << (int)id;
    }

    // And every one of them carries a tooltip except Back (an unlabelled arrow needs none).
    for (const auto& [id, rect] : ids) {
        if (id == PianoRollComponent::HeaderButtonId::Back)
            continue;
        EXPECT_FALSE(f.roll.getTooltipFor(rect.getCentre()).isEmpty()) << "chip id " << (int)id;
    }
}

// Stale-layout guard (kind layout-stale-after-theme-switch): the "Set" caption is as wide as its words in the theme's
// type size, so a live switch from one built-in theme to every other keeps the token gap before the value box.
TEST(PianoRollHeaderChipsTest, ASwitchToAnyOtherThemeKeepsTheSetCaptionGap) {
    juce::MessageManager::getInstance();
    const auto themes = synth::theme::builtInThemes();
    for (const auto& from : themes) {
        for (const auto& to : themes) {
            synth::theme::AppLookAndFeel laf;
            laf.applyTheme(from);
            TimelineViewState state;
            PianoRollComponent roll{state};
            roll.setLookAndFeel(&laf);
            roll.setSize(1400, 300);
            laf.applyTheme(to);
            roll.sendLookAndFeelChange();
            const auto font =
                juce::Font(juce::Font::getDefaultMonospacedFontName(), to.type.value + 1.0f, juce::Font::plain);
            const auto caption = roll.getVelocityCaptionBounds();
            ASSERT_FALSE(caption.isEmpty());
            const int textRight = caption.getX() + juce::GlyphArrangement::getStringWidthInt(font, "Set");
            EXPECT_EQ(roll.getVelocityValueBox().getX() - textRight, to.metrics.captionGap)
                << "after " << from.name.toStdString() << " to " << to.name.toStdString();
            roll.setLookAndFeel(nullptr);
        }
    }
}

// ============================================================================
// Groove chip: quantise with swing, timing drift or another clip's feel (selection-else-all, one undo step, the
// clip's own swing and humanise fields untouched), its name, tooltip, key and real mouse path.
// ============================================================================

namespace {
struct GrooveFixture : PianoRollFixture {
    ClipId clip;
    std::vector<NoteId> notes;

    // Straight eighths over two beats (0, 0.5, 1, 1.5), the roll on a 1/8 grid.
    GrooveFixture() {
        state.snap = TimelineViewState::Snap::Eighth;
        const auto track = doc.addTrack(TrackKind::Midi, "Track 1");
        clip = doc.addClip(track, 0.0, 4.0, "Straight");
        for (const double start : {0.0, 0.5, 1.0, 1.5})
            notes.push_back(doc.addNote(clip, makeNote(start, 60, 0.25)));
        open(clip);
    }
    double start(int i) const { return doc.getNote(notes[(size_t)i])->startBeat; }
};
} // namespace

TEST(PianoRollGrooveTest, SwingSixtyPercentPushesTheOffBeatsLaterAndLeavesTheOnBeats) {
    GrooveFixture f;
    EXPECT_TRUE(f.roll.performGroove(60.0, 0.0));
    EXPECT_DOUBLE_EQ(f.start(0), 0.0);
    EXPECT_NEAR(f.start(1), 0.65, 1e-9);
    EXPECT_DOUBLE_EQ(f.start(2), 1.0);
    EXPECT_NEAR(f.start(3), 1.65, 1e-9);
}

TEST(PianoRollGrooveTest, EightsOnASixteenthGridStayPutBecauseTheyAllSitOnEvenSteps) {
    GrooveFixture f;
    f.state.snap = TimelineViewState::Snap::Sixteenth;
    EXPECT_FALSE(f.roll.performGroove(100.0, 0.0));
    EXPECT_DOUBLE_EQ(f.start(1), 0.5);
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(PianoRollGrooveTest, OneUndoStepPutsEveryNoteBackAndRedoSwingsThemAgain) {
    GrooveFixture f;
    f.roll.performGroove(60.0, 0.0);
    ASSERT_TRUE(f.undo.canUndo());
    f.undo.undo();
    for (int i = 0; i < 4; ++i)
        EXPECT_DOUBLE_EQ(f.start(i), 0.5 * i);
    f.undo.redo();
    EXPECT_NEAR(f.start(1), 0.65, 1e-9);
}

TEST(PianoRollGrooveTest, OnlyTheSelectedNotesMoveWhenThereIsASelection) {
    GrooveFixture f;
    f.roll.getSelectionForTest().setSelection({f.notes[1]});
    f.roll.performGroove(60.0, 0.0);
    EXPECT_NEAR(f.start(1), 0.65, 1e-9);
    EXPECT_DOUBLE_EQ(f.start(3), 1.5);
}

TEST(PianoRollGrooveTest, TheClipsOwnSwingAndHumaniseFieldsAreNeverWritten) {
    GrooveFixture f;
    f.roll.performGroove(100.0, 100.0);
    const auto* clip = f.doc.getClip(f.clip);
    EXPECT_DOUBLE_EQ(clip->swing, synth::Clip::kStraightSwing);
    EXPECT_DOUBLE_EQ(clip->humanise, 0.0);
}

TEST(PianoRollGrooveTest, TimingDriftMovesNotesSmallAmountsAndEveryPressDrawsNewOnes) {
    GrooveFixture f;
    f.roll.setHumanizeRandomSeed(5);
    f.roll.performGroove(0.0, 100.0);
    std::vector<double> first;
    for (int i = 0; i < 4; ++i) {
        first.push_back(f.start(i));
        EXPECT_NEAR(f.start(i), 0.5 * i, 0.08 * 0.5 + 1e-9) << "within 8% of a grid step";
    }
    EXPECT_TRUE(f.undo.canUndo());
    f.roll.performGroove(0.0, 100.0);
    bool anyDiffers = false;
    for (int i = 0; i < 4; ++i)
        anyDiffers = anyDiffers || f.start(i) != first[(size_t)i];
    EXPECT_TRUE(anyDiffers) << "a second press re-snaps and draws fresh drift, never a dead item";
}

TEST(PianoRollGrooveTest, ASeededSourceGivesTheSameDriftEveryTime) {
    std::vector<double> runs[2];
    for (auto& run : runs) {
        GrooveFixture f;
        f.roll.setHumanizeRandomSeed(11);
        f.roll.performGroove(0.0, 50.0);
        for (int i = 0; i < 4; ++i)
            run.push_back(f.start(i));
    }
    EXPECT_EQ(runs[0], runs[1]);
}

TEST(PianoRollGrooveTest, FeelOfAnotherClipCopiesItsOffsetsPerGridSlot) {
    GrooveFixture f;
    const auto track = f.doc.getTracks().front().id;
    const auto shuffle = f.doc.addClip(track, 8.0, 2.0, "Shuffle");
    for (const double start : {0.0, 0.6, 1.0, 1.7})
        f.doc.addNote(shuffle, makeNote(start, 60, 0.25));
    f.roll.performGroove(0.0, 0.0, shuffle);
    EXPECT_DOUBLE_EQ(f.start(0), 0.0);
    EXPECT_NEAR(f.start(1), 0.6, 1e-9);
    EXPECT_DOUBLE_EQ(f.start(2), 1.0);
    EXPECT_NEAR(f.start(3), 1.7, 1e-9);
    f.undo.undo();
    EXPECT_DOUBLE_EQ(f.start(1), 0.5);
}

TEST(PianoRollGrooveTest, DoesNothingOnAnEmptyClipOrWithoutAGrid) {
    PianoRollFixture f;
    const auto track = f.doc.addTrack(TrackKind::Midi, "Track 1");
    const auto clip = f.doc.addClip(track, 0.0, 4.0, "Empty");
    f.open(clip);
    EXPECT_FALSE(f.roll.performGroove(60.0, 0.0));
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(PianoRollGrooveTest, TheChipHasAnAccessibleNameATooltipAndShiftQOpensItsMenu) {
    GrooveFixture f;
    auto* button = f.roll.getHeaderChipButtonForTest(PianoRollComponent::HeaderButtonId::Groove);
    ASSERT_NE(button, nullptr);
    EXPECT_EQ(button->getTitle(), "Quantize with groove");
    EXPECT_EQ(button->getComponentID(), "pianoRollGrooveChip");
    const auto tooltip =
        f.roll.getTooltipFor(f.roll.getHeaderChipBounds(PianoRollComponent::HeaderButtonId::Groove).getCentre());
    EXPECT_TRUE(tooltip.startsWith("Quantize with groove (")) << tooltip;
    EXPECT_FALSE(f.roll.getHeaderChipBounds(PianoRollComponent::HeaderButtonId::Groove)
                     .intersects(f.roll.getScaleButtonBounds()));
    EXPECT_FALSE(f.roll.getHeaderChipBounds(PianoRollComponent::HeaderButtonId::Groove)
                     .intersects(f.roll.getQuantisePitchButtonBounds()));
}

// The real mouse path: a click on the chip (not a direct call) opens the menu.
TEST(PianoRollGrooveTest, AClickOnTheChipOpensTheMenuAndShiftQDoesToo) {
    GrooveFixture f;
    const auto chip = f.roll.getHeaderChipBounds(PianoRollComponent::HeaderButtonId::Groove);
    ASSERT_FALSE(chip.isEmpty());
    // A real PopupMenu segfaults on a display-less Linux runner while it looks for a screen to place itself on (the
    // velocity chip's test avoids a click for the same reason), and aborts under the ASAN job's Xvfb.
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr || nativeWindowsAbortHere()) {
        EXPECT_NE(f.roll.getHeaderChipButtonForTest(PianoRollComponent::HeaderButtonId::Groove), nullptr);
        return;
    }
    const auto modal = [] { return juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0; };
    f.roll.mouseDown(leftClick(f.roll, centreOf(chip)));
    // A menu closes itself where this process is not the foreground one (Windows CI): only a menu that opened is
    // judged.
    if (synth::test::waitUntil(modal, 500)) {
        juce::PopupMenu::dismissAllActiveMenus();
        synth::test::waitUntil([&] { return !modal(); }, 500);
        EXPECT_TRUE(f.roll.keyPressed(juce::KeyPress('q', juce::ModifierKeys::shiftModifier, 0)));
        EXPECT_TRUE(synth::test::waitUntil(modal, 500));
        juce::PopupMenu::dismissAllActiveMenus();
    }
    SUCCEED();
}

namespace {
struct GrooveMenuSpy {
    int shown = 0;
    int selectedId = -1;
    juce::StringArray rows;
    juce::String headerText;
    bool firstRowIsSelectable = false;
    explicit GrooveMenuSpy(PianoRollComponent& roll) {
        roll.grooveMenuHookForTest = [this](const juce::PopupMenu& menu, int id) {
            ++shown;
            selectedId = id;
            juce::PopupMenu::MenuItemIterator it(menu);
            bool first = true;
            while (it.next()) {
                const auto& item = it.getItem();
                if (item.isSectionHeader) {
                    headerText = item.text;
                    continue;
                }
                rows.add(item.text);
                if (first)
                    firstRowIsSelectable = item.itemID != 0 && item.subMenu != nullptr;
                first = false;
            }
        };
    }
};
} // namespace

// Regression test for FRO2873: Shift+Q opened a bare menu with no sign of what the key did.
TEST(PianoRollGrooveTest, ShiftQFlashesTheChipAndOpensAMenuHeadedGrooveWithItsFirstRowHighlighted) {
    GrooveFixture f;
    GrooveMenuSpy spy(f.roll);
    EXPECT_FALSE(f.roll.isGrooveFlashingForTest());
    EXPECT_TRUE(f.roll.keyPressed(juce::KeyPress('q', juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_TRUE(f.roll.isGrooveFlashingForTest()) << "the chip lights briefly, like Q and Alt+Q's";
    ASSERT_EQ(spy.shown, 1);
    EXPECT_EQ(spy.headerText, "Groove");
    ASSERT_GE(spy.rows.size(), 3);
    EXPECT_EQ(spy.rows[0], "Swing");
    EXPECT_TRUE(spy.firstRowIsSelectable);
    EXPECT_NE(spy.selectedId, 0) << "opened by key: the first row is highlighted for the arrow keys";
}

TEST(PianoRollGrooveTest, AClickOnTheChipOpensTheSameMenuWithNothingHighlighted) {
    GrooveFixture f;
    GrooveMenuSpy spy(f.roll);
    auto* chip = f.roll.getHeaderChipButtonForTest(PianoRollComponent::HeaderButtonId::Groove);
    ASSERT_NE(chip, nullptr);
    ASSERT_TRUE(chip->onClick != nullptr);
    chip->onClick();
    ASSERT_EQ(spy.shown, 1);
    EXPECT_EQ(spy.headerText, "Groove");
    EXPECT_EQ(spy.selectedId, 0) << "a mouse press leaves the highlight to the pointer";
    EXPECT_TRUE(f.roll.isGrooveFlashingForTest());
}

// Regression test for FRO2873: with nothing to groove the key was swallowed and nothing happened.
TEST(PianoRollGrooveTest, WithNothingToGrooveTheKeySaysWhyInAToastInsteadOfDoingNothing) {
    PianoRollFixture f;
    const auto track = f.doc.addTrack(TrackKind::Midi, "Track 1");
    const auto clip = f.doc.addClip(track, 0.0, 4.0, "Empty");
    f.open(clip);
    GrooveMenuSpy spy(f.roll);
    juce::StringArray said;
    f.roll.onClipHeldBySection = [&](const juce::String& message) { said.add(message); };
    EXPECT_TRUE(f.roll.keyPressed(juce::KeyPress('q', juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_EQ(spy.shown, 0) << "no menu to open";
    ASSERT_EQ(said.size(), 1);
    EXPECT_TRUE(said[0].containsIgnoreCase("no notes")) << said[0];
    EXPECT_TRUE(f.roll.isGrooveFlashingForTest());
}
