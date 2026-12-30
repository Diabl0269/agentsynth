// TrackHeaderFitHost.h -- a track header host whose track has every optional bottom-row control, shared by the header
// layout tests. Each control can be switched off.
#pragma once

#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackChannelLinkSurface.h"

namespace trackheaderfit {

using synth::ui::TrackPolyState;

struct LinkSurface : synth::ui::TrackChannelLinkSurface {
    ChannelInfo getChannelInfo(synth::TrackId) const override {
        ChannelInfo info;
        info.hasChannel = true;
        info.channelName = "Channel 1";
        return info;
    }
    float getChannelMeterPeak(synth::TrackId) const override { return 0.0f; }
    bool renameLinkedTrackAndChannel(synth::TrackId, const juce::String&) override { return false; }
    std::unique_ptr<synth::ui::ColourPickerPopup> buildOwnedMacroColourPicker(synth::TrackId,
                                                                              juce::PropertiesFile*) override {
        return nullptr;
    }
    bool toggleLinkedChannelMuted(synth::TrackId) override { return false; }
    bool toggleLinkedChannelSoloed(synth::TrackId) override { return false; }
    void revealChannelForTrack(synth::TrackId) override {}
};

// A host that shows every optional bottom-row control a track can have.
struct EverythingHost : synth::ui::TrackHeaderHost {
    LinkSurface link;
    bool withVoice = true;
    bool withChannel = true;
    bool withDrum = true;
    std::vector<BindingOption> getAvailableTrackInNodes(synth::TrackId) override { return {}; }
    juce::String getNodeDisplayName(const juce::String&) override { return "Track In"; }
    void bindTrackTo(synth::TrackId, const juce::String&) override {}
    void createAndBindTrackInNode(synth::TrackId) override {}
    void selectNodeInGraph(const juce::String&) override {}
    void deleteTrack(synth::TrackId) override {}
    void performTrackEdit(const std::function<void()>& mutation) override {
        if (mutation)
            mutation();
    }
    void addMidiTrack() override {}
    void addAudioTrack() override {}
    void addInstrumentTrack(const juce::String&, bool) override {}
    std::vector<PluginLaneOption> getAvailablePluginLaneOptions() const override { return {}; }
    synth::LaneId addPluginAutomationLane(const PluginLaneOption&) override { return {}; }
    TrackPolyState getTrackPolyState(synth::TrackId) override {
        return withVoice ? TrackPolyState::poly : TrackPolyState::none;
    }
    bool drumKitRows(synth::TrackId, synth::ui::KitRows*) const override { return withDrum; }
    synth::ui::TrackChannelLinkSurface* getChannelLinkSurface() override { return withChannel ? &link : nullptr; }
};

} // namespace trackheaderfit
