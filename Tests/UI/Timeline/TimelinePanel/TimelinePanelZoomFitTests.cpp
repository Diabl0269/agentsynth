// TimelinePanelZoomFitTests.cpp -- zoom to fit (timelineZoomToSong / ToSelection / ToLoop / Previous): the view lands
// with the span edge to edge, the clamps stay TimelineViewState's, "previous" swaps back, the view glides (and lands at
// once without motion), and the keys are rebindable Timeline actions.

#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/TransportService.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineViewFit.h"
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace {

using synth::ui::TimelineViewState;
using synth::ui::ViewFitKind;

juce::KeyPress keyZ() { return juce::KeyPress('z', juce::ModifierKeys(), 0); }
juce::KeyPress keyShiftZ() { return juce::KeyPress('z', juce::ModifierKeys::shiftModifier, 0); }
juce::KeyPress keyAltZ() { return juce::KeyPress('z', juce::ModifierKeys::altModifier, 0); }
juce::KeyPress keyAltShiftZ() {
    return juce::KeyPress('z', juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier, 0);
}

struct FitPanel {
    synth::TimelineDoc doc;
    synth::TransportService transport;
    synth::ui::TimelinePanelComponent panel;
    synth::ClipId first, second, last;
    juce::StringArray toasts;

    FitPanel() {
        transport.prepare(48000.0, 512);
        const auto lead = doc.addTrack(synth::TrackKind::Midi, "Lead");
        first = doc.addClip(lead, 8.0, 4.0, "A");
        second = doc.addClip(lead, 16.0, 4.0, "B");
        last = doc.addClip(lead, 96.0, 8.0, "C"); // the song ends at beat 104
        panel.setTimelineDoc(&doc);
        panel.setTransport(&transport);
        panel.setSize(1200, 600);
        panel.onShowMessage = [this](const juce::String& text) { toasts.add(text); };
    }
    TimelineViewState& view() { return panel.getViewState(); }
    double width() { return (double)panel.getRuler().getWidth(); }
    // Whether [start, end] is on screen with the fit's margin, filling the width.
    void expectFills(double start, double end) {
        // The origin stops at beat 0, so a span from the start has no left margin.
        EXPECT_NEAR(view().beatToX(start), start == 0.0 ? 0.0 : TimelineViewState::kFitMarginPx, 0.5);
        EXPECT_NEAR(view().beatToX(end), width() - TimelineViewState::kFitMarginPx, 0.5);
    }
};

} // namespace

TEST(ZoomFitTest, TheViewFittingASpanPutsItsEdgesAMarginFromTheSides) {
    TimelineViewState state;
    const auto v = state.viewFitting(10.0, 30.0, 1000.0);
    state.setView(v);
    EXPECT_NEAR(state.beatToX(10.0), TimelineViewState::kFitMarginPx, 1e-6);
    EXPECT_NEAR(state.beatToX(30.0), 1000.0 - TimelineViewState::kFitMarginPx, 1e-6);
}

TEST(ZoomFitTest, TheClampsStayWithTheViewState) {
    TimelineViewState state;
    state.maxPixelsPerBeat = 512.0;
    const auto tiny = state.viewFitting(10.0, 10.001, 1000.0);
    EXPECT_DOUBLE_EQ(tiny.pixelsPerBeat, 512.0) << "a span too short for the ceiling stops at it";
    EXPECT_NEAR(tiny.firstVisibleBeat + 500.0 / 512.0, 10.0005, 1e-6) << "and sits in the middle";
    const auto huge = state.viewFitting(0.0, 100000.0, 1000.0);
    EXPECT_DOUBLE_EQ(huge.pixelsPerBeat, TimelineViewState::kMinPixelsPerBeat);
    const auto nearStart = state.viewFitting(0.0, 1.0, 1000.0);
    EXPECT_GE(nearStart.firstVisibleBeat, 0.0);
    state.setView({1.0e9, -5.0});
    EXPECT_LE(state.pixelsPerBeat, 512.0);
    EXPECT_EQ(state.firstVisibleBeat, 0.0);
}

TEST(ZoomFitTest, TheGlideMovesTheCentreLinearlyAndTheZoomGeometricallyAndLandsExactly) {
    const TimelineViewState::View from{24.0, 0.0}, to{96.0, 40.0};
    namespace vf = synth::ui::viewfit;
    EXPECT_EQ(vf::glideFrame(from, to, 1000.0, 0.0), from);
    EXPECT_EQ(vf::glideFrame(from, to, 1000.0, 1.0), to);
    const auto mid = vf::glideFrame(from, to, 1000.0, 0.5);
    EXPECT_NEAR(mid.pixelsPerBeat, 48.0, 1e-9) << "halfway in zoom is the geometric mean";
    const auto centre = [](const TimelineViewState::View& v) { return v.firstVisibleBeat + 500.0 / v.pixelsPerBeat; };
    EXPECT_NEAR(centre(mid), 0.5 * (centre(from) + centre(to)), 1e-9);
}

TEST(ZoomFitTest, OnlyAShownPanelWithMotionOnGlides) {
    namespace vf = synth::ui::viewfit;
    EXPECT_TRUE(vf::animates(true, false, false));
    EXPECT_FALSE(vf::animates(false, false, false)) << "off screen";
    EXPECT_FALSE(vf::animates(true, true, false)) << "Reduce Motion";
    EXPECT_FALSE(vf::animates(true, false, true)) << "Animations off";
}

TEST(ZoomFitTest, TheFourActionsAreTimelineKeysWithUnclashingDefaults) {
    ShortcutManager manager;
    const std::pair<const char*, juce::KeyPress> expected[] = {{"timelineZoomToSelection", keyZ()},
                                                               {"timelineZoomToSong", keyShiftZ()},
                                                               {"timelineZoomToLoop", keyAltZ()},
                                                               {"timelineZoomPrevious", keyAltShiftZ()}};
    for (const auto& [id, key] : expected) {
        EXPECT_EQ(manager.getBinding(id), key) << id;
        EXPECT_EQ(ShortcutManager::getCategory(id), ShortcutCategory::Timeline) << id;
        EXPECT_TRUE(ShortcutManager::getActionDescription(id).isNotEmpty()) << id;
        EXPECT_TRUE(manager.getConflictingAction(id, key).isEmpty()) << id;
    }
}

TEST(ZoomFitTest, ShiftZAsTheOsDeliversItStillMeansTheWholeSong) {
    FitPanel f;
    f.panel.setShortcutManager(nullptr);
    EXPECT_TRUE(f.panel.keyPressed(juce::KeyPress('Z', juce::ModifierKeys::shiftModifier, 'Z')));
}

TEST(ZoomFitTest, ZoomToSongShowsEveryClipEdgeToEdgeFromBeatZero) {
    FitPanel f;
    f.view().setView({200.0, 50.0}); // far in, away from the clips
    ShortcutManager manager;
    f.panel.setShortcutManager(&manager);
    EXPECT_TRUE(f.panel.keyPressed(keyShiftZ()));
    f.expectFills(0.0, 104.0);
    EXPECT_TRUE(f.toasts.isEmpty());
}

TEST(ZoomFitTest, ZoomToSelectionFillsTheWidthWithTheSelectedClips) {
    FitPanel f;
    f.panel.getClipSelection().setSelection({f.first, f.second});
    EXPECT_TRUE(f.panel.keyPressed(keyZ()));
    f.expectFills(8.0, 20.0);
}

TEST(ZoomFitTest, ZoomToSelectionFallsBackToTheRangeAndOtherwiseSaysWhatToDo) {
    FitPanel f;
    const auto track = f.doc.getTracks().front().id;
    f.panel.getClipLaneArea().setRange(track, 32.0, track, 48.0);
    EXPECT_TRUE(f.panel.keyPressed(keyZ()));
    f.expectFills(32.0, 48.0);

    FitPanel none;
    const auto before = none.view().view();
    EXPECT_TRUE(none.panel.keyPressed(keyZ())) << "answered, not dropped";
    EXPECT_EQ(none.view().view(), before);
    ASSERT_EQ(none.toasts.size(), 1);
    EXPECT_TRUE(none.toasts[0].contains("Select"));
}

TEST(ZoomFitTest, ZoomToLoopFitsTheLocatorsAndSaysWhatToDoWithoutOne) {
    FitPanel f;
    EXPECT_TRUE(synth::ui::viewfit::nothingToFitMessage(ViewFitKind::Loop).contains("loop"));
    f.transport.setLoop(24.0, 40.0, false);
    f.transport.tick(64);
    EXPECT_TRUE(f.panel.keyPressed(keyAltZ()));
    f.expectFills(24.0, 40.0);
}

TEST(ZoomFitTest, AnEmptySongHasNothingToFitAndSaysSo) {
    synth::TimelineDoc doc;
    synth::TransportService transport;
    synth::ui::TimelinePanelComponent panel;
    juce::StringArray toasts;
    panel.setTimelineDoc(&doc);
    panel.setTransport(&transport);
    panel.setSize(1200, 600);
    panel.onShowMessage = [&toasts](const juce::String& t) { toasts.add(t); };
    EXPECT_TRUE(panel.keyPressed(keyShiftZ()));
    EXPECT_EQ(toasts.size(), 1);
}

TEST(ZoomFitTest, PreviousZoomSwapsBackAndForthBetweenTheFitAndTheViewBeforeIt) {
    FitPanel f;
    f.view().setView({60.0, 12.0});
    const auto before = f.view().view();
    EXPECT_TRUE(f.panel.keyPressed(keyAltShiftZ())) << "no earlier zoom yet: answered with a toast";
    EXPECT_EQ(f.toasts.size(), 1);
    EXPECT_EQ(f.view().view(), before);

    EXPECT_TRUE(f.panel.keyPressed(keyShiftZ()));
    const auto fitted = f.view().view();
    EXPECT_NE(fitted, before);
    EXPECT_TRUE(f.panel.keyPressed(keyAltShiftZ()));
    EXPECT_EQ(f.view().view(), before);
    EXPECT_TRUE(f.panel.keyPressed(keyAltShiftZ()));
    EXPECT_EQ(f.view().view(), fitted) << "and forward again";
}

TEST(ZoomFitTest, AFitThatChangesNothingKeepsTheEarlierPreviousZoom) {
    FitPanel f;
    f.view().setView({60.0, 12.0});
    const auto before = f.view().view();
    f.panel.keyPressed(keyShiftZ());
    f.panel.keyPressed(keyShiftZ()); // already there
    f.panel.keyPressed(keyAltShiftZ());
    EXPECT_EQ(f.view().view(), before);
}

TEST(ZoomFitTest, AFitStopsFollowingThePlayheadLikeAManualScroll) {
    FitPanel f;
    f.panel.setFollowPlayheadEnabled(true);
    f.panel.keyPressed(keyShiftZ());
    EXPECT_FALSE(f.panel.isFollowPlayheadEnabled());
}

TEST(ZoomFitTest, WithAClipEditorOpenTheKeyIsLeftToTheEditor) {
    FitPanel f;
    f.panel.openPianoRoll(f.first);
    ASSERT_TRUE(f.panel.clipEditorOpen());
    const auto before = f.view().view();
    f.panel.keyPressed(keyShiftZ());
    EXPECT_EQ(f.view().view(), before);
}

TEST(ZoomFitTest, ARebindMovesTheKeyAndAClearedKeyDoesNothing) {
    FitPanel f;
    ShortcutManager manager;
    f.panel.setShortcutManager(&manager);
    manager.setBinding("timelineZoomToSong", juce::KeyPress('g', juce::ModifierKeys(), 0));
    const auto before = f.view().view();
    f.panel.keyPressed(keyShiftZ());
    EXPECT_EQ(f.view().view(), before) << "the old chord is free";
    f.panel.keyPressed(juce::KeyPress('g', juce::ModifierKeys(), 0));
    EXPECT_NE(f.view().view(), before);
}

TEST(ZoomFitTest, AGlideRunsInFramesAndLandsOnTheTarget) {
    FitPanel f;
    auto& fit = f.panel.viewFit();
    fit.setAnimateForTest(true);
    f.view().setView({60.0, 12.0});
    const auto start = f.view().view();
    fit.run(ViewFitKind::Song);
    EXPECT_TRUE(fit.isGliding());
    EXPECT_EQ(f.view().view(), start) << "nothing jumps on the first press";
    fit.stepForTest(80.0);
    const auto mid = f.view().view();
    EXPECT_NE(mid, start);
    fit.stepForTest(synth::ui::viewfit::kGlideMs);
    EXPECT_FALSE(fit.isGliding());
    f.expectFills(0.0, 104.0);
}

TEST(ZoomFitTest, AWheelZoomMidGlideEndsTheGlide) {
    FitPanel f;
    auto& fit = f.panel.viewFit();
    fit.setAnimateForTest(true);
    f.view().setView({60.0, 12.0});
    fit.run(ViewFitKind::Song);
    fit.stepForTest(40.0);
    f.panel.zoomTimelineHorizontal(1.5); // the hand takes over
    const auto taken = f.view().view();
    fit.stepForTest(100.0);
    EXPECT_EQ(f.view().view(), taken);
    EXPECT_FALSE(fit.isGliding());
}

TEST(ZoomFitTest, UnderReduceMotionTheViewLandsAtOnce) {
    synth::ui::setReducedMotionForTest(true);
    FitPanel f;
    f.view().setView({60.0, 12.0});
    f.panel.keyPressed(keyShiftZ());
    EXPECT_FALSE(f.panel.viewFit().isGliding());
    f.expectFills(0.0, 104.0);
    synth::ui::setReducedMotionForTest(std::nullopt);
}
