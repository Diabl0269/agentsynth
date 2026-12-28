// Concern: the fixes behind the piano roll's Functions chip (menu rows, Quantise amount, Back to original take) and the
// Scale panel's "Keys that fit these notes".

#include "PianoRollFixesFixture.h"

#include "UI/Layout/PopupHost.h"
#include "UI/PianoRoll/Fixes/FittingKeysList.h"
#include "UI/PianoRoll/Fixes/QuantiseAmountPanel.h"

namespace {
juce::PopupMenu::Item rowOf(OfferFixture& t, int id) {
    juce::PopupMenu menu;
    t.fixes().addMenuRows(menu);
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().itemID == id)
            return it.getItem();
    return {};
}

// Takes the place of the popover window: keeps the content a launch opened.
struct KeepPopover {
    KeepPopover() {
        synth::ui::test_hooks::popoverLauncherForTest() = [this](std::unique_ptr<juce::Component> c,
                                                                 juce::Rectangle<int>) {
            content = std::move(c);
            return nullptr;
        };
    }
    ~KeepPopover() { synth::ui::test_hooks::popoverLauncherForTest() = nullptr; }
    synth::ui::QuantiseAmountPanel& panel() { return dynamic_cast<synth::ui::QuantiseAmountPanel&>(*content); }
    std::unique_ptr<juce::Component> content;
};

int pitchAt(const OfferFixture& t, double beat) {
    for (const auto& note : t.clipNow().notes)
        if (std::abs(note.startBeat - beat) < 0.02)
            return note.pitch;
    return -1;
}
} // namespace

TEST(PianoRollFixPanels, TheFunctionsRowsCountWhatTheyWouldFixAndDimWhenThereIsNothing) {
    OfferFixture t; // no offer: the rows are in the menu at any time
    EXPECT_EQ(rowOf(t, PianoRollFixes::kCleanUpRow).text, "Clean up short notes, suggested, 1 note");
    EXPECT_EQ(rowOf(t, PianoRollFixes::kOctavesRow).text, "Fix octave jumps, suggested, 1 note");
    EXPECT_FALSE(rowOf(t, PianoRollFixes::kOriginalRow).isEnabled) << "it is the original";
    const auto notes = t.notes().size();
    EXPECT_TRUE(t.fixes().pickMenuRow(PianoRollFixes::kCleanUpRow));
    EXPECT_EQ(t.notes().size(), notes - 1);
    EXPECT_FALSE(rowOf(t, PianoRollFixes::kCleanUpRow).isEnabled);
    EXPECT_TRUE(rowOf(t, PianoRollFixes::kOriginalRow).isEnabled);
    EXPECT_FALSE(t.fixes().pickMenuRow(3)) << "the old rows are not ours";
}

TEST(PianoRollFixPanels, FixingOctavesBringsTheHighNoteDown) {
    OfferFixture t;
    EXPECT_EQ(pitchAt(t, 3.56), 76);
    t.fixes().pickMenuRow(PianoRollFixes::kOctavesRow);
    EXPECT_EQ(pitchAt(t, 3.56), 64);
    t.undo();
    EXPECT_EQ(pitchAt(t, 3.56), 76);
}

TEST(PianoRollFixPanels, BackToOriginalReturnsEverySungNoteInOneUndoStepEvenWithNoNotesLeft) {
    OfferFixture t;
    const auto sung = t.notes();
    t.fixes().pickMenuRow(PianoRollFixes::kCleanUpRow);
    for (const auto& note : t.notes())
        t.f.doc.removeNote(note.id);
    t.f.roll.refreshFromDoc();
    ASSERT_TRUE(t.notes().empty());
    EXPECT_TRUE(rowOf(t, PianoRollFixes::kOriginalRow).isEnabled);
    t.fixes().pickMenuRow(PianoRollFixes::kOriginalRow);
    ASSERT_EQ(t.notes().size(), sung.size());
    for (std::size_t i = 0; i < sung.size(); ++i)
        EXPECT_EQ(pitchAt(t, sung[i].startBeat), sung[i].pitch);
    t.undo();
    EXPECT_TRUE(t.notes().empty());
}

TEST(PianoRollFixPanels, AFixSaysHowManyHandEditedNotesItLeftAlone) {
    OfferFixture t;
    t.offer();
    const auto first = t.notes().front();
    t.f.doc.moveNote(first.id, first.startBeat + 0.11, first.pitch);
    t.f.roll.refreshFromDoc();
    t.click(Chip::Quantise);
    EXPECT_DOUBLE_EQ(t.f.doc.getNote(first.id)->startBeat, first.startBeat + 0.11);
    EXPECT_EQ(t.fixes().noteText(), "1 note you edited stays as it is");
}

TEST(PianoRollFixPanels, QuantiseAmountPreviewsAndAppliesTheSameNotes) {
    KeepPopover keep;
    OfferFixture t;
    const auto before = t.notes();
    ASSERT_TRUE(t.fixes().pickMenuRow(PianoRollFixes::kAmountRow));
    ASSERT_NE(keep.content, nullptr);
    EXPECT_EQ(keep.panel().gridTextForTest(), "1/8");
    EXPECT_EQ(keep.panel().amountPercent(), 100);
    EXPECT_FALSE(t.fixes().lights().ghosts().empty()) << "the first dashes show as it opens";
    keep.panel().setAmountPercent(60);
    const auto ghosts = t.fixes().lights().ghosts();
    keep.panel().apply();
    const auto after = t.notes();
    ASSERT_EQ(after.size(), before.size());
    for (std::size_t i = 0; i < after.size(); ++i)
        if (after[i].startBeat != before[i].startBeat) {
            const synth::ui::FixGhost landed{after[i].startBeat, after[i].lengthBeats, after[i].pitch, false};
            EXPECT_NE(std::find(ghosts.begin(), ghosts.end(), landed), ghosts.end()) << i;
            const double toGrid = std::round(before[i].startBeat * 2.0) / 2.0 - before[i].startBeat;
            EXPECT_NEAR(after[i].startBeat - before[i].startBeat, 0.6 * toGrid, 1.0e-6) << i;
        }
    keep.content.reset();
    EXPECT_TRUE(t.fixes().lights().ghosts().empty());
    t.fixes().pickMenuRow(PianoRollFixes::kAmountRow);
    EXPECT_EQ(keep.panel().amountPercent(), 60) << "a take remembers its amount";
}

TEST(PianoRollFixPanels, AClipWithNoKeyIsOfferedTheKeysThatFitAndAPickLightsFit) {
    OfferFixture t(false);
    auto& panel = t.f.roll.getScaleAssistPanel();
    EXPECT_FALSE(panel.areFittingKeysShown());
    t.offer();
    EXPECT_EQ(t.lit(), (std::vector<bool>{true, false, true, true}));
    ASSERT_TRUE(panel.areFittingKeysShown());
    auto& keys = panel.getFittingKeys();
    ASSERT_GE(keys.rowCount(), 3);
    const auto fitting = [&](int row) {
        return keys.rowForTest(row).getTitle().fromLastOccurrenceOf(", ", false, false).getIntValue();
    };
    ASSERT_GT(fitting(0), 0);
    for (int row = 1; row < keys.rowCount(); ++row)
        EXPECT_LE(fitting(row), fitting(row - 1)) << "the list is in the order of the counts it shows";
    keys.rowForTest(0).onClick();
    ASSERT_TRUE(t.clipNow().scale.has_value());
    EXPECT_FALSE(t.fixes().isLit(Chip::Scale));
    EXPECT_TRUE(t.fixes().isLit(Chip::QuantisePitches));
    EXPECT_TRUE(panel.areFittingKeysShown()) << "the pick can still become the song's key";
    const auto picked = *t.clipNow().scale;
    keys.useForSongButton().onClick();
    EXPECT_TRUE(synth::sameKey(t.transport.getDocumentState().songKey, picked));
    EXPECT_FALSE(panel.areFittingKeysShown());
}

TEST(PianoRollFixPanels, TheKeysTakeRoomInTheScalePanelOnlyWhileTheyShow) {
    OfferFixture t(false);
    auto& panel = t.f.roll.getScaleAssistPanel();
    panel.setSize(170, 600);
    const int before = panel.getContentNaturalHeightForTest();
    const int top = panel.getCustomScalesButton().getY();
    t.offer();
    EXPECT_EQ(panel.getContentNaturalHeightForTest(), before + panel.keysBlockHeight());
    EXPECT_EQ(panel.getCustomScalesButton().getY(), top + panel.keysBlockHeight());
    EXPECT_LE(panel.getFittingKeys().getBottom(), panel.getCustomScalesButton().getY());
    EXPECT_TRUE(panel.getPaneKeysForTest().isAttachedTo(panel.getFittingKeys().rowForTest(0)));
    EXPECT_TRUE(panel.getPaneKeysForTest().isAttachedTo(panel.getFittingKeys().useForSongButton()));
    t.f.roll.closeRoll();
    EXPECT_EQ(panel.getContentNaturalHeightForTest(), before);
}

TEST(PianoRollFixPanels, ASongKeySetElsewhereMovesTheLightFromScaleToFit) {
    OfferFixture t(false);
    t.offer();
    t.transport.setSongKey(synth::test::kAMinor);
    t.f.roll.refreshSongKey(); // the app's transport poll
    EXPECT_FALSE(t.fixes().isLit(Chip::Scale));
    EXPECT_TRUE(t.fixes().isLit(Chip::QuantisePitches));
}
