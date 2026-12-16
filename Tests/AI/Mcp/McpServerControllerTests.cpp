// The agent server for real: off by default (no listener), the token, and HTTP requests over a loopback socket --
// refused without the token or from a web page, answered and applied (undoably) with it.

#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AI/Mcp/McpPatchTools.h"
#include "AI/Mcp/McpServerController.h"
#include "AppUndoManager.h"
#include <gtest/gtest.h>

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
    mcp::McpServerController controller{std::make_unique<mcp::McpPatchTools>(ai), "9.9.9"};

    juce::PropertiesFile settings{juce::File::createTempFile(".settings"), juce::PropertiesFile::Options()};

    void TearDown() override { settings.getFile().deleteFile(); }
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

TEST_F(McpServerControllerTest, EachStartHasAFreshLongToken) {
    juce::String error;
    ASSERT_TRUE(controller.setRunning(true, error));
    const auto first = tokenOf(controller);
    EXPECT_EQ(first.length(), 64);
    EXPECT_TRUE(first.containsOnly("0123456789abcdef"));
    controller.setRunning(false, error);
    controller.setRunning(true, error);
    EXPECT_NE(tokenOf(controller), first);
    EXPECT_NE(mcp::makeAccessToken(), mcp::makeAccessToken());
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
