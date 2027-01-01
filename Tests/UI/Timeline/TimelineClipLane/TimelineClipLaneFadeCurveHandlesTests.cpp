// TimelineClipLaneFadeCurveHandlesTests.cpp -- the round dot on each fade's slope that bends it, the keys that bend
// it, and Shift as a fine, off-grid fade drag, all through the lane's real mouse and key paths.
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/FadeCurve.h"
#include "TimelineClipLaneTestFixture.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Timeline/ClipAccessibilityText.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"

using synth::ui::ClipFadeGainHandles;
using CurveHandle = ClipFadeGainHandles::Handle;

namespace {

constexpr int kShiftKey = juce::ModifierKeys::shiftModifier;

struct CurveBed : ClipLaneFixture {
    synth::TrackId track;
    ClipId clip;

    CurveBed() {
        track = doc.addTrack(TrackKind::Audio, "Audio");
        clip = doc.addClip(track, 0.0, 8.0, "Tone");
        doc.setClipAsset(clip, "Audio/tone.wav", 0.0);
        doc.setClipFades(clip, 2.0, 2.0); // 80 px each at 40 px per beat
        selection.setSelection({clip});
    }
    ClipFadeGainHandles& handles() { return lane.getHandlesForTest(); }
    ClipFadeGainHandles::Rects rects() { return handles().rectsForClipForTest(clip); }
    const synth::Clip& stored() { return *doc.getClip(clip); }
    bool key(int code, int mods) { return lane.keyPressed(juce::KeyPress(code, juce::ModifierKeys(mods), 0)); }
};

} // namespace

TEST(ClipFadeCurveHandles, EachFadeShowsADotHalfWayAlongItsSlopeOnTheCurve) {
    CurveBed bed;
    const auto r = bed.rects();
    ASSERT_FALSE(r.curveIn.isEmpty());
    ASSERT_FALSE(r.curveOut.isEmpty());
    const auto body = bed.lane.getClipRect(bed.clip).reduced(1);
    EXPECT_NEAR(r.curveIn.getCentreX(), body.getX() + 40, 1) << "half way along a 2-beat fade";
    EXPECT_NEAR(r.curveIn.getCentreY(), body.getBottom() - body.getHeight() / 2, 1) << "straight: half way up";
    EXPECT_NEAR(r.curveOut.getCentreX(), body.getRight() - 40, 1);

    bed.doc.setClipFadeCurves(bed.clip, 1.0, 0.0);
    const auto bent = bed.rects();
    const double along = (bent.curveIn.getCentreX() - body.getX()) / 80.0;
    EXPECT_LT(along, 0.5) << "half way would be in the name strip, so the dot moves towards the silent end";
    EXPECT_GE(bent.curveIn.getY(), bed.lane.getClipRect(bed.clip).getY() + ClipFadeGainHandles::kNameStripHeight);
    EXPECT_NEAR(bent.curveIn.getCentreY(), body.getBottom() - synth::fadeCurveGain(along, 1.0) * body.getHeight(), 3)
        << "the dot rides the bent slope";
    EXPECT_EQ(ClipFadeGainHandles::handleAt(bent, bent.curveIn.getCentre()), CurveHandle::CurveIn);
    EXPECT_EQ(ClipFadeGainHandles::handleAt(bent, bent.fadeIn.getCentre()), CurveHandle::FadeIn) << "corner first";

    bed.doc.setClipFades(bed.clip, 0.25, 0.0); // 10 px: too short for a dot
    EXPECT_TRUE(bed.rects().curveIn.isEmpty());
    EXPECT_TRUE(bed.rects().curveOut.isEmpty()) << "no fade, no dot";
}

TEST(ClipFadeCurveHandles, DraggingADotUpBendsTheFadeAndTheReleaseIsOneUndoStep) {
    CurveBed bed;
    const int serial = bed.undo.getEditSerial();
    const auto from = centreOf(bed.rects().curveIn);
    bed.lane.mouseDown(leftClick(bed.lane, from));
    ASSERT_EQ(bed.handles().getActiveHandleForTest(), CurveHandle::CurveIn);
    bed.lane.mouseDrag(leftDrag(bed.lane, from.translated(3.0f, -40.0f), from));
    const double bent = bed.handles().getPreviewForTest().fadeInCurve;
    EXPECT_EQ(bent, 1.0) << "40 px up is past the top of the clip";
    EXPECT_EQ(bed.handles().readout(), "Curve +100%");
    EXPECT_EQ(bed.handles().getPreviewForTest().fadeInBeats, 2.0) << "a bend never moves the fade's length";
    EXPECT_EQ(bed.stored().fadeInCurve, 0.0);
    bed.lane.mouseUp(leftDrag(bed.lane, from.translated(3.0f, -40.0f), from));
    EXPECT_EQ(bed.stored().fadeInCurve, bent);
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 1);

    // Down past the end clamps at -100%, Shift is a tenth of the travel.
    const auto out = centreOf(bed.rects().curveOut);
    bed.lane.mouseDown(leftClick(bed.lane, out, kShiftKey));
    bed.lane.mouseDrag(leftDrag(bed.lane, out.translated(0.0f, 50.0f), out, kShiftKey));
    const double fine = bed.handles().getPreviewForTest().fadeOutCurve;
    EXPECT_LT(fine, 0.0);
    EXPECT_GT(fine, -0.3) << "5 px of a 50 px pull";
    EXPECT_EQ(bed.handles().readout(), ClipFadeGainHandles::curveText(fine));
    bed.lane.mouseDrag(leftDrag(bed.lane, out.translated(0.0f, 5000.0f), out));
    EXPECT_EQ(bed.handles().getPreviewForTest().fadeOutCurve, -1.0);
    bed.lane.cancelDrag();
    EXPECT_EQ(bed.stored().fadeOutCurve, 0.0);

    ASSERT_TRUE(bed.undo.undo());
    EXPECT_EQ(bed.stored().fadeInCurve, 0.0);
}

TEST(ClipFadeCurveHandles, ADoubleClickOnADotStraightensItAndDoesNotOpenTheClip) {
    CurveBed bed;
    bed.doc.setClipFadeCurves(bed.clip, 0.6, 0.0);
    int opened = 0;
    bed.lane.onClipDoubleClicked = [&](ClipId) { ++opened; };
    const int serial = bed.undo.getEditSerial();
    const auto dot = centreOf(bed.rects().curveIn);
    bed.lane.mouseDown(leftClick(bed.lane, dot));
    bed.lane.mouseUp(leftClick(bed.lane, dot));
    bed.lane.mouseDown(leftClick(bed.lane, dot)); // the double-click's second press starts a drag of the dot
    bed.lane.mouseUp(leftClick(bed.lane, dot));
    bed.lane.mouseDoubleClick(leftClick(bed.lane, dot));
    EXPECT_EQ(bed.stored().fadeInCurve, 0.0);
    EXPECT_EQ(opened, 0) << "the clip under the dot does not open";
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 1) << "one undo step";
    EXPECT_FALSE(bed.handles().isDragging());
    EXPECT_TRUE(bed.undo.undo());
    EXPECT_NEAR(bed.stored().fadeInCurve, 0.6, 1e-9);
}

TEST(ClipFadeCurveHandles, TheKeysBendEachFadeAndAGainNudgeKeepsTheCurves) {
    CurveBed bed;
    constexpr int kShiftAlt = juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier;
#if JUCE_MAC
    constexpr int kOutChord = juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier;
#else
    constexpr int kOutChord =
        juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier;
#endif
    const int serial = bed.undo.getEditSerial();
    EXPECT_TRUE(bed.key(juce::KeyPress::upKey, kShiftAlt));
    EXPECT_NEAR(bed.stored().fadeInCurve, 0.1, 1e-9);
    EXPECT_TRUE(bed.key(juce::KeyPress::downKey, kOutChord));
    EXPECT_NEAR(bed.stored().fadeOutCurve, -0.1, 1e-9);
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 2) << "one undo step per key";
    for (int i = 0; i < 15; ++i)
        bed.key(juce::KeyPress::upKey, kShiftAlt);
    EXPECT_EQ(bed.stored().fadeInCurve, 1.0) << "clamped";

    // A gain nudge rewrites the clip's levels, and must carry the curves through.
    EXPECT_TRUE(bed.key(juce::KeyPress::upKey, kShiftKey));
    EXPECT_EQ(bed.stored().fadeInCurve, 1.0);
    EXPECT_NEAR(bed.stored().fadeOutCurve, -0.1, 1e-9);
    EXPECT_NEAR(bed.stored().gainDb, 0.5, 1e-9);
}

// Each platform's default chord bends the fade out, whichever platform runs the test: the lane reads the manager's
// binding, and the fade out's chord is Ctrl+Alt on the Mac but Ctrl+Alt+Shift elsewhere.
TEST(ClipFadeCurveHandles, TheFadeOutDefaultChordOfEachPlatformBendsTheFadeOut) {
    using Platform = ShortcutManager::DefaultsPlatform;
    for (const auto platform : {Platform::Mac, Platform::Other}) {
        CurveBed bed;
        ShortcutManager manager;
        manager.setDefaultsPlatform(platform);
        bed.lane.setShortcutManager(&manager);
        const auto down = manager.getBinding("timelineClipFadeOutCurveDown");
        const auto up = manager.getBinding("timelineClipFadeOutCurveUp");
        const int mods = juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier |
                         (platform == Platform::Mac ? 0 : juce::ModifierKeys::shiftModifier);
        EXPECT_EQ(down.getModifiers().getRawFlags(), mods);
        EXPECT_TRUE(bed.key(down.getKeyCode(), down.getModifiers().getRawFlags()));
        EXPECT_NEAR(bed.stored().fadeOutCurve, -0.1, 1e-9);
        EXPECT_TRUE(bed.key(up.getKeyCode(), up.getModifiers().getRawFlags()));
        EXPECT_NEAR(bed.stored().fadeOutCurve, 0.0, 1e-9);
        EXPECT_EQ(bed.stored().fadeInCurve, 0.0);
        bed.lane.setShortcutManager(nullptr);
    }
}

TEST(ClipFadeCurveHandles, TheDotsTooltipAndCursorNameTheDragAndTheKeys) {
    CurveBed bed;
    const auto dot = bed.rects().curveIn.getCentre();
    const auto tip = bed.handles().tooltipAt(dot);
    EXPECT_TRUE(tip.startsWith("Fade in curve, Straight")) << tip;
    EXPECT_TRUE(tip.contains("Shift")) << tip;
    EXPECT_TRUE(tip.contains("double-click")) << tip;
    EXPECT_TRUE(tip.contains("Shift+Alt+Up / Down")) << tip;
    EXPECT_TRUE(bed.handles().tooltipAt(bed.rects().curveOut.getCentre()).contains("Up / Down"));
    EXPECT_TRUE(bed.handles().setCursorAt(dot));
    EXPECT_EQ(ClipFadeGainHandles::curveText(0.0), "Straight");
    EXPECT_EQ(ClipFadeGainHandles::curveText(-0.35), "Curve -35%");

    bed.doc.setClipFadeCurves(bed.clip, 0.4, 0.0);
    const auto text = synth::ui::describeClipForAccessibility(bed.stored(), *bed.doc.getTrackForClip(bed.clip), 4.0);
    EXPECT_TRUE(text.contains("fade in 2 beats curved +40%")) << text;
    EXPECT_TRUE(text.contains("fade out 2 beats,") || text.endsWith("fade out 2 beats")) << "a straight fade says none";

    auto* anchor = bed.lane.findChildWithID("clipHandleCurveIn");
    ASSERT_NE(anchor, nullptr);
    juce::Image image(juce::Image::ARGB, bed.lane.getWidth(), bed.lane.getHeight(), true, juce::SoftwareImageType());
    {
        juce::Graphics g(image);
        bed.lane.paintEntireComponent(g, false);
    }
    EXPECT_TRUE(anchor->isVisible());
    EXPECT_EQ(anchor->getBounds(), bed.rects().curveIn);
}

// A plain fade drag snaps to the grid as it always did; with Shift it moves a tenth as far and lands between grid
// lines.
TEST(ClipFadeCurveHandles, ShiftMakesAFadeDragFineAndOffTheGridAndAPlainOneStillSnaps) {
    CurveBed bed;
    bed.doc.setClipFades(bed.clip, 0.0, 0.0);
    const auto from = centreOf(bed.rects().fadeIn);
    // Plain: to 1.3 beats, snapped to the quarter-note grid.
    const juce::Point<float> plain{(float)bed.state.beatToX(1.3), from.y};
    bed.lane.mouseDown(leftClick(bed.lane, from));
    bed.lane.mouseDrag(leftDrag(bed.lane, plain, from));
    EXPECT_EQ(bed.handles().getPreviewForTest().fadeInBeats, 1.0) << "on the grid";
    bed.lane.cancelDrag();

    // Shift: 52 px of travel counts as 5.2 px, an eighth of a beat and a bit, off the grid.
    bed.lane.mouseDown(leftClick(bed.lane, from, kShiftKey));
    ASSERT_EQ(bed.handles().getActiveHandleForTest(), CurveHandle::FadeIn) << "Shift starts a fine fade drag";
    bed.lane.mouseDrag(leftDrag(bed.lane, from.translated(52.0f, 0.0f), from, kShiftKey));
    const double fine = bed.handles().getPreviewForTest().fadeInBeats;
    const double expected =
        bed.state.xToBeat(bed.state.beatToX(0.0) + 5.2); // from the fade's end, not the handle's middle
    EXPECT_NEAR(fine, expected, 1e-9);
    EXPECT_NE(std::fmod(fine, 0.25), 0.0) << "not on a grid line";
    // Letting go of Shift continues from there: no jump back under the pointer.
    bed.lane.mouseDrag(leftDrag(bed.lane, from.translated(53.0f, 0.0f), from));
    EXPECT_LT(bed.handles().getPreviewForTest().fadeInBeats, 0.5);
    bed.lane.mouseUp(leftDrag(bed.lane, from.translated(53.0f, 0.0f), from));
}

// Regression test for FRO2862: an undo of a curve glides it like the other fade values.
TEST(ClipFadeCurveHandles, UndoOfABendGlidesTheDrawnCurve) {
    CurveBed bed;
    bed.handles().forceGlideForTest(true);
    synth::ui::setAnimationMode(synth::ui::AnimationMode::full);
    synth::ui::setReducedMotionForTest(false);
    bed.lane.refreshFromDoc();
    constexpr int kShiftAlt = juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier;
    for (int i = 0; i < 10; ++i)
        bed.key(juce::KeyPress::upKey, kShiftAlt);
    bed.lane.refreshFromDoc();
    ASSERT_EQ(bed.stored().fadeInCurve, 1.0);
    ASSERT_TRUE(bed.undo.undo());
    bed.lane.refreshFromDoc();
    EXPECT_NEAR(bed.stored().fadeInCurve, 0.9, 1e-9);
    EXPECT_TRUE(bed.handles().isGliding());
    bed.handles().stepGlideForTest(40.0);
    const double mid = bed.handles().valuesFor(bed.stored()).fadeInCurve;
    EXPECT_GT(mid, 0.9);
    EXPECT_LT(mid, 1.0);
    bed.handles().stepGlideForTest(400.0);
    EXPECT_NEAR(bed.handles().valuesFor(bed.stored()).fadeInCurve, 0.9, 1e-6);
    synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
}

// The readout beside a held dot or fade handle never sits under the arrow cursor, even on a clip too narrow to hold it
// on either side of the pointer (it once landed on the pointer and hid the text it was showing).
TEST(ClipFadeCurveHandles, TheReadoutNeverSitsUnderThePointerOnANarrowClip) {
    CurveBed bed;
    ASSERT_TRUE(bed.doc.resizeClip(bed.clip, 2.4)); // 96 px
    bed.doc.setClipFades(bed.clip, 1.2, 0.6);
    const auto cursorAt = [](juce::Point<float> p) {
        return juce::Rectangle<int>((int)p.x, (int)p.y, 12, 18); // the arrow cursor's footprint
    };

    const auto dot = centreOf(bed.rects().curveIn);
    bed.lane.mouseDown(leftClick(bed.lane, dot));
    ASSERT_EQ(bed.handles().getActiveHandleForTest(), CurveHandle::CurveIn);
    const auto up = dot.translated(0.0f, -10.0f);
    bed.lane.mouseDrag(leftDrag(bed.lane, up, dot));
    auto pill = bed.handles().readoutBounds(bed.lane.getClipRect(bed.clip), bed.rects());
    EXPECT_FALSE(pill.intersects(cursorAt(up))) << "curve readout " << pill.toString();
    bed.lane.cancelDrag();

    const auto handle = centreOf(bed.rects().fadeOut);
    bed.lane.mouseDown(leftClick(bed.lane, handle, kShiftKey));
    ASSERT_EQ(bed.handles().getActiveHandleForTest(), CurveHandle::FadeOut);
    const auto left = handle.translated(-20.0f, 0.0f);
    bed.lane.mouseDrag(leftDrag(bed.lane, left, handle, kShiftKey));
    pill = bed.handles().readoutBounds(bed.lane.getClipRect(bed.clip), bed.rects());
    EXPECT_FALSE(pill.intersects(cursorAt(left))) << "fade readout " << pill.toString();
    bed.lane.cancelDrag();
}

// The volume readout of a clip too narrow to hold it sits past the clip's edge; the next clip once painted over it.
TEST(ClipFadeCurveHandles, TheHeldReadoutIsPaintedOverTheNextClip) {
    CurveBed bed;
    ASSERT_TRUE(bed.doc.resizeClip(bed.clip, 2.0)); // 80 px
    const auto next = bed.doc.addClip(bed.track, 2.0, 8.0, "");
    bed.doc.setClipAsset(next, "Audio/tone.wav", 0.0);
    const auto line = centreOf(bed.rects().gain);
    bed.lane.mouseDown(leftClick(bed.lane, line));
    ASSERT_EQ(bed.handles().getActiveHandleForTest(), CurveHandle::Gain);
    bed.lane.mouseDrag(leftDrag(bed.lane, line.translated(0.0f, 4.0f), line));
    const auto pill = bed.handles().readoutBounds(bed.lane.getClipRect(bed.clip), bed.rects());
    const auto past = pill.getIntersection(bed.lane.getClipRect(next).reduced(3));
    ASSERT_GT(past.getWidth(), 6) << "the pill reaches over the next clip: " << pill.toString();

    const auto held = bed.lane.createComponentSnapshot(bed.lane.getLocalBounds(), true, 1.0f);
    bed.lane.cancelDrag();
    const auto rest = bed.lane.createComponentSnapshot(bed.lane.getLocalBounds(), true, 1.0f);
    // Just inside the pill's top edge, clear of its text.
    const juce::Point<int> at{past.getCentreX(), pill.getY() + 1};
    EXPECT_LT(held.getPixelAt(at.x, at.y).getBrightness(), 0.6f * rest.getPixelAt(at.x, at.y).getBrightness());
}
