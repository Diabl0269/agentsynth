#include "AIChatComponentSteer.h"
#include "AI/AccountUsage.h"
#include "AI/PlanRevert/PlanRevert.h"
#include "AI/SongSteps/SongDetailsText.h"
#include "AIChatComponentAgentAsk.h"
#include "AIChatComponentEditWatch.h"
#include "AIChatComponentPlacement.h"
#include "CardUndoState.h"
#include "SongFollowUps.h"
#include "SpinnerDot.h"

namespace synth {

// Concern: the streams of a song build and of the changes made to it. The first stream stays open while a change
// builds: closing it would cancel the first song, which is what the user keeps when the change fails.

using Kind = AIIntegrationService::SongBuildOutcome::Kind;
using Phase = SongSession::Phase;

int AIChatComponent::Steer::indexOf(const Session& session) const {
    for (size_t i = 0; i < chat.messages.size(); ++i)
        if (session != nullptr && chat.messages[i].song == session)
            return (int)i;
    return -1;
}

void AIChatComponent::Steer::followIndex() {
    if (chat.songBuildIndex >= 0 && live_ != nullptr)
        chat.songBuildIndex = indexOf(live_);
}

// -- starting and stopping
// ---------------------------------------------------------------------------------------------

void AIChatComponent::Steer::build(size_t index, const Session& session) {
    if (live_ != session)
        closeOffer();
    live_ = session;
    session->steering = std::make_shared<SongSteering>();
    auto& steering = *session->steering;
    const int number = steering.chain.begin();
    steering.builds.push_back({{}, session->reply, session->requestText, std::nullopt});
    session->openSection = {}; // the finished card starts closed
    session->model = songsteps::BuildModel();
    session->failureText = {};
    session->rejectedResult.reset();
    chat.messages[index].text = "Building your song.";
    startWait(session);

    auto callbacks = callbacksFor(session, number);
    callbacks.placement = Placing::songRequest(*session);
    const auto id = chat.aiService.buildSong(session->requestText, session->reply, callbacks);
    if (!steering.over && steering.chain.build(number).state == songsteps::SongBuildChain::State::running)
        steering.builds[(size_t)number].request = id;
}

// The chat waits for a song: the build card stands in for the thinking line, and the one-answer timeout is off.
void AIChatComponent::Steer::startWait(const Session& session) {
    session->phase = Phase::building;
    session->cancelled = false;
    session->notice = {};
    session->noticeIsError = false;
    session->usesToSay = 0;
    session->buildStartMs = juce::Time::getMillisecondCounter();
    session->buildEndMs = 0;
    chat.songBuildIndex = indexOf(session);
    chat.beginWaiting();
}

void AIChatComponent::Steer::cancelStreams(SongSteering& steering) {
    for (int n = 0; n < (int)steering.builds.size(); ++n)
        if (const auto id = std::exchange(steering.builds[(size_t)n].request, {}); id.value != 0)
            chat.aiService.cancelRequest(id);
}

void AIChatComponent::Steer::stop(const Session& session) {
    const auto keep = session->steering; // a card shown for a test has none
    const bool songIsIn = keep != nullptr && !keep->songs.empty();
    int lost = session->model.spent().value_or(session->reply.units);
    if (keep != nullptr) {
        lost = keep->usesSpent();
        for (const auto& song : keep->songs)
            lost -= keep->usesOf((size_t)song.build);
        keep->over = true;
        if (const auto asking = std::exchange(keep->asking, {}); asking.value != 0)
            chat.aiService.cancelRequest(asking);
        cancelStreams(*keep);
        setOffer(session, Offer::none);
    }
    session->buildEndMs = juce::Time::getMillisecondCounter();
    const int index = indexOf(session);
    if (songIsIn && index >= 0) {
        showBuilt((size_t)index, session);
        session->notice = "The change was stopped.";
        if (lost > 0)
            session->notice << " It used " << lost << (lost == 1 ? " use." : " uses.");
        return;
    }
    session->phase = Phase::failed;
    session->cancelled = true;
    session->usesToSay = lost;
    if (keep != nullptr)
        session->reply = keep->builds.front().reply; // the plan the token builds
    session->model.markFailed("Cancelled", false);
}

void AIChatComponent::Steer::leave() {
    const auto live = std::exchange(live_, nullptr);
    if (live != nullptr && live->phase == Phase::building) {
        live_ = live;
        chat.cancelSongBuild();
        live_ = nullptr;
    }
    for (const auto& message : chat.messages) {
        if (message.song == nullptr || message.song->steering == nullptr)
            continue;
        auto& steering = *message.song->steering;
        steering.over = true;
        steering.held.reset();
        if (const auto asking = std::exchange(steering.asking, {}); asking.value != 0)
            chat.aiService.cancelRequest(asking);
        cancelStreams(steering);
        if (steering.offer != Offer::none)
            setOffer(message.song, Offer::none);
    }
}

void AIChatComponent::Steer::quit() {
    for (const auto& message : chat.messages)
        if (message.song != nullptr && message.song->steering != nullptr) {
            message.song->steering->over = true; // first: a cancelled request may answer at once
            cancelStreams(*message.song->steering);
            if (const auto asking = message.song->steering->asking; asking.value != 0)
                chat.aiService.cancelRequest(asking);
        }
}

// -- the streams
// -------------------------------------------------------------------------------------------------------

AIIntegrationService::SongBuildCallbacks AIChatComponent::Steer::callbacksFor(const Session& session, int number) {
    juce::Component::SafePointer<AIChatComponent> safeThis(&chat);
    // Build again gives the session new steering, so a late answer from an earlier stream is dropped.
    const auto keep = session->steering;
    AIIntegrationService::SongBuildCallbacks callbacks;
    callbacks.onEvent = [safeThis, session, keep, number](const songsteps::StreamEvent& event) {
        if (auto* self = safeThis.getComponent(); self != nullptr && session->steering == keep)
            self->steer_->onEvent(session, number, event);
    };
    callbacks.onArrival = [safeThis, session, keep, number] {
        auto* self = safeThis.getComponent();
        return self != nullptr && session->steering == keep ? self->steer_->onArrival(session, number)
                                                            : AIIntegrationService::SongArrival::discard;
    };
    callbacks.onFinished = [safeThis, session, keep, number](const Outcome& outcome) {
        if (auto* self = safeThis.getComponent(); self != nullptr && session->steering == keep)
            self->steer_->onFinished(session, number, outcome);
    };
    return callbacks;
}

void AIChatComponent::Steer::onEvent(const Session& session, int number, const songsteps::StreamEvent& event) {
    auto& steering = *session->steering;
    if (steering.over)
        return;
    chat.recordSongEvent(*session, event);
    if (!steering.chain.apply(number, event))
        return; // a done or error line is settled when the stream's outcome arrives
    // The server took the change's price before this line: the usage count and the next offer read the new number.
    if (event.type == songsteps::EventType::steps && number > 0 && chat.accountServicePtr != nullptr)
        chat.accountServicePtr->refreshEntitlement();
    showRunning(session);
}

// A second song never goes on top of the first: it is held until the first one is taken out in the same undo step.
AIIntegrationService::SongArrival AIChatComponent::Steer::onArrival(const Session& session, int number) const {
    using Arrival = AIIntegrationService::SongArrival;
    const auto& steering = *session->steering;
    if (steering.over || !steering.chain.wantsSong(number))
        return Arrival::discard;
    return steering.songs.empty() ? Arrival::apply : Arrival::hold;
}

void AIChatComponent::Steer::onFinished(const Session& session, int number, const Outcome& outcome) {
    const auto keep = session->steering;
    auto& steering = *keep;
    if (steering.over || indexOf(session) < 0)
        return;
    auto& build = steering.builds[(size_t)number];
    build.request = {};
    switch (outcome.kind) {
    case Kind::applied:
        songIsIn(session, number, outcome.done, outcome.edit);
        break;
    case Kind::held:
        steering.held = SongSteering::Held{number, outcome.done};
        steering.chain.dropped(number); // its stream is over; putIn() counts it as delivered
        land(session);
        break;
    case Kind::superseded:
        if (steering.chain.build(number).state == songsteps::SongBuildChain::State::running)
            steering.chain.dropped(number);
        break;
    case Kind::rejected:
        session->rejectedResult = std::make_shared<const songsteps::StreamEvent>(outcome.done);
        steering.rejected = number;
        [[fallthrough]];
    case Kind::failed:
    case Kind::cancelled:
    case Kind::expired:
    case Kind::quotaExceeded:
        // A stream that ends without a refund, a dropped connection too, is charged by the steps begun. A rejected
        // song arrived, so it costs its price.
        if (!outcome.refunded && (outcome.kind == Kind::cancelled || outcome.kind == Kind::failed))
            build.cancelledAt = steering.chain.build(number).model.spent();
        build.refunded = outcome.refunded;
        build.paid = !outcome.refunded && (outcome.httpStatus < 400 || steering.chain.build(number).stepsKnown);
        steering.chain.failed(number, outcome.message, outcome.refunded);
        if (number > 0 && number == steering.chain.count() - 1)
            changeEnded(session, number, outcome);
        break;
    }
    settle(session, outcome);
}

// A song that went into the project becomes what the card describes. While a change of it still builds the card keeps
// building, so its words and its phase wait for settle().
void AIChatComponent::Steer::songIsIn(const Session& session, int number, const songsteps::StreamEvent& done,
                                      const ProjectEditResult& edit) {
    auto& steering = *session->steering;
    auto& data = chat.messages[(size_t)indexOf(session)];
    const bool first = steering.songs.empty();
    steering.chain.delivered(number, done);
    steering.songs.push_back({number, done, edit});
    steering.songShown = steering.songs.size() - 1;
    adopt(data, session, steering.songs.back());
    if (first)
        chat.rememberApplied(data, edit); // a swap tells the edit watch about its two halves as one (putIn)
    if (steering.offer == Offer::making && number == steering.chain.count() - 1)
        setOffer(session, Offer::none);

    Outcome outcome;
    outcome.kind = Kind::applied;
    outcome.done = done;
    outcome.edit = edit;
    chat.recordSongOutcome(*session, outcome);
    const auto& title = steering.builds[(size_t)number].reply.plan.title;
    // The host names an unnamed project from the title first, so the project recorded below is the one it now has.
    if (chat.onSongBuilt)
        chat.onSongBuilt(title);
    chat.noteSongBuilt(title);
    chat.saveCurrentConversationLocally();
}

// Everything the message keeps about the song in the project: its plan to apply again, its details, its undo.
void AIChatComponent::Steer::adopt(MessageData& data, const Session& session, const SongSteering::Song& song) {
    const auto& build = session->steering->builds[(size_t)song.build];
    session->reply = build.reply;
    juce::var envelope = song.done.envelope.clone(); // taking the follow-ups out must not change the song kept
    const auto details = songsteps::buildSongDetails(build.words, session->sentMelodyName, build.reply.plan.melodyTrack,
                                                     envelope, build.reply.plan.sections);
    session->details = details.toVar();
    session->detailsText = details.plainText(true);
    data.followUps = takeFollowUps(envelope, chat.aiService.projectSoundNames());
    if (data.followUps.empty())
        data.followUps = songsteps::songFollowUps(build.reply.plan);
    data.planJson = juce::JSON::toString(envelope);
    data.planOk = true;
    data.planApplied = true;
    data.planPreviewLines = song.edit.previewLines;
    data.planNotes = song.edit.notes;
    data.planSkippedCount = song.edit.skippedCount;
    for (const auto& note : song.done.notes)
        data.planNotes.add(note);
    data.cardUndo = song.edit.liveBefore != nullptr && song.edit.liveAfter != nullptr
                        ? std::make_shared<CardUndoState>(CardUndoState{song.edit.liveBefore, song.edit.liveAfter})
                        : nullptr;
    session->canApplyAgain = true;
    session->undone = false;
    session->undoable = data.cardUndo != nullptr && data.cardUndo->usable();
}

// The change stream ended without a song. The first song goes on, or is already in; the box says why.
void AIChatComponent::Steer::changeEnded(const Session& session, int number, const Outcome& outcome) {
    auto& steering = *session->steering;
    const bool started = steering.chain.build(number).stepsKnown;
    if (outcome.kind == Kind::cancelled) {
        setOffer(session, Offer::none); // the provider went away
        return;
    }
    if (!started && outcome.httpStatus >= 400) {
        const auto refusal = songsteps::changeRefusal(outcome.httpStatus, outcome.code, true);
        steering.outOfUses = refusal.outOfUses;
        if (refusal.outOfUses && chat.accountServicePtr != nullptr) {
            const auto usage = usageSummaryOf(chat.accountServicePtr->getSnapshot());
            steering.leftWhenRefused = usage.known ? usage.left : -1;
            chat.accountServicePtr->refreshEntitlement(); // the count shown was too high
        }
        if (refusal.offerStays) {
            steering.problem = refusal.text;
            setOffer(session, Offer::offered);
        } else {
            refuse(session, refusal.text, refusal.canAskAgain);
        }
        return;
    }
    if (chat.accountServicePtr != nullptr)
        chat.accountServicePtr->refreshEntitlement(); // the uses may be back
    const int units = steering.usesOf((size_t)number);
    juce::String uses;
    if (units > 0 && (started || outcome.refunded)) // before its first line nobody here knows what was taken
        uses = outcome.refunded ? (units == 1 ? "Its use was returned. " : "Its uses were returned. ")
                                : "It used " + juce::String(units) + (units == 1 ? " use. " : " uses. ");
    refuse(session, "The change could not be made. " + uses + "The song goes on as planned.", true);
}

// -- where the build stands
// --------------------------------------------------------------------------------------------

// The card follows the build that will bring the song: a change's once its steps are known, the first one's again when
// the change failed.
void AIChatComponent::Steer::showRunning(const Session& session) {
    auto& steering = *session->steering;
    if (const int shown = steering.chain.shown(); shown >= 0 && session->phase == Phase::building) {
        session->model = steering.chain.build(shown).model;
        session->reply = steering.builds[(size_t)shown].reply;
    }
    syncField();
    if (const int index = indexOf(session); index >= 0)
        chat.refreshSongBubble((size_t)index);
}

void AIChatComponent::Steer::settle(const Session& session, const Outcome& last) {
    const auto keep = session->steering;
    showRunning(session);
    if (keep->chain.isAlive() || session->phase != Phase::building)
        return;
    session->buildEndMs = juce::Time::getMillisecondCounter();
    const auto index = (size_t)indexOf(session);
    if (keep->songs.empty()) {
        endWithoutSong(index, session, last);
        return;
    }
    showBuilt(index, session);
    cancelStreams(*keep); // an older stream has nothing left to bring
    chat.cancelRequest();
    Outcome outcome;
    outcome.kind = Kind::applied;
    chat.agentAsks_->songFinished(*session, outcome);
    if (chat.accountServicePtr != nullptr)
        chat.accountServicePtr->refreshEntitlement();
    chat.updateChatDisplay();
    chat.inputField.grabKeyboardFocus();
}

void AIChatComponent::Steer::showBuilt(size_t index, const Session& session) {
    const auto& steering = *session->steering;
    const auto& song = steering.songs[steering.songShown];
    session->reply = steering.builds[(size_t)song.build].reply;
    session->model = steering.chain.build(song.build).model;
    session->phase = Phase::built;
    auto& data = chat.messages[index];
    data.text = "Built \"" + session->reply.plan.title + "\".";
    if (session->buildEndMs != 0)
        data.responseMs = (int)(session->buildEndMs - session->buildStartMs);
}

// The refused song is in after all (Apply again on its card): it is the card's song, like one that just arrived.
void AIChatComponent::Steer::rejectedWentIn(size_t index, const Session& session, const ProjectEditResult& edit) {
    const auto done = *std::exchange(session->rejectedResult, nullptr);
    session->failureText = {};
    session->notice = {};
    session->noticeIsError = false;
    songIsIn(session, session->steering->rejected, done, edit);
    showBuilt(index, session);
    chat.updateChatDisplay();
}

// Cmd+Z of a swap puts the first song back, and Shift+Cmd+Z the changed one: the card then describes that one.
void AIChatComponent::Steer::followUndo(size_t index, const planrevert::PlanSnapshot& current) {
    const auto session = chat.messages[index].song;
    if (session == nullptr || session->steering == nullptr || session->steering->songs.size() < 2)
        return;
    auto& steering = *session->steering;
    const auto now = current.asVar();
    for (size_t i = steering.songs.size(); i-- > 0;) {
        const auto& edit = steering.songs[i].edit;
        if (edit.liveBefore == nullptr || edit.liveAfter == nullptr ||
            planrevert::stateOf(edit.liveBefore->asVar(), edit.liveAfter->asVar(), now) !=
                planrevert::PlanState::applied)
            continue;
        if (i == steering.songShown)
            return;
        steering.songShown = i;
        const auto reply = session->reply;
        adopt(chat.messages[index], session, steering.songs[i]);
        if (session->phase == Phase::built) {
            session->notice = {};
            showBuilt(index, session);
        } else {
            session->reply = reply;
        }
        chat.refreshSongBubble(index);
        return;
    }
}

void AIChatComponent::Steer::dropSnapshots(SongSession& session) {
    if (session.steering != nullptr)
        for (auto& song : session.steering->songs)
            song.edit.liveBefore = song.edit.liveAfter = nullptr;
}

// -- the message field
// -------------------------------------------------------------------------------------------------

bool AIChatComponent::Steer::takesMessage() const {
    return chat.songBuildIndex >= 0 && live_ != nullptr && live_->phase == Phase::building &&
           live_->steering != nullptr && !live_->steering->over && !chat.projectLoading_ && !chat.needsSignIn() &&
           live_->steering->chain.changeableBuildId().isNotEmpty();
}

// Open while the running build can be changed, with Send in its usual place: the card has the build's own Cancel. A
// server that names no build leaves the field read-only, as it always was.
void AIChatComponent::Steer::syncField() {
    const bool open = takesMessage();
    if (chat.songBuildIndex < 0 || chat.inputField.isReadOnly() != open)
        return;
    const bool cancelHadKeys = chat.cancelButton.hasKeyboardFocus(false);
    chat.inputField.setReadOnly(!open);
    chat.sendButton.setVisible(open);
    chat.sendButton.setEnabled(open);
    chat.cancelFade_.setShown(!open);
    if (cancelHadKeys && open)
        chat.inputField.grabKeyboardFocus();
    chat.refreshInputHint();
}

} // namespace synth
