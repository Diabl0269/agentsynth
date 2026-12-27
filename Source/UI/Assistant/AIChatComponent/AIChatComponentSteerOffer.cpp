#include "AI/AccountUsage.h"
#include "AI/PlanRejectionReasons.h"
#include "AI/PlanRevert/PlanRevert.h"
#include "AIChatComponentEditWatch.h"
#include "AIChatComponentPlacement.h"
#include "AIChatComponentSteer.h"
#include "CardUndoState.h"

namespace synth {

// Concern: the offer on a song's card, from the message in the field to the changed song in the project. Nothing is
// spent before confirm().

using Action = SongChangeOfferView::Action;
using Phase = SongSession::Phase;

namespace {

constexpr size_t kMaxMovedNamed = 3;
const juce::String kGoesOn = "The song goes on as planned.";

juce::String movedText(const juce::StringArray& moved) {
    if (moved.size() == 1)
        return "You changed " + moved[0] + " after this song went in.";
    juce::StringArray named(moved);
    if (named.size() > (int)kMaxMovedNamed)
        named.removeRange((int)kMaxMovedNamed, named.size());
    return "You changed " + juce::String(moved.size()) +
           " things after this song went in: " + named.joinIntoString(", ") +
           (moved.size() > named.size() ? " and more." : ".");
}

// What the user changed, as the question names it: a part the song brought and they edited is named by the part alone.
juce::String nameOf(const planrevert::Conflict& conflict) {
    return conflict.setting == planrevert::kWholePart ? conflict.part : (conflict.part + " " + conflict.setting).trim();
}

void addButtons(SongChangeOfferView& view, const char* replaceAll, const char* keep, const char* keepTooltip) {
    view.question = true;
    view.primary = "Replace, keep mine";
    view.primaryTooltip = "Put the changed song in and keep what you changed";
    view.middle = replaceAll;
    view.middleTooltip = "Put the changed song in and drop what you changed";
    view.secondary = keep;
    view.secondaryTooltip = keepTooltip;
}

} // namespace

// -- asking
// ------------------------------------------------------------------------------------------------------------

void AIChatComponent::Steer::askFromField() {
    const auto text = chat.inputField.getText().trim();
    if (text.isEmpty())
        return;
    chat.inputField.clear();
    chat.updateInputRowHeight(false);
    ask(live_, text);
}

// A second message replaces an offer that was not pressed; the server forgets the older one too.
void AIChatComponent::Steer::ask(const Session& session, const juce::String& text) {
    const auto keep = session->steering;
    auto& steering = *keep;
    if (const auto asking = std::exchange(steering.asking, {}); asking.value != 0)
        chat.aiService.cancelRequest(asking);
    if (chat.onMessageSent)
        chat.onMessageSent();
    steering.asked = text;
    setOffer(session, Offer::working);
    const int serial = steering.serial;
    juce::Component::SafePointer<AIChatComponent> safeThis(&chat);
    const auto id = chat.aiService.changeSong(
        steering.chain.changeableBuildId(), text,
        [safeThis, session, keep, serial](const songsteps::SongChange* change, const AIProvider::AIError& error) {
            auto* self = safeThis.getComponent();
            if (self == nullptr || session->steering != keep || keep->over || session->steering->serial != serial ||
                self->steer_->indexOf(session) < 0)
                return; // closed, replaced by a newer message, or the chat is gone
            session->steering->asking = {};
            self->steer_->answered(session, change, error);
        });
    if (steering.serial == serial)
        steering.asking = id;
}

void AIChatComponent::Steer::answered(const Session& session, const songsteps::SongChange* change,
                                      const AIProvider::AIError& error) {
    auto& steering = *session->steering;
    steering.problem = {};
    steering.outOfUses = false;
    if (change == nullptr) {
        if (error.kind == AIProvider::AIErrorKind::Cancelled) {
            setOffer(session, restingOffer(*session));
            return;
        }
        const auto refusal = songsteps::changeRefusal(error.httpStatus, error.code, false);
        refuse(session, refusal.text, refusal.canAskAgain);
        return;
    }
    steering.change = *change;
    if (change->planCharged && chat.accountServicePtr != nullptr)
        chat.accountServicePtr->refreshEntitlement();
    setOffer(session, change->changesNothing ? Offer::nothing : Offer::offered);
}

void AIChatComponent::Steer::refuse(const Session& session, const juce::String& problem, bool canAskAgain) {
    auto& steering = *session->steering;
    // The song may already be in the project, and then nothing goes on.
    steering.problem = steering.songs.empty() ? problem : problem.replace(kGoesOn, "Your song stays as it is.");
    steering.canAskAgain = canAskAgain;
    setOffer(session, Offer::refused);
}

// -- the box
// -----------------------------------------------------------------------------------------------------------

SongSteering::Offer AIChatComponent::Steer::restingOffer(const SongSession& session) const {
    return session.phase == Phase::building && session.steering->chain.isChanging() ? Offer::making : Offer::none;
}

void AIChatComponent::Steer::setOffer(const Session& session, Offer offer) {
    auto& steering = *session->steering;
    ++steering.serial;
    steering.offer = offer;
    auto view = viewOf(*session);
    if (!view.shown) { // the words stay while the box fades out
        steering.view.shown = false;
        steering.view.serial = steering.serial;
    } else {
        steering.view = std::move(view);
    }
    const int index = indexOf(session);
    if (index >= 0)
        chat.refreshSongBubble((size_t)index);
    if (offer != Offer::none && offer != Offer::working && offer != Offer::making)
        juce::AccessibilityHandler::postAnnouncement(steering.view.spoken(),
                                                     juce::AccessibilityHandler::AnnouncementPriority::medium);
}

void AIChatComponent::Steer::refreshOffer() {
    for (size_t i = 0; i < chat.messages.size(); ++i) {
        const auto session = chat.messages[i].song;
        if (session == nullptr || session->steering == nullptr || session->steering->offer != Offer::offered)
            continue;
        auto& steering = *session->steering;
        const auto usage =
            chat.accountServicePtr != nullptr ? usageSummaryOf(chat.accountServicePtr->getSnapshot()) : UsageSummary();
        if (steering.outOfUses && usage.known && usage.left != steering.leftWhenRefused &&
            usage.left >= steering.change.units) { // more uses since
            steering.outOfUses = false;
            steering.problem = {};
        }
        if (auto view = viewOf(*session); view != session->steering->view) {
            session->steering->view = std::move(view);
            chat.refreshSongBubble(i);
        }
    }
}

SongChangeOfferView AIChatComponent::Steer::viewOf(const SongSession& session) const {
    const auto& steering = *session.steering;
    SongChangeOfferView view;
    view.shown = steering.offer != Offer::none;
    view.serial = steering.serial;
    view.request = steering.asked;
    const auto charged = steering.change.planCharged ? juce::String("Working this out used 1 use.") : juce::String();
    switch (steering.offer) {
    case Offer::none:
        break;
    case Offer::working:
        view.working = true;
        break;
    case Offer::offered: {
        for (const auto& row : songsteps::changeRows(steering.change))
            view.rows.push_back({row.label, row.value});
        const int units = steering.change.units;
        bool enough = !steering.outOfUses;
        if (chat.accountServicePtr != nullptr) {
            const auto usage = usageSummaryOf(chat.accountServicePtr->getSnapshot());
            if (usage.known && usage.left < units) {
                view.rows.push_back({"Uses", songsteps::usesShortText(units, usage.left)});
                enough = false;
            }
        }
        view.message = steering.problem.isNotEmpty() ? steering.problem : charged;
        view.warning = steering.problem.isNotEmpty();
        view.primary = songsteps::changeButtonText(units);
        view.primaryTooltip = enough ? "Change the song and keep every part that still fits"
                                     : "You do not have enough uses left for this change";
        view.primaryEnabled = enough;
        view.secondary = "Keep as is";
        view.secondaryTooltip = "Drop this change; nothing more is spent";
        break;
    }
    case Offer::nothing:
        view.message = songsteps::changesNothingText(steering.asked, session.reply.plan);
        if (charged.isNotEmpty())
            view.message << " " << charged;
        view.primary = "OK";
        view.primaryTooltip = "Close this";
        break;
    case Offer::refused:
        view.message = steering.problem;
        view.warning = true;
        view.primary = steering.canAskAgain ? "Try again" : "OK";
        view.primaryTooltip = steering.canAskAgain ? "Ask for the same change again" : "Close this";
        if (steering.canAskAgain) {
            view.secondary = "Keep as is";
            view.secondaryTooltip = "Drop this change";
        }
        break;
    case Offer::askFirst:
        view.message = movedText(steering.moved) + " Replace this song?";
        addButtons(view, "Replace all", "Cancel", "Back to the change; nothing is spent");
        break;
    case Offer::askLanding:
        view.message = "The changed song is ready. " + movedText(steering.moved) + " Replace this song?";
        addButtons(view, "Replace all", "Keep as is", "Keep the song that is in. The changed one is dropped");
        break;
    case Offer::making:
        view.request = {};
        view.rows.push_back({"Now", steering.builds.back().change ? steering.builds.back().asked : juce::String()});
        break;
    }
    return view;
}

// Escape, or an ordinary message: an offer nobody answered goes. The box about a change being made stays, and so does
// the question about a changed song that is here and paid for.
bool AIChatComponent::Steer::closeOffer() {
    if (live_ == nullptr || live_->steering == nullptr)
        return false;
    auto& steering = *live_->steering;
    if (steering.offer == Offer::none || steering.offer == Offer::making || steering.offer == Offer::askLanding)
        return false;
    const auto* focused = juce::Component::getCurrentlyFocusedComponent();
    const bool boxHadKeys = focused != nullptr && focused->findParentComponentOfClass<SongChangeOffer>() != nullptr;
    if (const auto asking = std::exchange(steering.asking, {}); asking.value != 0)
        chat.aiService.cancelRequest(asking);
    setOffer(live_, steering.offer == Offer::askFirst ? Offer::offered : restingOffer(*live_));
    if (boxHadKeys)
        chat.inputField.grabKeyboardFocus();
    return true;
}

void AIChatComponent::Steer::pressed(const Session& session, int serial, Action action) {
    const auto keep = session->steering;
    if (keep == nullptr || keep->over || keep->serial != serial || indexOf(session) < 0)
        return;
    const auto* focused = juce::Component::getCurrentlyFocusedComponent();
    const bool boxHadKeys = focused != nullptr && focused->findParentComponentOfClass<SongChangeOffer>() != nullptr;
    const bool primary = action == Action::primary;
    switch (keep->offer) {
    case Offer::offered:
        primary ? confirm(session) : setOffer(session, restingOffer(*session));
        break;
    case Offer::refused:
        primary && keep->canAskAgain ? ask(session, keep->asked) : setOffer(session, restingOffer(*session));
        break;
    case Offer::nothing:
        setOffer(session, restingOffer(*session));
        break;
    case Offer::askFirst:
        if (action == Action::secondary) {
            setOffer(session, Offer::offered);
            break;
        }
        keep->keepMine = primary;
        keep->agreed = keep->moved;
        startChange(session);
        break;
    case Offer::askLanding:
        if (action == Action::secondary) {
            keep->held.reset();
            setOffer(session, restingOffer(*session));
            break;
        }
        putIn(session, primary);
        chat.updateChatDisplay();
        break;
    case Offer::none:
    case Offer::working:
    case Offer::making:
        break;
    }
    // The pressed button is gone or says something else now; a question keeps the keys on its own safe button.
    if (boxHadKeys && !(keep->view.shown && keep->view.question))
        chat.inputField.grabKeyboardFocus();
}

// -- making the change
// -------------------------------------------------------------------------------------------------

// The song may be finished and in the project by now, with settings moved since: asked before the price is spent.
void AIChatComponent::Steer::confirm(const Session& session) {
    auto& steering = *session->steering;
    if (!steering.view.primaryEnabled || chat.projectLoading_ || chat.needsSignIn() ||
        (chat.isWaitingForResponse && session->phase != Phase::building))
        return;
    steering.agreed.clear();
    steering.keepMine = true;
    if (session->phase == Phase::built && wouldOverwrite(session)) {
        setOffer(session, Offer::askFirst);
        return;
    }
    startChange(session);
}

void AIChatComponent::Steer::startChange(const Session& session) {
    const auto keep = session->steering;
    auto& steering = *keep;
    const auto change = steering.change;
    songsteps::PlanReply reply;
    reply.plan = change.plan;
    reply.units = change.units;
    reply.estimatedUsd = change.estimatedUsd;
    reply.steps = change.steps;
    const auto words = steering.wordsSoFar() + ", then: " + steering.asked;
    const int number = steering.chain.begin();
    steering.builds.push_back({{}, reply, words, change});
    steering.builds.back().asked = steering.asked;
    steering.problem = {};
    live_ = session;
    if (session->phase != Phase::building) {
        chat.messages[(size_t)indexOf(session)].text = "Building your song.";
        steering.offer = Offer::making; // answered: starting to wait must not close it
        startWait(session);
    }
    setOffer(session, Offer::making);

    auto callbacks = callbacksFor(session, number);
    auto asPlanned = *session;
    asPlanned.reply = reply;
    callbacks.placement = Placing::songRequest(asPlanned);
    // A song that never went in is one request with its change, in the history too.
    const auto id = chat.aiService.buildSongChange(change.changeId, change.plan,
                                                   steering.songs.empty() ? words : steering.asked, callbacks);
    if (!steering.over && steering.chain.build(number).state == songsteps::SongBuildChain::State::running)
        steering.builds[(size_t)number].request = id;
    syncField();
}

// Whether taking the song out would undo something the user moved since, beyond what they already agreed to.
bool AIChatComponent::Steer::wouldOverwrite(const Session& session) {
    auto& steering = *session->steering;
    steering.moved.clear();
    if (session->undone)
        return false;
    bool asks = false;
    for (const auto& conflict : chat.cardUndoHooks((size_t)indexOf(session)).probe()) {
        const auto name = nameOf(conflict);
        steering.moved.addIfNotAlreadyThere(name);
        asks = asks || !steering.agreed.contains(name);
    }
    return asks;
}

void AIChatComponent::Steer::land(const Session& session) {
    if (wouldOverwrite(session))
        setOffer(session, Offer::askLanding);
    else
        putIn(session, session->steering->keepMine);
}

// The first song out and the changed one in, as one undo step.
void AIChatComponent::Steer::putIn(const Session& session, bool keepMine) {
    const auto keep = session->steering;
    auto& steering = *keep;
    if (!steering.held)
        return;
    const auto held = *std::exchange(steering.held, std::nullopt);
    const auto index = (size_t)indexOf(session);
    const auto undo = chat.messages[index].cardUndo;
    const auto current = chat.aiService.capturePlanSnapshot();
    std::optional<planrevert::PlanSnapshot> backTo;
    if (!session->undone && current && undo != nullptr && undo->usable())
        backTo = planrevert::PlanSnapshot::fromVar(
            planrevert::revert(undo->before->asVar(), undo->after->asVar(), current->asVar(), keepMine));
    const auto& build = steering.builds[(size_t)held.build];
    auto asPlanned = *session;
    asPlanned.reply = build.reply;
    const auto placement = Placing::songRequest(asPlanned);
    const auto result = chat.aiService.replaceSong(backTo ? &*backTo : nullptr, held.done.envelope, placement.get(),
                                                   build.asked, build.reply.plan.title);
    if (!result.ok) {
        refuse(session, planrejection::couldNot("The changed song could not be put in the project", result.message),
               false);
        return;
    }
    songIsIn(session, held.build, held.done, result);
    if (const auto after = chat.aiService.capturePlanSnapshot(); current && after)
        chat.editWatch_->changedByCard({std::make_shared<const planrevert::PlanSnapshot>(*current),
                                        std::make_shared<const planrevert::PlanSnapshot>(*after)});
    if (steering.offer == Offer::askLanding)
        setOffer(session, Offer::none);
    if (session->phase == Phase::built)
        showBuilt(index, session);
}

} // namespace synth
