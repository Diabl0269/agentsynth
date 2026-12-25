// The socket thread against clients that misbehave after their request: one that hangs up before the reply, and one
// that never reads it. Neither may take the app down or hold up switching the server off.

#include "AI/Mcp/McpServer.h"
#include <gtest/gtest.h>
#if JUCE_WINDOWS
#include <winsock2.h>
#else
#include <sys/socket.h>
#endif

namespace synth {
namespace {

const std::string kRequest = "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Bearer secret\r\n"
                             "Content-Length: 2\r\n\r\n{}";

// Far more than the loopback socket buffers hold, so a reply nobody reads cannot be written in one go.
juce::String bigReply() { return juce::String::repeatedString("x", 8 * 1024 * 1024); }

// Sends the request and pumps the message loop (where the handler runs) until the server has its body.
void sendAndAwaitHandler(juce::StreamingSocket& client, int port, const bool& handled) {
    ASSERT_TRUE(client.connect("127.0.0.1", port, 2000));
    client.write(kRequest.data(), static_cast<int>(kRequest.size()));
    const auto until = juce::Time::getMillisecondCounter() + 5000u;
    while (!handled && juce::Time::getMillisecondCounter() < until)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    ASSERT_TRUE(handled);
}

TEST(McpServerTest, ALargeReplyArrivesWhole) {
    bool handled = false;
    mcp::McpServer server("secret", [&handled](const juce::String&) {
        handled = true;
        return bigReply();
    });
    juce::String error;
    ASSERT_TRUE(server.start(0, error)) << error;
    juce::StreamingSocket client;
    sendAndAwaitHandler(client, server.getPort(), handled);
    juce::Thread::sleep(100); // a reader that is briefly behind the writer

    std::string bytes;
    char chunk[65536];
    while (client.waitUntilReady(true, 2000) == 1) {
        const int got = client.read(chunk, sizeof(chunk), false);
        if (got <= 0)
            break;
        bytes.append(chunk, static_cast<size_t>(got));
    }
    const auto split = bytes.find("\r\n\r\n");
    ASSERT_NE(split, std::string::npos);
    EXPECT_EQ(bytes.size() - split - 4, static_cast<size_t>(bigReply().length()));
}

TEST(McpServerTest, AClientThatHangsUpBeforeItsReplyDoesNotEndTheProcess) {
    bool handled = false;
    juce::StreamingSocket gone;
    mcp::McpServer server("secret", [&handled, &gone](const juce::String&) {
        handled = true;
        gone.close();
        return bigReply();
    });
    juce::String error;
    ASSERT_TRUE(server.start(0, error)) << error;
    sendAndAwaitHandler(gone, server.getPort(), handled);
    juce::Thread::sleep(500); // the socket thread writes into the closed connection (SIGPIPE ends the run here)

    handled = false;
    juce::StreamingSocket next;
    sendAndAwaitHandler(next, server.getPort(), handled);
}

// The reset lands at a different point of the write on each round; a write that meets it must not raise SIGPIPE, which
// the app does not ignore.
TEST(McpServerTest, ClientsThatResetMidReplyDoNotEndTheProcess) {
    bool handled = false;
    mcp::McpServer server("secret", [&handled](const juce::String&) {
        handled = true;
        return bigReply();
    });
    juce::String error;
    ASSERT_TRUE(server.start(0, error)) << error;
    for (int round = 0; round < 100; ++round) {
        handled = false;
        juce::StreamingSocket client;
        sendAndAwaitHandler(client, server.getPort(), handled);
        char chunk[65536];
        for (int reads = 0; reads <= round % 5; ++reads)
            if (client.waitUntilReady(true, 1000) == 1)
                client.read(chunk, sizeof(chunk), false);
        const linger reset{1, 0};
        setsockopt(client.getRawSocketHandle(), SOL_SOCKET, SO_LINGER, reinterpret_cast<const char*>(&reset),
                   sizeof(reset));
        client.close();
    }
}

TEST(McpServerTest, AClientThatNeverReadsDoesNotHoldUpSwitchingOff) {
    bool handled = false;
    auto server = std::make_unique<mcp::McpServer>("secret", [&handled](const juce::String&) {
        handled = true;
        return bigReply();
    });
    juce::String error;
    ASSERT_TRUE(server->start(0, error)) << error;
    juce::StreamingSocket stalled;
    sendAndAwaitHandler(stalled, server->getPort(), handled);
    juce::Thread::sleep(200); // let the write fill the buffers

    const auto before = juce::Time::getMillisecondCounter();
    server.reset();
    EXPECT_LT(juce::Time::getMillisecondCounter() - before, 1000u);
}

} // namespace
} // namespace synth
