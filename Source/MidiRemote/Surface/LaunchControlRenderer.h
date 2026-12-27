#pragma once

// Sends a Launch Control XL 3 the difference between what it shows and the job table: lights, knob positions and the
// text on its screen (docs/control/midi-remote-launch-control-xl3.md#lights-and-screen).

#include "MidiRemote/RemoteEngine/RemoteFeedbackSink.h"
#include "MidiRemote/Surface/LaunchControlJobs.h"

#include <array>
#include <bitset>

namespace synth::midi {

class LaunchControlRenderer {
public:
    using HeldKnobs = std::bitset<lcxl::kFader>;

    /** `sink` must outlive the renderer. */
    LaunchControlRenderer(RemoteFeedbackSink& sink, ControllerProfile::Input output)
        : sink_(sink)
        , output_(std::move(output)) {}

    const ControllerProfile::Input& output() const noexcept { return output_; }

    void selectMode(LaunchControlMode mode);
    /** Once per handshake, before the first render. */
    void start(LaunchControlMode mode);
    /** Sends what changed. A knob in `held` is being turned, so its position waits; Custom mode sends nothing. */
    void render(const LaunchControlJobs& jobs, const HeldKnobs& held);
    /** The user turned this knob here, so the device already stands there. */
    void knobIsAt(int knob, int value7) { positions_[static_cast<std::size_t>(knob)] = value7; }
    /** Brings up the temporary display (a button press has no display of its own). */
    void flash(const juce::String& title, const juce::String& name, const juce::String& value);
    /** The device may show something else now: resend this control, or everything. */
    void forget(int index);
    void forgetAll();

private:
    struct Texts {
        std::array<juce::String, lcxl::kScreenFields> sent;
        bool known = false;
    };

    void send(const juce::MidiMessage& message) { sink_.sendFeedback(output_, message); }
    void sendTexts(int target, Texts& texts, const std::array<juce::String, lcxl::kScreenFields>& now, int fieldCount);

    RemoteFeedbackSink& sink_;
    ControllerProfile::Input output_;
    bool displaysConfigured_ = false;
    std::array<int, lcxl::kControlCount> lights_ = filled<lcxl::kControlCount>();
    std::array<int, lcxl::kFader> positions_ = filled<lcxl::kFader>();
    std::array<Texts, lcxl::kTopButton> texts_;
    Texts stationary_;

    template <std::size_t N>
    static std::array<int, N> filled() {
        std::array<int, N> a;
        a.fill(-1);
        return a;
    }
};

/** Pan's centre is a real position (64), the rest is the plain 0..1. */
int knobPositionOf(const LaunchControlJob& job) noexcept;
float knobValueFrom(LaunchControlJob::Kind kind, int value7) noexcept;

} // namespace synth::midi
