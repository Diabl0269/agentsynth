#pragma once

// For the piano roll's panels that let a change be heard before it is made: a stand-in for their window, and one for
// the engine that publishes the timeline and runs the clip's loop. Header-only.

#include "AudioEngine/TimelineAudition.h"
#include "PianoRollTestHelpers.h"
#include "Timeline/TimelineSnapshot.h"
#include "UI/PianoRoll/Groove/GroovePanel.h"
#include <limits>

// The launcher seam of PopupHost.h (UI/Layout), declared here so this file does not widen that header's reach.
namespace synth::ui::test_hooks {
using PopoverLauncher = std::function<juce::CallOutBox*(std::unique_ptr<juce::Component>, juce::Rectangle<int>)>;
PopoverLauncher& popoverLauncherForTest();
} // namespace synth::ui::test_hooks

// Takes the place of the popover window: keeps the content a launch opened.
struct KeepPopover {
    KeepPopover() {
        synth::ui::test_hooks::popoverLauncherForTest() = [this](std::unique_ptr<juce::Component> c,
                                                                 juce::Rectangle<int> a) {
            area = a;
            content = std::move(c);
            return nullptr;
        };
    }
    ~KeepPopover() { synth::ui::test_hooks::popoverLauncherForTest() = nullptr; }
    juce::Rectangle<int> area;
    std::unique_ptr<juce::Component> content;
};

// What the engine would play: the snapshot published last, made as AudioEngine::publishTimeline makes it.
struct PublishedTimeline {
    PublishedTimeline(PianoRollComponent& roll, const synth::TimelineDoc& played)
        : doc(played) {
        roll.onTryEdit = [this](const auto& edit) {
            trying = edit;
            ++tries;
            publish();
        };
        roll.onStartClipPreview = [this](double, double) {
            ++loopStarts;
            return looping = true;
        };
        roll.onStopClipPreview = [this] { looping = false; };
        roll.clipPreviewBeat = [this] { return looping ? 0.0 : std::numeric_limits<double>::quiet_NaN(); };
        publish();
    }
    void publish() {
        const auto build = [](const synth::TimelineDoc& d) { return synth::TimelineSnapshot::buildFrom(d); };
        snapshot = synth::snapshotWithAudition(build(doc), doc, trying, build);
    }
    /** The published note starts before `end`, in beats of the song. */
    std::vector<double> starts(double end = 1.0e9) const {
        std::vector<double> out;
        for (const auto& note : snapshot->notes)
            if (note.startBeat < end)
                out.push_back(note.startBeat);
        return out;
    }

    const synth::TimelineDoc& doc;
    std::weak_ptr<const synth::TimelineEdit> trying;
    std::unique_ptr<synth::TimelineSnapshot> snapshot;
    int tries = 0, loopStarts = 0;
    bool looping = false;
};
