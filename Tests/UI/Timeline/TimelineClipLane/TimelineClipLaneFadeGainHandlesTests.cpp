// TimelineClipLaneFadeGainHandlesTests.cpp -- the fade in, fade out and gain handles of a selected audio clip, driven
// through the lane's real mouse path. Each drag keeps its values apart from the document, paints from them, and one
// undo step commits exactly them on release.
#include "TimelineClipLaneTestFixture.h"
#include "UI/Timeline/ClipAccessibilityText.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"

using synth::ui::ClipFadeGainHandles;
using Handle = ClipFadeGainHandles::Handle;

namespace {

struct HandleBed : ClipLaneFixture {
    synth::TrackId track;
    ClipId clip;

    HandleBed() {
        track = doc.addTrack(TrackKind::Audio, "Audio");
        clip = doc.addClip(track, 0.0, 8.0, "Tone");
        doc.setClipAsset(clip, "Audio/tone.wav", 0.0);
        selection.setSelection({clip});
    }

    ClipFadeGainHandles& handles() { return lane.getHandlesForTest(); }
    juce::Point<float> centreOfHandle(Handle h) {
        const auto r = handles().rectsForClipForTest(clip);
        return centreOf(h == Handle::FadeIn ? r.fadeIn : h == Handle::FadeOut ? r.fadeOut : r.gain);
    }
    // press the handle, move to `to`, and leave the button down
    void pressAndDrag(Handle h, juce::Point<float> to) {
        const auto from = centreOfHandle(h);
        lane.mouseDown(leftClick(lane, from));
        lane.mouseDrag(leftDrag(lane, to, from));
    }
    void release(juce::Point<float> at, juce::Point<float> anchor) { lane.mouseUp(leftDrag(lane, at, anchor)); }
    const synth::Clip& stored() { return *doc.getClip(clip); }
};

} // namespace

TEST(ClipFadeGainHandles, ASelectedAudioClipShowsThreeHandlesAndAMidiOrUnselectedClipShowsNone) {
    HandleBed bed;
    const auto rects = bed.handles().rectsForClipForTest(bed.clip);
    EXPECT_TRUE(rects.shown);
    EXPECT_LT(rects.fadeIn.getX(), rects.gain.getX());
    EXPECT_LT(rects.gain.getX(), rects.fadeOut.getX());

    // Unselected: a press on the spot is a clip press (it selects), never a handle drag.
    bed.selection.clear();
    bed.lane.mouseDown(leftClick(bed.lane, centreOf(rects.fadeIn)));
    EXPECT_FALSE(bed.handles().isDragging());
    bed.lane.mouseUp(leftClick(bed.lane, centreOf(rects.fadeIn)));

    // A MIDI clip has none.
    const auto midiTrack = bed.doc.addTrack(TrackKind::Midi, "M");
    const auto midi = bed.doc.addClip(midiTrack, 0.0, 8.0, "m");
    bed.selection.setSelection({midi});
    EXPECT_FALSE(bed.handles().rectsForClipForTest(midi).shown);
}

TEST(ClipFadeGainHandles, DraggingTheFadeInHandleSetsTheFadeOnReleaseAsOneUndoStep) {
    HandleBed bed;
    const int serial = bed.undo.getEditSerial();
    const auto from = bed.centreOfHandle(Handle::FadeIn);
    const juce::Point<float> to{from.x + (float)(bed.state.beatToX(2.0) - bed.state.beatToX(0.0)), from.y};
    bed.pressAndDrag(Handle::FadeIn, to);

    EXPECT_TRUE(bed.handles().isDragging());
    EXPECT_EQ(bed.handles().getPreviewForTest().fadeInBeats, 2.0);
    EXPECT_EQ(bed.stored().fadeInBeats, 0.0) << "the document is untouched until the release";
    EXPECT_EQ(bed.undo.getEditSerial(), serial);

    bed.release(to, from);
    EXPECT_EQ(bed.stored().fadeInBeats, 2.0) << "what the drag showed is what was committed";
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 1);
    EXPECT_TRUE(bed.undo.undo());
    EXPECT_EQ(bed.stored().fadeInBeats, 0.0);
}

TEST(ClipFadeGainHandles, TheFadeOutHandleSetsTheFadeFromTheClipEnd) {
    HandleBed bed;
    const auto from = bed.centreOfHandle(Handle::FadeOut);
    const juce::Point<float> to{from.x - (float)(bed.state.beatToX(8.0) - bed.state.beatToX(6.0)), from.y};
    bed.pressAndDrag(Handle::FadeOut, to);
    bed.release(to, from);
    EXPECT_EQ(bed.stored().fadeOutBeats, 2.0);
    EXPECT_EQ(bed.stored().fadeInBeats, 0.0);
}

// Regression test for FRO3029: a fade handle at fade 0 sits inside the clip's edge, and the first move shifted the fade
// by that gap as well as by the move.
TEST(ClipFadeGainHandles, AFadeHandleFollowsThePointerFromWhereItWasGrabbedWithNoJumpOnTheFirstMove) {
    HandleBed bed;
    for (const bool fadeIn : {true, false}) {
        const auto h = fadeIn ? Handle::FadeIn : Handle::FadeOut;
        const auto from = bed.centreOfHandle(h);
        const float dx = fadeIn ? 1.0f : -1.0f;
        bed.pressAndDrag(h, {from.x + dx, from.y});
        const double beats =
            fadeIn ? bed.handles().getPreviewForTest().fadeInBeats : bed.handles().getPreviewForTest().fadeOutBeats;
        EXPECT_LT(beats, 0.5) << "one pixel moved is a sliver of fade, not the handle's distance from the edge";
        bed.release({from.x + dx, from.y}, from);
        bed.doc.setClipFades(bed.clip, 0.0, 0.0);
        bed.undo.undo();
    }
    // Grabbed off-centre on the handle, the fade end stays under the same offset.
    const auto from = bed.centreOfHandle(Handle::FadeIn);
    const juce::Point<float> grab{from.x + 3.0f, from.y};
    bed.lane.mouseDown(leftClick(bed.lane, grab));
    bed.lane.mouseDrag(
        leftDrag(bed.lane, {grab.x + (float)(bed.state.beatToX(2.0) - bed.state.beatToX(0.0)), from.y}, grab));
    EXPECT_EQ(bed.handles().getPreviewForTest().fadeInBeats, 2.0);
    bed.lane.cancelDrag();
}

TEST(ClipFadeGainHandles, FadesStayInsideTheClipAndNeverCrossEachOther) {
    HandleBed bed;
    bed.doc.setClipFades(bed.clip, 0.0, 6.0);
    auto from = bed.centreOfHandle(Handle::FadeIn);
    juce::Point<float> far{(float)bed.state.beatToX(20.0), from.y};
    bed.pressAndDrag(Handle::FadeIn, far);
    EXPECT_EQ(bed.handles().getPreviewForTest().fadeInBeats, 2.0) << "clip length 8 minus the fade out 6";
    bed.release(far, from);

    from = bed.centreOfHandle(Handle::FadeOut);
    juce::Point<float> before{(float)bed.state.beatToX(-5.0), from.y};
    bed.pressAndDrag(Handle::FadeOut, before);
    EXPECT_EQ(bed.handles().getPreviewForTest().fadeOutBeats, 6.0) << "8 minus the fade in 2";
    bed.release(before, from);
}

TEST(ClipFadeGainHandles, DraggingTheGainHandleUpAndDownSetsTheGainWithinItsRange) {
    HandleBed bed;
    auto from = bed.centreOfHandle(Handle::Gain);
    juce::Point<float> up{from.x, from.y - 40.0f};
    bed.pressAndDrag(Handle::Gain, up);
    EXPECT_NEAR(bed.handles().getPreviewForTest().gainDb, 10.0, 1e-9);
    EXPECT_EQ(bed.handles().readout(), "+10.0 dB");
    bed.release(up, from);
    EXPECT_NEAR(bed.stored().gainDb, 10.0, 1e-9);

    from = bed.centreOfHandle(Handle::Gain);
    bed.pressAndDrag(Handle::Gain, {from.x, from.y - 5000.0f});
    EXPECT_EQ(bed.handles().getPreviewForTest().gainDb, ClipFadeGainHandles::kMaxGainDb);
    bed.lane.cancelDrag();
    bed.pressAndDrag(Handle::Gain, {from.x, from.y + 5000.0f});
    EXPECT_EQ(bed.handles().getPreviewForTest().gainDb, ClipFadeGainHandles::kMinGainDb);
}

TEST(ClipFadeGainHandles, TheGainHandleMovesAsideWhenAFadeReachesTheMiddleAndBothStayGrabbable) {
    HandleBed bed;
    bed.doc.setClipFades(bed.clip, 4.0, 0.0); // fade in to the clip's middle, where the gain handle used to sit
    const auto rects = bed.handles().rectsForClipForTest(bed.clip);
    EXPECT_FALSE(rects.gain.intersects(rects.fadeIn)) << "the handles never share a hit rect";
    EXPECT_GT(rects.gain.getCentreX(), rects.fadeIn.getCentreX()) << "the gain sits in the flat part after the fade";

    // The gain handle: a press on its painted position starts a gain drag.
    const auto gainAt = bed.centreOfHandle(Handle::Gain);
    bed.lane.mouseDown(leftClick(bed.lane, gainAt));
    EXPECT_EQ(bed.handles().getActiveHandleForTest(), Handle::Gain);
    bed.lane.mouseUp(leftClick(bed.lane, gainAt));

    // The fade handle is still grabbable.
    const auto fadeAt = bed.centreOfHandle(Handle::FadeIn);
    bed.lane.mouseDown(leftClick(bed.lane, fadeAt));
    EXPECT_EQ(bed.handles().getActiveHandleForTest(), Handle::FadeIn);
    bed.lane.mouseUp(leftClick(bed.lane, fadeAt));
}

TEST(ClipFadeGainHandles, WhereTheFlatPartIsTooNarrowTheGainHandleDropsBelowAndTheNearestCentreWins) {
    HandleBed bed;
    bed.doc.setClipFades(bed.clip, 4.0, 4.0); // no flat part: every handle wants the middle
    const auto rects = bed.handles().rectsForClipForTest(bed.clip);
    EXPECT_FALSE(rects.gain.intersects(rects.fadeIn));
    EXPECT_FALSE(rects.gain.intersects(rects.fadeOut));
    EXPECT_EQ(ClipFadeGainHandles::handleAt(rects, rects.gain.getCentre()), Handle::Gain);
    EXPECT_EQ(ClipFadeGainHandles::handleAt(rects, rects.fadeIn.getCentre()), Handle::FadeIn);

    // Overlapping rects: the handle whose centre is nearer the pointer wins.
    ClipFadeGainHandles::Rects over;
    over.shown = true;
    over.fadeIn = {0, 0, 10, 10};
    over.gain = {6, 0, 10, 10};
    EXPECT_EQ(ClipFadeGainHandles::handleAt(over, {7, 5}), Handle::FadeIn);
    EXPECT_EQ(ClipFadeGainHandles::handleAt(over, {9, 5}), Handle::Gain);
}

TEST(ClipFadeGainHandles, EscapeAbandonsAHandleDragAndAClickWithoutMovingAddsNoUndoStep) {
    HandleBed bed;
    const int serial = bed.undo.getEditSerial();
    const auto from = bed.centreOfHandle(Handle::Gain);
    bed.pressAndDrag(Handle::Gain, {from.x, from.y - 40.0f});
    EXPECT_TRUE(bed.lane.cancelDrag());
    bed.release({from.x, from.y - 40.0f}, from);
    EXPECT_EQ(bed.stored().gainDb, 0.0);
    EXPECT_EQ(bed.undo.getEditSerial(), serial);

    bed.lane.mouseDown(leftClick(bed.lane, from));
    bed.lane.mouseUp(leftClick(bed.lane, from));
    EXPECT_EQ(bed.undo.getEditSerial(), serial);
}

TEST(ClipFadeGainHandles, TheKeysNudgeFadesAndGainAsOneUndoStepEach) {
    HandleBed bed;
    const int serial = bed.undo.getEditSerial();
    constexpr int kShiftAlt = juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier;
    EXPECT_TRUE(bed.lane.keyPressed(juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys(kShiftAlt), 0)));
    EXPECT_GT(bed.stored().fadeInBeats, 0.0);
    EXPECT_TRUE(bed.lane.keyPressed(juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_NEAR(bed.stored().gainDb, 0.5, 1e-9);
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 2);
    EXPECT_TRUE(bed.lane.keyPressed(juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_NEAR(bed.stored().gainDb, 0.0, 1e-9);
}

TEST(ClipFadeGainHandles, ThePaintedClipSurvivesFadesGainCrossfadesAndADragInFlight) {
    HandleBed bed;
    const auto second = bed.doc.addClip(bed.track, 6.0, 8.0, "Two"); // overlaps Tone by two beats
    bed.doc.setClipAsset(second, "Audio/tone.wav", 0.0);
    bed.doc.setClipFades(bed.clip, 1.0, 0.5);
    bed.doc.setClipGainDb(bed.clip, -12.0);
    bed.selection.setSelection({bed.clip, second});
    juce::Image image(juce::Image::ARGB, bed.lane.getWidth(), bed.lane.getHeight(), true, juce::SoftwareImageType());
    {
        juce::Graphics g(image);
        bed.lane.paintEntireComponent(g, false);
    }
    const auto from = bed.centreOfHandle(Handle::Gain);
    bed.pressAndDrag(Handle::Gain, {from.x, from.y - 30.0f});
    juce::Graphics g(image);
    bed.lane.paintEntireComponent(g, false);
    bed.lane.cancelDrag();
    EXPECT_EQ(bed.stored().gainDb, -12.0) << "a cancelled drag leaves the clip as it was";
}

TEST(ClipFadeGainHandles, TheScreenReaderTextNamesGainAndFades) {
    HandleBed bed;
    bed.doc.setClipGainDb(bed.clip, -3.0);
    bed.doc.setClipFades(bed.clip, 1.0, 0.5);
    const auto text = synth::ui::describeClipForAccessibility(bed.stored(), *bed.doc.getTrackForClip(bed.clip), 4.0);
    EXPECT_TRUE(text.contains("gain -3.0 dB")) << text;
    EXPECT_TRUE(text.contains("fade in 1 beat")) << text;
    EXPECT_TRUE(text.contains("fade out 0.5 beats")) << text;
}

// The pitch tag ("-12.25 st") sits under the handles whatever the fades are, so none of the three covers it.
TEST(ClipFadeGainHandles, ThePitchTagIsClearOfEveryHandleForAnyFadeAndWidth) {
    for (const int width : {60, 120, 400}) {
        const juce::Rectangle<int> clipRect(10, 20, width, 56);
        const auto tag = ClipFadeGainHandles::pitchTagBounds(clipRect, 48);
        ASSERT_FALSE(tag.isEmpty()) << width;
        for (double fadeOut = 0.0; fadeOut <= 4.0; fadeOut += 0.125) {
            ClipFadeGainHandles::Values values;
            values.fadeOutBeats = fadeOut;
            const auto rects = ClipFadeGainHandles::rectsFor(clipRect, width / 4.0, values);
            EXPECT_FALSE(tag.intersects(rects.fadeIn)) << width << " " << fadeOut;
            EXPECT_FALSE(tag.intersects(rects.fadeOut)) << width << " " << fadeOut;
            EXPECT_FALSE(tag.intersects(rects.gain)) << width << " " << fadeOut;
        }
    }
    EXPECT_TRUE(ClipFadeGainHandles::pitchTagBounds({0, 0, 200, 24}, 48).isEmpty());
}
