// LaunchControlUnit: what a move or a press does. What each control is for is LaunchControlUnitJobs.cpp.
#include "LaunchControlUnit.h"

#include "MidiRemote/RemoteEngine/RemoteEngineInternal.h" // the takeover maths
#include "MidiRemote/Surface/StripActions.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Modules/ChannelStripModule.h"
#include "Timeline/AutomationBinding.h"
#include "UI/Mixer/MixerFaderTaper.h"

#include <utility>

namespace synth::midi {

using Kind = LaunchControlJob::Kind;

namespace {

constexpr int kSendsPerPage = 2;

float faderFractionOf(const juce::RangedAudioParameter& gain) {
    return synth::ui::faderDbToFraction(gain.convertFrom0to1(gain.getValue()));
}

} // namespace

LaunchControlUnit::LaunchControlUnit(const SurfaceContext& context, juce::String profileId, juce::String sourceKey)
    : context_(context)
    , profileId_(std::move(profileId))
    , sourceKey_(std::move(sourceKey)) {}

// A handshake that has just opened finds the device in a state we know nothing about, so everything is sent again,
// starting with the mode the app is in. The output goes away before the handshake's closing bytes: a light sent after
// them would land on a device that is its own again.
void LaunchControlUnit::setOutput(RemoteFeedbackSink* sink, const std::optional<ControllerProfile::Input>& output) {
    if (sink == nullptr || !output) {
        renderer_.reset();
        return;
    }
    if (renderer_ != nullptr && renderer_->output().identifier == output->identifier &&
        renderer_->output().name == output->name)
        return;
    renderer_ = std::make_unique<LaunchControlRenderer>(*sink, *output);
    if (jobs_.mode == LaunchControlMode::custom)
        enterMode(LaunchControlMode::mixer);
    renderer_->start(jobs_.mode);
}

juce::AudioProcessorParameter* LaunchControlUnit::parameterOf(NodeID nodeId, const juce::String& paramId,
                                                              int paramIndexHint) const {
    auto* node = context_.graph.getNodeForId(nodeId);
    if (node == nullptr)
        return nullptr;
    return synth::resolveLaneParameter(node->getProcessor(), paramId, paramIndexHint).liveParameter();
}

void LaunchControlUnit::stripsChanged() {
    for (auto& gesture : gestures_)
        if (gesture.active && context_.graph.getNodeForId(gesture.node) == nullptr)
            gesture = Gesture{}; // its parameter went with the node, so there is nothing to end
    layoutStale_ = true;
    moduleStale_ = true; // a card may show other parameters now
    moveBank(0);
}

void LaunchControlUnit::drain(double nowMs) {
    nowMs_ = nowMs;
    surface_->drain([this](const SurfaceEvent& event) { handleEvent(event); });
    expireGestures();
    refreshJobs();
    if (renderer_ != nullptr)
        renderer_->render(jobs_, heldKnobs_);
}

void LaunchControlUnit::handleEvent(const SurfaceEvent& event) {
    refreshJobs(); // the event before this one may have moved the channels
    switch (event.kind) {
    case SurfaceEventKind::knob:
        handleKnob(event.index, event.value);
        break;
    case SurfaceEventKind::fader:
        handleFader(event.index, event.value);
        break;
    case SurfaceEventKind::button:
        if (event.index == lcxl::kShiftCc) {
            // Control mode's Page buttons do something else under Shift.
            layoutStale_ = layoutStale_ || (jobs_.mode == LaunchControlMode::control && shift_ != (event.value != 0));
            shift_ = event.value != 0;
        } else if (event.value != 0)
            handleButton(event.index);
        break;
    case SurfaceEventKind::mode:
        enterMode(LaunchControlSurface::modeFromDevice(event.value));
        break;
    case SurfaceEventKind::touch:
    case SurfaceEventKind::encoderDelta:
    case SurfaceEventKind::jog:
    case SurfaceEventKind::sysex:
        break; // this device sends none of them
    }
}

// The app has already told the device where the value stands, so a knob simply sets it: no takeover. The position is
// noted even on a dark knob, so it is sent back once the knob has a job again.
void LaunchControlUnit::handleKnob(int knob, int value7) {
    const auto& target = job(knob);
    if (target.own)
        return;
    if (renderer_ != nullptr)
        renderer_->knobIsAt(knob, value7);
    heldKnobs_.set(static_cast<std::size_t>(knob));
    knobMovedMs_[static_cast<std::size_t>(knob)] = nowMs_;
    if (!target.available)
        return;
    switch (target.kind) {
    case Kind::send:
    case Kind::pan:
    case Kind::setting: {
        const auto& bound = binding(knob);
        if (auto* param = parameterOf(bound.node, bound.paramId, bound.paramIndexHint))
            moveParameter(knob, *param, knobValueFrom(target.kind, value7));
        break;
    }
    default:
        turnTransportKnob(target.kind, value7);
        break;
    }
}

// The faders have no motors, so after a channel change (or a mouse move) a fader and its volume disagree. The takeover
// chosen in Preferences settles it, worked out along the fader's own travel rather than in decibels, so scaling feels
// even over the whole throw.
void LaunchControlUnit::handleFader(int fader, int value7) {
    const int index = lcxl::kFader + fader;
    auto& state = faders_[static_cast<std::size_t>(fader)];
    const float now = static_cast<float>(value7) / 127.0f;
    const auto before = std::exchange(state.hardware, now);
    if (job(index).own || !job(index).available)
        return;
    auto* gain = stripParameter(context_.graph, binding(index).node, "gain");
    if (gain == nullptr)
        return;
    const float current = faderFractionOf(*gain);

    float target = now;
    switch (context_.engine.getDefaultTakeover()) {
    case Takeover::jump:
        break;
    case Takeover::pickup:
        state.caught = state.caught || detail::pickupCaught(current, now) ||
                       (before && detail::pickupHasCrossed(*before, current, now));
        if (!state.caught)
            return;
        break;
    case Takeover::scale:
    case Takeover::useDefault:
        if (!before)
            return; // nothing to scale from until it has moved once
        target = detail::scaleTarget(current, *before, now);
        break;
    }
    moveParameter(index, *gain, gain->convertTo0to1(synth::ui::faderFractionToDb(target)));
}

void LaunchControlUnit::moveParameter(int index, juce::AudioProcessorParameter& param, float normalised) {
    auto& gesture = gestures_[static_cast<std::size_t>(index)];
    if (!gesture.active) {
        gesture = {binding(index).node, binding(index).paramId, binding(index).paramIndexHint, true, nowMs_};
        param.beginChangeGesture();
    }
    gesture.lastMoveMs = nowMs_;
    param.setValueNotifyingHost(normalised);
}

void LaunchControlUnit::handleButton(int cc) {
    MessageSpec spec;
    spec.channel = lcxl::kButtonChannel;
    spec.number = cc;
    const int index = lcxl::indexOf(spec);
    if (index < 0 || job(index).own || !job(index).available)
        return;
    const int bankStep = shift_ ? lcxl::kStrips : 1;
    switch (index) {
    case lcxl::kPlay:
    case lcxl::kRecord:
        if (context_.hooks.runAction)
            context_.hooks.runAction(index == lcxl::kPlay ? "transportTogglePlayStop" : "transportRecord");
        break;
    case lcxl::kPageUp:
    case lcxl::kPageDown:
        if (jobs_.mode == LaunchControlMode::control)
            moveModulePage(index == lcxl::kPageUp ? -1 : 1);
        else
            movePage(index == lcxl::kPageUp ? -1 : 1);
        break;
    case lcxl::kTrackLeft:
    case lcxl::kTrackRight:
        moveBank(index == lcxl::kTrackLeft ? -bankStep : bankStep);
        break;
    case lcxl::kSoloArm:
        topRowArms_ = !topRowArms_;
        layoutStale_ = true;
        break;
    case lcxl::kMuteSelect:
        bottomRowSelects_ = !bottomRowSelects_;
        layoutStale_ = true;
        break;
    default:
        pressStripButton(index);
        break;
    }
}

void LaunchControlUnit::pressStripButton(int index) {
    const auto target = binding(index); // a copy: the action may rebuild the strips
    switch (job(index).kind) {
    case Kind::solo:
        context_.invoker.invokeNodeCommand(target.node, NodeCommandKind::toggleSolo);
        break;
    case Kind::arm:
        if (context_.hooks.toggleTrackArm)
            context_.hooks.toggleTrackArm(target.track);
        break;
    case Kind::mute:
        toggleStripMute(context_.graph, context_.undo, target.node);
        break;
    case Kind::select:
        if (context_.hooks.selectNode)
            context_.hooks.selectNode(target.node);
        break;
    default:
        return;
    }
    flashState(index);
}

void LaunchControlUnit::flashState(int index) {
    refreshJobs();
    if (renderer_ != nullptr)
        renderer_->flash(job(index).label, job(index).setting, job(index).lit ? "On" : "Off");
}

void LaunchControlUnit::selectMode(LaunchControlMode mode) {
    if (mode == LaunchControlMode::custom)
        return;
    if (renderer_ != nullptr)
        renderer_->selectMode(mode); // even when unchanged: a device that missed it is put right
    surface_->setMode(mode);
    enterMode(mode);
}

// Coming back from a Custom mode, the device has shown its own lights and its knobs and faders have moved unheard.
void LaunchControlUnit::enterMode(LaunchControlMode mode) {
    if (mode == jobs_.mode)
        return;
    const bool wasCustom = jobs_.mode == LaunchControlMode::custom;
    endGestures();
    jobs_.mode = mode;
    layoutStale_ = true;
    if (!wasCustom)
        return;
    faders_.fill({});
    context_.engine.resendFeedback();
    if (renderer_ != nullptr)
        renderer_->forgetAll();
}

void LaunchControlUnit::movePage(int delta) {
    const int lastPage = juce::jmax(0, (mostSends() - 1) / kSendsPerPage);
    const int next = juce::jlimit(0, lastPage, page_ + delta);
    if (next == page_)
        return;
    endGestures();
    page_ = next;
    layoutStale_ = true;
}

// Clamped so the last eight channels fill the device. The strips are about to mean other channels, so open moves end.
void LaunchControlUnit::moveBank(int delta) {
    const int lastOffset = juce::jmax(0, static_cast<int>(context_.strips.size()) - lcxl::kStrips);
    const int next = juce::jlimit(0, lastOffset, bankOffset_ + delta);
    if (next == bankOffset_)
        return;
    endGestures();
    bankOffset_ = next;
    layoutStale_ = true;
}

void LaunchControlUnit::endGestures() {
    for (auto& gesture : gestures_)
        endGesture(gesture);
    heldKnobs_.reset();
    for (auto& fader : faders_)
        fader.caught = false;
}

void LaunchControlUnit::endGesture(Gesture& gesture) {
    if (gesture.active)
        if (auto* param = parameterOf(gesture.node, gesture.paramId, gesture.paramIndexHint))
            param->endChangeGesture();
    gesture = Gesture{};
}

// The device reports no touch, so a control that has stood still for a moment has been let go: one undo step a move.
void LaunchControlUnit::expireGestures() {
    for (std::size_t i = 0; i < gestures_.size(); ++i) {
        auto& gesture = gestures_[i];
        const double still = nowMs_ - gesture.lastMoveMs;
        if (!gesture.active || still <= kGestureIdleMs)
            continue;
        context_.engine.reportStillGesture(parameterOf(gesture.node, gesture.paramId, gesture.paramIndexHint), still);
        endGesture(gesture);
        if (i < lcxl::kFader)
            heldKnobs_.reset(i);
        else
            faders_[i - lcxl::kFader].caught = false;
    }
    // A knob with no gesture (a transport knob, a dark one) is let go the same way, so it is told its position again.
    for (std::size_t i = 0; i < knobMovedMs_.size(); ++i) {
        if (!heldKnobs_.test(i) || gestures_[i].active || nowMs_ - knobMovedMs_[i] <= kGestureIdleMs)
            continue;
        heldKnobs_.reset(i);
        if (jobs_.controls[i].kind == Kind::marker)
            markerStep_ = -1;
    }
}

int LaunchControlUnit::activeGestureCount() const noexcept {
    int count = 0;
    for (const auto& gesture : gestures_)
        count += gesture.active ? 1 : 0;
    return count;
}

} // namespace synth::midi
