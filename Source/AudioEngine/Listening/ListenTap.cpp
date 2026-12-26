// ListenTap.cpp -- the ring behind one listened-to point of the signal path, and the point itself (ListenPoint, a
// member of every module's output stage). docs/architecture/channel-listening.md.
//
// The render thread never allocates. When it meets a sample rate the ring was not made for, it only notes the rate and
// drops the block; the next read() makes a ring for that rate and publishes it. A ring is never freed before its tap,
// so a block still writing into the previous one is safe, and going back to an earlier rate reuses its ring.
#include "ListenTap.h"

#include "Modules/ModuleOutputStage.h"

#include <algorithm>

namespace synth {

namespace {
constexpr int kBaseWindow = 8192;
constexpr double kWidestBinHz = 10.0;
constexpr int kChunk = 1024; // published at a time, so a reader knows how far ahead the writer can be
} // namespace

// Twice the window long: the newest window stays intact while up to a window less one chunk is written behind it.
struct ListenTap::Ring {
    explicit Ring(double rate)
        : sampleRate(rate)
        , window(windowSizeFor(rate))
        , size(window * 2)
        , left((size_t)size)
        , right((size_t)size) {}

    const double sampleRate;
    const int window;
    const int size;
    std::vector<std::atomic<float>> left, right;
    std::atomic<std::uint64_t> written{0};
};

ListenTap::ListenTap() = default;
ListenTap::~ListenTap() = default;

int ListenTap::windowSizeFor(double sampleRate) noexcept {
    int size = kBaseWindow;
    while (sampleRate / size >= kWidestBinHz && size < (1 << 18))
        size *= 2;
    return size;
}

void ListenTap::push(const float* left, const float* right, int numSamples, double sampleRate) noexcept AS_NONBLOCKING {
    if (listeners_.load(std::memory_order_relaxed) <= 0 || !(sampleRate > 0.0))
        return;
    auto* ring = ring_.load(std::memory_order_acquire);
    if (ring == nullptr || ring->sampleRate != sampleRate) {
        wantedRate_.store(sampleRate, std::memory_order_release);
        return;
    }
    std::uint64_t written = ring->written.load(std::memory_order_relaxed);
    const auto mask = (std::uint64_t)(ring->size - 1);
    for (int done = 0; done < numSamples;) {
        const int count = numSamples - done < kChunk ? numSamples - done : kChunk;
        for (int i = 0; i < count; ++i) {
            const auto at = (size_t)((written + (std::uint64_t)i) & mask);
            ring->left[at].store(left[done + i], std::memory_order_relaxed);
            ring->right[at].store(right[done + i], std::memory_order_relaxed);
        }
        written += (std::uint64_t)count;
        done += count;
        ring->written.store(written, std::memory_order_release);
    }
}

// What the ring held before the first listener came is from an earlier listen, so the window starts empty.
void ListenTap::addListener() {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (listeners_.load(std::memory_order_relaxed) == 0)
        if (const auto* ring = ring_.load(std::memory_order_relaxed))
            validFrom_ = ring->written.load(std::memory_order_acquire);
    listeners_.fetch_add(1, std::memory_order_release);
}

void ListenTap::removeListener() noexcept { listeners_.fetch_sub(1, std::memory_order_release); }

// Called with mutex_ held.
ListenTap::Ring* ListenTap::ringForWantedRate() {
    auto* current = ring_.load(std::memory_order_relaxed);
    const double wanted = wantedRate_.load(std::memory_order_acquire);
    if (!(wanted > 0.0) || (current != nullptr && current->sampleRate == wanted))
        return current;
    auto found = std::find_if(rings_.begin(), rings_.end(), [&](const auto& r) { return r->sampleRate == wanted; });
    if (found == rings_.end())
        found = rings_.insert(rings_.end(), std::make_unique<Ring>(wanted));
    validFrom_ = (*found)->written.load(std::memory_order_acquire);
    ring_.store(found->get(), std::memory_order_release);
    return found->get();
}

ListenTap::Read ListenTap::read(Cursor& cursor, std::vector<float>& left, std::vector<float>& right,
                                double& sampleRate) {
    const std::lock_guard<std::mutex> lock(mutex_);
    auto* ring = ringForWantedRate();
    if (ring == nullptr)
        return Read::Waiting;
    const auto end = ring->written.load(std::memory_order_acquire);
    const auto window = (std::uint64_t)ring->window;
    if (end < validFrom_ + window)
        return Read::Waiting;
    if (cursor.ring == ring && cursor.position == end)
        return Read::Unchanged;

    left.resize((size_t)ring->window);
    right.resize((size_t)ring->window);
    const auto mask = (std::uint64_t)(ring->size - 1);
    for (std::uint64_t i = 0; i < window; ++i) {
        const auto at = (size_t)((end - window + i) & mask);
        left[(size_t)i] = ring->left[at].load(std::memory_order_relaxed);
        right[(size_t)i] = ring->right[at].load(std::memory_order_relaxed);
    }
    // An offline render can lap the copy; the next read gets a whole one.
    if (ring->written.load(std::memory_order_acquire) - end > window - (std::uint64_t)kChunk)
        return Read::Unchanged;
    cursor = {end, ring};
    sampleRate = ring->sampleRate;
    return Read::Fresh;
}

void ListenTap::restartWindow() {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (const auto* ring = ring_.load(std::memory_order_relaxed))
        validFrom_ = ring->written.load(std::memory_order_acquire);
}

ListenHandle::ListenHandle(std::shared_ptr<ListenTap> tap)
    : tap_(std::move(tap)) {
    if (tap_ != nullptr)
        tap_->addListener();
}

ListenHandle::~ListenHandle() {
    if (tap_ != nullptr)
        tap_->removeListener();
}

ListenPoint::~ListenPoint() {
    if (owner_ != nullptr)
        owner_->close();
}

std::shared_ptr<ListenTap> ListenPoint::tap() {
    if (owner_ == nullptr) {
        owner_ = std::make_shared<ListenTap>();
        live_.store(owner_.get(), std::memory_order_release);
    }
    return owner_;
}

void ListenPoint::capture(const juce::AudioBuffer<float>& buffer, int rightChannel, double sampleRate) const noexcept {
    auto* tap = live_.load(std::memory_order_acquire);
    if (tap == nullptr || buffer.getNumChannels() <= 0)
        return;
    const float* left = buffer.getReadPointer(0);
    const bool stereo = rightChannel > 0 && rightChannel < buffer.getNumChannels();
    tap->push(left, stereo ? buffer.getReadPointer(rightChannel) : left, buffer.getNumSamples(), sampleRate);
}

} // namespace synth
