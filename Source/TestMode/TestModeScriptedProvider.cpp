#include "TestMode/TestModeScriptedProvider.h"
#include "TestMode/TestModeScriptedSong.h"
#include <algorithm>
#include <juce_events/juce_events.h>
#include <set>

namespace synth::testmode {

namespace {

// What the plan route answers: a 7-use song.
const char* const kPlan =
    R"({"plan":{"title":"Night Shift","genre":"Dark techno","bpm":132,"key":"F minor","special":"",
    "sections":[{"name":"Intro","bars":16,"energy":1,"chords":"Fm","description":"pad"},
                {"name":"Drop","bars":32,"energy":5,"chords":"Fm","description":"full"}],
    "tracks":[{"name":"Kick","role":"drums","instrument":"Drum Kit","sound":"punchy","sections":["Intro","Drop"]},
              {"name":"Bass","role":"bass","instrument":"Synth","sound":"sub","sections":["Drop"]}],"lanes":[]},
    "price":{"units":7,"estimatedUsd":0.02},"steps":[{"id":"track:Kick","kind":"track","label":"Kick sound"}],
    "token":"tok"})";

constexpr int kCancelExtraMs = 1500;

class ScriptedProvider : public AIProvider {
public:
    explicit ScriptedProvider(std::shared_ptr<ScriptedAnswers> script)
        : script_(std::move(script))
        , song_(script_) {}

    juce::String getProviderName() const override { return "Scripted server"; }
    bool isHosted() const override { return script_->hosted; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> callback) override {
        callback({}, true);
    }
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback callback, const juce::var&,
                         std::function<void(const juce::String&)>) override {
        return answer(std::move(callback), nextText());
    }
    RequestId sendCapabilityRequest(const juce::String&, const juce::var&, CompletionCallback callback) override {
        return answer(std::move(callback), nextText());
    }
    RequestId sendRouteRequest(const juce::String& route, const juce::var& body, CompletionCallback callback) override {
        // Slower than the other answers, so the card can be seen waiting for what a cancelled build cost.
        if (route == "/v1/song/build/cancel")
            return answer(std::move(callback), ScriptedSong::cancelAnswer(body["buildId"].toString()),
                          script_->delayMs + kCancelExtraMs);
        if (route != "/v1/song/change")
            return answer(std::move(callback),
                          script_->songStepMs > 0 ? ScriptedSong::planAnswer() : juce::String(kPlan));
        if (script_->songChange == "refused")
            return refuse(std::move(callback), 502, "GENERATION_FAILED");
        return answer(std::move(callback), song_.changeAnswer());
    }
    // Without `songStepMs` a build that works streams nothing and stays open: the card shows it building.
    RequestId streamRouteRequest(const juce::String& route, const juce::var&, StreamLineCallback onLine,
                                 CompletionCallback finished) override {
        if (script_->mode == "ok" && script_->songStepMs > 0) {
            const RequestId id{++lastId_};
            if (route == "/v1/song/change/build")
                song_.buildChange(id, std::move(onLine), std::move(finished));
            else
                song_.build(id, std::move(onLine), std::move(finished));
            return id;
        }
        if (script_->mode == "ok") {
            held_ = std::move(finished);
            return {++lastId_};
        }
        return answer(std::move(finished), {});
    }
    void cancel(RequestId id) override {
        cancelled_->insert(id.value);
        song_.cancel(id);
        held_ = nullptr;
    }
    void setModel(const juce::String&) override {}
    juce::String getCurrentModel() const override { return {}; }
    void setRequestTimeoutMs(int ms) override { timeoutMs_ = ms; }
    int getRequestTimeoutMs() const override { return timeoutMs_; }

private:
    // The answer to the request now going out: the script's `text`, or the next of its `texts`.
    juce::String nextText() const {
        if (script_->texts.isEmpty())
            return script_->text;
        const auto index = std::min(script_->requestsSeen++, (size_t)script_->texts.size() - 1);
        return script_->texts[(int)index];
    }

    RequestId refuse(CompletionCallback callback, int httpStatus, const juce::String& code) {
        const RequestId id{++lastId_};
        juce::Timer::callAfterDelay(script_->delayMs, [cancelled = cancelled_, callback, id, httpStatus, code] {
            if (cancelled->count(id.value) != 0)
                return;
            AIResponse response;
            response.error = {AIErrorKind::Server, "The server failed the request."};
            response.error.httpStatus = httpStatus;
            response.error.code = code;
            callback(response);
        });
        return id;
    }

    RequestId answer(CompletionCallback callback, const juce::String& content, int afterMs = -1) {
        const RequestId id{++lastId_};
        auto script = script_;
        auto cancelled = cancelled_;
        if (script->mode == "stall")
            return id; // the request stays open until the chat gives up on it
        juce::Timer::callAfterDelay(
            afterMs < 0 ? script->delayMs : afterMs, [script, cancelled, callback, content, id] {
                if (cancelled->count(id.value) != 0)
                    return;
                AIResponse response;
                const auto& mode = script->mode;
                response.success = mode == "ok";
                if (response.success) {
                    response.content = content;
                } else if (mode == "quota") {
                    response.error = {AIErrorKind::Quota, "Your monthly request quota is used up."};
                    response.error.httpStatus = 429;
                } else if (mode == "trial") {
                    response.error = {AIErrorKind::TrialExhausted, "Error: Your free trial has been used up."};
                    response.error.httpStatus = 402;
                } else if (mode == "auth") {
                    response.error = {AIErrorKind::Auth, "Your session ended."};
                    response.error.httpStatus = 401;
                } else if (mode == "server") {
                    response.error = {AIErrorKind::Server, "The server failed the request."};
                    response.error.httpStatus = 500;
                } else {
                    response.error = {AIErrorKind::Network, "Could not reach the server."};
                }
                callback(response);
            });
        return id;
    }

    std::shared_ptr<ScriptedAnswers> script_;
    std::shared_ptr<std::set<uint64_t>> cancelled_ = std::make_shared<std::set<uint64_t>>();
    CompletionCallback held_;
    ScriptedSong song_;
    uint64_t lastId_ = 0;
    int timeoutMs_ = 240000;
};

} // namespace

std::unique_ptr<AIProvider> makeScriptedProvider(std::shared_ptr<ScriptedAnswers> answers) {
    return std::make_unique<ScriptedProvider>(std::move(answers));
}

} // namespace synth::testmode
