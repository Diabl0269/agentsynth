// MainComponentConvertToMelody.cpp -- "Convert to MIDI" (docs/timeline/clips.md#convert-to-midi). The audio range
// is read and analysed on a background thread with its own reader; the result comes back to the message thread, which
// re-checks the clip and adds the track, clip and notes in one undo step.
#include "MainComponentConvertToMelody.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "Timeline/Melody/PitchTracker.h"
#include "Timeline/Melody/TakeFixes.h"
#include "Transport/TransportNudge.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/PointerState.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneFixes.h"
#include <algorithm>
#include <juce_audio_formats/juce_audio_formats.h>

namespace {

constexpr double kFallbackBpm = 120.0;
constexpr double kMaxAnalysedSeconds = 600.0;
constexpr double kDefaultGridBeats = 0.25;
constexpr const char* kDefaultInstrument = "Oscillator"; // what Add track > Instrument > Oscillator builds

// Everything the background thread needs, copied out of the document so it never touches it.
struct Job {
    juce::File file;
    double startSeconds = 0.0;
    double lengthSeconds = 0.0;
    synth::melody::MelodyOptions options;
    synth::ClipId clip;
    bool songHasKey = false;
};

// The range as mono floats (channels averaged); empty when the file cannot be read. Reads in chunks so a long file
// never needs a second full-size buffer.
std::vector<float> readMono(const Job& job, double& sampleRate) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(job.file));
    if (reader == nullptr || reader->numChannels == 0 || reader->sampleRate <= 0.0)
        return {};
    sampleRate = reader->sampleRate;
    const auto first = (juce::int64)(job.startSeconds * sampleRate);
    const auto wanted = (juce::int64)(std::min(job.lengthSeconds, kMaxAnalysedSeconds) * sampleRate);
    const auto available = std::min(wanted, reader->lengthInSamples - first);
    if (available <= 0)
        return {};

    std::vector<float> mono;
    mono.reserve((size_t)available);
    constexpr int kChunk = 65536;
    const int channels = (int)reader->numChannels;
    juce::AudioBuffer<float> chunk(channels, kChunk);
    for (juce::int64 done = 0; done < available; done += kChunk) {
        const int frames = (int)std::min<juce::int64>(kChunk, available - done);
        if (!reader->read(&chunk, 0, frames, first + done, true, true))
            return {};
        for (int i = 0; i < frames; ++i) {
            float sum = 0.0f;
            for (int c = 0; c < channels; ++c)
                sum += chunk.getSample(c, i);
            mono.push_back(sum / (float)channels);
        }
    }
    return mono;
}

// The user is in the middle of something the clip editor must not cover: a held button, a menu or dialog, typing,
// another clip's editor, or a view without the timeline.
bool userMovedOn(const synth::ui::TimelinePanelComponent& panel) {
    if (synth::ui::isAnyMouseButtonDown() || juce::Component::getNumCurrentlyModalComponents() > 0 ||
        panel.clipEditorOpen())
        return true;
    if (dynamic_cast<juce::TextInputTarget*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr)
        return true;
    for (const juce::Component* c = &panel; c->getParentComponent() != nullptr; c = c->getParentComponent())
        if (!c->isVisible())
            return true;
    return false;
}

} // namespace

void MainComponentConvertToMelody::openWithLights(MainComponent& mc, synth::ClipId melody, bool snapped) {
    auto& panel = mc.timelinePanel;
    const auto* clip = mc.timelineDoc.getClip(melody);
    if (clip == nullptr)
        return; // undone while its track eased in
    auto& fixes = panel.getClipLaneArea().clipFixes();
    fixes.setWaiting(melody, snapped);
    if (userMovedOn(panel)) {
        const auto text = clip->name + " is ready. Double-click to fix it.";
        if (!fixes.sayAt(melody, text))
            mc.statusBar.showMessage(text);
        return;
    }
    panel.openClipEditor(melody); // takes the wait: its lights come on with it
}

void MainComponentConvertToMelody::present(MainComponent& mc, synth::ClipId melody, bool snapped) {
    const double easeInMs = mc.timelinePanel.trackInsertMotionMs();
    if (easeInMs <= 0.0) {
        openWithLights(mc, melody, snapped);
        return;
    }
    juce::Timer::callAfterDelay((int)easeInMs,
                                [safe = juce::Component::SafePointer<MainComponent>(&mc), melody, snapped] {
                                    if (safe != nullptr)
                                        openWithLights(*safe, melody, snapped);
                                });
}

void MainComponentConvertToMelody::request(MainComponent& mc, synth::ClipId id, bool snapToKey) {
    const auto* clip = mc.timelineDoc.getClip(id);
    if (clip == nullptr || clip->assetRef.isEmpty())
        return;
    Job job;
    job.file = mc.audioEngine.getAudioClipStreamer().resolveAssetRef(clip->assetRef);
    if (!job.file.existsAsFile()) {
        mc.statusBar.showMessage("The clip's audio file is missing");
        return;
    }
    const auto snapshot = mc.audioEngine.getTransport().getPositionSnapshot();
    const auto& tempo = mc.audioEngine.getTransport().getTempoMap();
    const double bpm = tempo.hasTempoChanges() ? tempo.averageBpm(clip->startBeat, clip->startBeat + clip->lengthBeats)
                       : snapshot.bpm > 0.0    ? snapshot.bpm
                                               : kFallbackBpm;
    const double secondsPerBeat = synth::clipSecondsPerBeat(*clip, 60.0 / bpm);
    const auto songKey = mc.audioEngine.getTransport().getDocumentState().songKey;

    job.startSeconds = clip->sourceStartSeconds;
    job.lengthSeconds = clip->lengthBeats * secondsPerBeat;
    job.clip = id;
    job.songHasKey = songKey.has_value();
    job.options.mode = snapToKey ? synth::melody::MelodyMode::SnapToKey : synth::melody::MelodyMode::AsSung;
    job.options.key = songKey;
    job.options.secondsPerBeat = secondsPerBeat;
    job.options.lengthBeats = std::min(clip->lengthBeats, kMaxAnalysedSeconds / secondsPerBeat);
    job.options.transposeSemitones = clip->pitchSemitones; // the notes match what the clip plays
    if (clip->sourceBpm <= 0.0 && tempo.hasTempoChanges()) {
        // The audio plays in real time, so a second of it covers more or fewer beats as the tempo changes. The map is
        // copied: the notes are found on another thread.
        const double first = clip->startBeat, firstSeconds = tempo.secondsFromBeat(first);
        job.options.beatAtSeconds = [map = tempo, first, firstSeconds](double seconds) {
            return map.beatFromSeconds(firstSeconds + seconds) - first;
        };
        job.options.lengthBeats =
            std::min(clip->lengthBeats, job.options.beatAtSeconds(std::min(job.lengthSeconds, kMaxAnalysedSeconds)));
    }
    const double grid = mc.timelinePanel.getViewState().divisionBeatsRaw(synth::beatsPerBarOf(snapshot));
    // The timeline snap is for placing clips (a quarter by default); notes never go coarser than a 1/16 step, or
    // quick hummed notes would merge.
    job.options.gridBeats = grid > 0.0 ? std::min(grid, kDefaultGridBeats) : kDefaultGridBeats;

    mc.statusBar.showMessage("Finding the melody in " + clip->name + "...");
    juce::Component::SafePointer<MainComponent> safeThis(&mc);
    juce::Thread::launch([safeThis, job] {
        double sampleRate = 0.0;
        const auto mono = readMono(job, sampleRate);
        std::vector<synth::melody::CutNote> cuts;
        if (!mono.empty())
            cuts = synth::melody::cutNotes(synth::melody::trackPitch(mono.data(), (int)mono.size(), sampleRate));
        if (cuts.size() > (size_t)synth::TimelineDoc::kMaxNotesPerClip)
            cuts.resize((size_t)synth::TimelineDoc::kMaxNotesPerClip);
        const auto take =
            std::make_shared<const synth::melody::HumTake>(synth::melody::makeHumTake(std::move(cuts), job.options));
        const auto notes = synth::melody::takeMelody(*take);
        const std::optional<synth::MusicalScale> clipKey = job.songHasKey ? std::nullopt : take->settings.key;
        const bool snapped = job.options.mode == synth::melody::MelodyMode::SnapToKey;
        juce::MessageManager::callAsync([safeThis, id = job.clip, notes, clipKey, take, snapped] {
            if (auto* self = safeThis.getComponent())
                if (const auto melody = MainComponentConvertToMelody::apply(*self, id, notes, clipKey, take);
                    melody.isValid())
                    MainComponentConvertToMelody::present(*self, melody, snapped);
        });
    });
}

// The track is the plain "Add track > Instrument > Oscillator" build (its channel chain, macro and Master wiring),
// minus the user's default-track-preset lookup: a preset could be any chain, and the melody's sound should not depend
// on it. The clip lies exactly over the audio clip, so the melody plays where the take was.
synth::ClipId MainComponentConvertToMelody::apply(MainComponent& mc, synth::ClipId audioClip,
                                                  const std::vector<synth::melody::MelodyNote>& notes,
                                                  const std::optional<synth::MusicalScale>& clipKey,
                                                  std::shared_ptr<const synth::melody::HumTake> take) {
    const auto* source = mc.timelineDoc.getClip(audioClip);
    if (source == nullptr)
        return {};
    if (notes.empty()) {
        const juce::String text = "No melody found in this clip. Try a cleaner take with one voice.";
        // The tip needs the clip in view; the status bar always answers its own "Finding the melody".
        mc.timelinePanel.getClipLaneArea().clipFixes().sayAt(audioClip, text);
        mc.statusBar.showMessage(text);
        return {};
    }
    const juce::String name = source->name + " melody";
    const double startBeat = source->startBeat;
    const double lengthBeats = source->lengthBeats;

    const MainComponent::TrackGrowInScope growIn(mc);
    auto staged =
        std::make_shared<std::unique_ptr<juce::AudioProcessor>>(synth::AIStateMapper::createModule(kDefaultInstrument));
    if (*staged == nullptr) {
        mc.statusBar.showMessage("Could not add a track");
        return {};
    }
    synth::ClipId newClip;
    const bool pushed = mc.undoManager.recordGraphTimelineAndMacroChange(
        mc.audioEngine.getGraph(), mc.timelineDoc, mc.graphEditor.getMacros(), [&] {
            if (!mc.buildInstrumentTrackBody(staged, name, /*poly=*/false, {}, {}))
                return;
            const auto track = mc.timelineDoc.getTracks().back().id;
            newClip = mc.timelineDoc.addClip(track, startBeat, lengthBeats, name);
            if (!newClip.isValid())
                return;
            int added = 0;
            for (const auto& note : notes) {
                if (added >= synth::TimelineDoc::kMaxNotesPerClip)
                    break;
                synth::MidiNote midi;
                midi.startBeat = note.startBeat;
                midi.lengthBeats = note.lengthBeats;
                midi.pitch = note.pitch;
                midi.velocity = std::clamp(note.velocity, 1, 127);
                midi.channel = 1;
                if (mc.timelineDoc.addNote(newClip, midi).isValid())
                    ++added;
            }
            if (clipKey.has_value())
                mc.timelineDoc.setClipScale(newClip, clipKey, false);
            if (take != nullptr)
                mc.timelineDoc.setClipHumTake(newClip, take);
        });
    mc.audioEngine.updateModuleNames();
    mc.reconcileTimelineAfterGraphChange();
    if (!pushed || !newClip.isValid()) {
        mc.statusBar.showMessage("Could not add a track");
        return {};
    }
    if (!synth::ui::isAnyMouseButtonDown()) // a held drag moves the selection it started with
        mc.timelinePanel.getClipSelection().setSelection({newClip});
    mc.timelinePanel.getClipLaneArea().repaint();
    mc.statusBar.showMessage("Added " + name);
    return newClip;
}
