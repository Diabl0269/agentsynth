// TimelineClipLaneNameStripTests.cpp -- an audio clip's name is pinned at its top left and the fade handles sit below
// it: nothing about the fades or the selection moves the name. Read from the painted pixels: the lane drawn with and
// without the name differs exactly where the name's letters are.
#include "Timeline/FadeCurve.h"
#include "TimelineClipLaneTestFixture.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"

using synth::ui::ClipFadeGainHandles;

namespace {

struct NameBed : ClipLaneFixture {
    synth::ClipId clip;

    explicit NameBed(const juce::String& name) {
        const auto track = doc.addTrack(TrackKind::Audio, "Audio");
        clip = doc.addClip(track, 0.0, 8.0, name);
        doc.setClipAsset(clip, "Audio/tone.wav", 0.0);
    }
};

// Where the top left of the clip's name lands, from the difference between a named and an unnamed clip.
juce::Point<int> nameTopLeft(double fadeIn, bool selected) {
    NameBed named("HHHH");
    NameBed blank("H");
    blank.doc.setClipName(blank.clip, ".");
    for (NameBed* bed : {&named, &blank}) {
        bed->doc.setClipFades(bed->clip, fadeIn, 0.0);
        if (selected)
            bed->selection.setSelection({bed->clip});
    }
    const auto area = named.lane.getClipRect(named.clip);
    const auto a = named.lane.createComponentSnapshot(area);
    const auto b = blank.lane.createComponentSnapshot(area);
    juce::Point<int> first{area.getWidth(), area.getHeight()};
    // The top half only: the name's row, clear of the waveform and the pitch tag.
    for (int y = 0; y < ClipFadeGainHandles::kNameStripHeight + 3; ++y)
        for (int x = 0; x < a.getWidth() / 2; ++x)
            if (a.getPixelAt(x, y) != b.getPixelAt(x, y))
                first = {std::min(first.x, x), std::min(first.y, y)};
    return first;
}

} // namespace

// Regression test for FRO3084: the clip name followed the fade-in handle and shifted when the clip was selected.
TEST(ClipNameStrip, TheNameStaysPutForAnyFadeSelectedOrNot) {
    const auto rest = nameTopLeft(0.0, false);
    ASSERT_LT(rest.x, 12) << "the name is at the clip's left edge";
    for (const bool selected : {false, true})
        for (const double fadeIn : {0.0, 4.0, 8.0}) {
            const auto at = nameTopLeft(fadeIn, selected);
            EXPECT_NEAR(at.x, rest.x, 1) << "fade " << fadeIn << " selected " << selected;
            EXPECT_NEAR(at.y, rest.y, 1) << "fade " << fadeIn << " selected " << selected;
        }
}

// The handles at zero fade never cover the name, at every clip height that shows them.
TEST(ClipNameStrip, TheFadeHandlesSitBelowTheNameWheneverTheyShow) {
    for (int height = 8; height <= 200; ++height) {
        const juce::Rectangle<int> clipRect(0, 0, 300, height);
        const auto rects = ClipFadeGainHandles::rectsFor(clipRect, 40.0, {}, ClipFadeGainHandles::kHandleSize,
                                                         ClipFadeGainHandles::kNameStripHeight);
        if (!rects.shown)
            continue;
        const auto name =
            ClipFadeGainHandles::nameBounds(clipRect, {}).withHeight(ClipFadeGainHandles::kNameStripHeight - 2);
        EXPECT_FALSE(name.intersects(rects.fadeIn)) << height;
        EXPECT_FALSE(name.intersects(rects.fadeOut)) << height;
        EXPECT_TRUE(clipRect.contains(rects.fadeIn))
            << "a row too short for the strip and a handle shows none " << height;
    }
}

// A strongly bent fade rises into the name strip: its curve dot stays below it, still on the slope.
TEST(ClipNameStrip, ACurveDotNeverClimbsIntoTheName) {
    const juce::Rectangle<int> clipRect(0, 0, 300, 56);
    const auto body = clipRect.reduced(1);
    for (int step = -10; step <= 10; ++step) {
        const double curve = step / 10.0;
        ClipFadeGainHandles::Values values;
        values.fadeInBeats = values.fadeOutBeats = 2.0;
        values.fadeInCurve = values.fadeOutCurve = curve;
        const auto rects = ClipFadeGainHandles::rectsFor(clipRect, 40.0, values, ClipFadeGainHandles::kHandleSize,
                                                         ClipFadeGainHandles::kNameStripHeight);
        for (const auto& dot : {rects.curveIn, rects.curveOut}) {
            ASSERT_FALSE(dot.isEmpty()) << curve;
            EXPECT_GE(dot.getY(), ClipFadeGainHandles::kNameStripHeight) << curve;
        }
        const double t = (rects.curveIn.getCentreX() - body.getX()) / 80.0;
        EXPECT_NEAR(rects.curveIn.getCentreY(), body.getBottom() - synth::fadeCurveGain(t, curve) * body.getHeight(), 3)
            << "on the slope at " << curve;
    }
}

// A fade's ramp line and shade are drawn under the name: every letter keeps its ink where a ramp crosses it.
TEST(ClipNameStrip, AFadeRampNeverRunsOverTheName) {
    NameBed named("HHHHHH");
    NameBed blank("H");
    blank.doc.setClipName(blank.clip, "");
    const auto area = named.lane.getClipRect(named.clip);
    const double pixelsPerBeat = area.getWidth() / 8.0;
    const auto inkAt = [](const juce::Image& a, const juce::Image& b, int x, int y) {
        const float under = b.getPixelAt(x, y).getBrightness();
        return under > 0.0f ? (under - a.getPixelAt(x, y).getBrightness()) / under : 0.0f;
    };
    const auto snapshots = [&](double fadePx) {
        for (NameBed* bed : {&named, &blank})
            bed->doc.setClipFades(bed->clip, fadePx / pixelsPerBeat, 0.0);
        return std::pair{named.lane.createComponentSnapshot(area), blank.lane.createComponentSnapshot(area)};
    };
    const auto [plain, plainUnder] = snapshots(0.0);
    for (const double fadePx : {16.0, 24.0, 32.0, 48.0}) {
        const auto [faded, fadedUnder] = snapshots(fadePx);
        int ink = 0;
        for (int y = 0; y < ClipFadeGainHandles::kNameStripHeight; ++y)
            for (int x = 3; x < area.getWidth() / 2; ++x)
                if (inkAt(plain, plainUnder, x, y) > 0.5f) {
                    ++ink;
                    EXPECT_GT(inkAt(faded, fadedUnder, x, y), 0.4f) << "fade " << fadePx << " px at " << x << "," << y;
                }
        EXPECT_GT(ink, 10);
    }
}
