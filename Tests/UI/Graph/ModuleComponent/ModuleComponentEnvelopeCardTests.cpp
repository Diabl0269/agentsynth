// ModuleComponentEnvelopeCard tests: readout formatting, the graph disclosure toggle (the card body's
// Envelope view, open by default), the Time/Tempo switch, the curve model built from ADSRModule's params, two-way sync
// between the graph and the attack/hold/decay/sustain/release/*Curve parameters (driven through REAL synthesized mouse
// events, not the model's primitives directly -- see CurveEditorComponent's dragFrozenRange_
// doc comment on why a direct dragNodeTo() call exercises different geometry than a real drag),
// undo-gesture bracketing, the playhead stage/segment mapping, and the time axis that holds still while a cable moves a
// stage (the frame tests of the kind "a live display rescales its own axis").

#include "../Snapshots/SnapshotsNotesCardRig.h"
#include "AudioEngine/AudioEngine.h"
#include "ModuleComponentTestFixture.h"

#include "Modules/ADSRModule.h"
#include "Modules/Envelope/EnvelopeGenerator.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Graph/CardWidgets/NoteLengthFader.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

using synth::ui::CurveEditorComponent;

namespace {

juce::ToggleButton* findToggleByText(ModuleComponent& comp, const juce::String& text) {
    for (auto* child : comp.getChildren())
        if (auto* toggle = dynamic_cast<juce::ToggleButton*>(child))
            if (toggle->getButtonText() == text || toggle->getTitle() == text)
                return toggle;
    return nullptr;
}

CurveEditorComponent* findEnvelopeCurveEditor(ModuleComponent& comp) {
    for (auto* child : comp.getChildren())
        if (auto* curve = dynamic_cast<CurveEditorComponent*>(child))
            return curve;
    return nullptr;
}

juce::MouseEvent curveMouseEvent(juce::Component& comp, juce::Point<float> pos, bool dragged,
                                 juce::Point<float> downPos) {
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos,
                            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &comp, &comp, juce::Time::getCurrentTime(), downPos, juce::Time::getCurrentTime(), 1,
                            dragged);
}

// Opens the envelope graph the same way a click would -- via onClick() directly, not
// triggerClick(): triggerClick() posts an async command message with no message pump to deliver
// it headless (the same workaround every other headless button test in this suite already uses).
CurveEditorComponent* openEnvelopeGraph(ModuleComponent& comp) {
    auto* toggle = findToggleByText(comp, "Show Envelope Graph");
    if (toggle == nullptr)
        return nullptr;
    toggle->setToggleState(true, juce::sendNotificationSync);
    return findEnvelopeCurveEditor(comp);
}

int countChildrenOfType(ModuleComponent& comp, bool wantToggle) {
    int count = 0;
    for (auto* child : comp.getChildren()) {
        if (wantToggle && dynamic_cast<juce::ToggleButton*>(child) != nullptr)
            ++count;
        else if (!wantToggle && dynamic_cast<juce::ComboBox*>(child) != nullptr)
            ++count;
    }
    return count;
}

} // namespace

TEST_F(ModuleComponentTest, AdsrEnvelopeGraphIsOpenByDefaultAndShrinksTheCardWhenClosed) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ADSRModule processor;
    ModuleComponent moduleComponent(&processor, juce::AudioProcessorGraph::NodeID(1), editor);

    auto* curve = findEnvelopeCurveEditor(moduleComponent);
    ASSERT_NE(curve, nullptr);
    EXPECT_TRUE(curve->isVisible()) << "the designed default layout opens the envelope view";
    EXPECT_EQ(curve, moduleComponent.getCardBody()->findView(synth::CardView::Envelope))
        << "the editor is the card body's view, not a second panel";

    const int openHeight = moduleComponent.getHeight();
    auto* toggle = findToggleByText(moduleComponent, "Show Envelope Graph");
    ASSERT_NE(toggle, nullptr);
    EXPECT_TRUE(toggle->getToggleState());
    EXPECT_TRUE(moduleComponent.getLocalBounds().contains(curve->getBounds()));

    toggle->setToggleState(false, juce::sendNotificationSync);
    EXPECT_FALSE(curve->isVisible());
    EXPECT_LT(moduleComponent.getHeight(), openHeight) << "closing the graph must shrink the card";

    toggle->setToggleState(true, juce::sendNotificationSync);
    EXPECT_TRUE(curve->isVisible());
    EXPECT_EQ(moduleComponent.getHeight(), openHeight) << "opening the graph must give the height back";
}

TEST_F(ModuleComponentTest, AdsrEnvelopeCurveModelMatchesDefaultParams) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ADSRModule processor;
    ModuleComponent moduleComponent(&processor, juce::AudioProcessorGraph::NodeID(1), editor);

    auto* curve = findEnvelopeCurveEditor(moduleComponent);
    ASSERT_NE(curve, nullptr);
    const auto& model = curve->getModel();

    ASSERT_EQ(model.getNumNodes(), 5);
    EXPECT_DOUBLE_EQ(model.getNode(0).x, 0.0);
    EXPECT_FLOAT_EQ(model.getNode(0).y, 0.0f);
    EXPECT_NEAR(model.segmentDuration(0), 0.001, 1e-6) << "attack default";
    EXPECT_EQ(dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&processor, "hold"))->get(), 0.0f)
        << "hold default";
    EXPECT_GT(model.segmentDuration(1), 0.0)
        << "a zero hold is drawn at a small share of the axis, wide enough to grab";
    EXPECT_LT(model.segmentDuration(1), 0.05);
    EXPECT_NEAR(model.segmentDuration(2), 1.0, 1e-6) << "decay default";
    EXPECT_NEAR(model.segmentDuration(3), 0.015, 1e-6) << "release default";
    EXPECT_FLOAT_EQ(model.getNode(3).y, 1.0f) << "sustain default";
    EXPECT_FLOAT_EQ(model.getBend(0), 0.0f) << "attackCurve default";
    EXPECT_FLOAT_EQ(model.getBend(2), 0.65f) << "decayCurve default";
    EXPECT_FLOAT_EQ(model.getBend(3), 0.65f) << "releaseCurve default";
    EXPECT_FALSE(model.isBendable(1)) << "the hold plateau (level 1 -> 1) has no curve param behind it";
}

// The graph draws the decay and release on the curve the generator plays them on, and the attack on its own.
TEST_F(ModuleComponentTest, AdsrEnvelopeGraphDrawsDecayAndReleaseOnTheFadeCurve) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ADSRModule processor;
    ModuleComponent moduleComponent(&processor, juce::AudioProcessorGraph::NodeID(1), editor);

    auto* curve = findEnvelopeCurveEditor(moduleComponent);
    ASSERT_NE(curve, nullptr);
    const auto& model = curve->getModel();
    const float releaseMiddle = model.valueAt(3, 0.5f);
    EXPECT_NEAR(releaseMiddle, 1.0f - synth::EnvelopeGenerator::fadeShape(0.5f, 0.65f), 1e-6f);
    EXPECT_NE(releaseMiddle, 1.0f - synth::EnvelopeGenerator::shape(0.5f, 0.65f));
    EXPECT_NEAR(model.valueAt(0, 0.5f), 0.5f, 1e-6f) << "the linear attack";
}

// The three curve params are edited ONLY through the graph's bend handles -- they are not in
// the generic auto-slider UI entirely.
TEST_F(ModuleComponentTest, AdsrCurveParamsAreNotExposedAsSliders) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ADSRModule processor;
    ModuleComponent moduleComponent(&processor, juce::AudioProcessorGraph::NodeID(1), editor);

    for (auto* child : moduleComponent.getChildren())
        if (auto* slider = dynamic_cast<juce::Slider*>(child))
            for (const char* curveId : {"Attack Curve", "Decay Curve", "Release Curve"})
                EXPECT_NE(slider->getComponentID(), juce::String(curveId));
}

// A real node drag (mouseDown + mouseDrag + mouseUp, not a direct dragNodeTo() call) must write
// the corresponding AudioParameterFloat, and the whole gesture must cost exactly one undo entry.
TEST_F(ModuleComponentTest, DraggingTheAttackNodeWritesTheAttackParamAsOneUndoStep) {
    AudioEngine engine;
    GraphEditor editor(engine);
    // captureBeforeState/pushSnapshotFromCapture diff the ENGINE's own graph (AIStateMapper::
    // graphToJSON), so the processor must be a real node in it -- a bare ADSRModule off to the
    // side would leave that snapshot unchanged by the drag and no undo step would ever be pushed.
    auto* adsr = new ADSRModule();
    auto node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(adsr));
    ASSERT_NE(node, nullptr);
    auto& processor = *adsr;
    AppUndoManager undoManager;
    ModuleComponent moduleComponent(adsr, node->nodeID, editor, &undoManager);

    auto* curve = openEnvelopeGraph(moduleComponent);
    ASSERT_NE(curve, nullptr);
    ASSERT_GT(curve->getWidth(), 0);
    ASSERT_GT(curve->getHeight(), 0);

    auto* attackParam = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&processor, "attack"));
    ASSERT_NE(attackParam, nullptr);
    const float before = attackParam->get();

    const auto geometry = curve->getGeometryForTest();
    const auto nodePos = geometry.nodePosition(1);                    // attack-peak node
    const auto targetPos = nodePos + juce::Point<float>(20.0f, 0.0f); // drag right: longer attack

    const int serialBefore = undoManager.getEditSerial();

    curve->mouseDown(curveMouseEvent(*curve, nodePos, false, nodePos));
    curve->mouseDrag(curveMouseEvent(*curve, targetPos, true, nodePos));
    curve->mouseUp(curveMouseEvent(*curve, targetPos, true, nodePos));

    EXPECT_GT(attackParam->get(), before) << "dragging the attack node right must raise the attack param";
    EXPECT_EQ(undoManager.getEditSerial(), serialBefore + 1) << "one whole drag must cost exactly one undo step";

    // The knob mirrors the graph: SliderParameterAttachment listens on the same parameter.
    juce::Slider* attackSlider = nullptr;
    for (auto* child : moduleComponent.getChildren())
        if (auto* slider = dynamic_cast<juce::Slider*>(child))
            if (slider->getComponentID() == "Attack")
                attackSlider = slider;
    ASSERT_NE(attackSlider, nullptr);
    EXPECT_NEAR(attackSlider->getValue(), attackParam->get(), 1e-4);
}

// A bend-handle drag must write the matching curve parameter (segment 2 = decay -> decayCurve).
TEST_F(ModuleComponentTest, DraggingTheDecayBendHandleWritesDecayCurve) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ADSRModule processor;
    ModuleComponent moduleComponent(&processor, juce::AudioProcessorGraph::NodeID(1), editor);

    // Default sustain is 1.0, which makes the decay segment (hold-end level 1.0 -> sustain) flat
    // -- bendHandlePosition() deliberately returns nullopt for a flat segment (no visible bend),
    // so a non-default sustain is needed for a decay bend handle to exist at all.
    auto* sustainParam = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&processor, "sustain"));
    ASSERT_NE(sustainParam, nullptr);
    sustainParam->setValueNotifyingHost(sustainParam->convertTo0to1(0.5f));

    auto* curve = openEnvelopeGraph(moduleComponent);
    ASSERT_NE(curve, nullptr);

    auto* decayCurveParam = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&processor, "decayCurve"));
    ASSERT_NE(decayCurveParam, nullptr);
    const float before = decayCurveParam->get();

    const auto geometry = curve->getGeometryForTest();
    const auto handlePos = geometry.bendHandlePosition(2); // decay segment
    ASSERT_TRUE(handlePos.has_value());
    const auto targetPos = *handlePos + juce::Point<float>(0.0f, 30.0f);

    curve->mouseDown(curveMouseEvent(*curve, *handlePos, false, *handlePos));
    curve->mouseDrag(curveMouseEvent(*curve, targetPos, true, *handlePos));
    curve->mouseUp(curveMouseEvent(*curve, targetPos, true, *handlePos));

    EXPECT_NE(decayCurveParam->get(), before) << "dragging the decay bend handle must change decayCurve";
}

// Reverse sync: an external parameter write (automation/undo/preset load — simulated here via
// setValueNotifyingHost, which is exactly what those paths do) must update the curve model.
TEST_F(ModuleComponentTest, SettingTheSustainParamExternallyUpdatesTheCurveModel) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ADSRModule processor;
    ModuleComponent moduleComponent(&processor, juce::AudioProcessorGraph::NodeID(1), editor);

    auto* curve = findEnvelopeCurveEditor(moduleComponent);
    ASSERT_NE(curve, nullptr);

    auto* sustainParam = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&processor, "sustain"));
    ASSERT_NE(sustainParam, nullptr);
    sustainParam->setValueNotifyingHost(sustainParam->convertTo0to1(0.25f));

    EXPECT_NEAR(curve->getModel().getNode(3).y, 0.25f, 1e-4) << "the graph must reflect a knob/automation change";
}

TEST_F(ModuleComponentTest, EnvelopePlayheadMapsStageToSegmentOnlyWhenGraphIsOpen) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ADSRModule processor;
    processor.prepareToPlay(44100.0, 512);
    ModuleComponent moduleComponent(&processor, juce::AudioProcessorGraph::NodeID(1), editor);

    auto* curve = findEnvelopeCurveEditor(moduleComponent);
    ASSERT_NE(curve, nullptr);

    // Trigger a note so the playhead leaves Idle, then run the module a bit so the generator is
    // mid-attack when we sample it.
    juce::AudioBuffer<float> buf(1, 16);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
    processor.processBlock(buf, midi);

    // Closed: the timer-driven poll must not touch the playhead (no visible curve to show it on).
    auto* toggle = findToggleByText(moduleComponent, "Show Envelope Graph");
    ASSERT_NE(toggle, nullptr);
    toggle->setToggleState(false, juce::sendNotificationSync);
    ASSERT_FALSE(curve->isVisible());
    moduleComponent.timerCallback();
    EXPECT_FALSE(curve->getPlayhead().has_value()) << "a closed graph must not show a playhead";

    toggle->setToggleState(true, juce::sendNotificationSync);
    ASSERT_TRUE(curve->isVisible());

    moduleComponent.timerCallback();
    ASSERT_TRUE(curve->getPlayhead().has_value()) << "an in-flight note with the graph open must show a playhead";
    EXPECT_EQ(curve->getPlayhead()->segment, 0) << "a freshly triggered note is in the Attack stage (segment 0)";
}

// tempoSync and the four divisions are ordinary items of the layout: the Time/Tempo Sync is a caption button
// (a toggle), and each division is a note-length fader (with an S | T | D picker) that shares its
// stage's cell, so a fresh card has the four division faders, no plain combo and no generic toggle for tempoSync.
TEST_F(ModuleComponentTest, AdsrTempoSyncIsACaptionButtonAndTheFourDivisionsAreNoteLengthFadersInTheStageCells) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ADSRModule processor;
    ModuleComponent moduleComponent(&processor, juce::AudioProcessorGraph::NodeID(1), editor);

    auto* body = moduleComponent.getCardBody();
    ASSERT_NE(body, nullptr);
    for (const char* division : {"attackDiv", "holdDiv", "decayDiv", "releaseDiv"}) {
        auto* fader = dynamic_cast<synth::ui::NoteLengthFader*>(body->findWidget(division));
        ASSERT_NE(fader, nullptr) << division;
        EXPECT_EQ(fader->getPicker().getNumSegments(), 3) << division << ": S | T | D";
    }
    EXPECT_NE(dynamic_cast<juce::ToggleButton*>(body->findWidget("tempoSync")), nullptr);
}

TEST_F(ModuleComponentTest, AdsrTimeTempoSwitchDefaultsToTimeAndWritesAndFollowsTheRealTempoSyncParam) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ADSRModule processor;
    ModuleComponent moduleComponent(&processor, juce::AudioProcessorGraph::NodeID(1), editor);

    auto* tempoSyncParam = dynamic_cast<juce::AudioParameterBool*>(findParameterByID(&processor, "tempoSync"));
    ASSERT_NE(tempoSyncParam, nullptr);
    ASSERT_FALSE(tempoSyncParam->get()) << "tempoSync defaults false: Time";

    auto* sw = dynamic_cast<juce::ToggleButton*>(moduleComponent.getCardBody()->findWidget("tempoSync"));
    ASSERT_NE(sw, nullptr);
    EXPECT_EQ(sw->getButtonText(), "Sync");
    EXPECT_FALSE(sw->getToggleState());

    sw->setToggleState(true, juce::sendNotificationSync);
    EXPECT_TRUE(tempoSyncParam->get()) << "lighting Sync must write tempoSync=true";
    sw->setToggleState(false, juce::sendNotificationSync);
    EXPECT_FALSE(tempoSyncParam->get()) << "unlighting Sync must write tempoSync=false";

    // Reverse sync: an external write (automation/undo/preset load) must move the switch.
    tempoSyncParam->setValueNotifyingHost(1.0f);
    EXPECT_TRUE(sw->getToggleState());
}

// The graph's time axis fits the knob values; a modulated node slides on it, a modulated envelope longer than it
// grows it once, and the axis fits the knobs again once every stage rests on its knob.
namespace {

// The ADSR's parameter-CV jacks (ADSRModule's kAttackChannel .. kReleaseChannel).
constexpr int kAttackCv = 9;
constexpr int kHoldCv = 10;
constexpr int kReleaseCv = 13;

void setStored(juce::AudioProcessor& p, const char* id, float value) {
    auto* param = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&p, id));
    ASSERT_NE(param, nullptr);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

void renderWithCv(ADSRModule& adsr, std::initializer_list<std::pair<int, float>> cvs) {
    juce::AudioBuffer<float> buffer(juce::jmax(adsr.getTotalNumInputChannels(), adsr.getTotalNumOutputChannels()), 64);
    buffer.clear();
    for (const auto& [channel, value] : cvs)
        juce::FloatVectorOperations::fill(buffer.getWritePointer(channel), value, buffer.getNumSamples());
    juce::MidiBuffer midi;
    adsr.processBlock(buffer, midi);
}

CurveEditorComponent* openGraph(ModuleComponent& comp) {
    for (auto* child : comp.getChildren())
        if (auto* toggle = dynamic_cast<juce::ToggleButton*>(child))
            if (toggle->getTitle() == "Show Envelope Graph")
                toggle->setToggleState(true, juce::sendNotificationSync);
    for (auto* child : comp.getChildren())
        if (auto* curve = dynamic_cast<CurveEditorComponent*>(child))
            return curve;
    return nullptr;
}

// Where the graph draws its time grid: each tick's time and pixel column.
struct Grid {
    std::vector<double> times;
    std::vector<float> columns;
};

Grid gridOf(const CurveEditorComponent& curve) {
    const auto geometry = curve.getGeometryForTest();
    Grid grid;
    grid.times = geometry.computeGridTicks();
    for (const double t : grid.times)
        grid.columns.push_back(geometry.xForTime(t));
    return grid;
}

void expectSameGrid(const Grid& a, const Grid& b, const char* when) {
    ASSERT_EQ(a.times.size(), b.times.size()) << when;
    for (size_t i = 0; i < a.times.size(); ++i) {
        EXPECT_DOUBLE_EQ(a.times[i], b.times[i]) << when << ", tick " << i;
        EXPECT_NEAR(a.columns[i], b.columns[i], 1.0e-3f) << when << ", tick " << i;
    }
}

float nodeX(const CurveEditorComponent& curve, int node) { return curve.getGeometryForTest().nodePosition(node).x; }

// An ADSR card with its graph open, fed one block at a time.
struct Rig {
    AudioEngine engine;
    ADSRModule* adsr = new ADSRModule();
    std::unique_ptr<GraphEditor> editor;
    std::unique_ptr<ModuleComponent> comp;
    CurveEditorComponent* curve = nullptr;

    Rig() {
        auto node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(adsr));
        editor = std::make_unique<GraphEditor>(engine);
        comp = std::make_unique<ModuleComponent>(adsr, node->nodeID, *editor);
        adsr->prepareToPlay(48000.0, 64);
        curve = openGraph(*comp);
    }
    ~Rig() {
        comp.reset();
        editor.reset();
    }
    // One block with these CVs, then the card's 15 Hz follow.
    void frame(std::initializer_list<std::pair<int, float>> cvs) {
        renderWithCv(*adsr, cvs);
        comp->timerCallback();
    }
};

} // namespace

// Regression test for FRO2481: a CV on Attack rescaled the whole time axis, so the grid swam with the node.
TEST_F(ModuleComponentTest, EnvelopeGraphTimeGridHoldsStillWhileACableMovesAStage) {
    Rig rig;
    ASSERT_NE(rig.curve, nullptr);
    ASSERT_GT(rig.curve->getWidth(), 0);
    setStored(*rig.adsr, "attack", 0.5f);
    setStored(*rig.adsr, "decay", 0.5f);
    setStored(*rig.adsr, "release", 0.5f);
    rig.frame({});
    const Grid before = gridOf(*rig.curve);
    const float attackBefore = nodeX(*rig.curve, 1);
    ASSERT_GE(before.times.size(), 3u);

    // Small swings either way, down to an attack of zero: the attack node and the nodes after it slide, the grid
    // does not.
    for (const float cv : {0.02f, -0.03f, 0.01f, -1.0f}) {
        rig.frame({{kAttackCv, cv}});
        expectSameGrid(before, gridOf(*rig.curve), "attack CV");
        EXPECT_NE(nodeX(*rig.curve, 1), attackBefore) << "the attack node follows the CV (" << cv << ")";
        EXPECT_NEAR(rig.curve->getModel().segmentDuration(0), rig.adsr->getModulatedAttack(), 1e-5);
    }
}

// Regression test for FRO2481: a stage whose knob is zero turned from the editor's fixed-width zero segment into a
// timed one as its CV rose, shifting every grid line after it.
TEST_F(ModuleComponentTest, EnvelopeGraphTimeGridHoldsStillWhenAZeroKnobStageIsModulated) {
    Rig rig;
    ASSERT_NE(rig.curve, nullptr);
    setStored(*rig.adsr, "attack", 0.5f);
    setStored(*rig.adsr, "hold", 0.0f);
    setStored(*rig.adsr, "decay", 0.5f);
    setStored(*rig.adsr, "release", 0.5f);
    rig.frame({});
    const Grid before = gridOf(*rig.curve);
    const float holdEndBefore = nodeX(*rig.curve, 2);
    EXPECT_GT(holdEndBefore - nodeX(*rig.curve, 1), 4.0f) << "a zero hold is still drawn wide enough to grab";

    for (const float cv : {0.001f, 0.01f, 0.02f}) {
        rig.frame({{kHoldCv, cv}});
        expectSameGrid(before, gridOf(*rig.curve), "hold CV");
    }
    EXPECT_GT(nodeX(*rig.curve, 2), holdEndBefore) << "a hold pushed past its drawn width moves its node";
}

// Regression test for FRO2481: a modulated envelope longer than the knob-fitted axis grows it once, keeps it while the
// modulation runs, and fits the knobs again once the stages rest (the cable removed or undone).
TEST_F(ModuleComponentTest, EnvelopeGraphAxisGrowsOnceForALongReachAndFitsTheKnobsAgainAtRest) {
    Rig rig;
    ASSERT_NE(rig.curve, nullptr);
    setStored(*rig.adsr, "attack", 0.2f);
    setStored(*rig.adsr, "decay", 0.3f);
    setStored(*rig.adsr, "release", 0.3f);
    rig.frame({});
    const Grid atRest = gridOf(*rig.curve);
    const double restRange = rig.curve->getGeometryForTest().getVisibleRange();

    rig.frame({{kReleaseCv, 0.3f}}); // release +1.5 s: far past the knob axis
    EXPECT_GT(rig.curve->getGeometryForTest().getVisibleRange(), rig.curve->getModel().getMaxX())
        << "the whole modulated envelope is on screen";
    const Grid grown = gridOf(*rig.curve);

    for (const float cv : {0.2f, 0.25f, 0.1f, 0.3f, 0.0f}) {
        rig.frame({{kReleaseCv, cv}});
        expectSameGrid(grown, gridOf(*rig.curve), "release CV inside the grown axis");
    }

    for (int poll = 0; poll < 12; ++poll)
        rig.frame({});
    EXPECT_DOUBLE_EQ(rig.curve->getGeometryForTest().getVisibleRange(), restRange);
    expectSameGrid(atRest, gridOf(*rig.curve), "after the stages rest on their knobs");
}

// BPM mode reads the divisions, never the stage CVs, so its axis already holds; this pins it.
TEST_F(ModuleComponentTest, EnvelopeGraphTimeGridHoldsStillInTempoModeUnderAStageCv) {
    Rig rig;
    ASSERT_NE(rig.curve, nullptr);
    auto* tempoSync = dynamic_cast<juce::AudioParameterBool*>(findParameterByID(rig.adsr, "tempoSync"));
    ASSERT_NE(tempoSync, nullptr);
    tempoSync->setValueNotifyingHost(1.0f);
    rig.frame({});
    const Grid before = gridOf(*rig.curve);
    for (const float cv : {0.3f, -0.3f})
        rig.frame({{kAttackCv, cv}});
    expectSameGrid(before, gridOf(*rig.curve), "attack CV in tempo mode");
}

// With the ring between two snapshots an edit is shared between them; a graph drag that did not hold its parameter
// moved the drawn curve less than the pointer.
TEST_F(ModuleComponentTest, AnEnvelopeGraphDragWithTheRingBetweenSnapshotsFollowsThePointer) {
    snapshot_test::NotesRig rig("ADSR");
    rig.param("snapX").setValueNotifyingHost(0.5f);
    rig.param("snapY").setValueNotifyingHost(0.4f);
    rig.tick();
    auto* curve = findEnvelopeCurveEditor(rig.card());
    ASSERT_NE(curve, nullptr);
    constexpr int kSustainNode = 3; // up and down is Sustain, whose axis never rescales
    const auto from = curve->getGeometryForTest().nodePosition(kSustainNode);
    const auto to = from + juce::Point<float>(0.0f, 30.0f);
    const int serial = rig.undo.getEditSerial();
    curve->mouseDown(curveMouseEvent(*curve, from, false, from));
    for (int i = 1; i <= 6; ++i) {
        const auto at = from + (to - from) * ((float)i / 6.0f);
        curve->mouseDrag(curveMouseEvent(*curve, at, true, from));
        rig.play({}, 2); // the module blends, the card reads
        EXPECT_NEAR(curve->getGeometryForTest().nodePosition(kSustainNode).y, at.y, 1.5f) << "step " << i;
    }
    curve->mouseUp(curveMouseEvent(*curve, to, true, from));
    rig.play({}, 4);
    EXPECT_NEAR(curve->getGeometryForTest().nodePosition(kSustainNode).y, to.y, 1.5f) << "and it stays on release";
    EXPECT_EQ(rig.undo.getEditSerial(), serial + 1);
}
