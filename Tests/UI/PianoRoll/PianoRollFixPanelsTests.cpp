// Concern: the fixes behind the piano roll's Functions chip (menu rows, Quantise amount, Back to original take) and the
// Scale panel's "Keys that fit these notes".

#include "PianoRollFixesFixture.h"

#include "../../TestWait.h"
#include "PianoRollPanelSoundFixture.h"
#include "UI/PianoRoll/Fixes/FittingKeysList.h"
#include "UI/PianoRoll/Fixes/QuantiseAmountPanel.h"
#include "UI/PianoRoll/PreviewSoundRow.h"
#include "UI/PianoRoll/SoundPreview.h"

namespace {
juce::PopupMenu::Item rowOf(OfferFixture& t, int id) {
    juce::PopupMenu menu;
    t.fixes().addMenuRows(menu);
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().itemID == id)
            return it.getItem();
    return {};
}

synth::ui::QuantiseAmountPanel& panelIn(KeepPopover& keep) {
    return dynamic_cast<synth::ui::QuantiseAmountPanel&>(*keep.content);
}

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
    EXPECT_EQ(panelIn(keep).gridTextForTest(), "1/8");
    EXPECT_EQ(panelIn(keep).amountPercent(), 100);
    EXPECT_FALSE(t.fixes().lights().ghosts().empty()) << "the first dashes show as it opens";
    panelIn(keep).setAmountPercent(60);
    const auto ghosts = t.fixes().lights().ghosts();
    panelIn(keep).apply();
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
    EXPECT_EQ(panelIn(keep).amountPercent(), 60) << "a take remembers its amount";
}

TEST(PianoRollFixPanels, QuantiseAmountIsHeardBeforeItIsMadeAndSharesTheGroovePanelsSwitch) {
    KeepPopover keep;
    OfferFixture t;
    PublishedTimeline engine{t.f.roll, t.f.doc};
    const auto own = engine.starts();
    ASSERT_TRUE(t.fixes().pickMenuRow(PianoRollFixes::kAmountRow));
    EXPECT_NE(engine.starts(), own);
    EXPECT_TRUE(engine.looping);
    panelIn(keep).setAmountPercent(0);
    EXPECT_TRUE(synth::test::waitUntil([&] { return engine.starts() == own; })) << "0% is the clip as it is";
    panelIn(keep).setAmountPercent(60);
    EXPECT_TRUE(synth::test::waitUntil([&] { return engine.starts() != own; }));
    const auto heard = engine.starts();
    EXPECT_FALSE(t.f.undo.canUndo());
    panelIn(keep).apply();
    EXPECT_TRUE(engine.trying.expired());
    EXPECT_FALSE(engine.looping);
    engine.publish();
    EXPECT_EQ(engine.starts(), heard);
    t.undo();
    engine.publish();
    EXPECT_EQ(engine.starts(), own);
    keep.content.reset();

    ASSERT_TRUE(t.fixes().pickMenuRow(PianoRollFixes::kAmountRow));
    panelIn(keep).soundRowForTest().switchButton().setToggleState(false, juce::sendNotificationSync);
    EXPECT_EQ(engine.starts(), own);
    EXPECT_FALSE(t.fixes().lights().ghosts().empty()) << "the dashes stay";
    keep.content.reset();
    ASSERT_TRUE(t.f.roll.showGroovePanel());
    EXPECT_FALSE(dynamic_cast<synth::ui::GroovePanel&>(*keep.content).soundRowForTest().isOn());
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
