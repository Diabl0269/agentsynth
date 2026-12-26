// The one dot on a closed card tab or an unpicked Drum Kit pad, and the panel a click on it opens: where the dot is,
// click against drag, the list it shows, removing and undoing rows, and its keys. docs/layout/cables.md.

#include "../CardBody/CardCanvas.h"
#include "../CardBody/TabbedCardLayouts.h"
#include "../GraphEditor/GraphEditorTestHelpers.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/Pluck/PluckModule.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Graph/ModDot/ModDotButton.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModDot/ModDotPanelFrame.h"
#include "UI/Graph/ModDot/ModDotSourceRow.h"
#include "UI/Graph/ModDot/ModDotTabPanel.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadGrid.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/DrumKitChrome.h"

using namespace cardbody_test;
using synth::ui::ModDotTabPanel;

namespace {

// A Pluck with String, Pick and Tune tabs: an LFO on Decay, then one on Brightness (both on String), one on Pick
// position, and the Tune tab shown. Holds the panel the editor opens, as a window would.
struct TabDotRig {
    CardCanvas canvas;
    NodeID pluckId;
    ModuleComponent* card = nullptr;
    synth::ui::CardSegmentedSwitch* strip = nullptr;
    int decay = -1, brightness = -1, pick = -1;
    std::unique_ptr<juce::Component> held;
    juce::Component* anchor = nullptr;

    TabDotRig() {
        auto pluck = std::make_unique<PluckModule>();
        for (const auto& t : pluck->getModulationTargets()) {
            if (t.paramId == "decay")
                decay = t.channelIndex;
            if (t.paramId == "brightness")
                brightness = t.channelIndex;
            if (t.paramId == "pickPosition")
                pick = t.channelIndex;
        }
        pluckId = canvas.add(std::move(pluck), 700, 60, tabbedLayout("Pluck"));
        int y = 40;
        for (const int channel : {decay, brightness, pick}) {
            const auto lfo = canvas.add(synth::AIStateMapper::createModule("LFO"), 0, y);
            canvas.engine.addModRouting(lfo, 0, pluckId, channel);
            y += 300;
        }
        refresh();
        card = canvas.card(pluckId);
        for (auto* child : card->getChildren())
            if (child->getComponentID() == "cardTabStrip")
                strip = dynamic_cast<synth::ui::CardSegmentedSwitch*>(child);
        strip->setSelectedIndex(2, juce::sendNotificationSync);
        refresh();
        canvas.editor.getModDot().popoverLauncher = [this](std::unique_ptr<juce::Component> content,
                                                           juce::Component& a) {
            anchor = &a;
            held = std::move(content);
            if (auto* panel = dynamic_cast<ModDotTabPanel*>(held.get()))
                panel->onDismiss = [this] { held.reset(); };
        };
    }
    ~TabDotRig() { held.reset(); }

    void refresh() {
        canvas.editor.updateComponents();
        canvas.editor.timerCallback();
    }
    ModDotTabPanel* panel() { return dynamic_cast<ModDotTabPanel*>(held.get()); }
    synth::ui::ModDotButton* dot(int channel) { return card->getParkedDotButton(card->parkedCableSlot(channel)); }
    juce::Point<int> dotCentre(int channel) { return dot(channel)->getBounds().getCentre(); }

    // A press and release on the card, `move` px apart, as the card receives them over a parked dot.
    void press(juce::Point<int> at, int move = 0) {
        const auto to = at + juce::Point<int>(move, 0);
        card->mouseDown(makeModuleClickWithMods(*card, at, plainLeftClick()));
        if (move != 0)
            card->mouseDrag(makeModuleClickWithMods(*card, to, plainLeftClick()));
        card->mouseUp(makeModuleClickWithMods(*card, to, plainLeftClick()));
    }
};

} // namespace

TEST(ModDotTabPanel, EachHiddenTabHasOneNamedDotOnItsRightEdge) {
    TabDotRig rig;
    ASSERT_NE(rig.dot(rig.decay), nullptr);
    EXPECT_EQ(rig.dot(rig.decay), rig.dot(rig.brightness)) << "one dot for the whole tab";
    ASSERT_NE(rig.dot(rig.pick), nullptr);
    EXPECT_NE(rig.dot(rig.pick), rig.dot(rig.decay));
    EXPECT_EQ(rig.dot(rig.decay)->getTitle(), "String, 2 modulations");
    EXPECT_EQ(rig.dot(rig.pick)->getTitle(), "Pick, 1 modulation");
    EXPECT_EQ(rig.dot(rig.decay)->getTooltip(),
              "2 modulations under String. Click to see them, drag to connect another source.");
    auto* tab = rig.strip->getSegment(0); // String
    ASSERT_NE(tab, nullptr);
    const auto area = rig.card->getLocalArea(tab, tab->getLocalBounds()).toFloat();
    const auto centre = rig.dot(rig.decay)->getBounds().toFloat().getCentre();
    EXPECT_NEAR(centre.x, area.getRight() - 13.5f, 1.0f);
    EXPECT_NEAR(centre.y, area.getCentreY(), 1.0f);
}

TEST(ModDotTabPanel, AClickOpensThePanelWithoutPickingTheTabAndASecondOneClosesIt) {
    TabDotRig rig;
    const auto at = rig.dotCentre(rig.decay);
    rig.press(at, /*move=*/2);
    ASSERT_NE(rig.panel(), nullptr) << "a press that moves under 3 px is a click";
    EXPECT_FALSE(rig.canvas.editor.isCableDragFrom(*rig.card));
    EXPECT_EQ(rig.strip->getSelectedIndex(), 2) << "the tab did not switch";
    EXPECT_EQ(rig.anchor, rig.dot(rig.decay)) << "the panel grows out of the dot";
    rig.press(at);
    EXPECT_EQ(rig.panel(), nullptr);
}

TEST(ModDotTabPanel, ADragPicksUpTheCableConnectedLastAndOpensNothing) {
    TabDotRig rig;
    const auto at = rig.dotCentre(rig.decay);
    EXPECT_EQ(rig.card->parkedDotChannelAt(at), rig.brightness) << "Brightness was connected after Decay";
    rig.card->mouseDown(makeModuleClickWithMods(*rig.card, at, plainLeftClick()));
    EXPECT_FALSE(rig.canvas.editor.isCableDragFrom(*rig.card));
    rig.card->mouseDrag(makeModuleClickWithMods(*rig.card, at + juce::Point<int>(4, 0), plainLeftClick()));
    EXPECT_TRUE(rig.canvas.editor.isCableDragFrom(*rig.card));
    EXPECT_EQ(rig.panel(), nullptr);
    EXPECT_LE(rig.card->cableDragAnchor(rig.brightness, true).getDistanceFrom(at), 1)
        << "the wire leaves from the dot, not from an unrelated knob";
    rig.canvas.editor.cancelLiveDragGestures();
}

TEST(ModDotTabPanel, ADragDroppedOnAnotherSourceModulatesTheKnobItWasPickedFrom) {
    TabDotRig rig;
    const auto other = rig.canvas.add(synth::AIStateMapper::createModule("LFO"), 0, 940);
    rig.refresh();
    const auto at = rig.dotCentre(rig.decay);
    rig.card->mouseDown(makeModuleClickWithMods(*rig.card, at, plainLeftClick()));
    rig.card->mouseDrag(makeModuleClickWithMods(*rig.card, at + juce::Point<int>(4, 0), plainLeftClick()));
    auto* lfo = rig.canvas.card(other);
    ASSERT_NE(lfo, nullptr);
    rig.canvas.editor.endConnectionDrag(lfo->localPointToGlobal(lfo->getPortCenter(0, false)));
    const auto routings = rig.canvas.engine.getModulationRoutings();
    EXPECT_TRUE(std::any_of(routings.begin(), routings.end(), [&](const auto& r) {
        return r.sourceNodeID == other && r.destChannelIndex == rig.brightness;
    }));
}

TEST(ModDotTabPanel, ItListsExactlyTheTabsModulationsBypassedOnesIncluded) {
    TabDotRig rig;
    const auto routings = rig.canvas.engine.getModulationRoutings();
    ASSERT_FALSE(routings.empty());
    for (const auto& routing : routings)
        if (routing.destChannelIndex == rig.decay)
            rig.canvas.engine.getGraph().getNodeForId(routing.attenuverterNodeID)->setBypassed(true);
    rig.refresh();
    rig.press(rig.dotCentre(rig.decay));
    auto* panel = rig.panel();
    ASSERT_NE(panel, nullptr);
    EXPECT_EQ(panel->titleText(), "String: 2 modulations");
    ASSERT_EQ(panel->groupCount(), 2) << "one group per knob under String, none for Pick's";
    for (int i = 0; i < 2; ++i) {
        EXPECT_EQ(panel->groupAt(i)->rowCount(), 1);
        EXPECT_NE(panel->groupAt(i)->headingButton(), nullptr);
    }
}

TEST(ModDotTabPanel, DeleteRemovesARowUndoBringsItBackAndTheLastOneClosesThePanel) {
    TabDotRig rig;
    rig.press(rig.dotCentre(rig.decay));
    ASSERT_NE(rig.panel(), nullptr);
    const auto removeFirst = [&] {
        for (int i = 0; i < rig.panel()->groupCount(); ++i)
            if (auto* page = rig.panel()->groupAt(i); page->rowCount() > 0) {
                EXPECT_TRUE(page->rowAt(0)->keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
                return;
            }
        ADD_FAILURE() << "no row left to remove";
    };

    removeFirst();
    rig.refresh();
    ASSERT_NE(rig.panel(), nullptr);
    EXPECT_EQ(rig.panel()->titleText(), "String: 1 modulation");
    EXPECT_EQ(rig.canvas.engine.getModulationRoutings().size(), 2u);

    ASSERT_TRUE(rig.canvas.undo.undo());
    rig.refresh();
    ASSERT_NE(rig.panel(), nullptr);
    EXPECT_EQ(rig.panel()->titleText(), "String: 2 modulations") << "the row is back, on a live routing";
    EXPECT_EQ(rig.panel()->groupCount(), 2);

    removeFirst();
    rig.refresh();
    removeFirst();
    rig.refresh();
    EXPECT_EQ(rig.panel(), nullptr);
    EXPECT_EQ(rig.dot(rig.decay), nullptr) << "the dot leaves with the last cable";
}

TEST(ModDotTabPanel, AHeadingShowsItsTabAndClosesThePanel) {
    TabDotRig rig;
    rig.press(rig.dotCentre(rig.decay));
    ASSERT_NE(rig.panel(), nullptr);
    auto* heading = rig.panel()->groupAt(0)->headingButton();
    ASSERT_NE(heading, nullptr);
    EXPECT_TRUE(static_cast<juce::Component*>(heading)->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    for (int i = 0; i < 20 && rig.panel() != nullptr; ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    EXPECT_EQ(rig.panel(), nullptr);
    EXPECT_EQ(rig.strip->getSelectedIndex(), 0);
}

TEST(ModDotTabPanel, EscapeClosesItAndTheDotAnswersReturn) {
    TabDotRig rig;
    ASSERT_TRUE(
        static_cast<juce::Component*>(rig.dot(rig.decay))->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    for (int i = 0; i < 20 && rig.panel() == nullptr; ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    ASSERT_NE(rig.panel(), nullptr);
    EXPECT_TRUE(rig.panel()->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_EQ(rig.panel(), nullptr);
}

TEST(ModDotTabPanel, ThePanelSitsBesideTheTabDotWithItsArrowOnIt) {
    TabDotRig rig;
    rig.press(rig.dotCentre(rig.decay));
    ASSERT_NE(rig.panel(), nullptr);
    rig.panel()->onDismiss = nullptr;
    const juce::Rectangle<int> screen(0, 0, 1200, 800), dot(200, 300, 16, 16);
    rig.panel()->setMaxHeight(600);
    synth::ui::ModDotPanelFrame frame(std::move(rig.held), *rig.anchor, dot, screen);
    const auto& placed = frame.placement();
    EXPECT_TRUE(placed.arrowOnLeft);
    EXPECT_GE(frame.getX() + placed.panel.getX(), dot.getRight());
    EXPECT_EQ(frame.getY() + placed.tipY, dot.getCentreY());
}

TEST(ModDotTabPanel, APadsDotClicksOpenTheSamePanelAndADragStillPicksTheCableUp) {
    CardCanvas canvas;
    const auto kitId = canvas.add(std::make_unique<DrumKitModule>(), 700, 60);
    auto& kit = *dynamic_cast<DrumKitModule*>(canvas.processor(kitId));
    const int channel = kit.bindModSlot("pad1Level");
    const auto lfo = canvas.add(synth::AIStateMapper::createModule("LFO"), 0, 0);
    canvas.engine.addModRouting(lfo, 0, kitId, channel);
    canvas.editor.updateComponents();
    canvas.editor.timerCallback();
    auto& card = *canvas.card(kitId);
    auto& grid = dynamic_cast<synth::ui::DrumKitChrome*>(card.getInstrumentChrome())->getPads().grid();
    grid.mouseDown(makeModuleClickWithMods(grid, grid.padBounds(1).getCentre(), plainLeftClick()));
    canvas.editor.updateComponents();
    canvas.editor.timerCallback();

    auto* dot = card.getParkedDotButton(card.parkedCableSlot(channel));
    ASSERT_NE(dot, nullptr);
    EXPECT_EQ(dot->getTitle(), kit.pad(0).name + ", 1 modulation");
    std::unique_ptr<juce::Component> held;
    canvas.editor.getModDot().popoverLauncher = [&held](std::unique_ptr<juce::Component> content, juce::Component&) {
        held = std::move(content);
    };
    const auto at = dot->getBounds().getCentre();
    card.mouseDown(makeModuleClickWithMods(card, at, plainLeftClick()));
    card.mouseUp(makeModuleClickWithMods(card, at, plainLeftClick()));
    auto* panel = dynamic_cast<ModDotTabPanel*>(held.get());
    ASSERT_NE(panel, nullptr);
    EXPECT_EQ(panel->titleText(), kit.pad(0).name + ": 1 modulation");
    EXPECT_EQ(grid.picked(), 1) << "no pad was picked by the click";
    held.reset();

    card.mouseDown(makeModuleClickWithMods(card, at, plainLeftClick()));
    card.mouseDrag(makeModuleClickWithMods(card, at + juce::Point<int>(0, 8), plainLeftClick()));
    EXPECT_TRUE(canvas.editor.isCableDragFrom(card));
    EXPECT_EQ(grid.picked(), 1);
    EXPECT_LE(card.cableDragAnchor(channel, true).getDistanceFrom(at), 1) << "the wire leaves from the tile's dot";
    canvas.editor.cancelLiveDragGestures();
}
