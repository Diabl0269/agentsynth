// The agent server's JSON-RPC dispatch: initialize, notifications, tools/list and tools/call, and every error reply.

#include "AI/Mcp/McpProtocol.h"
#include <gtest/gtest.h>

using namespace synth::mcp;

namespace {

struct FakeTools : McpTools {
    juce::String lastName;
    juce::var lastArguments;
    juce::var listTools() override { return juce::Array<juce::var>{juce::var("echo")}; }
    bool hasTool(const juce::String& name) const override { return name == "echo"; }
    McpToolResult callTool(const juce::String& name, const juce::var& arguments) override {
        lastName = name;
        lastArguments = arguments;
        return {arguments.getProperty("fail", false), "said " + arguments.getProperty("text", "").toString()};
    }
};

juce::var ask(FakeTools& tools, const juce::String& body) {
    ServerIdentity identity;
    identity.version = "1.2.3";
    identity.instructions = "build patches";
    return juce::JSON::parse(handleMcpBody(body, tools, identity));
}

int errorCode(const juce::var& reply) { return static_cast<int>(reply["error"]["code"]); }

} // namespace

TEST(McpProtocol, InitializeEchoesAVersionItSpeaksAndNamesTheServer) {
    FakeTools tools;
    const auto reply = ask(tools, R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":
        "2025-06-18","capabilities":{},"clientInfo":{"name":"t","version":"0"}}})");
    EXPECT_EQ(reply["jsonrpc"].toString(), "2.0");
    EXPECT_EQ(static_cast<int>(reply["id"]), 1);
    const auto result = reply["result"];
    EXPECT_EQ(result["protocolVersion"].toString(), "2025-06-18");
    EXPECT_TRUE(result["capabilities"]["tools"].isObject());
    EXPECT_EQ(result["serverInfo"]["name"].toString(), "agent-synth");
    EXPECT_EQ(result["serverInfo"]["version"].toString(), "1.2.3");
    EXPECT_EQ(result["instructions"].toString(), "build patches");
}

TEST(McpProtocol, InitializeWithAnUnknownVersionAnswersTheNewest) {
    FakeTools tools;
    const auto reply =
        ask(tools, R"({"jsonrpc":"2.0","id":"a","method":"initialize","params":{"protocolVersion":"1999"}})");
    EXPECT_EQ(reply["id"].toString(), "a");
    EXPECT_EQ(reply["result"]["protocolVersion"].toString(), supportedProtocolVersions()[0]);
}

TEST(McpProtocol, ANotificationIsOwedNothing) {
    FakeTools tools;
    ServerIdentity identity;
    EXPECT_TRUE(handleMcpBody(R"({"jsonrpc":"2.0","method":"notifications/initialized"})", tools, identity).isEmpty());
    EXPECT_TRUE(handleMcpBody(R"({"jsonrpc":"2.0","method":"tools/call","params":{"name":"echo"}})", tools, identity)
                    .isEmpty());
    EXPECT_TRUE(tools.lastName.isEmpty()); // a tools/call sent as a notification runs nothing
}

TEST(McpProtocol, PingAnswersAnEmptyResult) {
    FakeTools tools;
    EXPECT_TRUE(ask(tools, R"({"jsonrpc":"2.0","id":7,"method":"ping"})")["result"].isObject());
}

TEST(McpProtocol, ToolsListReturnsTheToolsArray) {
    FakeTools tools;
    const auto list = ask(tools, R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})")["result"]["tools"];
    ASSERT_TRUE(list.isArray());
    EXPECT_EQ(list[0].toString(), "echo");
}

TEST(McpProtocol, ToolsCallRunsTheToolAndWrapsItsTextAsContent) {
    FakeTools tools;
    const auto result = ask(tools, R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"echo",
        "arguments":{"text":"hi"}}})")["result"];
    EXPECT_EQ(tools.lastName, "echo");
    EXPECT_FALSE(static_cast<bool>(result["isError"]));
    EXPECT_EQ(result["content"][0]["type"].toString(), "text");
    EXPECT_EQ(result["content"][0]["text"].toString(), "said hi");

    const auto failed = ask(tools, R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"echo",
        "arguments":{"fail":true}}})")["result"];
    EXPECT_TRUE(static_cast<bool>(failed["isError"]));
}

TEST(McpProtocol, ToolsCallWithoutArgumentsPassesAnEmptyObject) {
    FakeTools tools;
    ask(tools, R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"echo"}})");
    EXPECT_TRUE(tools.lastArguments.isObject());
}

TEST(McpProtocol, BadRequestsGetTheirJsonRpcErrors) {
    FakeTools tools;
    EXPECT_EQ(errorCode(ask(tools, "{not json")), -32700);
    EXPECT_EQ(errorCode(ask(tools, R"([{"jsonrpc":"2.0","id":1,"method":"ping"}])")), -32600);
    EXPECT_EQ(errorCode(ask(tools, R"({"jsonrpc":"2.0","id":1})")), -32600);
    EXPECT_EQ(errorCode(ask(tools, R"({"jsonrpc":"2.0","id":{},"method":"ping"})")), -32600);
    EXPECT_EQ(errorCode(ask(tools, R"({"jsonrpc":"2.0","id":1,"method":"resources/list"})")), -32601);
    EXPECT_EQ(errorCode(ask(tools, R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"rm"}})")),
              -32602);
    EXPECT_EQ(errorCode(ask(tools, R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{}})")), -32602);
    EXPECT_EQ(errorCode(ask(tools, R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"echo",
        "arguments":[1]}})")),
              -32602);
    EXPECT_TRUE(tools.lastName.isEmpty());
}

TEST(McpProtocol, ADeeplyNestedBodyIsRefusedBeforeItIsParsed) {
    FakeTools tools;
    const auto bombs = {juce::String::repeatedString("[", 500000),
                        juce::String(R"({"a":)") + juce::String::repeatedString("{\"a\":", 100000)};
    for (const auto& bomb : bombs)
        EXPECT_EQ(errorCode(ask(tools, bomb)), -32600);
    EXPECT_FALSE(isNestedTooDeeply(R"({"text":"[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[["})"));
    EXPECT_FALSE(isNestedTooDeeply(R"({'text':'\'{{{{'})"));
}
