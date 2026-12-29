// Concern: what each command asks the server and how each way of failing is said. Every command is one of the server's
// own tools, so the arguments are only put into JSON here; the server validates them.

#include "Cli/CliRun.h"
#include "AI/Mcp/McpAccessKey.h"
#include "AI/Mcp/McpHttp.h"
#include "AI/Mcp/McpProtocol.h"
#include "AI/Mcp/McpServerController.h"
#include "Cli/CliFormat.h"
#include "Cli/CliHttp.h"
#include "UserSettings.h"

#ifndef SYNTH_CLI_VERSION
#define SYNTH_CLI_VERSION "dev"
#endif

namespace synth::cli {

namespace {

constexpr const char* kSwitchPlace = "Settings > Preferences > AI";

struct Request {
    juce::String method;
    juce::var params;
};

CliResult failure(int code, const juce::String& message) {
    CliResult result;
    result.exitCode = code;
    result.err = "agent-synth: " + message.replaceCharacters("\r\n", "  ").trim();
    return result;
}

juce::var object() { return juce::var(new juce::DynamicObject()); }

Request toolCall(const juce::String& name, const juce::var& arguments) {
    auto params = object();
    params.getDynamicObject()->setProperty("name", name);
    params.getDynamicObject()->setProperty("arguments", arguments);
    return {"tools/call", params};
}

// The text of `source` ("-" is standard input) as a JSON object, or a failure in `error`.
juce::var readObject(const juce::String& source, const CliEnvironment& env, CliResult& error) {
    juce::String text;
    if (source == "-") {
        text = env.readStdin != nullptr ? env.readStdin() : juce::String();
    } else {
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(source);
        if (!file.existsAsFile()) {
            error = failure(kExitBadInput, "no such file: " + source);
            return {};
        }
        text = file.loadFileAsString();
    }
    juce::var value;
    if (synth::mcp::isNestedTooDeeply(text) || juce::JSON::parse(text, value).failed() ||
        value.getDynamicObject() == nullptr)
        error =
            failure(kExitBadInput, (source == "-" ? juce::String("standard input") : source) + " is not a JSON object");
    return value;
}

Request requestFor(const CliArgs& args, const CliEnvironment& env, CliResult& error) {
    auto arguments = object();
    auto* a = arguments.getDynamicObject();
    switch (args.verb) {
    case Verb::patch: {
        juce::Array<juce::var> ids;
        for (const auto& value : args.values) {
            if (value.isEmpty() || !value.containsOnly("0123456789")) {
                error = failure(kExitBadInput, "a module id is a number, not " + value);
                return {};
            }
            ids.add(value.getIntValue());
        }
        if (!ids.isEmpty())
            a->setProperty("ids", ids);
        return toolCall("get_patch", arguments);
    }
    case Verb::modules: {
        juce::Array<juce::var> types;
        for (const auto& value : args.values)
            types.add(value);
        if (!types.isEmpty())
            a->setProperty("types", types);
        return toolCall("get_module_catalog", arguments);
    }
    case Verb::schema:
        return toolCall("get_patch_schema", arguments);
    case Verb::apply:
        a->setProperty("patch", readObject(args.values[0], env, error));
        a->setProperty("mode", args.replace ? "replace" : "merge");
        return toolCall("apply_patch", arguments);
    case Verb::call: {
        auto given = arguments;
        if (args.values.size() > 1) {
            if (args.values[1] == "-") {
                given = readObject("-", env, error);
            } else if (synth::mcp::isNestedTooDeeply(args.values[1]) ||
                       juce::JSON::parse(args.values[1], given).failed() || given.getDynamicObject() == nullptr) {
                error = failure(kExitBadInput, "the arguments of call must be a JSON object");
                return {};
            }
        }
        return toolCall(args.values[0], given);
    }
    case Verb::tools:
    case Verb::help:
    case Verb::version:
        break;
    }
    return {"tools/list", object()};
}

// Reads only: PropertiesFile writes nothing unless a value is set.
bool switchedOff(const juce::File& settingsFile) {
    if (!settingsFile.existsAsFile())
        return false;
    const juce::PropertiesFile settings(settingsFile, synth::userSettingsOptions());
    return !settings.getBoolValue(synth::mcp::kAgentServerEnabledSettingKey, false);
}

CliResult refusedKey(const juce::String& body) {
    if (body.contains("key expired"))
        return failure(kExitKey, "the key expired: press New key in " + juce::String(kSwitchPlace) +
                                     ", then run the command again");
    return failure(kExitKey, "the app did not accept the saved key. Is another copy of Agent Synth running?");
}

// The server's reply to a JSON-RPC request, as what to print.
CliResult readResult(const CliArgs& args, const juce::String& body) {
    const auto reply = synth::mcp::isNestedTooDeeply(body) ? juce::var() : juce::JSON::parse(body);
    if (reply.hasProperty("error"))
        return failure(kExitRefused, reply["error"]["message"].toString());
    const auto result = reply["result"];
    CliResult out;
    if (args.verb == Verb::tools) {
        const auto tools = result["tools"];
        if (!tools.isArray())
            return failure(kExitOther, "the app's reply could not be read");
        out.out = args.json ? juce::JSON::toString(tools) : formatTools(tools);
        return out;
    }
    const auto* content = result["content"].getArray();
    if (content == nullptr)
        return failure(kExitOther, "the app's reply could not be read");
    juce::String text;
    for (const auto& part : *content)
        text << part["text"].toString();
    if (static_cast<bool>(result["isError"]))
        return failure(kExitRefused, text);
    if (args.json)
        out.out = asJson(text);
    else if (args.verb == Verb::patch)
        out.out = formatPatch(text);
    else if (args.verb == Verb::modules && !args.values.isEmpty())
        out.out = formatModules(text);
    else if (args.verb == Verb::schema)
        out.out = juce::JSON::toString(juce::JSON::parse(text));
    else
        out.out = text;
    return out;
}

CliResult send(const CliArgs& args, const Request& request, const CliEnvironment& env) {
    const auto turnOn = "turn on \"MCP server\" in " + juce::String(kSwitchPlace);
    if (!env.keyFile.existsAsFile())
        return failure(kExitUnreachable, "the agent server has never been on: open Agent Synth and " + turnOn);
    const auto key = synth::mcp::loadAgentKey(env.keyFile);
    if (!key || key->port <= 0)
        return failure(kExitOther, "could not read " + env.keyFile.getFullPathName());
    // Nothing is sent while the switch is off: whatever might hold that port then is not the app.
    if (switchedOff(env.settingsFile))
        return failure(kExitUnreachable, "the agent server is switched off: " + turnOn);

    auto message = object();
    message.getDynamicObject()->setProperty("jsonrpc", "2.0");
    message.getDynamicObject()->setProperty("id", 1);
    message.getDynamicObject()->setProperty("method", request.method);
    message.getDynamicObject()->setProperty("params", request.params);
    const auto body = juce::JSON::toString(message, true);
    if (body.getNumBytesAsUTF8() > synth::mcp::kMaxBodyBytes)
        return failure(kExitBadInput, "that is more than the 1 MB the app takes in one request");

    const auto reply = postToAgentServer(key->port, key->token, body, env.timeoutMs);
    switch (reply.outcome) {
    case HttpReply::Outcome::noConnection:
        return failure(kExitUnreachable,
                       "Agent Synth is not running (nothing answers on 127.0.0.1:" + juce::String(key->port) + ")");
    case HttpReply::Outcome::noReply:
        return failure(kExitOther,
                       args.verb == Verb::apply || args.verb == Verb::call
                           ? "no reply from the app, so this may or may not have been done: check before trying again"
                           : "no reply from the app");
    case HttpReply::Outcome::badReply:
        return failure(kExitOther, "the app's reply could not be read");
    case HttpReply::Outcome::replied:
        break;
    }
    if (reply.status == 401)
        return refusedKey(reply.body);
    if (reply.status != 200)
        return failure(kExitOther, "the app answered HTTP " + juce::String(reply.status) + " " + reply.body);
    return readResult(args, reply.body);
}

} // namespace

CliResult runCli(const CliArgs& args, const CliEnvironment& env) {
    if (args.error.isNotEmpty())
        return failure(kExitBadInput, args.error + " (see agent-synth --help)");
    CliResult result;
    if (args.verb == Verb::help) {
        result.out = cliHelpText();
        return result;
    }
    if (args.verb == Verb::version) {
        result.out = "agent-synth " SYNTH_CLI_VERSION;
        return result;
    }
    CliResult inputError;
    const auto request = requestFor(args, env, inputError);
    if (inputError.exitCode != kExitDone)
        return inputError;
    return send(args, request, env);
}

} // namespace synth::cli
