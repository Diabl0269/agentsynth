#pragma once

#include <juce_core/juce_core.h>
#include <optional>
#include <string>

// McpHttp.h: the HTTP framing and the access gate of the local agent server (docs/ai/mcp-server.md). Pure: bytes in,
// bytes out, no sockets.
namespace synth::mcp {

inline constexpr size_t kMaxHeaderBytes = 16 * 1024;
inline constexpr size_t kMaxBodyBytes = 1024 * 1024;
inline constexpr const char* kMcpPath = "/mcp";

struct HttpRequest {
    juce::String method;
    juce::String path;             // without any query string
    juce::StringPairArray headers; // keys lower-cased
    std::string body;
};

struct HttpResponse {
    int status = 200;
    juce::String contentType; // empty when there is no body
    std::string body;
    juce::StringPairArray extraHeaders;
};

/** What the bytes read so far amount to: `incomplete` (read more), a full `request`, or a `refusal` to send back. */
struct HttpParse {
    enum class State { incomplete, complete, refused };
    State state = State::incomplete;
    HttpRequest request;
    HttpResponse refusal;
};

/** Parses one request from the start of `buffer`. Needs a Content-Length; refuses chunked bodies and oversize input. */
HttpParse parseHttpRequest(const std::string& buffer);

/** The refusal for a request that may not reach the server, or nullopt when it may. `token` must be non-empty.
 *  A right key is still refused (401, "key expired") once `nowMs` reaches `expiresAtMs`; 0 means it never expires. */
std::optional<HttpResponse> gateRequest(const HttpRequest& request, const juce::String& token,
                                        juce::int64 expiresAtMs = 0,
                                        juce::int64 nowMs = juce::Time::currentTimeMillis());

/** True when both strings are equal; the time taken does not depend on where they differ. */
bool constantTimeEquals(const juce::String& a, const juce::String& b);

/** A JSON-bodied response (`body` empty means 202 Accepted with no body). */
HttpResponse jsonResponse(int status, const juce::String& body);

/** The response as bytes on the wire, always with `Connection: close`. */
std::string formatHttpResponse(const HttpResponse& response);

} // namespace synth::mcp
