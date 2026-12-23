#pragma once

#include <atomic>
#include <functional>
#include <juce_events/juce_events.h>
#include <memory>

// McpServer.h: the local socket of the agent server (docs/ai/mcp-server.md#transport).
namespace synth::mcp {

/** Listens on 127.0.0.1 only and answers one HTTP request per connection. The socket thread does I/O and the access
 *  gate; `handleBody` runs on the message thread. Destroying the server never needs the message thread. */
class McpServer : private juce::Thread {
public:
    /** Message thread: one JSON-RPC body in, the reply body out (empty when nothing is owed). */
    using BodyHandler = std::function<juce::String(const juce::String& body)>;

    /** `token` must be non-empty: every request has to carry it as `Authorization: Bearer <token>`. */
    McpServer(juce::String token, BodyHandler handleBody);
    ~McpServer() override;

    /** Binds 127.0.0.1:`port` (0 picks a free one) and starts answering. False (with `error`) if it could not bind. */
    bool start(int port, juce::String& error);

    /** The port actually bound, or 0 before start(). */
    int getPort() const noexcept { return boundPort_; }

    /** When the key stops working (ms since 1970; 0 = never). Any thread; checked on every request. */
    void setExpiresAtMs(juce::int64 expiresAtMs) noexcept { expiresAtMs_.store(expiresAtMs); }

private:
    void run() override;
    void serveConnection(juce::StreamingSocket& client);
    juce::String handleOnMessageThread(const juce::String& body);

    juce::String token_;
    BodyHandler handleBody_;
    std::unique_ptr<juce::StreamingSocket> listener_;
    int boundPort_ = 0;
    std::atomic<juce::int64> expiresAtMs_{0};
};

} // namespace synth::mcp
