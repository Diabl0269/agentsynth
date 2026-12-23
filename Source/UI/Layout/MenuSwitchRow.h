#pragma once

#include "UI/Layout/SwitchGlide.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

// MenuSwitchRow (docs/layout/theming.md#menu-switch-rows): a pop-up menu row with a name, the menu's tick when it is
// the picked one, and a trailing on/off switch. Flipping the switch leaves the menu open; pressing the rest of the row
// picks it. Up/Down reach every row, Space flips, Return picks; native rows in the same menu keep their keys.
namespace synth::ui {

struct MenuSwitchState {
    bool available = true; // false once the thing behind the switch is gone: the switch dims and does nothing
    bool on = false;
    bool canFlip = true;  // false dims the switch and shows blockedTip
    bool pickable = true; // whether pressing the name picks the row
};

struct MenuSwitch {
    std::function<MenuSwitchState()> read; // the real state, asked again while the menu is open
    std::function<void(bool on)> flip;
    juce::String tooltip;
    juce::String blockedTip;
    bool showSwitch = true;    // false: an action row, muted and explained by blockedTip while it is not pickable
    juce::String offPickedTip; // the row's own tip while it is the picked one and its switch is off
};

class MenuSwitchRow final
    : public juce::PopupMenu::CustomComponent
    , public juce::SettableTooltipClient
    , private juce::Timer {
public:
    MenuSwitchRow(juce::String name, bool ticked, MenuSwitch control);
    ~MenuSwitchRow() override;

    void getIdealSize(int& width, int& height) override;
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent& e) override;
    void parentHierarchyChanged() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    /** Flips the switch unless it is blocked or gone, then re-reads every row of this menu. */
    void flipSwitch();
    /** Picks the row (closing the menu) when it is pickable. */
    void pick();
    /** Reads the real state and shows it. */
    void refresh();

    juce::String accessibleName() const;
    const juce::String& getRowName() const noexcept { return name_; }
    const MenuSwitchState& getState() const noexcept { return state_; }
    bool isTicked() const noexcept { return ticked_; }
    bool hasSwitch() const noexcept { return control_.showSwitch; }
    juce::String switchTooltip() const;
    juce::Component& getSwitchForTest() noexcept;

private:
    class SwitchCell;
    void showState(bool animate);
    void timerCallback() override { refresh(); }

    juce::String name_;
    bool ticked_;
    MenuSwitch control_;
    MenuSwitchState state_;
    std::unique_ptr<SwitchCell> cell_;
    SwitchGlide glide_{*this};
};

/** Adds a switch row. `itemId` must not be 0; `action` runs when the row is picked. */
void addMenuSwitchRow(juce::PopupMenu& menu, int itemId, const juce::String& name, bool ticked, MenuSwitch control,
                      std::function<void()> action = {});

/** Whether the tips of `menuWindow`'s switch rows are held back because the keys are in use. */
bool areMenuTipsQuietForTest(juce::Component& menuWindow);

} // namespace synth::ui
