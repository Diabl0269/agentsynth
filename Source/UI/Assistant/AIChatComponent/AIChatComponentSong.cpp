#include "AI/AIStateMapper/AIStateMapper.h"
#include "AI/AccountUsage.h"
#include "AI/SongSteps/SongDetailsText.h"
#include "AIChatComponent.h"
#include "SpinnerDot.h"
#include "UI/Assistant/ChatPalette.h"

namespace synth {

namespace {
const juce::String kSongPlanLine = "Here is a plan for your song. Nothing is spent until you press Build.";
const juce::String kSongNotBuiltLine = "The song was not built.";
} // namespace

// Concern: the hosted song plan and build (docs/ai/song-steps.md) -- when a message is a song request, the free plan,
// the plan card's re-plan, Build with its streamed steps, and how each ending leaves the chat.

namespace {

bool containsAny(const juce::String& text, std::initializer_list<const char*> words) {
    for (const auto* word : words)
        if (text.containsWholeWordIgnoreCase(word))
            return true;
    return false;
}

bool containsPhrase(const juce::String& text, std::initializer_list<const char*> phrases) {
    for (const auto* phrase : phrases)
        if (text.containsIgnoreCase(phrase))
            return true;
    return false;
}

// "song" in a few other languages; each literal is declared UTF-8 (a bare const char* would be read as Latin-1).
bool containsSongWordOfAnotherLanguage(const juce::String& text) {
    const juce::String words[] = {
        juce::String::fromUTF8("\xE6\xAD\x8C"),
        juce::String::fromUTF8("\xE6\x9B\xB2"),
        juce::String::fromUTF8("\xD7\xA9\xD7\x99\xD7\xA8"),
        juce::String::fromUTF8("\xD0\xBF\xD0\xB5\xD1\x81\xD0\xBD"),
        juce::String::fromUTF8("canci\xC3\xB3n"),
    };
    for (const auto& word : words)
        if (text.containsIgnoreCase(word))
            return true;
    return false;
}

// What a card says when its plan could not be updated: a sentence a person can act on, never the server's raw error.
juce::String replanFailureText(const AIIntegrationService::SongPlanOutcome& outcome) {
    using Kind = AIProvider::AIErrorKind;
    if (outcome.kind == AIIntegrationService::SongPlanOutcome::Kind::unsupported)
        return "The plan could not be updated.";
    switch (outcome.error.kind) {
    case Kind::Auth:
        return "Sign in to update the plan. Nothing is spent.";
    case Kind::Network:
    case Kind::Timeout:
        return "The plan could not be updated. Check your connection and try again.";
    case Kind::Quota:
    case Kind::TrialExhausted:
        return "You have no uses left this month.";
    default:
        return "The plan could not be updated. Try again in a moment.";
    }
}

} // namespace

// A new song is asked for in words that name one ("a song", "an instrumental") or a style ("dark drum and bass") with
// nothing in them that edits what already exists. Edits keep the single project.generate request: "add a filter to
// the lead" names a module, "make the bass darker" is an edit verb, and "add a bass line to the song" has an edit verb
// and no creation verb.
bool AIChatComponent::shouldPlanSong(const juce::String& text, const juce::StringArray& moduleTypeNames) {
    const bool songWord =
        containsAny(text, {"song", "songs", "tune", "instrumental", "composition", "soundtrack", "anthem", "jingle",
                           "banger", "lied", "cancion", "chanson", "canzone", "musique", "musica"}) ||
        containsPhrase(text, {"full track", "whole track", "from scratch", "a track", "a beat", "an entire track",
                              "minute track", "minute long", "-minute"}) ||
        containsSongWordOfAnotherLanguage(text);
    // "make me a chill track": asked for as a thing handed over, not "create a track" (a track in the timeline).
    const bool handedTrack = text.containsWholeWordIgnoreCase("track") &&
                             containsPhrase(text, {"make me", "write me", "give me", "compose me", "compose a"});
    // "a slow experimental track": a track named by its mood or style is a piece handed over. "new track with
    // a bass" and "add a track" name no style, so they stay timeline edits.
    const bool styledTrack =
        containsAny(text, {"track", "piece"}) &&
        containsAny(text, {"experimental", "slow", "fast", "dark", "chill", "moody", "atmospheric", "cinematic",
                           "dreamy", "mellow", "upbeat", "aggressive", "epic", "uplifting"});
    const bool genre =
        containsPhrase(text, {"drum and bass", "drum & bass", "drum n bass", "dnb", "d&b", "hip hop", "hip-hop",
                              "lo-fi", "lofi", "synthwave", "downtempo", "breakbeat"}) ||
        containsAny(text, {"house", "techno", "trance", "ambient", "trap", "dubstep", "jazz", "funk", "disco", "edm",
                           "electro", "garage", "reggae", "jungle", "hardstyle", "phonk", "idm", "acid"});
    const bool editVerb = containsAny(text, {"add",    "remove", "delete",  "change", "set",     "increase", "decrease",
                                             "swap",   "insert", "connect", "modify", "replace", "fix",      "tweak",
                                             "adjust", "mute",   "lower",   "raise",  "turn",    "between"}) ||
                          containsPhrase(text, {"make it", "make the", "make this"});
    const bool creationVerb =
        containsAny(text, {"create", "write", "compose", "build", "generate", "produce", "give"}) ||
        containsPhrase(text, {"make me", "make a", "make an", "i want a", "i need a", "i'd like a"});
    bool namesModule = false;
    for (const auto& type : moduleTypeNames)
        namesModule = namesModule || text.containsWholeWordIgnoreCase(type);

    if (handedTrack && !editVerb)
        return true;
    if (styledTrack && !editVerb && !namesModule)
        return true;
    if (songWord && (creationVerb || !editVerb))
        return true;
    return genre && !editVerb && !namesModule;
}

// A whole song carries two or more instrument tracks; a small edit adds at most one.
bool AIChatComponent::isSongShapedPlan(const juce::var& plan) {
    int tracks = 0;
    if (auto* ops = plan.getProperty("timelineOps", {}).getArray())
        for (const auto& op : *ops) {
            const auto name = op.getProperty("op", {}).toString();
            if (name == "addInstrumentTrack" || name == "addTrack")
                ++tracks;
        }
    return tracks >= 2;
}

// A message typed after a built song is an ordinary message: with a hosted provider it asks for an edit plan through
// sendProjectMessage, and none of the suggestions names a song word, so it is never read as a request for a new song.
void AIChatComponent::prefillInput(const juce::String& text) {
    if (inputField.isReadOnly())
        return; // a request is in flight: the box takes nothing until it ends
    inputField.setText(text, juce::dontSendNotification);
    updateInputRowHeight(false);
    inputField.grabKeyboardFocus();
    inputField.setCaretPosition(inputField.getTotalNumChars());
    ++inputFocusRequests_;
}

juce::String AIChatComponent::inputHint() const {
    if (!messages.empty() && messages.back().song && messages.back().song->phase == SongSession::Phase::built)
        return "Ask for a change to this song, or ask why";
    return "Ask for a sound, modules, tracks or automation...";
}

void AIChatComponent::refreshInputHint() {
    inputField.setTextToShowWhenEmpty(inputHint(), synth::ui::chatPaletteFor(*this).mutedText);
}

int AIChatComponent::pendingSongPlanIndex() const {
    for (int i = (int)messages.size() - 1; i >= 0; --i)
        if (messages[(size_t)i].song)
            return messages[(size_t)i].song->phase == SongSession::Phase::ready ? i : -1;
    return -1;
}

void AIChatComponent::refreshUsesLeft(SongSession& session) const {
    const auto usage = accountServicePtr != nullptr ? usageSummaryOf(accountServicePtr->getSnapshot()) : UsageSummary();
    session.usage = {usage.known, usage.used, usage.limit};
}

void AIChatComponent::accountChanged() {
    if (accountServicePtr == nullptr)
        return;
    const auto state = accountServicePtr->getSnapshot().state;
    const bool authChanged = state != lastAuthState_;
    lastAuthState_ = state;
    for (size_t i = 0; i < messages.size(); ++i) {
        auto& session = messages[i].song;
        if (!session || session->phase != SongSession::Phase::ready)
            continue;
        const auto before = session->usage;
        refreshUsesLeft(*session);
        const bool clearError = authChanged && session->noticeIsError;
        if (clearError) {
            session->notice = {};
            session->noticeIsError = false;
        }
        if (clearError || !(before == session->usage))
            refreshSongBubble(i);
    }
    if (authChanged && state == AccountState::SignedIn)
        resumeSongAfterSignIn();
}

bool AIChatComponent::askToSignInForSong(const juce::String& text) {
    if (accountServicePtr == nullptr || !aiService.isCurrentProviderHosted() || !aiService.canPlanSongs() ||
        accountServicePtr->getSnapshot().state == AccountState::SignedIn)
        return false;
    const bool song = pendingSongPlanIndex() >= 0 || shouldPlanSong(text, AIStateMapper::moduleFactoryTypeNames());
    if (!song || !aiService.hasTimelineContext())
        return false;
    messages.push_back({"user", text, ""});
    messages.push_back(
        {"assistant", "Sign in to create a song. Planning is free, and it starts as soon as you are signed in.", ""});
    signInPendingText_ = text;
    updateChatDisplay();
    return true;
}

// The two bubbles of the request that waited are replaced by the request itself, sent again now that the account is
// signed in; anything typed since (a changed chat) means the request is left alone.
void AIChatComponent::resumeSongAfterSignIn() {
    const auto text = signInPendingText_;
    signInPendingText_ = {};
    if (text.isEmpty() || isWaitingForResponse || messages.size() < 2)
        return;
    const auto& user = messages[messages.size() - 2];
    if (user.role != "user" || user.text != text)
        return;
    messages.pop_back();
    messages.pop_back();
    inputField.setText(text, juce::dontSendNotification);
    sendButtonClicked();
}

// The caller (sendButtonClicked) has added the user bubble and put the chat into its waiting state. A message sent
// while a plan waits is a change request to that plan: it becomes a new plan card and the old one is marked replaced.
void AIChatComponent::startSongPlan(const juce::String& text, size_t pendingPlanIndex) {
    const bool changing = pendingPlanIndex < messages.size() && messages[pendingPlanIndex].song != nullptr;
    const auto previous = changing ? messages[pendingPlanIndex].song : nullptr;
    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    const auto id =
        aiService.planSong(text, previous ? SongSession::lengthName(previous->lengthIndex) : "",
                           previous ? SongSession::detailName(previous->detailIndex) : "",
                           previous ? previous->reply.plan.raw : juce::var(),
                           [safeThis, text, pendingPlanIndex](const AIIntegrationService::SongPlanOutcome& outcome) {
                               if (auto* self = safeThis.getComponent())
                                   self->handleSongPlan(text, pendingPlanIndex, outcome);
                           });
    if (isWaitingForResponse)
        activeRequestId = id;
}

void AIChatComponent::handleSongPlan(const juce::String& text, size_t pendingPlanIndex,
                                     const AIIntegrationService::SongPlanOutcome& outcome) {
    using Kind = AIIntegrationService::SongPlanOutcome::Kind;
    if (!isWaitingForResponse)
        return;
    if (outcome.kind == Kind::unsupported) {
        // A service without the song routes: the same text goes the way it always went, after one line saying why
        // there are no steps.
        // The request goes the project.generate way, but the turn stays a song: the user asked for one.
        transcript.updateTurn(activeTurn_, [this, &text](ChatTurn& turn) {
            turn.context = aiService.buildProjectRequestBody(text);
            turn.context.getDynamicObject()->removeProperty("userPrompt");
        });
        messages.push_back(
            {"assistant", "Song steps aren't available on this server, so I'm building it in one go.", ""});
        updateChatDisplay();
        dispatchRequest(text, true, true);
        return;
    }
    if (outcome.kind == Kind::failed) {
        AIProvider::AIResponse failure;
        failure.success = false;
        failure.error = outcome.error;
        handleResponse(failure, true);
        return;
    }

    activeRequestId = {};
    const int elapsed = (int)(juce::Time::getMillisecondCounter() - requestStartMs);
    cancelRequest();
    noteSongPlanTitle(outcome.reply.plan.title);
    auto session = std::make_shared<SongSession>();
    session->requestText = text;
    session->adoptPlan(outcome.reply, true);
    session->sentMelodyName = outcome.sentMelodyName;
    session->turnIndex = activeTurn_ == kNoTurn ? -1 : (int)activeTurn_;
    activeTurn_ = kNoTurn;
    recordSongPlan(session, outcome.reply);
    if (pendingPlanIndex < messages.size() && messages[pendingPlanIndex].song) {
        const auto& old = messages[pendingPlanIndex].song;
        session->requestText = old->requestText;
        session->lengthIndex = old->lengthIndex;
        session->detailIndex = old->detailIndex;
        session->sentMelodyName = old->sentMelodyName;
        old->phase = SongSession::Phase::dismissed;
        old->notice = "Replaced by a newer plan.";
        old->fadeInPending = false;
    }
    refreshUsesLeft(*session);
    messages.push_back({"assistant", kSongPlanLine, ""});
    messages.back().responseMs = elapsed;
    messages.back().song = session;
    messages.back().turnIndex = session->turnIndex;
    updateChatDisplay();
    inputField.grabKeyboardFocus();
}

void AIChatComponent::replanSong(size_t index, int lengthIndex, int detailIndex, const juce::String& changeText,
                                 const juce::String& noticeAfter) {
    if (index >= messages.size() || !messages[index].song)
        return;
    auto session = messages[index].song;
    const int oldLength = session->lengthIndex, oldDetail = session->detailIndex;
    session->lengthIndex = lengthIndex;
    session->detailIndex = detailIndex;
    session->phase = SongSession::Phase::replanning;
    session->notice = {};
    session->noticeIsError = false;
    refreshSongBubble(index);

    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    aiService.planSong(
        changeText.isNotEmpty() ? changeText
                                : juce::String("Keep this song as planned and only change its length and detail."),
        SongSession::lengthName(lengthIndex), SongSession::detailName(detailIndex), session->reply.plan.raw,
        [safeThis, session, index, oldLength, oldDetail, noticeAfter](const AIIntegrationService::SongPlanOutcome& o) {
            auto* self = safeThis.getComponent();
            if (self == nullptr || session->phase != SongSession::Phase::replanning)
                return;
            if (o.kind == AIIntegrationService::SongPlanOutcome::Kind::plan) {
                session->adoptPlan(o.reply, false);
                self->recordSongPlan(session, o.reply);
                session->notice = noticeAfter;
            } else {
                session->lengthIndex = oldLength;
                session->detailIndex = oldDetail;
                session->notice = replanFailureText(o);
                session->noticeIsError = true;
            }
            session->phase = SongSession::Phase::ready;
            self->refreshSongBubble(index);
        });
}

void AIChatComponent::dismissSong(size_t index) {
    if (index >= messages.size() || !messages[index].song)
        return;
    messages[index].song->phase = SongSession::Phase::dismissed;
    refreshSongBubble(index);
}

// Build spends the plan's price. The chat goes into its waiting state (Cancel button, Escape, read-only input) but with
// the build card instead of the thinking line, and without the one-answer timeout.
void AIChatComponent::buildSongAt(size_t index) {
    if (index >= messages.size() || !messages[index].song || isWaitingForResponse)
        return;
    auto session = messages[index].song;
    if (session->phase != SongSession::Phase::ready)
        return;
    session->phase = SongSession::Phase::building;
    session->model = songsteps::BuildModel();
    session->cancelled = false;
    session->failureText = {};
    session->notice = {};
    session->noticeIsError = false;
    session->buildStartMs = juce::Time::getMillisecondCounter();
    session->buildEndMs = 0;
    session->fadeInPending = true;
    messages[index].text = "Building your song.";

    if (onMessageSent)
        onMessageSent();
    setWaiting(true);
    songBuildIndex = (int)index;
    requestStartMs = session->buildStartMs;
    sendButton.setEnabled(false);
    inputField.setReadOnly(true);
    sendButton.setVisible(false);
    cancelFade_.setShown(true);
    spinnerFade_->setShown(true);
    spinnerDot->startPulse(vblankUpdater);
    startTimer(kWaitingStatusIntervalMs);
    updateChatDisplay();

    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    AIIntegrationService::SongBuildCallbacks callbacks;
    callbacks.onEvent = [safeThis, session](const songsteps::StreamEvent& event) {
        if (auto* self = safeThis.getComponent())
            self->handleSongEvent(session, event);
    };
    callbacks.onFinished = [safeThis, session, index](const AIIntegrationService::SongBuildOutcome& outcome) {
        if (auto* self = safeThis.getComponent())
            self->handleSongFinished(index, session, outcome);
    };
    const auto id = aiService.buildSong(session->requestText, session->reply, callbacks);
    if (isWaitingForResponse && songBuildIndex == (int)index)
        activeRequestId = id;
}

void AIChatComponent::handleSongEvent(const std::shared_ptr<SongSession>& session,
                                      const songsteps::StreamEvent& event) {
    if (session->phase != SongSession::Phase::building)
        return;
    recordSongEvent(*session, event);
    // The done and error events end the build in handleSongFinished; the model of the steps only follows the others.
    if (event.type == songsteps::EventType::done || event.type == songsteps::EventType::error)
        return;
    if (!session->model.apply(event))
        return;
    for (size_t i = 0; i < messages.size(); ++i)
        if (messages[i].song == session)
            refreshSongBubble(i);
}

void AIChatComponent::handleSongFinished(size_t index, const std::shared_ptr<SongSession>& session,
                                         const AIIntegrationService::SongBuildOutcome& outcome) {
    using Kind = AIIntegrationService::SongBuildOutcome::Kind;
    if (session->phase != SongSession::Phase::building || index >= messages.size() || messages[index].song != session)
        return;
    session->buildEndMs = juce::Time::getMillisecondCounter();
    const int elapsed = (int)(session->buildEndMs - session->buildStartMs);
    recordSongOutcome(*session, outcome);
    activeRequestId = {};
    cancelRequest();
    if (accountServicePtr != nullptr)
        accountServicePtr->refreshEntitlement();

    switch (outcome.kind) {
    case Kind::applied: {
        session->model.markDone(outcome.done);
        session->phase = SongSession::Phase::built;
        auto& data = messages[index];
        data.text = "Built \"" + session->reply.plan.title + "\".";
        data.responseMs = elapsed;
        data.planJson = juce::JSON::toString(outcome.done.envelope);
        session->detailsText = songsteps::songOriginText(session->requestText, session->sentMelodyName,
                                                         session->reply.plan.melodyTrack.isNotEmpty());
        {
            const auto built = songsteps::buildSongDetailsText(outcome.done.envelope, session->reply.plan.sections);
            if (session->detailsText.isNotEmpty() && built.isNotEmpty())
                session->detailsText += "\n";
            session->detailsText += built;
        }
        data.planOk = true;
        data.planApplied = true;
        data.planPreviewLines = outcome.edit.previewLines;
        data.planNotes = outcome.edit.notes;
        data.planSkippedCount = outcome.edit.skippedCount;
        for (const auto& note : outcome.done.notes)
            data.planNotes.add(note);
        // The host names an unnamed project from the title first, so the project recorded below is the one it now has.
        if (onSongBuilt)
            onSongBuilt(session->reply.plan.title);
        noteSongBuilt(session->reply.plan.title);
        saveCurrentConversationLocally();
        break;
    }
    case Kind::quotaExceeded:
        messages[index].text = kSongPlanLine;
        session->phase = SongSession::Phase::ready;
        session->notice = "You have no uses left this month.";
        session->noticeIsError = true;
        messages.push_back({"assistant", outcome.message, "", false, /*showUpgradeAction=*/true});
        break;
    case Kind::expired:
        messages[index].text = kSongPlanLine;
        session->phase = SongSession::Phase::ready;
        updateChatDisplay();
        replanSong(index, session->lengthIndex, session->detailIndex, {},
                   "That plan had timed out, so it was planned again. Nothing was spent. Press Build to go on.");
        inputField.grabKeyboardFocus();
        return;
    case Kind::cancelled:
        messages[index].text = kSongNotBuiltLine;
        session->phase = SongSession::Phase::failed;
        session->cancelled = true;
        session->model.markFailed("Cancelled", false);
        break;
    case Kind::rejected:
        messages[index].text = kSongNotBuiltLine;
        session->phase = SongSession::Phase::failed;
        session->failureText = "The song was built but could not be applied to the project: " + outcome.message;
        session->model.markFailed(session->failureText, false);
        break;
    case Kind::failed:
        messages[index].text = kSongNotBuiltLine;
        session->phase = SongSession::Phase::failed;
        session->failureText =
            outcome.message.isNotEmpty() ? outcome.message : juce::String("The build could not finish.");
        session->model.markFailed(session->failureText, outcome.refunded);
        break;
    }
    updateChatDisplay();
    inputField.grabKeyboardFocus();
}

// The build card's Cancel, the input row's Cancel and Escape all end here: the card says so at once, the stream is
// closed (the server aborts the remaining calls and keeps the uses charged), and the provider's own Cancelled
// answer is then ignored.
void AIChatComponent::cancelSongBuild() {
    if (songBuildIndex < 0 || (size_t)songBuildIndex >= messages.size() || !messages[(size_t)songBuildIndex].song)
        return;
    const size_t index = (size_t)songBuildIndex;
    auto session = messages[index].song;
    session->phase = SongSession::Phase::failed;
    session->cancelled = true;
    transcript.updateTurn(session->turnIndex < 0 ? kNoTurn : (size_t)session->turnIndex,
                          [](ChatTurn& turn) { turn.error = "Cancelled."; });
    messages[index].text = kSongNotBuiltLine;
    session->buildEndMs = juce::Time::getMillisecondCounter();
    session->model.markFailed("Cancelled", false);
    cancelRequest();
    // The use was spent when the build started and stays spent: re-read the count so the account row shows it.
    if (accountServicePtr != nullptr)
        accountServicePtr->refreshEntitlement();
    updateChatDisplay();
    inputField.grabKeyboardFocus();
}

namespace {

// A build's step list of `count` steps, cycling the kinds the server sends so every icon shows.
std::vector<songsteps::StepInfo> generatedSteps(int count) {
    using Kind = songsteps::StepKind;
    static const Kind kinds[] = {Kind::plan,   Kind::track,   Kind::pattern,  Kind::sections,   Kind::automation,
                                 Kind::module, Kind::connect, Kind::settings, Kind::modulation, Kind::fix};
    static const char* labels[] = {"Plan",         "Kit sound",   "Bass pattern",  "Sections",     "Filter sweep",
                                   "Reverb setup", "Bus routing", "Tempo and key", "Lead vibrato", "Tidy up"};
    std::vector<songsteps::StepInfo> steps;
    for (int i = 0; i < count; ++i) {
        songsteps::StepInfo info;
        info.id = "step:" + juce::String(i);
        info.kind = kinds[i % 10];
        info.label = juce::String(labels[i % 10]) + (i >= 10 ? " " + juce::String(i / 10 + 1) : juce::String());
        steps.push_back(info);
    }
    return steps;
}

} // namespace

// Mirrors what handleSongPlan and handleSongFinished leave in the chat, with the build's events fed straight into the
// model: no provider, no network, no graph change.
bool AIChatComponent::showSongCardForTesting(const juce::String& planDataJson, const juce::String& phase, int stepCount,
                                             int stepsDone, const juce::String& sentMelodyName) {
    songsteps::PlanReply reply;
    juce::String error;
    if (!songsteps::parsePlanReply(planDataJson, reply, error) ||
        (phase != "plan" && phase != "replanning" && phase != "building" && phase != "built"))
        return false;
    auto session = std::make_shared<SongSession>();
    session->requestText = "A song for the card";
    session->adoptPlan(reply, true);
    session->sentMelodyName = sentMelodyName;
    messages.push_back({"assistant", kSongPlanLine, ""});
    messages.back().song = session;
    if (phase == "plan" || phase == "replanning") {
        if (phase == "replanning")
            session->phase = SongSession::Phase::replanning;
        updateChatDisplay();
        return true;
    }

    stepCount = juce::jmax(1, stepCount);
    stepsDone = juce::jlimit(0, stepCount, phase == "built" ? stepCount : stepsDone);
    session->phase = SongSession::Phase::building;
    session->buildStartMs = juce::Time::getMillisecondCounter();
    songsteps::StreamEvent list;
    list.type = songsteps::EventType::steps;
    list.steps = generatedSteps(stepCount);
    session->model.apply(list);
    for (int i = 0; i < stepCount && i <= stepsDone; ++i) {
        songsteps::StreamEvent step;
        step.type = songsteps::EventType::step;
        step.stepId = list.steps[(size_t)i].id;
        step.status = i < stepsDone ? songsteps::StepStatus::done : songsteps::StepStatus::running;
        step.ms = 900 + 37 * i;
        session->model.apply(step);
    }
    messages.back().text = "Building your song.";
    if (phase == "building") {
        // The card's Cancel then runs the real cancelSongBuild (no request is open, so nothing reaches a provider).
        songBuildIndex = (int)messages.size() - 1;
        updateChatDisplay();
        return true;
    }

    songsteps::StreamEvent done;
    done.type = songsteps::EventType::done;
    done.envelope = juce::JSON::parse(R"({"mode":"merge","nodes":[],"connections":[]})");
    done.tracks = (int)reply.plan.tracks.size();
    done.sections = (int)reply.plan.sections.size();
    done.seconds = reply.plan.seconds();
    session->model.markDone(done);
    session->phase = SongSession::Phase::built;
    session->buildEndMs = session->buildStartMs + 52000;
    session->detailsText =
        songsteps::songOriginText(session->requestText, session->sentMelodyName, reply.plan.melodyTrack.isNotEmpty()) +
        "\nDrums: a kit with a two-step pattern in every section.\nBass: a sub line that follows the chords.\n"
        "Lead: a bright synth that enters in the first drop.";
    auto& data = messages.back();
    data.text = "Built \"" + reply.plan.title + "\".";
    data.responseMs = 52000;
    data.planOk = true;
    data.planApplied = true;
    updateChatDisplay();
    return true;
}

} // namespace synth
