// EQCompare.h -- Compare in the EQ window (docs/layout/visualizers.md#comparing-with-other-tracks): the toolbar button
// with its list, and the layer over the plot. The window owns one when it was given a project to compare with.
#pragma once

#include "EQCompareLayer.h"
#include "EQCompareModel.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class EQHintLine;
class PopoverSlot; // UI/Layout/PopupHost.h

/** "Compare", or "Compare 2" lit in the accent while that many tracks are ticked. Its width fits the widest count, so
 *  the toolbar never moves. Return presses it; Space stays the app's play and stop. */
class EQCompareButton : public juce::Button {
public:
    EQCompareButton();
    static int idealWidth();
    void setCount(int ticked);
    /** While its list is open. */
    void setOpen(bool open);
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    bool open_ = false;
};

class EQCompare
    : private EQCompareModel::Listener
    , private juce::KeyListener
    , private juce::ComponentListener {
public:
    /** Adds the button and the layer to `window`, which must hold `curve` and `hint` and outlive this. `eqUuid` is the
     *  EQ's node uuid. A key the open list does not use goes to `window`. */
    EQCompare(juce::Component& window, EQCurveComponent& curve, EQHintLine& hint, EqCompareSource& source,
              const juce::String& eqUuid);
    ~EQCompare() override;

    /** Lays the button at the left of `slot` and the layer on the curve; returns what is left of the slot. */
    juce::Rectangle<int> layOut(juce::Rectangle<int> slot);

    EQCompareButton& getButton() noexcept { return button_; }
    EQCompareLayer& getLayer() noexcept { return *layer_; }
    EQCompareModel& getModel() noexcept { return *model_; }
    void openList();

private:
    void compareChanged() override;
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override;
    void componentBeingDeleted(juce::Component&) override;

    juce::Component& window_;
    EQCurveComponent& curve_;
    EQHintLine& hint_;
    std::shared_ptr<EQCompareModel> model_; // the list may outlive the window by its fade
    EQCompareButton button_;
    std::unique_ptr<EQCompareLayer> layer_;
    std::unique_ptr<PopoverSlot> slot_;
    juce::Component::SafePointer<juce::Component> watchedList_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQCompare)
};

} // namespace synth::ui
