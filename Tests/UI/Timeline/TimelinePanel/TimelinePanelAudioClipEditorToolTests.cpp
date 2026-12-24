// TimelinePanelAudioClipEditorToolTests.cpp -- the timeline's tools, the piece keys and the menu inside the audio clip
// editor: what each does to the document, what it then sounds like, and that every one is its own undo step.

#include "../../../Timeline/AudioClipPlaybackRig.h"
#include "AudioClipEditorTestBed.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorViewport.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipLaneEnterExit.h"
#include <algorithm>
#include <gtest/gtest.h>

using synth::ui::EditTool;

namespace audio_editor_tests {
namespace {

// Clicks the editor at `beat`, half way down the piece there.
void clickBeat(synth::ui::AudioClipEditorComponent& editor, double beat) {
    const auto y = (float)(editor.canvasTop() + (editor.getHeight() - editor.canvasTop()) / 2);
    const juce::Point<float> at((float)editor.beatToX(beat), y);
    editor.mouseDown(makeTimelineMouseEvent(editor, at, leftButton(), false, at));
    editor.mouseUp(makeClickEvent(editor, at));
}

struct ToolBed : AudioEditorBed {
    juce::StringArray said;
    ToolBed() {
        panel.onShowMessage = [this](const juce::String& text) { said.add(text); };
        panel.openAudioClipEditor(audio);
    }
    int pieces() { return (int)editor().pieces().size(); }
    void use(EditTool tool, double beat) {
        panel.setActiveTool(tool);
        clickBeat(editor(), beat);
    }
    void undoOnce() { ASSERT_TRUE(undo.undo()); }
    const synth::Clip& piece(int i) { return *doc.getClip(editor().pieces()[(std::size_t)i]); }
};

} // namespace

TEST(AudioClipEditorTools, TheSplitToolCutsThePieceInTwoAndTheViewStaysPut) {
    ToolBed bed;
    const double zoom = bed.editor().getViewState().pixelsPerBeat;
    bed.use(EditTool::Split, 3.0);
    ASSERT_EQ(bed.pieces(), 2);
    EXPECT_DOUBLE_EQ(bed.piece(0).lengthBeats, 3.0);
    EXPECT_DOUBLE_EQ(bed.piece(1).startBeat, 3.0);
    EXPECT_DOUBLE_EQ(bed.editor().getViewState().pixelsPerBeat, zoom);
    EXPECT_FALSE(bed.editor().pieceBounds(bed.editor().pieces()[1]).isEmpty());
    bed.undoOnce();
    EXPECT_EQ(bed.pieces(), 1);
    EXPECT_DOUBLE_EQ(bed.stored().lengthBeats, 8.0);
}

TEST(AudioClipEditorTools, MuteUnmuteAndGlueEachUndoOnTheirOwn) {
    ToolBed bed;
    bed.use(EditTool::Split, 3.0);
    bed.use(EditTool::Mute, 5.0);
    EXPECT_TRUE(bed.piece(1).muted);
    EXPECT_FALSE(bed.piece(0).muted);
    bed.use(EditTool::Mute, 5.0);
    EXPECT_FALSE(bed.piece(1).muted);
    bed.use(EditTool::Glue, 1.0);
    ASSERT_EQ(bed.pieces(), 1);
    EXPECT_DOUBLE_EQ(bed.piece(0).lengthBeats, 8.0);
    bed.undoOnce();
    EXPECT_EQ(bed.pieces(), 2);
    bed.undoOnce();
    EXPECT_TRUE(bed.piece(1).muted);
    bed.undoOnce();
    EXPECT_FALSE(bed.piece(1).muted);
    bed.undoOnce();
    EXPECT_EQ(bed.pieces(), 1);
}

TEST(AudioClipEditorTools, ErasingAPieceKeepsTheEditorOnTheRestAndErasingTheLastClosesIt) {
    ToolBed bed;
    bed.use(EditTool::Split, 3.0);
    bed.use(EditTool::Erase, 1.0);
    ASSERT_TRUE(bed.editor().isOpen());
    ASSERT_EQ(bed.pieces(), 1);
    EXPECT_DOUBLE_EQ(bed.piece(0).startBeat, 3.0);
    EXPECT_DOUBLE_EQ(bed.editor().getSpan().start, 0.0) << "the gap stays in view";
    bed.use(EditTool::Erase, 5.0);
    EXPECT_FALSE(bed.editor().isOpen());
}

TEST(AudioClipEditorTools, GlueIsRefusedWhenThePiecesWouldNotPlayAsOneAndSaysWhy) {
    ToolBed bed;
    bed.use(EditTool::Split, 3.0);
    ASSERT_TRUE(bed.doc.setClipGainDb(bed.editor().pieces()[1], -6.0));
    bed.use(EditTool::Glue, 1.0);
    EXPECT_EQ(bed.pieces(), 2);
    ASSERT_FALSE(bed.said.isEmpty());
    EXPECT_TRUE(bed.said[bed.said.size() - 1].contains("gain"));
    ASSERT_TRUE(bed.doc.setClipGainDb(bed.editor().pieces()[1], 0.0));
    bed.use(EditTool::Split, 5.0);
    bed.use(EditTool::Erase, 4.0);
    bed.use(EditTool::Glue, 1.0);
    EXPECT_EQ(bed.pieces(), 2);
    EXPECT_TRUE(bed.said[bed.said.size() - 1].contains("touch"));
}

TEST(AudioClipEditorTools, ThePieceKeysMoveTheCurrentPieceAndDeleteRemovesIt) {
    ToolBed bed;
    bed.use(EditTool::Split, 3.0);
    bed.panel.setActiveTool(EditTool::Select);
    const auto ids = bed.editor().pieces();
    bed.editor().keyPressed(juce::KeyPress(juce::KeyPress::leftKey));
    EXPECT_TRUE(bed.editor().getClipId() == ids[0]);
    EXPECT_TRUE(bed.editor().keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_TRUE(bed.editor().getClipId() == ids[1]);
    EXPECT_TRUE(bed.editor().keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
    EXPECT_EQ(bed.doc.getClip(ids[1]), nullptr);
    EXPECT_TRUE(bed.editor().getClipId() == ids[0]);
    EXPECT_NE(bed.doc.getClip(bed.midi), nullptr);
}

TEST(AudioClipEditorTools, SplitAtPlayheadCutsOnlyThePiecesShown) {
    ToolBed bed;
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    bed.panel.setTransport(&engine.getTransport());
    engine.getTransport().locateBeat(5.0);
    synth::OfflineTransportDriver driver(engine, 48000.0, 512, 2);
    driver.renderBlocks(1);
    EXPECT_FALSE(bed.editor().keyPressed(juce::KeyPress('x', juce::ModifierKeys::altModifier, 0)));
    EXPECT_TRUE(bed.panel.keyPressed(juce::KeyPress('x', juce::ModifierKeys::altModifier, 0)));
    EXPECT_EQ(bed.pieces(), 2);
    EXPECT_DOUBLE_EQ(bed.doc.getClip(bed.midi)->lengthBeats, 8.0);
    bed.undoOnce();
    EXPECT_EQ(bed.pieces(), 1);
    bed.panel.setTransport(nullptr);
    engine.releaseFromHost();
}

TEST(AudioClipEditorTools, TheMenuOffersTheEditsForThePiece) {
    ToolBed bed;
    const auto menu = bed.editor().buildPieceMenu(bed.audio, 3.0);
    juce::StringArray rows;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (!it.getItem().isSeparator)
            rows.add(it.getItem().text);
    EXPECT_EQ(rows.joinIntoString(","), "Split at pointer,Split at playhead,Glue with next,Mute,Delete");
}

TEST(AudioClipEditorTools, ACutAndItsUndoCrossFadeAndAZoomDoesNot) {
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    ToolBed bed;
    bed.editor().zoomHorizontal(1.5);
    EXPECT_FALSE(bed.editor().isCutFadingForTest());
    bed.editor().viewport().fit().stop();
    bed.use(EditTool::Split, 3.0);
    EXPECT_TRUE(bed.editor().isCutFadingForTest());
    bed.editor().completeCutFadeForTest();
    EXPECT_FALSE(bed.editor().isCutFadingForTest());
    bed.undoOnce();
    EXPECT_TRUE(bed.editor().isCutFadingForTest());
    // The lanes' cover timing: half way through, the old picture has barely started to leave.
    bed.editor().stepCutFadeForTest(synth::ui::ClipLaneEnterExit::kExitMs * 0.5);
    EXPECT_NEAR(bed.editor().cutFadeAlphaForTest(), 0.875f, 0.05f);
    bed.editor().completeCutFadeForTest();
    EXPECT_FALSE(bed.editor().isCutFadingForTest());
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

namespace {
// Moves the pointer to `beat`, half way down the editor's canvas.
void hoverBeat(synth::ui::AudioClipEditorComponent& editor, double beat) {
    const auto y = (float)(editor.canvasTop() + (editor.getHeight() - editor.canvasTop()) / 2);
    const juce::Point<float> at((float)editor.beatToX(beat), y);
    editor.mouseMove(makeTimelineMouseEvent(editor, at, juce::ModifierKeys(), false, at));
}
} // namespace

TEST(AudioClipEditorTools, TheSplitLineStandsAtTheSnappedBeatTheClickWouldCut) {
    ToolBed bed;
    bed.panel.setActiveTool(EditTool::Split);
    hoverBeat(bed.editor(), 3.1);
    ASSERT_TRUE(bed.editor().splitPreviewBeat().has_value());
    EXPECT_DOUBLE_EQ(*bed.editor().splitPreviewBeat(), 3.0);
    hoverBeat(bed.editor(), 4.9);
    EXPECT_DOUBLE_EQ(bed.editor().splitPreviewBeat().value_or(-1.0), 5.0);
    hoverBeat(bed.editor(), 0.1);
    EXPECT_FALSE(bed.editor().splitPreviewBeat().has_value()) << "a cut on the edge does nothing";
    hoverBeat(bed.editor(), 9.0);
    EXPECT_FALSE(bed.editor().splitPreviewBeat().has_value()) << "outside every piece";
}

TEST(AudioClipEditorTools, TheSplitLineBelongsToTheSplitToolAlone) {
    ToolBed bed;
    for (const auto tool : {EditTool::Select, EditTool::Glue, EditTool::Erase, EditTool::Mute}) {
        bed.panel.setActiveTool(tool);
        hoverBeat(bed.editor(), 3.0);
        EXPECT_FALSE(bed.editor().splitPreviewBeat().has_value());
    }
}

TEST(AudioClipEditorTools, TheSplitLineGoesOnExitToolChangeScrollAndCut) {
    ToolBed bed;
    const auto show = [&] {
        bed.panel.setActiveTool(EditTool::Split);
        hoverBeat(bed.editor(), 3.0);
        ASSERT_TRUE(bed.editor().splitPreviewBeat().has_value());
    };
    show();
    const juce::Point<float> off(-10.0f, -10.0f);
    bed.editor().mouseExit(makeTimelineMouseEvent(bed.editor(), off, juce::ModifierKeys(), false, off));
    EXPECT_FALSE(bed.editor().splitPreviewBeat().has_value());
    show();
    bed.panel.setActiveTool(EditTool::Mute);
    EXPECT_FALSE(bed.editor().splitPreviewBeat().has_value());
    show();
    bed.editor().zoomHorizontal(4.0);
    bed.editor().viewport().fit().stop();
    bed.editor().viewport().scrollPixels(60.0);
    EXPECT_FALSE(bed.editor().splitPreviewBeat().has_value());
    bed.editor().viewport().open();
    show();
    clickBeat(bed.editor(), 3.0);
    EXPECT_FALSE(bed.editor().splitPreviewBeat().has_value()) << "the line is now the pieces' edge";
}

// ---- What each edit sounds like ----
namespace {
using namespace audio_clip_rig;

// Renders a two-beat clip after `edit` has been done to it in the editor.
juce::AudioBuffer<float> renderAfter(const std::function<void(synth::ui::TimelinePanelComponent&)>& edit) {
    Fixture f;
    EXPECT_TRUE(f.build(/*clipStartBeat=*/0.0, /*clipLengthBeats=*/2.0));
    AppUndoManager undo;
    {
        synth::ui::TimelinePanelComponent panel;
        panel.setTimelineDoc(&f.doc);
        panel.setUndoManager(&undo);
        panel.setSize(1200, 360);
        panel.getViewState().snap = synth::ui::TimelineViewState::Snap::Quarter;
        panel.openAudioClipEditor(f.clipId);
        edit(panel);
    }
    f.publishAndPump();
    EXPECT_TRUE(f.driver->getTransport().play());
    return f.render(120);
}

void useTool(synth::ui::TimelinePanelComponent& panel, EditTool tool, double beat) {
    panel.setActiveTool(tool);
    clickBeat(panel.getAudioClipEditor(), beat);
}

// How many samples differ from the source playing over [from, to) alone. An edge that cuts into the file plays the
// automatic 4 ms ramp; a seam inside the range plays through untouched.
int badSamples(const juce::AudioBuffer<float>& rendered, double fromBeat, double toBeat) {
    constexpr float kRampSamples = 192.0f;
    const int from = sampleAt(fromBeat), to = sampleAt(toBeat);
    return countMismatches(
        rendered, 0,
        [&](int i) {
            if (i < from || i >= to)
                return 0.0f;
            const float rampIn = from > 0 ? std::min(1.0f, (float)(i - from) / kRampSamples) : 1.0f;
            return sourceSample(i, 0) * rampIn * std::min(1.0f, (float)(to - i) / kRampSamples);
        },
        1.0e-6f);
}
} // namespace

TEST(AudioClipEditorToolsAudio, SplitAndGlueLeaveTheSoundAsItWas) {
    EXPECT_EQ(badSamples(renderAfter([](auto& p) { useTool(p, EditTool::Split, 1.0); }), 0.0, 2.0), 0);
    EXPECT_EQ(badSamples(renderAfter([](auto& p) {
                             useTool(p, EditTool::Split, 1.0);
                             useTool(p, EditTool::Glue, 0.5);
                         }),
                         0.0, 2.0),
              0);
}

TEST(AudioClipEditorToolsAudio, AMutedOrErasedPieceIsSilentAndTheOtherPlaysOn) {
    EXPECT_EQ(badSamples(renderAfter([](auto& p) {
                             useTool(p, EditTool::Split, 1.0);
                             useTool(p, EditTool::Mute, 0.5);
                         }),
                         1.0, 2.0),
              0);
    EXPECT_EQ(badSamples(renderAfter([](auto& p) {
                             useTool(p, EditTool::Split, 1.0);
                             useTool(p, EditTool::Erase, 1.5);
                         }),
                         0.0, 1.0),
              0);
}

} // namespace audio_editor_tests
