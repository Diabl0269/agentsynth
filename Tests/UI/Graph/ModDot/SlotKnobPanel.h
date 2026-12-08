#pragma once

// Drives the modulation menu of a knob that takes its cable through a slot (a Drum Kit pad knob, a plugin knob):
// the keys and menus that open it, adding a first source, and closing it. Header-only; not compiled on its own.

#include "../CardBody/CardCanvas.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/ModDot/KnobModSources.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModDot/ModDotPopover.h"
#include "UI/Graph/ModMatrixEndpoints.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace slot_knob_test {

/** Keeps the panel the editor opens, as a window would; destroying `held` closes it. Declare after the canvas. */
struct Panel {
    explicit Panel(cardbody_test::CardCanvas& c)
        : canvas(c) {
        canvas.editor.getModDot().popoverLauncher = [this](std::unique_ptr<juce::Component> content, juce::Component&) {
            held = std::move(content);
        };
    }
    synth::ui::ModDotPopover* get() { return dynamic_cast<synth::ui::ModDotPopover*>(held.get()); }

    /** Picks the existing source on `node` from the list, as a click on its row does. */
    void addSource(cardbody_test::NodeID node) {
        get()->openList();
        for (const auto& item : synth::ui::enumerateModSources(canvas.engine.getGraph()))
            if (item.node == node) {
                get()->addSourcePage().onPick(item);
                return;
            }
        ADD_FAILURE() << "no source offered for the node";
    }

    cardbody_test::CardCanvas& canvas;
    std::unique_ptr<juce::Component> held;
};

/** Tabs through `card` until `wanted` holds the (recorded) keyboard. */
inline bool focusByTab(ModuleComponent& card, const juce::Component& wanted) {
    card.setRecordFocusForTest(true);
    if (!card.enterFromKeyboard())
        return false;
    for (int i = 0; i < 300 && card.getRecordedFocusForTest() != &wanted; ++i)
        card.keyPressed(juce::KeyPress(juce::KeyPress::tabKey));
    return card.getRecordedFocusForTest() == &wanted;
}

/** The first item of the menu Shift+F10 opens on the focused control. */
inline juce::String shiftF10FirstItem(cardbody_test::CardCanvas& canvas, ModuleComponent& card) {
    juce::String first;
    card.setShowContextMenuHookForTest([&first](juce::PopupMenu& menu) {
        juce::PopupMenu::MenuItemIterator it(menu);
        if (it.next())
            first = it.getItem().text;
    });
    canvas.editor.showContextMenuForKeyboardFocus();
    card.setShowContextMenuHookForTest(nullptr);
    return first;
}

inline bool routedTo(cardbody_test::CardCanvas& canvas, cardbody_test::NodeID dest, int channel) {
    for (const auto& routing : canvas.engine.getModulationRoutings())
        if (routing.destNodeID == dest && routing.destChannelIndex == channel)
            return true;
    return false;
}

/** Runs fades although no card is on screen, for as long as it lives. */
struct AnimateOffScreen {
    AnimateOffScreen() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
        synth::ui::setReducedMotionForTest(false);
    }
    ~AnimateOffScreen() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        synth::ui::setReducedMotionForTest(std::nullopt);
    }
};

/** The whole card, painted now. */
inline juce::Image paintCard(ModuleComponent& card) {
    juce::Image image(juce::Image::ARGB, card.getWidth(), card.getHeight(), true);
    juce::Graphics g(image);
    card.paintEntireComponent(g, true);
    return image;
}

/** Pixels of `knob`'s area that differ between two paintings of its card. */
inline int pixelsApart(const juce::Image& a, const juce::Image& b, ModuleComponent& card, const juce::Component& knob) {
    const auto area = card.getLocalArea(&knob, knob.getLocalBounds()).getIntersection(a.getBounds());
    int count = 0;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            count += a.getPixelAt(x, y) != b.getPixelAt(x, y) ? 1 : 0;
    return count;
}

/** The card's 15 Hz tick, after the editor's own. */
inline void tick(cardbody_test::CardCanvas& canvas, ModuleComponent& card) {
    canvas.editor.timerCallback();
    card.timerCallback();
}

/** Gives the slot knob its first source from the menu, takes it away with `remove`, and checks that the ring is still
 *  painted part way through its fade and gone after it. With `redo`, undo is `remove` and redo must bring it back. */
inline void expectRingFadesOut(cardbody_test::CardCanvas& canvas, cardbody_test::NodeID dest, cardbody_test::NodeID lfo,
                               juce::Slider& knob, const std::function<void()>& remove, bool redo) {
    AnimateOffScreen animate;
    Panel panel(canvas);
    auto& card = *canvas.card(dest);
    // The ring is drawn by the app's look and feel.
    synth::theme::AppLookAndFeel lookAndFeel;
    card.setLookAndFeel(&lookAndFeel);
    const juce::ScopeGuard restoreLookAndFeel{[&card] { card.setLookAndFeel(nullptr); }};
    // A muted source holds still, so every painting reads the same ring.
    dynamic_cast<ModuleBase*>(canvas.processor(lfo))->setMuted(true);
    tick(canvas, card);
    const auto bare = paintCard(card);

    ASSERT_TRUE(focusByTab(card, knob));
    ASSERT_TRUE(card.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    panel.addSource(lfo);
    panel.held.reset();
    card.setRecordFocusForTest(false);
    canvas.editor.setHoveredModTarget(std::nullopt);
    tick(canvas, card);
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    tick(canvas, card);
    const auto landed = paintCard(card);
    ASSERT_GT(pixelsApart(bare, landed, card, knob), 40) << "no ring to fade";

    remove();
    ASSERT_TRUE(canvas.engine.getModulationRoutings().empty());
    tick(canvas, card);
    const auto first = paintCard(card);
    EXPECT_EQ(pixelsApart(landed, first, card, knob), 0) << "the first frame still shows the whole ring";
    synth::ui::FadeAmount::stepAllForTest(0.5f);
    const auto half = paintCard(card);
    EXPECT_GT(pixelsApart(first, half, card, knob), 40) << "the ring is not fading";
    EXPECT_GT(pixelsApart(bare, half, card, knob), 40) << "the ring is already gone";
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    tick(canvas, card);
    EXPECT_EQ(pixelsApart(bare, paintCard(card), card, knob), 0) << "after the fade";

    if (!redo)
        return;
    canvas.undo.redo();
    ASSERT_EQ(canvas.engine.getModulationRoutings().size(), 1u);
    ASSERT_EQ(canvas.card(dest), &card) << "redo keeps the card";
    tick(canvas, card);
    const auto start = paintCard(card);
    synth::ui::FadeAmount::stepAllForTest(0.5f);
    const auto back = paintCard(card);
    EXPECT_GT(pixelsApart(start, back, card, knob), 40) << "redo does not fade the ring in";
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    tick(canvas, card);
    EXPECT_EQ(pixelsApart(landed, paintCard(card), card, knob), 0) << "redo ends on the same ring";
}

} // namespace slot_knob_test
