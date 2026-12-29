#include "AIChatComponentEditPlanCard.h"
#include "AI/PlanPreset.h"
#include "AI/PlanRejectionReasons.h"
#include "AI/PlanRevert/PlanPlacement.h"
#include "AIChatComponentEditWatch.h"
#include "AIChatComponentPlacement.h"
#include "CardActionRow.h"
#include "DetailsPanelStyle.h"
#include "EditPlanDetailsText.h"
#include "PlaceRow.h"
#include "SongCardThumbs.h"
#include "UI/Assistant/AIChatComponent/CardUndoState.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ButtonStyles.h"
#include "UI/Theme/ReadableText.h"

namespace synth {

// Concern: the edit-plan card (layout, details, thumbs feedback) and what its Apply does.

AIChatComponent::EditPlanCard::EditPlanCard(const MessageData& data, std::function<bool()> onApply,
                                            RateCallback rateCallback, CardUndoHooks hooks)
    : planOk(data.planOk)
    , showsPlan(EditWatch::showsPlan(data))
    , undoHooks(std::move(hooks))
    , planJson(data.planJson)
    , canSavePreset(EditWatch::showsPlan(data) && planpreset::patchValidates(data.planJson))
    , currentRating(data.ratingState)
    , onRate(std::move(rateCallback))
    , messageId(data.id)
    , place(data.place)
    , placeRow(std::make_unique<PlaceRow>()) {
    setTitle("Edit plan");
    if (data.responseMs >= 0)
        setDescription("Took " + AIChatComponent::formatResponseTime(data.responseMs));
    addAndMakeVisible(headerLabel);
    headerLabel.setMessage(headerText(data.responseMs), juce::Font(14.0f, juce::Font::bold), juce::Colours::white);
    headerLabel.setTabStop(false);
    headerLabel.setComponentID("planHeaderText");
    headerLabel.setAccessible(false); // the card's own group title says it

    showPreview(data);
    addChildComponent(*placeRow); // after the rows and before the buttons, which is also where Tab reaches it
    placeRow->show(place.get(), false);
    placeRow->onPicked = [this](planplace::Choice choice) { pickPlace(choice); };
    placeRow->onHeightChanged = [this] { relayout(); };
    addChildComponent(previewWas);
    previewWas.onFrame = [this] { relayout(); };

    setUpOffer(data); // before the buttons, so Tab meets Recalculate first

    addAndMakeVisible(detailsButton);
    detailsButton.setButtonText("Show details");
    detailsButton.setTitle("Show details");
    detailsButton.setTooltip("Show the changes this plan makes");
    detailsButton.onClick = [this] {
        isExpanded = !isExpanded;
        if (isExpanded)
            fillDetails();
        detailsButton.setButtonText(isExpanded ? "Hide details" : "Show details");
        detailsButton.setTitle(isExpanded ? "Hide details" : "Show details");
        detailsFade_.setShown(isExpanded);
        relayout();
    };

    if (onApply)
        setUpApply(std::move(onApply), data.planApplied);

    // Before Apply in child order, so Tab goes Details, Save as preset, Apply, then the thumbs (the order they sit in
    // the row); Enter or Space presses it.
    addChildComponent(savePresetButton);
    savePresetButton.setButtonText("Save as preset");
    savePresetButton.setTitle("Save patch as preset");
    savePresetButton.setTooltip("Save this plan's patch as a preset without applying it to the project");
    savePresetButton.onClick = [this] { startSavePreset(); };
    saveRowShown = canSavePreset || applyButton != nullptr;
    if (saveRowShown) {
        saveFade_.snapTo(true);
        if (!canSavePreset) {
            // Never silently missing: a plan that is not a patch of its own shows the button off, and says why.
            savePresetButton.setEnabled(false);
            savePresetButton.setWantsKeyboardFocus(false);
            savePresetButton.setTooltip(
                showsPlan ? "Save as preset needs a plan that is a complete patch on its own. This one changes modules "
                            "already in the project or builds tracks, so it can only be applied."
                          : "This plan does not fit the project, so there is no patch to save");
        } else if (data.planPresetSaved) {
            showPresetSaved();
        }
    }

    // Apply was added first (its click state is set above); the row's Tab order puts it after Save as preset.
    if (applyButton) {
        applyButton->toFront(false);
        undoButton.toFront(false);
    }

    addAndMakeVisible(thumbsUpButton);
    thumbsUpButton.setTitle("This answer was helpful");
    thumbsUpButton.setTooltip("This answer was helpful");
    thumbsUpButton.onClick = [this] { setRating(AIChatComponent::PatchRatingUiState::Up); };

    addAndMakeVisible(thumbsDownButton);
    thumbsDownButton.setTitle("This answer missed the mark");
    thumbsDownButton.setTooltip("This answer missed the mark");
    thumbsDownButton.onClick = [this] { setRating(AIChatComponent::PatchRatingUiState::Down); };

    addChildComponent(commentField);
    commentField.setComponentID("patchFeedbackComment");
    commentField.setText(data.ratingComment, juce::dontSendNotification);
    commentField.setTextToShowWhenEmpty("Optional: why? (Enter to send)",
                                        synth::theme::themeOf(*this).colors.textMuted);
    commentField.setTitle("Feedback comment");
    commentField.setTooltip("Optional: say why, then press Enter to send");
    commentField.onReturnKey = [this] { notifyRate(); };
    synth::ui::removeHiddenTabStops(commentField);

    addChildComponent(commentSaveButton);
    commentSaveButton.setButtonText("Send");
    commentSaveButton.setTooltip("Send your feedback comment");
    commentSaveButton.onClick = [this] { notifyRate(); };

    addChildComponent(detailsDisplay);
    detailsDisplay.setMultiLine(true);
    detailsDisplay.setReadOnly(true);
    detailsDisplay.setTitle("Edit plan details");
    detailsDisplay.setTooltip("The changes this plan makes");
    // Filled by fillDetails() the first time the panel opens: laying out a big plan's text is slow.
    synth::ui::removeHiddenTabStops(detailsDisplay);

    commentFade_.onFrame = [this] { relayout(); };
    detailsFade_.onFrame = [this] { relayout(); };
    // A card restored with a rating already picked shows its comment row from the start.
    commentFade_.setShown(currentRating != AIChatComponent::PatchRatingUiState::None);

    if (applyButton && phase == CardPhase::notApplied && (applyIsOff() || EditWatch::offers(data)))
        showPhase();
    applyThemeColours();
}

// Apply, the Undo that takes its place, the status beside them and the Undo question.
void AIChatComponent::EditPlanCard::setUpApply(std::function<bool()> onApply, bool planApplied) {
    applyButton = std::make_unique<juce::TextButton>("Apply");
    applyButton->setTitle("Apply edit plan");
    applyButton->setTooltip("Apply this answer to your project. One Undo takes it back.");
    // onClick can be invoked on a disabled button (a test, a script), so the guard is here.
    applyFn = std::move(onApply);
    applyButton->onClick = [this] { pressApply(); };
    addAndMakeVisible(*applyButton);
    applyFade_ = std::make_unique<synth::ui::FadeVisibility>(std::vector<juce::Component*>{applyButton.get()});
    addChildComponent(undoButton);
    undoButton.setComponentID("planUndo");
    undoButton.setTitle("Undo edit plan");
    undoButton.setTooltip("Take this change back. It is one step: Cmd+Z brings it back");
    undoButton.onClick = [this] { pressUndo(); };
    addChildComponent(statusLabel);
    statusLabel.setComponentID("planStatus");
    statusLabel.setFont(juce::Font(12.0f));
    statusLabel.setJustificationType(juce::Justification::centredRight);
    statusLabel.setMinimumHorizontalScale(1.0f);
    statusLabel.setInterceptsMouseClicks(false, false);
    addChildComponent(conflict);
    conflict.onCancel = [this] {
        const bool hadKeys = conflict.hasKeyboardFocus(true);
        conflictFade_.setShown(false);
        relayout();
        if (hadKeys && undoButton.isShowing())
            undoButton.grabKeyboardFocus();
    };
    conflict.onKeepMine = [this] { finishUndo(true); };
    conflict.onUndoAll = [this] { finishUndo(false); };
    conflictFade_.onFrame = [this] { relayout(); };
    if (planApplied) {
        restoredApplied = !undoAvailable();
        phase = CardPhase::applied;
        showPhase();
    }
}

AIChatComponent::EditPlanCard::~EditPlanCard() = default;

// What the plan would do, in its choice of place: a row per change of the patch, then a sentence per timeline phase,
// each with its icon, and the notes line. Runs at construction and again when the choice changes.
void AIChatComponent::EditPlanCard::showPreview(const MessageData& data) {
    previewLines = data.planPreviewLines;
    if (showsPlan) // a refusal is one plain sentence
        for (auto& line : previewLines)
            line = planplace::beatsAsBars(line, undoHooks.meter);
    planSummary = data.planDetails;
    detailsFilled = false;
    detailsLines.clear();
    // Sizing needs only the first lines: the panel is at most kDetailsHeight tall.
    const auto all = juce::StringArray::fromLines(planSummary.substring(0, kMaxDetailsChars));
    for (int i = 0; i < juce::jmin(all.size(), 40); ++i)
        detailsLines.add(all[i]);
    rowViews.clear();
    rowIcons.clear();

    // The patch phase's sentence gives way to one row per change, when the plan has them.
    if (showsPlan && !data.planRows.empty()) {
        for (int i = 0; i < data.planPatchLines && !previewLines.isEmpty(); ++i)
            previewLines.remove(0);
        juce::StringArray spoken;
        for (size_t i = 0; i < data.planRows.size(); ++i) {
            rowViews.push_back(std::make_unique<PlanRowView>(data.planRows[i], (int)i));
            addAndMakeVisible(*rowViews.back());
            spoken.add(rowViews.back()->spoken());
        }
        setDescription(spoken.joinIntoString("; "));
    }
    const juce::String preview = previewLines.joinIntoString("\n");
    addAndMakeVisible(previewLabel);
    // previewHeight() measures the text at the editor's width less the 2 px it keeps free at its right edge (see
    // SelectableChatText), so a long line wraps as measured and its last line is not clipped under the buttons.
    previewLabel.setMessage(preview, juce::Font(12.0f), juce::Colours::white);
    previewLabel.setTabStop(false);
    previewLabel.setComponentID("planPreviewText");
    previewLabel.setTitle(showsPlan ? "What this plan changes" : "Why this plan cannot apply");
    previewLabel.setDescription(preview);

    if (showsPlan) {
        std::vector<songsteps::StepKind> kinds;
        for (const auto& row : data.planRows)
            kinds.push_back(row.kind);
        for (const auto& line : previewLines)
            kinds.push_back(kindForPlanLine(line));
        if (rowViews.empty())
            kinds.erase(kinds.begin(), kinds.begin() + (long)data.planRows.size());
        for (const auto kind : kinds) {
            auto icon = std::make_unique<synth::ui::StepIconView>();
            icon->setKind(kind);
            // Still until Apply, which plays each once in order and settles it into a check.
            icon->setState(data.planApplied ? synth::ui::StepIconState::done : synth::ui::StepIconState::still);
            addAndMakeVisible(*icon);
            rowIcons.push_back(std::move(icon));
        }
    }

    planNotes = data.planNotes;
    sizeDetailsForNotes();
    notesLine = buildNotesLine(data.planNotes, data.planSkippedCount);
    notesLabel.setVisible(notesLine.isNotEmpty());
    if (notesLine.isNotEmpty()) {
        const juce::String notes = data.planNotes.joinIntoString("\n");
        addAndMakeVisible(notesLabel);
        notesLabel.setMessage(notesLine, juce::Font(11.0f), juce::Colours::white);
        notesLabel.setTabStop(false);
        notesLabel.setComponentID("planNotesText");
        notesLabel.setTitle("Parts of this plan that were left out or adjusted");
        notesLabel.setDescription(notes);
        notesLabel.setTooltip(notes);
    }
}

// The chat moves the plan and reads its preview again; nothing is sent. The card stays, so the keyboard stays on the
// row, and only what changed in it cross-fades.
void AIChatComponent::EditPlanCard::pickPlace(planplace::Choice choice) {
    auto* chat = findParentComponentOfClass<AIChatComponent>();
    if (chat == nullptr || phase != CardPhase::notApplied)
        return;
    const int width = getWidth() - kPadding * 2;
    const int heightWas = previewBlockNow(width);
    const juce::Rectangle<int> area(kPadding, kPadding + kHeaderHeight + kRowGap, width, heightWas);
    const bool move = !area.isEmpty() && synth::ui::FadeVisibility::canAnimateIn(this);
    auto was = move ? createComponentSnapshot(area) : juce::Image();
    const auto* data = chat->placing_->pick(messageId, choice);
    if (data == nullptr)
        return;
    showPreview(*data);
    if (isExpanded)
        fillDetails();
    applyThemeColours();
    previewHeightWas = heightWas;
    if (was.isValid()) {
        previewWas.setBounds(area);
        previewWas.show(std::move(was));
    }
    placeRow->show(place.get(), true);
    relayout();
}

int AIChatComponent::EditPlanCard::previewBlockHeight(int width) const {
    return rowsHeight() + previewHeight(width) + notesHeight(width);
}

// While one choice's rows replace another's the block glides between the two heights (at once under Reduce Motion).
int AIChatComponent::EditPlanCard::previewBlockNow(int width) const {
    const int to = previewBlockHeight(width);
    if (!previewWas.isVisible() || synth::ui::prefersReducedMotion())
        return to;
    return juce::roundToInt((float)previewHeightWas + (float)(to - previewHeightWas) * previewWas.incoming());
}

// fillDetails() puts several notes above the summary, so the panel is sized for them too.
void AIChatComponent::EditPlanCard::sizeDetailsForNotes() {
    if (planNotes.size() < 2)
        return;
    juce::StringArray sized;
    for (const auto& note : planNotes)
        sized.add("- " + note);
    if (!detailsLines.isEmpty()) {
        sized.add({});
        sized.addArray(detailsLines);
    }
    detailsLines = std::move(sized);
}

void AIChatComponent::EditPlanCard::fillDetails() {
    if (detailsFilled)
        return;
    detailsFilled = true;
    auto text = buildEditPlanDetailsText(planSummary);
    if (planNotes.size() > 1) // the notes are details, so an empty summary adds no "No further details" under them
        text = "- " + planNotes.joinIntoString("\n- ") + (planSummary.isEmpty() ? juce::String() : "\n\n" + text);
    detailsDisplay.setText(text, juce::dontSendNotification);
    planSummary = {};
}

// A change of height needs AIChatComponent::resized(): it sizes each bubble.
// The chat sizes the bubble; the card lays itself out again too, because a change that keeps its size (the status text
// after Apply) never reaches its resized() through setBounds.
void AIChatComponent::EditPlanCard::relayout() {
    if (auto* chat = findParentComponentOfClass<AIChatComponent>())
        chat->resized();
    resized();
}

// Theme tokens, resolved again once the card is parented: at construction a card is not yet in the
// themed window, so themeOf() still answers with the default theme.
void AIChatComponent::EditPlanCard::applyThemeColours() {
    const auto& colours = synth::theme::themeOf(*this).colors;
    // The header's accent is a decoration colour that misses the readable bar on some themes' panels: nudged, hue kept.
    const std::vector<juce::Colour> panels{colours.bg0, colours.bg1, colours.surface};
    headerLabel.setTextColour(synth::theme::nudgeToReadable(showsPlan ? colours.accent2 : colours.warning, panels));
    previewLabel.setTextColour(colours.textPrimary);
    for (auto& icon : rowIcons) {
        icon->setColour(colours.accent);
        icon->setDoneColour(colours.success);
    }
    notesLabel.setTextColour(colours.textMuted);
    synth::theme::applyOutlinedStyle(savePresetButton, colours);
    offerNote_.setColours(colours);
    commentField.setTextToShowWhenEmpty("Optional: why? (Enter to send)", colours.textMuted);
    if (applyButton) {
        // A plan applied with nothing to undo it with shows a quiet disabled "Applied"; every other state is the
        // accent.
        const bool quiet = phase != CardPhase::undone && !applyButton->isEnabled();
        applyButton->setColour(juce::TextButton::buttonColourId, quiet ? colours.surfaceHi : colours.accent);
        // Text on the accent fill falls back to white or black where the theme's text colour does not read on it.
        const auto fill = quiet ? colours.surfaceHi : colours.accent;
        applyButton->setColour(juce::TextButton::textColourOffId,
                               synth::theme::readableTextOn(fill, quiet ? colours.textMuted : colours.textPrimary));
        // Off, it looks as its neighbour Save as preset does when off; beside an offer Recalculate is the loud one.
        if (phase == CardPhase::notApplied && (quiet || offerFade_.isShown()))
            synth::theme::applyOutlinedStyle(*applyButton, colours);
        synth::theme::applyOutlinedStyle(undoButton, colours);
        statusLabel.setColour(juce::Label::textColourId, colours.textMuted);
        conflict.applyColours(*this);
    }
    for (auto& row : rowViews)
        row->setColours(colours);
    thumbsUpButton.setSelected(currentRating == AIChatComponent::PatchRatingUiState::Up);
    thumbsDownButton.setSelected(currentRating == AIChatComponent::PatchRatingUiState::Down);
    synth::detailspanel::style(detailsDisplay, colours);
}

// A live theme switch reaches the card as a look-and-feel change; the colours above are set values, not read at paint.
void AIChatComponent::EditPlanCard::lookAndFeelChanged() { applyThemeColours(); }

// What each phase shows. Applied: "Applied" and Undo (a disabled "Applied" when nothing can take it back, "Apply
// again" for a plan from a saved chat); undone: "Undone" and Apply again. The two buttons cross-fade into each other.
void AIChatComponent::EditPlanCard::showPhase() {
    if (!applyButton)
        return;
    // A keyboard user on Undo or Apply again stays on the card's button as the two swap (Cmd+Z, Return).
    const bool hadKeys = undoButton.hasKeyboardFocus(false) || applyButton->hasKeyboardFocus(false);
    const bool undoable = phase == CardPhase::applied && !restoredApplied && undoAvailable();
    const bool canAgain = phase == CardPhase::undone || (phase == CardPhase::applied && restoredApplied);
    const bool legacy = phase == CardPhase::applied && !undoable && !canAgain;
    applyButton->setEnabled(!legacy);
    applyButton->setWantsKeyboardFocus(!legacy);
    if (phase == CardPhase::notApplied) {
        showApplyState();
    } else if (legacy) {
        applyButton->setButtonText("Applied");
        applyButton->setTitle("Edit plan applied");
        applyButton->setTooltip("This plan was applied; undo with Cmd+Z");
    } else if (canAgain) {
        applyButton->setButtonText("Apply again");
        applyButton->setComponentID("planApplyAgain");
        applyButton->setTitle("Apply edit plan again");
        applyButton->setTooltip("Put this change back into the project. No request is used");
    }
    undoFade_.setShown(undoable);
    applyFade_->setShown(phase == CardPhase::notApplied || canAgain || legacy);
    const bool statusShown = phase != CardPhase::notApplied;
    statusLabel.setText(phase == CardPhase::undone ? juce::String("Undone")
                                                   : juce::String::fromUTF8("\xE2\x9C\x93 Applied"),
                        juce::dontSendNotification);
    statusLabel.setTitle(phase == CardPhase::undone ? "Undone" : "Applied");
    statusFade_.setShown(statusShown);
    if (phase != CardPhase::applied || !undoable)
        conflictFade_.setShown(false);
    // Applied, the row rests as the line saying what was done; taken back, there is nothing for it to say.
    placeRow->show(phase == CardPhase::undone ? nullptr : place.get(), true);
    applyThemeColours();
    if (auto* shown = undoable ? static_cast<juce::Component*>(&undoButton) : applyButton.get();
        hadKeys && shown->isShowing() && shown->getWantsKeyboardFocus())
        shown->grabKeyboardFocus();
}

void AIChatComponent::EditPlanCard::setPhase(CardPhase newPhase, bool animateIcons) {
    if (newPhase == phase || !applyButton)
        return;
    const auto was = phase;
    phase = newPhase;
    if (newPhase == CardPhase::applied)
        restoredApplied = false;
    showPhase();
    // Each change plays its icon once, in order, and settles into a check; an undone plan's icons are still again.
    for (size_t i = 0; i < rowIcons.size(); ++i) {
        if (newPhase == CardPhase::undone)
            rowIcons[i]->setState(synth::ui::StepIconState::still);
        else if (animateIcons && was != CardPhase::applied)
            rowIcons[i]->playThenSettle((int)i * 180);
        else
            rowIcons[i]->setState(synth::ui::StepIconState::done);
    }
    relayout();
}

void AIChatComponent::EditPlanCard::snapshotsDropped() {
    if (phase == CardPhase::applied)
        restoredApplied = true;
    showPhase();
    relayout();
}

void AIChatComponent::EditPlanCard::pressApply() {
    if (phase == CardPhase::notApplied) {
        if (applyIsOff())
            return;
        if (offerEdits_ != nullptr && offerEdits_->offer == PlanEdits::Offer::usable)
            offerEdits_->accepted = true; // the button said Apply anyway
        if (applyFn && applyFn())
            setPhase(CardPhase::applied, true);
    } else if (phase == CardPhase::undone || restoredApplied) {
        pressApplyAgain();
    }
}

void AIChatComponent::EditPlanCard::pressApplyAgain() {
    // onClick can be invoked on a button that is fading out (a test, a script), so the guard is here.
    if (undoHooks.applyAgain && undoHooks.applyAgain()) {
        restoredApplied = false;
        phase = CardPhase::undone; // so the move to applied plays the icons
        setPhase(CardPhase::applied, true);
    }
}

// Undo asks first only when it would overwrite a setting the user moved since the change.
void AIChatComponent::EditPlanCard::pressUndo() {
    if (phase != CardPhase::applied || !undoHooks.undo || conflictFade_.isShown())
        return;
    if (undoHooks.probe)
        if (const auto conflicts = undoHooks.probe(); !conflicts.empty()) {
            conflict.setConflicts(conflicts);
            conflictFade_.setShown(true);
            relayout();
            conflict.focusFirstButton();
            return;
        }
    finishUndo(true);
}

void AIChatComponent::EditPlanCard::finishUndo(bool keepMine) {
    conflictFade_.setShown(false);
    if (undoHooks.undo && undoHooks.undo(keepMine))
        setPhase(CardPhase::undone, false);
    relayout();
}

int AIChatComponent::EditPlanCard::conflictSlot() const {
    return juce::roundToInt(
        static_cast<float>(conflict.heightFor(juce::jmax(40, getWidth() - kPadding * 2)) + kRowGap) *
        conflictFade_.progress());
}

juce::Component* AIChatComponent::EditPlanCard::primaryButton() {
    if (applyButton == nullptr)
        return nullptr;
    return undoFade_.isShown() ? static_cast<juce::Component*>(&undoButton) : applyButton.get();
}

// The name window is the app's Save preset window (Enter saves, Escape cancels); the chat writes the file. The card
// only turns the button into a disabled "Saved" once a preset exists, as Apply does for an applied plan.
void AIChatComponent::EditPlanCard::startSavePreset() {
    auto* chat = findParentComponentOfClass<AIChatComponent>();
    // onClick can be invoked on the disabled button (a test, a script), so the guard is here too.
    if (chat == nullptr || presetSaved || !canSavePreset)
        return;
    juce::Component::SafePointer<EditPlanCard> safeThis(this);
    chat->savePlanAsPreset(planJson, [safeThis](const juce::String& saved) {
        auto* card = safeThis.getComponent();
        if (card == nullptr)
            return;
        if (saved.isNotEmpty())
            card->showPresetSaved();
    });
}

void AIChatComponent::EditPlanCard::showPresetSaved() {
    presetSaved = true;
    savePresetButton.setButtonText("Saved");
    savePresetButton.setTitle("Preset saved");
    savePresetButton.setTooltip("This plan's patch was saved as a preset; open it from the Open Patch dialog");
    savePresetButton.setEnabled(false);
}

int AIChatComponent::EditPlanCard::previewHeight(int width) const {
    if (previewLines.isEmpty() && !rowViews.empty())
        return 0;
    int height = 0;
    for (const auto& line : previewLines)
        height += AIChatComponent::computeWrappedTextHeight(previewLabel.getFont(), line,
                                                            juce::jmax(40, width - textInset() - kEditorSlack));
    return juce::jmax(16, height);
}

songsteps::StepKind AIChatComponent::EditPlanCard::kindForPlanLine(const juce::String& line) {
    using songsteps::StepKind;
    struct Word {
        const char* text;
        StepKind kind;
    };
    static const Word words[] = {
        {"track", StepKind::track},           {"note", StepKind::pattern},          {"clip", StepKind::pattern},
        {"tempo", StepKind::sections},        {"marker", StepKind::sections},       {"lane", StepKind::automation},
        {"automation", StepKind::automation}, {"module", StepKind::module},         {"connection", StepKind::connect},
        {"cable", StepKind::connect},         {"modulation", StepKind::modulation}, {"parameter", StepKind::settings}};
    int best = line.length();
    StepKind kind = StepKind::module;
    for (const auto& word : words) {
        const int at = line.indexOfIgnoreCase(word.text);
        if (at >= 0 && at < best) {
            best = at;
            kind = word.kind;
        }
    }
    return kind;
}

juce::String AIChatComponent::EditPlanCard::headerText(int responseMs) {
    return responseMs < 0 ? juce::String("Edit plan")
                          : "Edit plan - took " + AIChatComponent::formatResponseTime(responseMs);
}

juce::String AIChatComponent::EditPlanCard::buildNotesLine(const juce::StringArray& notes, int skippedCount) {
    if (notes.isEmpty())
        return {};
    const int count = notes.size();
    const bool allSkipped = skippedCount >= count;
    juce::String line =
        juce::String(count) + (count == 1 ? " detail " : " details ") + (allSkipped ? "skipped: " : "adjusted: ");
    if (count == 1)
        return line + notes[0];
    // Up to kNotesShown are all named under the rows; above that the rest are one press away, in Show details.
    line = line.trimEnd();
    const int shown = count > kNotesShown ? kNotesShown - 1 : count;
    for (int i = 0; i < shown; ++i)
        line << "\n- " << notes[i];
    if (shown < count)
        line << "\n- and " << juce::String(count - shown) << " more in Show details";
    return line;
}

int AIChatComponent::EditPlanCard::notesHeight(int width) const {
    if (notesLine.isEmpty())
        return 0;
    return kRowGap / 2 + AIChatComponent::computeWrappedTextHeight(notesLabel.getFont(), notesLine,
                                                                   juce::jmax(40, width - kEditorSlack));
}

// The rows, the sentences under them and the notes line, from the top of `area`; what a gliding block has no room for
// yet is cut at its bottom, never drawn over the row below.
void AIChatComponent::EditPlanCard::layoutPreview(juce::Rectangle<int> area) {
    const float shown = previewWas.incoming();
    const auto place = [&](juce::Component& c, juce::Rectangle<int> r) {
        c.setBounds(r.withBottom(juce::jmax(r.getY(), juce::jmin(r.getBottom(), area.getBottom()))));
        c.setAlpha(shown);
    };
    auto b = area.withHeight(previewBlockHeight(area.getWidth()));
    auto rowsArea = b.removeFromTop(rowsHeight());
    for (size_t i = 0; i < rowViews.size(); ++i) {
        auto line = rowsArea.removeFromTop(PlanRowView::kHeight);
        place(*rowIcons[i], {line.getX(), line.getY() + 1, kIconSize, kIconSize});
        place(*rowViews[i], line.withTrimmedLeft(textInset()));
    }
    auto previewArea = b.removeFromTop(previewHeight(b.getWidth()));
    // Each icon sits at the top of its sentence, which wraps at the narrower text width.
    int rowY = previewArea.getY();
    for (int i = 0; i < previewLines.size(); ++i) {
        if (const auto at = rowViews.size() + (size_t)i; at < rowIcons.size())
            place(*rowIcons[at], {previewArea.getX(), rowY, kIconSize, kIconSize});
        rowY += AIChatComponent::computeWrappedTextHeight(
            previewLabel.getFont(), previewLines[i],
            juce::jmax(40, previewArea.getWidth() - textInset() - kEditorSlack));
    }
    place(previewLabel, previewArea.withTrimmedLeft(textInset()));
    previewLabel.setVisible(!previewLines.isEmpty() || rowViews.empty());
    if (notesLine.isNotEmpty()) {
        b.removeFromTop(kRowGap / 2);
        place(notesLabel, b.removeFromTop(notesHeight(b.getWidth()) - kRowGap / 2));
    }
}

void AIChatComponent::EditPlanCard::resized() {
    auto b = getLocalBounds().reduced(kPadding);
    headerLabel.setBounds(b.removeFromTop(kHeaderHeight).withTrimmedRight(titleReserve));
    b.removeFromTop(kRowGap);
    layoutPreview(b.removeFromTop(previewBlockNow(b.getWidth())));
    b.removeFromTop(kRowGap);
    placeRow->setBounds(b.getX(), b.getY(), b.getWidth(), placeRow->heightNow(b.getWidth()));
    b.removeFromTop(placeRow->extraHeight(b.getWidth(), kRowGap));
    b.setTop(b.getY() - kRowGap); // the note brings its own gap
    placeOffer(b);
    b.removeFromTop(kRowGap);

    // One row, quiet to loud (CardActionRow): Show details at the left, Save as preset outlined, Apply in the corner.
    // The full-size row first; when the three do not fit (a 280 px chat leaves the card 176 px), the buttons take
    // tighter padding and the link its short text ("Details" / "Hide"; its title and tooltip stay whole).
    using synth::ui::cardactions::fitWidth;
    constexpr int kGaps = 2 * synth::ui::cardactions::kButtonGap;
    auto setLinkText = [this](bool compact) {
        detailsButton.setButtonText(isExpanded ? (compact ? "Hide" : "Hide details")
                                               : (compact ? "Details" : "Show details"));
    };
    setLinkText(false);
    synth::ui::cardactions::Row row;
    row.link = &detailsButton;
    row.linkWidth = detailsButton.getIdealWidth();
    row.middleWidth = saveRowShown ? fitWidth(savePresetButton, 10) : 0;
    auto* primary = primaryButton();
    auto fitPrimary = [&](int pad, int minWidth) {
        return primary == nullptr ? 0 : fitWidth(static_cast<juce::TextButton&>(*primary), pad, minWidth);
    };
    row.primaryWidth = fitPrimary(10, 64);
    if (row.linkWidth + row.middleWidth + row.primaryWidth + kGaps > b.getWidth()) {
        setLinkText(true);
        row.linkWidth = detailsButton.getIdealWidth();
        row.middleWidth = saveRowShown ? fitWidth(savePresetButton, 6) : 0;
        row.primaryWidth = fitPrimary(8, 48);
    }
    if (saveRowShown)
        row.middle = &savePresetButton;
    row.primary = primary;
    const auto actionRow = b.removeFromTop(synth::ui::cardactions::kRowHeight);
    synth::ui::cardactions::layout(actionRow, row);
    if (primary != nullptr) {
        // The other of Apply and Undo shares the slot while they cross-fade; the status sits left of the group.
        auto* other = primary == &undoButton ? static_cast<juce::Component*>(applyButton.get()) : &undoButton;
        other->setBounds(primary->getBounds());
        const int groupLeft = saveRowShown ? savePresetButton.getX() : primary->getX();
        const int statusRight = groupLeft - synth::ui::cardactions::kButtonGap;
        const int statusLeft = juce::jmax(detailsButton.getRight() + 4, statusRight - 90);
        statusLabel.setBounds(statusLeft, actionRow.getY(), juce::jmax(0, statusRight - statusLeft),
                              actionRow.getHeight());
    }
    // A narrow chat leaves the status too little room between the link and the buttons; it then reads whole at the
    // left of the rating row below instead of being cut ("Appli...").
    const int statusNeeds = juce::GlyphArrangement::getStringWidthInt(statusLabel.getFont(), statusLabel.getText()) +
                            statusLabel.getBorderSize().getLeftAndRight() + 2;
    const bool statusInRatingRow = primaryButton() == nullptr || statusLabel.getWidth() < statusNeeds;
    b.removeFromTop(kRowGap);

    // The Undo question opens below the buttons, at its full size (the card grows to it as it fades in).
    const int conflictSpace = conflictSlot();
    if (conflictSpace > 0 || conflictFade_.isShown() || conflictFade_.isFading()) {
        const int conflictHeight = conflict.heightFor(b.getWidth());
        conflict.setBounds(b.getX(), b.getY(), b.getWidth(), conflictHeight);
        b.removeFromTop(conflictSpace);
    }

    // The comment row appears only once a rating is picked, so an answer nobody has judged does
    // not invite a comment with nothing to attach it to. The row and the details panel are placed at
    // their full size; while they fade the card's height (getRequiredHeight) is what grows, so they
    // are revealed from the top as it does.
    auto thumbsRow = b.removeFromTop(kFeedbackRowHeight);
    // Right-aligned, like the song card's rating row: the dislike at the content's right edge, the like left of it.
    // The same drawn thumbs as the song card, a square box centred on the row, so the icon sits on the row's middle.
    constexpr int kThumbSize = kFeedbackRowHeight;
    thumbsDownButton.setBounds(thumbsRow.removeFromRight(kThumbSize));
    thumbsRow.removeFromRight(ThumbButton::kGap);
    thumbsUpButton.setBounds(thumbsRow.removeFromRight(kThumbSize));
    if (statusInRatingRow) {
        thumbsRow.removeFromRight(ThumbButton::kGap);
        statusLabel.setJustificationType(juce::Justification::centredLeft);
        statusLabel.setBounds(thumbsRow);
    } else {
        statusLabel.setJustificationType(juce::Justification::centredRight);
    }

    const int panelHeight = detailsHeight(b.getWidth());
    auto rest = b.withHeight(kRowGap + kFeedbackRowHeight + kRowGap + panelHeight);
    rest.removeFromTop(kRowGap);
    auto commentRow = rest.removeFromTop(kFeedbackRowHeight);
    commentSaveButton.setBounds(commentRow.removeFromRight(55).reduced(2));
    commentField.setBounds(commentRow.reduced(2));

    const int commentSlot = commentRowSlot();
    auto detailsArea = b.withHeight(commentSlot + kRowGap + panelHeight);
    detailsArea.removeFromTop(commentSlot + kRowGap);
    detailsDisplay.setBounds(detailsArea);
}

int AIChatComponent::EditPlanCard::detailsHeight(int width) const {
    // Before the first open the panel is empty and sized from the summary; once filled the summary is gone, so the
    // lines kept at construction stand in for it (the text shown is those lines, then a note when it was cut).
    return synth::detailspanel::heightFor(
        detailsLines.isEmpty() ? juce::StringArray{"No further details."} : detailsLines, width, kDetailsHeight);
}

int AIChatComponent::EditPlanCard::commentRowSlot() const {
    return juce::roundToInt(static_cast<float>(kRowGap + kFeedbackRowHeight) * commentFade_.progress());
}

int AIChatComponent::EditPlanCard::getRequiredHeight(int width) const {
    int height = kPadding * 2 + kHeaderHeight + kRowGap + previewBlockNow(width - kPadding * 2) + kRowGap +
                 placeRow->extraHeight(width - kPadding * 2, kRowGap) + synth::ui::cardactions::kRowHeight + kRowGap +
                 kFeedbackRowHeight;
    height += commentRowSlot() + offerSlot(width - kPadding * 2);
    if (applyButton)
        height +=
            juce::roundToInt(static_cast<float>(conflict.heightFor(juce::jmax(40, width - kPadding * 2)) + kRowGap) *
                             conflictFade_.progress());
    height +=
        juce::roundToInt(static_cast<float>(kRowGap + detailsHeight(width - kPadding * 2)) * detailsFade_.progress());
    return height;
}

std::unique_ptr<juce::AccessibilityHandler> AIChatComponent::EditPlanCard::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
}

void AIChatComponent::EditPlanCard::setRating(AIChatComponent::PatchRatingUiState rating) {
    currentRating = rating;
    applyThemeColours();
    // A rating grows the card (the comment row fades in), and AIChatComponent::resized() is what
    // sizes each bubble, so that is the level that must lay out again.
    commentFade_.setShown(currentRating != AIChatComponent::PatchRatingUiState::None);
    relayout();
    notifyRate();
}

void AIChatComponent::EditPlanCard::notifyRate() {
    if (onRate)
        onRate(currentRating, commentField.getText());
}

// Deliberately no retry loop: the plan was previewed against the live project when it arrived, so
// what can fail here is the project having moved since (or a host build failing). That is worth
// reporting, not worth re-asking the model about.
bool AIChatComponent::applyEditPlan(size_t index) {
    if (index >= messages.size() || messages[index].planApplied)
        return false;
    if (!editWatch_->mayApply(index))
        return false; // the card asks first: an edit the plan depends on was made meanwhile
    const auto result = placing_->apply(messages[index]);
    juce::Logger::writeToLog("Edit plan apply: " + (result.ok ? juce::String("applied") : result.message));
    recordApplied(messages[index], result);
    if (result.ok) {
        messages[index].planApplied = true;
        rememberApplied(messages[index], result);
        editWatch_->applied(messages[index]);
        saveCurrentConversationLocally();
        return true;
    }

    // An Apply that does nothing and says nothing is indistinguishable from a broken button. The
    // redraw is deferred: this runs inside the card's own click, and updateChatDisplay() deletes it.
    messages.push_back({"assistant", planrejection::couldNot("Could not apply this edit plan", result.message), ""});
    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    juce::MessageManager::callAsync([safeThis] {
        if (auto* self = safeThis.getComponent())
            self->updateChatDisplay();
    });
    return false;
}

} // namespace synth
