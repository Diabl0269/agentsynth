#include "AIChatComponentAgentAsk.h"
#include "AI/AccountUsage.h"
#include "AI/PlanRejectionReasons.h"
#include "AIChatComponentEditWatch.h"
#include "AIChatComponentSteer.h"

namespace synth {

// Concern: requests from an outside agent (the local agent server's ask_agent_synth). The request goes out through
// sendRequest, so it routes, carries context and is counted exactly as a typed message; nothing about the request body
// changes. What differs is only what happens after: the job presses Apply or Build itself, and records how it ended
// for the agent to read. Every refusal comes before anything is sent, so a refused ask never spends a use.

namespace {

using State = mcp::AgentAskResult::State;

constexpr int kKeptJobs = 20;
constexpr int kMaxAnswerChars = 1500;

juce::String plainError(const AIProvider::AIError& error) {
    if (error.kind == AIProvider::AIErrorKind::Quota || error.kind == AIProvider::AIErrorKind::TrialExhausted)
        return "No AI uses left this month. Nothing was changed.";
    auto text = error.message.trim();
    if (text.startsWith("Error: "))
        text = text.substring(7).trim();
    return text.isNotEmpty() ? text : juce::String("The request failed.");
}

juce::String agentUsesText(int uses) { return uses == 1 ? juce::String("1 AI use") : juce::String(uses) + " uses"; }

} // namespace

mcp::AgentAskTarget& AIChatComponent::agentAskTarget() { return *agentAsks_; }

// Not every replacement goes through the project load (setProjectLoading): New and a preset replace the document at
// once, so MainComponent's unsaved-changes gate tells the chat here too.
void AIChatComponent::documentReplacing() {
    agentAsks_->cleared();
    steer_->leave();
}

// The reasons a request is not sent. Busy covers a song plan waiting for Build too: the chat reads any new message as a
// change to that plan, which would re-plan (and then build) a song the agent never asked for.
juce::String AIChatComponent::AgentAsks::refusalFor(const juce::String& request) const {
    if (request.isEmpty())
        return "The request is empty. Nothing was sent.";
    if (chat.projectLoading_)
        return "A project is opening in Agent Synth. Ask again once it has loaded; nothing was sent.";
    bool songBusy = false;
    for (const auto& message : chat.messages)
        songBusy = songBusy || (message.song && (message.song->phase == SongSession::Phase::replanning ||
                                                 message.song->phase == SongSession::Phase::building));
    if (chat.isWaitingForResponse || chat.songBuildIndex >= 0 || songBusy || activeJob_ != 0)
        return "The AI chat is busy with another request. Ask again when it has finished; nothing was sent.";
    if (chat.pendingSongPlanIndex() >= 0)
        return "A song plan in the AI chat is waiting for Build, so a new message would change that plan. Build or "
               "dismiss it first; nothing was sent.";
    if (chat.needsSignIn())
        return "Sign in to Agent Synth first: open the AI panel and press Sign in.";
    if (chat.accountServicePtr != nullptr && chat.aiService.isCurrentProviderHosted()) {
        const auto usage = usageSummaryOf(chat.accountServicePtr->getSnapshot());
        if (usage.atLimit())
            return "No AI uses left this month (" + juce::String(usage.used) + " of " + juce::String(usage.limit) +
                   " used). Nothing was sent.";
    }
    return {};
}

int AIChatComponent::AgentAsks::startAgentAsk(const juce::String& request, juce::String& refusal) {
    const auto text = request.trim();
    refusal = refusalFor(text);
    if (refusal.isNotEmpty())
        return 0;
    const int id = nextJob_++;
    jobs_[id].result = {State::working, "waiting for Agent Synth's AI to answer"};
    while ((int)jobs_.size() > kKeptJobs)
        jobs_.erase(jobs_.begin());
    activeJob_ = id;
    sending_ = true;
    chat.sendRequest(text, true);
    sending_ = false;
    // A request the chat held back instead of sending (it asks to sign in first) never ends on its own.
    if (activeJob_ == id && !chat.isWaitingForResponse && chat.songBuildIndex < 0)
        finish(State::failed, "The AI chat did not send the request: it asks you to sign in first.");
    return id;
}

std::optional<mcp::AgentAskResult> AIChatComponent::AgentAsks::agentAskResult(int job) const {
    const auto found = jobs_.find(job);
    if (found == jobs_.end())
        return std::nullopt;
    auto result = found->second.result;
    const auto& song = found->second.song;
    if (result.state == State::working && song != nullptr && song->model.total() > 0)
        result.text = "building the song, step " + juce::String(song->model.currentNumber()) + " of " +
                      juce::String(song->model.total());
    if (result.state == State::done)
        result.text << usageSentence(found->second.usesSpent);
    return result;
}

// Read when the agent asks, not when the job ends: the count is re-read from the server after each reply, which lands
// a moment later. Never computed here (UsageSummary is the one reading of it).
juce::String AIChatComponent::AgentAsks::usageSentence(int usesSpent) const {
    if (usesSpent <= 0 || chat.accountServicePtr == nullptr || !chat.aiService.isCurrentProviderHosted())
        return {};
    const auto usage = usageSummaryOf(chat.accountServicePtr->getSnapshot());
    if (!usage.known)
        return {};
    return " It used " + agentUsesText(usesSpent) + "; " + juce::String(usage.left) + " left.";
}

void AIChatComponent::AgentAsks::stamp(MessageData& data) const {
    if (sending_)
        data.fromAgent = true;
}

AIChatComponent::AgentAsks::Job* AIChatComponent::AgentAsks::activeJob() {
    const auto found = jobs_.find(activeJob_);
    if (found == jobs_.end() || found->second.result.state != State::working)
        return nullptr;
    return &found->second;
}

void AIChatComponent::AgentAsks::finish(State state, const juce::String& text, int usesSpent) {
    if (auto* job = activeJob()) {
        job->result = {state, text};
        job->usesSpent = usesSpent;
        job->song = nullptr;
    }
    activeJob_ = 0;
}

// An answer the preview accepted is applied with the card's own Apply, one undo step, and the card then reads Applied
// with its Undo; a refused one that the plan retry asks for again stays working.
void AIChatComponent::AgentAsks::answered(std::optional<size_t> answer, const AIProvider::AIError& error,
                                          bool retrying) {
    auto* job = activeJob();
    if (job == nullptr)
        return;
    if (retrying) {
        job->result.text = "the first answer did not fit the project, asking again";
        return;
    }
    if (!answer || *answer >= chat.messages.size()) {
        finish(State::failed, plainError(error));
        return;
    }
    const auto& data = chat.messages[*answer];
    if (data.planJson.isEmpty()) {
        auto text = data.text.trim();
        if (text.length() > kMaxAnswerChars)
            text = text.substring(0, kMaxAnswerChars).trimEnd() + "...";
        finish(State::done, text);
        return;
    }
    // Nobody is there to press Recalculate, so an answer the person's own edit got in the way of ends here.
    const auto endedByEdit = [&] {
        if (!EditWatch::offers(data))
            return false;
        finish(State::failed, data.planEdits->changed +
                                  " changed while the AI was working, so nothing was applied. Send the request again.");
        return true;
    };
    if (endedByEdit())
        return;
    if (!data.planOk) {
        finish(State::failed, (data.text + " " + data.planPreviewLines.joinIntoString(" ")).trim());
        return;
    }
    auto lines = data.planPreviewLines.joinIntoString("; ").trim();
    if (!lines.endsWithChar('.'))
        lines << '.';
    const bool spent = chat.aiService.isCurrentProviderHosted();
    if (!chat.applyEditPlan(*answer)) {
        if (endedByEdit())
            return;
        finish(State::failed, chat.messages.back().text);
        return;
    }
    chat.updateChatDisplay();
    finish(State::done, "Applied to the project as one undo step: " + lines, spent ? 1 : 0);
}

void AIChatComponent::AgentAsks::failed(const juce::String& reason) {
    if (activeJob() != nullptr)
        finish(State::failed, reason);
}

// Build spends the plan's price, so it is pressed only when the uses are there; otherwise the plan stays in the chat
// for the person to decide.
void AIChatComponent::AgentAsks::songPlanned(size_t index) {
    auto* job = activeJob();
    if (job == nullptr || index >= chat.messages.size() || !chat.messages[index].song)
        return;
    auto session = chat.messages[index].song;
    const int needed = session->reply.units;
    if (chat.accountServicePtr != nullptr && chat.aiService.isCurrentProviderHosted()) {
        const auto usage = usageSummaryOf(chat.accountServicePtr->getSnapshot());
        if (usage.known && usage.left < needed) {
            finish(State::failed, "The song needs " + juce::String(needed) + " uses and you have " +
                                      juce::String(usage.left) +
                                      " left; nothing was built. The plan is in the AI chat.");
            return;
        }
    }
    job->result.text = "building the song";
    job->song = session;
    chat.buildSongAt(index);
    if (chat.songBuildIndex < 0 && activeJob() != nullptr)
        finish(State::failed, "The song was not built (sign in to Agent Synth first). The plan is in the AI chat.");
}

void AIChatComponent::AgentAsks::songFinished(const SongSession& session,
                                              const AIIntegrationService::SongBuildOutcome& outcome) {
    auto* job = activeJob();
    if (job == nullptr || job->song.get() != &session)
        return;
    using Kind = AIIntegrationService::SongBuildOutcome::Kind;
    switch (outcome.kind) {
    case Kind::applied: {
        const int tracks = (int)session.reply.plan.tracks.size();
        finish(State::done,
               "Built the song \"" + session.reply.plan.title + "\" into the project as one undo step (" +
                   juce::String(tracks) + (tracks == 1 ? " track)." : " tracks)."),
               session.steering != nullptr ? session.steering->usesSpent() : session.reply.units);
        return;
    }
    case Kind::quotaExceeded:
        finish(State::failed, "No AI uses left this month; nothing was built. The plan is in the AI chat.");
        return;
    case Kind::expired:
        finish(State::failed, "The song plan ran out of time before it was built; nothing was spent. The AI chat plans "
                              "it again, and it waits there for Build.");
        return;
    case Kind::cancelled:
        finish(State::failed, "Cancelled in the AI chat.");
        return;
    case Kind::rejected:
        finish(State::failed,
               planrejection::couldNot("The song was built but could not be applied to the project", outcome.message));
        return;
    case Kind::failed:
    case Kind::superseded:
    case Kind::held:
        break;
    }
    finish(State::failed, outcome.message.isNotEmpty() ? outcome.message : juce::String("The build could not finish."));
}

void AIChatComponent::AgentAsks::cancelled() {
    if (activeJob() != nullptr)
        finish(State::failed, "Cancelled in the AI chat.");
}

// The answer of a request still in flight then lands in a chat or project it was not asked about: it is shown as
// before, but the job no longer applies or builds it.
void AIChatComponent::AgentAsks::cleared() {
    if (activeJob() != nullptr)
        finish(State::failed, "The chat was cleared or another project opened.");
}

} // namespace synth
