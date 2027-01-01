#pragma once

#include "UI/Layout/FadeAmount.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

// TimelineRoutingPaneControls.h (docs/timeline/tracks.md#routing-from-the-side-pane): the small control the
// Timeline routing pane's rows are built from -- a combo-style button (a value with a chevron). The pane's
// text links are the shared synth::ui::TextLinkButton.
namespace synth::ui {

class FamilyIcon;
enum class ModuleCategory; // UI/Graph/CableColour.h

/** A combo-style button: its text at the left, a chevron at the right; the text and border fade to the
 *  warning colour while setWarning(true). It only reports the click -- the pane decides what opens. */
class RoutingComboButton : public juce::Button {
public:
    explicit RoutingComboButton(const juce::String& name);
    ~RoutingComboButton() override;

    void setWarning(bool warning);
    bool isWarning() const noexcept { return warning_; }
    /** Muted text, for a value that means "nothing" ("No input"); the warning colour wins over it. */
    void setMuted(bool muted);
    bool isMuted() const noexcept { return muted_; }

    /** A module family's icon before the text, for a value that names a module on the canvas. */
    void setFamilyIcon(std::optional<ModuleCategory> family);
    std::optional<ModuleCategory> getFamilyIcon() const noexcept;

    void lookAndFeelChanged() override;
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    bool warning_ = false;
    bool muted_ = false;
    FadeAmount warningFade_{*this};
    std::unique_ptr<FamilyIcon> familyIcon_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RoutingComboButton)
};

} // namespace synth::ui
