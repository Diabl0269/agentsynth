#pragma once

// synth::TimelineOpsHost for MainComponent: the graph-side half of a timelineOps batch, kept in its
// own adapter rather than added to MainComponent's base list. See MainComponentTimelineOpsHost.cpp.

#include "Timeline/TimelineOps.h"
#include <memory>
#include <set>

class MainComponent;
namespace synth::gainstaging {
class ChannelStagingController;
}

class MainComponentTimelineOpsHost final : public synth::TimelineOpsHost {
public:
    /** `owner` must outlive this object (it is a MainComponent member). Message thread only. */
    explicit MainComponentTimelineOpsHost(MainComponent& owner) noexcept;
    ~MainComponentTimelineOpsHost() override;

    void noteAppliedGraph(const juce::var& graph) override;
    /** Runs any level balancing still measuring to completion (a caller with no message loop). */
    void finishGainStaging();
    /** Drops the balancing, before the engine and undo history it works on go. */
    void stopGainStaging();

    std::optional<synth::InstrumentTrackBuildResult>
    addInstrumentTrack(const juce::String& name, const juce::String& instrumentType, bool poly,
                       const std::vector<synth::InstrumentTrackInsert>& inserts, const juce::var& envelopeParams,
                       const juce::var& instrumentParams) override;
    std::optional<synth::InstrumentTrackBuildResult>
    addInstrumentTrackWithSound(const juce::String& name, const juce::String& instrumentType, bool poly,
                                const std::vector<synth::InstrumentTrackInsert>& inserts,
                                const juce::var& envelopeParams, const juce::var& instrumentParams,
                                const juce::String& sound) override;
    bool recordBatch(const std::function<void()>& mutation) override;
    synth::TimelineDoc* editableTimelineDoc() override;
    void placeNewModules(const std::vector<juce::AudioProcessorGraph::NodeID>& created) override;
    void assignLanesToOwners() override;
    bool canBuildCustomModules() const override { return true; }
    bool canDuplicateTracks() const override { return true; }
    bool duplicateTrackSound(synth::TrackId source, const juce::String& name) override;
    bool buildCustomModule(const juce::String& name, const std::vector<juce::String>& memberUuids,
                           const synth::MacroFace& face) override;
    bool applyQuickControls(const juce::String& macroId, const juce::String& name,
                            const std::vector<juce::String>& memberUuids, const synth::MacroFace& face) override;
    bool applyMacroHeader(const juce::String& macroId, const std::vector<juce::String>& memberUuids,
                          const synth::MacroFaceHeader& header) override;
    const synth::TempoMapData* tempoMap() const override;
    bool canSetTempo() const override { return true; }
    bool setTempo(double bpm) override;
    bool canSetSongKey() const override { return true; }
    bool setSongKey(const synth::MusicalScale& key) override;
    juce::var macroSnapshot() const override;
    bool restoreMacros(const juce::var& snapshot) override;
    bool restoreSongKey(const std::optional<synth::MusicalScale>& key) override;

private:
    void stageNewChannels(const std::set<juce::AudioProcessorGraph::NodeID>& before);

    MainComponent& owner_;
    std::set<juce::AudioProcessorGraph::NodeID> copiedStrips_; // the running batch's copied channels: level kept
    std::unique_ptr<synth::gainstaging::ChannelStagingController> staging_; // made by the first build with channels
    bool transportRecorded_ = false; // a setTempo or setSongKey in the running batch pushed an undo step
};
