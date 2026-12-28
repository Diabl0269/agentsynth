// DoubleClickPress.h -- the point editors' add on the second press of a double-click (docs/control/point-editing.md).
// The press adds the dot and holding it drags the dot. JUCE still sends mouseDoubleClick after the release, where the
// hit test finds the new dot: this remembers that the press added it, so the double-click does not delete it again.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <utility>

namespace synth::ui {

class DoubleClickPress {
public:
    /** Call at the top of every mouseDown: JUCE sends no mouseDoubleClick after a drag, so a flag would go stale. */
    void press(const juce::MouseEvent& e) {
        const bool afterDrag = dragged_ && (e.eventTime - draggedAt_).inMilliseconds() <
                                               (juce::int64)juce::MouseEvent::getDoubleClickTimeout();
        second_ = e.getNumberOfClicks() == 2 && e.mods.isLeftButtonDown() && !e.mods.isPopupMenu() && !afterDrag;
        added_ = waiting_ = dragged_ = false;
    }

    /** Call at the top of every mouseDrag. JUCE counts a press soon after a quick drag from the same spot as a second
     *  click (two boxes in a row): that one adds nothing. */
    void drag(const juce::MouseEvent& e) {
        if (e.position.getDistanceFrom(e.mouseDownPosition) < kDragPx)
            return;
        dragged_ = true;
        waiting_ = false;
        draggedAt_ = e.eventTime;
    }

    /** The second press of a plain left double-click (a third press is not one). Shift and Cmd do not matter. */
    bool isSecondPress() const noexcept { return second_; }

    /** This press added the dot it now holds. */
    void added() noexcept { added_ = waiting_ = true; }

    /** True while the pointer has only wobbled since the add. Measured as distance: JUCE's own "was dragged" also turns
     *  true for a press held still. */
    bool waitsForDrag() const noexcept { return waiting_; }

    /** In mouseDoubleClick: true when this double-click is done already (its press added a dot, or it is the third
     *  click or later). */
    bool isHandled(const juce::MouseEvent& e) noexcept {
        return std::exchange(added_, false) || e.getNumberOfClicks() > 2;
    }

private:
    static constexpr float kDragPx = 4.0f; // JUCE's own distance for a drag
    juce::Time draggedAt_;
    bool dragged_ = false;
    bool second_ = false;
    bool added_ = false;
    bool waiting_ = false;
};

} // namespace synth::ui
