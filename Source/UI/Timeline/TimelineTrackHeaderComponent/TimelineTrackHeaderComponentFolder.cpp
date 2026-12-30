// Concern: the Folder variant of a track header row (docs/timeline/track-folders.md): what it shows, how it is named
// for a screen reader, and the tooltips that carry its keys. Layout and painting of the row live in
// TimelineTrackHeaderComponentLayout.cpp; the menu items and keys in TimelineTrackHeaderComponent.cpp.
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/TrackFolders.h"
#include "TimelineTrackHeaderCompact.h"
#include "TimelineTrackHeaderComponent.h"
#include "UI/Timeline/FolderMuteLook.h"
#include "UI/Timeline/TrackActivityDot.h"
#include "UI/Timeline/TrackFreezeButton.h"

namespace synth::ui {

// The indent says which folder a row is in; this says it to a screen reader, with the input dot's text after it.
void TimelineTrackHeaderComponent::describeRow() {
    juce::StringArray said;
    const auto* t = track();
    if (const auto* folder = t != nullptr ? synth::folderOf(doc_, *t) : nullptr)
        said.add("In folder " + folder->name);
    if (activityDot_ != nullptr && activityDot_->getTooltip().isNotEmpty())
        said.add(activityDot_->getTooltip());
    setDescription(said.joinIntoString(". "));
}

bool TimelineTrackHeaderComponent::isFolderHeader() const {
    const auto* t = track();
    return t != nullptr && t->kind == synth::TrackKind::Folder;
}

// A folder has no source: no binding, channel, arm or monitor. It keeps a swatch, the chevron, its name and M/S, whose
// state is the whole folder's.
void TimelineTrackHeaderComponent::refreshFolderRow(const synth::Track& folder) {
    for (juce::Component* hidden :
         {static_cast<juce::Component*>(&voiceToggle_), static_cast<juce::Component*>(&armButton_),
          static_cast<juce::Component*>(&monitorButton_), static_cast<juce::Component*>(&showModuleButton_),
          static_cast<juce::Component*>(&drumButton_), static_cast<juce::Component*>(freezeButton_.get()),
          static_cast<juce::Component*>(&bindingChip_), static_cast<juce::Component*>(&channelChip_)})
        hidden->setVisible(false);
    hidePluginOffBadge();
    compact_->binding = compact_->channel = compact_->voice = compact_->drum = compact_->freeze = compact_->show =
        false;
    bindingChipFade_.snapTo(false);
    channelChipFade_.snapTo(false);
    voiceToggleFade_.snapTo(false);
    drumButtonFade_.snapTo(false);
    if (!foldArrowFade_.isShown())
        foldArrowFade_.snapTo(true); // the chevron is the row's reason to exist: it is there from the first frame

    const bool open = !folder.collapsed;
    const juce::String& name = folder.name;
    foldArrow_.setStateWithText(open, (open ? "Collapse " : "Expand ") + name,
                                (open ? "Collapse " : "Expand ") + name + " (" + (open ? "Left" : "Right") +
                                    " on the row). Its tracks " + (open ? "fold away" : "show again") +
                                    " and keep playing.");
    setTitle(name + " folder");
    setTooltip(
        "Folder. Right-click, Shift+F10 or Return for the menu; " +
        bindingText("timelineUngroupFolder",
                    juce::KeyPress('g', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)) +
        " ungroups it. Drag the row to move the folder with its tracks.");
    nameLabel_.setTooltip("Double-click to rename this folder");
    soloButton_.setTooltip("Solo every track in " + name);
    muteButton_.setTitle("Mute folder " + name);
    soloButton_.setTitle("Solo folder " + name);
    const auto* outer = synth::mutingFolderOf(doc_, folder); // an outer folder's M rings this one's
    const bool byOuter = showMuteState(muteButton_, folder.muted, outer != nullptr ? outer->name : "");
    muteButton_.setTooltip(byOuter ? mutedByFolderTooltip(outer->name) : "Mute every track in " + name);
    soloButton_.setToggleState(folder.soloed, juce::dontSendNotification);
    colourSwatch_.setVisible(true);
    muteButton_.setVisible(true);
    soloButton_.setVisible(true);
    foldArrow_.setVisible(true);
}

TrackFreezeButton& TimelineTrackHeaderComponent::getFreezeButton() noexcept { return *freezeButton_; }

} // namespace synth::ui
