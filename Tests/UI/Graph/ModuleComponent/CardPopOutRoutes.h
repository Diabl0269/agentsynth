#pragma once

// The check the card editor route tests share (suite CardPopOutRoutes, in CardPopOutRoutesTests.cpp and, for the cards
// with a shapes window, ModuleComponentMorphShapesCardTests.cpp). Header-only.

#include "../CardBody/CardCanvas.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include <functional>

namespace card_routes_test {

// Drives the button, a double-click and the "cardOpenEditor" key on `id`'s card; each must add `window` to `opened`
// once. `closeAll` drops whatever the hooks kept.
inline void expectThreeRoutes(cardbody_test::CardCanvas& canvas, juce::AudioProcessorGraph::NodeID id,
                              juce::StringArray& opened, const std::function<void()>& closeAll,
                              const juce::String& window) {
    auto* card = canvas.card(id);
    ASSERT_NE(card, nullptr);
    card->timerCallback(); // the card's gated tick settles the state a button follows
    auto* button = card->cardEditorButton();
    ASSERT_NE(button, nullptr) << window;
    EXPECT_TRUE(button->isVisible()) << window;
    const auto expectOne = [&](const char* route) {
        EXPECT_EQ(opened, juce::StringArray{window}) << route;
        closeAll();
        opened.clear();
    };

    button->onClick();
    expectOne("the button");

    // The card's own background, low in the left edge: under no control.
    card->mouseDoubleClick(
        cardbody_test::mouseAt(*card, {3.0f, (float)card->getHeight() - 3.0f}, juce::ModifierKeys(), 2));
    expectOne("a double-click on the card");

    canvas.editor.selectModule(id, false);
    EXPECT_TRUE(canvas.editor.getCardKeyboard().keyPressed(juce::KeyPress('e'))) << window;
    expectOne("the key");
}

} // namespace card_routes_test
