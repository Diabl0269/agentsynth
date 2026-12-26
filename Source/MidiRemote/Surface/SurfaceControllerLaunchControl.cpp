// SurfaceController's Launch Control XL 3 half: binding, the handshake's output, the engine's echo rule and the panel's
// way in. The device itself is LaunchControlUnit.
#include "SurfaceController.h"

#include "Mixer/MixerModel/MixerModel.h"

#include <algorithm>

namespace synth::midi {

namespace {
// Reading the strips walks the whole mixer, and a colour drag reports a change per frame.
constexpr double kStripRefreshMs = 200.0;
} // namespace

// Same survival rule as the Mackie Control units: a unit whose profile and port are unchanged keeps its mode, page and
// channels through every republish. Returns whether the owned-port table must be published again.
bool SurfaceController::bindLaunchControls(const std::vector<ControllerProfile>& profiles) {
    std::vector<std::unique_ptr<LaunchControlUnit>> next;
    bool tableChanged = false;
    for (const auto& profile : profiles) {
        if (!bindsHardware_ || !lcxl::isLaunchControl(profile))
            continue;
        auto it = std::find_if(launchControls_.begin(), launchControls_.end(), [&](const auto& unit) {
            return unit != nullptr && unit->profileId() == profile.id && unit->sourceKey() == profile.input.identifier;
        });
        if (it != launchControls_.end()) {
            next.push_back(std::move(*it));
            continue;
        }
        const SurfaceContext context{engine_, graph_, invoker_, undo_, strips_, hooks};
        next.push_back(std::make_unique<LaunchControlUnit>(context, profile.id, profile.input.identifier));
        tableChanged = true;
    }
    for (auto& gone : launchControls_)
        if (gone != nullptr) {
            gone->endGestures();
            tableChanged = true;
        }
    launchControls_ = std::move(next);
    if (tableChanged)
        echoedModes_.clear();
    setHandshakeOutputs(handshakeOutputs_);
    refreshEchoes();
    return tableChanged;
}

// The lights and the screen live on the port the handshake opened, never on an output the user picked for echoes.
void SurfaceController::setHandshakeOutputs(std::map<juce::String, ControllerProfile::Input> outputs) {
    handshakeOutputs_ = std::move(outputs);
    for (auto& unit : launchControls_) {
        const auto it = handshakeOutputs_.find(unit->profileId());
        unit->setOutput(feedbackSink_, it == handshakeOutputs_.end() ? std::nullopt : std::make_optional(it->second));
    }
}

// The engine echoes only knob positions to a device whose lights are ours, and leaves the focus bank's knobs to the
// automatic jobs while those run.
void SurfaceController::refreshEchoes() {
    std::vector<LaunchControlMode> modes;
    for (const auto& unit : launchControls_)
        modes.push_back(unit->jobs().mode);
    std::map<juce::String, RemoteEngine::SurfaceEcho> echoes;
    if (modes == echoedModes_ && !modes.empty())
        return;
    for (const auto& unit : launchControls_)
        echoes[unit->profileId()] = {lcxl::kPositionChannel, unit->jobs().mode != LaunchControlMode::custom};
    engine_.setSurfaceEchoes(std::move(echoes));
    echoedModes_ = std::move(modes);
}

void SurfaceController::refreshStaleStrips(double nowMs) {
    if (stripsStale_ && nowMs - stripsReadMs_ >= kStripRefreshMs)
        refreshLayout();
}

LaunchControlUnit* SurfaceController::findLaunchControl(const juce::String& profileId) const noexcept {
    for (const auto& unit : launchControls_)
        if (unit->profileId() == profileId)
            return unit.get();
    return nullptr;
}

const LaunchControlJobs* SurfaceController::jobsFor(const juce::String& profileId) const noexcept {
    const auto* unit = findLaunchControl(profileId);
    return unit != nullptr ? &unit->jobs() : nullptr;
}

void SurfaceController::selectMode(const juce::String& profileId, LaunchControlMode mode) {
    if (auto* unit = findLaunchControl(profileId))
        unit->selectMode(mode);
}

} // namespace synth::midi
