#pragma once
#include <algorithm>

#include "EQBandStrip.h"
#include "EQBandTypePill.h"
#include "EQCurveComponent.h"
#include "EQHintLine.h"
#include "EQSoloButton.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Layout/DialogKeyboard.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

class EQWindow;

namespace synth::ui::test_hooks {
/** When set, opening hands the editor to this instead of creating a window (which cannot open on a headless runner). */
inline std::function<void(std::unique_ptr<EQWindow>)>& eqWindowHookForTest() {
    static std::function<void(std::unique_ptr<EQWindow>)> hook;
    return hook;
}
} // namespace synth::ui::test_hooks

/** Dialog content for the pop-out Parametric EQ editor.
 *
 *  The module card's inline curve is necessarily small; this hosts a second EQCurveComponent on
 *  the same module so the same points can be edited at a comfortable size. Both views read the
 *  module's parameters and write through the same setters, so they stay in sync automatically —
 *  each one's 30 Hz timer picks the other's edits up on the next tick.
 *
 *  Follows the SettingsWindow pattern: this is just the content Component; the caller wraps it in
 *  a juce::DialogWindow via PopupMotion::launchDialog().
 *
 *  Layout: the curve, the hint line (EQHintLine), the band strip (EQBandStrip), then the toolbar: the spectrum toggle,
 *  a reserved empty slot for the Compare and Suggest buttons, the selected band's type pill and the solo (headphones)
 *  button.
 *
 *  Keyboard: Tab visits the curve (which edits with the keys listed on EQCurveComponent, S solos and Escape ends a
 *  solo first), the All keys link, the band chips, the spectrum toggle, the type pill and the solo button; Escape
 *  closes the window. A
 *  solo the window's curve started ends when the window closes. A press on the window's empty area (not on the curve,
 *  a chip, a button or a knob) clears the band selection.
 */
class EQWindow : public juce::Component {
public:
    explicit EQWindow(ParametricEQModule& eq) {
        curve = std::make_unique<EQCurveComponent>(eq);
        curve->setComponentID("eqWindowCurve");
        curve->setScalesWithWindow();
        curve->deselectOnPressOutside(*this); // a press on the window's empty area ends the selection
        addAndMakeVisible(*curve);

        strip = std::make_unique<synth::ui::EQBandStrip>(*curve);
        strip->setComponentID("eqWindowStrip");
        strip->onPreferredHeightChanged = [this] { resized(); };
        addAndMakeVisible(*strip);

        typePill = std::make_unique<synth::ui::EQBandTypePill>(*curve);
        addAndMakeVisible(*typePill);

        soloButton = std::make_unique<synth::ui::EQSoloButton>(*curve);
        soloButton->setComponentID("eqWindowSolo");
        addAndMakeVisible(*soloButton);

        spectrumToggle.setButtonText(synth::ui::actiontext::kShowSpectrum);
        spectrumToggle.setTooltip(synth::ui::actiontext::kShowSpectrumEqTip);
        spectrumToggle.setToggleState(curve->getShowSpectrum(), juce::dontSendNotification);
        spectrumToggle.onClick = [this] { curve->setShowSpectrum(spectrumToggle.getToggleState()); };
        addAndMakeVisible(spectrumToggle);

        hint = std::make_unique<synth::ui::EQHintLine>(*curve);
        addAndMakeVisible(*hint);

        setSize(820, 494); // the curve keeps its 820x470-window size; the hint line adds the rest
    }

    ~EQWindow() override = default;

    /** Keeps the hosting window no smaller than the footer needs: the toggle and the type pill. The
     *  limits go on after the window has been sized to this content: set while the window is being built, they clamped
     *  it to the smallest size and the window opened at 480 x 320 instead of its own size. */
    void parentHierarchyChanged() override {
        if (auto* window = findParentComponentOfClass<juce::ResizableWindow>())
            juce::MessageManager::callAsync([safe = juce::Component::SafePointer<juce::ResizableWindow>(window)] {
                if (safe != nullptr)
                    safe->setResizeLimits(kMinWidth, kMinHeight, 4000, 4000);
            });
    }

    void resized() override {
        auto area = getLocalBounds().reduced(10);
        auto footer = area.removeFromBottom(26);
        spectrumToggle.setBounds(footer.removeFromLeft(130));
        footer.removeFromLeft(kFooterGap);
        // The reserved slot gives way first when the window is narrow, so the pill never overlaps the toggle.
        const int slotWidth = std::clamp(footer.getWidth() - kTypePillWidth - kSoloButtonWidth - 2 * kFooterGap, 0,
                                         kReservedToolbarSlotWidth);
        reservedToolbarSlot = footer.removeFromLeft(slotWidth);
        if (slotWidth > 0)
            footer.removeFromLeft(kFooterGap);
        typePill->setBounds(footer.removeFromLeft(kTypePillWidth).withSizeKeepingCentre(kTypePillWidth, 22));
        footer.removeFromLeft(kFooterGap);
        soloButton->setBounds(footer.removeFromLeft(kSoloButtonWidth).withSizeKeepingCentre(kSoloButtonWidth, 22));
        area.removeFromBottom(6);
        const int stripHeight = std::min(strip->heightForWidth(area.getWidth()), area.getHeight() / 3);
        strip->setBounds(area.removeFromBottom(stripHeight));
        area.removeFromBottom(kHintGap);
        hint->setBounds(area.removeFromBottom(synth::ui::EQHintLine::kHeight));
        area.removeFromBottom(kHintGap);
        curve->setBounds(area);
    }

    /** Fires when Escape is pressed. Left unset, Escape closes the dialog window hosting this
     *  content. */
    std::function<void()> onRequestClose;

    /** Hands a key this window does not use (undo, redo, play/stop) to the app; see makeAppShortcutRelay. */
    std::function<bool(const juce::KeyPress&)> onAppShortcut;

    bool keyPressed(const juce::KeyPress& key) override {
        if (key != juce::KeyPress::escapeKey)
            return onAppShortcut && onAppShortcut(key);
        if (onRequestClose)
            onRequestClose();
        else
            synth::ui::closeHostingWindow(*this);
        return true;
    }

    /** Lets an undo or redo glide the window's curve (EQCurveComponent::setUndoManager). */
    void setUndoManager(AppUndoManager* manager) { curve->setUndoManager(manager); }

    /** Resolves the curve's keys, and every tooltip that names one, through `manager`. Must outlive this window. */
    void setShortcutManager(const ShortcutManager* manager) {
        curve->setShortcutManager(manager);
        hint->followShortcuts();
    }

    /** Forwards the undo bracketing hooks to the hosted curve. */
    void setGestureCallbacks(std::function<void()> onStart, std::function<void()> onEnd) {
        curve->onGestureStart = std::move(onStart);
        curve->onGestureEnd = std::move(onEnd);
    }

    /** Width of the empty toolbar area right of the spectrum toggle, kept for the Compare and Suggest buttons. */
    static constexpr int kReservedToolbarSlotWidth = 220;
    static constexpr int kTypePillWidth = 110;
    static constexpr int kSoloButtonWidth = 28;
    static constexpr int kFooterGap = 6;
    static constexpr int kMinWidth = 480;
    static constexpr int kMinHeight = 320;
    static constexpr int kHintGap = 4;
    juce::Rectangle<int> getReservedToolbarSlot() const { return reservedToolbarSlot; }

    // Testing hooks
    EQCurveComponent& getCurve() { return *curve; }
    synth::ui::EQBandStrip& getStrip() { return *strip; }
    synth::ui::EQBandTypePill& getTypePill() { return *typePill; }
    synth::ui::EQSoloButton& getSoloButton() { return *soloButton; }
    synth::ui::EQHintLine& getHintForTest() { return *hint; }
    juce::ToggleButton& getSpectrumToggle() { return spectrumToggle; }

private:
    std::unique_ptr<EQCurveComponent> curve;
    std::unique_ptr<synth::ui::EQBandStrip> strip;
    std::unique_ptr<synth::ui::EQBandTypePill> typePill;
    std::unique_ptr<synth::ui::EQSoloButton> soloButton;
    std::unique_ptr<synth::ui::EQHintLine> hint; // after curve, which it listens to
    juce::Rectangle<int> reservedToolbarSlot;
    juce::ToggleButton spectrumToggle;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQWindow)
};
