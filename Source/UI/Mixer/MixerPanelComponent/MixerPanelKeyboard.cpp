// Concern: MixerPanelComponent's keyboard dispatch (Left/Right column walk, Down into the rows,
// Shift+Up/Down fader nudge, Enter select-on-canvas, the rebindable M/S/R actions) and the focus-outline
// painting/visual sync that goes with it. MixerPanelComponent.h's own class comment explains why
// the panel, not a per-column leaf, is the single focusable region root (the keyboard-focus trap
// docs/control/shortcuts.md documents: a focused Slider/TextButton eats the very keys this file resolves).
#include "MixerPanelComponent.h"

#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/FocusRegion.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Layout/RenameKey.h"
#include "UI/Layout/SearchPillField.h"
#include "UI/Layout/SurfacePress.h"
#include "UI/Mixer/MixerColumnComponent.h"
#include "UI/Mixer/MixerSendList.h"
#include "UI/Mixer/MixerTrackSelectionHost.h"
#include "UI/Timeline/DeleteTrackKey.h"

namespace synth::ui {

namespace {
// The header name label inside a column (any depth), or null.
juce::Component* findHeaderNameLabel(juce::Component& column) {
    for (auto* child : column.getChildren()) {
        if (child->getComponentID() == "mixerColumnHeaderName")
            return child;
        if (auto* found = findHeaderNameLabel(*child))
            return found;
    }
    return nullptr;
}
} // namespace

bool MixerPanelComponent::matchesAction(const juce::KeyPress& key, const juce::String& actionId,
                                        const juce::KeyPress& fallback) const {
    if (shortcuts_ == nullptr)
        return key == fallback;
    return ShortcutManager::keyPressMatches(shortcuts_->getBinding(actionId), key);
}

// A strip's own control that holds the keys (a bypass button, the colour dot) draws its own ring and the strip draws
// none (isKeyboardAwayNow). A strip key it lets bubble acts on the focused strip, so the panel takes the keys back:
// the ring then shows on what the key acted on. A text field keeps them (the key was an edit shortcut there).
bool MixerPanelComponent::keyPressed(const juce::KeyPress& key) {
    auto* from = juce::Component::getCurrentlyFocusedComponent();
    const bool fromStripControl =
        from != nullptr && from != this && columnIndexOf(from) >= 0 && dynamic_cast<juce::TextEditor*>(from) == nullptr;
    if (!handlePanelKey(key))
        return false;
    if (fromStripControl && juce::Component::getCurrentlyFocusedComponent() == from && isShowing())
        grabKeyboardFocus();
    return true;
}

// Tab and Shift+Tab treat the top bar as one stop of the region cycle: Tab on the panel root puts the ring on it (the
// arrows move inside), the next Tab leaves for the next region, Shift+Tab from the ring returns to the root and from
// the root leaves backwards. A key on a strip's control or the filter field is the region cycle's.
bool MixerPanelComponent::handleTopBarTab(const juce::KeyPress& key) {
    const auto forward = focusCycleDirection(key, shortcuts_);
    if (!forward.has_value())
        return false;
    if (topBarRing_.isActive()) {
        topBarRing_.leave();
        return !*forward; // forward: unhandled, so the region cycle moves on; backward: stay on the root
    }
    const bool onRoot = juce::Component::getCurrentlyFocusedComponent() == this && !rowFocus_.has_value();
    return *forward && onRoot && topBarRing_.enter();
}

// Delete must never take a whole track while the keys are on something smaller inside the mixer: a focused row (row
// mode), the top bar's ring, the side pane's list, a text field, or a control belonging to an insert, send or EQ row.
bool MixerPanelComponent::mayDeleteTrackFrom(const juce::Component* focused) const {
    if (rowFocus_.has_value() || topBarRing_.isActive() || zonesPane_.hasKeyboardFocus(true))
        return false;
    if (dynamic_cast<const juce::TextEditor*>(focused) != nullptr)
        return false;
    for (auto* c = focused; c != nullptr && c != this; c = c->getParentComponent())
        if (dynamic_cast<const MixerInsertList*>(c) != nullptr || dynamic_cast<const MixerSendList*>(c) != nullptr)
            return false;
    for (const auto& entry : columnEntries_)
        if (entry.kind == ColumnEntry::Kind::Strip && entry.component != nullptr &&
            focused == &static_cast<MixerColumnComponent*>(entry.component)->getEqBypassButton())
            return false;
    return true;
}

bool MixerPanelComponent::enterTopBar() {
    if (!topBarRing_.enter())
        return false;
    if (zonesPane_.hasKeyboardFocus(true)) // the ring's keys come to the panel root, so the panel takes the keys
        grabKeyboardFocus();
    exitRows();
    return true;
}

bool MixerPanelComponent::handlePanelKey(const juce::KeyPress& key) {
    if (topBarRing_.handleKey(key))
        return true;
    if (handleTopBarTab(key))
        return true;
    // Before the arrows and the row keys: the default chord shares Up's key code, and it works from row mode too.
    if (matchesAction(key, "mixerFocusTopBar",
                      juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::commandModifier, 0)))
        return enterTopBar();
    if (rowFocus_.has_value() && handleRowKey(key))
        return true;
    if (key == juce::KeyPress(juce::KeyPress::escapeKey) && collapseMultiSelection())
        return true;
    // A Cmd, Ctrl or Alt arrow is another action's chord (Focus Transport Bar is Cmd+Shift+Up), so it bubbles on.
    // Before the arrows: the default pan chords are Option+Shift+Left / Option+Shift+Right.
    constexpr int kPanMods = juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier;
    if (matchesAction(key, "mixerPanLeft", juce::KeyPress(juce::KeyPress::leftKey, kPanMods, 0)))
        return panFocused(-kPanStep);
    if (matchesAction(key, "mixerPanRight", juce::KeyPress(juce::KeyPress::rightKey, kPanMods, 0)))
        return panFocused(kPanStep);
    // Shift+Left / Shift+Right extend the strip selection across the strips, as Shift+Up / Shift+Down do on the
    // timeline's rows (a fixed chord like Option+arrows below; pan took Option+Shift+arrows for it). A column with
    // no single track of its own lets the key bubble.
    if (key.getModifiers() == juce::ModifierKeys(juce::ModifierKeys::shiftModifier) &&
        (key.isKeyCode(juce::KeyPress::leftKey) || key.isKeyCode(juce::KeyPress::rightKey)) &&
        extendStripSelection(key.isKeyCode(juce::KeyPress::leftKey) ? -1 : 1))
        return true;
    if (matchesAction(key, "mixerToggleChannelHidden", juce::KeyPress('h', juce::ModifierKeys::noModifiers, 0)))
        return hideFocusedChannel();
    if (matchesAction(key, "mixerToggleChannelLink", juce::KeyPress('g', juce::ModifierKeys::noModifiers, 0)))
        return toggleFocusedLink();
    if (const float delta = faderNudgeFor(key); delta != 0.0f)
        return nudgeFocusedFader(delta);
    // Rebindable, Mixer category: into the focused column's insert, send, EQ and Output rows (Down by default; with
    // nothing to enter it is left unhandled). See MixerPanelRowKeyboard.cpp.
    if (matchesAction(key, "mixerEnterRows",
                      juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::noModifiers, 0)))
        return enterRows();
    const auto mods = key.getModifiers();
    const bool arrowIsOurs = !mods.isCommandDown() && !mods.isCtrlDown() && !mods.isAltDown();
    if (arrowIsOurs && key.isKeyCode(juce::KeyPress::leftKey))
        return moveFocus(-1);
    if (arrowIsOurs && key.isKeyCode(juce::KeyPress::rightKey))
        return moveFocus(1);
    // Down leaves the top bar for a strip, so a plain Up on a strip goes back (Cmd+Up works from anywhere in the
    // mixer).
    if (!mods.isAnyModifierKeyDown() && key.isKeyCode(juce::KeyPress::upKey) && focusedColumnIndex_ >= 0) {
        enterTopBar();
        return true; // with an empty bar the key still stays here
    }
    if (key.isKeyCode(juce::KeyPress::returnKey))
        return selectFocusedOnCanvas();

    // The Rename key (F2 / Option+R) renames the focused column's name in place; a text editor keeps its own keys.
    if (isRenameKeyPress(shortcuts_, key) && !isTextEditorFocused())
        return renameFocusedColumn();
    // Backspace or Delete deletes the selected strips' tracks, only while the strip itself holds the keys
    // (mayDeleteTrackFrom). Cmd+Space puts the focused strip's track in or out of the selection, Option+Left /
    // Option+Right move the set one place (fixed chords like the timeline's Alt+= / Alt+- row-height keys); a column
    // with no single track lets them bubble. MixerPanelTrackSelection.cpp.
    if (isDeleteTrackKey(shortcuts_, key) && mayDeleteTrackFrom(juce::Component::getCurrentlyFocusedComponent()) &&
        deleteFocusedTracks())
        return true;
    if (key == juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys::commandModifier, 0) &&
        toggleFocusedTrackSelection())
        return true;
    if (mods.isAltDown() && !mods.isCommandDown() && !mods.isCtrlDown() && !mods.isShiftDown() &&
        (key.isKeyCode(juce::KeyPress::leftKey) || key.isKeyCode(juce::KeyPress::rightKey)))
        return moveSelectedStrips(key.isKeyCode(juce::KeyPress::leftKey) ? -1 : 1);
    // The track row's own Duplicate action id (Cmd+D by default), so one rebind covers both; it copies the
    // focused strip's track, and a column with no single track lets the key bubble.
    if (matchesAction(key, "timelineDuplicateFocusedTrack",
                      juce::KeyPress('d', juce::ModifierKeys::commandModifier, 0)))
        return duplicateFocusedTrack();

    // Rebindable, Timeline category -- the SAME action ids the timeline track-header row already
    // binds (TimelineTrackHeaderComponent::matchesAction), deliberately: a new id would not
    // inherit a user's existing rebind (plan (b)).
    if (matchesAction(key, "timelineMuteFocusedTrack", juce::KeyPress('m', juce::ModifierKeys::noModifiers, 0)))
        return toggleFocusedMuted();
    if (matchesAction(key, "timelineSoloFocusedTrack", juce::KeyPress('s', juce::ModifierKeys::noModifiers, 0)))
        return toggleFocusedSoloed();
    if (matchesAction(key, "timelineArmFocusedTrack", juce::KeyPress('r', juce::ModifierKeys::noModifiers, 0)))
        return armFocusedTrack();

    // Rebindable, Mixer category: the focused column's EQ window and colour picker.
    if (matchesAction(key, "mixerOpenEq", juce::KeyPress('e', juce::ModifierKeys::noModifiers, 0)))
        return openFocusedEq();
    if (matchesAction(key, "mixerToggleEqBypass", juce::KeyPress('b', juce::ModifierKeys::shiftModifier, 0)))
        return toggleFocusedEqBypass();
    if (matchesAction(key, "mixerOpenColour", juce::KeyPress('c', juce::ModifierKeys::noModifiers, 0)))
        return openFocusedColour();

    if (matchesAction(key, "mixerResetLoudness", juce::KeyPress('u', juce::ModifierKeys::ctrlModifier, 0)))
        return resetWholeSongLoudness();

    // Rebindable, Mixer category: the toolbar's Inserts / Sends / EQ toggles, through the same
    // MixerSectionLayout::toggleHidden a click calls, so a key and a click can never diverge.
    for (const auto section : {MixerSection::Inserts, MixerSection::Sends, MixerSection::Eq})
        if (matchesAction(key, sectionToggleActionId(section), defaultSectionToggleKey(section))) {
            sectionLayout_.toggleHidden(section);
            return true; // onSectionGeometryChanged() has already re-checked the row focus
        }

    return false;
}

bool MixerPanelComponent::showContextMenuForKeyboardFocus() {
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size())
        return false;
    // A focused insert row opens its own menu (a split's "Add before/after all paths", a module's "Add after"), the
    // way a right-click on the row does; no row focused, or any other row, keeps the channel menu.
    if (rowFocus_.has_value() && rowFocus_->kind == MixerRowKind::Insert)
        if (auto* inserts = focusedInsertList();
            inserts != nullptr && inserts->showMenuForKeyboardRow(rowFocus_->index))
            return true;
    const auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    showChannelMenu(entry.channelId, entry.component->getScreenBounds());
    return true;
}

juce::String MixerPanelComponent::sectionToggleActionId(MixerSection section) {
    switch (section) {
    case MixerSection::Inserts:
        return "mixerToggleInserts";
    case MixerSection::Sends:
        return "mixerToggleSends";
    case MixerSection::Eq:
        break;
    }
    return "mixerToggleEq";
}

// Only used without a ShortcutManager (tests): the macOS default, see ShortcutManager's table.
juce::KeyPress MixerPanelComponent::defaultSectionToggleKey(MixerSection section) {
    const juce::juce_wchar letter = section == MixerSection::Inserts ? 'i' : section == MixerSection::Sends ? 's' : 'e';
    return juce::KeyPress(letter, juce::ModifierKeys::ctrlModifier, 0);
}

juce::String MixerPanelComponent::sectionToggleShortcutText(MixerSection section) const {
    if (shortcuts_ == nullptr)
        return {};
    return ShortcutManager::keyPressToDisplayString(shortcuts_->getBinding(sectionToggleActionId(section)));
}

bool MixerPanelComponent::moveFocus(int direction) {
    const int count = (int)columnEntries_.size();
    if (count == 0)
        return false;
    // From nothing focused, either direction seeds column 0 (plan (a): "from -1, Right lands on
    // column 0" -- Left mirrors it rather than leaving the key unclaimed). Otherwise clamp at
    // either end, never wrap -- the same rule TimelinePanelComponent::moveFocusedTrack uses.
    // Left of the first strip goes on into the side pane's channel list when it shows; it is the only way in by arrows.
    if (direction < 0 && focusedColumnIndex_ == 0 && zonesPane_.isVisible() && !zonesPane_.getBounds().isEmpty()) {
        zonesPane_.focusList();
        noteKeyboardMoved(); // the list has the keys now: the strip's ring goes
        return true;
    }
    const int newIndex = focusedColumnIndex_ < 0 ? 0 : juce::jlimit(0, count - 1, focusedColumnIndex_ + direction);
    setFocusedColumnIndex(newIndex);
    selectFocusedStripTrack();
    return true;
}

// The fader nudge keys (Shift+Up / Shift+Down by default) move 1 dB; the same chord with Alt added moves 0.1 dB, so a
// rebind carries its fine step along. Zero for any other key.
float MixerPanelComponent::faderNudgeFor(const juce::KeyPress& key) const {
    const auto fallbackFor = [](int code) { return juce::KeyPress(code, juce::ModifierKeys::shiftModifier, 0); };
    const auto mods = key.getModifiers();
    const juce::KeyPress withoutAlt(key.getKeyCode(), mods.withoutFlags(juce::ModifierKeys::altModifier),
                                    key.getTextCharacter());
    for (const auto& [actionId, code, sign] :
         {std::tuple<const char*, int, float>{"mixerNudgeFaderUp", juce::KeyPress::upKey, 1.0f},
          std::tuple<const char*, int, float>{"mixerNudgeFaderDown", juce::KeyPress::downKey, -1.0f}}) {
        if (matchesAction(key, actionId, fallbackFor(code)))
            return sign;
        if (mods.isAltDown() && matchesAction(withoutAlt, actionId, fallbackFor(code)))
            return sign * 0.1f;
    }
    return 0.0f;
}

bool MixerPanelComponent::nudgeFocusedFader(float deltaDb) {
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size())
        return false;
    auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    if (entry.kind == ColumnEntry::Kind::Strip)
        return static_cast<MixerColumnComponent*>(entry.component)->nudgeFader(deltaDb);
    if (entry.kind == ColumnEntry::Kind::Master)
        return static_cast<MixerMasterColumn*>(entry.component)->nudgeFader(deltaDb);
    return false; // Direct has no fader of its own.
}

bool MixerPanelComponent::selectFocusedOnCanvas() {
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size())
        return false;
    const auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    if (entry.kind == ColumnEntry::Kind::Direct || entry.uuid.isEmpty())
        return false; // Direct boxes no macro/node -- nothing to select.
    selectOnCanvas(entry.uuid);
    return true;
}

// The column holding keyboard focus: the one whose component contains the focused widget (a click lands focus on a
// colour dot, fader or button inside a column, which never moves focusedColumnIndex_), else the arrow-key column.
int MixerPanelComponent::columnIndexContaining(const juce::Component* focused) const {
    const int index = columnIndexOf(focused);
    return index >= 0 ? index : focusedColumnIndex_;
}

int MixerPanelComponent::columnIndexOf(const juce::Component* c) const {
    for (; c != nullptr && c != this; c = c->getParentComponent())
        for (size_t i = 0; i < columnEntries_.size(); ++i)
            if (columnEntries_[i].component == c)
                return (int)i;
    return -1;
}

// No scroll: the column is under the pointer already. A pressed control that takes the keyboard itself (the rename
// editor, the colour dot) keeps it and draws its own ring, so the strip draws none. Anything else
// (a fader, a knob, a row, the strip itself) hands the keyboard to the panel, so the column's keys work at
// once: left alone, JUCE would give it to the column's first focusable child, the colour dot. The ring is
// read back from where the keys really are, never set by the press, and shows from the next key on (FocusVisible.h).
void MixerPanelComponent::focusColumnFromClick(const juce::MouseEvent& e) {
    const int index = columnIndexOf(e.eventComponent);
    if (index < 0) {
        if (!e.mods.isCommandDown() && !e.mods.isShiftDown() && !e.mods.isPopupMenu() &&
            isEmptyMixerSpace(e.eventComponent))
            dropTrackSelection();
        return;
    }
    if (index != focusedColumnIndex_) {
        exitRows();
        focusedColumnIndex_ = index;
        grabAccessibilityFocusForFocusedColumn();
    }
    // A press on the column itself (any spot that is not a control: header, name, meter, empty space) gives the panel
    // the keys even when the part under it wants them (the name label, for its rename).
    const auto& pressed = columnEntries_[(size_t)index];
    const auto* strip = pressed.kind == ColumnEntry::Kind::Strip
                            ? dynamic_cast<const MixerColumnComponent*>(pressed.component)
                            : nullptr;
    const bool onSurface = strip != nullptr
                               ? strip->isSelectionSurface(e.eventComponent, e.getPosition())
                               : pressSelectsSurface(*pressed.component, e.eventComponent, e.getPosition());
    // An insert or send list has already taken the keys for its row (pressRow), and may have opened a picker since:
    // taking them again would steal them from it. A press on a row's own button or knob does the same here.
    auto* pressedOn = e.eventComponent;
    const auto isRowList = [](juce::Component* c) {
        return dynamic_cast<MixerInsertList*>(c) != nullptr || dynamic_cast<MixerSendList*>(c) != nullptr;
    };
    if (pressedOn != nullptr && isRowList(pressedOn->getParentComponent()))
        pressRowOfControl(*pressedOn);
    else if (!isRowList(pressedOn) && (onSurface || pressedOn == nullptr || !pressedOn->getWantsKeyboardFocus()))
        grabKeyboardFocus();
    pressPartRow(e);
    keyboardAway_ = isKeyboardAwayNow();
    syncFocusVisuals();
    repaint();
    // On a strip such a press is a press on its track: the timeline row's selection rules. A plain press on a control
    // selects a strip outside the selection too, before the control acts; inside it, or with Cmd or Shift, the
    // selection stays as it is.
    if (strip != nullptr && onSurface)
        selectFromStripPress(e, index);
    else if (strip != nullptr && !e.mods.isCommandDown() && !e.mods.isShiftDown())
        claimTrackSelection(pressed.feedingTracks.size() == 1 ? pressed.feedingTracks.front() : synth::TrackId{});
}

// The copy's column arrives through the rebuild; focus stays on this strip (resolveFocusAfterRebuild matches it by
// uuid), so pressing it again copies the same track again.
bool MixerPanelComponent::duplicateFocusedTrack() {
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size() || !onDuplicateTrack)
        return false;
    const auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    if (entry.kind != ColumnEntry::Kind::Strip || entry.feedingTracks.size() != 1)
        return false;
    const auto track = entry.feedingTracks.front();
    onDuplicateTrack(track);
    return true;
}

bool MixerPanelComponent::isFocusedColumnOutlineShownForTest() const {
    return focusMarksShown() && !isKeyboardAwayNow() && focusedColumnIndex_ >= 0 &&
           focusedColumnIndex_ < (int)columnEntries_.size();
}

void MixerPanelComponent::fillFocusedColumnState(juce::DynamicObject& into) const {
    const bool shown = !keyboardAway_ && juce::isPositiveAndBelow(focusedColumnIndex_, (int)columnEntries_.size());
    into.setProperty("focusedColumn",
                     shown ? columnEntries_[(size_t)focusedColumnIndex_].component->getTitle() : juce::String());
    // Whether that column draws its ring: not after a mouse press, until the next key.
    into.setProperty("focusRingShown", isFocusedColumnOutlineShownForTest());
    // The row the keys are on (empty in column mode): its index and the text a screen reader reads for it.
    const bool inRows = shown && rowFocus_.has_value();
    into.setProperty("focusedRow", inRows ? getDescription() : juce::String());
    into.setProperty("focusedRowIndex", inRows ? rowFocus_->index : -1);
    // The rows selected together (0 when only the focused one is), and the first of them.
    const auto selectedRows = inRows ? selectedRowRange() : std::nullopt;
    into.setProperty("selectedRowCount", selectedRows ? selectedRows->second - selectedRows->first + 1 : 0);
    into.setProperty("selectedRowFirst", selectedRows ? selectedRows->first : -1);
    // The side pane's list holds the keys (Left from the first strip): the channel its cursor is on.
    into.setProperty("zonesCursor", zonesPane_.getKeyboardCursorName());
    // The columns of each zone in the order they are laid out, by title (the pinned groups' saved order shows here).
    juce::StringArray zoneNames[3];
    for (const auto& entry : columnEntries_)
        if (entry.component != nullptr)
            zoneNames[(int)entry.zone].add(entry.component->getTitle());
    into.setProperty("zoneLeft", zoneNames[(int)synth::MixerZone::Left].joinIntoString(","));
    into.setProperty("zoneRight", zoneNames[(int)synth::MixerZone::Right].joinIntoString(","));
    // The strips washed as selected, and the one whose restore outline (after an undo) is drawn now, by title.
    juce::StringArray washed, outlined;
    for (const auto& entry : columnEntries_) {
        if (entry.kind != ColumnEntry::Kind::Strip || entry.component == nullptr)
            continue;
        if (static_cast<const MixerColumnComponent*>(entry.component)->isTrackSelectedForTest())
            washed.add(entry.component->getTitle());
        if (columnMotion_.outlineAlphaFor(entry.channelId) > 0.0f)
            outlined.add(entry.component->getTitle());
    }
    into.setProperty("selectedStrips", washed.joinIntoString(","));
    into.setProperty("outlinedStrip", outlined.joinIntoString(","));
    // Where each column's header name starts, in its column, as "title:x" in column order: every column kind (strip,
    // bus, Direct, Master) holds the dot's slot, so the x is the same on all of them.
    juce::StringArray nameXs;
    for (const auto& entry : columnEntries_)
        if (entry.component != nullptr)
            if (auto* name = findHeaderNameLabel(*entry.component))
                nameXs.add(entry.component->getTitle() + ":" +
                           juce::String(entry.component->getLocalPoint(name, juce::Point<int>()).x));
    into.setProperty("headerNameX", nameXs.joinIntoString(","));
}

// Direct and Master have no name to edit, so the key falls through there.
bool MixerPanelComponent::renameFocusedColumn() {
    const int index = columnIndexContaining(juce::Component::getCurrentlyFocusedComponent());
    if (index < 0 || index >= (int)columnEntries_.size())
        return false;
    const auto& entry = columnEntries_[(size_t)index];
    return entry.kind == ColumnEntry::Kind::Strip &&
           static_cast<MixerColumnComponent*>(entry.component)->beginHeaderRename();
}

bool MixerPanelComponent::toggleFocusedMuted() {
    const juce::ScopedValueSetter<bool> fromKey(switchFromKey_, true);
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size())
        return false;
    auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    if (entry.kind == ColumnEntry::Kind::Strip) {
        static_cast<MixerColumnComponent*>(entry.component)->toggleMuted();
        return true;
    }
    if (entry.kind == ColumnEntry::Kind::Master) {
        static_cast<MixerMasterColumn*>(entry.component)->toggleMuted();
        return true;
    }
    return false; // Direct has no mute of its own.
}

bool MixerPanelComponent::toggleFocusedSoloed() {
    const juce::ScopedValueSetter<bool> fromKey(switchFromKey_, true);
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size())
        return false;
    auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    if (entry.kind != ColumnEntry::Kind::Strip)
        return false; // Master/Direct have no solo button (docs/mixer/panel.md#what-the-mixer-shows).
    static_cast<MixerColumnComponent*>(entry.component)->toggleSoloed();
    return true;
}

bool MixerPanelComponent::armFocusedTrack() {
    const juce::ScopedValueSetter<bool> fromKey(switchFromKey_, true);
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size())
        return false;
    const auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    if (entry.kind != ColumnEntry::Kind::Strip || !entry.linkedToTrack || entry.feedingTracks.empty())
        return false;
    if (!onArmTrack)
        return false;
    switchOnSelection(entry.component, TrackSwitch::Arm,
                      [this, track = entry.feedingTracks.front()] { onArmTrack(track); });
    return true;
}

// A strip's pan; Direct has no pan and Master's is its pan law, so the key bubbles there.
bool MixerPanelComponent::panFocused(float delta) {
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size())
        return false;
    const auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    return entry.kind == ColumnEntry::Kind::Strip &&
           static_cast<MixerColumnComponent*>(entry.component)->nudgePan(delta);
}

// Hides the focused column (Master cannot be hidden) and hands the focus to its right-hand neighbour, or the left one
// at the end, so the keys keep working; the side pane's eye or its H shows the channel again.
bool MixerPanelComponent::hideFocusedChannel() {
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size())
        return false;
    const auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    if (entry.kind == ColumnEntry::Kind::Master || entry.channelId.isEmpty())
        return false;
    const int neighbour =
        focusedColumnIndex_ + 1 < (int)columnEntries_.size() ? focusedColumnIndex_ + 1 : focusedColumnIndex_ - 1;
    if (neighbour >= 0)
        focusFallback_ = FocusIdentity{columnEntries_[(size_t)neighbour].kind, columnEntries_[(size_t)neighbour].uuid};
    setChannelHidden(entry.channelId, true);
    return true;
}

void MixerPanelComponent::resolveFocusAfterRebuild(bool hadFocus, ColumnEntry::Kind previousKind,
                                                   const juce::String& previousUuid) {
    const auto fallback = std::exchange(focusFallback_, std::nullopt);
    if (!hadFocus)
        return;
    for (size_t i = 0; i < columnEntries_.size(); ++i) {
        const auto& entry = columnEntries_[i];
        if (entry.kind != previousKind)
            continue;
        // Direct carries no uuid (there is only ever one) -- kind alone is identity for it;
        // Strip/Master match by their stable node uuid.
        if (previousKind == ColumnEntry::Kind::Direct || entry.uuid == previousUuid) {
            focusedColumnIndex_ = (int)i;
            return;
        }
    }
    // The previously-focused column is gone: focus clears, never silently reattaching to whatever now sits at the old
    // index, unless the panel itself named where it goes (the hide key's neighbour).
    focusedColumnIndex_ = -1;
    if (!fallback.has_value())
        return;
    for (size_t i = 0; i < columnEntries_.size(); ++i)
        if (columnEntries_[i].kind == fallback->kind &&
            (fallback->kind == ColumnEntry::Kind::Direct || columnEntries_[i].uuid == fallback->uuid)) {
            focusedColumnIndex_ = (int)i;
            return;
        }
}

void MixerPanelComponent::setFocusedColumnIndex(int index) {
    if (focusedColumnIndex_ == index)
        return;
    focusedColumnIndex_ = index;
    syncFocusVisuals();
    revealFocusedColumn();
    grabAccessibilityFocusForFocusedColumn();
    repaint(); // globalFocusChanged never fires for this -- it isn't real OS focus movement.
}

juce::Component* MixerPanelComponent::getAccessibilityFocusTargetForTest() const {
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size())
        return nullptr;
    const auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    switch (entry.kind) {
    case ColumnEntry::Kind::Strip:
        return &static_cast<MixerColumnComponent*>(entry.component)->getAccessibilityFocusTargetForTest();
    case ColumnEntry::Kind::Master:
        return &static_cast<MixerMasterColumn*>(entry.component)->getAccessibilityFocusTargetForTest();
    case ColumnEntry::Kind::Direct:
        return &static_cast<MixerDirectColumn*>(entry.component)->getAccessibilityFocusTargetForTest();
    }
    return nullptr;
}

void MixerPanelComponent::grabAccessibilityFocusForFocusedColumn() {
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size())
        return;
    auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    switch (entry.kind) {
    case ColumnEntry::Kind::Strip:
        static_cast<MixerColumnComponent*>(entry.component)->grabAccessibilityFocus();
        return;
    case ColumnEntry::Kind::Master:
        static_cast<MixerMasterColumn*>(entry.component)->grabAccessibilityFocus();
        return;
    case ColumnEntry::Kind::Direct:
        static_cast<MixerDirectColumn*>(entry.component)->grabAccessibilityFocus();
        return;
    }
}

void MixerPanelComponent::syncFocusVisuals() {
    if (focusedColumnIndex_ >= 0 && focusedColumnIndex_ < (int)columnEntries_.size())
        lastFocusedStrip_ = columnEntries_[(size_t)focusedColumnIndex_].uuid;
    for (size_t i = 0; i < columnEntries_.size(); ++i) {
        const bool focused = (int)i == focusedColumnIndex_ && !keyboardAway_;
        auto& entry = columnEntries_[i];
        if (entry.component == nullptr)
            continue;
        switch (entry.kind) {
        case ColumnEntry::Kind::Strip:
            static_cast<MixerColumnComponent*>(entry.component)->setKeyboardFocused(focused);
            break;
        case ColumnEntry::Kind::Direct:
            static_cast<MixerDirectColumn*>(entry.component)->setKeyboardFocused(focused);
            break;
        case ColumnEntry::Kind::Master:
            static_cast<MixerMasterColumn*>(entry.component)->setKeyboardFocused(focused);
            break;
        }
    }
    syncRowVisuals();
}

void MixerPanelComponent::revealFocusedColumn() {
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size())
        return;
    // Same viewport math revealColumn() uses for the channel-chip reveal.
    scrollToColumn(columnEntries_[(size_t)focusedColumnIndex_]);
}

void MixerPanelComponent::paintOverChildren(juce::Graphics& g) {
    // The REGION root's own outline (real OS keyboard focus, the shared focus-outline language) --
    // distinct from each column's own keyboardFocused_ outline (syncFocusVisuals above), which
    // tracks focusedColumnIndex_ instead since real hasKeyboardFocus() is always false headless
    // with no native peer (same accepted gap TimelineTrackFocusTests documents). The two may
    // co-paint, same as a region root and a focused row elsewhere in this app.
    synth::ui::paintFocusRegionOutline(*this, g);
    // No event can leave a ring that lies: a paint that finds the keys elsewhere takes the ring down (and repaints).
    if (isKeyboardAwayNow() != keyboardAway_)
        noteKeyboardMoved();
    paintRowFocusRing(g);
    topBarRing_.paintRing(g);
    paintDragBubble(g);
}

// Reading order: the toolbar (side pane, Inserts, Sends, EQ, Reset Meters, Add Bus, dock back), then the zones pane's
// filter and chips (hidden with the pane), then the master column's pan law. The ring skips what is not showing.
std::vector<juce::Component*> MixerPanelComponent::topBarStops() {
    auto stops = toolbar_.getKeyStops();
    stops.push_back(&zonesPane_.getFilterField());
    for (auto chip : {MixerZonesPane::Chip::All, MixerZonesPane::Chip::Tracks, MixerZonesPane::Chip::Buses})
        stops.push_back(&zonesPane_.getChip(chip));
    if (masterColumn_ != nullptr)
        stops.push_back(&masterColumn_->getPanLawButton());
    return stops;
}

} // namespace synth::ui
