// The Hardware card's Port row: what it lists, how it keeps a missing port, one undo step per choice, following the
// module, the words for its state, and where Tab takes it.

#include "../../../Engine/HardwareMidi/FakeMidiOuts.h"
#include "../../../TestWait.h"
#include "../../Graph/CardBody/CardBodyTestHelpers.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/HardwareMidiOut.h"
#include "Modules/HardwareModule.h"
#include "UI/ModuleViews/HardwarePort/HardwarePortView.h"

using namespace cardbody_test;
using synth::MidiPortRef;
using synth::ui::HardwarePortView;

namespace {

const MidiPortRef kA{"a", "Synth A"};

struct HardwareCard {
    synth::test::FakeMidiOuts outs;
    CardCanvas canvas;
    NodeID id;
    HardwareModule* module = nullptr;
    HardwarePortView* view = nullptr;

    explicit HardwareCard(MidiPortRef saved = {}, int widthStep = 0) {
        outs.plugged = {kA, {"v", "Synth A VST"}, {"b", "Synth B"}};
        midi().setBackendForTest(outs.backend());
        auto processor = synth::AIStateMapper::createModule("Hardware");
        module = dynamic_cast<HardwareModule*>(processor.get());
        module->setPort(saved);
        juce::ignoreUnused(widthStep);
        id = canvas.add(std::move(processor), 40, 40);
        midi().refresh();
        canvas.editor.updateComponents();
        auto* body = canvas.card(id)->getCardBody();
        view = dynamic_cast<HardwarePortView*>(body->findView(synth::CardView::HardwarePort));
        settle();
        canvas.undo.getUndoManager().clearUndoHistory();
    }

    synth::HardwareMidiOut& midi() { return canvas.engine.getHardwareMidi(); }
    void settle() {
        midi().refresh();
        module->portChanges().dispatchPendingMessages();
    }
    juce::ComboBox& box() { return view->getPortBox(); }
    juce::StringArray rows() {
        juce::StringArray names;
        for (int i = 0; i < box().getNumItems(); ++i)
            names.add(box().getItemText(i));
        return names;
    }
    void choose(const juce::String& name) {
        const int index = rows().indexOf(name);
        ASSERT_GE(index, 0) << name;
        box().setSelectedItemIndex(index, juce::sendNotificationSync);
        settle();
    }
};

} // namespace

TEST(HardwarePortViewTest, ListsNoPortThenTheOfferedPortsButNeverAnEditorsPort) {
    HardwareCard c;
    ASSERT_NE(c.view, nullptr);
    EXPECT_EQ(c.rows(), juce::StringArray({"No port", "Synth A", "Synth B"}));
    EXPECT_EQ(c.box().getText(), "No port");
    EXPECT_EQ(c.view->getStatusText(), "Choose your synth's port");
}

namespace {
/** The status line: `text` whole on the card, `sentence` in its tooltip. */
void expectStatus(HardwarePortView& view, const juce::String& text, const juce::String& sentence) {
    EXPECT_EQ(view.getStatusText(), text);
    auto* label = dynamic_cast<juce::Label*>(view.findChildWithID("hardwarePortStatus"));
    ASSERT_NE(label, nullptr);
    EXPECT_TRUE(label->getTooltip().contains(sentence)) << label->getTooltip();
    const auto font = label->getLookAndFeel().getLabelFont(*label);
    EXPECT_GT(label->getWidth(), 0);
    EXPECT_LE(juce::GlyphArrangement::getStringWidth(font, text),
              (float)label->getBorderSize().subtractedFrom(label->getLocalBounds()).getWidth());
}
} // namespace

TEST(HardwarePortViewTest, WithNoOutputsItSaysSoUntilOneIsPluggedIn) {
    HardwareCard c;
    c.outs.plugged = {{"v", "Synth A VST"}}; // an editor's port is none to choose
    c.midi().devicesChanged();
    c.settle();
    EXPECT_EQ(c.rows(), juce::StringArray({"No port"}));
    expectStatus(*c.view, "No MIDI outputs found", "Connect your synth");

    c.outs.plugged = {kA};
    c.midi().devicesChanged();
    c.settle();
    EXPECT_EQ(c.rows(), juce::StringArray({"No port", "Synth A"}));
    EXPECT_EQ(c.view->getStatusText(), "Choose your synth's port");
}

TEST(HardwarePortViewTest, InThePluginItSaysItWorksInTheStandaloneAppOnly) {
    CardCanvas canvas(AudioEngine::HostMode::Hosted);
    const auto id = canvas.add(synth::AIStateMapper::createModule("Hardware"), 40, 40);
    canvas.editor.updateComponents();
    auto* view =
        dynamic_cast<HardwarePortView*>(canvas.card(id)->getCardBody()->findView(synth::CardView::HardwarePort));
    ASSERT_NE(view, nullptr);
    expectStatus(*view, "Works in the standalone app only", "in the standalone app, not in a plugin");

    // A project made in the app brings its port along; that is no reason to look for a fault in the cable.
    auto* module = dynamic_cast<HardwareModule*>(canvas.engine.getGraph().getNodeForId(id)->getProcessor());
    ASSERT_NE(module, nullptr);
    module->setPort({"a", "Synth A"});
    module->portChanges().dispatchPendingMessages();
    EXPECT_EQ(module->getPort().name, "Synth A");
    expectStatus(*view, "Works in the standalone app only", "in the standalone app, not in a plugin");
}

TEST(HardwarePortViewTest, AMissingSavedPortStaysListedAndChosenAndSaysSoInWords) {
    HardwareCard c({"z", "Old Synth"});
    EXPECT_EQ(c.rows(), juce::StringArray({"No port", "Synth A", "Synth B", "Old Synth (not connected)"}));
    EXPECT_EQ(c.box().getText(), "Old Synth (not connected)");
    EXPECT_EQ(c.view->getStatusText(), "Not connected");
    EXPECT_TRUE(c.box().getTooltip().contains("Old Synth"));
    EXPECT_EQ(c.module->getPort(), (MidiPortRef{"z", "Old Synth"}));
    EXPECT_FALSE(c.canvas.undo.canUndo());
}

TEST(HardwarePortViewTest, ChoosingAPortIsOneUndoStepTheRowFollows) {
    HardwareCard c;
    const int before = c.canvas.undo.getEditSerial();
    c.choose("Synth B");
    EXPECT_EQ(c.module->getPort().identifier, "b");
    EXPECT_EQ(c.view->getStatusText(), "Connected");
    EXPECT_NE(c.canvas.undo.getEditSerial(), before) << "the project is not marked as changed";

    EXPECT_TRUE(c.canvas.undo.undo());
    c.settle();
    EXPECT_TRUE(c.module->getPort().isEmpty());
    EXPECT_EQ(c.box().getText(), "No port");
    EXPECT_FALSE(c.canvas.undo.canUndo()) << "the choice was more than one step";

    EXPECT_TRUE(c.canvas.undo.redo());
    c.settle();
    EXPECT_EQ(c.box().getText(), "Synth B");
}

TEST(HardwarePortViewTest, ArrowKeysStepThroughTheFreshListAsOneUndoStepAndReturnOpensIt) {
    HardwareCard c;
    ASSERT_TRUE(c.box().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    // The combo reports a key's choice on the message loop.
    ASSERT_TRUE(synth::test::waitUntil([&] { return c.module->getPort() == kA; }));
    c.settle();
    EXPECT_EQ(c.box().getText(), "Synth A");
    EXPECT_TRUE(c.canvas.undo.undo());
    c.settle();
    EXPECT_TRUE(c.module->getPort().isEmpty());
    EXPECT_FALSE(c.canvas.undo.canUndo());

    ASSERT_TRUE(c.box().keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_TRUE(c.box().isPopupActive());
    c.box().hidePopup();
}

TEST(HardwarePortViewTest, FollowsAPortSetFromElsewhereAndOneUnplugged) {
    HardwareCard c;
    c.module->setPort(kA);
    c.settle();
    EXPECT_EQ(c.box().getText(), "Synth A");

    c.outs.plugged = {};
    c.midi().devicesChanged();
    c.settle();
    EXPECT_EQ(c.box().getText(), "Synth A (not connected)");
    EXPECT_EQ(c.view->getStatusText(), "Not connected");
}

TEST(HardwarePortViewTest, ASavedAndReloadedProjectShowsThePort) {
    HardwareCard c;
    c.choose("Synth A");
    const auto saved = synth::AIStateMapper::graphToJSON(c.canvas.engine.getGraph());
    HardwareCard other;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(juce::JSON::parse(juce::JSON::toString(saved)),
                                                       other.canvas.engine.getGraph(), true, true));
    other.canvas.editor.updateComponents();
    HardwarePortView* view = nullptr;
    for (auto* node : other.canvas.engine.getGraph().getNodes())
        if (auto* module = dynamic_cast<HardwareModule*>(node->getProcessor())) {
            other.midi().refresh();
            module->portChanges().dispatchPendingMessages();
            view = dynamic_cast<HardwarePortView*>(
                other.canvas.card(node->nodeID)->getCardBody()->findView(synth::CardView::HardwarePort));
        }
    ASSERT_NE(view, nullptr);
    EXPECT_EQ(view->getPortBox().getText(), "Synth A");
}

TEST(HardwarePortViewTest, TabReachesPortThenChannelThenTheSwitch) {
    HardwareCard c;
    auto* card = c.canvas.card(c.id);
    juce::StringArray ids;
    for (auto* stop : card->createKeyboardFocusTraverser()->getAllComponents(card))
        ids.add(stop->getComponentID());
    const int port = ids.indexOf("Port"), channel = ids.indexOf("Channel"),
              keys = ids.indexOf("Send Its Own Keys Back");
    ASSERT_GE(port, 0) << ids.joinIntoString(",");
    EXPECT_LT(port, channel) << ids.joinIntoString(",");
    EXPECT_LT(channel, keys) << ids.joinIntoString(",");
}

TEST(HardwarePortViewTest, ALongPortNameFitsTheCardAndTheTooltipHasItWhole) {
    const juce::String name = "An Extremely Long Synthesizer Interface Port Name Number One MIDI";
    HardwareCard c({"z", name});
    auto* card = c.canvas.card(c.id);
    const auto box = card->getLocalArea(c.view, c.box().getBounds());
    EXPECT_TRUE(card->getLocalBounds().contains(box));
    EXPECT_TRUE(c.box().getTooltip().contains(name));
    const juce::Label* text = nullptr;
    for (auto* child : c.box().getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child))
            text = label;
    ASSERT_NE(text, nullptr);
    EXPECT_FLOAT_EQ(text->getMinimumHorizontalScale(), 1.0f) << "cut with an ellipsis, not squeezed";
}

TEST(HardwarePortViewTest, DeletingTheCardWithAPortChosenIsSafe) {
    HardwareCard c;
    c.choose("Synth A");
    c.canvas.engine.getGraph().removeNode(c.id);
    c.canvas.editor.updateComponents();
    EXPECT_EQ(c.canvas.card(c.id), nullptr);
}
