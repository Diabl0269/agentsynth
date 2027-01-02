// EqClashPlacesMenu.h -- opens the popover with a track's clash places (EqClashPlacesPopover) from its count, to the
// right of the list; a second press closes it.
#pragma once

#include "EqClashPlacesPopover.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class EqClashCount;
class PopoverSlot; // UI/Layout/PopupHost.h

/** Message thread only. The popover can outlive this by its fade and holds copies of `Owner`, so what is in it guards
 *  itself. */
class EqClashPlacesMenu {
public:
    struct Owner {
        std::function<void(const synth::ClashPlace&)> goTo;
        std::function<double()> playheadBeat;
        std::function<bool(const juce::KeyPress&)> onKey; // never Escape, which closes the popover alone
        std::function<EqClashCount*(const juce::String& strip)> findCount;
        std::function<juce::Component*()> fallbackFocus; // takes the keys when the count has gone
    };
    explicit EqClashPlacesMenu(Owner owner);
    ~EqClashPlacesMenu();

    void toggle(EqClashCount& count, const juce::String& strip, EqClashPlacesPopover::View view);
    void close();
    /** Null when there is none; still there while it fades out. */
    EqClashPlacesPopover* content() const;
    const juce::String& getStrip() const noexcept { return strip_; }

private:
    const Owner owner_;
    std::unique_ptr<PopoverSlot> slot_;
    juce::String strip_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EqClashPlacesMenu)
};

} // namespace synth::ui
