// The ruler's punch flags: drawn only with a range, a drag writes the beat it drew, and a click or Cmd+click on a
// flag switches punch on or off.
#include "../../Layout/ReorderDragPreviewCommit.h"
#include "TimelinePanelTestEvents.h"
#include "Transport/TransportService.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Timeline/TimelineRulerComponent.h"
#include <gtest/gtest.h>

namespace {

using namespace reorder_preview_commit;
using Snap = synth::ui::TimelineViewState::Snap;
constexpr double kPixelsPerBeat = 40.0;

struct PunchRig {
    synth::ui::TimelineViewState state;
    synth::TransportService transport;
    synth::ui::TimelineRulerComponent ruler{state};

    explicit PunchRig(Snap snap = Snap::Quarter) {
        state.pixelsPerBeat = kPixelsPerBeat;
        state.firstVisibleBeat = 0.0;
        state.snap = snap;
        transport.prepare(48000.0, 512);
        ruler.setTransport(&transport);
        ruler.setSize(1200, 24);
    }

    void setPunch(double start, double end, bool on) {
        transport.setPunch(start, end, on);
        ruler.syncPunchFlags();
    }

    juce::Point<float> flagCentre(synth::ui::TimelineRulerComponent::PunchEdge edge) const {
        for (const auto& flag : ruler.buildPunchFlags())
            if (flag.edge == edge)
                return flag.bounds.getCentre();
        return {-1.0f, -1.0f};
    }

    double drawnBeat(synth::ui::TimelineRulerComponent::PunchEdge edge) const {
        for (const auto& flag : ruler.buildPunchFlags())
            if (flag.edge == edge)
                return flag.beat;
        return -1.0;
    }
};

using Edge = synth::ui::TimelineRulerComponent::PunchEdge;

} // namespace

TEST(TimelineRulerPunchTest, FlagsAreDrawnOnlyWithARange) {
    PunchRig rig;
    EXPECT_TRUE(rig.ruler.buildPunchFlags().empty());
    rig.setPunch(4.0, 8.0, true);
    ASSERT_EQ(rig.ruler.buildPunchFlags().size(), 2u);
    EXPECT_EQ(rig.ruler.punchFlagAt(rig.flagCentre(Edge::In)), Edge::In);
    EXPECT_EQ(rig.ruler.punchFlagAt(rig.flagCentre(Edge::Out)), Edge::Out);
}

TEST(TimelineRulerPunchTest, ADragWritesTheBeatTheLastDragEventDrew) {
    for (const Snap snap : {Snap::Quarter, Snap::Eighth}) {
        for (const float dx : {163.0f, 57.0f, -41.0f}) {
            PunchRig rig(snap);
            rig.setPunch(4.0, 12.0, true);
            const auto press = rig.flagCentre(Edge::In);
            Probe<double> probe;
            probe.send = [&](Phase phase, juce::Point<float> p) {
                if (phase == Phase::Down)
                    rig.ruler.mouseDown(makeClickEvent(rig.ruler, p));
                else if (phase == Phase::Drag)
                    rig.ruler.mouseDrag(makeDragEvent(rig.ruler, p, press));
                else
                    rig.ruler.mouseUp(makeDragEvent(rig.ruler, p, press));
            };
            probe.shown = [&] { return std::vector<double>{rig.drawnBeat(Edge::In)}; };
            probe.committed = [&] { return std::vector<double>{rig.transport.getDocumentState().punchStartBeat}; };
            const auto outcome =
                dragAndRelease(probe, press, straightPath(press, press + juce::Point<float>(dx, 0.0f)));
            expectCommitsWhatItPreviewed(outcome, {4.0});
            EXPECT_LT(rig.transport.getDocumentState().punchStartBeat, 12.0);
        }
    }
}

TEST(TimelineRulerPunchTest, ClickOnAGreyFlagSwitchesOnAndCmdClickSwitchesOff) {
    PunchRig rig;
    rig.setPunch(4.0, 8.0, false);
    auto at = rig.flagCentre(Edge::Out);
    rig.ruler.mouseDown(makeClickEvent(rig.ruler, at));
    rig.ruler.mouseUp(makeClickEvent(rig.ruler, at));
    EXPECT_TRUE(rig.transport.getDocumentState().punchEnabled);
    EXPECT_DOUBLE_EQ(rig.transport.getDocumentState().punchEndBeat, 8.0) << "a click does not move the edge";

    at = rig.flagCentre(Edge::Out);
    const juce::ModifierKeys cmd(juce::ModifierKeys::commandModifier);
    rig.ruler.mouseDown(makeClickEvent(rig.ruler, at, cmd));
    rig.ruler.mouseUp(makeClickEvent(rig.ruler, at, cmd));
    EXPECT_FALSE(rig.transport.getDocumentState().punchEnabled);
    EXPECT_TRUE(rig.transport.getDocumentState().hasPunchRange());
}

TEST(TimelineRulerPunchTest, ChangeByKeyGlidesTheFlags) {
    PunchRig rig;
    rig.ruler.punchGlide().forceAnimateForTest(true);
    rig.setPunch(4.0, 8.0, true);
    rig.transport.setPunch(16.0, 20.0, true);
    rig.ruler.syncPunchFlags();
    EXPECT_TRUE(rig.ruler.punchGlide().isAnimating());
}
