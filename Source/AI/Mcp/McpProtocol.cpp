// Concern: the agent server's JSON-RPC dispatch -- initialize, ping, tools/list, tools/call, and the error replies
// for everything else. The tools themselves live behind McpTools.

#include "AI/Mcp/McpProtocol.h"

namespace synth::mcp {

namespace {

constexpr int kMaxJsonDepth = 64;
constexpr int kParseError = -32700;
constexpr int kInvalidRequest = -32600;
constexpr int kMethodNotFound = -32601;
constexpr int kInvalidParams = -32602;

juce::var newObject() { return juce::var(new juce::DynamicObject()); }

juce::String encode(const juce::var& message) { return juce::JSON::toString(message, /*allOnOneLine=*/true); }

juce::String resultReply(const juce::var& id, const juce::var& result) {
    auto reply = newObject();
    reply.getDynamicObject()->setProperty("jsonrpc", "2.0");
    reply.getDynamicObject()->setProperty("id", id);
    reply.getDynamicObject()->setProperty("result", result);
    return encode(reply);
}

juce::String errorReply(const juce::var& id, int code, const juce::String& message) {
    auto error = newObject();
    error.getDynamicObject()->setProperty("code", code);
    error.getDynamicObject()->setProperty("message", message);
    auto reply = newObject();
    reply.getDynamicObject()->setProperty("jsonrpc", "2.0");
    reply.getDynamicObject()->setProperty("id", id);
    reply.getDynamicObject()->setProperty("error", error);
    return encode(reply);
}

// The client's version when this server speaks it, else the newest this server knows (the client then decides).
juce::var initializeResult(const juce::var& params, const ServerIdentity& identity) {
    const auto asked = params.getProperty("protocolVersion", {}).toString();
    const auto versions = supportedProtocolVersions();
    auto result = newObject();
    auto* object = result.getDynamicObject();
    object->setProperty("protocolVersion", versions.contains(asked) ? asked : versions[0]);
    auto tools = newObject();
    tools.getDynamicObject()->setProperty("listChanged", false);
    auto capabilities = newObject();
    capabilities.getDynamicObject()->setProperty("tools", tools);
    object->setProperty("capabilities", capabilities);
    auto info = newObject();
    info.getDynamicObject()->setProperty("name", identity.name);
    info.getDynamicObject()->setProperty("title", identity.title);
    info.getDynamicObject()->setProperty("version", identity.version);
    object->setProperty("serverInfo", info);
    if (identity.instructions.isNotEmpty())
        object->setProperty("instructions", identity.instructions);
    return result;
}

juce::String callTool(const juce::var& id, const juce::var& params, McpTools& tools) {
    const auto name = params.getProperty("name", {});
    if (!name.isString())
        return errorReply(id, kInvalidParams, "tools/call needs a string \"name\"");
    if (!tools.hasTool(name.toString()))
        return errorReply(id, kInvalidParams, "unknown tool \"" + name.toString() + "\"");
    auto arguments = params.getProperty("arguments", {});
    if (arguments.isVoid())
        arguments = newObject();
    if (arguments.getDynamicObject() == nullptr)
        return errorReply(id, kInvalidParams, "tools/call \"arguments\" must be an object");

    const auto outcome = tools.callTool(name.toString(), arguments);
    auto text = newObject();
    text.getDynamicObject()->setProperty("type", "text");
    text.getDynamicObject()->setProperty("text", outcome.text);
    juce::Array<juce::var> content{text};
    auto result = newObject();
    result.getDynamicObject()->setProperty("content", content);
    result.getDynamicObject()->setProperty("isError", outcome.isError);
    return resultReply(id, result);
}

} // namespace

juce::StringArray supportedProtocolVersions() { return {"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"}; }

// Counts brackets outside strings; either quote character opens one, as in juce::JSON.
bool isNestedTooDeeply(const juce::String& json) {
    int depth = 0;
    juce::juce_wchar quote = 0;
    for (auto p = json.getCharPointer(); !p.isEmpty();) {
        const auto c = p.getAndAdvance();
        if (quote != 0) {
            if (c == '\\' && !p.isEmpty())
                ++p;
            else if (c == quote)
                quote = 0;
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '{' || c == '[') {
            if (++depth > kMaxJsonDepth)
                return true;
        } else if (c == '}' || c == ']') {
            --depth;
        }
    }
    return false;
}

// A message with no "id" is a notification (or a client's reply to a request this server never sends): nothing is
// owed, so the HTTP layer answers 202. Batches (a JSON array) are refused: the current protocol dropped them.
juce::String handleMcpBody(const juce::String& body, McpTools& tools, const ServerIdentity& identity) {
    if (isNestedTooDeeply(body))
        return errorReply({}, kInvalidRequest, "the body is nested too deeply");
    juce::var message;
    if (!juce::JSON::parse(body, message).wasOk())
        return errorReply({}, kParseError, "the body is not valid JSON");
    auto* object = message.getDynamicObject();
    if (object == nullptr)
        return errorReply({}, kInvalidRequest, "send one JSON-RPC object per request (no batches)");
    const auto method = object->getProperty("method");
    if (!object->hasProperty("id"))
        return {};
    const auto id = object->getProperty("id");
    if (!id.isString() && !id.isInt() && !id.isInt64() && !id.isDouble())
        return errorReply({}, kInvalidRequest, "\"id\" must be a string or a number");
    if (!method.isString())
        return errorReply(id, kInvalidRequest, "a request needs a string \"method\"");
    const auto params = object->getProperty("params");

    const auto name = method.toString();
    if (name == "initialize")
        return resultReply(id, initializeResult(params, identity));
    if (name == "ping")
        return resultReply(id, newObject());
    if (name == "tools/list") {
        auto result = newObject();
        result.getDynamicObject()->setProperty("tools", tools.listTools());
        return resultReply(id, result);
    }
    if (name == "tools/call")
        return callTool(id, params, tools);
    return errorReply(id, kMethodNotFound, "method \"" + name + "\" is not supported");
}

} // namespace synth::mcp
