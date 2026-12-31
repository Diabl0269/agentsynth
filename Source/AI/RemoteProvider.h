#pragma once

#include "AIProvider.h"
#include <atomic>
#include <functional>
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace synth {

/** True when `message` is the service's "Unknown ... system prompt version" error. */
bool isUnknownPromptVersionMessage(const juce::String& message);
/** The highest version that error lists, or nullopt when it is not that error or lists none. */
std::optional<int> parseHighestKnownPromptVersion(const juce::String& message);
/** True when an error response body rejects the request's prompt version, in either of the service's two forms. */
bool isPromptVersionSkew(const juce::String& body);
/** The highest version such a body names, or nullopt when it names none. */
std::optional<int> highestServedPromptVersion(const juce::String& body);
/** `jsonBody` with its top-level "promptVersion" set to `version`. */
juce::String withPromptVersion(const juce::String& jsonBody, int version);
/** The plain-words error shown instead of the server's raw text. */
juce::String promptVersionSkewUserMessage();

/**
 * @class RemoteProvider
 * @brief AIProvider implementation talking to a local instance of the synth-platform inference
 *        service (`POST {host}/v1/capability/<name>` — patch.generate via sendPrompt(),
 *        timeline.generate via sendCapabilityRequest()) over libcurl.
 *
 * Mirrors OllamaProvider's worker-thread/queue/cancellation architecture (see that class for the
 * full rationale — the machinery here is deliberately the same shape, just simplified where
 * libcurl makes cancellation easier than juce::WebInputStream does): a queueLock-guarded
 * pendingRequests vector, a per-request RequestState shared between the queue and cancel(), an
 * idle/starting/running worker-state machine, and an exactly-once claimDelivery()/deliverResult()/
 * deliverError() pair with the same forceSynchronous-during-shutdown contract.
 *
 * Non-streaming: onDelta is accepted for interface compatibility but never invoked, because the
 * service's patch.generate endpoint is not streaming-capable (a single `c.json({data})`).
 *
 * Registered in AIProviderRegistry as "remote" and the default provider — see
 * ProviderDescriptor::hidden and AIProviderRegistry::createDefault().
 */
class RemoteProvider
    : public AIProvider
    , protected juce::Thread {
public:
    /** Result of one HTTP transaction, transport-layer only — no interpretation of the body. */
    struct HttpResult {
        int httpStatus = 0;
        juce::String body;
        juce::StringPairArray headers;
        bool transportFailed = false; // curl couldn't complete the transfer at all (DNS/connect/etc.)
        bool timedOut = false;
        juce::String errorMessage; // human-readable, meaningful when transportFailed or timedOut
    };

    /** Performs one HTTP POST. `cancelled` is polled by the implementation (real or fake) so a
        request can be aborted mid-transfer; see cancel()'s doc comment for the full contract. */
    using HttpPerformer =
        std::function<HttpResult(const juce::String& url, const juce::StringPairArray& requestHeaders,
                                 const juce::String& jsonBody, int timeoutMs, const std::atomic<bool>& cancelled)>;

    /** Performs one streamed HTTP POST: like HttpPerformer, but the body of a 2xx response is handed to `onBody` chunk
        by chunk as it arrives (the returned result's body then stays empty); a non-2xx body is returned whole. */
    using StreamPerformer =
        std::function<HttpResult(const juce::String& url, const juce::StringPairArray& requestHeaders,
                                 const juce::String& jsonBody, int timeoutMs, const std::atomic<bool>& cancelled,
                                 const std::function<void(const char*, std::size_t)>& onBody)>;

    RemoteProvider(const juce::String& host = "http://localhost:8787");

    // Test-specific constructor to inject a fake HTTP transport (no real sockets). `deviceId`
    // defaults to empty (X-Device-Id header omitted) so existing 2-arg call sites keep compiling
    // and never touch the real per-install DeviceIdStore file. Without a `streamPerformer`, a streamed request runs
    // through `performer` and hands its whole body over as one chunk.
    RemoteProvider(const juce::String& host, HttpPerformer performer, juce::String deviceId = "",
                   StreamPerformer streamPerformer = {});

    ~RemoteProvider() override;

    /** Queues a structured patch-generation request for the worker thread.

        Contract: every accepted request eventually gets its callback invoked — either with the
        service's answer, or with a typed error. It is never silently dropped, including when it
        lands while the worker is shutting down or already gone.

        RemoteProvider only supports structured patch generation (see AIErrorKind::Schema fail-fast
        below): the service currently exposes no conversational capability. Streaming is not
        implemented: onDelta is accepted for interface compatibility but never invoked.
    */
    RequestId sendPrompt(const std::vector<Message>& conversation, CompletionCallback callback,
                         const juce::var& responseSchema = juce::var(),
                         std::function<void(const juce::String& delta)> onDelta = {}) override;

    /** Queues a structured capability request (`POST {host}/v1/capability/<capability>`) whose
        body the caller authored field-by-field — the non-conversational sibling of sendPrompt(),
        added for timeline.generate (arrange mode).

        `body` must be a JSON object var with a non-empty string "userPrompt" property (every
        capability's input schema requires one); anything else fails fast with a typed Schema
        error, no network hit — the same precedent as sendPrompt()'s void-schema rejection.
        The provider adds "productName" itself (it owns branding, callers don't restate it) and
        sends the same Authorization / X-Device-Id / x-conversation-id headers as sendPrompt(),
        so entitlement enforcement and error mapping are IDENTICAL across capabilities — one
        status→AIErrorKind mapping in processRequest() serves both.

        The body is serialized to its final JSON string here, on the calling thread, before the
        request is queued: a juce::var's DynamicObject is ref-counted and shared, and handing one
        to the worker would make body lifetime/mutation a cross-thread contract. A string has no
        such contract.

        Same delivery guarantees as sendPrompt(): the callback fires exactly once, cancellation
        goes through the same cancel(). */
    RequestId sendCapabilityRequest(const juce::String& capability, const juce::var& body,
                                    CompletionCallback callback) override;

    /** Posts `body` (plus productName) to `route` and delivers the response's `data` JSON; see AIProvider. */
    RequestId sendRouteRequest(const juce::String& route, const juce::var& body, CompletionCallback callback) override;

    /** Streams the response of `route` line by line on the worker thread, each line posted to the message thread in
        order; cancel() closes the connection. See AIProvider::streamRouteRequest(). */
    RequestId streamRouteRequest(const juce::String& route, const juce::var& body, StreamLineCallback onLine,
                                 CompletionCallback onFinished) override;

    /** Abandons a queued or in-flight request. See OllamaProvider::cancel() for the full contract
        this mirrors: exactly-once callback, no-op on an unknown/completed id, and a queued request
        is pulled out and delivered Cancelled immediately rather than left to the worker. */
    void cancel(RequestId requestId) override;

    juce::String getProviderName() const override { return "Remote"; }
    bool isHosted() const override { return true; }

    using juce::Thread::stopThread; // Make stopThread public for testing purposes

    void setModel(const juce::String& name) override;
    juce::String getCurrentModel() const override;
    void setRequestTimeoutMs(int timeoutMs) override;
    int getRequestTimeoutMs() const override;
    void fetchAvailableModels(std::function<void(const juce::StringArray& models, bool success)> callback) override;

    /** Stores the token; sent as `Authorization: Bearer <token>` to the official server only. */
    void setAuthToken(const juce::String& token) override;

    /** A 401 on an authenticated request to the official server asks `refresher` once for a new token and retries the
        request once with it; a retry that is refused again, or a refresh that returns nothing, ends in the Auth error
        saying the session ended. */
    void setAuthRefresher(AuthRefresher refresher) override;

    /** Stores the id; when non-empty, every request carries `x-conversation-id: <id>`. See
        AIProvider::setConversationId()'s doc comment — AIIntegrationService is what decides when
        to call this, this class just sends whatever it's given (or nothing at all). */
    void setConversationId(const juce::String& id) override;

    /** The next sendPrompt() (patch.generate) carries these lines as `tasteProfile`; empty adds no field. */
    void setTasteProfile(const juce::StringArray& lines) override { pendingTasteProfile = lines; }

    void setTestMode(bool testMode) { isTestMode = testMode; }

    // Test-only accessor so a test can confirm which host a provider ended up constructed with
    // (e.g. AIProviderRegistry's empty-host fallback) without making a real HTTP call.
    juce::String getHostForTesting() const { return remoteHost; }

private:
    juce::String remoteHost;
    juce::String currentModel; // cosmetic only: the service picks its own model server-side
    // Default mirrors kDefaultRequestTimeoutMs in RemoteProvider.cpp; kept as a plain literal
    // here so the header doesn't need to see the .cpp's anonymous-namespace constant.
    int requestTimeoutMs = 240000;
    juce::String authToken;      // guarded by authLock (set on the message thread, read and refreshed on the worker)
    AuthRefresher authRefresher; // guarded by authLock
    mutable juce::CriticalSection authLock;
    juce::String conversationId;
    juce::StringArray pendingTasteProfile; // message thread only; moved into the Request by sendPrompt()
    // A stable per-install identifier (Source/Auth/DeviceIdStore.h), sent as the X-Device-Id
    // header on every capability request whether or not authToken is set — used for an anonymous
    // free-trial tier when there's no bearer token, and as anti-abuse signal once there is one.
    // NOT a secret. Populated from DeviceIdStore in the production constructor; empty (header
    // omitted) for the test constructor, mirroring authToken's default-empty/opt-in shape.
    juce::String deviceId;
    HttpPerformer performHttp;

    /** On a 401 for an authenticated request to the official server: asks authRefresher for a new token and swaps it
        into `headers`. True when `headers` now carries a different token and the request should be sent once more. */
    bool refreshAuthorization(juce::StringPairArray& headers);
    juce::String currentAuthToken() const;
    StreamPerformer performStream;
    bool isTestMode = false;

    /** Per-request cancellation state, shared between the queue entry, the registry and the
        worker so cancel() can reach a request wherever it currently is.

        Simpler than OllamaProvider::RequestState: libcurl's CURLOPT_XFERINFOFUNCTION progress
        callback polls `cancelled` directly from inside curl_easy_perform() on the worker thread,
        so there is no separate stream pointer/lock to publish — the atomic alone is the whole
        cancellation channel. */
    struct RequestState {
        explicit RequestState(RequestId requestId)
            : id(requestId) {}

        const RequestId id;

        // Set by cancel(). Polled by the HTTP performer's progress callback during the transfer,
        // and checked by the worker before and after the call, so a request cancelled at any
        // point is abandoned.
        std::atomic<bool> cancelled{false};

        // Exactly-once gate on the callback. cancel(), the worker and the shutdown path can all
        // race to finish the same request; whoever flips this first owns delivery.
        std::atomic<bool> delivered{false};
    };

    struct Request {
        RequestId id;
        std::vector<Message> conversation;
        AIProvider::CompletionCallback callback;
        juce::var responseSchema;
        std::shared_ptr<RequestState> state; // null only for a default-constructed Request

        // Which /v1/capability/<name> endpoint this request targets. Empty for the legacy
        // sendPrompt() path, which processRequest() treats as patch.generate with the body built
        // from `conversation` — sendCapabilityRequest() sets both fields instead and leaves
        // `conversation` empty. `capabilityBodyJson` is the COMPLETE, final body (productName
        // included), serialized on the enqueuing thread — see sendCapabilityRequest()'s doc
        // comment for why a string crosses the thread boundary rather than a juce::var.
        juce::String capability;
        juce::String capabilityBodyJson;
        // patch.generate only: the Knowledge lines of this one request (empty = no `tasteProfile` field).
        juce::StringArray tasteProfile;

        // A service route outside /v1/capability/ ("/v1/song/plan"), with its final body in capabilityBodyJson. When
        // `onLine` is set the response is streamed: each line goes to it and the callback fires once at the end.
        juce::String route;
        StreamLineCallback onLine;
    };

    // Monotonically increasing; only ever accessed from sendPrompt() callers, so a plain
    // counter guarded by queueLock (taken for every sendPrompt() anyway) is sufficient.
    uint64_t nextRequestId = 1; // guarded by queueLock

    juce::CriticalSection queueLock;
    std::vector<Request> pendingRequests;

    // Every request that has been accepted and not yet delivered, so cancel() can find one the
    // worker has already popped off pendingRequests. Guarded by queueLock; entries are removed by
    // the delivery path, which is what makes cancel() of a completed id a no-op.
    std::map<uint64_t, std::shared_ptr<RequestState>> inFlight;

    // Who owns the queue — see OllamaProvider::WorkerState for the full rationale (identical
    // here): NOT isThreadRunning(), because juce::Thread only clears its handle after run() has
    // already returned.
    enum class WorkerState { idle, starting, running };
    WorkerState workerState = WorkerState::idle; // guarded by queueLock

    // Set by the destructor before it stops the worker, so a late sendPrompt() fails its caller
    // immediately instead of resurrecting a thread on a dying object.
    bool isShuttingDown = false; // guarded by queueLock

    void run() override;
    void processRequest(const Request& req);

    /** The finished transfer's failure as a typed error, or kind None when `result` is a 2xx. */
    struct Failure {
        AIErrorKind kind = AIErrorKind::None;
        juce::String message;
        int retryAfterSeconds = 0;
        int httpStatus = 0;
        juce::String code;
    };
    Failure classifyFailure(const HttpResult& result) const;
    void processStream(const Request& req, const juce::String& url, const juce::StringPairArray& headers,
                       const juce::String& jsonBody);

    /** The final body of a route request: the caller's object plus productName, serialized on the calling thread. */
    static juce::String routeBodyJson(const juce::var& body);
    RequestId enqueueRoute(const juce::String& route, const juce::var& body, CompletionCallback callback,
                           StreamLineCallback onLine);

    /** True for a route answered while a song build holds the queue's worker: the ones that change or cancel it. */
    static bool runsBesideTheQueue(const juce::String& route);
    class SideLanes;
    std::unique_ptr<SideLanes> sideLanes_; // made under queueLock on first use
    RequestId startBesideTheQueue(Request&& request);

    /** Shared enqueue path for sendPrompt()/sendCapabilityRequest(): assigns id/state under the
        queue lock, applies the caller's pre-computed validation verdict (`validationMessage`
        empty = valid), registers the request and wakes/starts the worker, or delivers the
        rejection synchronously. The shutting-down check stays in here, under the lock, so the
        two senders cannot drift on the one ordering that matters. */
    RequestId enqueueOrReject(Request&& request, AIErrorKind validationKind, const juce::String& validationMessage);

    /** Starts a worker for a queue that currently has none. Returns false if no worker could be
        started, in which case the caller MUST fail the queue. */
    bool ensureWorkerRunning();

    /** Releases queue ownership (workerState = idle) and fails everything left in it with the
        given typed error, both in one locked section so nothing can slip in unnoticed behind it. */
    void failAllPending(AIErrorKind kind, const juce::String& message);

    /** Single delivery channel for every successful result. `forceSynchronous` bypasses
        MessageManager::callAsync for shutdown paths, where the message loop cannot be relied on to
        run the callback before this object is gone. `conversationId` is the (possibly empty)
        `x-conversation-id` response header, and `messageId` the (possibly empty) `x-message-id`
        response header — both copied onto the delivered AIResponse verbatim. */
    void deliverResult(const Request& req, const juce::String& responseText, bool forceSynchronous,
                       const juce::String& conversationId = {}, const juce::String& messageId = {});

    /** Single delivery channel for every error. Same `forceSynchronous` contract as
        deliverResult(). */
    void deliverError(const Request& req, AIErrorKind kind, const juce::String& message, int retryAfterSeconds,
                      bool forceSynchronous, int httpStatus = 0, const juce::String& code = {});

    /** Claims the sole right to deliver `req`, and deregisters it. Returns false if someone else
        got there first, in which case the caller must not invoke the callback. */
    bool claimDelivery(const Request& req);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RemoteProvider)
};

} // namespace synth
