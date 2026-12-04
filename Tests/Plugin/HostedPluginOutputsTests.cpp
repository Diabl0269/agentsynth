// HostedPluginOutputsTests.cpp
//
// Multi-output hosted plugins: every output bus the plugin accepts is switched on and renders (up to 64 channels),
// and the card shows only the buses chosen to show. A raw node output channel is the instance's own channel index, so
// cables never move when an output is shown or hidden. Runs against a fake juce::AudioPluginInstance shaped like a
// multi-output sampler; there is no real plugin to load in CI.

#include "../StubPluginInstance.h"
#include "../TestWait.h"
#include "../UI/Graph/CardWidgets/SegmentLabelCheck.h"
#include "../UI/Layout/MainPopoverKeys.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/FX/DelayModule.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/HostedOutputs/HostedOutputsPanel.h"
#include "UI/Graph/HostedOutputs/HostedOutputsStrip.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/PointerState.h"
#include <chrono>
#include <gtest/gtest.h>
#include <memory>
#include <optional>

using synth::HostedPluginBackend;
using synth::HostedPluginModule;
using synth::test::StubHostedParameter;

// Declared here, not included: BuiltInThemes.h is at the header-reach cap.
namespace synth::theme {
std::vector<Theme> builtInThemes();
}

namespace {

constexpr double kSampleRate = 48000.0;
constexpr int kBlockSize = 64;

template <typename Predicate>
bool pumpUntil(Predicate predicate, int timeoutMs = 2000) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    do {
        if (predicate())
            return true;
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    } while (std::chrono::steady_clock::now() < deadline);
    return predicate();
}

juce::PluginDescription description(const juce::String& name = "Fake Multi Out") {
    juce::PluginDescription d;
    d.name = name;
    d.pluginFormatName = "VST3";
    d.uniqueId = 0x4d554c54;
    d.deprecatedUid = 0x4d554c54;
    d.fileOrIdentifier = "/nonexistent/test/path/" + name + ".vst3";
    return d;
}

struct OutBus {
    juce::String name;
    int channels = 2;
    bool onByDefault = true;
};

/** A plugin with the given input channels and output buses. Writes 0.1 * (outputChannel + 1) into every output channel,
 *  so a rendered channel is told from a cleared one. `refuseChanges` makes it accept only its default layout (the shape
 *  of Maschine 2's Audio Unit). */
class FakeMultiOut : public juce::AudioPluginInstance {
public:
    static BusesProperties makeBuses(int ins, const std::vector<OutBus>& outs) {
        BusesProperties props;
        if (ins > 0)
            props = props.withInput("Input", juce::AudioChannelSet::discreteChannels(ins), true);
        for (const auto& bus : outs)
            props = props.withOutput(bus.name,
                                     bus.channels == 2 ? juce::AudioChannelSet::stereo()
                                                       : juce::AudioChannelSet::discreteChannels(bus.channels),
                                     bus.onByDefault);
        return props;
    }

    FakeMultiOut(int ins, std::vector<OutBus> outs, bool refuseChanges = false)
        : juce::AudioPluginInstance(makeBuses(ins, outs))
        , refuseChanges_(refuseChanges) {
        defaultLayout_ = getBusesLayout();
        addHostedParameter(std::make_unique<StubHostedParameter>("cutoff", "Cutoff", 0.2f));
    }

    void fillInPluginDescription(juce::PluginDescription& d) const override { d = description(); }
    const juce::String getName() const override { return "Fake Multi Out"; }
    bool isBusesLayoutSupported(const BusesLayout& layout) const override {
        return !refuseChanges_ || layout == defaultLayout_;
    }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            juce::FloatVectorOperations::fill(buffer.getWritePointer(channel), 0.1f * (float)(channel + 1),
                                              buffer.getNumSamples());
    }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}

private:
    bool refuseChanges_ = false;
    BusesLayout defaultLayout_;
};

class FakeBackend : public HostedPluginBackend {
public:
    using Factory = std::function<std::unique_ptr<juce::AudioPluginInstance>()>;
    explicit FakeBackend(Factory factory)
        : factory_(std::move(factory)) {}
    using HostedPluginBackend::createInstanceAsync;

    void createInstanceAsync(const juce::PluginDescription&, double, int, InstanceCallback callback) override {
        auto instance = std::make_shared<std::unique_ptr<juce::AudioPluginInstance>>(factory_());
        auto shared = std::make_shared<InstanceCallback>(std::move(callback));
        juce::MessageManager::callAsync([instance, shared] { (*shared)(std::move(*instance), juce::String()); });
    }
    bool resolveIdentity(const synth::PluginIdentity& identity, juce::PluginDescription& out) const override {
        if (!identity.isValid())
            return false;
        out = description(identity.name);
        return true;
    }

private:
    Factory factory_;
};

/** Main stereo + three aux stereo buses (off by default), named like a drum sampler's. */
std::unique_ptr<juce::AudioPluginInstance> samplerWithAux() {
    return std::make_unique<FakeMultiOut>(
        0, std::vector<OutBus>{{"Main", 2, true}, {"Kick", 2, false}, {"Snare", 2, false}, {"Perc", 2, false}});
}

/** The Maschine 2 AU shape: 8 in, 16 stereo output buses on by default (32 channels), refuses any layout change. */
std::unique_ptr<juce::AudioPluginInstance> maschineShape() {
    std::vector<OutBus> outs;
    for (int i = 0; i < 16; ++i)
        outs.push_back({i == 0 ? "Main" : "Group " + juce::String(i), 2, true});
    return std::make_unique<FakeMultiOut>(8, outs, /*refuseChanges*/ true);
}

struct Loaded {
    explicit Loaded(FakeBackend::Factory factory)
        : backend(std::move(factory)) {
        module.prepareToPlay(kSampleRate, kBlockSize);
        module.loadPlugin(description(), backend);
        pumpUntil([&] { return !module.isLoading(); });
    }
    FakeBackend backend;
    HostedPluginModule module;
};

float rendered(HostedPluginModule& module, int channel) {
    juce::AudioBuffer<float> buffer(HostedPluginModule::kMaxPluginOutputChannels, kBlockSize);
    buffer.clear();
    juce::MidiBuffer midi;
    module.processBlock(buffer, midi);
    return buffer.getSample(channel, 0);
}

void setDual(juce::AudioProcessor& processor, bool dual) {
    auto* param = findParameterByID(&processor, "dualIO");
    ASSERT_NE(param, nullptr);
    param->setValueNotifyingHost(dual ? 1.0f : 0.0f);
}

} // namespace

TEST(HostedPluginOutputsTest, EveryAuxBusIsSwitchedOnAndRendersWhileAFreshLoadShowsTheMainBusOnly) {
    Loaded l(samplerWithAux);
    ASSERT_TRUE(l.module.hasInstance()) << l.module.getStatusMessage();

    EXPECT_EQ(l.module.getActiveInstanceForEditor()->getTotalNumOutputChannels(), 8);
    const auto& buses = l.module.getOutputBuses();
    ASSERT_EQ(buses.size(), 4u);
    for (size_t i = 0; i < buses.size(); ++i) {
        EXPECT_EQ(buses[i].busIndex, (int)i);
        EXPECT_EQ(buses[i].firstRawChannel, (int)i * 2);
        EXPECT_EQ(buses[i].numChannels, 2);
        EXPECT_EQ(buses[i].shown, i == 0);
    }
    EXPECT_EQ(buses[1].name, "Kick");
    EXPECT_EQ(l.module.getVisibleOutputPortCount(), 2);
    EXPECT_EQ(l.module.getOutputPortLabel(0), "Out L");
    EXPECT_EQ(l.module.getOutputPortLabel(1), "Out R");

    for (int channel = 0; channel < 8; ++channel)
        EXPECT_FLOAT_EQ(rendered(l.module, channel), 0.1f * (float)(channel + 1)) << "channel " << channel;
    EXPECT_FLOAT_EQ(rendered(l.module, 8), 0.0f) << "above the instance's outputs is silent";
}

TEST(HostedPluginOutputsTest, ThePluginThatRefusesEveryLayoutChangePublishesWithAll32OutputsRendering) {
    Loaded l(maschineShape);
    ASSERT_TRUE(l.module.hasInstance()) << l.module.getStatusMessage();

    EXPECT_EQ(l.module.getActiveInstanceForEditor()->getTotalNumOutputChannels(), 32);
    EXPECT_EQ(l.module.getActiveInstanceForEditor()->getTotalNumInputChannels(), 8);
    EXPECT_EQ(l.module.getOutputBuses().size(), 16u);
    EXPECT_EQ(l.module.getVisibleOutputPortCount(), 2) << "main bus only on a fresh load";
    EXPECT_TRUE(l.module.getStatusMessage().isEmpty());
    for (int channel : {0, 1, 2, 17, 31})
        EXPECT_FLOAT_EQ(rendered(l.module, channel), 0.1f * (float)(channel + 1)) << "channel " << channel;
}

TEST(HostedPluginOutputsTest, ShowingHidingAndJoiningBusesMovesJacksAndLabelsButNeverRawChannels) {
    Loaded l(samplerWithAux);
    ASSERT_TRUE(l.module.hasInstance());
    int changes = 0;
    l.module.onOutputsChanged = [&] { ++changes; };

    EXPECT_FALSE(l.module.setOutputShown(0, false)) << "the main bus is always shown";
    EXPECT_FALSE(l.module.setOutputShown(7, true)) << "no such bus";
    EXPECT_FALSE(l.module.setOutputJoined(0, true)) << "the main bus follows Dual I/O";
    EXPECT_EQ(changes, 0);

    // Perc (raw 6, 7) before Kick: jacks follow bus order, raw channels do not move.
    ASSERT_TRUE(l.module.setOutputShown(3, true));
    EXPECT_FALSE(l.module.setOutputShown(3, true)) << "no change";
    EXPECT_EQ(changes, 1);
    EXPECT_EQ(l.module.getVisibleOutputPortCount(), 4);
    EXPECT_EQ(l.module.getOutputPortLabel(2), "Perc L");
    EXPECT_EQ(l.module.getOutputPortLabel(3), "Perc R");
    EXPECT_EQ(l.module.getJackTargets(2, false).front().rawHeadChannel, 6);
    EXPECT_EQ(l.module.mapOutputChannel(6).visibleJackIndex, 2);
    EXPECT_TRUE(l.module.mapOutputChannel(6).isPolyGroupHead);

    ASSERT_TRUE(l.module.setOutputShown(1, true));
    EXPECT_EQ(l.module.getVisibleOutputPortCount(), 6);
    EXPECT_EQ(l.module.getOutputPortLabel(2), "Kick L");
    EXPECT_EQ(l.module.getOutputPortLabel(4), "Perc L");
    EXPECT_EQ(l.module.getJackTargets(2, false).front().rawHeadChannel, 2);
    EXPECT_EQ(l.module.getJackTargets(4, false).front().rawHeadChannel, 6) << "Perc's raw channel did not move";
    EXPECT_EQ(l.module.mapOutputChannel(6).visibleJackIndex, 4);

    ASSERT_TRUE(l.module.setOutputJoined(1, true));
    EXPECT_FALSE(l.module.setOutputJoined(1, true));
    EXPECT_EQ(l.module.getVisibleOutputPortCount(), 5);
    EXPECT_EQ(l.module.getOutputPortLabel(2), "Kick");
    const auto head = l.module.mapOutputChannel(2);
    EXPECT_EQ(head.visibleJackIndex, 2);
    EXPECT_TRUE(head.isPolyGroupHead);
    EXPECT_EQ(head.polyVoiceSpan, 2);
    EXPECT_EQ(l.module.mapOutputChannel(3).visibleJackIndex, 2);
    EXPECT_FALSE(l.module.mapOutputChannel(3).isPolyGroupHead);
    EXPECT_EQ(l.module.mapOutputChannel(6).visibleJackIndex, 3);
    EXPECT_EQ(l.module.getOutputPortLabel(3), "Perc L");

    // The hidden Snare bus (raw 4, 5) owns no jack and heads nothing.
    EXPECT_FALSE(l.module.mapOutputChannel(4).isPolyGroupHead);
    EXPECT_FALSE(l.module.mapOutputChannel(5).isPolyGroupHead);

    ASSERT_TRUE(l.module.setOutputShown(1, false));
    EXPECT_EQ(l.module.getVisibleOutputPortCount(), 4);
    EXPECT_FALSE(l.module.mapOutputChannel(2).isPolyGroupHead);
    EXPECT_EQ(changes, 4);

    // The main bus keeps today's labels, and Dual I/O off still joins it.
    setDual(l.module, false);
    EXPECT_EQ(l.module.getVisibleOutputPortCount(), 3);
    EXPECT_EQ(l.module.getOutputPortLabel(0), "Audio");
    EXPECT_EQ(l.module.mapOutputChannel(0).polyVoiceSpan, 2);
    EXPECT_EQ(l.module.getOutputPortLabel(1), "Perc L");
    EXPECT_EQ(l.module.rightAudioLegChannel(), 1);
}

TEST(HostedPluginOutputsTest, ABusWithAGenericNameIsLabelledByItsRawChannels) {
    Loaded l([] {
        return std::make_unique<FakeMultiOut>(
            0, std::vector<OutBus>{{"Main", 2, true}, {"Output #2", 2, false}, {"", 1, false}});
    });
    ASSERT_TRUE(l.module.hasInstance());
    l.module.setOutputShown(1, true);
    l.module.setOutputShown(2, true);
    EXPECT_EQ(l.module.getOutputPortLabel(2), "Out 3");
    EXPECT_EQ(l.module.getOutputPortLabel(3), "Out 4");
    EXPECT_EQ(l.module.getOutputPortLabel(4), "Out 5");
    l.module.setOutputJoined(1, true);
    EXPECT_EQ(l.module.getOutputPortLabel(2), "Out 3/4");
    EXPECT_FALSE(l.module.setOutputJoined(2, true)) << "only a 2-channel bus joins";
}

TEST(HostedPluginOutputsTest, TheShownAndJoinedChoiceSurvivesAStateRoundTrip) {
    Loaded l(samplerWithAux);
    ASSERT_TRUE(l.module.hasInstance());
    l.module.setOutputShown(2, true);
    l.module.setOutputShown(3, true);
    l.module.setOutputJoined(3, true);
    const juce::var state = l.module.getExtraState();
    const auto* outputs = state.getProperty("outputs", {}).getArray();
    ASSERT_NE(outputs, nullptr);
    EXPECT_EQ(outputs->size(), 4);

    HostedPluginBackend::ScopedDefault installed(&l.backend);
    HostedPluginModule restored;
    restored.prepareToPlay(kSampleRate, kBlockSize);
    restored.setExtraState(state);
    ASSERT_TRUE(pumpUntil([&] { return restored.hasInstance(); }));

    const auto& buses = restored.getOutputBuses();
    ASSERT_EQ(buses.size(), 4u);
    EXPECT_TRUE(buses[0].shown);
    EXPECT_FALSE(buses[1].shown);
    EXPECT_TRUE(buses[2].shown);
    EXPECT_FALSE(buses[2].joined);
    EXPECT_TRUE(buses[3].shown);
    EXPECT_TRUE(buses[3].joined);
    EXPECT_EQ(restored.getVisibleOutputPortCount(), 5);
}

TEST(HostedPluginOutputsTest, AProjectSavedBeforeOutputsWereChosenShowsTheBusesTheInstanceHadOnByDefault) {
    // Main + bus 1 on by default, bus 2 off: before this existed the raw channels were exactly those four.
    FakeBackend backend([] {
        return std::make_unique<FakeMultiOut>(
            0, std::vector<OutBus>{{"Main", 2, true}, {"Aux 1", 2, true}, {"Aux 2", 2, false}});
    });
    HostedPluginBackend::ScopedDefault installed(&backend);

    {
        Loaded fresh([] {
            return std::make_unique<FakeMultiOut>(
                0, std::vector<OutBus>{{"Main", 2, true}, {"Aux 1", 2, true}, {"Aux 2", 2, false}});
        });
        ASSERT_TRUE(fresh.module.hasInstance());
        EXPECT_EQ(fresh.module.getVisibleOutputPortCount(), 2) << "a fresh load shows the main bus only";
    }

    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty("pluginFormat", "VST3");
    object->setProperty("pluginName", "Fake Multi Out");
    object->setProperty("pluginUid", 0x4d554c54);
    HostedPluginModule restored;
    restored.prepareToPlay(kSampleRate, kBlockSize);
    restored.setExtraState(juce::var(object.get())); // no "outputs" key
    ASSERT_TRUE(pumpUntil([&] { return restored.hasInstance(); }));

    EXPECT_EQ(restored.getVisibleOutputPortCount(), 4) << "every jack the old project had";
    EXPECT_TRUE(restored.getOutputBuses()[1].shown);
    EXPECT_FALSE(restored.getOutputBuses()[1].joined);
    EXPECT_EQ(restored.getTotalNumOutputChannels(), HostedPluginModule::kMaxPluginOutputChannels);
}

TEST(HostedPluginOutputsTest, AnOldProjectWhosePluginWasWiderThan16ChannelsReopensWithTheMainBusOnly) {
    // Before outputs were chosen, a plugin on by default with more than 16 outputs (Maschine 2's 32) was cut to its
    // main bus or refused, so an old project never had its aux jacks: it must not reopen with 32 of them.
    FakeBackend backend(maschineShape);
    HostedPluginBackend::ScopedDefault installed(&backend);

    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty("pluginFormat", "VST3");
    object->setProperty("pluginName", "Fake Multi Out");
    object->setProperty("pluginUid", 0x4d554c54);
    HostedPluginModule restored;
    restored.prepareToPlay(kSampleRate, kBlockSize);
    restored.setExtraState(juce::var(object.get())); // no "outputs" key
    ASSERT_TRUE(pumpUntil([&] { return restored.hasInstance(); })) << restored.getStatusMessage();

    EXPECT_EQ(restored.getVisibleOutputPortCount(), 2) << "main bus only";
    EXPECT_EQ(restored.getActiveInstanceForEditor()->getTotalNumOutputChannels(), 32) << "every output still renders";
}

TEST(HostedPluginOutputsTest, ModulationCvOnChannelsAbove16StillReachesTheParameterWith32Outputs) {
    // Regression test for FRO753: the output-only clear used to wipe the CV channels 16..31 before they were read.
    Loaded l(maschineShape);
    ASSERT_TRUE(l.module.hasInstance());
    const int channel = l.module.bindModSlot("cutoff");
    ASSERT_EQ(channel, HostedPluginModule::kModChannelBase);

    juce::AudioBuffer<float> buffer(HostedPluginModule::kMaxPluginInputChannels + HostedPluginModule::kMaxModSlots,
                                    kBlockSize);
    buffer.clear();
    juce::FloatVectorOperations::fill(buffer.getWritePointer(channel), 0.3f, kBlockSize);
    juce::MidiBuffer midi;
    l.module.processBlock(buffer, midi);

    EXPECT_NEAR(l.module.findInstanceParameter("cutoff")->getValue(), 0.5f, 1e-5f);
}

TEST(HostedPluginOutputsTest, AMainBusWiderThan64ChannelsIsRefusedWithTheLimitInTheMessage) {
    Loaded l([] { return std::make_unique<FakeMultiOut>(0, std::vector<OutBus>{{"Main", 66, true}}); });
    EXPECT_FALSE(l.module.hasInstance());
    EXPECT_TRUE(l.module.getStatusMessage().contains("64 out")) << l.module.getStatusMessage();
    EXPECT_TRUE(l.module.getStatusMessage().contains("66"));
}

TEST(HostedPluginOutputsTest, HidingAnOutputThroughTheCardDropsTheCablesLeftOnIt) {
    FakeBackend backend(samplerWithAux);
    HostedPluginBackend::ScopedDefault installed(&backend);
    AudioEngine engine;
    GraphEditor editor(engine);
    editor.setSize(800, 600);
    auto& graph = engine.getGraph();

    auto* hosted = new HostedPluginModule();
    auto hostedNode = graph.addNode(std::unique_ptr<juce::AudioProcessor>(hosted));
    hosted->loadPlugin(description(), backend);
    ASSERT_TRUE(pumpUntil([&] { return hosted->hasInstance(); }));
    auto delayNode = graph.addNode(std::make_unique<DelayModule>());
    ASSERT_TRUE(graph.addConnection({{hostedNode->nodeID, 0}, {delayNode->nodeID, 0}}));
    ASSERT_TRUE(hosted->setOutputShown(2, true)); // before a card exists: nothing to clean up yet
    ASSERT_TRUE(graph.addConnection({{hostedNode->nodeID, 4}, {delayNode->nodeID, 1}}));
    editor.updateComponents();
    ASSERT_NE(std::find_if(editor.getModuleComponents().begin(), editor.getModuleComponents().end(),
                           [&](auto* c) { return c->getModule() == hosted; }),
              editor.getModuleComponents().end());

    ASSERT_TRUE(hosted->setOutputShown(2, false));

    for (const auto& c : graph.getConnections())
        if (c.source.nodeID == hostedNode->nodeID && !c.source.isMIDI())
            EXPECT_LT(c.source.channelIndex, 2) << "a cable was left on the hidden Snare output";
    EXPECT_TRUE(graph.isConnected({{hostedNode->nodeID, 0}, {delayNode->nodeID, 0}})) << "the main bus's cable stays";
}

// ---- The Outputs panel and the fold line (card level)
// ----------------------------------------------------------------

namespace {

/** A click the way the button does it, with the message it posts delivered. */
void clickIt(juce::Button& button) {
    bool fired = false;
    auto original = std::move(button.onClick);
    button.onClick = [&] {
        if (original)
            original();
        fired = true;
    };
    button.triggerClick();
    synth::test::waitUntil([&] { return fired; });
    button.onClick = std::move(original);
}

/** A card on a live editor with an undo manager, showing the Hosted Plugin built by `factory`. */
struct CardRig {
    explicit CardRig(FakeBackend::Factory factory)
        : backend(std::move(factory))
        , installed(&backend)
        , editor(engine, &undo)
        , capture(editor) {
        editor.setSize(800, 600);
        auto& graph = engine.getGraph();
        hosted = new HostedPluginModule();
        hostedNode = graph.addNode(std::unique_ptr<juce::AudioProcessor>(hosted));
        hosted->loadPlugin(description(), backend);
        pumpUntil([&] { return hosted->hasInstance(); });
        delayNode = graph.addNode(std::make_unique<DelayModule>());
        editor.updateComponents();
    }

    ModuleComponent* card() {
        for (auto* c : editor.getModuleComponents())
            if (c->getModule() == hosted)
                return c;
        return nullptr;
    }
    synth::ui::HostedOutputsStrip* strip() { return card()->getHostedOutputs(); }
    bool connected(int rawChannel) {
        return engine.getGraph().isConnected({{hostedNode->nodeID, rawChannel}, {delayNode->nodeID, 0}});
    }
    void cable(int rawChannel) {
        ASSERT_TRUE(engine.getGraph().addConnection({{hostedNode->nodeID, rawChannel}, {delayNode->nodeID, 0}}));
    }
    /** Opens the panel through the routing button and returns it. */
    synth::ui::HostedOutputsPanel* openPanel() {
        clickIt(card()->getHostedOutputs()->routingButton());
        return dynamic_cast<synth::ui::HostedOutputsPanel*>(capture.content());
    }
    bool shown(int bus) {
        for (const auto& b : hosted->getOutputBuses())
            if (b.busIndex == bus)
                return b.shown;
        return false;
    }

    AppUndoManager undo;
    FakeBackend backend;
    HostedPluginBackend::ScopedDefault installed;
    AudioEngine engine;
    GraphEditor editor;
    main_popover::Capture capture;
    HostedPluginModule* hosted = nullptr;
    juce::AudioProcessorGraph::Node::Ptr hostedNode, delayNode;
};

juce::DrawableButton* dualIOButtonOf(ModuleComponent& card) {
    for (auto* child : card.getChildren())
        if (auto* button = dynamic_cast<juce::DrawableButton*>(child))
            if (button->getName() == "Dual I/O")
                return button;
    return nullptr;
}
} // namespace

TEST(HostedPluginOutputsPanelTest, TheRoutingButtonOpensThePanelOnAMultiOutputPluginAndFlipsDualIOOnATwoOutOne) {
    {
        CardRig rig(samplerWithAux);
        ASSERT_NE(rig.card(), nullptr);
        ASSERT_NE(rig.strip(), nullptr);
        EXPECT_TRUE(rig.strip()->routingButton().isVisible());
        auto* dual = dualIOButtonOf(*rig.card());
        ASSERT_NE(dual, nullptr);
        EXPECT_FALSE(dual->isVisible()) << "the Outputs button takes the Dual I/O button's place";
        auto* panel = rig.openPanel();
        ASSERT_NE(panel, nullptr);
        EXPECT_EQ(panel->getNumRowsForTest(), 4);
        EXPECT_FALSE(panel->getShowToggleForTest(0).isEnabled()) << "the main bus is locked on";
        EXPECT_EQ(panel->getShowToggleForTest(2).getTitle(), "Show Snare output");
    }
    {
        CardRig rig([] { return std::make_unique<FakeMultiOut>(0, std::vector<OutBus>{{"Main", 2, true}}); });
        ASSERT_NE(rig.card(), nullptr);
        auto* dual = dualIOButtonOf(*rig.card());
        ASSERT_NE(dual, nullptr);
        ASSERT_TRUE(dual->isVisible());
        auto* param = findParameterByID(rig.hosted, "dualIO");
        ASSERT_NE(param, nullptr);
        const float before = param->getValue();
        clickIt(*dual);
        EXPECT_NE(param->getValue(), before) << "a plain 2-out plugin keeps its Dual I/O flip";
        EXPECT_EQ(rig.capture.opens, 0);
    }
}

TEST(HostedPluginOutputsPanelTest, TheShowSwitchAddsAndRemovesTheJacks) {
    CardRig rig(samplerWithAux);
    auto* panel = rig.openPanel();
    ASSERT_NE(panel, nullptr);
    EXPECT_EQ(rig.hosted->getVisibleOutputPortCount(), 2);
    clickIt(panel->getShowToggleForTest(2));
    EXPECT_TRUE(rig.shown(2));
    EXPECT_EQ(rig.hosted->getVisibleOutputPortCount(), 4);
    EXPECT_TRUE(rig.hosted->getOutputPortLabel(2).contains("Snare"));
    clickIt(panel->getShowToggleForTest(2));
    EXPECT_FALSE(rig.shown(2));
    EXPECT_EQ(rig.hosted->getVisibleOutputPortCount(), 2);
}

TEST(HostedPluginOutputsPanelTest, HidingAnOutputTakesItsCablesAndOneUndoBringsBothBack) {
    CardRig rig(samplerWithAux);
    auto* panel = rig.openPanel();
    ASSERT_NE(panel, nullptr);
    clickIt(panel->getShowToggleForTest(2));
    rig.cable(4);
    ASSERT_TRUE(rig.connected(4));

    clickIt(panel->getShowToggleForTest(2)); // hide
    EXPECT_FALSE(rig.shown(2));
    EXPECT_FALSE(rig.connected(4)) << "the cable goes with the output";

    ASSERT_TRUE(rig.undo.undo());
    EXPECT_TRUE(rig.shown(2)) << "one undo shows the output again";
    EXPECT_TRUE(rig.connected(4)) << "and puts the cable back";
}

TEST(HostedPluginOutputsPanelTest, EachFooterActionIsOneUndoStep) {
    CardRig rig(samplerWithAux);
    auto* panel = rig.openPanel();
    ASSERT_NE(panel, nullptr);

    clickIt(panel->getFooterButtonForTest(0)); // Show all
    EXPECT_TRUE(rig.shown(1) && rig.shown(2) && rig.shown(3));
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_FALSE(rig.shown(1) || rig.shown(2) || rig.shown(3)) << "one undo reverts the whole Show all";

    ASSERT_TRUE(rig.undo.redo());
    clickIt(panel->getFooterButtonForTest(1)); // Main only
    EXPECT_FALSE(rig.shown(1) || rig.shown(2) || rig.shown(3));
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_TRUE(rig.shown(1) && rig.shown(2) && rig.shown(3));

    clickIt(panel->getFooterButtonForTest(2)); // Join all
    for (const auto& b : rig.hosted->getOutputBuses())
        EXPECT_TRUE(b.joined) << "bus " << b.busIndex;
    ASSERT_TRUE(rig.undo.undo());
    for (const auto& b : rig.hosted->getOutputBuses())
        EXPECT_FALSE(b.joined) << "bus " << b.busIndex;

    clickIt(panel->getFooterButtonForTest(3)); // Split all: nothing is joined, so nothing to record
    EXPECT_TRUE(rig.undo.canUndo());
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_FALSE(rig.shown(1)) << "a Split all that changed nothing recorded no step of its own";
}

TEST(HostedPluginOutputsPanelTest, FoldedCablesLeaveFromTheFoldLineAndUnfoldedOnesFromTheirRows) {
    CardRig rig(samplerWithAux);
    ASSERT_TRUE(rig.hosted->setOutputShown(2, true));
    rig.strip()->advanceForTest(1.0f);
    rig.cable(4);
    auto* card = rig.card();
    const auto row = card->getPortCenter(2, false);

    synth::ui::toggleHostedOutputsFold(*card);
    rig.strip()->advanceForTest(1.0f);
    ASSERT_TRUE(rig.hosted->getOutputsFolded());
    const auto folded = card->getPortCenter(2, false);
    const auto line = rig.strip()->foldLine().getBounds();
    EXPECT_EQ(folded.y, line.getCentreY()) << "a folded cable leaves from the fold line";
    EXPECT_GE(folded.x, line.getX());
    EXPECT_LE(folded.x, line.getRight() + 24);
    EXPECT_TRUE(rig.connected(4)) << "folding keeps the cable";

    synth::ui::toggleHostedOutputsFold(*card);
    rig.strip()->advanceForTest(1.0f);
    EXPECT_EQ(card->getPortCenter(2, false), row) << "unfolded, it is back on its own row";
}

TEST(HostedPluginOutputsPanelTest, TheFoldStateSurvivesSaveAndLoad) {
    CardRig rig(samplerWithAux);
    ASSERT_TRUE(rig.hosted->setOutputShown(2, true));
    ASSERT_TRUE(rig.hosted->setOutputsFolded(true));
    const juce::var state = rig.hosted->getExtraState();

    HostedPluginModule restored;
    restored.prepareToPlay(kSampleRate, kBlockSize);
    restored.setExtraState(state);
    ASSERT_TRUE(pumpUntil([&] { return restored.hasInstance(); }));
    EXPECT_TRUE(restored.getOutputsFolded());
    EXPECT_EQ(restored.getShownAuxOutputBusCount(), 1);

    // The load path: a card built after the project loads folded.
    CardRig loaded(samplerWithAux);
    loaded.hosted->setExtraState(state);
    pumpUntil([&] { return loaded.hosted->getOutputsFolded(); });
    loaded.editor.updateComponents();
    ASSERT_NE(loaded.strip(), nullptr);
    loaded.strip()->advanceForTest(1.0f);
    EXPECT_TRUE(loaded.strip()->foldLine().isVisible());
}

TEST(HostedPluginOutputsPanelTest, TheFoldLineIsATabStopThatEnterAndSpaceToggle) {
    CardRig rig(samplerWithAux);
    ASSERT_TRUE(rig.hosted->setOutputShown(2, true));
    auto& line = rig.strip()->foldLine();
    EXPECT_TRUE(line.getWantsKeyboardFocus());
    EXPECT_FALSE(line.getTitle().isEmpty());
    EXPECT_FALSE(line.getTooltip().isEmpty());
    EXPECT_FALSE(rig.hosted->getOutputsFolded());
    EXPECT_TRUE(line.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_TRUE(rig.hosted->getOutputsFolded());
    EXPECT_TRUE(line.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys(), ' ')));
    EXPECT_FALSE(rig.hosted->getOutputsFolded());
}

// ---- popovers the card's right-click menu opens ---------------------------------

namespace {

/** The card's menu as a right-click at `click` builds it (the pointer there), or as the keyboard builds it. */
juce::PopupMenu cardMenu(ModuleComponent& card, std::optional<juce::Point<int>> click) {
    juce::PopupMenu captured;
    card.setShowContextMenuHookForTest([&captured](juce::PopupMenu& menu) { captured = menu; });
    if (click) {
        synth::ui::setSyntheticPointer(*click);
        card.showContextMenu();
        synth::ui::clearSyntheticPointer();
    } else {
        card.showContextMenu(card.getScreenBounds());
    }
    card.setShowContextMenuHookForTest(nullptr);
    return captured;
}

/** Runs the menu item called `text` (the menu is closed by now, as when a user picks it); false when there is none. */
bool pickItem(const juce::PopupMenu& menu, const juce::String& text) {
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().text == text && it.getItem().action) {
            it.getItem().action();
            return true;
        }
    return false;
}

/** Every item whose label ends in "...": the ones that open a popover, a dialog or a mode. */
juce::StringArray ellipsisItems(const juce::PopupMenu& menu) {
    juce::StringArray texts;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().text.endsWith("..."))
            texts.add(it.getItem().text);
    return texts;
}

} // namespace

TEST(HostedPluginOutputsPanelTest, EveryPopoverTheCardMenuOpensPointsAtTheClickAndAKeyboardMenuKeepsItsAnchors) {
    CardRig rig(samplerWithAux);
    auto* card = rig.card();
    ASSERT_NE(card, nullptr);
    const auto click = card->getScreenBounds().getCentre() + juce::Point<int>(13, 7);

    // The sweep: every "..." item of a hosted card's menu is either a popover covered below or a known non-popover. A
    // new popover item fails here until it takes the pointer anchor (card.menuPopoverAnchor()) and is added.
    const auto menu = cardMenu(*card, click);
    const juce::StringArray popovers{"Outputs...", "Control Style...", "Replace with...", "Edit Layout..."};
    const juce::StringArray notPopovers{"Add control from plugin window...", "Save as Snippet..."};
    for (const auto& text : ellipsisItems(menu))
        EXPECT_TRUE(popovers.contains(text) || notPopovers.contains(text))
            << "'" << text << "' is a new card menu item: if it opens a popover, anchor it at card.menuPopoverAnchor() "
            << "and list it in this test";

    int opened = 0;
    for (const auto& text : popovers) {
        rig.capture.closeNow();
        const int before = rig.capture.opens;
        if (!pickItem(menu, text)) {
            EXPECT_EQ(text, "Control Style...") << text << " is missing from a hosted multi-output card's menu";
            continue; // a card with no slider has no Control Style entry
        }
        ASSERT_TRUE(pumpUntil([&] { return rig.capture.opens > before; })) << text << " opened nothing";
        ++opened;
        EXPECT_TRUE(rig.capture.lastArea.contains(click)) << text << " does not point at the click";
        EXPECT_LE(rig.capture.lastArea.getWidth(), 16) << text << " points at more than the click";
    }
    EXPECT_GE(opened, 3);

    // Opened from the keyboard there is no pointer: Outputs keeps the button, Replace keeps the card.
    const auto keyboardMenu = cardMenu(*card, std::nullopt);
    EXPECT_FALSE(card->menuPopoverAnchor().has_value());
    rig.capture.closeNow();
    ASSERT_TRUE(pickItem(keyboardMenu, "Outputs..."));
    EXPECT_EQ(rig.capture.lastArea, rig.strip()->routingButton().getScreenBounds());
    rig.capture.closeNow();
    ASSERT_TRUE(pickItem(keyboardMenu, "Replace with..."));
    EXPECT_EQ(rig.capture.lastArea, card->getScreenBounds());
}

TEST(HostedPluginOutputsPanelTest,
     TheOutputsButtonStillPointsAtTheButtonAfterTheMenuOpenedItAtAClickAndItOpensTwiceInARow) {
    CardRig rig(samplerWithAux);
    auto* card = rig.card();
    ASSERT_NE(card, nullptr);
    const auto click = card->getScreenBounds().getCentre();
    ASSERT_TRUE(pickItem(cardMenu(*card, click), "Outputs..."));
    ASSERT_TRUE(pumpUntil([&] { return rig.capture.opens == 1; }));
    EXPECT_TRUE(rig.capture.lastArea.contains(click));
    rig.capture.closeNow();

    ASSERT_NE(rig.openPanel(), nullptr);
    EXPECT_EQ(rig.capture.lastArea, rig.strip()->routingButton().getScreenBounds())
        << "the button keeps its own anchor, whatever the last menu did";
    rig.capture.closeNow();
    ASSERT_TRUE(pickItem(cardMenu(*card, click), "Outputs..."));
    EXPECT_TRUE(pumpUntil([&] { return rig.capture.opens == 3; })) << "the menu opens it a second time";
}

TEST(HostedPluginOutputsPanelTest, ASixteenRowPanelOpenedByAClickAtTheTopOfTheCanvasStaysOnTheScreen) {
    CardRig rig(maschineShape);
    rig.editor.setSize(1000, 800); // the panel is about 640 px tall: a screen, not the rig's 600 px default
    auto* card = rig.card();
    ASSERT_NE(card, nullptr);
    const auto click = rig.editor.getScreenPosition() + juce::Point<int>(30, 3);
    ASSERT_TRUE(pickItem(cardMenu(*card, click), "Outputs..."));
    ASSERT_TRUE(pumpUntil([&] { return rig.capture.box() != nullptr; }));
    auto* panel = dynamic_cast<synth::ui::HostedOutputsPanel*>(rig.capture.content());
    ASSERT_NE(panel, nullptr);
    EXPECT_EQ(panel->getNumRowsForTest(), 16);
    EXPECT_TRUE(rig.editor.getLocalBounds().contains(rig.capture.box()->getBounds()))
        << "the tall panel is clipped by the top of the screen";
}

TEST(HostedPluginOutputsPanelTest, TheJoinedSwitchesShowTheirWordsInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        SCOPED_TRACE(theme.name.toStdString());
        synth::theme::AppLookAndFeel lookAndFeel;
        lookAndFeel.applyTheme(theme);
        CardRig rig([] {
            return std::make_unique<FakeMultiOut>(
                0, std::vector<OutBus>{{"Main", 2, true}, {"Aux 1", 2, true}, {"Aux 2", 2, false}});
        });
        auto* panel = rig.openPanel();
        ASSERT_NE(panel, nullptr);
        panel->setLookAndFeel(&lookAndFeel);
        const auto switches = segment_label::switchesUnder(*panel);
        EXPECT_FALSE(switches.empty());
        for (auto* strip : switches)
            segment_label::expectLabels(*strip);
        panel->setLookAndFeel(nullptr);
    }
}
