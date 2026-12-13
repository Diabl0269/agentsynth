// MainComponentImportMidi.cpp — Import MIDI: File > Import MIDI... and a .mid dropped on the clip lanes. The file is
// read and checked whole before anything changes, then its tracks land as clips in one undo step.
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "MainComponentInternal.h"
#include "MainComponentMidiImport.h"
#include "Timeline/MidiClipFile.h"
#include "Timeline/TimelineValidator.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include <utility>
#include <vector>

namespace {

// Why `imported` cannot land at `startBeat`, or empty. The bounds of the other untrusted note path (TimelineOps).
juce::String refusalFor(const synth::MidiClipFile::ImportResult& imported, double startBeat) {
    if (!imported.ok)
        return imported.message;
    if (imported.tracks.empty())
        return "it has no notes";
    std::size_t notes = 0;
    for (const auto& track : imported.tracks) {
        notes += track.notes.size();
        if (!(startBeat + synth::MidiClipFile::clipLengthBeats(track) <= synth::kMaxPpqUntrusted))
            return "its notes end too far along the timeline";
    }
    if (notes > (std::size_t)synth::kMaxTotalNotesUntrusted)
        return "it has more than " + juce::String(synth::kMaxTotalNotesUntrusted) + " notes";
    return {};
}

} // namespace

void MainComponentMidiImport::prompt(MainComponent& mc) {
    juce::Component::SafePointer<MainComponent> safeThis(&mc);
    auto onFile = [safeThis](const juce::File& picked) {
        auto* self = safeThis.getComponent();
        if (self == nullptr || picked == juce::File{})
            return;
        // Where and onto what are read once the file is picked, as a paste reads them when it runs.
        const auto& transport = self->audioEngine.getTransport();
        const double playhead = transport.getPositionSnapshot().ppq;
        const double startBeat =
            self->timelinePanel.getViewState().snapBeat(playhead, synth::ui::beatsPerBarFor(&transport));
        const auto selected = self->timelinePanel.getSelectedTrackId();
        const auto* track = self->timelineDoc.getTrack(selected);
        std::optional<synth::TrackId> target;
        if (track != nullptr && track->kind == synth::TrackKind::Midi)
            target = selected;
        importFile(*self, picked, target, startBeat);
    };
    if (mc.midiExportSeams.importPrompt) {
        mc.midiExportSeams.importPrompt(onFile);
        return;
    }
    mc.fileChooser = std::make_unique<juce::FileChooser>(
        "Import MIDI", detail::resolveExportSubdirectory(mc.currentBundleDir_, detail::kExportsFolderName),
        "*.mid;*.midi");
    auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    mc.fileChooser->launchAsync(flags, [onFile](const juce::FileChooser& fc) { onFile(fc.getResult()); });
}

void MainComponentMidiImport::importFile(MainComponent& mc, const juce::File& file,
                                         std::optional<synth::TrackId> target, double startBeat) {
    auto& doc = mc.timelineDoc;
    startBeat = std::max(0.0, startBeat);
    if (target.has_value() && synth::ui::TrackFreezeUi::refuseEdit(&mc.timelinePanel.freezeUi(), doc, *target))
        return;

    auto imported = synth::MidiClipFile::importFromFile(file);
    const auto refuse = [&mc, &file](const juce::String& why) {
        mc.statusBar.showMessage("Could not import " + file.getFileName() + ": " + why);
    };
    if (const auto why = refusalFor(imported, startBeat); why.isNotEmpty())
        return refuse(why);

    const auto trackCount = imported.tracks.size();
    const auto newTracks = trackCount - (target.has_value() ? 1u : 0u);
    if (doc.getTracks().size() + newTracks > (std::size_t)synth::TimelineDoc::kMaxTracks)
        return refuse("the song has no room for " + juce::String((int)newTracks) + " more tracks");
    if (target.has_value()) {
        const auto* track = doc.getTrack(*target);
        if (track == nullptr || track->kind != synth::TrackKind::Midi)
            return refuse("that track takes no MIDI");
        if (track->clips.size() >= (std::size_t)synth::TimelineDoc::kMaxClipsPerTrack)
            return refuse("that track has no room for another clip");
    }

    std::vector<synth::ClipId> added;
    std::optional<synth::ClipId> onTarget;
    {
        const MainComponent::TrackGrowInScope growIn(mc);
        mc.undoManager.recordCombinedChange(mc.audioEngine.getGraph(), doc, [&] {
            for (std::size_t i = 0; i < trackCount; ++i) {
                auto& part = imported.tracks[i];
                if (part.name.isEmpty())
                    part.name = file.getFileNameWithoutExtension();
                const bool usesTarget = i == 0 && target.has_value();
                const auto track = usesTarget ? *target : buildMidiTrack(mc, (int)doc.getTracks().size(), part.name);
                const auto* before = doc.getTrack(track);
                if (before == nullptr)
                    continue;
                std::vector<std::int64_t> had;
                for (const auto& clip : before->clips)
                    had.push_back(clip.id.value);
                synth::MidiClipFile::ImportResult one;
                one.ok = true;
                one.tracks.push_back(std::move(part));
                if (!synth::MidiClipFile::importIntoTrack(doc, track, startBeat, one))
                    continue;
                for (const auto& clip : doc.getTrack(track)->clips)
                    if (std::find(had.begin(), had.end(), clip.id.value) == had.end()) {
                        added.push_back(clip.id);
                        if (usesTarget)
                            onTarget = clip.id;
                    }
            }
        });
    }
    mc.reconcileTimelineAfterGraphChange();
    if (added.empty())
        return refuse("no track could be added");

    // A clip on a track that was already there grows in; a new track's clip arrives with its row.
    auto& lanes = mc.timelinePanel.getClipLaneArea();
    lanes.showArrivedClips(added,
                           onTarget.has_value() ? std::vector<synth::ClipId>{*onTarget} : std::vector<synth::ClipId>{});
    mc.statusBar.showMessage("Imported " + file.getFileName() +
                             (added.size() > 1 ? " onto " + juce::String((int)added.size()) + " tracks" : ""));
}
