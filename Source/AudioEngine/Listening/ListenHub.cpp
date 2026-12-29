// ListenHub.cpp -- the listening worker, and ChannelListener, the handle a view holds on it.
// docs/architecture/channel-listening.md.
//
// A session's plan (which taps, in what order) is an immutable object the message thread swaps under the hub's mutex;
// the worker copies the pointer, works without the lock and publishes a frame the same way. The plan and the spectra
// keep the taps alive, so a pass that runs while a channel, a project or the listener itself is deleted only reads
// taps that have gone quiet. The listener counts live in the ChannelListener, not in the plan, so the render stops
// copying the moment a view closes and not at the end of a pass.
#include "ListenHub.h"

#include <algorithm>

namespace synth {

namespace {
constexpr int kPassMs = 33;
constexpr double kFirstPassSeconds = kPassMs * 0.001;
} // namespace

struct ListenHub::Plan {
    ListenChannel edited;
    std::vector<ListenChannel> compared;
};

struct ListenHub::Session {
    // Under the hub's mutex.
    std::shared_ptr<const Plan> plan;
    std::shared_ptr<const ListenFrame> frame;
    // The ticking thread only. The clash memory belongs to one edited tap.
    std::shared_ptr<const Plan> working;
    std::map<const ListenTap*, ClashState> clashStates;
    std::uint64_t serial = 0;
};

ListenHub::ListenHub(Drive drive)
    : juce::Thread("Channel listening")
    , drive_(drive) {}

// Waits for one channel's transform at most: pass() looks at the exit flag between channels.
ListenHub::~ListenHub() { stopThread(-1); }

std::shared_ptr<ListenHub> ListenHub::shared() {
    static std::mutex mutex;
    static std::weak_ptr<ListenHub> current;
    const std::lock_guard<std::mutex> lock(mutex);
    auto hub = current.lock();
    if (hub == nullptr) {
        hub = std::make_shared<ListenHub>(Drive::Background);
        current = hub;
    }
    return hub;
}

std::shared_ptr<ListenHub::Session> ListenHub::open() {
    auto session = std::make_shared<Session>();
    const std::lock_guard<std::mutex> lock(mutex_);
    sessions_.push_back(session);
    return session;
}

void ListenHub::close(const std::shared_ptr<Session>& session) {
    const std::lock_guard<std::mutex> lock(mutex_);
    sessions_.erase(std::remove(sessions_.begin(), sessions_.end(), session), sessions_.end());
}

void ListenHub::setPlan(const std::shared_ptr<Session>& session, ListenChannel edited,
                        std::vector<ListenChannel> compared) {
    std::shared_ptr<const Plan> plan;
    if (edited.tap != nullptr || !compared.empty())
        plan = std::make_shared<const Plan>(Plan{std::move(edited), std::move(compared)});
    const bool listens = plan != nullptr;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        session->plan = std::move(plan);
        session->frame = nullptr;
    }
    if (drive_ == Drive::Background && listens) {
        if (!isThreadRunning())
            startThread(juce::Thread::Priority::low);
        notify();
    }
}

std::shared_ptr<const ListenFrame> ListenHub::latest(const Session& session) const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return session.frame;
}

void ListenHub::tick(double dtSeconds) {
    jassert(drive_ == Drive::Manual);
    pass(dtSeconds);
}

// With more channels than fit in a pass the picture slows down; the thread still rests half as long as it works.
void ListenHub::run() {
    double last = 0.0;
    while (!threadShouldExit()) {
        const double start = juce::Time::getMillisecondCounterHiRes();
        const bool listening = pass(last > 0.0 ? (start - last) * 0.001 : kFirstPassSeconds);
        last = listening ? start : 0.0;
        const int took = (int)(juce::Time::getMillisecondCounterHiRes() - start);
        wait(listening ? std::max(kPassMs - took, took / 2 + 1) : -1);
    }
}

/** The sessions that listen to something, each with the plan this pass works on. */
std::vector<std::shared_ptr<ListenHub::Session>> ListenHub::takePlans() {
    std::vector<std::shared_ptr<Session>> listening;
    const std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& session : sessions_) {
        auto& working = session->working;
        if (working == nullptr || session->plan == nullptr || working->edited.tap != session->plan->edited.tap)
            session->clashStates.clear();
        working = session->plan;
        if (working != nullptr)
            listening.push_back(session);
    }
    return listening;
}

void ListenHub::keepSpectraFor(const std::vector<std::shared_ptr<Session>>& sessions) {
    std::map<const ListenTap*, std::unique_ptr<ChannelSpectrum>> wanted;
    const auto want = [&](const std::shared_ptr<ListenTap>& tap) {
        if (tap == nullptr || wanted.count(tap.get()) != 0)
            return;
        const auto known = spectra_.find(tap.get());
        wanted[tap.get()] = known != spectra_.end() ? std::move(known->second) : std::make_unique<ChannelSpectrum>(tap);
    };
    for (const auto& session : sessions) {
        want(session->working->edited.tap);
        for (const auto& channel : session->working->compared)
            want(channel.tap);
    }
    spectra_ = std::move(wanted);
}

/** False when no session has a channel. */
bool ListenHub::pass(double dtSeconds) {
    const auto sessions = takePlans();
    keepSpectraFor(sessions);
    for (auto& [tap, spectrum] : spectra_) {
        if (threadShouldExit())
            return false;
        if (spectrum->update(dtSeconds))
            analyses_.fetch_add(1, std::memory_order_relaxed);
    }
    for (const auto& session : sessions)
        publish(*session, dtSeconds);
    return !sessions.empty();
}

void ListenHub::publish(Session& session, double dtSeconds) {
    const auto plan = session.working;
    auto frame = std::make_shared<ListenFrame>();
    frame->serial = ++session.serial;
    const auto fill = [&](const ListenChannel& channel) {
        ListenedChannel out;
        out.id = channel.id;
        if (channel.tap == nullptr)
            return out;
        const auto& spectrum = *spectra_.at(channel.tap.get());
        out.pointsDb = spectrum.pointsDb();
        out.bands = spectrum.bands();
        out.sounding = spectrum.isSounding();
        out.closed = channel.tap->isClosed();
        return out;
    };
    frame->edited = fill(plan->edited);

    std::map<const ListenTap*, ClashState> states;
    for (const auto& channel : plan->compared) {
        auto out = fill(channel);
        if (plan->edited.tap != nullptr) {
            auto step = stepClashes(session.clashStates[channel.tap.get()], frame->edited.bands, out.bands, dtSeconds);
            out.clashes = std::move(step.clashes);
            out.clashStrength = step.state.strength;
            states[channel.tap.get()] = step.state;
        }
        frame->compared.push_back(std::move(out));
    }
    session.clashStates = std::move(states);

    const std::lock_guard<std::mutex> lock(mutex_);
    if (session.plan == plan) // else the view has moved on, and this frame names channels it no longer wants
        session.frame = std::move(frame);
}

// ---------------------------------------------------------------------------------------------

struct ChannelListener::Impl {
    std::shared_ptr<ListenHub> hub;
    std::shared_ptr<ListenHub::Session> session;
    std::vector<ListenHandle> handles;
};

ChannelListener::ChannelListener()
    : ChannelListener(ListenHub::shared()) {}

ChannelListener::ChannelListener(std::shared_ptr<ListenHub> hub)
    : impl_(std::make_unique<Impl>()) {
    impl_->session = hub->open();
    impl_->hub = std::move(hub);
}

ChannelListener::~ChannelListener() {
    impl_->handles.clear();
    impl_->hub->close(impl_->session);
}

// The new handles come before the old ones go, so a channel in both sets never stops being listened to.
void ChannelListener::setChannels(ListenChannel edited, std::vector<ListenChannel> compared) {
    compared.erase(std::remove_if(compared.begin(), compared.end(),
                                  [&](const auto& c) { return c.tap == nullptr || c.tap == edited.tap; }),
                   compared.end());
    std::vector<ListenHandle> handles;
    handles.reserve(compared.size() + 1);
    if (edited.tap != nullptr)
        handles.emplace_back(edited.tap);
    for (const auto& channel : compared)
        handles.emplace_back(channel.tap);
    impl_->handles.swap(handles);
    impl_->hub->setPlan(impl_->session, std::move(edited), std::move(compared));
}

void ChannelListener::stop() { setChannels({}, {}); }

std::shared_ptr<const ListenFrame> ChannelListener::latest() const { return impl_->hub->latest(*impl_->session); }

} // namespace synth
