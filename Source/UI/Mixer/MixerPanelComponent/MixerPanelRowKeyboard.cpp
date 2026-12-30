// Concern: MixerPanelComponent's keyboard walk through a column's insert, send, EQ and loudness rows -- entering
// them, stepping, nudging a send level, removing a row, opening it, leaving -- plus the focused row's
// ring and its screen-reader text. Row focus is state of the panel (like focusedColumnIndex_), never
// real focus on a child, so the panel stays the mixer's single focusable leaf.
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "MixerPanelComponent.h"

#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Mixer/MixerColumnComponent.h"
#include "UI/Mixer/MixerLoudnessReadouts.h"
#include "UI/Mixer/MixerSendList.h"
#include "UI/ModuleViews/AllEqs/AllEqsHost.h"
#include <algorithm>
#include <utility>

namespace synth::ui {

namespace {
constexpr float kLevelStepDb = 1.0f;
constexpr float kFineLevelStepDb = 0.1f;
constexpr float kRowRingRadius = 3.0f;
} // namespace

MixerInsertList* MixerPanelComponent::focusedInsertList() const {
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size() ||
        sectionLayout_.isHidden(MixerSection::Inserts))
        return nullptr;
    const auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    if (entry.kind == ColumnEntry::Kind::Strip)
        return &static_cast<MixerColumnComponent*>(entry.component)->getInsertList();
    if (entry.kind == ColumnEntry::Kind::Master)
        return &static_cast<MixerMasterColumn*>(entry.component)->getInsertList();
    return nullptr; // Direct has no rows.
}

MixerSendList* MixerPanelComponent::focusedSendList() const {
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size() ||
        sectionLayout_.isHidden(MixerSection::Sends))
        return nullptr;
    const auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    if (entry.kind != ColumnEntry::Kind::Strip)
        return nullptr; // Master and Direct have no sends.
    return &static_cast<MixerColumnComponent*>(entry.component)->getSendList();
}

// A strip column whose EQ section is shown and holds an EQ curve; Master and Direct have no EQ row.
MixerColumnComponent* MixerPanelComponent::focusedEqColumn() const {
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size() ||
        sectionLayout_.isHidden(MixerSection::Eq))
        return nullptr;
    const auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    if (entry.kind != ColumnEntry::Kind::Strip)
        return nullptr;
    auto* column = static_cast<MixerColumnComponent*>(entry.component);
    return column->getEqNodeUuid().isNotEmpty() ? column : nullptr;
}

// A strip column whose Output chip shows (in the app, never the plugin); it is the strip's last row.
MixerColumnComponent* MixerPanelComponent::focusedOutputColumn() const {
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size())
        return nullptr;
    const auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    if (entry.kind != ColumnEntry::Kind::Strip)
        return nullptr;
    auto* column = static_cast<MixerColumnComponent*>(entry.component);
    return column->hasOutputButton() ? column : nullptr;
}

// Master, while its loudness readouts have room to show.
MixerMasterColumn* MixerPanelComponent::focusedLoudnessColumn() const {
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size())
        return nullptr;
    const auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    if (entry.kind != ColumnEntry::Kind::Master)
        return nullptr;
    auto* master = static_cast<MixerMasterColumn*>(entry.component);
    return master->getLoudnessReadouts().areShown() ? master : nullptr;
}

// Top to bottom as the column draws them: the inserts, the sends, the EQ curve, then the Output chip; on Master the
// inserts, then the two loudness readouts.
std::vector<MixerRowRef> MixerPanelComponent::focusedRows() const {
    std::vector<MixerRowRef> rows;
    if (const auto* inserts = focusedInsertList())
        for (int i = 0; i < inserts->getRowCount(); ++i)
            rows.push_back({MixerRowKind::Insert, i});
    if (const auto* sends = focusedSendList())
        for (int i = 0; i < sends->getRowCount(); ++i)
            rows.push_back({MixerRowKind::Send, i});
    if (focusedEqColumn() != nullptr)
        rows.push_back({MixerRowKind::Eq, 0});
    if (focusedOutputColumn() != nullptr)
        rows.push_back({MixerRowKind::Output, 0});
    if (focusedLoudnessColumn() != nullptr)
        for (int cell = 0; cell < MixerLoudnessReadouts::kNumCells; ++cell)
            rows.push_back({MixerRowKind::Loudness, cell});
    return rows;
}

// Left unhandled (false) with no column focused or nothing to enter, so the key goes on to the window.
bool MixerPanelComponent::enterRows() {
    if (rowFocus_.has_value())
        return false;
    const auto rows = focusedRows();
    if (rows.empty())
        return false;
    setRowFocus(rows.front());
    return true;
}

void MixerPanelComponent::exitRows() {
    if (rowFocus_.has_value())
        setRowFocus(std::nullopt);
}

// Up and Down step rows, Left and Right change a focused send's level or fold and open an insert split, Return
// opens, Delete removes and Esc leaves. Arrow keys on an insert row are swallowed rather than walking columns, which
// would carry the row focus to a different column. Every other key keeps its column-mode meaning.
bool MixerPanelComponent::handleRowKey(const juce::KeyPress& key) {
    const float step = key.getModifiers().isShiftDown() ? kFineLevelStepDb : kLevelStepDb;
    if (key.isKeyCode(juce::KeyPress::escapeKey)) {
        exitRows();
        return true;
    }
    // Before the arrows: a bare Up and an Alt+Up share a key code, and only the bound modifier moves the row.
    if (matchesAction(key, "mixerMoveRowUp", juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::altModifier, 0)))
        return moveFocusedRow(-1);
    if (matchesAction(key, "mixerMoveRowDown",
                      juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::altModifier, 0)))
        return moveFocusedRow(1);
    if (key.getModifiers() == juce::ModifierKeys(juce::ModifierKeys::shiftModifier) &&
        (key.isKeyCode(juce::KeyPress::upKey) || key.isKeyCode(juce::KeyPress::downKey)))
        return extendRowSelection(key.isKeyCode(juce::KeyPress::upKey) ? -1 : 1);
    if (key.isKeyCode(juce::KeyPress::upKey))
        return stepRow(-1);
    if (key.isKeyCode(juce::KeyPress::downKey))
        return stepRow(1);
    const bool onInsert = rowFocus_.has_value() && rowFocus_->kind == MixerRowKind::Insert;
    if (key.isKeyCode(juce::KeyPress::leftKey))
        return onInsert ? foldFocusedRow(false) : nudgeFocusedSend(-step);
    if (key.isKeyCode(juce::KeyPress::rightKey))
        return onInsert ? foldFocusedRow(true) : nudgeFocusedSend(step);
    if (key.isKeyCode(juce::KeyPress::returnKey))
        return openFocusedRow();
    const auto mods = key.getModifiers();
    if ((key.isKeyCode(juce::KeyPress::deleteKey) || key.isKeyCode(juce::KeyPress::backspaceKey)) &&
        !mods.isCommandDown() && !mods.isCtrlDown() && !mods.isAltDown())
        return removeFocusedRow();
    if (matchesAction(key, "mixerToggleRowBypass", juce::KeyPress('b', juce::ModifierKeys::noModifiers, 0)))
        return toggleFocusedRowBypass();
    return false;
}

// Up from the first row goes back to the column (the way Down came in); Down clamps at the last row.
bool MixerPanelComponent::stepRow(int direction) {
    const auto rows = focusedRows();
    const auto at = rowFocus_.has_value() ? std::find(rows.begin(), rows.end(), *rowFocus_) : rows.end();
    if (rows.empty() || at == rows.end() || (at == rows.begin() && direction < 0)) {
        exitRows();
        return true;
    }
    const int index = juce::jlimit(0, (int)rows.size() - 1, (int)(at - rows.begin()) + direction);
    setRowFocus(rows[(size_t)index]);
    return true;
}

bool MixerPanelComponent::nudgeFocusedSend(float deltaDb) {
    if (rowFocus_.has_value() && rowFocus_->kind == MixerRowKind::Send)
        if (auto* sends = focusedSendList()) {
            sends->nudgeLevel(rowFocus_->index, deltaDb);
            refreshRowAccessibility();
        }
    return true;
}

// Like a library section: Right opens a split row, Left folds it, and Left on a row inside a split's paths steps up
// to that split row, so a second Left folds it.
bool MixerPanelComponent::foldFocusedRow(bool open) {
    auto* inserts = focusedInsertList();
    if (inserts == nullptr || !rowFocus_.has_value())
        return true;
    const int row = rowFocus_->index;
    if (inserts->isSplitRow(row))
        inserts->setSplitOpen(row, open);
    else if (const int parent = inserts->getParentSplitRow(row); !open && parent >= 0)
        setRowFocus(MixerRowRef{MixerRowKind::Insert, parent});
    refreshRowAccessibility();
    return true;
}

// The same removal a click on a send's "x" or a menu's Remove makes: one undo step through the list,
// which normally rebuilds the mixer and destroys that list, so nothing may touch it afterwards. A
// branching insert chain is read-only and keeps its rows.
bool MixerPanelComponent::removeFocusedRow() {
    if (!rowFocus_.has_value() || !isListRow(rowFocus_->kind))
        return true; // the EQ is removed as an insert; the output is chosen, never removed
    const auto row = *rowFocus_;
    if (row.kind == MixerRowKind::Send) {
        if (auto* sends = focusedSendList())
            sends->removeRow(row.index);
    } else if (auto* inserts = focusedInsertList(); inserts != nullptr && inserts->isEditable()) {
        inserts->removeRow(row.index);
    }
    reconcileRowFocus();
    return true;
}

// The same toggle a click on the row's bypass button makes: one undo step through the list. The mixer rebuild it
// triggers destroys that list, so nothing may touch it afterwards; reconcileRowFocus() re-derives the row (and so its
// screen-reader text, which now says "bypassed") from the new lists.
bool MixerPanelComponent::toggleFocusedRowBypass() {
    if (!rowFocus_.has_value())
        return true;
    if (rowFocus_->kind == MixerRowKind::Eq)
        return toggleFocusedEqBypass();
    if (!isListRow(rowFocus_->kind))
        return true;
    const auto row = *rowFocus_;
    if (row.kind == MixerRowKind::Send) {
        if (auto* sends = focusedSendList())
            sends->toggleBypassForRow(row.index);
    } else if (auto* inserts = focusedInsertList()) {
        inserts->toggleBypassForRow(row.index);
    }
    reconcileRowFocus();
    refreshRowAccessibility();
    return true;
}

// The focused strip's EQ bypass button, from the column or any of its rows; unhandled with no EQ curve shown. The
// column may be rebuilt by it, so nothing may touch it afterwards.
bool MixerPanelComponent::toggleFocusedEqBypass() {
    auto* column = focusedEqColumn();
    if (column == nullptr)
        return false;
    column->toggleEqBypass();
    reconcileRowFocus();
    refreshRowAccessibility();
    return true;
}

// Moves the focused row, or the selection it is in, one place within its own list and keeps the focus and the selection
// on the same rows: inserts only within their path (the list says where they may go), sends within the sends. One undo
// step through the list, and the rows glide; a move that cannot happen is swallowed rather than walking anything else.
bool MixerPanelComponent::moveFocusedRow(int delta) {
    if (!rowFocus_.has_value() || !isListRow(rowFocus_->kind))
        return true;
    const auto row = *rowFocus_;
    const bool several = selectedRowRange().has_value();
    const int anchor = several ? rowWithKey(row.kind, rowSpan_->anchor) : row.index;
    const int end = several ? rowWithKey(row.kind, rowSpan_->end) : row.index;
    bool moved = false;
    if (row.kind == MixerRowKind::Insert) {
        if (auto* inserts = focusedInsertList())
            moved = inserts->moveRow(row.index, delta);
    } else if (auto* sends = focusedSendList()) {
        moved = sends->stepRow(row.index, delta);
    }
    if (!moved)
        return true;
    if (several)
        setRowSpan(row.kind, anchor + delta, end + delta, row.index + delta);
    else
        setRowFocus(MixerRowRef{row.kind, row.index + delta});
    reconcileRowFocus();
    refreshRowAccessibility();
    return true;
}

// An insert opens the way the EQ thumbnail's click does -- it selects the module's channel on the
// canvas; a split row opens or folds its paths, and "+ Insert" opens the effect picker. The EQ row does what a click on
// the curve does: it selects the EQ on the canvas. The Output row opens its menu beside the chip. A send has nothing to
// open. On Master's whole-song loudness it does what a click on the number does: starts it over.
bool MixerPanelComponent::openFocusedRow() {
    if (rowFocus_.has_value() && rowFocus_->kind == MixerRowKind::Loudness) {
        if (rowFocus_->index == MixerLoudnessReadouts::WholeSong)
            resetWholeSongLoudness();
        return true;
    }
    if (rowFocus_.has_value() && rowFocus_->kind == MixerRowKind::Output) {
        if (auto* column = focusedOutputColumn())
            column->showOutputMenu();
        return true;
    }
    if (rowFocus_.has_value() && rowFocus_->kind == MixerRowKind::Eq) {
        if (auto* column = focusedEqColumn())
            selectOnCanvas(column->getEqNodeUuid());
        return true;
    }
    if (rowFocus_.has_value() && rowFocus_->kind == MixerRowKind::Insert)
        if (auto* inserts = focusedInsertList()) {
            const int row = rowFocus_->index;
            if (row == inserts->getAddRowIndex()) {
                inserts->activateAddRow();
            } else if (inserts->isDryRow(row)) {
                inserts->activateDryRow(row);
            } else if (inserts->isSplitRow(row)) {
                inserts->setSplitOpen(row, !inserts->isSplitOpen(row));
                refreshRowAccessibility();
            } else {
                selectOnCanvas(inserts->getRowUuid(row));
            }
        }
    return true;
}

// Works on the hidden panel too: the number is the engine's, counted with the mixer closed.
bool MixerPanelComponent::resetWholeSongLoudness() {
    if (masterColumn_ == nullptr || !masterColumn_->resetWholeSongLoudness())
        return false;
    refreshRowAccessibility();
    return true;
}

// The focused strip's first Parametric EQ, while the EQ section is shown.
bool MixerPanelComponent::openFocusedEq() {
    if (focusedColumnIndex_ < 0 || focusedColumnIndex_ >= (int)columnEntries_.size() ||
        sectionLayout_.isHidden(MixerSection::Eq))
        return false;
    const auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    if (entry.kind != ColumnEntry::Kind::Strip)
        return false;
    const auto eqNode = static_cast<MixerColumnComponent*>(entry.component)->getEqNodeId();
    if (eqNode == juce::AudioProcessorGraph::NodeID{} || !onOpenEqWindow)
        return false;
    onOpenEqWindow(eqNode);
    return true;
}

void MixerPanelComponent::openEqWindowOnCanvas(juce::AudioProcessorGraph::NodeID nodeId) {
    if (graphEditor_ == nullptr)
        return;
    if (auto* node = graphEditor_->getAudioEngine().getGraph().getNodeForId(nodeId))
        graphEditor_->getCardKeyboard().getAllEqs().showEq(synth::AIStateMapper::ensureNodeUuid(node));
}

void MixerPanelComponent::openAllEqs(juce::Component* opener) {
    if (graphEditor_ == nullptr)
        return;
    if (!isVisible() || columnEntries_.empty())
        rebuild(); // a hidden panel defers its rebuilds, and the selection is read off the columns
    const auto selected = selectedStripIds();
    graphEditor_->getCardKeyboard().getAllEqs().showForChannel(selected.empty() ? lastFocusedStrip_ : selected.front(),
                                                               opener);
}

void MixerPanelComponent::setRowFocus(std::optional<MixerRowRef> row) {
    rowFocus_ = row;
    rowSpan_.reset();
    syncRowVisuals();
    refreshRowAccessibility();
    repaint();
}

// After a rebuild or a section toggle the row the focus names may have gone: clamp it into its
// list, fall back to the other list, or leave row mode when no row remains.
void MixerPanelComponent::reconcileRowFocus() {
    if (!rowFocus_.has_value() || restoreRowSpan())
        return;
    const auto rows = focusedRows();
    if (rows.empty()) {
        setRowFocus(std::nullopt);
        return;
    }
    auto wanted = *rowFocus_;
    if (std::find(rows.begin(), rows.end(), wanted) == rows.end()) {
        const auto sameKind =
            std::count_if(rows.begin(), rows.end(), [&](const MixerRowRef& r) { return r.kind == wanted.kind; });
        wanted = sameKind > 0 ? MixerRowRef{wanted.kind, (int)sameKind - 1} : rows.front();
    }
    setRowFocus(wanted);
}

void MixerPanelComponent::noteRowAdded(ColumnEntry::Kind column, const juce::String& uuid, MixerRowKind kind, int key) {
    pendingAddedRow_ = AddedRow{column, uuid, kind, key};
}

// An add that rebuilt the mixer leaves the keys on the row it made, so Alt+Up and Delete act on it at once; the
// panel takes real focus too, since the picker that made the add has just closed.
void MixerPanelComponent::applyPendingAddedRow() {
    const auto added = std::exchange(pendingAddedRow_, std::nullopt);
    if (!added.has_value() || !isVisible())
        return;
    int column = -1;
    for (size_t i = 0; i < columnEntries_.size(); ++i)
        if (columnEntries_[i].kind == added->column &&
            (added->column == ColumnEntry::Kind::Master || columnEntries_[i].uuid == added->uuid))
            column = (int)i;
    if (column < 0)
        return;
    const auto previousColumn = focusedColumnIndex_;
    focusedColumnIndex_ = column;
    int index = -1;
    if (added->kind == MixerRowKind::Insert) {
        if (const auto* list = focusedInsertList())
            index = list->rowOfNode(juce::AudioProcessorGraph::NodeID((juce::uint32)added->key));
    } else if (const auto* list = focusedSendList()) {
        index = list->rowOfSlot(added->key);
    }
    if (index < 0) {
        focusedColumnIndex_ = previousColumn;
        return;
    }
    if (!hasKeyboardFocus(false))
        grabKeyboardFocus();
    focusedColumnIndex_ = column;
    syncFocusVisuals();
    setRowFocus(MixerRowRef{added->kind, index});
}

// A press on an insert or send row puts the keys on the panel and its ring on the row, before the list opens any
// menu or picker: that pop-up then hands the keys back here, never to the column's first child, the colour dot.
// Row -1 and "+ Insert" leave row mode. `keepSelection` (a right-click, a row's own button) leaves a selection the row
// is in as it is.
void MixerPanelComponent::pressRow(juce::Component& list, MixerRowKind kind, int row, bool keepSelection) {
    const int column = columnIndexOf(&list);
    if (column < 0)
        return;
    if (column != focusedColumnIndex_) {
        exitRows();
        focusedColumnIndex_ = column;
        grabAccessibilityFocusForFocusedColumn();
    }
    if (isShowing())
        grabKeyboardFocus();
    const auto* inserts = dynamic_cast<const MixerInsertList*>(&list);
    if (row < 0 || (inserts != nullptr && row == inserts->getAddRowIndex()))
        exitRows();
    else if (const auto range = selectedRowRange();
             keepSelection && range && rowSpan_->kind == kind && row >= range->first && row <= range->second)
        setRowSpan(kind, rowWithKey(kind, rowSpan_->anchor), rowWithKey(kind, rowSpan_->end), row);
    else
        setRowFocus(MixerRowRef{kind, row});
    noteKeyboardMoved();
    syncFocusVisuals();
}

// A press on a row's own button or knob is a press on that row too; the control is not a list itself.
void MixerPanelComponent::pressRowOfControl(juce::Component& control) {
    auto* parent = control.getParentComponent();
    const auto centre = control.getBounds().getCentre();
    if (auto* inserts = dynamic_cast<MixerInsertList*>(parent))
        pressRow(*inserts, MixerRowKind::Insert, inserts->rowIndexAt(centre), true);
    else if (auto* sends = dynamic_cast<MixerSendList*>(parent))
        pressRow(*sends, MixerRowKind::Send, sends->rowIndexAt(centre), true);
}

// A press on a row that is a single part of the focused column (the EQ curve or its bypass button, the Output chip, a
// loudness number) puts the keys on that row, as pressRow does for a list. A press on any other part of the strip ends
// row mode, so Delete never acts on a row the user has left; the lists themselves have already said which row it is.
void MixerPanelComponent::pressPartRow(const juce::MouseEvent& e) {
    const auto* pressed = e.eventComponent;
    const auto isOn = [pressed](const juce::Component& part) { return pressed == &part || part.isParentOf(pressed); };
    for (const auto* c = pressed; c != nullptr && c != this; c = c->getParentComponent())
        if (dynamic_cast<const MixerInsertList*>(c) != nullptr || dynamic_cast<const MixerSendList*>(c) != nullptr)
            return;
    std::optional<MixerRowRef> row;
    if (auto* eq = focusedEqColumn(); eq != nullptr && (isOn(eq->getEqThumbnail()) || isOn(eq->getEqBypassButton())))
        row = MixerRowRef{MixerRowKind::Eq, 0};
    else if (auto* output = focusedOutputColumn(); output != nullptr && isOn(output->getOutputButton()))
        row = MixerRowRef{MixerRowKind::Output, 0};
    else if (auto* master = focusedLoudnessColumn(); master != nullptr && isOn(master->getLoudnessReadouts()))
        for (int cell = 0; cell < MixerLoudnessReadouts::kNumCells; ++cell)
            if (const auto& readouts = master->getLoudnessReadouts(); readouts.getCellBounds(cell).contains(
                    e.getEventRelativeTo(&master->getLoudnessReadouts()).getPosition()))
                row = MixerRowRef{MixerRowKind::Loudness, cell};
    if (!row.has_value()) {
        exitRows();
        return;
    }
    if (isShowing())
        grabKeyboardFocus();
    setRowFocus(row);
}

// A menu or call-out of the app's own holds the keys: they come back to the row afterwards.
bool MixerPanelComponent::popupHoldsKeys() const {
    const auto* now = juce::Component::getCurrentlyFocusedComponent();
    const auto* peer = now != nullptr ? now->getPeer() : nullptr;
    return peer != nullptr && peer != getPeer() &&
           (peer->getStyleFlags() & juce::ComponentPeer::windowIsTemporary) != 0;
}

void MixerPanelComponent::focusLost(FocusChangeType) {
    topBarRing_.leave();
    if (!popupHoldsKeys())
        exitRows();
    followFocusedStripPart();
    noteKeyboardMoved();
}

void MixerPanelComponent::focusGained(FocusChangeType) { noteKeyboardMoved(); }

// A click inside a column can land the keyboard on a child (a viewport); only the subtree callback sees it leave.
void MixerPanelComponent::focusOfChildComponentChanged(FocusChangeType) {
    followFocusedStripPart();
    noteKeyboardMoved();
}

// A strip's own control that takes the keys (Tab onto a colour dot, a press on a bypass button or the name) makes its
// strip the focused one, so a strip key it lets bubble acts on that strip. Called from focusLost too: JUCE tells a
// parent about a child's focus only when the subtree gains or loses it, and the panel handing the keys to its own
// child is neither; the new holder is already current when the panel hears focusLost.
void MixerPanelComponent::followFocusedStripPart() {
    const int index = columnIndexOf(juce::Component::getCurrentlyFocusedComponent());
    if (index < 0 || index == focusedColumnIndex_)
        return;
    exitRows();
    focusedColumnIndex_ = index;
    syncFocusVisuals();
}

// The ring leaves with the keyboard when another control takes it (a click on the canvas), including a strip's own
// control (the rename editor, the colour dot, a bypass button), which shows its own ring or caret: one ring, where the
// keys act. It stays while the panel or a part outside the strips holds it, while a pop-up window (a menu) does, and
// when the app goes to the background (nothing holds it). A panel that is hidden (its dock tab was swapped away) has no
// keyboard: JUCE drops its focus while nothing is focused yet, which reads as the app being in the background, and the
// focus then lands on a sibling that never tells the panel, so the hidden panel is away by itself.
bool MixerPanelComponent::isKeyboardAwayNow() const {
    if (!isVisible())
        return true;
    if (zonesPane_.hasKeyboardFocus(true))
        return true; // the side pane's list holds the keys and shows its own cursor
    const auto* now = juce::Component::getCurrentlyFocusedComponent();
    if (now == nullptr || now == this || popupHoldsKeys())
        return false;
    return !isParentOf(now) || columnIndexOf(now) >= 0;
}

void MixerPanelComponent::noteKeyboardMoved() {
    const bool away = isKeyboardAwayNow();
    if (away == keyboardAway_)
        return;
    keyboardAway_ = away;
    if (away)
        exitRows(); // the keys left for good (a pop-up over the panel never counts as away)
    syncFocusVisuals();
}

// Only the focused column's lists carry a focused row and a selection; every other list is cleared.
void MixerPanelComponent::syncRowVisuals() {
    const auto selected = selectedRowRange();
    const auto show = [&](auto& list, bool holdsKeys) {
        const bool several = holdsKeys && selected.has_value();
        list.setSelectedRows(several ? selected->first : -1, several ? selected->second : -1);
        list.setFocusedRow(holdsKeys ? rowFocus_->index : -1);
    };
    for (size_t i = 0; i < columnEntries_.size(); ++i) {
        auto& entry = columnEntries_[i];
        const bool focused = (int)i == focusedColumnIndex_ && rowFocus_.has_value();
        if (entry.kind == ColumnEntry::Kind::Strip) {
            auto* column = static_cast<MixerColumnComponent*>(entry.component);
            show(column->getInsertList(), focused && rowFocus_->kind == MixerRowKind::Insert);
            show(column->getSendList(), focused && rowFocus_->kind == MixerRowKind::Send);
        } else if (entry.kind == ColumnEntry::Kind::Master) {
            show(static_cast<MixerMasterColumn*>(entry.component)->getInsertList(),
                 focused && rowFocus_->kind == MixerRowKind::Insert);
        }
    }
}

// The row's text goes on the panel itself, the one focused component, and its change is announced.
void MixerPanelComponent::refreshRowAccessibility() {
    juce::String text;
    if (rowFocus_.has_value()) {
        if (rowFocus_->kind == MixerRowKind::Eq) {
            if (const auto* column = focusedEqColumn())
                text = column->getEqThumbnail().getTitle();
        } else if (rowFocus_->kind == MixerRowKind::Output) {
            if (const auto* column = focusedOutputColumn())
                text = column->describeOutput();
        } else if (rowFocus_->kind == MixerRowKind::Loudness) {
            if (const auto* column = focusedLoudnessColumn())
                text = column->getLoudnessReadouts().describeCell(rowFocus_->index);
        } else if (rowFocus_->kind == MixerRowKind::Insert) {
            if (const auto* inserts = focusedInsertList())
                text = inserts->describeRow(rowFocus_->index);
        } else if (const auto* sends = focusedSendList()) {
            text = sends->describeRow(rowFocus_->index);
        }
    }
    if (const auto selected = selectedRowRange())
        text << ", " << juce::String(selected->second - selected->first + 1) << " rows selected";
    if (text == getDescription())
        return;
    setDescription(text);
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
    // The screen reader's own focus sits on the column's fader (see grabAccessibilityFocus in the
    // column walk), not on the panel, so a description change alone is never spoken: announce it.
    if (text.isNotEmpty())
        juce::AccessibilityHandler::postAnnouncement(text, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

juce::Rectangle<int> MixerPanelComponent::focusedRowBounds() const {
    if (!rowFocus_.has_value())
        return {};
    if (rowFocus_->kind == MixerRowKind::Eq) {
        auto* column = focusedEqColumn();
        if (column == nullptr)
            return {};
        const auto& curve = column->getEqThumbnail();
        auto row = getLocalArea(&curve, curve.getLocalBounds());
        // The row is the curve and its bypass button, as an insert row is its name and its button.
        if (auto& bypass = column->getEqBypassButton(); bypass.isVisible())
            row = row.getUnion(getLocalArea(&bypass, bypass.getLocalBounds()));
        return row.getIntersection(getLocalBounds());
    }
    if (rowFocus_->kind == MixerRowKind::Output) {
        auto* column = focusedOutputColumn();
        if (column == nullptr)
            return {};
        auto& chip = column->getOutputButton();
        return getLocalArea(&chip, chip.getLocalBounds()).getIntersection(getLocalBounds());
    }
    if (rowFocus_->kind == MixerRowKind::Loudness) {
        auto* column = focusedLoudnessColumn();
        if (column == nullptr)
            return {};
        auto& readouts = column->getLoudnessReadouts();
        return getLocalArea(&readouts, readouts.getCellBounds(rowFocus_->index)).getIntersection(getLocalBounds());
    }
    juce::Component* list = nullptr;
    juce::Rectangle<int> row;
    if (rowFocus_->kind == MixerRowKind::Insert) {
        auto* inserts = focusedInsertList();
        list = inserts;
        row = inserts != nullptr ? inserts->getRowBounds(rowFocus_->index) : row;
    } else {
        auto* sends = focusedSendList();
        list = sends;
        row = sends != nullptr ? sends->getRowBounds(rowFocus_->index) : row;
    }
    auto* frame = list != nullptr ? list->findParentComponentOfClass<MixerSectionViewport>() : nullptr;
    if (frame == nullptr || row.isEmpty())
        return {};
    return getLocalArea(list, row).getIntersection(getLocalArea(frame, frame->getLocalBounds()));
}

// While the row's list is moving, the ring goes where the motion draws the row, not where the row ends up. The motion's
// overlay (or the gliding list) repaints itself each frame, which repaints the ring over it.
juce::Rectangle<float> MixerPanelComponent::rowRingBounds() const {
    auto bounds = focusedRowBounds().toFloat();
    if (bounds.isEmpty() || !isListRow(rowFocus_->kind))
        return bounds;
    bounds.translate(0.0f, rowFocus_->kind == MixerRowKind::Insert
                               ? focusedInsertList()->drawnRowOffset(rowFocus_->index)
                               : focusedSendList()->rowGlideYOffset(rowFocus_->index));
    const auto& entry = columnEntries_[(size_t)focusedColumnIndex_];
    MixerRowsMotion* motion = nullptr;
    if (entry.kind == ColumnEntry::Kind::Strip)
        motion = &static_cast<MixerColumnComponent*>(entry.component)->getRowsMotion();
    else if (entry.kind == ColumnEntry::Kind::Master)
        motion = &static_cast<MixerMasterColumn*>(entry.component)->getRowsMotion();
    if (motion == nullptr)
        return bounds;

    const bool inserts = rowFocus_->kind == MixerRowKind::Insert;
    auto* list = inserts ? static_cast<juce::Component*>(focusedInsertList()) : focusedSendList();
    const auto rows = inserts ? focusedInsertList()->motionRows() : focusedSendList()->motionRows();
    const auto row = inserts ? focusedInsertList()->getRowBounds(rowFocus_->index)
                             : focusedSendList()->getRowBounds(rowFocus_->index);
    juce::String key; // stays empty for the add row, which is none of the motion's rows
    for (const auto& candidate : rows)
        if (juce::roundToInt(candidate.start) == row.getY())
            key = candidate.key;
    const auto resting = entry.component->getLocalArea(list, row).toFloat();
    const auto drawn =
        motion->drawnRow(inserts ? MixerRowsMotion::List::Inserts : MixerRowsMotion::List::Sends, key, resting);
    if (drawn.isEmpty())
        return {};
    return bounds.withY(bounds.getY() + drawn.getY() - resting.getY()).withHeight(drawn.getHeight());
}

void MixerPanelComponent::paintRowFocusRing(juce::Graphics& g) const {
    const auto bounds = rowRingBounds();
    if (!bounds.isEmpty())
        paintFocusRing(g, bounds, *this, kRowRingRadius);
}

} // namespace synth::ui
