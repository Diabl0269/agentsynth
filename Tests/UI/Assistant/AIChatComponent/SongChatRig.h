#pragma once

// A chat on a scripted hosted provider with a timeline, shared by the song and notice tests.
#include "../../../AI/AIIntegrationService/PlanFakeHost.h"
#include "../../../TestWait.h"
#include "AIChatComponentTestFixture.h"
#include "UI/Assistant/AIChatComponent/BuildStepsCard.h"
#include "UI/Assistant/AIChatComponent/SongPlanCard.h"

namespace song_chat_rig {

inline const char* kPlanData = R"({"plan":{"title":"Dark drum and bass","bpm":174,"key":"A minor","special":"",
    "sections":[{"name":"Intro","bars":16,"energy":1,"chords":"Am","description":"pad"},
                {"name":"Drop","bars":32,"energy":5,"chords":"Am","description":"full"}],
    "tracks":[{"name":"Kit","role":"drums","instrument":"Drum Kit","sound":"x","sections":["Intro","Drop"]}],"lanes":[]},
    "price":{"units":5,"estimatedUsd":0.02},"steps":[{"id":"track:Kit","kind":"track","label":"Kit sound"}],"token":"tok"})";

inline const char* kRePlanData = R"({"plan":{"title":"Dark drum and bass","bpm":174,"key":"A minor","special":"",
    "sections":[{"name":"Intro","bars":16,"energy":1,"chords":"Am","description":"pad"},
                {"name":"Drop","bars":64,"energy":5,"chords":"Am","description":"full"}],
    "tracks":[{"name":"Kit","role":"drums","instrument":"Drum Kit","sound":"x","sections":["Intro","Drop"]}],"lanes":[]},
    "price":{"units":8,"estimatedUsd":0.03},"steps":[{"id":"track:Kit","kind":"track","label":"Kit sound"}],"token":"tok2"})";

inline const char* kEnvelope = R"({"mode":"merge","nodes":[{"id":1,"type":"Oscillator"},{"id":2,"type":"Audio Output"}],
    "connections":[{"src":1,"srcPort":0,"dst":2,"dstPort":0}]})";

class SongProvider : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "SongProvider"; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> cb) override { cb({}, true); }
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        return {};
    }
    RequestId sendCapabilityRequest(const juce::String& capability, const juce::var& body,
                                    CompletionCallback cb) override {
        capabilityCalls.push_back(capability);
        capabilityPrompts.add(body["userPrompt"].toString());
        AIResponse response;
        response.success = failure.kind == AIErrorKind::None;
        response.content = capabilityContent;
        response.error = failure;
        if (holdCapability) {
            heldCapability = std::move(cb);
            return {8};
        }
        cb(response);
        return {};
    }
    RequestId sendRouteRequest(const juce::String& route, const juce::var& body, CompletionCallback cb) override {
        routes.push_back(route);
        if (route == "/v1/song/change")
            return answerChange(body, std::move(cb));
        if (route == "/v1/song/build/cancel") {
            cancelBodies.push_back(body);
            heldCancels.push_back(std::move(cb));
            return {static_cast<uint64_t>(100 + heldCancels.size())};
        }
        planBodies.push_back(body);
        if (holdPlans) { // the network is slow: the answer arrives when the test says
            heldPlan = std::move(cb);
            return {7};
        }
        AIResponse response;
        if (failure.kind != AIErrorKind::None) {
            response.error = failure;
        } else if (planStatus == 200) {
            response.success = true;
            response.content = planAnswers.empty() ? kPlanData : planAnswers.front();
            if (!planAnswers.empty())
                planAnswers.erase(planAnswers.begin());
        } else {
            response.error.kind = AIErrorKind::Schema;
            response.error.httpStatus = planStatus;
            response.error.message = "Error: nope";
        }
        cb(response);
        return {7};
    }
    RequestId streamRouteRequest(const juce::String& route, const juce::var& body, StreamLineCallback onLine,
                                 CompletionCallback onFinished) override {
        routes.push_back(route);
        if (route == "/v1/song/change/build") {
            changes.push_back(std::make_shared<ChangeStream>(
                ChangeStream{kFirstChangeStream + changes.size(), body, std::move(onLine), std::move(onFinished)}));
            return {changes.back()->id};
        }
        buildBody = body;
        this->onLine = std::move(onLine);
        this->onFinished = std::move(onFinished);
        return {9};
    }
    void cancel(RequestId id) override {
        cancelled.push_back(id.value);
        if (id.value == kChangeRequest)
            cancelCallback(heldChange);
        for (const auto& change : changes)
            if (change->id == id.value)
                cancelCallback(change->onFinished);
        if (id.value == 9 && onFinished && holdCancelAnswer) {
            lateFinished = std::move(onFinished);
            onFinished = nullptr;
        } else if (id.value == 9 && onFinished) {
            AIResponse response;
            response.error.kind = AIErrorKind::Cancelled;
            auto cb = std::move(onFinished);
            onFinished = nullptr;
            cb(response);
        }
    }
    void setModel(const juce::String&) override {}
    juce::String getCurrentModel() const override { return {}; }
    void setRequestTimeoutMs(int) override {}
    int getRequestTimeoutMs() const override { return 240000; }
    bool isHosted() const override { return hosted; }

    // A cancelled stream says nothing more, as over the network.
    void line(const juce::String& json) {
        if (onFinished)
            onLine(json);
    }
    void end(bool ok = true) {
        synth::AIProvider::AIResponse response;
        response.success = ok;
        if (auto cb = std::exchange(onFinished, nullptr))
            cb(response);
    }

    // A change to a song that builds: its question, and its own stream beside the first one.
    static constexpr uint64_t kChangeRequest = 11, kFirstChangeStream = 20;
    struct ChangeStream {
        uint64_t id = 0;
        juce::var body;
        StreamLineCallback onLine;
        CompletionCallback onFinished;
        void line(const juce::String& json) {
            if (onFinished)
                onLine(json);
        }
        void end(bool ok = true, int httpStatus = 0, const juce::String& code = {}) {
            AIResponse response;
            response.success = ok;
            if (!ok)
                response.error.kind = AIErrorKind::Server;
            response.error.httpStatus = httpStatus;
            response.error.code = code;
            if (auto cb = std::exchange(onFinished, nullptr))
                cb(response);
        }
    };
    std::vector<std::shared_ptr<ChangeStream>> changes;
    std::vector<juce::var> changeBodies;
    juce::String changeAnswer;
    AIError changeFailure; // set a kind and the question is refused with it
    bool holdChange = false;
    CompletionCallback heldChange;

    // Each cancel the app sends waits for the test to answer it, as the server's answer comes seconds later.
    std::vector<juce::var> cancelBodies;
    std::vector<CompletionCallback> heldCancels;
    void answerCancel(size_t n, const juce::String& data, int httpStatus = 0) {
        AIResponse response;
        response.success = httpStatus == 0;
        response.content = data;
        if (!response.success)
            response.error.kind = AIErrorKind::Schema;
        response.error.httpStatus = httpStatus;
        ASSERT_LT(n, heldCancels.size());
        if (auto cb = std::exchange(heldCancels[n], nullptr))
            cb(response);
    }
    juce::StringArray cancelledBuildIds() const {
        juce::StringArray ids;
        for (const auto& body : cancelBodies)
            ids.add(body["buildId"].toString());
        return ids;
    }

    bool hosted = true;
    AIError failure; // set a kind and every request fails with it
    // A plan the preview accepts: a refused plan is asked for a second time, which these tests do not count on.
    juce::String capabilityContent = R"({"nodes":[{"id":1,"type":"Oscillator"},{"id":2,"type":"Audio Output"}],)"
                                     R"("connections":[{"src":1,"srcPort":0,"dst":2,"dstPort":0}]})";
    bool holdCapability = false;
    bool holdCancelAnswer = false; // the cancelled build stream answers when the test says (lateFinished)
    CompletionCallback lateFinished;
    CompletionCallback heldCapability;
    bool holdPlans = false;
    CompletionCallback heldPlan;
    int planStatus = 200;
    std::vector<juce::String> planAnswers;
    std::vector<juce::String> routes, capabilityCalls;
    juce::StringArray capabilityPrompts; // each request's text as the model reads it
    std::vector<juce::var> planBodies;
    juce::var buildBody;
    std::vector<uint64_t> cancelled;
    StreamLineCallback onLine;
    CompletionCallback onFinished;

private:
    RequestId answerChange(const juce::var& body, CompletionCallback cb) {
        changeBodies.push_back(body);
        if (holdChange) {
            heldChange = std::move(cb);
            return {kChangeRequest};
        }
        AIResponse response;
        response.success = changeFailure.kind == AIErrorKind::None;
        response.content = changeAnswer;
        response.error = changeFailure;
        cb(response);
        return {kChangeRequest};
    }
    static void cancelCallback(CompletionCallback& held) {
        AIResponse response;
        response.error.kind = AIErrorKind::Cancelled;
        if (auto cb = std::exchange(held, nullptr))
            cb(response);
    }
};

struct SongRig {
    explicit SongRig(const juce::String& settingsName = "AIChatSongTest") {
        auto owned = std::make_unique<SongProvider>();
        provider = owned.get();
        service.setProvider(std::move(owned));
        service.setTimelineContext(&doc, &transport);
        service.setTimelineToolsEnabled(true);
        service.setTimelineOpsHost(&host);
        service.setUndoManager(&host.undo); // the card follows Cmd+Z through it
        juce::PropertiesFile::Options options;
        options.applicationName = settingsName;
        options.filenameSuffix = "test";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        props.setStorageParameters(options);
        chat = std::make_unique<synth::AIChatComponent>(service, props);
        historyDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("chat-song-" + juce::Uuid().toString());
        chat->setLocalHistoryDirectoryForTesting(historyDir);
        chat->setSize(400, 700);
        chat->refreshModels();
    }

    void send(const juce::String& text) {
        for (auto* child : chat->getChildren())
            if (auto* editor = dynamic_cast<juce::TextEditor*>(child); editor != nullptr && editor->isVisible())
                editor->setText(text);
        chat->triggerSend();
        pump();
    }
    static void pump() { juce::MessageManager::getInstance()->runDispatchLoopUntil(100); }

    synth::SongPlanCard* planCard() {
        return dynamic_cast<synth::SongPlanCard*>(chat->getSongCardForTesting(chat->getMessageCountForTesting() - 1));
    }
    synth::BuildStepsCard* buildCard() {
        return dynamic_cast<synth::BuildStepsCard*>(chat->getSongCardForTesting(chat->getMessageCountForTesting() - 1));
    }

    AudioEngine engine;
    synth::AIIntegrationService service{engine.getGraph()};
    synth::TimelineDoc doc;
    synth::TransportService transport;
    synth::PlanFakeHost host{doc, engine.getGraph()};
    juce::ApplicationProperties props;
    juce::File historyDir;
    SongProvider* provider = nullptr;
    std::unique_ptr<synth::AIChatComponent> chat;
};

inline juce::String stepsLine(const juce::String& buildId) {
    const auto field = buildId.isEmpty() ? juce::String() : "\"buildId\":\"" + buildId + "\",";
    return "{\"type\":\"steps\"," + field + R"("steps":[{"id":"track:Kit","kind":"track","label":"Kit sound"}]})";
}

// A build that is given up: started by the Build button, cancelled by the Cancel button, the server's answer played by
// hand.
struct CancelRig : SongRig {
    static void settle() {
        for (int turn = 0; turn < 6; ++turn)
            synth::test::flushMessageQueue();
    }
    void press() {
        send("dark drum and bass");
        ASSERT_NE(planCard(), nullptr);
        planCard()->pressBuildForTesting();
        ASSERT_TRUE(synth::test::waitUntil([this] { return buildCard() != nullptr && provider->onLine != nullptr; }));
    }
    // A build whose first line has been read.
    void start(const juce::String& buildId = "b1") {
        press();
        provider->line(stepsLine(buildId));
        settle();
    }
    void cancel() {
        chat->simulateCancelClick();
        settle();
    }
    void answer(const juce::String& data, int httpStatus = 0) {
        provider->answerCancel(0, data, httpStatus);
        settle();
    }
    juce::String uses() {
        auto* card = buildCard();
        return card != nullptr ? card->progressText() : juce::String("(no card)");
    }
    bool streamOpen() const { return (bool)provider->onFinished; }
};

} // namespace song_chat_rig
