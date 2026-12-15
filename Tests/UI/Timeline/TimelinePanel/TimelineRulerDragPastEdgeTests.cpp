// A ruler marker, the loop end and the scrubbed playhead dragged to the ruler's edge with a coarse snap stay inside the
// view, with the pointer at the edge and far past it, on every held tick and at the release.
#include "AppUndoManager.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "TimelinePanelTestEvents.h"
#include "Transport/TransportService.h"
#include "UI/Timeline/TimelineRulerComponent.h"
#include <gtest/gtest.h>

namespace {

constexpr int kWidth = 800;
constexpr float kPastPx[] = {-2.0f, 40.0f, 400.0f}; // from the right edge

struct PastRig {
    synth::ui::TimelineViewState state;
    synth::TransportService transport;
    synth::TimelineDoc doc;
    AppUndoManager undo;
    synth::ui::TimelineRulerComponent ruler{state};
    synth::MarkerId marker;

    PastRig() {
        state.pixelsPerBeat = 40.0;
        state.snap = synth::ui::TimelineViewState::Snap::Bar;
        transport.prepare(48000.0, 512);
        ruler.setTransport(&transport);
        ruler.setTimelineDoc(&doc);
        ruler.setUndoManager(&undo);
        ruler.setSize(kWidth, 24);
        marker = doc.addMarker(4.0, "Intro", 0xff000000);
        undo.beginNewTransaction();
    }
    double lastVisible() const { return state.xToBeat((double)kWidth - 1.0); }
    juce::Point<float> flagCentre() const {
        for (const auto& flag : ruler.buildMarkerFlags())
            if (flag.id == marker)
                return flag.bounds.getCentre();
        return {-1.0f, -1.0f};
    }
    void tick() {
        ruler.tickEdgeScrollForTest();
        transport.tick(512);
    }
};

} // namespace

// Regression test for FRO1825: a Bar snap rounded a dragged marker to the next bar line past the right edge.
TEST(TimelineRulerDragPastEdge, AMarkerStaysInsideTheViewAtTheRightEdgeWithABarSnap) {
    for (const float past : kPastPx) {
        PastRig rig;
        const auto press = rig.flagCentre();
        const juce::Point<float> to{(float)kWidth + past, press.y};
        rig.ruler.mouseDown(makeClickEvent(rig.ruler, press));
        rig.ruler.mouseDrag(makeDragEvent(rig.ruler, to, press));
        for (int tick = 0; tick < 16; ++tick) {
            rig.tick();
            EXPECT_LE(rig.ruler.getMarkerDragBeatForTest(), rig.lastVisible() + 1e-9)
                << "tick " << tick << " at " << past << ": the flag is past the right edge";
        }
        EXPECT_GT(rig.state.firstVisibleBeat, 0.0);
        rig.ruler.mouseUp(makeDragEvent(rig.ruler, to, press));
        EXPECT_LE(rig.doc.getMarker(rig.marker)->beat, rig.lastVisible() + 1e-9) << "landed past the edge";
    }
}

TEST(TimelineRulerDragPastEdge, ALoopEndStaysInsideTheViewAtTheRightEdgeWithABarSnap) {
    for (const float past : kPastPx) {
        PastRig rig;
        const juce::Point<float> press{80.0f, 4.0f}; // the loop half
        const juce::Point<float> to{(float)kWidth + past, 4.0f};
        rig.ruler.mouseDown(makeClickEvent(rig.ruler, press));
        rig.ruler.mouseDrag(makeDragEvent(rig.ruler, to, press));
        for (int tick = 0; tick < 16; ++tick) {
            rig.tick();
            EXPECT_LE(rig.transport.getPositionSnapshot().loopEndPpq, rig.lastVisible() + 1e-9)
                << "tick " << tick << " at " << past << ": the loop end is past the right edge";
        }
        rig.ruler.mouseUp(makeDragEvent(rig.ruler, to, press));
        rig.transport.tick(512);
        EXPECT_LE(rig.transport.getPositionSnapshot().loopEndPpq, rig.lastVisible() + 1e-9) << "landed past the edge";
    }
}

TEST(TimelineRulerDragPastEdge, AScrubbedPlayheadStaysInsideTheViewAtTheRightEdgeWithABarSnap) {
    for (const float past : kPastPx) {
        PastRig rig;
        const juce::Point<float> press{80.0f, 20.0f}; // the playhead half
        const juce::Point<float> to{(float)kWidth + past, 20.0f};
        rig.ruler.mouseDown(makeClickEvent(rig.ruler, press));
        rig.ruler.mouseDrag(makeDragEvent(rig.ruler, to, press));
        for (int tick = 0; tick < 16; ++tick) {
            rig.tick();
            EXPECT_LE(rig.transport.getPositionSnapshot().ppq, rig.lastVisible() + 1e-9)
                << "tick " << tick << " at " << past << ": the playhead is past the right edge";
        }
        rig.ruler.mouseUp(makeDragEvent(rig.ruler, to, press));
        rig.transport.tick(512);
        EXPECT_LE(rig.transport.getPositionSnapshot().ppq, rig.lastVisible() + 1e-9) << "landed past the edge";
    }
}
