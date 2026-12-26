#pragma once

// AudioClipEditorAudioBed.h -- renders a clip after an edit made in the audio clip editor and compares it with its
// source, shared by the editor's tool and selection tests. Header-only; not registered in Tests/CMakeLists.txt.

#include "../../../Timeline/AudioClipPlaybackRig.h"
#include "AudioClipEditorTestBed.h"
#include <algorithm>
#include <functional>
#include <vector>

namespace audio_editor_tests {

// Clicks the editor at `beat`, half way down the piece there.
inline void clickBeat(synth::ui::AudioClipEditorComponent& editor, double beat) {
    const auto y = (float)(editor.canvasTop() + (editor.getHeight() - editor.canvasTop()) / 2);
    const juce::Point<float> at((float)editor.beatToX(beat), y);
    editor.mouseDown(makeTimelineMouseEvent(editor, at, leftButton(), false, at));
    editor.mouseUp(makeClickEvent(editor, at));
}

using namespace audio_clip_rig;

// Renders a two-beat clip after `edit` has been done to it in the editor.
inline juce::AudioBuffer<float> renderAfter(const std::function<void(synth::ui::TimelinePanelComponent&)>& edit) {
    Fixture f;
    EXPECT_TRUE(f.build(/*clipStartBeat=*/0.0, /*clipLengthBeats=*/2.0));
    AppUndoManager undo;
    {
        synth::ui::TimelinePanelComponent panel;
        panel.setTimelineDoc(&f.doc);
        panel.setUndoManager(&undo);
        panel.setSize(1200, 360);
        panel.getViewState().snap = synth::ui::TimelineViewState::Snap::Quarter;
        panel.openAudioClipEditor(f.clipId);
        edit(panel);
    }
    f.publishAndPump();
    EXPECT_TRUE(f.driver->getTransport().play());
    return f.render(120);
}

struct BeatRange {
    double from, to;
};

// How many samples differ from the source playing over `ranges` alone (silence between them). An edge that cuts into
// the file plays the automatic 4 ms ramp; a seam inside a range plays through untouched.
inline int badSamples(const juce::AudioBuffer<float>& rendered, const std::vector<BeatRange>& ranges) {
    constexpr float kRampSamples = 192.0f;
    return countMismatches(
        rendered, 0,
        [&](int i) {
            for (const auto& range : ranges) {
                const int from = sampleAt(range.from), to = sampleAt(range.to);
                if (i < from || i >= to)
                    continue;
                const float rampIn = from > 0 ? std::min(1.0f, (float)(i - from) / kRampSamples) : 1.0f;
                return sourceSample(i, 0) * rampIn * std::min(1.0f, (float)(to - i) / kRampSamples);
            }
            return 0.0f;
        },
        1.0e-6f);
}
inline int badSamples(const juce::AudioBuffer<float>& rendered, double fromBeat, double toBeat) {
    return badSamples(rendered, {{fromBeat, toBeat}});
}

} // namespace audio_editor_tests
