#pragma once

// synth::TimelineOpsHost for MainComponent: the graph-side half of a timelineOps batch, kept in its
// own adapter rather than added to MainComponent's base list. See MainComponentTimelineOpsHost.cpp.

#include "Timeline/TimelineOps.h"
#include <set>

class MainComponent;

class MainComponentTimelineOpsHost final : public synth::TimelineOpsHost {
public:
    /** `owner` must outlive this object (it is a MainComponent member). Message thread only. */
    explicit MainComponentTimelineOpsHost(MainComponent& owner) noexcept
        : owner_(owner) {}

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
    bool transportRecorded_ = false; // a setTempo or setSongKey in the running batch pushed an undo step
};
