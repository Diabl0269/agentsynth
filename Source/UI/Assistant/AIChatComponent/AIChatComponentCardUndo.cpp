#include "AI/PlanRejectionReasons.h"
#include "AI/PlanRevert/PlanRevert.h"
#include "AIChatComponent.h"
#include "AIChatComponentEditPlanCard.h"
#include "AIChatComponentEditVersions.h"
#include "AIChatComponentEditWatch.h"
#include "AIChatComponentPlacement.h"
#include "AIChatComponentSteer.h"
#include "CardActionRow.h"
#include "CardUndoConflict.h"
#include "UI/Assistant/AIChatComponent/CardUndoState.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ButtonStyles.h"
#include "UI/Theme/ReadableText.h"

namespace synth {

// Concern: Undo and Apply again on an edit plan card (docs/ai/timeline-ops.md#undo-and-apply-again-on-the-card).
// The card's Undo is ONE new step on the project's shared undo stack: the live project is read now, the plan's change
// (the snapshots taken around its apply) is taken out of it as a three-way revert, and the result is written back
// through AIIntegrationService::restorePlanSnapshot. So Cmd+Z brings the plan back and Shift+Cmd+Z undoes it again, and
// nothing here ever pops the stack.

void AIChatComponent::rememberApplied(MessageData& data, const ProjectEditResult& result) {
    data.cardUndo = result.liveBefore != nullptr && result.liveAfter != nullptr
                        ? std::make_shared<CardUndoState>(CardUndoState{result.liveBefore, result.liveAfter})
                        : nullptr;
    if (data.cardUndo != nullptr)
        editWatch_->changedByCard(*data.cardUndo);
    // The card follows Cmd+Z and Shift+Cmd+Z for as long as the chat lives; the hook is made once the first card needs
    // it.
    if (undoSettledHook_ == nullptr)
        undoSettledHook_ = aiService.addUndoSettledHook([this] { refreshCardPhases(); });
}

namespace {
// "waveform" -> "Waveform": the first letter only, so a parameter id reads as a setting name.
juce::String sentenceCase(const juce::String& text) {
    const auto first = juce::CharacterFunctions::toUpperCase(text[0]); // not-ui-text: first letter only
    return juce::String::charToString(first) + text.substring(1);
}

juce::String squashed(const juce::String& text) { return text.removeCharacters(" _-").toLowerCase(); }

// The revert names a place by its module type and parameter id ("Oscillator", "waveform"); the question says it the
// way the card's rows do ("Oscillator 2", "Waveform"), so "You moved Oscillator 2 Waveform" names the card it means.
void nameLikeTheRows(std::vector<planrevert::Conflict>& conflicts, const std::vector<PlanChangeRow>& rows) {
    for (auto& conflict : conflicts) {
        bool named = false;
        for (const auto& row : rows)
            if ((row.part == conflict.part || row.part.startsWith(conflict.part + " ")) &&
                squashed(row.setting) == squashed(conflict.setting)) {
                conflict.part = row.part;
                conflict.setting = row.setting;
                named = true;
                break;
            }
        if (!named && conflict.setting.isNotEmpty() && !conflict.setting.containsChar(' '))
            conflict.setting = sentenceCase(conflict.setting);
    }
}
} // namespace

CardUndoHooks AIChatComponent::cardUndoHooks(size_t index) {
    CardUndoHooks hooks;
    hooks.meter = aiService.tempoMap();
    hooks.canUndo = [this, index] {
        return index < messages.size() && messages[index].cardUndo != nullptr && messages[index].cardUndo->usable();
    };
    hooks.probe = [this, index] {
        std::vector<planrevert::Conflict> conflicts;
        const auto current = aiService.capturePlanSnapshot();
        if (index < messages.size() && messages[index].cardUndo != nullptr && messages[index].cardUndo->usable() &&
            current.has_value()) {
            const auto& held = *messages[index].cardUndo;
            planrevert::revert(held.before->asVar(), held.after->asVar(), current->asVar(), false, &conflicts);
            nameLikeTheRows(conflicts, messages[index].planRows);
        }
        return conflicts;
    };
    hooks.undo = [this, index](bool keepMine) { return restoreCard(index, false, keepMine); };
    hooks.applyAgain = [this, index] {
        if (index < messages.size() && messages[index].cardUndo != nullptr && messages[index].cardUndo->usable())
            return restoreCard(index, true, false);
        return applyEditPlanAgain(index);
    };
    return hooks;
}

// `putBack` false: take the plan out (`keepMine` keeps a setting the user moved since); true: put the plan's values
// back, overriding a hand edit of the same setting.
bool AIChatComponent::restoreCard(size_t index, bool putBack, bool keepMine) {
    if (index >= messages.size() || messages[index].cardUndo == nullptr || !messages[index].cardUndo->usable())
        return false;
    const auto current = aiService.capturePlanSnapshot();
    if (!current.has_value())
        return false;
    const auto& held = *messages[index].cardUndo;
    const auto target = putBack
                            ? planrevert::revert(held.after->asVar(), held.before->asVar(), current->asVar(), false)
                            : planrevert::revert(held.before->asVar(), held.after->asVar(), current->asVar(), keepMine);
    const auto result = aiService.restorePlanSnapshot(planrevert::PlanSnapshot::fromVar(target));
    juce::Logger::writeToLog(juce::String(putBack ? "Edit plan apply again: " : "Edit plan undo: ") +
                             (result.ok ? juce::String("done") : result.message));
    if (result.ok) {
        messages[index].planUndone = !putBack;
        if (const auto after = aiService.capturePlanSnapshot(); after.has_value())
            editWatch_->changedByCard({std::make_shared<const planrevert::PlanSnapshot>(*current),
                                       std::make_shared<const planrevert::PlanSnapshot>(*after)});
        return true;
    }
    const auto* leadIn = putBack ? "Could not apply this change again" : "Could not undo this change";
    messages.push_back({"assistant", planrejection::couldNot(leadIn, result.message), ""});
    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    juce::MessageManager::callAsync([safeThis] {
        if (auto* self = safeThis.getComponent())
            self->updateChatDisplay();
    });
    return false;
}

// A plan from a chat opened out of History has no snapshots (they are per project and per session), so Apply again is
// the plan itself on top of what is there: a track of the same name already in the project makes the new one "Bass 2".
bool AIChatComponent::applyEditPlanAgain(size_t index) {
    if (index >= messages.size() || isWaitingForResponse)
        return false;
    const auto [result, added] = placing_->applyAgain(messages[index]);
    juce::Logger::writeToLog("Edit plan apply again: " + (result.ok ? juce::String("applied") : result.message));
    recordApplied(messages[index], result);
    juce::String text;
    if (result.ok) {
        messages[index].planUndone = false;
        rememberApplied(messages[index], result);
        text = added;
    } else {
        text = planrejection::couldNot("Could not apply this edit plan again", result.message);
    }
    if (text.isNotEmpty()) {
        messages.push_back({"assistant", text, ""});
        juce::Component::SafePointer<AIChatComponent> safeThis(this);
        juce::MessageManager::callAsync([safeThis] {
            if (auto* self = safeThis.getComponent())
                self->updateChatDisplay();
        });
    }
    return result.ok;
}

// After every undo or redo step: each card that still holds its snapshots reads what the project holds now.
void AIChatComponent::refreshCardPhases() {
    const auto current = aiService.capturePlanSnapshot();
    if (!current.has_value())
        return;
    for (size_t i = 0; i < messages.size(); ++i) {
        steer_->followUndo(i, *current);
        const auto& held = messages[i].cardUndo;
        if (held == nullptr || !held->usable())
            continue;
        const auto state = planrevert::stateOf(held->before->asVar(), held->after->asVar(), current->asVar());
        if (state == planrevert::PlanState::elsewhere)
            continue; // overwritten since: the card keeps the phase its own last press left
        const auto phase = state == planrevert::PlanState::undone ? CardPhase::undone : CardPhase::applied;
        if (messages[i].song != nullptr) {
            const bool undone = phase == CardPhase::undone;
            if (messages[i].song->undone != undone) {
                messages[i].song->undone = undone;
                messages[i].song->notice = {};
                refreshSongBubble(i);
            }
        } else {
            setPlanCardPhase(i, phase);
        }
    }
}

void AIChatComponent::dropCardSnapshots() {
    editVersions_->dropSnapshots();
    editWatch_->dropSnapshots();
    for (size_t i = 0; i < messages.size(); ++i) {
        if (messages[i].song != nullptr)
            steer_->dropSnapshots(*messages[i].song);
        if (messages[i].cardUndo == nullptr)
            continue;
        messages[i].cardUndo.reset();
        if (messages[i].song != nullptr) {
            messages[i].song->undoable = false;
            messages[i].song->undone = false;
            refreshSongBubble(i);
            continue;
        }
        setPlanCardPhase(i, std::nullopt);
    }
}

} // namespace synth

namespace synth {

// Concern: the Undo question of an edit plan card and a song card; see CardUndoConflict.h.

namespace {
constexpr int kEditorSlack = 2;
constexpr int kGap = 4;
constexpr int kMaxNamed = 3;
// Built per call: a Font held in static storage outlives JUCE's typeface cache and aborts the process at exit.
juce::Font titleFont() { return juce::Font(13.0f, juce::Font::bold); }
juce::Font bodyFont() { return juce::Font(12.0f); }
} // namespace

CardUndoConflict::CardUndoConflict() {
    setComponentID("planConflict");
    setTitle("Undo this change?");
    for (auto* text : {&titleText, &bodyText, &askText}) {
        addAndMakeVisible(*text);
        text->setTabStop(false);
    }
    bodyText.setComponentID("planConflictBody");
    titleText.setMessage("Undo this change?", titleFont(), juce::Colours::white);
    ask = "Undo the rest and keep yours, or put everything back?";
    askText.setMessage(ask, bodyFont(), juce::Colours::white);

    addAndMakeVisible(cancelButton);
    cancelButton.setComponentID("planConflictCancel");
    cancelButton.setTitle("Cancel undo");
    cancelButton.setTooltip("Leave the project as it is");
    cancelButton.onClick = [this] {
        if (onCancel)
            onCancel();
    };
    addAndMakeVisible(keepMineButton);
    keepMineButton.setComponentID("planUndoKeepMine");
    keepMineButton.setButtonText("Undo, keep mine");
    keepMineButton.setTitle("Undo, keep my changes");
    keepMineButton.setTooltip("Take back the rest of this change and keep the settings you moved");
    keepMineButton.onClick = [this] {
        if (onKeepMine)
            onKeepMine();
    };
    addAndMakeVisible(undoAllButton);
    undoAllButton.setComponentID("planUndoAll");
    undoAllButton.setButtonText("Undo all");
    undoAllButton.setTitle("Undo all changes");
    undoAllButton.setTooltip("Put everything back as it was before this change, including the settings you moved");
    undoAllButton.onClick = [this] {
        if (onUndoAll)
            onUndoAll();
    };
    // Tab order: Cancel, Undo keep mine, Undo all.
    undoAllButton.toFront(false);
}

void CardUndoConflict::setConflicts(const std::vector<planrevert::Conflict>& conflicts) {
    juce::StringArray named;
    for (size_t i = 0; i < conflicts.size() && (int)i < kMaxNamed; ++i) {
        const auto& c = conflicts[i];
        named.add((c.part + " " + c.setting).trim());
    }
    if (conflicts.empty()) {
        body = "You changed this by hand after the change.";
    } else if (conflicts.size() == 1) {
        body = "You moved " + named[0] + " after this change.";
    } else {
        body = "You moved " + juce::String((int)conflicts.size()) +
               " settings after this change: " + named.joinIntoString(", ") +
               (conflicts.size() > (size_t)kMaxNamed ? " and more." : ".");
    }
    bodyText.setMessage(body, bodyFont(), bodyText.findColour(juce::TextEditor::textColourId));
    bodyText.setDescription(body);
    setDescription(body + " " + ask);
}

void CardUndoConflict::applyColours(const juce::Component& themed) {
    const auto& c = synth::theme::themeOf(themed).colors;
    titleText.setTextColour(c.textPrimary);
    bodyText.setTextColour(c.textPrimary);
    askText.setTextColour(c.textMuted);
    synth::theme::applyOutlinedStyle(keepMineButton, c);
    undoAllButton.setColour(juce::TextButton::buttonColourId, c.accent);
    undoAllButton.setColour(juce::TextButton::textColourOffId, synth::theme::readableTextOn(c.accent, c.textPrimary));
}

void CardUndoConflict::focusFirstButton() {
    if (isShowing())
        cancelButton.grabKeyboardFocus();
}

// A key no button takes travels up from the focused button to here; Escape answers the question as Cancel does.
bool CardUndoConflict::keyPressed(const juce::KeyPress& key) {
    if (key != juce::KeyPress::escapeKey)
        return false;
    if (onCancel)
        onCancel();
    return true;
}

int CardUndoConflict::heightFor(int width) const {
    const int textWidth = juce::jmax(40, width - kEditorSlack);
    return 18 + AIChatComponent::computeWrappedTextHeight(bodyFont(), body, textWidth) +
           AIChatComponent::computeWrappedTextHeight(bodyFont(), ask, textWidth) + 2 * kGap +
           synth::ui::cardactions::kRowHeight;
}

void CardUndoConflict::resized() {
    auto b = getLocalBounds();
    const int textWidth = juce::jmax(40, b.getWidth() - kEditorSlack);
    titleText.setBounds(b.removeFromTop(18));
    bodyText.setBounds(b.removeFromTop(AIChatComponent::computeWrappedTextHeight(bodyFont(), body, textWidth)));
    b.removeFromTop(kGap);
    askText.setBounds(b.removeFromTop(AIChatComponent::computeWrappedTextHeight(bodyFont(), ask, textWidth)));
    b.removeFromTop(kGap);
    using synth::ui::cardactions::fitWidth;
    synth::ui::cardactions::Row row;
    row.link = &cancelButton;
    row.linkWidth = cancelButton.getIdealWidth();
    row.middle = &keepMineButton;
    row.middleWidth = fitWidth(keepMineButton, 10);
    row.primary = &undoAllButton;
    row.primaryWidth = fitWidth(undoAllButton, 10, 64);
    synth::ui::cardactions::layout(b.removeFromTop(synth::ui::cardactions::kRowHeight), row);
}

} // namespace synth
