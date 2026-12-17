#include "AiCardDragSource.h"
#include "ChatFieldDrop.h"
#include "UI/Layout/DragChipImage.h"

namespace synth {

// Concern: an AI card as a drag source for the request field.

AiCardDragSource::AiCardDragSource(juce::Component& card, std::int64_t messageId, juce::String title)
    : card_(card)
    , id_(messageId)
    , title_(std::move(title)) {
    card_.addMouseListener(this, false); // the card's own events: its buttons and fields keep theirs
}

AiCardDragSource::~AiCardDragSource() { card_.removeMouseListener(this); }

void AiCardDragSource::mouseDown(const juce::MouseEvent& e) {
    pressed_ = e.originalComponent == &card_ && e.mods.isLeftButtonDown();
}

void AiCardDragSource::mouseDrag(const juce::MouseEvent& e) {
    if (!pressed_ || e.getDistanceFromDragStart() < kStartDistancePx)
        return;
    pressed_ = false;
    const auto image = synth::ui::makeDragChipImage(card_, title_);
    if (start)
        start(ChatFieldDrop::cardDescription(id_), image);
    else if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(&card_))
        container->startDragging(ChatFieldDrop::cardDescription(id_), &card_, image, false);
}

} // namespace synth
