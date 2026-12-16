// Concern: the agent server's socket thread -- accepting a loopback connection, reading one request within a
// deadline, refusing it at the gate or handing its body to the message thread, and writing the reply.

#include "AI/Mcp/McpServer.h"
#include "AI/Mcp/McpHttp.h"

#if !JUCE_WINDOWS
#include <sys/socket.h>
#endif

namespace synth::mcp {

namespace {

constexpr int kMcpPollMs = 50;               // how often the socket thread re-checks that it should still be running
constexpr int kMcpReadDeadlineMs = 10000;    // a client gets this long to send one whole request
constexpr int kMcpHandlerDeadlineMs = 60000; // and the app this long to answer it
constexpr int kMcpWriteDeadlineMs = 10000;   // and the client this long to take the reply
constexpr int kMcpWriteChunk = 64 * 1024;

// One body in flight to the message thread. Shared with the callback, which may run after the socket thread gave up
// waiting (or after the server is gone), so it owns everything it touches.
struct McpHop {
    McpServer::BodyHandler handler;
    juce::String body;
    juce::String reply;
    juce::WaitableEvent finished;
    std::atomic<bool> cancelled{false};
};

// A client may reset the connection between two writes, and the app does not ignore SIGPIPE: ask for an error instead,
// per socket where the system has that option and per send on Linux.
int sendSome(juce::StreamingSocket& client, const char* data, int bytes) {
#if JUCE_LINUX || JUCE_BSD
    return static_cast<int>(::send(client.getRawSocketHandle(), data, static_cast<size_t>(bytes), MSG_NOSIGNAL));
#else
    return client.write(data, bytes);
#endif
}

void ignoreBrokenPipe(juce::StreamingSocket& client) {
#ifdef SO_NOSIGPIPE
    const int on = 1;
    setsockopt(client.getRawSocketHandle(), SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#else
    juce::ignoreUnused(client);
#endif
}

// Reading left the socket non-blocking, so a write takes only what the send buffer has room for: wait for room and
// carry on until the reply is out. A client that stops reading, or a server being switched off, ends the wait.
void writeAll(juce::StreamingSocket& client, const std::string& bytes, const juce::Thread& thread) {
    const char* data = bytes.data();
    auto remaining = static_cast<int>(bytes.size());
    const auto deadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(kMcpWriteDeadlineMs);
    while (remaining > 0 && !thread.threadShouldExit() && juce::Time::getMillisecondCounter() <= deadline) {
        const int ready = client.waitUntilReady(false, kMcpPollMs);
        if (ready < 0)
            return;
        if (ready == 0)
            continue;
        const int written = sendSome(client, data, juce::jmin(remaining, kMcpWriteChunk));
        if (written <= 0)
            return;
        data += written;
        remaining -= written;
    }
}

} // namespace

McpServer::McpServer(juce::String token, BodyHandler handleBody)
    : juce::Thread("McpServer")
    , token_(std::move(token))
    , handleBody_(std::move(handleBody)) {
    jassert(token_.isNotEmpty());
}

McpServer::~McpServer() {
    signalThreadShouldExit();
    stopThread(3000);
    listener_.reset();
}

// The address is fixed to the loopback interface: nothing off this computer can connect, whatever the firewall says.
bool McpServer::start(int port, juce::String& error) {
    if (token_.isEmpty()) {
        error = "no token";
        return false;
    }
    auto socket = std::make_unique<juce::StreamingSocket>();
    if (!socket->createListener(port, "127.0.0.1")) {
        error = "could not listen on 127.0.0.1:" + juce::String(port);
        return false;
    }
    boundPort_ = socket->getBoundPort();
    listener_ = std::move(socket);
    startThread();
    return true;
}

void McpServer::run() {
    while (!threadShouldExit()) {
        if (listener_->waitUntilReady(true, kMcpPollMs) <= 0)
            continue;
        std::unique_ptr<juce::StreamingSocket> client(listener_->waitForNextConnection());
        if (client != nullptr)
            serveConnection(*client);
    }
}

// One request per connection (every reply says `Connection: close`), read within a deadline so a client that stalls
// cannot hold the server.
void McpServer::serveConnection(juce::StreamingSocket& client) {
    std::string buffer;
    char chunk[4096];
    const auto deadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(kMcpReadDeadlineMs);
    HttpParse parse;
    ignoreBrokenPipe(client);
    while (!threadShouldExit()) {
        if (juce::Time::getMillisecondCounter() > deadline)
            return;
        const int ready = client.waitUntilReady(true, kMcpPollMs);
        if (ready < 0)
            return;
        if (ready == 0)
            continue;
        const int got = client.read(chunk, sizeof(chunk), false);
        if (got <= 0)
            return;
        buffer.append(chunk, static_cast<size_t>(got));
        parse = parseHttpRequest(buffer);
        if (parse.state != HttpParse::State::incomplete)
            break;
    }
    if (threadShouldExit())
        return;
    if (parse.state == HttpParse::State::refused) {
        writeAll(client, formatHttpResponse(parse.refusal), *this);
        return;
    }
    if (const auto refusal = gateRequest(parse.request, token_)) {
        writeAll(client, formatHttpResponse(*refusal), *this);
        return;
    }
    const auto reply = handleOnMessageThread(
        juce::String::fromUTF8(parse.request.body.data(), static_cast<int>(parse.request.body.size())));
    writeAll(client, formatHttpResponse(jsonResponse(200, reply)), *this);
}

juce::String McpServer::handleOnMessageThread(const juce::String& body) {
    auto hop = std::make_shared<McpHop>();
    hop->handler = handleBody_;
    hop->body = body;
    juce::MessageManager::callAsync([hop] {
        if (!hop->cancelled.load())
            hop->reply = hop->handler(hop->body);
        hop->finished.signal();
    });
    const auto deadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(kMcpHandlerDeadlineMs);
    while (!hop->finished.wait(kMcpPollMs)) {
        if (threadShouldExit() || juce::Time::getMillisecondCounter() > deadline) {
            hop->cancelled = true;
            return R"({"jsonrpc":"2.0","id":null,"error":{"code":-32603,"message":"Agent Synth did not answer in time"}})";
        }
    }
    return hop->reply;
}

} // namespace synth::mcp
