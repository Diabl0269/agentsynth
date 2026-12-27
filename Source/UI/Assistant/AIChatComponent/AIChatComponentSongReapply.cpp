#include "AI/JsonDepth.h"
#include "AI/PlanRejectionReasons.h"
#include "AI/SongSteps/SongDetailsText.h"
#include "AIChatComponentPlacement.h"
#include "AIChatComponentSteer.h"
#include "UI/Assistant/AIChatComponent/CardUndoState.h"

namespace synth {

// Concern: a built song kept with the chat (docs/ai/song-steps.md#apply-again). The edit plan is already saved with the
// message; the marker adds what the song card shows, and "Apply again" applies that plan with no request. While the
// song is in the project the same button is Undo, which takes it out as one new undo step
// (AIChatComponentCardUndo.cpp).

namespace {
const juce::String kSongMarkerStart = "\n<!-- built-song:";
const juce::String kSongMarkerEnd = " -->";
} // namespace

juce::String AIChatComponent::songMarkerFor(const MessageData& data) {
    if (!data.song || !data.song->canApplyAgain)
        return {};
    auto* saved = new juce::DynamicObject();
    saved->setProperty("plan", data.song->reply.plan.raw);
    saved->setProperty("details", data.song->detailsText);
    saved->setProperty("detailsRows", data.song->details);
    saved->setProperty("melodyClip", (juce::int64)data.song->sentMelodyClip);
    saved->setProperty("melodyName", data.song->sentMelodyName);
    // Base64, so nothing in a title or a description can close the comment or a code fence.
    return kSongMarkerStart + juce::Base64::toBase64(juce::JSON::toString(juce::var(saved), true)) + kSongMarkerEnd;
}

juce::var AIChatComponent::takeSongMarker(juce::String& content) {
    const int start = content.lastIndexOf(kSongMarkerStart);
    if (start < 0)
        return {};
    const int end = content.indexOf(start + kSongMarkerStart.length(), kSongMarkerEnd);
    if (end < 0)
        return {};
    const auto encoded = content.substring(start + kSongMarkerStart.length(), end);
    content = content.substring(0, start) + content.substring(end + kSongMarkerEnd.length());
    juce::MemoryOutputStream decoded;
    if (!juce::Base64::convertFromBase64(decoded, encoded))
        return {};
    const auto text = decoded.toUTF8();
    return jsonNestingDepth(text) <= kMaxSavedJsonDepth ? juce::JSON::parse(text) : juce::var();
}

void AIChatComponent::restoreBuiltSong(MessageData& data, const juce::var& saved) {
    if (data.planJson.isEmpty() || !saved.isObject())
        return;
    auto session = std::make_shared<SongSession>();
    if (!songsteps::parseSongPlan(saved.getProperty("plan", {}), session->reply.plan))
        return;
    session->phase = SongSession::Phase::built;
    session->detailsText = saved.getProperty("details", {}).toString();
    session->details = saved.getProperty("detailsRows", {});
    session->sentMelodyName = saved.getProperty("melodyName", {}).toString();
    session->sentMelodyClip = (juce::int64)saved.getProperty("melodyClip", 0);
    // A saved chat can be opened in another project, where that id names some other clip.
    session->melodyClipNeedsNameMatch = true;
    session->canApplyAgain = true;
    session->fadeInPending = false;
    data.song = session;
    // The plan's preview was taken against whatever project is open now; the card does not show it.
    data.planOk = true;
    data.planApplied = true;
}

// A song that was built (and charged) but refused by the project: the same edit once more, with no request.
void AIChatComponent::applyRejectedSong(size_t index, const std::shared_ptr<SongSession>& session) {
    AIIntegrationService::SongBuildOutcome outcome;
    outcome.done = *session->rejectedResult;
    if (!isWaitingForResponse && !projectLoading_) {
        const auto request = Placing::songRequest(*session);
        outcome.edit = aiService.applyProjectEdit(outcome.done.envelope, request.get());
        juce::Logger::writeToLog("Song apply again: " +
                                 (outcome.edit.ok ? juce::String("applied") : outcome.edit.message));
    }
    if (!outcome.edit.ok) {
        session->notice = isWaitingForResponse ? "Wait for the current answer to finish, then apply again."
                                               : "Still could not be added. Nothing was spent.";
        session->noticeIsError = true;
        refreshSongBubble(index);
        return;
    }
    steer_->rejectedWentIn(index, session, outcome.edit);
}

void AIChatComponent::applySongAgain(size_t index) {
    if (index < messages.size() && messages[index].song && messages[index].song->rejectedResult != nullptr &&
        messages[index].song->phase == SongSession::Phase::failed) {
        applyRejectedSong(index, messages[index].song);
        return;
    }
    if (index >= messages.size() || !messages[index].song || !messages[index].song->canApplyAgain)
        return;
    auto session = messages[index].song;
    session->noticeIsError = true;
    if (isWaitingForResponse) {
        session->notice = "Wait for the current answer to finish, then apply again.";
    } else if (messages[index].cardUndo != nullptr && messages[index].cardUndo->usable()) {
        // Taken out earlier this session: the song's own values go back, over anything done to them since.
        const bool ok = restoreCard(index, true, false);
        session->noticeIsError = !ok;
        session->undone = !ok;
        session->notice = ok ? "Put back. One Undo takes it out again." : "Could not put this song back.";
    } else {
        // A song from a saved chat, or one whose snapshots went with the project it was built in: the plan again, on
        // top of what is there, with new names for tracks that are still in the project.
        const auto [result, added] = placing_->applyAgain(messages[index]);
        juce::Logger::writeToLog("Song apply again: " + (result.ok ? juce::String("applied") : result.message));
        recordApplied(messages[index], result);
        session->noticeIsError = !result.ok;
        if (result.ok) {
            rememberApplied(messages[index], result);
            session->undone = false;
            session->notice =
                added.isEmpty() ? juce::String("Added to the project again. One Undo takes it back.") : added;
        } else {
            session->notice = planrejection::couldNot("Could not apply this song", result.message);
        }
    }
    session->undoable = messages[index].cardUndo != nullptr && messages[index].cardUndo->usable();
    refreshSongBubble(index);
}

void AIChatComponent::undoSong(size_t index, bool keepMine) {
    if (index >= messages.size() || !messages[index].song)
        return;
    auto session = messages[index].song;
    const bool ok = restoreCard(index, false, keepMine);
    session->undone = ok || session->undone;
    session->noticeIsError = !ok;
    session->notice = ok ? "Taken out. Cmd+Z brings it back." : "Could not take this song out.";
    refreshSongBubble(index);
}

} // namespace synth
