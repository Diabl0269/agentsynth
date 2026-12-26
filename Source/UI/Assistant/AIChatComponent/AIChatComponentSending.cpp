#include "AI/PatchDiff.h"
#include "AI/QuickControls.h"
#include "AIChatComponent.h"
#include "AIChatComponentAgentAsk.h"
#include "AIChatComponentCardReply.h"
#include "AIChatComponentEditVersions.h"
#include "AIChatComponentEditWatch.h"
#include "AIChatComponentPlacement.h"
#include "AIChatComponentPlanRetry.h"
#include "AIChatComponentSelection.h"
#include "AIChatComponentSteer.h"
#include "AIChatComponentWordReply.h"
#include "AIChatNotice.h"
#include "ChatQuestion.h"
#include "SpinnerDot.h"

namespace synth {

// Concern: sending a request and reading its answer -- routes the message (an edit plan, or a
// free-text answer), turns the response into a bubble plus at most one edit-plan card, and
// previews that plan once.

namespace {

// readPlan's own patch keys plus "timelineOps": a JSON object with none of them is not a plan, and
// is shown as text rather than as a card that could only say "nothing to apply". "answer" alone is a reply in words.
bool isEditPlan(const juce::var& root) {
    auto* object = root.getDynamicObject();
    if (object == nullptr)
        return false;
    for (const char* key : {"nodes", "connections", "remove", "modulations", "removeModulations", "timelineOps",
                            "answer", QuickControlsRequest::kKey})
        if (object->hasProperty(key))
            return true;
    return false;
}

} // namespace

juce::var AIChatComponent::extractEditPlan(const juce::String& response, bool wholeResponseIsJson,
                                           juce::String& prose) {
    prose = response;
    const int start = response.indexOf("```json");
    const int end = start == -1 ? -1 : response.indexOf(start + 7, "```");
    if (end != -1) {
        const juce::var plan = juce::JSON::parse(response.substring(start + 7, end).trim());
        if (!isEditPlan(plan))
            return {};
        prose = response.substring(0, start) + response.substring(end + 3);
        return plan;
    }
    if (!wholeResponseIsJson)
        return {};
    const juce::var plan = juce::JSON::parse(response.trim());
    if (!isEditPlan(plan))
        return {};
    prose = {};
    return plan;
}

bool AIChatComponent::shouldUseStructuredOutput(const juce::String& text, const juce::StringArray& moduleTypeNames) {
    // Any real module/effect type name (Chorus, Distortion, Oscillator, ...) means the user is
    // almost certainly talking about the graph, even without an explicit edit verb ("what does
    // the Reverb's decay knob do?"). Deriving this from the module factory registry — rather than
    // a hand-picked handful — means a new module type is covered automatically; the old hardcoded
    // list (oscillator/filter/vca/adsr) silently missed everything else, which is what caused this
    // bug ("Add a chorus between the distortion to the delay" matched none of the four).
    for (const auto& moduleType : moduleTypeNames)
        if (text.containsIgnoreCase(moduleType))
            return true;

    // Generic edit-intent verbs/nouns that show up in a patch-authoring request regardless of
    // which module is named (or when no module is named at all, e.g. "add a filter" without
    // capitalizing on a specific type, or "increase the cutoff"). Bias toward inclusion: a false
    // positive here just spends ~1.5k tokens of unnecessary patch context; a false negative
    // reproduces the original bug (request goes out with no graph context and the model has to
    // guess or ask).
    // The second group covers what used to need the Arrange mode: tracks, notes, automation and
    // modulation now go out in the same request as a patch edit, so they must count as edits too.
    static const char* kEditIntentWords[] = {
        "patch",  "create",   "modify",   "sound", "preset", "add",      "remove",    "delete",  "connect", "change",
        "set",    "increase", "decrease", "swap",  "insert", "between",  "track",     "automat", "modulat", "arrang",
        "clip",   "melod",    "chord",    "drum",  "notes",  "bassline", "bass line", "lane",    "write",   "knob",
        "module", // "make me a wobble bass as one module": a custom module request names no module type
    };
    for (const auto* word : kEditIntentWords)
        if (text.containsIgnoreCase(word))
            return true;

    return false;
}

static const char* const kSendTooltip = "Send your message (Enter)";
static const char* const kSendLoadingTooltip = "Available once the project has finished loading";

void AIChatComponent::setProjectLoading(bool loading) {
    if (projectLoading_ == loading)
        return;
    projectLoading_ = loading;
    if (loading) {
        dropCardSnapshots();
        agentAsks_->cleared();
        steer_->leave(); // a song still building belongs to the project that is closing
    }
    // A request in flight keeps Send disabled either way; its reply re-enables it (unless a load is running again).
    sendButton.setEnabled(!loading && !isWaitingForResponse);
    sendButton.setTooltip(loading ? kSendLoadingTooltip : kSendTooltip);
}

void AIChatComponent::sendButtonClicked() {
    if (projectLoading_)
        return;                   // Enter in the input reaches here too: nothing goes out while a project loads
    if (steer_->takesMessage()) { // a song is building: the message is a change to it
        steer_->askFromField();
        return;
    }
    const auto field = inputField.getText().trim();
    if (field.isEmpty() && !wordReplies_->hasChips())
        return;

    inputField.clear();
    updateInputRowHeight(false); // back to one line, eased
    const auto replyTo = cardReply_->quoted();
    cardReply_->drop();     // the quote moves into the message it is sent with
    selection_->armChips(); // and so does the selection the chips show
    sendRequest(wordReplies_->armChips(field), true, replyTo);
}

// `replyTo` is the id of the card this request is asked on top of, or 0. Everything below that routes reads `text`
// alone: the context block for the card is added only where the text goes to the model (dispatchRequest,
// startSongPlan).
void AIChatComponent::sendRequest(const juce::String& text, bool addBubble, std::int64_t replyTo) {
    // `text` is the user's own words (the replies to quoted words, then the request field): what every routing decision
    // below reads. The quotes join it only in modelText.
    wordReplies_->beginRequest();
    planRetry_->beginRequest();
    editWatch_->beginRequest();
    selection_->beginRequest();
    lastRequestText_ = text;
    cardReply_->setAnchor(replyTo);
    // One input, one kind of answer. With a timeline wired in, a message that asks for a change
    // (the classifier below; always on a hosted provider, which has no free-text chat) asks for an
    // edit plan through sendProjectMessage: hosted project.generate, or the local model with the
    // combined schema. A local conversational question still gets a free-text answer. With no
    // timeline (tests, a host without one) the request is the patch request it has always been.
    // A question on a local model is neither: it gets the project to read and answers in words. The hosted service
    // answers a question through the same project request, so there only the song routes step aside for it.
    const bool question = chatquestion::isQuestion(text);
    const bool localQuestion = question && !aiService.isCurrentProviderHosted();
    // The whole project makes a message an edit unless it asks a question: pinned, it goes with every message.
    const bool editRequest =
        !localQuestion &&
        (shouldUseStructuredOutput(text, AIStateMapper::moduleFactoryTypeNames()) ||
         (!question && selection_->carriesProject())); // the whole project goes with the message: a local model too
    const bool projectPlan = aiService.hasTimelineContext() && (editRequest || aiService.isCurrentProviderHosted());

    // A song or a question asked while signed out is not sent: the chat asks to sign in and keeps the request.
    if (askToSignInFirst(text, question))
        return;

    // A message is going out to the assistant (usage statistics count requests, never their text).
    if (onMessageSent)
        onMessageSent();

    // Add user message to local state immediately
    removeNotices([](const ChatNotice& n) { return !n.busy && n.kind != ChatNotice::Kind::signedInLine; });
    if (addBubble) {
        messages.push_back({"user", wordReplies_->bubbleText(text), ""});
        cardReply_->stamp(messages.back());
        wordReplies_->stamp(messages.back());
        selection_->stamp(messages.back());
        agentAsks_->stamp(messages.back());
        editVersions_->noteSent(messages.back());
    }
    // Cancel takes Send's place and the thinking-status timer (which also enforces the request timeout) covers every
    // route below: a hosted plan takes 20 to 30 seconds, well inside the 4-minute default.
    beginWaiting();

    // Conversation-id persistence is Pro-only (server-enforced; see RemoteProvider's
    // x-conversation-id header). AIIntegrationService::sendMessage() auto-captures/re-pushes a
    // response id on its own for the common case (a free-plan response never carries one, so
    // there's nothing to gate there) — this only handles the Pro-to-Free downgrade mid-session,
    // where a stale id from an earlier Pro response would otherwise still be sitting in
    // AIIntegrationService and get resent to a now-free account. Clearing it here means
    // RemoteProvider naturally has nothing to send; it never has plan awareness of its own.
    if (accountServicePtr == nullptr || !isProPlan(accountServicePtr->getSnapshot()))
        aiService.setConversationId({});

    // A hosted song request (or a change to a plan still waiting to be built) goes through the free plan first; the
    // rest, and a service without the song routes, use the single project request.
    // A reply on a plan that is still waiting changes THAT plan, not the newest one.
    const int quotedPlan = cardReply_->anchoredWaitingPlan();
    // A question about it changes nothing: the card waits on, and the model is told what the plan holds.
    const int waitingPlan = quotedPlan >= 0 ? quotedPlan : pendingSongPlanIndex();
    const int pendingPlan = question ? -1 : waitingPlan;
    cardReply_->setQuestion(question, waitingPlan < 0 ? 0 : messages[(size_t)waitingPlan].id);
    const bool songRequest =
        aiService.hasTimelineContext() && aiService.canPlanSongs() && (pendingPlan >= 0 || wantsNewSong(text));
    beginTurn(text, songRequest   ? ChatTurn::Kind::song
                    : projectPlan ? ChatTurn::Kind::edit
                    : editRequest ? ChatTurn::Kind::patch
                                  : ChatTurn::Kind::chat);
    // A song asked of a service without the song routes (a local model) goes the edit way, but it stays a song in the
    // record, after one line saying why there are no steps.
    if (!songRequest && aiService.hasTimelineContext() && wantsNewSong(text)) {
        transcript.updateTurn(activeTurn_, [](ChatTurn& turn) { turn.kind = ChatTurn::Kind::song; });
        messages.push_back(
            {"assistant", "Song steps aren't available with this provider, so I'm building it in one go.", ""});
        updateChatDisplay();
    }
    if (songRequest) {
        startSongPlan(text, pendingPlan >= 0 ? (size_t)pendingPlan : (size_t)-1);
        return;
    }
    dispatchRequest(text, projectPlan, editRequest);
}

void AIChatComponent::dispatchRequest(const juce::String& text, bool projectPlan, bool editRequest) {
    const bool wantsPlan = projectPlan || editRequest;
    const auto serial = ++requestSerial_; // a cancelled request's late answer must not end the next one
    AIProvider::CompletionCallback completion = [this, wantsPlan, serial](const AIProvider::AIResponse& aiResponse) {
        juce::Component::SafePointer<AIChatComponent> safeThis(this);
        juce::MessageManager::callAsync([safeThis, aiResponse, wantsPlan, serial]() {
            if (auto* self = safeThis.getComponent(); self != nullptr && self->requestSerial_ == serial)
                self->handleResponse(aiResponse, wantsPlan);
        });
    };

    aiService.setLocalSongRequest(projectPlan && wantsNewSong(text));
    const auto modelText = planRetry_->modelText(wordReplies_->modelText(text), projectPlan);
    const bool marked = planRetry_->isRetry() || editWatch_->isMarked(); // it repeats an answer that could not be used
    editWatch_->dispatching(projectPlan, marked);
    const auto requestId = projectPlan ? aiService.sendProjectMessage(modelText, std::move(completion), marked)
                           : !wantsPlan && chatquestion::isQuestion(text)
                               ? aiService.sendQuestion(modelText, std::move(completion))
                               : aiService.sendMessage(modelText, std::move(completion), editRequest);

    // Only record the handle if we are still waiting. A provider that answers synchronously (test
    // doubles, or the "no provider selected" path) has already run the teardown above by now, and
    // storing the handle here would leave a stale id for the next cancel.
    if (isWaitingForResponse)
        activeRequestId = requestId;
}

void AIChatComponent::handleResponse(const AIProvider::AIResponse& aiResponse, bool wantsPlan) {
    if (!isWaitingForResponse)
        return; // Ignore late responses if a timeout already occurred

    // The request is finished, so there is nothing left to cancel. Clearing the handle before
    // teardown keeps cancelRequest() from asking the provider to cancel a completed id.
    activeRequestId = {};
    cancelRequest(); // stops timer, spinner, cancel btn, restores input

    const int elapsed = (int)(juce::Time::getMillisecondCounter() - requestStartMs);

    // The server counts every hosted request, so re-read the entitlement and the plan badge's
    // "used / limit" moves with each reply instead of staying at its sign-in value. (The Quota
    // branch below already did this on its own.)
    if (accountServicePtr != nullptr)
        accountServicePtr->refreshEntitlement();

    const size_t turn = activeTurn_;
    activeTurn_ = kNoTurn;

    // A retried request's notice leaves as its outcome arrives, whatever that is.
    auto retried = takeRetriedNotice();
    std::optional<juce::String> retryReason; // set when the answer's plan was refused and the request may go out again
    std::optional<size_t> answerIndex;       // the answer this added, for an agent's job
    // A "successful" reply with nothing in it would draw an empty bubble: it is no answer. So is a Cancelled that gets
    // this far: the user's own Cancel stops the waiting first, so the provider dropped this one itself (replaced mid
    // request).
    const bool dropped = aiResponse.error.kind == AIProvider::AIErrorKind::Cancelled;
    const bool blank = aiResponse.success && aiResponse.content.trim().isEmpty();
    AIProvider::AIError noAnswer;
    noAnswer.kind = AIProvider::AIErrorKind::Timeout;
    noAnswer.message = dropped ? "The request was dropped." : "The answer was empty.";
    const auto& error = blank || dropped ? noAnswer : aiResponse.error;
    if (aiResponse.success && !blank) {
        // Parsed once: the plan's root goes to the preview here and its JSON to the card's Apply.
        juce::String prose;
        juce::var plan = extractEditPlan(aiResponse.content, wantsPlan, prose);
        auto followUps = takeFollowUps(plan, aiService.projectSoundNames());
        messages.push_back({"assistant", prose.trim(), ""});
        messages.back().responseMs = elapsed;
        cardReply_->stamp(messages.back());
        messages.back().followUps = std::move(followUps);
        // Only present on a Pro-plan hosted response whose persistence succeeded (see
        // AIResponse::messageId's doc comment) — empty for every other case (local Ollama, free
        // plan, no provider), which is exactly what keeps the later rating-sync check a no-op.
        messages.back().serverMessageId = aiResponse.messageId;
        const bool structured = !plan.isVoid();
        editWatch_->keepPlace(messages.back());
        presentPlan(messages.back(), plan, /*live=*/true);
        messages.back().turnIndex = turn == kNoTurn ? -1 : (int)turn;
        const bool inWords = structured && plan.isVoid();
        editWatch_->landed(messages.back(), plan);
        recordAnswer(turn, inWords ? messages.back().text : aiResponse.content, plan, messages.back());
        transcript.updateTurn(turn, [elapsed](ChatTurn& t) { t.durationMs = elapsed; });
        if (inWords)
            transcript.updateTurn(
                turn, [](ChatTurn& t) { t.kind = t.kind == ChatTurn::Kind::song ? t.kind : ChatTurn::Kind::chat; });
        // Backstop: whichever route asked, an answer that builds a whole song is recorded as one.
        if (!plan.isVoid() && isSongShapedPlan(plan))
            transcript.updateTurn(turn, [](ChatTurn& t) { t.kind = ChatTurn::Kind::song; });
        retryReason = planRetry_->reasonToRetry(messages.back(), plan);
        answerIndex = editWatch_->settle(retryReason.has_value(), retried);

        // Local-first — every session writes here regardless of plan, right after the assistant
        // turn lands and `messages` reflects the full exchange. Not in the service's own callback:
        // that one can run on a provider worker thread and only has aiService.chatHistory
        // (unsplit text+plan), not this component's own text/planJson-split `messages`.
        saveCurrentConversationLocally();
    } else if (auto notice = noticeFor(error)) {
        recordFailure(turn, error.message);
        if (blank || dropped)
            notice->reason = dropped ? "The request was dropped" : "The answer came back empty";
        editWatch_->keepRequest(*notice);
        pushNotice(std::move(notice), elapsed);
    } else {
        // Some provider messages already start with "Error: " (RemoteProvider's HTTP failures);
        // prefixing those again read "Error: Error: ..." in the bubble.
        const auto& text = error.message;
        recordFailure(turn, text);
        messages.push_back({"assistant", text.startsWith("Error: ") ? text : "Error: " + text, ""});
        messages.back().responseMs = elapsed;
    }

    const int top = viewport.getViewPositionY();
    const size_t shown = answerIndex.value_or(messages.size() - 1);
    updateChatDisplay();
    editWatch_->follow(shown, top);
    if (aiResponse.success)
        crossFadeTo(shown, retried);
    inputField.grabKeyboardFocus();
    focusNewestRetry();
    agentAsks_->answered(answerIndex, error, retryReason.has_value());
    placing_->applyByItself(answerIndex, retryReason.has_value());
    if (retryReason) {
        planRetry_->retry(turn, *retryReason);
        editWatch_->follow(shown, top); // the wait's redraw went to the end
    }
}

// Called when a message carrying a plan is created (a live answer or a history replay), through
// AIIntegrationService::previewProjectEdit. Never from updateChatDisplay(), which reruns on every redraw and would
// build a scratch graph and doc per plan each time.
bool AIChatComponent::attachPlanPreview(MessageData& data, const juce::var& plan) {
    if (data.planJson.isEmpty())
        return false;

    const auto preview = placing_->preview(data, plan);
    data.planOk = preview.ok;
    if (data.planEdits ==
        nullptr) // another choice of place keeps what the request saw, and the card's own copy of this
        data.planEdits = std::make_shared<PlanEdits>();
    data.planEdits->merge = preview.merge;
    data.planEdits->placement = preview.placement;
    data.planEdits->rejection = {};
    if (!preview.ok) {
        // Shown in plain words; the engine's own message is kept for the retry and the export.
        data.planEdits->rejection = preview.message;
        data.planPreviewLines = {EditWatch::refusedLine(preview.message)};
        data.text = data.text.isEmpty() ? juce::String(EditWatch::kRefusedText) : EditWatch::plainBubble(data.text);
        return false;
    }
    EditWatch::fillCard(data, preview);
    if (data.text.isEmpty())
        data.text = preview.intro;
    return preview.changesNothing;
}

void AIChatComponent::EditWatch::fillCard(MessageData& data, const ProjectEditResult& preview) {
    data.planPreviewLines = preview.previewLines;
    data.planRows = preview.changeRows;
    data.planPatchLines = preview.patchLineCount;
    data.planNotes = preview.notes;
    data.planPlayed = preview.playedPlan;
    data.planSkippedCount = preview.skippedCount;

    // The details behind the card's toggle, from the same before/after snapshots the preview
    // sentence counts (PatchDiff.h): a merge as one line per change, a replace as what the new patch
    // holds, since a replace has no stable node identity to diff against.
    if (preview.patchBefore.isVoid())
        return;
    juce::StringArray lines;
    if (preview.merge) {
        for (const auto& group : groupChangesByKind(computeDiff(preview.patchBefore, preview.patchAfter)))
            lines.add(group.describe());
    } else {
        const auto summary = summarizePatch(preview.patchAfter);
        lines.add("New patch: " + juce::String((int)summary.nodeTypes.size()) +
                  (summary.nodeTypes.size() == 1 ? " module" : " modules"));
        for (const auto& type : summary.nodeTypes)
            lines.add(type);
        if (summary.connectionCount > 0)
            lines.add(juce::String(summary.connectionCount) +
                      (summary.connectionCount == 1 ? " connection" : " connections"));
    }
    data.planDetails = lines.joinIntoString("\n");
}

} // namespace synth
