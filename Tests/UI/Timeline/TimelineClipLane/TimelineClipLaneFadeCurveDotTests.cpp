// TimelineClipLaneFadeCurveDotTests.cpp -- the fade curve dot slides along its fade to the pointer and the drag bends
// the curve through the pointer, on the lane and in the audio clip editor, through their real mouse paths. The
// automation lane's half of "the line stays under the pointer" is AutomationLanesBendDragTests.cpp.
#include "../TimelinePanel/AudioClipEditorTestBed.h"
#include "Timeline/FadeCurve.h"
#include "TimelineClipLaneTestFixture.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"

using synth::ui::ClipFadeGainHandles;
using DotHandle = ClipFadeGainHandles::Handle;

namespace {

struct DotBed : ClipLaneFixture {
    synth::TrackId track;
    ClipId clip;

    DotBed() {
        track = doc.addTrack(TrackKind::Audio, "Audio");
        clip = doc.addClip(track, 0.0, 8.0, "Tone");
        doc.setClipAsset(clip, "Audio/tone.wav", 0.0);
        doc.setClipFades(clip, 3.0, 3.0); // 120 px each at 40 px per beat
        selection.setSelection({clip});
    }
    ClipFadeGainHandles& handles() { return lane.getHandlesForTest(); }
    ClipFadeGainHandles::Rects rects() { return handles().rectsForClipForTest(clip); }
    juce::Rectangle<int> body() { return lane.getClipRect(clip).reduced(1); }
    const synth::Clip& stored() { return *doc.getClip(clip); }
    // The point of a fade's slope `t` of the way from its silent end.
    juce::Point<float> onSlope(bool fadeIn, double t, double curve) {
        const auto b = body();
        const double x = fadeIn ? b.getX() + t * 120.0 : b.getRight() - t * 120.0;
        return {(float)std::lround(x), (float)(b.getBottom() - synth::fadeCurveGain(t, curve) * b.getHeight())};
    }
    void move(juce::Point<float> to) { lane.mouseMove(makeClipMouseEvent(lane, to, {}, false, to)); }
};

// How far `pointer` sits above the fade's curve at its x, in px (negative: below).
double aboveCurve(const juce::Rectangle<int>& body, bool fadeIn, juce::Point<float> pointer, double curve) {
    const double t = (fadeIn ? pointer.x - body.getX() : body.getRight() - pointer.x) / 120.0;
    return body.getBottom() - synth::fadeCurveGain(t, curve) * body.getHeight() - pointer.y;
}

} // namespace

TEST(ClipFadeCurveDot, SlidesAlongTheSlopeToThePointerOnBothFades) {
    DotBed bed;
    bed.doc.setClipFadeCurves(bed.clip, -0.4, 0.3);
    for (const bool fadeIn : {true, false}) {
        const double curve = fadeIn ? -0.4 : 0.3;
        for (const double t : {0.2, 0.4, 0.65, 0.8}) {
            const auto at = bed.onSlope(fadeIn, t, curve);
            bed.move(at);
            const auto r = bed.rects(); // no paint ran: the drawn dot follows the pointer's own event
            const auto& dot = fadeIn ? r.curveIn : r.curveOut;
            ASSERT_FALSE(dot.isEmpty()) << fadeIn << " " << t;
            EXPECT_NEAR(dot.getCentreX(), at.x, 1) << fadeIn << " " << t;
            EXPECT_NEAR(dot.getCentreY(), at.y, 1.5) << fadeIn << " " << t;
            EXPECT_EQ(ClipFadeGainHandles::handleAt(r, at.roundToInt()),
                      fadeIn ? DotHandle::CurveIn : DotHandle::CurveOut)
                << t;
        }
    }
    // Off both fades it rests half way again.
    bed.move({(float)bed.body().getCentreX(), (float)bed.body().getBottom() - 4.0f});
    EXPECT_NEAR(bed.rects().curveIn.getCentreX(), bed.body().getX() + 60, 1);
}

TEST(ClipFadeCurveDot, ADragBendsTheCurveThroughThePointerFromAnySpotWithNoJump) {
    for (const bool fadeIn : {true, false}) {
        for (const double t : {0.25, 0.6, 0.75}) {
            DotBed bed;
            // Taken off centre; on whole pixels, as a real pointer is.
            const auto from = bed.onSlope(fadeIn, t, 0.0).translated(2.0f, 3.0f).roundToInt().toFloat();
            const double grab = aboveCurve(bed.body(), fadeIn, from, 0.0);
            const auto curveNow = [&] {
                const auto v = bed.handles().getPreviewForTest();
                return fadeIn ? v.fadeInCurve : v.fadeOutCurve;
            };
            bed.lane.mouseDown(leftClick(bed.lane, from));
            ASSERT_EQ(bed.handles().getActiveHandleForTest(), fadeIn ? DotHandle::CurveIn : DotHandle::CurveOut)
                << fadeIn << " " << t;
            EXPECT_EQ(curveNow(), 0.0) << "a press bends nothing";
            for (const auto step : {juce::Point<float>(0.0f, -8.0f), juce::Point<float>(14.0f, -6.0f),
                                    juce::Point<float>(-10.0f, 7.0f)}) {
                const auto to = from + step;
                bed.lane.mouseDrag(leftDrag(bed.lane, to, from));
                EXPECT_NEAR(aboveCurve(bed.body(), fadeIn, to, curveNow()), grab, 1.0) << fadeIn << " " << t;
                const auto r = bed.rects();
                EXPECT_NEAR((fadeIn ? r.curveIn : r.curveOut).getCentreX(), to.x - 2.0f, 2) << "the dot goes with it";
            }
            bed.lane.mouseDrag(leftDrag(bed.lane, from, from));
            EXPECT_EQ(curveNow(), 0.0) << "back where it began";
            const int serial = bed.undo.getEditSerial();
            const auto to = from.translated(0.0f, -10.0f);
            bed.lane.mouseDrag(leftDrag(bed.lane, to, from));
            const double held = curveNow();
            EXPECT_GT(held, 0.0);
            bed.lane.mouseUp(leftDrag(bed.lane, to, from));
            EXPECT_EQ(fadeIn ? bed.stored().fadeInCurve : bed.stored().fadeOutCurve, held) << "what was drawn";
            EXPECT_EQ(bed.undo.getEditSerial(), serial + 1);
        }
    }
}

TEST(ClipFadeCurveDot, ShiftIsFineAndMayBePressedMidDragWithoutAJump) {
    DotBed bed;
    const auto from = bed.onSlope(true, 0.5, 0.0);
    bed.lane.mouseDown(leftClick(bed.lane, from));
    const auto to = from.translated(0.0f, -6.0f);
    bed.lane.mouseDrag(leftDrag(bed.lane, to, from));
    const double plain = bed.handles().getPreviewForTest().fadeInCurve;
    bed.lane.mouseDrag(leftDrag(bed.lane, to, from, juce::ModifierKeys::shiftModifier));
    EXPECT_EQ(bed.handles().getPreviewForTest().fadeInCurve, plain);
    bed.lane.mouseDrag(leftDrag(bed.lane, to.translated(0.0f, -10.0f), from, juce::ModifierKeys::shiftModifier));
    const double fine = bed.handles().getPreviewForTest().fadeInCurve;
    EXPECT_NEAR(aboveCurve(bed.body(), true, to.translated(0.0f, -1.0f), fine), 0.0, 1.0) << "a tenth of the travel";
    bed.lane.cancelDrag();
    EXPECT_EQ(bed.stored().fadeInCurve, 0.0);
}

// The volume line crosses the slope: the dot wins where the pointer is on it, the line keeps the press elsewhere.
TEST(ClipFadeCurveDot, TheDotWinsOnTheSlopeAndTheVolumeLineKeepsTheRest) {
    for (const bool selected : {true, false}) {
        DotBed bed;
        if (!selected)
            bed.selection.setSelection({});
        bed.move({(float)bed.body().getCentreX(), (float)bed.body().getCentreY()});
        const auto b = bed.body();
        const int lineY = bed.rects().gainLineY;
        const double crossing = (double)(b.getBottom() - lineY) / b.getHeight(); // straight fade: t == gain
        const juce::Point<float> on{(float)(b.getX() + crossing * 120.0), (float)lineY};
        bed.move(on);
        bed.lane.mouseDown(leftClick(bed.lane, on));
        EXPECT_EQ(bed.handles().getActiveHandleForTest(), DotHandle::CurveIn) << selected;
        bed.lane.cancelDrag();
        const juce::Point<float> off{(float)(b.getX() + 30), (float)lineY}; // the slope is far below the line here
        bed.move(off);
        bed.lane.mouseDown(leftClick(bed.lane, off));
        EXPECT_EQ(bed.handles().getActiveHandleForTest(), DotHandle::Gain) << selected;
        bed.lane.cancelDrag();
    }
}

TEST(ClipFadeCurveDot, EasesBackWhenThePointerLeavesAndLandsAtOnceUnderReducedMotion) {
    for (const bool reduced : {false, true}) {
        DotBed bed;
        synth::ui::setAnimationMode(reduced ? synth::ui::AnimationMode::reduced : synth::ui::AnimationMode::full);
        bed.handles().forceHoverFadeForTest(true);
        const auto at = bed.onSlope(true, 0.8, 0.0);
        bed.move(at);
        ASSERT_NEAR(bed.rects().curveIn.getCentreX(), at.x, 1);
        bed.lane.mouseExit(leftClick(bed.lane, {}));
        const int resting = bed.body().getX() + 60;
        if (!reduced) {
            bed.handles().stepHoverFadeForTest(40.0);
            const int mid = bed.rects().curveIn.getCentreX();
            EXPECT_GT(mid, resting + 1);
            EXPECT_LT(mid, (int)at.x);
            bed.handles().stepHoverFadeForTest(400.0);
        }
        EXPECT_NEAR(bed.rects().curveIn.getCentreX(), resting, 1) << reduced;
        synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
    }
}

TEST(ClipFadeCurveDot, FollowsThePointerInTheAudioClipEditorToo) {
    audio_editor_tests::AudioEditorBed bed;
    bed.doc.setClipFades(bed.audio, 3.0, 0.0);
    bed.doubleClickClip(bed.audio);
    auto& editor = bed.editor();
    auto& handles = editor.getHandles();
    const auto resting = handles.rectsForClipForTest(bed.audio).curveIn.getCentre().toFloat();
    ASSERT_FALSE(handles.rectsForClipForTest(bed.audio).curveIn.isEmpty());
    const auto at = resting.translated(12.0f, 0.0f);
    editor.mouseMove(makeTimelineMouseEvent(editor, at, juce::ModifierKeys(), false, at));
    EXPECT_NEAR(handles.rectsForClipForTest(bed.audio).curveIn.getCentreX(), at.x, 1);
    EXPECT_LT(handles.rectsForClipForTest(bed.audio).curveIn.getCentreY(), (int)resting.y) << "up the slope";
}
