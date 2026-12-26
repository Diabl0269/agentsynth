// TimelinePanelAudioClipEditorViewTests.cpp -- zoom, scroll, fit and playhead follow inside the audio clip editor,
// and that the view stays where it was put after an edit, through the wheel, pinch and key paths.

#include "../../Layout/ViewportDragFollow.h"
#include "AudioClipEditorTestBed.h"
#include "Transport/TransportService.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorViewport.h"
#include <gtest/gtest.h>

using audio_editor_tests::AudioEditorBed;
using audio_editor_tests::leftButton;
using synth::ui::AudioClipEditorComponent;

namespace {

constexpr int kLeft = AudioClipEditorComponent::kGutter;

int fitWidth(const AudioEditorBed& bed) {
    return const_cast<AudioEditorBed&>(bed).editor().getWidth() - kLeft - AudioClipEditorComponent::kRightPad;
}

juce::KeyPress shiftZ() { return juce::KeyPress('z', juce::ModifierKeys::shiftModifier, 'Z'); }
juce::KeyPress plainZ() { return juce::KeyPress('z', juce::ModifierKeys(), 'z'); }

juce::MouseWheelDetails wheelOf(float dx, float dy) {
    juce::MouseWheelDetails w{};
    w.deltaX = dx;
    w.deltaY = dy;
    w.isReversed = false;
    w.isSmooth = true;
    w.isInertial = false;
    return w;
}

// An 8 beat clip, open and zoomed 4x about its middle.
struct ZoomedBed : AudioEditorBed {
    ZoomedBed() {
        panel.openClipEditor(audio);
        editor().zoomHorizontal(4.0);
    }
    double ppb() { return editor().getViewState().pixelsPerBeat; }
    double first() { return editor().getViewState().firstVisibleBeat; }
};

} // namespace

TEST(AudioClipEditorView, ALongRecordingOpensWithAllOfItInView) {
    AudioEditorBed bed;
    bed.doc.resizeClip(bed.audio, 4000.0);
    bed.panel.openClipEditor(bed.audio);
    const auto body = bed.editor().clipBodyBounds();
    EXPECT_EQ(body.getX(), kLeft);
    EXPECT_NEAR(body.getRight(), kLeft + fitWidth(bed), 1);
    bed.editor().zoomHorizontal(0.5);
    EXPECT_NEAR(bed.editor().clipBodyBounds().getRight(), kLeft + fitWidth(bed), 1) << "fit is as far out as it goes";
}

TEST(AudioClipEditorView, AZoomStaysWhereItWasPutAfterAnEditAndItsUndo) {
    ZoomedBed bed;
    EXPECT_DOUBLE_EQ(bed.ppb(), 4.0 * fitWidth(bed) / 8.0);
    const double ppb = bed.ppb(), first = bed.first();
    EXPECT_GT(first, 0.0) << "zoomed about the middle";
    EXPECT_TRUE(bed.editor().keyPressed(juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_DOUBLE_EQ(bed.ppb(), ppb);
    EXPECT_DOUBLE_EQ(bed.first(), first);
    bed.undo.undo();
    EXPECT_DOUBLE_EQ(bed.ppb(), ppb);
    EXPECT_DOUBLE_EQ(bed.first(), first);
}

TEST(AudioClipEditorView, TheSongFitKeyShowsTheWholeClipAgainAndPreviousGoesBack) {
    ZoomedBed bed;
    const double zoomed = bed.ppb();
    EXPECT_TRUE(bed.editor().keyPressed(shiftZ()));
    EXPECT_DOUBLE_EQ(bed.ppb(), fitWidth(bed) / 8.0);
    EXPECT_EQ(bed.editor().clipBodyBounds().getX(), kLeft);
    EXPECT_TRUE(bed.editor().viewport().isFitted());
    EXPECT_TRUE(bed.editor().keyPressed(juce::KeyPress(
        'z', juce::ModifierKeys(juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier), 'Z')));
    EXPECT_DOUBLE_EQ(bed.ppb(), zoomed);
}

TEST(AudioClipEditorView, TheSelectionFitKeyFitsTheClipAndLeavesTheLanesAlone) {
    ZoomedBed bed;
    const auto lanes = bed.panel.getViewState().view();
    EXPECT_TRUE(bed.editor().keyPressed(plainZ()));
    EXPECT_DOUBLE_EQ(bed.ppb(), fitWidth(bed) / 8.0);
    EXPECT_TRUE(bed.panel.getViewState().view() == lanes);
}

TEST(AudioClipEditorView, AResizeRefitsAFittedViewAndKeepsAZoomedOne) {
    AudioEditorBed bed;
    bed.panel.openClipEditor(bed.audio);
    bed.panel.setSize(900, 360);
    EXPECT_DOUBLE_EQ(bed.editor().getViewState().pixelsPerBeat, fitWidth(bed) / 8.0);
    bed.editor().zoomHorizontal(4.0);
    const double ppb = bed.editor().getViewState().pixelsPerBeat;
    bed.panel.setSize(1200, 360);
    EXPECT_DOUBLE_EQ(bed.editor().getViewState().pixelsPerBeat, ppb);
}

TEST(AudioClipEditorView, TheWheelScrollsAndZoomsTheEditorAndNeverTheHiddenLanes) {
    ZoomedBed bed;
    auto& editor = bed.editor();
    const auto lanes = bed.panel.getViewState().view();
    const double first = bed.first(), ppb = bed.ppb();
    const juce::Point<float> at{600.0f, 100.0f};

    editor.mouseWheelMove(makeClickEvent(editor, at), wheelOf(0.0f, -0.1f));
    EXPECT_GT(bed.first(), first) << "a plain wheel scrolls the audio";
    EXPECT_DOUBLE_EQ(bed.ppb(), ppb);

    const double beatUnder = editor.getViewState().xToBeat(at.x - kLeft);
    editor.mouseWheelMove(makeClickEvent(editor, at, juce::ModifierKeys(juce::ModifierKeys::commandModifier)),
                          wheelOf(0.0f, 0.1f));
    EXPECT_GT(bed.ppb(), ppb);
    EXPECT_NEAR(editor.getViewState().xToBeat(at.x - kLeft), beatUnder, 1.0e-6) << "about the pointer";

    // Over the ruler above the editor the events reach the panel.
    auto& ruler = bed.panel.getRuler();
    const double before = bed.ppb();
    bed.panel.mouseWheelMove(
        makeClickEvent(ruler, {600.0f, 10.0f}, juce::ModifierKeys(juce::ModifierKeys::commandModifier)),
        wheelOf(0.0f, 0.1f));
    EXPECT_GT(bed.ppb(), before);
    bed.panel.mouseMagnify(makeClickEvent(ruler, {600.0f, 10.0f}), 1.5f);
    EXPECT_NEAR(bed.ppb(), before * 1.5 * std::exp(0.2), 1.0e-3);
    EXPECT_TRUE(bed.panel.getViewState().view() == lanes) << "the hidden lanes did not move";
}

TEST(AudioClipEditorView, ScrollingStopsAtTheEndsOfTheClip) {
    ZoomedBed bed;
    bed.editor().viewport().scrollPixels(1.0e6);
    EXPECT_NEAR(bed.editor().clipBodyBounds().getRight(), kLeft + fitWidth(bed), 1);
    bed.editor().viewport().scrollPixels(-1.0e6);
    EXPECT_DOUBLE_EQ(bed.first(), 0.0);
}

TEST(AudioClipEditorView, TheViewFollowsThePlayheadWhilePlayingUntilScrolledByHand) {
    synth::TransportService transport;
    transport.prepare(48000.0, 512);
    AudioEditorBed bed;
    bed.panel.setTransport(&transport);
    bed.panel.setFollowPlayheadEnabled(true);
    bed.panel.openClipEditor(bed.audio);
    auto& editor = bed.editor();
    editor.zoomHorizontal(4.0); // 2 beats across
    editor.viewport().scrollPixels(-1.0e6);
    editor.setPlayheadBeat(6.0);
    EXPECT_DOUBLE_EQ(editor.getViewState().firstVisibleBeat, 0.0) << "a stopped transport never moves the view";

    ASSERT_TRUE(transport.play());
    transport.tick(64);
    editor.setPlayheadBeat(6.5);
    const auto& view = editor.getViewState();
    EXPECT_GT(view.firstVisibleBeat, 4.0);
    EXPECT_GE(editor.beatToX(6.5), kLeft);
    EXPECT_LE(editor.beatToX(6.5), kLeft + fitWidth(bed));

    editor.viewport().scrollPixels(-1.0e6);
    editor.setPlayheadBeat(7.0);
    EXPECT_DOUBLE_EQ(view.firstVisibleBeat, 0.0) << "scrolled by hand: the view stays";
    bed.panel.setFollowPlayheadEnabled(false);
    bed.panel.setFollowPlayheadEnabled(true);
    editor.setPlayheadBeat(7.5);
    EXPECT_GT(view.firstVisibleBeat, 4.0) << "switching follow back on picks the playhead up";
}

TEST(AudioClipEditorView, AFadeDragHeldAtAnEdgeScrollsTheView) {
    ZoomedBed bed;                                                           // 4x: 2 beats fill the fit width
    bed.panel.getViewState().snap = synth::ui::TimelineViewState::Snap::Off; // a beat is wider than the scroll
    auto& editor = bed.editor();
    juce::Point<float> from, at;
    // The clip's start on screen, and the fade in ending `beats` in, its handle there to press.
    const auto press = [&](double beats) {
        editor.viewport().scrollPixels(-1.0e6);
        bed.doc.setClipFades(bed.audio, beats, 0.0);
        from = at = bed.handleCentre(synth::ui::ClipFadeGainHandles::Handle::FadeIn);
        editor.mouseDown(makeTimelineMouseEvent(editor, from, leftButton(), false, from));
    };
    const auto drag = [&](float x) {
        at.x = x;
        editor.mouseDrag(makeTimelineMouseEvent(editor, at, leftButton(), true, from));
    };
    const auto release = [&] { editor.mouseUp(makeTimelineMouseEvent(editor, at, leftButton(), true, from)); };
    const auto where = [&] { return bed.first(); };

    viewport_drag_follow::expectPressInZoneHoldsStill({[&] {
                                                           press(2.0); // the handle sits in the right edge zone
                                                           drag(from.x);
                                                       },
                                                       [&] {
                                                           drag(at.x);
                                                           editor.tickEdgeScrollForTest();
                                                       },
                                                       [&] { drag(at.x + 6.0f); }, where, release});

    viewport_drag_follow::expectPastWindowFollows(
        {[&] { press(1.0); }, [&](float past) { drag((float)editor.getWidth() + past); },
         [&] { editor.tickEdgeScrollForTest(); }, where,
         [&] { return editor.beatToX(editor.getHandles().getPreviewForTest().fadeInBeats) <= editor.getWidth(); },
         release});
    EXPECT_GT(bed.stored().fadeInBeats, 2.0) << "the fade reached what scrolled in";
    EXPECT_FALSE(editor.isEdgeScrollRunningForTest());
}
