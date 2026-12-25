#pragma once

#include <juce_core/juce_core.h>
#if !JUCE_WINDOWS
#include <sys/socket.h>
#endif

// SocketWrite.h: replying on a loopback server's accepted socket (the agent server and the test-mode server).
namespace synth::net {

/** A client may reset the connection between two writes, and the app does not ignore SIGPIPE: ask for an error
 *  instead, per socket where the system has that option (`ignoreBrokenPipe`, once per accepted client) and per send
 *  on Linux (`sendSome`). */
inline void ignoreBrokenPipe(juce::StreamingSocket& client) {
#ifdef SO_NOSIGPIPE
    const int on = 1;
    setsockopt(client.getRawSocketHandle(), SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#else
    juce::ignoreUnused(client);
#endif
}

inline int sendSome(juce::StreamingSocket& client, const char* data, int bytes) {
#if JUCE_LINUX || JUCE_BSD
    return static_cast<int>(::send(client.getRawSocketHandle(), data, static_cast<size_t>(bytes), MSG_NOSIGNAL));
#else
    return client.write(data, bytes);
#endif
}

/** Reading leaves the socket non-blocking, so a write takes only what the send buffer has room for: waits for room and
 *  carries on until all of it is out. False when the client went away or stopped reading for `deadlineMs`, or
 *  `thread` was asked to exit. */
inline bool writeAll(juce::StreamingSocket& client, const char* data, size_t size, const juce::Thread& thread,
                     int deadlineMs = 10000) {
    constexpr int kChunk = 64 * 1024;
    constexpr int kPollMs = 50;
    const auto deadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(deadlineMs);
    while (size > 0) {
        if (thread.threadShouldExit() || juce::Time::getMillisecondCounter() > deadline)
            return false;
        const int ready = client.waitUntilReady(false, kPollMs);
        if (ready < 0)
            return false;
        if (ready == 0)
            continue;
        const int written = sendSome(client, data, static_cast<int>(juce::jmin(size, static_cast<size_t>(kChunk))));
        if (written <= 0)
            return false;
        data += written;
        size -= static_cast<size_t>(written);
    }
    return true;
}

} // namespace synth::net
