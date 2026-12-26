#pragma once

#include "CardUndoConflict.h"
#include "SongCardBase.h"
#include "SongCardSummary.h"
#include "SongCardThumbs.h"
#include "SongChangeOffer.h"
#include "SongDetailsRows.h"
#include "SongPlayButton.h"
#include "SongSession.h"
#include "StepBlocks.h"
#include "StepIcons.h"
#include "StudioGlow.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FoldSectionHeader.h"
#include "UI/Layout/StopButton.h"
#include <memory>
#include <vector>

namespace synth {

// The one live card of a song build (see docs/ai/song-steps.md#the-song-card). From the top: the song's name, its tempo
// and key, the state ("Building your song"), the step running now with its moving icon, a progress bar, then two
// folds: "Steps" (a sunken box with one block per step, the running one highlighted) and, once built, "Details" (what
// was built, track by track). A running build ends with Cancel; a built song ends with the thumbs, a small row under
// the finished content. A view of a SongSession (the follow-up suggestions are the chat's own row, FollowUpRow.h);
// the chat calls refresh() as events arrive.
class BuildStepsCard : public SongCardBase {
public:
    struct Actions {
        std::function<void()> onCancel;
        // "Build again" on a failed, cancelled or refused build: spends the price again.
        std::function<void()> onBuildAgain;
        // Play was pressed on the finished song: the host plays the project from the start.
        std::function<void()> onPlay;
        // "Apply again" on a built song whose result is kept.
        std::function<void()> onApplyAgain;
        // "Undo" on a built song that is in the project: what it would overwrite (empty = nothing), then the undo.
        std::function<std::vector<planrevert::Conflict>()> probeUndo;
        std::function<void(bool keepMine)> onUndo;
        // The colour the timeline gives the built track of this name, for the finished card's dots.
        SongTrackDots::ColourLookup trackColour;
        // Whether the melody the song was built around still has its clip in the open project (the Details row then
        // offers Show clip), and Show clip itself: the host scrolls the timeline to the clip and selects it. It returns
        // false when the clip is gone, and the row then says so.
        std::function<bool()> melodyClipPresent;
        std::function<bool()> onShowMelodyClip;
        std::function<void(bool open)> onListToggled;
        // A press on the change offered under the steps; `serial` names the question it answers.
        std::function<void(int serial, SongChangeOfferView::Action)> onOffer;
        // A thumbs pick (1 up, 2 down, 0 none) or a sent comment on the built song.
        std::function<void(int rating, const juce::String& comment)> onRate;
    };

    BuildStepsCard(SongSession& session, Actions actions);
    ~BuildStepsCard() override;

    void refresh();

    // Seconds shown in the header; the chat ticks it while a build runs.
    void setElapsedMs(juce::uint32 ms);

    bool isBuilt() const { return session.phase == SongSession::Phase::built; }

    // Test hooks.
    SongPlayButton& playButtonForTesting() { return playButton; }
    SongCardSummary& summaryForTesting() { return summary; }
    bool nameLedShownForTesting() const { return nameLedShown(); }
    bool nowRowBreathingForTesting() const { return nowPulse.isRunning(); }
    juce::Rectangle<int> nameBoundsForTesting() const { return titleLabel.getBounds(); }
    juce::Rectangle<int> nameLedBoundsForTesting() const { return ledBounds; }
    juce::String titleText() const { return titleLabel.getText(); }
    juce::Colour titleColourForTesting() const { return titleLabel.findColour(juce::Label::textColourId); }
    juce::String metaText() const { return metaLabel.getText(); }
    juce::String nowText() const;
    juce::String progressText() const;
    juce::String headerText() const;
    int rowCount() const { return box.blockCount(); }
    juce::Component* row(int i) const { return box.block(i); }
    songsteps::StepStatus rowStatus(int i) const { return box.block(i)->status(); }
    StepBlockBox& stepBox() { return box; }
    bool listOpenForTesting() const { return openMs > 0.0f; }
    void toggleListForTesting() { stepsFold.onClick(); }
    void pressCancelForTesting() { cancelButton.onClick(); }
    juce::TextButton& applyAgainButtonForTesting() { return applyAgainButton; }
    juce::String applyAgainNoteForTesting() const { return applyAgainNote.getText(); }
    juce::String statusForTesting() const { return statusLabel.getText(); }
    bool conflictShownForTesting() const { return conflictFade_.isShown(); }
    synth::ui::StepIconView& nowIcon() { return nowIconView; }
    bool detailsButtonShownForTesting() const { return detailsFold.isVisible(); }
    bool detailsOpenForTesting() const { return session.detailsOpen; }
    void toggleDetailsForTesting() { detailsFold.onClick(); }
    juce::String detailsShownTextForTesting() const { return detailsRows.plainText(); }
    SongDetailsRows& detailsRowsForTesting() { return detailsRows; }
    synth::ui::FoldSectionHeader& stepsFoldForTesting() { return stepsFold; }
    synth::ui::FoldSectionHeader& detailsFoldForTesting() { return detailsFold; }
    ThumbButton& thumbForTesting(bool up) { return up ? thumbsUpButton : thumbsDownButton; }
    juce::Component& commentFieldForTesting() { return commentField; }
    juce::Component& cancelButtonForTesting() { return cancelButton; }
    SongChangeOffer& offerForTesting() { return offer; }
    bool offerShownForTesting() const { return offerFade_.isShown(); }
    juce::TextButton& buildAgainButtonForTesting() { return buildAgainButton; }
    bool buildAgainShownForTesting() const { return buildAgainFade_.isShown(); }
    void pressThumbForTesting(bool up) { (up ? thumbsUpButton : thumbsDownButton).onClick(); }

private:
    int layoutFor(int width, bool apply) override;
    void paint(juce::Graphics& g) override;
    void setListOpen(bool open, bool animate);
    float heightReveal() const;
    juce::String stateLine() const;
    bool nameLedShown() const { return isBuilt(); }
    int layoutBuiltHeader(int inner, bool apply);
    void syncBlocks();
    void setDetailsOpen(bool open, bool animate);
    void setRating(int rating);
    void refreshBuildAgain();
    void notifyRate();
    void styleFeedbackControls();
    void parentHierarchyChanged() override;
    void lookAndFeelChanged() override;
    int feedbackHeight(int inner) const;
    int detailsPanelHeight(int inner) const;
    void fillDetails();
    void showMelodyClip();

    SongSession& session;
    Actions actions;

    juce::Label titleLabel, metaLabel, headerLabel, clockLabel, nowLabel, subLabel, outcomeLabel;
    synth::ui::StepIconView nowIconView;
    StepBlockBox box;
    SongChangeOffer offer; // under the steps: a change to the song, asked for while it builds
    synth::ui::FoldSectionHeader stepsFold{"Steps"};
    synth::ui::StopButton cancelButton{"Cancel"};
    // Once built: the song can go in again; the line under it says what that did.
    juce::TextButton applyAgainButton{"Apply again"};
    juce::TextButton buildAgainButton; // a build that ended without a song
    juce::Label applyAgainNote, statusLabel;
    CardUndoConflict conflict;
    bool undoModeShown_ = false;
    void showApplyAgainMode(bool undoMode);
    void pressApplyAgainOrUndo();
    int conflictSlot(int width) const;
    int offerSlot(int width);
    void refreshOffer(bool canShow);
    juce::String stepLabel(const songsteps::StepInfo& step) const;
    float progressShown = 0.0f;
    juce::Rectangle<int> barBounds, ledBounds, nowRowBounds;
    SongPlayButton playButton;
    SongCardSummary summary;
    synth::ui::studioglow::GlowPulse nowPulse;

    // The Steps fold's openness in milliseconds along its own timeline: the box grows and fades in over it, and plays
    // it backwards to close.
    float openMs = 0.0f;
    float openTargetMs = 0.0f;
    synth::ui::AnimationDriver listAnim;
    synth::ui::AnimationDriver barAnim;
    synth::ui::FadeVisibility cancelFade_{&cancelButton};
    synth::ui::FadeVisibility buildAgainFade_{&buildAgainButton};
    synth::ui::FadeVisibility applyAgainFade_{&applyAgainButton};
    synth::ui::FadeVisibility applyAgainNoteFade_{&applyAgainNote};
    synth::ui::FadeVisibility statusFade_{&statusLabel};
    synth::ui::FadeVisibility conflictFade_{&conflict};
    synth::ui::FadeVisibility offerFade_{&offer};

    // Once built: the Details fold, and under it the thumbs row, which fades in when the build ends; the comment row
    // and the details panel open with a fade and a height tween, like the edit-plan card's.
    synth::ui::FoldSectionHeader detailsFold{"Details"};
    ThumbButton thumbsUpButton{true}, thumbsDownButton{false};
    juce::TextButton commentSaveButton;
    juce::TextEditor commentField;
    SongDetailsRows detailsRows;
    bool detailsFilled = false;
    synth::ui::FadeVisibility detailsFoldFade_{&detailsFold};
    synth::ui::FadeVisibility thumbsFade_{&thumbsUpButton, &thumbsDownButton};
    synth::ui::FadeVisibility commentFade_{&commentField, &commentSaveButton};
    synth::ui::FadeVisibility detailsFade_{&detailsRows};
};

} // namespace synth
