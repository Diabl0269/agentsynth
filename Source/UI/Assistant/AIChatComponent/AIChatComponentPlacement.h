#pragma once

#include "AI/PlanRevert/PlanPlacement.h"
#include "AIChatComponent.h"
#include "PlaceState.h"
#include <memory>
#include <optional>
#include <utility>

namespace synth {

/**
 * Where an answer's new part goes when music is in the way (docs/ai/plan-placement.md). A
 * message keeps the model's own plan and the choice; the plan that runs is made from those two against the project as
 * it is, for the preview, for Apply and for Apply again. Changing the choice asks nobody and costs nothing.
 */
struct AIChatComponent::Placing {
    explicit Placing(AIChatComponent& owner)
        : chat(owner) {}

    /** The preview of `plan` for `data`, in the choice it carries; the first one works out the starting choice. */
    ProjectEditResult preview(MessageData& data, const juce::var& plan) const;
    /** What the message's plan is placed by now that its choice is worked out: what Apply runs. */
    planplace::Request requestFor(const MessageData& data) const;
    /** Moves the message's plan to `choice` and reads its preview again. Null when that cannot be. */
    const MessageData* pick(std::int64_t messageId, planplace::Choice choice);
    /** Runs the message's plan in its choice; what it did is then `data.place->resting`. */
    ProjectEditResult apply(MessageData& data) const;
    /** The same for a plan that was applied before, with the line that says what it was added as (may be empty). */
    std::pair<ProjectEditResult, juce::String> applyAgain(MessageData& data) const;
    /** With "Apply plans by themselves" on, applies the answer `index` when nothing is in the way.
     *  `retrying` = its plan was refused and is being asked for again. */
    void applyByItself(std::optional<size_t> index, bool retrying);

    // -- songs: one choice for the whole song, kept in its session
    /** Works out what is in the way of the session's plan, keeping a choice already made. */
    void planSong(SongSession& session) const;
    void pickSong(size_t index, planplace::Choice choice);
    /** What the build places by when it lands. */
    static std::shared_ptr<const planplace::Request> songRequest(const SongSession& session);

    // -- saved with the chat
    /** The choice as an invisible comment after the answer; empty when there was none to make. */
    static juce::String markerFor(const MessageData& data);
    /** Takes that comment out of `content`; null when it has none. */
    static std::shared_ptr<PlaceState> takeMarker(juce::String& content);

private:
    juce::String wordsBefore(const MessageData& data) const;
    bool mayApplyByItself(size_t index) const;
    void saveSoon(std::int64_t messageId);

    AIChatComponent& chat;
    int saveSerial_ = 0;
};

} // namespace synth
