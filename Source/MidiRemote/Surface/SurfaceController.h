#pragma once

// The message-thread half of the protocol surfaces
// (docs/control/midi-remote-mcu-hui.md#3-surfacecontroller-message-thread-half): binds each Mackie Control profile to
// its port through RemoteSinkRouter, drains the surfaces from RemoteEngine's own 60 Hz tick, maps strips onto mixer
// columns 8 at a time and drives the renderers. A Launch Control XL 3 is a LaunchControlUnit beside them
// (docs/control/midi-remote-launch-control-xl3.md), with channels of its own.

#include "MidiRemote/RemoteEngine/RemoteEngine.h"
#include "MidiRemote/Surface/LaunchControlUnit.h"
#include "MidiRemote/Surface/McuSurface.h"
#include "MidiRemote/Surface/RemoteSinkRouter.h"
#include "MidiRemote/Surface/StripActions.h"
#include "MidiRemote/Surface/SurfaceRenderer.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <vector>

class AppUndoManager;
class AudioEngine;

namespace synth::midi {

class SurfaceController {
public:
    using NodeID = juce::AudioProcessorGraph::NodeID;
    /** The mixer's columns in panel order (buildMixerSnapshot); called on refreshLayout only. */
    using ColumnsProvider = std::function<std::vector<MixerColumn>()>;

    /** Every reference must outlive the controller. `bindsHardware` false (the plugin build) binds nothing. */
    SurfaceController(RemoteEngine& engine, RemoteSinkRouter& router, juce::AudioProcessorGraph& graph,
                      RemoteActionInvoker& invoker, bool bindsHardware);
    ~SurfaceController();

    // ---- Message thread: wiring ----------------------------------------------------------------
    void setColumnsProvider(ColumnsProvider provider) { columnsProvider_ = std::move(provider); }
    /** Nullable; without a sink nothing is sent back. Call before setProfiles. */
    void setFeedbackSink(RemoteFeedbackSink* sink) noexcept { feedbackSink_ = sink; }
    /** Nullable; brackets a Mute press as one undo step. */
    void setUndoManager(AppUndoManager* undo) noexcept { undo_ = undo; }
    /** Set before setProfiles; selectNode is fired for a SELECT press with that strip's node. */
    SurfaceHooks hooks;
    /** Milliseconds, monotonic; defaults to juce::Time::getMillisecondCounterHiRes. */
    void setClock(std::function<double()> clock) { clock_ = std::move(clock); }

    /** Binds every Mackie Control and Launch Control XL 3 profile with a real input; unbinds the rest. */
    void setProfiles(const std::vector<ControllerProfile>& profiles);
    /** From the reconcile funnel after any graph change; never per tick. */
    void refreshLayout();
    /** A track's name, colour or arm may have changed: the strips are re-read within a few ticks. */
    void stripsMayHaveChanged() noexcept { stripsStale_ = true; }
    /** Where each profile's open device handshake went; empty before the closing bytes are sent. */
    void setHandshakeOutputs(std::map<juce::String, ControllerProfile::Input> outputs);
    /** Unbinds everything and ends open gestures; call before the graph or the feedback sink goes. */
    void detachAll();

    /** The drain tick (RemoteEngine calls it while a surface is bound); tests call it directly. */
    void drain();

    // ---- Message thread: the Controllers panel ---------------------------------------------------
    /** Null for a profile that is not a bound Launch Control XL 3. Valid until the next setProfiles. */
    const LaunchControlJobs* jobsFor(const juce::String& profileId) const noexcept;
    void selectMode(const juce::String& profileId, LaunchControlMode mode);

    // ---- Diagnostics (tests) -------------------------------------------------------------------
    int boundUnitCount() const noexcept { return static_cast<int>(units_.size() + launchControls_.size()); }
    LaunchControlUnit* launchControlForTest(const juce::String& profileId) noexcept {
        return findLaunchControl(profileId);
    }
    int bankOffset() const noexcept { return bankOffset_; }
    /** The node strip `strip` (0-7) of the current bank drives; invalid for an empty slot. */
    NodeID nodeForStrip(int strip) const noexcept;
    int activeGestureCount() const noexcept;

private:
    struct Gesture {
        NodeID node;
        bool active = false;
        bool touched = false;
        double lastMoveMs = 0.0;
    };
    struct Unit {
        juce::String profileId;
        juce::String sourceKey;
        bool hasOutput = false;
        ControllerProfile::Input output;
        std::shared_ptr<McuSurface> surface;
        std::unique_ptr<SurfaceRenderer> renderer; // null without an output or a feedback sink
        std::array<Gesture, mcu::kStripsPerUnit> gestures{};
    };

    void publishOwnedSources();
    bool bindMackieUnits(const std::vector<ControllerProfile>& profiles);
    bool bindLaunchControls(const std::vector<ControllerProfile>& profiles);
    LaunchControlUnit* findLaunchControl(const juce::String& profileId) const noexcept;
    void refreshEchoes();
    void refreshStaleStrips(double now);
    void handleEvent(Unit& unit, const SurfaceEvent& event);
    void handleFader(Unit& unit, int strip, int value);
    void handleTouch(Unit& unit, int strip, bool touched);
    void handleButton(Unit& unit, int note);
    void moveBank(int delta);
    void endGesture(Gesture& gesture);
    void expireIdleGestures(Unit& unit, double now);
    SurfaceFrame buildFrame() const;
    juce::RangedAudioParameter* stripParameter(NodeID node, const char* paramId) const {
        return midi::stripParameter(graph_, node, paramId);
    }
    double now() const { return clock_ ? clock_() : juce::Time::getMillisecondCounterHiRes(); }

    RemoteEngine& engine_;
    RemoteSinkRouter& router_;
    juce::AudioProcessorGraph& graph_;
    RemoteActionInvoker& invoker_;
    const bool bindsHardware_;
    RemoteFeedbackSink* feedbackSink_ = nullptr;
    AppUndoManager* undo_ = nullptr;
    ColumnsProvider columnsProvider_;
    std::function<double()> clock_;

    std::vector<std::unique_ptr<Unit>> units_;
    std::vector<MixerColumn> strips_; // Strip + Bus columns in panel order
    int bankOffset_ = 0;              // reset each launch, never persisted
    bool stripsStale_ = false;
    double stripsReadMs_ = 0.0;
    std::vector<std::unique_ptr<LaunchControlUnit>> launchControls_;
    std::vector<LaunchControlMode> echoedModes_; // the modes the engine's echo rule was last set for
    std::map<juce::String, ControllerProfile::Input> handshakeOutputs_;
    NodeID selectedNode_;
};

/** What MainComponent owns: the router AudioEngine is given as its sink, and the controller over it.
 *  `engine` and `audio` must outlive it; clear AudioEngine's sink before it is destroyed. */
struct ControlSurfaces {
    ControlSurfaces(RemoteEngine& engine, AudioEngine& audio, RemoteActionInvoker& invoker);

    RemoteSinkRouter router;
    SurfaceController controller; // declared after the router it publishes to
};

} // namespace synth::midi
