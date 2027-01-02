// Concern: MixerPanelComponent's zones -- assigning every column to the left zone, the scrolling middle
// or the right zone, sizing the zones (a zone takes at most its share of half the width and scrolls
// inside itself past that), the pin menu on a column header, and feeding the side pane's channel list.
#include "AppUndoManager.h"
#include "MixerPanelComponent.h"
#include "UI/Layout/ContextMenuPlacement.h"

#include "Mixer/MixerModel/MixerModel.h"
#include "MixerPanelInternal.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Assistant/AskSynthyMenu.h"
#include "UI/Layout/DestructiveRow.h"
#include "UI/Mixer/MixerColumnComponent.h"
#include "UI/Mixer/MixerTrackSelectionHost.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <optional>

namespace synth::ui {

namespace {
constexpr int kColumnPitch = kMixerColumnWidth + kMixerColumnGap;
constexpr int kDividerWidth = 2;
} // namespace

void MixerPanelComponent::ZoneDivider::paint(juce::Graphics& g) {
    g.fillAll(synth::theme::themeOf(*this).colors.border.brighter(0.35f));
}

MixerPanelComponent::Zone& MixerPanelComponent::zoneFor(synth::MixerZone zone) noexcept {
    return zone == synth::MixerZone::Right ? rightZone_ : leftZone_;
}

juce::Component& MixerPanelComponent::zoneContentFor(synth::MixerZone zone) noexcept {
    return zone == synth::MixerZone::Scrolling ? static_cast<juce::Component&>(content_) : zoneFor(zone).content;
}

// A Strip's or bus's node uuid survives save and load (a NodeID does not); Master and Direct have no uuid of
// their own and use the fixed ids.
juce::String MixerPanelComponent::channelIdFor(const synth::MixerColumn& column) {
    switch (column.kind) {
    case synth::MixerColumn::Kind::Master:
        return synth::MixerViewDoc::kMasterId;
    case synth::MixerColumn::Kind::Direct:
        return synth::MixerViewDoc::kDirectId;
    case synth::MixerColumn::Kind::Strip:
    case synth::MixerColumn::Kind::Bus:
        break;
    }
    return column.uuid;
}

// The entries end up in the order the columns are laid out left to right (left zone, scrolling, right
// zone), which is also the order the arrow keys walk. The sort is stable, so within the scrolling zone the
// columns keep the mixer's own order; a pinned zone follows the order saved in the view document, with the
// columns it has no place for after the others.
void MixerPanelComponent::assignZones() {
    std::stable_sort(columnEntries_.begin(), columnEntries_.end(), [&](const ColumnEntry& a, const ColumnEntry& b) {
        if (a.zone != b.zone)
            return (int)a.zone < (int)b.zone;
        return a.zone != synth::MixerZone::Scrolling &&
               viewDoc_->pinnedRank(a.channelId) < viewDoc_->pinnedRank(b.channelId);
    });
    int next[3] = {0, 0, 0};
    for (auto& entry : columnEntries_) {
        entry.zoneIndex = next[(int)entry.zone]++;
        if (entry.component != nullptr)
            zoneContentFor(entry.zone).addAndMakeVisible(*entry.component);
    }
}

// Zones take at most half the width between them. When both need more than their share the cap is split
// evenly, except that a zone which needs less than half of it gives the rest to the other.
int MixerPanelComponent::layoutZones(juce::Rectangle<int> area, bool scrollsVertically) {
    int count[3] = {0, 0, 0};
    for (const auto& entry : columnEntries_)
        ++count[(int)entry.zone];
    const int leftNeed = count[(int)synth::MixerZone::Left] * kColumnPitch;
    const int rightNeed = count[(int)synth::MixerZone::Right] * kColumnPitch;
    const int cap = area.getWidth() / 2;
    int leftWidth = leftNeed;
    int rightWidth = rightNeed;
    if (leftNeed + rightNeed > cap) {
        leftWidth = juce::jmin(leftNeed, juce::jmax(cap / 2, cap - rightNeed));
        rightWidth = juce::jmin(rightNeed, cap - leftWidth);
    }

    const int columnHeight =
        scrollsVertically ? sectionLayout_.requiredColumnHeight() : juce::jmax(0, area.getHeight());
    auto place = [&](Zone& zone, int need, int width, bool leftSide) {
        const bool used = need > 0 && width > 0;
        // A zone fades in when a column is pinned to it and out when its last column leaves; a fading-out
        // zone keeps its last bounds.
        zone.fade.setShown(used);
        if (!used)
            return;
        zone.viewport.setBounds(leftSide ? area.removeFromLeft(width) : area.removeFromRight(width));
        zone.divider.setBounds(leftSide ? area.removeFromLeft(kDividerWidth) : area.removeFromRight(kDividerWidth));
        zone.viewport.setScrollBarsShown(scrollsVertically, true);
        zone.content.setSize(juce::jmax(zone.viewport.getWidth(), need), columnHeight);
    };
    place(leftZone_, leftNeed, leftWidth, true);
    place(rightZone_, rightNeed, rightWidth, false);

    viewport_.setBounds(area);
    viewport_.setScrollBarsShown(scrollsVertically, true);
    const int scrollingNeed = count[(int)synth::MixerZone::Scrolling] * kColumnPitch;
    content_.setSize(juce::jmax(viewport_.getWidth(), scrollingNeed), columnHeight);
    return columnHeight;
}

// The three viewports show the same rows of every column, so they scroll vertically as one.
void MixerPanelComponent::syncVerticalScroll(juce::Viewport& source) {
    if (syncingScroll_)
        return;
    syncingScroll_ = true;
    const int y = source.getViewPositionY();
    for (auto* other : {&viewport_, &leftZone_.viewport, &rightZone_.viewport})
        if (other != &source && other->getViewPositionY() != y)
            other->setViewPosition(other->getViewPositionX(), y);
    syncingScroll_ = false;
}

void MixerPanelComponent::scrollToColumn(const ColumnEntry& entry) {
    if (entry.component == nullptr)
        return;
    juce::Viewport& target = entry.zone == synth::MixerZone::Scrolling ? viewport_ : zoneFor(entry.zone).viewport;
    target.setViewPosition(entry.component->getX(), 0);
}

// Every channel, hidden ones too, in the mixer's own order: strips and buses, then Direct, then Master.
void MixerPanelComponent::publishChannelsToPane(const synth::MixerSnapshot& snapshot) {
    std::vector<MixerZoneChannel> channels;
    auto add = [&](const juce::String& id, const juce::String& name, juce::Colour colour, MixerZoneChannelKind kind) {
        MixerZoneChannel channel;
        channel.id = id;
        channel.name = name;
        channel.colour = colour;
        channel.kind = kind;
        channel.zone = viewDoc_->getZone(id);
        channel.hidden = viewDoc_->isHidden(id);
        channels.push_back(std::move(channel));
    };
    const synth::MixerColumn* master = nullptr;
    for (const auto& column : snapshot.columns) {
        if (column.kind == synth::MixerColumn::Kind::Strip)
            add(column.uuid, column.name, column.colour, MixerZoneChannelKind::Track);
        else if (column.kind == synth::MixerColumn::Kind::Bus)
            add(column.uuid, column.name, column.colour, MixerZoneChannelKind::Bus);
        else if (column.kind == synth::MixerColumn::Kind::Master)
            master = &column;
    }
    if (snapshot.hasDirect)
        add(synth::MixerViewDoc::kDirectId, "Direct", juce::Colour(), MixerZoneChannelKind::Direct);
    if (master != nullptr)
        add(synth::MixerViewDoc::kMasterId, master->name, master->colour, MixerZoneChannelKind::Master);

    // Grouped by zone; a pinned group lists its channels in its saved order (the scrolling one in the mixer's own
    // order), so the row the preview showed in a slot is the row there.
    std::stable_sort(channels.begin(), channels.end(), [&](const MixerZoneChannel& a, const MixerZoneChannel& b) {
        if (a.zone != b.zone)
            return (int)a.zone < (int)b.zone;
        return a.zone != synth::MixerZone::Scrolling && viewDoc_->pinnedRank(a.id) < viewDoc_->pinnedRank(b.id);
    });

    channelIds_.clear();
    for (const auto& channel : channels)
        channelIds_.push_back(channel.id);
    zonesPane_.setChannels(std::move(channels), restoredRebuild_);
}

// A side-pane row dropped elsewhere in its group. A track channel's place in the mixer IS its track's place
// in the timeline, so the move goes out exactly like a column drag: the dragged strip's first feeding
// track moves to the index of the target strip's first track (one undo step, and the owner rebuilds the
// mixer). Two buses (or track-less strips) swap places in the saved bus order instead, like a bus column
// drag, as one view edit. Any other pair -- Direct, Master, a hidden track with no column, a track and
// a bus -- keeps its order.
void MixerPanelComponent::moveChannelWithinZone(const juce::String& channelId, const juce::String& targetId) {
    if (const auto zone = viewDoc_->getZone(channelId);
        zone != synth::MixerZone::Scrolling && viewDoc_->getZone(targetId) == zone) {
        // A pinned group has its own saved order: the moved channel takes the target's place in it.
        auto order = zoneChannelIds(zone);
        const auto from = std::find(order.begin(), order.end(), channelId);
        const auto to = std::find(order.begin(), order.end(), targetId);
        if (from == order.end() || to == order.end())
            return;
        const auto toIndex = to - order.begin();
        order.erase(from);
        order.insert(order.begin() + toIndex, channelId);
        applyViewEdit([&](synth::MixerViewDoc& d) { d.setZoneOrder(order); });
        return;
    }
    const auto busFrom = std::find(busUuidsInOrder_.begin(), busUuidsInOrder_.end(), channelId);
    const auto busTo = std::find(busUuidsInOrder_.begin(), busUuidsInOrder_.end(), targetId);
    if (busFrom != busUuidsInOrder_.end() && busTo != busUuidsInOrder_.end()) {
        auto order = busUuidsInOrder_;
        const auto to = static_cast<size_t>(busTo - busUuidsInOrder_.begin());
        order.erase(order.begin() + (busFrom - busUuidsInOrder_.begin()));
        order.insert(order.begin() + static_cast<std::ptrdiff_t>(to), channelId);
        applyViewEdit([&](synth::MixerViewDoc& d) { d.setBusOrder(order); });
        return;
    }
    const auto trackOf = [this](const juce::String& id) -> std::optional<synth::TrackId> {
        for (const auto& entry : columnEntries_)
            if (entry.channelId == id && entry.kind == ColumnEntry::Kind::Strip && !entry.feedingTracks.empty())
                return entry.feedingTracks.front();
        return std::nullopt;
    };
    const auto moved = trackOf(channelId);
    const auto target = trackOf(targetId);
    if (!moved || !target || !onMoveTrack || doc_ == nullptr)
        return;
    const auto& tracks = doc_->getTracks();
    const auto anchor =
        std::find_if(tracks.begin(), tracks.end(), [&](const synth::Track& t) { return t.id == *target; });
    if (anchor != tracks.end())
        onMoveTrack(*moved, static_cast<int>(anchor - tracks.begin()));
}

// The ids of `zone`'s channels in the order the mixer and the side pane show them.
std::vector<juce::String> MixerPanelComponent::zoneChannelIds(synth::MixerZone zone) const {
    std::vector<juce::String> ids;
    for (const auto& id : channelIds_)
        if (viewDoc_->getZone(id) == zone)
            ids.push_back(id);
    return ids;
}

// The pin and the slot are one view edit. A pinned group saves the slot in the document. Scrolling has no order of
// its own (it is the tracks' order, and the buses' saved order), so a track or bus dropped there also moves in that
// order, inside the same undo step; anything else (Direct, Master, a track with no column) joins it where the mixer
// puts it.
void MixerPanelComponent::dropChannelInZone(const juce::String& channelId, synth::MixerZone zone,
                                            const juce::String& beforeId) {
    auto order = zoneChannelIds(zone);
    order.erase(std::remove(order.begin(), order.end(), channelId), order.end());
    const auto before = std::find(order.begin(), order.end(), beforeId);
    if (zone != synth::MixerZone::Scrolling) {
        order.insert(before, channelId);
        applyViewEdit([&](synth::MixerViewDoc& d) {
            d.setZone(channelId, zone);
            d.setZoneOrder(order);
        });
        return;
    }
    std::optional<AppUndoManager::ScopedUndoGroup> group;
    if (undoManager_ != nullptr)
        group.emplace(*undoManager_);
    const auto trackOf = [this](const juce::String& id) -> std::optional<synth::TrackId> {
        for (const auto& entry : columnEntries_)
            if (entry.channelId == id && entry.kind == ColumnEntry::Kind::Strip && !entry.feedingTracks.empty())
                return entry.feedingTracks.front();
        return std::nullopt;
    };
    const auto moved = trackOf(channelId);
    // The track the dropped one goes in front of; the one it goes behind when it is last in the group.
    std::optional<synth::TrackId> neighbour;
    bool behind = false;
    if (before != order.end()) {
        neighbour = trackOf(*before);
    } else {
        for (auto it = order.rbegin(); it != order.rend() && !neighbour; ++it) {
            neighbour = trackOf(*it);
            behind = true;
        }
    }
    const auto isBus = [this](const juce::String& id) {
        return std::find(busUuidsInOrder_.begin(), busUuidsInOrder_.end(), id) != busUuidsInOrder_.end();
    };
    const bool busDrop = isBus(channelId) && isBus(beforeId); // the rebuild below replaces busUuidsInOrder_
    pinChannel(channelId, zone);
    if (moved && neighbour && onMoveTrack && doc_ != nullptr) {
        const auto& tracks = doc_->getTracks();
        const auto indexOf = [&](synth::TrackId id) {
            return static_cast<int>(
                std::find_if(tracks.begin(), tracks.end(), [&](const synth::Track& t) { return t.id == id; }) -
                tracks.begin());
        };
        const int from = indexOf(*moved);
        const int anchor = indexOf(*neighbour);
        if (from < static_cast<int>(tracks.size()) && anchor < static_cast<int>(tracks.size())) {
            // moveTrack takes the final index: moving down past the anchor lands on it, in front of it one earlier.
            const int target = behind ? (from < anchor ? anchor : anchor + 1) : (from < anchor ? anchor - 1 : anchor);
            if (target != from)
                onMoveTrack(*moved, juce::jlimit(0, static_cast<int>(tracks.size()) - 1, target));
        }
    } else if (busDrop) {
        auto buses = busUuidsInOrder_;
        buses.erase(std::remove(buses.begin(), buses.end(), channelId), buses.end());
        buses.insert(std::find(buses.begin(), buses.end(), beforeId), channelId);
        applyViewEdit([&](synth::MixerViewDoc& d) { d.setBusOrder(buses); });
    }
}

// Right-click on a column header: where should this channel sit? The current zone is ticked; Unpin is
// only offered for a pinned channel.
void MixerPanelComponent::showChannelMenu(const juce::String& channelId, std::optional<juce::Rectangle<int>> anchor) {
    const auto zone = viewDoc_->getZone(channelId);
    juce::Component::SafePointer<MixerPanelComponent> safe(this);
    juce::PopupMenu menu;
    menu.addItem("Pin left", zone != synth::MixerZone::Left, zone == synth::MixerZone::Left, [safe, channelId] {
        if (safe != nullptr)
            safe->pinChannel(channelId, synth::MixerZone::Left);
    });
    menu.addItem("Pin right", zone != synth::MixerZone::Right, zone == synth::MixerZone::Right, [safe, channelId] {
        if (safe != nullptr)
            safe->pinChannel(channelId, synth::MixerZone::Right);
    });
    menu.addItem("Unpin", zone != synth::MixerZone::Scrolling, false, [safe, channelId] {
        if (safe != nullptr)
            safe->pinChannel(channelId, synth::MixerZone::Scrolling);
    });
    // A strip fed by exactly one track can be duplicated from here (the timeline row's action); a bus, a strip shared
    // by several tracks, Direct and Master have no single track to copy.
    const auto duplicable = std::find_if(columnEntries_.begin(), columnEntries_.end(), [&](const ColumnEntry& entry) {
        return entry.channelId == channelId && entry.kind == ColumnEntry::Kind::Strip &&
               entry.feedingTracks.size() == 1;
    });
    if (duplicable != columnEntries_.end() && onDuplicateTrack) {
        menu.addSeparator();
        juce::PopupMenu::Item duplicate("Duplicate Track");
        duplicate.action = [safe, track = duplicable->feedingTracks.front()] {
            if (safe != nullptr && safe->onDuplicateTrack)
                safe->onDuplicateTrack(track);
        };
        if (shortcuts_ != nullptr)
            duplicate.shortcutKeyDescription =
                ShortcutManager::keyPressToDisplayString(shortcuts_->getBinding("timelineDuplicateFocusedTrack"));
        menu.addItem(std::move(duplicate));
    }
    // And deleted: the timeline row's Delete, for the selected set when this strip's track is one of several.
    if (duplicable != columnEntries_.end() && selectionHost().deleteTracks) {
        const auto track = duplicable->feedingTracks.front();
        const bool inSet = selectionHost().isSelected && selectionHost().isSelected(track) &&
                           selectionHost().selected && selectionHost().selected().size() > 1;
        juce::PopupMenu::Item remove(inSet ? "Delete " + juce::String(selectionHost().selected().size()) + " Tracks"
                                           : "Delete Track");
        remove.action = [safe, track] {
            if (safe == nullptr || !safe->selectionHost().deleteTracks)
                return;
            safe->claimTrackSelection(track);
            safe->selectionHost().deleteTracks(track, true);
        };
        if (shortcuts_ != nullptr)
            remove.shortcutKeyDescription =
                ShortcutManager::keyPressToDisplayString(shortcuts_->getBinding("timelineDeleteFocusedTrack"));
        synth::ui::addDestructiveItem(menu, std::move(remove));
    }
    // Channel link (docs/mixer/channel-link.md): the selected strips move their faders, mute and solo together. Shown
    // on a strip fed by one track; Unlink on a linked one, Link only while two or more strips are selected, this one
    // among them.
    if (duplicable != columnEntries_.end()) {
        const auto selected = selectedStripIds();
        const bool canLink =
            selected.size() >= 2 && std::find(selected.begin(), selected.end(), channelId) != selected.end();
        const bool linked = viewDoc_->isLinked(channelId);
        menu.addSeparator();
        juce::PopupMenu::Item link(linked ? "Unlink Channel" : "Link Selected Channels");
        link.isEnabled = linked || canLink;
        link.action = [safe, channelId, linked] {
            if (safe == nullptr)
                return;
            if (linked)
                safe->unlinkChannel(channelId);
            else
                safe->linkSelectedChannels(channelId);
        };
        link.shortcutKeyDescription = linkShortcutText();
        menu.addItem(std::move(link));
    }
    // A Stereo strip's pan mode, so the keyboard (Shift+F10 on the focused strip) reaches it as the knob's right-click
    // does.
    const auto strip = std::find_if(columnEntries_.begin(), columnEntries_.end(), [&](const ColumnEntry& entry) {
        return entry.channelId == channelId && entry.kind == ColumnEntry::Kind::Strip;
    });
    if (auto* column =
            strip != columnEntries_.end() ? dynamic_cast<MixerColumnComponent*>(strip->component) : nullptr) {
        juce::PopupMenu panItems;
        column->appendStereoPanModeItems(panItems);
        if (panItems.getNumItems() > 0) {
            menu.addSeparator();
            column->appendStereoPanModeItems(menu);
        }
        // The Output chip's menu, as a submenu, so the channel menu reaches every strip setting.
        juce::PopupMenu outputItems;
        column->appendOutputItems(outputItems);
        if (outputItems.getNumItems() > 0)
            menu.addSubMenu("Output", outputItems);
    }
    appendAskSynthyItem(menu, channelId);
    if (showZoneMenuHook_) {
        showZoneMenuHook_(menu);
        return;
    }
    const auto options = synth::ui::contextMenuOptions(anchor);
    menu.showMenuAsync(options);
}

void MixerPanelComponent::appendAskSynthyItem(juce::PopupMenu& menu, const juce::String& channelId) {
    const auto entry = std::find_if(columnEntries_.begin(), columnEntries_.end(),
                                    [&](const ColumnEntry& e) { return e.channelId == channelId; });
    const auto tracks = entry != columnEntries_.end() ? entry->feedingTracks : std::vector<synth::TrackId>();
    if (!tracks.empty() && selectionHost().select) {
        juce::Component::SafePointer<MixerPanelComponent> safe(this);
        synth::ui::asksynthy::appendItem(menu, synth::selectionctx::Kind::tracks, [safe, tracks] {
            if (safe == nullptr)
                return;
            const auto& host = safe->selectionHost();
            const bool allSelected = host.isSelected && std::all_of(tracks.begin(), tracks.end(), host.isSelected);
            if (allSelected)
                return; // already (part of) the selection: it is kept whole
            host.select(tracks.front(), juce::ModifierKeys());
            for (size_t i = 1; i < tracks.size(); ++i)
                host.select(tracks[i], juce::ModifierKeys(juce::ModifierKeys::commandModifier));
        });
        return;
    }
    juce::String name = channelId == synth::MixerViewDoc::kMasterId   ? "Master"
                        : channelId == synth::MixerViewDoc::kDirectId ? "Direct"
                                                                      : juce::String();
    if (entry != columnEntries_.end())
        if (auto* column = dynamic_cast<MixerColumnComponent*>(entry->component))
            name = column->stripName();
    synth::ui::asksynthy::appendControlItem(menu, name.isEmpty() ? juce::String() : name + " strip", {});
}

void MixerPanelComponent::wireHeaderMenus() {
    if (directColumn_ != nullptr)
        directColumn_->setHeaderContextMenu(
            [this](const juce::MouseEvent&) { showChannelMenu(synth::MixerViewDoc::kDirectId); });
    if (masterColumn_ != nullptr)
        masterColumn_->setHeaderContextMenu(
            [this](const juce::MouseEvent&) { showChannelMenu(synth::MixerViewDoc::kMasterId); });
}

} // namespace synth::ui
