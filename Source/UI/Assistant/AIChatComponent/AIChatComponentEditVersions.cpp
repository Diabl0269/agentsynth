#include "AIChatComponentEditVersions.h"
#include "AI/PlanRevert/PlanRevert.h"
#include "AIChatComponentCardReply.h"
#include "AIChatComponentPlacement.h"
#include "AIChatComponentSelection.h"
#include "AIChatComponentWordReply.h"
#include "CardUndoState.h"
#include "EditVersionViews.h"
#include "TestMode/TestModeStateProvider.h"
#include "WordReplyContext.h"
#include <iterator>

namespace synth {

// Concern: editing a sent message -- the editor, the question about the work done after it, the versions an edit
// leaves and switching between them, and keeping the project and the model's history in step with the version shown.

namespace {
const juce::String kDot = juce::String::fromUTF8(" \xc2\xb7 ");

juce::String quoted(const juce::String& text) {
    constexpr int kMax = 60;
    auto line = text.replaceCharacters("\r\n", "  ").trim();
    if (line.length() > kMax)
        line = line.substring(0, kMax).trim() + juce::String::fromUTF8("\xe2\x80\xa6");
    return juce::String::fromUTF8("\xe2\x80\x9c") + line + juce::String::fromUTF8("\xe2\x80\x9d");
}

std::shared_ptr<const planrevert::PlanSnapshot> shared(const std::optional<planrevert::PlanSnapshot>& snapshot) {
    return snapshot.has_value() ? std::make_shared<const planrevert::PlanSnapshot>(*snapshot) : nullptr;
}

bool same(const std::shared_ptr<const planrevert::PlanSnapshot>& a, const planrevert::PlanSnapshot& b) {
    return a != nullptr && planrevert::sameVar(a->asVar(), b.asVar());
}
} // namespace

AIChatComponent::EditVersions::EditVersions(AIChatComponent& owner)
    : chat(owner) {
    probe_.setComponentID("aiEditVersions");
    probe_.setSize(1, 1);
    probe_.setInterceptsMouseClicks(false, false);
    probe_.setAccessible(false);
    chat.addChildComponent(probe_);
    synth::testmode::setStateProvider(probe_, [this](juce::DynamicObject& into) {
        juce::StringArray rows;
        for (const auto& row : rows_)
            rows.add(row.who + " " + row.what);
        into.setProperty("editing", editingId_ != 0);
        into.setProperty("asking", asking_);
        into.setProperty("draft", draft_);
        into.setProperty("rows", rows.joinIntoString("|"));
        juce::String versions;
        for (const auto& message : chat.messages)
            if (const auto it = entries_.find(message.id); it != entries_.end() && it->second.versions.size() > 1) {
                versions = juce::String(it->second.shown + 1) + " / " + juce::String((int)it->second.versions.size());
                break;
            }
        into.setProperty("versions", versions);
    });
}

AIChatComponent::EditVersions::~EditVersions() = default;

void AIChatComponent::EditVersions::later(std::function<void(EditVersions&)> action) {
    juce::Component::SafePointer<AIChatComponent> safe(&chat);
    juce::MessageManager::callAsync([safe, action] {
        if (auto* self = safe.getComponent())
            action(*self->editVersions_);
    });
}

int AIChatComponent::EditVersions::indexOf(std::int64_t id) const {
    for (size_t i = 0; i < chat.messages.size(); ++i)
        if (chat.messages[i].id == id)
            return (int)i;
    return -1;
}

// An edit swaps the tail under the build card and a request in flight, so none of it runs while one is out.
bool AIChatComponent::EditVersions::canAct() const {
    return !chat.isWaitingForResponse && !chat.projectLoading_ && chat.songBuildIndex < 0;
}

int AIChatComponent::EditVersions::versionCount(std::int64_t id) const {
    const auto it = entries_.find(id);
    return it == entries_.end() ? 1 : (int)it->second.versions.size();
}

int AIChatComponent::EditVersions::shownVersion(std::int64_t id) const {
    const auto it = entries_.find(id);
    return it == entries_.end() ? 0 : it->second.shown;
}

const AIChatComponent::EditVersions::Mark* AIChatComponent::EditVersions::markOf(std::int64_t id) const {
    const auto it = marks_.find(id);
    return it == marks_.end() ? nullptr : &it->second;
}

void AIChatComponent::EditVersions::noteSent(MessageData& m) {
    Mark mark;
    mark.before = shared(chat.aiService.capturePlanSnapshot());
    mark.serial = chat.aiService.undoEditSerial();
    mark.history = chat.aiService.getHistory();
    marks_[m.id] = std::move(mark);
    if (pendingQuote_.isNotEmpty())
        m.replyTitle = pendingQuote_;
}

void AIChatComponent::EditVersions::dropSnapshots() {
    marks_.clear();
    goBackOk_ = false;
    for (auto& [id, entry] : entries_) {
        entry.projectless = true;
        entry.shownAt = nullptr;
        for (auto& version : entry.versions)
            version.endState = nullptr;
    }
}

void AIChatComponent::EditVersions::clear() {
    entries_.clear();
    marks_.clear();
    editingId_ = 0;
    draft_.clear();
    asking_ = false;
    rows_.clear();
    undoHook_ = nullptr;
}

void AIChatComponent::EditVersions::ensureUndoHook() {
    if (undoHook_ == nullptr)
        undoHook_ = chat.aiService.addUndoSettledHook([this] { onUndoSettled(); });
}

// ---- The bubble's view of it -----------------------------------------------------------------------------------

EditBubbleSpec AIChatComponent::EditVersions::specFor(const MessageData& m) {
    EditBubbleSpec spec;
    if (m.role != "user" || m.notice)
        return spec;
    const auto id = m.id;
    spec.active = true;
    spec.enabled = canAct();
    spec.disabledReason = chat.projectLoading_ ? "Available once the project has finished loading"
                                               : "Wait for the answer, then edit this message";
    if (const auto it = entries_.find(id); it != entries_.end() && it->second.versions.size() > 1) {
        spec.versionCount = (int)it->second.versions.size();
        spec.shown = it->second.shown;
        spec.projectNote = it->second.projectless;
    }
    spec.editing = editingId_ == id;
    spec.draft = spec.editing ? draft_ : juce::String();
    spec.asking = spec.editing && asking_;
    spec.askFresh = askFresh_;
    spec.rows = rows_;
    spec.goBackEnabled = goBackOk_;
    spec.goBackReason = "The project copy from before this message is gone after reopening";
    spec.onPencil = [this, id] { later([id](EditVersions& v) { v.beginEdit(id); }); };
    spec.onCancel = [this] { later([](EditVersions& v) { v.cancel(); }); };
    spec.onAskBelow = [this] { later([](EditVersions& v) { v.askBelow(); }); };
    spec.onGoBack = [this] { later([](EditVersions& v) { v.goBack(); }); };
    spec.onDraft = [this](const juce::String& text) { draft_ = text; };
    spec.onSubmit = [this](const juce::String& text) { later([text](EditVersions& v) { v.submit(text); }); };
    spec.onStep = [this, id](int delta) { later([id, delta](EditVersions& v) { v.step(id, delta); }); };
    return spec;
}

void AIChatComponent::EditVersions::rebuild() {
    const int top = chat.viewport.getViewPositionY();
    chat.updateChatDisplay();
    chat.viewport.setViewPosition(0, top);
}

void AIChatComponent::EditVersions::showBubble(size_t index) {
    auto* bubble = chat.bubbleComponent(index);
    if (bubble == nullptr)
        return;
    const int top = chat.viewport.getViewPositionY();
    const int height = chat.viewport.getHeight();
    if (bubble->getBottom() > top + height)
        chat.viewport.setViewPosition(0, juce::jmax(bubble->getY(), bubble->getBottom() - height));
    else if (bubble->getY() < top)
        chat.viewport.setViewPosition(0, bubble->getY());
}

void AIChatComponent::EditVersions::focusIn(size_t index, const char* id) {
    if (auto* bubble = chat.bubbleComponent(index))
        if (auto* target = bubble->findChildWithID(id); target != nullptr && target->isEnabled())
            target->grabKeyboardFocus();
}

// ---- Editing -----------------------------------------------------------------------------------------------------

bool AIChatComponent::EditVersions::beginEdit(std::int64_t id) {
    const int index = indexOf(id);
    if (index < 0 || !canAct() || chat.messages[(size_t)index].role != "user" || chat.messages[(size_t)index].notice)
        return false;
    editingId_ = id;
    draft_ = chat.messages[(size_t)index].text;
    asking_ = false;
    rebuild();
    showBubble((size_t)index);
    focusIn((size_t)index, "aiEditField");
    return true;
}

bool AIChatComponent::EditVersions::beginEditLast() {
    for (size_t i = chat.messages.size(); i-- > 0;)
        if (chat.messages[i].role == "user" && !chat.messages[i].notice)
            return beginEdit(chat.messages[i].id);
    return false;
}

bool AIChatComponent::EditVersions::cancel() {
    if (editingId_ == 0)
        return false;
    const auto id = editingId_;
    if (asking_) {
        asking_ = false;
        rebuild();
        if (const int index = indexOf(id); index >= 0)
            focusIn((size_t)index, "aiEditField");
        return true;
    }
    editingId_ = 0;
    draft_.clear();
    rebuild();
    chat.inputField.grabKeyboardFocus();
    return true;
}

// What was done after message `index`: a row per applied card or built song, and one for the changes made by hand.
AIChatComponent::EditVersions::Analysis AIChatComponent::EditVersions::analyse(size_t index) {
    Analysis result;
    const auto live = chat.aiService.capturePlanSnapshot();
    const auto* mark = markOf(chat.messages[index].id);
    std::shared_ptr<const planrevert::PlanSnapshot> baseline = mark != nullptr ? mark->before : nullptr;
    for (size_t i = index + 1; i < chat.messages.size(); ++i) {
        const auto& m = chat.messages[i];
        if (m.notice)
            continue;
        if (m.cardUndo != nullptr && m.cardUndo->usable() && live.has_value() && same(m.cardUndo->before, *live))
            continue; // a card the user took back, leaving the project as it was before it, is not work to lose
        if (m.song != nullptr && m.song->phase == SongSession::Phase::built && !m.song->undone) {
            result.rows.push_back({"Synthy", "built " + CardReply::titleOf(m)});
        } else if (m.song == nullptr && m.planApplied && m.planJson.isNotEmpty()) {
            const int changes = (int)m.planRows.size();
            juce::String what = juce::String(changes) + (changes == 1 ? " change" : " changes");
            if (changes > 0)
                what << kDot << (m.planRows[0].part + " " + m.planRows[0].setting).trim()
                     << (changes > 1 ? juce::String::fromUTF8(" \xe2\x80\xa6") : juce::String());
            result.rows.push_back({"Synthy", changes > 0 ? what : juce::String("an edit plan")});
        } else {
            continue;
        }
        if (m.cardUndo != nullptr && m.cardUndo->usable())
            baseline = m.cardUndo->after;
    }
    result.canGoBack = mark != nullptr && mark->before != nullptr && live.has_value();
    if (live.has_value() && baseline != nullptr && !same(baseline, *live))
        result.rows.push_back({"You", "changes by hand"});
    if (live.has_value() && mark != nullptr && mark->before != nullptr)
        result.hasWork = !same(mark->before, *live);
    else if (live.has_value())
        result.hasWork = !result.rows.empty();
    else
        result.hasWork = (mark != nullptr && mark->serial != chat.aiService.undoEditSerial()) || !result.rows.empty();
    if (result.hasWork && result.rows.empty())
        result.rows.push_back({"You", "changes by hand"});
    return result;
}

void AIChatComponent::EditVersions::submit(const juce::String& text) {
    const int index = indexOf(editingId_);
    const auto words = text.trim();
    if (index < 0 || words.isEmpty() || !canAct())
        return;
    if (words == chat.messages[(size_t)index].text.trim()) {
        cancel(); // nothing changed: there is nothing to send again
        return;
    }
    draft_ = words;
    const auto work = analyse((size_t)index);
    if (!work.hasWork) {
        resend(editingId_, words, false);
        return;
    }
    asking_ = true;
    askFresh_ = true;
    rows_ = work.rows;
    goBackOk_ = work.canGoBack;
    rebuild();
    showBubble((size_t)index);
    if (auto* card =
            dynamic_cast<EditQuestionCard*>(chat.bubbleComponent((size_t)index) != nullptr
                                                ? chat.bubbleComponent((size_t)index)->findChildWithID("aiEditQuestion")
                                                : nullptr)) {
        card->reveal();
        chat.resized();
        card->focusAskBelow();
    }
    askFresh_ = false;
}

void AIChatComponent::EditVersions::askBelow() {
    const int index = indexOf(editingId_);
    if (index < 0 || !asking_ || !canAct())
        return;
    const auto words = draft_.trim();
    pendingQuote_ = quoted(chat.messages[(size_t)index].text);
    editingId_ = 0;
    asking_ = false;
    draft_.clear();
    rebuild();
    chat.sendRequest(words, true, 0);
    pendingQuote_.clear();
}

void AIChatComponent::EditVersions::goBack() {
    if (editingId_ == 0 || !asking_ || !goBackOk_)
        return;
    resend(editingId_, draft_.trim(), true);
}

std::vector<AIProvider::Message> AIChatComponent::EditVersions::historyUpTo(size_t count) const {
    std::vector<AIProvider::Message> turns;
    for (size_t i = 0; i < count && i < chat.messages.size(); ++i) {
        const auto& m = chat.messages[i];
        if ((m.role != "user" && m.role != "assistant") || m.notice)
            continue;
        auto content = reconstructMessageContent(m);
        takeDurationMarker(content);
        Placing::takeMarker(content);
        takeSongMarker(content);
        turns.push_back({m.role, content});
    }
    return turns;
}

// The old wording and everything after it are kept as a version; the new wording goes out in the same bubble, with
// the chat after it cut away, the project put back to before the message when asked, and the model's history reset
// to the turns before it.
void AIChatComponent::EditVersions::resend(std::int64_t id, const juce::String& text, bool restoreBefore) {
    const int found = indexOf(id);
    if (found < 0 || !canAct())
        return;
    const auto index = (size_t)found;
    auto& entry = entries_[id];
    const auto* mark = markOf(id);
    const auto before = mark != nullptr ? mark->before : nullptr;
    const auto now = shared(chat.aiService.capturePlanSnapshot());
    if (restoreBefore && before != nullptr) {
        const auto result = chat.aiService.restorePlanSnapshot(*before);
        if (!result.ok) {
            chat.messages.push_back(
                {"assistant", "Could not go back: " + (result.message.isNotEmpty() ? result.message : "unknown error"),
                 ""});
            rebuild();
            return;
        }
    }
    if (entry.versions.empty()) {
        entry.versions.emplace_back();
        entry.shown = 0;
        entry.projectless = mark == nullptr || mark->before == nullptr;
    }
    auto& leaving = entry.versions[(size_t)entry.shown];
    leaving.text = chat.messages[index].text;
    leaving.tail.assign(std::make_move_iterator(chat.messages.begin() + (std::ptrdiff_t)index + 1),
                        std::make_move_iterator(chat.messages.end()));
    chat.messages.erase(chat.messages.begin() + (std::ptrdiff_t)index + 1, chat.messages.end());
    leaving.endState = entry.projectless ? nullptr : now;
    leaving.history = chat.aiService.getHistory();
    leaving.hasHistory = true;

    entry.versions.emplace_back();
    entry.versions.back().text = text;
    entry.shown = (int)entry.versions.size() - 1;
    entry.shownAt = entry.projectless ? nullptr : (restoreBefore && before != nullptr ? before : now);
    auto& message = chat.messages[index];
    message.text = text;
    message.wordReplies = nullptr;
    message.selection = nullptr;
    chat.aiService.setHistory(mark != nullptr ? mark->history : historyUpTo(index));
    if (const auto held = marks_.find(id); held != marks_.end())
        held->second.serial = chat.aiService.undoEditSerial();
    editingId_ = 0;
    asking_ = false;
    draft_.clear();
    chat.cardReply_->drop();
    ensureUndoHook();
    const auto replyTo = message.replyToId;
    chat.updateChatDisplay();
    chat.sendRequest(text, false, replyTo);
}

// ---- Versions ----------------------------------------------------------------------------------------------------

void AIChatComponent::EditVersions::step(std::int64_t id, int delta) {
    const auto it = entries_.find(id);
    if (it == entries_.end() || !canAct())
        return;
    switchTo(id, it->second.shown + delta, true);
}

// Shows version `target` of message `id`: the chat after it is swapped, the model's history is set to match and, with
// `restoreProject`, the project goes to where that version ended (one undo step). A flip that follows an undo or redo
// passes false: the project is already there.
void AIChatComponent::EditVersions::switchTo(std::int64_t id, int target, bool restoreProject) {
    const auto it = entries_.find(id);
    const int found = indexOf(id);
    if (it == entries_.end() || found < 0)
        return;
    auto& entry = it->second;
    if (target < 0 || target >= (int)entry.versions.size() || target == entry.shown)
        return;
    const auto index = (size_t)found;
    const bool forward = target > entry.shown;
    editingId_ = 0;
    asking_ = false;
    draft_.clear();

    juce::Image was;
    juce::Rectangle<int> region;
    if (synth::ui::FadeVisibility::canAnimateIn(&chat))
        if (auto* bubble = chat.bubbleComponent(index); bubble != nullptr && !bubble->getBounds().isEmpty()) {
            region = {0, bubble->getY(), chat.messageList.getWidth(), chat.messageList.getHeight() - bubble->getY()};
            was = chat.messageList.createComponentSnapshot(region);
        }

    auto& leaving = entry.versions[(size_t)entry.shown];
    leaving.text = chat.messages[index].text;
    leaving.tail.assign(std::make_move_iterator(chat.messages.begin() + (std::ptrdiff_t)index + 1),
                        std::make_move_iterator(chat.messages.end()));
    chat.messages.erase(chat.messages.begin() + (std::ptrdiff_t)index + 1, chat.messages.end());
    if (!entry.projectless)
        leaving.endState = restoreProject ? shared(chat.aiService.capturePlanSnapshot()) : entry.shownAt;
    leaving.history = chat.aiService.getHistory();
    leaving.hasHistory = true;

    auto& arriving = entry.versions[(size_t)target];
    chat.messages[index].text = arriving.text;
    chat.messages.insert(chat.messages.end(), std::make_move_iterator(arriving.tail.begin()),
                         std::make_move_iterator(arriving.tail.end()));
    arriving.tail.clear();
    entry.shown = target;
    chat.aiService.setHistory(arriving.hasHistory ? arriving.history : historyUpTo(chat.messages.size()));
    if (restoreProject && !entry.projectless && arriving.endState != nullptr) {
        const auto result = chat.aiService.restorePlanSnapshot(*arriving.endState);
        if (!result.ok)
            chat.messages.push_back({"assistant",
                                     "Could not put the project back to this version: " +
                                         (result.message.isNotEmpty() ? result.message : juce::String("unknown error")),
                                     ""});
    }
    entry.shownAt = entry.projectless ? nullptr : arriving.endState;

    rebuild();
    if (was.isValid()) {
        auto* fade = new VersionSwapFade(was);
        chat.messageList.addChildComponent(fade);
        fade->setBounds(region);
        fade->start();
    }
    chat.refreshCardPhases();
    chat.saveCurrentConversationLocally();
    const char* wanted = forward ? "aiVersionNext" : "aiVersionPrev";
    auto* shownBubble = chat.bubbleComponent(index);
    auto* arrow = shownBubble != nullptr ? shownBubble->findChildWithID(wanted) : nullptr;
    focusIn(index, arrow != nullptr && arrow->isEnabled() ? wanted : forward ? "aiVersionPrev" : "aiVersionNext");
}

// After an undo or a redo: when the project is exactly where another version of an edited message ended (and not
// where the shown one began), that version is the one the project belongs to, so it is shown, with no new step.
void AIChatComponent::EditVersions::onUndoSettled() {
    const auto live = chat.aiService.capturePlanSnapshot();
    if (!live.has_value() || chat.isWaitingForResponse)
        return;
    for (auto& [id, entry] : entries_) {
        if (entry.projectless || indexOf(id) < 0 || same(entry.shownAt, *live))
            continue;
        for (int j = 0; j < (int)entry.versions.size(); ++j)
            if (j != entry.shown && same(entry.versions[(size_t)j].endState, *live)) {
                switchTo(id, j, false);
                return;
            }
    }
}

// ---- The local record --------------------------------------------------------------------------------------------

LocalConversationMessage AIChatComponent::EditVersions::toLocal(const std::vector<MessageData>& seq, size_t i,
                                                                const juce::String& when) const {
    const auto& m = seq[i];
    LocalConversationMessage out{m.role, reconstructMessageContent(m), when, {}, 0};
    const auto it = entries_.find(m.id);
    if (it == entries_.end() || it->second.versions.size() < 2)
        return out;
    const auto& entry = it->second;
    for (int j = 0; j < (int)entry.versions.size(); ++j) {
        const bool live = j == entry.shown;
        LocalVersion version;
        version.text = live ? m.text : entry.versions[(size_t)j].text;
        const std::vector<MessageData> tail =
            live ? std::vector<MessageData>(seq.begin() + (std::ptrdiff_t)i + 1, seq.end())
                 : entry.versions[(size_t)j].tail;
        for (size_t k = 0; k < tail.size(); ++k)
            if ((tail[k].role == "user" || tail[k].role == "assistant") && !tail[k].notice)
                version.messages.push_back(toLocal(tail, k, when));
        out.versions.push_back(std::move(version));
    }
    out.versionShown = entry.shown;
    return out;
}

AIChatComponent::MessageData AIChatComponent::EditVersions::replayed(const juce::String& role, juce::String content) {
    juce::String replyTitle;
    std::vector<wordreply::Item> wordReplies;
    std::shared_ptr<const selectionctx::Snapshot> selection;
    if (role == "user") { // the blocks nest card, quotes, selection: peeled in that order
        if (const auto parsed = cardreply::parse(content)) {
            replyTitle = parsed->title;
            content = parsed->userText;
        }
        if (const auto parsed = wordreply::parse(content)) {
            wordReplies = parsed->items;
            content = parsed->field;
        }
        if (const auto parsed = selectionctx::parse(content)) {
            selection = std::make_shared<const selectionctx::Snapshot>(parsed->snapshot);
            content = parsed->field;
        }
    }
    const int tookMs = takeDurationMarker(content);
    auto place = Placing::takeMarker(content);
    const auto savedSong = takeSongMarker(content);
    const bool applied = content.contains(kPlanAppliedMarker);
    juce::String cleanText;
    const juce::var plan = extractEditPlan(content.replace(kPlanAppliedMarker, ""),
                                           /*wholeResponseIsJson=*/role == "assistant", cleanText);
    const juce::String planJson = plan.isVoid() ? juce::String() : juce::JSON::toString(plan);
    MessageData data{role, cleanText.trim(), planJson};
    data.replyTitle = replyTitle;
    data.selection = selection;
    if (!wordReplies.empty())
        data.wordReplies = std::make_shared<const std::vector<wordreply::Item>>(std::move(wordReplies));
    data.planApplied = applied && !planJson.isEmpty();
    data.responseMs = role == "assistant" ? tookMs : -1;
    data.place = std::move(place);
    chat.attachPlanPreview(data, plan);
    if (role == "assistant")
        restoreBuiltSong(data, savedSong);
    if (data.song != nullptr)
        data.song->place = std::exchange(data.place, nullptr);
    return data;
}

void AIChatComponent::EditVersions::restoreEntry(const std::vector<MessageData>& seq, size_t i,
                                                 const LocalConversationMessage& saved) {
    if (saved.versions.size() < 2 || i >= seq.size())
        return;
    Entry entry;
    entry.projectless = true;
    entry.shown = juce::jlimit(0, (int)saved.versions.size() - 1, saved.versionShown);
    for (int j = 0; j < (int)saved.versions.size(); ++j) {
        Version version;
        version.text = j == entry.shown ? seq[i].text : saved.versions[(size_t)j].text;
        if (j != entry.shown) {
            const auto& list = saved.versions[(size_t)j].messages;
            for (const auto& sm : list)
                version.tail.push_back(replayed(sm.role, sm.content));
            for (size_t k = 0; k < list.size(); ++k)
                restoreEntry(version.tail, k, list[k]);
        }
        entry.versions.push_back(std::move(version));
    }
    entries_[seq[i].id] = std::move(entry);
}

void AIChatComponent::EditVersions::restoreAll(const std::vector<LocalConversationMessage>& saved) {
    for (size_t k = 0; k < saved.size() && k < chat.messages.size(); ++k)
        restoreEntry(chat.messages, k, saved[k]);
}

} // namespace synth
