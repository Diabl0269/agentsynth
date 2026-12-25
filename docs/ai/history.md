# Conversation History

Local-first, cloud-as-sync: **every** session writes its conversation to a local file regardless of
plan, and a Pro session *additionally* syncs to the cloud. This gives Pro users offline resilience
for free and keeps `AIChatComponent` on one code path instead of branching storage logic throughout
it.

## Server-side conversation history

Server-side conversation history is Pro-plan only, and **that is resolved server-side from the
account's entitlement, never trusted from a client header.** `RemoteProvider`'s `patch.generate`
calls carry an `x-conversation-id` request header when the client has one from a prior response in
the same session, and the server responds with one — new or the same — only when it actually
persisted the exchange. A free-plan response carries **no** header at all, not an empty one.

The re-push shape mirrors
[the auth token re-push contract](chat-component.md#auth-token-re-push-contract) almost exactly:
`AIIntegrationService::setConversationId(id)` stores the value in `currentConversationId` regardless
of whether a provider is installed, and `setProvider(...)` re-pushes it to whatever provider it
installs next. `AIProvider::setConversationId()` defaults to a no-op, so `OllamaProvider` and any
local or test provider are unaffected automatically.

The one-way difference from the auth token: nothing external calls `setConversationId()` with a
*real* id under normal operation. `AIIntegrationService::sendMessage()`'s success callback — the
same branch that appends the assistant turn to `chatHistory` — captures a non-empty
`AIResponse::conversationId` and calls `setConversationId()` itself, so the **next** call in the
session continues the same server-side thread automatically. `RemoteProvider::processRequest()`
reads the response's `x-conversation-id` header (the same `result.headers` lookup used for
`Retry-After`) onto the `AIResponse` it delivers, and sends the stored id as a request header only
when non-empty. It has no notion of plans and never decides on its own whether to send one.

`AIChatComponent` is the one plan-aware call site (`Source/AI/AccountService.h`'s free function
`isProPlan(const AccountSnapshot&)`, also used by the usage widget's plan reading): right before every
`aiService.sendMessage(...)` call in `sendButtonClicked()` it clears the conversation id
(`aiService.setConversationId({})`) whenever the attached `AccountService` is absent or its snapshot
is not Pro. **Why, given the server already enforces it:** this is defence in depth covering a
Pro-to-Free downgrade mid-session, where an id captured earlier would otherwise still be sitting in
`AIIntegrationService` and get resent for a now-free account for no reason. A brand-new free-plan
session never has an id to clear, since the server never sent one.

Locked by `RemoteProviderTest.ConversationIdHeaderSentWhenSet` and
`ConversationIdHeaderOnlySentWhenSet` in
`Tests/AI/RemoteProvider/RemoteProviderRequestShapeTests.cpp`;
`ConversationIdHeaderCapturedFromResponseIntoAIResponse` and
`MissingConversationIdHeaderLeavesAIResponseFieldEmpty` in
`Tests/AI/RemoteProvider/RemoteProviderResponseHandlingTests.cpp`; and
`AIIntegrationServiceTest.ConversationIdCapturedFromResponseAndRePushedToProvider`,
`EmptyConversationIdOnResponseDoesNotCallSetConversationId` and
`SetConversationIdBeforeProviderInstalledIsRePushedBySetProvider` in
`Tests/AI/AIIntegrationService/AIIntegrationServiceProviderConfigTests.cpp`.

`Source/AI/AuthClient.h/.cpp` exposes the cloud-only conversation methods alongside
`fetchEntitlement()`: `listConversations()`, `getConversation(id)`, `deleteConversation(id)` and
`deleteAllConversations()`.

**`listConversations()` is not a side-effect-free read.** The server's `GET /v1/conversations`
lazily sets or clears a grace-period deletion date on every call
(`ListConversationsResult::deletionScheduledAt`, empty when null), so it must never be polled or
called speculatively — only in response to an explicit user action.

**Paging.** The server returns the chat list 50 at a time (`data.nextCursor`) and a chat's messages 200 at a
time (`conversation.nextMessagesCursor`, oldest first); `null` marks the last page. `AuthClient::listConversations()`
and `getConversation()` follow the cursor until it is null (at most 100 pages, and a repeated cursor stops the loop),
so callers still get the whole list or chat. A failure on a later page fails the call as a whole rather than showing
a silently shortened history. A server that sends no cursor field (before the paging release) reads as one page, and
the first request carries no query at all.

## Local history

`Source/AI/LocalHistoryStore.h/.cpp` writes one JSON file per conversation, following
`SnippetManager`'s exact convention: static methods over an explicit directory, a
`getDefaultHistoryDirectory()` for production callers, and pure filesystem-free JSON transforms.

- Location: `<userApplicationDataDirectory>/<kSettingsFolderName>/History/<id>.json`.
- Shape: `{id, title, createdAt, updatedAt, titleSource, pinned, projectName, projectPath, messages: [{role,
  content, createdAt}]}` (the four fields between the dates and `messages` are written ahead of the messages so the
  list's header read finds them; a file saved before they existed reads as auto, unpinned, no project) — the same
  field names as `AuthClient::ConversationDetailResult`/`ConversationMessage`, so a UI reading either
  backend never has to translate field names. `content` carries any fenced ` ```json ` block
  **unsplit**, exactly like a stored `AIProvider::Message`.
  `AIChatComponent::replayMessagesFrom()` holds the extract-and-clean logic, shared by the
  constructor path and by restoring a history-panel entry, so the two can never drift.
- **No file locking**, the same as `SnippetManager`, `ThemeManager` and `DeviceIdStore`. The
  multi-instance concurrent-write hazard is avoided by construction: each app or plugin-instance
  *session* mints its own conversation id lazily, on its first successful exchange
  (`AIChatComponent::saveCurrentConversationLocally()`), so no two writers ever target the same
  file. A history-panel list scanning all files can very rarely race a torn write from another live
  instance — accepted, the same as for the classes above.

### Retention

Retention is **user-configurable and local only**: a day count (30, 90, 180 or 365) or "keep
forever" (`LocalHistoryStore::kRetainForever`), read from `juce::ApplicationProperties`'s
`"historyRetentionDays"` key and exposed in Settings → AI. `save()` prunes by `updatedAt` on every
write, and an out-of-range persisted value — a hand-edited `0` — falls back to
`kDefaultRetentionDays` (180) rather than pruning everything. Independent of that setting, a hard
cap of `kHardCapFiles` (2000 files) always applies as an engineering backstop.

**Cloud retention is not user-configurable and is not per-tier**: it is the server's single global
default. Only the local copy has a user-facing retention control.

## The history panel

`Source/AI/ConversationHistorySource.h` is the backend-agnostic interface behind the panel:
`list()`, `get(id)` and `deleteAll()`, all callback-based, never blocking the message thread.

- `LocalHistorySource` wraps `LocalHistoryStore` and answers synchronously, because file I/O is fast
  enough not to need offloading.
- `CloudHistorySource` wraps the `AuthClient` conversation methods. Each call launches a
  **detached** worker thread that copies everything it needs — a copy of the small, stateless
  `AuthClient`, the access token, and a heap-allocated cancellation flag — before returning, so the
  `ConversationHistorySource` object itself never needs to outlive the call. This mirrors
  `AIProvider::sendPrompt()`'s contract that a completion callback may arrive on a background
  thread, leaving the caller responsible for hopping back to the message thread with
  `Component::SafePointer` plus `MessageManager::callAsync`, exactly as
  `AIChatComponent::sendButtonClicked()` already does.

**Backend selection** (`AIChatComponent::historyButtonClicked()`) is plan-driven, but the cloud call
itself is **signed-in**-driven, not plan-driven. That asymmetry is deliberate: `listConversations()`
is the *only* source of a pending grace-period deletion date, and that date only ever matters for a
signed-in account that has lapsed off Pro. So whenever signed in, a cloud `listConversations()` call
always fires, learning `deletionScheduledAt` either way. Not signed in, or no `AccountService`
attached, skips the cloud call entirely. This call happens **only** on an explicit History-button
click, never speculatively and never on a timer, because of the writes-on-read caveat above.

**The list never waits for that call.** The popup opens in the click itself: from `LocalHistoryStore`
when the plan is free or lapsed or nobody is signed in, and for a Pro account from the last cloud list
it got (`cachedCloudHistory`, dropped on sign-out and on Clear my history), else from the local list.
The cloud call runs in the background; when it answers, the deletion date is stored and the downgrade
strip updated, and for a Pro account its list replaces the rows of the still-open popup
(`refreshHistoryPopup()`, `chat_history::setEntries()`: the new rows fade in, the search text stays).
A failed answer changes no rows. The row's backend is read when it is chosen
(`lastHistoryPopupWasCloud`), so a refreshed list opens each chat from the cloud. Guard:
`AIChatComponentLargeHistoryTests` (a cloud source that never answers still gives the list; the
click at N and 4N saved chats) and `Tools/ui-verify/scenarios/ai-chat-history-opens-at-once.yaml`.

### Restoring

`AIChatComponent::restoreConversation()` replays an entry's messages via `replayMessagesFrom()` and
re-seeds `aiService`'s own `chatHistory` with the same role/content pairs
(`AIIntegrationService::setHistory()`), so a follow-up such as "make that softer" is answered in
context. Stored content goes back verbatim (an assistant answer keeps its fenced json block
unsplit). `setHistory()` keeps the system prompt, ignores stored system turns and trims to the same
`kMaxHistoryTurns` cap as live turns, so only the most recent pairs of a long conversation reach the
model.

The restored id is adopted as this session's `currentLocalConversationId`, so subsequent local
saves — and, for a Pro cloud restore, `aiService.setConversationId(id)`-continued cloud saves — keep
appending to that same conversation rather than starting a new one.

A built song comes back as its song card, with Apply again
([song steps](song-steps.md#apply-again)).

### A chat inside a project

A project bundle can carry one conversation, `review-chat.json`, so that a person asked to judge an AI answer opens the
project and finds the chat there. Only test mode writes it ([test-mode.md](../development/test-mode.md#a-project-with-its-chat));
`synth::reviewchat` (`Source/AI/ReviewChatFile.h`) holds the format: `LocalHistoryStore::conversationToVar()` plus one
`review` key for what History does not keep.

**Who reads it.** Only a build configured with `AGENTSYNTH_AUTOMATION=ON`, whether or not it was started with
`--automation`: `Source/Main.cpp` calls `reviewchat::allowForProcess(true)` inside that `#if`, and it is off everywhere
else. A released app ignores the file, so a shared project cannot put words in the assistant's mouth.
`scripts/tests/automation-default-off.test.sh` guards the call.

**What opening does.** `MainComponentReviewChat::showFrom()` runs last in a bundle load (and an autosave recovery):
the AI panel is open at once, with no slide, the conversation replays through the same path as a History entry, and the
message field has the keys. The "panel open" preference is not changed. A chat in progress is replaced as by opening a
History entry, and a request in flight is cancelled.

**Identity.** The conversation has none until its next exchange, which saves it to History under a new id. Opening
therefore writes nothing, however often it happens, and no entry in History is changed.

**What comes back**, beyond a History entry: the follow-up suggestions of the last reply; each edit card's rows, notes
and preview as they stood (a replay would preview the plan against the project that already holds it); and Undo on edit
and song cards. An Undo state is a pair of project snapshots. They pass the gates a project file passes, and settle
onto the opened project: whatever loading changed is carried into them. A state that fails is left out, and Apply
again still works.

**What does not:** the project copies behind an edited message's versions, notices, ratings, a song plan that was never
built, and the selection chips and quotes waiting above the field.

**A file that is not right** (over 64 MB, nested deeper than 200 levels, not a conversation, an unknown role, no text)
counts as no file: the project opens as it would without it.

**Saving.** Save leaves the file as it is, also after the chat went on; Save As and Save as Template leave it behind.
Collect and Archive zips the whole folder, so the file goes along.

### Names, pins and projects

A chat is named by what it made, and the person can rename, pin and delete it from its row. Local only: no AI call
makes a name, and nothing here changes the server.

- **The auto name** (`titleSource` `"auto"`): the first request's words (`deriveConversationTitle()`), replaced by the
  song plan's title as soon as a plan exists (`noteSongPlanTitle()`). When a song is built, the chat also records the
  project it went into: the host's open project name (`AIChatComponent::currentProjectName`, the plan title when the
  project has none) and, when that project is saved on disk, its file (`currentProjectFile`) as `projectName` and
  `projectPath` (`noteSongBuilt()`; the chat export's per-turn `bundle` is the same path).
- **A name the person typed** (`titleSource` `"user"`) and a **pin** are never overwritten. The open chat keeps its
  saved title, source, pin and project in members (`currentTitle`, `currentTitleSource`, `currentPinned`,
  `savedProjectName`, `savedProjectPath`) and every save writes them back; a restore adopts them from the record
  (`adoptConversationMetadata()`), and a rename or pin of the open chat from History updates them too. So a restore and
  a resave, or a later plan title, never replaces a chosen name. Guard: `LocalHistoryStoreNaming` and the
  `AIChatComponentHistoryNamesTests` restore-and-resave test. A pinned chat is also kept past the retention age.
- **The row**: `ChatHistoryPicker` lists pinned rows first (each group newest first) with a muted "Pinned" tag, and a
  second line of the project name, then the date (a chat that built nothing shows the date alone). Right-click or
  Shift+F10 (the app's open-context-menu key) on the highlighted row opens the row menu: **Rename** (a text field over
  the row, Return saves, Escape keeps the old name; F2 on the highlighted row does the same), **Pin to top** or
  **Unpin**, **Delete this chat**. The hooks `onRename`, `onPin` and `onDeleteOne` reach `LocalHistoryStore::rename`,
  `setPinned` and `deleteOne` (`AIChatComponentHistoryEdit.cpp`). Deleting the open chat lets the chat go on as a new
  saved chat. A click or Return on a row still opens that chat and does no disk work beyond what it did.
- **A Pro cloud row** is changed on this computer only: its rename, pin and delete-one are kept in a small overlay file
  next to the history (`cloud-overlay.overlay`, by conversation id, never read as a conversation) and laid over the
  server's list each time it is shown (`LocalHistoryStore::applyOverlay`); the server is never told, so another device
  still sees the server's name and the deleted row. Clear my history drops the overlay.

### Pro songs

The server saves only `project.generate`/`patch.generate` turns; song builds are kept only in the local record. Each
record therefore saves `cloudId` (the server thread its turns went to) and `hasSong`, and a Pro list is the server's
rows merged with them (`LocalHistoryStore::mergeSongChats`):

- A thread with a local song record is one row, and opens from this computer, unless the server's copy is more than two
  minutes newer (carried on elsewhere), in which case the server's copy opens.
- A song chat the server has no thread for is added as a local-only row; its rename, pin and delete change the local
  file. A thread the server no longer lists is not added back.
- Opening a row always sets the server thread to that chat's own (none for a local-only one).
- Clear my history on Pro also deletes this computer's song chats; its other local files stay.

Another computer still sees only the server's turns. Guard: `AIChatComponentTest.ProHistory*`,
`LocalHistoryStoreSongMerge.*` and `Tools/ui-verify/scenarios/song-apply-again-pro.yaml`.

### Chrome

`Source/UI/Assistant/AIChatComponent/AIChatComponent.h` and `AIChatComponentHistory.cpp`:

- A **History** button in the top toolbar, next to New Chat, opens one compact list popover
  (`ChatHistoryPicker.h/.cpp`, launched through `launchPopover` with the button as its trigger, so it
  rises out of the button, Esc and a second press close it). The list is the shared `ModMatrixPicker`:
  a search field, one row per conversation (title, with the readable date as its second line), capped
  at about 360 px and scrolling, and a "Clear my history" strip under it that asks to confirm. **Only
  the rows in view exist as components**, so a history of a thousand chats opens as fast as one of
  three. Up/Down move, Return or a click opens that one chat and closes the list, and an empty history
  shows a "No saved conversations" line. A test reads the list through the helpers in
  `ChatHistoryPicker.h` (`AIChatComponent::historyListForTesting()`).
- **Listing is cheap.** `LocalHistoryStore::list()` reads only the first 8 KB of each file, where the
  header fields sit ahead of the messages (`summaryFromHead()`), and parses the whole file only when
  that cannot answer (a very long title, an unusual key order). A file cut off after its header lists
  a row that `get()` then reports as unreadable.
- **A restored chat builds only its newest bubbles.** `replayMessagesFrom()` keeps every turn in
  `messages`, in the export and in the model's history, but `updateChatDisplay()` builds bubbles from
  `firstBuiltMessage_` on: the newest `kTailBubbles` (40) after a restore. Scrolling the message list
  to the top builds the next `kOlderChunk` (40) older bubbles above and keeps the view on the message
  it was on (`loadOlderMessages()`). Code that needs a bubble goes through `bubbleForMessage(i)`,
  never `messageList.getChildComponent(i)`, because child 0 is no longer message 0.
- **Upsell strip** (`upsellButton`): a single "Upgrade to Pro" button, using the same `urlOpener` and
  `kUpgradeUrl` mechanism as the quota-error bubble's button but as a persistent strip rather than a
  per-message one. Shown whenever `!isProPlan(snapshot)`, **including with no `AccountService`
  attached at all**. **Why that diverges** from `accountRow`/`hostedModeNotice`'s
  invisible-until-a-service-says-otherwise convention: those default to invisible because they have
  nothing true to say yet, whereas "not Pro" is already true before any `AccountService` exists —
  every caller starts on the free tier, signed out. The explanatory copy ("Your history is saved
  on this computer only. Subscribers get automatic cloud backup across devices.") lives on `historyButton`'s
  tooltip rather than its own label, so it does not compete for space in the bottom-chrome stack.
  See `updateUpsellStrip()`.
- **Downgrade notice** (`downgradeStripLabel`): "Your subscription has lapsed, so your saved history
  will be deleted on {date}." Shown only once signed in, `!isProPlan(snapshot)`, and a
  `deletionScheduledAt` is known from the last History click. Never polled.
- Both strips follow `hostedModeNotice`'s exact construction and visibility pattern:
  `addChildComponent` plus `set*Visible()` plus `resized()` reserving height only when visible.

Tests: `Tests/UI/Assistant/AIChatComponent/AIChatComponentHistoryNamesTests.cpp` (auto name from the plan, the project
record, a user name and pin surviving restore and resave, the row menu's rename, pin and delete through the real list,
pinned order, the second line, Shift+F10 and F2) and `Tools/ui-verify/scenarios/ai-chat-history-names-pin-rename.yaml`.
`Tests/AI/LocalHistoryStoreTests.cpp` (save/list/get/delete round trips; pure JSON transforms;
age-based pruning at each offered retention value plus "forever"; the hard cap; out-of-range
retention falling back to the default; an unparseable `updatedAt` being kept rather than treated as
infinitely old). `Tests/UI/Assistant/AIChatComponent/AIChatComponentLargeHistoryTests.cpp` (a thousand chats build only the rows in view, Return and a click open one chat, a 500-message restore builds only the newest bubbles and scrolling up builds older ones). `Tests/UI/Assistant/AIChatComponent/AIChatComponentTests.cpp` (upsell and downgrade strip visibility across
signed-out, free, pro and lapsed-with-date snapshots; history panel backend selection per plan via
`setHistorySourcesForTesting()`; "Clear my history" wired to the plan-appropriate backend; restoring
a conversation replaying its messages; every successful exchange saved locally regardless of plan).
`Tests/UI/Settings/SettingsWindowTests.cpp` (the retention control's default, persisted-value load,
round trip and out-of-range fallback). `Tests/App/BrandingTests.cpp` (`resolveApiBaseUrl()`'s
Debug-only `AGENTSYNTH_LOCAL_API_URL` override, which points a local build's auth, entitlement and
cloud-history traffic at a locally run backend instance — see
[testing cloud-gated features locally](../development/local-cloud-dev.md)).
