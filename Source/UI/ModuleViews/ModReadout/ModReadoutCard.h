#pragma once

// A module card's readout buttons: one beside Show Envelope on the ADSR, and on the LFO one at the end of the curve
// toolbar (Custom) and one on the Shape row (every other shape), cross-fading with the toolbar.

#include "ModReadoutTrigger.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class GraphEditor;

namespace synth::ui {

class ModReadoutCard final : private juce::KeyListener {
public:
    static constexpr int kSide = kCardChipComponentSide;

    /** `card` holds the buttons; `source` is its node; `curve` (may be null) is the curve it can be drawn on. */
    ModReadoutCard(juce::Component& card, GraphEditor& editor, juce::AudioProcessorGraph::NodeID source,
                   juce::Component* curve, bool hasToolbar);
    ~ModReadoutCard() override;

    /** Greys or lights the buttons for the cables there are now. */
    void syncAvailability();

    /** The button beside the curve tools, or the ADSR's beside Show Envelope. */
    ModReadoutTrigger& toolButton() noexcept { return *tool_; }
    /** The LFO's Shape row button; null on an envelope. */
    ModReadoutTrigger* shapeRowButton() noexcept { return row_.get(); }
    /** Shows the Shape row button at `alpha` (0 hides it): the toolbar's fade, inverted. */
    void setShapeRowAlpha(float alpha);

private:
    std::unique_ptr<ModReadoutTrigger> makeButton(juce::Component& card, GraphEditor& editor,
                                                  juce::AudioProcessorGraph::NodeID source);
    bool keyPressed(const juce::KeyPress& key, juce::Component* from) override;

    juce::Component::SafePointer<juce::Component> curve_;
    juce::Component& card_;
    std::unique_ptr<ModReadoutTrigger> tool_;
    std::unique_ptr<ModReadoutTrigger> row_;
};

} // namespace synth::ui
