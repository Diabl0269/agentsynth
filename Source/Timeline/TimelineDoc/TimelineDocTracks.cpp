// Concern: tracks.
#include "Timeline/TrackFolderNesting.h"
#include "TimelineDoc.h"
#include <algorithm>
#include <cmath>

namespace synth {

// --------------------------------------------------------------------- tracks --

TrackId TimelineDoc::addTrack(TrackKind kind, const juce::String& name) {
    if (static_cast<int>(tracks.size()) >= kMaxTracks)
        return {};
    switch (kind) {
    case TrackKind::Midi:
    case TrackKind::Audio:
    case TrackKind::Automation:
        break;
    case TrackKind::Folder: // a folder is made only by groupTracks
    default:
        return {};
    }

    return applyMutation([&] {
        Track track;
        track.id = TrackId{nextTrackId++};
        track.kind = kind;
        track.name = name;
        const TrackId id = track.id;
        tracks.push_back(std::move(track));
        tracks = automationTracksLast(std::move(tracks));
        return id;
    });
}

// The Automation track holds lanes no single track owns and is drawn as the closing "Unassigned
// automation" section, so every path that changes track order (add, move, load) keeps it last.
std::vector<Track> TimelineDoc::automationTracksLast(std::vector<Track> list) {
    std::stable_partition(list.begin(), list.end(), [](const Track& t) { return t.kind != TrackKind::Automation; });
    return list;
}

// The Automation track only exists to hold lanes no single track owns. Callers that take a lane off
// it (a move, a delete) run this inside the same undo step, so undo brings the track back with it.
bool TimelineDoc::removeEmptyAutomationTracks() {
    const auto isEmptyAutomation = [](const Track& t) {
        return t.kind == TrackKind::Automation && t.lanes.empty() && t.clips.empty();
    };
    if (std::none_of(tracks.begin(), tracks.end(), isEmptyAutomation))
        return false;
    return applyMutation([&] {
        for (const auto& t : tracks)
            if (isEmptyAutomation(t))
                forgetTrackInVariations(t.id);
        tracks.erase(std::remove_if(tracks.begin(), tracks.end(), isEmptyAutomation), tracks.end());
        return true;
    });
}

bool TimelineDoc::removeTrack(TrackId id) {
    auto* track = findTrack(id);
    if (track == nullptr)
        return false;

    return applyMutation([&] {
        forgetTrackInVariations(id);
        handMembersToParent(id); // a removed folder row leaves its members where they are, one level up
        tracks.erase(tracks.begin() + (track - tracks.data()));
        settleFolderMembership();
        return true;
    });
}

// Inserts a copy of `source` directly below it with fresh ids on the track, its clips, their notes and its lanes:
// same kind, clips, notes, lane points and recorded takes (their audio files stay shared), a colour of `colourArgb`,
// never soloed or armed.
// `uuidRemap` (original node uuid -> its copy's uuid) rebinds the copy's track binding and lanes; a lane whose
// node is not in the map is left off, because a (node, param) pair carries one lane doc-wide. Invalid TrackId
// when `source` is missing, is the Automation track or a Folder row, or the doc is at kMaxTracks.
TrackId TimelineDoc::duplicateTrack(TrackId source, const juce::String& name, juce::uint32 colourArgb,
                                    const std::map<juce::String, juce::String>& uuidRemap) {
    const auto* original = findTrack(source);
    if (original == nullptr || original->kind == TrackKind::Automation || original->kind == TrackKind::Folder ||
        static_cast<int>(tracks.size()) >= kMaxTracks)
        return {};

    return applyMutation([&] {
        const auto remap = [&uuidRemap](const juce::String& uuid) {
            const auto it = uuidRemap.find(uuid);
            return it != uuidRemap.end() ? it->second : juce::String();
        };

        // Copied field by field, not by struct assignment: every id must be new.
        Track copy;
        copy.id = TrackId{nextTrackId++};
        copy.kind = original->kind;
        copy.name = name;
        copy.colourArgb = colourArgb;
        copy.muted = original->muted;
        copy.heightScale = original->heightScale;
        copy.midiInputId = original->midiInputId;
        copy.midiInputName = original->midiInputName;
        copy.midiInputChannel = original->midiInputChannel;
        copy.audioInput = original->audioInput;
        copy.monitorMode = original->monitorMode;
        copy.voiceSnapToKey = original->voiceSnapToKey;
        copy.folder = original->folder; // lands right below the source, so it stays inside the same folder block
        // Take-set ids are per track, so the copy keeps them. Its comp clips below sit at the same positions on the
        // same assets, which is all isCompClipOf asks.
        copy.takeSets = original->takeSets;
        // Deliberately not copied: soloed and armed (a copy starts off), collapsed (Folder rows only), freeze (the
        // rendered file belongs to the source's strip; the copy plays live) and orphaned (runtime, set by
        // reconcileBindings).
        copy.bindingUuid = remap(original->bindingUuid);
        // Linked clips on the copy stay linked to each other, in fresh groups, never to the originals.
        std::map<std::int64_t, std::int64_t> groupRemap;
        for (const auto& clip : original->clips) {
            Clip dup = clip;
            dup.id = ClipId{nextClipId++};
            if (dup.linkGroup != 0) {
                const auto [it, added] = groupRemap.try_emplace(dup.linkGroup, 0);
                if (added)
                    it->second = nextClipId++;
                dup.linkGroup = it->second;
            }
            for (auto& note : dup.notes)
                note.id = NoteId{nextNoteId++};
            copy.clips.push_back(std::move(dup));
        }
        for (const auto& lane : original->lanes) {
            const auto uuid = remap(lane.nodeUuid);
            if (uuid.isEmpty())
                continue;
            AutomationLane dup = lane;
            dup.id = LaneId{nextLaneId++};
            dup.nodeUuid = uuid;
            dup.orphaned = false;
            copy.lanes.push_back(std::move(dup));
        }

        const TrackId id = copy.id;
        const auto at = tracks.begin() + (original - tracks.data()) + 1;
        tracks.insert(at, std::move(copy));
        return id;
    });
}

bool TimelineDoc::moveTrack(TrackId id, int newIndex) {
    auto* track = findTrack(id);
    if (track == nullptr)
        return false;

    if (track->kind == TrackKind::Automation)
        return true; // pinned after every other track: never moves, and nothing moves below it
    // A folder row moves with everything it holds, as one block. Taking the block out and putting it back AT the index
    // (not adjusted for what was taken out) is deliberate: the index is where the track ends up, in both directions.
    const auto rows = trackRowsOf(tracks);
    const auto block = movedBlock(rows, {id});
    std::vector<TrackId> order;
    for (const auto& row : rows) // an Automation track is no slot: it stays last
        if (row.kind != TrackKind::Automation && std::find(block.begin(), block.end(), row.id) == block.end())
            order.push_back(row.id);
    const int at = juce::jlimit(0, static_cast<int>(order.size()), newIndex);
    if (at == static_cast<int>(track - tracks.data()))
        return true; // already there: no revision bump, no notification
    order.insert(order.begin() + at, block.begin(), block.end());
    return setTrackOrder(order, {id}); // where it lands decides its folder, not where it came from
}

bool TimelineDoc::setTrackName(TrackId id, const juce::String& name) {
    auto* track = findTrack(id);
    if (track == nullptr)
        return false;
    if (track->name == name)
        return true; // already there: no revision bump, no notification
    return applyMutation([&] {
        track->name = name;
        return true;
    });
}

bool TimelineDoc::setTrackColour(TrackId id, juce::uint32 colourArgb) {
    auto* track = findTrack(id);
    if (track == nullptr)
        return false;
    if (track->colourArgb == colourArgb)
        return true;
    return applyMutation([&] {
        track->colourArgb = colourArgb;
        return true;
    });
}

bool TimelineDoc::setTrackHeightScale(TrackId id, double scale) {
    auto* track = findTrack(id);
    if (track == nullptr || !std::isfinite(scale))
        return false;
    const double clamped = std::clamp(scale, Track::kMinHeightScale, Track::kMaxHeightScale);
    if (track->heightScale == clamped)
        return true;
    return applyMutation([&] {
        track->heightScale = clamped;
        return true;
    });
}

bool TimelineDoc::resetTrackHeightScales() {
    const bool anyDiffers =
        std::any_of(tracks.begin(), tracks.end(), [](const Track& t) { return t.heightScale != 1.0; });
    if (!anyDiffers)
        return false;
    return applyMutation([&] {
        for (auto& track : tracks)
            track.heightScale = 1.0;
        return true;
    });
}

bool TimelineDoc::setTrackMuted(TrackId id, bool muted) {
    auto* track = findTrack(id);
    if (track == nullptr)
        return false;
    if (track->muted == muted)
        return true;
    return applyMutation([&] {
        track->muted = muted;
        return true;
    });
}

bool TimelineDoc::setTrackSoloed(TrackId id, bool soloed) {
    auto* track = findTrack(id);
    if (track == nullptr)
        return false;
    if (track->soloed == soloed)
        return true;
    return applyMutation([&] {
        track->soloed = soloed;
        return true;
    });
}

bool TimelineDoc::setTrackArmed(TrackId id, bool armed) {
    auto* track = findTrack(id);
    if (track == nullptr)
        return false;
    if (track->armed == armed)
        return true;
    return applyMutation([&] {
        track->armed = armed;
        return true;
    });
}

// The input is a recording setting of the track, so it is refused on a track that cannot record MIDI rather than
// stored where nothing would read it. With no device the display name is meaningless and is dropped.
bool TimelineDoc::setTrackMidiInput(TrackId id, const juce::String& deviceId, const juce::String& deviceName,
                                    int channel) {
    auto* track = findTrack(id);
    if (track == nullptr || track->kind != TrackKind::Midi || channel < 0 || channel > Track::kMaxMidiInputChannel)
        return false;
    const juce::String name = deviceId.isEmpty() ? juce::String() : deviceName;
    if (track->midiInputId == deviceId && track->midiInputName == name && track->midiInputChannel == channel)
        return true;
    return applyMutation([&] {
        track->midiInputId = deviceId;
        track->midiInputName = name;
        track->midiInputChannel = channel;
        return true;
    });
}

// Same rule as the MIDI input: a recording setting is refused on a track that cannot record audio. Only a Device
// choice carries channels and a device name and only a Track choice its source, so the others are stored in one
// canonical form and compare equal. A Track choice must name another, existing track that is not an Automation one
// (nothing sounds there); it is checked here only, so a source deleted later stays named and reads as removed.
bool TimelineDoc::setTrackAudioInput(TrackId id, const AudioInputChoice& choice) {
    auto* track = findTrack(id);
    if (track == nullptr || !choice.isValid())
        return false;
    // A MIDI track takes only a device input (its voice) or none: a mix or another track is not a voice.
    const bool voiceChoice =
        choice.kind == AudioInputChoice::Kind::Device || choice.kind == AudioInputChoice::Kind::None;
    if (track->kind != TrackKind::Audio && !(track->kind == TrackKind::Midi && voiceChoice))
        return false;
    if (choice.kind == AudioInputChoice::Kind::Track) {
        const auto* source = findTrack(choice.sourceTrack);
        if (source == nullptr || source == track || source->kind == TrackKind::Automation)
            return false;
    }
    AudioInputChoice stored = choice;
    if (stored.kind == AudioInputChoice::Kind::Track) {
        stored = AudioInputChoice{stored.kind};
        stored.sourceTrack = choice.sourceTrack;
    } else if (stored.kind != AudioInputChoice::Kind::Device) {
        stored = AudioInputChoice{stored.kind};
    }
    if (track->audioInput == stored)
        return true;
    return applyMutation([&] {
        track->audioInput = stored;
        return true;
    });
}

bool TimelineDoc::setTrackMonitorMode(TrackId id, MonitorMode mode) {
    auto* track = findTrack(id);
    if (track == nullptr || (track->kind != TrackKind::Audio && track->kind != TrackKind::Midi))
        return false;
    if (track->monitorMode == mode)
        return true;
    return applyMutation([&] {
        track->monitorMode = mode;
        return true;
    });
}

bool TimelineDoc::setTrackVoiceSnap(TrackId id, bool snapToKey) {
    auto* track = findTrack(id);
    if (track == nullptr || track->kind != TrackKind::Midi)
        return false;
    if (track->voiceSnapToKey == snapToKey)
        return true;
    return applyMutation([&] {
        track->voiceSnapToKey = snapToKey;
        return true;
    });
}

bool TimelineDoc::setTrackBinding(TrackId id, const juce::String& nodeUuid) {
    auto* track = findTrack(id);
    if (track == nullptr)
        return false;
    if (track->bindingUuid == nodeUuid)
        return true;
    return applyMutation([&] {
        track->bindingUuid = nodeUuid;
        // Optimistic: whatever the track's prior orphan state was, a changed binding hasn't been
        // checked against the graph yet. reconcileBindings re-derives the truth on the next pass;
        // in the meantime an empty nodeUuid is "unbound" (never orphaned) and a non-empty one is
        // presumed live rather than left flagged against a target it no longer even names.
        track->orphaned = false;
        return true;
    });
}

} // namespace synth
