// Concern: recognising a custom module (one faced macro and nothing else) in a snippet, and Export and Import of a
// snippet file: copied out byte for byte, added only after the untrusted insert checks, never overwriting a name.
#include "MacroFace.h"
#include "MacroSet.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/OscillatorModule.h"
#include "SnippetManager.h"
#include "UserSettings.h"
#include <gtest/gtest.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace {

using NodeID = juce::AudioProcessorGraph::NodeID;
using synth::CardParamItem;
using synth::CardSection;
using synth::Macro;
using synth::MacroFace;
using synth::MacroSet;
using synth::SnippetManager;

juce::String uuidOf(const juce::AudioProcessorGraph::Node::Ptr& node) { return node->properties["uuid"].toString(); }

juce::AudioProcessorGraph::Node::Ptr addWithUuid(juce::AudioProcessorGraph& graph,
                                                 std::unique_ptr<juce::AudioProcessor> processor, int x) {
    auto node = graph.addNode(std::move(processor));
    node->properties.set("x", x);
    node->properties.set("y", 0);
    node->properties.set("uuid", juce::Uuid().toDashedString());
    return node;
}

juce::String firstParamId(const juce::AudioProcessorGraph::Node::Ptr& node) {
    for (auto* param : node->getProcessor()->getParameters())
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(param))
            return withId->paramID;
    return {};
}

MacroFace faceOn(const juce::AudioProcessorGraph::Node::Ptr& a, const juce::AudioProcessorGraph::Node::Ptr& b) {
    MacroFace face;
    face.widthStep = 1.5;
    CardSection section;
    section.id = "main";
    section.title = "Tone";
    for (const auto& node : {a, b}) {
        CardParamItem item;
        item.paramId = firstParamId(node);
        item.node = uuidOf(node);
        section.items.emplace_back(std::move(item));
    }
    face.layout.sections.push_back(std::move(section));
    return face;
}

/** An oscillator and a filter in one macro named "Wobble Bass", plus a stray LFO outside it. */
struct Source {
    juce::AudioProcessorGraph graph;
    juce::AudioProcessorGraph::Node::Ptr osc = addWithUuid(graph, std::make_unique<OscillatorModule>(), 0);
    juce::AudioProcessorGraph::Node::Ptr filter = addWithUuid(graph, std::make_unique<FilterModule>(), 300);
    juce::AudioProcessorGraph::Node::Ptr lfo = addWithUuid(graph, std::make_unique<LFOModule>(), 600);
    MacroSet macros;

    explicit Source(bool withFace = true) {
        Macro macro;
        macro.name = "Wobble Bass";
        macro.members = {uuidOf(osc), uuidOf(filter)};
        if (withFace)
            macro.face = faceOn(osc, filter);
        macros.add(macro);
    }

    juce::var snippet(bool includeLfo = false) {
        std::vector<NodeID> selection{osc->nodeID, filter->nodeID};
        if (includeLfo)
            selection.push_back(lfo->nodeID);
        return SnippetManager::extractSnippet(graph, selection, "Wobble Bass", false, macros);
    }
};

class ShareFixture : public ::testing::Test {
protected:
    void SetUp() override {
        root = synth::userSettingsRootDirectory().getChildFile("agentsynth-snippet-share-tests");
        root.deleteRecursively();
        library = root.getChildFile("library");
        outside = root.getChildFile("outside");
        ASSERT_TRUE(library.createDirectory());
        ASSERT_TRUE(outside.createDirectory());
    }
    void TearDown() override { root.deleteRecursively(); }

    int filesInLibrary() const { return library.getNumberOfChildFiles(juce::File::findFiles); }

    juce::File libraryFile(const juce::String& name) const { return SnippetManager::fileForName(library, name); }

    juce::File root, library, outside;
};

} // namespace

// ---- Detecting a custom module ----

TEST(CustomModuleSnippet, OneFacedMacroAndNothingElseIsACustomModule) {
    Source src;
    EXPECT_TRUE(SnippetManager::isCustomModuleSnippet(src.snippet()));
}

TEST(CustomModuleSnippet, AModuleOutsideTheMacroMakesItAnOrdinarySnippet) {
    Source src;
    EXPECT_FALSE(SnippetManager::isCustomModuleSnippet(src.snippet(/*includeLfo=*/true)));
}

TEST(CustomModuleSnippet, AMacroWithNoFaceIsNotACustomModule) {
    Source src(/*withFace=*/false);
    EXPECT_FALSE(SnippetManager::isCustomModuleSnippet(src.snippet()));
}

TEST(CustomModuleSnippet, ASnippetWithNoMacroIsNotACustomModule) {
    Source src;
    const auto plain = SnippetManager::extractSnippet(src.graph, {src.osc->nodeID, src.filter->nodeID}, "Plain");
    EXPECT_FALSE(SnippetManager::isCustomModuleSnippet(plain));
}

TEST(CustomModuleSnippet, TwoTopLevelMacrosAreNotACustomModule) {
    Source src;
    Macro second;
    second.name = "Other";
    second.members = {uuidOf(src.lfo)};
    second.face = faceOn(src.lfo, src.lfo);
    src.macros.add(second);
    const auto both = SnippetManager::extractSnippet(src.graph, {src.osc->nodeID, src.filter->nodeID, src.lfo->nodeID},
                                                     "Both", false, src.macros);
    EXPECT_FALSE(SnippetManager::isCustomModuleSnippet(both));
}

TEST(CustomModuleSnippet, AMacroNestedInsideTheFacedOneStillMakesACustomModule) {
    Source src;
    const auto outerId = src.macros.getAll()[0].id;
    src.macros.find(outerId)->members = {uuidOf(src.filter)};
    Macro inner;
    inner.name = "Inner";
    inner.members = {uuidOf(src.osc)};
    inner.parentId = outerId;
    src.macros.add(inner);
    EXPECT_TRUE(SnippetManager::isCustomModuleSnippet(src.snippet()));
}

TEST(CustomModuleSnippet, ABrokenParentLinkReadsAsTopLevelSoTwoMacrosAreNotOne) {
    Source src;
    auto snippet = src.snippet();
    auto* macros = snippet.getDynamicObject()->getProperty("macros").getArray();
    juce::DynamicObject::Ptr stray = new juce::DynamicObject();
    stray->setProperty("name", "Stray");
    stray->setProperty("parent", 7); // no such entry
    stray->setProperty("members", juce::Array<juce::var>{});
    macros->add(juce::var(stray.get()));
    EXPECT_FALSE(SnippetManager::isCustomModuleSnippet(snippet));
}

TEST(CustomModuleSnippet, MemberTypesListTheModulesInsideInOrder) {
    Source src;
    const auto types = SnippetManager::customModuleMemberTypes(src.snippet());
    ASSERT_EQ(types.size(), 2);
    EXPECT_NE(types[0], types[1]);
}

TEST_F(ShareFixture, TheLibraryListMarksACustomModuleRowAndLeavesOtherRowsPlain) {
    Source src;
    ASSERT_TRUE(SnippetManager::saveSnippet(library, "Wobble Bass", src.snippet()));
    ASSERT_TRUE(SnippetManager::saveSnippet(library, "Loose", src.snippet(/*includeLfo=*/true)));
    const auto list = SnippetManager::listSnippets(library);
    ASSERT_EQ(list.size(), 2);
    EXPECT_EQ(list[0].name, "Loose");
    EXPECT_FALSE(list[0].customModule);
    EXPECT_EQ(list[1].name, "Wobble Bass");
    EXPECT_TRUE(list[1].customModule);
    EXPECT_EQ(list[1].memberTypes.size(), 2);
}

// ---- Export ----

TEST_F(ShareFixture, ExportCopiesTheSnippetFileByteForByteAndAddsTheExtension) {
    Source src;
    ASSERT_TRUE(SnippetManager::saveSnippet(library, "Wobble Bass", src.snippet()));
    const auto result = SnippetManager::exportSnippet(library, "Wobble Bass", outside.getChildFile("Shared"));
    ASSERT_TRUE(result.ok) << result.message.toStdString();
    const auto copy = outside.getChildFile("Shared.agsnip");
    ASSERT_TRUE(copy.existsAsFile());
    EXPECT_EQ(copy.loadFileAsString(), libraryFile("Wobble Bass").loadFileAsString());
}

TEST_F(ShareFixture, ExportOfAMissingSnippetFailsAndWritesNothing) {
    const auto result = SnippetManager::exportSnippet(library, "Nope", outside.getChildFile("Nope.agsnip"));
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(outside.getNumberOfChildFiles(juce::File::findFiles), 0);
}

// ---- Import ----

TEST_F(ShareFixture, ExportDeleteImportBringsTheSnippetBackWithIdenticalContent) {
    Source src;
    ASSERT_TRUE(SnippetManager::saveSnippet(library, "Wobble Bass", src.snippet()));
    const auto before = libraryFile("Wobble Bass").loadFileAsString();
    const auto exported = outside.getChildFile("Wobble Bass.agsnip");
    ASSERT_TRUE(SnippetManager::exportSnippet(library, "Wobble Bass", exported).ok);
    ASSERT_TRUE(SnippetManager::deleteSnippet(library, "Wobble Bass"));
    ASSERT_EQ(filesInLibrary(), 0);

    const auto result = SnippetManager::importSnippet(exported, library);
    ASSERT_TRUE(result.ok) << result.message.toStdString();
    EXPECT_EQ(result.name, "Wobble Bass");
    EXPECT_FALSE(result.faceDropped);
    EXPECT_EQ(libraryFile("Wobble Bass").loadFileAsString(), before);
    EXPECT_TRUE(SnippetManager::isCustomModuleSnippet(SnippetManager::loadSnippet(libraryFile("Wobble Bass"))));
}

TEST_F(ShareFixture, ImportNeverOverwritesAnExistingSnippetOfTheSameName) {
    Source src;
    ASSERT_TRUE(SnippetManager::saveSnippet(library, "Wobble Bass", src.snippet()));
    const auto original = libraryFile("Wobble Bass").loadFileAsString();
    const auto exported = outside.getChildFile("Wobble Bass.agsnip");
    ASSERT_TRUE(SnippetManager::exportSnippet(library, "Wobble Bass", exported).ok);

    const auto first = SnippetManager::importSnippet(exported, library);
    const auto second = SnippetManager::importSnippet(exported, library);
    ASSERT_TRUE(first.ok && second.ok);
    EXPECT_EQ(first.name, "Wobble Bass 2");
    EXPECT_EQ(second.name, "Wobble Bass 3");
    EXPECT_EQ(libraryFile("Wobble Bass").loadFileAsString(), original);
    EXPECT_EQ(SnippetManager::getSnippetName(SnippetManager::loadSnippet(libraryFile("Wobble Bass 2"))),
              "Wobble Bass 2");
    EXPECT_EQ(SnippetManager::listSnippets(library).size(), 3);
}

TEST_F(ShareFixture, ImportTakesTheFileNameWhenTheSnippetHasNoName) {
    Source src;
    auto snippet = src.snippet();
    snippet.getDynamicObject()->removeProperty("name");
    const auto file = outside.getChildFile("From File Name.agsnip");
    ASSERT_TRUE(file.replaceWithText(juce::JSON::toString(snippet)));
    EXPECT_EQ(SnippetManager::importSnippet(file, library).name, "From File Name");
}

TEST_F(ShareFixture, ImportRefusesAnUnreadableFileWholeAndAddsNothing) {
    Source src;
    const auto good = juce::JSON::toString(src.snippet());

    const auto write = [&](const char* name, const juce::String& text) {
        const auto file = outside.getChildFile(name);
        EXPECT_TRUE(file.replaceWithText(text));
        return file;
    };
    const juce::File bad[] = {
        write("empty.agsnip", ""),
        write("not-json.agsnip", "this is not a snippet"),
        write("truncated.agsnip", good.substring(0, good.length() / 2)),
        write("no-nodes.agsnip", "{\"name\":\"X\",\"nodes\":[]}"),
        write("an-array.agsnip", "[1,2,3]"),
        write("unknown-type.agsnip", "{\"name\":\"X\",\"nodes\":[{\"id\":1,\"type\":\"No Such Module\"}]}"),
        outside.getChildFile("missing.agsnip"),
    };
    for (const auto& file : bad) {
        const auto result = SnippetManager::importSnippet(file, library);
        EXPECT_FALSE(result.ok) << file.getFileName();
        EXPECT_TRUE(result.message.contains("Nothing was added")) << file.getFileName();
        EXPECT_EQ(filesInLibrary(), 0) << file.getFileName();
    }
}

TEST_F(ShareFixture, ImportRefusesAnOversizedFileBeforeReadingIt) {
    const auto file = outside.getChildFile("huge.agsnip");
    {
        juce::FileOutputStream out(file);
        ASSERT_TRUE(out.openedOk());
        const juce::String chunk = juce::String::repeatedString("x", 1024);
        for (juce::int64 written = 0; written <= SnippetManager::kMaxImportBytes; written += 1024)
            out.writeText(chunk, false, false, nullptr);
    }
    const auto result = SnippetManager::importSnippet(file, library);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.message.contains("too large"));
    EXPECT_EQ(filesInLibrary(), 0);
}

TEST_F(ShareFixture, ImportCutsABadFaceAloneAndSaysSoWhileKeepingTheModules) {
    Source src;
    auto snippet = src.snippet();
    auto* macro = snippet.getDynamicObject()->getProperty("macros").getArray()->getReference(0).getDynamicObject();
    MacroFace bad = faceOn(src.osc, src.filter);
    const auto& members = *macro->getProperty("members").getArray();
    for (int i = 0; i < 2; ++i)
        std::get<CardParamItem>(bad.layout.sections[0].items[(size_t)i]).node = juce::String((int)members[i]);
    std::get<CardParamItem>(bad.layout.sections[0].items[0]).paramId = "no-such-param";
    macro->setProperty("face", bad.toVar());
    const auto file = outside.getChildFile("bad-face.agsnip");
    ASSERT_TRUE(file.replaceWithText(juce::JSON::toString(snippet)));

    const auto result = SnippetManager::importSnippet(file, library);
    ASSERT_TRUE(result.ok) << result.message.toStdString();
    EXPECT_TRUE(result.faceDropped);
    EXPECT_TRUE(result.message.contains("The module's face could not be read, so it shows as a plain macro"));
    const auto stored = SnippetManager::loadSnippet(libraryFile(result.name));
    EXPECT_EQ(SnippetManager::getModuleCount(stored), 2);
    EXPECT_FALSE(SnippetManager::isCustomModuleSnippet(stored)) << "the stored copy carries no face, so no card glyph";
    EXPECT_NE(stored.getProperty("macros", {}).getArray(), nullptr);
}

TEST_F(ShareFixture, AStateKeyInAnImportedFileIsIgnoredByTheInsertAndDoesNotRefuseIt) {
    Source src;
    auto snippet = src.snippet();
    snippet.getDynamicObject()->getProperty("nodes").getArray()->getReference(0).getDynamicObject()->setProperty(
        "state", "/etc/passwd");
    const auto file = outside.getChildFile("state.agsnip");
    ASSERT_TRUE(file.replaceWithText(juce::JSON::toString(snippet)));
    const auto result = SnippetManager::importSnippet(file, library);
    ASSERT_TRUE(result.ok) << result.message.toStdString();
    juce::AudioProcessorGraph target;
    const auto added =
        SnippetManager::insertSnippet(SnippetManager::loadSnippet(libraryFile(result.name)), target, {0, 0});
    EXPECT_EQ(added.size(), 2u);
}

TEST(SnippetUniqueName, FitsTheNameCapWhenTheBaseIsAlreadyAtIt) {
    const auto dir = synth::userSettingsRootDirectory().getChildFile("agentsynth-snippet-unique-tests");
    dir.deleteRecursively();
    ASSERT_TRUE(dir.createDirectory());
    const auto longName = juce::String::repeatedString("a", SnippetManager::kMaxNameLength);
    ASSERT_TRUE(dir.getChildFile(longName + ".agsnip").replaceWithText("{}"));
    const auto next = SnippetManager::uniqueName(dir, longName);
    EXPECT_LE(next.length(), SnippetManager::kMaxNameLength);
    EXPECT_TRUE(next.endsWith(" 2"));
    dir.deleteRecursively();
}
