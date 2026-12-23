// Concern: which mixer list rows have their icons out (pointer, row ring, a focused control) and the fade of each.
#include "MixerRowReveal.h"
#include "MixerRowRemoveButton.h"

#include "UI/Layout/PointerState.h"
#include "UI/Layout/UIAnimation.h"

namespace synth::ui {

MixerRowReveal::MixerRowReveal(juce::Component& list, std::function<int(juce::Point<int>)> rowAt,
                               std::function<void()> onFrame)
    : list_(list)
    , rowAt_(std::move(rowAt))
    , onFrame_(std::move(onFrame)) {
    list_.addMouseListener(this, true);
    juce::Desktop::getInstance().addFocusChangeListener(this);
}

MixerRowReveal::~MixerRowReveal() {
    juce::Desktop::getInstance().removeFocusChangeListener(this);
    list_.removeMouseListener(this);
}

void MixerRowReveal::mouseEnter(const juce::MouseEvent& e) { pointerAt(e); }
void MixerRowReveal::mouseMove(const juce::MouseEvent& e) { pointerAt(e); }
void MixerRowReveal::mouseDown(const juce::MouseEvent& e) { pointerAt(e); }
void MixerRowReveal::mouseExit(const juce::MouseEvent& e) { pointerAt(e); }

// The row the pointer is really on at `position`. A hit test, not the list's bounds: a tooltip or pop-up lying over the
// list takes the pointer while it is still inside them, and no later event would tell the list it had gone.
int MixerRowReveal::rowUnder(juce::Point<int> position) const {
    return list_.reallyContains(position, true) ? rowAt_(position) : -1;
}

// Leaving the list for one of its own controls is still an exit event, so the position decides, not the event kind.
void MixerRowReveal::pointerAt(const juce::MouseEvent& e) {
    const int row = rowUnder(e.getEventRelativeTo(&list_).getPosition());
    if (row == pointerRow_)
        return;
    pointerRow_ = row;
    refresh();
}

void MixerRowReveal::setFocusedRow(int row) {
    if (row == focusedRow_)
        return;
    focusedRow_ = row;
    refresh();
}

void MixerRowReveal::reset() {
    rows_.clear();
    pointerRow_ = focusedRow_ = childRow_ = -1;
}

void MixerRowReveal::globalFocusChanged(juce::Component* focused) {
    const int row = focused != nullptr && focused != &list_ && list_.isParentOf(focused)
                        ? rowAt_(list_.getLocalPoint(focused, focused->getLocalBounds().getCentre()))
                        : -1;
    if (row == childRow_)
        return;
    childRow_ = row;
    refresh();
}

void MixerRowReveal::snapShown(int row) {
    if (row < 0)
        return;
    fadeFor(row).snapTo(true);
    if (rowUnder(pointerIn(list_)) == row)
        pointerRow_ = row;
    refresh(); // not wanted by the pointer or a focus: it fades out from here
}

float MixerRowReveal::amount(int row) const {
    return row >= 0 && row < (int)rows_.size() && rows_[(size_t)row] != nullptr ? rows_[(size_t)row]->value() : 0.0f;
}

FadeAmount& MixerRowReveal::fadeFor(int row) {
    if (row >= (int)rows_.size())
        rows_.resize((size_t)row + 1);
    auto& fade = rows_[(size_t)row];
    if (fade == nullptr) {
        fade = std::make_unique<FadeAmount>(list_);
        fade->onFrame = [this] { onFrame_(); };
    }
    return *fade;
}

void MixerRowReveal::refresh() {
    for (const int row : {pointerRow_, focusedRow_, childRow_})
        if (row >= 0)
            fadeFor(row);
    for (int row = 0; row < (int)rows_.size(); ++row)
        if (rows_[(size_t)row] != nullptr)
            rows_[(size_t)row]->setShown(row == pointerRow_ || row == focusedRow_ || row == childRow_);
    onFrame_();
}

MixerRowRemoveButton::MixerRowRemoveButton()
    : IconButton("mixerRowRemove", synth::theme::Glyph::Close, IconButton::Style::Danger) {
    setMouseClickGrabsKeyboardFocus(false);
}

void MixerRowRemoveButton::setSubject(const juce::String& what) {
    setTitle("Remove " + what);
    setTooltip(formatShortcutHint("Remove " + what, "Backspace"));
}

void MixerRowRemoveButton::mouseDown(const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu()) {
        IconButton::mouseDown(e);
        return;
    }
    if (auto* parent = getParentComponent())
        parent->mouseDown(e.getEventRelativeTo(parent));
}

void MixerRowRemoveButton::mouseUp(const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu()) {
        IconButton::mouseUp(e);
        return;
    }
    if (auto* parent = getParentComponent())
        parent->mouseUp(e.getEventRelativeTo(parent));
}

} // namespace synth::ui
