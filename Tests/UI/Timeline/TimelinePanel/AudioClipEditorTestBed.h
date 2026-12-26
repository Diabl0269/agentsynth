#pragma once

// AudioClipEditorTestBed.h -- a timeline panel with one audio clip and one MIDI clip, shared by the audio clip editor's
// test files. Header-only; not registered in Tests/CMakeLists.txt.

#include "AppUndoManager.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "TimelinePanelTestEvents.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorComponent.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"

namespace audio_editor_tests {

inline juce::ModifierKeys leftButton() { return juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier); }

struct AudioEditorBed {
    synth::TimelineDoc doc;
    AppUndoManager undo;
    synth::ui::TimelinePanelComponent panel;
    synth::TrackId audioTrack, midiTrack;
    synth::ClipId audio, midi;

    AudioEditorBed() {
        panel.setTimelineDoc(&doc);
        panel.setUndoManager(&undo);
        panel.setSize(1200, 360);
        panel.getViewState().pixelsPerBeat = 40.0;
        panel.getViewState().firstVisibleBeat = 0.0;
        panel.getViewState().snap = synth::ui::TimelineViewState::Snap::Quarter;
        audioTrack = doc.addTrack(synth::TrackKind::Audio, "Audio");
        midiTrack = doc.addTrack(synth::TrackKind::Midi, "Keys");
        audio = doc.addClip(audioTrack, 0.0, 8.0, "Tone");
        doc.setClipAsset(audio, "Audio/tone.wav", 0.0);
        midi = doc.addClip(midiTrack, 0.0, 8.0, "Riff");
        panel.resized();
    }

    synth::ui::TimelineClipLaneArea& lane() { return panel.getClipLaneArea(); }
    synth::ui::AudioClipEditorComponent& editor() { return panel.getAudioClipEditor(); }
    const synth::Clip& stored() { return *doc.getClip(audio); }

    // A real double-click on the clip's body: press, release, then the second press JUCE reports as a double-click.
    void doubleClickClip(synth::ClipId id) {
        const auto at = lane().getClipRect(id).getCentre().toFloat().translated(0.0f, 6.0f);
        lane().mouseDown(makeTimelineMouseEvent(lane(), at, leftButton(), false, at));
        lane().mouseUp(makeClickEvent(lane(), at));
        lane().mouseDoubleClick(makeClickEvent(lane(), at));
    }

    juce::Point<float> handleCentre(synth::ui::ClipFadeGainHandles::Handle h) {
        const auto r = editor().getHandles().rectsForClipForTest(audio);
        const auto& rect = h == synth::ui::ClipFadeGainHandles::Handle::FadeIn    ? r.fadeIn
                           : h == synth::ui::ClipFadeGainHandles::Handle::FadeOut ? r.fadeOut
                                                                                  : r.gain;
        return rect.getCentre().toFloat();
    }
};

} // namespace audio_editor_tests
