#include "OllamaProvider.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include <algorithm>
#include <string>

namespace synth {

namespace {
// How long run() parks when the queue is empty. The wait is woken immediately by
// sendPrompt()'s notify() and by stopThread() (which notifies the same event), so
// this bound is purely a lost-wakeup safety net — never a poll we rely on.
constexpr int kIdleWaitMs = 1000;

// Upper bound on waiting for a retired worker's thread handle to be released so a
// replacement can start. The previous run() has already returned by then, so in
// practice this costs JUCE's ~2 ms teardown poll.
constexpr int kWorkerHandoverTimeoutMs = 2000;

// Ollama's chat endpoint is non-streaming: it sends nothing back at all, not even headers,
// until generation is completely finished (see the StreamPublisher comment below). That makes
// this the effective ceiling on how long a model has to produce a full response, not just a
// connect timeout — a model slower than this is indistinguishable from Ollama being down. Was
// 120s; raised after Tools/AIEvalHarness measured gemma4:12b-it-qat averaging ~180s/request on
// real hardware, meaning most of its requests were failing on this timeout alone, not on
// quality. The UI has a real cancel button (AIChatComponent's thinking spinner + Escape), so a
// longer bound doesn't trap a user who doesn't want to wait — it just stops auto-failing a model
// that's still working.
constexpr int kDefaultChatRequestTimeoutMs = 240000;

const char* const kShuttingDownMessage = "Error: Request cancelled - the Ollama provider is shutting down.";

// Delivered with AIErrorKind::Cancelled. Callers are expected to branch on the kind rather than
// show this text; it exists so a caller that ignores the kind still sees something sane.
const char* const kCancelledMessage = "Request cancelled.";

/** Unblocks a stream that is parked in a blocking read — or in the connect that precedes it.

    juce::WebInputStream::cancel() is the real mechanism: documented to "cancel a blocking read and
    prevent any subsequent connection attempts", and meant to be called from another thread. That
    second half matters as much as the first here, because an Ollama chat request is non-streaming
    and therefore spends nearly all its time inside connect() waiting for the server to finish
    generating — see StreamPublisher for why the stream is published to us before it is connected.

    CancellableStream is the escape hatch for injected test factories, which are not
    WebInputStreams.

    Anything else falls back to the cancelled flag alone: the worker finishes the read and throws
    the response away. Still correct — the callback fires with Cancelled and the queue moves on —
    just not prompt. */
void abortStream(juce::InputStream& stream) {
    if (auto* web = dynamic_cast<juce::WebInputStream*>(&stream)) {
        web->cancel();
        return;
    }

    if (auto* cancellable = dynamic_cast<CancellableStream*>(&stream))
        cancellable->cancelRead();
}

// A run of this many whitespace characters at the end of an edit-plan answer means the model has stopped writing: the
// JSON-schema grammar allows free whitespace between tokens, so a model that closes its last string early can emit
// blanks until the token cap (about a minute of nothing on a small local model). Real plans never hold a run this long.
constexpr size_t kBlankRunawayChars = 200;

bool isBlankChar(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; }

struct ChatAnswer {
    enum class Outcome { complete, cancelled, blankRunaway, unparseable };
    Outcome outcome = Outcome::unparseable;
    juce::String content;
    juce::var last; // the final object: carries the token counts and timings
};

/** Reads an /api/chat reply: one JSON object, or newline-delimited chunks whose message.content pieces add up to the
    answer. Stops reading (and aborts the stream) the moment the answer's trailing blank run passes
    kBlankRunawayChars. */
ChatAnswer readChatAnswer(juce::InputStream& stream, const std::function<bool()>& wasCancelled) {
    ChatAnswer answer;
    std::string raw;     // every byte read, for the one-object fallback below
    std::string pending; // bytes of the line still being received
    std::string content; // UTF-8 answer text so far
    size_t blankRun = 0;
    bool sawMessage = false;

    // Returns false when the answer should stop being read.
    auto consumeLine = [&](const std::string& line) {
        const auto parsed = juce::JSON::parse(juce::String::fromUTF8(line.data(), static_cast<int>(line.size())));
        if (!parsed.isObject())
            return true;
        answer.last = parsed;
        const auto message = parsed.getProperty("message", juce::var());
        if (!message.isObject())
            return true;
        sawMessage = true;
        const auto piece = message.getProperty("content", juce::var()).toString().toStdString();
        content += piece;
        const auto lastText = piece.find_last_not_of(" \n\r\t");
        if (lastText == std::string::npos)
            blankRun += piece.size();
        else
            blankRun = piece.size() - lastText - 1;
        return blankRun <= kBlankRunawayChars;
    };

    char buffer[4096];
    for (;;) {
        const int count = stream.read(buffer, static_cast<int>(sizeof(buffer)));
        if (count <= 0)
            break;
        if (wasCancelled()) {
            answer.outcome = ChatAnswer::Outcome::cancelled;
            return answer;
        }
        raw.append(buffer, static_cast<size_t>(count));
        pending.append(buffer, static_cast<size_t>(count));
        for (auto newline = pending.find('\n'); newline != std::string::npos; newline = pending.find('\n')) {
            const bool keepReading = consumeLine(pending.substr(0, newline));
            pending.erase(0, newline + 1);
            if (!keepReading) {
                abortStream(stream);
                answer.outcome = ChatAnswer::Outcome::blankRunaway;
                return answer;
            }
        }
    }

    if (!pending.empty() && !consumeLine(pending)) {
        answer.outcome = ChatAnswer::Outcome::blankRunaway;
        return answer;
    }

    if (!sawMessage) {
        // Not one JSON object per line: a pretty-printed single object still parses whole.
        const auto whole = juce::JSON::parse(juce::String::fromUTF8(raw.data(), static_cast<int>(raw.size())));
        const auto message = whole.getProperty("message", juce::var());
        if (!message.isObject())
            return answer;
        answer.last = whole;
        content = message.getProperty("content", juce::var()).toString().toStdString();
    }

    answer.content = juce::String::fromUTF8(content.data(), static_cast<int>(content.size()));
    answer.outcome = ChatAnswer::Outcome::complete;
    return answer;
}
} // namespace

using AIErrorKind = OllamaProvider::AIErrorKind;

// Default constructor implementation
OllamaProvider::OllamaProvider(const juce::String& host)
    : Thread("OllamaProviderThread")
    , ollamaHost(host)
    , createStream([](const juce::URL& url, const juce::URL::InputStreamOptions& options,
                      const StreamPublisher& publish) -> std::unique_ptr<juce::InputStream> {
        // Deliberately NOT juce::URL::createInputStream(). That helper connects internally and
        // only hands the stream back afterwards, which is useless to us: an Ollama chat request
        // is non-streaming, so the server sends nothing — not even headers — until the generation
        // is complete, and connect() is where the whole request is spent. Building the
        // WebInputStream here lets us publish it for cancellation BEFORE connecting, which is the
        // difference between Cancel aborting the request and Cancel just hiding the spinner.
        //
        // Verified against a live Ollama: publishing after connect leaves cancel() unable to stop
        // a long generation at all; publishing before it frees the worker in 1-2 ms.
        const bool usePost = options.getParameterHandling() == juce::URL::ParameterHandling::inPostData;
        auto stream = std::make_unique<juce::WebInputStream>(url, usePost);

        if (const auto extraHeaders = options.getExtraHeaders(); extraHeaders.isNotEmpty())
            stream->withExtraHeaders(extraHeaders);

        if (const auto timeout = options.getConnectionTimeoutMs(); timeout != 0)
            stream->withConnectionTimeout(timeout);

        if (const auto requestCmd = options.getHttpRequestCmd(); requestCmd.isNotEmpty())
            stream->withCustomRequestCommand(requestCmd);

        stream->withNumRedirectsToFollow(options.getNumRedirectsToFollow());

        publish(stream.get());

        const bool connected = stream->connect(nullptr);

        if (auto* status = options.getStatusCode())
            *status = stream->getStatusCode();

        if (auto* responseHeaders = options.getResponseHeaders())
            *responseHeaders = stream->getResponseHeaders();

        if (!connected || stream->isError()) {
            // Retract before destroying it, so a concurrent cancel() cannot reach a dead stream.
            publish(nullptr);
            return nullptr;
        }

        return stream;
    }) {}

OllamaProvider::~OllamaProvider() {
    {
        const juce::ScopedLock sl(queueLock);
        isShuttingDown = true;
    }

    // Wakes run() (stopThread signals the exit flag and notify()s the thread's event),
    // then blocks until run() has returned. run() retires through failAllPending(),
    // which delivers the shutdown error for every still-queued request INLINE — see
    // failAllPending() for why that delivery must not be deferred here.
    stopThread(2000);

    // Belt and braces: covers the case where no worker ever ran (so nothing retired)
    // and anything that slipped into the queue during teardown.
    failAllPending(AIErrorKind::Cancelled, kShuttingDownMessage);

    // Join the discovery worker so it cannot touch our members after we are
    // destroyed (it captures `this`). With the short 4s connection timeout
    // and the in-flight guard ensuring at most ONE worker exists, this join
    // can block for at most ~4s in the worst case (server unreachable), never
    // the old 120s. We never reassign a joinable thread (the worker is only
    // launched when none is in flight), so std::terminate cannot fire here.
    if (discoveryThread.joinable())
        discoveryThread.join();
}

OllamaProvider::RequestId OllamaProvider::sendPrompt(const std::vector<Message>& conversation,
                                                     CompletionCallback callback, const juce::var& responseSchema,
                                                     std::function<void(const juce::String&)> onDelta) {
    // Streaming is not implemented for OllamaProvider: onDelta is accepted for interface
    // compatibility but intentionally never invoked.
    juce::ignoreUnused(onDelta);

    Request request{RequestId{}, conversation, std::move(callback), responseSchema, nullptr};
    bool rejected = false;
    bool mustStartWorker = false;

    {
        const juce::ScopedLock sl(queueLock);

        request.id.value = nextRequestId++;
        request.state = std::make_shared<RequestState>(request.id);

        if (isShuttingDown) {
            rejected = true;
        } else {
            // Registered under the same lock as the queue push, so a cancel() racing this call
            // either does not see the request at all or sees it in both places.
            inFlight.emplace(request.id.value, request.state);
            pendingRequests.push_back(request);

            // Self-heal: `running` plus a dead thread means run() entered but ended
            // without releasing ownership - juce::Thread force-kills the worker when
            // stopThread() is given a zero timeout, and a throwing run() ends the same
            // way. Nobody is left to drain the queue, so take it over instead of waiting
            // forever. There is no false positive here: a worker that returns normally
            // sets `idle` before juce clears its handle.
            //
            // Deliberately untested: reproducing it needs a force-killed thread, and
            // pthread_cancel's forced unwind aborts under glibc when it reaches the
            // `catch (...)` in juce's threadEntryPoint. Kept anyway because without it
            // this path would be a regression - the old code recovered here (a killed
            // thread clears the handle, so its isThreadRunning() check restarted).
            const bool ownerVanished = (workerState == WorkerState::running && !isThreadRunning());
            mustStartWorker = (workerState == WorkerState::idle) || ownerVanished;

            // Claim ownership now, under the same lock as the push, so exactly one
            // caller per retirement takes on starting the worker.
            if (mustStartWorker)
                workerState = WorkerState::starting;
        }
    }

    const RequestId requestId = request.id;

    if (rejected) {
        deliverError(request, AIErrorKind::Cancelled, kShuttingDownMessage, /*retryAfterSeconds=*/0,
                     /*forceSynchronous=*/true);
        return requestId;
    }

    if (mustStartWorker && !ensureWorkerRunning()) {
        // No worker could take the queue. Failing loudly beats the UI waiting forever.
        failAllPending(AIErrorKind::Server, "Error: Could not start the Ollama request worker thread.");
        return requestId;
    }

    // Wake a worker parked in run()'s wait(). Harmless if it is busy or just started:
    // the event is auto-reset and every loop iteration re-checks the queue under lock,
    // so a stale signal only costs one extra iteration and a wakeup is never lost.
    notify();

    return requestId;
}

void OllamaProvider::cancel(RequestId requestId) {
    if (requestId.value == 0)
        return;

    std::shared_ptr<RequestState> state;
    Request abandoned;
    bool tookFromQueue = false;

    {
        const juce::ScopedLock sl(queueLock);

        const auto entry = inFlight.find(requestId.value);
        if (entry == inFlight.end())
            return; // Unknown id, or the request already completed and was delivered: nothing to do.

        state = entry->second;
        state->cancelled.store(true);

        // If the worker has not picked this up yet we own it outright. Taking it out of the queue
        // here — under the same lock the worker pops with, so exactly one of us ends up holding
        // it — is what stops an abandoned request delaying the ones behind it.
        const auto queued = std::find_if(pendingRequests.begin(), pendingRequests.end(),
                                         [&state](const Request& r) { return r.state == state; });

        if (queued != pendingRequests.end()) {
            abandoned = *queued;
            pendingRequests.erase(queued);
            tookFromQueue = true;
        }
    }

    if (tookFromQueue) {
        // Delivered outside the lock: in test mode the callback runs inline, and one that
        // re-entered sendPrompt() while we held queueLock would be a surprise at best.
        deliverError(abandoned, AIErrorKind::Cancelled, kCancelledMessage, /*retryAfterSeconds=*/0,
                     /*forceSynchronous=*/false);
        return;
    }

    // Already in flight. Unblock the read (or the connect it is still inside); the worker sees the
    // cancelled flag on the way out and delivers the Cancelled callback itself. Leaving delivery to
    // the worker keeps a single owner for the request and means it is genuinely free before we
    // return, rather than still holding the queue behind a socket nobody is waiting on.
    abortActiveStream(*state);
}

void OllamaProvider::abortActiveStream(RequestState& state) {
    const juce::ScopedLock sl(state.streamLock);
    if (state.activeStream != nullptr)
        abortStream(*state.activeStream);
}

bool OllamaProvider::claimDelivery(const Request& req) {
    if (req.state == nullptr)
        return true; // Default-constructed Request (no state): nothing to arbitrate.

    // cancel(), the worker and failAllPending() can all reach the same request, and cancelling one
    // that is completing right now makes that a real race. Whoever wins the exchange owns the
    // callback; everyone else backs off having done nothing.
    if (req.state->delivered.exchange(true))
        return false;

    // Deregister before the caller calls out, so a cancel() issued from inside the callback (or
    // from another thread the instant it fires) sees a completed id and no-ops instead of trying
    // to abort a stream that is on its way out.
    const juce::ScopedLock sl(queueLock);
    inFlight.erase(req.state->id.value);
    return true;
}

bool OllamaProvider::ensureWorkerRunning() {
    if (startThread())
        return true;

    // Never wait for ourselves. A callback delivered inline on the worker thread can
    // re-enter sendPrompt() while that same thread is retiring; waitForThreadToExit()
    // would then stall for the full timeout (and trip a juce assertion). Report failure
    // so the caller fails the request with a callback instead of hanging.
    if (juce::Thread::getCurrentThreadId() == getThreadId())
        return false;

    // startThread() is a silent no-op while juce::Thread still holds a thread handle.
    // We only get here having just claimed an unowned queue, which means the previous
    // run() has already returned and juce simply has not released the handle yet - the
    // exact window in which requests used to vanish. Wait for the handle, then start a
    // genuinely fresh worker.
    if (!waitForThreadToExit(kWorkerHandoverTimeoutMs))
        return false;

    return startThread();
}

void OllamaProvider::failAllPending(AIErrorKind kind, const juce::String& message) {
    std::vector<Request> stranded;
    bool deliverSynchronously = false;

    {
        const juce::ScopedLock sl(queueLock);
        stranded.swap(pendingRequests);
        workerState = WorkerState::idle;
        // During destruction the message loop cannot be trusted to run a callAsync
        // before this object — and whatever the callback captured — is gone. Deliver
        // inline instead, while the destructor is still blocked inside stopThread().
        // That is the only way "queued requests are failed with a callback" and "no
        // callback fires after destruction" can both hold.
        deliverSynchronously = isShuttingDown;
    }

    for (const auto& req : stranded)
        deliverError(req, kind, message, /*retryAfterSeconds=*/0, deliverSynchronously);
}

void OllamaProvider::deliverResult(const Request& req, const juce::String& responseText, bool forceSynchronous,
                                   const AIResponse::Usage& usage) {
    // Claimed before the callback check, so a request with no callback is still deregistered and
    // a later cancel() of its id stays a no-op.
    if (!claimDelivery(req))
        return;

    if (!req.callback)
        return;

    AIResponse response;
    response.success = true;
    response.content = responseText;
    response.requestId = juce::String(req.id.value);
    response.usage = usage;

    if (isTestMode || forceSynchronous) {
        req.callback(response);
        return;
    }

    // Copy just the callback (not the whole conversation) and never `this`, so a
    // message already in flight cannot touch a destroyed provider.
    auto callback = req.callback;
    juce::MessageManager::callAsync([callback, response]() { callback(response); });
}

void OllamaProvider::deliverError(const Request& req, AIErrorKind kind, const juce::String& message,
                                  int retryAfterSeconds, bool forceSynchronous) {
    if (!claimDelivery(req))
        return;

    if (!req.callback)
        return;

    AIResponse response;
    response.success = false;
    response.requestId = juce::String(req.id.value);
    response.error.kind = kind;
    response.error.message = message;
    response.error.retryAfterSeconds = retryAfterSeconds;
    response.error.requestId = response.requestId;

    if (isTestMode || forceSynchronous) {
        req.callback(response);
        return;
    }

    // Copy just the callback (not the whole conversation) and never `this`, so a
    // message already in flight cannot touch a destroyed provider.
    auto callback = req.callback;
    juce::MessageManager::callAsync([callback, response]() { callback(response); });
}

void OllamaProvider::setModel(const juce::String& name) { currentModel = name; }
juce::String OllamaProvider::getCurrentModel() const { return currentModel; }
// Ollama's server default is as small as 4096 tokens on a 16 GB Mac and it silently cuts a longer prompt from the
// front, so a long edit-plan prompt (the vendored production one is about 15k tokens) would lose its opening rules
// there. Estimates 3 characters a token plus a 2048-token answer and rounds up to a power of two from 8192 (few
// distinct sizes, so Ollama rarely reloads the model), capped at 131072. A chat that fits the smallest default gets 0,
// so its request body is unchanged.
int OllamaProvider::contextLengthFor(size_t promptChars) {
    constexpr size_t kCharsPerToken = 3;
    constexpr size_t kAnswerTokens = 2048;
    constexpr size_t kSmallestServerDefault = 4096;
    constexpr size_t kMaxContext = 131072;
    const size_t needed = promptChars / kCharsPerToken + kAnswerTokens;
    if (needed <= kSmallestServerDefault)
        return 0;
    size_t context = 8192;
    while (context < needed && context < kMaxContext)
        context *= 2;
    return static_cast<int>(context);
}

bool OllamaProvider::isEditPlanSchema(const juce::var& responseSchema) {
    return responseSchema.getProperty("properties", juce::var()).hasProperty("song");
}

int OllamaProvider::editPlanTokenLimit() { return 4096; }

const char* OllamaProvider::keepAliveValue() { return "30m"; }

juce::String OllamaProvider::describeTimings(const juce::var& response) {
    if (!response.hasProperty("prompt_eval_duration") && !response.hasProperty("eval_duration"))
        return {};
    auto seconds = [&response](const char* key) {
        return juce::String(static_cast<double>(response.getProperty(key, 0)) / 1.0e9, 1) + " s";
    };
    return "prompt_eval " + seconds("prompt_eval_duration") + ", eval " + seconds("eval_duration");
}

// Ollama reports durations in nanoseconds. The counts are what the harness compares across runs: wall time on a busy
// machine swings two to three times for the same answer, the token counts do not.
AIProvider::AIResponse::Usage OllamaProvider::usageFrom(const juce::var& response) {
    AIResponse::Usage usage;
    if (!response.isObject())
        return usage;
    if (response.hasProperty("prompt_eval_count"))
        usage.promptTokens = static_cast<int>(response.getProperty("prompt_eval_count", -1));
    if (response.hasProperty("eval_count"))
        usage.answerTokens = static_cast<int>(response.getProperty("eval_count", -1));
    usage.promptSeconds = static_cast<double>(response.getProperty("prompt_eval_duration", 0)) / 1.0e9;
    usage.answerSeconds = static_cast<double>(response.getProperty("eval_duration", 0)) / 1.0e9;
    return usage;
}

void OllamaProvider::setRequestTimeoutMs(int timeoutMs) { requestTimeoutMs = timeoutMs; }
int OllamaProvider::getRequestTimeoutMs() const { return requestTimeoutMs; }

void OllamaProvider::fetchAvailableModels(std::function<void(const juce::StringArray& models, bool success)> callback) {
    // Run on a separate thread to avoid blocking the caller (the message thread).
    //
    // CRITICAL: we must NOT join() on the caller's thread. The old code joined the
    // previous discovery thread here, which blocked the UI for up to the connection
    // timeout (was 120s) when Ollama was unreachable. Instead we guard with an
    // atomic in-flight flag: if a discovery is already running, this call returns
    // immediately (and reports failure asynchronously) without ever blocking.
    bool expected = false;
    if (!discoveryInFlight.compare_exchange_strong(expected, true)) {
        // A discovery worker is already running. Do not block the caller and do not
        // launch a second worker. Report "no result yet" asynchronously so callers
        // relying on the callback still get one without us touching the UI synchronously.
        if (callback) {
            if (isTestMode) {
                callback(juce::StringArray{}, false);
            } else {
                juce::MessageManager::callAsync([callback]() { callback(juce::StringArray{}, false); });
            }
        }
        return;
    }

    // No worker was in flight. A previous worker may have finished but not yet been
    // joined; joining a finished thread returns immediately (no blocking). We only
    // ever reach here when discoveryInFlight just transitioned false->true, so there
    // is no concurrent worker to wait on.
    if (discoveryThread.joinable())
        discoveryThread.join();

    discoveryThread = std::thread([this, callback]() {
        // Clear the in-flight flag when this worker exits, no matter which path it
        // takes, so a subsequent fetch can run.
        struct InFlightGuard {
            std::atomic<bool>& flag;
            ~InFlightGuard() { flag.store(false); }
        } inFlightGuard{discoveryInFlight};

        DBG("AI Discovery STARTED: " + ollamaHost + "/api/tags");
        juce::URL url(ollamaHost + "/api/tags");
        juce::StringArray models;
        bool success = false;

        // Model discovery is not cancellable (bounded by its own 4 s connection timeout and with
        // no user-visible Cancel), so it publishes nothing.
        if (auto stream = createStream(
                url,
                juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress).withConnectionTimeoutMs(4000),
                [](juce::InputStream*) {})) {
            juce::String responseText = stream->readEntireStreamAsString();
            // DBG("AI Discovery Response (before JSON parse): [" + responseText + "]"); // Potentially expensive
            // DBG("AI Discovery Response: " + responseText); // Redundant

            juce::var jsonResponse = juce::JSON::parse(responseText);

            DBG("AI Discovery Debug: jsonResponse.isObject() = " +
                juce::String(jsonResponse.isObject() ? "true" : "false"));
            if (jsonResponse.isObject()) {
                DBG("AI Discovery Debug: hasProperty(\"models\") = " +
                    juce::String(jsonResponse.getDynamicObject()->hasProperty("models") ? "true" : "false"));
                if (jsonResponse.getDynamicObject()->hasProperty("models")) {
                    auto modelsArray = jsonResponse["models"];
                    DBG("AI Discovery Debug: modelsArray.isArray() = " +
                        juce::String(modelsArray.isArray() ? "true" : "false"));
                    if (modelsArray.isArray()) {
                        for (int i = 0; i < modelsArray.size(); ++i) {
                            models.add(modelsArray[i]["name"].toString());
                        }
                        success = true;
                        DBG("AI Discovery: Found " + juce::String(models.size()) + " " +
                            (models.size() == 1 ? "model" : "models"));
                    } else {
                        DBG("AI Discovery Error: 'models' property is not an array");
                    }
                } else {
                    DBG("AI Discovery Error: JSON response does not have 'models' property");
                }
            } else {
                DBG("AI Discovery Error: JSON response is not an object");
            }
        } else {
            DBG("AI Discovery Error: Failed to open input stream for " + url.toString(true));
        }

        if (isTestMode) {
            if (callback)
                callback(models, success);
        } else {
            juce::MessageManager::callAsync([callback, models, success]() {
                if (callback)
                    callback(models, success);
            });
        }
    });
}

void OllamaProvider::run() {
    // The worker parks on an empty queue instead of exiting. Exiting on drain was the
    // request-loss race: run() would break out while isThreadRunning() still reported
    // true, so sendPrompt() skipped startThread() and the request sat in the queue
    // forever with no callback. The only way out of this loop now is threadShouldExit().
    {
        const juce::ScopedLock sl(queueLock);
        workerState = WorkerState::running;
    }

    for (;;) {
        Request currentRequest;
        bool haveRequest = false;

        {
            const juce::ScopedLock sl(queueLock);

            if (threadShouldExit())
                break; // leave the queue intact; failAllPending() below reports it

            if (!pendingRequests.empty()) {
                currentRequest = pendingRequests.front();
                pendingRequests.erase(pendingRequests.begin());
                haveRequest = true;
            }
        }

        if (haveRequest) {
            processRequest(currentRequest);
            continue;
        }

        wait(kIdleWaitMs);
    }

    // Retire: hand the queue back and fail anything still in it, atomically, so no
    // request can slip in behind us unnoticed.
    failAllPending(AIErrorKind::Cancelled, kShuttingDownMessage);
}

void OllamaProvider::processRequest(const Request& req) {
    // Delivers a success/error through the same test-mode-aware channel used by every
    // exit path below, so the fail-fast path and the network paths stay identical.
    auto deliverSuccess = [this, &req](const juce::String& responseText, const AIResponse::Usage& usage = {}) {
        deliverResult(req, responseText, /*forceSynchronous=*/false, usage);
    };
    auto deliverErr = [this, &req](AIErrorKind kind, const juce::String& message, int retryAfterSeconds = 0) {
        deliverError(req, kind, message, retryAfterSeconds, /*forceSynchronous=*/false);
    };

    // Fail fast: never hit the network with an empty model. Ollama rejects such requests
    // with HTTP 400 "model is required", which previously surfaced as a misleading
    // "Could not connect to Ollama" error even when the server was reachable. This is a
    // client-side precondition, so it maps to Schema rather than Network.
    if (currentModel.isEmpty()) {
        deliverErr(AIErrorKind::Schema,
                   "Error: No Ollama model selected. Check that Ollama is running and that a model is available "
                   "(ollama list).");
        return;
    }

    auto wasCancelled = [&req] { return req.state != nullptr && req.state->cancelled.load(); };

    // Cancelled while it sat in the queue, or during the handoff to this thread. Bail before
    // opening a connection — the whole point is not to spend money on abandoned work.
    if (wasCancelled()) {
        deliverErr(AIErrorKind::Cancelled, kCancelledMessage);
        return;
    }

    juce::URL url(ollamaHost + "/api/chat");

    // Build JSON body
    juce::DynamicObject::Ptr body = new juce::DynamicObject();
    body->setProperty("model", currentModel);
    // An edit plan streams so a runaway answer (blank space until the token cap) can be cut off early; every other
    // request waits for one complete reply.
    const bool capAnswer = isEditPlanSchema(req.responseSchema);
    body->setProperty("stream", capAnswer);
    body->setProperty("keep_alive", keepAliveValue());

    juce::Array<juce::var> messages;
    for (const auto& msg : req.conversation) {
        juce::DynamicObject::Ptr m = new juce::DynamicObject();
        m->setProperty("role", msg.role);
        m->setProperty("content", msg.content);
        messages.add(juce::var(m.get()));
    }
    body->setProperty("messages", messages);

    // The grammar's `params` keys are the real parameter ids: an open key is any string, which a small model fills with
    // fused quotes and invented names (docs/ai/structured-output.md).
    const juce::var responseSchema =
        req.responseSchema.isVoid() ? req.responseSchema : AIStateMapper::withClosedParamKeys(req.responseSchema);
    if (!responseSchema.isVoid())
        body->setProperty("format", responseSchema);

    // Opt-in reproducibility/experiment knobs — omitted entirely when unset, which is
    // exactly today's request shape, so no production caller is affected.
    if (samplingOptions.think.has_value())
        body->setProperty("think", *samplingOptions.think);
    size_t promptChars = 0;
    for (const auto& msg : req.conversation)
        promptChars += static_cast<size_t>(msg.content.length());
    if (!responseSchema.isVoid())
        promptChars += static_cast<size_t>(juce::JSON::toString(responseSchema, true).length());
    const int contextLength = contextLengthFor(promptChars);
    if (contextLength > 0 || capAnswer || samplingOptions.temperature.has_value() || samplingOptions.seed.has_value()) {
        juce::DynamicObject::Ptr options = new juce::DynamicObject();
        if (capAnswer)
            options->setProperty("num_predict", editPlanTokenLimit());
        if (contextLength > 0)
            options->setProperty("num_ctx", contextLength);
        if (samplingOptions.temperature.has_value())
            options->setProperty("temperature", *samplingOptions.temperature);
        if (samplingOptions.seed.has_value())
            options->setProperty("seed", *samplingOptions.seed);
        body->setProperty("options", juce::var(options.get()));
    }

    juce::String jsonString = juce::JSON::toString(juce::var(body.get()));

    int httpStatus = 0;
    juce::StringPairArray responseHeaders;

    // Declared before the guard below so it is destroyed AFTER it: the guard must have already
    // cleared activeStream by the time the stream itself goes away, or cancel() could reach a
    // destroyed object.
    std::unique_ptr<juce::InputStream> stream;

    // Retracts the published pointer however this scope is left. Every store and load of
    // activeStream is under streamLock, which is the only thing standing between cancel() and a
    // dangling pointer. streamLock is never held while taking queueLock, so the two cannot
    // deadlock against each other.
    struct ScopedActiveStream {
        RequestState* state;
        ~ScopedActiveStream() {
            if (state == nullptr)
                return;
            const juce::ScopedLock sl(state->streamLock);
            state->activeStream = nullptr;
        }
    };

    ScopedActiveStream activeStreamScope{req.state.get()};

    // Handed to the factory, which calls it as soon as the stream exists and before it blocks —
    // see StreamPublisher for why publishing has to happen that early.
    auto publish = [&req](juce::InputStream* published) {
        if (req.state == nullptr)
            return;

        {
            const juce::ScopedLock sl(req.state->streamLock);
            req.state->activeStream = published;
        }

        // A cancel() that arrived before this point found nothing to abort, so apply it now that
        // the stream is visible. Without this, such a request would run to completion.
        if (published != nullptr && req.state->cancelled.load())
            abortStream(*published);
    };

    stream = createStream(url.withPOSTData(jsonString),
                          juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inPostData)
                              .withConnectionTimeoutMs(requestTimeoutMs)
                              .withStatusCode(&httpStatus)
                              .withResponseHeaders(&responseHeaders),
                          publish);

    // Checked before the HTTP-status branches below: an aborted connect or read looks exactly like
    // a network failure from here, and reporting a cancellation the user asked for as an error
    // they might try to debug would be actively misleading.
    if (wasCancelled()) {
        deliverErr(AIErrorKind::Cancelled, kCancelledMessage);
        return;
    }

    // httpStatus is populated by the pointer above as soon as HTTP response headers are
    // received, independent of whether createStream() went on to hand back a stream — so
    // an explicit error status always takes priority over inspecting (or the absence of)
    // a body.
    if (httpStatus == 401 || httpStatus == 403) {
        deliverErr(AIErrorKind::Auth, "Error: Ollama at " + ollamaHost +
                                          " rejected the request as unauthorized (HTTP " + juce::String(httpStatus) +
                                          ").");
        return;
    }

    if (httpStatus == 429) {
        int retryAfterSeconds = responseHeaders.getValue("Retry-After", "").getIntValue();
        deliverErr(AIErrorKind::RateLimit, "Error: Ollama at " + ollamaHost + " rate-limited the request (HTTP 429).",
                   retryAfterSeconds);
        return;
    }

    if (httpStatus == 402) {
        deliverErr(AIErrorKind::Quota, "Error: Ollama at " + ollamaHost + " reported insufficient quota (HTTP 402).");
        return;
    }

    if (httpStatus != 0 && (httpStatus < 200 || httpStatus >= 300)) {
        deliverErr(AIErrorKind::Server,
                   "Error: Ollama at " + ollamaHost + " rejected the request (HTTP " + juce::String(httpStatus) + ").");
        return;
    }

    if (stream == nullptr) {
        deliverErr(AIErrorKind::Network, "Error: Could not connect to Ollama at " + ollamaHost);
        return;
    }

    const auto answer = readChatAnswer(*stream, wasCancelled);

    // A cancel that landed while we were reading: throw away whatever partial text came back.
    if (answer.outcome == ChatAnswer::Outcome::cancelled || wasCancelled()) {
        deliverErr(AIErrorKind::Cancelled, kCancelledMessage);
        return;
    }

    if (answer.outcome == ChatAnswer::Outcome::blankRunaway) {
        deliverErr(AIErrorKind::Schema, "Error: Ollama at " + ollamaHost +
                                            " stopped the answer: the model started writing only blank space.");
        return;
    }

    if (const auto timings = describeTimings(answer.last); timings.isNotEmpty())
        DBG("Ollama timings: " + timings);
    if (answer.outcome == ChatAnswer::Outcome::complete) {
        deliverSuccess(answer.content, usageFrom(answer.last));
        return;
    }

    deliverErr(AIErrorKind::Schema, "Error: Ollama at " + ollamaHost + " returned an unparseable response.");
}

} // namespace synth