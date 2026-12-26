// The two ask tools (docs/ai/mcp-server.md#asking-agent-synths-ai) over a fake ask target: listed only with a target,
// refused while the second switch is off, a request's limits, the job text, and the result states. Then one ask over
// the real controller and a loopback socket, with the switch read from the settings.

#include "../AIIntegrationService/AIIntegrationServiceTestFixture.h"
#include "AI/Mcp/McpAgentAsk.h"
#include "AI/Mcp/McpPatchTools.h"
#include "AI/Mcp/McpServerController.h"
#include "AppUndoManager.h"
#include <map>

namespace synth {
namespace {

struct FakeAskTarget : mcp::AgentAskTarget {
    int startAgentAsk(const juce::String& request, juce::String& refusal) override {
        requests.add(request);
        if (refuseWith.isNotEmpty()) {
            refusal = refuseWith;
            return 0;
        }
        return nextJob++;
    }
    std::optional<mcp::AgentAskResult> agentAskResult(int job) const override {
        const auto found = results.find(job);
        if (found == results.end())
            return std::nullopt;
        return found->second;
    }
    juce::StringArray requests;
    juce::String refuseWith;
    int nextJob = 3;
    std::map<int, mcp::AgentAskResult> results;
};

juce::var args(const char* key, const juce::var& value) {
    auto object = juce::var(new juce::DynamicObject());
    object.getDynamicObject()->setProperty(key, value);
    return object;
}

class McpAskToolsTest : public ::testing::Test {
protected:
    juce::AudioProcessorGraph graph;
    AppUndoManager undoManager;
    AIIntegrationService ai{graph, &undoManager};
    FakeAskTarget target;
    bool allowed = true;
    mcp::McpPatchTools tools{ai, &target, [this] { return allowed; }};

    mcp::McpToolResult ask(const juce::var& request) {
        return tools.callTool("ask_agent_synth", args("request", request));
    }
    mcp::McpToolResult result(const juce::var& job) { return tools.callTool("get_ask_result", args("job", job)); }
};

TEST_F(McpAskToolsTest, AnAskTargetAddsTheTwoToolsAfterThePatchTools) {
    juce::StringArray names;
    const auto list = tools.listTools();
    for (const auto& tool : *list.getArray()) {
        names.add(tool["name"].toString());
        EXPECT_TRUE(tool["inputSchema"].isObject());
    }
    EXPECT_EQ(names, juce::StringArray({"get_patch", "get_module_catalog", "get_patch_schema", "apply_patch",
                                        "ask_agent_synth", "get_ask_result"}));
    const auto askTool = (*list.getArray())[4];
    EXPECT_FALSE(static_cast<bool>(askTool["annotations"]["readOnlyHint"]));
    EXPECT_FALSE(static_cast<bool>(askTool["annotations"]["idempotentHint"]));
    EXPECT_TRUE(askTool["description"].toString().contains("AI uses"));
    EXPECT_TRUE(askTool["description"].toString().contains("AI chat"));
    EXPECT_TRUE(askTool["description"].toString().contains("one undo step"));
    EXPECT_TRUE(static_cast<bool>((*list.getArray())[5]["annotations"]["readOnlyHint"]));

    mcp::McpPatchTools withoutTarget{ai};
    EXPECT_FALSE(withoutTarget.hasTool("ask_agent_synth"));
    EXPECT_EQ(withoutTarget.listTools().size(), 4);
}

TEST_F(McpAskToolsTest, WithTheSwitchOffTheAskIsRefusedAndNothingIsSent) {
    allowed = false;
    const auto reply = ask("add a reverb");
    EXPECT_TRUE(reply.isError);
    EXPECT_EQ(reply.text,
              "Agent Synth's AI is off for agents. Turn on \"Let agents use Agent Synth's AI\" in Settings > "
              "Preferences > AI.");
    EXPECT_TRUE(target.requests.isEmpty());
}

TEST_F(McpAskToolsTest, AnAskReturnsTheJobAtOnce) {
    const auto reply = ask("  add a reverb to the lead  ");
    EXPECT_FALSE(reply.isError);
    EXPECT_TRUE(reply.text.startsWith("Sent to Agent Synth's AI as a chat message (job 3); it shows in the AI chat."))
        << reply.text;
    EXPECT_TRUE(reply.text.contains("Call get_ask_result with {\"job\": 3} every 10 seconds until it says Done or "
                                    "Failed."))
        << reply.text;
    EXPECT_EQ(target.requests, juce::StringArray({"add a reverb to the lead"}));
}

TEST_F(McpAskToolsTest, EmptyLongAndNonTextRequestsAreRefusedBeforeTheChat) {
    EXPECT_TRUE(ask("   ").isError);
    EXPECT_TRUE(ask(juce::String::repeatedString("a", 2001)).isError);
    EXPECT_TRUE(ask(5).isError);
    EXPECT_TRUE(tools.callTool("ask_agent_synth", juce::var(new juce::DynamicObject())).isError);
    EXPECT_TRUE(target.requests.isEmpty());
    EXPECT_FALSE(ask(juce::String::repeatedString("a", 2000)).isError);
}

TEST_F(McpAskToolsTest, TheChatsRefusalIsAToolErrorWithItsReason) {
    target.refuseWith = "Sign in to Agent Synth first: open the AI panel and press Sign in.";
    const auto reply = ask("make a song");
    EXPECT_TRUE(reply.isError);
    EXPECT_EQ(reply.text, target.refuseWith);
}

TEST_F(McpAskToolsTest, AResultIsWorkingDoneOrFailedAndOnlyFailedIsAnError) {
    using State = mcp::AgentAskResult::State;
    target.results[1] = {State::working, "building the song, step 2 of 9"};
    target.results[2] = {State::done, "Applied to the project as one undo step."};
    target.results[3] = {State::failed, "Cancelled in the AI chat."};

    auto reply = result(1);
    EXPECT_FALSE(reply.isError);
    EXPECT_EQ(reply.text, "Working: building the song, step 2 of 9");
    reply = result(juce::var(static_cast<juce::int64>(2)));
    EXPECT_FALSE(reply.isError);
    EXPECT_EQ(reply.text, "Done: Applied to the project as one undo step.");
    reply = result(3.0);
    EXPECT_TRUE(reply.isError);
    EXPECT_EQ(reply.text, "Failed: Cancelled in the AI chat.");
}

TEST_F(McpAskToolsTest, AnUnknownOrMalformedJobIsAToolError) {
    EXPECT_TRUE(result(42).isError);
    EXPECT_TRUE(result(0).isError);
    EXPECT_TRUE(result(1.5).isError);
    EXPECT_TRUE(result("x").isError);
    EXPECT_TRUE(tools.callTool("get_ask_result", juce::var(new juce::DynamicObject())).isError);
}

// One exchange the way an MCP client makes it, pumping the message loop (where tools run) while it waits.
juce::var callOverLoopback(int port, const juce::String& token, const juce::String& body) {
    juce::String request = "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n"
                           "Accept: application/json, text/event-stream\r\nAuthorization: Bearer " +
                           token + "\r\nContent-Length: " + juce::String((int)body.getNumBytesAsUTF8()) + "\r\n\r\n" +
                           body;
    juce::StreamingSocket client;
    EXPECT_TRUE(client.connect("127.0.0.1", port, 2000));
    const auto bytesOut = request.toStdString();
    client.write(bytesOut.data(), (int)bytesOut.size());
    std::string bytes;
    const auto until = juce::Time::getMillisecondCounter() + 10000u;
    while (juce::Time::getMillisecondCounter() < until) {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
        if (client.waitUntilReady(true, 0) == 1) {
            char buf[4096];
            const int n = client.read(buf, sizeof(buf), false);
            if (n <= 0)
                break;
            bytes.append(buf, (size_t)n);
        }
    }
    const auto split = bytes.find("\r\n\r\n");
    return split == std::string::npos ? juce::var() : juce::JSON::parse(juce::String(bytes.substr(split + 4)));
}

TEST(McpAskControllerTest, TheSecondSwitchIsReadAtStartAndGatesTheAskOverTheSocket) {
    juce::AudioProcessorGraph graph;
    AppUndoManager undoManager;
    AIIntegrationService ai{graph, &undoManager};
    FakeAskTarget target;
    const juce::File keyFile{juce::File::createTempFile(".agentkey")};
    mcp::McpServerController* controllerPtr = nullptr;
    mcp::McpServerController controller{
        std::make_unique<mcp::McpPatchTools>(ai, &target, [&] { return controllerPtr->isAgentAiAllowed(); }), "9.9.9",
        keyFile};
    controllerPtr = &controller;
    juce::PropertiesFile settings{juce::File::createTempFile(".settings"), juce::PropertiesFile::Options()};
    settings.setValue(mcp::kAgentServerEnabledSettingKey, true);

    controller.startIfEnabled(settings);
    ASSERT_TRUE(controller.isRunning());
    EXPECT_FALSE(controller.isAgentAiAllowed()) << "off unless the person turned it on";
    const auto token = controller.getConnectCommand()
                           .fromFirstOccurrenceOf("Bearer ", false, false)
                           .upToFirstOccurrenceOf("\"", false, false);
    const auto askBody = R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"ask_agent_synth",)"
                         R"("arguments":{"request":"add a reverb"}}})";
    auto reply = callOverLoopback(controller.getPort(), token, askBody);
    EXPECT_TRUE(static_cast<bool>(reply["result"]["isError"])) << juce::JSON::toString(reply);
    EXPECT_TRUE(target.requests.isEmpty());

    juce::String error;
    controller.setRunning(false, error);
    settings.setValue(mcp::kAgentAiEnabledSettingKey, true);
    controller.startIfEnabled(settings);
    EXPECT_TRUE(controller.isAgentAiAllowed());
    reply = callOverLoopback(controller.getPort(), token, askBody);
    EXPECT_FALSE(static_cast<bool>(reply["result"]["isError"])) << juce::JSON::toString(reply);
    EXPECT_TRUE(reply["result"]["content"][0]["text"].toString().contains("(job 3)"));
    EXPECT_EQ(target.requests, juce::StringArray({"add a reverb"}));

    controller.setRunning(false, error);
    settings.getFile().deleteFile();
    keyFile.deleteFile();
}

} // namespace
} // namespace synth
