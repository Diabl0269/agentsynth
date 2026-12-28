#pragma once

#include "UI/ModuleViews/ShapeEditor/Formula/FormulaPopover.h"

namespace synth::ui {

// The Wavetable card's Table selector: a combo box over the Table parameter's choices whose menu ends in a
// "Draw your own..." row. The row belongs to the menu only, never to the combo's own items: the parameter attachment
// maps items to choices by position, and a key that steps the closed box must not open anything. Message thread only.
class WavetableTableBox : public juce::ComboBox {
public:
    WavetableTableBox() { setComponentID("wavetableTable"); }

    /** Asked each time the box opens, so it starts from the table playing, on the Position knob's frame. */
    std::function<FormulaSetup()> formulaSetup;
    /** The button on the wave itself: the box opens under it, whichever way in was used. */
    void setPencil(juce::Component& pencil) { pencil_ = &pencil; }

    /** The menu as it opens: every choice, the current one ticked, a rule, then "Draw your own...". */
    juce::PopupMenu popupMenuForShowing();
    void openFormulaBox();
    /** Names the loaded table's row for what it holds: "Loaded File", "Formula" or "Drawn". */
    void setLoadedName(const juce::String& name);

    void showPopup() override;

private:
    FormulaPopover formula_;
    SafePointer<juce::Component> pencil_;
};

} // namespace synth::ui
