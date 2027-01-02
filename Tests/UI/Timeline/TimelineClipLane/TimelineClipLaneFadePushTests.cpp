// TimelineClipLaneFadePushTests.cpp -- the guard for the bug kind "handles lock each other". A fade dragged or keyed
// past the other shortens it, never stops at it, and the two handles stay apart and grabbable at every split of the
// clip, on the lane and in the audio clip editor.
#include "../TimelinePanel/AudioClipEditorTestBed.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"
#include <gtest/gtest.h>

using synth::ui::ClipFadeGainHandles;
using Handle = ClipFadeGainHandles::Handle;
using audio_editor_tests::leftButton;

namespace {

struct PushBed : audio_editor_tests::AudioEditorBed {
    bool inEditor = false;

    explicit PushBed(bool editorSurface = false, double ppb = 40.0)
        : inEditor(editorSurface) {
        panel.getViewState().pixelsPerBeat = ppb;
        panel.resized();
        panel.getClipSelection().setSelection({audio});
        if (inEditor) {
            panel.openAudioClipEditor(audio);
            panel.resized();
        }
    }
    juce::Component& surface() { return inEditor ? (juce::Component&)editor() : (juce::Component&)lane(); }
    ClipFadeGainHandles& handles() { return inEditor ? editor().getHandles() : lane().getHandlesForTest(); }
    double pixelsPerBeat() {
        return inEditor ? editor().getViewState().pixelsPerBeat : panel.getViewState().pixelsPerBeat;
    }
    juce::Point<float> centre(Handle h) {
        const auto r = handles().rectsForClipForTest(audio);
        return (h == Handle::FadeIn ? r.fadeIn : r.fadeOut).getCentre().toFloat();
    }
    void press(juce::Point<float> from) {
        surface().mouseDown(makeTimelineMouseEvent(surface(), from, leftButton(), false, from));
    }
    void moveTo(juce::Point<float> to, juce::Point<float> from) {
        surface().mouseDrag(makeTimelineMouseEvent(surface(), to, leftButton(), true, from));
    }
    void letGo(juce::Point<float> at) {
        surface().mouseUp(makeTimelineMouseEvent(surface(), at, juce::ModifierKeys(), true, at));
    }
    // Drags handle `h` by `beats` to the right and lets go.
    void drag(Handle h, double beats) {
        const auto from = centre(h);
        const auto to = from.translated((float)(beats * pixelsPerBeat()), 0.0f);
        press(from);
        moveTo(to, from);
        letGo(to);
    }
    bool key(int code, int mods) { return surface().keyPressed(juce::KeyPress(code, juce::ModifierKeys(mods), 0)); }
};

constexpr int kShiftAlt = juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier;

} // namespace

// Regression test for FRO3083: a fade stopped at the other one instead of shortening it.
TEST(ClipFadePush, AFadeDraggedPastTheOtherShortensItAsOneUndoStep) {
    for (const bool editorSurface : {false, true}) {
        PushBed bed(editorSurface);
        bed.doc.setClipFades(bed.audio, 1.0, 3.0);
        const int serial = bed.undo.getEditSerial();

        bed.drag(Handle::FadeIn, 6.0); // to beat 7 of 8
        EXPECT_NEAR(bed.stored().fadeInBeats, 7.0, 0.26) << editorSurface;
        EXPECT_NEAR(bed.stored().fadeOutBeats, 8.0 - bed.stored().fadeInBeats, 1e-9) << "out gave way";
        EXPECT_EQ(bed.undo.getEditSerial(), serial + 1);
        ASSERT_TRUE(bed.undo.undo());
        EXPECT_EQ(bed.stored().fadeInBeats, 1.0);
        EXPECT_EQ(bed.stored().fadeOutBeats, 3.0) << "one undo restores both";

        bed.drag(Handle::FadeOut, -9.0); // past the clip's start
        EXPECT_EQ(bed.stored().fadeOutBeats, 8.0) << "a fade may take the whole clip";
        EXPECT_EQ(bed.stored().fadeInBeats, 0.0);
    }
}

TEST(ClipFadePush, DraggingBackInTheSameGestureGivesTheOtherFadeItsLengthAgain) {
    for (const bool editorSurface : {false, true}) {
        PushBed bed(editorSurface);
        bed.doc.setClipFades(bed.audio, 1.0, 3.0);
        const float ppb = (float)bed.pixelsPerBeat();
        const auto from = bed.centre(Handle::FadeIn);
        bed.press(from);
        bed.moveTo(from.translated(6.0f * ppb, 0.0f), from);
        const auto pushed = bed.handles().getPreviewForTest();
        EXPECT_LT(pushed.fadeOutBeats, 3.0);
        EXPECT_TRUE(bed.handles().readout().startsWith("Fade in ")) << bed.handles().readout();
        EXPECT_TRUE(bed.handles().readout().contains(" out ")) << "both change, both are named";
        bed.moveTo(from.translated(1.0f * ppb, 0.0f), from);
        EXPECT_EQ(bed.handles().getPreviewForTest().fadeOutBeats, 3.0) << editorSurface;
        EXPECT_FALSE(bed.handles().readout().contains(" out ")) << bed.handles().readout();
        bed.letGo(from.translated(1.0f * ppb, 0.0f));
        EXPECT_EQ(bed.stored().fadeOutBeats, 3.0);
    }
}

TEST(ClipFadePush, TheReadoutNamesBothFades) {
    PushBed bed;
    bed.doc.setClipFades(bed.audio, 1.0, 3.0);
    const auto from = bed.centre(Handle::FadeIn);
    bed.press(from);
    bed.moveTo(from.translated(6.0f * 40.0f, 0.0f), from);
    EXPECT_EQ(bed.handles().readout(), juce::String::fromUTF8("Fade in 7 \xc2\xb7 out 1"));
    EXPECT_TRUE(bed.lane().cancelDrag());
    EXPECT_EQ(bed.stored().fadeInBeats, 1.0);
    EXPECT_EQ(bed.stored().fadeOutBeats, 3.0);
    EXPECT_FALSE(bed.doc.getClipMixPreview().has_value()) << "Esc drops both";
}

TEST(ClipFadePush, AFadeKeyedPastTheOtherShortensItToo) {
    for (const bool editorSurface : {false, true}) {
        PushBed bed(editorSurface);
        bed.doc.setClipFades(bed.audio, 4.0, 4.0);
        ASSERT_TRUE(bed.key(juce::KeyPress::rightKey, kShiftAlt));
        EXPECT_GT(bed.stored().fadeInBeats, 4.0) << editorSurface;
        EXPECT_EQ(bed.stored().fadeOutBeats, 8.0 - bed.stored().fadeInBeats);
        const double pushedOut = bed.stored().fadeOutBeats;
        ASSERT_TRUE(bed.key(juce::KeyPress::leftKey, kShiftAlt));
        EXPECT_EQ(bed.stored().fadeOutBeats, pushedOut) << "shortening never touches the other fade";

        ASSERT_TRUE(bed.key(juce::KeyPress::leftKey, ClipFadeGainHandles::kFadeOutKeyMods)); // fade out longer
        ASSERT_TRUE(bed.key(juce::KeyPress::leftKey, ClipFadeGainHandles::kFadeOutKeyMods));
        EXPECT_EQ(bed.stored().fadeInBeats, 8.0 - bed.stored().fadeOutBeats);
        EXPECT_GT(bed.stored().fadeOutBeats, pushedOut);
    }
}

// Every split in + out = the clip, plus one fade taking all of it: two handles, side by side, each pressed where it is
// drawn and dragged both ways. Run at a comfortable width, on the narrowest clip that shows handles, and in the editor.
TEST(ClipFadePush, BothHandlesAreGrabbableAndMovableAtEverySplit) {
    struct Case {
        bool editorSurface;
        double ppb;
    };
    for (const auto c : {Case{false, 40.0}, Case{false, 4.75}, Case{true, 40.0}}) {
        PushBed bed(c.editorSurface, c.ppb);
        bed.panel.getViewState().snap = synth::ui::TimelineViewState::Snap::Off; // a pixel is a pixel
        bed.panel.resized();
        ASSERT_TRUE(bed.handles().rectsForClipForTest(bed.audio).shown) << c.ppb;
        for (int split = 0; split <= 32; ++split) {
            const double in = split * 0.25, out = 8.0 - in;
            for (const auto h : {Handle::FadeIn, Handle::FadeOut}) {
                for (const double beats : {-2.0, 2.0}) {
                    bed.doc.setClipFades(bed.audio, in, out);
                    const auto rects = bed.handles().rectsForClipForTest(bed.audio);
                    ASSERT_FALSE(rects.fadeIn.intersects(rects.fadeOut)) << in << " " << c.ppb;
                    ASSERT_LT(rects.fadeIn.getX(), rects.fadeOut.getX()) << in;
                    const auto from = bed.centre(h);
                    bed.press(from);
                    ASSERT_EQ(bed.handles().getActiveHandleForTest(), h) << in << " " << c.ppb;
                    // A pixel's nudge from a handle drawn beside its fade's end never jumps to the handle.
                    bed.moveTo(from.translated(beats > 0 ? 1.0f : -1.0f, 0.0f), from);
                    const auto nudged = bed.handles().getPreviewForTest();
                    EXPECT_NEAR(h == Handle::FadeIn ? nudged.fadeInBeats : nudged.fadeOutBeats,
                                h == Handle::FadeIn ? in : out,
                                1.5 / bed.pixelsPerBeat() + 1e-6) // the pixel moved, and the fade's end rounded to one
                        << in;
                    const auto to = from.translated((float)(beats * bed.pixelsPerBeat()), 0.0f);
                    bed.moveTo(to, from);
                    const auto v = bed.handles().getPreviewForTest();
                    const double was = h == Handle::FadeIn ? in : out;
                    const double now = h == Handle::FadeIn ? v.fadeInBeats : v.fadeOutBeats;
                    const bool longer = (h == Handle::FadeIn) == (beats > 0);
                    if (longer ? was < 8.0 : was > 0.0) {
                        EXPECT_TRUE(longer ? now > was : now < was)
                            << "split " << in << " beats " << beats << " ppb " << c.ppb;
                    }
                    EXPECT_LE(v.fadeInBeats + v.fadeOutBeats, 8.0 + 1e-9);
                    bed.handles().cancel();
                }
            }
        }
    }
}

// A warped stretch scales both fades with the clip, so it can never leave them longer than the clip together.
TEST(ClipFadePush, AStretchKeepsTheFadesInsideTheClip) {
    PushBed bed;
    bed.doc.setClipFades(bed.audio, 5.0, 3.0);
    bed.drag(Handle::FadeIn, 0.0);
    EXPECT_EQ(bed.stored().fadeInBeats + bed.stored().fadeOutBeats, 8.0);
}
