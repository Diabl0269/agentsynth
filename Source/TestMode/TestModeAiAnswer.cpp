// Concern: the test-mode assistant answer. It calls AIChatComponent::showAssistantAnswerForTesting, the same path a
// provider's reply takes after the network (plan extraction, preview, card), minus the network.

#include "TestMode/TestModeAiAnswer.h"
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
// name>", envelope?: "<edit plan JSON>, applied and saved as a built song"}; the AI panel must be showing.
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
    if (!mc->getAiChatComponent().showSongCardForTesting(plan, phase, steps, done,
                                                         args.getProperty("sentMelody", {}).toString(),
                                                         args.getProperty("envelope", {}).toString()))
        return StepResult::failed("songCard takes {plan?: \"<plan data JSON>\", phase: plan|replanning|building|built, "
                                  "steps?, done?, sentMelody?, envelope?}");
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

// {mode?: ok|network|server|quota|auth, text?: the answer when ok}. The first call installs the provider.
StepResult cmdAiServer(const juce::var& args, Scratch&, int) {
    auto* window = dynamic_cast<juce::ResizableWindow*>(findMainWindow());
    auto* mc = window != nullptr ? dynamic_cast<MainComponent*>(window->getContentComponent()) : nullptr;
    if (mc == nullptr)
        return StepResult::failed("no main window");
    static std::weak_ptr<ScriptedAnswers> installed;
    const auto mode = args.getProperty("mode", "ok").toString();
    if (!juce::StringArray{"ok", "network", "server", "quota", "auth"}.contains(mode))
        return StepResult::failed("aiServer takes {mode?: ok|network|server|quota|auth, text?}");
    auto script = installed.lock();
    if (script == nullptr) {
        script = std::make_shared<ScriptedAnswers>();
        installed = script;
        if (!mc->getAiChatComponent().useScriptedProviderForTesting(makeScriptedProvider(script)))
            return StepResult::failed("aiServer works only in a test-mode launch with --test-account");
    }
    script->mode = mode;
    const auto text = args.getProperty("text", {}).toString();
    if (text.isNotEmpty())
        script->text = text;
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
}

} // namespace synth::testmode
