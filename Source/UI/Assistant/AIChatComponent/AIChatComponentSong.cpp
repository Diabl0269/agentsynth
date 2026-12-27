#include "AI/PlanRejectionReasons.h"
#include "AI/SongSteps/SongDetailsText.h"
#include "AIChatComponent.h"
#include "AIChatComponentAgentAsk.h"
#include "AIChatComponentCardReply.h"
#include "AIChatComponentPlacement.h"
#include "AIChatComponentSteer.h"
#include "AIChatComponentWordReply.h"
#include "AIChatNotice.h"
#include "ChatQuestion.h"
#include "SongFollowUps.h"
#include "UI/Assistant/AIChatComponent/CardUndoState.h"
#include "UI/Assistant/ChatPalette.h"
#include "UI/Timeline/DrawnMuted.h"
#include "UI/Timeline/TrackColour.h"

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
    case Kind::TrialExhausted:
        return "Your free trial is used up. Sign in to update the plan.";
    case Kind::Network:
        return "The plan could not be updated. Check your connection and try again.";
    case Kind::Timeout:
        return "No answer, so the plan is unchanged. Try again.";
    case Kind::Quota:
        return "You have no uses left this month.";
    case Kind::Server:
    case Kind::RateLimit:
    case Kind::ServiceCapacityExceeded:
    case Kind::Schema:
    case Kind::Cancelled:
    case Kind::None:
        break;
    }
    return "The plan could not be updated. Try again in a moment.";
}

} // namespace

// A new song is asked for in words that name one ("a song", "an instrumental") or a style ("dark drum and bass") with
// nothing in them that edits what already exists. Edits keep the single project.generate request: "add a filter to
// the lead" names a module, "make the bass darker" is an edit verb, and "add a bass line to the song" has an edit verb
// and no creation verb. A question that names a song or a style ("what key is this song in?") asks for neither.
bool AIChatComponent::shouldPlanSong(const juce::String& text, const juce::StringArray& moduleTypeNames) {
    if (chatquestion::isQuestion(text))
        return false;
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

juce::String AIChatComponent::inputHint() const {
    if (steer_ != nullptr && steer_->takesMessage())
        return "Change something while it builds";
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

// The caller (sendButtonClicked) has added the user bubble and put the chat into its waiting state. A message sent
// while a plan waits is a change request to that plan: it becomes a new plan card and the old one is marked replaced.
void AIChatComponent::startSongPlan(const juce::String& text, size_t pendingPlanIndex) {
    const bool changing = pendingPlanIndex < messages.size() && messages[pendingPlanIndex].song != nullptr;
    const auto previous = changing ? messages[pendingPlanIndex].song : nullptr;
    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    // The user's words route the request; the model also gets the context of the card a reply is on top of.
    const auto id = aiService.planSong(
        wordReplies_->modelText(text), previous ? SongSession::lengthName(previous->lengthIndex) : "",
        previous ? SongSession::detailName(previous->detailIndex) : "",
        previous ? previous->reply.plan.raw : juce::var(),
        [safeThis, text, previous](const AIIntegrationService::SongPlanOutcome& outcome) {
            if (auto* self = safeThis.getComponent())
                self->handleSongPlan(text, previous, outcome);
        });
    if (isWaitingForResponse)
        activeRequestId = id;
}

void AIChatComponent::handleSongPlan(const juce::String& text, const std::shared_ptr<SongSession>& previous,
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
    const auto retried = takeRetriedNotice();
    noteSongPlanTitle(outcome.reply.plan.title);
    auto session = std::make_shared<SongSession>();
    session->requestText = text;
    session->adoptPlan(outcome.reply, true);
    session->sentMelodyName = outcome.sentMelodyName;
    session->sentMelodyClip = outcome.sentMelodyClip;
    session->turnIndex = activeTurn_ == kNoTurn ? -1 : (int)activeTurn_;
    activeTurn_ = kNoTurn;
    recordSongPlan(session, outcome.reply);
    // The plan being changed is found by identity: a notice erased since the request went out moves every index.
    if (previous != nullptr) {
        const auto& old = previous;
        session->requestText = old->requestText;
        session->lengthIndex = old->lengthIndex;
        session->detailIndex = old->detailIndex;
        session->sentMelodyName = old->sentMelodyName;
        session->sentMelodyClip = old->sentMelodyClip;
        old->phase = SongSession::Phase::dismissed;
        old->notice = "Replaced by a newer plan.";
        old->fadeInPending = false;
    }
    session->place = previous != nullptr ? previous->place : nullptr;
    placing_->planSong(*session);
    messages.push_back({"assistant", kSongPlanLine, ""});
    messages.back().responseMs = elapsed;
    cardReply_->stamp(messages.back());
    messages.back().song = session;
    messages.back().turnIndex = session->turnIndex;
    updateChatDisplay();
    crossFadeTo(messages.size() - 1, retried);
    inputField.grabKeyboardFocus();
    agentAsks_->songPlanned(messages.size() - 1);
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
                self->placing_->planSong(*session);
                self->recordSongPlan(session, o.reply);
                session->notice = noticeAfter;
            } else {
                session->lengthIndex = oldLength;
                session->detailIndex = oldDetail;
                session->notice = replanFailureText(o);
                session->noticeIsError = true;
                if (o.error.kind == AIProvider::AIErrorKind::Auth ||
                    o.error.kind == AIProvider::AIErrorKind::TrialExhausted)
                    session->needsSignIn = self->needsSignIn();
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
    if (holdBuildForSignIn(session)) {
        refreshSongBubble(index);
        return;
    }
    removeNotices([&session](const ChatNotice& n) { return n.song == session; });
    for (index = 0; index < messages.size() && messages[index].song != session;)
        ++index;
    session->fadeInPending = true;
    if (onMessageSent)
        onMessageSent();
    steer_->build(index, session);
}

// A saved chat can come back in another project, where the id names some other clip, so a restored session also needs
// the clip to carry the melody's name (as it was sent: cut at kMaxMelodyNameLength).
synth::ClipId AIChatComponent::songMelodyClip(const SongSession& session) const {
    const auto* doc = aiService.getTimelineDoc();
    const synth::ClipId id{session.sentMelodyClip};
    if (doc == nullptr || !id.isValid())
        return {};
    const auto* clip = doc->getClip(id);
    if (clip == nullptr)
        return {};
    if (session.melodyClipNeedsNameMatch &&
        clip->name.substring(0, songsteps::kMaxMelodyNameLength) != session.sentMelodyName)
        return {};
    return id;
}

// No stream brought a song: the card says why, or the plan waits for Build again when nothing was spent.
void AIChatComponent::Steer::endWithoutSong(size_t index, const Session& session, const Outcome& last) {
    using Kind = Outcome::Kind;
    const auto& steering = *session->steering;
    auto outcome = last;
    // Only the first build can fall back to its plan; a change that was refused after the first song failed cannot.
    if (steering.builds.size() > 1 &&
        (last.kind == Kind::expired || last.kind == Kind::quotaExceeded || last.kind == Kind::superseded)) {
        outcome.kind = Kind::failed;
        outcome.message = last.kind == Kind::superseded ? "The changed song did not arrive." : last.message;
    }
    chat.recordSongOutcome(*session, outcome);
    chat.cancelRequest();
    chat.agentAsks_->songFinished(*session, outcome);
    if (chat.accountServicePtr != nullptr)
        chat.accountServicePtr->refreshEntitlement();
    if (session->steering->offer != Offer::none)
        setOffer(session, Offer::none);

    auto& text = chat.messages[index].text;
    text = kSongNotBuiltLine;
    session->phase = SongSession::Phase::failed;
    session->reply = steering.builds.front().reply;
    session->usesToSay = outcome.kind == Kind::cancelled ? steering.usesSpent() : steering.usesReturned();
    switch (outcome.kind) {
    case Kind::quotaExceeded: {
        text = kSongPlanLine;
        session->phase = SongSession::Phase::ready;
        auto notice = chat.makeLimitNotice();
        notice->song = session;
        chat.pushNotice(std::move(notice));
        break;
    }
    case Kind::expired:
        text = kSongPlanLine;
        session->phase = SongSession::Phase::ready;
        chat.updateChatDisplay();
        chat.replanSong(index, session->lengthIndex, session->detailIndex, {},
                        "That plan had timed out, so it was planned again. Nothing was spent. Press Build to go on.");
        chat.inputField.grabKeyboardFocus();
        return;
    case Kind::cancelled:
        session->cancelled = true;
        session->model.markFailed("Cancelled", false);
        break;
    case Kind::rejected:
        session->failureText =
            planrejection::couldNot("The song was built but could not be applied to the project", outcome.message);
        session->model.markFailed(session->failureText, false);
        break;
    default:
        session->failureText =
            outcome.message.isNotEmpty() ? outcome.message : juce::String("The build could not finish.");
        session->model.markFailed(session->failureText, steering.usesReturned() > 0);
        break;
    }
    chat.showEndedBuild(index, *session);
    chat.inputField.grabKeyboardFocus();
}

// The new card is drawn without its end buttons first, so they fade into the row the running card had.
void AIChatComponent::showEndedBuild(size_t index, SongSession& session) {
    session.holdActions = true;
    updateChatDisplay();
    session.holdActions = false;
    refreshSongBubble(index);
}

// The same plan and token again, charged like any build; a token that has run out takes the expired path, which plans
// again and waits for Build, so it cannot loop. Signed out, the plan card comes back and builds after sign-in.
void AIChatComponent::buildSongAgain(size_t index) {
    if (index >= messages.size() || !messages[index].song)
        return;
    auto session = messages[index].song;
    if (session->phase != SongSession::Phase::failed)
        return; // a second press: the first one already took the card out of this phase
    if (isWaitingForResponse || projectLoading_) {
        session->notice = "Wait for the current answer to finish, then build again.";
        session->noticeIsError = true;
        refreshSongBubble(index);
        return;
    }
    messages[index].text = kSongPlanLine;
    session->phase = SongSession::Phase::ready;
    session->rejectedResult.reset();
    session->notice = {};
    updateChatDisplay();
    buildSongAt(index);
}

AIChatComponent::SongHooks AIChatComponent::makeSongHooks(size_t i) {
    SongHooks hooks;
    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    // The card is deleted by the redraw these trigger, so each runs on the next message-loop turn.
    auto later = [safeThis](std::function<void(AIChatComponent&)> action) {
        juce::MessageManager::callAsync([safeThis, action] {
            if (auto* self = safeThis.getComponent())
                action(*self);
        });
    };
    hooks.onBuild = [later, i] { later([i](AIChatComponent& c) { c.buildSongAt(i); }); };
    hooks.onCancelPlan = [later, i] { later([i](AIChatComponent& c) { c.dismissSong(i); }); };
    hooks.onBuildAgain = [later, i] { later([i](AIChatComponent& c) { c.buildSongAgain(i); }); };
    hooks.onCancelBuild = [later] { later([](AIChatComponent& c) { c.cancelSongBuild(); }); };
    hooks.onApplyAgain = [later, i] { later([i](AIChatComponent& c) { c.applySongAgain(i); }); };
    hooks.probeUndo = cardUndoHooks(i).probe;
    hooks.onUndo = [later, i](bool keepMine) { later([i, keepMine](AIChatComponent& c) { c.undoSong(i, keepMine); }); };
    hooks.onPlay = [safeThis] {
        if (auto* self = safeThis.getComponent(); self != nullptr && self->onPlaySong)
            self->onPlaySong();
    };
    // Track names are unique in a song (the engine refuses a second track of one name), so the name finds the track.
    hooks.trackColour = [safeThis](const juce::String& name) -> std::optional<juce::Colour> {
        const auto* doc = safeThis != nullptr ? safeThis->aiService.getTimelineDoc() : nullptr;
        if (doc == nullptr)
            return std::nullopt;
        const auto& tracks = doc->getTracks();
        for (int row = 0; row < (int)tracks.size(); ++row)
            if (const auto& track = tracks[(size_t)row]; track.name == name)
                return synth::ui::drawnTrackColour(
                    track, row, synth::ui::DrawnMuteStates::read(*doc, nullptr).trackMuted(track.id));
        return std::nullopt;
    };
    // The session is held by the message, not the card, so the closures hold it too and read the open project each
    // time.
    const auto session = i < messages.size() ? messages[i].song : nullptr;
    hooks.onOffer = [later, session](int serial, SongOfferAction action) {
        later([session, serial, action](AIChatComponent& c) { c.steer_->pressed(session, serial, action); });
    };
    hooks.melodyClipPresent = [safeThis, session] {
        return session != nullptr && safeThis != nullptr && safeThis->songMelodyClip(*session).isValid();
    };
    hooks.onShowMelodyClip = [safeThis, session] {
        if (session == nullptr || safeThis == nullptr)
            return false;
        const auto clip = safeThis->songMelodyClip(*session);
        if (!clip.isValid() || !safeThis->onShowMelodyClip)
            return false;
        safeThis->onShowMelodyClip(clip);
        return true;
    };
    hooks.onReplan = [later, i](int length, int detail) {
        later([i, length, detail](AIChatComponent& c) { c.replanSong(i, length, detail, {}, {}); });
    };
    // At once, unlike the rest: the card stays, and a second arrow press has to start from the first one's choice.
    hooks.onPlace = [safeThis, i](planplace::Choice choice) {
        if (auto* self = safeThis.getComponent())
            self->placing_->pickSong(i, choice);
    };
    return hooks;
}

// The build card's Cancel, the input row's Cancel and Escape all end here: the card says so at once, every stream is
// closed (the server aborts the remaining calls and charges only for the steps begun), and the provider's own Cancelled
// answers are then ignored.
void AIChatComponent::cancelSongBuild() {
    if (songBuildIndex < 0 || (size_t)songBuildIndex >= messages.size() || !messages[(size_t)songBuildIndex].song)
        return;
    const size_t index = (size_t)songBuildIndex;
    auto session = messages[index].song;
    agentAsks_->cancelled();
    steer_->stop(session);
    if (session->phase == SongSession::Phase::failed) {
        transcript.updateTurn(session->turnIndex < 0 ? kNoTurn : (size_t)session->turnIndex,
                              [](ChatTurn& turn) { turn.error = "Cancelled."; });
        messages[index].text = kSongNotBuiltLine;
    }
    cancelRequest();
    // The server gives the rest of the price back once it sees the stream closed, which can take a few seconds when a
    // change was building too: read the count now and again after that.
    if (accountServicePtr != nullptr) {
        accountServicePtr->refreshEntitlement();
        juce::Timer::callAfterDelay(6000, [safeThis = juce::Component::SafePointer<AIChatComponent>(this)] {
            if (safeThis != nullptr && safeThis->accountServicePtr != nullptr)
                safeThis->accountServicePtr->refreshEntitlement();
        });
    }
    showEndedBuild(index, *session);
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

// Mirrors what handleSongPlan and Steer::settle leave in the chat, with the build's events fed straight into the
// model: no provider, no network, no graph change.
bool AIChatComponent::showSongCardForTesting(const juce::String& planDataJson, const juce::String& phase, int stepCount,
                                             int stepsDone, const juce::String& sentMelodyName,
                                             const juce::String& envelopeJson, std::int64_t melodyClip) {
    songsteps::PlanReply reply;
    juce::String error;
    if (!songsteps::parsePlanReply(planDataJson, reply, error) ||
        (phase != "plan" && phase != "replanning" && phase != "building" && phase != "built"))
        return false;
    auto session = std::make_shared<SongSession>();
    session->requestText = "A song for the card";
    session->adoptPlan(reply, true);
    session->sentMelodyName = sentMelodyName;
    session->sentMelodyClip = melodyClip;
    placing_->planSong(*session);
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
    // `spent` as the server sends it: the plan call first, the rest spread over the steps.
    const auto spentAfter = [units = session->reply.units, stepCount](int begun) {
        return 1 + juce::jmax(0, units - 1) * begun / juce::jmax(1, stepCount);
    };
    list.spent = spentAfter(0);
    session->model.apply(list);
    for (int i = 0; i < stepCount && i <= stepsDone; ++i) {
        songsteps::StreamEvent step;
        step.type = songsteps::EventType::step;
        step.stepId = list.steps[(size_t)i].id;
        step.status = i < stepsDone ? songsteps::StepStatus::done : songsteps::StepStatus::running;
        step.ms = 900 + 37 * i;
        step.spent = spentAfter(i + 1);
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
    messages.back().followUps = songsteps::songFollowUps(reply.plan);
    session->buildEndMs = session->buildStartMs + 52000;
    auto details = songsteps::buildSongDetails(session->requestText, session->sentMelodyName, reply.plan.melodyTrack,
                                               juce::JSON::parse(envelopeJson), {});
    // Without an envelope the rows come from the plan's own tracks, so a card in a test-mode launch still has parts.
    if (details.tracks.empty())
        for (const auto& track : reply.plan.tracks)
            details.tracks.push_back({track.name, track.instrument + ", " + track.sound,
                                      reply.plan.melodyTrack.isNotEmpty() && track.name == reply.plan.melodyTrack});
    session->details = details.toVar();
    session->detailsText = details.plainText(true);
    auto& data = messages.back();
    data.text = "Built \"" + reply.plan.title + "\".";
    data.responseMs = 52000;
    data.planOk = true;
    data.planApplied = true;
    if (envelopeJson.isNotEmpty()) {
        const auto result = aiService.applyProjectEdit(juce::JSON::parse(envelopeJson));
        if (!result.ok)
            return false;
        rememberApplied(data, result);
        session->undoable = data.cardUndo != nullptr && data.cardUndo->usable();
        data.planJson = juce::JSON::toString(juce::JSON::parse(envelopeJson));
        session->canApplyAgain = true;
        saveCurrentConversationLocally();
    }
    updateChatDisplay();
    return true;
}

} // namespace synth
