// MacroGroupControllerPreview.cpp -- where the cards would stand once a card that is still being resized is released.
// It runs the very moves the release runs (reflowForResizedModule, settleFaceRoom), reads where they put every card and
// takes everything back before it returns, so a preview and its commit cannot disagree and nothing is left written.
// Nothing paints and no other code runs in between: it is one call on the message thread.
// docs/layout/card-width-steps.md.
#include "MacroGroupController.h"

#include "UI/Graph/GraphCanvasHost.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"

std::vector<MacroGroupController::CardPlace> MacroGroupController::cardPlaces() const {
    std::vector<CardPlace> places;
    for (auto* card : host_.modules())
        if (card != nullptr)
            places.push_back({card, card->getBounds()});
    for (auto* card : host_.macroCards())
        if (card != nullptr)
            places.push_back({card, card->getBounds()});
    return places;
}

std::vector<MacroGroupController::CardPlace> MacroGroupController::planRoomFor(const juce::String& growerKey,
                                                                               juce::Rectangle<int> before) {
    struct NodePlace {
        juce::AudioProcessorGraph::NodeID id;
        juce::var x, y;
    };
    struct MacroPlace {
        juce::String id;
        juce::Rectangle<int> bounds;
        juce::Point<int> preExpandCardOrigin;
        DisplacedRecords displaced;
    };
    auto& macros = host_.getMacros();
    const auto cards = cardPlaces();
    std::vector<NodePlace> nodes;
    for (auto* node : host_.graph().getNodes())
        nodes.push_back({node->nodeID, node->properties["x"], node->properties["y"]});
    std::vector<MacroPlace> folded;
    for (const auto& macro : macros.getAll())
        folded.push_back({macro.id, macro.bounds, macro.preExpandCardOrigin, macro.displaced});
    const auto moduleDisplaced = moduleDisplaced_;
    const auto moduleSizes = moduleSizes_;
    const auto deferredReturns = deferredReturns_;

    planning_ = true;
    if (growerKey.startsWith("m:"))
        settleFaceRoom(growerKey.substring(2), before);
    else
        reflowForResizedModule(
            juce::AudioProcessorGraph::NodeID((juce::uint32)growerKey.substring(2).getLargeIntValue()));
    planning_ = false;
    auto planned = cardPlaces();

    const auto putBack = [](juce::NamedValueSet& properties, const char* name, const juce::var& value) {
        if (value.isVoid())
            properties.remove(name);
        else
            properties.set(name, value);
    };
    for (const auto& was : nodes)
        if (auto* node = host_.graph().getNodeForId(was.id)) {
            putBack(node->properties, "x", was.x);
            putBack(node->properties, "y", was.y);
        }
    for (const auto& was : folded)
        if (auto* macro = macros.find(was.id)) {
            macro->bounds = was.bounds;
            macro->preExpandCardOrigin = was.preExpandCardOrigin;
            macro->displaced = was.displaced;
        }
    moduleDisplaced_ = moduleDisplaced;
    moduleSizes_ = moduleSizes;
    deferredReturns_ = deferredReturns;
    for (const auto& was : cards)
        if (was.card != nullptr)
            was.card->setBounds(was.bounds);
    return planned;
}

// A folded card's face changed its size from `before`: one that got smaller gives its neighbours their way back (what
// it still covers stays), then one that got bigger in either direction pushes what it now covers. The card is already
// at its new size.
void MacroGroupController::settleFaceRoom(const juce::String& macroId, juce::Rectangle<int> before) {
    const auto* card = getMacroCard(macroId);
    if (card == nullptr || before.isEmpty())
        return;
    const auto after = card->getBounds();
    if (after.getWidth() < before.getWidth() || after.getHeight() < before.getHeight())
        returnDisplacedNeighbours(macroId, /*keepBlocked=*/true);
    if (after.getWidth() > before.getWidth() || after.getHeight() > before.getHeight())
        makeRoomFor("m:" + macroId, before);
}
