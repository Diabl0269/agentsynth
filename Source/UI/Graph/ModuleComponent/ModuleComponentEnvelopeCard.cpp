// ModuleComponentEnvelopeCard.cpp -- the ADSR card's envelope graph: the curve editor the card body places
// as its Envelope view (CardBodyViews.cpp), the "Show Envelope Graph" toggle that opens and closes it, the
// two-way sync between attack/hold/decay/sustain/release/*Curve (or the *Div divisions while tempoSync is
// on) and the curve editor's model, undo-gesture wiring, and the playhead poll. The Time/Tempo switch and
// the stage controls (each division swapped in for its time) are the card body's own, laid out from the
// layout; this unit never touches them. ModuleComponent is declared in ModuleComponent.h; the rest of its
// implementation lives in the sibling ModuleComponent*.cpp units next to this one.
#include "AudioEngine/AudioEngine.h"
#include "ModuleComponent.h"
#include "ModuleComponentInternal.h"
#include "Modules/ADSRModule.h"
#include "Modules/Envelope/EnvelopeGenerator.h"
#include "Modules/Envelope/EnvelopeTempoSync.h"
#include "Modules/LFOModule.h"
#include "Modules/Snapshots/RestingValue.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Graph/CardWidgets/CardIconToggle.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ParameterHand.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Layout/MotionFramePump.h"
#include "UI/Layout/ScrolledOutOfView.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/CurveEditor/PlayheadFollower.h"
#include "UI/ModuleViews/ModReadout/ModReadoutCard.h"
#include <array>
#include <cmath>
#include <limits>

using namespace detail;
using synth::ui::CurveMode;
using synth::ui::CurveModel;
using synth::ui::CurveNode;

namespace {

// A parameter as its knob shows it, in its own range: the live one moves with a snapshot blend.
float shownOf(const juce::RangedAudioParameter& param) { return param.convertFrom0to1(synth::shownValueOf(param)); }

// BPM-mode tick-label formatter: the model's x axis stays in seconds either way (see
// buildEnvelopeCurveModel), so this only changes how a time is WORDED — in beats at `bpm`, not
// seconds. Kept simple per the design brief: whole beats read "N beat(s)"; anything else falls
// back to a plain "x.xx beats" rather than trying to spell out a sub-beat division name from a
// single tick time, which the grid's own 1/2/5x10^n spacing does not line up with a division
// boundary in general.
juce::String envelopeBeatLabel(double seconds, double bpm) {
    const double beats = seconds * bpm / 60.0;
    const double rounded = std::round(beats);
    if (std::abs(beats - rounded) < 0.01) {
        const int n = (int)rounded;
        return juce::String(n) + (n == 1 ? " beat" : " beats");
    }
    return juce::String(beats, 2) + " beats";
}

// An ADSRModule's attack/hold/decay/release (seconds; the tempo divisions' seconds in BPM mode) and sustain, both as
// the knobs set them and as the processor publishes them (knob plus modulation, see getModulatedAttack). The graph
// draws the played values; its time axis fits the knob values, so a cable moves the nodes and never the axis.
struct EnvelopeStages {
    std::array<double, 4> knob{};
    std::array<double, 4> played{};
    float knobSustain = 0.0f;
    float playedSustain = 0.0f;
    double maxStageSeconds = 5.0;
};

// A stage the knobs leave at zero is drawn this share of the knob-fitted axis wide (about the 12 px the editor's own
// zero-length rule gave), and the editor's zero-length width is off: a modulated stage crossing zero then never
// changes how many fixed-width segments there are, which would shift every grid line by that width.
constexpr double kZeroStageAxisShare = 0.03;
constexpr double kAxisHeadroom = 1.1; // the editor's own auto-fit headroom over the total, kept for the knob fit
constexpr double kAxisGrowth = 1.25;  // a modulated total past the axis grows it this far past, so it grows rarely
constexpr int kRestPollsToLetGo = 8;  // about half a second of the 15 Hz follow with every stage on its knob

EnvelopeStages readEnvelopeStages(juce::AudioProcessor& processor) {
    auto floatParam = [&processor](const char* paramID) -> float {
        auto* p = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&processor, paramID));
        return p != nullptr ? shownOf(*p) : 0.0f;
    };
    auto* tempoSyncParam = dynamic_cast<juce::AudioParameterBool*>(findParameterByID(&processor, "tempoSync"));
    const bool bpmMode = tempoSyncParam != nullptr && shownOf(*tempoSyncParam) > 0.5f;
    auto* adsr = dynamic_cast<ADSRModule*>(&processor);

    EnvelopeStages stages;
    stages.knobSustain = floatParam("sustain");
    stages.playedSustain = adsr != nullptr ? adsr->getModulatedSustain() : stages.knobSustain;
    if (bpmMode) {
        // Each movable node's maxSegment mirrors the ceiling the mode can reach: the longest division ("1/1D") at the
        // module's last-seen tempo, so a graph drag never asks for a duration the mode cannot represent. The stage CVs
        // are ignored while synced, so knob and played are the same divisions.
        const double bpm = adsr != nullptr ? adsr->getLastSeenBpm() : 120.0;
        int i = 0;
        for (const char* paramID : {"attackDiv", "holdDiv", "decayDiv", "releaseDiv"}) {
            auto* p = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(&processor, paramID));
            stages.knob[(size_t)i++] =
                p != nullptr ? (double)synth::envelopeNoteDivisionSeconds(juce::roundToInt(shownOf(*p)), bpm) : 0.0;
        }
        stages.played = stages.knob;
        stages.maxStageSeconds = (double)synth::envelopeLongestDivisionBeats() * 60.0 / juce::jmax(1.0, bpm);
        return stages;
    }
    // MS mode: the ceiling is ADSRModule's own stage NormalisableRange (5 s, see ADSRModule.h).
    stages.knob = {floatParam("attack"), floatParam("hold"), floatParam("decay"), floatParam("release")};
    stages.played = stages.knob;
    if (adsr != nullptr)
        stages.played = {adsr->getModulatedAttack(), adsr->getModulatedHold(), adsr->getModulatedDecay(),
                         adsr->getModulatedRelease()};
    return stages;
}

// The time axis the knobs alone ask for: the knob total plus the editor's usual headroom, solved together with the
// zero-knob stages' drawn width (each a share of the axis itself).
double knobFittedAxisSeconds(const EnvelopeStages& stages) {
    double total = 0.0;
    int zeroStages = 0;
    for (const double seconds : stages.knob) {
        total += juce::jmax(0.0, seconds);
        zeroStages += seconds <= 0.0 ? 1 : 0;
    }
    if (total <= 0.0)
        return 1.0;
    return kAxisHeadroom * total / (1.0 - kAxisHeadroom * kZeroStageAxisShare * (double)zeroStages);
}

// The axis grown past the knob fit (0 = not grown): kept while it holds the drawn envelope, else grown past it.
double grownAxisSeconds(double knobAxis, double grown, double drawnTotal) {
    const double axis = juce::jmax(knobAxis, grown);
    if (drawnTotal <= axis)
        return grown;
    return drawnTotal * kAxisGrowth;
}

bool stagesRestOnTheirKnobs(const EnvelopeStages& stages) {
    for (size_t i = 0; i < stages.knob.size(); ++i)
        if (std::abs(stages.played[i] - stages.knob[i]) > 1.0e-6)
            return false;
    return std::abs(stages.playedSustain - stages.knobSustain) <= 1.0e-6f;
}

// The five node positions (time in seconds, level in 0..1) the sound plays, the curve params as stored. Node x is
// CUMULATIVE (origin=0, attack peak=attack, hold end=attack+hold, ...) per CurveModel::setNodeX's ripple contract: an
// x-edit on one node preserves every OTHER node's own segment duration, which is exactly why
// writeEnvelopeParamsFromCurve below can safely recompute all four durations from segmentDuration() after any
// single-node drag. A stage whose knob is zero is drawn at least kZeroStageAxisShare of the knob axis wide.
CurveModel buildEnvelopeCurveModel(juce::AudioProcessor& processor, const EnvelopeStages& stages, double knobAxis) {
    auto floatParam = [&processor](const char* paramID) -> float {
        auto* p = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&processor, paramID));
        return p != nullptr ? shownOf(*p) : 0.0f;
    };
    std::array<double, 4> drawn{};
    for (size_t i = 0; i < drawn.size(); ++i)
        drawn[i] = stages.knob[i] <= 0.0 ? juce::jmax(stages.played[i], kZeroStageAxisShare * knobAxis)
                                         : juce::jmax(stages.played[i], 0.0);
    const auto [attack, hold, decay, release] = drawn;
    const double kMaxStageSeconds = stages.maxStageSeconds;

    std::vector<CurveNode> nodes(5);
    nodes[0] = {0.0, 0.0f, /*xMovable*/ false, /*yMovable*/ false, 0.0, 0.0, 0.0f, 0.0f};
    nodes[1] = {attack, 1.0f, true, false, 0.0, kMaxStageSeconds, 1.0f, 1.0f};
    nodes[2] = {attack + hold, 1.0f, true, false, 0.0, kMaxStageSeconds, 1.0f, 1.0f};
    nodes[3] = {attack + hold + decay, stages.playedSustain, true, true, 0.0, kMaxStageSeconds, 0.0f, 1.0f};
    nodes[4] = {attack + hold + decay + release, 0.0f, true, false, 0.0, kMaxStageSeconds, 0.0f, 0.0f};

    // Segments 2 and 3 are the decay and release, which fade on EnvelopeGenerator::fadeShape; the attack and hold
    // keep the plain shape.
    CurveModel model(CurveMode::Fixed, [](float progress, float bend, int segment) {
        return segment >= 2 ? synth::EnvelopeGenerator::fadeShape(progress, bend)
                            : synth::EnvelopeGenerator::shape(progress, bend);
    });
    model.setNodes(std::move(nodes));
    model.setBend(0, floatParam("attackCurve"));
    model.setBend(2, floatParam("decayCurve"));
    model.setBend(3, floatParam("releaseCurve"));
    model.setBendable(1, false); // hold: flat (level 1 -> 1), no curve param behind it
    return model;
}

} // namespace

void ModuleComponent::createEnvelopeCardControls() {
    // The curve editor is the card body's Envelope view, when the layout places one; a layout without it
    // draws no graph, so there is nothing to wire and no toggle.
    if (cardBody_ == nullptr)
        return;
    envelopeCurveEditor =
        dynamic_cast<synth::ui::CurveEditorComponent*>(cardBody_->findView(synth::CardView::Envelope));
    if (envelopeCurveEditor == nullptr)
        return;

    wireEnvelopeGestureCallbacks();
    envelopeCurveEditor->onContextMenu = [this](const juce::MouseEvent&, synth::ui::CurveHitResult) {
        showEnvelopeMarkerMenu(); // the editor is owned by this card, so it never outlives it
    };
    envelopeCurveEditor->setZeroSegmentPx(0.0f); // a zero-knob stage gets its width from the model instead
    // `this` outlives envelopeCurveEditor (owned by cardBody_, a member unique_ptr destroyed as part of this
    // component's own teardown before the outer object finishes destructing).
    envelopeCurveEditor->onNodeChanged = [this](int) { writeEnvelopeParamsFromCurve(); };
    envelopeCurveEditor->onBendChanged = [this](int) { writeEnvelopeParamsFromCurve(); };

    // Same pattern as the scope/frequency-response toggles: opens and closes the view, NOT persisted --
    // every construction starts with the layout's own `open` (docs/modules/modules.md#adsr-envelope-module).
    envelopeGraphToggle = std::make_unique<synth::ui::CardIconToggle>(synth::ui::CardIconToggle::Glyph::envelope,
                                                                      synth::ui::actiontext::kShowEnvelope,
                                                                      synth::ui::actiontext::kShowEnvelopeTip);
    envelopeGraphToggle->setToggleState(cardBody_->isViewOpen(synth::CardView::Envelope), juce::dontSendNotification);
    envelopeGraphToggle->onClick = [this] {
        // The view fades and the card follows it; the body makes the neighbours room (CardBlockFade).
        cardBody_->setViewOpen(synth::CardView::Envelope, envelopeGraphToggle->getToggleState());
    };
    addAndMakeVisible(envelopeGraphToggle.get());
    modReadout_ =
        std::make_unique<synth::ui::ModReadoutCard>(*this, owner, nodeId, envelopeCurveEditor, /*hasToolbar*/ false);

    // Builds the curve's initial model (MS- or tempo-shaped) and time-label formatter, since the editor has
    // no model yet at this point.
    syncEnvelopeCurveFromParams();

    // createControls()'s own tail already ran updateLayout() once, before these children existed.
    updateLayout();
}

// The toggle stands above the graph's right corner, in the free end of the last jack row: it takes no height of its own
// and stays in place while the graph folds away. `bodyTop` is where the card's body, and so the graph, starts.
void ModuleComponent::placeEnvelopeGraphToggle(int bodyTop, int contentX, int contentW) {
    if (envelopeGraphToggle == nullptr)
        return;
    constexpr int kGapToGraph = 6;
    constexpr int kSize = synth::ui::CardIconToggle::kSize;
    envelopeGraphToggle->setBounds(
        juce::Rectangle<int>(contentX + contentW - kSize, bodyTop - kGapToGraph - kSize, kSize, kSize)
            .expanded(synth::ui::kCardChipRoom));
    if (modReadout_ != nullptr) // beside it, and like it in place while the graph folds away
        modReadout_->toolButton().setBounds(
            envelopeGraphToggle->getBounds().translated(-synth::ui::ModReadoutCard::kSide, 0));
}

void ModuleComponent::wireEnvelopeGestureCallbacks() {
    if (envelopeCurveEditor == nullptr)
        return;

    juce::Component::SafePointer<ModuleComponent> safeThis(this);
    auto gesture = std::make_shared<AppUndoManager::Gesture>(); // let go with the curve if its end never comes
    envelopeCurveEditor->onGestureStart = [safeThis, gesture] {
        if (safeThis == nullptr)
            return;
        safeThis->envelopeCurveGestureActive = true;
        if (safeThis->undoManager != nullptr && safeThis->module != nullptr)
            *gesture = safeThis->undoManager->beginGesture(safeThis->owner.getAudioEngine().getGraph());
    };
    // One undo entry per whole drag (mirrors wireEqGestureCallbacks), not per intermediate delta: the hands on the
    // parameters the drag moved open and close gestures inside this one.
    envelopeCurveEditor->onGestureEnd = [safeThis, gesture] {
        if (safeThis == nullptr)
            return;
        safeThis->envelopeHands_.clear();
        if (safeThis->undoManager != nullptr && safeThis->module != nullptr)
            safeThis->undoManager->endGesture(safeThis->owner.getAudioEngine().getGraph(), *gesture);
        gesture->reset();
        safeThis->envelopeCurveGestureActive = false;
        // Snap the graph to the quantised/clamped param values now that the gesture (and this
        // component's own suppression of the reverse sync) has ended.
        safeThis->syncEnvelopeCurveFromParams();
    };
}

void ModuleComponent::writeEnvelopeParamsFromCurve() {
    if (envelopeCurveEditor == nullptr || module == nullptr)
        return;

    const auto& model = envelopeCurveEditor->getModel();

    // Each parameter the drag moves is held from its first write to the end of the drag, like its knob would be: lanes
    // and snapshots leave a held parameter alone, so the curve stays under the pointer. The value it is moved from is
    // read before it is held.
    const auto write = [this](juce::RangedAudioParameter& param, float normalised) {
        const auto hold = [&] {
            return synth::ui::holdParameter(owner.getAudioEngine().getGraph(), nodeId, param.paramID);
        };
        std::shared_ptr<void> forThisWrite;
        if (!envelopeCurveGestureActive)
            forThisWrite = hold();
        else if (auto& hand = envelopeHands_[param.paramID]; hand == nullptr)
            hand = hold();
        param.setValueNotifyingHost(normalised);
    };

    // The graph shows the modulated values, so a drag writes only what it moved: the stored knob shifts by the
    // model's change since it was last drawn from the processor (the handle stays under the pointer while the
    // modulation keeps riding on top).
    auto writeShifted = [this, &write](const char* paramID, float modelValue, double shownValue) {
        auto* p = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(module, paramID));
        if (p == nullptr)
            return;
        const float knob = shownOf(*p);
        const float shifted = knob + (modelValue - (float)shownValue);
        if (std::abs(knob - shifted) <= 1.0e-5f)
            return;
        write(*p, p->convertTo0to1(shifted));
    };
    auto writeParam = [this, &write](const char* paramID, float newValue) {
        auto* p = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(module, paramID));
        if (p == nullptr)
            return;
        // Epsilon-gated: a drag that only moved one node/handle must not re-emit every other
        // unchanged value as a fresh host-automation write on every mouse-move.
        if (std::abs(shownOf(*p) - newValue) <= 1.0e-5f)
            return;
        write(*p, p->convertTo0to1(newValue));
    };

    auto* tempoSyncParam = dynamic_cast<juce::AudioParameterBool*>(findParameterByID(module, "tempoSync"));
    const bool bpmMode = tempoSyncParam != nullptr && shownOf(*tempoSyncParam) > 0.5f;

    if (bpmMode) {
        // An x-drag in BPM mode snaps to the nearest division rather than writing a raw
        // ms value the DSP would ignore anyway (resolveStageTimes only reads *Div while synced).
        double bpm = 120.0;
        if (auto* adsr = dynamic_cast<ADSRModule*>(module))
            bpm = adsr->getLastSeenBpm();
        auto writeDivParam = [this, bpm, &write](const char* paramID, double seconds) {
            auto* p = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(module, paramID));
            if (p == nullptr)
                return;
            const int newIndex = synth::nearestEnvelopeDivisionIndex(seconds, bpm, juce::roundToInt(shownOf(*p)));
            if (juce::roundToInt(shownOf(*p)) == newIndex)
                return;
            write(*p, p->getNormalisableRange().convertTo0to1((float)newIndex));
        };
        writeDivParam("attackDiv", model.segmentDuration(0));
        writeDivParam("holdDiv", model.segmentDuration(1));
        writeDivParam("decayDiv", model.segmentDuration(2));
        writeDivParam("releaseDiv", model.segmentDuration(3));
    } else {
        writeShifted("attack", (float)model.segmentDuration(0), envelopeShown[0]);
        writeShifted("hold", (float)model.segmentDuration(1), envelopeShown[1]);
        writeShifted("decay", (float)model.segmentDuration(2), envelopeShown[2]);
        writeShifted("release", (float)model.segmentDuration(3), envelopeShown[3]);
    }
    writeShifted("sustain", model.getNode(3).y, envelopeShown[4]);
    envelopeShown = {model.segmentDuration(0), model.segmentDuration(1), model.segmentDuration(2),
                     model.segmentDuration(3), (double)model.getNode(3).y};
    writeParam("attackCurve", model.getBend(0));
    writeParam("decayCurve", model.getBend(2));
    writeParam("releaseCurve", model.getBend(3));
}

bool ModuleComponent::syncEnvelopeCurveFromParams(bool followModulation, bool countsAsPoll) {
    // Message-thread only -- callers (parameterValueChanged, which can fire off the audio
    // thread) are responsible for marshalling, exactly like every other reverse-sync path in
    // ModuleComponentInteraction.cpp (applyPolyStateChange, applyDualIOLayoutChange, ...).
    if (envelopeCurveEditor == nullptr || module == nullptr || envelopeCurveGestureActive)
        return false;
    const auto stages = readEnvelopeStages(*module);
    const double knobAxis = knobFittedAxisSeconds(stages);
    auto model = buildEnvelopeCurveModel(*module, stages, knobAxis);
    const std::array<double, 5> shown = {model.segmentDuration(0), model.segmentDuration(1), model.segmentDuration(2),
                                         model.segmentDuration(3), (double)model.getNode(3).y};
    // The time axis fits the knobs and holds still while a cable moves a stage, so only the nodes slide. A modulated
    // envelope longer than that axis grows it once, past the furthest reach so far, and it stays grown until every
    // stage has rested on its knob for a moment (the cable gone or silent); then it fits the knobs again.
    // Only the 15 Hz poll counts toward letting the growth go: the display-rate frames run in between and would
    // end it within a few milliseconds.
    if (!followModulation || !stagesRestOnTheirKnobs(stages))
        envelopeRestPolls = 0;
    else if (countsAsPoll)
        ++envelopeRestPolls;
    const double heldGrowth = envelopeRestPolls >= kRestPollsToLetGo ? 0.0 : envelopeAxisSeconds;
    const double grown = grownAxisSeconds(knobAxis, heldGrowth, model.getMaxX());
    const double axis = juce::jmax(knobAxis, grown);
    const auto drawnAxis = envelopeCurveEditor->getVisibleRangeOverride();
    const bool axisMoved = !drawnAxis.has_value() || std::abs(axis - *drawnAxis) > 1.0e-9;
    envelopeAxisSeconds = grown;
    if (followModulation) {
        // The 15 Hz follow: redraw only when a modulated value actually moved, and glide the nodes there. A grown axis
        // redraws at once: the nodes' glide is measured on the axis they are drawn on.
        bool moved = axisMoved;
        for (size_t i = 0; i < shown.size(); ++i)
            moved = moved || std::abs(shown[i] - envelopeShown[i]) > 1.0e-4;
        if (!moved)
            return false;
        envelopeShown = shown;
        envelopeCurveEditor->setVisibleRangeOverride(axis);
        envelopeCurveEditor->setModel(std::move(model), !axisMoved);
        return true;
    }
    envelopeShown = shown;
    envelopeCurveEditor->setVisibleRangeOverride(axis);
    envelopeCurveEditor->setModel(std::move(model));

    auto* tempoSyncParam = dynamic_cast<juce::AudioParameterBool*>(findParameterByID(module, "tempoSync"));
    if (tempoSyncParam != nullptr && shownOf(*tempoSyncParam) > 0.5f) {
        double bpm = 120.0;
        if (auto* adsr = dynamic_cast<ADSRModule*>(module))
            bpm = adsr->getLastSeenBpm();
        envelopeCurveEditor->setTimeLabelFormatter([bpm](double seconds) { return envelopeBeatLabel(seconds, bpm); });
    } else {
        envelopeCurveEditor->setTimeLabelFormatter(nullptr); // back to the default "0"/"250ms"/"1s" labels
    }
    return true;
}

// --- The moving curve marker, LFO and envelope cards -----------------------------------------------------
// The card's gated tick notices the marker move and starts display-rate frames, which follow the position the module
// publishes once per block and draw it until it rests. docs/layout/animation.md.

using synth::ui::CurvePlayhead;
using synth::ui::PlayheadFollower;

namespace {

// EnvelopeStage -> the curve's (segment, progress-in-segment). Sustain parks exactly on node 3
// (segment 2's end), which IS the sustain node's own position, so it needs no special geometry --
// just a fixed progress of 1.0 rather than the generator's own free-running sustain progress.
std::optional<CurvePlayhead> envelopePlayheadFor(synth::EnvelopeStage stage, float progress) {
    using synth::EnvelopeStage;
    switch (stage) {
    case EnvelopeStage::Attack:
        return CurvePlayhead{0, progress};
    case EnvelopeStage::Hold:
        return CurvePlayhead{1, progress};
    case EnvelopeStage::Decay:
        return CurvePlayhead{2, progress};
    case EnvelopeStage::Sustain:
        return CurvePlayhead{2, 1.0f};
    case EnvelopeStage::Release:
        return CurvePlayhead{3, progress};
    case EnvelopeStage::Idle:
    default:
        return std::nullopt;
    }
}

} // namespace

synth::ui::CurveEditorComponent* ModuleComponent::markerEditor() const {
    return envelopeCurveEditor != nullptr ? envelopeCurveEditor : lfoCurveEditor.get();
}

// Draws the marker where the module is now. True while it moves (or has just moved), so the frames keep running.
bool ModuleComponent::stepCurveMarker() {
    auto* editor = markerEditor();
    if (editor == nullptr || module == nullptr)
        return false;
    auto* lfo = dynamic_cast<LFOModule*>(module);
    auto* adsr = dynamic_cast<ADSRModule*>(module);
    if ((lfo == nullptr && adsr == nullptr) || !editor->isVisible() || synth::ui::isScrolledOutOfView(*editor)) {
        if (markerFollower != nullptr)
            markerFollower->reset(); // off screen: land on the published position when it comes back
        return false;
    }
    if (markerFollower == nullptr)
        markerFollower = std::make_unique<PlayheadFollower>(lfo != nullptr ? PlayheadFollower::Wrap::cycle
                                                                           : PlayheadFollower::Wrap::clamp);
    const auto sample = lfo != nullptr ? lfo->getPlayheadForUI() : adsr->getPlayheadForUI();
    const float position = markerFollower->advance(sample, juce::Time::getMillisecondCounterHiRes());

    const auto before = editor->getPlayhead();
    editor->setPlayhead(lfo != nullptr ? std::optional(editor->getModel().playheadForX(position))
                                       : envelopePlayheadFor((synth::EnvelopeStage)sample.stage, position));
    return markerFollower->isMoving() || !(before == editor->getPlayhead());
}

// The 15 Hz tick's part: while the frames run they are the marker's only writer.
void ModuleComponent::pollCurveMarker(bool curveMoved) {
    if (markerPump != nullptr && markerPump->isRunning())
        return;
    if (!stepCurveMarker() && !curveMoved)
        return;
    if (markerPump == nullptr) {
        markerPump = std::make_unique<synth::ui::MotionFramePump>(*this);
        markerPump->onFrame = [this] {
            const bool curve = syncEnvelopeCurveFromParams(true, false); // false on an LFO card
            const bool marker = stepCurveMarker();
            return curve || marker;
        };
    }
    markerPump->start();
}

void ModuleComponent::updateEnvelopePlayhead() {
    if (envelopeCurveEditor == nullptr || !envelopeCurveEditor->isVisible() ||
        dynamic_cast<ADSRModule*>(module) == nullptr)
        return;
    pollCurveMarker(syncEnvelopeCurveFromParams(true));
}

juce::PropertiesFile* ModuleComponent::markerStyleSettings() const {
    return owner.drumKit.userSettings ? owner.drumKit.userSettings() : nullptr;
}

void ModuleComponent::showEnvelopeMarkerMenu() {
    juce::PopupMenu menu;
    menu.addSectionHeader("Marker");
    synth::ui::addCurveMarkerStyleItems(menu, markerStyleSettings());
    showContextMenuHook_(menu);
}

// Shift+F10 on a focused curve: the menu its right-click opens, beside the curve.
bool ModuleComponent::showCurveMenuFor(juce::Component& focused) {
    auto* editor = markerEditor();
    if (editor == nullptr || &focused != editor)
        return false;
    menuAnchor_ = editor->getScreenBounds();
    if (editor == envelopeCurveEditor)
        showEnvelopeMarkerMenu();
    else
        showLfoWaveContextMenu({});
    menuAnchor_.reset();
    return true;
}
