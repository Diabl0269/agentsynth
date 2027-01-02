// Concern: the modulator band's identity and controls -- what routing it stands for, its names, tooltip and
// accessible value, its picture, and the knob gestures (drag, Up/Down, double-click) while no amount lane
// exists. The proxy doc behind the curve editor lives in ModulatorBandEdits.cpp.
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorBand.h"
#include "AudioEngine/ModulationName.h"
#include "UI/Controls/FineDrag/FineDrag.h"
#include "UI/Layout/PointEditing/DoubleClickPress.h"
#include "UI/Layout/TooltipHelpHandler.h"

#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/DragCursor.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneActions.h"
#include "UI/Timeline/AutomationLanes/LaneToolCursors.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorAmountLane.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kFocusRadius = 3.0f;

// What a screen reader reads and sets: the amount in -1..1, spoken as "+50%". Read-only while an amount
// lane exists, because the lane, not the knob, decides the amount then.
class AmountValueInterface : public juce::AccessibilityValueInterface {
public:
    explicit AmountValueInterface(ModulatorBand& band)
        : band_(band) {}
    bool isReadOnly() const override { return band_.amountLane() != nullptr; }
    double getCurrentValue() const override { return band_.currentAmount(); }
    juce::String getCurrentValueAsString() const override { return amountText(band_.currentAmount()); }
    void setValue(double value) override { band_.setKnobAmount(value); }
    void setValueAsString(const juce::String& text) override {
        setValue(text.retainCharacters("0123456789.-").getDoubleValue() / 100.0);
    }
    AccessibleValueRange getRange() const override { return {{-1.0, 1.0}, ModulatorBand::kNudgeStep}; }

private:
    ModulatorBand& band_;
};
} // namespace

ModulatorBand::ModulatorBand(TimelineViewState& viewState)
    : viewState_(viewState) {
    setComponentID("modulatorBand");
    toolCursors_ = std::make_unique<LaneToolCursors>();
    fine_ = std::make_unique<FineDrag>();
    doubleClick_ = std::make_unique<DoubleClickPress>();
    setInterceptsMouseClicks(false, false);
    setAccessible(false);
    proxy_.addListener(this);
    testModeProbe_ = makeLaneStateProbe("modulatorBandState", [this](juce::DynamicObject& into) {
        into.setProperty("cursor", laneCursorKind(getMouseCursor()));
        into.setProperty("hasAmountLane", amountLane() != nullptr);
        const auto* gesture = editor_ != nullptr ? &editor_->getShapeGesture() : nullptr;
        into.setProperty("laneRange",
                         gesture != nullptr && gesture->rangeIsOnThisLane() && gesture->getLaneRange()->hasWidth());
    });
    addChildComponent(*testModeProbe_);
    testModeProbe_->setVisible(true);
}

// Destroyed mid-drag, the release never comes: with no parameter named, the End only closes the undo step.
ModulatorBand::~ModulatorBand() {
    if (knobDragging_ && host_ != nullptr)
        host_->setNodeParameter(info_.attenuverterUuid, {}, 0.0f, ParameterEditPhase::End);
    cancelPendingUpdate();
    editor_.reset();
    proxy_.removeListener(this);
}

void ModulatorBand::setTransport(synth::TransportService* transport) {
    transport_ = transport;
    if (editor_ != nullptr)
        editor_->setTransport(transport);
}

// The grabbing hand while the knob drag runs; otherwise the tool's cursor, the same one the lanes show, but only
// where the curve editor takes the press. With no amount lane only Draw does (it starts one); Range and Erase
// have nothing to act on there and the press is the knob drag, so the cursor is the arrow the press behaves like.
juce::MouseCursor ModulatorBand::getMouseCursor() {
    if (knobDragging_ || editorHasPress_)
        return dragGrabCursor();
    if (!isEditable())
        return juce::Component::getMouseCursor();
    return editorTakesPress() ? toolCursors_->get(*this, tool_, drawShape_)
                              : juce::MouseCursor(juce::MouseCursor::NormalCursor);
}

bool ModulatorBand::editorTakesPress() const { return amountLane() != nullptr || tool_ == EditTool::Draw; }

void ModulatorBand::lookAndFeelChanged() {
    toolCursors_->invalidate();
    updateMouseCursor();
}

void ModulatorBand::setEditTool(EditTool tool) {
    tool_ = tool;
    updateMouseCursor();
    if (editor_ != nullptr)
        editor_->setEditTool(tool);
    updateClickRouting();
}

void ModulatorBand::setDrawShape(DrawShape shape) {
    drawShape_ = shape;
    if (editor_ != nullptr)
        editor_->setDrawShape(shape);
    updateMouseCursor();
}

void ModulatorBand::setNoiseSmooth(double smooth) {
    noiseSmooth_ = smooth;
    if (editor_ != nullptr)
        editor_->setNoiseSmooth(smooth);
}

void ModulatorBand::setFormulaWave(const FormulaWave& wave) {
    formulaWave_ = wave;
    if (editor_ != nullptr)
        editor_->setFormulaWave(wave);
}

void ModulatorBand::setLaneRange(LaneRangeSelection* range) {
    laneRange_ = range;
    if (editor_ != nullptr)
        editor_->setLaneRange(range);
}

// A routing with an Attenuverter gets the curve editor over its proxy lane and becomes a Tab stop; a direct
// cable has no amount to edit, so its band is decoration the row in the header column already names, and
// takes no clicks so the clip lanes underneath still decide.
void ModulatorBand::setModulator(const ModulatorInfo& info, synth::LaneId ownerLane,
                                 const juce::String& parameterName) {
    info_ = info;
    ownerLane_ = ownerLane;
    parameterName_ = parameterName;
    if (isEditable() && editor_ == nullptr) {
        editor_ = std::make_unique<AutomationLaneEditor>(viewState_);
        editor_->setTimelineDoc(&proxy_);
        editor_->setTransport(transport_);
        editor_->setEditTool(tool_);
        editor_->setDrawShape(drawShape_);
        editor_->setNoiseSmooth(noiseSmooth_);
        editor_->setFormulaWave(formulaWave_);
        editor_->setLaneRange(laneRange_);
        // The band is the one Tab stop and the one accessible node: the editor's press hands focus up to it.
        editor_->setWantsKeyboardFocus(false);
        editor_->onLaneMenuRequested = [this](const juce::PopupMenu::Options& options) {
            if (onMenuRequested)
                onMenuRequested(options);
        };
        editor_->onViewScrolledByDrag = [this] {
            if (onViewScrolledByDrag)
                onViewScrolledByDrag();
        };
        editor_->setAccessible(false);
        // An amount reads and types as the percent the row shows.
        editor_->valueToText = [](double amount) { return amountText(amount); };
        editor_->textToValue = [](const juce::String& text) -> std::optional<double> {
            if (const auto percent = PointValueField::parseNumber(text))
                return *percent / 100.0;
            return std::nullopt;
        };
        editor_->onSelectionChanged = [this] { reportSelection(); };
        addAndMakeVisible(*editor_);
        editor_->setBounds(getLocalBounds());
    } else if (!isEditable()) {
        editor_.reset();
    }
    if (isAccessible() != isEditable()) {
        setWantsKeyboardFocus(isEditable());
        setAccessible(isEditable());
    }
    if (const auto* lane = amountLane())
        readout_ = laneValueAt(*lane, 0.0);
    else
        readout_ = knobAmount();
    refreshFromDoc();
}

void ModulatorBand::refreshFromDoc() {
    if (!committing_)
        syncProxy();
    updateClickRouting();
    applyNames();
    repaint();
}

void ModulatorBand::setTrackColour(juce::Colour colour) {
    if (editor_ != nullptr)
        editor_->setCurveColour(colour);
}

void ModulatorBand::setAmountReadout(double amount) {
    const bool changed = std::abs(amount - readout_) > 1.0e-6;
    readout_ = amount;
    if (!committing_)
        syncProxy(); // the flat line follows the knob when it is moved on the canvas card
    if (changed) {
        applyNames();
        if (auto* handler = getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    }
}

const synth::AutomationLane* ModulatorBand::amountLane() const {
    return doc_ != nullptr ? amountLaneFor(*doc_, info_.attenuverterUuid) : nullptr;
}

double ModulatorBand::knobAmount() const {
    return host_ != nullptr && isEditable() ? (double)host_->getNodeParameter(info_.attenuverterUuid, kAmountParamId)
                                            : 0.0;
}

synth::TrackId ModulatorBand::ownerTrack() const {
    const auto* track = doc_ != nullptr ? doc_->getTrackForLane(ownerLane_) : nullptr;
    return track != nullptr ? track->id : synth::TrackId();
}

// The editor takes the press whenever it has something to do: a lane to edit, or a stroke that will create
// one. With no lane and a pointer tool the band itself takes it, as the knob drag.
void ModulatorBand::updateClickRouting() {
    setInterceptsMouseClicks(isEditable(), isEditable());
    if (editor_ != nullptr)
        editor_->setInterceptsMouseClicks(editorTakesPress(), false);
    updateMouseCursor();
}

// "<Parameter> <modulator> amount", e.g. "Cutoff LFO 1 amount", valued "+50%".
void ModulatorBand::applyNames() {
    if (!isEditable())
        return;
    const synth::ModulationName name{info_.sourceTitle, info_.sourceOutput, info_.targetTitle, parameterName_};
    setTitle(name.spoken() + " amount");
    setDescription(amountText(readout_));
}

juce::String ModulatorBand::getTooltip() {
    if (!isEditable())
        return {};
    const synth::ModulationName name{info_.sourceTitle, info_.sourceOutput, info_.targetTitle, parameterName_};
    if (amountLane() != nullptr)
        return "Draw to change how much " + name.sentence() + " over time; erase every point to go back to one amount";
    return "Drag to set how much " + name.sentence() +
           "; draw to change it over time. Up/Down nudges it (Shift: fine steps)";
}

std::unique_ptr<juce::AccessibilityHandler> ModulatorBand::createAccessibilityHandler() {
    if (!isEditable())
        return juce::Component::createAccessibilityHandler();
    // TooltipHelpHandler, so VoiceOver reads the tooltip as the band's help text.
    return std::make_unique<TooltipHelpHandler>(
        *this, juce::AccessibilityRole::slider, juce::AccessibilityActions{},
        juce::AccessibilityHandler::Interfaces{std::make_unique<AmountValueInterface>(*this)});
}

void ModulatorBand::resized() {
    if (editor_ != nullptr)
        editor_->setBounds(getLocalBounds());
}

// A direct cable: the faint "it modulates here" fill. An editable band is painted by its editor.
void ModulatorBand::paint(juce::Graphics& g) {
    if (!isEditable())
        g.fillAll(info_.colour.withAlpha(kBandAlpha));
}

void ModulatorBand::paintOverChildren(juce::Graphics& g) {
    if (isEditable())
        paintFocusRing(g, getLocalBounds().toFloat(), *this, kFocusRadius);
    bubble_.paint(g);
}

//==============================================================================
// The knob: while no amount lane exists, the flat line IS the Attenuverter's knob value.

void ModulatorBand::setKnobAmount(double amount) {
    if (host_ == nullptr || !isEditable() || amountLane() != nullptr)
        return;
    host_->setNodeParameter(info_.attenuverterUuid, kAmountParamId, (float)juce::jlimit(-1.0, 1.0, amount),
                            ParameterEditPhase::Once);
    setAmountReadout(knobAmount());
}

// A right-click opens the modulator row's menu at the pointer and starts no knob drag.
void ModulatorBand::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu()) {
        if (onMenuRequested)
            onMenuRequested(contextMenuOptionsAtPoint(e.getScreenPosition()));
        return;
    }
    grabKeyboardFocus();
    doubleClick_->press(e);
    // The second press of a double-click with a pointer tool starts the lane with a point there, held as on any lane.
    editorHasPress_ = doubleClick_->isSecondPress() && isEditable() && amountLane() == nullptr &&
                      tool_ != EditTool::Erase && tool_ != EditTool::Range && editor_ != nullptr;
    if (editorHasPress_) {
        editor_->mouseDown(e.getEventRelativeTo(editor_.get()));
        return;
    }
    knobDragging_ = false;
    knobCancelled_ = false;
    updateMouseCursor();
    bubble_.hide();
    knobDragStart_ = knobAmount();
    fine_->begin(e.position);
}

bool ModulatorBand::showContextMenuForKeyboardFocus() {
    if (!onMenuRequested)
        return false;
    onMenuRequested(contextMenuOptionsAtPoint(getScreenBounds().getPosition()));
    return true;
}

// Relative, like a knob: the band's full height is the whole -100%..+100% span. The undo step opens on the
// first real move, so a plain click records nothing.
void ModulatorBand::mouseDrag(const juce::MouseEvent& e) {
    doubleClick_->drag(e);
    if (editorHasPress_) {
        editor_->mouseDrag(e.getEventRelativeTo(editor_.get()));
        return;
    }
    if (host_ == nullptr || !isEditable() || amountLane() != nullptr || tool_ == EditTool::Erase ||
        tool_ == EditTool::Draw || !e.mods.isLeftButtonDown() || getHeight() <= 0 || knobCancelled_)
        return;
    const double value =
        juce::jlimit(-1.0, 1.0, knobDragStart_ - (double)fine_->travelled(e).y * 2.0 / (double)getHeight());
    const auto phase = knobDragging_ ? ParameterEditPhase::Change : ParameterEditPhase::Begin;
    knobDragging_ = true;
    host_->setNodeParameter(info_.attenuverterUuid, kAmountParamId, (float)value, phase);
    setAmountReadout(value);
    // The grabbing hand and the value bubble of a drag on an empty lane's flat line, from the first real move.
    updateMouseCursor();
    if (editor_ != nullptr)
        bubble_.show({(float)e.x, (float)editor_->valueToY(value)}, amountText(value));
}

void ModulatorBand::mouseUp(const juce::MouseEvent& e) {
    if (std::exchange(editorHasPress_, false)) {
        editor_->mouseUp(e.getEventRelativeTo(editor_.get()));
        return; // the edit rebuilds the rows: touch nothing after it
    }
    if (!knobDragging_)
        return;
    knobDragging_ = false;
    updateMouseCursor();
    bubble_.hide();
    if (host_ != nullptr)
        host_->setNodeParameter(info_.attenuverterUuid, kAmountParamId, (float)knobAmount(), ParameterEditPhase::End);
}

// The Range tool's double-click still adds after both clicks, as on any lane; for the rest the press has done it.
void ModulatorBand::mouseDoubleClick(const juce::MouseEvent& e) {
    if (isEditable() && amountLane() == nullptr && tool_ != EditTool::Erase && editor_ != nullptr)
        editor_->mouseDoubleClick(e.getEventRelativeTo(editor_.get()));
}

bool ModulatorBand::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::escapeKey && knobDragging_) {
        // Like the lane's flat-line drag: back to the value the drag started from, and the rest of the drag does
        // nothing.
        knobDragging_ = false;
        knobCancelled_ = true;
        updateMouseCursor();
        bubble_.hide();
        host_->setNodeParameter(info_.attenuverterUuid, kAmountParamId, (float)knobDragStart_, ParameterEditPhase::End);
        setAmountReadout(knobDragStart_);
        return true;
    }
    if (onMoveKey && onMoveKey(key))
        return true;
    if (key == juce::KeyPress::escapeKey && editor_ != nullptr)
        return editor_->keyPressed(key); // the editor has no focus of its own: an Escape mid-stroke is its
    if (!isEditable() || amountLane() != nullptr)
        return false;
    const int code = key.getKeyCode();
    if (code != juce::KeyPress::upKey && code != juce::KeyPress::downKey)
        return false;
    const double step = key.getModifiers().isShiftDown() ? kFineNudgeStep : kNudgeStep;
    setKnobAmount(knobAmount() + (code == juce::KeyPress::upKey ? step : -step));
    return true;
}

} // namespace synth::ui
