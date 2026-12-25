// The agent tools over the real AI service: reading the patch and catalog, an apply that is one undo step, and a bad
// patch refused whole through the untrusted validation (graph and undo history untouched). Then the server controller:
// off by default, the token, and HTTP requests over a loopback socket, refused or applied (undoably).
// One file, so the AI service header is pulled into one translation unit fewer.

#include "../AIIntegrationService/AIIntegrationServiceTestFixture.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AI/Mcp/McpPatchTools.h"
#include "AI/Mcp/McpServerController.h"
#if JUCE_MAC || JUCE_LINUX
#include <sys/stat.h>
#endif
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

namespace synth {
namespace {

struct Reply {
    int status = 0;
    juce::var json;
};

// One HTTP exchange the way an MCP client makes it, pumping the message loop (where tools run) while it waits.
Reply send(int port, const std::string& request) {
    juce::StreamingSocket client;
    EXPECT_TRUE(client.connect("127.0.0.1", port, 2000));
    client.write(request.data(), static_cast<int>(request.size()));
    std::string bytes;
    const auto until = juce::Time::getMillisecondCounter() + 10000u;
    while (juce::Time::getMillisecondCounter() < until) {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
        if (client.waitUntilReady(true, 0) == 1) {
            char buf[4096];
            const int n = client.read(buf, sizeof(buf), false);
            if (n <= 0)
                break; // the server closes after one reply
            bytes.append(buf, static_cast<size_t>(n));
        }
    }
    Reply reply;
    if (bytes.rfind("HTTP/1.1 ", 0) == 0)
        reply.status = std::stoi(bytes.substr(9, 3));
    const auto split = bytes.find("\r\n\r\n");
    if (split != std::string::npos)
        reply.json = juce::JSON::parse(juce::String(bytes.substr(split + 4)));
    return reply;
}

std::string post(const juce::String& body, const juce::String& token, const juce::String& extra = {}) {
    juce::String request = "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n"
                           "Accept: application/json, text/event-stream\r\n";
    if (token.isNotEmpty())
        request << "Authorization: Bearer " << token << "\r\n";
    request << extra << "Content-Length: " << juce::String(static_cast<int>(body.getNumBytesAsUTF8())) << "\r\n\r\n"
            << body;
    return request.toStdString();
}

juce::String tokenOf(const mcp::McpServerController& controller) {
    return controller.getConnectCommand()
        .fromFirstOccurrenceOf("Bearer ", false, false)
        .upToFirstOccurrenceOf("\"", false, false);
}

class McpServerControllerTest : public ::testing::Test {
protected:
    juce::AudioProcessorGraph graph;
    AppUndoManager undoManager;
    AIIntegrationService ai{graph, &undoManager};
    juce::File keyFile{juce::File::createTempFile(".agentkey")};
    mcp::McpServerController controller{std::make_unique<mcp::McpPatchTools>(ai), "9.9.9", keyFile};

    juce::PropertiesFile settings{juce::File::createTempFile(".settings"), juce::PropertiesFile::Options()};

    void TearDown() override {
        settings.getFile().deleteFile();
        keyFile.deleteFile();
    }

    // The next launch: the server stops and starts again from what was saved. The controller object stays (there is
    // one per process), so what survives is only what the key file and the settings hold.
    mcp::McpServerController& relaunch(const juce::PropertiesFile* saved = nullptr) {
        juce::String error;
        controller.setRunning(false, error);
        if (saved != nullptr)
            controller.startIfEnabled(*saved);
        return controller;
    }
};

TEST_F(McpServerControllerTest, IsOffUntilTheSwitchIsOn) {
    EXPECT_EQ(mcp::McpServerController::current(), &controller);
    controller.startIfEnabled(settings); // nothing saved: off
    EXPECT_FALSE(controller.isRunning());
    EXPECT_EQ(controller.getPort(), 0);
    EXPECT_TRUE(controller.getConnectCommand().isEmpty());

    settings.setValue(mcp::kAgentServerEnabledSettingKey, false);
    controller.startIfEnabled(settings);
    EXPECT_FALSE(controller.isRunning());

    settings.setValue(mcp::kAgentServerEnabledSettingKey, true);
    controller.startIfEnabled(settings);
    EXPECT_TRUE(controller.isRunning());
    EXPECT_GT(controller.getPort(), 0);
}

TEST_F(McpServerControllerTest, StoppingClosesThePort) {
    juce::String error;
    ASSERT_TRUE(controller.setRunning(true, error)) << error;
    const int port = controller.getPort();
    ASSERT_TRUE(controller.setRunning(false, error));
    EXPECT_FALSE(controller.isRunning());
    juce::StreamingSocket client;
    EXPECT_FALSE(client.connect("127.0.0.1", port, 500));
}

TEST_F(McpServerControllerTest, TheKeyIsLongRandomAndKeptInAUserOnlyFile) {
    juce::String error;
    ASSERT_TRUE(controller.setRunning(true, error));
    const auto first = tokenOf(controller);
    EXPECT_EQ(first.length(), 64);
    EXPECT_TRUE(first.containsOnly("0123456789abcdef"));
    EXPECT_NE(mcp::makeAccessToken(), mcp::makeAccessToken());
    ASSERT_TRUE(keyFile.existsAsFile());
#if JUCE_MAC || JUCE_LINUX
    struct stat info{};
    ASSERT_EQ(::stat(keyFile.getFullPathName().toRawUTF8(), &info), 0);
    EXPECT_EQ(info.st_mode & 0777, static_cast<mode_t>(0600));
#endif
    EXPECT_TRUE(keyFile.loadFileAsString().contains(first));
}

TEST_F(McpServerControllerTest, ARestartKeepsTheKeyAndThePort) {
    juce::String error;
    ASSERT_TRUE(controller.setRunning(true, error));
    const auto key = tokenOf(controller);
    const int port = controller.getPort();
    auto& next = relaunch();
    ASSERT_TRUE(next.setRunning(true, error)) << error;
    EXPECT_EQ(tokenOf(next), key);
    EXPECT_EQ(next.getPort(), port);
    EXPECT_TRUE(next.getPortNote().isEmpty());
    // The old setup still works against the restarted server.
    const auto body = R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})";
    EXPECT_EQ(send(next.getPort(), post(body, key)).status, 200);
}

TEST_F(McpServerControllerTest, EveryStartGivesANewKeyButKeepsThePort) {
    settings.setValue(mcp::kAgentKeyDaysSettingKey, mcp::kAgentKeyEveryStart);
    controller.startIfEnabled(settings);
    juce::String error;
    ASSERT_TRUE(controller.setRunning(true, error));
    const auto first = tokenOf(controller);
    const int port = controller.getPort();
    auto& next = relaunch(&settings);
    ASSERT_TRUE(next.setRunning(true, error)) << error;
    EXPECT_NE(tokenOf(next), first);
    EXPECT_EQ(next.getPort(), port);
}

TEST_F(McpServerControllerTest, AKeyThatRanOutIsReplacedAtStart) {
    juce::String error;
    ASSERT_TRUE(controller.setRunning(true, error));
    auto key = *mcp::loadAgentKey(keyFile);
    const auto old = key.token;
    key.issuedMs = juce::Time::currentTimeMillis() - 8LL * 24 * 60 * 60 * 1000;
    ASSERT_TRUE(mcp::saveAgentKey(keyFile, key));
    settings.setValue(mcp::kAgentKeyDaysSettingKey, 7);
    auto& next = relaunch(&settings);
    ASSERT_TRUE(next.setRunning(true, error)) << error;
    EXPECT_NE(tokenOf(next), old);
    EXPECT_EQ(next.getPort(), key.port);
}

TEST_F(McpServerControllerTest, ARunningKeyIsRefusedOnceItsLifetimeEnds) {
    juce::String error;
    ASSERT_TRUE(controller.setRunning(true, error));
    const auto key = tokenOf(controller);
    const auto body = R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})";
    EXPECT_EQ(send(controller.getPort(), post(body, key)).status, 200);
    // Re-dating: a key made 8 days ago does not survive a 7 day lifetime, and the running server follows at once.
    auto stored = *mcp::loadAgentKey(keyFile);
    stored.issuedMs = juce::Time::currentTimeMillis() - 8LL * 24 * 60 * 60 * 1000;
    ASSERT_TRUE(mcp::saveAgentKey(keyFile, stored));
    auto& next = relaunch();
    next.setLifetimeDays(0); // never: the stored old key starts
    ASSERT_TRUE(next.setRunning(true, error)) << error;
    EXPECT_EQ(send(next.getPort(), post(body, key)).status, 200);
    next.setLifetimeDays(7);
    EXPECT_EQ(send(next.getPort(), post(body, key)).status, 401);
    EXPECT_TRUE(next.getKeyStatus().contains("ran out"));
}

TEST_F(McpServerControllerTest, NewKeyLocksOutTheOldKeyOnTheSamePort) {
    juce::String error;
    ASSERT_TRUE(controller.setRunning(true, error));
    const auto old = tokenOf(controller);
    const int port = controller.getPort();
    ASSERT_TRUE(controller.newKey(error)) << error;
    EXPECT_EQ(controller.getPort(), port);
    EXPECT_NE(tokenOf(controller), old);
    const auto body = R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})";
    EXPECT_EQ(send(port, post(body, old)).status, 401);
    EXPECT_EQ(send(port, post(body, tokenOf(controller))).status, 200);
    EXPECT_TRUE(mcp::loadAgentKey(keyFile)->token == tokenOf(controller));
}

TEST_F(McpServerControllerTest, ABusyPortFallsBackAndSaysSo) {
    juce::String error;
    ASSERT_TRUE(controller.setRunning(true, error));
    const int port = controller.getPort();
    controller.setRunning(false, error);
    juce::StreamingSocket squatter;
    ASSERT_TRUE(squatter.createListener(port, "127.0.0.1"));
    ASSERT_TRUE(controller.setRunning(true, error)) << error;
    EXPECT_NE(controller.getPort(), port);
    EXPECT_TRUE(controller.getPortNote().contains("Port " + juce::String(port) + " was busy"));
    EXPECT_EQ(mcp::loadAgentKey(keyFile)->port, controller.getPort());
}

TEST_F(McpServerControllerTest, TheConnectCommandNamesTheLoopbackUrlAndTheToken) {
    juce::String error;
    ASSERT_TRUE(controller.setRunning(true, error));
    const auto command = controller.getConnectCommand();
    EXPECT_TRUE(command.startsWith("claude mcp add --scope user --transport http agent-synth http://127.0.0.1:"));
    EXPECT_TRUE(command.contains(controller.getUrl() + " --header \"Authorization: Bearer "));
    EXPECT_TRUE(controller.getUrl().endsWith("/mcp"));
}

TEST_F(McpServerControllerTest, RequestsWithoutTheTokenOrFromAPageAreRefusedOverTheSocket) {
    juce::String error;
    ASSERT_TRUE(controller.setRunning(true, error)) << error;
    const auto body = R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})";
    EXPECT_EQ(send(controller.getPort(), post(body, {})).status, 401);
    EXPECT_EQ(send(controller.getPort(), post(body, "wrong")).status, 401);
    EXPECT_EQ(send(controller.getPort(), post(body, tokenOf(controller), "Origin: http://evil.example\r\n")).status,
              403);
    EXPECT_EQ(send(controller.getPort(), "GET /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n").status, 405);
}

TEST_F(McpServerControllerTest, AClientBuildsAPatchOverTheSocketAndItUndoesInOneStep) {
    juce::String error;
    ASSERT_TRUE(controller.setRunning(true, error)) << error;
    const auto token = tokenOf(controller);
    const int port = controller.getPort();

    const auto init = send(port, post(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":
        "2025-06-18","capabilities":{},"clientInfo":{"name":"test","version":"1"}}})",
                                      token));
    EXPECT_EQ(init.status, 200);
    EXPECT_EQ(init.json["result"]["serverInfo"]["version"].toString(), "9.9.9");
    EXPECT_EQ(send(port, post(R"({"jsonrpc":"2.0","method":"notifications/initialized"})", token)).status, 202);

    const auto list = send(port, post(R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})", token));
    EXPECT_EQ(list.json["result"]["tools"].size(), 4);

    const auto applied = send(port, post(R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":
        "apply_patch","arguments":{"mode":"replace","patch":{"nodes":[{"id":1,"type":"Oscillator"},
        {"id":2,"type":"Audio Output"}],"connections":[{"src":1,"srcPort":0,"dst":2,"dstPort":0}]}}}})",
                                         token));
    ASSERT_EQ(applied.status, 200);
    EXPECT_FALSE(static_cast<bool>(applied.json["result"]["isError"])) << juce::JSON::toString(applied.json);
    EXPECT_EQ(graph.getNumNodes(), 2);
    ASSERT_TRUE(undoManager.undo());
    EXPECT_EQ(graph.getNumNodes(), 0);
}

TEST_F(McpServerControllerTest, AnInvalidPatchOverTheSocketChangesNothing) {
    juce::String error;
    ASSERT_TRUE(controller.setRunning(true, error)) << error;
    const auto refused = send(controller.getPort(), post(R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{
        "name":"apply_patch","arguments":{"patch":{"nodes":[{"id":1,"type":"Oscillator"}],"midiRemote":{}}}}})",
                                                         tokenOf(controller)));
    ASSERT_EQ(refused.status, 200);
    EXPECT_TRUE(static_cast<bool>(refused.json["result"]["isError"]));
    EXPECT_EQ(graph.getNumNodes(), 0);
    EXPECT_FALSE(undoManager.canUndo());
}

} // namespace
} // namespace synth
