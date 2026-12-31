// Service routes outside /v1/capability/ and the streamed build: the URL and body, lines cut from chunked reads and
// delivered in order, a stream that ends early, cancellation, and the status and code a failure carries.
#include "RemoteProviderTestFixture.h"

namespace {

using Chunker = std::function<void(const char*, std::size_t)>;

synth::RemoteProvider::StreamPerformer streamingChunks(std::vector<std::string> chunks,
                                                       juce::String* capturedUrl = nullptr,
                                                       juce::String* capturedBody = nullptr) {
    return [chunks, capturedUrl, capturedBody](const juce::String& url, const juce::StringPairArray&,
                                               const juce::String& body, int, const std::atomic<bool>&,
                                               const Chunker& onBody) {
        if (capturedUrl != nullptr)
            *capturedUrl = url;
        if (capturedBody != nullptr)
            *capturedBody = body;
        for (const auto& chunk : chunks)
            onBody(chunk.data(), chunk.size());
        return synth::RemoteProvider::HttpResult{200, {}, {}, false, false, {}};
    };
}

juce::var songBody() {
    juce::DynamicObject::Ptr body = new juce::DynamicObject();
    body->setProperty("stepsVersion", 1);
    body->setProperty("token", "abc.def");
    return juce::var(body.get());
}

} // namespace

TEST_F(RemoteProviderTest, ARouteRequestPostsToTheRouteWithProductNameAndReturnsData) {
    juce::String capturedUrl, capturedBody;
    auto performer = [&](const juce::String& url, const juce::StringPairArray&, const juce::String& body, int,
                         const std::atomic<bool>&) {
        capturedUrl = url;
        capturedBody = body;
        return makeSuccess(R"({"data":{"token":"t"}})");
    };
    synth::RemoteProvider provider{kMockHost, performer};
    provider.setTestMode(true);

    MockPromptCallback callback;
    provider.sendRouteRequest("/v1/song/plan", songBody(),
                              [&callback](const synth::AIProvider::AIResponse& r) { callback(r); });
    const auto result = callback.getResult();
    provider.stopThread(5000);

    ASSERT_TRUE(result.success);
    EXPECT_EQ(capturedUrl, kMockHost + "/v1/song/plan");
    EXPECT_EQ(juce::JSON::parse(capturedBody)["productName"].toString(), juce::String(synth::branding::kProductName));
    EXPECT_EQ(juce::JSON::parse(capturedBody)["token"].toString(), juce::String("abc.def"));
    EXPECT_EQ(juce::JSON::parse(result.content)["token"].toString(), juce::String("t"));
}

TEST_F(RemoteProviderTest, ARouteWithoutALeadingSlashOrAnObjectBodyFailsFastWithNoRequest) {
    int calls = 0;
    auto performer = [&](const juce::String&, const juce::StringPairArray&, const juce::String&, int,
                         const std::atomic<bool>&) {
        ++calls;
        return makeSuccess("{}");
    };
    synth::RemoteProvider provider{kMockHost, performer};
    provider.setTestMode(true);

    MockPromptCallback first, second;
    provider.sendRouteRequest("v1/song/plan", songBody(), [&](const synth::AIProvider::AIResponse& r) { first(r); });
    provider.sendRouteRequest("/v1/song/plan", juce::var("text"),
                              [&](const synth::AIProvider::AIResponse& r) { second(r); });
    EXPECT_EQ(first.getResult().error.kind, synth::AIProvider::AIErrorKind::Schema);
    EXPECT_EQ(second.getResult().error.kind, synth::AIProvider::AIErrorKind::Schema);
    EXPECT_EQ(calls, 0);
}

TEST_F(RemoteProviderTest, AStreamedRouteDeliversLinesCutAcrossReadsInOrderThenFinishesOnce) {
    juce::String url;
    synth::RemoteProvider provider{kMockHost, nullptr, "",
                                   streamingChunks({"{\"type\":\"ping\"}\n{\"type\":\"st", "ep\"}\n", "tail"}, &url)};
    provider.setTestMode(true);

    std::vector<juce::String> lines;
    int finished = 0;
    bool finishedOk = false;
    MockPromptCallback done;
    provider.streamRouteRequest(
        "/v1/song/build", songBody(), [&](const juce::String& line) { lines.push_back(line); },
        [&](const synth::AIProvider::AIResponse& r) {
            ++finished;
            finishedOk = r.success;
            done(r);
        });
    done.getResult();
    provider.stopThread(5000);

    EXPECT_EQ(url, kMockHost + "/v1/song/build");
    ASSERT_EQ(lines.size(), 3u);
    EXPECT_EQ(lines[0], juce::String(R"({"type":"ping"})"));
    EXPECT_EQ(lines[1], juce::String(R"({"type":"step"})"));
    EXPECT_EQ(lines[2], juce::String("tail")) << "a last line without a newline is still delivered";
    EXPECT_EQ(finished, 1);
    EXPECT_TRUE(finishedOk);
}

TEST_F(RemoteProviderTest, AStreamedRouteWithoutAStreamTransportStillReadsLinesFromThePlainOne) {
    auto performer = [](const juce::String&, const juce::StringPairArray&, const juce::String&, int,
                        const std::atomic<bool>&) { return makeSuccess("{\"type\":\"ping\"}\n{\"type\":\"ping\"}\n"); };
    synth::RemoteProvider provider{kMockHost, performer};
    provider.setTestMode(true);

    int lines = 0;
    MockPromptCallback done;
    provider.streamRouteRequest(
        "/v1/song/build", songBody(), [&](const juce::String&) { ++lines; },
        [&](const synth::AIProvider::AIResponse& r) { done(r); });
    EXPECT_TRUE(done.getResult().success);
    provider.stopThread(5000);
    EXPECT_EQ(lines, 2);
}

TEST_F(RemoteProviderTest, AFailedStreamReportsTheStatusAndTheServerCode) {
    auto streamer = [](const juce::String&, const juce::StringPairArray&, const juce::String&, int,
                       const std::atomic<bool>&, const Chunker&) {
        return makeStatus(400, R"({"error":{"code":"PLAN_EXPIRED","message":"That plan has expired."}})");
    };
    synth::RemoteProvider provider{kMockHost, nullptr, "", streamer};
    provider.setTestMode(true);

    MockPromptCallback done;
    provider.streamRouteRequest("/v1/song/build", songBody(), nullptr,
                                [&](const synth::AIProvider::AIResponse& r) { done(r); });
    const auto result = done.getResult();
    provider.stopThread(5000);

    EXPECT_FALSE(result.success);
    EXPECT_EQ(result.error.httpStatus, 400);
    EXPECT_EQ(result.error.code, juce::String("PLAN_EXPIRED"));
    EXPECT_TRUE(result.error.message.contains("That plan has expired.")) << result.error.message;
}

TEST_F(RemoteProviderTest, AnExhaustedQuotaOnBuildIsTheQuotaKind) {
    auto streamer = [](const juce::String&, const juce::StringPairArray&, const juce::String&, int,
                       const std::atomic<bool>&, const Chunker&) {
        return makeStatus(429, R"({"error":{"code":"QUOTA_EXCEEDED","message":"You have used all your requests."}})");
    };
    synth::RemoteProvider provider{kMockHost, nullptr, "", streamer};
    provider.setTestMode(true);

    MockPromptCallback done;
    provider.streamRouteRequest("/v1/song/build", songBody(), nullptr,
                                [&](const synth::AIProvider::AIResponse& r) { done(r); });
    const auto result = done.getResult();
    provider.stopThread(5000);
    EXPECT_EQ(result.error.kind, synth::AIProvider::AIErrorKind::Quota);
    EXPECT_EQ(result.error.code, juce::String("QUOTA_EXCEEDED"));
}

TEST_F(RemoteProviderTest, APlanRequestToAServerWithoutTheRouteCarriesThe404) {
    auto performer = [](const juce::String&, const juce::StringPairArray&, const juce::String&, int,
                        const std::atomic<bool>&) { return makeStatus(404, "{}"); };
    synth::RemoteProvider provider{kMockHost, performer};
    provider.setTestMode(true);

    MockPromptCallback callback;
    provider.sendRouteRequest("/v1/song/plan", songBody(),
                              [&](const synth::AIProvider::AIResponse& r) { callback(r); });
    const auto result = callback.getResult();
    provider.stopThread(5000);
    EXPECT_EQ(result.error.httpStatus, 404);
    EXPECT_EQ(result.error.kind, synth::AIProvider::AIErrorKind::Schema);
}

TEST_F(RemoteProviderTest, CancellingAStreamStopsLinesAndFinishesWithCancelled) {
    std::atomic<bool> inStream{false};
    auto streamer = [&](const juce::String&, const juce::StringPairArray&, const juce::String&, int,
                        const std::atomic<bool>& cancelled, const Chunker& onBody) {
        const std::string first = "{\"type\":\"ping\"}\n";
        onBody(first.data(), first.size());
        inStream = true;
        const auto until = juce::Time::getMillisecondCounter() + 5000;
        while (!cancelled.load() && juce::Time::getMillisecondCounter() < until)
            juce::Thread::sleep(2);
        synth::RemoteProvider::HttpResult aborted;
        aborted.transportFailed = true;
        return aborted;
    };
    synth::RemoteProvider provider{kMockHost, nullptr, "", streamer};
    provider.setTestMode(true);

    std::atomic<int> lines{0};
    MockPromptCallback done;
    const auto id = provider.streamRouteRequest(
        "/v1/song/build", songBody(), [&](const juce::String&) { ++lines; },
        [&](const synth::AIProvider::AIResponse& r) { done(r); });
    while (!inStream.load())
        juce::Thread::sleep(2);
    provider.cancel(id);
    const auto result = done.getResult();
    provider.stopThread(5000);

    EXPECT_EQ(result.error.kind, synth::AIProvider::AIErrorKind::Cancelled);
    EXPECT_EQ(lines.load(), 1);
}

namespace {

// A build that streams one line and then stays open until it is cancelled, beside a change stream that does the same.
struct OpenStreams {
    synth::RemoteProvider::StreamPerformer performer() {
        return [this](const juce::String& url, const juce::StringPairArray&, const juce::String&, int,
                      const std::atomic<bool>& cancelled, const Chunker& onBody) {
            const std::string first = "{\"type\":\"ping\"}\n";
            onBody(first.data(), first.size());
            const bool change = url.contains("/change");
            (change ? changeOpen : buildOpen) = true;
            const auto until = juce::Time::getMillisecondCounter() + 5000;
            while (!cancelled.load() && !(change ? endChange : endBuild).load() &&
                   juce::Time::getMillisecondCounter() < until)
                juce::Thread::sleep(2);
            synth::RemoteProvider::HttpResult result;
            result.transportFailed = cancelled.load();
            result.httpStatus = 200;
            return result;
        };
    }
    static void waitFor(const std::atomic<bool>& flag) {
        const auto until = juce::Time::getMillisecondCounter() + 5000;
        while (!flag.load() && juce::Time::getMillisecondCounter() < until)
            juce::Thread::sleep(2);
        ASSERT_TRUE(flag.load());
    }
    std::atomic<bool> buildOpen{false}, changeOpen{false}, endBuild{false}, endChange{false};
};

} // namespace

TEST_F(RemoteProviderTest, AChangeIsAnsweredAndBuiltWhileTheBuildStillStreams) {
    OpenStreams streams;
    juce::String planUrl;
    auto plain = [&](const juce::String& url, const juce::StringPairArray&, const juce::String&, int,
                     const std::atomic<bool>&) {
        planUrl = url;
        return makeSuccess(R"({"data":{"changesNothing":true}})");
    };
    synth::RemoteProvider provider{kMockHost, plain, "", streams.performer()};
    provider.setTestMode(true);

    MockPromptCallback build, change, changeBuild;
    CallbackLatch buildEnded;
    provider.streamRouteRequest("/v1/song/build", songBody(), nullptr, [&](const synth::AIProvider::AIResponse& r) {
        buildEnded.fire();
        build(r);
    });
    streams.waitFor(streams.buildOpen);

    provider.sendRouteRequest("/v1/song/change", songBody(),
                              [&](const synth::AIProvider::AIResponse& r) { change(r); });
    EXPECT_TRUE(change.getResult().success);
    EXPECT_EQ(planUrl, kMockHost + "/v1/song/change");

    provider.streamRouteRequest("/v1/song/change/build", songBody(), nullptr,
                                [&](const synth::AIProvider::AIResponse& r) { changeBuild(r); });
    streams.waitFor(streams.changeOpen);
    EXPECT_FALSE(buildEnded.hasFired()) << "the first stream stays open while the change builds";

    streams.endChange = true;
    EXPECT_TRUE(changeBuild.getResult().success);
    EXPECT_FALSE(buildEnded.hasFired());
    streams.endBuild = true;
    EXPECT_TRUE(build.getResult().success);
}

TEST_F(RemoteProviderTest, CancellingAChangeLeavesTheBuildRunning) {
    OpenStreams streams;
    synth::RemoteProvider provider{kMockHost, nullptr, "", streams.performer()};
    provider.setTestMode(true);

    MockPromptCallback build, change;
    CallbackLatch buildEnded;
    provider.streamRouteRequest("/v1/song/build", songBody(), nullptr, [&](const synth::AIProvider::AIResponse& r) {
        buildEnded.fire();
        build(r);
    });
    const auto changeId = provider.streamRouteRequest("/v1/song/change/build", songBody(), nullptr,
                                                      [&](const synth::AIProvider::AIResponse& r) { change(r); });
    streams.waitFor(streams.buildOpen);
    streams.waitFor(streams.changeOpen);
    provider.cancel(changeId);
    EXPECT_EQ(change.getResult().error.kind, synth::AIProvider::AIErrorKind::Cancelled);
    EXPECT_FALSE(buildEnded.hasFired());
    streams.endBuild = true;
    EXPECT_TRUE(build.getResult().success);
}

TEST_F(RemoteProviderTest, DestroyingTheProviderDuringAChangeAnswersBothAndDoesNotBlock) {
    OpenStreams streams;
    std::atomic<int> answered{0};
    double tookMs = 0.0;
    {
        auto provider = std::make_unique<synth::RemoteProvider>(kMockHost, synth::RemoteProvider::HttpPerformer{}, "",
                                                                streams.performer());
        provider->setTestMode(true);
        for (const char* route : {"/v1/song/build", "/v1/song/change/build"})
            provider->streamRouteRequest(route, songBody(), nullptr, [&](const synth::AIProvider::AIResponse& r) {
                EXPECT_EQ(r.error.kind, synth::AIProvider::AIErrorKind::Cancelled);
                ++answered;
            });
        streams.waitFor(streams.buildOpen);
        streams.waitFor(streams.changeOpen);
        const auto from = juce::Time::getMillisecondCounterHiRes();
        provider.reset();
        tookMs = juce::Time::getMillisecondCounterHiRes() - from;
    }
    EXPECT_EQ(answered.load(), 2);
    EXPECT_LT(tookMs, 1500.0) << "a quit during a change must not wait for the streams to end by themselves";
}

// The queue's worker is held by the build being cancelled, so a cancel must not wait behind it; and a change's cancel
// and its song's run at once, since the server waits only seconds for the second before it settles the price.
TEST_F(RemoteProviderTest, TwoCancelsRunAtOnceBesideTheStreamsAndSurviveTheirClose) {
    OpenStreams streams;
    std::atomic<int> entered{0};
    std::atomic<bool> release{false};
    auto plain = [&](const juce::String& url, const juce::StringPairArray&, const juce::String&, int,
                     const std::atomic<bool>& cancelled) {
        EXPECT_EQ(url, kMockHost + "/v1/song/build/cancel");
        ++entered;
        const auto until = juce::Time::getMillisecondCounter() + 5000;
        while (!release.load() && !cancelled.load() && juce::Time::getMillisecondCounter() < until)
            juce::Thread::sleep(2);
        return makeSuccess(R"({"data":{"charged":2}})");
    };
    synth::RemoteProvider provider{kMockHost, plain, "", streams.performer()};
    provider.setTestMode(true);

    MockPromptCallback build, change, cancelChange, cancelBuild;
    const auto buildId = provider.streamRouteRequest("/v1/song/build", songBody(), nullptr,
                                                     [&](const synth::AIProvider::AIResponse& r) { build(r); });
    streams.waitFor(streams.buildOpen);
    const auto changeId = provider.streamRouteRequest("/v1/song/change/build", songBody(), nullptr,
                                                      [&](const synth::AIProvider::AIResponse& r) { change(r); });
    streams.waitFor(streams.changeOpen);

    provider.sendRouteRequest("/v1/song/build/cancel", songBody(),
                              [&](const synth::AIProvider::AIResponse& r) { cancelChange(r); });
    provider.cancel(changeId);
    provider.sendRouteRequest("/v1/song/build/cancel", songBody(),
                              [&](const synth::AIProvider::AIResponse& r) { cancelBuild(r); });
    provider.cancel(buildId);
    const auto until = juce::Time::getMillisecondCounter() + 5000;
    while (entered.load() < 2 && juce::Time::getMillisecondCounter() < until)
        juce::Thread::sleep(2);
    EXPECT_EQ(entered.load(), 2) << "both are on the wire before either is answered";
    EXPECT_EQ(change.getResult().error.kind, synth::AIProvider::AIErrorKind::Cancelled);
    EXPECT_EQ(build.getResult().error.kind, synth::AIProvider::AIErrorKind::Cancelled);
    release = true;

    for (auto* cancel : {&cancelChange, &cancelBuild}) {
        const auto result = cancel->getResult();
        EXPECT_TRUE(result.success);
        EXPECT_EQ((int)juce::JSON::parse(result.content)["charged"], 2);
    }
}
