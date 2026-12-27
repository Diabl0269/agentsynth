// Concern: what a track header's context menu does with a choice, and its "Make a sound" item
// (docs/timeline/take-comping.md#make-a-sound). Building the rest of the menu is in TimelineTrackHeaderComponent.cpp.
#include "TimelineTrackHeaderComponent.h"
#include "TimelineTrackHeaderInternal.h"
#include "UI/Timeline/FrozenTrackLook.h"
#include "UI/Timeline/TrackFolderAction.h"
#include <algorithm>

namespace synth::ui {

void TimelineTrackHeaderComponent::applyContextMenuChoice(int menuId) {
    if (onFolderActionRequested &&
        (menuId == kGroupTracksMenuId || menuId == kUngroupFolderMenuId || menuId == kToggleFolderMenuId ||
         (menuId == kDeleteTrackMenuId && isFolderHeader()))) {
        onFolderActionRequested(menuId == kGroupTracksMenuId    ? FolderAction::Group
                                : menuId == kToggleFolderMenuId ? FolderAction::ToggleCollapsed
                                                                : FolderAction::Ungroup,
                                trackId_);
        return;
    }
    if (menuId == kFreezeTrackMenuId && onFreezeRequested) {
        onFreezeRequested(trackId_);
        return;
    }
    if (applyHiddenControlChoice(menuId))
        return;
    if (host_ == nullptr)
        return;
    if (menuId == kDeleteTrackMenuId && bulkTargets(true).size() > 1)
        host_->deleteTrackAfterConfirm(trackId_); // every selected track, after one question
    else if (menuId == kDeleteTrackMenuId)
        host_->deleteTrackFromMenu(trackId_);
    else if (menuId == kDuplicateTrackMenuId)
        host_->duplicateTrack(trackId_);
    else if (menuId == kMakeChannelMenuId && host_->canMakeChannelForTrack(trackId_))
        host_->makeChannelForTrack(trackId_);
    else if (menuId == kSaveTrackPresetMenuId && host_->canSaveTrackPresetForTrack(trackId_))
        host_->saveTrackAsPreset(trackId_);
    else if (menuId == kSetTrackPresetDefaultMenuId && host_->canSaveTrackPresetForTrack(trackId_))
        host_->setTrackPresetAsDefault(trackId_);
    else if (menuId == kAddAutomationMenuId && onAddAutomationRequested)
        onAddAutomationRequested(trackId_);
    else if (menuId == kIncreaseHeightMenuId && onHeightStepRequested)
        onHeightStepRequested(trackId_, 1);
    else if (menuId == kDecreaseHeightMenuId && onHeightStepRequested)
        onHeightStepRequested(trackId_, -1);
    else if (menuId == kResetHeightMenuId && onHeightStepRequested)
        onHeightStepRequested(trackId_, 0);
}

// Run from the item itself, after the menu has gone: the row can have been rebuilt by then.
std::function<void()> TimelineTrackHeaderComponent::makeSoundChoice() const {
    juce::Component::SafePointer<TimelineTrackHeaderComponent> safe(const_cast<TimelineTrackHeaderComponent*>(this));
    return [safe] {
        if (safe != nullptr && safe->onMakeSoundRequested)
            safe->onMakeSoundRequested(safe->trackId_);
    };
}

namespace detail {

void addMakeSoundItem(juce::PopupMenu& menu, const synth::Track* track, const juce::String& shortcut,
                      std::function<void()> chosen) {
    if (track == nullptr || track->kind != synth::TrackKind::Audio)
        return;
    juce::PopupMenu::Item item("Make a sound");
    item.itemID = -1; // runs its own action, so applyContextMenuChoice never sees it
    item.isEnabled = std::any_of(track->clips.begin(), track->clips.end(),
                                 [](const synth::Clip& clip) { return !clip.muted && clip.assetRef.isNotEmpty(); });
    item.shortcutKeyDescription = shortcut;
    item.action = std::move(chosen);
    menu.addItem(std::move(item));
}

} // namespace detail

} // namespace synth::ui
