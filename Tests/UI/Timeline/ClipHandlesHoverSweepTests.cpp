// ClipHandlesHoverSweepTests.cpp -- every surface that draws the clip fade and volume handles shows them while the
// pointer is over a clip that is not selected, and lets a press use them there: a handle that appears only once its
// clip is clicked cannot be found. A new ClipFadeGainHandles host fails here until it is walked below. Also the audio
// clip editor's own side of it, where a cut leaves pieces that are not the current one.
#include "../SourceScan.h"
#include "TimelinePanel/AudioClipEditorTestBed.h"
#include "UI/Timeline/EditTool.h"

using audio_editor_tests::AudioEditorBed;
using audio_editor_tests::leftButton;
using synth::ui::ClipFadeGainHandles;

namespace {

// One audio clip cut in two, on the lanes or as two pieces in the open editor. `shown` ends up selected (the
// editor's current piece), `target` is the one the tests point at.
struct TwoClipBed : AudioEditorBed {
    synth::ClipId target, shown;

    TwoClipBed() {
        shown = audio;
        selection().setSelection({shown});
    }
    void split() {
        target = doc.splitClip(audio, 4.0).second;
        selection().setSelection({shown});
    }
    synth::ui::ClipSelectionModel& selection() { return panel.getClipSelection(); }
    void openEditor() {
        panel.openAudioClipEditor(shown);
        split(); // after the editor opened, so both pieces belong to what it shows
        ASSERT_TRUE(editor().isOpen());
        ASSERT_EQ(editor().getClipId(), shown);
        ASSERT_FALSE(editor().pieceBounds(target).isEmpty());
    }
};

struct Surface {
    juce::Component& component;
    ClipFadeGainHandles& handles;
    juce::Rectangle<int> target;
};

void hover(juce::Component& c, juce::Point<float> at) {
    c.mouseMove(makeTimelineMouseEvent(c, at, juce::ModifierKeys(), false, at));
}
void press(juce::Component& c, juce::Point<float> at) {
    c.mouseDown(makeTimelineMouseEvent(c, at, leftButton(), false, at));
}
void drag(juce::Component& c, juce::Point<float> to, juce::Point<float> from) {
    c.mouseDrag(makeDragEvent(c, to, from, leftButton()));
}
void release(juce::Component& c, juce::Point<float> to, juce::Point<float> from) {
    c.mouseUp(makeDragEvent(c, to, from, leftButton()));
}

const std::map<std::string, std::function<Surface(TwoClipBed&)>>& walkedSurfaces() {
    static const std::map<std::string, std::function<Surface(TwoClipBed&)>> surfaces{
        {"Source/UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.cpp",
         [](TwoClipBed& bed) {
             bed.split();
             return Surface{bed.lane(), bed.lane().getHandlesForTest(), bed.lane().getClipRect(bed.target)};
         }},
        {"Source/UI/Timeline/AudioClipEditor/AudioClipEditorComponent.h",
         [](TwoClipBed& bed) {
             bed.openEditor();
             return Surface{bed.editor(), bed.editor().getHandles(), bed.editor().pieceBounds(bed.target)};
         }},
    };
    return surfaces;
}

} // namespace

TEST(ClipHandlesHoverSweep, HoveringAnUnselectedClipShowsUsableHandlesOnEverySurface) {
    for (const auto& [file, open] : walkedSurfaces()) {
        TwoClipBed bed;
        const auto surface = open(bed);
        const juce::Point<float> body{(float)surface.target.getCentreX(), (float)surface.target.getBottom() - 4.0f};
        EXPECT_EQ(surface.handles.shownAmount(bed.target), 0.0f) << file;
        hover(surface.component, body);
        EXPECT_EQ(surface.handles.shownAmount(bed.target), 1.0f) << file;

        const auto from = surface.handles.rectsForClipForTest(bed.target).fadeIn.getCentre().toFloat();
        hover(surface.component, from);
        EXPECT_TRUE(surface.handles.tooltipAt(from.toInt()).isNotEmpty()) << file;
        press(surface.component, from);
        ASSERT_TRUE(surface.handles.isDragging()) << file;
        drag(surface.component, from.translated(60.0f, 0.0f), from);
        release(surface.component, from.translated(60.0f, 0.0f), from);
        EXPECT_GT(bed.doc.getClip(bed.target)->fadeInBeats, 0.0) << file;
        EXPECT_EQ(bed.doc.getClip(bed.shown)->fadeInBeats, 0.0) << file;
        EXPECT_EQ(bed.selection().getSelected(), std::vector<synth::ClipId>{bed.shown}) << file;
        ASSERT_TRUE(bed.undo.undo()) << file;
        EXPECT_EQ(bed.doc.getClip(bed.target)->fadeInBeats, 0.0) << file << ": one undo step";
    }
}

TEST(ClipHandlesHoverSweep, EveryHostOfTheHandlesIsWalked) {
    const std::regex implementer(R"((public|private|protected)\s+ClipFadeGainHandles::Host\b)");
    const auto found = synth::test::source_scan::countCallSites(implementer, "", {"ClipFadeGainHandles::Host"});
    EXPECT_FALSE(found.empty());
    for (const auto& [file, count] : found) {
        EXPECT_EQ(count, 1) << file;
        EXPECT_EQ(walkedSurfaces().count(file), 1u)
            << file << " shows clip handles: add it to walkedSurfaces() so its hover is checked";
    }
    EXPECT_EQ(found.size(), walkedSurfaces().size());
}

TEST(AudioClipEditorHover, APressOffTheThinLineOfAnotherPieceOnlyMakesItCurrent) {
    TwoClipBed bed;
    bed.openEditor();
    auto& editor = bed.editor();
    const auto rects = editor.getHandles().rectsForClipForTest(bed.target);
    EXPECT_EQ(rects.gain.getHeight(), ClipFadeGainHandles::kGainHoverHitHeight);
    const juce::Point<float> from{(float)rects.gain.getCentreX() + 20.0f, (float)rects.gainLineY + 6.0f};
    hover(editor, from);
    press(editor, from);
    EXPECT_FALSE(editor.getHandles().isDragging());
    EXPECT_EQ(editor.getClipId(), bed.target);
    drag(editor, from.translated(0.0f, -20.0f), from);
    release(editor, from.translated(0.0f, -20.0f), from);
    EXPECT_EQ(bed.doc.getClip(bed.target)->gainDb, 0.0);
}

TEST(AudioClipEditorHover, AnotherToolAndLeavingTheEditorHideAnotherPiecesHandles) {
    TwoClipBed bed;
    bed.openEditor();
    auto& editor = bed.editor();
    const auto at = editor.pieceBounds(bed.target).getCentre().toFloat().translated(0.0f, 30.0f);
    hover(editor, at);
    EXPECT_EQ(editor.getHandles().shownAmount(bed.target), 1.0f);
    editor.mouseExit(makeTimelineMouseEvent(editor, at, juce::ModifierKeys(), false, at));
    EXPECT_EQ(editor.getHandles().shownAmount(bed.target), 0.0f);
    bed.panel.setActiveTool(synth::ui::EditTool::Split);
    hover(editor, at);
    EXPECT_EQ(editor.getHandles().shownAmount(bed.target), 0.0f) << "the split tool cuts where it is pressed";
}
