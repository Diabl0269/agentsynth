// Concern: several neighbouring insert or send rows selected together from the keyboard: growing and shrinking the
// selection, keeping it on the same rows through a rebuild, and its keys in the rows' tooltips
// (docs/mixer/row-selection.md).
#include "MixerPanelComponent.h"

#include "ShortcutManager/ShortcutManager.h"
#include "UI/Mixer/MixerInsertList/MixerInsertList.h"
#include "UI/Mixer/MixerSendList.h"
#include <algorithm>

namespace synth::ui {

juce::String MixerPanelComponent::rowKeyOf(MixerRowKind kind, int row) const {
    if (kind == MixerRowKind::Insert) {
        const auto* inserts = focusedInsertList();
        return inserts != nullptr ? inserts->getRowKey(row) : juce::String();
    }
    const auto* sends = focusedSendList();
    return sends != nullptr ? sends->getRowKey(row) : juce::String();
}

// The rows a selection can hold: "+ Insert" is an action, not a row of the chain.
int MixerPanelComponent::selectableRowCount(MixerRowKind kind) const {
    if (kind == MixerRowKind::Insert) {
        const auto* inserts = focusedInsertList();
        return inserts != nullptr ? inserts->getRowCount() - (inserts->hasAddRow() ? 1 : 0) : 0;
    }
    const auto* sends = focusedSendList();
    return sends != nullptr ? sends->getRowCount() : 0;
}

int MixerPanelComponent::rowWithKey(MixerRowKind kind, const juce::String& key) const {
    for (int row = 0; key.isNotEmpty() && row < selectableRowCount(kind); ++row)
        if (rowKeyOf(kind, row) == key)
            return row;
    return -1;
}

std::optional<std::pair<int, int>> MixerPanelComponent::selectedRowRange() const {
    if (!rowSpan_.has_value())
        return std::nullopt;
    const int anchor = rowWithKey(rowSpan_->kind, rowSpan_->anchor);
    const int end = rowWithKey(rowSpan_->kind, rowSpan_->end);
    if (anchor < 0 || end < 0 || std::abs(anchor - end) + 1 != rowSpan_->size)
        return std::nullopt;
    return std::minmax(anchor, end);
}

// As Shift+Left and Shift+Right do across the strips: the anchor stays, the far end steps, back over the anchor and out
// the other side. It stops at the list's ends, so a selection never spans the inserts and the sends; on a row that is
// not in a list the key does nothing rather than stepping.
bool MixerPanelComponent::extendRowSelection(int direction) {
    if (!rowFocus_.has_value() || !isListRow(rowFocus_->kind))
        return true;
    const auto kind = rowFocus_->kind;
    const int from = rowFocus_->index;
    const int to = from + direction;
    const int rows = selectableRowCount(kind);
    if (from >= rows || to < 0 || to >= rows)
        return true;
    const int anchor = selectedRowRange() ? rowWithKey(kind, rowSpan_->anchor) : from;
    setRowSpan(kind, anchor, to, to);
    return true;
}

// `anchor` and `end` on one row is that row alone.
void MixerPanelComponent::setRowSpan(MixerRowKind kind, int anchor, int end, int focus) {
    if (anchor == end) {
        setRowFocus(MixerRowRef{kind, focus});
        return;
    }
    rowSpan_ = MixerRowSpan{kind,
                            rowKeyOf(kind, anchor),
                            rowKeyOf(kind, end),
                            rowKeyOf(kind, focus),
                            std::abs(anchor - end) + 1,
                            std::min(anchor, end)};
    rowFocus_ = MixerRowRef{kind, focus};
    syncRowVisuals();
    refreshRowAccessibility();
    repaint();
}

// After a rebuild: true when the selection still stands, with the keys back on the same row of it. Otherwise it ends,
// and the keys go to the row they were on, or, when that row went too, to the row now where the selection began.
bool MixerPanelComponent::restoreRowSpan() {
    if (!rowSpan_.has_value())
        return false;
    const auto span = *rowSpan_;
    const int focus = rowWithKey(span.kind, span.focus);
    if (const auto range = selectedRowRange(); range && focus >= range->first && focus <= range->second) {
        setRowSpan(span.kind, rowWithKey(span.kind, span.anchor), rowWithKey(span.kind, span.end), focus);
        return true;
    }
    rowSpan_.reset();
    rowFocus_ = MixerRowRef{span.kind, focus >= 0 ? focus : span.first};
    return false;
}

// "Shift+Up / Shift+Down select more rows, Alt+Up / Alt+Down move them", in the machine's own key signs.
juce::String MixerPanelComponent::rowKeysText() const {
    const auto show = [](const juce::KeyPress& key) { return ShortcutManager::keyPressToDisplayString(key); };
    const auto fixed = [&](int code, int mods) { return show(juce::KeyPress(code, juce::ModifierKeys(mods), 0)); };
    const auto moveKey = [&](const char* action, int code) {
        return shortcuts_ != nullptr ? show(shortcuts_->getBinding(action))
                                     : fixed(code, juce::ModifierKeys::altModifier);
    };
    const auto up = moveKey("mixerMoveRowUp", juce::KeyPress::upKey);
    const auto down = moveKey("mixerMoveRowDown", juce::KeyPress::downKey);
    auto text = fixed(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier) + " / " +
                fixed(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier) + " select more rows";
    if (up.isNotEmpty() && down.isNotEmpty())
        text << ", " << up << " / " << down << " move them";
    return text;
}

} // namespace synth::ui
