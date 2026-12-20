#pragma once

// UndoHistoryPanel.h -- the Undo History: a side panel at the right of the canvas listing every recorded step, newest
// on top, in the shared list rows of the command palette and the AI chat history (ModMatrixPicker). A click or Return
// on a row jumps the project to that step in one pass (docs/layout/undo-history.md).
#include "UI/Layout/IconButton.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

class AppUndoManager;

namespace synth::ui {
class ModMatrixPicker;
class FocusRegionOutlineFade;

class UndoHistoryPanel : public juce::Component {
public:
    static constexpr int kWidth = 260;
    static constexpr int kHeaderHeight = 34;

    explicit UndoHistoryPanel(AppUndoManager& undo);
    ~UndoHistoryPanel() override;

    /** Escape in the list, or the close button. */
    std::function<void()> onCloseRequested;
    /** A row moved the project (the toolbar's Undo and Redo follow). */
    std::function<void()> onJumped;

    /** The rows follow the undo manager: call on its change broadcast and when the panel opens. */
    void refresh();
    /** The key that shows and hides the panel ("" for none), named in the close button's tooltip. */
    void setShortcutText(const juce::String& key);
    /** Keyboard focus to the list (its search field, where Up, Down and Return act). */
    void focusList();

    /** Whether the user wants it open; the slide follows (MainComponent::beginPanelSlide). */
    bool wantsOpen() const noexcept { return wantsOpen_; }
    void setWantsOpen(bool open) noexcept { wantsOpen_ = open; }
    PanelSlide& slide() noexcept { return slide_; }

    ModMatrixPicker& getList() noexcept { return *list_; }
    IconButton& getCloseButton() noexcept { return close_; }

    void resized() override;
    void paint(juce::Graphics& g) override;
    void lookAndFeelChanged() override;
    void paintOverChildren(juce::Graphics& g) override;
    void focusGained(FocusChangeType cause) override;

    /** Picks the nth listed row as a click on it does. */
    void chooseRowForTest(int visibleIndex);
    /** A key as the list's search field gets it. */
    bool sendKeyForTest(const juce::KeyPress& key);
    int getHighlightedRowForTest() const;
    std::vector<juce::String> getRowTextsForTest() const;
    bool isRowTickedForTest(int visibleIndex) const;
    float getRowDimAmountForTest(int visibleIndex) const;

private:
    void jumpTo(int rowId);

    AppUndoManager& undo_;
    std::unique_ptr<ModMatrixPicker> list_;
    std::unique_ptr<FocusRegionOutlineFade> outline_;
    juce::Label title_;
    IconButton close_;
    PanelSlide slide_;
    bool wantsOpen_ = false;
    bool refreshing_ = false;
};

} // namespace synth::ui
