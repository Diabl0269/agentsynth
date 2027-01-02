// PointEditorMatrixLaneRows.cpp -- the matrix row for an automation lane (and a modulation lane, which is the same
// editor): three points at beats 1, 2 and 5 on an open lane of a real timeline panel with its own undo manager.
#include "../../Timeline/AutomationLanes/AutomationLanesTestFixture.h"
#include "PointEditorMatrixDriver.h"
#include "PointEditorMatrixHoldHost.h"
#include "Timeline/AutomationKernel.h"
#include "UI/Timeline/AutomationLanes/LaneMenuHook.h"
#include "UI/Timeline/AutomationLanes/PointSelection/LaneKeyStep.h"

namespace point_matrix {
namespace {

using synth::ui::AutomationLaneEditor;

class Lane
    : public PointDriver
    , private automation_lanes_test::LanesPanel {
public:
    Lane() {
        const auto track = doc.addTrack(synth::TrackKind::Midi, "Bass");
        lane_ = addLane(track, "cutoff");
        panel.setTrackAutomationExpanded(track, true);
        editor_ = panel.laneEditorForTest(lane_);
        editor_->setTool(AutomationLaneEditor::Tool::Pointer);
        doc.addBreakpoint(lane_, 1.0, 20.0);
        doc.addBreakpoint(lane_, 2.0, 60.0);
        doc.addBreakpoint(lane_, 5.0, 40.0);
    }

    juce::Component& surface() override { return *editor_; }
    int points() const override { return (int)pts().size(); }
    int selected() const override { return editor_->getPointSelection().size(); }
    int selectedIndex() const override {
        const auto cursor = editor_->getPointSelection().getCursor();
        for (int i = 0; cursor && i < points(); ++i)
            if (pts()[(size_t)i].beat == *cursor)
                return i;
        return -1;
    }
    bool selectedDot(int point) const override {
        return editor_->getPointSelection().contains(pts()[(size_t)point].beat);
    }
    double position(int point) const override { return pts()[(size_t)point].beat; }
    double value(int point) const override { return pts()[(size_t)point].value; }
    juce::Point<float> dot(int point) override {
        const auto& p = pts()[(size_t)point];
        return {(float)panel.getViewState().beatToX(p.beat), (float)editor_->valueToY(p.value)};
    }
    // Points 0-1 rise and 1-2 fall; the press lands on the curve at the segment's half-way beat.
    std::optional<SegmentProbe> segment(bool rising) override {
        const int left = rising ? 0 : 1;
        const double beat = (pts()[(size_t)left].beat + pts()[(size_t)left + 1].beat) * 0.5;
        const double chord = (pts()[(size_t)left].value + pts()[(size_t)left + 1].value) * 0.5;
        const auto valueAt = [this, beat] {
            std::vector<synth::TimelineSnapshot::Point> shape;
            for (const auto& bp : pts())
                shape.push_back({bp.beat, bp.value, bp.tension, bp.curve});
            synth::AutomationCursor cursor{};
            return synth::AutomationKernel::evaluate(shape.data(), (int)shape.size(), beat, 50.0, cursor);
        };
        return SegmentProbe{
            {(float)panel.getViewState().beatToX(beat), (float)editor_->valueToY(valueAt())}, valueAt, chord};
    }
    // A spot that snaps to a beat with no point on it, between the second point and the third.
    juce::Point<float> emptySpot() override {
        return {(float)panel.getViewState().beatToX(3.4), (float)editor_->valueToY(50.0)};
    }
    // Snap is on: a time tap is one grid division (a beat here); a value tap is a hundredth of the lane's range
    // (lane_key::kFineValueStep).
    TapLimit tapLimit() const override {
        const auto* lane = doc.getLane(lane_);
        const double range = lane != nullptr ? (double)(lane->range.maxValue - lane->range.minValue) : 100.0;
        return {1.0 + 1e-6, range * synth::ui::lane_key::kFineValueStep + 1e-6};
    }
    int editSteps() const override { return LanesPanel::undo.getEditSerial(); }
    bool undo() override { return LanesPanel::undo.undo(); }
    bool redo() override { return LanesPanel::undo.redo(); }
    bool key(int code, int mods) override { return editor_->keyPressed(keyOf(code, mods)); }
    // Cmd+D reaches a lane as the app's edit command, not as a key.
    bool duplicate() override { return editor_->duplicateSelectedPoints(); }

    std::optional<LineHooks> line() override {
        auto* e = editor_;
        e->forceGlideAnimateForTest(true);
        return LineHooks{[e] { return e->getDrawnLineForTest(); },
                         [e](double ms) { e->getPointGlideForTest().stepForTest(ms); }};
    }

    double heldPosition(int) const override { return editor_->getPreviewBeatForTest(); }
    double heldValue(int) const override { return editor_->getPreviewValueForTest(); }
    std::optional<HoldHooks> hold() override {
        HoldHooks h;
        auto* e = editor_;
        h.install = [e, keys = h.keys] { installHold(*e, keys); };
        h.tick = [e] { e->getKeyHoldForTest().tick(); };
        h.active = [e] { return e->getKeyHoldForTest().active(); };
        h.keyUp = [e] { e->keyStateChanged(false); };
        h.tapMs = synth::ui::lane_key::kTapMs;
        return h;
    }

    std::optional<juce::Rectangle<int>> rightClick(int point) override {
        auto& hook = synth::ui::test_hooks::laneMenuHookForTest();
        std::optional<juce::Rectangle<int>> area;
        entries_.clear();
        hook = [&](const juce::PopupMenu& menu, const juce::PopupMenu::Options& options) {
            area = options.getTargetScreenArea();
            juce::PopupMenu::MenuItemIterator items(menu);
            while (items.next())
                entries_.push_back(items.getItem().text.toStdString());
        };
        rightPress(dot(point));
        hook = nullptr;
        return area;
    }

    std::optional<std::vector<std::string>> rightClickEntries() const override { return entries_; }

    std::string dragToEdge() override {
        const double before = panel.getViewState().firstVisibleBeat;
        const auto from = dot(movePoint());
        press(from);
        dragTo({(float)editor_->getWidth() - 2.0f, from.y});
        for (int i = 0; i < 30 && editor_->isEdgeScrollRunningForTest(); ++i)
            editor_->tickEdgeScrollForTest();
        const double after = panel.getViewState().firstVisibleBeat;
        release({(float)editor_->getWidth() - 2.0f, from.y});
        return after > before ? "" : "the view did not scroll";
    }

private:
    const std::vector<synth::ui::LaneBreakpoint>& pts() const { return editor_->getPointsForTest(); }

    synth::LaneId lane_;
    std::vector<std::string> entries_;
    AutomationLaneEditor* editor_ = nullptr;
};

} // namespace

void addLaneRows(std::vector<MatrixRow>& rows) {
    rows.push_back({"Automation lane", "AutomationLaneEditor", [] { return std::make_unique<Lane>(); }});
}

} // namespace point_matrix
