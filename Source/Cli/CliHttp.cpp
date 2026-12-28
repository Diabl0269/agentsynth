// Concern: the socket side of the command line tool -- write one request, read one reply. Hand-written rather than
// juce::URL, so no system proxy ever sees the key and Linux needs no libcurl.

#include "Cli/CliHttp.h"
#include "AI/Mcp/McpHttp.h"
#include "Net/SocketWrite.h"
#include <string>

namespace synth::cli {

namespace {

constexpr int kConnectMs = 3000;
constexpr int kPollMs = 50;
constexpr size_t kMaxReplyBytes = 8 * 1024 * 1024;

bool sendAll(juce::StreamingSocket& socket, const std::string& bytes) {
    size_t sent = 0;
    while (sent < bytes.size()) {
        const int written = synth::net::sendSome(socket, bytes.data() + sent, static_cast<int>(bytes.size() - sent));
        if (written <= 0)
            return false;
        sent += static_cast<size_t>(written);
    }
    return true;
}

// True once `bytes` holds the headers and as much body as Content-Length says.
bool takeReply(const std::string& bytes, HttpReply& reply) {
    const auto headerEnd = bytes.find("\r\n\r\n");
    if (headerEnd == std::string::npos)
        return false;
    const auto head = juce::String::fromUTF8(bytes.data(), static_cast<int>(headerEnd));
    const auto lines = juce::StringArray::fromLines(head);
    const auto status = juce::StringArray::fromTokens(lines[0], " ", {});
    size_t length = 0;
    for (const auto& line : lines)
        if (line.startsWithIgnoreCase("content-length:"))
            length = static_cast<size_t>(line.fromFirstOccurrenceOf(":", false, false).trim().getLargeIntValue());
    if (bytes.size() < headerEnd + 4 + length)
        return false;
    reply.status = status[1].getIntValue();
    reply.body = juce::String::fromUTF8(bytes.data() + headerEnd + 4, static_cast<int>(length));
    reply.outcome =
        lines[0].startsWith("HTTP/1.") && reply.status > 0 ? HttpReply::Outcome::replied : HttpReply::Outcome::badReply;
    return true;
}

HttpReply readReply(juce::StreamingSocket& socket, int timeoutMs) {
    HttpReply reply;
    reply.outcome = HttpReply::Outcome::noReply;
    std::string bytes;
    char chunk[8192];
    const auto started = juce::Time::getMillisecondCounter();
    while (juce::Time::getMillisecondCounter() - started < static_cast<juce::uint32>(timeoutMs)) {
        const int ready = socket.waitUntilReady(true, kPollMs);
        if (ready == 0)
            continue;
        const int got = ready > 0 ? socket.read(chunk, sizeof(chunk), false) : -1;
        if (got <= 0)
            break;
        bytes.append(chunk, static_cast<size_t>(got));
        if (bytes.size() > kMaxReplyBytes) {
            reply.outcome = HttpReply::Outcome::badReply;
            break;
        }
        if (takeReply(bytes, reply))
            break;
    }
    return reply;
}

} // namespace

HttpReply postToAgentServer(int port, const juce::String& token, const juce::String& body, int timeoutMs) {
    juce::StreamingSocket socket;
    if (port <= 0 || !socket.connect("127.0.0.1", port, kConnectMs))
        return {};
    synth::net::ignoreBrokenPipe(socket);
    const auto payload = body.toStdString();
    std::string request = "POST " + std::string(synth::mcp::kMcpPath) + " HTTP/1.1\r\n";
    request += "Host: 127.0.0.1:" + std::to_string(port) + "\r\n";
    request += "Authorization: Bearer " + token.toStdString() + "\r\n";
    request += "Content-Type: application/json\r\nAccept: application/json\r\n";
    request += "Content-Length: " + std::to_string(payload.size()) + "\r\nConnection: close\r\n\r\n";
    request += payload;
    // A server that refuses early may close before taking the whole body; its reply is still read.
    sendAll(socket, request);
    return readReply(socket, timeoutMs);
}

} // namespace synth::cli
