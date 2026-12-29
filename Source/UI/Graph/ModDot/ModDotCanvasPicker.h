#pragma once

// "Pick on canvas": a transparent layer over the graph canvas that takes every press while the knob's panel or a
// jack's panel waits for something to be pointed at. The top card under the pointer decides, most exact first: a jack,
// a knob, then the module itself. What can be picked wears a thin outline, the rest fades back, the thing under the
// pointer is outlined in full with its jacks and knobs marked, and a label beside the pointer says what a press would
// do. The owner judges every hit and does the edit; the layer never edits the graph. When a module needs a choice the
// owner opens the list here. docs/layout/cables.md#picking-on-the-canvas, docs/modules/modulation.md#the-mod-dot-menu.

#include "UI/Graph/CanvasPick/PickChoiceList.h"
#include "UI/Graph/CanvasPick/PickPointerLabel.h"
#include "UI/Layout/FadeAmount.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

class GraphEditor;
class ModuleComponent;

namespace synth::ui {

class ModDotCanvasPicker final : public juce::Component {
public:
    /** What is under a point: a jack (`index` is the visible jack), a knob (`index` is its raw CV channel, or the
     *  stand-in ModuleComponent::getModTargetPortForPoint gives a knob with no slot yet), or the module's body. */
    struct Hit {
        enum class Kind { Module, Jack, Knob };
        Kind kind = Kind::Module;
        juce::AudioProcessorGraph::NodeID node;
        juce::Rectangle<int> area; // in the card's own space; empty for a module
        int index = 0;
        bool isInput = false;
        bool isMidi = false;

        bool sameAs(const Hit& o) const noexcept {
            return kind == o.kind && node == o.node && index == o.index && isInput == o.isInput && isMidi == o.isMidi;
        }
    };
    /** The owner's word on a hit: whether a press on it does something, and what the pointer says there. */
    struct Verdict {
        bool pickable = false;
        juce::String label;
    };
    struct Rules {
        std::function<Verdict(const Hit&)> judge;
        bool knobs = false; // knobs are targets; without it a press on a knob is a press on its module
        juce::String title; // the layer's accessible name
    };

    ModDotCanvasPicker(GraphEditor& editor, Rules rules);
    /** Whole modules only, with no words at the pointer. */
    ModDotCanvasPicker(GraphEditor& editor, std::function<bool(juce::AudioProcessorGraph::NodeID)> isEligible);
    ~ModDotCanvasPicker() override;

    /** Covers `editor` and starts taking presses. */
    void begin();
    /** Stops taking presses and keys at once; the outlines fade out, then the layer leaves its parent (at once when
     *  the canvas is not on screen). The owner keeps the layer alive until then. */
    void end();
    /** What can be picked changed (a cable or module came or went): asks the owner again. */
    void targetsChanged();

    /** The jack, knob or module under `screenPoint`, whether or not it can be picked. */
    std::optional<Hit> hitAt(juce::Point<int> screenPoint) const;
    /** The module that a press at `screenPoint` picks, or an invalid id. */
    juce::AudioProcessorGraph::NodeID eligibleNodeAt(juce::Point<int> screenPoint) const;
    /** The jack or knob that a press at `screenPoint` picks. */
    std::optional<Hit> eligibleJackAt(juce::Point<int> screenPoint) const;
    /** A press landed on something that can be picked. The layer is still up: the owner ends it. */
    std::function<void(const Hit&, juce::Point<int> screenPoint)> onPicked;
    /** Esc was pressed with the layer holding the keyboard and no list open. */
    std::function<void()> onEscape;

    /** Opens the list of `choices` at `screenPoint`; picking goes on underneath until `onPick` ends it. */
    void showChoices(const juce::String& header, std::vector<PickChoice> choices, juce::Point<int> screenPoint,
                     std::function<void(int)> onPick);
    /** The open list, or null. */
    PickChoiceList* choiceList() const noexcept;
    /** A key that reached the owner's panel instead of the open list. True when the list took it. */
    bool handleChoiceKey(const juce::KeyPress& key);

    float getOutlineAlphaForTest() const noexcept { return outline_.value(); }
    bool isOutlineFadingForTest() const noexcept { return outline_.isFading(); }
    juce::String labelText() const { return label_.text(); }

    void paint(juce::Graphics& g) override;
    void parentSizeChanged() override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    /** One card as it was judged: whether any part of it can be picked, and which of its jacks and knobs. */
    struct CardMarks {
        juce::AudioProcessorGraph::NodeID node;
        bool pickable = false;
        std::vector<Hit> spots;
    };
    std::vector<Hit> spotsOf(ModuleComponent& card) const;
    const CardMarks* marksOf(juce::AudioProcessorGraph::NodeID node) const;
    void setHovered(std::optional<Hit> hit, bool pickable);
    void closeChoices();
    void leaveParent();
    juce::Rectangle<float> bodyOf(const juce::Component& card) const;
    juce::Rectangle<float> areaOf(const ModuleComponent& card, const Hit& spot) const;
    void paintRest(juce::Graphics& g) const;
    void paintHovered(juce::Graphics& g) const;

    GraphEditor& editor_;
    Rules rules_;
    std::vector<CardMarks> marks_;
    std::optional<Hit> hovered_;    // what the pointer is on, on a card with something to pick
    std::optional<Hit> outlined_;   // what the full outline is on; stays while it fades out
    bool outlinedPickable_ = false; // a press on it picks it, not only something else on its card
    FadeAmount mode_{*this};        // the thin outlines and the faded-back rest
    FadeAmount outline_{*this};
    PickPointerLabel label_;
    std::unique_ptr<PickChoiceList> choices_;
    std::unique_ptr<PickChoiceList> retiredChoices_;
};

} // namespace synth::ui
