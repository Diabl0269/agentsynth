// Concern: what a custom module's snippet FILE keeps beside parameters -- drawn filter and LFO shapes, a Macros
// knob's curve and name, a macro jack's shape and a cable's curve -- through the real save and library drop, compared
// as state and as rendered audio; and what it must never keep (a file path).
#include "../../UniqueTempDir.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ConnectionIndex.h"
#include "MacroFace.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/MacroControlModule.h"
#include "Modules/MacroInletModule.h"
#include "Modules/ModCurve.h"
#include "Modules/OscillatorModule.h"
#include "SnippetManager.h"
#include "TestPaths.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include <gtest/gtest.h>

namespace {

using NodeID = juce::AudioProcessorGraph::NodeID;
using synth::SnippetManager;

constexpr double kSampleRate = 48000.0;
constexpr int kBlock = 512;
constexpr int kBlocks = 64;

template <typename Module>
NodeID add(AudioEngine& engine, int x, int y) {
    auto node = engine.getGraph().addNode(std::make_unique<Module>());
    node->properties.set("x", x);
    node->properties.set("y", y);
    synth::AIStateMapper::ensureNodeUuid(node.get());
    return node->nodeID;
}

template <typename Module>
juce::AudioProcessorGraph::Node* firstNode(AudioEngine& engine) {
    for (auto* node : engine.getGraph().getNodes())
        if (dynamic_cast<Module*>(node->getProcessor()) != nullptr)
            return node;
    return nullptr;
}

template <typename Module>
Module* first(AudioEngine& engine) {
    auto* node = firstNode<Module>(engine);
    return node != nullptr ? static_cast<Module*>(node->getProcessor()) : nullptr;
}

void setChoice(juce::AudioProcessor& processor, const juce::String& id, const juce::String& choice) {
    for (auto* param : processor.getParameters())
        if (auto* p = dynamic_cast<juce::AudioParameterChoice*>(param); p != nullptr && p->paramID == id) {
            *p = p->choices.indexOf(choice);
            return;
        }
    ADD_FAILURE() << "no choice " << id;
}

/** A narrow resonant peak at 900 Hz: nothing like the default vowel shapes. */
synth::CustomFilterShapes drawnFilterShapes() {
    synth::CustomFilterShapes shapes;
    synth::CustomFilterShape shape;
    shape.name = "throat";
    shape.position = {0.5f, 0.5f};
    shape.curve.points = {
        {0.0f, 0.1f, 0.0f}, {synth::CustomFilterShapes::hzToX(900.0f), 0.95f, 0.0f}, {1.0f, 0.1f, 0.0f}};
    shapes.shapes.push_back(shape);
    shapes.sanitise();
    return shapes;
}

synth::LfoCustomShapes drawnLfoShapes() {
    synth::LfoCustomWave wave;
    wave.points = {{0.0f, 0.0f, 0.6f}, {0.2f, 1.0f, -0.4f}, {0.7f, 0.3f, 0.0f}, {1.0f, 0.0f, 0.0f}};
    wave.sanitise();
    return synth::LfoCustomShapes::single(wave);
}

/** Oscillator -> Filter (Custom), an LFO on the cutoff through a cable, a Macros knob and a Stereo macro jack. */
struct Canvas {
    AudioEngine engine;
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};
    juce::Component dragSource;
    ModuleBase* attenuverter = nullptr;

    Canvas() {
        undo.setGraphEditor(&editor);
        editor.setSize(3200, 2400);
    }

    void build(bool drawn) {
        const auto osc = add<OscillatorModule>(engine, 100, 100);
        const auto filter = add<FilterModule>(engine, 500, 100);
        const auto lfo = add<LFOModule>(engine, 900, 100);
        const auto bank = add<MacroControlModule>(engine, 1300, 100);
        const auto inlet = add<MacroInletModule>(engine, 100, 500);
        auto& graph = engine.getGraph();
        graph.addConnection({{osc, 0}, {filter, 0}});

        first<MacroInletModule>(engine)->setPortShape(MacroPortShape::Stereo);
        setChoice(*first<FilterModule>(engine), "filterType", "Custom");
        setChoice(*first<LFOModule>(engine), "shape", "Custom");
        if (drawn) {
            first<FilterModule>(engine)->setCustomShapes(drawnFilterShapes());
            first<LFOModule>(engine)->setCustomShapes(drawnLfoShapes());
            first<MacroControlModule>(engine)->setMacroCurve(0, synth::ModCurve::preset(synth::ModCurve::Preset::Exp));
            first<MacroControlModule>(engine)->setMacroName(0, "Throat");
        }

        auto atten = graph.addNode(synth::AIStateMapper::createModule("Attenuverter"));
        attenuverter = dynamic_cast<ModuleBase*>(atten->getProcessor());
        const int cutoffJack = first<FilterModule>(engine)->getModulationTargets().front().channelIndex;
        graph.addConnection({{lfo, 0}, {atten->nodeID, 0}});
        graph.addConnection({{atten->nodeID, 0}, {filter, cutoffJack}});
        if (drawn)
            attenuverter->setExtraState(synth::ModCurve::preset(synth::ModCurve::Preset::Log).toVar());

        editor.updateComponents();
        editor.setSelectedNodes({osc, filter, lfo, bank, inlet});
        const auto macroId = editor.getMacroController().groupSelectionIntoMacro();
        synth::MacroFace face;
        synth::CardSection section;
        section.id = "main";
        synth::CardParamItem item;
        item.node = graph.getNodeForId(filter)->properties["uuid"].toString();
        item.paramId = "cutoff";
        section.items.emplace_back(item);
        face.layout.sections.push_back(std::move(section));
        editor.getMacroController().setMacroFace(macroId, face);
        editor.getMacroController().selectMacro(macroId, false);
    }

    /** Stores the selection as the library file a user would save. */
    bool save(const juce::File& library, const juce::String& name) {
        return SnippetManager::saveSnippet(library, name, editor.extractSelectionSnippet(name));
    }

    /** The real gesture: the library's payload dragged over the canvas and dropped. */
    void drop(const juce::File& library, const juce::String& name) {
        editor.snippetProvider = [library](const juce::String& n) {
            return SnippetManager::loadSnippet(SnippetManager::fileForName(library, n));
        };
        const juce::DragAndDropTarget::SourceDetails details(juce::var(SnippetManager::payloadForName(name)),
                                                             &dragSource, {900, 700});
        editor.itemDragEnter(details);
        editor.itemDragMove(details);
        editor.itemDropped(details);
    }

    /** A saw into the patch's Filter and the Filter to the output, from a fresh prepare. */
    juce::AudioBuffer<float> render() {
        auto& graph = engine.getGraph();
        using IO = juce::AudioProcessorGraph::AudioGraphIOProcessor;
        graph.setPlayConfigDetails(2, 2, kSampleRate, kBlock);
        const auto in = graph.addNode(std::make_unique<IO>(IO::audioInputNode));
        const auto out = graph.addNode(std::make_unique<IO>(IO::audioOutputNode));
        const auto filter = firstNode<FilterModule>(engine)->nodeID;
        EXPECT_TRUE(graph.addConnection({{in->nodeID, 0}, {filter, 0}}));
        EXPECT_TRUE(graph.addConnection({{filter, 0}, {out->nodeID, 0}}));
        graph.prepareToPlay(kSampleRate, kBlock);
        first<FilterModule>(engine)->finishBackgroundWork();
        juce::AudioBuffer<float> all(1, kBlock * kBlocks);
        juce::AudioBuffer<float> block(2, kBlock);
        juce::MidiBuffer midi;
        for (int i = 0; i < kBlocks; ++i) {
            block.clear();
            for (int n = 0; n < kBlock; ++n)
                block.setSample(0, n, 0.25f * (2.0f * (float)((i * kBlock + n) % 437) / 437.0f - 1.0f));
            midi.clear();
            graph.processBlock(block, midi);
            all.copyFrom(0, i * kBlock, block, 0, 0, kBlock);
        }
        graph.removeNode(in->nodeID);
        graph.removeNode(out->nodeID);
        return all;
    }

    juce::String stateOfEveryModule() {
        juce::StringArray states;
        for (auto* node : engine.getGraph().getNodes())
            if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor()))
                if (module->getModuleType() != ModuleType::Attenuverter)
                    states.add(module->getName().upToFirstOccurrenceOf(" (", false, false) + " " +
                               juce::JSON::toString(module->getExtraState(), true));
        states.sort(false);
        return states.joinIntoString("\n");
    }

    synth::ModCurve cableCurve() {
        // The drop rebuilds the cable's attenuverter, so read the curve back off the patch.
        const auto cables =
            synth::AIStateMapper::modulationsToJSON(engine.getGraph(), synth::ConnectionIndex(engine.getGraph()));
        return synth::ModCurve::fromVar(cables.size() == 1 ? cables[0]["curve"] : juce::var());
    }
};

float rmsDifference(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) {
    double sum = 0.0;
    for (int i = 0; i < a.getNumSamples(); ++i) {
        const double d = a.getSample(0, i) - b.getSample(0, i);
        sum += d * d;
    }
    return (float)std::sqrt(sum / a.getNumSamples());
}

struct Library {
    juce::File dir = synth::test::uniqueTempFile("drawn-state-library");
    Library() { dir.createDirectory(); }
    ~Library() { dir.deleteRecursively(); }
};

} // namespace

// Regression test for FRO3416: a saved card dragged back from the library lost its drawn filter and LFO shapes.
TEST(SnippetDrawnState, ASavedCardDroppedFromTheLibraryHasTheSameStateCableCurveAndSound) {
    Library library;
    Canvas source;
    source.build(true);
    ASSERT_TRUE(source.save(library.dir, "Throat"));

    Canvas copy;
    copy.drop(library.dir, "Throat");

    ASSERT_NE(first<FilterModule>(copy.engine), nullptr);
    EXPECT_EQ(copy.stateOfEveryModule(), source.stateOfEveryModule());
    EXPECT_EQ(copy.cableCurve(), synth::ModCurve::preset(synth::ModCurve::Preset::Log));

    const auto original = source.render();
    ASSERT_GT(original.getRMSLevel(0, 0, original.getNumSamples()), 0.01f);
    EXPECT_LT(rmsDifference(original, copy.render()), 1.0e-4f);
}

// The audio comparison above means something only if the drawn state changes the sound.
TEST(SnippetDrawnState, TheDrawnStateIsAudible) {
    Canvas drawn, plain;
    drawn.build(true);
    plain.build(false);
    EXPECT_GT(rmsDifference(drawn.render(), plain.render()), 0.01f);
}

TEST(SnippetDrawnState, ADroppedCardIsOneUndoStepAndRedoKeepsItsShapes) {
    Library library;
    Canvas source;
    source.build(true);
    ASSERT_TRUE(source.save(library.dir, "Throat"));

    Canvas copy;
    const int serial = copy.undo.getEditSerial();
    copy.drop(library.dir, "Throat");
    const auto landed = copy.stateOfEveryModule();
    EXPECT_EQ(copy.undo.getEditSerial(), serial + 1);
    ASSERT_TRUE(copy.undo.undo());
    EXPECT_EQ(first<FilterModule>(copy.engine), nullptr);
    ASSERT_TRUE(copy.undo.redo());
    EXPECT_EQ(copy.stateOfEveryModule(), landed);
}

TEST(SnippetDrawnState, AFileStillNeverCarriesAStateThatCouldNameAResource) {
    for (const auto* type : {"Sampler", "Drum Kit", "Wavetable", "Hosted Plugin", "Channel Strip"}) {
        juce::DynamicObject::Ptr state = new juce::DynamicObject();
        state->setProperty("sampleFile", "/etc/passwd");
        juce::DynamicObject::Ptr node = new juce::DynamicObject();
        node->setProperty("id", 1);
        node->setProperty("type", type);
        node->setProperty("state", juce::var(state.get()));
        juce::DynamicObject::Ptr root = new juce::DynamicObject();
        root->setProperty("nodes", juce::Array<juce::var>{juce::var(node.get())});
        const auto prepared = SnippetManager::prepareForInsert(juce::var(root.get()), {0, 0}, 1);
        EXPECT_FALSE(prepared["nodes"][0].hasProperty("state")) << type;
    }
}

TEST(SnippetDrawnState, HandEditedShapesAreClampedOnTheDrop) {
    Library library;
    Canvas source;
    source.build(true);
    ASSERT_TRUE(source.save(library.dir, "Throat"));
    const auto file = SnippetManager::fileForName(library.dir, "Throat");
    const auto snippet = SnippetManager::loadSnippet(file);
    for (const auto& node : *snippet["nodes"].getArray())
        if (node["type"].toString() == "Filter")
            node.getDynamicObject()->setProperty(
                "state", juce::JSON::parse(R"({"version":1,"shapes":[{"position":[9,-9],)"
                                           R"("curve":{"points":[{"x":-5,"y":50},{"x":7,"y":-50}]}}]})"));
    ASSERT_TRUE(file.replaceWithText(juce::JSON::toString(snippet)));

    Canvas copy;
    copy.drop(library.dir, "Throat");

    ASSERT_NE(first<FilterModule>(copy.engine), nullptr);
    const auto& shapes = first<FilterModule>(copy.engine)->getCustomShapes().shapes;
    ASSERT_EQ(shapes.size(), 1u);
    for (const auto& point : shapes[0].curve.points)
        EXPECT_TRUE(point.x >= 0.0f && point.x <= 1.0f && point.y >= 0.0f && point.y <= 1.0f);
    for (const float c : shapes[0].position)
        EXPECT_TRUE(c >= 0.0f && c <= 1.0f);
}
