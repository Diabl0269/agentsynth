// EQCompare.h -- Compare in the EQ window (docs/layout/visualizers.md#comparing-with-other-tracks): the model, the
// layer over the plot and what the hint line says about them. The window's body owns one when it was given a project to
// compare with; its list opens from EQCompareMenu.
#pragma once

#include "EQCompareLayer.h"
#include "EQCompareModel.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class EQHintLine;

class EQCompare : private EQCompareModel::Listener {
public:
    /** Adds the layer to `window`, which must hold `curve` and `hint` and outlive this. `eqUuid` is the EQ's node
     *  uuid. */
    EQCompare(juce::Component& window, EQCurveComponent& curve, EQHintLine& hint, EqCompareSource& source,
              const juce::String& eqUuid);
    ~EQCompare() override;

    /** Lays the layer on the curve. */
    void layOut();

    EQCompareLayer& getLayer() noexcept { return *layer_; }
    EQCompareModel& getModel() noexcept { return *model_; }
    std::shared_ptr<EQCompareModel> shareModel() const { return model_; }

private:
    void compareChanged() override;

    EQCurveComponent& curve_;
    EQHintLine& hint_;
    std::shared_ptr<EQCompareModel> model_; // the list may outlive the window by its fade
    std::unique_ptr<EQCompareLayer> layer_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQCompare)
};

} // namespace synth::ui
