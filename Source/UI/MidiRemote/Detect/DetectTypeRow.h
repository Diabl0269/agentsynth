#pragma once

#include "MidiRemote/RemoteModel.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

// DetectTypeRow.h (docs/control/midi-remote-ui.md#detect-mode): Detect's hint row -- the type chooser (Auto,
// Knobs, Faders, Buttons, Pads, Encoders) and the hint or note message beside it. A row too narrow for the
// six segments folds the chooser into one menu button.
namespace synth::ui {

class CardSegmentedSwitch;

class DetectTypeRow : public juce::Component {
public:
    DetectTypeRow();
    ~DetectTypeRow() override;

    /** Empty is Auto. Does not fire onTypeChanged. */
    void setType(std::optional<synth::ControlKind> type);
    std::optional<synth::ControlKind> getType() const noexcept { return type_; }
    std::function<void(std::optional<synth::ControlKind>)> onTypeChanged;

    /** True: the text says a note added nothing and which types take one. */
    void setNoteHint(bool shown);
    juce::String getText() const { return hintLabel_.getText(); }

    bool isFolded() const noexcept { return menuButton_.isVisible(); }
    CardSegmentedSwitch& getStripForTest() { return *strip_; }
    juce::TextButton& getMenuButtonForTest() { return menuButton_; }
    juce::PopupMenu makeTypeMenu();

    void resized() override;

    static constexpr int kSegmentWidth = 74;
    static constexpr int kSideMargin = 8;
    /** Below this width the six segments do not fit and the chooser is a menu button. */
    static constexpr int kFoldWidth = 6 * kSegmentWidth + 2 * kSideMargin;

private:
    void choose(int index);

    std::optional<synth::ControlKind> type_;
    std::unique_ptr<CardSegmentedSwitch> strip_;
    juce::TextButton menuButton_;
    juce::Label hintLabel_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DetectTypeRow)
};

} // namespace synth::ui
