// EQCompareMenu.h -- opens the Compare list (EQComparePopover) from any button: a second press closes it, Escape is the
// list's own, and every other key it does not use goes on to whoever opened it.
#pragma once

#include "EQCompareModel.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class PopoverSlot; // UI/Layout/PopupHost.h

/** Message thread only. */
class EQCompareMenu : private juce::KeyListener {
public:
    EQCompareMenu();
    ~EQCompareMenu() override;

    /** A key the list does not use; return true when it was used. Also offered Escape first: true keeps the list open
     *  (a solo ends before the list closes). */
    std::function<bool(const juce::KeyPress&)> onKey;
    /** Where the keys go when Escape closes the list and its button has gone; null leaves them alone. */
    std::function<juce::Component*()> fallbackFocus;
    /** Opens the list above its button where it fits (shortened if it must), so what lies beside the button stays
     *  readable. */
    bool opensAbove = false;

    /** Opens the list under `trigger`, or closes the one that is open. */
    void toggle(juce::Component& trigger, std::shared_ptr<EQCompareModel> model);
    void close();
    bool isOpen() const;

private:
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override;

    std::unique_ptr<PopoverSlot> slot_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQCompareMenu)
};

} // namespace synth::ui
