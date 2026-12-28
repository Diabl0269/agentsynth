// Concern: the library's "Ready-made cards": every bundled card loads, lands folded as one card in one undo step and
// makes a sound; the rows are searchable, keyboard reachable and read only; a user's card of the same name stays apart.
#include "../../UniqueTempDir.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "SnippetManager.h"
#include "SnippetManager/ReadyMadeCards.h"
#include "UI/AddList/AddList.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Library/ModuleLibraryComponent/ModuleLibraryComponent.h"
#include <gtest/gtest.h>

namespace {

using synth::ReadyMadeCards;
using synth::SnippetManager;
using IO = juce::AudioProcessorGraph::AudioGraphIOProcessor;

struct Canvas {
    AudioEngine engine;
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};
    juce::Component dragSource;
    juce::File library = synth::test::uniqueTempFile("ready-made-library");

    Canvas() {
        library.createDirectory();
        undo.setGraphEditor(&editor);
        editor.setSize(1600, 1200);
        editor.snippetProvider = [this](const juce::String& key) { return ReadyMadeCards::load(library, key); };
    }
    ~Canvas() { library.deleteRecursively(); }

    void drop(const juce::String& key) {
        const juce::DragAndDropTarget::SourceDetails details(juce::var(SnippetManager::payloadForName(key)),
                                                             &dragSource, {700, 500});
        editor.itemDragEnter(details);
        editor.itemDragMove(details);
        editor.itemDropped(details);
    }

    int nodeCount() { return engine.getGraph().getNumNodes(); }

    juce::AudioProcessorGraph::Node* node(const juce::String& uuid) {
        for (auto* n : engine.getGraph().getNodes())
            if (n->properties["uuid"].toString() == uuid)
                return n;
        return nullptr;
    }

    /** A saw into the card's inlets, its outlets to the output; the peak over about half a second. */
    float peakThroughCard(const synth::Macro& card) {
        auto& graph = engine.getGraph();
        graph.setPlayConfigDetails(2, 2, 48000.0, 512);
        const auto in = graph.addNode(std::make_unique<IO>(IO::audioInputNode));
        const auto out = graph.addNode(std::make_unique<IO>(IO::audioOutputNode));
        for (const auto& port : card.ports) {
            auto* jack = node(port.nodeUuid);
            if (jack == nullptr)
                continue;
            if (port.isInput) {
                EXPECT_TRUE(graph.addConnection({{in->nodeID, 0}, {jack->nodeID, 0}}));
            } else {
                EXPECT_TRUE(graph.addConnection({{jack->nodeID, 0}, {out->nodeID, 0}}));
            }
        }
        graph.prepareToPlay(48000.0, 512);
        juce::AudioBuffer<float> block(2, 512);
        juce::MidiBuffer midi;
        float peak = 0.0f;
        for (int i = 0; i < 48; ++i) {
            block.clear();
            for (int n = 0; n < 512; ++n)
                block.setSample(0, n, 0.25f * (2.0f * (float)((i * 512 + n) % 437) / 437.0f - 1.0f));
            midi.clear();
            graph.processBlock(block, midi);
            peak = juce::jmax(peak, block.getMagnitude(0, 512));
        }
        return peak;
    }
};

bool namesAFile(const juce::var& value) {
    if (auto* object = value.getDynamicObject()) {
        for (const auto& property : object->getProperties())
            if (property.name.toString().containsIgnoreCase("path") || namesAFile(property.value))
                return true;
    } else if (auto* array = value.getArray()) {
        for (const auto& element : *array)
            if (namesAFile(element))
                return true;
    }
    return false;
}

/** Puts the keyboard cursor on the first row whose spoken text holds every one of `parts`. */
bool focusRow(ModuleLibraryComponent& library, const juce::StringArray& parts) {
    for (int i = 0; i < 200; ++i) {
        library.setKeyboardFocusedIndexForTest(i);
        const auto spoken = library.getAccessibilityValueText();
        bool all = library.getKeyboardFocusedIndex() == i;
        for (const auto& part : parts)
            all = all && spoken.contains(part);
        if (all)
            return true;
    }
    return false;
}

juce::Array<synth::SnippetInfo> aUserCardNamed(const juce::String& name) {
    synth::SnippetInfo info;
    info.name = name;
    info.moduleCount = 2;
    info.customModule = true;
    return {info};
}

juce::String firstCardName() { return ReadyMadeCards::list().getFirst().name; }

} // namespace

TEST(ReadyMadeCards, EveryBundledCardIsACustomModuleThatNamesNoFile) {
    const auto cards = ReadyMadeCards::list();
    ASSERT_FALSE(cards.isEmpty());
    for (const auto& card : cards) {
        SCOPED_TRACE(card.name);
        const auto json = ReadyMadeCards::load({}, ReadyMadeCards::keyForName(card.name));
        ASSERT_TRUE(json.isObject());
        EXPECT_TRUE(card.customModule) << "a ready-made card is one faced macro";
        EXPECT_FALSE(namesAFile(json));
        EXPECT_TRUE(json["sounds"].isVoid());
    }
}

TEST(ReadyMadeCards, EveryBundledCardDropsAsOneFoldedCardThatSoundsAndUndoesInOneStep) {
    for (const auto& info : ReadyMadeCards::list()) {
        SCOPED_TRACE(info.name);
        Canvas canvas;
        const int before = canvas.nodeCount();
        canvas.drop(ReadyMadeCards::keyForName(info.name));

        ASSERT_EQ(canvas.editor.getMacros().size(), 1);
        const auto card = canvas.editor.getMacros().getAll().front();
        EXPECT_TRUE(card.collapsed);
        EXPECT_TRUE(card.face.has_value());
        EXPECT_EQ(card.name, info.name);
        const int after = canvas.nodeCount();

        ASSERT_TRUE(canvas.undo.undo());
        EXPECT_EQ(canvas.nodeCount(), before);
        EXPECT_EQ(canvas.editor.getMacros().size(), 0);
        EXPECT_FALSE(canvas.undo.canUndo()) << "the drop was one step";
        ASSERT_TRUE(canvas.undo.redo());
        EXPECT_EQ(canvas.nodeCount(), after);
        ASSERT_EQ(canvas.editor.getMacros().size(), 1);

        const float peak = canvas.peakThroughCard(canvas.editor.getMacros().getAll().front());
        EXPECT_GT(peak, 0.05f) << "the card passes sound";
        EXPECT_LT(peak, 1.5f) << "and does not blow it up";
    }
}

TEST(ReadyMadeCards, AUserCardOfTheSameNameIsItsOwnCardAndDeletingItLeavesTheBundledOne) {
    Canvas canvas;
    const auto name = firstCardName();
    const auto key = ReadyMadeCards::keyForName(name);
    auto mine = ReadyMadeCards::load(canvas.library, key).clone();
    mine.getDynamicObject()->setProperty("description", "mine");
    ASSERT_TRUE(SnippetManager::saveSnippet(canvas.library, name, mine));
    const auto file = SnippetManager::fileForName(canvas.library, name);
    ASSERT_TRUE(file.existsAsFile());

    EXPECT_EQ(ReadyMadeCards::load(canvas.library, name)["description"].toString(), "mine");
    EXPECT_TRUE(ReadyMadeCards::load(canvas.library, key)["description"].isVoid());

    EXPECT_FALSE(SnippetManager::deleteSnippet(canvas.library, key))
        << "a bundled card's key names no file, so no delete reaches anything through it";
    EXPECT_TRUE(file.existsAsFile());
    ASSERT_TRUE(SnippetManager::deleteSnippet(canvas.library, name));
    EXPECT_TRUE(ReadyMadeCards::load(canvas.library, key).isObject());
}

TEST(ReadyMadeCardsLibrary, TheSectionIsThereOnlyWithSomethingInIt) {
    ModuleLibraryComponent library;
    library.setSize(240, 2000);
    EXPECT_FALSE(focusRow(library, {ModuleLibraryComponent::kReadyMadeHeader}));
    library.setReadyMadeCards(ReadyMadeCards::list());
    EXPECT_TRUE(focusRow(library, {ModuleLibraryComponent::kReadyMadeHeader, "section"}));
    library.setReadyMadeCards({});
    EXPECT_FALSE(focusRow(library, {ModuleLibraryComponent::kReadyMadeHeader}));
}

TEST(ReadyMadeCardsLibrary, ReturnInsertsTheBundledCardAndNeverTheUsersNamesake) {
    const auto name = firstCardName();
    ModuleLibraryComponent library;
    library.setSize(240, 2000);
    library.setSnippets(aUserCardNamed(name));
    library.setReadyMadeCards(ReadyMadeCards::list());
    juce::StringArray activated;
    library.onSnippetActivated = [&](const juce::String& key) { activated.add(key); };
    library.setSearchText(name);
    juce::Component& keys = library;

    ASSERT_TRUE(focusRow(library, {name + ", custom module, snippet", ModuleLibraryComponent::kSnippetsHeader}));
    EXPECT_TRUE(keys.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    ASSERT_TRUE(focusRow(library, {name + ", custom module, snippet", ModuleLibraryComponent::kReadyMadeHeader}));
    EXPECT_TRUE(keys.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));

    EXPECT_EQ(activated, juce::StringArray(name, ReadyMadeCards::keyForName(name)));
}

TEST(ReadyMadeCardsLibrary, ARowHasNoMenuThoughTheUsersNamesakeDoes) {
    const auto name = firstCardName();
    ModuleLibraryComponent library;
    library.setSize(240, 2000);
    library.setSnippets(aUserCardNamed(name));
    library.setReadyMadeCards(ReadyMadeCards::list());
    int menus = 0;
    library.setShowContextMenuHookForTest([&](juce::PopupMenu&) { ++menus; });

    ASSERT_TRUE(focusRow(library, {name, ModuleLibraryComponent::kReadyMadeHeader, "1 of"}));
    EXPECT_FALSE(library.showContextMenuForKeyboardFocus()) << "no Export or Delete on a bundled card";
    EXPECT_EQ(menus, 0);
    ASSERT_TRUE(focusRow(library, {name, ModuleLibraryComponent::kSnippetsHeader, "1 of"}));
    EXPECT_TRUE(library.showContextMenuForKeyboardFocus());
    EXPECT_EQ(menus, 1);
}

TEST(ReadyMadeCardsLibrary, TheAddListOffersItUnderItsOwnSectionAndActivatesThatRow) {
    const auto name = firstCardName();
    ModuleLibraryComponent library;
    library.setSnippets(aUserCardNamed(name));
    library.setReadyMadeCards(ReadyMadeCards::list());
    juce::String activated;
    library.onSnippetActivated = [&](const juce::String& key) { activated = key; };

    for (const auto& row : library.getAddListRows()) {
        if (row.kind != synth::ui::AddListLibraryKind::ReadyMade || row.text != name)
            continue;
        const auto items = synth::ui::buildAddListItems({}, {row}, synth::ui::AddListOrigin::Canvas);
        ASSERT_EQ(items.size(), 1u);
        EXPECT_EQ(items.front().category, "Ready-made cards");
        EXPECT_EQ(items.front().tag, "Custom module");
        EXPECT_TRUE(library.activateAddListRow(row));
    }
    EXPECT_EQ(activated, ReadyMadeCards::keyForName(name));
}

// A dropped card grows in and the output dock it pushes along glides there, as after a single module's drop.
TEST(ReadyMadeCards, ADroppedCardGrowsInInsteadOfAppearing) {
    Canvas canvas;
    canvas.engine.getGraph().addNode(std::make_unique<IO>(IO::audioOutputNode));
    canvas.editor.updateComponents();
    auto& glide = canvas.editor.getCardGlideForTest();
    glide.setForceAnimateForTest(true); // not on screen: the glide is what is under test

    canvas.drop(ReadyMadeCards::keyForName(firstCardName()));

    EXPECT_EQ(glide.enterGhostCount(), 1) << "one folded card arrives, its hidden members do not";
    EXPECT_TRUE(glide.isLive());
}
