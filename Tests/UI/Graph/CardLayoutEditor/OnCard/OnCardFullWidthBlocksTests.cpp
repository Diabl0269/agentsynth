// OnCardFullWidthBlocksTests.cpp -- while Edit Layout draws a card wider than it is laid out, everything that spans the
// card (pictures, panels, chrome) widens with it and stands where the write then puts it. Sweeps every module type in
// the factory, so a new card or a new block is covered without being listed. Bug kind: motion-out-of-step.

#include "../../../Theme/ThemeSweep/ThemeSweepSurfaces.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/CardWidthSteps.h"
#include "OnCardTestHelpers.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLaneView.h"
#include "UI/Layout/EdgeResizeHandle.h"
#include <typeinfo>

using namespace oncard_test;

namespace {

// Puts every choice the card offers that opens more card (a Custom wave or response, a sampler instrument) on it.
void pickVariant(juce::AudioProcessor& module) {
    for (auto* parameter : module.getParameters())
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(parameter))
            for (const auto* wanted : {"Custom", "Instrument"})
                if (const int at = choice->choices.indexOf(wanted); at >= 0)
                    *choice = at;
}

// Turns on every optional panel: each "Show ..." toggle, in the header, a footer row or on a picture.
void showEveryPanel(ModuleComponent& card) {
    for (int pass = 0; pass < 2; ++pass) { // a panel shown can bring a toggle of its own
        std::vector<juce::ToggleButton*> toggles;
        for (auto* child : card.getChildren())
            if (auto* toggle = dynamic_cast<juce::ToggleButton*>(child))
                toggles.push_back(toggle);
        for (auto* toggle : toggles)
            if ((toggle->getTitle() + toggle->getButtonText()).contains("Show ") && !toggle->getToggleState())
                toggle->setToggleState(true, juce::sendNotificationSync);
    }
}

// The card under its built-in layout (the rig's own add gives a Filter a row layout instead).
NodeID addDefault(OnCardRig& rig, std::unique_ptr<juce::AudioProcessor> module) {
    const auto id = rig.canvas.add(std::move(module), 200, 200);
    rig.canvas.editor.updateComponents();
    return id;
}

using Placed = std::vector<std::pair<juce::String, juce::Rectangle<int>>>; // name, bounds

// The card's visible direct children wider than half of it: the ones that span it, each named by its class and its
// place among that class, which survives a write that builds the card again. The editor's overlay parts are not the
// card's children.
Placed spanning(ModuleComponent& card) {
    Placed out;
    std::map<juce::String, int> seen;
    for (auto* child : card.getChildren()) {
        const juce::String type = typeid(*child).name();
        const auto name = type + " #" + juce::String(seen[type]++);
        if (child->isVisible() && child->getWidth() > card.getWidth() / 2)
            out.emplace_back(name, child->getBounds());
    }
    return out;
}

// Every visible child by the same name, spanning or not.
std::map<juce::String, juce::Rectangle<int>> children(ModuleComponent& card) {
    std::map<juce::String, juce::Rectangle<int>> out;
    std::map<juce::String, int> seen;
    for (auto* child : card.getChildren()) {
        const juce::String type = typeid(*child).name();
        const auto name = type + " #" + juce::String(seen[type]++);
        if (child->isVisible())
            out[name] = child->getBounds();
    }
    return out;
}

} // namespace

TEST(OnCardFullWidthBlocks, EveryBlockThatSpansACardFollowsAPreviewedWidthAndStandsWhereTheWritePutsIt) {
    std::set<juce::String> widened, skipped, blockTypes;
    int compared = 0;
    for (const auto& name : synth::test::theme_sweep::moduleTypeNames()) {
        const juce::String type(name);
        for (const bool variant : {false, true}) {
            OnCardRig rig;
            auto module = synth::AIStateMapper::createModule(type);
            if (variant)
                pickVariant(*module);
            const auto id = addDefault(rig, std::move(module));
            auto* card = rig.card(id);
            if (card == nullptr) {
                skipped.insert(type);
                continue;
            }
            showEveryPanel(*card);
            auto* editor = rig.openOnCard(id);
            if (editor == nullptr || editor->getWidthHandleForTest() == nullptr) {
                skipped.insert(type);
                continue;
            }
            card = rig.card(id);
            const auto what = type + (variant ? " (Custom / Instrument)" : "");
            const auto rest = card->getBounds();
            // The width one press of Right on the edge handle writes.
            const double from = synth::cardwidth::smallestStepFitting(rest.getWidth());
            const int wider = synth::cardwidth::stepWidthPx(synth::cardwidth::stepBy(from, +1, rest.getWidth()));
            if (wider <= rest.getWidth())
                continue; // already the widest
            const auto before = spanning(*card);

            editor->previewWidthForTest(wider - rest.getWidth());
            ASSERT_EQ(card->getWidth(), wider) << what;
            const auto drawn = children(*card);

            editor->getWidthHandleForTest()->onKeyboardStep(+1);
            editor->runQueuedSyncForTest();
            card = rig.card(id);
            ASSERT_EQ(card->getWidth(), wider) << what << ": the write chose another width";
            widened.insert(type);
            const auto committed = children(*card);
            for (const auto& [name, stood] : before) {
                const auto now = drawn.find(name);
                const auto then = committed.find(name);
                if (now == drawn.end() || then == committed.end())
                    continue;
                ++compared;
                blockTypes.insert(name);
                EXPECT_EQ(now->second.getX(), then->second.getX())
                    << what << ": " << name << " previewed " << now->second.toString() << ", committed "
                    << then->second.toString();
                EXPECT_EQ(now->second.getWidth(), then->second.getWidth())
                    << what << ": " << name << " previewed " << now->second.toString() << ", committed "
                    << then->second.toString();
            }
        }
    }
    juce::String left;
    for (const auto& type : skipped)
        left << type << ", ";
    std::cout << "widened " << widened.size() << " types; no Edit Layout: " << left << std::endl;
    EXPECT_GT(widened.size(), 30u);
    EXPECT_GT(compared, 100);
    // Not vacuous: the sweep saw the pictures and panels, not only knob rows.
    for (const char* block : {"FrequencyResponseComponent", "WavetableDisplayComponent", "SampleWaveformComponent",
                              "DrumPadGrid", "ScopeComponent", "CurveEditorComponent", "ShapeWindowMap"})
        EXPECT_TRUE(std::any_of(blockTypes.begin(), blockTypes.end(),
                                [&](const juce::String& name) { return name.contains(block); }))
            << block << " was never on a swept card";
}

// The real gesture: a knob dragged into another lane of the Filter card. In between frames and at the end of the
// preview the picture reaches the card's drawn edge; Esc, undo and redo take it with the card.
TEST(OnCardFullWidthBlocks, TheFilterPictureRidesTheCardThroughADragEscUndoAndRedo) {
    OnCardRig rig;
    synth::ui::setReducedMotionForTest(false);
    const auto id = addDefault(rig, synth::AIStateMapper::createModule("Filter"));
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    editor->setForceAnimateForTest(true);
    // A write builds the card again, so it and its picture are looked up on every read.
    const auto card = [&]() -> ModuleComponent& { return *rig.card(id); };
    const auto picture = [&]() -> juce::Component* {
        for (auto* child : card().getChildren())
            if (juce::String(typeid(*child).name()).contains("FrequencyResponseComponent"))
                return child;
        return nullptr;
    };
    ASSERT_NE(picture(), nullptr);
    const auto gap = [&] { return card().getWidth() - picture()->getRight(); };
    const int atRest = gap(), restWidth = card().getWidth();

    const auto plan = [&] {
        return synth::cardbody::laneGridView(card().getCardBody()->getPlan(), card().bodyGeometry().contentW);
    };
    const auto view = plan();
    ASSERT_GE(view.slots.size(), 2u);
    juce::String control;
    int lane = -1;
    for (const auto& cell : view.cells)
        for (int to = 0; to < (int)view.slots.size() && lane < 0; ++to)
            if (to != cell.lane && !cell.paramIds.empty() && editor->getOutlineForTest(cell.paramIds[0]) != nullptr &&
                synth::cardbody::previewLaneMove(card().getCardBody()->getPlan(), cell.paramIds[0],
                                                 view.laneSections[(size_t)to], 0, card().bodyGeometry().contentW)
                    .widens) {
                control = cell.paramIds[0];
                lane = to;
            }
    ASSERT_GE(lane, 0) << "no move widens the Filter card";
    const auto& section = card().getCardBody()->getPlan().sections[(size_t)view.laneSections[(size_t)lane]];
    const auto by = juce::Point<int>(view.slots[(size_t)lane].getCentreX(), section.cellTop + 4) -
                    editor->getCellRectForTest(control).getCentre();
    const auto follows = [&](const juce::String& when) {
        for (const float ms : {40.0f, 80.0f}) {
            editor->stepGlideForTest(ms);
            EXPECT_EQ(gap(), atRest) << when << " at " << ms << " ms, card " << card().getWidth();
        }
        editor->finishMotionForTest();
        editor->runQueuedSyncForTest();
        EXPECT_EQ(gap(), atRest) << when << " landed, card " << card().getWidth();
    };

    {
        Pointer p(*editor, control);
        p.moveBy(by);
        follows("hover");
        ASSERT_GT(card().getWidth(), restWidth);
        ASSERT_TRUE(editor->sendEscapeToDragForTest());
        follows("Esc");
        EXPECT_EQ(card().getWidth(), restWidth);
        p.release();
    }
    Pointer p(*editor, control);
    p.moveBy(by);
    editor->finishMotionForTest();
    p.release();
    follows("drop");
    ASSERT_GT(card().getWidth(), restWidth);
    ASSERT_TRUE(rig.canvas.undo.undo());
    follows("undo");
    ASSERT_TRUE(rig.canvas.undo.redo());
    follows("redo");

    // Alt+arrow from the resting card towards the same lane: the keyboard move widens it and the picture goes with it.
    ASSERT_TRUE(rig.canvas.undo.undo());
    follows("undo again");
    ASSERT_EQ(card().getWidth(), restWidth);
    int from = -1;
    for (const auto& cell : view.cells)
        if (!cell.paramIds.empty() && cell.paramIds[0] == control)
            from = cell.lane;
    const int arrow = from < lane ? juce::KeyPress::rightKey : juce::KeyPress::leftKey;
    for (int press = 0; press < (int)view.cells.size() && card().getWidth() == restWidth; ++press) {
        ASSERT_NE(editor->getOutlineForTest(control), nullptr);
        editor->getOutlineForTest(control)->keyPressed(
            juce::KeyPress(arrow, juce::ModifierKeys(juce::ModifierKeys::altModifier), 0));
        follows("Alt+arrow");
    }
    EXPECT_GT(card().getWidth(), restWidth) << "Alt+arrow never widened the card";
}
