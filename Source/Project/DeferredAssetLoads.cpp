// DeferredAssetLoads.cpp -- the worker, the hop back to the message thread and the progress counts.

#include "DeferredAssetLoads.h"

namespace synth {

namespace {
DeferredAssetLoads* activeLoads = nullptr; // message thread only
} // namespace

DeferredAssetLoads::DeferredAssetLoads(int poolShutdownWaitMs)
    : poolShutdownWaitMs_(poolShutdownWaitMs) {
    shared_->owner = this;
}

// A decode already running cannot be interrupted (a reader is mid-file), so the pool is given a while to finish it;
// its result is dropped with the rest. Queued decodes that never started are removed. A decode still running when
// the wait ends holds the shared state, finds `alive` false and returns without touching this object.
DeferredAssetLoads::~DeferredAssetLoads() {
    {
        const std::lock_guard<std::mutex> lock(shared_->mutex);
        shared_->alive = false;
        shared_->held.clear();
    }
    cancelPendingUpdate();
    if (pool_ != nullptr)
        pool_->removeAllJobs(true, poolShutdownWaitMs_);
}

DeferredAssetLoads* DeferredAssetLoads::active() noexcept { return activeLoads; }

DeferredAssetLoads::Scope::Scope(DeferredAssetLoads* loads) noexcept
    : previous_(activeLoads) {
    activeLoads = loads;
}

DeferredAssetLoads::Scope::~Scope() { activeLoads = previous_; }

// The worker posts (generation, index, install) and pokes the message thread; nothing on the worker reads items_.
// A result whose generation is old belongs to a load reset() abandoned, so it is dropped unrun.
void DeferredAssetLoads::enqueue(Kind kind, const void* owner, Decode decode) {
    if (pool_ == nullptr)
        pool_ = std::make_unique<juce::ThreadPool>(
            juce::ThreadPoolOptions{}.withThreadName("Asset decode").withNumberOfThreads(1));
    items_.push_back({kind, owner, false});
    const size_t index = items_.size() - 1;
    const int generation = generation_;
    auto job = [shared = shared_, index, generation, decode = std::move(decode)] {
        auto install = decode();
        const std::lock_guard<std::mutex> lock(shared->mutex);
        if (!shared->alive)
            return;
        shared->finished.push_back({generation, index, std::move(install)});
        shared->owner->triggerAsyncUpdate(); // under the lock: the destructor cannot finish while this runs
    };
    {
        const std::lock_guard<std::mutex> lock(shared_->mutex);
        if (shared_->holding) {
            shared_->held.push_back(std::move(job));
            return;
        }
    }
    pool_->addJob(std::move(job));
}

void DeferredAssetLoads::reset() {
    ++generation_;
    items_.clear();
}

DeferredAssetLoads::Counts DeferredAssetLoads::counts(Kind kind) const {
    Counts c;
    for (const auto& item : items_)
        if (item.kind == kind) {
            ++c.total;
            c.done += item.done ? 1 : 0;
        }
    return c;
}

std::vector<const void*> DeferredAssetLoads::pendingOwners() const {
    std::vector<const void*> owners;
    for (const auto& item : items_)
        if (!item.done)
            owners.push_back(item.owner);
    return owners;
}

void DeferredAssetLoads::handleAsyncUpdate() { installFinished(); }

void DeferredAssetLoads::installFinished() {
    std::vector<Finished> ready;
    {
        const std::lock_guard<std::mutex> lock(shared_->mutex);
        ready.swap(shared_->finished);
    }
    for (auto& result : ready) {
        if (result.generation != generation_ || result.index >= items_.size())
            continue;
        if (result.install)
            result.install();
        auto& item = items_[result.index];
        item.done = true;
        if (onInstalled)
            onInstalled(item.owner);
    }
}

void DeferredAssetLoads::holdDecodesForTest(bool hold) {
    std::vector<std::function<void()>> released;
    {
        const std::lock_guard<std::mutex> lock(shared_->mutex);
        shared_->holding = hold;
        if (!hold)
            released.swap(shared_->held);
    }
    for (auto& job : released)
        pool_->addJob(std::move(job));
}

void DeferredAssetLoads::finishAllForTest() {
    holdDecodesForTest(false);
    if (pool_ != nullptr)
        while (pool_->getNumJobs() > 0)
            juce::Thread::sleep(1);
    cancelPendingUpdate();
    installFinished();
}

} // namespace synth
