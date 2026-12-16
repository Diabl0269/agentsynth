// The agent tools over the real AI service: reading the patch and catalog, an apply that is one undo step, and a bad
// patch refused whole through the untrusted validation (graph and undo history untouched).

#include "../AIIntegrationService/AIIntegrationServiceTestFixture.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AI/Mcp/McpPatchTools.h"
#include "AI/Mcp/McpToolReplies.h"
#include "AppUndoManager.h"
#include "Modules/ModuleBase.h"

namespace synth {
namespace {

constexpr const char* kSimpleSynth =
    R"({"nodes":[{"id":1,"type":"Oscillator"},{"id":2,"type":"Filter"},
       {"id":3,"type":"Audio Output"}],
       "connections":[{"src":1,"srcPort":0,"dst":2,"dstPort":0},{"src":2,"srcPort":0,"dst":3,"dstPort":0}]})";

class McpPatchToolsTest : public ::testing::Test {
protected:
    juce::AudioProcessorGraph graph;
    AppUndoManager undoManager;
    AIIntegrationService ai{graph, &undoManager};
    mcp::McpPatchTools tools{ai};

    mcp::McpToolResult apply(const juce::String& patch, const juce::String& mode = "replace") {
        auto arguments = juce::var(new juce::DynamicObject());
        arguments.getDynamicObject()->setProperty("patch", juce::JSON::parse(patch));
        arguments.getDynamicObject()->setProperty("mode", mode);
        return tools.callTool("apply_patch", arguments);
    }
};

TEST_F(McpPatchToolsTest, ListsExactlyTheFourPatchTools) {
    juce::StringArray names;
    const auto list = tools.listTools(); // keep the array alive while it is walked
    for (const auto& tool : *list.getArray()) {
        names.add(tool["name"].toString());
        EXPECT_TRUE(tool["inputSchema"].isObject());
        EXPECT_TRUE(tool["description"].toString().isNotEmpty());
    }
    EXPECT_EQ(names, juce::StringArray({"get_patch", "get_module_catalog", "get_patch_schema", "apply_patch"}));
    EXPECT_FALSE(tools.hasTool("openProject"));
    EXPECT_FALSE(tools.hasTool("click"));
}

TEST_F(McpPatchToolsTest, ReadToolsReturnJson) {
    EXPECT_TRUE(juce::JSON::parse(tools.callTool("get_patch", {}).text).isObject());
    EXPECT_FALSE(tools.callTool("get_module_catalog", {}).isError);
    EXPECT_TRUE(juce::JSON::parse(tools.callTool("get_patch_schema", {}).text).isObject());
}

juce::var listArgument(const char* name, const juce::Array<juce::var>& values) {
    auto arguments = juce::var(new juce::DynamicObject());
    arguments.getDynamicObject()->setProperty(name, values);
    return arguments;
}

TEST_F(McpPatchToolsTest, TheDefaultCatalogIsOneShortLinePerModuleType) {
    const auto result = tools.callTool("get_module_catalog", {});
    ASSERT_FALSE(result.isError);
    EXPECT_LT(result.text.length(), mcp::kMaxToolResultChars / 3) << result.text.length();
    const auto lines = juce::StringArray::fromLines(result.text);
    for (const auto& type : AIStateMapper::authorableModuleTypes()) {
        const bool listed = std::any_of(lines.begin(), lines.end(), [&type](const juce::String& line) {
            return line.startsWith(type + " [") || line.startsWith(type + ":") || line.startsWith(type + " In:");
        });
        EXPECT_TRUE(listed) << type;
    }
    EXPECT_TRUE(result.text.contains("\nFilter [Filter]: Multi-mode resonant filter")) << result.text;
    // The number listed for a jack is the channel a cable or modulation names.
    const auto filter = AIStateMapper::createModule("Filter");
    const int cutoff = dynamic_cast<ModuleBase*>(filter.get())->modulationChannelForParam("cutoff");
    EXPECT_TRUE(result.text.fromFirstOccurrenceOf("\nFilter [", false, false)
                    .upToFirstOccurrenceOf("\n", false, false)
                    .contains(juce::String(cutoff) + " Cutoff"))
        << result.text;
}

TEST_F(McpPatchToolsTest, AskingForSomeTypesGivesTheirParametersUnderTheLimit) {
    const auto result = tools.callTool(
        "get_module_catalog",
        listArgument("types", {"Parametric EQ", "Drum Kit", "Wavetable", "Sampler", "Oscillator", "Filter"}));
    ASSERT_FALSE(result.isError) << result.text;
    EXPECT_LE(result.text.length(), mcp::kMaxToolResultChars) << result.text.length();
    const auto catalog = juce::JSON::parse(result.text);
    EXPECT_EQ(catalog["modules"].getDynamicObject()->getProperties().size(), 6);
    EXPECT_GT(catalog["modules"]["Filter"]["params"].size(), 0);
}

TEST_F(McpPatchToolsTest, ARequestOverTheLimitGetsAPlainMessage) {
    juce::Array<juce::var> all;
    for (const auto& type : AIStateMapper::authorableModuleTypes())
        all.add(type);
    const auto result = tools.callTool("get_module_catalog", listArgument("types", all));
    EXPECT_TRUE(result.isError);
    EXPECT_TRUE(result.text.contains("over the limit")) << result.text.substring(0, 300);
    EXPECT_LT(result.text.length(), 300);
}

TEST_F(McpPatchToolsTest, AnUnknownModuleTypeIsNamedWithTheRealOnes) {
    const auto result = tools.callTool("get_module_catalog", listArgument("types", {"Theremin"}));
    EXPECT_TRUE(result.isError);
    EXPECT_TRUE(result.text.contains("\"Theremin\"") && result.text.contains("Oscillator")) << result.text;
}

TEST_F(McpPatchToolsTest, TheSchemaAndAVeryLargePatchStayUnderTheLimit) {
    EXPECT_FALSE(tools.callTool("get_patch_schema", {}).isError);
    juce::StringArray nodes;
    for (int i = 0; i < 100; ++i)
        nodes.add(R"({"id":)" + juce::String(100 + i) + R"(,"type":"Oscillator"})");
    nodes.add(R"({"id":1,"type":"Audio Output"})");
    const auto built = apply(R"({"nodes":[)" + nodes.joinIntoString(",") +
                             R"(],"connections":[{"src":100,"srcPort":0,"dst":1,"dstPort":0}]})");
    ASSERT_FALSE(built.isError) << built.text;
    ASSERT_GT(ai.getPatchContext().length(), mcp::kMaxToolResultChars);

    const auto whole = tools.callTool("get_patch", {});
    ASSERT_FALSE(whole.isError) << whole.text;
    EXPECT_LE(whole.text.length(), mcp::kMaxToolResultChars);
    EXPECT_EQ(juce::JSON::parse(whole.text)["nodes"].size(), 101);
    const auto first = juce::JSON::parse(whole.text)["nodes"][0]["id"];
    const auto one = juce::JSON::parse(tools.callTool("get_patch", listArgument("ids", {first})).text);
    ASSERT_EQ(one["nodes"].size(), 1);
    EXPECT_TRUE(one["nodes"][0]["params"].isObject());
}

TEST_F(McpPatchToolsTest, APatchStringNestedTooDeeplyIsRefused) {
    auto arguments = std::make_unique<juce::DynamicObject>();
    arguments->setProperty("patch", juce::String::repeatedString("[", 500000));
    EXPECT_TRUE(tools.callTool("apply_patch", juce::var(arguments.release())).isError);
    EXPECT_EQ(graph.getNumNodes(), 0);
}

TEST_F(McpPatchToolsTest, ApplyBuildsThePatchAsOneUndoStep) {
    const auto result = apply(kSimpleSynth);
    ASSERT_FALSE(result.isError) << result.text;
    EXPECT_EQ(graph.getNumNodes(), 3);
    EXPECT_TRUE(result.text.startsWith("Applied as a replace. The patch now has 3 modules")) << result.text;
    const auto patch = juce::JSON::parse(tools.callTool("get_patch", {}).text);
    EXPECT_EQ(patch["nodes"].size(), 3);

    ASSERT_TRUE(undoManager.canUndo());
    ASSERT_TRUE(undoManager.undo());
    EXPECT_EQ(graph.getNumNodes(), 0);
    EXPECT_FALSE(undoManager.canUndo()); // one apply, one step
}

TEST_F(McpPatchToolsTest, AMergeKeepsWhatIsThere) {
    ASSERT_FALSE(apply(kSimpleSynth).isError);
    const auto result = apply(R"({"nodes":[{"id":50,"type":"LFO"}]})", "merge");
    ASSERT_FALSE(result.isError) << result.text;
    EXPECT_EQ(graph.getNumNodes(), 4);
}

TEST_F(McpPatchToolsTest, AnInvalidPatchIsRefusedWholeAndLeavesNoUndoStep) {
    ASSERT_FALSE(apply(kSimpleSynth).isError);
    ASSERT_TRUE(undoManager.undo());
    ASSERT_TRUE(undoManager.redo());
    const int nodesBefore = graph.getNumNodes();
    const auto shape = juce::JSON::toString(AIStateMapper::graphToJSON(graph));

    for (const auto* bad : {
             R"({"nodes":[{"id":1,"type":"NoSuchModule"},{"id":2,"type":"Audio Output"}]})",
             R"({"nodes":[{"id":1,"type":"Oscillator","params":{"bogus":1}}]})",
             R"({"nodes":[{"id":1,"type":"Oscillator"}],"timeline":{}})",
             R"({"nodes":[{"id":1,"type":"Oscillator","state":"AAAA"},{"id":2,"type":"Audio Output"}],
                "connections":[{"src":1,"srcPort":0,"dst":2,"dstPort":0}],"macros":[]})",
             R"({"nodes":[{"id":1,"type":"Oscillator"}],"connections":[{"src":1,"srcPort":0,"dst":99,"dstPort":0}]})",
         }) {
        const auto result = apply(bad, "merge");
        EXPECT_TRUE(result.isError) << bad;
        EXPECT_TRUE(result.text.startsWith("Refused, nothing changed: ")) << result.text;
        EXPECT_EQ(graph.getNumNodes(), nodesBefore) << bad;
        EXPECT_EQ(juce::JSON::toString(AIStateMapper::graphToJSON(graph)), shape) << bad;
    }
    // Still exactly the one step from the valid apply.
    ASSERT_TRUE(undoManager.undo());
    EXPECT_FALSE(undoManager.canUndo());
}

TEST_F(McpPatchToolsTest, ArgumentsThatAreNotAPatchAreRefused) {
    auto noPatch = juce::var(new juce::DynamicObject());
    EXPECT_TRUE(tools.callTool("apply_patch", noPatch).isError);
    auto badMode = juce::var(new juce::DynamicObject());
    badMode.getDynamicObject()->setProperty("patch", juce::JSON::parse(kSimpleSynth));
    badMode.getDynamicObject()->setProperty("mode", "wipe");
    EXPECT_TRUE(tools.callTool("apply_patch", badMode).isError);
    EXPECT_EQ(graph.getNumNodes(), 0);
}

TEST_F(McpPatchToolsTest, APatchSentAsAStringIsReadTheSameWay) {
    auto arguments = juce::var(new juce::DynamicObject());
    arguments.getDynamicObject()->setProperty("patch", juce::String(kSimpleSynth));
    arguments.getDynamicObject()->setProperty("mode", "replace");
    EXPECT_FALSE(tools.callTool("apply_patch", arguments).isError);
    EXPECT_EQ(graph.getNumNodes(), 3);
}

} // namespace

// The chat's last request (a local model on a patch with modules) turns ITS replace into a merge; an agent read the
// whole patch, so its replace stays a replace, and the chat's flag is still there for the chat's next Apply.
TEST_F(AIIntegrationServiceTest, AnAgentReplaceIgnoresTheChatsMergeOnlyFlag) {
    ASSERT_TRUE(service->applyPatch(kMinimalValidPatch));
    service->setProvider(std::make_unique<MockAIProvider>());
    service->sendMessage("make the bass wobble", nullptr, /*useStructuredOutput=*/true);
    ASSERT_TRUE(service->lastRequestWasMergeOnly());

    ASSERT_TRUE(service->applyAgentPatch(kSimpleSynth, /*mergeMode=*/false));
    EXPECT_EQ(graph->getNumNodes(), 3);
    EXPECT_FALSE(service->didLastPatchRepairMode());
    EXPECT_TRUE(service->lastRequestWasMergeOnly());
}

} // namespace synth
