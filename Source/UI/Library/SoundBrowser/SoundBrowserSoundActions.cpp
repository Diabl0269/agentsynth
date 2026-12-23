// SoundBrowserSoundActions.cpp -- a sound row's right-click menu (Show in Finder, Copy path, favourite, preview) and
// the two ways anything in this view reaches the user's desktop: the file manager and the clipboard.
#include "SoundBrowser/SoundPreviewPlayer.h"
#include "TestMode/AutomationHiding.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Library/SoundBrowser/SoundBrowserComponent.h"
#include "UI/Library/SoundBrowser/SoundBrowserText.h"

namespace synth::ui {

using synth::soundbrowser::SoundKind;

namespace {
void announceSoundAction(const juce::String& text) {
    juce::AccessibilityHandler::postAnnouncement(text, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

void addSoundItem(juce::PopupMenu& menu, SoundBrowserComponent::SoundAction action, const juce::String& text,
                  bool enabled = true, const juce::String& keyText = {}) {
    juce::PopupMenu::Item item(text);
    item.itemID = (int)action + 1;
    item.isEnabled = enabled;
    item.shortcutKeyDescription = keyText;
    menu.addItem(std::move(item));
}
} // namespace

juce::PopupMenu SoundBrowserComponent::buildSoundMenu(int rowIndex) const {
    return makeSoundMenu(rowIndex, previewPlayer_ != nullptr && previewPlayer_->isPlaying());
}

juce::PopupMenu SoundBrowserComponent::makeSoundMenu(int rowIndex, bool previewing) const {
    juce::PopupMenu menu;
    if (rowIndex < 0 || rowIndex >= (int)rows_.size() || rows_[(size_t)rowIndex].kind != RowKind::Sound)
        return menu;
    const auto& entry = *rows_[(size_t)rowIndex].entry;
    const bool missing = !juce::File(entry.path).existsAsFile();
    addSoundItem(menu, SoundAction::ShowInFinder, "Show in " + fileManagerName() + (missing ? " (file not found)" : ""),
                 !missing);
    addSoundItem(menu, SoundAction::CopyPath, "Copy path");
    menu.addSeparator();
    addSoundItem(menu, SoundAction::ToggleFavourite,
                 lists_.isFavourite(entry.path) ? "Remove from favourites" : "Add to favourites", true, "F");
    const bool playable = previewPlayer_ != nullptr && !missing && entry.kind != SoundKind::Instrument;
    addSoundItem(menu, SoundAction::TogglePreview, previewing ? "Stop preview" : "Play preview", playable,
                 previewKeyText());
    return menu;
}

int SoundBrowserComponent::soundRowOfPath(const juce::String& path) const {
    for (int i = 0; i < (int)rows_.size(); ++i)
        if (rows_[(size_t)i].kind == RowKind::Sound && rows_[(size_t)i].entry->path == path)
            return i;
    return -1;
}

// The list can be rebuilt while the menu is up (a scan lands), so the pick finds its row again by path.
// A right-click (no anchor) has just selected the row, so with Auto-play on its sound is starting: the player only
// reports it once the file is decoded, and the item must already offer to stop it.
void SoundBrowserComponent::showSoundMenu(int rowIndex, std::optional<juce::Rectangle<int>> anchor) {
    const bool previewing =
        previewPlayer_ != nullptr && (previewPlayer_->isPlaying() || (!anchor && footer_.isAutoPlay()));
    auto menu = makeSoundMenu(rowIndex, previewing);
    if (menu.getNumItems() == 0)
        return;
    const auto path = rows_[(size_t)rowIndex].entry->path;
    juce::Component::SafePointer<SoundBrowserComponent> safe(this);
    auto pick = [safe, path, previewing](int result) {
        if (safe == nullptr)
            return;
        safe->soundMenuOpen_ = false;
        const int row = safe->soundRowOfPath(path);
        if (result == (int)SoundAction::TogglePreview + 1 && previewing)
            safe->stopPreview(); // what the item said, even while the sound is still being decoded
        else if (result >= 1 && result <= 4 && row >= 0)
            safe->applySoundAction(row, (SoundAction)(result - 1));
    };
    soundMenuOpen_ = true;
    if (soundMenuHook_)
        soundMenuHook_(menu, anchor, pick);
    else
        menu.showMenuAsync(contextMenuOptions(anchor), pick);
}

bool SoundBrowserComponent::applySoundAction(int rowIndex, SoundAction action) {
    if (rowIndex < 0 || rowIndex >= (int)rows_.size() || rows_[(size_t)rowIndex].kind != RowKind::Sound)
        return false;
    const auto path = rows_[(size_t)rowIndex].entry->path;
    const auto name = shownName(rows_[(size_t)rowIndex]);
    const juce::File file(path);
    switch (action) {
    case SoundAction::ShowInFinder:
        if (!file.existsAsFile())
            return false;
        revealFile(file);
        return true;
    case SoundAction::CopyPath:
        copyText(path);
        announceSoundAction("Path copied");
        return true;
    case SoundAction::ToggleFavourite: {
        const bool wasFavourite = lists_.isFavourite(path);
        selected_ = rowIndex;
        toggleSelectedFavourite();
        announceSoundAction(
            (wasFavourite ? "Removed " + name + " from favourites" : "Added " + name + " to favourites"));
        return true;
    }
    case SoundAction::TogglePreview:
        if (previewPlayer_ == nullptr || !file.existsAsFile() ||
            rows_[(size_t)rowIndex].entry->kind == SoundKind::Instrument)
            return false;
        if (selected_ != rowIndex)
            selectRow(rowIndex);
        return togglePreview();
    }
    return false;
}

void SoundBrowserComponent::revealFile(const juce::File& file) {
    if (reveal_)
        reveal_(file);
    else if (synth::testmode::isAutomationRun())
        lastRevealedPath_ = file.getFullPathName();
    else
        file.revealToUser();
}

void SoundBrowserComponent::copyText(const juce::String& text) {
    if (clipboard_)
        clipboard_(text);
    else if (synth::testmode::isAutomationRun())
        lastCopiedText_ = text;
    else
        juce::SystemClipboard::copyTextToClipboard(text);
}

} // namespace synth::ui
