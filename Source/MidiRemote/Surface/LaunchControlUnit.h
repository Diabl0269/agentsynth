#pragma once

// One bound Launch Control XL 3 (docs/control/midi-remote-launch-control-xl3.md): its mode, page and channels, the job
// of every control, and what a move or a press does. SurfaceController owns it and drives it from its drain tick.

#include "MidiRemote/RemoteEngine/RemoteEngine.h"
#include "MidiRemote/Surface/LaunchControlJobs.h"
#include "MidiRemote/Surface/LaunchControlRenderer.h"
#include "Timeline/TimelineDoc/TimelineTypes.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

class AppUndoManager;

namespace synth {
struct MixerColumn;
}

namespace synth::midi {

/** What a surface asks the app for beyond the graph. Any of them may be unset. */
struct SurfaceHooks {
    std::function<void(juce::AudioProcessorGraph::NodeID)> selectNode;
    std::function<bool(juce::AudioProcessorGraph::NodeID)> isNodeSelected;
    std::function<void(TrackId)> toggleTrackArm;
    std::function<bool(TrackId)> isTrackArmed;
    std::function<void(const juce::String& actionId)> runAction;
    std::function<bool()> isPlaying;
    std::function<bool()> isRecording;
};

/** What SurfaceController lends its units; every reference outlives them. */
struct SurfaceContext {
    RemoteEngine& engine;
    juce::AudioProcessorGraph& graph;
    RemoteActionInvoker& invoker;
    AppUndoManager* const& undo;
    const std::vector<MixerColumn>& strips; // Strip and Bus columns in panel order
    const SurfaceHooks& hooks;
};

class LaunchControlUnit {
public:
    using NodeID = juce::AudioProcessorGraph::NodeID;

    LaunchControlUnit(const SurfaceContext& context, juce::String profileId, juce::String sourceKey);

    const juce::String& profileId() const noexcept { return profileId_; }
    const juce::String& sourceKey() const noexcept { return sourceKey_; }
    const std::shared_ptr<LaunchControlSurface>& surface() const noexcept { return surface_; }

    /** Where the open handshake went, or empty while none is open: nothing is sent then. */
    void setOutput(RemoteFeedbackSink* sink, const std::optional<ControllerProfile::Input>& output);
    /** The strips, their names, colours or tracks changed. */
    void stripsChanged();
    void drain(double nowMs);
    /** Ends every open gesture on a parameter that still exists. */
    void endGestures();

    /** The app's mode switch; the device follows. Custom modes can only be picked on the device. */
    void selectMode(LaunchControlMode mode);
    const LaunchControlJobs& jobs() const noexcept { return jobs_; }

    int bankOffset() const noexcept { return bankOffset_; }
    int activeGestureCount() const noexcept;

private:
    struct Gesture {
        NodeID node;
        juce::String paramId;
        bool active = false;
        double lastMoveMs = 0.0;
    };
    /** What a control's job acts on. */
    struct Binding {
        NodeID node;
        juce::String paramId;
        TrackId track{};
        int ownSlot = -1;
    };
    struct FaderState {
        std::optional<float> hardware; // where the fader stands, once it has said so
        bool caught = false;           // pick-up: it reached the channel's volume in this move
    };

    // Layout (LaunchControlUnitJobs.cpp)
    void refreshJobs();
    void rebuildLayout();
    void layOutStrip(int strip);
    void layOutSideButtons();
    void layOutRows();
    int ownSlotFor(int index, const RemoteMappingSnapshot& snapshot) const;
    void applyOwnAssignments(const RemoteMappingSnapshot* snapshot);
    void refreshLiveState(int index, const RemoteMappingSnapshot* snapshot);
    void refreshOwnState(LaunchControlJob& job, const RemoteMappingSnapshot::Slot& slot);
    LaunchControlJob& job(int index) { return jobs_.controls[static_cast<std::size_t>(index)]; }
    Binding& binding(int index) { return bindings_[static_cast<std::size_t>(index)]; }
    const MixerColumn* stripAt(int strip) const noexcept;
    int mostSends() const noexcept;

    // Events (LaunchControlUnit.cpp)
    void handleEvent(const SurfaceEvent& event);
    void handleKnob(int knob, int value7);
    void handleFader(int fader, int value7);
    void handleButton(int cc);
    void pressStripButton(int index);
    void flashState(int index);
    void moveParameter(int index, juce::RangedAudioParameter& param, float normalised);
    void enterMode(LaunchControlMode mode);
    void movePage(int delta);
    void moveBank(int delta);
    void endGesture(Gesture& gesture);
    void expireGestures();

    SurfaceContext context_;
    juce::String profileId_;
    juce::String sourceKey_;
    std::shared_ptr<LaunchControlSurface> surface_ = std::make_shared<LaunchControlSurface>();
    std::unique_ptr<LaunchControlRenderer> renderer_; // null without an open handshake

    LaunchControlJobs jobs_;
    std::array<Binding, lcxl::kControlCount> bindings_;
    std::array<Gesture, lcxl::kTopButton> gestures_;
    std::array<FaderState, lcxl::kStrips> faders_;
    LaunchControlRenderer::HeldKnobs heldKnobs_;

    double nowMs_ = 0.0;
    std::uint32_t snapshotGeneration_ = 0;
    bool layoutStale_ = true;
    bool shift_ = false;
    bool topRowArms_ = false;
    bool bottomRowSelects_ = false;
    int page_ = 0; // which pair of sends the first two knob rows hold
    int bankOffset_ = 0;
};

} // namespace synth::midi
