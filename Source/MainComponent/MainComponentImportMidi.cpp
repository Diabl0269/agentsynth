// MainComponentImportMidi.cpp — Import MIDI: File > Import MIDI... and a .mid dropped on the clip lanes. The file is
// read and checked whole before anything changes, then its tracks land as clips in one undo step.
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "MainComponentInternal.h"
#include "MainComponentMidiImport.h"
#include "MainComponentRenderToAudio.h"
#include "Timeline/MidiClipFile.h"
#include "Timeline/TimelineValidator.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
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
        const double playhead = transport.getDisplaySnapshot().ppq;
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
        MainComponentRenderToAudio::refuse(mc, "Could not import " + file.getFileName() + ": " + why);
    };
    if (const auto why = refusalFor(imported, startBeat); why.isNotEmpty())
        return refuse(why);

    // Every part's landing track is settled and checked before anything changes: part N takes the Nth MIDI track from
    // `target` downwards, and a part with none left there gets a new one.
    auto& lanes = mc.timelinePanel.getClipLaneArea();
    const auto rows = target.has_value() ? lanes.midiLandingTracks(*target) : std::vector<synth::TrackId>{};
    if (target.has_value() && rows.empty())
        return refuse("that track takes no MIDI");
    std::vector<std::optional<synth::TrackId>> landing;
    std::size_t newTracks = 0;
    for (const auto& part : imported.tracks) {
        if ((std::size_t)part.part >= rows.size()) {
            landing.push_back(std::nullopt);
            ++newTracks;
            continue;
        }
        const auto id = rows[(std::size_t)part.part];
        if (synth::ui::TrackFreezeUi::refuseEdit(&mc.timelinePanel.freezeUi(), doc, id))
            return;
        const auto* track = doc.getTrack(id);
        if (track == nullptr || track->kind != synth::TrackKind::Midi)
            return refuse("that track takes no MIDI");
        if (track->clips.size() >= (std::size_t)synth::TimelineDoc::kMaxClipsPerTrack)
            return refuse(track->name + " has no room for another clip");
        landing.push_back(id);
    }
    if (doc.getTracks().size() + newTracks > (std::size_t)synth::TimelineDoc::kMaxTracks)
        return refuse("the song has no room for " + juce::String((int)newTracks) + " more tracks");

    std::vector<synth::ClipId> added;
    std::vector<synth::ClipId> onExisting;
    {
        const MainComponent::TrackGrowInScope growIn(mc);
        mc.undoManager.recordCombinedChange(mc.audioEngine.getGraph(), doc, [&] {
            for (std::size_t i = 0; i < imported.tracks.size(); ++i) {
                auto& part = imported.tracks[i];
                if (part.name.isEmpty())
                    part.name = file.getFileNameWithoutExtension();
                const auto track =
                    landing[i] ? *landing[i] : buildMidiTrack(mc, (int)doc.getTracks().size(), part.name);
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
                        if (landing[i])
                            onExisting.push_back(clip.id);
                    }
            }
        });
    }
    mc.reconcileTimelineAfterGraphChange();
    if (added.empty())
        return refuse("no track could be added");

    // A clip on a track that was already there grows in; a new track's clip arrives with its row.
    lanes.showArrivedClips(added, onExisting);
    mc.statusBar.showMessage("Imported " + file.getFileName() +
                             (added.size() > 1 ? " onto " + juce::String((int)added.size()) + " tracks" : ""));
}
