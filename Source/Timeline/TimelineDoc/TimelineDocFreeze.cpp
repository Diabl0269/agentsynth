// Concern: frozen tracks -- the freeze state on a Track, its save format and the doc-wide "any frozen" question. What a
// frozen track means for playback and for editing is in docs/timeline/freeze.md; the locks themselves sit in the
// lookups (TimelineDocCore.cpp) and the few mutators that walk every track.
#include "TimelineDoc.h"
#include "TimelineDocInternal.h"

#include <algorithm>

namespace synth {

using namespace detail;

bool TimelineDoc::setTrackFreeze(TrackId id, const TrackFreeze& freeze) {
    auto* track = findTrack(id);
    if (track == nullptr || (track->kind != TrackKind::Midi && track->kind != TrackKind::Audio))
        return false;
    if (freeze.active() && (!isValidAssetRefString(freeze.assetRef) || !isFiniteAtOrAfterZero(freeze.startBeat) ||
                            !isFinitePositive(freeze.lengthBeats) || !std::isfinite(freeze.bpm) || freeze.bpm < 0.0))
        return false;
    const TrackFreeze& now = track->freeze;
    if (now.assetRef == freeze.assetRef && now.stripUuid == freeze.stripUuid && now.startBeat == freeze.startBeat &&
        now.lengthBeats == freeze.lengthBeats && now.bpm == freeze.bpm)
        return true;
    return applyMutation([&] {
        track->freeze = freeze.active() ? freeze : TrackFreeze{};
        return true;
    });
}

bool TimelineDoc::hasFrozenTrack() const noexcept {
    return std::any_of(tracks.begin(), tracks.end(), [](const Track& t) { return t.freeze.active(); });
}

juce::String TimelineDoc::timeEditRefusal() const {
    for (const auto& track : tracks)
        if (track.freeze.active())
            return "Unfreeze " + track.name + " to move sections or change time";
    return {};
}

juce::String TimelineDoc::takeRefusal() { return std::exchange(pendingRefusal, {}); }

// Every refused time or section edit keeps its reason here, so one reader (AppUndoManager::recordTimelineChange) can
// say it once however many steps of the edit were refused.
bool TimelineDoc::refuseTimeEdit() {
    const auto reason = timeEditRefusal();
    if (reason.isEmpty())
        return false;
    pendingRefusal = reason;
    return true;
}

namespace detail {

// "freeze" is written only for a frozen track, so a project that never froze anything is byte-identical to one saved
// before freezing existed.
void writeTrackFreeze(juce::DynamicObject& trackObj, const Track& track) {
    if (!track.freeze.active())
        return;
    juce::DynamicObject::Ptr f = new juce::DynamicObject();
    f->setProperty("assetRef", track.freeze.assetRef);
    f->setProperty("stripUuid", track.freeze.stripUuid);
    f->setProperty("startBeat", track.freeze.startBeat);
    f->setProperty("lengthBeats", track.freeze.lengthBeats);
    f->setProperty("bpm", track.freeze.bpm);
    trackObj.setProperty("freeze", juce::var(f.get()));
}

// Tolerant like the clip scale: a freeze that is malformed, or on a track that cannot freeze, loads as not frozen (the
// track then plays live), and never fails the load. Always true so it chains into the track-fields expression.
bool readTrackFreeze(const juce::DynamicObject& trackObj, Track& track) {
    track.freeze = {};
    const auto* f = trackObj.getProperty("freeze").getDynamicObject();
    if (f == nullptr || (track.kind != TrackKind::Midi && track.kind != TrackKind::Audio))
        return true;
    TrackFreeze read;
    read.assetRef = f->getProperty("assetRef").toString();
    read.stripUuid = f->getProperty("stripUuid").toString();
    read.startBeat = static_cast<double>(f->getProperty("startBeat"));
    read.lengthBeats = static_cast<double>(f->getProperty("lengthBeats"));
    read.bpm = static_cast<double>(f->getProperty("bpm"));
    if (read.assetRef.isNotEmpty() && read.stripUuid.isNotEmpty() && isValidAssetRefString(read.assetRef) &&
        isFiniteAtOrAfterZero(read.startBeat) && isFinitePositive(read.lengthBeats) && std::isfinite(read.bpm) &&
        read.bpm >= 0.0)
        track.freeze = read;
    return true;
}

} // namespace detail
} // namespace synth
