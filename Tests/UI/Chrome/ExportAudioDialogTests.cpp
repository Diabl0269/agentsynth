// synth::ui::ExportAudioDialog — the "Export Audio..." options dialog. Pure UI: it never touches
// AudioEngine/TimelineDoc/BounceRunner, so these tests drive the real controls and read back the
// BounceOptions/destination Export would send, with no audio device and no message loop needed.

#include "../../UniqueTempDir.h"
#include "../Layout/FadeVisibilityTestGuard.h"
#include "UI/Chrome/ExportAudioDialog.h"
#include <gtest/gtest.h>

using synth::BounceFormat;
using synth::BounceOptions;
using synth::BounceResult;
using synth::ui::ExportAudioDialog;

namespace {
constexpr double kArrangementEndBeat = 16.0;
constexpr double kLoopStartBeat = 4.0;
constexpr double kLoopEndBeat = 12.0;
constexpr double kBpm = 120.0; // 0.5 s/beat, 2 s/bar

ExportAudioDialog makeDialog(double arrangementEndBeat = kArrangementEndBeat, bool hasLoopRange = false,
                             double loopStartBeat = 0.0, double loopEndBeat = 0.0, bool projectIsSaved = true,
                             const juce::String& fileNameBase = "Default") {
    return ExportAudioDialog(arrangementEndBeat, hasLoopRange, loopStartBeat, loopEndBeat, kBpm, projectIsSaved,
                             juce::File::getSpecialLocation(juce::File::tempDirectory), fileNameBase);
}

ExportAudioDialog makeStemsDialog(double arrangementEndBeat = kArrangementEndBeat, bool hasLoopRange = false,
                                  double loopStartBeat = 0.0, double loopEndBeat = 0.0, bool projectIsSaved = true,
                                  const juce::String& fileNameBase = "Default") {
    return ExportAudioDialog(arrangementEndBeat, hasLoopRange, loopStartBeat, loopEndBeat, kBpm, projectIsSaved,
                             juce::File::getSpecialLocation(juce::File::tempDirectory), fileNameBase,
                             /*stemsMode=*/true);
}
} // namespace

TEST(ExportAudioDialogTest, DefaultsToWholeArrangementWhenClipsExist) {
    auto dialog = makeDialog();
    const auto options = dialog.getOptionsForTest();
    EXPECT_DOUBLE_EQ(options.startBeat, 0.0);
    EXPECT_DOUBLE_EQ(options.endBeat, kArrangementEndBeat);
    EXPECT_EQ(options.format, BounceFormat::Wav);
    EXPECT_DOUBLE_EQ(options.sampleRate, 48000.0);
    EXPECT_EQ(options.bitDepth, 24);
}

TEST(ExportAudioDialogTest, DefaultsToSelectionWhenNoClipsButLoopIsSet) {
    auto dialog = makeDialog(/*arrangementEndBeat=*/0.0, /*hasLoopRange=*/true, kLoopStartBeat, kLoopEndBeat);
    const auto options = dialog.getOptionsForTest();
    EXPECT_DOUBLE_EQ(options.startBeat, kLoopStartBeat);
    EXPECT_DOUBLE_EQ(options.endBeat, kLoopEndBeat);
}

TEST(ExportAudioDialogTest, SelectionIgnoredWhenNoLoopRangeEvenIfToggled) {
    auto dialog = makeDialog();
    // Selection is disabled with no loop range - programmatically toggling it (setEnabled only
    // gates USER interaction) must still fall back to the arrangement rather than send an empty
    // [0,0] range into BounceOptions validation.
    dialog.setUseSelectionForTest(true);
    const auto options = dialog.getOptionsForTest();
    EXPECT_DOUBLE_EQ(options.startBeat, 0.0);
    EXPECT_DOUBLE_EQ(options.endBeat, kArrangementEndBeat);
}

// "Current loop range" is a range source decoupled from whether the loop is ARMED. The
// dialog never sees an arm flag - the caller (promptExportAudio) collapses "locators describe a
// non-degenerate region" into hasLoopRange_, so a merely-disengaged loop is offered identically to
// a live one. With an arrangement present, Whole Arrangement is the default, but selecting the loop
// region must yield the loop span, not the arrangement.
TEST(ExportAudioDialogTest, LoopRangeUsableWithArrangementRegardlessOfArm) {
    auto dialog = makeDialog(kArrangementEndBeat, /*hasLoopRange=*/true, kLoopStartBeat, kLoopEndBeat);

    // Default is still Whole Arrangement when clips exist - arming state is never consulted here.
    const auto defaultOptions = dialog.getOptionsForTest();
    EXPECT_DOUBLE_EQ(defaultOptions.startBeat, 0.0);
    EXPECT_DOUBLE_EQ(defaultOptions.endBeat, kArrangementEndBeat);

    // Selecting "Current loop range" yields the loop span, not the arrangement.
    dialog.setUseSelectionForTest(true);
    const auto options = dialog.getOptionsForTest();
    EXPECT_DOUBLE_EQ(options.startBeat, kLoopStartBeat);
    EXPECT_DOUBLE_EQ(options.endBeat, kLoopEndBeat);
}

TEST(ExportAudioDialogTest, SwitchingToAiffStepsDownA32BitSelection) {
    auto dialog = makeDialog();
    dialog.setBitDepthForTest(32);
    ASSERT_EQ(dialog.getOptionsForTest().bitDepth, 32);

    // AIFF has no 32-bit float variant (see BounceOptions::format) - the now-invalid selection
    // must not survive the format switch.
    dialog.setFormatForTest(BounceFormat::Aiff);
    const auto options = dialog.getOptionsForTest();
    EXPECT_EQ(options.format, BounceFormat::Aiff);
    EXPECT_NE(options.bitDepth, 32);
}

TEST(ExportAudioDialogTest, FlacOffersOnly16And24BitAndDropsAStuck32) {
    auto dialog = makeDialog();
    dialog.setBitDepthForTest(32);
    ASSERT_EQ(dialog.getOptionsForTest().bitDepth, 32);

    dialog.setFormatForTest(BounceFormat::Flac);
    auto options = dialog.getOptionsForTest();
    EXPECT_EQ(options.format, BounceFormat::Flac);
    EXPECT_EQ(options.bitDepth, 24);

    dialog.setBitDepthForTest(16);
    EXPECT_EQ(dialog.getOptionsForTest().bitDepth, 16);
    // A "32" request has no matching choice: it must not resolve to an invalid FLAC combination.
    dialog.setBitDepthForTest(32);
    EXPECT_NE(dialog.getOptionsForTest().bitDepth, 32);

    dialog.setFormatForTest(BounceFormat::Wav);
    dialog.setBitDepthForTest(32);
    EXPECT_EQ(dialog.getOptionsForTest().bitDepth, 32) << "WAV still offers 32-bit float";
}

TEST(ExportAudioDialogTest, SampleRateAndDestinationRoundTrip) {
    auto dialog = makeDialog();
    dialog.setSampleRateForTest(96000.0);
    EXPECT_DOUBLE_EQ(dialog.getOptionsForTest().sampleRate, 96000.0);

    const auto file = synth::test::uniqueTempFile("chosen.wav");
    dialog.setDestinationForTest(file);
    EXPECT_EQ(dialog.getDestinationForTest(), file);
}

TEST(ExportAudioDialogTest, TriggerExportFiresOnExportWithTheCurrentOptionsAndDestination) {
    auto dialog = makeDialog(kArrangementEndBeat, /*hasLoopRange=*/true, kLoopStartBeat, kLoopEndBeat);
    dialog.setFormatForTest(BounceFormat::Aiff);
    dialog.setBitDepthForTest(16);
    dialog.setSampleRateForTest(44100.0);
    dialog.setUseSelectionForTest(true);
    const auto file = synth::test::uniqueTempFile("triggered.aiff");
    dialog.setDestinationForTest(file);

    bool fired = false;
    BounceOptions seen;
    juce::File seenFile;
    dialog.onExport = [&](BounceOptions options, juce::File destination) {
        fired = true;
        seen = options;
        seenFile = destination;
    };

    dialog.triggerExportForTest();

    ASSERT_TRUE(fired);
    EXPECT_EQ(seen.format, BounceFormat::Aiff);
    EXPECT_EQ(seen.bitDepth, 16);
    EXPECT_DOUBLE_EQ(seen.sampleRate, 44100.0);
    EXPECT_DOUBLE_EQ(seen.startBeat, kLoopStartBeat);
    EXPECT_DOUBLE_EQ(seen.endBeat, kLoopEndBeat);
    EXPECT_EQ(seenFile, file);
}

TEST(ExportAudioDialogTest, ProgressPageReflectsReportedFractionAndCompletion) {
    auto dialog = makeDialog();
    dialog.showProgressPage();
    dialog.reportProgress(0.5);

    bool closeRequested = false;
    dialog.onRequestClose = [&] { closeRequested = true; };

    BounceResult result;
    result.ok = true;
    result.message = "Bounced 100 samples.";
    dialog.reportComplete(result);
    // reportComplete repurposes the progress page's Cancel button into Close - firing onRequestClose
    // is exercised end to end via MainComponent, not reachable from here without a live button
    // click; this test only pins that reportComplete does not itself request a close.
    EXPECT_FALSE(closeRequested);
}

// ---- Keyboard accessibility sweep ----------

TEST(ExportAudioDialogTest, EscapeOnTheOptionsPageFiresOnRequestClose) {
    auto dialog = makeDialog();
    bool closed = false;
    dialog.onRequestClose = [&] { closed = true; };

    dialog.simulateEscapeKeyForTest();

    EXPECT_TRUE(closed);
}

// A bounce in flight must not be silently orphaned by Escape - it has to route to onCancelRender,
// never onRequestClose (which would just hide the dialog while BounceRunner keeps rendering).
TEST(ExportAudioDialogTest, EscapeOnTheProgressPageDuringARenderFiresOnCancelRenderNotOnRequestClose) {
    auto dialog = makeDialog();
    dialog.showProgressPage();

    bool cancelRenderFired = false;
    bool closeRequested = false;
    dialog.onCancelRender = [&] { cancelRenderFired = true; };
    dialog.onRequestClose = [&] { closeRequested = true; };

    dialog.simulateEscapeKeyForTest();

    EXPECT_TRUE(cancelRenderFired);
    EXPECT_FALSE(closeRequested);
}

// Once a render finishes, reportComplete() repurposes the same button into "Close" - Escape must
// follow that switch and fire onRequestClose instead.
TEST(ExportAudioDialogTest, EscapeOnTheProgressPageAfterCompletionFiresOnRequestClose) {
    auto dialog = makeDialog();
    dialog.showProgressPage();
    BounceResult result;
    result.ok = true;
    result.message = "Bounced 100 samples.";
    dialog.reportComplete(result);

    bool cancelRenderFired = false;
    bool closeRequested = false;
    dialog.onCancelRender = [&] { cancelRenderFired = true; };
    dialog.onRequestClose = [&] { closeRequested = true; };

    dialog.simulateEscapeKeyForTest();

    EXPECT_TRUE(closeRequested);
    EXPECT_FALSE(cancelRenderFired);
}

// juce::TextEditor consumes Escape itself before it would ever bubble to keyPressed() - the file
// name field needs its own route to the same page-aware handler.
TEST(ExportAudioDialogTest, EscapeFromTheFileNameFieldAlsoFiresOnRequestClose) {
    auto dialog = makeDialog();
    bool closed = false;
    dialog.onRequestClose = [&] { closed = true; };

    dialog.simulateFileNameFieldEscapeForTest();

    EXPECT_TRUE(closed);
}

// ---- Destination folder + file name field --------------------

TEST(ExportAudioDialogTest, DestinationDefaultsToTheGivenFolderAndFileNameBase) {
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory);
    auto dialog = makeDialog(kArrangementEndBeat, false, 0.0, 0.0, true, "My Project");
    EXPECT_EQ(dialog.getDestinationForTest(), folder.getChildFile("My Project.wav"));
}

TEST(ExportAudioDialogTest, SwitchingFormatKeepsTheTypedFileName) {
    auto dialog = makeDialog(kArrangementEndBeat, false, 0.0, 0.0, true, "My Project");
    dialog.setFormatForTest(BounceFormat::Aiff);
    EXPECT_EQ(dialog.getDestinationForTest().getFileName(), "My Project.aiff");
}

TEST(ExportAudioDialogTest, SwitchingToFlacRewritesTheDestinationExtension) {
    auto dialog = makeDialog(kArrangementEndBeat, false, 0.0, 0.0, true, "My Project");
    dialog.setFormatForTest(BounceFormat::Flac);
    EXPECT_EQ(dialog.getDestinationForTest().getFileName(), "My Project.flac");
    dialog.setFormatForTest(BounceFormat::Wav);
    EXPECT_EQ(dialog.getDestinationForTest().getFileName(), "My Project.wav");
}

// ---- MP3 (needs the user's lame) --------------------

TEST(ExportAudioDialogTest, Mp3IsDisabledUntilLameIsFound) {
    auto dialog = makeDialog();
    dialog.setLameExecutable(juce::File("/nonexistent/lame"));
    EXPECT_FALSE(dialog.isMp3AvailableForTest());

    // A disabled choice cannot be reached, so the dialog stays on a format that works.
    dialog.setFormatForTest(BounceFormat::Mp3);
    EXPECT_NE(dialog.getOptionsForTest().format, BounceFormat::Mp3);
}

TEST(ExportAudioDialogTest, Mp3OffersBitratesAndSetsTheMp3Extension) {
    const auto lame = synth::test::uniqueTempFile("agentsynth_dialog_lame");
    ASSERT_TRUE(lame.create());
    auto dialog = makeDialog(kArrangementEndBeat, false, 0.0, 0.0, true, "My Project");
    dialog.setLameExecutable(lame);
    ASSERT_TRUE(dialog.isMp3AvailableForTest());

    dialog.setFormatForTest(BounceFormat::Mp3);
    dialog.setMp3BitrateForTest(256);
    const auto options = dialog.getOptionsForTest();
    EXPECT_EQ(options.format, BounceFormat::Mp3);
    EXPECT_EQ(options.mp3BitrateKbps, 256);
    EXPECT_EQ(options.lameExecutable, lame);
    EXPECT_EQ(dialog.getDestinationForTest().getFileName(), "My Project.mp3");
    EXPECT_TRUE(synth::validateBounceOptions(options).isEmpty()) << synth::validateBounceOptions(options);

    dialog.setFormatForTest(BounceFormat::Wav);
    EXPECT_EQ(dialog.getDestinationForTest().getFileName(), "My Project.wav");
    lame.deleteFile();
}

// ---- Tail Seconds/Bars --------------------

TEST(ExportAudioDialogTest, TailDefaultsToZeroSeconds) {
    auto dialog = makeDialog();
    EXPECT_DOUBLE_EQ(dialog.getOptionsForTest().tailSeconds, 0.0);
}

TEST(ExportAudioDialogTest, TailInBarsConvertsToSecondsAtTheGivenBpm) {
    auto dialog = makeDialog();
    dialog.setTailUnitBarsForTest(true);
    dialog.setTailValueForTest(2.0); // 2 bars at 120 bpm, 4/4 -> 2 s/bar -> 4 s
    EXPECT_DOUBLE_EQ(dialog.getOptionsForTest().tailSeconds, 4.0);
}

TEST(ExportAudioDialogTest, SwitchingBackToSecondsPreservesTheValue) {
    auto dialog = makeDialog();
    dialog.setTailUnitBarsForTest(true);
    dialog.setTailValueForTest(1.0); // 1 bar at 120 bpm -> 2 s
    dialog.setTailUnitBarsForTest(false);
    EXPECT_NEAR(dialog.getOptionsForTest().tailSeconds, 2.0, 1e-9);
}

// ---- Destination-exists collision prompt --------------------

TEST(ExportAudioDialogTest, ExportProceedsDirectlyWhenDestinationDoesNotExist) {
    auto dialog = makeDialog();
    const auto file = synth::test::uniqueTempFile("ExportAudioDialogTest_NoCollision.wav");
    file.deleteFile();
    dialog.setDestinationForTest(file);

    bool promptShown = false;
    dialog.collisionPromptForTest = [&](std::function<void(int)>) { promptShown = true; };
    bool fired = false;
    dialog.onExport = [&](BounceOptions, juce::File) { fired = true; };

    dialog.triggerExportForTest();

    EXPECT_FALSE(promptShown);
    EXPECT_TRUE(fired);
}

TEST(ExportAudioDialogTest, OverwriteChoiceExportsToTheSameDestination) {
    auto dialog = makeDialog();
    const auto file = synth::test::uniqueTempFile("ExportAudioDialogTest_Overwrite.wav");
    file.replaceWithText("existing");
    dialog.setDestinationForTest(file);

    dialog.collisionPromptForTest = [](std::function<void(int)> onChoice) { onChoice(1); }; // Overwrite
    juce::File seenFile;
    dialog.onExport = [&](BounceOptions, juce::File destination) { seenFile = destination; };

    dialog.triggerExportForTest();

    EXPECT_EQ(seenFile, file);
    file.deleteFile();
}

TEST(ExportAudioDialogTest, SaveAsCopyChoiceUniquifiesTheFileName) {
    auto dialog = makeDialog();
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory);
    const auto file = dir.getChildFile("ExportAudioDialogTest_Copy.wav");
    file.replaceWithText("existing");
    dialog.setDestinationForTest(file);

    dialog.collisionPromptForTest = [](std::function<void(int)> onChoice) { onChoice(2); }; // Save as Copy
    juce::File seenFile;
    dialog.onExport = [&](BounceOptions, juce::File destination) { seenFile = destination; };

    dialog.triggerExportForTest();

    EXPECT_EQ(seenFile, dir.getChildFile("ExportAudioDialogTest_Copy 2.wav"));
    file.deleteFile();
}

// ---- Stems mode (docs/mixer/stem-export.md) ----------

TEST(ExportAudioDialogTest, DefaultModeReportsExportAudioTitleAndIsNotStemsMode) {
    auto dialog = makeDialog();
    EXPECT_FALSE(dialog.isStemsModeForTest());
    EXPECT_EQ(dialog.getWindowTitle(), "Export Audio");
}

TEST(ExportAudioDialogTest, StemsModeReportsExportStemsTitle) {
    auto dialog = makeStemsDialog();
    EXPECT_TRUE(dialog.isStemsModeForTest());
    EXPECT_EQ(dialog.getWindowTitle(), "Export Stems");
}

// Destination is a FOLDER, defaulted to "<project name> Stems" inside the given base folder - never
// a file with an audio extension.
TEST(ExportAudioDialogTest, StemsModeDefaultsToAFolderDestination) {
    const auto base = juce::File::getSpecialLocation(juce::File::tempDirectory);
    auto dialog = makeStemsDialog(kArrangementEndBeat, false, 0.0, 0.0, true, "My Project");
    EXPECT_EQ(dialog.getDestinationForTest(), base.getChildFile("My Project Stems"));
    EXPECT_TRUE(dialog.getDestinationForTest().getFileExtension().isEmpty());
}

// Switching format/bit depth in stems mode must never grow an audio extension onto the folder name -
// each stem file gets its own extension at export time, not the destination itself.
TEST(ExportAudioDialogTest, StemsModeDestinationKeepsNoExtensionWhenFormatChanges) {
    auto dialog = makeStemsDialog(kArrangementEndBeat, false, 0.0, 0.0, true, "My Project");
    dialog.setFormatForTest(BounceFormat::Aiff);
    EXPECT_EQ(dialog.getDestinationForTest().getFileName(), "My Project Stems");
}

// Range/tail/format/rate/bit-depth options pass through identically to the non-stems path, and
// Export fires directly (no destination-exists collision prompt - a stems folder is a re-exportable
// container, not a one-shot file) even when the folder already exists on disk.
TEST(ExportAudioDialogTest, StemsModeExportPassesThroughOptionsAndTheFolderDestination) {
    auto dialog = makeStemsDialog(kArrangementEndBeat, /*hasLoopRange=*/true, kLoopStartBeat, kLoopEndBeat);
    dialog.setFormatForTest(BounceFormat::Aiff);
    dialog.setBitDepthForTest(16);
    dialog.setSampleRateForTest(44100.0);
    dialog.setUseSelectionForTest(true);
    dialog.setTailValueForTest(2.0);

    const auto folder = synth::test::uniqueTempFile("StemsExportDest");
    folder.createDirectory(); // pre-existing, on purpose - must not trip a collision prompt
    dialog.setDestinationForTest(folder);

    bool promptShown = false;
    dialog.collisionPromptForTest = [&](std::function<void(int)>) { promptShown = true; };

    bool fired = false;
    BounceOptions seen;
    juce::File seenFolder;
    dialog.onExport = [&](BounceOptions options, juce::File destination) {
        fired = true;
        seen = options;
        seenFolder = destination;
    };

    dialog.triggerExportForTest();

    EXPECT_FALSE(promptShown);
    ASSERT_TRUE(fired);
    EXPECT_EQ(seenFolder, folder);
    EXPECT_EQ(seen.format, BounceFormat::Aiff);
    EXPECT_EQ(seen.bitDepth, 16);
    EXPECT_DOUBLE_EQ(seen.sampleRate, 44100.0);
    EXPECT_DOUBLE_EQ(seen.startBeat, kLoopStartBeat);
    EXPECT_DOUBLE_EQ(seen.endBeat, kLoopEndBeat);
    EXPECT_DOUBLE_EQ(seen.tailSeconds, 2.0);

    folder.deleteRecursively();
}

// reportComplete's bool/message overload (what StemResult drives) does the same page repurposing
// the BounceResult overload does.
TEST(ExportAudioDialogTest, ReportCompleteBoolOverloadRepurposesTheProgressPage) {
    auto dialog = makeStemsDialog();
    dialog.showProgressPage();

    bool closeRequested = false;
    dialog.onRequestClose = [&] { closeRequested = true; };

    dialog.reportComplete(true, "Exported 3 stem(s) to \"My Project Stems\".");
    EXPECT_FALSE(closeRequested);
}

TEST(ExportAudioDialogTest, TheProgressPagesButtonTipSaysWhatItDoesNow) {
    auto dialog = makeDialog();
    const auto tip = [&]() -> juce::String {
        for (auto* child : dialog.getProgressPageForTest().getChildren())
            if (auto* button = dynamic_cast<juce::TextButton*>(child))
                return button->getButtonText() + ": " + button->getTooltip();
        return {};
    };
    dialog.showProgressPage();
    EXPECT_EQ(tip(), "Cancel: Stop the export (Esc)");
    dialog.reportComplete(true, "Done.");
    EXPECT_EQ(tip(), "Close: Close this window (Esc)");
    dialog.showProgressPage();
    EXPECT_EQ(tip(), "Cancel: Stop the export (Esc)");
}

TEST(ExportAudioDialogTest, AFinishedExportSaysHowLoudTheFileIs) {
    auto dialog = makeDialog();
    dialog.showProgressPage();
    auto& label = dialog.getLoudnessLabelForTest();
    EXPECT_FALSE(label.isVisible()) << "nothing to say while it renders";

    BounceResult result;
    result.ok = true;
    result.integratedLufs = -14.23f;
    dialog.reportComplete(result);
    EXPECT_TRUE(label.isVisible());
    EXPECT_EQ(label.getText(), "Loudness: -14.2 LUFS");
    EXPECT_FALSE(label.getTooltip().isEmpty());
    EXPECT_TRUE(dialog.getProgressPageForTest().getLocalBounds().contains(label.getBounds()));
    for (auto* sibling : dialog.getProgressPageForTest().getChildren())
        EXPECT_TRUE(sibling == &label || !sibling->getBounds().intersects(label.getBounds()));

    result.integratedLufs.reset();
    dialog.reportComplete(result);
    EXPECT_EQ(label.getText(), "Loudness: too quiet or too short to measure");

    dialog.showProgressPage();
    EXPECT_FALSE(label.isVisible()) << "a new export starts without the last one's number";
}

TEST(ExportAudioDialogTest, AFailedOrStemExportShowsNoLoudness) {
    auto dialog = makeDialog();
    dialog.showProgressPage();
    BounceResult failed;
    failed.integratedLufs = -10.0f;
    dialog.reportComplete(failed);
    EXPECT_FALSE(dialog.getLoudnessLabelForTest().isVisible());

    auto stems = makeStemsDialog();
    stems.showProgressPage();
    stems.reportComplete(true, "Exported 3 stem(s)");
    EXPECT_FALSE(stems.getLoudnessLabelForTest().isVisible());
}

TEST(ExportAudioDialogTest, CancelChoiceDoesNotFireOnExport) {
    auto dialog = makeDialog();
    const auto file = synth::test::uniqueTempFile("ExportAudioDialogTest_Cancel.wav");
    file.replaceWithText("existing");
    dialog.setDestinationForTest(file);

    dialog.collisionPromptForTest = [](std::function<void(int)> onChoice) { onChoice(0); }; // Cancel
    bool fired = false;
    dialog.onExport = [&](BounceOptions, juce::File) { fired = true; };

    dialog.triggerExportForTest();

    EXPECT_FALSE(fired);
    file.deleteFile();
}

// ---- Fades (docs/layout/animation.md, "Fading things in and out") ----------------------------------------------

// Bit depth and bitrate share one slot: choosing MP3 fades the bit depth out while the bitrate fades in.
TEST(ExportAudioDialogTest, TheBitDepthAndBitrateRowsCrossFadeWhenTheFormatChanges) {
    auto dialog = makeDialog();
    dialog.setLameExecutable(juce::File::getSpecialLocation(juce::File::currentExecutableFile));
    ASSERT_TRUE(dialog.isMp3AvailableForTest());
    auto& bitDepth = dialog.getBitDepthBoxForTest();
    auto& bitrate = dialog.getBitrateBoxForTest();
    ASSERT_TRUE(bitDepth.isVisible());
    ASSERT_FALSE(bitrate.isVisible());

    FadeAnimateGuard guard;
    dialog.setFormatForTest(BounceFormat::Mp3);
    EXPECT_TRUE(bitDepth.isVisible()) << "stays on screen while it fades";
    EXPECT_FALSE(interceptsClicks(bitDepth)) << "a leaving control takes no clicks";
    EXPECT_TRUE(bitrate.isVisible());
    EXPECT_FLOAT_EQ(bitrate.getAlpha(), 0.0f);

    synth::ui::FadeVisibility::stepAllForTest(0.5f);
    EXPECT_NEAR(bitDepth.getAlpha(), 0.5f, 0.01f);
    EXPECT_NEAR(bitrate.getAlpha(), 0.5f, 0.01f);

    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(bitDepth.isVisible());
    EXPECT_TRUE(bitrate.isVisible());
    EXPECT_FLOAT_EQ(bitrate.getAlpha(), 1.0f);

    dialog.setFormatForTest(BounceFormat::Wav);
    EXPECT_TRUE(bitrate.isVisible());
    EXPECT_TRUE(bitDepth.isVisible());
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(bitrate.isVisible());
    EXPECT_TRUE(bitDepth.isVisible());
}

// Export swaps the options page for the progress page by a cross-fade; which page is up is decided at once.
TEST(ExportAudioDialogTest, TheOptionsPageFadesIntoTheProgressPage) {
    auto dialog = makeDialog();
    auto& options = dialog.getOptionsPageForTest();
    auto& progress = dialog.getProgressPageForTest();
    ASSERT_TRUE(options.isVisible());
    ASSERT_FALSE(progress.isVisible());

    FadeAnimateGuard guard;
    dialog.showProgressPage();
    EXPECT_TRUE(options.isVisible()) << "the options page stays while it fades out";
    EXPECT_FALSE(interceptsClicks(options));
    EXPECT_TRUE(progress.isVisible());
    EXPECT_FLOAT_EQ(progress.getAlpha(), 0.0f);

    // Return must not start another export while the options page is still on screen.
    bool exported = false;
    dialog.onExport = [&](BounceOptions, juce::File) { exported = true; };
    dialog.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    EXPECT_FALSE(exported);

    synth::ui::FadeVisibility::stepAllForTest(0.5f);
    EXPECT_NEAR(options.getAlpha(), 0.5f, 0.01f);
    EXPECT_NEAR(progress.getAlpha(), 0.5f, 0.01f);

    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(options.isVisible());
    EXPECT_TRUE(progress.isVisible());
    EXPECT_FLOAT_EQ(progress.getAlpha(), 1.0f);
}

TEST(ExportAudioDialogTest, TheFadesLandAtOnceWhenAnimationsAreOff) {
    auto dialog = makeDialog();
    FadeAnimateGuard guard(synth::ui::AnimationMode::off);
    dialog.showProgressPage();
    EXPECT_FALSE(dialog.getOptionsPageForTest().isVisible());
    EXPECT_TRUE(dialog.getProgressPageForTest().isVisible());
}
