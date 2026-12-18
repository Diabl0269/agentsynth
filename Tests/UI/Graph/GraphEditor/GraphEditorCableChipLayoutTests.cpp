// "Show curves on cables" draws one curve chip beside each modulation cable's amount knob. Cables that share a source
// or a target have knobs a few pixels apart, so a chip dropped at its fixed spot lay under a neighbour's knob or chip
// (three LFO cables into one Filter showed one chip of three). cable_curve_chips::layout places every chip clear of
// every knob's grab area and of every other chip, beside its own knob, and the paint, the hit test and the tooltip all
// read that one answer. Kind: layout-overlap.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/FilterModule.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorCableCurveChips.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/ModuleViews/ModCurve/ModCurveChip.h"
#include <cmath>
#include <gtest/gtest.h>

namespace {
namespace chips = synth::ui::cable_curve_chips;
using Cable = graph_editor_types::VisibleCable;
constexpr float kKnobGrab = 15.0f; // GraphEditor::getAttenuverterNodeAt

Cable chain(uint32_t uid, juce::Point<float> p1, juce::Point<float> p2) {
    Cable c;
    c.kind = Cable::Kind::AttenuverterChain;
    c.p1 = p1;
    c.p2 = p2;
    c.id.attenUid = uid;
    return c;
}

juce::Point<float> knobOf(const Cable& c) { return (c.p1 + c.p2) / 2.0f; }

bool touchesKnob(const juce::Rectangle<float>& r, juce::Point<float> knob) {
    const float dx = juce::jmax(r.getX() - knob.x, 0.0f, knob.x - r.getRight());
    const float dy = juce::jmax(r.getY() - knob.y, 0.0f, knob.y - r.getBottom());
    return dx * dx + dy * dy < kKnobGrab * kKnobGrab;
}

// Every chip is there, the right size, off every knob's grab area and off every other chip.
void expectClear(const std::vector<Cable>& cables, const std::string& what) {
    const auto placed = chips::layout(cables);
    ASSERT_EQ(placed.size(), cables.size()) << what;
    for (size_t i = 0; i < placed.size(); ++i) {
        const auto& r = placed[i].second;
        EXPECT_EQ(r.getWidth(), (float)synth::ui::ModCurveChip::kWidth) << what;
        EXPECT_EQ(r.getHeight(), (float)synth::ui::ModCurveChip::kHeight) << what;
        for (const auto& cable : cables)
            EXPECT_FALSE(touchesKnob(r, knobOf(cable)))
                << what << ": chip " << placed[i].first << " lies on the knob of cable " << cable.id.attenUid;
        for (size_t j = i + 1; j < placed.size(); ++j)
            EXPECT_FALSE(r.intersects(placed[j].second))
                << what << ": chips " << placed[i].first << " and " << placed[j].first << " overlap";
    }
}

struct ChipRig {
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};
    juce::AudioProcessorGraph::NodeID lfo, filter;

    ChipRig() {
        engine.getGraph().setPlayConfigDetails(2, 2, 44100.0, 512);
        undo.setGraphEditor(&editor);
        editor.setSize(3000, 1600);
        lfo = add("LFO", 300, 300);
        filter = add("Filter", 900, 300);
        editor.showCurvesOnCables = true;
    }

    juce::AudioProcessorGraph::NodeID add(const juce::String& type, int x, int y) {
        auto node = engine.getGraph().addNode(synth::AIStateMapper::createModule(type));
        const auto uuid = juce::Uuid().toDashedString();
        node->properties.set("uuid", uuid);
        if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor()))
            module->setNodeUuid(uuid);
        node->properties.set("x", x);
        node->properties.set("y", y);
        return node->nodeID;
    }

    void settle() {
        editor.updateComponents();
        editor.finishCardGlideForTest();
        editor.timerCallback();
    }

    std::vector<Cable> chains() {
        std::vector<Cable> out;
        for (const auto& c : editor.buildVisibleCables())
            if (c.kind == Cable::Kind::AttenuverterChain)
                out.push_back(c);
        return out;
    }
};
} // namespace

TEST(CableChipLayout, ThreeLfoCablesIntoOneFilterShowThreeChipsEachOnItsOwnCable) {
    ChipRig rig;
    for (int cv = 0; cv < FilterModule::kNumCVInputs; ++cv)
        ASSERT_NE(
            rig.editor.connectModulationSource(rig.lfo, 0, rig.filter, FilterModule::cvChannelFor(cv, false), 1.0f).uid,
            0u);
    rig.settle();
    const auto cables = rig.chains();
    ASSERT_EQ(cables.size(), 3u);

    expectClear(cables, "LFO into Cutoff, Resonance and Drive");
    const auto placed = chips::layoutFor(rig.editor);
    ASSERT_EQ(placed.size(), 3u);
    for (const auto& [uid, rect] : placed)
        for (auto* card : rig.editor.getModuleComponents())
            EXPECT_FALSE(rect.intersects(card->getBounds().toFloat()))
                << "chip " << uid << " is under a card, which paints over the cable layer";
    for (const auto& [uid, rect] : placed) {
        EXPECT_EQ(chips::chipAt(rig.editor, rect.getCentre()).uid, uid)
            << "each chip's own centre presses its own cable";
        EXPECT_TRUE(chips::tooltipAt(rig.editor, rect.getCentre()).startsWith("Modulation curve"));
    }
    // Beside its own knob: no chip drifts far from the knob it belongs to.
    for (const auto& cable : cables)
        EXPECT_LT(chips::rectOf(placed, cable.id.attenUid).getCentre().getDistanceFrom(knobOf(cable)), 80.0f);
}

TEST(CableChipLayout, ALoneCableKeepsItsChipAtItsStartingSpot) {
    const auto cable = chain(7, {100.0f, 100.0f}, {300.0f, 180.0f});
    const auto placed = chips::layout({cable});
    ASSERT_EQ(placed.size(), 1u);
    EXPECT_EQ(placed[0].second, chips::chipRect(cable));
}

TEST(CableChipLayout, TheOrderTheCablesComeInChangesNothing) {
    std::vector<Cable> cables{chain(1, {0, 0}, {60, 0}), chain(2, {0, 0}, {120, 0}), chain(3, {0, 0}, {180, 0})};
    const auto forward = chips::layout(cables);
    std::reverse(cables.begin(), cables.end());
    const auto backward = chips::layout(cables);
    for (const auto& [uid, rect] : forward)
        EXPECT_EQ(chips::rectOf(backward, uid), rect);
}

// The guard for the whole kind: any crowd of knobs, from a column a few pixels apart to a row 120 px apart.
TEST(CableChipLayout, EveryChipIsClearOfEveryKnobAndChipForAnyCrowdOfCables) {
    for (int count = 2; count <= 8; ++count)
        for (const float dx : {0.0f, 4.0f, 12.0f, 30.0f, 60.0f})
            for (const float dy : {0.0f, 4.0f, 12.0f, 30.0f, 60.0f}) {
                if (dx == 0.0f && dy == 0.0f)
                    continue; // the same point twice is one cable drawn twice, not a layout
                std::vector<Cable> cables;
                for (int i = 0; i < count; ++i)
                    cables.push_back(
                        chain((uint32_t)(i + 1), {0.0f, 0.0f}, {2.0f * dx * (float)i, 2.0f * dy * (float)i}));
                expectClear(cables, std::to_string(count) + " cables, knobs " + std::to_string(dx) + " x " +
                                        std::to_string(dy) + " apart");
            }
}

// A chip follows its cable while a card is dragged: no step moves it by more than a chip's own size and a half.
TEST(CableChipLayout, ChipsFollowTheirCablesWithoutLeapsWhileACardIsDragged) {
    std::vector<Cable> cables{chain(1, {0, 0}, {200, 0}), chain(2, {0, 0}, {200, 30}), chain(3, {0, 0}, {200, 60})};
    auto before = chips::layout(cables);
    int leaps = 0;
    for (int step = 1; step <= 160; ++step) {
        for (auto& c : cables)
            c.p2.x = 200.0f + (float)step; // the target card slides right 1 px a frame
        const auto now = chips::layout(cables);
        expectClear(cables, "drag step " + std::to_string(step));
        for (size_t i = 0; i < now.size(); ++i) {
            const float moved = now[i].second.getCentre().getDistanceFrom(before[i].second.getCentre());
            EXPECT_LT(moved, 90.0f) << "chip " << now[i].first << " jumped at step " << step;
            if (moved > 3.0f)
                ++leaps;
        }
        before = now;
    }
    EXPECT_LE(leaps, 4) << "a chip changes side only a few times on the whole drag";
}

// The cable layer paints behind the cards: a chip whose starting spot is under a card moves out from under it.
TEST(CableChipLayout, AChipNeverSitsUnderACard) {
    const std::vector<Cable> cables{chain(1, {0, 0}, {100, 0}), chain(2, {0, 0}, {100, 28}),
                                    chain(3, {0, 0}, {100, 56})};
    const std::vector<juce::Rectangle<int>> cards{{66, -200, 400, 600}}; // a card right of the knobs, as a Filter is
    for (const auto& [uid, rect] : chips::layout(cables, cards))
        EXPECT_FALSE(rect.intersects(cards[0].toFloat())) << "chip " << uid << " is under the card";
    const auto bare = chips::layout(cables, {});
    bool anyUnder = false;
    for (const auto& [uid, rect] : bare)
        anyUnder = anyUnder || rect.intersects(cards[0].toFloat());
    EXPECT_TRUE(anyUnder) << "the fixture must put a starting spot under the card, or it proves nothing";
}
