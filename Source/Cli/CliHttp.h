#pragma once

#include <juce_core/juce_core.h>

// CliHttp.h: one POST to the app's agent server on 127.0.0.1 (docs/ai/mcp-server.md#transport).
namespace synth::cli {

struct HttpReply {
    enum class Outcome { replied, noConnection, noReply, badReply };
    Outcome outcome = Outcome::noConnection;
    int status = 0;
    juce::String body;
};

/** Connects to the loopback address only, never through a proxy. `noReply`: the request went out and nothing whole came
 *  back in `timeoutMs`, so it may or may not have been carried out. */
HttpReply postToAgentServer(int port, const juce::String& token, const juce::String& body, int timeoutMs);

} // namespace synth::cli
