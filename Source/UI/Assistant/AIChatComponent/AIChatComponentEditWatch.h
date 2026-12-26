#pragma once

#include "AI/PlanRevert/PlanPlacement.h"
#include "AIChatComponent.h"
#include "CardUndoState.h"
#include "RecalculateNote.h"
#include "UI/Layout/FadeVisibility.h"
#include "WordReplyContext.h"
#include <memory>

namespace synth {

/** What an answer's plan keeps beside its card, for this session: why the engine refused it, the project its request
 *  saw, what to send again, and the offer the card shows when the user's own edit got in between. */
struct PlanEdits {
    enum class Offer { none, unusable, usable, recalculating };

    juce::String rejection; // the engine's own words, for the model and the export; empty for a usable plan
    bool merge = true;      // the mode the preview ran the plan in
    std::shared_ptr<const planrevert::PlanSnapshot> seen;  // null: nothing to compare with
    std::shared_ptr<const planplace::Placement> placement; // where its new parts go, as the card shows it; may be null
    std::vector<CardUndoState> byCards; // what cards of this chat did to the project since `seen`, in order
    bool editedMeanwhile = false;       // something in the project changed while the AI worked, used or not

    juce::String text; // the request, sent again by Recalculate with what it carried
    std::int64_t replyId = 0;
    std::shared_ptr<const wordreply::Sent> words;
    std::shared_ptr<const selectionctx::Snapshot> selection;

    Offer offer = Offer::none;
    juce::String line, changed; // the offer's sentence, and what it says has changed
    bool yours = true;          // the user changed it; false: a card of this chat did
    Offer before = Offer::none; // what a recalculation that ends with no answer goes back to
    bool accepted = false;      // Apply anyway was pressed for this offer
    bool fadeInPending = false; // the card is new: its note slides in once it is on screen
    bool appliesOff() const { return offer == Offer::unusable || offer == Offer::recalculating; }
};

/**
 * Edits the user makes while the AI is working (docs/ai/edit-while-thinking.md): the
 * project is remembered as a plan request goes out and compared when the answer lands and again at Apply. An edit the
 * plan depends on puts an offer on its card, in place of the automatic retry. Message thread only.
 */
struct AIChatComponent::EditWatch {
    explicit EditWatch(AIChatComponent& owner)
        : chat(owner) {}
    ~EditWatch();

    /** The bubble above a refused plan, and the card's line for the engine's reason `raw`. */
    static constexpr const char* kRefusedText = "I couldn't make changes that fit this project.";
    static juce::String refusedLine(const juce::String& raw);
    /** An old chat's bubble that quoted the engine becomes kRefusedText. */
    static juce::String plainBubble(const juce::String& text);
    /** A saved card whose plan was refused for `raw`; an older save has only its line, which quoted the engine. */
    static void restoreRefused(MessageData& data, const juce::String& raw);
    /** Puts what `preview` found into the card's data. */
    static void fillCard(MessageData& data, const ProjectEditResult& preview);
    /** The card shows what the plan would change: it applies, or only the user's own edit stops it. */
    static bool showsPlan(const MessageData& data);
    static bool offers(const MessageData& data);
    static bool isRecalculating(const MessageData& data);
    /** What a screen reader says for the message. It speaks of a plan to apply only while Apply is on. */
    static juce::String spokenName(const MessageData& data);

    void beginRequest();
    /** A request goes out; `marked` tells the service it repeats a refused one. */
    void dispatching(bool projectPlan, bool marked);
    /** The request in flight is a Recalculate of an answer that could not be used. */
    bool isMarked() const noexcept { return marked_; }
    void tick();
    /** The answer is in: compares, and may put an offer on it. */
    void landed(MessageData& answer, const juce::var& plan);
    /** The person moved the plan's new part to another place, and `data` holds that preview: other tracks may count. */
    void placeChanged(MessageData& data, const juce::var& plan);
    /** Before a recalculated answer is previewed: it keeps the place picked on the card it is to replace. */
    void keepPlace(MessageData& answer) const;
    /** The answer is last in the chat and judged; a recalculated one moves to its card. It takes the card's place when
     *  its plan can be applied (`was` becomes a picture of the card to fade from), else it goes under the card, which
     *  keeps its offer. `asksAgain`: the automatic retry follows, for the same card. Returns the answer's index. */
    size_t settle(bool asksAgain, juce::Image& was);
    /** After a redraw: an answer that is not the last message is brought into view from where the list was. */
    void follow(size_t index, int topBefore);
    /** The one gate every Apply goes through. False when the card asks first. */
    bool mayApply(size_t index);
    void applied(MessageData& data);
    /** A card's Apply, Undo or Apply again changed the project: no edit of the user's. */
    void changedByCard(const CardUndoState& change);
    /** False when nothing was sent: the card offers nothing, or something else than it showed. */
    bool recalculate(std::int64_t id);
    /** Puts the request that just failed into the notice about it. */
    void keepRequest(ChatNotice& notice);
    /** The notice's button for a failed Recalculate: the card recalculates again, or shows what it can do by now. False
     *  when the notice is about an ordinary request, or its card is gone or applied. */
    bool tryAgain(const ChatNotice& notice);
    /** The wait is over, however it ended: a card that was recalculating has its offer back. */
    void waitEnded();
    /** The card itself says it is working, so the chat needs no thinking row. */
    bool cardShowsWait() const;
    /** Another project is open: what the requests saw means nothing now. */
    void dropSnapshots();
    /** The same for a list of messages that is not on screen; true when a notice left it. */
    static bool forgetProject(std::vector<MessageData>& list);
    /** The account changed, so prices may have. */
    void refreshPrices();
    void fillNote(RecalculateNote& note, const PlanEdits& edits) const;

    // The quiet note under the thinking row. The list keeps it across redraws, so it can fade out.
    void detachNote();
    void attachNote();
    /** Places `child` when it is the note, moving `y` past it. */
    bool placeNote(const juce::Component* child, int listWidth, int& y);

private:
    void judge(MessageData& data, const juce::var& plan, bool afterAnswer, const planplace::Placement* shown = nullptr);
    ProjectEditResult previewAsSeen(const MessageData& data, const juce::var& plan) const;
    bool judgeAgain(MessageData& data);
    EditPlanCard* cardAt(size_t index) const;
    void settled();
    void showOffer(size_t index);
    int indexOf(std::int64_t id) const;
    juce::String price(PlanEdits::Offer offer) const;
    juce::String signedInAccount() const;
    void announce(const juce::String& text) const;

    AIChatComponent& chat;
    std::shared_ptr<const planrevert::PlanSnapshot> seen_; // of the request in flight
    int serial_ = 0;
    bool noted_ = false; // the user has edited something during this wait
    int noteY_ = 0;      // where the note sat last, for leaving
    bool marked_ = false;
    std::int64_t recalculating_ = 0;     // the message id whose request is out again
    std::int64_t lastAnswer_ = 0;        // the refused answer to it that the automatic retry follows, or 0
    std::vector<CardUndoState> byCards_; // for the request in flight, as PlanEdits::byCards
    std::shared_ptr<void> undoHook_;
    std::unique_ptr<RecalculateNote> note_;
    std::unique_ptr<synth::ui::FadeVisibility> noteFade_;
};

} // namespace synth
