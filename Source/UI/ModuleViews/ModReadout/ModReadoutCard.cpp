#include "ModReadoutCard.h"

#include "UI/Graph/GraphEditor/GraphEditor.h"

namespace synth::ui {

ModReadoutCard::ModReadoutCard(juce::Component& card, GraphEditor& editor, juce::AudioProcessorGraph::NodeID source,
                               juce::Component* curve, bool hasToolbar)
    : curve_(curve)
    , card_(card)
    , tool_(makeButton(card, editor, source)) {
    if (hasToolbar) {
        row_ = makeButton(card, editor, source);
        row_->setComponentID("modReadoutShapeRowButton"); // its sibling keeps "modReadoutButton"
    }
    // Esc on the curve or the card closes the panel opened from them, without the keys ever having left.
    card_.addKeyListener(this);
    if (curve_ != nullptr)
        curve_->addKeyListener(this);
}

ModReadoutCard::~ModReadoutCard() {
    card_.removeKeyListener(this);
    if (curve_ != nullptr)
        curve_->removeKeyListener(this);
}

std::unique_ptr<ModReadoutTrigger> ModReadoutCard::makeButton(juce::Component& card, GraphEditor& editor,
                                                              juce::AudioProcessorGraph::NodeID source) {
    auto button = std::make_unique<ModReadoutTrigger>(editor, "Show What This Moves");
    auto* raw = button.get();
    button->query = [source] { return ModReadoutQuery{source, {}}; };
    // Beside the card on either side, level with the button, so the card and its curve stay uncovered.
    button->anchorArea = [raw, &card] {
        const auto own = raw->getScreenBounds();
        const auto outer = card.getScreenBounds();
        return own.withX(outer.getX()).withWidth(outer.getWidth());
    };
    button->keepOpenAt = [this](juce::Point<int> point) {
        return curve_ != nullptr && curve_->isShowing() && curve_->getScreenBounds().contains(point);
    };
    card.addChildComponent(*button);
    button->setVisible(true);
    return button;
}

void ModReadoutCard::syncAvailability() {
    tool_->syncAvailability();
    if (row_ != nullptr)
        row_->syncAvailability();
}

void ModReadoutCard::setShapeRowAlpha(float alpha) {
    if (row_ == nullptr)
        return;
    row_->setAlpha(alpha);
    row_->setVisible(alpha > 0.01f);
}

bool ModReadoutCard::keyPressed(const juce::KeyPress& key, juce::Component*) {
    auto* open = openModReadout();
    if (key != juce::KeyPress::escapeKey || (open != tool_.get() && (row_ == nullptr || open != row_.get())))
        return false;
    open->close();
    return true;
}

} // namespace synth::ui
