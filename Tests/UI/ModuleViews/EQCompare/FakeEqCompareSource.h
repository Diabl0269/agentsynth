// A project for the EQ window's Compare with no graph and no document: channels by name, each with a tap a test plays
// tones into, and a hub that analyses only when it is ticked.
#pragma once

#include "../../../Engine/Listening/ListenSignals.h"
#include "AudioEngine/Listening/ListenHub.h"
#include "UI/ModuleViews/EQCompare/EQComparePopover.h"
#include "UI/ModuleViews/EQCompare/EqCompareSource.h"
#include <map>

namespace synth::test {

class FakeEqCompareSource : public synth::ui::EqCompareSource {
public:
    FakeEqCompareSource() { shown.editedName = "Guitar"; }

    TapFeed& add(const juce::String& name, juce::Colour colour = juce::Colours::orange) {
        shown.tracks.push_back({synth::CompareRow::Kind::Track, name, name, colour, {name}});
        return feeds[name];
    }
    void remove(const juce::String& name) {
        std::erase_if(shown.tracks, [&name](const auto& row) { return row.id == name; });
        feeds.erase(name);
    }
    /** Every tap plays a tone, one hub pass a step; a clash needs the edited one near the other's pitch. */
    void play(int passes, const std::map<juce::String, double>& hzOf, double editedHz = 1000.0) {
        for (int i = 0; i < passes; ++i) {
            edited.tone(editedHz, 0.3f, 1600);
            for (auto& [name, feed] : feeds)
                if (const auto at = hzOf.find(name); at != hzOf.end())
                    feed.tone(at->second, 0.3f, 1600);
            manualHub->tick(0.033);
        }
    }

    /** The song stops: every tap runs on, silent. */
    void silence(int passes) {
        for (int i = 0; i < passes; ++i) {
            edited.silence(1600);
            for (auto& [name, feed] : feeds)
                feed.silence(1600);
            manualHub->tick(0.033);
        }
    }

    synth::CompareChannels channelsFor(const juce::String&) override {
        ++asked;
        return shown;
    }
    Taps tapsFor(const juce::String& eq, const std::vector<juce::String>& strips) override {
        Taps taps;
        taps.edited = {eq, edited.tap};
        for (const auto& strip : strips)
            if (const auto at = feeds.find(strip); at != feeds.end())
                taps.compared.push_back({strip, at->second.tap});
        return taps;
    }
    std::shared_ptr<synth::ListenTap> outputTapFor(const juce::String&) override { return output.tap; }
    bool isPlugin() const override { return plugin; }
    std::shared_ptr<synth::ListenHub> hub() const override { return manualHub; }

    std::shared_ptr<synth::ListenHub> manualHub = std::make_shared<synth::ListenHub>(synth::ListenHub::Drive::Manual);
    synth::CompareChannels shown;
    TapFeed edited;
    TapFeed output; // the EQ's own, before the fader
    std::map<juce::String, TapFeed> feeds;
    bool plugin = false;
    int asked = 0;
};

/** The Compare list on a project of its own: a folder, a bus and enough tracks to show each kind of row. */
inline std::unique_ptr<synth::ui::EQComparePopover> makeComparePopover() {
    struct Project {
        FakeEqCompareSource source;
    };
    struct Owned : public synth::ui::EQComparePopover {
        explicit Owned(std::unique_ptr<Project> made)
            : EQComparePopover(std::make_shared<synth::ui::EQCompareModel>(made->source, "eq"))
            , project(std::move(made)) {}
        std::unique_ptr<Project> project;
    };
    auto project = std::make_unique<Project>();
    auto& source = project->source;
    for (const auto* name : {"Kick", "Snare", "Vocal", "Bass"})
        source.add(name);
    source.shown.playingTogether = {"Kick", "Vocal"};
    source.shown.groups = {
        {synth::CompareRow::Kind::Folder, "folder:1", "Drums", juce::Colours::orange, {"Kick", "Snare"}},
        {synth::CompareRow::Kind::Bus, "bus", "Reverb", juce::Colours::teal, {"Vocal", "Bass"}}};
    return std::make_unique<Owned>(std::move(project));
}

} // namespace synth::test
