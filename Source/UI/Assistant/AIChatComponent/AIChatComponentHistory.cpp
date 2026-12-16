#include "AIChatComponent.h"
#include "AIChatComponentCardReply.h"
#include "AIChatComponentSelection.h"
#include "AIChatComponentWordReply.h"
#include "AIChatTitleBar.h"
#include "Branding.h"
#include "UI/Assistant/AIChatComponent/ChatHistoryPicker.h"
#include "UI/Layout/PopupHost.h"
#include "WordReplyContext.h"

namespace synth {

// Concern: conversation history -- local/cloud persistence, the history popup, restore/clear,
// and the account plan/quota gating (upsell + downgrade strips) that drives it.

namespace {

// Date-only rendering ("18 Aug 2026") for the downgrade strip and history popup rows. Falls
// back to the raw ISO string on parse failure rather than showing nothing — an unreadable-but-
// present date is more useful than a blank one.
juce::String formatReadableDate(const juce::String& iso) {
    if (iso.isEmpty())
        return {};
    auto t = juce::Time::fromISO8601(iso);
    if (t == juce::Time())
        return iso;
    return t.toString(true, false);
}

} // namespace

// ============================================================================
// Local multi-conversation history + unified history UI + upsell/downgrade strips
// ============================================================================

void AIChatComponent::updateUpsellStrip() {
    static const juce::String kUpsellText =
        "Your history is saved on this computer only. Subscribers get automatic cloud backup across devices.";

    const bool showUpsell = accountServicePtr == nullptr || !isProPlan(accountServicePtr->getSnapshot());
    upsellFade_->setShown(showUpsell);
    titleBar->setHistoryNote(showUpsell ? kUpsellText : juce::String());
    resized();
}

void AIChatComponent::updateDowngradeStrip() {
    const bool signedIn =
        accountServicePtr != nullptr && accountServicePtr->getSnapshot().state == AccountState::SignedIn;
    const bool pro = accountServicePtr != nullptr && isProPlan(accountServicePtr->getSnapshot());
    const bool show = signedIn && !pro && lastDeletionScheduledAt.isNotEmpty();

    if (show) {
        downgradeStripLabel.setText(
            juce::String("Your subscription has lapsed, so your saved history will be deleted on ") +
                formatReadableDate(lastDeletionScheduledAt) + ".",
            juce::dontSendNotification);
    }
    downgradeFade_.setShown(show); // after the text is set: it fades in with its words
    resized();
}

void AIChatComponent::replayMessagesFrom(const std::vector<std::pair<juce::String, juce::String>>& roleContentPairs) {
    messages.clear();
    transcript.clear();
    cardReply_->clear();
    wordReplies_->clear();
    selection_->clear();
    for (const auto& pair : roleContentPairs) {
        const auto& role = pair.first;
        juce::String content = pair.second;
        if (role == "system")
            continue;
        // A reply the server (or the saved chat) kept with its context block shows as the quote line over the user's
        // own words; the anchor is not kept, so an answer to it shows no "On top of" link.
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
        const auto savedSong = takeSongMarker(content);

        // The same reading a live answer gets: a plan becomes the card (an old patch-only answer is a
        // plan with no timeline ops), anything else stays the bubble's text. The service's own
        // history keeps a structured answer as bare JSON, so an assistant turn may be all JSON.
        const bool applied = content.contains(kPlanAppliedMarker);
        juce::String cleanText;
        const juce::var plan = extractEditPlan(content.replace(kPlanAppliedMarker, ""),
                                               /*wholeResponseIsJson=*/role == "assistant", cleanText);
        const juce::String planJson = plan.isVoid() ? juce::String() : juce::JSON::toString(plan);
        // notice deliberately left empty: a replayed turn never
        // resurrects the Upgrade button, same as Cancel-button/spinner state being session-only.
        messages.push_back({role, cleanText.trim(), planJson});
        messages.back().replyTitle = replyTitle;
        messages.back().selection = selection;
        if (!wordReplies.empty())
            messages.back().wordReplies = std::make_shared<const std::vector<wordreply::Item>>(std::move(wordReplies));
        messages.back().planApplied = applied && !planJson.isEmpty();
        messages.back().responseMs = role == "assistant" ? tookMs : -1;
        attachPlanPreview(messages.back(), plan);
        if (role == "assistant")
            restoreBuiltSong(messages.back(), savedSong);
    }
    showOnlyNewestMessages();
}

juce::String AIChatComponent::reconstructMessageContent(const MessageData& data) {
    const juce::String took = data.role == "assistant" && data.responseMs >= 0
                                  ? kDurationMarkerStart + juce::String(data.responseMs) + " -->"
                                  : juce::String();
    // A reply is saved with the context block's header, so a reopened chat still shows what it was asked on top of.
    const juce::String body =
        data.role == "user"
            ? wordreply::build(
                  data.wordReplies ? *data.wordReplies : std::vector<wordreply::Item>(),
                  selectionctx::build(data.selection ? *data.selection : selectionctx::Snapshot(), data.text))
            : data.text;
    const juce::String text = data.role == "user" && data.replyTitle.isNotEmpty()
                                  ? cardreply::build(cardreply::Quote{data.replyTitle, {}, false}, body)
                                  : body;
    if (data.planJson.isEmpty())
        return text + took;
    return data.text + "\n```json\n" + data.planJson + "\n```" +
           (data.planApplied ? kPlanAppliedMarker : juce::String()) + songMarkerFor(data) + took;
}

int AIChatComponent::takeDurationMarker(juce::String& content) {
    const int start = content.lastIndexOf(kDurationMarkerStart);
    if (start < 0)
        return -1;
    const int end = content.indexOf(start, " -->");
    if (end < 0)
        return -1;
    const juce::String digits = content.substring(start + kDurationMarkerStart.length(), end);
    content = content.substring(0, start) + content.substring(end + 4);
    return digits.containsOnly("0123456789") && digits.isNotEmpty() ? digits.getIntValue() : -1;
}

juce::String AIChatComponent::deriveConversationTitle() const {
    // A name already chosen stands: the person's own, or the plan's title once a song exists. Only an unnamed chat
    // takes its title from the first request.
    if (currentTitle.isNotEmpty())
        return currentTitle;
    static constexpr int kMaxTitleLength = 60;
    for (const auto& m : messages) {
        if (m.role == "user" && m.text.isNotEmpty()) {
            auto title = m.text.trim();
            if (title.length() > kMaxTitleLength)
                title = title.substring(0, kMaxTitleLength).trim() + juce::String::fromUTF8("\xe2\x80\xa6");
            return title;
        }
    }
    return "New Conversation"; // empty title would render as a blank row in the history popup
}

juce::File AIChatComponent::resolveLocalHistoryDirectory() const {
    return localHistoryDirOverride != juce::File() ? localHistoryDirOverride
                                                   : LocalHistoryStore::getDefaultHistoryDirectory();
}

void AIChatComponent::saveCurrentConversationLocally() {
    // The identity is minted here, on the first successful exchange, not at construction, so a session that never
    // sends a message never creates an empty history file. restoreConversation() adopts the restored one, so later
    // local (and, for a Pro restore, cloud) saves keep appending to that conversation rather than starting a new one.
    if (currentLocalConversationId.isEmpty()) {
        currentLocalConversationId = LocalHistoryStore::newConversationId();
        currentLocalConversationCreatedAt = juce::Time::getCurrentTime().toISO8601(true);
    }

    LocalConversation conversation;
    conversation.id = currentLocalConversationId;
    conversation.createdAt = currentLocalConversationCreatedAt;
    conversation.updatedAt = juce::Time::getCurrentTime().toISO8601(true);
    conversation.title = deriveConversationTitle();
    conversation.titleSource = currentTitleSource;
    conversation.pinned = currentPinned;
    conversation.projectName = savedProjectName;
    conversation.projectPath = savedProjectPath;
    conversation.cloudId = aiService.getConversationId();

    for (const auto& m : messages) {
        if ((m.role != "user" && m.role != "assistant") || m.notice)
            continue;
        conversation.hasSong = conversation.hasSong || songMarkerFor(m).isNotEmpty();
        conversation.messages.push_back({m.role, reconstructMessageContent(m), conversation.updatedAt});
    }

    const int retentionDays =
        appProperties.getUserSettings()->getIntValue("historyRetentionDays", LocalHistoryStore::kDefaultRetentionDays);
    LocalHistoryStore::save(resolveLocalHistoryDirectory(), conversation, retentionDays);
}

ConversationHistorySource*
AIChatComponent::resolveLocalHistorySource(std::unique_ptr<ConversationHistorySource>& fallbackStorage) {
    if (testLocalHistorySource)
        return testLocalHistorySource.get();
    fallbackStorage = std::make_unique<LocalHistorySource>(resolveLocalHistoryDirectory());
    return fallbackStorage.get();
}

ConversationHistorySource*
AIChatComponent::resolveCloudHistorySource(std::unique_ptr<ConversationHistorySource>& fallbackStorage) {
    if (scriptedCloudHistory_)
        return scriptedCloudHistory_.get();
    if (testCloudHistorySource)
        return testCloudHistorySource.get();
    if (accountServicePtr == nullptr)
        return nullptr;
    if (accountServicePtr->accessTokenForRequest().isEmpty())
        return nullptr;
    // Read through the account at each call: a refresh between two calls never leaves a stale copy here.
    auto* account = accountServicePtr;
    fallbackStorage = std::make_unique<CloudHistorySource>(synth::branding::kApiBaseUrl,
                                                           [account] { return account->accessTokenForRequest(); });
    return fallbackStorage.get();
}

void AIChatComponent::historyButtonClicked() {
    // The button toggles: a press while the list is open closes it (it shrinks back into the button).
    if (historySlot_ == nullptr)
        historySlot_ = std::make_unique<synth::ui::PopoverSlot>();
    if (historySlot_->isOpen()) {
        historySlot_->close();
        return;
    }
    juce::Component::SafePointer<AIChatComponent> safeThis(this);

    // The local list, shown at once. Shared by every path below: not signed in; signed in with no usable token;
    // signed in on Free or lapsed; a Pro account with no cloud list cached yet.
    auto showLocalList = [safeThis]() {
        auto* self = safeThis.getComponent();
        if (self == nullptr)
            return;
        std::unique_ptr<ConversationHistorySource> fallback;
        auto* localSource = self->resolveLocalHistorySource(fallback);
        localSource->list([safeThis](ConversationHistorySource::ListResult result) {
            if (auto* self2 = safeThis.getComponent())
                self2->showHistoryPopup(result.conversations, /*isCloud=*/false);
        });
    };

    const AccountSnapshot snapshot =
        accountServicePtr != nullptr ? accountServicePtr->getSnapshot() : AccountSnapshot{};
    const bool signedIn = accountServicePtr != nullptr && snapshot.state == AccountState::SignedIn;
    const bool pro = isProPlan(snapshot);

    if (!signedIn) {
        showLocalList();
        return;
    }

    std::unique_ptr<ConversationHistorySource> cloudFallback;
    auto* cloudSource = resolveCloudHistorySource(cloudFallback);
    if (cloudSource == nullptr) {
        showLocalList();
        return;
    }

    // The list opens now, from what is already on this machine: a menu waiting on the network feels broken.
    if (pro && hasCachedCloudHistory)
        showHistoryPopup(cachedCloudHistory, /*isCloud=*/true);
    else
        showLocalList();

    // Signed in: ALWAYS fire the cloud call, regardless of plan, in the background — it's the only source of a
    // pending grace-period deletion date (see lastDeletionScheduledAt's doc comment), and when the plan IS Pro its
    // result doubles as the list itself and replaces the open list's rows. Only ever called from this explicit click.
    cloudSource->list([safeThis, pro](ConversationHistorySource::ListResult cloudResult) {
        juce::MessageManager::callAsync([safeThis, cloudResult, pro]() {
            auto* self = safeThis.getComponent();
            if (self == nullptr)
                return;

            self->lastDeletionScheduledAt = cloudResult.ok ? cloudResult.deletionScheduledAt : juce::String();
            self->updateDowngradeStrip();

            // A failed call keeps the rows already shown: an empty cloud answer must not blank a list that has chats.
            if (pro && cloudResult.ok) {
                self->cachedCloudHistory = cloudResult.conversations;
                self->hasCachedCloudHistory = true;
                self->refreshHistoryPopup(cloudResult.conversations, /*isCloud=*/true);
            }
        });
    });
}

namespace {

std::vector<chat_history::Entry> historyEntriesFor(const std::vector<LocalConversationSummary>& list) {
    std::vector<chat_history::Entry> entries;
    entries.reserve(list.size());
    for (const auto& summary : list)
        entries.push_back(
            {summary.id, summary.title, formatReadableDate(summary.updatedAt), summary.projectName, summary.pinned});
    return entries;
}

} // namespace

// The server keeps no song builds, so a Pro list takes those chats from this computer (docs/ai/history.md#pro-songs).
std::vector<LocalConversationSummary> AIChatComponent::mergedCloudList(std::vector<LocalConversationSummary> list) {
    const auto dir = resolveLocalHistoryDirectory();
    list = LocalHistoryStore::mergeSongChats(std::move(list), LocalHistoryStore::list(dir));
    LocalHistoryStore::applyOverlay(list, LocalHistoryStore::loadOverlay(dir));
    return list;
}

LocalConversationSummary AIChatComponent::listedRow(const juce::String& id) const {
    for (const auto& row : lastHistoryList)
        if (row.id == id)
            return row;
    return {};
}

void AIChatComponent::showHistoryPopup(std::vector<LocalConversationSummary> list, bool isCloud) {
    if (isCloud)
        list = mergedCloudList(std::move(list));
    lastHistoryPopupShown = true;
    lastHistoryPopupWasCloud = isCloud;
    lastHistoryList = list;

    const auto entries = historyEntriesFor(list);

    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    chat_history::Hooks hooks;
    // The backend is read when the row is chosen: the rows may have switched from local to cloud since the list opened.
    hooks.onOpen = [safeThis](const juce::String& id) {
        if (auto* self = safeThis.getComponent())
            self->restoreConversation(id, self->lastHistoryPopupWasCloud);
    };
    hooks.onClear = [safeThis] {
        if (auto* self = safeThis.getComponent())
            self->confirmAndClearHistory();
    };
    hooks.onRename = [safeThis](const juce::String& id, const juce::String& title) {
        if (auto* self = safeThis.getComponent())
            self->renameHistoryConversation(id, title);
    };
    hooks.onPin = [safeThis](const juce::String& id, bool pinned) {
        if (auto* self = safeThis.getComponent())
            self->pinHistoryConversation(id, pinned);
    };
    hooks.onDeleteOne = [safeThis](const juce::String& id) {
        if (auto* self = safeThis.getComponent())
            self->deleteHistoryConversation(id);
    };

    // Real UI is skipped under test (see didShowHistoryPopupForTesting()'s doc comment): a window needs a display,
    // and a headless CI runner with no X server crashes JUCE's XWindowSystem. The list itself is built and kept, so a
    // test reads its rows and drives the same click and key path a real one takes.
    if (testLocalHistorySource != nullptr || testCloudHistorySource != nullptr) {
        testHistoryList = chat_history::makePicker(entries, hooks);
        openHistoryPicker = testHistoryList.get();
        return;
    }

    // The list opens under the History button (the call-out points at it, so it never covers it) and grows out of it;
    // the button stays lit for as long as the list is on screen, whichever way it closes.
    hooks.onClosed = [safeThis] {
        if (auto* self = safeThis.getComponent())
            self->titleBar->setHistoryLit(false);
    };
    synth::ui::PopoverOptions options;
    options.trigger = &titleBar->historyButton();
    titleBar->setHistoryLit(true);
    const auto opened = historySlot_->open(
        [&] {
            auto picker = chat_history::makePicker(entries, hooks);
            openHistoryPicker = picker.get();
            return picker;
        },
        titleBar->historyButton().getScreenBounds(), this, options);
    if (opened == synth::ui::PopoverSlot::Result::Ignored)
        titleBar->setHistoryLit(historySlot_->isOpen());
}

void AIChatComponent::refreshHistoryPopup(std::vector<LocalConversationSummary> list, bool isCloud) {
    if (openHistoryPicker == nullptr)
        return; // closed while the answer was on its way: the cache is already updated for the next click
    if (isCloud)
        list = mergedCloudList(std::move(list));
    lastHistoryPopupWasCloud = isCloud;
    lastHistoryList = list;
    chat_history::setEntries(*openHistoryPicker, historyEntriesFor(list));
}

void AIChatComponent::restoreConversation(const juce::String& id, bool isCloud) {
    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    const auto row = isCloud ? listedRow(id) : LocalConversationSummary{};
    const bool fromServer = isCloud && row.localId.isEmpty();
    const bool serverThread = isCloud && !row.localOnly;
    const auto localId = row.localId.isNotEmpty() ? row.localId : id;

    auto onLoaded = [safeThis, id, localId, serverThread](bool ok, LocalConversation conversation) {
        juce::MessageManager::callAsync([safeThis, ok, conversation, id, localId, serverThread]() {
            auto* self = safeThis.getComponent();
            if (self == nullptr || !ok)
                return;

            std::vector<std::pair<juce::String, juce::String>> pairs;
            for (const auto& m : conversation.messages)
                pairs.push_back({m.role, m.content});
            self->resetFollowUps(localId);
            self->replayMessagesFrom(pairs);
            // The model never sees the saved time or the saved song card.
            for (auto& pair : pairs) {
                takeDurationMarker(pair.second);
                takeSongMarker(pair.second);
            }

            // The model gets the restored turns back, verbatim: a stored assistant answer keeps
            // its fenced json block unsplit, exactly as the service's own history holds it.
            std::vector<AIProvider::Message> turns;
            for (const auto& pair : pairs)
                turns.push_back({pair.first, pair.second});
            self->aiService.setHistory(turns);

            // Adopt the restored id so subsequent local (and, for a Pro restore, cloud) saves
            // continue THIS conversation instead of starting a new one.
            self->currentLocalConversationId = localId;
            self->currentLocalConversationCreatedAt = conversation.createdAt.isNotEmpty()
                                                          ? conversation.createdAt
                                                          : juce::Time::getCurrentTime().toISO8601(true);
            self->adoptConversationMetadata(conversation);
            if (serverThread) // a cloud chat's own name and pin live in the local overlay
                self->adoptCloudOverlay(id);
            // Always set: the previous chat's thread must not take this one's next turns.
            self->aiService.setConversationId(serverThread ? id : conversation.cloudId);

            self->updateChatDisplay();
        });
    };

    std::unique_ptr<ConversationHistorySource> fallback;
    auto* source = fromServer ? resolveCloudHistorySource(fallback) : resolveLocalHistorySource(fallback);
    if (source == nullptr)
        return;
    source->get(fromServer ? id : localId, onLoaded);
}

void AIChatComponent::confirmAndClearHistory() {
    auto options = juce::MessageBoxOptions()
                       .withIconType(juce::MessageBoxIconType::WarningIcon)
                       .withTitle("Clear History")
                       .withMessage("Delete your saved conversation history? This cannot be undone.")
                       .withButton("Delete")
                       .withButton("Cancel");
    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    juce::AlertWindow::showAsync(options, [safeThis](int result) {
        if (result == 1) {
            if (auto* self = safeThis.getComponent())
                self->performClearHistory();
        }
    });
}

void AIChatComponent::performClearHistory() {
    const bool pro = accountServicePtr != nullptr && isProPlan(accountServicePtr->getSnapshot());

    std::unique_ptr<ConversationHistorySource> fallback;
    auto* source = pro ? resolveCloudHistorySource(fallback) : resolveLocalHistorySource(fallback);
    if (source == nullptr)
        return;
    hasCachedCloudHistory = false;
    cachedCloudHistory.clear();
    if (pro) {
        LocalHistoryStore::clearOverlay(resolveLocalHistoryDirectory());
        // This computer's song chats too, or they would stay in the list.
        const auto dir = resolveLocalHistoryDirectory();
        for (const auto& record : LocalHistoryStore::list(dir))
            if (record.hasSong)
                LocalHistoryStore::deleteOne(dir, record.id);
    }
    source->deleteAll([](bool, int) {});
}

} // namespace synth
