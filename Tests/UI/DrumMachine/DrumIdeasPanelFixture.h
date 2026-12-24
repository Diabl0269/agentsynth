#pragma once

// DrumIdeasPanelFixture.h -- a drum machine on an empty two-bar clip with its Ideas panel open, as the panel tests use
// it. The panel is handed over by the test hook instead of being launched as a popover.
#include "../PianoRoll/PianoRollTestHelpers.h"
#include "DrumDocFollower.h"
#include "UI/DrumMachine/DrumIdeasPanel.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Layout/FadeVisibility.h"
#include <algorithm>
#include <memory>
#include <vector>

namespace drum_test {

struct IdeasFixture {
    TimelineDoc doc;
    AppUndoManager undo;
    synth::ui::DrumMachineComponent grid;
    synth::TrackId track;
    ClipId clip;
    std::unique_ptr<synth::ui::DrumIdeasPanel> panel;
    std::vector<std::pair<int, int>> auditions;

    IdeasFixture() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        synth::ui::DrumIdeasPanel::forgetSideForTest();
        track = doc.addTrack(TrackKind::Midi, "Drums");
        clip = doc.addClip(track, 0.0, 8.0, "Beat 1");
        grid.setTimelineDoc(&doc);
        grid.setUndoManager(&undo);
        grid.setSize(1000, 360);
        grid.openClip(clip);
        synth::ui::test_hooks::drumIdeasPanelHookForTest() = [this](auto p) { panel = std::move(p); };
        open();
    }
    ~IdeasFixture() { synth::ui::test_hooks::drumIdeasPanelHookForTest() = nullptr; }

    void open() {
        grid.getIdeasButton().onClick();
        panel->setSeedForTest(100);
        panel->onAudition = [this](int pitch, int velocity) { auditions.emplace_back(pitch, velocity); };
    }
    /** What picking a segment of the side switch does. */
    void chooseSide(synth::ui::drumideas::Side side) {
        panel->getSideSwitch().setSelectedIndex(static_cast<int>(side), juce::sendNotificationSync);
    }

    const synth::Clip& c() { return *doc.getClip(clip); }
    size_t pitchCount(int pitch) {
        return (size_t)std::count_if(c().notes.begin(), c().notes.end(),
                                     [pitch](const auto& n) { return n.pitch == pitch; });
    }
};

} // namespace drum_test
