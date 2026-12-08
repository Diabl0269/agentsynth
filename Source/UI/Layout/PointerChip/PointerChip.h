#pragma once

#include "PointerChipPlacement.h"
#include "UI/Layout/HoverTipBlock.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

// PointerChip.h -- the readout that rides beside the mouse pointer during a drag on a surface ("5 cycles"): a
// click-through child of the surface's top-level component, so it is not clipped to the surface, placed by
// placePointerChip and drawn and faded as every drag readout is (DragReadout.h). A change of side glides on the shared
// tween. The app's hover tips are held off for the whole drag. Message thread only.
namespace synth::ui {

class PointerChip {
public:
    /** The component id of the chip (test mode and tests find it by this). */
    static constexpr const char* kComponentID = "drawPointerChip";

    /** `surface` is the dragged component; it must outlive this. */
    explicit PointerChip(juce::Component& surface, const juce::String& componentID = kComponentID);
    ~PointerChip();

    /** A drag began: hover tips are held off until endDrag(). */
    void beginDrag();
    /** Shows `text` beside `pointer`, clear of `avoid` (both in the surface's coordinates, `pointer` taken from the
     *  mouse event). Empty text fades the chip out and keeps the drag. */
    void show(const juce::String& text, juce::Point<float> pointer, juce::Rectangle<float> avoid);
    /** Shows `text` at a place the caller chose, in the coordinates of the surface's top-level component (a readout
     *  that sits beside its surface rather than beside the pointer). A change of `to.spot` glides. */
    void showAt(const juce::String& text, const PointerChipPlacement& to);
    /** The drag ended (release, Escape, a pen change): fades out and lets hover tips back. */
    void endDrag();

    bool isShown() const noexcept;
    /** The text on the chip, kept through the fade-out; empty once it has gone. */
    juce::String getText() const;
    float getAlpha() const noexcept;
    /** The chip's component, null until it has first shown. */
    juce::Component* getComponent() const noexcept;
    /** Test seams: advance the fade, or the side glide (forced on although off screen), by hand. */
    void stepFadeForTest(double ms);
    void animateGlideForTest(bool animate);
    void stepGlideForTest(double ms);

private:
    class View;
    void hide();

    juce::Component& surface_;
    juce::String componentID_;
    HoverTipBlock tipBlock_;
    std::unique_ptr<View> view_;
    bool animateGlide_ = false;
};

} // namespace synth::ui
