// The service routes outside /v1/capability/, and the requests that run beside the queue: a song build holds the one
// queue worker for minutes, and the requests that change or cancel that build have to be answered while it streams.
#include "../Branding.h"
#include "RemoteProvider.h"
#include "RemoteProviderSideLanes.h"
#include <algorithm>

namespace synth {

namespace {

const char* const kSideLaneClosingMessage = "Error: The connection to the service is closing.";
const char* const kSideLanesFullMessage = "Error: Too many requests at once. Try again in a moment.";

} // namespace

juce::String RemoteProvider::routeBodyJson(const juce::var& body) {
    juce::DynamicObject::Ptr finalBody = new juce::DynamicObject();
    if (auto* object = body.getDynamicObject())
        for (const auto& prop : object->getProperties())
            finalBody->setProperty(prop.name, prop.value);
    finalBody->setProperty("productName", juce::String(synth::branding::kProductName));
    return juce::JSON::toString(juce::var(finalBody.get()));
}

RemoteProvider::RequestId RemoteProvider::enqueueRoute(const juce::String& route, const juce::var& body,
                                                       CompletionCallback callback, StreamLineCallback onLine) {
    Request request{RequestId{}, {}, std::move(callback), juce::var(), nullptr};
    request.route = route;
    request.onLine = std::move(onLine);

    AIErrorKind validationKind = AIErrorKind::None;
    juce::String validationMessage;
    if (!route.startsWith("/")) {
        validationKind = AIErrorKind::Schema;
        validationMessage = "Error: A service route starts with a slash.";
    } else if (body.getDynamicObject() == nullptr) {
        validationKind = AIErrorKind::Schema;
        validationMessage = "Error: A service request body must be a JSON object.";
    } else {
        request.capabilityBodyJson = routeBodyJson(body);
        if (runsBesideTheQueue(route))
            return startBesideTheQueue(std::move(request));
    }
    return enqueueOrReject(std::move(request), validationKind, validationMessage);
}

RemoteProvider::RequestId RemoteProvider::sendRouteRequest(const juce::String& route, const juce::var& body,
                                                           CompletionCallback callback) {
    return enqueueRoute(route, body, std::move(callback), {});
}

RemoteProvider::RequestId RemoteProvider::streamRouteRequest(const juce::String& route, const juce::var& body,
                                                             StreamLineCallback onLine, CompletionCallback onFinished) {
    if (!onLine)
        onLine = [](const juce::String&) {};
    return enqueueRoute(route, body, std::move(onFinished), std::move(onLine));
}

bool RemoteProvider::runsBesideTheQueue(const juce::String& route) {
    return route == "/v1/song/change" || route.startsWith("/v1/song/change/") || route == "/v1/song/build/cancel";
}

RemoteProvider::RequestId RemoteProvider::startBesideTheQueue(Request&& request) {
    bool closing = false;
    {
        const juce::ScopedLock sl(queueLock);
        request.id.value = nextRequestId++;
        request.state = std::make_shared<RequestState>(request.id);
        closing = isShuttingDown;
        if (!closing) {
            inFlight.emplace(request.id.value, request.state);
            if (sideLanes_ == nullptr)
                sideLanes_ = std::make_unique<SideLanes>(*this);
        }
    }
    const RequestId requestId = request.id;
    if (closing)
        deliverError(request, AIErrorKind::Cancelled, kSideLaneClosingMessage, 0, /*forceSynchronous=*/true);
    else if (!sideLanes_->start(request))
        deliverError(request, AIErrorKind::RateLimit, kSideLanesFullMessage, 0, /*forceSynchronous=*/false);
    return requestId;
}

// -- SideLanes -------------------------------------------------------------------------------------------------------

RemoteProvider::SideLanes::Lane::Lane(RemoteProvider& ownerIn, Request requestIn)
    : juce::Thread("AI side request")
    , owner(ownerIn)
    , request(std::move(requestIn)) {}

void RemoteProvider::SideLanes::Lane::run() { owner.processRequest(request); }

bool RemoteProvider::SideLanes::start(const Request& request) {
    const juce::ScopedLock sl(lock_);
    std::erase_if(lanes_, [](const std::unique_ptr<Lane>& lane) { return !lane->isThreadRunning(); });
    if (stopped_ || (int)lanes_.size() >= kMaxLanes)
        return false;
    auto lane = std::make_unique<Lane>(owner_, request);
    if (!lane->startThread())
        return false;
    lanes_.push_back(std::move(lane));
    return true;
}

// The lock is released before the join: a request answering on its own thread may be asking for the next one.
void RemoteProvider::SideLanes::stop() {
    std::vector<std::unique_ptr<Lane>> ending;
    {
        const juce::ScopedLock sl(lock_);
        stopped_ = true;
        ending.swap(lanes_);
    }
    for (auto& lane : ending)
        lane->signalThreadShouldExit();
    for (auto& lane : ending)
        lane->stopThread(kStopMs);
}

} // namespace synth
