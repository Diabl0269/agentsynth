#pragma once

#include "UI/Timeline/AutomationLanes/Modulators/ModulatorShapeIcon.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

// The wave button of an LFO's modulator row: a chip showing the shape's picture and a corner notch. It is the row's
// Shape menu (a juce::ComboBox, so its keys, spoken value and onChange are a combo's), which opens under it and names
// every shape beside its picture; the closed chip never shows the name. With Sample & Hold picked a Smooth row
// follows the shapes: Down from the last shape reaches it, Left/Right change it. The last row, "Draw your own...",
// opens a box on the shape. Message thread only.
class ModulatorShapeBox : public juce::ComboBox {
public:
    static constexpr int kWidth = 32;
    static constexpr int kHeight = 17;

    ModulatorShapeBox();

    /** What the control is called ("Cutoff LFO shape"); the tooltip adds the current shape's name. */
    void setControlName(const juce::String& name);
    /** Shows LFO shape `shapeIndex` (the order of its Shape parameter) without notifying. */
    void showShape(int shapeIndex);
    ModulatorShapeIcon& getIcon() noexcept { return icon_; }

    /** A right-click on the button, at this screen point; null = ignored. */
    std::function<void(juce::Point<int> screen)> onContextMenu;

    /** Makes the menu's rows afresh, the current shape's marked, as every opening does. */
    void refreshMenu();
    /** Where the menu opens: under the button, never over it as a stock combo's list may. */
    juce::PopupMenu::Options menuOptions();

    /** The LFO's Smooth, shown under the shapes while Sample & Hold is picked; null callbacks = no Smooth row. */
    std::function<double()> readSmooth;
    std::function<void(double)> onSmoothChange;
    std::function<void()> onSmoothDragStart;
    std::function<void()> onSmoothDragEnd;
    /** Picked the menu's last row, "Draw your own..."; null = no such row. */
    std::function<void()> onDraw;
    /** The menu as it opens: the shapes, the Smooth row for Sample & Hold and "Draw your own...". Neither of the two is
     *  one of the combo's own items, so no key on the closed button can select it. */
    juce::PopupMenu popupMenuForShowing();

    void showPopup() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;

private:
    void refreshPicture();
    void addSmoothRow(juce::PopupMenu& menu);

    ModulatorShapeIcon icon_;
    juce::String controlName_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModulatorShapeBox)
};

} // namespace synth::ui
