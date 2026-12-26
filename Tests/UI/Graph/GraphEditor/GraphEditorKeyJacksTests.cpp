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
    const int tall = rig.card()->getHeight();
    rig.unplug(1);
    EXPECT_FALSE(rig.isPlugged(1));
    EXPECT_TRUE(rig.isPlugged(0));
    EXPECT_TRUE(rig.isPlugged(2)) << "a wired key past a gap keeps its jack and cable";
    EXPECT_EQ(rig.drawnKeyJacks().size(), 3u) << "Key 1, Key 3 and the free Key 2";
    EXPECT_LT(rig.card()->getHeight(), tall);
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
