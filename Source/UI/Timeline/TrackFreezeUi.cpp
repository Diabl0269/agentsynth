// Concern: the shared state of frozen tracks on the timeline -- the look's motion, the toggle and the edit lock.
#include "UI/Timeline/TrackFreezeUi.h"

#include "AppUndoManager.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/FrozenTrackLook.h"

namespace synth::ui {

TrackFreezeUi::TrackFreezeUi(juce::Component& owner)
    : owner_(owner)
    , updater_(&owner) {}

void TrackFreezeUi::toggle(const synth::TimelineDoc& doc, synth::TrackId track) const {
    const auto* t = doc.getTrack(track);
    if (t == nullptr || (t->kind != synth::TrackKind::Midi && t->kind != synth::TrackKind::Audio))
        return;
    if (t->freeze.active()) {
        if (onUnfreezeRequested)
            onUnfreezeRequested(track);
    } else if (onFreezeRequested) {
        onFreezeRequested(track);
    }
}

// ---- Motion -----------------------------------------------------------------------------------------------------

void TrackFreezeUi::sync(const synth::TimelineDoc& doc, const AppUndoManager* undo) {
    bool restored = false;
    if (undo != nullptr) {
        if (!watching_)
            restoreWatch_ = RestoreWatch(undo->getRestoreSerial());
        restored = watching_ && restoreWatch_.take(undo->isRestoring(), undo->getRestoreSerial());
        watching_ = true;
    }
    // A project load replaces the doc outside an undo: its tracks are at rest, never eased into place.
    const bool sameDoc = doc_ == &doc;
    const bool replaced = sameDoc && doc.getReplaceCount() != replaceCount_ && !restored;
    const bool animate = sameDoc && !replaced && FadeVisibility::canAnimateIn(&owner_);
    doc_ = &doc;
    replaceCount_ = doc.getReplaceCount();

    std::map<std::int64_t, float> next;
    bool moved = false;
    bool changedAtOnce = false;
    for (const auto& track : doc.getTracks()) {
        if (track.kind != synth::TrackKind::Midi && track.kind != synth::TrackKind::Audio)
            continue;
        const float target = track.freeze.active() ? 1.0f : 0.0f;
        next[track.id.value] = target;
        const auto known = amounts_.find(track.id.value);
        if (known == amounts_.end() || !animate) {
            changedAtOnce = changedAtOnce || known == amounts_.end() || known->second != target;
            amounts_[track.id.value] = target; // a track the tween has not seen, or a load: at rest
        } else {
            moved = moved || known->second != target;
        }
    }
    for (auto it = amounts_.begin(); it != amounts_.end();)
        it = next.count(it->first) > 0 ? std::next(it) : amounts_.erase(it);
    targets_ = std::move(next);
    if (!moved) {
        if (changedAtOnce && onFrame)
            onFrame();
        return;
    }
    from_ = amounts_;
    const double ms = motionMs(kFadeMs, kReducedMs);
    if (ms <= 0.0) {
        land();
        return;
    }
    driver_.start(updater_, ms, [](float t) { return t; }, [this](float t) { frame(t); }, [this] { land(); });
}

void TrackFreezeUi::frame(float t) {
    for (auto& [id, value] : amounts_) {
        const auto from = from_.find(id);
        const float start = from == from_.end() ? value : from->second;
        value = start + (targets_[id] - start) * t;
    }
    if (onFrame)
        onFrame();
}

void TrackFreezeUi::land() {
    driver_.stop(updater_);
    for (auto& [id, value] : amounts_)
        value = targets_[id];
    if (onFrame)
        onFrame();
}

float TrackFreezeUi::amount(synth::TrackId track) const {
    const auto it = amounts_.find(track.value);
    return it == amounts_.end() ? 0.0f : it->second;
}

float TrackFreezeUi::amountOf(const TrackFreezeUi* ui, const synth::Track& track) {
    if (ui != nullptr) {
        const auto it = ui->amounts_.find(track.id.value);
        if (it != ui->amounts_.end())
            return it->second;
    }
    return track.freeze.active() ? 1.0f : 0.0f;
}

// ---- The lock ---------------------------------------------------------------------------------------------------

bool TrackFreezeUi::isTrackFrozenForUi(const synth::TimelineDoc& doc, synth::TrackId track) {
    const auto* t = doc.getTrack(track);
    return t != nullptr && t->freeze.active();
}

bool TrackFreezeUi::isClipFrozenForUi(const synth::TimelineDoc& doc, synth::ClipId clip) {
    const auto* t = doc.getTrackForClip(clip);
    return t != nullptr && t->freeze.active();
}

bool TrackFreezeUi::refuseEdit(TrackFreezeUi* ui, const synth::TimelineDoc& doc, synth::TrackId track) {
    if (!isTrackFrozenForUi(doc, track))
        return false;
    if (ui != nullptr)
        ui->noteRefusal(doc, track);
    return true;
}

bool TrackFreezeUi::refuseClipEdit(TrackFreezeUi* ui, const synth::TimelineDoc& doc, synth::ClipId clip) {
    const auto* t = doc.getTrackForClip(clip);
    return t != nullptr && refuseEdit(ui, doc, t->id);
}

juce::PopupMenu TrackFreezeUi::buildFrozenClipMenu(TrackFreezeUi* ui, const synth::TimelineDoc& doc,
                                                   synth::TrackId track) {
    const auto* t = doc.getTrack(track);
    const juce::String name = t != nullptr ? t->name : juce::String();
    juce::PopupMenu menu;
    juce::PopupMenu::Item unfreeze(name.isNotEmpty() ? "Unfreeze " + name : juce::String("Unfreeze Track"));
    unfreeze.setEnabled(ui != nullptr);
    unfreeze.action = [ui, &doc, track] {
        if (ui != nullptr)
            ui->toggle(doc, track);
    };
    menu.addItem(unfreeze);
    menu.addSeparator();
    juce::PopupMenu::Item rename("Rename...");
    rename.setEnabled(false); // a rename is an edit of the track's clip
    menu.addItem(rename);
    return menu;
}

void TrackFreezeUi::noteRefusal(const synth::TimelineDoc& doc, synth::TrackId track) {
    const auto now = juce::Time::getMillisecondCounter();
    if (track == lastRefused_ && lastRefusedAt_ != 0 && now - lastRefusedAt_ < kRepeatQuietMs)
        return; // a drag or a held key asks again and again: it said so once
    lastRefused_ = track;
    lastRefusedAt_ = now;
    if (const auto* t = doc.getTrack(track); t != nullptr && onMessage)
        onMessage(frozenEditMessage(t->name));
}

} // namespace synth::ui
