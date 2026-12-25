// TimelinePanelAudioClipEditorTests.cpp -- a double-click on an audio clip opens the audio clip editor in the lanes'
// place (a MIDI clip still opens the piano roll), Escape brings the lanes back, and the editor's fade and gain handles
// edit the shared document with one undo step per gesture, through the same real mouse and key paths as the lane.

#include "AudioClipEditorTestBed.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorComponent.h"
#include "UI/Timeline/AudioClipEditor/ClipPitchField.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelinePanelComponent/ClipEditorReach.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <gtest/gtest.h>

using audio_editor_tests::AudioEditorBed;
using audio_editor_tests::leftButton;
using synth::ui::ClipFadeGainHandles;

TEST(TimelinePanelAudioClipEditor, DoubleClickOnAnAudioClipOpensTheAudioEditorNotThePianoRoll) {
    AudioEditorBed bed;
    bed.doubleClickClip(bed.audio);

    ASSERT_TRUE(bed.editor().isOpen()) << "an audio clip opens a waveform editor";
    EXPECT_EQ(bed.editor().getClipId(), bed.audio);
    EXPECT_FALSE(bed.panel.isPianoRollOpen()) << "the piano roll is meaningless for audio";
    EXPECT_FALSE(bed.panel.getDrumMachine().isOpen());
    EXPECT_TRUE(bed.panel.clipEditorOpen());
    EXPECT_FALSE(bed.lane().isVisible()) << "the editor took the lanes' place";
    EXPECT_TRUE(bed.editor().isVisible());
    EXPECT_EQ(synth::ui::openClipEditorGrid(bed.panel), &bed.editor()) << "the region keys reach the editor";
    EXPECT_TRUE(bed.panel.getRuler().hasMappingOverrideForTest()) << "the ruler labels the editor's own beats";
    EXPECT_EQ(bed.editor().getY() + synth::ui::AudioClipEditorComponent::kToolbarHeight, bed.panel.getRuler().getY())
        << "the roll's rect: its header row sits above the ruler";
    EXPECT_EQ(bed.editor().getBottom(), bed.lane().getBottom());

    // The whole clip fits the width, its start at the gutter.
    const auto body = bed.editor().clipBodyBounds();
    EXPECT_EQ(body.getX(), synth::ui::AudioClipEditorComponent::kGutter);
    EXPECT_NEAR(body.getRight(), bed.editor().getWidth() - synth::ui::AudioClipEditorComponent::kRightPad, 1);
    EXPECT_TRUE(bed.editor().getHandles().rectsForClipForTest(bed.audio).shown);
    EXPECT_EQ(bed.editor().getHandles().handleSize(), synth::ui::AudioClipEditorComponent::kHandleSize);
}

TEST(TimelinePanelAudioClipEditor, DoubleClickOnAMidiClipStillOpensThePianoRoll) {
    AudioEditorBed bed;
    bed.doubleClickClip(bed.midi);
    EXPECT_TRUE(bed.panel.isPianoRollOpen());
    EXPECT_FALSE(bed.editor().isOpen());
}

TEST(TimelinePanelAudioClipEditor, TheOpenClipKeyOpensTheAudioEditorAsTheDoubleClickDoes) {
    AudioEditorBed bed;
    bed.panel.getClipSelection().setSelection({bed.audio});
    ASSERT_TRUE(bed.lane().onClipDoubleClicked);
    bed.lane().onClipDoubleClicked(bed.audio); // what the lane's Return (timelineClipOpen) calls
    EXPECT_TRUE(bed.editor().isOpen());
}

TEST(TimelinePanelAudioClipEditor, EscapeClosesTheEditorAndTheLanesComeBack) {
    AudioEditorBed bed;
    bed.doubleClickClip(bed.audio);
    ASSERT_TRUE(bed.editor().isOpen());

    EXPECT_TRUE(bed.editor().keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_FALSE(bed.editor().isOpen());
    EXPECT_FALSE(bed.panel.clipEditorOpen());
    EXPECT_TRUE(bed.lane().isVisible());
    EXPECT_FALSE(bed.panel.getRuler().hasMappingOverrideForTest());
    EXPECT_EQ(synth::ui::openClipEditorGrid(bed.panel), nullptr);
}

TEST(TimelinePanelAudioClipEditor, TheBackChipClosesTheEditor) {
    AudioEditorBed bed;
    bed.panel.openClipEditor(bed.audio);
    ASSERT_TRUE(bed.editor().isOpen());
    bed.editor().getBackButton().onClick();
    EXPECT_FALSE(bed.editor().isOpen());
    EXPECT_TRUE(bed.lane().isVisible());
}

TEST(TimelinePanelAudioClipEditor, OpeningAnotherEditorClosesTheAudioEditor) {
    AudioEditorBed bed;
    bed.panel.openClipEditor(bed.audio);
    bed.panel.openClipEditor(bed.midi);
    EXPECT_TRUE(bed.panel.isPianoRollOpen());
    EXPECT_FALSE(bed.editor().isOpen());
    bed.panel.openClipEditor(bed.audio);
    EXPECT_FALSE(bed.panel.isPianoRollOpen());
    EXPECT_TRUE(bed.editor().isOpen());
}

TEST(TimelinePanelAudioClipEditor, AFadeInDragInTheEditorChangesTheDocumentOnReleaseAsOneUndoStep) {
    AudioEditorBed bed;
    bed.panel.openClipEditor(bed.audio);
    auto& editor = bed.editor();
    const int serial = bed.undo.getEditSerial();
    const auto from = bed.handleCentre(ClipFadeGainHandles::Handle::FadeIn);
    const juce::Point<float> to{from.x + (float)(editor.beatToX(2.0) - editor.beatToX(0.0)) + 3.0f, from.y};

    editor.mouseDown(makeTimelineMouseEvent(editor, from, leftButton(), false, from));
    editor.mouseDrag(makeTimelineMouseEvent(editor, to, leftButton(), true, from));
    EXPECT_TRUE(editor.getHandles().isDragging());
    EXPECT_EQ(editor.getHandles().getPreviewForTest().fadeInBeats, 2.0) << "snapped to the timeline's quarter grid";
    EXPECT_EQ(bed.stored().fadeInBeats, 0.0) << "the document is untouched until the release";
    EXPECT_TRUE(editor.headerReadout().contains("fade in 2 beats")) << "the header shows the drag's value";

    editor.mouseUp(makeTimelineMouseEvent(editor, to, leftButton(), true, from));
    EXPECT_EQ(bed.stored().fadeInBeats, 2.0) << "what the drag showed is what was committed";
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 1) << "one undo step";
    EXPECT_TRUE(bed.lane().getHandlesForTest().valuesFor(bed.stored()).fadeInBeats == 2.0)
        << "the lane reads the same clip, so it shows the fade at once";
    EXPECT_TRUE(bed.undo.undo());
    EXPECT_EQ(bed.stored().fadeInBeats, 0.0);
    EXPECT_TRUE(editor.isOpen()) << "an undo of the edit keeps the editor on its clip";
}

TEST(TimelinePanelAudioClipEditor, AGainDragUpRaisesTheClipGainAndEscapeMidDragCommitsNothing) {
    AudioEditorBed bed;
    bed.panel.openClipEditor(bed.audio);
    auto& editor = bed.editor();
    const int serial = bed.undo.getEditSerial();
    const auto from = bed.handleCentre(ClipFadeGainHandles::Handle::Gain);
    const auto up = from.translated(0.0f, -12.0f); // 0.25 dB a pixel

    editor.mouseDown(makeTimelineMouseEvent(editor, from, leftButton(), false, from));
    editor.mouseDrag(makeTimelineMouseEvent(editor, up, leftButton(), true, from));
    EXPECT_DOUBLE_EQ(editor.getHandles().getPreviewForTest().gainDb, 3.0);
    EXPECT_TRUE(editor.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_TRUE(editor.isOpen()) << "the first Escape only cancels the drag";
    editor.mouseUp(makeTimelineMouseEvent(editor, up, leftButton(), true, from));
    EXPECT_EQ(bed.stored().gainDb, 0.0);
    EXPECT_EQ(bed.undo.getEditSerial(), serial);

    editor.mouseDown(makeTimelineMouseEvent(editor, from, leftButton(), false, from));
    editor.mouseDrag(makeTimelineMouseEvent(editor, up, leftButton(), true, from));
    editor.mouseUp(makeTimelineMouseEvent(editor, up, leftButton(), true, from));
    EXPECT_DOUBLE_EQ(bed.stored().gainDb, 3.0);
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 1);
}

TEST(TimelinePanelAudioClipEditor, TheLanesGainKeyWorksInTheEditorAsOneUndoStep) {
    AudioEditorBed bed;
    bed.panel.openClipEditor(bed.audio);
    const int serial = bed.undo.getEditSerial();
    EXPECT_TRUE(bed.editor().keyPressed(juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_DOUBLE_EQ(bed.stored().gainDb, 0.5);
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 1);
    EXPECT_TRUE(bed.editor().getAccessibilityValueText().contains("+0.5 dB"));
}

TEST(TimelinePanelAudioClipEditor, TheEditorClosesWhenItsClipGoesAway) {
    AudioEditorBed bed;
    bed.panel.openClipEditor(bed.audio);
    ASSERT_TRUE(bed.editor().isOpen());
    bed.doc.removeClip(bed.audio);
    EXPECT_FALSE(bed.editor().isOpen());
    EXPECT_TRUE(bed.lane().isVisible());
}

TEST(TimelinePanelAudioClipEditor, TheEditorHasANameATooltipAndTheBackChipIsOnItsTabWalk) {
    AudioEditorBed bed;
    bed.panel.openClipEditor(bed.audio);
    EXPECT_EQ(bed.editor().getTitle(), "Audio clip editor");
    EXPECT_TRUE(bed.editor().getWantsKeyboardFocus());
    EXPECT_TRUE(bed.editor().juce::SettableTooltipClient::getTooltip().isNotEmpty());
    EXPECT_TRUE(bed.editor().getAccessibilityValueText().startsWith("Tone, Gain 0.0 dB"));
    const auto stops = bed.editor().getTabWalk().getStops();
    ASSERT_EQ(stops.size(), 2u);
    EXPECT_EQ(stops[0], &bed.editor().getBackButton());
    EXPECT_EQ(stops[1], &bed.editor().getPitchBox());
}

namespace {
const juce::ModifierKeys kShiftAlt{juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier};
} // namespace

TEST(TimelinePanelClipPitch, TheLaneKeyShiftsEverySelectedAudioClipAsOneUndoStep) {
    AudioEditorBed bed;
    const auto other = bed.doc.addClip(bed.audioTrack, 8.0, 4.0, "Two");
    bed.doc.setClipAsset(other, "Audio/two.wav", 0.0);
    bed.doc.setClipPitchSemitones(other, -2.0);
    bed.panel.getClipSelection().setSelection({bed.audio, other, bed.midi});
    const int serial = bed.undo.getEditSerial();

    EXPECT_TRUE(bed.lane().keyPressed(juce::KeyPress(juce::KeyPress::upKey, kShiftAlt, 0)));
    EXPECT_DOUBLE_EQ(bed.stored().pitchSemitones, 1.0);
    EXPECT_DOUBLE_EQ(bed.doc.getClip(other)->pitchSemitones, -1.0) << "each keeps its offset";
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 1);

    ASSERT_TRUE(bed.undo.undo());
    EXPECT_DOUBLE_EQ(bed.stored().pitchSemitones, 0.0);
    EXPECT_DOUBLE_EQ(bed.doc.getClip(other)->pitchSemitones, -2.0);
}

TEST(TimelinePanelClipPitch, AMidiClipAloneLetsThePitchKeyFallThrough) {
    AudioEditorBed bed;
    bed.panel.getClipSelection().setSelection({bed.midi});
    EXPECT_FALSE(bed.lane().keyPressed(juce::KeyPress(juce::KeyPress::upKey, kShiftAlt, 0)));
}

TEST(TimelinePanelClipPitch, APastedClipKeepsItsPitch) {
    AudioEditorBed bed;
    bed.doc.setClipPitchSemitones(bed.audio, 7.5);
    bed.panel.getClipSelection().setSelection({bed.audio});
    ASSERT_TRUE(bed.panel.copySelectedClips());
    ASSERT_TRUE(bed.panel.pasteClipsAtPlayhead());
    int shifted = 0;
    for (const auto& clip : bed.doc.getTrack(bed.audioTrack)->clips)
        shifted += clip.pitchSemitones == 7.5 ? 1 : 0;
    EXPECT_EQ(bed.doc.getTrack(bed.audioTrack)->clips.size(), 2u);
    EXPECT_EQ(shifted, 2);
}

TEST(TimelinePanelClipPitch, TheEditorBoxAppliesATypedValueAndStepsFromWhatIsTyped) {
    AudioEditorBed bed;
    bed.panel.openClipEditor(bed.audio);
    auto& box = bed.editor().getPitchBox();
    ASSERT_TRUE(box.isVisible());
    EXPECT_EQ(box.getText(), "0 st");

    box.setText("+3", juce::dontSendNotification);
    box.onReturnKey(); // TextEditor posts Return as a message
    EXPECT_DOUBLE_EQ(bed.stored().pitchSemitones, 3.0);
    EXPECT_EQ(box.getText(), "+3 st");

    // Typed but not applied, then an arrow: the step starts from the typed value and the box follows the clip.
    box.setText("5", juce::dontSendNotification);
    EXPECT_TRUE(box.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    EXPECT_DOUBLE_EQ(bed.stored().pitchSemitones, 6.0);
    EXPECT_EQ(box.getText(), "+6 st");

    EXPECT_TRUE(box.keyPressed(juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_DOUBLE_EQ(bed.stored().pitchSemitones, 5.9);
    EXPECT_TRUE(bed.editor().getAccessibilityValueText().contains("pitch plus 5.9 semitones"));

    ASSERT_TRUE(bed.undo.undo());
    bed.editor().refreshFromDoc();
    EXPECT_EQ(box.getText(), "+6 st") << "undo shows in the box";
}

TEST(TimelinePanelClipPitch, TheEditorsPitchKeyActsOnTheOpenClipAndTheBoxIsOnTheTabWalk) {
    AudioEditorBed bed;
    bed.panel.openClipEditor(bed.audio);
    EXPECT_TRUE(bed.editor().keyPressed(juce::KeyPress(juce::KeyPress::downKey, kShiftAlt, 0)));
    EXPECT_DOUBLE_EQ(bed.stored().pitchSemitones, -1.0);
    EXPECT_EQ(bed.editor().getPitchBox().getText(), "-1 st");
    const auto stops = bed.editor().getTabWalk().getStops();
    EXPECT_NE(std::find(stops.begin(), stops.end(), &bed.editor().getPitchBox()), stops.end());
    EXPECT_TRUE(bed.editor().getPitchBox().getTooltip().isNotEmpty());
}
