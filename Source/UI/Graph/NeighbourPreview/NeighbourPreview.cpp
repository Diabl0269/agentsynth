#include "NeighbourPreview.h"

#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"

NeighbourPreview::NeighbourPreview(GraphEditor& editor)
    : editor_(&editor) {}

void NeighbourPreview::rememberHome(const juce::Component& grower) {
    auto* editor = static_cast<GraphEditor*>(editor_.getComponent());
    for (const auto& place : editor->getMacroController().cardPlaces())
        if (place.card != nullptr && place.card != &grower)
            home_.emplace_back(place.card, place.bounds);
}

void NeighbourPreview::show(const juce::String& key, juce::Component& card, juce::Point<int> size,
                            juce::Rectangle<int> before) {
    auto* editor = static_cast<GraphEditor*>(editor_.getComponent());
    if (editor == nullptr)
        return;
    CardGlideAnimator::Scope glide(editor->getCardGlide());
    const auto hullsBefore = editor->snapshotPaintedHulls();
    putBack();
    rememberHome(card);
    const auto drawn = card.getBounds();
    card.setBounds(before.withSize(size.x, size.y));
    auto places = editor->getMacroController().planRoomFor(key, before);
    card.setBounds(drawn);
    std::erase_if(places, [&card](const auto& place) { return place.card == &card; });
    editor->getMacroController().showCardsAt(places);
    editor->refreshCanvasFrame(CanvasFrame::Mode::GrowOnly);
    editor->glideHullsFrom(hullsBefore);
    editor->notifyModuleContentChanged();
}

void NeighbourPreview::sendHome() {
    auto* editor = static_cast<GraphEditor*>(editor_.getComponent());
    if (editor == nullptr || home_.empty())
        return;
    CardGlideAnimator::Scope glide(editor->getCardGlide());
    const auto hullsBefore = editor->snapshotPaintedHulls();
    putBack();
    editor->glideHullsFrom(hullsBefore);
    editor->notifyModuleContentChanged();
}

void NeighbourPreview::putBack() {
    std::vector<MacroGroupController::CardPlace> places;
    for (const auto& [card, bounds] : std::exchange(home_, {}))
        places.push_back({card, bounds});
    if (auto* editor = static_cast<GraphEditor*>(editor_.getComponent()))
        editor->getMacroController().showCardsAt(places);
}
