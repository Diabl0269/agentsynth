// Control mode (docs/control/midi-remote-launch-control-xl3.md#control-mode): the selected module's settings on knob
// rows 1 and 2, the timeline and the transport on row 3, and the Page buttons that move through both.
#include "LaunchControlUnit.h"

#include "MidiRemote/ContinuousTarget.h"
#include "Mixer/MixerModel/MixerModel.h"

#include <algorithm>
#include <cmath>

namespace synth::midi {

using Kind = LaunchControlJob::Kind;

namespace {

constexpr int kTransportKnob = lcxl::kKnob + 2 * lcxl::kStrips;
constexpr double kMinLoopBeats = 1.0;
constexpr int kLoopSwitchThreshold = 64;
constexpr double kBeatEpsilon = 1.0e-6;
constexpr double kRedescribeMs = 500.0;

const juce::Colour kTransportLight{0xffDDE3F0};
const juce::Colour kLoopLight{0xff46C66B};

// Values that move by themselves (the playhead) change the table only when the knob would move.
float toKnobSteps(double travel) {
    return static_cast<float>(std::round(juce::jlimit(0.0, 1.0, travel) * 127.0) / 127.0);
}

int markerAt(const std::vector<SurfaceMarker>& markers, double beat) {
    int index = 0;
    for (int i = 0; i < static_cast<int>(markers.size()); ++i)
        if (markers[static_cast<std::size_t>(i)].beat <= beat + kBeatEpsilon)
            index = i;
    return index;
}

double zoomTravel(const SurfaceScale& zoom) {
    return zoom.max > zoom.min && zoom.min > 0.0 ? std::log(zoom.value / zoom.min) / std::log(zoom.max / zoom.min)
                                                 : 0.0;
}

double linearTravel(const SurfaceScale& scale) {
    return scale.max > scale.min ? (scale.value - scale.min) / (scale.max - scale.min) : 0.0;
}

} // namespace

// Asked before every event as well as every tick: the event before may have moved the selection.
void LaunchControlUnit::pollControlState() {
    if (jobs_.mode != LaunchControlMode::control)
        return;
    const auto& hooks = context_.hooks;
    if (const bool has = hooks.markers && !hooks.markers().empty(); has != hasMarkers_) {
        hasMarkers_ = has;
        layoutStale_ = true;
    }
    const NodeID selected = hooks.selectedModule ? hooks.selectedModule() : NodeID();
    if (selected != moduleId_) {
        endSettingGestures();
        moduleId_ = selected;
        module_.reset();
        settingsPage_ = 0;
        moduleStale_ = true;
        layoutStale_ = true;
    }
    // A card can show other controls with no graph change (More, a mode switch): look again, but never mid-turn.
    bool turning = false;
    for (int knob = lcxl::kKnob; knob < lcxl::kKnob + kSettingsPerPage; ++knob)
        turning = turning || heldKnobs_.test(static_cast<std::size_t>(knob));
    if (!turning && nowMs_ - describedMs_ >= kRedescribeMs)
        moduleStale_ = true;
    if (!moduleStale_)
        return;
    describedMs_ = nowMs_;
    const bool exists = selected != NodeID() && context_.graph.getNodeForId(selected) != nullptr;
    std::optional<SurfaceModule> next;
    if (exists && hooks.describeModule)
        next = hooks.describeModule(selected);
    if (exists && !next)
        return; // its card is not built yet: ask again next tick
    moduleStale_ = false;
    if (next == module_)
        return;
    if (module_ && (!next || next->params != module_->params))
        endSettingGestures();
    module_ = std::move(next);
    settingsPage_ = juce::jmin(settingsPage_, lastSettingsPage());
    layoutStale_ = true;
}

int LaunchControlUnit::lastSettingsPage() const noexcept {
    const int total = module_ ? static_cast<int>(module_->params.size()) : 0;
    return juce::jmax(0, (total - 1) / kSettingsPerPage);
}

void LaunchControlUnit::layOutModuleSettings() {
    for (int knob = 0; knob < kSettingsPerPage; ++knob) {
        auto& target = job(lcxl::kKnob + knob);
        target.kind = Kind::setting;
        if (!module_) {
            target.valueText = "Select a module";
            continue;
        }
        const auto nth = static_cast<std::size_t>(settingsPage_ * kSettingsPerPage + knob);
        if (nth >= module_->params.size())
            continue;
        const auto& setting = module_->params[nth];
        auto* param = parameterOf(moduleId_, setting.paramId, setting.paramIndexHint);
        if (param == nullptr)
            continue;
        target.available = true;
        target.label = module_->title;
        target.setting = param->getName(lcxl::kScreenTextLength);
        target.colour = target.litColour = module_->colour;
        auto& bound = binding(lcxl::kKnob + knob);
        bound.node = moduleId_;
        bound.paramId = setting.paramId;
        bound.paramIndexHint = setting.paramIndexHint;
    }
}

void LaunchControlUnit::layOutTransport() {
    const auto& hooks = context_.hooks;
    double lo = 0.0, hi = 0.0;
    const bool playhead =
        hooks.positionText && context_.invoker.getContinuousWindow(ContinuousTargetKind::playhead, lo, hi);
    const bool loop = playhead && hooks.transportState && hooks.setLoop && hooks.arrangementLengthBeats;
    const auto assign = [&](int position, Kind kind, const juce::String& setting, bool available,
                            juce::Colour colour = kTransportLight) {
        auto& target = job(kTransportKnob + position);
        target.kind = kind;
        target.available = available;
        target.label = "Transport";
        target.setting = setting;
        target.colour = target.litColour = colour;
    };
    assign(0, Kind::playhead, "Playhead", playhead);
    assign(1, Kind::zoom, "Zoom", hooks.timelineZoom && hooks.zoomTimelineHorizontal);
    assign(2, Kind::trackHeight, "Track height", hooks.trackHeight && hooks.zoomTimelineVertical);
    assign(3, Kind::loopStart, "Loop start", loop);
    assign(4, Kind::loopEnd, "Loop end", loop);
    assign(5, Kind::loopOnOff, "Loop", loop, kLoopLight);
    assign(6, Kind::marker, "Marker", playhead && hasMarkers_);
    if (playhead && !hasMarkers_)
        job(kTransportKnob + 6).valueText = "No markers";
    assign(7, Kind::tempo, "Tempo", playhead); // a host owns both, or neither
}

void LaunchControlUnit::refreshTransportKnob(LaunchControlJob& target) {
    const auto& hooks = context_.hooks;
    auto& invoker = context_.invoker;
    double travel = 0.0;
    juce::String text;
    switch (target.kind) {
    case Kind::playhead: {
        double lo = 0.0, hi = 0.0;
        if (!invoker.getContinuousWindow(ContinuousTargetKind::playhead, lo, hi) || hi <= lo)
            return;
        const double beat = invoker.getContinuousValue(ContinuousTargetKind::playhead);
        travel = (beat - lo) / (hi - lo);
        text = hooks.positionText(beat);
        break;
    }
    case Kind::zoom: {
        const auto zoom = hooks.timelineZoom();
        travel = zoomTravel(zoom);
        text = juce::String(zoom.value, 1) + " px/beat";
        break;
    }
    case Kind::trackHeight: {
        const auto height = hooks.trackHeight();
        travel = linearTravel(height);
        text = juce::String(juce::roundToInt(height.value * 100.0)) + "%";
        break;
    }
    case Kind::loopStart:
    case Kind::loopEnd: {
        const auto doc = hooks.transportState();
        const double beat = target.kind == Kind::loopStart ? doc.loopStartBeat : doc.loopEndBeat;
        travel = beat / juce::jmax(kMinLoopBeats, hooks.arrangementLengthBeats());
        text = hooks.positionText(beat);
        break;
    }
    case Kind::loopOnOff: {
        target.lit = hooks.transportState().loopEnabled;
        travel = target.lit ? 1.0 : 0.0;
        text = target.lit ? "On" : "Off";
        break;
    }
    case Kind::marker: {
        const auto markers = hooks.markers();
        if (markers.empty())
            return;
        const int index = markerAt(markers, invoker.getContinuousValue(ContinuousTargetKind::playhead));
        const int last = static_cast<int>(markers.size()) - 1;
        travel = last > 0 ? static_cast<double>(index) / last : 0.0;
        const auto& marker = markers[static_cast<std::size_t>(index)];
        text = marker.text.isNotEmpty() ? marker.text : hooks.positionText(marker.beat);
        break;
    }
    case Kind::tempo: {
        const double bpm = invoker.getContinuousValue(ContinuousTargetKind::bpm);
        travel = (bpm - kRemoteBpmWindowMin) / (kRemoteBpmWindowMax - kRemoteBpmWindowMin);
        const bool whole = std::abs(bpm - std::round(bpm)) < 0.05;
        text = (whole ? juce::String(juce::roundToInt(bpm)) : juce::String(bpm, 1)) + " BPM";
        break;
    }
    default:
        return;
    }
    target.value = toKnobSteps(travel);
    target.valueText = text;
}

void LaunchControlUnit::turnTransportKnob(Kind kind, int value7) {
    const auto& hooks = context_.hooks;
    auto& invoker = context_.invoker;
    const double travel = juce::jlimit(0, 127, value7) / 127.0;
    switch (kind) {
    case Kind::playhead: {
        double lo = 0.0, hi = 0.0;
        if (invoker.getContinuousWindow(ContinuousTargetKind::playhead, lo, hi) && hi > lo)
            invoker.setContinuousValue(ContinuousTargetKind::playhead, lo + travel * (hi - lo));
        break;
    }
    case Kind::zoom: {
        const auto zoom = hooks.timelineZoom();
        if (zoom.value > 0.0 && zoom.min > 0.0)
            hooks.zoomTimelineHorizontal(zoom.min * std::pow(zoom.max / zoom.min, travel) / zoom.value);
        break;
    }
    case Kind::trackHeight: {
        const auto height = hooks.trackHeight();
        if (height.value > 0.0)
            hooks.zoomTimelineVertical((height.min + travel * (height.max - height.min)) / height.value);
        break;
    }
    case Kind::loopStart:
    case Kind::loopEnd:
        turnLoopEdge(kind, travel);
        break;
    case Kind::loopOnOff: {
        const auto doc = hooks.transportState();
        const bool on = value7 >= kLoopSwitchThreshold;
        if (on != doc.loopEnabled)
            hooks.setLoop(doc.loopStartBeat, doc.loopEndBeat, on);
        break;
    }
    case Kind::marker: {
        const auto markers = hooks.markers();
        if (markers.empty())
            return;
        const int step = juce::roundToInt(travel * static_cast<double>(markers.size() - 1));
        // Only on reaching another marker: more messages inside one step would pull a playing song back.
        if (step != markerStep_)
            invoker.setContinuousValue(ContinuousTargetKind::playhead, markers[static_cast<std::size_t>(step)].beat);
        markerStep_ = step;
        break;
    }
    case Kind::tempo: {
        const double bpm = kRemoteBpmWindowMin + travel * (kRemoteBpmWindowMax - kRemoteBpmWindowMin);
        if (std::abs(bpm - invoker.getContinuousValue(ContinuousTargetKind::bpm)) > kBeatEpsilon)
            invoker.setContinuousValue(ContinuousTargetKind::bpm, bpm);
        break;
    }
    default:
        break;
    }
}

// Whole beats, and only the edge being turned moves: the other may lie past the knob's reach and stays there.
void LaunchControlUnit::turnLoopEdge(Kind kind, double travel) {
    const auto doc = context_.hooks.transportState();
    const double beat = std::round(travel * context_.hooks.arrangementLengthBeats());
    double start = doc.loopStartBeat;
    double end = doc.loopEndBeat;
    if (kind == Kind::loopStart)
        start = juce::jlimit(0.0, juce::jmax(0.0, end - kMinLoopBeats), beat);
    else
        end = juce::jmax(beat, start + kMinLoopBeats);
    if (start != doc.loopStartBeat || end != doc.loopEndBeat)
        context_.hooks.setLoop(start, end, doc.loopEnabled);
}

void LaunchControlUnit::moveModulePage(int delta) {
    if (shift_) {
        const NodeID next = neighbourModule(delta);
        if (next != NodeID() && context_.hooks.selectNode) {
            context_.hooks.selectNode(next);
            if (context_.hooks.revealModule)
                context_.hooks.revealModule(next);
        }
        return;
    }
    const int next = juce::jlimit(0, lastSettingsPage(), settingsPage_ + delta);
    if (next == settingsPage_)
        return;
    endSettingGestures();
    settingsPage_ = next;
    layoutStale_ = true;
}

// The signal path is the mixer column's own: the track's source, its inserts, then the channel.
LaunchControlUnit::NodeID LaunchControlUnit::neighbourModule(int delta) const {
    if (moduleId_ == NodeID() || !context_.hooks.describeModule)
        return {};
    for (const auto& column : context_.strips) {
        std::vector<NodeID> chain;
        if (column.sourceNodeId != NodeID())
            chain.push_back(column.sourceNodeId);
        for (const auto& insert : column.inserts)
            if (insert.kind == MixerInsertEntry::Kind::Module)
                chain.push_back(insert.nodeId);
        chain.push_back(column.nodeId);
        const auto here = std::find(chain.begin(), chain.end(), moduleId_);
        if (here == chain.end())
            continue;
        for (auto i = (here - chain.begin()) + delta; i >= 0 && i < static_cast<std::ptrdiff_t>(chain.size());
             i += delta)
            if (context_.hooks.describeModule(chain[static_cast<std::size_t>(i)]))
                return chain[static_cast<std::size_t>(i)];
        return {};
    }
    return {};
}

void LaunchControlUnit::endSettingGestures() {
    for (int knob = lcxl::kKnob; knob < lcxl::kKnob + kSettingsPerPage; ++knob) {
        endGesture(gestures_[static_cast<std::size_t>(knob)]);
        heldKnobs_.reset(static_cast<std::size_t>(knob));
    }
}

} // namespace synth::midi
