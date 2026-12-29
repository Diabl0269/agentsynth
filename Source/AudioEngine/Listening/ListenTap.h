#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace synth {

/** The last stretch of one point of the signal path, both legs, copied out of the render only while someone listens
 *  (docs/architecture/channel-listening.md). Shared by the module that feeds it and by whoever reads it, so a reader
 *  keeps a valid (merely silent) tap when the module is deleted. */
class ListenTap {
public:
    enum class Read {
        Waiting,   // no full window since listening began (or since the rate changed)
        Unchanged, // nothing new since the last read
        Fresh      // `left`, `right` and `sampleRate` hold the newest window
    };
    /** Where one reader has got to. */
    struct Cursor {
        std::uint64_t position = 0;
        const void* ring = nullptr;
    };

    ListenTap();
    ~ListenTap();
    ListenTap(const ListenTap&) = delete;
    ListenTap& operator=(const ListenTap&) = delete;

    /** Samples analysed at once: 8192, doubled until one bin is narrower than 10 Hz. */
    static int windowSizeFor(double sampleRate) noexcept;

    /** Render thread, one writer at a time. Two loads and out while nobody listens. */
    void push(const float* left, const float* right, int numSamples, double sampleRate) noexcept AS_NONBLOCKING;

    /** Any thread but the render: use ListenHandle, which pairs the two. */
    void addListener();
    void removeListener() noexcept;
    int listenerCount() const noexcept { return listeners_.load(std::memory_order_acquire); }

    /** Any thread but the render. Allocates the ring for a rate it sees for the first time. */
    Read read(Cursor& cursor, std::vector<float>& left, std::vector<float>& right, double& sampleRate);
    /** Any thread but the render: the next window must be all new samples (the sound had stopped). */
    void restartWindow();

    /** The module behind it is gone: look the channel up again (an undo makes a new module with a new tap). */
    bool isClosed() const noexcept { return closed_.load(std::memory_order_acquire); }
    void close() noexcept { closed_.store(true, std::memory_order_release); }

private:
    struct Ring;
    Ring* ringForWantedRate();

    std::atomic<int> listeners_{0};
    std::atomic<bool> closed_{false};
    std::atomic<double> wantedRate_{0.0};
    std::atomic<Ring*> ring_{nullptr};
    std::mutex mutex_; // readers and listeners only; guards the two below
    std::vector<std::unique_ptr<Ring>> rings_;
    std::uint64_t validFrom_ = 0;
};

/** Listens to one tap for as long as it lives. */
class ListenHandle {
public:
    explicit ListenHandle(std::shared_ptr<ListenTap> tap);
    ~ListenHandle();
    ListenHandle(ListenHandle&& other) noexcept = default;
    ListenHandle& operator=(ListenHandle&&) = delete;
    ListenHandle(const ListenHandle&) = delete;
    ListenHandle& operator=(const ListenHandle&) = delete;

private:
    std::shared_ptr<ListenTap> tap_;
};

} // namespace synth
