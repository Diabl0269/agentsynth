// MultiSelectGestureTests.cpp -- MultiSelectGestureRule.h run with real mouse events on the editors you can
// box-select in. The curve editor's run is in PointEditorSharedMouseTests.cpp.

#include "../TestWait.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "DrumMachine/DrumDocFollower.h"
#include "Modules/FX/ParametricEQModule.h"
#include "Modules/OscillatorModule.h"
#include "MultiSelectGestureRule.h"
#include "Timeline/AutomationLanes/AutomationLanesTestFixture.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/MidiRemote/ControllerSurface/ControllerSurfaceCell.h"
#include "UI/MidiRemote/ControllerSurface/ControllerSurfaceComponent.h"
#include "UI/ModuleViews/EQCurveComponent.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollComponent.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include <vector>

namespace multi_select_gesture_tests {

using synth::ui::AutomationLaneEditor;
using synth::ui::ControllerSurfaceComponent;
using synth::ui::DrumMachineComponent;

// Each adapter shows three items in a row: boxFrom(i) and boxTo(j) are empty points around items i..j.
struct CanvasAdapter {
    static constexpr bool kPlainDragIsTaken = true;
    AudioEngine engine;
    GraphEditor editor{engine, nullptr};
    std::vector<juce::AudioProcessorGraph::NodeID> ids;

    CanvasAdapter() {
        editor.setSize(2600, 1000);
        for (const int x : {100, 900, 1700}) {
            auto node = engine.getGraph().addNode(std::make_unique<OscillatorModule>());
            node->properties.set("x", x);
            node->properties.set("y", 100);
            ids.push_back(node->nodeID);
        }
        editor.updateComponents();
    }
    ModuleComponent& card(int i) {
        for (auto* c : editor.getModuleComponents())
            if (c->getNodeId() == ids[(size_t)i])
                return *c;
        jassertfalse;
        return *editor.getModuleComponents().getFirst();
    }
    juce::Rectangle<int> cardInEditor(int i) { return editor.getLocalArea(&card(i), card(i).getLocalBounds()); }
    juce::Component& surface() { return editor; }
    juce::Point<float> boxFrom(int i) { return cardInEditor(i).getTopLeft().translated(-20, -20).toFloat(); }
    juce::Point<float> boxTo(int j) { return cardInEditor(j).getBottomRight().translated(20, 20).toFloat(); }
    void click(int i, int mods) { clickAt(card(i), {(float)card(i).getWidth() * 0.5f, 6.0f}, mods); }
    bool selected(int i) { return editor.isNodeSelected(ids[(size_t)i]); }
};

struct SurfaceAdapter {
    static constexpr bool kPlainDragIsTaken = true;
    ControllerSurfaceComponent controllers;

    SurfaceAdapter() {
        controllers.setSize(700, 400);
        std::vector<ControllerSurfaceComponent::CellModel> cells;
        for (int i = 0; i < 3; ++i) {
            ControllerSurfaceComponent::CellModel model;
            model.control.id = "pad" + juce::String(i);
            model.control.name = model.control.id;
            model.control.kind = synth::ControlKind::pad;
            model.control.layout.col = i * 2;
            model.control.layout.row = 0;
            cells.push_back(model);
        }
        controllers.setControls("profile", cells);
    }
    synth::ui::ControllerSurfaceCell& cell(int i) { return *controllers.findCellForTest("pad" + juce::String(i)); }
    juce::Rectangle<int> cellInSurface(int i) { return controllers.getLocalArea(&cell(i), cell(i).getLocalBounds()); }
    juce::Component& surface() { return controllers; }
    juce::Point<float> boxFrom(int i) { return cellInSurface(i).getTopLeft().translated(-6, -6).toFloat(); }
    juce::Point<float> boxTo(int j) { return cellInSurface(j).getBottomRight().translated(6, 6).toFloat(); }
    void click(int i, int mods) { clickAt(cell(i), cell(i).getLocalBounds().getCentre().toFloat(), mods); }
    bool selected(int i) {
        const auto ids = controllers.getSelectedControlIds();
        return std::find(ids.begin(), ids.end(), "pad" + juce::String(i)) != ids.end();
    }
};

// Kick hits on steps 1, 5 and 9. A plain click on a hit removes it, so picking one is a Cmd-click.
struct DrumAdapter {
    static constexpr bool kPlainDragIsTaken = true;
    static constexpr int kKick = 36;
    synth::TimelineDoc doc;
    AppUndoManager undo;
    DrumMachineComponent grid;
    std::unique_ptr<drum_test::DocFollower> follower;

    DrumAdapter() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        const auto track = doc.addTrack(synth::TrackKind::Midi, "Drums");
        const auto clip = doc.addClip(track, 0.0, 4.0, "Beat");
        grid.setTimelineDoc(&doc);
        grid.setUndoManager(&undo);
        grid.setSize(1000, 320);
        for (const int step : {1, 5, 9}) {
            synth::MidiNote note;
            note.startBeat = step * 0.25;
            note.pitch = kKick;
            note.lengthBeats = 0.25;
            doc.addNote(clip, note);
        }
        grid.openClip(clip);
        follower = std::make_unique<drum_test::DocFollower>(doc, grid);
        grid.refreshFromDoc();
    }
    juce::Point<float> centre(int step) { return grid.cellBounds(grid.rowOfPitch(kKick), step).getCentre().toFloat(); }
    juce::Component& surface() { return grid; }
    juce::Point<float> boxFrom(int i) { return centre(i * 4); }
    juce::Point<float> boxTo(int j) { return centre(j * 4 + 2); }
    void click(int i, int mods) { clickAt(grid, centre(i * 4 + 1), mods == 0 ? kCmd : mods); }
    bool selected(int i) { return grid.isCellSelected(grid.rowOfPitch(kKick), i * 4 + 1); }
};

struct ClipLaneAdapter {
    static constexpr bool kPlainDragIsTaken = false;
    synth::TimelineDoc doc;
    synth::ui::TimelineViewState state;
    synth::ui::ClipSelectionModel selection;
    AppUndoManager undo;
    synth::ui::TimelineClipLaneArea lane{state, selection};
    std::vector<synth::ClipId> clips;

    ClipLaneAdapter() {
        state.pixelsPerBeat = 40.0;
        state.firstVisibleBeat = 0.0;
        lane.setTimelineDoc(&doc);
        lane.setUndoManager(&undo);
        lane.setSize(1200, 400);
        const auto track = doc.addTrack(synth::TrackKind::Midi, "Track");
        for (const double beat : {2.0, 8.0, 14.0})
            clips.push_back(doc.addClip(track, beat, 4.0, "Clip"));
    }
    float x(int i) { return (float)state.beatToX(2.0 + 6.0 * i); }
    juce::Component& surface() { return lane; }
    juce::Point<float> boxFrom(int i) { return {x(i) - 20.0f, 4.0f}; }
    juce::Point<float> boxTo(int j) { return {x(j) + 180.0f, 30.0f}; }
    void click(int i, int mods) { clickAt(lane, {x(i) + 80.0f, 20.0f}, mods); }
    bool selected(int i) { return selection.contains(clips[(size_t)i]); }
};

struct PianoRollAdapter {
    static constexpr bool kPlainDragIsTaken = false;
    synth::TimelineDoc doc;
    synth::ui::TimelineViewState state;
    AppUndoManager undo;
    synth::ui::PianoRollComponent roll{state};
    std::vector<synth::NoteId> notes;

    PianoRollAdapter() {
        state.pixelsPerBeat = 40.0;
        roll.setTimelineDoc(&doc);
        roll.setUndoManager(&undo);
        roll.setVelocityLaneVisible(false);
        roll.setSize(900, 160);
        const auto track = doc.addTrack(synth::TrackKind::Midi, "Track");
        const auto clip = doc.addClip(track, 0.0, 16.0, "Clip");
        for (const double beat : {1.0, 4.0, 7.0}) {
            synth::MidiNote note;
            note.startBeat = beat;
            note.pitch = 60;
            note.lengthBeats = 1.0;
            notes.push_back(doc.addNote(clip, note));
        }
        roll.openClip(clip);
        roll.setHorizontalView(40.0, 0.0);
    }
    juce::Point<float> at(double beat, int pitch) {
        return {(float)roll.beatToX(beat), (float)roll.yForPitch(pitch) + 5.0f};
    }
    juce::Component& surface() { return roll; }
    juce::Point<float> boxFrom(int i) { return at(0.6 + 3.0 * i, 62); }
    juce::Point<float> boxTo(int j) { return at(2.4 + 3.0 * j, 58); }
    void click(int i, int mods) { clickAt(roll, at(1.5 + 3.0 * i, 60), mods); }
    bool selected(int i) { return roll.getSelectionForTest().contains(notes[(size_t)i]); }
};

struct LaneAdapter : automation_lanes_test::LanesPanel {
    static constexpr bool kPlainDragIsTaken = false;
    synth::LaneId lane;
    AutomationLaneEditor* editor = nullptr;

    LaneAdapter() {
        const auto track = doc.addTrack(synth::TrackKind::Midi, "Bass");
        lane = addLane(track, "cutoff");
        panel.setTrackAutomationExpanded(track, true);
        editor = panel.laneEditorForTest(lane);
        editor->setTool(AutomationLaneEditor::Tool::Pointer);
        doc.addBreakpoint(lane, 1.0, 20.0);
        doc.addBreakpoint(lane, 2.0, 60.0);
        doc.addBreakpoint(lane, 3.0, 40.0);
    }
    juce::Point<float> dot(int i) {
        const auto& p = doc.getLane(lane)->points[(size_t)i];
        return {(float)panel.getViewState().beatToX(p.beat), (float)editor->valueToY(p.value)};
    }
    juce::Component& surface() { return *editor; }
    juce::Point<float> boxFrom(int i) { return {dot(i).x - 10.0f, 2.0f}; }
    juce::Point<float> boxTo(int j) { return {dot(j).x + 10.0f, (float)editor->getHeight() - 2.0f}; }
    void click(int i, int mods) { clickAt(*editor, dot(i), mods); }
    bool selected(int i) { return editor->getPointSelection().contains(doc.getLane(lane)->points[(size_t)i].beat); }
};

struct EqAdapter {
    static constexpr bool kPlainDragIsTaken = false;
    ParametricEQModule eq;
    std::unique_ptr<EQCurveComponent> curve;

    EqAdapter() {
        const float freqs[] = {200.0f, 1000.0f, 4000.0f};
        for (int b = 0; b < 3; ++b) {
            eq.setBandFreq(b, freqs[b]);
            eq.setBandGain(b, 0.0f);
            eq.setBandEnabled(b, true);
        }
        curve = std::make_unique<EQCurveComponent>(eq);
        curve->setBounds(0, 0, 400, 160);
        curve->collapseToSelectedBand();
    }
    juce::Point<float> dot(int i) { return curve->getDrawnBandPosition(i); }
    juce::Component& surface() { return *curve; }
    juce::Point<float> boxFrom(int i) { return {dot(i).x - 10.0f, 2.0f}; }
    juce::Point<float> boxTo(int j) { return {dot(j).x + 10.0f, (float)curve->getHeight() - 2.0f}; }
    void click(int i, int mods) { clickAt(*curve, dot(i), mods); }
    bool selected(int i) { return curve->isBandSelected(i); }
};

using EditorTypes = ::testing::Types<CanvasAdapter, SurfaceAdapter, DrumAdapter, ClipLaneAdapter, PianoRollAdapter,
                                     LaneAdapter, EqAdapter>;
INSTANTIATE_TYPED_TEST_SUITE_P(Editors, MultiSelectGesture, EditorTypes);

} // namespace multi_select_gesture_tests
