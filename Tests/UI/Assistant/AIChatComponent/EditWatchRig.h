#pragma once

// EditWatchRig.h -- the rig of the edit-while-thinking tests: a provider that holds its answers until the test gives
// them, a project with an Oscillator and a Filter whose edits go through the undo history as the app's do, and an
// optional signed-in account. One translation unit, so the helpers are inline in a named namespace.

#include "AI/AccountService.h"
#include "Modules/FilterModule.h"
#include "PlanRig.h"
#include "UI/Assistant/AIChatComponent/FreeRetryCount.h"
#include "UI/Assistant/AIChatComponent/RecalculateNote.h"

namespace edit_watch_rig {

using plan_rig::PlanRig;
using synth::RecalculateNote;

// Keeps every request and answers only when told to.
class HeldProvider : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "HeldProvider"; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> callback) override {
        callback({}, true);
    }
    RequestId sendPrompt(const std::vector<Message>& conversation, CompletionCallback callback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        return take(conversation.empty() ? juce::String() : conversation.back().content, std::move(callback));
    }
    RequestId sendCapabilityRequest(const juce::String&, const juce::var& body, CompletionCallback callback) override {
        return take(juce::JSON::toString(body), std::move(callback));
    }
    void cancel(RequestId) override { ++cancels; }
    void setModel(const juce::String&) override {}
    juce::String getCurrentModel() const override { return {}; }
    void setRequestTimeoutMs(int) override {}
    int getRequestTimeoutMs() const override { return 240000; }
    bool isHosted() const override { return hosted; }

    bool hosted = true;
    int cancels = 0;
    std::vector<juce::String> requests;
    CompletionCallback held;

private:
    RequestId take(const juce::String& carried, CompletionCallback callback) {
        requests.push_back(carried);
        held = std::move(callback);
        return {(uint64_t)requests.size()};
    }
};

inline void setParam(juce::AudioProcessor* processor, const juce::String& id, double value) {
    for (auto* p : processor->getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p); ranged != nullptr && ranged->paramID == id)
            ranged->setValueNotifyingHost(ranged->convertTo0to1((float)value));
}

inline double param(juce::AudioProcessor* processor, const juce::String& id) {
    for (auto* p : processor->getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p); ranged != nullptr && ranged->paramID == id)
            return ranged->convertFrom0to1(ranged->getValue());
    return -1.0;
}

struct WatchRig {
    explicit WatchRig(bool signedIn = false, bool hosted = true) {
        rig.service.setUndoManager(&rig.host.undo);
        auto owned = std::make_unique<HeldProvider>();
        provider = owned.get();
        provider->hosted = hosted;
        rig.service.setProvider(std::move(owned));
        osc = add("Oscillator");
        filter = add("Filter");
        setParam(node(filter), "cutoff", 2000.0);
        if (signedIn)
            signIn();
    }
    ~WatchRig() {
        rig.chat->setAccountService(nullptr);
        if (account != nullptr)
            synth::AccountService::allowTestAccountForProcess(false);
        if (auto* settings = rig.props.getUserSettings()) {
            const auto keys = settings->getAllProperties().getAllKeys();
            for (const auto& key : keys)
                if (key.startsWith(synth::FreeRetryCount::kSettingPrefix))
                    settings->removeValue(key);
        }
    }

    int add(const juce::String& type) {
        const auto added = rig.engine.getGraph().addNode(synth::AIStateMapper::createModule(type));
        synth::AIStateMapper::ensureNodeUuid(added.get());
        return (int)added->nodeID.uid;
    }
    juce::AudioProcessor* node(int id) {
        auto* found = rig.engine.getGraph().getNodeForId(juce::AudioProcessorGraph::NodeID((juce::uint32)id));
        return found != nullptr ? found->getProcessor() : nullptr;
    }
    void signIn() {
        synth::AccountService::allowTestAccountForProcess(true);
        account = std::make_unique<synth::AccountService>(
            "http://mock-host:8787",
            [](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&, int,
               const std::atomic<bool>&) {
                synth::AuthClient::HttpResult result;
                result.transportFailed = true;
                return result;
            },
            std::make_unique<synth::InMemoryTokenStore>());
        synth::AccountSnapshot snapshot;
        snapshot.state = synth::AccountState::SignedIn;
        snapshot.email = juce::Uuid().toString() + "@example.com"; // its own count of the day's free retries
        snapshot.plan = "free";
        snapshot.entitlementKnown = true;
        snapshot.monthlyRequestLimit = 30;
        EXPECT_TRUE(account->setSnapshotForTesting(snapshot));
        email = snapshot.email;
        rig.chat->setAccountService(account.get());
    }
    int freeUsed() {
        return synth::FreeRetryCount::usedToday(rig.props.getUserSettings(), email, juce::Time::currentTimeMillis());
    }
    void useFree(int times) {
        for (int i = 0; i < times; ++i)
            synth::FreeRetryCount::add(rig.props.getUserSettings(), email, juce::Time::currentTimeMillis());
    }

    // What the user does to the project: one undo step each, as in the app.
    void edit(const std::function<void()>& change) { ASSERT_TRUE(rig.host.recordBatch(change)); }
    void deleteModule(int id) {
        edit([&] { rig.engine.getGraph().removeNode(juce::AudioProcessorGraph::NodeID((juce::uint32)id)); });
    }
    void turn(int id, const juce::String& setting, double value) {
        edit([&] { setParam(node(id), setting, value); });
    }
    void moveCard(int id) {
        edit([&] {
            auto* card = rig.engine.getGraph().getNodeForId(juce::AudioProcessorGraph::NodeID((juce::uint32)id));
            card->properties.set("x", 640.0);
            card->properties.set("y", 320.0);
        });
    }

    // The plan a request to close the Filter gets.
    juce::String filterPlan(double cutoff = 800.0) const {
        return R"({"mode":"merge","nodes":[{"id":)" + juce::String(filter) + R"(,"type":"Filter","params":{"cutoff":)" +
               juce::String(cutoff) + R"(}}],"connections":[]})";
    }
    void ask(const juce::String& text = "close the filter") { rig.send(text); }
    void answer(const juce::String& plan) {
        ASSERT_TRUE(provider->held != nullptr);
        synth::AIProvider::AIResponse response;
        response.success = true;
        response.content = plan;
        std::exchange(provider->held, nullptr)(response);
        synth::test::flushMessageQueue(300);
    }

    // The note of the newest card, or the one under the thinking line; null when none is up.
    RecalculateNote* note(bool waiting = false) {
        RecalculateNote* found = nullptr;
        std::function<void(juce::Component*)> walk = [&](juce::Component* c) {
            for (auto* child : c->getChildren()) {
                if (auto* view = dynamic_cast<RecalculateNote*>(child);
                    view != nullptr && view->isVisible() && (view->kind() == RecalculateNote::Kind::waiting) == waiting)
                    found = view;
                walk(child);
            }
        };
        if (auto* list = findMessageList(*rig.chat))
            walk(list);
        return found;
    }
    juce::String line() { return note() != nullptr ? note()->line() : juce::String(); }
    juce::String price() { return note() != nullptr ? note()->price() : juce::String("no note"); }
    // Enter on the button, as Tab and Return do it.
    void recalculate() {
        ASSERT_NE(note(), nullptr);
        juce::Component& button = note()->buttonForTesting();
        EXPECT_TRUE(button.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
        synth::test::flushMessageQueue(300);
    }
    juce::Button* button(const juce::String& title) { return plan_rig::findButtonTitled(rig, title); }
    void press(const juce::String& title) {
        auto* found = button(title);
        ASSERT_NE(found, nullptr) << title;
        found->onClick();
        synth::test::flushMessageQueue(100);
    }
    bool marked(size_t request) const { return provider->requests[request].contains("\"refusedRetry\": true"); }
    size_t messages() const { return rig.chat->getMessageCountForTesting(); }

    PlanRig rig;
    std::unique_ptr<synth::AccountService> account;
    juce::String email;
    HeldProvider* provider = nullptr;
    int osc = 0, filter = 0;
};

} // namespace edit_watch_rig
