#pragma once

#include "AIChatComponent.h"
#include "CardUndoConflict.h"
#include "CardUndoState.h"
#include "PictureFadeOut.h"
#include "PlaceState.h"
#include "PlanGroupsView.h"
#include "RecalculateNote.h"
#include "SelectableChatText.h"
#include "SongCardThumbs.h"
#include "StepIcons.h"
#include "UI/Layout/TextLinkButton.h"

namespace synth {

class PlaceRow;

// The one card an answer that changes the project renders: what the plan would do (one row per change, grouped under
// Added, Removed and Updated, PlanGroupsView), and one Apply that hands the whole plan
// to AIIntegrationService::applyProjectEdit as one undo step. Once applied the card says "Applied" and offers Undo,
// which takes the plan back as ONE new step on the project's undo stack (Cmd+Z brings it back); an Undo that would
// overwrite a setting the user moved since asks first (CardUndoConflict). Undone, it says "Undone" and offers Apply
// again, which puts the plan's values back with no request. Each row's icon plays once on Apply and settles into a
// check; Undo sets them still again. A plan the engine refused shows the
// reason, with Apply off. An edit the user made meanwhile puts an offer to recalculate above the buttons (EditWatch).
// Below that, a details toggle (the per-change list and the plan's JSON) and the thumbs feedback the patch card used to
// carry. A plan whose patch part is a complete patch of its own also gets an enabled "Save as preset" (any other plan
// with an Apply shows it off, with the reason as its tooltip), which asks for a name and writes just that patch as a
// preset file, never touching the project (AIChatComponent::savePlanAsPreset, docs/ai/plan-preset.md).
//
// To a screen reader the card is a group named "Edit plan"; the preview label carries the text as
// its description. Every button is a Tab stop with the accent focus ring AppLookAndFeel draws, a
// name and a tooltip. Nested in AIChatComponent so it reads MessageData directly.
class AIChatComponent::EditPlanCard : public juce::Component {
public:
    using RateCallback = std::function<void(AIChatComponent::PatchRatingUiState, const juce::String&)>;

    // A refused plan (data.planOk false) shows Apply off and never calls `onApply`. It
    // returns whether the plan was applied: on true the card shows "Applied" with an Undo (or a disabled "Applied"
    // when `undoHooks` cannot take it back); on false Apply stays available. data.planApplied starts a card applied;
    // with no snapshots it then offers Apply again instead of Undo.
    EditPlanCard(const MessageData& data, std::function<bool()> onApply, RateCallback onRate,
                 CardUndoHooks undoHooks = {});
    ~EditPlanCard() override;

    // Where the card stands; setPhase() follows the project when Cmd+Z or Shift+Cmd+Z moved it.
    CardPhase getPhase() const { return phase; }
    void setPhase(CardPhase newPhase, bool animateIcons);
    bool isConflictShown() const { return conflictFade_.isShown(); }
    PlaceRow& placeRowForTesting() { return *placeRow; }
    juce::String previewTextForTesting() const { return previewLines.joinIntoString("\n"); }
    // The snapshots this card's Undo worked from are gone (a project was opened): Apply again is all that is left.
    void snapshotsDropped();

    void resized() override;
    /** Keeps `px` free to the right of the title (the chat's Reply button sits there). */
    void setTitleReserve(int px) { titleReserve = px; }

    // The one line a plan with repairs shows under its preview: "1 detail skipped: <first note>", "(and N more)"
    // after it when there are several. "skipped" when every note dropped something, else "adjusted". Empty for none.
    static constexpr int kNotesShown = 3;
    static juce::String buildNotesLine(const juce::StringArray& notes, int skippedCount);
    // The header line: "Edit plan", or "Edit plan - took 21.1s" when the answer's time is known (a negative time is
    // unknown).
    static juce::String headerText(int responseMs);
    void parentHierarchyChanged() override {
        applyThemeColours();
        offerParented();
    }
    /** The offer to recalculate, or whether the plan fits, changed (AIChatComponentEditWatch.cpp). */
    void showOffer(bool planFits);
    juce::String offerPrice() const { return offerNote_.price(); }
    void lookAndFeelChanged() override;

    // The kind of change a preview sentence describes (its icon): the kind named earliest in the sentence, a module
    // when none is named. Static and pure so a test can pin the table.
    static songsteps::StepKind kindForPlanLine(const juce::String& line);
    // The icon of preview row `i`; null for a refused plan, which has no rows.
    synth::ui::StepIconView* rowIcon(int i) const {
        const int line = i - groups_.rowCount();
        if (line < 0)
            return groups_.icon(i);
        return line < (int)rowIcons.size() ? rowIcons[(size_t)line].get() : nullptr;
    }

    // `width` must be the width this card is laid out at (MessageBubble passes its content width);
    // the preview text is measured wrapped at that width, so the two must agree.
    int getRequiredHeight(int width) const;

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void setRating(AIChatComponent::PatchRatingUiState rating);
    void notifyRate();
    void applyThemeColours();
    void setUpApply(std::function<bool()> onApply, bool planApplied, bool planUndone);
    void pressApply();
    void pressUndo();
    void finishUndo(bool keepMine);
    void pressApplyAgain();
    bool undoAvailable() const { return undoHooks.canUndo && undoHooks.canUndo(); }
    void showPhase();
    void showPreview(const MessageData& data);
    void pickPlace(planplace::Choice choice);
    void layoutPreview(juce::Rectangle<int> area);
    int previewBlockHeight(int width) const;
    int previewBlockNow(int width) const;
    juce::Component* primaryButton();
    void startSavePreset();
    void showPresetSaved();
    void sizeDetailsForNotes();
    void fillDetails();
    int previewHeight(int width) const;
    int notesHeight(int width) const;
    // The details panel's height: what its lines need at `width`, up to kDetailsHeight (a short plan gets a short
    // panel, a long one scrolls).
    int detailsHeight(int width) const;
    void relayout();
    int commentRowSlot() const;

    int titleReserve = 0;
    static constexpr int kPadding = 8;
    static constexpr int kRowGap = 8;
    static constexpr int kHeaderHeight = 20;
    // The editor keeps 2 px free at its right edge (SelectableChatText): measuring takes them off the width.
    static constexpr int kEditorSlack = 2;
    static constexpr int kFeedbackRowHeight = 24;
    static constexpr int kDetailsHeight = 240;
    static constexpr int kIconSize = 18;
    static constexpr int kIconGap = 6;

    bool planOk;
    const bool showsPlan; // the rows say what it would change, not why it was refused
    CardPhase phase = CardPhase::notApplied;
    CardUndoHooks undoHooks;
    std::function<bool()> applyFn;
    bool restoredApplied = false; // came back applied from a saved chat: no snapshots, so Apply again, never Undo
    const juce::String planJson;
    const bool canSavePreset; // showsPlan and the patch part validates as a patch of its own
    bool presetSaved = false;
    bool saveRowShown =
        false; // the Save as preset button exists: enabled for a patch of its own, else off with a reason
    juce::StringArray previewLines; // the sentences below the rows (all of them when the plan has no rows)
    PlanGroupsView groups_;         // the rows, when the plan has them
    juce::StringArray planNotes;    // all of them, for Show details
    juce::String notesLine;         // "1 detail skipped: ..."; empty when the plan needed no repair
    bool isExpanded = false;
    // What the details panel shows, held until it first opens (see fillDetails).
    juce::String planSummary;
    juce::StringArray
        detailsLines; // the first lines of planSummary: enough to size the panel without laying it all out
    bool detailsFilled = false;
    AIChatComponent::PatchRatingUiState currentRating = AIChatComponent::PatchRatingUiState::None;
    RateCallback onRate;

    // Selectable (a drag selects, Cmd+C copies) and not Tab stops: the card's Tab order is its buttons.
    SelectableChatText headerLabel;
    SelectableChatText previewLabel;
    std::vector<std::unique_ptr<synth::ui::StepIconView>> rowIcons; // one per preview line, none for a refused plan
    int textInset() const { return rowIcons.empty() ? 0 : kIconSize + kIconGap; }
    SelectableChatText notesLabel;
    // Another choice of place brings other rows: the old ones fade out as a picture while these fade in.
    PictureFadeOut previewWas;
    int previewHeightWas = 0;
    const std::int64_t messageId;
    std::shared_ptr<PlaceState> place;
    std::unique_ptr<PlaceRow> placeRow;
    synth::ui::TextLinkButton detailsButton{"Show details", juce::Justification::centredLeft,
                                            synth::ui::TextLinkRole::Secondary};
    std::unique_ptr<juce::TextButton> applyButton;
    juce::TextButton undoButton{"Undo"};
    juce::Label statusLabel;
    CardUndoConflict conflict;
    juce::TextButton savePresetButton;
    ThumbButton thumbsUpButton{true};
    ThumbButton thumbsDownButton{false};
    juce::TextEditor commentField;
    juce::TextButton commentSaveButton;
    juce::TextEditor detailsDisplay;

    // The feedback comment row and the details panel open and close with a fade and a height tween
    // (160 ms in, 110 ms out); each frame lays the chat out again. Declared after what they wrap.
    synth::ui::FadeVisibility commentFade_{&commentField, &commentSaveButton};
    synth::ui::FadeVisibility detailsFade_{&detailsDisplay};
    // Save as preset belongs to the card from its first frame, as Apply does (what is already on show does not fade in
    // on every redraw of the conversation); the fade is what lands it when the card is built on screen.
    synth::ui::FadeVisibility saveFade_{&savePresetButton};
    // Apply and Undo take the same slot and cross-fade into each other; the Undo question opens like the comment row.
    synth::ui::FadeVisibility undoFade_{&undoButton};
    std::unique_ptr<synth::ui::FadeVisibility> applyFade_;
    synth::ui::FadeVisibility statusFade_{&statusLabel};
    synth::ui::FadeVisibility conflictFade_{&conflict};
    int conflictSlot() const;

    // The offer to recalculate, between the change rows and the buttons (AIChatComponentEditWatch.cpp).
    void setUpOffer(const MessageData& data);
    void offerParented();
    void showApplyState();
    bool applyIsOff() const;
    int offerSlot(int width) const;
    void placeOffer(juce::Rectangle<int>& area);
    std::shared_ptr<PlanEdits> offerEdits_;
    std::int64_t offerId_ = 0;
    RecalculateNote offerNote_;
    synth::ui::FadeVisibility offerFade_{&offerNote_};
    bool offerArrives_ = false; // the card is new and already has room for its note
};

} // namespace synth
