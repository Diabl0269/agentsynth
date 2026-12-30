// ModuleComponentEQCompare.h -- Compare on the Parametric EQ card (docs/layout/visualizers.md#compare-on-the-card): the
// button and the compared names in the row above the curve, the same list the All EQs window uses, and the compared
// lines and red ranges behind the card's curve.
#pragma once

#include "UI/Layout/UIAnimation.h"
#include "UI/ModuleViews/EQCompare/EQCompareModel.h"
#include "UI/ModuleViews/EQCompare/EQComparedNames.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

class EQCurveComponent;
class GraphEditor;

namespace synth::ui {

class EQCompareLayer;
class EQCompareMenu;
class EqLineButton;

/** Message thread only. Owned by an EQ card, and destroyed before its curve. Nothing is asked of the project and
 *  nothing is listened to until something is ticked or the list is opened. */
class EQCardCompare : private EQCompareModel::Listener {
public:
    EQCardCompare(juce::Component& card, GraphEditor& editor, juce::AudioProcessorGraph::NodeID node,
                  EQCurveComponent& curve);
    ~EQCardCompare() override;

    /** `row` is the room from the plot's left edge to the card's icons, `plot` the curve's bounds. With no project to
     *  compare with, nothing is shown. */
    void layOut(juce::Rectangle<int> row, juce::Rectangle<int> plot);

    /** The ticks the All EQs window takes over when this card opens it; none while nothing is compared. */
    std::optional<std::vector<juce::String>> ticksToCopy() const;

    /** The Compare button; null without a project to compare with. */
    juce::Button* button() const noexcept;
    /** Tests. */
    EQComparedNames* getNames() const noexcept { return names_.get(); }
    EQCompareModel* getModel() const noexcept { return model_.get(); }
    EQCompareLayer* getLayer() const noexcept { return layer_.get(); }
    bool isListOpen() const;
    /** Takes a running change of the row to `progress`. */
    void stepForTest(float progress) { frame(progress); }

private:
    class Watcher;

    void compareChanged() override { update(true); }
    void create();
    juce::String uuid(bool makeOne) const;
    void makeModel(const juce::String& eq);
    void openList();
    void update(bool animate);
    void frame(float progress);
    void placeRow();
    void shownChanged();

    juce::Component& card_;
    GraphEditor& editor_;
    const juce::AudioProcessorGraph::NodeID node_;
    EQCurveComponent& curve_;
    std::unique_ptr<EqLineButton> button_;
    std::unique_ptr<EQComparedNames> names_;
    std::unique_ptr<EQCompareMenu> menu_;
    std::shared_ptr<EQCompareModel> model_; // the list may outlive the card by its fade
    std::unique_ptr<EQCompareLayer> layer_;
    std::unique_ptr<Watcher> watcher_;

    juce::Rectangle<int> row_, plot_;
    float width_ = 0.0f, widthFrom_ = 0.0f, widthTo_ = 0.0f;
    float litFrom_ = 0.0f, litTo_ = 0.0f;
    std::vector<EQComparedNames::Placed> placed_;
    juce::String label_;   // what the button ends the change saying
    bool laidOut_ = false; // the first layout lands: a card built again does not replay the row's entrance
    juce::VBlankAnimatorUpdater updater_;
    AnimationDriver driver_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQCardCompare)
};

} // namespace synth::ui
