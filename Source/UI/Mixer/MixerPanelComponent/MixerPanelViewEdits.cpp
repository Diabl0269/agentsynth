// Concern: MixerPanelComponent's pin / hide edits of the project's MixerViewDoc -- each one an undo
// step that rebuilds every live mixer view -- and the side pane's open / close.
#include "AppUndoManager.h"
#include "MixerPanelComponent.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Mixer/MixerTrackSelectionHost.h"
#include <algorithm>

namespace synth::ui {

// The keyboard path (Cmd+Shift+B): opening puts focus in the channel list so the keys work at once;
// closing a pane that held focus hands it back to the mixer rather than to nothing.
bool MixerPanelComponent::toggleSidePane(bool forceOpen) {
    if (!sidePane_.hasContent())
        return false;
    const bool paneHadFocus = zonesPane_.hasKeyboardFocus(true);
    if (forceOpen)
        sidePane_.setOpen(true);
    else
        sidePane_.toggle();
    if (sidePane_.isOpen())
        zonesPane_.focusList();
    else if (!sidePane_.isOpen() && paneHadFocus)
        grabKeyboardFocus();
    return true;
}

// The view document is saved with the project, so an edit is an undo step exactly like the pan law or a
// macro collapse -- that is also what marks the document unsaved. The restore hook captures the owner's
// callback rather than this panel, which may be a mirror view closed by the time the step is undone.
void MixerPanelComponent::applyViewEdit(const std::function<void(synth::MixerViewDoc&)>& edit, bool keepSoloRestore) {
    const auto before = viewDoc_->toVar();
    edit(*viewDoc_);
    const auto after = viewDoc_->toVar();
    if (!keepSoloRestore) {
        soloShownId_ = {};
        soloRestoreHidden_.clear();
    }
    if (undoManager_ != nullptr) {
        juce::Component::SafePointer<MixerPanelComponent> safe(this);
        undoManager_->recordMixerViewChange(*viewDoc_, before, after, [safe, callback = onMixerViewChanged] {
            if (callback)
                callback();
            else if (safe != nullptr)
                safe->rebuild();
            if (safe != nullptr) {
                safe->soloShownId_ = {};
                safe->soloRestoreHidden_.clear();
            }
        });
    }
    refreshAfterViewChange();
}

void MixerPanelComponent::refreshAfterViewChange() {
    if (onMixerViewChanged)
        onMixerViewChanged();
    else
        rebuild();
}

void MixerPanelComponent::pinChannel(const juce::String& channelId, synth::MixerZone zone) {
    applyViewEdit([&](synth::MixerViewDoc& doc) { doc.setZone(channelId, zone); });
}

void MixerPanelComponent::setChannelHidden(const juce::String& channelId, bool hidden) {
    applyViewEdit([&](synth::MixerViewDoc& doc) { doc.setHidden(channelId, hidden); });
}

void MixerPanelComponent::showAllChannels() {
    applyViewEdit([](synth::MixerViewDoc& doc) { doc.showAll(); });
}

// Alt-click on an eye. The first one remembers what was hidden and hides everything else (Master cannot
// be hidden, so it stays); a second on the same channel puts the remembered set back. Any other visibility
// edit forgets the memory, so the "again" only ever undoes the solo-show it follows.
void MixerPanelComponent::soloShowChannel(const juce::String& channelId) {
    if (soloShownId_ == channelId && !soloShownId_.isEmpty()) {
        const auto restore = soloRestoreHidden_;
        applyViewEdit([&](synth::MixerViewDoc& doc) {
            doc.showAll();
            for (const auto& id : restore)
                doc.setHidden(id, true);
        });
        return;
    }
    const auto previous = viewDoc_->getHiddenIds();
    const auto ids = channelIds_;
    applyViewEdit(
        [&](synth::MixerViewDoc& doc) {
            for (const auto& id : ids)
                doc.setHidden(id, id != channelId);
        },
        /*keepSoloRestore=*/true);
    soloShownId_ = channelId;
    soloRestoreHidden_ = previous;
}

// ---- Channel link (docs/mixer/channel-link.md): the view-document edits that link and unlink strips, the key, and the
// names the header's link chip shows. What a link does to a fader, Mute and Solo is in MixerFader and MixerColumn. ----

// The strips the selection holds: shown strips fed by exactly one track whose track is selected in the mixer.
std::vector<juce::String> MixerPanelComponent::selectedStripIds() const {
    std::vector<juce::String> ids;
    if (!selectionHost().isSelected)
        return ids;
    for (const auto& entry : columnEntries_)
        if (entry.kind == ColumnEntry::Kind::Strip && entry.feedingTracks.size() == 1 && entry.channelId.isNotEmpty() &&
            selectionHost().isSelected(entry.feedingTracks.front()))
            ids.push_back(entry.channelId);
    return ids;
}

bool MixerPanelComponent::linkSelectedChannels(const juce::String& channelId) {
    const auto ids = selectedStripIds();
    if (ids.size() < 2 || std::find(ids.begin(), ids.end(), channelId) == ids.end())
        return false;
    applyViewEdit([&](synth::MixerViewDoc& doc) { doc.linkChannels(ids); });
    return true;
}

bool MixerPanelComponent::unlinkChannel(const juce::String& channelId) {
    if (!viewDoc_->isLinked(channelId))
        return false;
    applyViewEdit([&](synth::MixerViewDoc& doc) { doc.unlinkChannel(channelId); });
    // Every unlink route (key, mark, menu) leaves only the strip acted on selected, so the next button is its own.
    int index = -1;
    for (size_t i = 0; i < columnEntries_.size(); ++i)
        if (columnEntries_[i].channelId == channelId)
            index = (int)i;
    collapseSelectionTo(index);
    return true;
}

// The link key on the focused strip: a linked strip leaves its group, any other joins the selected strips in one. With
// fewer than two selected it says what to do instead of staying silent. A column that is not a strip lets the key
// bubble.
bool MixerPanelComponent::toggleFocusedLink() {
    if (!juce::isPositiveAndBelow(focusedColumnIndex_, (int)columnEntries_.size()))
        return false;
    const auto entry = columnEntries_[(size_t)focusedColumnIndex_];
    if (entry.kind != ColumnEntry::Kind::Strip || entry.channelId.isEmpty())
        return false;
    if (unlinkChannel(entry.channelId))
        return true;
    if (!linkSelectedChannels(entry.channelId) && selectionHost().hint)
        selectionHost().hint("Select two or more strips first (" +
                             ShortcutManager::keyPressToDisplayString(
                                 juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys::commandModifier, 0)) +
                             " adds the focused one), then link them.");
    return true;
}

juce::StringArray MixerPanelComponent::linkedNamesFor(const juce::String& channelId) const {
    juce::StringArray names;
    for (const auto& id : viewDoc_->getLinkGroup(channelId)) {
        if (id == channelId)
            continue;
        for (const auto& column : snapshotShown_.columns)
            if (column.uuid == id) {
                names.add(column.name);
                break;
            }
    }
    return names;
}

juce::String MixerPanelComponent::linkShortcutText() const {
    if (shortcuts_ == nullptr)
        return "G";
    return ShortcutManager::keyPressToDisplayString(shortcuts_->getBinding("mixerToggleChannelLink"));
}

} // namespace synth::ui
