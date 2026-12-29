// Concern: the test-mode assistant answer. It calls AIChatComponent::showAssistantAnswerForTesting, the same path a
// provider's reply takes after the network (plan extraction, preview, card), minus the network.

#include "TestMode/TestModeAiAnswer.h"
#include "AI/ConversationHistorySource.h"
#include "AI/UsageSummary.h"
#include "MainComponent/MainComponent.h"
#include "TestMode/TestModeComponents.h"
#include "TestMode/TestModeScriptedProvider.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/DepthLevel.h"
#include "UI/Theme/ThemeManager.h"

namespace synth::testmode {

namespace {

// {text: "<plan or patch JSON>", tookMs?: how long the answer took, saved with the chat}; the AI panel must be showing
// for the card to be on screen.
StepResult cmdAiAnswer(const juce::var& args, Scratch&, int) {
    auto* window = dynamic_cast<juce::ResizableWindow*>(findMainWindow());
    auto* mc = window != nullptr ? dynamic_cast<MainComponent*>(window->getContentComponent()) : nullptr;
    if (mc == nullptr)
        return StepResult::failed("no main window");
    const auto text = args.getProperty("text", {}).toString();
    if (text.isEmpty())
        return StepResult::failed("aiAnswer takes {text: \"<plan or patch JSON>\"}");
    mc->getAiChatComponent().showAssistantAnswerForTesting(text, (int)args.getProperty("tookMs", -1));
    auto* o = new juce::DynamicObject();
    o->setProperty("shown", true);
    return StepResult::done(juce::var(o));
}

// The plan every songCard shows unless one is given: 6 sections, 5 tracks, 174 BPM in A minor.
const char* kDefaultSongPlan =
    R"({"plan":{"title":"Dark drum and bass","genre":"Drum and bass","bpm":174,"key":"A minor","special":"",
    "sections":[{"name":"Intro","bars":16,"energy":1,"chords":"Am","description":"pad"},
                {"name":"Build","bars":16,"energy":3,"chords":"Am F","description":"rising"},
                {"name":"Drop","bars":32,"energy":5,"chords":"Am G","description":"full"},
                {"name":"Break","bars":16,"energy":2,"chords":"F","description":"pad"},
                {"name":"Drop 2","bars":32,"energy":5,"chords":"Am G","description":"full"},
                {"name":"Outro","bars":16,"energy":1,"chords":"Am","description":"fade"}],
    "tracks":[{"name":"Kit","role":"drums","instrument":"Drum Kit","sound":"punchy","sections":["Intro","Drop"]},
              {"name":"Bass","role":"bass","instrument":"Synth","sound":"sub","sections":["Drop","Drop 2"]},
              {"name":"Pad","role":"chords","instrument":"Synth","sound":"warm","sections":["Intro","Break"]},
              {"name":"Lead","role":"lead","instrument":"Synth","sound":"bright","sections":["Drop","Drop 2"]},
              {"name":"FX","role":"fx","instrument":"Synth","sound":"noise","sections":["Build"]}],"lanes":[]},
    "price":{"units":5,"estimatedUsd":0.02},"steps":[{"id":"track:Kit","kind":"track","label":"Kit sound"}],"token":"tok"})";

// {plan?: "<plan reply data JSON>", phase: plan|replanning|building|built, steps?: 30, done?: 12, sentMelody?: "<clip
// name>", melodyClip?: "<name of the project's clip the melody came from; default sentMelody>", envelope?: "<edit plan
// JSON>, applied and saved as a built song"}; the AI panel must be showing.
StepResult cmdSongCard(const juce::var& args, Scratch&, int) {
    auto* window = dynamic_cast<juce::ResizableWindow*>(findMainWindow());
    auto* mc = window != nullptr ? dynamic_cast<MainComponent*>(window->getContentComponent()) : nullptr;
    if (mc == nullptr)
        return StepResult::failed("no main window");
    auto plan = args.getProperty("plan", {}).toString();
    if (plan.isEmpty())
        plan = kDefaultSongPlan;
    const auto phase = args.getProperty("phase", "plan").toString();
    const int steps = (int)args.getProperty("steps", 30);
    const int done = (int)args.getProperty("done", 12);
    const auto sentMelody = args.getProperty("sentMelody", {}).toString();
    const auto clipName = args.getProperty("melodyClip", sentMelody).toString();
    std::int64_t melodyClip = 0;
    if (clipName.isNotEmpty())
        for (const auto& track : mc->getTimelineDoc().getTracks())
            for (const auto& clip : track.clips)
                if (melodyClip == 0 && clip.name == clipName)
                    melodyClip = clip.id.value;
    if (!mc->getAiChatComponent().showSongCardForTesting(plan, phase, steps, done, sentMelody,
                                                         args.getProperty("envelope", {}).toString(), melodyClip))
        return StepResult::failed("songCard takes {plan?: \"<plan data JSON>\", phase: plan|replanning|building|built, "
                                  "steps?, done?, sentMelody?, melodyClip?, envelope?}");
    auto* o = new juce::DynamicObject();
    o->setProperty("shown", true);
    return StepResult::done(juce::var(o));
}

// {state: signedOut|free|pro, used?: 0, limit?: 30 (500 on pro), periodStart?: the first of a month, as the server
// sends it}: puts the account in that state through the test gate (test-mode launches only), so the title bar's usage
// widget can be checked in each state without a server.
StepResult cmdAccountUsage(const juce::var& args, Scratch&, int) {
    auto* window = dynamic_cast<juce::ResizableWindow*>(findMainWindow());
    auto* mc = window != nullptr ? dynamic_cast<MainComponent*>(window->getContentComponent()) : nullptr;
    if (mc == nullptr)
        return StepResult::failed("no main window");
    const auto state = args.getProperty("state", {}).toString();
    AccountSnapshot snapshot;
    if (state == "signedOut") {
        snapshot.state = AccountState::SignedOut;
    } else if (state == "free" || state == "pro") {
        const bool pro = state == "pro";
        snapshot.state = AccountState::SignedIn;
        snapshot.email = AccountService::kTestAccountEmail;
        snapshot.plan = pro ? "pro" : "free";
        snapshot.monthlyRequestLimit =
            (int)args.getProperty("limit", pro ? UsageSummary::kProMonthlyUses : UsageSummary::kFreeMonthlyUses);
        snapshot.requestsUsed = (int)args.getProperty("used", 0);
        snapshot.usagePeriodStartIso = args.getProperty("periodStart", "2026-12-01").toString();
        snapshot.entitlementKnown = true;
    } else {
        return StepResult::failed("accountUsage takes {state: signedOut|free|pro, used?, limit?, periodStart?}");
    }
    if (!mc->getAiChatComponent().setAccountSnapshotForTesting(snapshot))
        return StepResult::failed("accountUsage works only in a test-mode launch");
    auto* o = new juce::DynamicObject();
    o->setProperty("state", state);
    return StepResult::done(juce::var(o));
}

// {on?: true}: the chat shows Synthy thinking (the three pulsing LED dots) as a request in flight does, or stops
// ({on: false}); the AI panel must be showing.
StepResult cmdAiThinking(const juce::var& args, Scratch&, int) {
    auto* window = dynamic_cast<juce::ResizableWindow*>(findMainWindow());
    auto* mc = window != nullptr ? dynamic_cast<MainComponent*>(window->getContentComponent()) : nullptr;
    if (mc == nullptr)
        return StepResult::failed("no main window");
    mc->getAiChatComponent().setThinkingForTesting((bool)args.getProperty("on", true));
    auto* o = new juce::DynamicObject();
    o->setProperty("shown", true);
    return StepResult::done(juce::var(o));
}

// The server side of a Pro account's history: the rows given, each opening with the one line given. It keeps no songs.
class ScriptedCloudHistory : public ConversationHistorySource {
public:
    std::vector<LocalConversationSummary> rows;
    void list(std::function<void(ListResult)> callback) override { callback({true, rows, {}}); }
    void get(const juce::String& id, std::function<void(bool, LocalConversation)> callback) override {
        LocalConversation conversation;
        conversation.id = id;
        conversation.messages.push_back({"user", "A chat kept on the server", {}});
        callback(true, conversation);
    }
    void deleteAll(std::function<void(bool, int)> callback) override { callback(true, (int)rows.size()); }
};

// {titles?: ["<row title>"]}: the server's history list, for a Pro account (accountUsage), without a server.
StepResult cmdCloudHistory(const juce::var& args, Scratch&, int) {
    auto* window = dynamic_cast<juce::ResizableWindow*>(findMainWindow());
    auto* mc = window != nullptr ? dynamic_cast<MainComponent*>(window->getContentComponent()) : nullptr;
    if (mc == nullptr)
        return StepResult::failed("no main window");
    auto cloud = std::make_unique<ScriptedCloudHistory>();
    if (auto* titles = args.getProperty("titles", {}).getArray())
        for (const auto& title : *titles) {
            LocalConversationSummary row;
            row.id = "cloud-" + juce::String((int)cloud->rows.size() + 1);
            row.title = title.toString();
            row.updatedAt = "2026-12-01T10:00:00.000Z";
            cloud->rows.push_back(row);
        }
    if (!mc->getAiChatComponent().useScriptedCloudHistoryForTesting(std::move(cloud)))
        return StepResult::failed("cloudHistory works only in a test-mode launch with --test-account");
    auto* o = new juce::DynamicObject();
    o->setProperty("scripted", true);
    return StepResult::done(juce::var(o));
}

// {theme?: a theme id, depth?: flat|soft|rich, motion?: followSystem|full|reduced|off}: the theme, the Appearance
// Depth level and the Animations preference, set while the app runs, for proofs of how the look follows them.
StepResult cmdLook(const juce::var& args, Scratch&, int) {
    auto* window = dynamic_cast<juce::ResizableWindow*>(findMainWindow());
    auto* mc = window != nullptr ? dynamic_cast<MainComponent*>(window->getContentComponent()) : nullptr;
    if (mc == nullptr)
        return StepResult::failed("no main window");
    const auto depth = args.getProperty("depth", {}).toString();
    const auto motion = args.getProperty("motion", {}).toString();
    const auto theme = args.getProperty("theme", {}).toString();
    if (theme.isNotEmpty() && !mc->getThemeManager().setActiveTheme(theme))
        return StepResult::failed("look knows no theme " + theme);
    if (depth.isNotEmpty()) {
        if (depth != "flat" && depth != "soft" && depth != "rich")
            return StepResult::failed("look depth is flat, soft or rich");
        mc->getThemeManager().setDepthLevel(synth::theme::depthLevelFromId(depth));
    }
    if (motion.isNotEmpty())
        synth::ui::setAnimationMode(synth::ui::animationModeFromString(motion));
    mc->repaint();
    auto* o = new juce::DynamicObject();
    o->setProperty("theme", theme);
    o->setProperty("depth", depth);
    o->setProperty("motion", motion);
    return StepResult::done(juce::var(o));
}

// {mode?: ok|network|server|quota|auth|trial|stall, text?: the answer when ok, delayMs?, hosted?: false for a local
// model, songStepMs?: a song build streams its steps, songChange?: keys|free|nothing|refused, a change asked of it}.
// The first call installs the provider.
StepResult cmdAiServer(const juce::var& args, Scratch&, int) {
    auto* window = dynamic_cast<juce::ResizableWindow*>(findMainWindow());
    auto* mc = window != nullptr ? dynamic_cast<MainComponent*>(window->getContentComponent()) : nullptr;
    if (mc == nullptr)
        return StepResult::failed("no main window");
    static std::weak_ptr<ScriptedAnswers> installed;
    const auto mode = args.getProperty("mode", "ok").toString();
    if (!juce::StringArray{"ok", "network", "server", "quota", "auth", "trial", "stall"}.contains(mode))
        return StepResult::failed(
            "aiServer takes {mode?: ok|network|server|quota|auth|trial|stall, text?, texts?, delayMs?, hosted?, "
            "songStepMs?, songChange?}");
    auto script = installed.lock();
    if (script == nullptr) {
        script = std::make_shared<ScriptedAnswers>();
        installed = script;
        if (!mc->getAiChatComponent().useScriptedProviderForTesting(makeScriptedProvider(script)))
            return StepResult::failed("aiServer works only in a test-mode launch with --test-account");
    }
    const auto change = args.getProperty("songChange", script->songChange).toString();
    if (!juce::StringArray{"keys", "free", "nothing", "refused"}.contains(change))
        return StepResult::failed("aiServer takes songChange: keys|free|nothing|refused");
    script->mode = mode;
    script->delayMs = juce::jlimit(0, 60000, (int)args.getProperty("delayMs", script->delayMs));
    script->hosted = (bool)args.getProperty("hosted", true);
    script->songStepMs = juce::jlimit(0, 60000, (int)args.getProperty("songStepMs", script->songStepMs));
    script->songChange = change;
    const auto text = args.getProperty("text", {}).toString();
    if (text.isNotEmpty())
        script->text = text;
    if (const auto* texts = args.getProperty("texts", {}).getArray()) {
        script->texts.clear();
        for (const auto& t : *texts)
            script->texts.add(t.toString());
        script->requestsSeen = 0;
    }
    auto* o = new juce::DynamicObject();
    o->setProperty("mode", mode);
    return StepResult::done(juce::var(o));
}

} // namespace

void registerAiAnswerCommands(CommandTable& table) {
    table.add("aiAnswer", {cmdAiAnswer});
    table.add("songCard", {cmdSongCard});
    table.add("accountUsage", {cmdAccountUsage});
    table.add("aiThinking", {cmdAiThinking});
    table.add("look", {cmdLook});
    table.add("aiServer", {cmdAiServer});
    table.add("cloudHistory", {cmdCloudHistory});
}

} // namespace synth::testmode
