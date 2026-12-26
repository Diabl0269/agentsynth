#pragma once

#include "Timeline/TimelineDoc/ClipEdgeSizing.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include <functional>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class SideMenuGesture; // SideMenuMark.h: kept out of this header so the many files that include it stay light

// The Timeline bar's clip sizing control: a toolbar button whose glyph (and caption, when labels are shown) names the
// mode, at one width in every mode, with a small corner notch marking the menu; a click, a right-click, a press in
// the corner or a held press opens a menu of the three modes (the last three never change the mode). The mode is a user
// setting, the same in every project.
class ClipSizingButton : public ToolbarButton {
public:
    ClipSizingButton();
    ~ClipSizingButton() override;

    synth::ClipSizingMode getMode() const noexcept { return mode_; }
    // Shows, saves (once settings are attached) and announces `mode` through onModeChanged.
    void choose(synth::ClipSizingMode mode);
    // Restores the saved mode and announces it; nullptr keeps the mode in memory only.
    void setApplicationProperties(juce::ApplicationProperties* props);
    // The key that steps the mode while Select is the tool, named in the tooltip; empty when it has none.
    void setStepKeyHint(const juce::String& key);
    // Shows the mode's short name beside the glyph (true) or the glyph alone; the width follows.
    void setCaptionShown(bool shown);
    bool isCaptionShown() const noexcept { return captionShown_; }
    // The width the control needs: the same in every mode, so choosing one never moves its neighbours.
    int getFixedWidth() const;
    // The same while the caption slides in or out: the width it has reached.
    int getSlidingWidth() const;
    // The width with the captions on, whether or not they are.
    int getWidestCaptionWidth() const;

    std::function<void(synth::ClipSizingMode)> onModeChanged;
    // A test replaces the real popup with a capture of the menu.
    std::function<void(juce::PopupMenu&)> showMenuHook;

    juce::PopupMenu buildMenu() const;
    void showMenu();
    void clicked() override;
    // The toolbar button plus the menu mark in the chip's lower-right corner.
    void paintMarkUnderBorder(juce::Graphics& g) const override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

    // The side-menu gesture, for tests that stand in for the hold timer.
    SideMenuGesture& getMenuGesture() noexcept { return *gesture_; }

    static synth::theme::Icon iconFor(synth::ClipSizingMode mode) noexcept;
    // The caption shown beside the glyph: "Trim", "Carry" or "Stretch".
    static juce::String captionFor(synth::ClipSizingMode mode);

    static constexpr int kFirstModeItemId = 1; // + the mode's index
    static constexpr const char* kPropertyKey = "timelineClipSizingMode";

private:
    void show(synth::ClipSizingMode mode);
    void refreshTooltip();

    synth::ClipSizingMode mode_ = synth::ClipSizingMode::Trim;
    bool captionShown_ = true;
    juce::ApplicationProperties* props_ = nullptr;
    juce::String stepKey_;
    std::unique_ptr<SideMenuGesture> gesture_;
    std::unique_ptr<juce::Component> stateProbe_; // test mode's "timelineClipSizingState"
};

} // namespace synth::ui
