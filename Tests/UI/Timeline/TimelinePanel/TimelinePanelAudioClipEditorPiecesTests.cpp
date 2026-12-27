// TimelinePanelAudioClipEditorPiecesTests.cpp -- which clips of the track count as the audio clip editor's pieces, what
// an edit does when the track is full, cuts under a tempo change (the editor's and the clip lanes'), and the zoom fit's
// and strip's behaviour around them.

#include "AudioClipEditorAudioBed.h"
#include "Timeline/ClipSourceTime.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorSelection.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorViewport.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcess.h"
#include <gtest/gtest.h>

using synth::ui::EditTool;
using Edit = synth::ui::AudioClipEditorComponent::SelectionEdit;

namespace audio_editor_tests {
namespace {

// An 8-beat clip with a separate clip lying over part of it, both there before the editor opens.
struct PiecesBed : AudioEditorBed {
    synth::ClipId other;

    explicit PiecesBed(double otherStart = 2.0, double otherLength = 2.0) {
        other = doc.addClip(audioTrack, otherStart, otherLength, "Other");
        doc.setClipAsset(other, "Audio/other.wav", 0.0);
        panel.openAudioClipEditor(audio);
    }
    juce::String layout() {
        juce::StringArray out;
        for (const auto id : editor().pieces()) {
            const auto* c = doc.getClip(id);
            out.add(juce::String(c->startBeat) + "-" + juce::String(c->startBeat + c->lengthBeats));
        }
        return out.joinIntoString(" ");
    }
    void edit(double from, double to, Edit what) {
        editor().selection().extendFrom(from, to);
        editor().applySelectionEdit(what);
    }
    void expectOtherUntouched(double start = 2.0, double length = 2.0) {
        const auto* c = doc.getClip(other);
        ASSERT_NE(c, nullptr);
        EXPECT_DOUBLE_EQ(c->startBeat, start);
        EXPECT_DOUBLE_EQ(c->lengthBeats, length);
        EXPECT_FALSE(c->muted);
    }
};

// Regression test for FRO3226: the glue joined whichever clip of the track came next, not the piece it had checked.
TEST(AudioClipEditorPieces, GlueJoinsThePieceItCheckedNotAnOlderClipThatStartsAtTheCut) {
    PiecesBed bed(4.0, 8.0);
    bed.editor().setActiveTool(EditTool::Split);
    clickBeat(bed.editor(), 4.0);
    ASSERT_EQ(bed.layout(), "0-4 4-8");
    bed.editor().setActiveTool(EditTool::Glue);
    clickBeat(bed.editor(), 1.0);
    EXPECT_EQ(bed.layout(), "0-8");
    bed.expectOtherUntouched(4.0, 8.0);
}

TEST(AudioClipEditorPieces, GlueRefusesPiecesWithDifferentPitch) {
    PiecesBed bed(4.0, 8.0);
    bed.editor().setActiveTool(EditTool::Split);
    clickBeat(bed.editor(), 4.0);
    ASSERT_EQ(bed.layout(), "0-4 4-8");
    ASSERT_TRUE(bed.doc.setClipPitchSemitones(bed.editor().pieces().back(), 2.0));
    bed.editor().setActiveTool(EditTool::Glue);
    clickBeat(bed.editor(), 1.0);
    EXPECT_EQ(bed.layout(), "0-4 4-8");
}

TEST(AudioClipEditorPieces, ASeparateClipInsideTheOpenedOneIsLeftAloneByEveryEdit) {
    PiecesBed bed;
    EXPECT_EQ(bed.layout(), "0-8");
    EXPECT_TRUE(bed.editor().pieceBounds(bed.other).isEmpty());
    bed.edit(1.0, 5.0, Edit::SplitAtEdges);
    EXPECT_EQ(bed.layout(), "0-1 1-5 5-8");
    bed.editor().selection().clear();
    bed.edit(1.0, 5.0, Edit::KeepOnly);
    EXPECT_EQ(bed.layout(), "1-5");
    bed.expectOtherUntouched();
    ASSERT_TRUE(bed.undo.undo());
    ASSERT_TRUE(bed.undo.undo());
    EXPECT_EQ(bed.layout(), "0-8");
    ASSERT_TRUE(bed.undo.redo());
    ASSERT_TRUE(bed.undo.redo());
    EXPECT_EQ(bed.layout(), "1-5");
    bed.expectOtherUntouched();
    ASSERT_TRUE(bed.undo.undo());
    bed.edit(0.0, 8.0, Edit::Delete);
    EXPECT_FALSE(bed.editor().isOpen()); // nothing of the opened clip is left
    bed.expectOtherUntouched();
}

TEST(AudioClipEditorPieces, ASeparateClipStaysOutAfterAGlueAndAfterTheEditorIsOpenedAgain) {
    PiecesBed bed;
    bed.editor().setActiveTool(EditTool::Split);
    clickBeat(bed.editor(), 6.0);
    bed.editor().setActiveTool(EditTool::Glue);
    clickBeat(bed.editor(), 1.0);
    ASSERT_TRUE(bed.undo.undo());
    EXPECT_EQ(bed.layout(), "0-6 6-8");
    bed.editor().setActiveTool(EditTool::Select);
    bed.editor().closeEditor();
    bed.panel.openAudioClipEditor(bed.audio);
    EXPECT_EQ(bed.layout(), "0-6");
    bed.expectOtherUntouched();
}

TEST(AudioClipEditorPieces, AnUndoThatBringsASeparateClipBackDoesNotMakeItAPiece) {
    AudioEditorBed bed;
    const auto other = bed.doc.addClip(bed.audioTrack, 2.0, 2.0, "Other");
    bed.doc.setClipAsset(other, "Audio/other.wav", 0.0);
    bed.undo.recordTimelineChange(bed.doc, [&] { bed.doc.removeClip(other); });
    bed.panel.openAudioClipEditor(bed.audio);
    ASSERT_TRUE(bed.undo.undo());
    ASSERT_NE(bed.doc.getClip(other), nullptr);
    EXPECT_EQ(bed.editor().pieces(), std::vector<synth::ClipId>{bed.audio});
}

// Regression test for FRO3227: a cut refused by a full track left the uncut clip counted as the part, and Delete
// removed all of it.
TEST(AudioClipEditorPieces, AFullTrackRefusesTheCutAndRemovesNothing) {
    for (const int free : {0, 1}) { // no room at all, and room for only one of the two cuts
        AudioEditorBed bed;
        for (int i = 1; i < synth::TimelineDoc::kMaxClipsPerTrack - free; ++i)
            ASSERT_TRUE(bed.doc.addClip(bed.audioTrack, 8.0 + i, 1.0, "Filler").isValid());
        juce::String said;
        bed.panel.openAudioClipEditor(bed.audio);
        bed.editor().onShowMessage = [&](const juce::String& text) { said = text; };
        const auto before = bed.doc.getTrack(bed.audioTrack)->clips.size();
        bed.editor().selection().extendFrom(2.0, 4.0);
        bed.editor().applySelectionEdit(Edit::Delete);
        EXPECT_EQ(bed.doc.getTrack(bed.audioTrack)->clips.size(), before) << free;
        EXPECT_DOUBLE_EQ(bed.stored().lengthBeats, 8.0) << free;
        EXPECT_TRUE(said.startsWith("Can't cut")) << said;
        EXPECT_FALSE(bed.undo.canUndo());
    }
}

// Two beats of the rig's ramp at 120 bpm that drop to (or glide to) 60 bpm after the first.
synth::TempoChangeList slowingAfterBeatOne(bool ramp) {
    synth::TempoChangeList changes;
    changes.items[0].bar = 1;
    changes.items[0].bpm = 60.0;
    changes.items[0].ramp = ramp;
    changes.count = 1;
    return changes;
}

// What the track plays after `edit`, with the playhead at the start, where the tempo is not the one at the cut.
juce::AudioBuffer<float> renderSlowing(bool ramp, const std::function<void(synth::ui::TimelinePanelComponent&)>& edit) {
    Fixture f;
    EXPECT_TRUE(f.build(0.0, 2.0));
    auto& transport = f.driver->getTransport();
    EXPECT_TRUE(transport.setTimeSignature(1, 4)); // one beat a bar, so a change can fall inside the clip
    EXPECT_TRUE(transport.setTempoChanges(slowingAfterBeatOne(ramp)));
    AppUndoManager undo;
    {
        synth::ui::TimelinePanelComponent panel;
        panel.setTimelineDoc(&f.doc);
        panel.setUndoManager(&undo);
        panel.setTransport(&transport);
        panel.setSize(1200, 360);
        panel.getViewState().snap = synth::ui::TimelineViewState::Snap::Off;
        panel.openAudioClipEditor(f.clipId);
        edit(panel);
    }
    f.publishAndPump();
    EXPECT_TRUE(transport.play());
    return f.render(150);
}

void expectSameSound(bool ramp, int clips, const std::function<void(synth::ui::TimelinePanelComponent&)>& edit) {
    const auto plain = renderSlowing(ramp, [](auto&) {});
    int made = 0;
    const auto cut = renderSlowing(ramp, [&](synth::ui::TimelinePanelComponent& panel) {
        edit(panel);
        made = (int)panel.getAudioClipEditor().pieces().size();
    });
    EXPECT_EQ(made, clips) << "ramp " << ramp;
    EXPECT_EQ(countMismatches(cut, 0, [&](int i) { return plain.getSample(0, i); }, 1.0e-5f), 0) << "ramp " << ramp;
}

// Regression test for FRO3226: a cut under a tempo change started the right piece at the playhead's tempo.
TEST(AudioClipEditorTempoAudio, EveryWayOfSplittingLeavesTheSoundAsItWas) {
    for (const bool ramp : {false, true}) {
        expectSameSound(ramp, 2, [](auto& panel) {
            panel.getAudioClipEditor().setActiveTool(EditTool::Split);
            clickBeat(panel.getAudioClipEditor(), 1.5);
        });
        expectSameSound(ramp, 3, [](auto& panel) {
            auto& editor = panel.getAudioClipEditor();
            editor.selection().extendFrom(1.25, 1.75);
            editor.applySelectionEdit(Edit::SplitAtEdges);
        });
        expectSameSound(ramp, 2, [](auto& panel) { // the clip lanes' own Split at pointer
            auto& lane = panel.getClipLaneArea();
            const auto id = panel.getAudioClipEditor().getClipId();
            lane.applyClipContextChoice(id, synth::ui::TimelineClipLaneArea::ClipContextChoice::SplitAtPointer, 1.5);
        });
        expectSameSound(ramp, 3, [](auto& panel) { // and the lanes' range, split at its edges
            auto& lane = panel.getClipLaneArea();
            const auto track = panel.getAudioClipEditor().getSpan().track;
            lane.setRange(track, 1.25, track, 1.75);
            ASSERT_TRUE(lane.applyRangeChoice(synth::ui::TimelineClipLaneArea::RangeChoice::SplitAtEdges));
        });
    }
}

TEST(AudioClipEditorTempoAudio, PiecesCutUnderATempoChangeGlueBack) {
    renderSlowing(false, [](synth::ui::TimelinePanelComponent& panel) {
        auto& editor = panel.getAudioClipEditor();
        juce::String said;
        editor.onShowMessage = [&](const juce::String& text) { said = text; };
        editor.setActiveTool(EditTool::Split);
        clickBeat(editor, 1.5);
        editor.setActiveTool(EditTool::Glue);
        clickBeat(editor, 0.5);
        EXPECT_EQ(editor.pieces().size(), 1u) << said;
    });
}

TEST(ClipSourceTime, ABeatAndItsPlaceInTheFileConvertBothWaysThroughATempoChange) {
    const synth::TempoMapData map(120.0, 1, 4, slowingAfterBeatOne(false));
    const synth::SongTempo song{0.5, &map};
    synth::Clip clip;
    EXPECT_DOUBLE_EQ(synth::clipSecondsBetween(clip, 0.0, 2.0, song), 1.5);
    EXPECT_DOUBLE_EQ(synth::clipBeatAfter(clip, 0.0, 1.5, song), 2.0);
    clip.sourceBpm = 120.0; // a clip that follows the song reads its own beats, whatever the song does
    EXPECT_DOUBLE_EQ(synth::clipSecondsBetween(clip, 0.0, 2.0, song), 1.0);
    EXPECT_DOUBLE_EQ(synth::clipBeatAfter(clip, 0.0, 1.0, song), 2.0);
}

TEST(AudioClipEditorZoom, AFitWithNothingToFitLeavesTheViewFitted) {
    PiecesBed bed;
    auto& viewport = bed.editor().viewport();
    ASSERT_TRUE(viewport.isFitted());
    viewport.fitTo(synth::ui::ViewFitKind::Previous); // nothing fitted before
    EXPECT_TRUE(viewport.isFitted());
    viewport.fitTo(synth::ui::ViewFitKind::Loop); // no transport, so no loop
    EXPECT_TRUE(viewport.isFitted());
    bed.editor().selection().extendFrom(2.0, 4.0);
    viewport.fitTo(synth::ui::ViewFitKind::Selection);
    EXPECT_FALSE(viewport.isFitted());
}

// Regression test for FRO3227: a click on a strip button took the keyboard, and the editor's keys went dead.
TEST(AudioClipEditorStripFocus, AClickOnAStripButtonLeavesTheKeyboardWhereItWas) {
    PiecesBed bed;
    bed.editor().selection().extendFrom(1.0, 2.0);
    auto& strip = bed.editor().selection().strip();
    EXPECT_FALSE(strip.getMouseClickGrabsKeyboardFocus());
    const auto stops = strip.stops();
    ASSERT_EQ(stops.size(), 5u);
    for (auto* button : stops)
        EXPECT_FALSE(button->getMouseClickGrabsKeyboardFocus()) << button->getComponentID();
}

// Regression test for FRO3228: the sample rate read for a file outlived the file it was read from.
TEST(AudioClipEditorZeroSnap, ADocumentChangeAsksForTheFilesSampleRateAgain) {
    PiecesBed bed;
    int asked = 0;
    bed.lane().setAssetSampleRateResolver([&](const juce::String&) {
        ++asked;
        return 48000.0;
    });
    auto& process = bed.lane().clipProcess();
    process.zeroCrossingNear("Audio/tone.wav", 0.5, 0.0, 1.0);
    process.zeroCrossingNear("Audio/tone.wav", 0.5, 0.0, 1.0);
    EXPECT_EQ(asked, 1);
    bed.lane().refreshFromDoc();
    process.zeroCrossingNear("Audio/tone.wav", 0.5, 0.0, 1.0);
    EXPECT_EQ(asked, 2);
}

} // namespace
} // namespace audio_editor_tests
