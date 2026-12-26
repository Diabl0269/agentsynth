// Concern: M, S, Arm and Monitor on a track row when several tracks are selected -- the clicked row's new state for
// every selected track (never a toggle of each), as ONE undo step.
#include "TimelineTrackHeaderComponent.h"
#include "TimelineTrackHeaderInternal.h"
#include "UI/Assistant/AskSynthyMenu.h"
#include "UI/Timeline/TrackSwitches.h"

namespace synth::ui {

namespace {
const juce::KeyPress kCopyTracksKey('c', juce::ModifierKeys::commandModifier, 0);
const juce::KeyPress kPasteTracksKey('v', juce::ModifierKeys::commandModifier, 0);
const juce::KeyPress kSelectAllTracksKey('a', juce::ModifierKeys::commandModifier, 0);

// `apply` on every target, as one undo step when there is more than one.
template <typename Apply>
void onEachTarget(TrackHeaderHost* host, const std::vector<synth::TrackId>& targets, const Apply& apply) {
    if (targets.size() < 2) {
        for (const auto id : targets)
            apply(id);
        return;
    }
    host->performTrackGroupEdit([&] {
        for (const auto id : targets)
            apply(id);
    });
}
} // namespace

// Cmd+A, Cmd+C / Cmd+V on a row whose track is one of several selected / with tracks copied: the track clipboard
// (docs/timeline/tracks.md#selecting-several-tracks). Anything else bubbles, so a single selected row's Cmd+C and
// Cmd+V mean what they always did.
bool TimelineTrackHeaderComponent::handleTrackClipboardKey(const juce::KeyPress& key) {
    if (isSectionHeader())
        return false;
    // Cmd+A on a track row selects every track; elsewhere the chord keeps its select-all meaning.
    if (matchesAction(key, "timelineSelectAllTracks", kSelectAllTracksKey) && onSelectAllTracksRequested) {
        onSelectAllTracksRequested();
        return true;
    }
    if (host_ == nullptr)
        return false;
    if (matchesAction(key, "timelineCopyFocusedTracks", kCopyTracksKey)) {
        const auto targets = bulkTargets();
        if (targets.size() > 1) {
            host_->copyTracks(targets);
            return true;
        }
    }
    if (host_->canPasteTracks() && matchesAction(key, "timelinePasteTracks", kPasteTracksKey)) {
        host_->pasteTracks(trackId_);
        return true;
    }
    return false;
}

std::vector<synth::TrackId> TimelineTrackHeaderComponent::bulkTargets() const {
    return host_ != nullptr ? host_->tracksActedOnBy(trackId_) : std::vector<synth::TrackId>{trackId_};
}

void TimelineTrackHeaderComponent::toggleMuted() {
    const auto targets = bulkTargets();
    if (targets.size() < 2) {
        toggleMutedOne();
        return;
    }
    host_->performTrackGroupEdit([this, &targets] {
        toggleMutedOne();
        const bool muted = trackSwitchState(doc_, linkSurface(), trackId_, TrackSwitch::Mute);
        for (const auto id : targets)
            if (id != trackId_)
                setTrackSwitch(doc_, linkSurface(), id, TrackSwitch::Mute, muted,
                               [this](const std::function<void()>& edit) { performEdit(edit); });
    });
    refreshFromDoc(); // a linked strip's state is not a doc change: nothing else tells the rows
}

void TimelineTrackHeaderComponent::toggleSoloed() {
    const auto targets = bulkTargets();
    if (targets.size() < 2) {
        toggleSoloedOne();
        return;
    }
    host_->performTrackGroupEdit([this, &targets] {
        toggleSoloedOne();
        const bool soloed = trackSwitchState(doc_, linkSurface(), trackId_, TrackSwitch::Solo);
        for (const auto id : targets)
            if (id != trackId_)
                setTrackSwitch(doc_, linkSurface(), id, TrackSwitch::Solo, soloed,
                               [this](const std::function<void()>& edit) { performEdit(edit); });
    });
    refreshFromDoc();
}

void TimelineTrackHeaderComponent::toggleMutedOne() {
    const auto* t = track();
    if (t == nullptr)
        return;
    // docs/mixer/mixer.md#channels-follow-audio-not-tracks (c): a LINKED track's M IS the channel's mute -- one
    // mute, not two. The surface returns false for a shared channel (or no channel at all), and note gating below is
    // then exactly what it has always been. The refresh is explicit because a strip write is not a doc change: nothing
    // notifies the header otherwise.
    if (auto* link = linkSurface(); link != nullptr && link->toggleLinkedChannelMuted(trackId_)) {
        refreshFromDoc();
        return;
    }
    const bool next = !t->muted;
    performEdit([this, next] { doc_.setTrackMuted(trackId_, next); });
}

void TimelineTrackHeaderComponent::toggleSoloedOne() {
    const auto* t = track();
    if (t == nullptr)
        return;
    if (auto* link = linkSurface(); link != nullptr && link->toggleLinkedChannelSoloed(trackId_)) {
        refreshFromDoc(); // see toggleMuted
        return;
    }
    const bool next = !t->soloed;
    performEdit([this, next] { doc_.setTrackSoloed(trackId_, next); });
}

void TimelineTrackHeaderComponent::toggleArmed() {
    const auto* t = track();
    if (t == nullptr || t->kind == synth::TrackKind::Folder)
        return;
    const bool next = !t->armed;
    onEachTarget(host_, bulkTargets(), [this, next](synth::TrackId id) {
        setTrackSwitch(doc_, nullptr, id, TrackSwitch::Arm, next,
                       [this](const std::function<void()>& edit) { performEdit(edit); });
    });
}

// Monitor is an audio track's own: other selected kinds are left alone.
void TimelineTrackHeaderComponent::toggleMonitor() {
    const auto* t = track();
    if (t == nullptr || t->kind != synth::TrackKind::Audio)
        return;
    const auto next = nextMonitorMode(t->monitorMode);
    onEachTarget(host_, bulkTargets(), [this, next](synth::TrackId id) {
        const auto* other = doc_.getTrack(id);
        if (other != nullptr && other->kind == synth::TrackKind::Audio && other->monitorMode != next)
            performEdit([this, id, next] { doc_.setTrackMonitorMode(id, next); });
    });
}

juce::PopupMenu detail::withAskSynthyItem(TimelineTrackHeaderComponent& header, juce::PopupMenu menu) {
    juce::Component::SafePointer<TimelineTrackHeaderComponent> safe(&header);
    synth::ui::asksynthy::appendItem(menu, synth::selectionctx::Kind::tracks, [safe] {
        auto* self = safe.getComponent();
        if (self != nullptr && !self->isSelected() && self->onSelectRequested)
            self->onSelectRequested(juce::ModifierKeys()); // a row outside the selection is asked about alone
    });
    return menu;
}

} // namespace synth::ui
