// GraphEditorKeyJacksTests.cpp (docs/modules/fx-modules.md#dynamic-bands): the Parametric EQ's card shows Key 1, every
// wired key and the next free one. Plugging one brings the next jack at once, unplugging takes it away, a cable is
// never lost to the re-layout, and the card grows instead of putting a jack over its curve or controls.

#include "GraphEditorTestHelpers.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/FX/ParametricEQModule.h"
#include "UI/Graph/ModuleComponent/DualIOJackGlide.h"
#include "UI/Layout/UIAnimation.h"

namespace {

using NodeID = juce::AudioProcessorGraph::NodeID;

struct KeyJackRig {
    AudioEngine engine;
    GraphEditor editor{engine};
    NodeID eqId, strip;
    ParametricEQModule* eq = nullptr;

    KeyJackRig() {
        editor.setSize(1600, 1200);
        auto& graph = engine.getGraph();
        strip = graph.addNode(std::make_unique<ChannelStripModule>())->nodeID;
        dynamic_cast<juce::AudioParameterBool&>(
            *findParameterByID(graph.getNodeForId(strip)->getProcessor(), "dualIO")) = false; // one jack, one cable
        auto node = graph.addNode(std::make_unique<ParametricEQModule>());
        node->properties.set("x", 500);
        eqId = node->nodeID;
        eq = dynamic_cast<ParametricEQModule*>(node->getProcessor());
        editor.updateComponents();
    }
    ModuleComponent* card() { return findModuleComp(editor, eq); }
    int jackOf(int key) { return eq->mapInputChannel(ParametricEQModule::kFirstKeyChannel + key * 2).visibleJackIndex; }
    void plug(int key) { editor.connectPorts(strip, 0, eqId, jackOf(key), false); }
    bool isPlugged(int key) {
        for (const auto& c : engine.getGraph().getConnections())
            if (c.destination.nodeID == eqId && eq->sidechainKeyIndexOf(c.destination.channelIndex) == key)
                return true;
        return false;
    }
    void unplug(int key) {
        for (const auto& cable : editor.buildVisibleCables())
            if (cable.id.dstUid == eqId.uid && eq->sidechainKeyIndexOf(cable.id.dstPort) == key) {
                editor.disconnectCable(cable);
                return;
            }
        ADD_FAILURE() << "Key " << key + 1 << " has no cable";
    }
    /** The card as the screen shows it; its glides start from the jacks it last drew. */
    juce::Image paint() {
        juce::Image image(juce::Image::ARGB, card()->getWidth(), card()->getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        card()->paintEntireComponent(g, false);
        return image;
    }
    std::vector<int> drawnKeyJacks() {
        std::vector<int> out;
        for (const int jack : card()->drawnInputJackIndices())
            if (eq->getInputPortLabel(jack).startsWith("Key "))
                out.push_back(jack);
        return out;
    }
};

} // namespace

TEST(GraphEditorKeyJacks, PluggingAKeyBringsTheNextJackAndKeepsEveryCable) {
    KeyJackRig rig;
    EXPECT_EQ(rig.drawnKeyJacks().size(), 1u);
    for (int key = 0; key < ParametricEQModule::kNumKeys; ++key) {
        rig.plug(key);
        for (int each = 0; each <= key; ++each)
            EXPECT_TRUE(rig.isPlugged(each)) << "Key " << each + 1 << " after plugging Key " << key + 1;
        EXPECT_EQ((int)rig.drawnKeyJacks().size(), std::min(key + 2, 8));
    }
    // One stereo cable a key, each landing on the jack of its own key.
    int cables = 0;
    for (const auto& cable : rig.editor.buildVisibleCables())
        cables += cable.id.dstUid == rig.eqId.uid ? 1 : 0;
    EXPECT_EQ(cables, 8);
}

TEST(GraphEditorKeyJacks, UnpluggingAKeyTakesItsJackAwayAndKeepsTheOthers) {
    KeyJackRig rig;
    for (const int key : {0, 1, 2})
        rig.plug(key);
    rig.unplug(1);
    EXPECT_FALSE(rig.isPlugged(1));
    EXPECT_TRUE(rig.isPlugged(0));
    EXPECT_TRUE(rig.isPlugged(2)) << "a wired key past a gap keeps its jack and cable";
    EXPECT_EQ(rig.drawnKeyJacks().size(), 3u) << "Key 1, Key 3 and the free Key 2";
}

TEST(GraphEditorKeyJacks, TheCardShrinksBackAsItsKeysAreUnplugged) {
    KeyJackRig rig;
    const int resting = rig.card()->getHeight();
    for (int key = 0; key < ParametricEQModule::kNumKeys; ++key)
        rig.plug(key);
    EXPECT_GT(rig.card()->getHeight(), resting);
    for (int key = ParametricEQModule::kNumKeys; --key >= 0;)
        rig.unplug(key);
    EXPECT_EQ(rig.card()->getHeight(), resting);
}

TEST(GraphEditorKeyJacks, TheCardGrowsSoNoJackSitsUnderItsControls) {
    KeyJackRig rig;
    const int resting = rig.card()->getHeight();
    rig.plug(0);
    EXPECT_EQ(rig.card()->getWidth(), 560);
    for (int key = 1; key < ParametricEQModule::kNumKeys; ++key)
        rig.plug(key);
    auto* card = rig.card();
    EXPECT_GT(card->getHeight(), resting);
    EXPECT_EQ(card->getWidth(), 560);
    int lastY = 0;
    for (const int jack : rig.drawnKeyJacks()) {
        const auto centre = card->getPortCenter(jack, true);
        EXPECT_LT(centre.x, 40) << "one column on the left edge";
        EXPECT_GT(centre.y, lastY);
        lastY = centre.y;
        for (auto* child : card->getChildren())
            if (child->isVisible() && dynamic_cast<juce::Slider*>(child) != nullptr) {
                EXPECT_FALSE(child->getBounds().contains(centre)) << rig.eq->getInputPortLabel(jack);
            }
    }
    EXPECT_LT(lastY, card->getHeight());
}

// Nothing pops: the next jack fades in as the key is plugged and out as it is unplugged, and the strip and lanes slide.
TEST(GraphEditorKeyJacks, AJackFadesInAndOutInItsPlace) {
    synth::ui::setAnimationMode(synth::ui::AnimationMode::full);
    DualIOJackGlide::setAnimateOffScreenForTest(true);
    {
        KeyJackRig rig;
        rig.paint();
        rig.plug(0);
        auto* glide = rig.card()->getDualIOGlide();
        ASSERT_NE(glide, nullptr);
        ASSERT_TRUE(glide->isLive());
        const int fresh = rig.jackOf(1);
        EXPECT_LT(glide->jackAlpha(fresh, true), 0.05f) << "the first frame is what was there";
        EXPECT_EQ(glide->jackAlpha(rig.jackOf(0), true), 1.0f) << "the plugged one stays";
        glide->stepForTest(40.0);
        EXPECT_GT(glide->jackAlpha(fresh, true), 0.05f);
        EXPECT_LT(glide->jackAlpha(fresh, true), 0.95f);
        glide->stepForTest(1000.0);
        EXPECT_FALSE(glide->isLive());
        const auto spot = rig.card()->getPortCenter(fresh, true);
        const auto rested = rig.paint().getPixelAt(spot.x, spot.y);

        rig.unplug(0);
        ASSERT_TRUE(glide->isLive());
        EXPECT_EQ(rig.drawnKeyJacks().size(), 1u);
        EXPECT_EQ(rig.paint().getPixelAt(spot.x, spot.y), rested) << "the jack that goes is still drawn";
        glide->stepForTest(1000.0);
        EXPECT_NE(rig.paint().getPixelAt(spot.x, spot.y), rested);
    }
    DualIOJackGlide::setAnimateOffScreenForTest(false);
    synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
}

// A dragged channel lands on the EQ's audio inputs, never on a key: a key changes what a band listens to.
TEST(GraphEditorKeyJacks, ASmartConnectionNeverPicksAKey) {
    KeyJackRig rig;
    auto* node = rig.engine.getGraph().getNodeForId(rig.eqId);
    ASSERT_NE(node, nullptr);
    ModuleComponent* strip = nullptr;
    for (auto* c : rig.editor.getModuleComponents())
        if (c != nullptr && c->getNodeId() == rig.strip)
            strip = c;
    ASSERT_NE(strip, nullptr);
    auto* card = rig.card();
    ASSERT_NE(card, nullptr);

    SmartConnectionEngine engine(rig.editor.getCanvasHostForTest());
    engine.setSmartConnectionMode(SmartConnectionEngine::SmartConnectionMode::AllMoves);
    int suggested = 0;
    // The ghost passes the EQ's whole left edge, so every key jack is the nearest one at some step.
    for (int y = card->getY() - strip->getHeight(); y <= card->getBottom(); y += 10) {
        SmartConnectionEngine::DragPreviewState drag;
        drag.active = true;
        drag.selfId = rig.strip;
        drag.ghost =
            juce::Rectangle<int>(card->getX() - strip->getWidth() - 20, y, strip->getWidth(), strip->getHeight());
        engine.refreshSmartSuggestions(drag);
        for (const auto& s : engine.getSmartSuggestions()) {
            if (!s.ghostIsSource || s.neighborId != rig.eqId)
                continue;
            ++suggested;
            EXPECT_FALSE(rig.eq->getInputPortLabel(s.neighborJack).startsWith("Key")) << "at y " << y;
        }
    }
    EXPECT_GT(suggested, 0) << "the drag never came near enough to prove anything";
}

// A pasted EQ carries no cable, so its band keeps the choice and listens to the EQ's own sound until it is plugged.
TEST(GraphEditorKeyJacks, APastedEqKeepsItsChoiceAndListensToItsOwnSound) {
    KeyJackRig rig;
    rig.plug(0);
    rig.eq->setBandKey(1, 0);
    rig.editor.setSelectedNodes({rig.eqId});
    ASSERT_TRUE(rig.editor.copySelection());
    ASSERT_TRUE(rig.editor.pasteClipboard());
    const ParametricEQModule* pasted = nullptr;
    for (auto* node : rig.engine.getGraph().getNodes())
        if (auto* eq = dynamic_cast<ParametricEQModule*>(node->getProcessor()); eq != nullptr && eq != rig.eq)
            pasted = eq;
    ASSERT_NE(pasted, nullptr);
    EXPECT_EQ(pasted->getBandKey(1), 0);
    EXPECT_EQ(pasted->getShownKeys(), 0b1u) << "nothing feeds the copy's keys";
    EXPECT_EQ(rig.eq->getShownKeys(), 0b11u) << "the original keeps its cable";
}
