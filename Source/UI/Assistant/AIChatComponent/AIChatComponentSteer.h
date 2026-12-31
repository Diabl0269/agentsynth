#pragma once

#include "AIChatComponent.h"
#include "SongSteering.h"

namespace synth {

/**
 * A song build and the changes asked for while it runs or right after (docs/ai/song-steps.md#steering-a-build): the
 * streams, which song goes into the project, and the offer on the card. Every callback carries its session, so a chat
 * that was cleared or reopened is never touched by a late one. Message thread only.
 */
struct AIChatComponent::Steer {
    using Session = std::shared_ptr<SongSession>;
    using Outcome = AIIntegrationService::SongBuildOutcome;
    explicit Steer(AIChatComponent& owner)
        : chat(owner) {}

    /** Starts the build of a planned song whose card is messages[index]. */
    void build(size_t index, const Session& session);
    /** The user stopped the build: the server is told to give up every running stream, and the card names what that
     *  cost once it answers. A song already in stays. */
    void stop(const Session& session);
    /** The chat, project or account goes away: stops the build and drops the offer. */
    void leave();
    /** The chat is being destroyed: gives every build up, best effort, and touches nothing else. */
    void quit();

    /** The message field takes changes to the running song now. */
    bool takesMessage() const;
    /** Asks what `text` would change. */
    void ask(const Session& session, const juce::String& text);
    void askFromField();
    void pressed(const Session& session, int serial, SongChangeOfferView::Action action);
    /** Closes an offer that waits for an answer; false when none does (Escape then means something else). */
    bool closeOffer();
    /** Rewrites the offer's words: the uses left have changed. */
    void refreshOffer();
    /** Messages before the card came or went. */
    void followIndex();
    /** After an undo step: the card of messages[index] shows whichever of its songs the project holds. */
    void followUndo(size_t index, const planrevert::PlanSnapshot& current);
    void dropSnapshots(SongSession& session);
    void rejectedWentIn(size_t index, const Session& session, const ProjectEditResult& edit);
    /** The message field opens or closes with takesMessage(). */
    void syncField();

private:
    using Offer = SongSteering::Offer;

    // The streams (AIChatComponentSteer.cpp)
    AIIntegrationService::SongBuildCallbacks callbacksFor(const Session& session, int number);
    void startWait(const Session& session);
    void onEvent(const Session& session, int number, const songsteps::StreamEvent& event);
    AIIntegrationService::SongArrival onArrival(const Session& session, int number) const;
    void onFinished(const Session& session, int number, const Outcome& outcome);
    void changeEnded(const Session& session, int number, const Outcome& outcome);
    juce::String failedChangeText(const SongSteering& steering, int number, bool refunded) const;
    AIIntegrationService::SongChargeCallback chargeFor(const Session& session, int number);
    void onCharged(const Session& session, const std::shared_ptr<SongSteering>& keep, int number,
                   std::optional<int> uses);
    void giveUp(SongSteering& steering, const Session& session);
    void settle(const Session& session, const Outcome& last);
    void endWithoutSong(size_t index, const Session& session, const Outcome& outcome);
    void showBuilt(size_t index, const Session& session);
    void songIsIn(const Session& session, int number, const songsteps::StreamEvent& done,
                  const ProjectEditResult& edit);
    void adopt(MessageData& data, const Session& session, const SongSteering::Song& song);
    void cancelStreams(SongSteering& steering); // closes them without a word: the server has ended them
    void showRunning(const Session& session);
    int indexOf(const Session& session) const;

    // The offer (AIChatComponentSteerOffer.cpp)
    void setOffer(const Session& session, Offer offer);
    SongChangeOfferView viewOf(const SongSession& session) const;
    void answered(const Session& session, const songsteps::SongChange* change, const AIProvider::AIError& error);
    void refuse(const Session& session, const juce::String& problem, bool canAskAgain);
    void confirm(const Session& session);
    void startChange(const Session& session);
    void land(const Session& session);
    void putIn(const Session& session, bool keepMine);
    bool wouldOverwrite(const Session& session);
    Offer restingOffer(const SongSession& session) const;

    AIChatComponent& chat;
    Session live_; // the song being built, or the last one built
};

} // namespace synth
