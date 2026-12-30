#include "AIChatComponentSavedChat.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AIChatComponentAgentAsk.h"
#include "AIChatComponentEditVersions.h"
#include "AIChatComponentEditWatch.h"
#include "AIChatComponentPlacement.h"
#include "EffectMark.h"
#include "MacroSet.h"
#include "Project/ModuleFileRefs.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Assistant/AIChatComponent/CardUndoState.h"
#include <cmath>

namespace synth {

void AIChatComponent::SavedChat::capture(const AIChatComponent& chat, LocalConversation& out) {
    out.title = chat.deriveConversationTitle();
    out.titleSource = chat.currentTitleSource;
    const auto when = out.updatedAt;
    for (size_t i = 0; i < chat.messages.size(); ++i) {
        const auto& m = chat.messages[i];
        if ((m.role != "user" && m.role != "assistant") || m.notice)
            continue;
        out.hasSong = out.hasSong || songMarkerFor(m).isNotEmpty();
        out.messages.push_back(chat.editVersions_->toLocal(chat.messages, i, when));
        out.hasVersions = out.hasVersions || !out.messages.back().versions.empty();
    }
}

void AIChatComponent::SavedChat::replay(AIChatComponent& chat, const LocalConversation& saved,
                                        const juce::String& followUpsId) {
    std::vector<std::pair<juce::String, juce::String>> pairs;
    for (const auto& m : saved.messages)
        pairs.push_back({m.role, m.content});
    chat.agentAsks_->cleared();
    chat.resetFollowUps(followUpsId);
    chat.replayMessagesFrom(pairs);
    chat.editVersions_->restoreAll(saved.messages);

    // The model gets the restored turns back verbatim (a stored answer keeps its fenced json block unsplit, exactly as
    // the service's own history holds it), but never the saved time, the saved place or the saved
    // song card.
    std::vector<AIProvider::Message> turns;
    for (auto& pair : pairs) {
        takeDurationMarker(pair.second);
        Placing::takeMarker(pair.second);
        takeSongMarker(pair.second);
        turns.push_back({pair.first, pair.second});
    }
    chat.aiService.setHistory(turns);
}

// ============================================================================
// The copy inside a project bundle
// ============================================================================

namespace {

constexpr int kFocusRetryMs = 100;
constexpr int kFocusRetries = 30;

juce::var linesToVar(const juce::StringArray& lines) {
    juce::Array<juce::var> list;
    for (const auto& line : lines)
        list.add(line);
    return list;
}

juce::StringArray linesFromVar(const juce::var& v) {
    juce::StringArray lines;
    if (const auto* list = v.getArray())
        for (const auto& line : *list)
            lines.add(line.toString());
    return lines;
}

// A chat saved before rows had a kind says it in the words: "added" or "removed" with no old value.
planplace::Effect effectFromSaved(const juce::String& saved, const PlanChangeRow& row) {
    const auto word = saved.isNotEmpty() ? saved : (row.before.isEmpty() ? row.after : juce::String());
    if (word == "added")
        return planplace::Effect::added;
    return word == "removed" ? planplace::Effect::removed : planplace::Effect::changed;
}

juce::var rowsToVar(const std::vector<PlanChangeRow>& rows) {
    juce::Array<juce::var> list;
    for (const auto& row : rows) {
        auto* object = new juce::DynamicObject();
        object->setProperty("part", row.part);
        object->setProperty("setting", row.setting);
        object->setProperty("before", row.before);
        object->setProperty("after", row.after);
        object->setProperty("kind", songsteps::stepKindToString(row.kind));
        object->setProperty("effect", effectmark::word(row.effect));
        object->setProperty("reason", row.reason);
        list.add(juce::var(object));
    }
    return list;
}

std::vector<PlanChangeRow> rowsFromVar(const juce::var& v) {
    std::vector<PlanChangeRow> rows;
    if (const auto* list = v.getArray())
        for (const auto& item : *list) {
            PlanChangeRow row{item.getProperty("part", {}).toString(), item.getProperty("setting", {}).toString(),
                              item.getProperty("before", {}).toString(), item.getProperty("after", {}).toString(),
                              songsteps::stepKindFromString(item.getProperty("kind", {}).toString())};
            row.effect = effectFromSaved(item.getProperty("effect", {}).toString(), row);
            row.reason = item.getProperty("reason", {}).toString();
            rows.push_back(std::move(row));
        }
    return rows;
}

/** One Undo state out of the file, moved onto the project now open, or null when it does not hold up: the same gates
 *  a project file passes, because undoing writes it into the project. */
std::shared_ptr<const planrevert::PlanSnapshot> readState(const juce::var& saved, const juce::var& savedLive,
                                                          const juce::var& current, const juce::File& bundleDir,
                                                          const juce::AudioProcessorGraph& graph) {
    if (!saved.isObject())
        return nullptr;
    const auto passes = [&](planrevert::PlanSnapshot& state) {
        TimelineDoc timeline;
        MacroSet macros;
        const auto patch = AIStateMapper::validatePatch(state.graph, graph, /*clearExisting=*/true, /*trusted=*/false,
                                                        /*allowInternalModuleTypes=*/true);
        juce::String refused;
        if (!patch.ok)
            refused = patch.message;
        else if (!timeline.fromVar(state.timeline))
            refused = "its timeline";
        else if (!state.macros.isVoid() && !macros.fromVar(state.macros))
            refused = "its macros";
        else if (!std::isfinite(state.tempo) || state.tempo <= 0.0)
            refused = "its tempo";
        if (refused.isNotEmpty())
            juce::Logger::writeToLog("review chat: a card's Undo state was left out: " + refused);
        return refused.isEmpty();
    };
    auto state = planrevert::PlanSnapshot::fromVar(saved.clone());
    ModuleFileRefs::resolveOnLoad(state.graph, bundleDir);
    if (!passes(state))
        return nullptr;
    // Opening a project can settle small things (a lane moved home, a default filled in). Those differences belong to
    // no card, so they are carried into the state instead of being read as hand edits.
    if (savedLive.isObject())
        state = planrevert::PlanSnapshot::fromVar(planrevert::revert(current, savedLive, state.asVar(), false));
    return passes(state) ? std::make_shared<const planrevert::PlanSnapshot>(std::move(state)) : nullptr;
}

} // namespace

std::optional<reviewchat::Contents> AIChatComponent::SavedChat::forReview(const AIChatComponent& chat) {
    reviewchat::Contents contents;
    auto& conversation = contents.conversation;
    conversation.id = LocalHistoryStore::newConversationId();
    conversation.createdAt = conversation.updatedAt = juce::Time::getCurrentTime().toISO8601(true);
    capture(chat, conversation);
    if (conversation.messages.empty())
        return std::nullopt;

    // One entry per card, by the message's place in the conversation as capture() counts it.
    juce::Array<juce::var> cards;
    bool anyUndo = false;
    int place = -1;
    const MessageData* last = nullptr;
    for (const auto& m : chat.messages) {
        if ((m.role != "user" && m.role != "assistant") || m.notice)
            continue;
        ++place;
        last = &m;
        if (m.planJson.isEmpty())
            continue;
        auto* card = new juce::DynamicObject();
        cards.add(juce::var(card));
        card->setProperty("message", place);
        card->setProperty("text", m.text);
        card->setProperty("ok", m.planOk);
        card->setProperty("lines", linesToVar(m.planPreviewLines));
        if (m.planEdits != nullptr && m.planEdits->rejection.isNotEmpty())
            card->setProperty("reason", m.planEdits->rejection);
        card->setProperty("details", m.planDetails);
        card->setProperty("notes", linesToVar(m.planNotes));
        card->setProperty("skipped", m.planSkippedCount);
        card->setProperty("notDone", m.planNotDone);
        card->setProperty("rows", rowsToVar(m.planRows));
        card->setProperty("patchLines", m.planPatchLines);
        card->setProperty("played", m.planPlayed);
        if (m.cardUndo != nullptr && m.cardUndo->usable()) {
            card->setProperty("before", m.cardUndo->before->asVar());
            card->setProperty("after", m.cardUndo->after->asVar());
            anyUndo = true;
        }
    }
    auto* review = new juce::DynamicObject();
    contents.review = juce::var(review);
    review->setProperty("cards", cards);
    if (last != nullptr) {
        juce::StringArray suggestions;
        for (const auto& text : last->followUps)
            suggestions.add(text);
        review->setProperty("suggestions", linesToVar(suggestions));
    }
    if (anyUndo)
        if (const auto live = chat.aiService.capturePlanSnapshot())
            review->setProperty("live", live->asVar());
    return contents;
}

void AIChatComponent::SavedChat::showForReview(AIChatComponent& chat, const reviewchat::Contents& contents,
                                               const juce::File& bundleDir, const juce::AudioProcessorGraph& graph) {
    if (chat.isWaitingForResponse) {
        chat.agentAsks_->cancelled();
        chat.cancelRequest();
    }
    replay(chat, contents.conversation, {});
    // No identity: this is nobody's saved conversation until the next exchange mints it one.
    chat.currentLocalConversationId = {};
    chat.currentLocalConversationCreatedAt = {};
    LocalConversation header;
    header.title = contents.conversation.title;
    header.titleSource = contents.conversation.titleSource;
    chat.adoptConversationMetadata(header);
    chat.aiService.setConversationId({});

    const auto current = chat.aiService.capturePlanSnapshot();
    const auto currentVar = current.has_value() ? current->asVar() : juce::var();
    const auto live = contents.review.getProperty("live", {});
    if (const auto* cards = contents.review.getProperty("cards", {}).getArray())
        for (const auto& card : *cards) {
            const int place = card.getProperty("message", -1);
            if (!juce::isPositiveAndBelow(place, (int)chat.messages.size()))
                continue;
            auto& m = chat.messages[(size_t)place];
            if (m.role != "assistant" || m.planJson.isEmpty())
                continue;
            // Replaying previewed the plan against a project that may already hold it; the card reads as it did when
            // the chat was saved instead.
            m.text = card.getProperty("text", m.text).toString();
            m.planOk = (bool)card.getProperty("ok", m.planOk) || m.song != nullptr;
            m.planPreviewLines = linesFromVar(card.getProperty("lines", {}));
            m.planDetails = card.getProperty("details", {}).toString();
            m.planNotes = linesFromVar(card.getProperty("notes", {}));
            m.planSkippedCount = juce::jmax(0, (int)card.getProperty("skipped", 0));
            m.planNotDone = card.getProperty("notDone", {}).toString();
            m.planRows = rowsFromVar(card.getProperty("rows", {}));
            m.planPatchLines = juce::jlimit(0, m.planPreviewLines.size(), (int)card.getProperty("patchLines", 0));
            m.planPlayed = card.getProperty("played", {});
            if (!m.planOk)
                EditWatch::restoreRefused(m, card.getProperty("reason", {}).toString());
            if (!current.has_value() || !m.planApplied)
                continue;
            const auto before = readState(card.getProperty("before", {}), live, currentVar, bundleDir, graph);
            const auto after = readState(card.getProperty("after", {}), live, currentVar, bundleDir, graph);
            if (before == nullptr || after == nullptr ||
                planrevert::stateOf(before->asVar(), after->asVar(), currentVar) == planrevert::PlanState::elsewhere)
                continue; // Apply again still works: it is the plan itself
            ProjectEditResult held;
            held.liveBefore = before;
            held.liveAfter = after;
            chat.rememberApplied(m, held);
            if (m.song != nullptr)
                m.song->undoable = true;
        }

    if (!chat.messages.empty() && chat.messages.back().role == "assistant") {
        auto* envelope = new juce::DynamicObject();
        juce::var offered(envelope);
        envelope->setProperty("suggestions", contents.review.getProperty("suggestions", {}));
        chat.messages.back().followUps = takeFollowUps(offered, chat.aiService.projectSoundNames());
    }
    chat.updateChatDisplay();
    chat.refreshCardPhases(); // a card taken back before the save reads Apply again, not Undo
}

void AIChatComponent::SavedChat::focusField(AIChatComponent& chat) {
    struct Attempt {
        static void run(juce::Component::SafePointer<AIChatComponent> safeChat, int clicksBefore, int left) {
            auto* self = safeChat.getComponent();
            if (self == nullptr || self->inputField.hasKeyboardFocus(true))
                return;
            if (juce::Desktop::getInstance().getMouseButtonClickCounter() != clicksBefore)
                return; // the person has clicked somewhere since; a window coming up moves the keys without a click
            self->inputField.grabKeyboardFocus();
            if (left > 0 && self->getPeer() != nullptr && !self->inputField.hasKeyboardFocus(true))
                juce::Timer::callAfterDelay(kFocusRetryMs,
                                            [safeChat, clicksBefore, left] { run(safeChat, clicksBefore, left - 1); });
        }
    };
    chat.inputField.setCaretPosition(chat.inputField.getTotalNumChars());
    ++chat.inputFocusRequests_;
    Attempt::run(&chat, juce::Desktop::getInstance().getMouseButtonClickCounter(), kFocusRetries);
}

} // namespace synth
